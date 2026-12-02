/* Batch107: battle figures and stage child host, card-entry/map-list windows, rule menus, NPC states,
 * screen effects and the larger update loops of the original 200-function queue.
 * Behavior-preserving PAL ports (pso_ep3_ports_batch107.md). Guest memory only through the accessors;
 * registers the original leaves for its callees (pass-through r3/r4/r5, float scratch) are mirrored. */
#include "port.h"
#include "layout.h"

#define FN7_HEAP_ALLOC     PSO3_Heap_Alloc_80134514   /* PSO3_Heap_Alloc(size) */
#define FN7_MARK_DELETE    PSO3_UIObject_MarkForDelete_80017B74   /* PSO3_UIObject_MarkForDelete(obj) */
#define FN7_WINDOW_CLOSE   PSO3_Window_Close   /* PSO3_Window_Close(win) */
#define FN7_SPRINTF        SDK_sprintf
#define FN7_SLOT_OBJ       PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC   /* PSO3_TCFigureCreatureBase_GetCardSlotObj(figure, -1) */
#define FN7_SLOT_SUB       PSO3_CardSlot_GetSubD8_80144FA0   /* PSO3_CardSlot_GetSubD8(slot) */
#define FN7_PROJECT        PSO3_Battle_ProjectToScreen   /* PSO3_Battle_ProjectToScreen(out, cell, 0) */
#define FN7_VEC3_COPY      PSO3_Vec3_Copy_8000EF4C   /* PSO3_Vec3_Copy(dst, src) */

enum { OBJ7_VTABLE = 0x18 };
/* names shared with the other port files (same class, same value) */
enum {
    COMPONENT_VTABLE       = 0x0C,    /* stage component (the child host): vtable pointer */
    AEFRM_VTABLE           = 0x88,    /* card frame object: secondary vtable pointer */
    FIG_PARTICLE_SLOTS     = 0x134,   /* u32[11]: live particle objects per slot */
    FIG_PARAMS             = 0x1F8,   /* figure parameter block copied from the figure table (CopyFigureParams) */
    FIG_AURA_INDEX         = 0x428,   /* which status aura effect is shown next */
    FIG_AURA_FX            = 0x430,   /* the glow particle object of the status aura (0 = none) */
    FIG_FIELD_FX_ON        = 0x4A8,   /* non-zero: the field particles 4 / 5 may run */
    FIG_FIELD_FX_POS       = 0x4AC,   /* position handed to the field particles 4 / 5 */
    FIGURE_MARKER_STATE    = 0x4F8,   /* player-marker state sub-object */
    FIGURE_MARKER_PARTICLE = 0x504,   /* player-marker particle sub-object */
};

/* figure object (TCFigureCreatureBase) fields */
enum {
    FIG_POS = 0x174,   /* position the figure stands at (vec3, from the grid cell projection) */
    FIG_FLAGS      = 0x19C,   /* bit0 placed once, bit6 locked, 0x80000001 = placed on its grid cell */
};
/* more figure fields (TCFigureCreatureBase) */
enum {
    FIG_ACTIVE        = 0x100,   /* 0 until the figure has appeared */
    FIG_LABEL_TEXT    = 0x104,   /* name label text (card name or owner player name) */
    FIG_LABEL_ARG1    = 0x108,   /* label argument, -1 = none */
    FIG_LABEL_ARG2    = 0x10C,   /* label argument (0x32) */
    FIG_LABEL         = 0x114,   /* the figure name label / battle animation clip player (Ae object, resource 0x0E) */
    FIG_PATH_FRAME    = 0x118,   /* frame counter of the current path command */
    FIG_DEF_FRAMES    = 0x120,   /* extra frames of the defense window */
    FIG_HIT_STAMP     = 0x124,   /* hit-reaction time stamp / countdown */
    FIG_ASSIST_TICK   = 0x128,   /* assist animation frame counter */
    FIG_COLLIDER      = 0x12C,   /* -> card-set collider */
    FIG_COLORS        = 0x130,   /* -> card colour table */
    FIG_SLOT          = 0x160,   /* s16 card slot the figure shows */
    FIG_COLOR         = 0x164,   /* the figure colour (ARGB), eased toward FIG_TINT_TARGET */
    FIG_TINT_TARGET   = 0x168,   /* target model tint (ARGB) */
    FIG_CELL_FLOOR    = 0x16C,   /* f32 floor height of the figure cell */
    FIG_BOARD_PENDING = 0x170,   /* non-zero: read the floor height of the cell */
    FIG_YAW           = 0x188,   /* current heading */
    FIG_YAW_B         = 0x190,   /* target heading */
    FIG_TEAM_MASK     = 0x194,   /* facing team mask */
    FIG_CARD_SLOT     = 0x198,   /* -> the card slot the figure belongs to */
    FIG_COUNTER       = 0x1A0,   /* frame counter */
    FIG_WALK_SPEED    = 0x1A4,   /* f32 eased walking speed */
    FIG_EQUIP_VISUAL  = 0x1AC,   /* equipment visual sub-object */
    FIG_FRAME         = 0x1D4,   /* frame counter (also drives the marker spin) */
    FIG_TRAIL_FRAMES  = 0x1D8,   /* frames the trail has been recording */
    FIG_VELOCITY      = 0x1DC,   /* vec3 velocity added to FIG_POS each frame */
    FIG_HEIGHT_A      = 0x1E8,   /* f32 eased toward virtual +0x90 */
    FIG_MOTION_FLAGS  = 0x1F0,   /* motion flags (gait 2 walk / 4 run, 0x40 plays the step SE) */
    FIG_PENDING_VF60  = 0x1F4,   /* pending action for virtual +0x60 (-1 = none) */
    FIG_WALK_RATE     = 0x1FC,   /* f32 walk step speed */
    FIG_MOTION_RATE   = 0x200,   /* f32 run step speed */
    FIG_NEAR_DIST     = 0x204,   /* u16 distance under which the figure runs */
    FIG_KNOCK_LEN     = 0x20C,   /* f32 knock-back length */
    FIG_HEIGHT        = 0x210,   /* u16 model height */
    FIG_DAMAGE_LIMIT  = 0x212,   /* s16 link effect moment, negative = none */
    FIG_LINK_FRAMES   = 0x214,   /* u16 link effect length in frames */
    FIG_SE_PARAM      = 0x218,   /* u16 sound argument */
    FIG_PATH          = 0x21C,   /* current path command word (low half) */
    FIG_PATH_ARG      = 0x220,   /* argument of the path command */
    FIG_PATH_DEST_X   = 0x224,   /* f32 destination x */
    FIG_PATH_DEST_Z   = 0x228,   /* f32 destination z */
    FIG_PATH_COMMAND  = 0x41C,   /* current path command (0 = idle) */
    FIG_REC_INDEX     = 0x420,   /* next record index */
    FIG_REC_LIST      = 0x424,   /* record list */
    FIG_HEIGHT_B      = 0x42C,   /* f32 second raise of the draw position */
    FIG_NJ_STATE      = 0x434,   /* saved Ninja state record */
    FIG_TRAIL_COUNT   = 0x474,   /* recorded trail points (max 4) */
    FIG_TRAIL_POINTS  = 0x478,   /* 4 x 12-byte points */
    FIG_TRAIL_ORIGIN  = 0x4DC,   /* the bone-capture origin */
    FIG_FADE          = 0x4E8,   /* f32 appear fade */
    FIG_RISE          = 0x4EC,   /* f32 glow / raise ramp */
    FIG_REST_A        = 0x4F0,   /* f32 model alpha A */
    FIG_REST_B        = 0x4F4,   /* f32 model alpha B */
    FIG_APPEAR_TIMER  = 0x534,   /* link countdown / steps since the figure appeared */
};
/* card slot data fields */
enum {
    SLOTDATA_CELL_X = 0x19,   /* s8 grid column */
    SLOTDATA_CELL_Y = 0x1A,   /* s8 grid row */
    SLOTDATA_FLAGS  = 0x24,   /* bit1: the card is leaving */
};
/* ResetToGridPosition stack slots */
enum {
    STK_SCREEN_POS = 0x08,   /* projected position (vec3) */
    STK_CELL_POS   = 0x14,   /* grid cell as world vec3 */
    STK_MAGIC_A    = 0x20,   /* int-to-double conversion scratch */
    STK_MAGIC_B    = 0x28,   /* int-to-double conversion scratch */
};

static void set_fpr(CPUState* ctx, unsigned reg, double value) { ctx->fpr[reg] = value; ctx->ps1[reg] = value; }
static void set_fpr_ps0(CPUState* ctx, unsigned reg, double value) { ctx->fpr[reg] = value; }
static double read_f64(CPUState* ctx, u32 at) {
    union { u64 u; double d; } v = { ((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4) };
    return v.d;
}
static double round_to_single(double v) { return (double)(float)v; }
static void write_f32(CPUState* ctx, u32 at, double value) { union { float f; u32 u; } v = { (float)value }; g_w32(ctx, at, v.u); }
static double magic107(CPUState* ctx, u32 at, u32 word) {
    g_w32(ctx, at, 0x43300000u);
    g_w32(ctx, at + 4, word);
    return read_f64(ctx, at);
}
static void clear_cr1eq107(CPUState* ctx) { ctx->cr &= ~(0x80000000u >> 6); }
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
static u32 fctiwz_store107(CPUState* ctx, unsigned reg, double value, u32 at) {
    u64 bits;
    union { u64 u; double d; } v;
    if (ppc_fctiw(ctx, value, true, &bits)) { v.u = bits; ctx->fpr[reg] = v.d; }
    v.d = ctx->fpr[reg];
    g_w32(ctx, at, (u32)(v.u >> 32));
    g_w32(ctx, at + 4, (u32)v.u);
    return (u32)v.u;
}
static u32 virtual_method(CPUState* ctx, u32 obj, u32 slot) { return g_u32(ctx, g_u32(ctx, obj + OBJ7_VTABLE) + slot); }
static void drop_field107(CPUState* ctx, u32 field, u32 fn) {
    const u32 object = g_u32(ctx, field);
    ctx->gpr[3] = object;
    if (object) { guest_call(ctx, fn, object); g_w32(ctx, field, 0); }
}

/* ===================================================================================== */
/* Battle figures                                                                         */
/* ===================================================================================== */

/* card-slot grid cell of a figure: the signed x/y bytes +0x19/+0x1A of its card slot data */
static void figure_cell107(CPUState* ctx, u32 figure, s32* x, s32* y) {
    const u32 slot = guest_call(ctx, FN7_SLOT_OBJ, figure, 0xFFFFFFFFu);
    *x = g_s8(ctx, guest_call(ctx, FN7_SLOT_SUB, slot) + SLOTDATA_CELL_X);
    *y = g_s8(ctx, guest_call(ctx, FN7_SLOT_SUB, slot) + SLOTDATA_CELL_Y);
}

/* PSO3_TCFigureCreatureBase_ResetToGridPosition (8020D910, 148 instructions). r3 figure, r4/r5
 * optional pair of figures. Stop particle slots 8/9 and, unless the card is leaving (slot flag 2)
 * or the figure is locked (+0x19C bit 6), place it on its grid cell (or halfway between the pair,
 * scale r2-0x43FC) at height r2-0x441C, reset its motion state (virtual +0x44 / +0x48) and mark it
 * placed (+0x19C = 0x80000001). Returns 1, or 0 when not moved. */
void port_TCFigureCreatureBase_ResetToGridPosition(CPUState* ctx) {
    const u32 figure = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x40), cell = sp + STK_CELL_POS;
    g_w32(ctx, figure + FIG_TINT_TARGET, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_TCFigureCreatureBase_StopParticleSlot, figure, 8);                              /* StopParticleSlot */
    guest_call(ctx, PSO3_TCFigureCreatureBase_StopParticleSlot, figure, 9);
    const u32 self_slot = guest_call(ctx, FN7_SLOT_OBJ, figure, 0xFFFFFFFFu);
    const u32 data = guest_call(ctx, FN7_SLOT_SUB, self_slot);
    if ((g_u32(ctx, data + SLOTDATA_FLAGS) & 2) || (g_u32(ctx, figure + FIG_FLAGS) & 0x40)) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x40);
        return;
    }
    const double floor = g_f32(ctx, G_F_OFFSET_XY);
    const double bias = read_f64(ctx, G_GAME_MAGIC_S32_G);
    if (a && b) {
        s32 ax, ay, bx, by;
        figure_cell107(ctx, a, &ax, &ay);
        figure_cell107(ctx, b, &bx, &by);
        const s32 x = ax + bx, y = ay + by;
        const double half = g_f32(ctx, G_F_ONE);
        set_fpr(ctx, 3, floor);
        set_fpr_ps0(ctx, 5, bias);
        set_fpr(ctx, 0, half);
        set_fpr(ctx, 4, round_to_single(magic107(ctx, sp + STK_MAGIC_A, (u32)x ^ 0x80000000u) - bias));
        set_fpr(ctx, 2, round_to_single(magic107(ctx, sp + STK_MAGIC_B, (u32)y ^ 0x80000000u) - bias));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[4] * half));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[2] * half));
        write_f32(ctx, cell + 4, floor);
        write_f32(ctx, cell, ctx->fpr[1]);
        write_f32(ctx, cell + 8, ctx->fpr[0]);
    } else {
        s32 x, y;
        figure_cell107(ctx, figure, &x, &y);
        set_fpr(ctx, 1, floor);
        set_fpr_ps0(ctx, 3, bias);
        set_fpr(ctx, 2, round_to_single(magic107(ctx, sp + STK_MAGIC_B, (u32)x ^ 0x80000000u) - bias));
        set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + STK_MAGIC_A, (u32)y ^ 0x80000000u) - bias));
        write_f32(ctx, cell, ctx->fpr[2]);
        write_f32(ctx, cell + 4, floor);
        write_f32(ctx, cell + 8, ctx->fpr[0]);
    }
    set_fpr(ctx, 0, floor);
    write_f32(ctx, figure + FIG_VELOCITY, floor); write_f32(ctx, figure + FIG_VELOCITY + 4, floor); write_f32(ctx, figure + FIG_VELOCITY + 8, floor);
    if (guest_call(ctx, FN7_PROJECT, sp + STK_SCREEN_POS, cell, 0)) guest_call(ctx, FN7_VEC3_COPY, figure + FIG_POS, sp + STK_SCREEN_POS);
    g_w32(ctx, figure + FIG_PATH_COMMAND, 0);
    g_w32(ctx, figure + FIG_PATH_FRAME, 0);
    guest_call(ctx, virtual_method(ctx, figure, 0x44), figure, 0);
    if (!(g_u32(ctx, figure + FIG_FLAGS) & 1)) guest_call(ctx, virtual_method(ctx, figure, 0x48), figure, 0x80000001u);
    g_w32(ctx, figure + FIG_FLAGS, 0x80000001u);
    g_w32(ctx, figure + FIG_COUNTER, 0);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x40);
}

/* ===================================================================================== */
/* Stage child host                                                                       */
/* ===================================================================================== */

#define HOST_CHILDREN 0x66E4   /* child object list of the stage child host */

/* stage child host (TStageComp ChildHost) fields */
enum {
    HOST_MAP_SPOTS_ON  = 0x10,     /* non-zero: build the five map-spot markers */
    HOST_SEAT_STRIDE    = 0x4C0,    /* seat stride of the slot states */
    SLOTSTATE_SIZE      = 0x4C,     /* one card slot state */
    HOST_SLOT_FLAGS_IN  = 0x66F0,   /* per seat (stride 0x40) x 16: extra flag bits merged into the state */
    HOST_HAND_IDS       = 0x65EC,   /* per player (stride 0x18) s32[7]: card id - 1 of the hand slot */
    HOST_HAND_LIFT      = 0x664C,   /* per player (stride 0x18) f32[7]: lift of the hand slot */
    HOST_BIGCARD_SLOT   = 0x5D9C,   /* u32[4]: slot table entry of the seat's big-card frame (-1 = none) */
    HOST_SEAT_ACTIVE_BLOCK = 0x64C0, /* u32[4]: player block of the seat once its idle animations finished (0 otherwise; Object_GetAt64c0) */
    HOST_SEAT_IDLE_HOLD = 0x64D0,   /* u32[4]: an idle animation of the seat is holding */
    HOST_IDLE_PICK      = 0x65C0,   /* per seat (stride 8) u32[2]: idle animation picked for each of the seat's two cards (Object_Load65c0) */
    HOST_SEAT_IDLE_DONE = 0x65E0,   /* u32[4]: 1 once the seat's idle animations finished (Object_GetAt65e0) */
    HOST_SEAT_STATE     = 0x66B0,   /* u32[4]: the seat player's state (read by Object_GetAt66b0; 3, 7 and 8 are tested) */
    HOST_SEAT_PLAYER_VF18 = 0x66C0, /* u32[4]: result of the seat player's virtual +0x18 */
    HOST_SET_STATE      = 0x5E08,   /* u32[5]: selects the descriptor list of the card stack */
    HOST_TEXT_LENGTH    = 0x6920,   /* s32: length of the message text (see CopyRecord) */
    HOST_TEXT_CURSOR    = 0x6924,   /* s32: read cursor in the message text */
    HOST_COUNTER_A      = 0x6928,   /* s32: first message counter (0..999) */
    HOST_COUNTER_B      = 0x692C,   /* s32: second message counter (0..999) */
    HOST_STACK_COUNT   = 0x5DF4,   /* s32[5]: card count of each card stack */
    HOST_SLOT_CARDS    = 0x5910,   /* per player (stride 0x80): 0x20 slot card object pointers */
    HOST_FACING        = 0x5DAC,   /* vec3: board-facing vector through the view */
    HOST_STACK_CARDS   = 0x5E1C,   /* per stack (stride 0x104): card object pointers */
    HOST_LIST_A        = 0x66D0,   /* child list, always rendered */
    HOST_LIST_B        = 0x66D4,   /* child list, rendered unless HOST_HIDE_CHILDREN */
    HOST_LIST_D        = 0x66DC,   /* child list, drawn with draw-mode bit 1 */
    HOST_LIST_C        = 0x66E8,   /* child list, rendered unless HOST_HIDE_CHILDREN */
    HOST_FACING_YAW    = 0x67F8,   /* yaw of HOST_FACING (0x8000 when nearly vertical) */
    HOST_SEAT_SHOWN    = 0x5DC4,   /* u32[4]: seat flag (see seat_shown_p11) */
    HOST_SEAT_ACTION_OPEN = 0x5DD4, /* u32[4]: the seat's player action phase is open */
    HOST_SEAT_FLAGS    = 0x5DE4,   /* u32[4]: per seat display flags */
    HOST_BATTLE_PHASE  = 0x5D94,   /* 1 when a player is in a battle phase (not 8, not below 3) */
    HOST_INTERACTIVE   = 0x5DBC,   /* the stage is interactive now */
    CHILDHOST_OVERLAY_A = 0x66D8,  /* child list: first overlay list (front layer) */
    HOST_LIST_E        = 0x66E4,   /* child list, rendered unless HOST_HIDE_CHILDREN */
    CHILDHOST_OVERLAY_B = 0x66E0,  /* child list: second overlay list */
    CHILDHOST_CLEAR_B  = 0x6934,   /* cleared before the player set objects spawn */
};
#define HOST_HIDE_FIGURES  SMALL_DATA(-0x44AC)   /* non-zero: do not draw the figures */
#define HOST_HIDE_CHILDREN G_HOST_HIDE_CHILDREN   /* non-zero: do not render the secondary child lists */
#define POOL_ZERO_42C8     CONST_POOL(-0x42C8)   /* f32 0.0 */
#define POOL_ONE_42C4      CONST_POOL(-0x42C4)   /* f32 1.0 */
#define POOL_EPS_42B0      CONST_POOL(-0x42B0)   /* f32 0.01: near-vertical threshold */
#define MAP_CELL_KINDS     G_DECK_STATE_RULES_OFF           /* 16x16 bytes: high nibble kind, low nibble variant */
#define MAP_SPOT_COORDS    G_MAP_SPOT_COORDS           /* five (x, y) s8 pairs of the map spots (-1 = unused) */
#define DECOR_MODEL_TABLE  G_DECOR_MODEL_TABLE           /* s32 model id per decoration kind 0..5 */
/* BuildStageObjects stack slots */
enum {
    STK_MAGIC_X     = 0x60,   /* int-to-double conversion scratch (column) */
    STK_MAGIC_Y     = 0x68,   /* int-to-double conversion scratch (row) */
    STK_PLACE       = 0x20,   /* zeroed placement record handed to TObjKazariCard_Create */
    STK_PLACE_POS   = 0x2C,   /* placement: position (vec3) */
    STK_PLACE_ROT   = 0x3C,   /* placement: rotation */
    STK_PLACE_MODEL = 0x50,   /* placement: model id */
    STK_PLACE_FLAGS = 0x58,   /* placement: flags (0) */
};
/* PSO3_StageComp_ChildHost_BuildStageObjects (80218890, 149 instructions). r3 child host.
 * Rebuild the board decorations: the display sub-object, one decoration card per 16x16 map cell
 * (kind = high nibble of 0x804EDBD0[y][x]; model from 0x804196AC, kind 3 picks variant low&3, kind 2
 * adds 0x4000 rotation, others rotate by the low nibble), the five map-spot markers (0x804E09C8)
 * when +0x10 is set, the four player objects and the shared object. */
void port_StageComp_ChildHost_BuildStageObjects(CPUState* ctx) {
    const u32 host = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xA0), cell = sp + STK_CELL_POS, place = sp + STK_PLACE;
    /* drop the old children, then recreate the display sub-object */
    guest_call(ctx, PSO3_TObject_DeleteChildren_801348F0, g_u32(ctx, host + HOST_CHILDREN));
    if (guest_call(ctx, FN7_HEAP_ALLOC, 0x24)) guest_call(ctx, PSO3_TCAeDispSub_Ctor, ctx->gpr[3], g_u32(ctx, host + HOST_CHILDREN));   /* TCAeDispSub_Ctor */
    const double height = g_f32(ctx, POOL_ZERO_42C8), bias = read_f64(ctx, G_STAGECOMP_I2F_BIAS_F64);
    /* one decoration card per 16x16 map cell: the high nibble picks the model, the low nibble the variant / rotation */
    for (u32 y = 0; y < 16; y++) {
        for (u32 x = 0; x < 16; x++) {
            const s32 v = (s32)(s8)guest_call(ctx, PSO3_Object_GetByteAt, MAP_CELL_KINDS, x, y);
            const u32 kind = ((u32)v >> 4) & 0xF, low = (u32)v & 0xF;
            u32 extra = 0;
            if ((s32)kind > 5) continue;
            s32 model = g_s32(ctx, DECOR_MODEL_TABLE + kind * 4);
            if (kind == 3) {
                const u32 sign = low >> 31;
                model += (s32)(((((low << 30) - sign) << 2) | (((low << 30) - sign) >> 30)) + sign);
            } else if (kind == 2) extra = 0x4000;
            /* cell column/row as a float board position (x, 0, y) */
            set_fpr(ctx, 1, height);
            set_fpr_ps0(ctx, 3, bias);
            set_fpr(ctx, 2, round_to_single(magic107(ctx, sp + STK_MAGIC_X, x ^ 0x80000000u) - bias));
            write_f32(ctx, cell, ctx->fpr[2]);
            set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + STK_MAGIC_Y, y ^ 0x80000000u) - bias));
            write_f32(ctx, cell + 4, height);
            write_f32(ctx, cell + 8, ctx->fpr[0]);
            if (model < 0) continue;
            if (!guest_call(ctx, FN7_PROJECT, sp + STK_SCREEN_POS, cell, 0)) continue;
            guest_call(ctx, PSO3_Scene_GetCurrentSceneObjZeroed, place);
            guest_call(ctx, FN7_VEC3_COPY, sp + STK_PLACE_POS, sp + STK_SCREEN_POS);
            if (kind != 3) g_w32(ctx, sp + STK_PLACE_ROT, extra + (0x4000u - (low << 14)));
            g_w32(ctx, sp + STK_PLACE_MODEL, (u32)model);
            g_w32(ctx, sp + STK_PLACE_FLAGS, 0);
            guest_call(ctx, PSO3_TObjKazariCard_Create, g_u32(ctx, host + HOST_CHILDREN), place, 0, 0);   /* TObjKazariCard_Create */
        }
    }
    /* the five map-spot markers (only when the host asks for them) */
    if (g_u32(ctx, host + HOST_MAP_SPOTS_ON)) {
        u32 spots = guest_call(ctx, FN7_HEAP_ALLOC, 0x24);
        if (spots) spots = guest_call(ctx, PSO3_Object_CtorThunk5, spots, g_u32(ctx, host + HOST_CHILDREN), host);
        if (spots) {
            for (u32 i = 0; i < 5; i++) {
                const u32 entry = MAP_SPOT_COORDS + i * 2;
                ctx->gpr[3] = entry;
                const s32 sx = g_s8(ctx, entry), sy = g_s8(ctx, entry + 1);
                if (sx < 0 || sy < 0) continue;
                const u32 board = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, host);
                guest_call(ctx, PSO3_Battle_ProjectToScreen_Thunk, board, spots, (u32)sx, (u32)sy, i);   /* ProjectToScreen_Thunk */
            }
        }
    }
    /* the four player objects, then the shared object */
    for (u32 i = 0; i < 4; i++) guest_call(ctx, PSO3_Heap_AllocThunk24, g_u32(ctx, host + HOST_CHILDREN), host, (u32)(s32)(s16)i);   /* Heap_AllocThunk24 */
    guest_call(ctx, PSO3_Heap_AllocThunk15, g_u32(ctx, host + HOST_CHILDREN), host);   /* Heap_AllocThunk15 */
    port_frame_leave(ctx, 0xA0);
}

/* PSO3_StageComp_ChildHost_Render (8021ABF0, 150 instructions). r3 child host.
 * With a current player: point the board-facing vector (+0x5DAC) through the view and store its
 * yaw (+0x67F8, 0x8000 when nearly vertical), draw the four player figures unless a special camera
 * area or r13-0x44AC (HOST_HIDE_FIGURES) hides them, draw the card stacks and slot cards (debug flag bit0), and render
 * the child lists (+0x66D0 always, +0x66D4/+0x66E4/+0x66E8 and +0x66DC unless r13-0x44B0). */
void port_StageComp_ChildHost_Render(CPUState* ctx) {
    const u32 host = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    if (!guest_call(ctx, PSO3_TObject_CallVf12_801DD254, host, 0xFFFFFFFFu)) { port_frame_leave(ctx, 0x30); return; }   /* TObject_CallVf12 */
    /* facing vector (0, 0, 1) through the view matrix, then its yaw */
    const u32 facing = host + HOST_FACING;
    set_fpr(ctx, 1, g_f32(ctx, POOL_ZERO_42C8));
    set_fpr(ctx, 0, g_f32(ctx, POOL_ONE_42C4));
    write_f32(ctx, facing, ctx->fpr[1]); write_f32(ctx, facing + 4, ctx->fpr[1]); write_f32(ctx, facing + 8, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, facing, facing);
    int vertical = 0;
    set_fpr(ctx, 1, g_f32(ctx, facing + 8));
    guest_call(ctx, PSO3_fabsf_80013FE8);
    set_fpr(ctx, 0, g_f32(ctx, POOL_EPS_42B0));
    if (ctx->fpr[1] < ctx->fpr[0]) {
        set_fpr(ctx, 1, g_f32(ctx, facing));
        guest_call(ctx, PSO3_fabsf_80013FE8);
        set_fpr(ctx, 0, g_f32(ctx, POOL_EPS_42B0));
        vertical = ctx->fpr[1] < ctx->fpr[0];
    }
    if (vertical) g_w32(ctx, host + HOST_FACING_YAW, 0x8000);
    else {
        set_fpr(ctx, 1, g_f32(ctx, facing));
        set_fpr(ctx, 2, g_f32(ctx, facing + 8));
        guest_call(ctx, PSO3_atan2f_8001594C);
        set_fpr_ps0(ctx, 0, read_f64(ctx, G_CHILDHOST_RENDER_SCALE_F64) * ctx->fpr[1]);
        g_w32(ctx, host + HOST_FACING_YAW, fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 8) + 0x8000u);
    }
    /* the four figures are hidden in a special camera area (or by the debug flag) */
    int special = 0;
    if ((guest_call(ctx, PSO3_Obj_Get1C_8001E930, G_GAME_SPECIALCAM_OBJ) & 0x20) && guest_call(ctx, PSO3_Scene_IsSpecialCameraArea_80191C70)) special = 1;   /* Obj_Get1C, IsSpecialCameraArea */
    if (!special && g_u32(ctx, HOST_HIDE_FIGURES) == 0) {
        for (u32 i = 0; i < 4; i++) {
            if (!guest_call(ctx, PSO3_TObject_CallVf13_801DD284, host, i)) continue;         /* TObject_CallVf13 */
            const u32 figure = guest_call(ctx, PSO3_TObject_CallVf13_801DD284, host, i);
            guest_call(ctx, g_u32(ctx, g_u32(ctx, figure + 8) + 0x20), figure);
        }
        /* debug draw mode: card stacks and slot cards */
        if (g_u32(ctx, G_NJ_DRAW_MODE) & 1) {
            for (u32 g = 0; g <= 4; g++) {
                for (s32 k = 0; k < g_s32(ctx, host + HOST_STACK_COUNT + g * 4); k++) {
                    const u32 card = g_u32(ctx, host + g * 0x104 + HOST_STACK_CARDS + (u32)k * 4);
                    guest_call(ctx, g_u32(ctx, g_u32(ctx, card + AEFRM_VTABLE) + 0x28), card);
                }
            }
            for (u32 p = 0; p < 4; p++) {
                for (u32 s = 0; s < 0x20; s++) {
                    const u32 card = g_u32(ctx, host + p * 0x80 + HOST_SLOT_CARDS + s * 4);
                    ctx->gpr[3] = card;
                    if (card) guest_call(ctx, g_u32(ctx, g_u32(ctx, card + AEFRM_VTABLE) + 0x28), card);
                }
            }
        }
    }
    /* the child lists */
    #define FN7_RENDER_CHILDREN PSO3_TObject_RenderChildren_80134750   /* PSO3_TObject_RenderChildren(list) */
    if (g_u32(ctx, G_NJ_DRAW_MODE) & 3) {
        guest_call(ctx, FN7_RENDER_CHILDREN, g_u32(ctx, host + HOST_LIST_A));
        if (g_u32(ctx, HOST_HIDE_CHILDREN) == 0) {
            guest_call(ctx, FN7_RENDER_CHILDREN, g_u32(ctx, host + HOST_LIST_B));
            guest_call(ctx, FN7_RENDER_CHILDREN, g_u32(ctx, host + HOST_LIST_E));
            guest_call(ctx, FN7_RENDER_CHILDREN, g_u32(ctx, host + HOST_LIST_C));
        }
    }
    if ((g_u32(ctx, G_NJ_DRAW_MODE) & 2) && g_u32(ctx, HOST_HIDE_CHILDREN) == 0)
        guest_call(ctx, FN7_RENDER_CHILDREN, g_u32(ctx, host + HOST_LIST_D));
    port_frame_leave(ctx, 0x30);
}

/* TObjNpcBase fields */
enum {
    NPC_HOME          = 0x50,    /* vec3: the point it wanders around */
    NPC_PLATFORM      = 0xA4,    /* -> the floor it stands on (+0x0C radius, +0x18 flags) */
    NPC_REST_TIMER    = 0x2AC,   /* frames rested in the rest phase */
    NPC_PHASE         = 0x328,   /* s16 wander phase, NPC_PHASE_* */
    NPC_PARAMS        = 0x350,   /* -> movement parameters (+4 speed, +8 turn) */
    NPC_WANDER_DIST   = 0x354,   /* f32 wander distance */
    NPC_VF_SET_WALKING = 0x14C,  /* virtual method: switch the walk / rest motion (r4 = 1 walk, 0 rest) */
    NPC_VF_MOTION_EVENT = 0x150, /* virtual method: motion event (footstep) */
    NPC_POS           = 0x38,    /* vec3 position */
    NPC_FACING        = 0x60,    /* facing angle */
    NPC_TALK_PLAYER   = 0x94,    /* u16 player talking to it (0xFFFF = none) */
    NPC_PARTNER       = 0x2A8,   /* -> the player object it talks to */
    NPC_MOVE_TARGET   = 0x29C,   /* vec3 position it moves toward */
    NPC_MOVE_POS      = 0x2FC,   /* vec3 position it has reached */
    NPC_VEL           = 0x308,   /* vec3 velocity (x; +8 = z at NPC_VEL_Z) */
    NPC_VEL_Z         = 0x310,   /* f32 velocity z */
    NPC_STATE         = 0x326,   /* s16 state */
    NPC_TARGET_SLOT   = 0x338,   /* u16 player slot of the target (0xFFFF = none) */
    NPC_SCRIPT        = 0x3A8,   /* script length (> 0: has a script) */
    NPC_KIND          = 0x3AC,   /* NPC kind */
    NPC_THREAD        = 0x3B0,   /* -> quest thread */
    NPC_TALK_WINDOW   = 0x3B4,   /* -> talk window */
};
enum { NPC_PHASE_PICK = 0, NPC_PHASE_WALK = 1, NPC_PHASE_REST = 3 };
#define POOL_ZERO_6DA8    CONST_POOL(-0x6DA8)   /* f32 0.0 */
#define POOL_ONE_6DB0     CONST_POOL(-0x6DB0)   /* f32 1.0 */
#define POOL_DEG360_6D8C  CONST_POOL(-0x6D8C)   /* f32 360.0: degrees in a circle */
#define POOL_DEG_UNIT_6D90 CONST_POOL(-0x6D90)  /* f32 182.044: angle units (0x10000/360) per degree */
#define POOL_MIN_DIST_6D88 CONST_POOL(-0x6D88)  /* f32 100.0: the new target must be this far (squared) away */
#define POOL_REST_6D84    CONST_POOL(-0x6D84)   /* f32 120.0: rest frames */
#define POOL_FRAME_15_6DAC CONST_POOL(-0x6DAC)  /* f32 15.0: second footstep frame */
enum { STK_WANDER_STEP = 0x14, STK_WANDER_TARGET = 0x08, STK_ANGLE_SCRATCH = 0x20 };
/* NpcPlatform fields (named in readability round 3). */
enum {
    PLATFORM_RADIUS = 0xC,   /* f32 radius of the floor record the NPC stands on */
    PLATFORM_FLAGS = 0x18,   /* u32 floor flags, 0x380000 = blocked, NPC rests */
};

/* PSO3_TObjNpcBase_StateRandomWander (800A6440, 151 instructions). r3 NPC.
 * Phase 0 picks a random direction and walks +0x354 from its home (+0x50) when that is far
 * enough (r2-0x6D88); phase 1 walks toward it (turning, sliding along walls, motion events) until
 * it arrives or is blocked, then rests (phase 3) for r2-0x6D84 frames. Collisions run every frame. */
void port_TObjNpcBase_StateRandomWander(CPUState* ctx) {
    const u32 npc = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30), step = sp + STK_WANDER_STEP;
    const s32 phase = g_s16(ctx, npc + NPC_PHASE);
    if (phase == NPC_PHASE_PICK) {
        /* phase 0: random direction: rotate (0, 0, 1) about Y by a random angle, scale by the wander distance, add the home */
        const double zero = g_f32(ctx, POOL_ZERO_6DA8), one = g_f32(ctx, POOL_ONE_6DB0);
        set_fpr(ctx, 1, zero);
        set_fpr(ctx, 0, one);
        write_f32(ctx, step + 4, zero); write_f32(ctx, step, zero); write_f32(ctx, step + 8, one);
        guest_call(ctx, PSO3_TObjEnemyBase_RandFloat01);                                     /* PSO3_TObjEnemyBase_RandFloat01 -> f1 */
        set_fpr(ctx, 2, g_f32(ctx, POOL_DEG360_6D8C));
        set_fpr(ctx, 0, g_f32(ctx, POOL_DEG_UNIT_6D90));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[2] * ctx->fpr[1]));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
        const u32 angle = fctiwz_store107(ctx, 0, ctx->fpr[0], sp + STK_ANGLE_SCRATCH);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, angle);
        guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, step, step);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        set_fpr(ctx, 2, g_f32(ctx, npc + NPC_WANDER_DIST));
        set_fpr(ctx, 1, round_to_single(g_f32(ctx, step) * ctx->fpr[2]));
        set_fpr(ctx, 0, round_to_single(g_f32(ctx, step + 8) * ctx->fpr[2]));
        write_f32(ctx, step, ctx->fpr[1]);
        write_f32(ctx, step + 8, ctx->fpr[0]);
        guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, step, npc + NPC_HOME);
        guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, step, npc + NPC_POS);                   /* PSO3_Vec3_DistXZSq -> f1 */
        set_fpr(ctx, 0, g_f32(ctx, POOL_MIN_DIST_6D88));
        if (ctx->fpr[0] < ctx->fpr[1]) {
            const u32 w0 = g_u32(ctx, step), w1 = g_u32(ctx, step + 4), w2 = g_u32(ctx, step + 8);
            g_w32(ctx, sp + STK_WANDER_TARGET, w0); g_w32(ctx, sp + 0x0C, w1); g_w32(ctx, sp + 0x10, w2);
            guest_call(ctx, PSO3_TObjNpcBase_SetMoveTarget, npc, sp + STK_WANDER_TARGET, 0, w1, w0);
            set_fpr(ctx, 0, zero);
            write_f32(ctx, npc + NPC_VEL_Z, zero);
            write_f32(ctx, npc + NPC_VEL, zero);
            g_w16(ctx, npc + NPC_PHASE, NPC_PHASE_WALK);
            guest_call(ctx, g_u32(ctx, g_u32(ctx, npc + OBJ7_VTABLE) + NPC_VF_SET_WALKING), npc, 1);
        }
    } else if (phase == NPC_PHASE_WALK) {
        /* phase 1: turn toward the target, walk with wall sliding, fire motion events */
        guest_call(ctx, PSO3_TObjNpcBase_TurnTowardTarget, npc, g_u32(ctx, g_u32(ctx, npc + NPC_PARAMS) + 8));   /* TurnTowardTarget */
        const u32 params = g_u32(ctx, npc + NPC_PARAMS);
        set_fpr(ctx, 1, g_f32(ctx, params + 4));
        guest_call(ctx, PSO3_TObjNpcBase_SetVelocityFromAngle, npc, g_u32(ctx, npc + NPC_FACING), params);   /* SetVelocityFromAngle */
        guest_call(ctx, PSO3_TObjNpcBase_MoveWithWallSlide, npc);                                /* MoveWithWallSlide */
        set_fpr(ctx, 1, g_f32(ctx, POOL_ONE_6DB0));
        int event = guest_call(ctx, PSO3_TObjMotion_FrameCrossed, npc) != 0;               /* PSO3_TObjMotion_FrameCrossed(f1) */
        if (!event) { set_fpr(ctx, 1, g_f32(ctx, POOL_FRAME_15_6DAC)); event = guest_call(ctx, PSO3_TObjMotion_FrameCrossed, npc) != 0; }
        if (event) guest_call(ctx, g_u32(ctx, g_u32(ctx, npc + OBJ7_VTABLE) + NPC_VF_MOTION_EVENT), npc);
        /* arrived (within speed + floor radius, squared) or blocked by the floor flags: rest */
        guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, npc + NPC_MOVE_TARGET, npc + NPC_MOVE_POS);           /* DistXZSq -> f1 */
        const u32 platform = g_u32(ctx, npc + NPC_PLATFORM);
        set_fpr(ctx, 2, g_f32(ctx, g_u32(ctx, npc + NPC_PARAMS) + 4));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[2] + g_f32(ctx, platform + PLATFORM_RADIUS)));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[0]));
        if (ctx->fpr[1] < ctx->fpr[0] || (g_u32(ctx, platform + PLATFORM_FLAGS) & 0x380000u)) {
            g_w16(ctx, npc + NPC_PHASE, NPC_PHASE_REST);
            guest_call(ctx, g_u32(ctx, g_u32(ctx, npc + OBJ7_VTABLE) + NPC_VF_SET_WALKING), npc, 0);
        }
    } else if (phase == NPC_PHASE_REST) {
        /* phase 3: rest for POOL_REST_6D84 frames, then pick a new direction */
        const u32 rest = g_u32(ctx, npc + NPC_REST_TIMER);
        g_w32(ctx, sp + STK_ANGLE_SCRATCH, 0x43300000u);
        const double bias = read_f64(ctx, G_NPCBASE_WANDER_BIAS_S32_F64);
        set_fpr_ps0(ctx, 1, bias);
        g_w32(ctx, npc + NPC_REST_TIMER, rest + 1);
        set_fpr(ctx, 2, g_f32(ctx, POOL_REST_6D84));
        g_w32(ctx, sp + 0x24, g_u32(ctx, npc + NPC_REST_TIMER) ^ 0x80000000u);
        set_fpr(ctx, 0, round_to_single(read_f64(ctx, sp + STK_ANGLE_SCRATCH) - bias));
        if (ctx->fpr[2] < ctx->fpr[0]) {
            g_w16(ctx, npc + NPC_PHASE, NPC_PHASE_PICK);
            g_w32(ctx, npc + NPC_REST_TIMER, 0);
        }
    }
    /* collisions run every frame */
    guest_call(ctx, PSO3_TObjEnemy_RunCollisions, npc);
    port_frame_leave(ctx, 0x30);
}

/* ===================================================================================== */
/* Humanoid battle figures                                                                */
/* ===================================================================================== */

#define FN7_DO_ACTION PSO3_TObjPlayer_DoAction   /* PSO3_TObjPlayer_DoAction(player, action, arg) */
#define FN7_BY_SLOT   PSO3_TObjPlayer_GetBySlot_800D7910   /* PSO3_TObjPlayer_GetBySlot(slot) */

/* TCFigureHumor (humanoid battle figure) fields */
enum {
    HUMOR_PLAYER_LINK = 0x14,    /* -> the player object the figure drives */
    HUMOR_FACING      = 0x210,   /* s16 facing copied from the player */
    HUMOR_PLAYER_SLOT = 0x538,   /* field player slot */
    HUMOR_BITS        = 0x53C,   /* s16 bits set on the field player's flag word */
    HUMOR_PENDING     = 0x540,   /* pending entrance resource (0 = none) */
    HUMOR_ENTERED     = 0x544,   /* 1 once the entrance started */
    HUMOR_IDLE_TICKS  = 0x548,   /* frames spent in the idle action */
    HUMOR_LEAN        = 0x998,   /* f32 lean, clamped 0..1 */
    FIG_ROT           = 0x184,   /* figure rotation (3 angles) */
};
#define HUMOR_RESOURCE_READY G_HUMOR_RESOURCE_READY   /* resource word tested for the entrance */
#define HUMOR_STEP_INIT   SMALL_DATA(-0x46C4)      /* s8: footstep frame initialised */
#define HUMOR_STEP_FRAME  SMALL_DATA(-0x46C8)      /* f32 26.0: frame the footstep SE plays on */
#define POOL_LEAN_STEP_45B0 CONST_POOL(-0x45B0)    /* f32 0.05: lean change per frame */
#define POOL_LEAN_MAX_45AC  CONST_POOL(-0x45AC)    /* f32 1.0 */
#define POOL_LEAN_MIN_45A8  CONST_POOL(-0x45A8)    /* f32 0.0 */
#define POOL_STEP_45A4      CONST_POOL(-0x45A4)    /* f32 26.0 */
/* PSO3_TCFigureHumor_MotionTick (80200B44, 152 instructions). r3 humanoid figure.
 * Start the pending entrance (+0x540, once the 0x3B28 resource is ready: run the init table, set
 * the field player's bits and action 9), mirror the player's facing (+0x210) and lean +0x998
 * (stepped by r2-0x45B0 within r2-0x45A8..-0x45AC), and while the figure owns its player copy
 * position/flags, update it (virtual +0x100), drive the action-9 idle and play the footstep SE. */
void port_TCFigureHumor_MotionTick(CPUState* ctx) {
    const u32 figure = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 player = guest_call(ctx, FN7_BY_SLOT, g_u32(ctx, figure + HUMOR_PLAYER_SLOT));
    /* start the pending entrance once its resource is ready */
    const u32 pending = g_u32(ctx, figure + HUMOR_PENDING);
    if (pending && guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, HUMOR_RESOURCE_READY), pending)) {
        g_w32(ctx, figure + HUMOR_PENDING, 0);
        g_w32(ctx, figure + HUMOR_ENTERED, 1);
        guest_call(ctx, PSO3_InitTable_RunForward_Thunk, 0);
        const u32 field = guest_call(ctx, FN7_BY_SLOT, g_u32(ctx, figure + HUMOR_PLAYER_SLOT));
        if (field) {
            guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, field);
            guest_call(ctx, PSO3_Bits32_SetViaThunk13, ctx->gpr[3], (u32)(s32)(s16)g_u32(ctx, figure + HUMOR_BITS));   /* Bits32_SetViaThunk13 */
            guest_call(ctx, FN7_DO_ACTION, field, 9, 0);
        }
    }
    /* mirror the player facing and ease the lean toward 1 or 0 */
    if (player) {
        guest_call(ctx, PSO3_Object_GetNestedFloat10, player);                             /* PSO3_Object_GetNestedFloat10 -> f1 */
        g_w16(ctx, figure + HUMOR_FACING, fctiwz_store107(ctx, 0, ctx->fpr[1], sp + 8));
        const double step = g_f32(ctx, POOL_LEAN_STEP_45B0);
        if (!guest_call(ctx, PSO3_TCFigureHumor_GetFlags100, figure)) {                      /* GetFlags100 */
            set_fpr(ctx, 1, g_f32(ctx, figure + HUMOR_LEAN));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - step));
        } else {
            set_fpr(ctx, 1, g_f32(ctx, figure + HUMOR_LEAN));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + step));
        }
        write_f32(ctx, figure + HUMOR_LEAN, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, figure + HUMOR_LEAN));
        set_fpr(ctx, 0, g_f32(ctx, POOL_LEAN_MAX_45AC));
        if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, figure + HUMOR_LEAN, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, figure + HUMOR_LEAN));
        set_fpr(ctx, 0, g_f32(ctx, POOL_LEAN_MIN_45A8));
        if (ctx->fpr[1] < ctx->fpr[0]) write_f32(ctx, figure + HUMOR_LEAN, ctx->fpr[0]);
    }
    /* the figure owns the player: copy position and flags, update, drive the idle action */
    if (player && g_u32(ctx, figure + HUMOR_PLAYER_LINK) == player) {
        guest_call(ctx, PSO3_TObj_ClearMotionAndSetVolume, player);
        guest_call(ctx, PSO3_TCFigureHumor_CopyPositionTo, player, figure + FIG_ROT);             /* CopyPositionTo */
        guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, player, figure + FIG_POS);
        if (g_u32(ctx, figure + FIG_FLAGS) & 0x80000000u) guest_call(ctx, PSO3_Object_SetFlagB0_8003E9E8, player);   /* SetFlagB0 */
        else guest_call(ctx, PSO3_Object_ClearB0Bit0_8003D08C, player);                        /* ClearB0Bit0 */
        guest_call(ctx, virtual_method(ctx, figure, 0x100), figure, player);
        if ((s16)guest_call(ctx, PSO3_Object_GetSignedHalf326, player) == 9) {
            if ((s16)guest_call(ctx, PSO3_TCFigureHumor_GetCardId, player) != 4) {         /* GetCardId */
                guest_call(ctx, FN7_DO_ACTION, player, 9, 1);
                g_w32(ctx, figure + HUMOR_IDLE_TICKS, 0);
            } else {
                const u32 idle = g_u32(ctx, figure + HUMOR_IDLE_TICKS);
                g_w32(ctx, figure + HUMOR_IDLE_TICKS, idle + 1);
                ctx->gpr[3] = idle;
                if ((s32)idle > 0x1E) guest_call(ctx, FN7_DO_ACTION, player, 1, 0);
            }
        }
        /* footstep SE when the walk motion crosses its frame */
        const s32 walk = (s16)guest_call(ctx, PSO3_TObjPlayer_Controller_Vf6C, player);
        if ((s16)guest_call(ctx, PSO3_Object_GetSignedHalfB8_80079598, player) == walk) {
            if (g_s8(ctx, HUMOR_STEP_INIT) == 0) {
                set_fpr(ctx, 0, g_f32(ctx, POOL_STEP_45A4));
                g_w8(ctx, HUMOR_STEP_INIT, 1);
                write_f32(ctx, HUMOR_STEP_FRAME, ctx->fpr[0]);
            }
            set_fpr(ctx, 1, g_f32(ctx, HUMOR_STEP_FRAME));
            if (guest_call(ctx, PSO3_TObjMotion_FrameCrossed, player))
                guest_call(ctx, PSO3_TCFigureCreatureBase_PlaySeAtPos, figure, 0x40008A14u, 0);     /* PlaySeAtPos */
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* player object fields used by ApplyAction */
enum {
    PLAYER_MOTION      = 0xB8,    /* s16 current input motion */
    PLAYER_MOVE_SPEED  = 0x7CC,   /* float read through GetFloatAt4 */
    PLAYER_ACTION_TIMER = 0xDB8,  /* frames the action lasts (-1 = until reset) */
    PLAYER_VF_ELEMENT  = 0x24,    /* virtual method: element of the player's card */
};
#define POOL_KNOCKDOWN_4760 CONST_POOL(-0x4760)   /* f32 0.6: knock-down speed scale */
/* PSO3_TCFigureHumor_ApplyAction (801F4644, 160 instructions). r3 player, r4 action 0..15.
 * Set the action's motion: input motions (kinds 1/2/10/4/8 via GetInputByDeviceKind into +0xB8)
 * at frame speed, move motions (controller 44/48/4C scaled by the move speed), hit reactions with
 * element particles (68/60) and the knock-down (6C at r2-0x4760); +0xDB8 is the action timer.
 * Returns 0. (The original keeps a float in f31; the caller's f31 is untouched.) */
void port_TCFigureHumor_ApplyAction(CPUState* ctx) {
    const u32 player = ctx->gpr[3], action = ctx->gpr[4];
    #define FN7_INPUT_KIND PSO3_TObjPlayer_GetInputByDeviceKind   /* PSO3_TObjPlayer_GetInputByDeviceKind(player, kind) */
    #define FN7_FRAME_SPEED PSO3_TObjPlayer_GetMotionFrameSpeed  /* PSO3_TObjPlayer_GetMotionFrameSpeed -> f1 */
    #define FN7_SET_C8      PSO3_Object_SetFloatC8  /* PSO3_Object_SetFloatC8(obj, f1) */
    #define FN7_SET_MOTION  PSO3_TObjMotion_SetMotionImmediate_Thunk  /* PSO3_TObjMotion_SetMotionImmediate_Thunk(player, motion) */
    const u32 table = 0x8046E198u, hi = 0x80470000u;
    /* action -> input device kind (-1: not an input motion) */
    static const s8 input_kind[16] = { -1, 1, 2, -1, 4, -1, -1, -1, 8, -1, 10, -1, -1, -1, -1, -1 };
    /* input motions: take the input into +0xB8 and play it at frame speed */
    if (action <= 15 && input_kind[action] >= 0) {
        ctx->gpr[5] = hi;
        g_w16(ctx, player + PLAYER_MOTION, guest_call(ctx, FN7_INPUT_KIND, player, (u32)input_kind[action]));
        guest_call(ctx, FN7_FRAME_SPEED, player);
        guest_call(ctx, FN7_SET_C8, player);
        if (action == 10) g_w32(ctx, player + PLAYER_ACTION_TIMER, 0x1E);
    /* move motions 5/6/7 (controller 44/48/4C), scaled by the move speed */
    } else if (action == 5 || action == 6 || action == 7) {
        static const u32 move_motion[3] = { PSO3_TObjPlayer_Controller_Vf44, PSO3_TObjPlayer_Controller_Vf48, PSO3_TObjPlayer_Controller_Vf4C };   /* Vf44/48/4C */
        const u32 motion = guest_call(ctx, move_motion[action - 5], player, table, hi);
        guest_call(ctx, FN7_SET_MOTION, player, motion);
        guest_call(ctx, PSO3_TObjPlayer_GetFloatAt4, player + PLAYER_MOVE_SPEED);                     /* PSO3_TObjPlayer_GetFloatAt4 -> f1 */
        const double scale = ctx->fpr[1];
        guest_call(ctx, FN7_FRAME_SPEED, player);
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * scale));
        guest_call(ctx, PSO3_TObjPlayer_ApplyMoveSpeedModifier, player);                             /* ApplyMoveSpeedModifier(f1) */
        g_w32(ctx, player + PLAYER_ACTION_TIMER, 0x0F);
    /* hit reactions 13/14: element particle, then the reaction motion */
    } else if (action == 13 || action == 14) {
        const u32 element = guest_call(ctx, virtual_method(ctx, player, PLAYER_VF_ELEMENT), player, table, hi);
        guest_call(ctx, PSO3_TObjEnemyBase_SpawnElementHitParticle, player, element);                    /* SpawnElementHitParticle */
        g_w32(ctx, player + PLAYER_ACTION_TIMER, action == 13 ? 0x0A : 0x1E);
        const u32 motion = guest_call(ctx, action == 13 ? PSO3_TObjPlayer_Controller_Vf68 : PSO3_TObjPlayer_Controller_Vf60, player);   /* Vf68 / Vf60 */
        guest_call(ctx, FN7_SET_MOTION, player, motion);
        guest_call(ctx, FN7_FRAME_SPEED, player);
        guest_call(ctx, FN7_SET_C8, player);
    /* 15: knock-down, lasts until reset */
    } else if (action == 15) {
        g_w32(ctx, player + PLAYER_ACTION_TIMER, 0xFFFFFFFFu);
        const u32 motion = guest_call(ctx, PSO3_TObjPlayer_Controller_Vf6C, player, table, hi);   /* Vf6C */
        guest_call(ctx, FN7_SET_MOTION, player, motion);
        guest_call(ctx, FN7_FRAME_SPEED, player);
        set_fpr(ctx, 0, g_f32(ctx, POOL_KNOCKDOWN_4760));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
        guest_call(ctx, FN7_SET_C8, player);
    }
    ctx->gpr[3] = 0;
}

/* ===================================================================================== */
/* Map list loader and the cyber map display                                              */
/* ===================================================================================== */

/* TMapListLoader fields (more in the MAPS_* defines below) */
enum {
    MAPS_RECORDS    = 0x5C,   /* -> count * MAP_RECORD bytes of map records */
    MAPS_SLOTS_A    = 0x70,   /* u32[2]: table slots */
    MAPS_SLOTS_B    = 0x78,   /* u32[2]: table entries */
};
#define MAPS_TABLE        G_MAPS_TABLE   /* memory-card map list table */
#define MAPS_BUILTIN_NAMES G_MAPS_BUILTIN_NAMES  /* u32[3]: ids of the three built-in maps */
/* PSO3_TMapListLoader_UpdateDownloadedMaps (802BC500, 156 instructions). r3 map list loader.
 * State machine (+0x64, table 0x80480950): read the memory-card map list (+0x58: count +0x68,
 * slots +0x70/+0x78) into 0x5A18-byte records (+0x5C, one per map), or (state 4) decompress the
 * three built-in maps 0x80420D78 through a stack TCardMapData; then copy/ask and finish (6..8). */
void port_TMapListLoader_UpdateDownloadedMaps(CPUState* ctx) {
    const u32 loader = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x5A80);
    #define MAPS_CARD     0x58
    #define MAPS_STATE    0x64
    #define MAPS_COUNT    0x68
    #define MAPS_INDEX    0x6C
    #define MAP_RECORD    0x5A18u
    const u32 state = g_u32(ctx, loader + MAPS_STATE);
    switch (state <= 7 ? state : 0) {
    /* 1: wait for the card read, take the map count and slot tables, allocate the records */
    case 1:
        if (!guest_call(ctx, PSO3_Object_Check1cIs3, g_u32(ctx, loader + MAPS_CARD), MAPS_TABLE)) break;
        g_w32(ctx, loader + MAPS_COUNT, guest_call(ctx, PSO3_Object_Get20, g_u32(ctx, loader + MAPS_CARD)));
        g_w32(ctx, loader + MAPS_INDEX, 0);
        for (u32 i = 0; i < 2; i++)
            g_w32(ctx, loader + MAPS_SLOTS_A + i * 4, guest_call(ctx, PSO3_Table_GetSlotOrAny, g_u32(ctx, loader + MAPS_CARD), i));   /* Table_GetSlotOrAny */
        for (u32 i = 0; i < 2; i++)
            g_w32(ctx, loader + MAPS_SLOTS_B + i * 4, guest_call(ctx, PSO3_Object_GetAtF58, g_u32(ctx, loader + MAPS_CARD), i));
        if (g_s32(ctx, loader + MAPS_COUNT) <= 0) g_w32(ctx, loader + MAPS_STATE, 6);
        else {
            g_w32(ctx, loader + MAPS_RECORDS, guest_call(ctx, PSO3_SysAlloc2_8002C6BC, g_u32(ctx, loader + MAPS_COUNT) * MAP_RECORD));
            g_w32(ctx, loader + MAPS_STATE, 2);
        }
        break;
    /* 2: load the next map from the memory card into its record */
    case 2: {
        const u32 index = g_u32(ctx, loader + MAPS_INDEX);
        if ((s32)index >= g_s32(ctx, loader + MAPS_COUNT)) { g_w32(ctx, loader + MAPS_STATE, 5); break; }
        const u32 entry = guest_call(ctx, PSO3_Table_GetEntry28, g_u32(ctx, loader + MAPS_CARD), index);
        guest_call(ctx, PSO3_TCardMapDataDL_LoadFromMemCard, g_u32(ctx, loader + MAPS_CARD), entry,
                   g_u32(ctx, loader + MAPS_RECORDS) + g_u32(ctx, loader + MAPS_INDEX) * MAP_RECORD);   /* LoadFromMemCard */
        g_w32(ctx, loader + MAPS_STATE, 3);
        break;
    }
    /* 3: wait for that load, then step to the next map */
    case 3:
        if (!guest_call(ctx, PSO3_Object_Check1cIs3, g_u32(ctx, loader + MAPS_CARD), MAPS_TABLE)) break;
        g_w32(ctx, loader + MAPS_INDEX, g_u32(ctx, loader + MAPS_INDEX) + 1);
        g_w32(ctx, loader + MAPS_STATE, 2);
        break;
    /* 4: no card maps: decompress the three built-in maps into the records */
    case 4: {
        const u32 names = sp + 8, data = sp + 0x14;   /* built-in map ids / TCardMapData */
        const u32 n0 = g_u32(ctx, MAPS_BUILTIN_NAMES), n1 = g_u32(ctx, MAPS_BUILTIN_NAMES + 4), n2 = g_u32(ctx, MAPS_BUILTIN_NAMES + 8);
        g_w32(ctx, names, n0);
        g_w32(ctx, loader + MAPS_COUNT, 3);
        g_w32(ctx, names + 4, n1);
        g_w32(ctx, names + 8, n2);
        g_w32(ctx, loader + MAPS_RECORDS, guest_call(ctx, PSO3_SysAlloc2_8002C6BC, g_u32(ctx, loader + MAPS_COUNT) * MAP_RECORD, n2, n0));
        u32 out = g_u32(ctx, loader + MAPS_RECORDS);
        guest_call(ctx, PSO3_TCardMapData_Ctor, data, loader);
        for (s32 i = 0; i < g_s32(ctx, loader + MAPS_COUNT); i++) {
            guest_call(ctx, PSO3_TCardMapData_LoadAndDecompress, data, g_u32(ctx, names + (u32)i * 4), 1);   /* LoadAndDecompress */
            guest_call(ctx, SDK_memmove, out, data, MAP_RECORD);
            out += MAP_RECORD;
        }
        g_w32(ctx, loader + MAPS_STATE, 5);
        guest_call(ctx, PSO3_TCardMapData_Dtor, data, 0xFFFFFFFFu);
        break;
    }
    /* 5: copy the table buffer */
    case 5:
        guest_call(ctx, PSO3_Buffer_AllocCopy, loader, MAPS_TABLE);
        g_w32(ctx, loader + MAPS_STATE, 6);
        break;
    /* 6: ask (message window) when slot 2 exists, else finish */
    case 6:
        if (guest_call(ctx, PSO3_Table_Get70SlotOrAny, loader, 2)) {
            guest_call(ctx, PSO3_TWindowMessage_ShowAndWaitClose, loader, 0);                      /* ShowAndWaitClose */
            g_w32(ctx, loader + MAPS_STATE, 7);
        } else g_w32(ctx, loader + MAPS_STATE, 8);
        break;
    /* 7: wait for the answer, then finish (8) */
    case 7:
        if (guest_call(ctx, PSO3_TWindowMessage_ShowAndWaitClose, loader, 1)) g_w32(ctx, loader + MAPS_STATE, 8);
        break;
    default:
        break;
    }
    port_frame_leave(ctx, 0x5A80);
}

/* cyber map display */
enum {
    CYBERDISP_OVERLAY   = 0x1C,   /* -> unlit overlay object (0 = none) */
    GAME_MAP_WIDTH      = 8,      /* s8 in G_GAME_STATE: map columns */
    GAME_MAP_DEPTH      = 9,      /* s8 in G_GAME_STATE: map rows */
    DEMO_PLAYER_COUNT   = 0x110,  /* s8 in the live card demo record: number of players */
    BOARD_VTABLE        = 0x0C,   /* board: vtable pointer */
    BOARD_VF_CELL_FLOOR = 0x28,   /* board virtual method: floor height of a cell (-> f1) */
    BOARD_VF_CELL_POS   = 0x2C,   /* board virtual method: cell to world position */
    CYBERMDL_TILE       = 0x08,   /* tile model */
    CYBERMDL_TILE_OVERLAY = 0x18, /* tile unlit overlay model */
    CYBERMDL_TILE_B     = 0x28,   /* tile second model */
    CYBERMDL_BLOCK      = 0x38,   /* block model */
    CYBERMDL_BLOCK_OVERLAY = 0x48, /* block unlit overlay model */
};
#define CYBER_TEXLIST G_CYBER_TEXLIST   /* board texture list */
#define POOL_ZERO_3AC0 CONST_POOL(-0x3AC0)  /* f32 0.0: cell height */
/* PSO3_TCMap_CyberDisp_Render (80297278, 157 instructions). r3 cyber map display.
 * Draw the board (r13-0x4214 textures, models from r13-0x4218 +0x430) cell by cell for the map
 * size at 0x804EBF68: block cells (kind 0x50) and floor tiles (kinds 0x10..0x40, or kind 0 cells
 * that are board squares) with the shadow pass for <= 3 players and the unlit overlay (+0x1C).
 * (The original keeps two constants in f30/f31; the caller's values stay intact.) */
void port_TCMap_CyberDisp_Render(CPUState* ctx) {
    const u32 disp = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x80), cell = sp + STK_CELL_POS, pos = sp + STK_SCREEN_POS;
    const u32 board = guest_call(ctx, PSO3_Battle_GetGlobal4900, 0xFFFFFFFFu);
    if (!board) { port_frame_leave(ctx, 0x80); return; }
    #define FN7_DRAW_OBJECT PSO3_Nj_DrawObject_80389B50   /* PSO3_Nj_DrawObject(object) */
    #define FN7_UNLIT       PSO3_TCMap_CyberDisp_DrawObjectUnlit   /* PSO3_TCMap_CyberDisp_DrawObjectUnlit(disp, object, x, y) */
    #define CYBER_MODELS    (g_u32(ctx, g_u32(ctx, G_MAP_CYBER_BML_OBJ) + 0x430))
    guest_call(ctx, PSO3_Render_CullBackOn_8009EC04);
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, CYBER_TEXLIST));
    /* every map cell: translate to its board position, then draw its block or floor tile */
    const u32 map = G_GAME_STATE, players = G_LIVE_TCARD_DEMO_RECORD;
    const double bias = read_f64(ctx, G_CYBER_DISP_INT_TO_DOUBLE_BIAS), height = g_f32(ctx, POOL_ZERO_3AC0);
    const s32 width = g_s8(ctx, map + GAME_MAP_WIDTH), depth = g_s8(ctx, map + GAME_MAP_DEPTH);
    for (s32 x = 0; x < width; x++) {
        for (s32 y = 0; y < depth; y++) {
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + STK_MAGIC_A, (u32)x ^ 0x80000000u) - bias));
            set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + STK_MAGIC_B, (u32)y ^ 0x80000000u) - bias));
            write_f32(ctx, cell, ctx->fpr[1]); write_f32(ctx, cell + 4, height); write_f32(ctx, cell + 8, ctx->fpr[0]);
            guest_call(ctx, g_u32(ctx, g_u32(ctx, board + BOARD_VTABLE) + BOARD_VF_CELL_POS), board, pos, cell, 0, 0);
            guest_call(ctx, PSO3_Nj_Translate_80388288, pos);
            const u32 kind = guest_call(ctx, PSO3_Object_GetByteAt, MAP_CELL_KINDS, (u32)x, (u32)y) & 0xF0;
            int floor = kind == 0x10 || kind == 0x20 || kind == 0x30 || kind == 0x40;
            /* kind 0x50: a block; kinds 0x10..0x40 and board-square cells: a floor tile (with the shadow pass for <= 3 players) */
            if (kind == 0x50) {
                guest_call(ctx, FN7_DRAW_OBJECT, g_u32(ctx, CYBER_MODELS + CYBERMDL_BLOCK));
                const u32 overlay = g_u32(ctx, disp + CYBERDISP_OVERLAY);
                ctx->gpr[3] = overlay;
                if (overlay) guest_call(ctx, FN7_UNLIT, overlay, g_u32(ctx, CYBER_MODELS + CYBERMDL_BLOCK_OVERLAY), (u32)x, (u32)y);
            } else if (kind == 0) {
                floor = (s8)guest_call(ctx, PSO3_Board_GetSquareType, G_GAME_BOARD_DIMS, (u32)x, (u32)y) != 0;
            }
            if (floor) {
                const u32 tile = g_u32(ctx, CYBER_MODELS + CYBERMDL_TILE);
                if (g_s8(ctx, players + DEMO_PLAYER_COUNT) <= 3) {
                    guest_call(ctx, PSO3_Shadow_SetupLightMatrixAndTev, pos, 0, 0x80);
                    guest_call(ctx, PSO3_Nj_SetTexListAndLoadTexNum2);                         /* SetTexListAndLoadTexNum2 */
                }
                guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, CYBER_TEXLIST));
                guest_call(ctx, FN7_DRAW_OBJECT, tile);
                if (g_s8(ctx, players + DEMO_PLAYER_COUNT) <= 3) guest_call(ctx, PSO3_Nj_ResetStateIfBit18, 0x80);
                guest_call(ctx, FN7_DRAW_OBJECT, g_u32(ctx, CYBER_MODELS + CYBERMDL_TILE_B));
                const u32 overlay = g_u32(ctx, disp + CYBERDISP_OVERLAY);
                ctx->gpr[3] = overlay;
                if (overlay) guest_call(ctx, FN7_UNLIT, overlay, g_u32(ctx, CYBER_MODELS + CYBERMDL_TILE_OVERLAY), (u32)x, (u32)y);
            }
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        }
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_Render_CullOff_8009EBBC);
    port_frame_leave(ctx, 0x80);
}

/* ===================================================================================== */
/* Stage textures, file-select layout                                                     */
/* ===================================================================================== */

/* textured stage prop */
enum {
    STAGETEX_PART0     = 0x10,   /* first textured part */
    STAGETEX_PART1     = 0x14,   /* second textured part (scene 0x0D only) */
    STAGETEX_PARTS     = 0x2C,   /* five more parts, stride 0x1C */
    STAGETEX_SWARM     = 0xB8,   /* -> particle swarm */
    STAGETEX_BOSS_DONE = 0xBC,   /* 1 once the boss counter effect was created */
    BOSS_CARD_29C = 0x29C, BOSS_CARD_29D = 0x29D, BOSS_CARD_29E = 0x29E,
};
enum { STK_PART_LIST_D = 0x08, STK_PART_LIST = 0x24 };   /* part pointer list (scene 0x0D / others) */
/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element of the layer */
};

/* PSO3_StageComp_StageTex_Update (802BDAE8, 164 instructions). r3 textured stage prop.
 * Once (+0xBC), when a player holds one of the boss cards 0x29C..0x29E, create the boss
 * counter effect for it (0x320 frames, SE 0x40049411/12). Then update the six textured parts,
 * the particle swarm (6 parts, or 7 in scene 0x0D) and play the three keyed ambience SEs. */
void port_StageComp_StageTex_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    if (g_u32(ctx, self + STAGETEX_BOSS_DONE) == 0 && guest_call(ctx, PSO3_ObjRef_GetA8, self)) {
        /* once: a player holds a boss card -> boss counter effect */
        u32 se = 0, frames = 0, holders = 0;
        s32 offset = 0;
        for (u32 i = 0; i < 4; i++) {
            const u32 sub = guest_call(ctx, PSO3_Battle_GetPlayerSub8C, (u32)(s32)(s16)i);
            if (!sub) continue;
            const s32 card = (s16)guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, (u32)g_s16(ctx, sub));
            if (card == -1) continue;
            holders++;
            if (card == BOSS_CARD_29D) { se = 0x40049412u; frames = 0xB4; offset = -0x8C; }
            else if (card == BOSS_CARD_29C) { se = 0x40049412u; frames = 0xAB; offset = -0x8B; }
            else if (card == BOSS_CARD_29E) { se = 0x40049411u; frames = 0x122; offset = -0x136; }
        }
        if (holders) {
            if (offset) {
                guest_call(ctx, PSO3_ObjRef_GetA8, self);
                const u32 host = guest_call(ctx, PSO3_Object_Get66e0, ctx->gpr[3]);
                if (host) guest_call(ctx, PSO3_TCFigureEffectRBoss_Create, host, 0x320, (u32)offset, frames, se);   /* TCFigureEffectRBoss_Create */
            }
            g_w32(ctx, self + STAGETEX_BOSS_DONE, 1);
        }
    }
    /* update the parts and the particle swarm */
    const int scene_d = guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) == 0x0D;
    const u32 list = scene_d ? sp + STK_PART_LIST_D : sp + STK_PART_LIST;
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + STAGETEX_PART0) + 0x0C), self + STAGETEX_PART0);
    g_w32(ctx, list, self + STAGETEX_PART0);
    if (scene_d) g_w32(ctx, list + 4, self + STAGETEX_PART1);
    const u32 first = scene_d ? 8 : 4;
    for (u32 i = 0; i < 5; i++) {
        const u32 part = self + STAGETEX_PARTS + i * 0x1C;
        guest_call(ctx, g_u32(ctx, g_u32(ctx, part) + 0x0C), part);
        g_w32(ctx, list + first + i * 4, part);
    }
    guest_call(ctx, PSO3_ParticleSwarm_Update, g_u32(ctx, self + STAGETEX_SWARM), list, scene_d ? 7 : 6);
    /* the three keyed ambience SEs */
    static const u32 ambience[3] = { 0x40048F00u, 0x40048F02u, 0x40048F03u };
    for (unsigned i = 0; i < 3; i++) {
        const u32 owner = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);
        guest_call(ctx, PSO3_SE_PlayKeyed_80130424, ambience[i], owner, 0, 0, 0);
    }
    port_frame_leave(ctx, 0x60);
}

/* layout element of a TAeLayer field (its +0x1C element block, or 0 without a layer) */
static u32 layer_elem107(CPUState* ctx, u32 field) {
    const u32 layer = g_u32(ctx, field);
    return layer ? layer + AELAYER_ELEM : 0;
}

/* TCCAdAeSinglePlyFileSelect fields */
enum {
    FSEL_MODE         = 0x34,    /* layout mode (1 = narrow) */
    FSEL_PARENT       = 0x60,    /* parent the layers are created in */
    FSEL_LAYER_C7     = 0x64,
    FSEL_LAYER_C5     = 0x68,    /* preview layer (draw callback) */
    FSEL_LAYER_63     = 0x6C,    /* label layer */
    FSEL_FRAME_LAYER  = 0x78,    /* slot frame layer */
    FSEL_SELECTED     = 0x18C,   /* selected slot */
    FSEL_CLASS        = 0x1C0,   /* u8 class 0..9 (-1 = none) */
    FSEL_BOX_AD       = 0x1C4,
    FSEL_BOX_AE       = 0x1D4,
    FSEL_BOX_B0       = 0x1E4,   /* optional */
    FSEL_BOX_AF       = 0x1F4,   /* optional */
};
#define FSEL_CLASS_TEXTS G_PLYSTAT_CLASS_TABLE   /* u32[10] text ids per class */
#define FSEL_SLOT_FRAMES G_SAVESLOT_ELEM_IDS   /* u32[4] frame kind per slot */
/* PSO3_TCCAdAeSinglePlyFileSelect_BuildLayout_Narrow (802DCB98, 165 instructions). r3 file
 * select layout in mode 1. Recreate its three layers (0xC7, 0xC5, 0x63), fill the labels (texts
 * 0x26/3, 7, 2), the name/guild boxes (+0x1D4, +0x1C4, optional +0x1E4/+0x1F4), slot texts, the
 * class text (0..9 from 0x80423AE8), the preview draw callback 0x802DD248, the selected slot and
 * the four slot frames (kinds from 0x80423AB8) for used save slots. */
void port_TCCAdAeSinglePlyFileSelect_BuildLayout_Narrow(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + FSEL_MODE) != 1) return;
    #define FN7_LAYER_CREATE PSO3_TAeLayer_Create   /* PSO3_TAeLayer_Create(parent, id, depth) */
    #define FN7_TEXT_BOXED   PSO3_LayoutElem_SetTextBoxed_80224D64   /* PSO3_LayoutElem_SetTextBoxed(elem, id, text) */
    /* recreate the three layers */
    drop_field107(ctx, self + FSEL_LAYER_C7, FN7_MARK_DELETE);
    drop_field107(ctx, self + FSEL_LAYER_C5, FN7_MARK_DELETE);
    drop_field107(ctx, self + FSEL_LAYER_63, FN7_MARK_DELETE);
    g_w32(ctx, self + FSEL_LAYER_C7, guest_call(ctx, FN7_LAYER_CREATE, g_u32(ctx, self + FSEL_PARENT), 0xC7, 0x10));
    g_w32(ctx, self + FSEL_LAYER_C5, guest_call(ctx, FN7_LAYER_CREATE, g_u32(ctx, self + FSEL_PARENT), 0xC5, 0x10));
    g_w32(ctx, self + FSEL_LAYER_63, guest_call(ctx, FN7_LAYER_CREATE, g_u32(ctx, self + FSEL_PARENT), 0x63, 0x10));
    if (guest_call(ctx, PSO3_TCCAdAeSinglePlyFileSelect_AreLayersMissing, self)) return;                        /* AreLayersMissing */
    /* right-aligned labels, then the name/guild boxes and slot texts */
    static const u8 labels[3][2] = { { 0xB5, 3 }, { 0xB6, 7 }, { 0xB7, 2 } };
    for (unsigned i = 0; i < 3; i++) {
        const u32 elem = layer_elem107(ctx, self + FSEL_LAYER_63);
        const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, labels[i][1]);
        guest_call(ctx, PSO3_LayoutElem_SetTextRightAligned, elem, labels[i][0], text);            /* SetTextRightAligned */
    }
    guest_call(ctx, FN7_TEXT_BOXED, layer_elem107(ctx, self + FSEL_LAYER_63), 0xAE, self + FSEL_BOX_AE);
    guest_call(ctx, FN7_TEXT_BOXED, layer_elem107(ctx, self + FSEL_LAYER_63), 0xAD, self + FSEL_BOX_AD);
    if (g_u32(ctx, self + FSEL_BOX_B0)) guest_call(ctx, FN7_TEXT_BOXED, layer_elem107(ctx, self + FSEL_LAYER_63), 0xB0, self + FSEL_BOX_B0);
    if (g_u32(ctx, self + FSEL_BOX_AF)) guest_call(ctx, FN7_TEXT_BOXED, layer_elem107(ctx, self + FSEL_LAYER_63), 0xAF, self + FSEL_BOX_AF);
    guest_call(ctx, PSO3_TCCAdAeSinglePlyFileSelect_RefreshSlotTexts, self);                                    /* RefreshSlotTexts */
    /* class text, preview draw callback, selected slot */
    const u32 cls = g_u8(ctx, self + FSEL_CLASS);
    ctx->gpr[3] = cls;
    if ((s8)cls >= 0 && (s8)cls < 10)
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + FSEL_LAYER_63) + AELAYER_ELEM, 0xAC, g_u32(ctx, FSEL_CLASS_TEXTS + (u32)(s8)cls * 4));   /* SetTextByIndex */
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, g_u32(ctx, self + FSEL_LAYER_C5) + AELAYER_ELEM, 0xC5, PSO3_TMenuCharModel_DrawAtCopiedPosAlt_Thunk, 0);
    guest_call(ctx, PSO3_LayoutElem_ClearAndSetKind4, self, g_u32(ctx, self + FSEL_SELECTED));          /* ClearAndSetKind4 */
    /* a frame for every used save slot */
    for (u32 i = 0; i < 4; i++) {
        if (!guest_call(ctx, PSO3_SaveSlot_GetCharInfo_ThunkA, i)) continue;
        const u32 frame = layer_elem107(ctx, self + FSEL_FRAME_LAYER);
        guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + FSEL_LAYER_63) + AELAYER_ELEM, g_u32(ctx, FSEL_SLOT_FRAMES + i * 4), frame, 0);   /* SetKind4 */
    }
}

/* fnmadds: -(a*c+b) rounded once to single */
static void fnmadds_to_fpr(CPUState* ctx, unsigned out, double a, double c, double b) {
    double value;
    if (ppc_fma(ctx, a, c, b, true, false, true, &value)) set_fpr(ctx, out, value);
}


/* prop node tree */
enum {
    PROP_NODE_COUNT = 0x10,   /* nodes drawn so far */
    NODE_MODEL      = 0x04,   /* -> model */
    NODE_POS        = 0x08,   /* vec3 translation */
    NODE_ROT        = 0x14,   /* rotation */
    NODE_SCALE      = 0x20,   /* vec3 scale */
    NODE_CHILD      = 0x2C,   /* first child */
    NODE_NEXT       = 0x30,   /* next sibling */
    MODEL_CENTER    = 0x14,   /* model bounding sphere centre */
    MODEL_RADIUS    = 0x20,   /* model bounding sphere radius */
    STK_NODE_CENTER = 0x18, STK_NODE_MATERIAL = 0x08, STK_NODE_STATE = 0x24,
};
#define POOL_ZERO_2AF0  CONST_POOL(-0x2AF0)   /* f32 0.0 */
#define POOL_TEN_2AEC   CONST_POOL(-0x2AEC)   /* f32 10.0 */
#define POOL_FADE_MIN_2AE8 CONST_POOL(-0x2AE8) /* f32 0.9: fade ratio floor */
#define POOL_FIVE_2AE4  CONST_POOL(-0x2AE4)   /* f32 5.0 */
#define POOL_ONE_2AE0   CONST_POOL(-0x2AE0)   /* f32 1.0 */
/* PSO3_StageComp_Prop_80315fbc_DrawNodeTree (80315B20, 177 instructions). r3 prop, r4 node,
 * r5 alternate node tree, r6 flags (bit0 cull, bit1 skip fade pass, bit2 effect textures), r7 shadow
 * tree, f1 scale, f2 near distance. Walk the sibling chain: transform, and draw each node's model
 * normally, or - when its bounding sphere crosses the near plane - as a faded constant-material
 * pass (alpha from distance / radius, clamped at r2-0x2AE8) using the alternate/shadow models;
 * count nodes in +0x10 and recurse into children. (The original keeps f1/f2 and two constants in
 * f28-f31; the caller's values stay intact.) */
void port_StageComp_Prop_80315fbc_DrawNodeTree(CPUState* ctx) {
    const u32 prop = ctx->gpr[3], flags = ctx->gpr[6];
    u32 node = ctx->gpr[4], alt = ctx->gpr[5], shadow = ctx->gpr[7];
    const double scale = ctx->fpr[1], near_ = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0xB0), center = sp + STK_NODE_CENTER, material = sp + STK_NODE_MATERIAL, save = sp + STK_NODE_STATE;
    const double zero = g_f32(ctx, POOL_ZERO_2AF0);
    const u32 effects = flags & 4, no_fade = flags & 2, cull = flags & 1;
    /* walk the sibling chain: transform, draw (faded when the bounding sphere crosses the near plane), count, recurse */
    while (node) {
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_Translate_80388288, node + NODE_POS);
        guest_call(ctx, PSO3_Nj_RotateXYZ_80388080, node + NODE_ROT, 0);
        guest_call(ctx, PSO3_Nj_ScaleV_80388228, node + NODE_SCALE);
        const u32 model = g_u32(ctx, node + NODE_MODEL);
        double radius = model ? round_to_single(g_f32(ctx, model + MODEL_RADIUS) * scale) : g_f32(ctx, POOL_ZERO_2AF0);
        write_f32(ctx, center + 8, zero); write_f32(ctx, center + 4, zero); write_f32(ctx, center, zero);
        if (g_u32(ctx, node + NODE_MODEL)) guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, g_u32(ctx, node + NODE_MODEL) + MODEL_CENTER, center);
        if (effects) guest_call(ctx, PSO3_EffSlot_DispatchAndSetTexList, prop);
        int drawn = 1;
        if (g_u32(ctx, node + NODE_MODEL)) {
            set_fpr(ctx, 1, g_f32(ctx, center + 8));
            if (ctx->fpr[1] < radius) {
                set_fpr(ctx, 0, g_f32(ctx, POOL_TEN_2AEC));
                fnmadds_to_fpr(ctx, 0, ctx->fpr[0], radius, near_);
                if (ctx->fpr[0] < ctx->fpr[1]) {
                    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, center);                 /* PSO3_Nj_Vec3_Length -> f1 */
                    int fade = 0;
                    if (ctx->fpr[1] < radius) {
                        set_fpr_ps0(ctx, 0, read_f64(ctx, G_F64_0_0001));
                        fade = radius > ctx->fpr[0];
                    }
                    if (fade) {
                        set_fpr(ctx, 2, round_to_single(ctx->fpr[1] / radius));
                        set_fpr(ctx, 0, g_f32(ctx, POOL_FADE_MIN_2AE8));
                        if (ctx->fpr[2] < ctx->fpr[0]) set_fpr_ps0(ctx, 2, ctx->fpr[0]);
                        set_fpr(ctx, 0, g_f32(ctx, POOL_ONE_2AE0));
                        set_fpr(ctx, 1, g_f32(ctx, POOL_FIVE_2AE4));
                        set_fpr(ctx, 0, round_to_single(ctx->fpr[2] - ctx->fpr[0]));
                        const double alpha = round_to_single(ctx->fpr[1] * ctx->fpr[0]);
                        guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, save);
                        if (shadow) {
                            const u32 state = g_u32(ctx, G_NJ_RENDER_MODE) | 0x8820u;
                            g_w32(ctx, G_NJ_RENDER_MODE, state);
                            g_w32(ctx, G_NJ_RENDER_MODE, state & 0xFFFFFDEFu);
                        } else {
                            g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | 0x20u);
                            guest_call(ctx, PSO3_Nj_SetConstantAttr_8038D51C, 0xFF00, 0x800);
                        }
                        guest_call(ctx, 0x80392B74u, 0x2500);
                        set_fpr(ctx, 0, zero);
                        write_f32(ctx, material, alpha);
                        write_f32(ctx, material + 4, zero); write_f32(ctx, material + 8, zero); write_f32(ctx, material + 12, zero);
                        if (!no_fade) {
                            if (cull) guest_call(ctx, PSO3_Render_CullBackOn_8009EC04);
                            guest_call(ctx, PSO3_Nj_SetConstantMaterial_8038D528, material);
                            if (shadow) guest_call(ctx, 0x80393AA4u, g_u32(ctx, shadow + NODE_MODEL));
                            if (alt) guest_call(ctx, PSO3_Nj_DrawModel_80389BF0, g_u32(ctx, alt + NODE_MODEL));
                            if (cull) guest_call(ctx, PSO3_Render_CullOff_8009EBBC);
                        }
                        guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, save, 0xFFFFFFFFu);
                        drawn = 0;
                    }
                    if (drawn) { guest_call(ctx, PSO3_Nj_DrawModel_80389BF0, g_u32(ctx, node + NODE_MODEL)); drawn = 0; }
                }
            }
        }
        (void)drawn;
        if (effects) guest_call(ctx, PSO3_Nj_SetTexListAndDisableIndirect, prop);                  /* SetTexListAndDisableIndirect */
        g_w32(ctx, prop + PROP_NODE_COUNT, g_u32(ctx, prop + PROP_NODE_COUNT) + 1);
        /* children, with the matching alternate / shadow children */
        const u32 child = g_u32(ctx, node + NODE_CHILD);
        if (child) {
            const u32 alt_child = alt ? g_u32(ctx, alt + NODE_CHILD) : 0;
            const u32 shadow_child = shadow ? g_u32(ctx, shadow + NODE_CHILD) : 0;
            set_fpr_ps0(ctx, 1, scale);
            set_fpr_ps0(ctx, 2, near_);
            guest_call(ctx, PSO3_StageComp_Prop_80315fbc_DrawNodeTree, prop, child, alt_child, flags, shadow_child);
        }
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        node = g_u32(ctx, node + NODE_NEXT);
        if (alt) alt = g_u32(ctx, alt + NODE_NEXT);
        if (shadow) shadow = g_u32(ctx, shadow + NODE_NEXT);
    }
    port_frame_leave(ctx, 0xB0);
}

/* more figure fields (TCFigureCreatureBase) */
enum {
    CARDSLOT_FIGURE  = 0x140,   /* card slot -> its figure */
    STK_COLI_REC     = 0x08,    /* zeroed scene record the collider is built from */
    STK_COLI_POS     = 0x14,    /* its position (copy of FIG_POS) */
};
#define POOL_ZERO_441C   G_F_OFFSET_XY   /* f32 0.0 */
#define POOL_NONE_43F0   G_POOL_NONE_43F0   /* f32 -500.0: "no value" marker */
#define FIG_COLORS_SET   G_FIG_COLORS_SET           /* colour table of a figure with card data */
#define FIG_COLORS_EMPTY G_FIG_COLORS_EMPTY           /* colour table of a figure without card data */
#define FIG_FIRST_CLAIM  G_FIG_FIRST_CLAIM   /* the first figure created claims this word */
/* PSO3_TCFigureCreatureBase_Ctor (80210BF8, 187 instructions). r3 figure, r4 card slot, r5 motion
 * owner. Figure motion base, equipment visual, owner link (card slot +0x140, replacing an older
 * figure), cleared positions and state, figure parameters (0x80474308), shared buffers, initial
 * placement (virtual +0xD0), the battle animation clip player (resource 0x0E), card colour table,
 * shared collision volume, the first-figure claim (r13-0x4518) and the card-set collider.
 * Returns self. */
void port_TCFigureCreatureBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4], motion_owner = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x60), base = 0x804730E8u;
    /* motion base, equipment visual and the other embedded sub-objects */
    guest_call(ctx, PSO3_TCFigureMotion_Ctor, self, motion_owner, motion_owner, 0x80470000u);
    g_w32(ctx, self + OBJ7_VTABLE, base + 0x13E8);
    guest_call(ctx, PSO3_TCFigureCreatureBase_EquipVisual_Init, self + FIG_EQUIP_VISUAL);                           /* EquipVisual_Init */
    guest_call(ctx, PSO3_Object_Clear20, self + FIG_NJ_STATE);
    guest_call(ctx, PSO3_Bits32_CtorViaThunk2, self + FIGURE_MARKER_STATE);
    guest_call(ctx, PSO3_Struct_InitTriple, self + FIGURE_MARKER_PARTICLE);
    /* link the card slot and the figure (an older figure of the slot is destroyed) */
    g_w32(ctx, self + FIG_CARD_SLOT, slot);
    const u32 old = g_u32(ctx, slot + CARDSLOT_FIGURE);
    if (old) guest_call(ctx, virtual_method(ctx, old, 8), old, 1);
    g_w32(ctx, slot + CARDSLOT_FIGURE, self);
    /* clear positions, flags and state */
    const double zero = g_f32(ctx, POOL_ZERO_441C);
    set_fpr(ctx, 0, zero);
    g_w32(ctx, self + FIG_DEF_FRAMES, 0);
    for (u32 i = 0; i < 3; i++) { write_f32(ctx, self + FIG_POS + i * 4, zero); g_w32(ctx, self + FIG_ROT + i * 4, 0); }
    for (u32 i = 0; i < 3; i++) write_f32(ctx, self + FIG_VELOCITY + i * 4, zero);
    g_w32(ctx, self + FIG_FLAGS, 0); g_w32(ctx, self + FIG_PATH_FRAME, 0); g_w32(ctx, self + FIG_ACTIVE, 0);
    guest_call(ctx, PSO3_TCFigureCreatureBase_CopyFigureParams, self + FIG_PARAMS, base + 0x1220);            /* CopyFigureParams */
    set_fpr(ctx, 0, zero);
    write_f32(ctx, self + FIG_WALK_SPEED, zero);
    g_w32(ctx, self + FIG_PATH_COMMAND, 0); g_w32(ctx, self + 0x1A8, 0xFFFFFFFFu); g_w32(ctx, self + FIG_MOTION_FLAGS, 0);
    g_w32(ctx, self + FIG_FRAME, 0); g_w32(ctx, self + FIG_PENDING_VF60, 0xFFFFFFFFu); g_w32(ctx, self + FIG_REC_INDEX, 0);
    g_w32(ctx, self + FIG_REC_LIST, 0); g_w32(ctx, self + 0x11C, 0xFFFFFFFFu);
    /* shared buffers, initial placement through virtual +0xD0 */
    guest_call(ctx, PSO3_TCFigureCreatureBase_SharedBuffers_AcquireAndInitAnim, self, 0);                                /* SharedBuffers_Acquire */
    guest_call(ctx, virtual_method(ctx, self, 0xD0), self, self + FIG_POS, self + FIG_ROT, 0);
    set_fpr(ctx, 0, zero);
    write_f32(ctx, self + FIG_HEIGHT_A, zero);
    g_w32(ctx, self + 0x1EC, 0); g_w32(ctx, self + FIG_COLOR, 0); g_w32(ctx, self + FIG_TINT_TARGET, 0xFFFFFFFFu);
    write_f32(ctx, self + FIG_CELL_FLOOR, zero);
    g_w32(ctx, self + FIG_BOARD_PENDING, 1);
    /* battle animation clip player */
    const u32 res = guest_call(ctx, PSO3_BattleRes_GetLazy_802255C4, 0x0E, 1, 0xFFFFFFFFu, 0);
    if (res) {
        u32 clip = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x88);
        if (clip) clip = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2_8024F838, clip, res, 2, 0, 1);   /* TAeAnimClipPlayer_Ctor2 */
        g_w32(ctx, self + FIG_LABEL, clip);
    }
    g_w32(ctx, self + FIG_YAW_B, 0);
    g_w32(ctx, self + FIG_APPEAR_TIMER, 0);
    for (u32 i = 0; i < 11; i++) g_w32(ctx, self + FIG_PARTICLE_SLOTS + i * 4, 0);
    g_w32(ctx, self + FIG_COUNTER, 0);
    /* colour table depends on whether the card data is empty */
    g_w32(ctx, self + FIG_COLORS, guest_call(ctx, PSO3_TCFigureCreatureBase_IsCardDataEmpty, self) ? FIG_COLORS_EMPTY : FIG_COLORS_SET);   /* IsCardDataEmpty */
    set_fpr(ctx, 1, zero);
    set_fpr(ctx, 0, g_f32(ctx, POOL_NONE_43F0));
    write_f32(ctx, self + FIG_TRAIL_ORIGIN + 8, zero); write_f32(ctx, self + FIG_TRAIL_ORIGIN, zero); write_f32(ctx, self + FIG_TRAIL_ORIGIN + 4, ctx->fpr[0]);
    g_w16(ctx, self + FIG_SLOT, 0xFFFF);
    g_w32(ctx, self + FIG_TRAIL_COUNT, 0); g_w32(ctx, self + FIG_TRAIL_FRAMES, 0); g_w32(ctx, self + FIG_TEAM_MASK, 0); g_w32(ctx, self + FIG_AURA_INDEX, 0);
    write_f32(ctx, self + FIG_HEIGHT_B, zero);
    g_w32(ctx, self + FIG_AURA_FX, 0);
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + FIG_LABEL_TEXT + i * 4, 0);
    /* shared collision volume and registration; the first figure is remembered */
    guest_call(ctx, PSO3_TObjFieldBase_UseSharedVolume, self, base, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);                                   /* AssignIdAndRegister */
    if (g_u32(ctx, FIG_FIRST_CLAIM) == 0) g_w32(ctx, FIG_FIRST_CLAIM, self);
    {
        /* card-set collider at the figure position */
        g_w32(ctx, self + FIG_HIT_STAMP, 0);
        guest_call(ctx, PSO3_Scene_GetCurrentSceneObjZeroed, sp + STK_COLI_REC);                             /* GetCurrentSceneObjZeroed */
        guest_call(ctx, FN7_VEC3_COPY, sp + STK_COLI_POS, self + FIG_POS);
        set_fpr(ctx, 0, zero);
        set_fpr(ctx, 1, g_f32(ctx, G_CP_CAST_FRONT));
        write_f32(ctx, sp + 0x30, zero); write_f32(ctx, sp + 0x2C, ctx->fpr[1]); write_f32(ctx, sp + 0x34, zero);
        g_w32(ctx, sp + 0x38, 0);
        u32 coli = guest_call(ctx, FN7_HEAP_ALLOC, 0xC8);
        if (coli) coli = guest_call(ctx, PSO3_TObjCardSetColi_Ctor, coli, 0, sp + STK_COLI_REC);   /* TObjCardSetColi_Ctor */
        g_w32(ctx, self + FIG_COLLIDER, coli);
    }
    const u32 own = guest_call(ctx, FN7_SLOT_OBJ, self, 0xFFFFFFFFu);
    if (g_s8(ctx, guest_call(ctx, FN7_SLOT_SUB, own) + 1) == 0) g_w16(ctx, self + FIG_DAMAGE_LIMIT, 0xFFFF);
    g_w32(ctx, self + FIG_ASSIST_TICK, 0);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x60);
}

/* marker band of the figure */
enum {
    FIGM_STRIP      = 0x45C,   /* f32 strip start */
    FIGM_SIZE_FAR   = 0x460,   /* f32 shard size when the figure is high */
    FIGM_BAND_END   = 0x464,   /* f32 band end (-500 / 500 markers = unset) */
    FIGM_BAND_START = 0x468,   /* f32 band start */
    FIG_VF_HEIGHT   = 0xC0,    /* virtual method: height of the figure (-> f1) */
    STK_SHARD_DX    = 0x08,    /* int-to-double scratch for the shard x offset */
    STK_SHARD_DZ    = 0x10,    /* int-to-double scratch for the shard z offset */
};
#define POOL_BAND_UNSET_43F4 G_POOL_BAND_UNSET_43F4   /* f32 500.0 */
#define POOL_SHARD_MAX_43F8  G_POOL_SHARD_MAX_43F8   /* f32 0.3: figure height above which shards stay full size */
#define POOL_SHARD_DIV_4400  G_POOL_SHARD_DIV_4400   /* f32 0.2 */
#define POOL_ONE_4408        G_POOL_ONE_4408   /* f32 1.0 */
#define POOL_TWO_43EC        G_POOL_TWO_43EC   /* f32 2.0 */
#define MARKER_OFFSET_INIT   SMALL_DATA(-0x44D8)   /* s8: marker offset initialised */
#define MARKER_OFFSET        SMALL_DATA(-0x44DC)   /* f32 1.0: strip offset */
/* PSO3_CardFigure_DrawRotatedMarker (8020BFD0, 188 instructions). r3 figure, r4 mode.
 * When the marker band (+0x464/+0x468) is set: mode/upright pass draws the two marker strips at
 * the r13-0x44DC offset (rotated 90 degrees for mode != 0); mode 0 also draws five scattered
 * shards whose offsets, flips and spins come from the battle rule bytes 0x14.., scaled between
 * +0x468 and +0x464 by the figure's height (virtual +0xC0). (The original keeps four floats in
 * f28-f31; the caller's values stay intact.) */
void port_CardFigure_DrawRotatedMarker(CPUState* ctx) {
    const u32 fig = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x90);
    #define FN7_TRANSLATE_M PSO3_Nj_TranslateM_80387CA8   /* PSO3_Nj_TranslateM(0, f1, f2, f3) */
    #define FN7_ITERATE     PSO3_Model_IteratePrimitivesWithTexList_Thunk   /* PSO3_Model_IteratePrimitivesWithTexList_Thunk(spin, part, f1) */
    #define FN7_RULE_BYTE   PSO3_BattleRules_GetByte5C_802294B4   /* PSO3_BattleRules_GetByte5C(index) */
    /* nothing to draw while the band is unset */
    const double none = g_f32(ctx, POOL_NONE_43F0);
    set_fpr(ctx, 2, none);
    set_fpr(ctx, 0, g_f32(ctx, fig + FIGM_BAND_START));
    if (ctx->fpr[2] == ctx->fpr[0]) { port_frame_leave(ctx, 0x90); return; }
    set_fpr(ctx, 1, g_f32(ctx, POOL_BAND_UNSET_43F4));
    set_fpr(ctx, 0, g_f32(ctx, fig + FIGM_BAND_END));
    if (ctx->fpr[1] == ctx->fpr[0]) { port_frame_leave(ctx, 0x90); return; }
    set_fpr(ctx, 0, g_f32(ctx, fig + FIGM_STRIP));
    if (!(ctx->fpr[2] == ctx->fpr[0])) {
        /* the two marker strips (upright, or rotated 90 degrees for mode != 0) */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        if ((s32)mode != 0) guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, 0x4000);
        if (g_s8(ctx, MARKER_OFFSET_INIT) == 0) {
            set_fpr(ctx, 0, g_f32(ctx, POOL_ONE_4408));
            g_w8(ctx, MARKER_OFFSET_INIT, 1);
            write_f32(ctx, MARKER_OFFSET, ctx->fpr[0]);
        }
        set_fpr(ctx, 0, g_f32(ctx, MARKER_OFFSET));
        set_fpr(ctx, 1, g_f32(ctx, POOL_ZERO_441C));
        set_fpr_ps0(ctx, 3, -ctx->fpr[0]);
        set_fpr(ctx, 2, g_f32(ctx, fig + FIGM_BAND_START));
        guest_call(ctx, FN7_TRANSLATE_M, 0);
        set_fpr(ctx, 0, g_f32(ctx, fig + FIGM_BAND_START));
        set_fpr(ctx, 1, round_to_single(g_f32(ctx, fig + FIGM_STRIP) - ctx->fpr[0]));
        guest_call(ctx, FN7_ITERATE, (0u - g_u32(ctx, fig + FIG_FRAME)) << 1, 0);
        set_fpr(ctx, 1, g_f32(ctx, POOL_ZERO_441C));
        set_fpr(ctx, 3, g_f32(ctx, POOL_TWO_43EC));
        set_fpr(ctx, 0, g_f32(ctx, MARKER_OFFSET));
        set_fpr_ps0(ctx, 2, ctx->fpr[1]);
        set_fpr(ctx, 3, round_to_single(ctx->fpr[3] * ctx->fpr[0]));
        guest_call(ctx, FN7_TRANSLATE_M, 0);
        set_fpr(ctx, 0, g_f32(ctx, fig + FIGM_BAND_START));
        set_fpr(ctx, 1, round_to_single(g_f32(ctx, fig + FIGM_STRIP) - ctx->fpr[0]));
        guest_call(ctx, FN7_ITERATE, (0u - g_u32(ctx, fig + FIG_FRAME)) << 1, 1);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    /* mode 0 only: five scattered shards from the battle rule bytes (offset, flip, spin) */
    if ((s32)mode != 0) { port_frame_leave(ctx, 0x90); return; }
    guest_call(ctx, virtual_method(ctx, fig, FIG_VF_HEIGHT), fig, 0);                      /* height -> f1 */
    const double height = ctx->fpr[1], limit = g_f32(ctx, POOL_SHARD_MAX_43F8), bias = read_f64(ctx, G_GAME_MAGIC_S32_G);
    /* rule byte index: two offsets (mod 20, centred), flip bit, 16-bit spin */
    u32 rule = 0x14;
    for (u32 i = 0; i < 5; i++) {
        u32 b = guest_call(ctx, FN7_RULE_BYTE, rule & 0xFF) & 0xFF; rule++;
        const s32 dx = (s32)(b - (u32)port_div((s32)b, 0x14) * 0x14) - 0x0A;
        b = guest_call(ctx, FN7_RULE_BYTE, rule & 0xFF) & 0xFF; rule++;
        const s32 dz = (s32)(b - (u32)port_div((s32)b, 0x14) * 0x14) - 0x0A;
        const u32 flip = guest_call(ctx, FN7_RULE_BYTE, rule & 0xFF) & 1; rule++;
        u32 spin = guest_call(ctx, FN7_RULE_BYTE, rule & 0xFF) & 0xFF; rule++;
        spin |= (guest_call(ctx, FN7_RULE_BYTE, rule & 0xFF) << 8) & 0xFF00; rule++;
        const u32 turn = (g_u32(ctx, fig + FIG_FRAME) + i * 0x14) << 1;
        double size;
        if (height > limit) size = g_f32(ctx, fig + FIGM_SIZE_FAR);
        else {
            guest_call(ctx, virtual_method(ctx, fig, FIG_VF_HEIGHT), fig, (0u - i) << 1);   /* -> f1 */
            set_fpr(ctx, 0, g_f32(ctx, POOL_ONE_4408));
            set_fpr(ctx, 2, round_to_single(ctx->fpr[1] / g_f32(ctx, POOL_SHARD_DIV_4400)));
            if (ctx->fpr[2] > ctx->fpr[0]) set_fpr_ps0(ctx, 2, ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, fig + FIGM_BAND_START));
            set_fpr(ctx, 0, round_to_single(g_f32(ctx, fig + FIGM_BAND_END) - ctx->fpr[1]));
            fmadds_to_fpr(ctx, 0, ctx->fpr[2], ctx->fpr[0], ctx->fpr[1]);
            size = ctx->fpr[0];
        }
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        if ((s32)mode != 0) guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, 0x4000);
        set_fpr(ctx, 2, g_f32(ctx, fig + FIGM_BAND_START));
        set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + STK_SHARD_DX, (u32)dx ^ 0x80000000u) - bias));
        set_fpr(ctx, 3, round_to_single(magic107(ctx, sp + STK_SHARD_DZ, (u32)dz ^ 0x80000000u) - bias));
        set_fpr_ps0(ctx, 0, read_f64(ctx, sp + STK_SHARD_DZ));
        guest_call(ctx, FN7_TRANSLATE_M, 0);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, spin);
        set_fpr(ctx, 0, g_f32(ctx, fig + FIGM_BAND_START));
        set_fpr(ctx, 1, round_to_single(size - ctx->fpr[0]));
        guest_call(ctx, FN7_ITERATE, 0u - turn, flip);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    port_frame_leave(ctx, 0x90);
}

/* TWindowMenuStringLayout fields */
enum {
    SLMENU_PLAYER   = 0x20,   /* s16 player the pad belongs to */
    SLMENU_PARTS    = 0x24,   /* window parts drawn at the end */
    SLMENU_FLAGS    = 0x30,   /* bit1: inactive (fade is reset) */
    SLMENU_FADE     = 0x60,   /* fade counter */
    SLMENU_OPTIONS  = 0x74,   /* u16 option bits; bit 4: pad repeat without the stick */
    SLMENU_SETTLE   = 0x7E,   /* s16 frames since activation (waits 3) */
    SLMENU_SCROLL_A = 0x84,   /* scroll object processed once the fade is over */
    SLMENU_SCROLL_B = 0x88,   /* scroll object advanced once the fade is over */
};
#define POOL_FADE_LIMIT_2FDC CONST_POOL(-0x2FDC)   /* f32 7.5 */
/* PSO3_TWindowMenuStringLayout_Update (802F7850, 192 instructions). r3 string-layout menu.
 * While active (not flag 74.6, not confirmed, layout idle, no shortcut window): after a 3-frame
 * settle, move the cursor (pad repeat 6 for up/down, with stick unless +0x74 bit 4), confirm (A)
 * or cancel (B); otherwise reset the settle. Fade (+0x60 against r2-0x2FDC) its scroll objects,
 * then update slide, rectangle, cursor scroll and draw the parts. */
void port_TWindowMenuStringLayout_Update(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (!(g_u32(ctx, menu + SLMENU_FLAGS) & 2)) g_w32(ctx, menu + SLMENU_FADE, 0x01000000u);
    /* active: settle 3 frames, then cursor up/down (repeat 6), confirm (A), cancel (B); else reset the settle */
    if (!guest_call(ctx, PSO3_TWindowMenuStringLayout_IsFlag74Bit6, menu) && !guest_call(ctx, PSO3_TWindowMenuStringLayout_IsConfirmed, menu) &&   /* IsFlag74Bit6, IsConfirmed */
        guest_call(ctx, PSO3_UiLayout_IsFlag0Clear) && !guest_call(ctx, PSO3_ShortCut_IsActive_Thunk) &&               /* UiLayout_IsFlag0Clear, ShortCut */
        guest_call(ctx, PSO3_TWindow_IsIdleAndNotFlag4, menu)) {                                            /* TWindow_IsIdleAndNotFlag4 */
        const u32 sender = guest_call(ctx, PSO3_Chat_ResolveSenderId, (u32)g_s16(ctx, menu + SLMENU_PLAYER));
        const s32 settle = g_s16(ctx, menu + SLMENU_SETTLE);
        const u32 pad = G_PAD_STATE + sender * 0x50;
        if (settle < 3) {
            if (!(g_u32(ctx, menu + SLMENU_FLAGS) & 2)) g_w16(ctx, menu + SLMENU_SETTLE, (u32)(settle + 1));
            else guest_call(ctx, PSO3_Pad_ClearHoldCounters, pad, sender * 0x50);
        } else {
            const u32 repeat = (g_u16(ctx, menu + SLMENU_OPTIONS) & 0x10) ? PSO3_Pad_IsPressedRepeat : PSO3_Pad_IsPressedRepeatWithStick;   /* Repeat / RepeatWithStick */
            if (guest_call(ctx, repeat, pad, 0x04000010u, 6, 1) || guest_call(ctx, PSO3_TWindowMenuStringLayout_Pad_PressedRepeat, menu, 0x10))
                guest_call(ctx, PSO3_TWindowMenuStringLayout_CursorUpSkipping, menu);                       /* CursorUpSkipping */
            if (guest_call(ctx, repeat, pad, 0x08000020u, 6, 1) || guest_call(ctx, PSO3_TWindowMenuStringLayout_Pad_PressedRepeat, menu, 0x20))
                guest_call(ctx, PSO3_TWindowMenuStringLayout_CursorDownSkipping, menu);                       /* CursorDownSkipping */
            if (guest_call(ctx, PSO3_Pad_IsPressed, pad, 4) || guest_call(ctx, PSO3_TWindowMenuStringLayout_Pad_Pressed, menu, 4))   /* Pad_IsPressed / Pad_Pressed */
                guest_call(ctx, PSO3_TWindowMenuStringLayout_OnConfirm, menu);                       /* OnConfirm */
            if (guest_call(ctx, PSO3_Pad_IsPressed, pad, 2) || guest_call(ctx, PSO3_TWindowMenuStringLayout_Pad_Pressed, menu, 2))
                guest_call(ctx, PSO3_TWindowMenuStringLayout_OnCancel, menu);                       /* OnCancel */
        }
    } else g_w16(ctx, menu + SLMENU_SETTLE, 0);
    /* once the fade has run out, drive the scroll objects */
    const double bias = read_f64(ctx, G_INT_BIAS_AUCTION);
    set_fpr_ps0(ctx, 2, bias);
    set_fpr(ctx, 0, g_f32(ctx, POOL_FADE_LIMIT_2FDC));
    set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + 8, g_u32(ctx, menu + SLMENU_FADE) ^ 0x80000000u) - bias));
    if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
        const u32 a = g_u32(ctx, menu + SLMENU_SCROLL_A);
        if (a) guest_call(ctx, PSO3_Object_ProcessQ, a);
        const u32 b = g_u32(ctx, menu + SLMENU_SCROLL_B);
        if (b) guest_call(ctx, PSO3_Object_Inc8, b);
    }
    /* slide, rectangle, cursor scroll, then draw the parts */
    guest_call(ctx, PSO3_TWindow_Thunk150ebc, menu);
    guest_call(ctx, PSO3_TWindowMenuStringLayout_UpdateSlideY, menu);                                   /* UpdateSlideY */
    guest_call(ctx, PSO3_TWindow_AnimateRect, menu);
    guest_call(ctx, PSO3_TWindowMenuStringLayout_UpdateCursorScroll, menu);                                   /* UpdateCursorScroll */
    guest_call(ctx, PSO3_TWindowMenuStringLayout_ClampScrollToView, menu);                                   /* ClampScrollToView */
    guest_call(ctx, PSO3_WinParts_DrawAll, menu, menu + SLMENU_PARTS);
    port_frame_leave(ctx, 0x20);
}

/* ===================================================================================== */
/* Rule menu commit and the environment-map renderer                                      */
/* ===================================================================================== */

/* TCCRuleSelectMenu fields */
enum {
    RULEMENU_ROWS    = 0x2E0,   /* s32 number of rule rows */
    RULEMENU_OPTIONS = 0x2E8,   /* u32[rows]: chosen option per row */
    STK_RULE_RECORD  = 0x08,    /* the 20-byte battle rule record being built */
    RULES_RARITY     = 2,       /* rule record byte: the rarity rule */
    RULES_NO_TYPE5   = 9,       /* rule record byte: the "no type 5 cards" rule */
    RULES_SPEECH_OFF = 0x0A,    /* rule record byte: speech off */
};
/* TCCRuleSelectMenu_Rules fields (named in readability round 3). */
enum {
    RULES_NO_DICE_BOOST = 0xC,   /* rule record byte 0xC: 0/1 no dice boost (kind 6) */
    RULES_DICE_EXCHANGE = 0xB,   /* rule record byte 0xB: 0..2 dice exchange mode (kind 12) */
};

/* PSO3_TCCRuleSelectMenu_CommitRules (8029B9D8, 196 instructions). r3 rule menu.
 * Translate each of the +0x2E0 rule rows' chosen option (+0x2E8[i], clamped) into the 20-byte
 * battle rule record (13 rule kinds through table 0x8047F9A8: time limits, phases, HP, dice, flags)
 * and commit it. */
void port_TCCRuleSelectMenu_CommitRules(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30), rules = sp + STK_RULE_RECORD;
    guest_call(ctx, SDK_memset, rules, 0, 0x14);
    guest_call(ctx, PSO3_RuleMenu_GetCurrentRules);
    /* option -> value tables of the rule kinds 0 (time limit?), 1 and 9 */
    static const u8 kind0[5] = { 0, 3, 6, 0x0C, 0x18 }, kind1[5] = { 0, 0x0F, 0x14, 0x1E, 0x3C };
    static const u8 kind9[6] = { 0x0A, 0x0F, 0x14, 0x19, 0x1E, 0x23 };
    /* every row: the rule kind it edits and the clamped chosen option, stored into its byte of the record */
    for (s32 i = 0; i < g_s32(ctx, menu + RULEMENU_ROWS); i++) {
        const u32 kind = guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampRuleIndex, menu, (u32)i);      /* ClampRuleIndex */
        const s32 opt = (s32)guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampOption, menu, (u32)i, g_u32(ctx, menu + RULEMENU_OPTIONS + (u32)i * 4));   /* ClampOption */
        if (kind > 12) continue;
        switch (kind) {
        case 0: if (opt >= 0 && opt <= 4) g_w8(ctx, rules + 0, kind0[opt]); break;
        case 1: if (opt >= 0 && opt <= 4) g_w8(ctx, rules + 1, kind1[opt]); break;
        case 2: g_w8(ctx, rules + RULES_RARITY, (u32)opt); break;
        case 3: if (opt == 0 || opt == 1) g_w8(ctx, rules + RULES_NO_TYPE5, (u32)opt); break;
        case 4: g_w8(ctx, rules + 3, (u32)(opt + 1)); break;
        case 5: g_w8(ctx, rules + 4, (u32)(opt + 1)); break;
        case 6: if (opt == 0 || opt == 1) g_w8(ctx, rules + RULES_NO_DICE_BOOST, (u32)opt); break;
        case 7: if (opt == 0 || opt == 1) g_w8(ctx, rules + 5, (u32)opt); break;
        case 8: if (opt == 0 || opt == 1) g_w8(ctx, rules + 6, (u32)opt); break;
        case 9: if (opt >= 0 && opt <= 5) g_w8(ctx, rules + 7, kind9[opt]); break;
        case 10: g_w8(ctx, rules + 8, (u32)opt); break;
        case 11: if (opt == 0 || opt == 1) g_w8(ctx, rules + RULES_SPEECH_OFF, (u32)opt); break;
        case 12: g_w8(ctx, rules + RULES_DICE_EXCHANGE, (u32)opt); break;
        }
    }
    /* commit the record */
    guest_call(ctx, PSO3_Mem_CopyStruct_Thunk3, rules);
    port_frame_leave(ctx, 0x30);
}

/* the slots EnvMap scans: 0 and 7..14 */
static int envmap_slot107(s32 c) { return c == 0 || (c >= 7 && c < 15); }

/* TEnvMapModelRenderer fields */
enum {
    ENVMAP_OWN_PLAYER = 0x1E,   /* s16 player index (also selects the type mask) */
    ENVMAP_BATTLE_CTX = 0x20,   /* -> battle context (player / slot lookups) */
    ENVMAP_POINT      = 0x24,   /* vec3: reflection point (eased toward the target) */
    ENVMAP_FOLLOWING  = 0x30,   /* 1 when following a card's figure */
    ENVMAP_SETTLE     = 0x34,   /* frames since the point last moved (max 0x2710) */
    ENVMAP_PHASE      = 0x38,   /* animation phase */
    SLOTREC_CARD      = 0x08,   /* s16 card id of a card slot record (-1 = none) */
    SLOTREC_FLAGS     = 0x0C,   /* u32 flags / type bits of a card slot record */
    STK_ENV_FIGPOS    = 0x08,   /* figure position */
    STK_ENV_MAGIC     = 0x20,   /* int-to-double conversion scratch */
    FIGPARAMS_HEIGHT  = 0x18,   /* u16 figure height in the figure parameters */
};
#define ENVMAP_TYPE_MASKS    G_ENVMAP_TYPE_MASKS   /* u32 per player: card type bits to follow */
#define ENVMAP_DEFAULT_POINT G_ENVMAP_DEFAULT_POINT   /* vec3 reflection point when nothing is followed */
#define POOL_EASE_FOLLOW_355C G_POOL_F32_0_5   /* f32 0.5: easing while following */
#define POOL_EASE_IDLE_34C8   CONST_POOL(-0x34C8)   /* f32 0.1: easing at the default point */
#define POOL_SETTLED_34C4     CONST_POOL(-0x34C4)   /* f32 20.0: distance counting as settled */
/* PSO3_TEnvMapModelRenderer_Update (802D0B64, 199 instructions). r3 environment-map renderer.
 * Find the card to follow: a card of any able player whose type matches the renderer's mask
 * (table 0x80422674[+0x1E]), else an own card (player +0x1E) with flag 0x10 that is idle on the
 * board; ease the reflection point +0x24 toward that card's figure (raised by its height) or the
 * default 0x80422684, track settle frames (+0x34) and advance the animation phase (+0x38). */
void port_TEnvMapModelRenderer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50), target = sp + 0x14;
    #define FN7_VF13      PSO3_TObject_CallVf13_801DD284   /* PSO3_TObject_CallVf13(ctx, index) */
    #define FN7_SLOT_REC  PSO3_BattlePlayer_GetCardSlotRec_801EF5EC   /* PSO3_BattlePlayer_GetCardSlotRec(player, slot, group) */
    /* 1: a card of any able player whose type matches the mask */
    const u32 mask = g_u32(ctx, ENVMAP_TYPE_MASKS + (u32)g_s16(ctx, self + ENVMAP_OWN_PLAYER) * 4);
    s32 card = -1;
    for (u32 p = 0; p < 4; p++) {
        const u32 player = guest_call(ctx, FN7_VF13, g_u32(ctx, self + ENVMAP_BATTLE_CTX), p);
        if (!player) continue;
        if (!guest_call(ctx, PSO3_Object_Get78Bit2, player) && !guest_call(ctx, PSO3_Battle_PlayerMayActNow_801EBF54, player, 0xFFFFFFFFu, 0)) continue;   /* Get78Bit2, PlayerMayActNow */
        for (u32 s = 0; s < 4; s++) {
            int found = 0;
            for (s32 c = 0; c < 0x10; c++) {
                if (!envmap_slot107(c)) continue;
                const u32 rec = guest_call(ctx, FN7_SLOT_REC, player, (u32)c, s);
                if (!rec || g_s16(ctx, rec + SLOTREC_CARD) == -1 || !(g_u32(ctx, rec + SLOTREC_FLAGS) & mask)) continue;
                card = g_s16(ctx, rec + SLOTREC_CARD);
                found = 1;
                break;
            }
            if (found) break;
        }
    }
    /* 2: else an own card with flag 0x10 that is idle on the board */
    const u32 own = guest_call(ctx, FN7_VF13, g_u32(ctx, self + ENVMAP_BATTLE_CTX), (u32)g_s16(ctx, self + ENVMAP_OWN_PLAYER));
    if (own) {
        for (u32 s = 0; s < 4; s++) {
            int found = 0;
            for (s32 c = 0; c < 0x10; c++) {
                if (!envmap_slot107(c)) continue;
                const u32 rec = guest_call(ctx, FN7_SLOT_REC, own, (u32)c, s);
                if (!rec) continue;
                const s32 id = g_s16(ctx, rec + SLOTREC_CARD);
                if (id == -1 || !(g_u32(ctx, rec + SLOTREC_FLAGS) & 0x10)) continue;
                const u32 entry = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, g_u32(ctx, self + ENVMAP_BATTLE_CTX), (u32)id);   /* BattleCtx_GetSlotEntry5910 */
                if (!entry || guest_call(ctx, PSO3_Object_Check6cPositive, entry) || guest_call(ctx, PSO3_TCAeFrm_HasOwner_802132EC, entry)) continue;   /* Check6cPositive, HasOwner */
                card = g_s16(ctx, rec + SLOTREC_CARD);
                found = 1;
                break;
            }
            if (found) break;
        }
    }
    /* the figure of that card is the target (raised by its height); default point otherwise */
    u32 figure = 0;
    if ((s16)card != -1) figure = guest_call(ctx, PSO3_BattleCtx_GetSlotOwner140, g_u32(ctx, self + ENVMAP_BATTLE_CTX), (u32)card);   /* BattleCtx_GetSlotOwner140 */
    g_w32(ctx, self + ENVMAP_FOLLOWING, 0);
    for (u32 i = 0; i < 12; i += 4) g_w32(ctx, target + i, g_u32(ctx, ENVMAP_DEFAULT_POINT + i));
    if (figure && guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, figure, sp + STK_ENV_FIGPOS, 0)) {      /* GetPosAndRot */
        guest_call(ctx, FN7_VEC3_COPY, target, sp + STK_ENV_FIGPOS);
        const u32 params = guest_call(ctx, PSO3_Object_GetAt1f8, figure);
        const double bias = read_f64(ctx, G_MAGIC_DOUBLE_BIAS);
        set_fpr_ps0(ctx, 2, bias);
        set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + STK_ENV_MAGIC, g_u16(ctx, params + FIGPARAMS_HEIGHT)) - bias));
        set_fpr(ctx, 0, round_to_single(g_f32(ctx, target + 4) + ctx->fpr[1]));
        write_f32(ctx, target + 4, ctx->fpr[0]);
        g_w32(ctx, self + ENVMAP_FOLLOWING, 1);
    }
    /* ease the reflection point toward the target */
    const double ease = g_f32(ctx, CONST_POOL(g_u32(ctx, self + ENVMAP_FOLLOWING) ? -0x355C : -0x34C8));
    set_fpr(ctx, 2, ease);
    for (u32 k = 0; k < 3; k++) {
        set_fpr(ctx, 1, g_f32(ctx, self + ENVMAP_POINT + k * 4));
        set_fpr(ctx, 0, round_to_single(g_f32(ctx, target + k * 4) - ctx->fpr[1]));
        fmadds_to_fpr(ctx, 0, ease, ctx->fpr[0], ctx->fpr[1]);
        write_f32(ctx, self + ENVMAP_POINT + k * 4, ctx->fpr[0]);
    }
    /* settle counter and animation phase */
    guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, target, self + ENVMAP_POINT);                    /* PSO3_Nj_Vec3_Distance -> f1 */
    int settled = 0;
    if (g_u32(ctx, self + ENVMAP_FOLLOWING)) {
        set_fpr(ctx, 0, g_f32(ctx, POOL_SETTLED_34C4));
        settled = ctx->fpr[1] < ctx->fpr[0];
    }
    if (settled) g_w32(ctx, self + ENVMAP_SETTLE, 0);
    else {
        const s32 frames = g_s32(ctx, self + ENVMAP_SETTLE);
        if (frames < 0x2710) g_w32(ctx, self + ENVMAP_SETTLE, (u32)(frames + 1));
    }
    const s32 frames = g_s32(ctx, self + ENVMAP_SETTLE);
    g_w32(ctx, self + ENVMAP_PHASE, g_u32(ctx, self + ENVMAP_PHASE) + (u32)((frames >> 2) + 1) * 0x350u);
    ctx->gpr[3] = (u32)(frames >> 2);
    port_frame_leave(ctx, 0x50);
}

/* ===================================================================================== */
/* Map list building and the child host destructor                                        */
/* ===================================================================================== */

/* TMapListLoader fields (more in the MAPS_* defines) */
enum {
    MAPL_LIST        = 0x20,    /* -> built-in map list (s32 count, entries from +0x10) */
    MAPL_LAST_B      = 0x24,    /* last entry value B of the tree */
    MAPL_LAST_A      = 0x28,    /* last entry value A of the tree */
    MAPL_TREE        = 0x88,    /* category tree */
    MAPL_FIRST_ENTRY = 0x10,    /* list: first entry */
    MAPL_ENTRY_SIZE  = 0x220,   /* list: entry stride */
    MAPENTRY_ID      = 0x06,    /* s16 scenario card id of a map entry */
    MAPENTRY_LOCK    = 0x21C,   /* u8 rule lock kind (1..3 = rule-locked) */
    STK_MAPL_OWNED   = 0x08,    /* list of owned scenario card ids */
    STK_MAPL_HEAD    = 0x0C,    /* three category header words */
};
#define MAPL_TITLE_WORDS G_MAPL_TITLE_WORDS   /* three category header words */
/* PSO3_TMapListLoader_BuildMapList (802BB7E4, 206 instructions). r3 map list loader.
 * Collect the selectable maps: every map of the list (+0x20; or, in story mode, those matching
 * the owned scenario cards) plus the +0x68 downloaded maps (tagged 0x80000000). Outside list mode 2
 * split them into normal maps and rule-locked maps (+0x21C kinds 1..3), each a category entry, and
 * build the three-category tree at +0x88; remember its last entry values (+0x28, +0x24). */
void port_TMapListLoader_BuildMapList(CPUState* ctx) {
    const u32 loader = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50);
    #define FN7_SYSALLOC2 PSO3_SysAlloc2_8002C6BC
    #define FN7_ALLOC_MOVE PSO3_AllocAndMove_Thunk   /* PSO3_AllocAndMove_Thunk(tree, category, items, count) */
    #define FN7_FREE_IF    PSO3_SysFreeIfNotNull_8002C674
    /* the maps to offer: all of the list, or (story mode) those matching the owned scenario cards, plus the downloaded maps */
    const u32 list = g_u32(ctx, loader + MAPL_LIST);
    u32 owned;
    if (guest_call(ctx, PSO3_Global_Check440cIs3)) owned = g_u32(ctx, list);
    else owned = guest_call(ctx, PSO3_Scenario_ListOwnedCards, sp + STK_MAPL_OWNED);
    const u32 downloads = g_u32(ctx, loader + MAPS_COUNT);
    u32 total = owned + downloads;
    const u32 maps = guest_call(ctx, FN7_SYSALLOC2, total * 4);
    u32 count;
    if (guest_call(ctx, PSO3_Global_Check440cIs3)) {
        count = 0;
        for (s32 i = 0; i < g_s32(ctx, list); i++, count++) g_w32(ctx, maps + (u32)i * 4, (u32)i);
    } else {
        count = 0;
        for (s32 j = 0; j < (s32)owned; j++) {
            const s32 id = g_s32(ctx, g_u32(ctx, sp + STK_MAPL_OWNED) + (u32)j * 4);
            const s32 n = g_s32(ctx, list);
            u32 entry = list + MAPL_FIRST_ENTRY;
            for (s32 k = 0; k < n; k++, entry += MAPL_ENTRY_SIZE) {
                if (g_s16(ctx, entry + MAPENTRY_ID) == id) { g_w32(ctx, maps + count * 4, (u32)k); count++; break; }
            }
        }
    }
    total = count + downloads;
    for (u32 k = 0; (s32)k < (s32)downloads; k++) g_w32(ctx, maps + (count + k) * 4, k | 0x80000000u);
    /* build the category tree */
    const u32 tree = loader + MAPL_TREE;
    guest_call(ctx, PSO3_Object_Clear50B, tree);
    if (g_s32(ctx, G_STORY_MODE_WORD_EZ) == 2) {
        guest_call(ctx, FN7_ALLOC_MOVE, tree, 0, maps, total);
    } else {
        /* split into normal maps and rule-locked maps */
        const u32 normal = guest_call(ctx, FN7_SYSALLOC2, total * 4);
        const u32 locked = guest_call(ctx, FN7_SYSALLOC2, total * 4);
        u32 n_normal = 0, n_locked = 0;
        #define FN7_ENTRY88 PSO3_CardList_GetEntry88   /* PSO3_CardList_GetEntry88(loader, map) */
        for (s32 i = 0; i < (s32)total; i++) {
            const u32 map = g_u32(ctx, maps + (u32)i * 4);
            const u32 e = guest_call(ctx, FN7_ENTRY88, loader, map);
            if (!e) continue;
            const u32 b = g_u8(ctx, e + MAPENTRY_LOCK);
            if ((s8)b == 0 || ((b - 1) & 0xFF) <= 2) continue;
            g_w32(ctx, normal + n_normal * 4, map); n_normal++;
        }
        for (s32 i = 0; i < (s32)total; i++) {
            const u32 map = g_u32(ctx, maps + (u32)i * 4);
            const u32 e = guest_call(ctx, FN7_ENTRY88, loader, map);
            if (!e) continue;
            const s32 b = g_s8(ctx, e + MAPENTRY_LOCK);
            if (b == 0 || b == 1 || b == 2 || b == 3) { g_w32(ctx, locked + n_locked * 4, map); n_locked++; }
        }
        /* the three category headers, marked empty when a category has no map */
        const u32 empty_n = n_normal == 0 ? 0x20000000u : 0, empty_l = n_locked == 0 ? 0x20000000u : 0;
        const u32 h0 = empty_n | 0x40000000u | 1, h1 = empty_l | 0x40000000u | 2, h2 = empty_n | 0x10000000u;
        const u32 w0 = g_u32(ctx, MAPL_TITLE_WORDS), w1 = g_u32(ctx, MAPL_TITLE_WORDS + 4), w2 = g_u32(ctx, MAPL_TITLE_WORDS + 8);
        g_w32(ctx, sp + STK_MAPL_HEAD, w0); g_w32(ctx, sp + 0x10, w1); g_w32(ctx, sp + 0x14, w2);
        g_w32(ctx, sp + STK_MAPL_HEAD, h0); g_w32(ctx, sp + 0x10, h1); g_w32(ctx, sp + 0x14, h2);
        guest_call(ctx, FN7_ALLOC_MOVE, tree, 0, sp + STK_MAPL_HEAD, 3, h1, w2, w1);
        guest_call(ctx, FN7_ALLOC_MOVE, tree, 1, normal, n_normal);
        guest_call(ctx, FN7_ALLOC_MOVE, tree, 2, locked, n_locked);
        guest_call(ctx, FN7_FREE_IF, normal);
        guest_call(ctx, FN7_FREE_IF, locked);
    }
    /* remember the last entry values and free the scratch list */
    guest_call(ctx, PSO3_List_AppendEntry5, tree, 0, 0);
    g_w32(ctx, loader + MAPL_LAST_A, guest_call(ctx, PSO3_List_GetLastEntryValueA, tree));        /* GetLastEntryValueA */
    g_w32(ctx, loader + MAPL_LAST_B, guest_call(ctx, PSO3_List_GetLastEntryValueB, tree));        /* GetLastEntryValueB */
    guest_call(ctx, FN7_FREE_IF, maps);
    port_frame_leave(ctx, 0x50);
}

/* destroy an object through the virtual table at `vt_at` (slot 8, flag 1) and clear the field */
static void destroy_field107(CPUState* ctx, u32 field, u32 vt_at) {
    const u32 object = g_u32(ctx, field);
    ctx->gpr[3] = object;
    if (!object) return;
    guest_call(ctx, g_u32(ctx, g_u32(ctx, object + vt_at) + 8), object, 1);
    g_w32(ctx, field, 0);
}

/* more stage child host fields */
enum {
    HOST_ACTION_POOL  = 0x20,    /* action pool */
    HOST_SLOT_RESET   = 0x5B10,  /* per player (stride 0x20): 16 s16 slot halves, reset to -1 */
    HOST_SLOT_CARDS_B = 0x5B90,  /* per player (stride 0x80): 0x20 second slot objects */
    HOST_ACTIONS      = 0x64E0,  /* array of 8 action objects, 0x1C bytes each */
};
#define HOST_OWNER G_HOST_OWNER   /* the current host; cleared when it is destroyed */
/* TObjCardSetColi fields (named in readability round 3). */
enum {
    COLI_POS_SRC = 0x38,   /* vec3 position the collider origin is copied from */
};

/* TObject fields (named in readability round 3). */
enum {
    TOBJ_PARENT = 0x10,   /* TObject parent (compared before TObject_SetParent) */
};

/* PSO3_StageComp_ChildHost_Dtor (8021CB70, 208 instructions). r3 child host, r4 deletion flag.
 * Destroy its owned objects and child lists, release its player link, empty the five card stacks
 * and the four 32-slot card rows (resetting their 16 slot halves), clear the r13-0x44A8 owner,
 * destroy the 8 x 0x1C action array, the action pool and the stage root; optional free. */
void port_StageComp_ChildHost_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], deleting = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + COMPONENT_VTABLE, G_STAGECOMP_CHILDHOST_VTABLE);
        /* owned objects and child lists */
        static const u16 owned[8] = { 0x6930, 0x66E0, HOST_LIST_D, 0x66D8, HOST_CHILDREN, HOST_LIST_C, HOST_LIST_B, HOST_LIST_A };
        for (unsigned i = 0; i < 8; i++) destroy_field107(ctx, self + owned[i], OBJ7_VTABLE);
        const u32 word = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);
        guest_call(ctx, PSO3_Battle_GetPlayerObj_Thunk, word, self);
        /* empty the five card stacks, destroying every card */
        for (u32 g = 0; g <= 4; g++) {
            const u32 stack = self + g * 0x104, count_at = self + HOST_STACK_COUNT + g * 4;
            for (;;) {
                const u32 c = g_u32(ctx, count_at);
                g_w32(ctx, count_at, c - 1);
                if (c == 0) break;
                const u32 slot = stack + HOST_STACK_CARDS + g_u32(ctx, count_at) * 4;
                const u32 card = g_u32(ctx, slot);
                if (card) guest_call(ctx, g_u32(ctx, g_u32(ctx, card + AEFRM_VTABLE) + 8), card, 1);
                g_w32(ctx, stack + HOST_STACK_CARDS + g_u32(ctx, count_at) * 4, 0);
            }
        }
        /* the four players: reset their 16 slot halves and destroy the 32 slot objects of both rows */
        for (u32 p = 0; p < 4; p++) {
            for (u32 k = 0; k < 16; k++) g_w16(ctx, self + p * 0x20 + HOST_SLOT_RESET + k * 2, 0xFFFF);
            const u32 row = self + p * 0x80;
            for (u32 s = 0; s < 0x20; s++) {
                destroy_field107(ctx, row + s * 4 + HOST_SLOT_CARDS, 0x88);
                destroy_field107(ctx, row + s * 4 + HOST_SLOT_CARDS_B, 0);
            }
        }
        if (g_u32(ctx, HOST_OWNER) == self) g_w32(ctx, HOST_OWNER, 0);
        /* action array, action pool and stage root, then the optional free */
        guest_call(ctx, SDK___destroy_arr, self + HOST_ACTIONS, PSO3_SysFree_Thunk22, 0x1C, 8);
        guest_call(ctx, PSO3_ActionPool_Dtor, self + HOST_ACTION_POOL, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_StageComp_Root_Dtor, self, 0);
        if ((s16)deleting > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
}

/* ===================================================================================== */
/* Battle figure per-frame update and the screen flash effect                             */
/* ===================================================================================== */

/* Small wrappers for the figure calls the update makes over and over. Every one is a plain
 * guest call with the same argument registers the original sets. */
static u32 owner_card_p10(CPUState* ctx, u32 fig) { return guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960, fig); }
static u32 map_folder_p10(CPUState* ctx, u32 fig) {                     /* GetMapFolderEntry(GetOwnerCardData(fig)) */
    const u32 card = owner_card_p10(ctx, fig);
    return guest_call(ctx, PSO3_TCFigureCreatureBase_GetMapFolderEntry_802129A0, card);
}
static u32 card_empty_p10(CPUState* ctx, u32 fig) { return guest_call(ctx, PSO3_TCFigureCreatureBase_IsCardDataEmpty, fig); }
static u32 slot_sub_p10(CPUState* ctx, u32 fig) {                       /* CardSlot_GetSubD8(GetCardSlotObj(fig, -1)) */
    const u32 slot = guest_call(ctx, FN7_SLOT_OBJ, fig, 0xFFFFFFFFu);
    return guest_call(ctx, FN7_SLOT_SUB, slot);
}
static u32 frame_item_p10(CPUState* ctx, u32 fig) {                     /* TCFrameItem_Get_20(GetCardSlotObj(fig, -1)) */
    const u32 slot = guest_call(ctx, FN7_SLOT_OBJ, fig, 0xFFFFFFFFu);
    return guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, slot);
}
static void start_fx_p10(CPUState* ctx, u32 fig, u32 index, u32 pos) { guest_call(ctx, PSO3_TCFigureCreatureBase_StartParticleSlot, fig, index, pos, 0); }   /* StartParticleSlot */
static void stop_fx_p10(CPUState* ctx, u32 fig, u32 index) { guest_call(ctx, PSO3_TCFigureCreatureBase_StopParticleSlot, fig, index); }   /* StopParticleSlot */
static void pop_path_p10(CPUState* ctx, u32 fig) { guest_call(ctx, PSO3_TCFigureCreatureBase_MovePath_PopN, fig, 1); }   /* MovePath_PopN(fig, 1) */
static void vec_len_p10(CPUState* ctx, u32 vec) { guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, vec); }   /* PSO3_Nj_Vec3_Length -> f1 */

/* state the movement part of the update carries between its sections (the original's r26..r30, f30/f31) */
typedef struct {
    u32 self, sp;
    u32 gait;          /* r30: 0, 2 (walk) or 4 (run); becomes the motion flags +0x1F0 */
    int walking;       /* r29: a walk command ran this frame */
    int facing;        /* r28: update the heading +0x188 */
    int ease_facing;   /* r27: ease the heading toward the target instead of snapping */
    int running;       /* r26: walk command asked for the run gait */
    double near;       /* f31: distance to the current waypoint (r2-0x441C until a walk measures it) */
    double far;        /* f30: distance to the final target */
} FigMove_p10;

/* Section 1: board placed (+0x170): copy the position to the collision object +0x12C (raised by the
 * card height +0x210 plus r2-0x43D4), then read the floor height of the figure's cell into +0x16C. */
static void fig_board_height_p10(CPUState* ctx, u32 self, u32 sp) {
    const u32 coli = g_u32(ctx, self + FIG_COLLIDER);
    if (coli) {
        guest_call(ctx, FN7_VEC3_COPY, coli + COLI_POS_SRC, self + FIG_POS);
        const double ubias = read_f64(ctx, G_GAME_MAGIC_U32_F);
        set_fpr_ps0(ctx, 1, ubias);
        set_fpr(ctx, 2, g_f32(ctx, G_F32_5_0_2F6C));
        set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0xE8, g_u16(ctx, self + FIG_HEIGHT)));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ubias));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[2] + ctx->fpr[0]));
        write_f32(ctx, g_u32(ctx, self + FIG_COLLIDER) + 0x6C, ctx->fpr[0]);
        guest_call(ctx, PSO3_TObjCardSetColi_UpdateBounds, g_u32(ctx, self + FIG_COLLIDER));
    }
    const s32 y = g_s8(ctx, slot_sub_p10(ctx, self) + SLOTDATA_CELL_Y);
    const s32 x = g_s8(ctx, slot_sub_p10(ctx, self) + SLOTDATA_CELL_X);
    const u32 board = guest_call(ctx, PSO3_Battle_GetGlobal4900, 0xFFFFFFFFu);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, board + BOARD_VTABLE) + BOARD_VF_CELL_FLOOR), board, (u32)x, (u32)y);
    write_f32(ctx, self + FIG_CELL_FLOOR, ctx->fpr[1]);
    g_w32(ctx, self + FIG_BOARD_PENDING, 0);
}

/* Section 2: card aura particle slot 3. A figure with card data runs it at its query position
 * (height r2-0x441C) while the fade +0x4E8 is below r2-0x43DC and the card has a map folder entry. */
static void fig_aura_p10(CPUState* ctx, u32 self, u32 sp) {
    if (card_empty_p10(ctx, self)) return;
    set_fpr(ctx, 1, g_f32(ctx, self + FIG_FADE));
    set_fpr(ctx, 0, g_f32(ctx, G_F32_0_99_2F64));
    if (ctx->fpr[1] < ctx->fpr[0] && map_folder_p10(ctx, self)) {
        guest_call(ctx, PSO3_TCFigureCreature_QueryOut14, self, sp + 0xB0, sp + 0x0C);
        set_fpr(ctx, 0, g_f32(ctx, G_F_OFFSET_XY));
        write_f32(ctx, sp + 0xB4, ctx->fpr[0]);
        start_fx_p10(ctx, self, 3, sp + 0xB0);
    } else {
        stop_fx_p10(ctx, self, 3);
    }
}

/* Section 3: the figure has not appeared yet (+0x100 == 0). Unless it is the r13-0x6F30 object, wait
 * while any player object still has its CFC; then appear when no other figure holds the appear turn
 * (r13-0x4518) and both the global 5DDC and virtual +0x4C allow it (virtual +0x50, +0x100 = 1, release
 * the turn, virtual +0xFC); otherwise claim the free turn. */
static void fig_wait_appear_p10(CPUState* ctx, u32 self) {
    if (!guest_call(ctx, PSO3_Field0_Equals, self, g_u32(ctx, SMALL_DATA(-0x6F30)))) {
        for (u32 i = 0; i < 4; i++) {
            const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, i);
            if (player && !guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164, player)) return;
        }
    }
    const u32 holder = g_u32(ctx, G_FIG_FIRST_CLAIM);
    if ((holder == 0 || holder == self) && guest_call(ctx, PSO3_GetGlobal5DDC_8001B7E0)
        && guest_call(ctx, virtual_method(ctx, self, 0x4C), self)) {
        guest_call(ctx, virtual_method(ctx, self, 0x50), self);
        g_w32(ctx, self + FIG_ACTIVE, 1);
        if (g_u32(ctx, G_FIG_FIRST_CLAIM) == self) g_w32(ctx, G_FIG_FIRST_CLAIM, 0);
        guest_call(ctx, virtual_method(ctx, self, 0xFC), self);
        return;
    }
    if (g_u32(ctx, G_FIG_FIRST_CLAIM) == 0) g_w32(ctx, G_FIG_FIRST_CLAIM, self);
}

/* Walk command (path commands 1 and 2): follow the path waypoints through virtual +0xD0, popping the
 * ones already reached (multi-step paths: far target nearer than r2-0x43B4; last step: waypoint within
 * the walk speed +0x200), and keep the target +0x98 on the waypoint +0xA4 when it is not reached. */
static void fig_walk_p10(CPUState* ctx, FigMove_p10* m) {
    const u32 self = m->self, sp = m->sp;
    set_fpr(ctx, 0, g_f32(ctx, G_F_OFFSET_XY));
    m->walking = 1;
    write_f32(ctx, sp + 0x5C, ctx->fpr[0]);
    write_f32(ctx, sp + 0x60, ctx->fpr[0]);
    write_f32(ctx, sp + 0x64, ctx->fpr[0]);
    guest_call(ctx, FN7_VEC3_COPY, sp + 0x50, sp + 0x5C);
    while (guest_call(ctx, virtual_method(ctx, self, 0xD0), self, sp + 0xA4, sp + 0x8C, sp + 0x98)) {
        set_fpr(ctx, 2, g_f32(ctx, sp + 0x98));
        set_fpr(ctx, 1, g_f32(ctx, self + FIG_POS));
        set_fpr(ctx, 0, g_f32(ctx, sp + 0xA4));
        set_fpr(ctx, 5, round_to_single(ctx->fpr[2] - ctx->fpr[1]));
        set_fpr(ctx, 4, g_f32(ctx, sp + 0x9C));
        set_fpr(ctx, 3, g_f32(ctx, sp + 0xA0));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[0] - ctx->fpr[1]));
        set_fpr(ctx, 1, g_f32(ctx, sp + 0xA8));
        write_f32(ctx, sp + 0x5C, ctx->fpr[5]);
        set_fpr(ctx, 0, g_f32(ctx, sp + 0xAC));
        set_fpr(ctx, 5, g_f32(ctx, self + FIG_POS + 4));
        set_fpr(ctx, 4, round_to_single(ctx->fpr[4] - ctx->fpr[5]));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[5]));
        write_f32(ctx, sp + 0x60, ctx->fpr[4]);
        set_fpr(ctx, 4, g_f32(ctx, self + FIG_POS + 8));
        set_fpr(ctx, 3, round_to_single(ctx->fpr[3] - ctx->fpr[4]));
        write_f32(ctx, sp + 0x50, ctx->fpr[2]);
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[4]));
        write_f32(ctx, sp + 0x54, ctx->fpr[1]);
        write_f32(ctx, sp + 0x64, ctx->fpr[3]);
        write_f32(ctx, sp + 0x58, ctx->fpr[0]);
        vec_len_p10(ctx, sp + 0x5C);
        m->far = ctx->fpr[1];
        vec_len_p10(ctx, sp + 0x50);
        m->near = ctx->fpr[1];
        if ((s32)guest_call(ctx, PSO3_TCFigureCreatureBase_MovePath_CountWalkSteps, self) > 1) {                /* MovePath_CountWalkSteps */
            set_fpr(ctx, 0, g_f32(ctx, G_F32_9_0_2F8C));
            if (!(m->far < ctx->fpr[0])) return;
            if (!guest_call(ctx, PSO3_TCFigureCreatureBase_MovePath_GetFirstWalk, self, 0)) return;            /* MovePath_GetFirstWalk */
            pop_path_p10(ctx, self);
            continue;
        }
        set_fpr(ctx, 0, g_f32(ctx, self + FIG_MOTION_RATE));
        if (m->near <= ctx->fpr[0] && guest_call(ctx, PSO3_TCFigureCreatureBase_MovePath_GetFirstWalk, self, 0)) {
            pop_path_p10(ctx, self);
            continue;
        }
        guest_call(ctx, FN7_VEC3_COPY, sp + 0x98, sp + 0xA4);
        return;
    }
}

/* Path command 8: the Luker portal warp. Frame 1 opens two portals (here and at the projected
 * destination +0x224/+0x228) under a shared controller and starts motion 0x40000; frame 0x15 plays
 * sound 0x40059477; frame 0x19 jumps to the destination (motion 0x80080000); particle slots 8/9 and
 * the tint +0x168 follow the phase; after frame 0x23 the command ends. */
static void fig_portal_p10(CPUState* ctx, u32 self, u32 sp) {
    set_fpr(ctx, 1, g_f32(ctx, self + FIG_PATH_DEST_X));
    set_fpr(ctx, 0, g_f32(ctx, G_F_OFFSET_XY));
    write_f32(ctx, sp + 0x74, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + FIG_PATH_DEST_Z));
    write_f32(ctx, sp + 0x7C, ctx->fpr[1]);
    write_f32(ctx, sp + 0x78, ctx->fpr[0]);
    g_w32(ctx, self + FIG_PATH_FRAME, g_u32(ctx, self + FIG_PATH_FRAME) + 1);
    if (g_u32(ctx, self + FIG_PATH_FRAME) == 1) {
        if (guest_call(ctx, FN7_PROJECT, sp + 0x68, sp + 0x74, 0)) {
            u32 owner = guest_call(ctx, FN7_HEAP_ALLOC, 0x20);
            if (owner) owner = guest_call(ctx, PSO3_Object_CtorThunk24, owner, self, 0x23);
            if (owner) {
                u32 portal = guest_call(ctx, FN7_HEAP_ALLOC, 0x44);
                if (portal) guest_call(ctx, PSO3_TTecLukerPortal_Ctor, portal, self + FIG_POS, 0, owner);
                portal = guest_call(ctx, FN7_HEAP_ALLOC, 0x44);
                if (portal) guest_call(ctx, PSO3_TTecLukerPortal_Ctor, portal, sp + 0x68, 0, owner);
            }
        }
        guest_call(ctx, virtual_method(ctx, self, 0x44), self, 0x40000u);
    }
    if (g_u32(ctx, self + FIG_PATH_FRAME) == 0x15) guest_call(ctx, PSO3_TCFigureCreatureBase_PlaySeAtPos, self, 0x40059477u, 0);   /* PlaySeAtPos */
    if (g_u32(ctx, self + FIG_PATH_FRAME) == 0x19) {
        if (guest_call(ctx, FN7_PROJECT, sp + 0x68, sp + 0x74, 0)) {
            guest_call(ctx, FN7_VEC3_COPY, self + FIG_POS, sp + 0x68);
            guest_call(ctx, virtual_method(ctx, self, 0x44), self, 0x80080000u);
        }
        stop_fx_p10(ctx, self, 8);
    }
    if (g_s32(ctx, self + FIG_PATH_FRAME) >= 0x19) {
        start_fx_p10(ctx, self, 9, self + FIG_POS);
        g_w32(ctx, self + FIG_TINT_TARGET, g_s32(ctx, self + FIG_PATH_FRAME) < 0x1C ? 0x00FFFFFFu : 0xFFFFFFFFu);
    } else {
        start_fx_p10(ctx, self, 8, self + FIG_POS);
        g_w32(ctx, self + FIG_TINT_TARGET, 0x00FFFFFFu);
    }
    if (g_s32(ctx, self + FIG_PATH_FRAME) > 0x23) {
        pop_path_p10(ctx, self);
        stop_fx_p10(ctx, self, 8);
        stop_fx_p10(ctx, self, 9);
    }
}

/* Path command 5: knockback. When the velocity +0x1DC is below r2-0x43E4 take the push direction
 * +0x224/+0x228 and scale it to length -(+0x20C); the command then ends. */
static void fig_knockback_p10(CPUState* ctx, u32 self) {
    vec_len_p10(ctx, self + FIG_VELOCITY);
    set_fpr(ctx, 0, g_f32(ctx, G_F_ALT));
    if (ctx->fpr[1] < ctx->fpr[0]) {
        set_fpr(ctx, 1, g_f32(ctx, self + FIG_PATH_DEST_X));
        set_fpr(ctx, 0, g_f32(ctx, G_F_OFFSET_XY));
        write_f32(ctx, self + FIG_VELOCITY, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, self + FIG_PATH_DEST_Z));
        write_f32(ctx, self + FIG_VELOCITY + 8, ctx->fpr[1]);
        write_f32(ctx, self + FIG_VELOCITY + 4, ctx->fpr[0]);
        vec_len_p10(ctx, self + FIG_VELOCITY);
        set_fpr(ctx, 0, g_f32(ctx, G_F_ALT));
        if (ctx->fpr[1] > ctx->fpr[0]) {
            set_fpr(ctx, 2, g_f32(ctx, self + FIG_KNOCK_LEN));
            set_fpr(ctx, 0, g_f32(ctx, self + FIG_VELOCITY));
            set_fpr_ps0(ctx, 2, -ctx->fpr[2]);
            set_fpr(ctx, 1, round_to_single(ctx->fpr[2] / ctx->fpr[1]));
            for (u32 k = 0; k < 12; k += 4) {
                if (k) set_fpr(ctx, 0, g_f32(ctx, self + FIG_VELOCITY + k));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
                write_f32(ctx, self + FIG_VELOCITY + k, ctx->fpr[0]);
            }
        }
    }
    pop_path_p10(ctx, self);
}

/* Path command 4: turn to the heading +0x220 (bit 31 of the command word: snap at once). The eased
 * turn ends once the remaining step (half the difference, r2-0x4400) is within +-0x20. */
static void fig_turn_p10(CPUState* ctx, FigMove_p10* m, u32 command) {
    const u32 self = m->self, sp = m->sp;
    m->facing = 1;
    if (command & 0x80000000u) {
        const u32 heading = g_u32(ctx, self + FIG_PATH_ARG);
        m->ease_facing = 0;
        g_w32(ctx, sp + 0x90, heading);
        g_w32(ctx, self + FIG_YAW_B, heading);
        pop_path_p10(ctx, self);
        return;
    }
    const u32 heading = g_u32(ctx, self + FIG_PATH_ARG);
    const double bias = read_f64(ctx, G_GAME_MAGIC_S32_G);
    set_fpr_ps0(ctx, 2, bias);
    g_w32(ctx, self + FIG_YAW_B, heading);
    set_fpr(ctx, 0, g_f32(ctx, G_POOL_SHARD_DIV_4400));
    const s32 delta = (s16)(heading - g_u32(ctx, self + FIG_YAW));
    g_w32(ctx, sp + 0x90, heading);
    set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0xE8, (u32)delta ^ 0x80000000u));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
    const s32 step = (s16)fctiwz_store107(ctx, 0, ctx->fpr[1], sp + 0xF0);
    if (step > 0x20 || step < -0x20) return;
    pop_path_p10(ctx, self);
}

/* Section 4: run the current path command (+0x21C low half; +0x220 argument, +0x118 frame counter).
 * `allowed` is the original's r25: the figure is not locked (+0x19C bit 6) or virtual +0xCC agrees. */
static void fig_path_command_p10(CPUState* ctx, FigMove_p10* m) {
    const u32 self = m->self, sp = m->sp;
    int allowed = 0;
    if (!(g_u32(ctx, self + FIG_FLAGS) & 0x40) || guest_call(ctx, virtual_method(ctx, self, 0xCC), self)) allowed = 1;
    const u32 command = g_u32(ctx, self + FIG_PATH);
    const u32 kind = command & 0xFFFF;
    switch (kind) {
    case 0:                                                               /* wait +0x220 frames */
        g_w32(ctx, self + FIG_PATH_FRAME, g_u32(ctx, self + FIG_PATH_FRAME) + 1);
        if (g_s32(ctx, self + FIG_PATH_FRAME) > g_s32(ctx, self + FIG_PATH_ARG)) pop_path_p10(ctx, self);
        break;
    case 1: case 2:                       /* walk; 1 also faces the walk direction (table: 1 -> 8020F048, 2 -> 8020F064) */
        if (!allowed) { pop_path_p10(ctx, self); break; }
        if (kind == 1) m->facing = 1;
        if (command & 0x40000000u) m->running = 1;
        fig_walk_p10(ctx, m);
        break;
    case 3:                                                               /* motion through virtual +0x44 */
        if (allowed) guest_call(ctx, virtual_method(ctx, self, 0x44), self, g_u32(ctx, self + FIG_PATH_ARG));
        pop_path_p10(ctx, self);
        break;
    case 4:
        if (!allowed) { pop_path_p10(ctx, self); break; }
        fig_turn_p10(ctx, m, command);
        break;
    case 5:
        fig_knockback_p10(ctx, self);
        break;
    case 6:                                                               /* damage numbers */
        guest_call(ctx, PSO3_TCFigureCreatureBase_SpawnDamageNumbersSplit, self, 0xFFFFFFFFu, 1, g_u32(ctx, self + FIG_PATH_ARG), 0, 0x3C, 1);   /* SpawnDamageNumbersSplit */
        pop_path_p10(ctx, self);
        break;
    case 7:                                                               /* virtual +0x5C */
        if (allowed) guest_call(ctx, virtual_method(ctx, self, 0x5C), self, g_u32(ctx, self + FIG_PATH_ARG));
        pop_path_p10(ctx, self);
        break;
    case 8:
        if (!allowed) { pop_path_p10(ctx, self); break; }
        fig_portal_p10(ctx, self, sp);
        break;
    case 9: {                                                             /* snap to the grid after r13-0x44F4 frames */
        if (g_s8(ctx, G_FIG_GRID_SNAP_INIT) == 0) {
            g_w32(ctx, G_FIG_GRID_SNAP_FRAME, 2);
            g_w8(ctx, G_FIG_GRID_SNAP_INIT, 1);
        }
        const u32 frame = g_u32(ctx, self + FIG_PATH_FRAME);
        g_w32(ctx, self + FIG_PATH_FRAME, frame + 1);
        if (frame == g_u32(ctx, G_FIG_GRID_SNAP_FRAME)) {
            guest_call(ctx, PSO3_TCFigureCreatureBase_ResetToGridPosition, self, 0, 0);                     /* ResetToGridPosition */
            pop_path_p10(ctx, self);
        }
        break;
    }
    case 10: {                                                            /* particle slot 10 for +0x220 frames */
        g_w32(ctx, self + FIG_PATH_FRAME, g_u32(ctx, self + FIG_PATH_FRAME) + 1);
        if (g_s32(ctx, self + FIG_PATH_FRAME) > g_s32(ctx, self + FIG_PATH_ARG)) {
            pop_path_p10(ctx, self);
            stop_fx_p10(ctx, self, 0x0A);
            break;
        }
        guest_call(ctx, FN7_VEC3_COPY, sp + 0x80, self + FIG_POS);
        const double ubias = read_f64(ctx, G_GAME_MAGIC_U32_F);
        set_fpr(ctx, 2, g_f32(ctx, G_F_ONE));
        set_fpr_ps0(ctx, 1, ubias);
        set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0xE8, g_u16(ctx, self + FIG_HEIGHT)));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ubias));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[2] * ctx->fpr[0]));
        write_f32(ctx, sp + 0x84, ctx->fpr[0]);
        start_fx_p10(ctx, self, 0x0A, sp + 0x80);
        break;
    }
    default:
        pop_path_p10(ctx, self);
        break;
    }
}

/* Section 5: no path command (+0x41C == 0): play the card's idle clip if its frame is in a clip,
 * else, unless an animation is playing, ask virtual +0xD0 for the standing pose and face it. */
static void fig_idle_p10(CPUState* ctx, FigMove_p10* m) {
    const u32 self = m->self, sp = m->sp;
    const u32 sub = slot_sub_p10(ctx, self);
    const u32 clip = guest_call(ctx, PSO3_Motion_IsFrameInClipViaThunk, (u32)(s32)g_s16(ctx, sub + 6));
    if (clip) {
        guest_call(ctx, virtual_method(ctx, self, 0x44), self, clip);
        return;
    }
    const u32 item = frame_item_p10(ctx, self);
    if (!guest_call(ctx, PSO3_AnimCtl_IsPlayingAndGetSub20_8021CADC, item)) {
        guest_call(ctx, virtual_method(ctx, self, 0xD0), self, sp + 0xA4, sp + 0x8C, 0);
        m->facing = 1;
    }
}

/* Section 6: apply a walk step. Beyond the stop distance +0x1FC move toward the target +0x98 at the
 * eased speed +0x1A4 (walk +0x1FC or run +0x200, run when closer than the card height +0x204 or
 * asked for), snapping onto it when nearer than r2-0x43B0; face the direction (atan2, scale
 * 0x80419270); update the ground flags and, unless slot flag 0x20000, the walk animation speeds. */
static void fig_apply_walk_p10(CPUState* ctx, FigMove_p10* m) {
    const u32 self = m->self, sp = m->sp;
    g_w32(ctx, self + FIG_BOARD_PENDING, 1);
    set_fpr(ctx, 0, g_f32(ctx, self + FIG_WALK_RATE));
    if (!(m->near > ctx->fpr[0])) {
        guest_call(ctx, FN7_VEC3_COPY, self + FIG_POS, sp + 0x98);
        set_fpr(ctx, 0, g_f32(ctx, G_F_OFFSET_XY));
        write_f32(ctx, self + FIG_WALK_SPEED, ctx->fpr[0]);
        return;
    }
    set_fpr(ctx, 1, g_f32(ctx, sp + 0x98));
    set_fpr(ctx, 0, g_f32(ctx, self + FIG_POS));
    set_fpr(ctx, 2, g_f32(ctx, sp + 0x9C));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
    set_fpr(ctx, 1, g_f32(ctx, sp + 0xA0));
    write_f32(ctx, sp + 0x44, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + FIG_POS + 4));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[2] - ctx->fpr[0]));
    write_f32(ctx, sp + 0x48, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + FIG_POS + 8));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
    write_f32(ctx, sp + 0x4C, ctx->fpr[0]);
    vec_len_p10(ctx, sp + 0x44);
    const u32 dist = fctiwz_store107(ctx, 0, ctx->fpr[1], sp + 0xF0);
    set_fpr(ctx, 1, g_f32(ctx, sp + 0x44));
    set_fpr(ctx, 2, g_f32(ctx, sp + 0x4C));
    guest_call(ctx, PSO3_atan2f_8001594C);                                         /* PSO3_atan2f(f1, f2) -> f1 */
    set_fpr_ps0(ctx, 0, read_f64(ctx, G_YAW_UNITS_PER_RADIAN));
    set_fpr_ps0(ctx, 0, ctx->fpr[0] * ctx->fpr[1]);
    const u32 heading = fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 0xE8);
    g_w32(ctx, sp + 0x90, heading);
    if (m->facing) g_w32(ctx, self + FIG_YAW_B, heading);
    const double ubias = read_f64(ctx, G_GAME_MAGIC_U32_F);
    set_fpr_ps0(ctx, 1, ubias);
    set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0xF0, g_u16(ctx, self + FIG_NEAR_DIST)));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ubias));
    if (m->near > ctx->fpr[0] || m->running) {
        set_fpr(ctx, 0, g_f32(ctx, self + FIG_MOTION_RATE));
        m->gait = 4;
    } else {
        m->gait = 2;
        set_fpr(ctx, 0, g_f32(ctx, self + FIG_WALK_RATE));
    }
    const double bias = read_f64(ctx, G_GAME_MAGIC_S32_G);
    set_fpr(ctx, 3, g_f32(ctx, self + FIG_WALK_SPEED));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr_ps0(ctx, 4, bias);
    set_fpr(ctx, 2, g_f32(ctx, G_POOL_SHARD_MAX_43F8));
    set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0xF0, dist ^ 0x80000000u));
    fmadds_to_fpr(ctx, 2, ctx->fpr[2], ctx->fpr[0], ctx->fpr[3]);
    set_fpr(ctx, 0, g_f32(ctx, G_F32_0_01_2F90));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
    write_f32(ctx, self + FIG_WALK_SPEED, ctx->fpr[2]);
    if (ctx->fpr[1] < ctx->fpr[0]) {
        guest_call(ctx, FN7_VEC3_COPY, self + FIG_POS, sp + 0x98);
    } else {
        set_fpr(ctx, 3, g_f32(ctx, self + FIG_WALK_SPEED));
        set_fpr(ctx, 1, g_f32(ctx, sp + 0x44));
        set_fpr_ps0(ctx, 2, magic107(ctx, sp + 0xF0, dist ^ 0x80000000u));
        set_fpr(ctx, 0, g_f32(ctx, self + FIG_POS));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[2] - bias));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[3] / ctx->fpr[2]));
        for (u32 k = 0; k < 12; k += 4) {
            if (k) {
                set_fpr(ctx, 1, g_f32(ctx, sp + 0x44 + k));
                set_fpr(ctx, 0, g_f32(ctx, self + FIG_POS + k));
            }
            fmadds_to_fpr(ctx, 0, ctx->fpr[1], ctx->fpr[2], ctx->fpr[0]);
            write_f32(ctx, self + FIG_POS + k, ctx->fpr[0]);
        }
    }
    guest_call(ctx, PSO3_TCFigureCreatureBase_UpdateGroundEffectFlags, self);                                   /* UpdateGroundEffectFlags */
    if (!(g_u32(ctx, slot_sub_p10(ctx, self) + 0x28) & 0x20000)) {
        set_fpr(ctx, 1, g_f32(ctx, G_POOL_ONE_4408));
        set_fpr(ctx, 2, g_f32(ctx, G_F32_10_0_2F88));
        guest_call(ctx, virtual_method(ctx, self, 0x94), self);
        set_fpr(ctx, 1, g_f32(ctx, G_POOL_ONE_4408));
        set_fpr(ctx, 2, g_f32(ctx, G_F32_10_0_2F88));
        guest_call(ctx, virtual_method(ctx, self, 0x98), self);
    }
}

/* Section 7: commit the heading (+0x188): eased by half the signed 16-bit difference, or snapped. */
static void fig_apply_heading_p10(CPUState* ctx, FigMove_p10* m) {
    const u32 self = m->self, sp = m->sp;
    if (!m->ease_facing) {
        g_w32(ctx, self + FIG_YAW, g_u32(ctx, sp + 0x90));
        return;
    }
    const u32 current = g_u32(ctx, self + FIG_YAW);
    const u32 wanted = g_u32(ctx, sp + 0x90);
    const double bias = read_f64(ctx, G_GAME_MAGIC_S32_G);
    set_fpr_ps0(ctx, 2, bias);
    set_fpr(ctx, 0, g_f32(ctx, G_POOL_SHARD_DIV_4400));
    const s32 delta = (s16)(wanted - current);
    set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0xF0, (u32)delta ^ 0x80000000u));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
    const u32 step = fctiwz_store107(ctx, 0, ctx->fpr[1], sp + 0xE8);
    g_w32(ctx, self + FIG_YAW, current + (u32)(s32)(s16)step);
}

/* Section 8: motion flags, queued action, per-frame virtual hooks and the equipment refresh. */
static void fig_state_flags_p10(CPUState* ctx, u32 self, u32 sp, u32 gait) {
    if (g_u32(ctx, self + FIG_MOTION_FLAGS) == 0 && gait) g_w32(ctx, self + FIG_MOTION_FLAGS, gait);
    const u32 flags = g_u32(ctx, self + FIG_MOTION_FLAGS);
    if (flags && !(g_u32(ctx, self + FIG_FLAGS) & 0x40)) {
        if (flags & 0x40) guest_call(ctx, PSO3_TCFigureCreatureBase_PlaySeAtPos, self, 0x51458u, g_u16(ctx, self + FIG_SE_PARAM));   /* PlaySeAtPos */
        g_w32(ctx, self + FIG_MOTION_FLAGS, 0);
        g_w32(ctx, self + FIG_FLAGS, flags);
        g_w32(ctx, self + FIG_COUNTER, 0);
        guest_call(ctx, virtual_method(ctx, self, 0x48), self, flags);
        if (flags & 0x60) guest_call(ctx, PSO3_TCFigureCreatureBase_SpawnHitEffect, self);             /* SpawnHitEffect */
    }
    if (g_s32(ctx, self + FIG_PENDING_VF60) >= 0) {
        if (map_folder_p10(ctx, self)) guest_call(ctx, virtual_method(ctx, self, 0x60), self, g_u32(ctx, self + FIG_PENDING_VF60));
        g_w32(ctx, self + FIG_PENDING_VF60, 0xFFFFFFFFu);
    }
    guest_call(ctx, virtual_method(ctx, self, 0xE4), self);
    if (g_u32(ctx, self + FIG_HIT_STAMP)) g_w32(ctx, self + FIG_HIT_STAMP, g_u32(ctx, self + FIG_HIT_STAMP) - 1);
    if (!guest_call(ctx, PSO3_AnimCtl_IsPlayingAndGetSub20_8021CADC, owner_card_p10(ctx, self))           /* AnimCtl_IsPlayingAndGetSub20 */
        && guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos_8021C7F0, owner_card_p10(ctx, self))         /* Battle_AllPlayersHaveNoSCPos */
        && g_u32(ctx, self + FIG_HIT_STAMP) == 0) {
        const u32 equip = sp + 0xBC;
        guest_call(ctx, PSO3_TCFigureCreatureBase_EquipVisual_Init, equip);                              /* EquipVisual_Init */
        guest_call(ctx, PSO3_TCFigureCreatureBase_CallVf88ForEquipSlots, self, equip, 0, 0);                  /* CallVf88ForEquipSlots */
        guest_call(ctx, PSO3_TCFigureCreatureBase_SyncEquipVisuals, self, equip);                        /* SyncEquipVisuals */
        guest_call(ctx, PSO3_TCFigureCreatureBase_Sub_DtorFree, equip, 0xFFFFFFFFu);                 /* Sub_DtorFree */
    }
    guest_call(ctx, virtual_method(ctx, self, 0xA4), self);
}

/* Section 9: advance the appear fade +0x4E8 (capped at r2-0x4408), then derive the model alpha
 * pair +0x4F0/+0x4F4 and the scale pair +0x460/+0x45C (sine ease between +0x468 and +0x464) from
 * the virtual +0xC0 progress value. */
static void fig_fade_p10(CPUState* ctx, u32 self, u32 sp) {
    set_fpr(ctx, 1, g_f32(ctx, G_F32_0_02));
    set_fpr(ctx, 0, g_f32(ctx, G_POOL_ONE_4408));
    g_w32(ctx, self + FIG_COUNTER, g_u32(ctx, self + FIG_COUNTER) + 1);
    set_fpr(ctx, 2, g_f32(ctx, self + FIG_FADE));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[2] + ctx->fpr[1]));
    write_f32(ctx, self + FIG_FADE, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + FIG_FADE));
    if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, self + FIG_FADE, ctx->fpr[0]);
    guest_call(ctx, virtual_method(ctx, self, 0xC0), self, 0);                    /* -> f1 */
    set_fpr(ctx, 0, g_f32(ctx, G_POOL_SHARD_MAX_43F8));
    if (ctx->fpr[1] > ctx->fpr[0]) {
        set_fpr(ctx, 0, g_f32(ctx, G_F32_0_8_2F70));
        if (ctx->fpr[1] > ctx->fpr[0]) {
            set_fpr(ctx, 2, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
            set_fpr(ctx, 3, g_f32(ctx, G_F32_5_0_2F6C));
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_ONE_4408));
            fnmsubs_to_fpr(ctx, 0, ctx->fpr[3], ctx->fpr[2], ctx->fpr[0]);
        } else {
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_ONE_4408));
        }
        write_f32(ctx, self + FIG_REST_A, ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, self + FIG_REST_A));
        write_f32(ctx, self + FIG_REST_B, ctx->fpr[0]);
    } else {
        set_fpr(ctx, 0, g_f32(ctx, G_F32_5_0_2F6C));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
        write_f32(ctx, self + FIG_REST_A, ctx->fpr[0]);
        write_f32(ctx, self + FIG_REST_B, ctx->fpr[0]);
    }
    set_fpr(ctx, 2, g_f32(ctx, G_POOL_SHARD_MAX_43F8));
    if (ctx->fpr[1] > ctx->fpr[2]) {
        set_fpr(ctx, 0, g_f32(ctx, G_F32_0_8_2F70));
        if (ctx->fpr[1] < ctx->fpr[0]) {
            set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[2]));
            set_fpr(ctx, 2, g_f32(ctx, G_POOL_TWO_43EC));
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_ONE_4408));
            set_fpr(ctx, 3, g_f32(ctx, G_F32_90_0));
            fnmsubs_to_fpr(ctx, 0, ctx->fpr[2], ctx->fpr[1], ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, G_F32_182_044_2F98));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[3] * ctx->fpr[0]));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
            const u32 angle = fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 0xF0);
            guest_call(ctx, PSO3_Nj_Sin_80384780, angle);                          /* PSO3_Nj_Sin -> f1 */
            set_fpr(ctx, 2, g_f32(ctx, self + FIGM_BAND_START));
            set_fpr(ctx, 0, g_f32(ctx, self + FIGM_BAND_END));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[2]));
            fmadds_to_fpr(ctx, 0, ctx->fpr[1], ctx->fpr[0], ctx->fpr[2]);
            write_f32(ctx, self + FIGM_SIZE_FAR, ctx->fpr[0]);
        } else {
            set_fpr(ctx, 0, g_f32(ctx, self + FIGM_BAND_START));
            write_f32(ctx, self + FIGM_SIZE_FAR, ctx->fpr[0]);
        }
        set_fpr(ctx, 0, g_f32(ctx, self + FIGM_SIZE_FAR));
        write_f32(ctx, self + FIGM_STRIP, ctx->fpr[0]);
    } else {
        set_fpr(ctx, 0, g_f32(ctx, G_POOL_SHARD_DIV_4400));
        set_fpr(ctx, 2, g_f32(ctx, G_POOL_BAND_UNSET_43F4));
        set_fpr(ctx, 3, round_to_single(ctx->fpr[1] / ctx->fpr[0]));
        set_fpr(ctx, 1, g_f32(ctx, G_POOL_ONE_4408));
        write_f32(ctx, self + FIGM_SIZE_FAR, ctx->fpr[2]);
        if (ctx->fpr[3] > ctx->fpr[1]) {
            set_fpr(ctx, 0, g_f32(ctx, self + FIGM_BAND_END));
            set_fpr_ps0(ctx, 3, ctx->fpr[1]);                                   /* fmr */
            write_f32(ctx, self + FIGM_SIZE_FAR, ctx->fpr[0]);
        }
        set_fpr(ctx, 0, g_f32(ctx, G_POOL_BAND_UNSET_43F4));
        set_fpr(ctx, 1, g_f32(ctx, self + FIGM_BAND_END));
        if (ctx->fpr[0] == ctx->fpr[1]) {
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_NONE_43F0));
        } else {
            set_fpr(ctx, 2, g_f32(ctx, self + FIGM_BAND_START));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[2]));
            fmadds_to_fpr(ctx, 0, ctx->fpr[3], ctx->fpr[0], ctx->fpr[2]);
        }
        write_f32(ctx, self + FIGM_STRIP, ctx->fpr[0]);
    }
}

/* Section 10: an empty figure with a map folder entry and charge stock +0x474 counts its charge
 * frames +0x1D8 while its animation plays: the glow +0x4EC ramps between the r13-0x6DD4 and
 * r13-0x6DD0 frames (at least r2-0x43AC), slot 0 runs for the first 5 frames (burst particle 0x1D4 on
 * frame 1) and slots 1/2 while stock > 1, until frame r13-0x6DCC; otherwise slots 0-2 stop. */
static void fig_charge_p10(CPUState* ctx, u32 self, u32 sp) {
    if (!card_empty_p10(ctx, self)) return;
    int stop = 0;
    int ready = map_folder_p10(ctx, self) != 0 && g_u32(ctx, self + FIG_TRAIL_COUNT) != 0;
    if (ready) {
        const u32 item = frame_item_p10(ctx, self);
        ready = guest_call(ctx, PSO3_AnimCtl_IsPlayingAndGetSub20_8021CADC, item) != 0;                  /* AnimCtl_IsPlayingAndGetSub20 */
    }
    if (!ready) {
        set_fpr(ctx, 0, g_f32(ctx, G_F_OFFSET_XY));
        g_w32(ctx, self + FIG_TRAIL_FRAMES, 0);
        stop = 1;
        write_f32(ctx, self + FIG_RISE, ctx->fpr[0]);
    } else {
        const double bias = read_f64(ctx, G_GAME_MAGIC_S32_G);
        set_fpr_ps0(ctx, 2, bias);
        g_w32(ctx, self + FIG_TRAIL_FRAMES, g_u32(ctx, self + FIG_TRAIL_FRAMES) + 1);
        const u32 n = g_u32(ctx, self + FIG_TRAIL_FRAMES) ^ 0x80000000u;
        set_fpr(ctx, 0, g_f32(ctx, SMALL_DATA(-0x6DCC)));
        set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0xF0, n));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
        if (ctx->fpr[1] < ctx->fpr[0]) {
            set_fpr(ctx, 3, g_f32(ctx, SMALL_DATA(-0x6DD4)));
            set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0xF0, n));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - bias));
            if (ctx->fpr[0] < ctx->fpr[3]) {
                set_fpr(ctx, 0, g_f32(ctx, G_F_OFFSET_XY));
            } else {
                set_fpr(ctx, 1, g_f32(ctx, SMALL_DATA(-0x6DD0)));
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0xF0, n));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - bias));
                if (ctx->fpr[0] < ctx->fpr[1]) {
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[3]));
                    set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0xF0, n));
                    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
                    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[3]));
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] / ctx->fpr[0]));
                } else {
                    set_fpr(ctx, 0, g_f32(ctx, G_POOL_ONE_4408));
                }
            }
        } else {
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_ONE_4408));
        }
        write_f32(ctx, self + FIG_RISE, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, self + FIG_RISE));
        set_fpr(ctx, 0, g_f32(ctx, G_F32_0_02));
        if (ctx->fpr[1] < ctx->fpr[0]) write_f32(ctx, self + FIG_RISE, ctx->fpr[0]);
        const u32 count = g_u32(ctx, self + FIG_TRAIL_FRAMES);
        set_fpr_ps0(ctx, 1, bias);
        set_fpr(ctx, 2, g_f32(ctx, SMALL_DATA(-0x6DCC)));
        set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0xF0, count ^ 0x80000000u));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[1]));
        if (ctx->fpr[2] > ctx->fpr[0]) {
            if ((s32)count < 6) start_fx_p10(ctx, self, 0, self + FIG_TRAIL_POINTS);
            else stop_fx_p10(ctx, self, 0);
            if (g_u32(ctx, self + FIG_TRAIL_FRAMES) == 1) guest_call(ctx, PSO3_Particle_Create_800348C4, self + FIG_TRAIL_POINTS, 0x1D4);
            if (g_s32(ctx, self + FIG_TRAIL_COUNT) > 1) {
                start_fx_p10(ctx, self, 1, self + FIG_TRAIL_POINTS + 12);
                start_fx_p10(ctx, self, 2, self + FIG_TRAIL_POINTS + 12);
            }
        } else {
            stop = 1;
        }
    }
    if (stop) {
        stop_fx_p10(ctx, self, 0);
        stop_fx_p10(ctx, self, 1);
        stop_fx_p10(ctx, self, 2);
    }
}

/* Section 11: field particle slots 4/5 (+0x4AC, while +0x4A8 and the fade +0x4E8 is below
 * r2-0x43DC) and, for empty figures, slot 3 at +0x4DC; then virtual +0x3C(self, self). */
static void fig_field_fx_p10(CPUState* ctx, u32 self) {
    set_fpr(ctx, 1, g_f32(ctx, self + FIG_FADE));
    set_fpr(ctx, 0, g_f32(ctx, G_F32_0_99_2F64));
    if (ctx->fpr[1] < ctx->fpr[0] && map_folder_p10(ctx, self) && g_u32(ctx, self + FIG_FIELD_FX_ON)) {
        start_fx_p10(ctx, self, 4, self + FIG_FIELD_FX_POS);
        start_fx_p10(ctx, self, 5, self + FIG_FIELD_FX_POS);
        if (card_empty_p10(ctx, self)) start_fx_p10(ctx, self, 3, self + FIG_TRAIL_ORIGIN);
    } else {
        if (card_empty_p10(ctx, self)) stop_fx_p10(ctx, self, 3);
        stop_fx_p10(ctx, self, 4);
        stop_fx_p10(ctx, self, 5);
    }
    guest_call(ctx, virtual_method(ctx, self, 0x3C), self, self);
}

/* pick the cursor highlight colour: inner band (r2-0x43D4 from the edge) bright, else dimmer */
static void fig_set_highlight_p10(CPUState* ctx, u32 self) {
    set_fpr(ctx, 0, g_f32(ctx, G_F32_5_0_2F6C));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] + ctx->fpr[2]));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
    guest_call(ctx, PSO3_TCFigureCreatureBase_SetHighlight168, self, ctx->fpr[0] < ctx->fpr[4] ? 0xFFD8D8D8u : 0xFFB4B4B4u);   /* SetHighlight168 */
}

/* Section 12: in camera mode 4 (byte 0x804D717A) build the visible window from the global 6CE0
 * value (four wrapped coordinates: value * r2-0x43A0 + 0x80419224[i], modulo 64, minus r2-0x439C)
 * and highlight the figure when its x position +0x174 lies in the band near either edge. */
static void fig_highlight_p10(CPUState* ctx, u32 self, u32 sp) {
    static const u16 dest[4] = { 0x20, 0x18, 0x24, 0x1C };
    static const u16 slot_a[4] = { 0xF0, 0x100, 0x118, 0x130 }, slot_b[4] = { 0xF8, 0x110, 0x128, 0x140 };
    static const u16 slot_i[4] = { 0xE8, 0x108, 0x120, 0x138 };
    if (g_u8(ctx, G_LIVE_TCARD_DEMO_RECORD + 0x112) != 4) return;
    for (u32 i = 0; i < 4; i++) {
        const u32 value = guest_call(ctx, PSO3_TCFigureCreatureBase_GetGlobal6CE0);                   /* GetGlobal6CE0 */
        const double bias = read_f64(ctx, G_GAME_MAGIC_S32_G);
        set_fpr_ps0(ctx, 4, bias);
        set_fpr(ctx, 2, g_f32(ctx, G_F32_0_25_2FA0));
        set_fpr_ps0(ctx, 0, magic107(ctx, sp + slot_a[i], value ^ 0x80000000u));
        set_fpr(ctx, 1, g_f32(ctx, G_CREATURE_FX_FLOAT_TABLE + i * 4));
        set_fpr(ctx, 3, round_to_single(ctx->fpr[0] - bias));
        set_fpr(ctx, 0, g_f32(ctx, G_F32_32_0_2FA4));
        fmadds_to_fpr(ctx, 1, ctx->fpr[3], ctx->fpr[2], ctx->fpr[1]);
        const s32 cell = (s32)fctiwz_store107(ctx, 1, ctx->fpr[1], sp + slot_i[i]);
        const s32 wrapped = cell % 64;
        set_fpr_ps0(ctx, 1, magic107(ctx, sp + slot_b[i], (u32)wrapped ^ 0x80000000u));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
        write_f32(ctx, sp + dest[i], ctx->fpr[0]);
    }
    guest_call(ctx, PSO3_TCFigureCreatureBase_ClearHighlight168, self);                                   /* ClearHighlight168 */
    set_fpr(ctx, 1, g_f32(ctx, G_F32_4_53125));
    for (u32 off = 0; off < 8; off += 4) {
        set_fpr(ctx, 3, g_f32(ctx, sp + 0x18 + off));
        set_fpr(ctx, 2, g_f32(ctx, sp + 0x20 + off));
        if (ctx->fpr[3] > ctx->fpr[2]) {
            set_fpr(ctx, 0, round_to_single(ctx->fpr[3] - ctx->fpr[2]));
        } else {
            set_fpr(ctx, 0, g_f32(ctx, G_F32_64_0_2FA8));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] + ctx->fpr[2]));
        }
        write_f32(ctx, sp + 0x10 + off, ctx->fpr[0]);
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[2]));
        set_fpr(ctx, 4, g_f32(ctx, self + FIG_POS));
        if (ctx->fpr[0] < ctx->fpr[4]) {
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x10 + off));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[2] + ctx->fpr[0]));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
            if (ctx->fpr[4] < ctx->fpr[0]) { fig_set_highlight_p10(ctx, self); return; }
        }
        set_fpr(ctx, 0, g_f32(ctx, sp + 0x10 + off));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[3] - ctx->fpr[0]));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[2]));
        if (ctx->fpr[0] < ctx->fpr[4]) {
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[3]));
            if (ctx->fpr[4] < ctx->fpr[0]) { fig_set_highlight_p10(ctx, self); return; }
        }
    }
}

/* Section 13: model tint. Start from +0x168; drop its alpha unless the owner's animation (kind <= 2)
 * is playing or, for a defending/flagged card, the r13-0x4000 global keeps it; virtual +0x8C sees
 * the tint and +0x164 eases toward it (Color_LerpARGB, r2-0x4400). */
static void fig_tint_p10(CPUState* ctx, u32 self, u32 sp) {
    g_w32(ctx, sp + 8, g_u32(ctx, self + FIG_TINT_TARGET));
    const u32 item = frame_item_p10(ctx, self);
    const u32 owner = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, item, 0xFFFFFFFFu);
    int keep = 0;
    if (owner) {
        const s32 kind = (s32)guest_call(ctx, g_u32(ctx, g_u32(ctx, owner + 8) + 0x14), owner);
        if (kind <= 2) {
            const u32 item2 = frame_item_p10(ctx, self);
            if (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying_8021CB48, item2)) keep = 1;
        }
    }
    if (!keep) {
        int test = 0;
        const u32 slot = guest_call(ctx, FN7_SLOT_OBJ, self, 0xFFFFFFFFu);
        if (guest_call(ctx, PSO3_ActionPool_ResolveDefenseTargets_Thunk, slot) || (g_u32(ctx, slot_sub_p10(ctx, self) + SLOTDATA_FLAGS) & 2)) {   /* ResolveDefenseTargets_Thunk */
            const s32 left = g_s32(ctx, self + FIG_APPEAR_TIMER);
            if (left >= 3 || left == 0) test = 1;
        }
        if (!test || guest_call(ctx, PSO3_Global_Test4000)) g_w32(ctx, sp + 8, g_u32(ctx, sp + 8) & 0x00FFFFFFu);
    }
    guest_call(ctx, virtual_method(ctx, self, 0x8C), self, sp + 8);
    const u32 from = g_u32(ctx, self + FIG_COLOR), to = g_u32(ctx, sp + 8);
    set_fpr(ctx, 1, g_f32(ctx, G_POOL_SHARD_DIV_4400));
    g_w32(ctx, self + FIG_COLOR, guest_call(ctx, PSO3_Color_LerpARGB_80228724, from, to));
}

/* Section 14: refresh the name panel +0x114: card info, unit scale, white particle colour, and the
 * label (the card name from its record, +4 or +0xA0 by the r13-0x5A04 language; the owner player's
 * name for a player card, also kept in +0x104 with +0x108 = -1, +0x10C = 0x32), then its update. */
static void fig_name_panel_p10(CPUState* ctx, u32 self, u32 sp) {
    const u32 panel = g_u32(ctx, self + FIG_LABEL);
    if (!panel) return;
    guest_call(ctx, PSO3_AeAnim_ResetChannelFrames_8024EEAC, panel);
    const u32 sub = slot_sub_p10(ctx, self);
    guest_call(ctx, PSO3_CardInfoPanel_Fill_8021F940, sub, g_u32(ctx, self + FIG_LABEL), 4, 0);
    set_fpr(ctx, 1, g_f32(ctx, G_POOL_ONE_4408));
    set_fpr_ps0(ctx, 2, ctx->fpr[1]);                                           /* fmr */
    guest_call(ctx, PSO3_CardObj_SetScale28_8024F2CC, g_u32(ctx, self + FIG_LABEL));               /* PSO3_CardObj_SetScale28(f1, f2) */
    set_fpr(ctx, 0, g_f32(ctx, G_POOL_ONE_4408));
    for (u32 k = 0; k < 16; k += 4) write_f32(ctx, sp + 0x34 + k, ctx->fpr[0]);
    guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + FIG_LABEL), sp + 0x34);
    const u32 sub2 = slot_sub_p10(ctx, self);
    const u32 record = guest_call(ctx, PSO3_CardHandle_GetRecord_801E97B0, (u32)(s32)g_s16(ctx, sub2 + 8));
    if (record) {
        u32 text = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0 ? record + 4 : record + 0xA0;
        const u32 sub3 = slot_sub_p10(ctx, self);
        if (g_s8(ctx, sub3 + 1) == 0) {
            const u32 sub4 = slot_sub_p10(ctx, self);
            const u32 name = guest_call(ctx, PSO3_Battle_GetPlayerName_801E9724, (u32)g_s8(ctx, sub4));
            if (name) text = name;
            g_w32(ctx, self + FIG_LABEL_TEXT, text);
            g_w32(ctx, self + FIG_LABEL_ARG1, 0xFFFFFFFFu);
            g_w32(ctx, self + FIG_LABEL_ARG2, 0x32);
        }
        guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk4, g_u32(ctx, self + FIG_LABEL), 3, text);
    }
    const u32 obj = g_u32(ctx, self + FIG_LABEL);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, obj) + 0x0C), obj);
}

/* Section 15: card link effect. With a link time +0x212 >= 0: arm the countdown +0x534 from +0x214
 * while the card is flagged (slot flag 2 or +0x19C bit 6), reparent the figure to the front (66D8) or
 * back (66D4) layer, and count down: create the link effect at the +0x212 moment and run particle
 * slots 0x80419190[k] inside their windows (0x8041919C[k], 0x804191A8[k]) of elapsed frames. */
static void fig_link_fx_p10(CPUState* ctx, u32 self, u32 sp) {
    if (g_s16(ctx, self + FIG_DAMAGE_LIMIT) < 0) return;
    const u32 sub = slot_sub_p10(ctx, self);
    if ((g_u32(ctx, sub + SLOTDATA_FLAGS) & 2) || (g_u32(ctx, self + FIG_FLAGS) & 0x40)) {
        if (g_u32(ctx, self + FIG_APPEAR_TIMER) == 0) g_w32(ctx, self + FIG_APPEAR_TIMER, g_u16(ctx, self + FIG_LINK_FRAMES));
    } else {
        g_w32(ctx, self + FIG_APPEAR_TIMER, 0);
    }
    const u32 sub2 = slot_sub_p10(ctx, self);
    int front;
    if (guest_call(ctx, PSO3_TableC34_LookupPair_801E9A58, (u32)(s32)g_s16(ctx, sub2 + 6), 0)) front = 1;
    else {
        const s32 left = g_s32(ctx, self + FIG_APPEAR_TIMER);
        if (left == 0) front = 0;
        else if ((s32)(g_u16(ctx, self + FIG_LINK_FRAMES) - (u32)left) > g_s16(ctx, self + FIG_DAMAGE_LIMIT)) front = 1;
        else front = left < 0;
    }
    const u32 item = frame_item_p10(ctx, self);
    const u32 layer = guest_call(ctx, front ? PSO3_Object_Get66d8 : PSO3_Object_Get66d4, item);   /* PSO3_Object_Get66d8 / Get66d4 */
    if (layer != g_u32(ctx, self + TOBJ_PARENT)) guest_call(ctx, PSO3_TObject_SetParent, self, layer);
    const s32 left = g_s32(ctx, self + FIG_APPEAR_TIMER);
    if (left <= 0) {
        for (u32 k = 0; k < 3; k++) stop_fx_p10(ctx, self, g_u32(ctx, G_CREATURE_FX_MODE_TABLE + k * 4));
        return;
    }
    g_w32(ctx, self + FIG_APPEAR_TIMER, (u32)(left - 1));
    const s32 now = g_s32(ctx, self + FIG_APPEAR_TIMER);
    const s32 elapsed = (s32)(g_u16(ctx, self + FIG_LINK_FRAMES) - (u32)now);
    if (now == 0) g_w32(ctx, self + FIG_APPEAR_TIMER, 0xFFFFFFFFu);
    const s32 moment = g_s16(ctx, self + FIG_DAMAGE_LIMIT);
    if (elapsed == moment) guest_call(ctx, PSO3_TCFigureEffect_CreateFromCardSlot, self, g_u16(ctx, self + FIG_LINK_FRAMES) - (u32)moment);   /* TCFigureEffect_CreateFromCardSlot */
    for (u32 k = 0; k < 3; k++) {
        if (elapsed > g_s32(ctx, G_CREATURE_FX_START_FRAME_TABLE + k * 4) && elapsed < g_s32(ctx, G_CREATURE_FX_END_FRAME_TABLE + k * 4)) {
            guest_call(ctx, FN7_VEC3_COPY, sp + 0x28, self + FIG_POS);
            if (g_s32(ctx, G_CREATURE_FX_MODE_TABLE + k * 4) == 2) {
                const double ubias = read_f64(ctx, G_GAME_MAGIC_U32_F);
                set_fpr_ps0(ctx, 2, ubias);
                set_fpr(ctx, 3, g_f32(ctx, G_F_ONE));
                set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0x140, g_u16(ctx, self + FIG_HEIGHT)));
                set_fpr(ctx, 0, g_f32(ctx, sp + 0x2C));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ubias));
                fmadds_to_fpr(ctx, 0, ctx->fpr[3], ctx->fpr[1], ctx->fpr[0]);
            } else {
                set_fpr(ctx, 1, g_f32(ctx, sp + 0x2C));
                set_fpr(ctx, 0, g_f32(ctx, G_F32_10_0_2F88));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
            }
            write_f32(ctx, sp + 0x2C, ctx->fpr[0]);
            start_fx_p10(ctx, self, g_u32(ctx, G_CREATURE_FX_MODE_TABLE + k * 4), sp + 0x28);
        } else {
            stop_fx_p10(ctx, self, g_u32(ctx, G_CREATURE_FX_MODE_TABLE + k * 4));
        }
    }
}

/* figure fields used by the per-frame update */
enum {
    FIG_VF_TARGET_HEIGHT = 0x90, /* virtual method: height to ease toward (-> f1) */
    FIG_VF_AFTER_UPDATE = 0xB8,  /* virtual method run at the end of the update */
    STK_UPD_HEADING  = 0x8C,    /* heading triple copied from FIG_ROT */
    STK_UPD_TARGET   = 0x98,    /* final target position */
    STK_UPD_WAYPOINT = 0xA4,    /* current waypoint position */
};
#define POOL_EASE_UP_43E4   G_F_ALT   /* f32 0.1: easing speed when rising */
#define POOL_EASE_DOWN_4400 G_POOL_SHARD_DIV_4400   /* f32 0.2: easing speed when falling */
#define POOL_DAMP_43D8      CONST_POOL(-0x43D8)   /* f32 0.6: velocity damping per frame */
/* PSO3_TCFigureCreatureBase_Update (8020E7A4, 1681 instructions). r3 figure.
 * The per-frame update of a battle figure. Bails out without an owner card (or its object). Then:
 * board height refresh (+0x170), aura slot 3, frame counter +0x1D4, the appear wait (+0x100 == 0,
 * returns), virtual +0x90 eased into +0x1E8, velocity integration (+0x1DC damped by r2-0x43D8), the
 * current path command or the idle pose, walking, heading, motion flags and per-frame hooks, fades
 * and scale, charge and field particles, the edge highlight, the tint, the name panel, the link
 * effect, and finally virtual +0xB8. */
void port_TCFigureCreatureBase_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x190);
    FigMove_p10 m;
    /* no owner card (or its object): nothing to update */
    guest_call(ctx, PSO3_Thunk_801960f0_801B3D80, 0x1F);
    if (!owner_card_p10(ctx, self)) goto done;
    {
        const u32 card = owner_card_p10(ctx, self);
        if (!guest_call(ctx, PSO3_TObject_CallVf12_801DD254, card, 0xFFFFFFFFu)) goto done;
    }
    /* floor height, aura, frame counter; a figure that has not appeared only waits for its turn */
    if (guest_call(ctx, PSO3_Battle_GetGlobal4900, 0xFFFFFFFFu) && g_u32(ctx, self + FIG_BOARD_PENDING)) fig_board_height_p10(ctx, self, sp);
    fig_aura_p10(ctx, self, sp);
    g_w32(ctx, self + FIG_FRAME, g_u32(ctx, self + FIG_FRAME) + 1);
    if (g_u32(ctx, self + FIG_ACTIVE) == 0) {
        fig_wait_appear_p10(ctx, self);
        goto done;
    }

    /* ease +0x1E8 toward virtual +0x90 (rising r2-0x43E4, falling r2-0x4400) */
    guest_call(ctx, virtual_method(ctx, self, FIG_VF_TARGET_HEIGHT), self);
    set_fpr(ctx, 2, g_f32(ctx, self + FIG_HEIGHT_A));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[2]));
    set_fpr(ctx, 1, g_f32(ctx, CONST_POOL(ctx->fpr[1] > ctx->fpr[2] ? -0x43E4 : -0x4400)));
    fmadds_to_fpr(ctx, 0, ctx->fpr[1], ctx->fpr[0], ctx->fpr[2]);
    write_f32(ctx, self + FIG_HEIGHT_A, ctx->fpr[0]);

    /* integrate the velocity and damp it */
    set_fpr(ctx, 2, g_f32(ctx, self + FIG_POS));
    set_fpr(ctx, 0, g_f32(ctx, self + FIG_VELOCITY));
    set_fpr(ctx, 1, g_f32(ctx, POOL_DAMP_43D8));
    /* waypoint and target start at the figure, the heading triple at its rotation */
    m.self = self; m.sp = sp;
    m.gait = 0; m.walking = 0; m.facing = 0; m.ease_facing = 1; m.running = 0;
    for (u32 k = 0; k < 12; k += 4) {
        if (k) {
            set_fpr(ctx, 2, g_f32(ctx, self + FIG_POS + k));
            set_fpr(ctx, 0, g_f32(ctx, self + FIG_VELOCITY + k));
        }
        set_fpr(ctx, 0, round_to_single(ctx->fpr[2] + ctx->fpr[0]));
        write_f32(ctx, self + FIG_POS + k, ctx->fpr[0]);
    }
    for (u32 k = 0; k < 12; k += 4) {
        set_fpr(ctx, 0, g_f32(ctx, self + FIG_VELOCITY + k));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
        write_f32(ctx, self + FIG_VELOCITY + k, ctx->fpr[0]);
    }
    guest_call(ctx, FN7_VEC3_COPY, sp + STK_UPD_WAYPOINT, self + FIG_POS);             /* waypoint */
    guest_call(ctx, FN7_VEC3_COPY, sp + STK_UPD_TARGET, self + FIG_POS);             /* target */
    m.near = g_f32(ctx, G_F_OFFSET_XY);
    m.far = 0.0;
    for (u32 k = 0; k < 12; k += 4) g_w32(ctx, sp + STK_UPD_HEADING + k, g_u32(ctx, self + FIG_ROT + k));   /* heading triple */

    /* movement: the current path command or the idle pose, then walk / heading */
    if (g_u32(ctx, self + FIG_PATH_COMMAND)) fig_path_command_p10(ctx, &m);
    else fig_idle_p10(ctx, &m);
    if (m.walking) fig_apply_walk_p10(ctx, &m);
    if (m.facing) fig_apply_heading_p10(ctx, &m);
    /* motion flags, fades, particles, highlight, tint, name panel, link effect */
    fig_state_flags_p10(ctx, self, sp, m.gait);
    fig_fade_p10(ctx, self, sp);
    fig_charge_p10(ctx, self, sp);
    fig_field_fx_p10(ctx, self);
    fig_highlight_p10(ctx, self, sp);
    fig_tint_p10(ctx, self, sp);
    fig_name_panel_p10(ctx, self, sp);
    fig_link_fx_p10(ctx, self, sp);
    guest_call(ctx, virtual_method(ctx, self, FIG_VF_AFTER_UPDATE), self);
done:
    port_frame_leave(ctx, 0x190);
}

/* TScreenFlashEffect fields */
enum {
    FLASH_FRAME     = 0x1C,   /* script frame */
    FLASH_SCRIPT    = 0x20,   /* -> effect script (commands from +0x1C) */
    FLASH_ENABLED   = 0x28,   /* set / cleared by commands 7 / 8 */
    FLASH_VALUE     = 0x2C,   /* value of the command 3 at the current frame */
    FLASH_IDS       = 0x30,   /* s32[16]: particle id wanted per slot (-1 = none) */
    FLASH_PREV_IDS  = 0x70,   /* s32[16]: particle id the slot was created with */
    FLASH_FX        = 0xB0,   /* [16]: particle objects */
    FLASH_ENDED     = 0xF0,   /* non-zero: the script is over */
    FLASH_END_TIMER = 0xF4,   /* frames since the end */
    FSCRIPT_CMDS    = 0x1C,   /* script: first command */
    FCMD_KIND       = 0x00,   /* s16 command kind */
    FCMD_LENGTH     = 0x02,   /* s16 frames the command takes */
    FCMD_VALUE      = 0x04,   /* command value */
    FCMD_SLOT       = 0x08,   /* command particle slot */
    FCMD_SIZE       = 0x0C,
    FCMD_SET_VALUE  = 3, FCMD_PLAY_SE = 4, FCMD_SET_ID = 5, FCMD_CLEAR_ID = 6,
    FCMD_ENABLE = 7, FCMD_DISABLE = 8, FCMD_END_CAMERA = 0xD, FCMD_END = 0xE,
    FLASH_FX_RAISED = 0x2C,   /* particle id spawned / followed 26 units higher */
    FLASH_FX_LOWERED = 0xC3,  /* particle id spawned 40 units lower */
    STK_FLASH_FOLLOW   = 0x08,   /* follow point */
    STK_FLASH_FOLLOW_Y = 0x0C,
    STK_FLASH_ANGLE    = 0x14,   /* zero rotation for the particle */
    STK_FLASH_SPAWN    = 0x20,   /* spawn point */
    STK_FLASH_SPAWN_Y  = 0x24,
};
#define FLASH_SPAWN_POINT  G_FLASH_SPAWN_POINT   /* point (in the camera counter's space) the particles spawn at */
#define FLASH_FOLLOW_POINT G_FLASH_FOLLOW_POINT   /* point live particles follow */
#define POOL_RAISE_3504    CONST_POOL(-0x3504)   /* f32 26.0 */
#define POOL_LOWER_3500    CONST_POOL(-0x3500)   /* f32 40.0 */
/* BattlePlayerObj fields (named in readability round 3). */
enum {
    PLAYER_VF_BATTLE_STATE = 0x14,   /* vtable slot: battle state of the player object (s32) */
    PLAYER_VF_ADD_ANIM_FLAGS = 0x3C,   /* vtable slot: fills the anim flag word (r5 ptr) for seat */
};

/* TCAeFrm fields (named in readability round 3). */
enum {
    FRM_HIGHLIGHT_OFF = 0x8C,   /* u32 set to 1 by SetHighlight(frame, 0) */
    CARDUI_FLAG_138 = 0x138,   /* word set to 1 by the figure event (init 0) */
};

/* CardSlotState fields (named in readability round 3). */
enum {
    CS_COUNT = 0x18,   /* s8 count of the card state's refs (ids at +8) */
};

/* PSO3_TScreenFlashEffect_Update (802CF114, 225 instructions). r3 flash effect.
 * Run the effect script (+0x20, commands of 12 bytes at +0x1C: kind, length, value, slot) up to the
 * current frame +0x1C: kind 5/6 set or clear the particle id of slot +0x30[n], 7/8 set/clear +0x28.
 * Then (re)create each of the 16 particle slots whose id changed (+0x30 vs +0x70; object +0xB0) at the
 * camera point 0x804812D4 (ids 0x2C/0xC3 raised/lowered) and keep the live ones on point 0x804812E0.
 * The command at the current frame: 0xD ends the card camera, 4 plays a sound, 3 sets +0x2C. Before the
 * end advance the frame; at the end (+0xF0 set) count +0xF4 and delete the effect after 0x25A frames
 * once the camera has returned (frame 0x12C onward, or the 0x200 flag of the first player). */
void port_TScreenFlashEffect_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* run the script up to the current frame: commands 5/6 set or clear the particle id of a slot, 7/8 enable / disable */
    const u32 script = g_u32(ctx, self + FLASH_SCRIPT);
    s32 frame = g_s32(ctx, self + FLASH_FRAME);
    /* the original first walks the script's +0x18 list the same way and discards the result (reads only) */
    u32 entry = g_u32(ctx, script + FSCRIPT_CMDS);
    for (;;) {
        const s32 kind = g_s16(ctx, entry);
        if (kind >= FCMD_END || g_s16(ctx, entry + FCMD_LENGTH) > frame) break;
        switch (kind) {
        case FCMD_SET_ID: g_w32(ctx, self + FLASH_IDS + g_u32(ctx, entry + FCMD_SLOT) * 4, g_u32(ctx, entry + FCMD_VALUE)); break;
        case FCMD_CLEAR_ID: g_w32(ctx, self + FLASH_IDS + g_u32(ctx, entry + FCMD_SLOT) * 4, 0xFFFFFFFFu); break;
        case FCMD_ENABLE: g_w32(ctx, self + FLASH_ENABLED, 1); break;
        case FCMD_DISABLE: g_w32(ctx, self + FLASH_ENABLED, 0); break;
        default: break;
        }
        frame -= g_s16(ctx, entry + FCMD_LENGTH);
        entry += FCMD_SIZE;
    }
    /* every particle slot: recreate the particle when its id changed, keep live ones on the follow point */
    for (u32 i = 0; i < 16; i++) {
        const u32 slot = self + i * 4;
        ctx->gpr[3] = g_u32(ctx, slot + FLASH_IDS);
        if (g_u32(ctx, slot + FLASH_IDS) != g_u32(ctx, slot + FLASH_PREV_IDS)) {
            const u32 old = g_u32(ctx, slot + FLASH_FX);
            ctx->gpr[3] = old;
            if (old) {
                guest_call(ctx, virtual_method(ctx, old, 8), old, 1);
                g_w32(ctx, slot + FLASH_FX, 0);
            }
            if (g_s32(ctx, slot + FLASH_IDS) >= 0) {
                const u32 counter = guest_call(ctx, PSO3_CineFigure_GetMotionFrameCounter_802CF498);
                if (counter) {
                    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, counter, FLASH_SPAWN_POINT, sp + STK_FLASH_SPAWN);
                    g_w32(ctx, sp + STK_FLASH_ANGLE, 0);
                    g_w32(ctx, sp + 0x18, 0);
                    g_w32(ctx, sp + 0x1C, 0);
                    const s32 id = g_s32(ctx, slot + FLASH_IDS);
                    if (id == FLASH_FX_LOWERED || id == FLASH_FX_RAISED) {
                        set_fpr(ctx, 1, g_f32(ctx, sp + STK_FLASH_SPAWN_Y));
                        if (id == FLASH_FX_RAISED) {
                            set_fpr(ctx, 0, g_f32(ctx, POOL_RAISE_3504));
                            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
                        } else {
                            set_fpr(ctx, 0, g_f32(ctx, POOL_LOWER_3500));
                            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
                        }
                        write_f32(ctx, sp + STK_FLASH_SPAWN_Y, ctx->fpr[0]);
                    }
                    const u32 fx = guest_call(ctx, PSO3_ParticleCtrl_Create, sp + STK_FLASH_SPAWN, sp + STK_FLASH_ANGLE, g_u32(ctx, slot + FLASH_IDS), 0);
                    g_w32(ctx, slot + FLASH_FX, fx);
                    const u32 created = g_u32(ctx, slot + FLASH_FX);
                    ctx->gpr[3] = created;
                    if (created) guest_call(ctx, PSO3_TObject_SetParent, created, self);
                }
            }
            g_w32(ctx, slot + FLASH_PREV_IDS, g_u32(ctx, slot + FLASH_IDS));
        }
        if (g_u32(ctx, slot + FLASH_FX)) {
            const u32 counter = guest_call(ctx, PSO3_CineFigure_GetMotionFrameCounter_802CF498);
            if (counter) {
                guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, counter, FLASH_FOLLOW_POINT, sp + STK_FLASH_FOLLOW);
                if (g_s32(ctx, slot + FLASH_IDS) == FLASH_FX_RAISED) {
                    set_fpr(ctx, 1, g_f32(ctx, sp + STK_FLASH_FOLLOW_Y));
                    set_fpr(ctx, 0, g_f32(ctx, POOL_RAISE_3504));
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
                    write_f32(ctx, sp + STK_FLASH_FOLLOW_Y, ctx->fpr[0]);
                }
                guest_call(ctx, PSO3_TObj_SetPos70, g_u32(ctx, slot + FLASH_FX), sp + STK_FLASH_FOLLOW);
            }
        }
    }
    /* the command at the current frame: 0xD ends the card camera, 4 plays a sound, 3 sets the value */
    if (g_s16(ctx, entry) == FCMD_END_CAMERA) {
        if ((guest_call(ctx, PSO3_TCameraCtrl_GetCurrentMode) & 0xFFFF) == 5) {
            guest_call(ctx, PSO3_TCameraCtrl_CommitModeChange);
            guest_call(ctx, PSO3_TCardCameraDirector_SetMode_Thunk2, 0, 1);
        }
        g_w32(ctx, G_GAME_MOTION_CLIP, 0);
    }
    if (g_s16(ctx, entry) == FCMD_PLAY_SE) guest_call(ctx, PSO3_SE_Play_80130608, g_u32(ctx, entry + FCMD_VALUE), 0, 0, 0);
    g_w32(ctx, self + FLASH_VALUE, g_s16(ctx, entry) == FCMD_SET_VALUE ? g_u32(ctx, entry + FCMD_VALUE) : 0);
    /* before the end advance the frame; at the end delete the effect after 0x25A frames once the camera is back */
    if (g_s16(ctx, entry) < FCMD_END) {
        const u32 f = g_u32(ctx, self + FLASH_FRAME);
        ctx->gpr[3] = f;
        g_w32(ctx, self + FLASH_FRAME, f + 1);
    } else if (g_u32(ctx, self + FLASH_ENDED)) {
        const u32 t = g_u32(ctx, self + FLASH_END_TIMER);
        ctx->gpr[3] = t;
        g_w32(ctx, self + FLASH_END_TIMER, t + 1);
        if (g_u32(ctx, G_GAME_MOTION_CLIP) == self) g_w32(ctx, G_GAME_MOTION_CLIP, 0);
        if ((guest_call(ctx, PSO3_TCameraCtrl_GetCurrentMode) & 0xFFFF) == 5) guest_call(ctx, PSO3_TCameraCtrl_CommitModeChange);
        const u32 table = guest_call(ctx, PSO3_Table8046d298_Get8, 0);
        u32 first = 0;
        if (table) first = guest_call(ctx, PSO3_Obj_GetA8, table);
        if (g_s32(ctx, self + FLASH_END_TIMER) <= 0x12C) {
            if (!first) goto done;
            const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, first);
            if (!(guest_call(ctx, PSO3_Object_Get14_801DEA34, sub) & 0x200)) goto done;
        }
        const s32 t2 = g_s32(ctx, self + FLASH_END_TIMER);
        if (t2 > 0x25A) guest_call(ctx, FN7_MARK_DELETE, self);
        else if (t2 < 0x24E) g_w32(ctx, self + FLASH_END_TIMER, 0x24E);
    }
done:
    port_frame_leave(ctx, 0x50);
}
/* ===================================================================================== */
/* Stage child host: per-frame update and constructor; figure attack aiming               */
/* ===================================================================================== */

static u32 vf12_p11(CPUState* ctx, u32 host, u32 index) { return guest_call(ctx, PSO3_TObject_CallVf12_801DD254, host, index); }
static u32 vf13_p11(CPUState* ctx, u32 host, u32 index) { return guest_call(ctx, PSO3_TObject_CallVf13_801DD284, host, index); }
static u32 sub20_p11(CPUState* ctx, u32 host) { return guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, host); }
static int interactive_p11(CPUState* ctx, u32 host) { return guest_call(ctx, PSO3_StageComp_ChildHost_IsStageInteractive_80216794, host) != 0; }          /* IsStageInteractive */
/* battle state of a player object: its virtual +0x14 through the table at +8 */
static s32 pstate_p11(CPUState* ctx, u32 player) {
    return (s32)guest_call(ctx, g_u32(ctx, g_u32(ctx, player + 8) + PLAYER_VF_BATTLE_STATE), player);
}
/* virtual function of a card frame through its table at +0x88 */
static u32 virtual_method_2(CPUState* ctx, u32 frame, u32 slot) { return g_u32(ctx, g_u32(ctx, frame + AEFRM_VTABLE) + slot); }
/* card frame registered for a card id (PSO3_BattleCtx_GetSlotEntry5910) */
static u32 slot_entry_p11(CPUState* ctx, u32 host, s32 id) { return guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, host, (u32)id); }
/* owning seat of a card frame: signed byte 0 of its slot data, or `fallback` when not 0..3 */
static s32 owner_p11(CPUState* ctx, u32 frame, s32 fallback) {
    const s32 owner = g_s8(ctx, guest_call(ctx, FN7_SLOT_SUB, frame));
    return (owner < 0 || owner >= 4) ? fallback : owner;
}
/* the seat flag (+0x5DC4) of the seat a battle player sits in (PSO3_Card_GetSeatIndex) */
static int seat_shown_p11(CPUState* ctx, u32 host, u32 player) {
    const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, player);
    return g_u32(ctx, host + (u32)(seat * 4) + HOST_SEAT_SHOWN) != 0;
}
/* while actions are still running only card positions 1..6 are refreshed */
static int skip_slot_p11(u32 pending, s32 i) { return pending && (i < 1 || i >= 7); }
/* the overall battle state (CallVf12(-1)) keeps the per-seat rule flags off: below 3, 10 and up, or 8 */
static int phase_blocks_p11(CPUState* ctx, u32 host) {
    if (!vf12_p11(ctx, host, 0xFFFFFFFFu)) return 0;
    if (pstate_p11(ctx, vf12_p11(ctx, host, 0xFFFFFFFFu)) < 3) return 1;
    if (pstate_p11(ctx, vf12_p11(ctx, host, 0xFFFFFFFFu)) >= 10) return 1;
    return pstate_p11(ctx, vf12_p11(ctx, host, 0xFFFFFFFFu)) == 8;
}
/* 1 when CallVf13(seat) exists and is out of opponents (PSO3_BattlePlayer_IsOutOfOpponents) */
static u32 beaten_p11(CPUState* ctx, u32 host, u32 seat) {
    if (!vf13_p11(ctx, host, seat)) return 0;
    return guest_call(ctx, PSO3_BattlePlayer_IsOutOfOpponents, vf13_p11(ctx, host, seat)) != 0;
}

/* per-seat display flags (+0x5DE4) of one seat during the input phase: merge the figure animation
 * flags of every battle player, then add the rule and chat flags. Also tracks the seat's player-set
 * nibble (+0x5E08) and respawns the seat's player-set objects when it changes. */
static void seat_flags_p11(CPUState* ctx, u32 host, u32 sp, u32 list, s32 count, u32 seat, u32 cleared) {
    const u32 off = seat * 4;
    if (interactive_p11(ctx, host)) {
        const u32 player = vf13_p11(ctx, host, seat);
        const u32 obj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, seat);
        if (player && obj) {
            g_w32(ctx, host + off + HOST_SEAT_SHOWN, 1);
            g_w32(ctx, host + off + HOST_SEAT_ACTION_OPEN, guest_call(ctx, PSO3_Battle_IsPlayerActionPhaseOpen, seat, 1));   /* IsPlayerActionPhaseOpen */
        } else {
            g_w32(ctx, host + off + HOST_SEAT_SHOWN, 0);
            if (obj) g_w32(ctx, host + off + HOST_SEAT_ACTION_OPEN, guest_call(ctx, PSO3_Battle_IsPlayerActionPhaseOpen, seat, 1));
            else g_w32(ctx, host + off + HOST_SEAT_ACTION_OPEN, 0);
        }
    }
    u32 flags = 0;
    for (s32 k = 0; k < count; k++) {
        const u32 player = g_u32(ctx, list + (u32)k * 4);
        u32 f = guest_call(ctx, PSO3_StageComp_ChildHost_GetFigureAnimFlags, host, seat, player);          /* GetFigureAnimFlags */
        if (!seat_shown_p11(ctx, host, player)) f &= ~0x200u;
        if (!(f & 0x80)) flags |= f;
    }
    for (s32 k = 0; k < count; k++) {
        const u32 player = g_u32(ctx, list + (u32)k * 4);
        g_w32(ctx, sp + 0x14, flags);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, player + 8) + PLAYER_VF_ADD_ANIM_FLAGS), player, seat, sp + 0x14);
        if (seat_shown_p11(ctx, host, player)) flags = g_u32(ctx, sp + 0x14);
        else flags = (g_u32(ctx, sp + 0x14) & ~0x200u) | (flags & 0x200u);
    }
    if (flags & 0x100) flags = 0x100;
    flags |= 0x100;
    if (flags & 0x200) flags &= 0xFFFE6FE1u;
    if (g_u32(ctx, host + HOST_BATTLE_PHASE)) flags |= 0x2000;
    u32 respawn = 0;
    if ((flags & 0x20) || (interactive_p11(ctx, host) && flags != 0x80)) {
        if (guest_call(ctx, PSO3_CheckThresholdForIndex_802537A0, g_u32(ctx, guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, host) + 0xB8))) flags |= 0x40;   /* CheckThresholdForIndex(GetWord0()->b8) */
        for (u32 i = 0; i < 4; i++) {
            /* PSO3_PlayerBattleCtx_GetIfNotInBattle, then PSO3_ChatTarget_IsBusy on it */
            if (guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, i) && guest_call(ctx, PSO3_ChatTarget_IsBusy)) flags &= 0xFFFFFBBFu;
        }
        if (guest_call(ctx, PSO3_Battle_PlayerQueryIfPresent_801EB364, seat) && (flags & 0x20000)) flags |= 4;   /* PlayerQueryIfPresent */
        if (!(flags & 0x20) && !phase_blocks_p11(ctx, host)) {
            const u32 shown = host + off + HOST_SEAT_SHOWN;
            if (g_u32(ctx, shown) && guest_call(ctx, PSO3_GameData_TestFlags10_ThunkG, seat)) flags |= 0x18002;    /* TestFlags10_ThunkG */
            if (!g_u32(ctx, shown) && guest_call(ctx, PSO3_GameData_TestFlags10_ThunkH, seat)) flags |= 0x18003;   /* TestFlags10_ThunkH */
            if (g_u32(ctx, shown) && guest_call(ctx, PSO3_GameData_TestFlags10_ThunkI, seat)) flags |= 0x400;      /* TestFlags10_ThunkI */
            if (g_u32(ctx, shown) && guest_call(ctx, PSO3_GameData_TestFlags10_ThunkK, seat)) flags |= 0x1000;     /* TestFlags10_ThunkK */
        }
        g_w32(ctx, host + off + HOST_SEAT_FLAGS, flags);
    }
    u32 nibble = guest_call(ctx, PSO3_AI_Sim_GetPlayerField224LowNibble, vf12_p11(ctx, host, seat), seat);   /* GetPlayerField224LowNibble */
    if (cleared) nibble = 0;
    const u32 at = host + off + HOST_SET_STATE;
    if (g_u32(ctx, at) != nibble) {
        respawn = 1;
        g_w32(ctx, host + HOST_INTERACTIVE, 0);
    }
    g_w32(ctx, at, nibble);
    if (respawn) guest_call(ctx, PSO3_StageComp_ChildHost_SpawnPlayerSetObjects, host, seat);                /* SpawnPlayerSetObjects */
}

/* idle animations of the two cards of each seat (+0x64E0 animators, results +0x65C0) plus the seat's
 * idle block (+0x64C0/+0x65E0/+0x64D0) and its player's two states (+0x66B0/+0x66C0) */
static void seat_idle_p11(CPUState* ctx, u32 host) {
    const u32 not_interactive = !interactive_p11(ctx, host);
    for (u32 seat = 0; seat < 4; seat++) {
        u32 ready = 0;
        const u32 obj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, seat);
        if (obj) {
            const s32 st = pstate_p11(ctx, obj);
            if (st == 2 || st >= 4 || st < 1) ready = 1;
            else if (st == 3) ready = guest_call(ctx, PSO3_Battle_GetActivePlayerBlock, seat);   /* GetActivePlayerBlock */
            else ready = guest_call(ctx, PSO3_Battle_AllPlayersFlag8_801EA624, seat);               /* AllPlayersFlag8 */
        }
        if (not_interactive && (!obj || pstate_p11(ctx, obj) != 1)) continue;
        const u32 quiet = ready == 0;
        u32 finished = 1, holding = 0;
        for (u32 j = 0; j < 2; j++) {
            const u32 card = guest_call(ctx, PSO3_CardMgr_GetPlayerCardObj, vf12_p11(ctx, host, seat), j, seat);   /* CardMgr_GetPlayerCardObj */
            const u32 slot = guest_call(ctx, PSO3_Battle_GetPlayerSlotPtr, vf12_p11(ctx, host, seat), j, seat);   /* Battle_GetPlayerSlotPtr */
            const u32 anim = host + seat * 0x38 + j * 0x1C + 0x64E0;
            const u32 pick = guest_call(ctx, PSO3_StageComp_ChildHost_PickIdleAnim, anim, card - slot, quiet, card, slot != 0 ? 1u : 0u);   /* PickIdleAnim */
            g_w32(ctx, host + seat * 8 + j * 4 + HOST_IDLE_PICK, pick);
            if (!guest_call(ctx, PSO3_StageComp_ChildHost_IsIdleAnimFinished, anim)) finished = 0;         /* IsIdleAnimFinished */
            if (guest_call(ctx, PSO3_StageComp_ChildHost_IsIdleAnimHolding, anim)) holding = 1;           /* IsIdleAnimHolding */
        }
        const u32 row = host + seat * 4;
        if (finished) {
            g_w32(ctx, row + HOST_SEAT_ACTIVE_BLOCK, guest_call(ctx, PSO3_Battle_GetPlayerBlockIfActive, seat));   /* GetPlayerBlockIfActive */
            g_w32(ctx, row + HOST_SEAT_IDLE_DONE, 1);
        } else {
            g_w32(ctx, row + HOST_SEAT_ACTIVE_BLOCK, 0);
            g_w32(ctx, row + HOST_SEAT_IDLE_DONE, 0);
        }
        g_w32(ctx, row + HOST_SEAT_IDLE_HOLD, holding);
        if (obj) {
            g_w32(ctx, row + HOST_SEAT_STATE, (u32)pstate_p11(ctx, obj));
            g_w32(ctx, row + HOST_SEAT_PLAYER_VF18, guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + 8) + 0x18), obj));
        } else {
            g_w32(ctx, row + HOST_SEAT_STATE, 0);
            g_w32(ctx, row + HOST_SEAT_PLAYER_VF18, 0);
        }
    }
}

/* the 4 x 32 field card frames (+0x5910): highlight the ones whose card is marked (Get54 top nibble),
 * drop the others; frames that are still shown (+0x8C) only lose that mark */
static void field_frames_p11(CPUState* ctx, u32 host, u32 motions) {
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 beaten = beaten_p11(ctx, host, seat);
        for (u32 s = 0; s < 0x20; s++) {
            const u32 at = host + seat * 0x80 + HOST_SLOT_CARDS + s * 4;
            const u32 frame = g_u32(ctx, at);
            if (!frame) continue;
            if (g_u32(ctx, frame + FRM_HIGHLIGHT_OFF) && !g_u32(ctx, frame + CARDUI_FLAG_138)) { g_w32(ctx, frame + FRM_HIGHLIGHT_OFF, 0); continue; }
            if (guest_call(ctx, PSO3_Obj_Get140, frame)) {
                const u32 link = guest_call(ctx, PSO3_Obj_Get140, frame);
                if (guest_call(ctx, virtual_method(ctx, link, 0xCC), link)) { g_w32(ctx, frame + FRM_HIGHLIGHT_OFF, 0); continue; }
            }
            if (guest_call(ctx, PSO3_Object_Get54, frame) & 0xF0000000u) {
                g_w32(ctx, host + CHILDHOST_CLEAR_B, 1);
                if (!guest_call(ctx, PSO3_Object_Check6cPositive, frame)) guest_call(ctx, PSO3_SE_Play_80130608, 0x51438u, 0, 0, 0);   /* Check6cPositive / SE_Play */
                if (!beaten) guest_call(ctx, virtual_method_2(ctx, frame, 0x24), frame, motions + 0x2404, 1, 0);
                guest_call(ctx, PSO3_TCAeFrm_SetHighlight, frame, 1, 0);
            } else {
                const u32 old = g_u32(ctx, at);
                if (old) guest_call(ctx, virtual_method_2(ctx, old, 8), old, 1);
                g_w32(ctx, at, 0);
            }
        }
    }
}

/* the 16 hand-card frames of every seat: rebuild them from the card slot states (+0x3310), set their
 * bar ratios and play their motions at the card-stack anchors */
static void hand_frames_p11(CPUState* ctx, u32 host, u32 sp, u32 motions, u32 pending) {
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 beaten = beaten_p11(ctx, host, seat);
        const u32 states = host + seat * 0x4C0, ids = host + seat * 0x20 + 0x5B10;
        for (s32 i = 0; i < 16; i++) {
            if (skip_slot_p11(pending, i)) continue;
            const u32 state = states + (u32)i * 0x4C + 0x3310;
            const u32 id_at = ids + (u32)i * 2;
            g_w16(ctx, id_at, 0xFFFF);
            g_w32(ctx, sp + 0x80 + (u32)i * 4, 0);
            guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, sp + 0xC0);
            if (state) guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, sp + 0xC0, state);
            const s32 id = g_s16(ctx, sp + 0xC8);
            if (id == -1) continue;
            g_w16(ctx, id_at, (u16)id);
            u32 frame = slot_entry_p11(ctx, host, g_s16(ctx, sp + 0xC8));
            if (!frame) {
                frame = guest_call(ctx, PSO3_StageComp_ChildHost_SpawnFromTemplateList, host, motions + 0x23A4, 0, (u32)(s32)g_s16(ctx, sp + 0xC6), seat);   /* SpawnFromTemplateList */
                guest_call(ctx, PSO3_StageComp_ChildHost_StoreCardObject, host, (u32)(s32)g_s16(ctx, sp + 0xC8), frame);   /* StoreCardObject */
                g_w32(ctx, sp + 0x80 + (u32)i * 4, 1);
                if (frame) guest_call(ctx, PSO3_TCAeFrm_SetHighlight, frame, 1, 0);
            }
            if (frame) {
                guest_call(ctx, PSO3_CardSlotState_Copy_Thunk, frame, sp + 0xC0);
                g_w32(ctx, frame + FRM_HIGHLIGHT_OFF, 1);
            }
        }
        for (s32 i = 0; i < 16; i++) {
            if (skip_slot_p11(pending, i)) continue;
            const u32 frame = slot_entry_p11(ctx, host, g_s16(ctx, ids + (u32)i * 2));
            if (!frame) continue;
            const s32 owner = owner_p11(ctx, frame, (s32)seat);
            if (!g_u32(ctx, host + HOST_INTERACTIVE)) continue;
            if (!guest_call(ctx, PSO3_StageComp_ChildHost_GetCardStackAnchor, host, sp + 0x64, sp + 0x10, (u32)i, seat, sp + 0x58)) continue;   /* GetCardStackAnchor */
            if (!(g_u32(ctx, host + (u32)owner * 4 + 0x5DE4) & g_u32(ctx, sp + 0x10))) continue;
            const u32 lit = guest_call(ctx, PSO3_Object_Check6cPositive, frame);
            const u32 owned = guest_call(ctx, PSO3_TCAeFrm_HasOwner_802132EC, frame);
            set_fpr(ctx, 1, g_f32(ctx, sp + 0x58));
            set_fpr(ctx, 2, g_f32(ctx, sp + 0x5C));
            guest_call(ctx, PSO3_Card_SetBarRatio, frame, (!lit && !owned) ? 1u : 0u);
        }
        for (s32 i = 0; i < 16; i++) {
            if (skip_slot_p11(pending, i)) continue;
            const u32 frame = slot_entry_p11(ctx, host, g_s16(ctx, ids + (u32)i * 2));
            if (!frame) continue;
            const s32 owner = owner_p11(ctx, frame, (s32)seat);
            const u32 spawned = sp + 0x80 + (u32)i * 4;
            if (g_u32(ctx, host + HOST_INTERACTIVE)
                && guest_call(ctx, PSO3_StageComp_ChildHost_GetCardStackAnchor, host, sp + 0x4C, sp + 0x0C, (u32)i, seat, sp + 0x40)
                && (g_u32(ctx, host + (u32)owner * 4 + 0x5DE4) & g_u32(ctx, sp + 0x0C))) {
                const u32 lit = guest_call(ctx, PSO3_Object_Check6cPositive, frame);
                const u32 owned = guest_call(ctx, PSO3_TCAeFrm_HasOwner_802132EC, frame);
                guest_call(ctx, PSO3_Object_Set2c, frame, g_u32(ctx, sp + 0x0C));
                guest_call(ctx, PSO3_TCAeFrm_SetHighlight, frame, 0, 0);
                if (!lit && !owned) {
                    guest_call(ctx, virtual_method_2(ctx, frame, 0x24), frame, sp + 0x4C, 1, 0);
                    continue;
                }
                int fresh_motion = g_u32(ctx, spawned) && !beaten;
                if (!fresh_motion) {
                    fresh_motion = vf13_p11(ctx, host, (u32)owner) && pstate_p11(ctx, vf13_p11(ctx, host, (u32)owner)) < 3;
                }
                if (fresh_motion) {
                    guest_call(ctx, virtual_method_2(ctx, frame, 0x24), frame, motions + 0x2410, 0, 1);
                    const u32 key = guest_call(ctx, PSO3_Object_Get66dc_8021AB20, host);
                    guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x51439u, key, 0, 0, 0);
                } else {
                    guest_call(ctx, virtual_method_2(ctx, frame, 0x24), frame, sp + 0x4C, 0, 0);
                }
                continue;
            }
            guest_call(ctx, PSO3_Object_Set2c, frame, g_u32(ctx, sp + 0x0C));     /* reads the anchor mask slot as is */
            guest_call(ctx, PSO3_TCAeFrm_SetHighlight, frame, 1, 0);
            if (g_u32(ctx, spawned) && !beaten) guest_call(ctx, virtual_method_2(ctx, frame, 0x24), frame, motions + 0x241C, 0, 0);
        }
    }
}

/* the card-state stacks of seats in states 7/8 (PSO3_Object_GetAt66b0): create missing frames and
 * fan the existing ones out from their stack anchor (step r2-0x42A4 per card) */
static void stack_frames_p11(CPUState* ctx, u32 host, u32 sp, u32 pending) {
    for (u32 seat = 0; seat < 4; seat++) {
        for (s32 i = 0; i < 16; i++) {
            if (skip_slot_p11(pending, i)) continue;
            if (guest_call(ctx, PSO3_Object_GetAt66b0_80212978, host, seat) != 7 && guest_call(ctx, PSO3_Object_GetAt66b0_80212978, host, seat) != 8) continue;
            const u32 rec = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, vf12_p11(ctx, host, seat), (u32)i, seat);    /* GetCardSlotRec */
            const u32 state = guest_call(ctx, PSO3_BattleCtx_GetCardStatePtr_Thunk, vf12_p11(ctx, host, seat), (u32)i, seat);  /* GetCardStatePtr_Thunk */
            if (!state || !rec) continue;
            const s32 n = g_s8(ctx, state + CS_COUNT);
            for (s32 k = 0; k < n; k++) {
                const u32 id_at = state + 8 + (u32)k * 2;
                const u32 frame = slot_entry_p11(ctx, host, g_s16(ctx, id_at));
                if (!frame) {
                    /* the original creates the frame but keeps the null result, so nothing else happens */
                    guest_call(ctx, PSO3_StageComp_ChildHost_CreateCardObject, host, (u32)(s32)g_s16(ctx, id_at), seat);   /* CreateCardObject */
                    continue;
                }
                g_w32(ctx, frame + FRM_HIGHLIGHT_OFF, 1);
                const s32 owner = owner_p11(ctx, frame, (s32)seat);
                int fan = 0;
                if (g_u32(ctx, host + HOST_INTERACTIVE) && guest_call(ctx, PSO3_StageComp_ChildHost_GetCardStackAnchor, host, sp + 0x34, sp + 8, (u32)i, seat, sp + 0x28)) {
                    const u32 mask = g_u32(ctx, host + (u32)owner * 4 + 0x5DE4);
                    fan = (mask & g_u32(ctx, sp + 8)) && (mask & 0x40000);
                }
                if (!fan) {
                    guest_call(ctx, PSO3_TCAeFrm_SetHighlight, frame, 1, 0);
                    continue;
                }
                const double bias = read_f64(ctx, G_STAGECOMP_I2F_BIAS_F64);
                set_fpr_ps0(ctx, 2, bias);
                set_fpr(ctx, 3, g_f32(ctx, G_POOL_LIFT_SCALE_42A4));
                set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0x268, (u32)k ^ 0x80000000u));
                set_fpr(ctx, 0, g_f32(ctx, G_F32_15_0_30A8));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
                set_fpr(ctx, 6, g_f32(ctx, sp + 0x34));
                set_fpr(ctx, 5, g_f32(ctx, G_F32_8_0_30A4));
                set_fpr(ctx, 4, g_f32(ctx, sp + 0x38));
                fmadds_to_fpr(ctx, 2, ctx->fpr[3], ctx->fpr[1], ctx->fpr[0]);
                set_fpr(ctx, 1, g_f32(ctx, sp + 0x3C));
                set_fpr(ctx, 0, g_f32(ctx, G_F32_0_0001_30AC));
                set_fpr(ctx, 3, round_to_single(ctx->fpr[6] + ctx->fpr[5]));
                set_fpr(ctx, 2, round_to_single(ctx->fpr[4] + ctx->fpr[2]));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
                write_f32(ctx, sp + 0x34, ctx->fpr[3]);
                write_f32(ctx, sp + 0x38, ctx->fpr[2]);
                write_f32(ctx, sp + 0x3C, ctx->fpr[0]);
                guest_call(ctx, PSO3_TCAeFrm_SetHighlight, frame, 0, 0);
                guest_call(ctx, virtual_method_2(ctx, frame, 0x24), frame, sp + 0x34, 1, 0);   /* the original's r21 is always 1 here */
                guest_call(ctx, PSO3_Object_Set2c, frame, g_u32(ctx, sp + 8));
                set_fpr(ctx, 1, g_f32(ctx, sp + 0x2C));
                set_fpr(ctx, 0, g_f32(ctx, G_F32_20_0_30B0));
                if (ctx->fpr[1] > ctx->fpr[0]) {
                    set_fpr(ctx, 0, g_f32(ctx, G_F32_0_6_30B4));
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
                    write_f32(ctx, sp + 0x2C, ctx->fpr[0]);
                }
                set_fpr(ctx, 1, g_f32(ctx, sp + 0x2C));
                set_fpr(ctx, 0, g_f32(ctx, G_F32_20_0_30B0));
                if (ctx->fpr[1] < ctx->fpr[0]) write_f32(ctx, sp + 0x2C, ctx->fpr[0]);
                set_fpr(ctx, 1, g_f32(ctx, sp + 0x28));
                set_fpr(ctx, 2, g_f32(ctx, sp + 0x2C));
                guest_call(ctx, PSO3_Card_SetBarRatio, frame, 1);
            }
        }
    }
}

/* more stage child host fields */
enum {
    HOST_MAP_SPOTS      = 0x14,     /* s8 (x, y) x 5: the spots the markers were built for */
    HOST_STAGE_RESET    = 0x5D90,   /* 1 while the stage is being reset */
    HOST_NO_SC_LATCH    = 0x5DB8,   /* latch: all players lost their SC position (action 0xC queued) */
    HOST_PREV_INTERACTIVE = 0x5DC0, /* ... and the frame before */
    HOST_MODE           = 0x5E18,   /* 0xB or 0xC */
    HOST_TIMER_A        = 0x67F0,   /* countdown */
    HOST_TIMER_B        = 0x67F4,   /* countdown (set to 3 by the threshold check) */
    HOST_COUNTER        = 0x67FC,   /* frames counter, reset when HOST_COUNTDOWN ends */
    HOST_COUNTDOWN      = 0x6800,
    HOST_BUILT          = 0x66EC,   /* 1 once the stage objects were built */
    HOST_RULER_STAT     = 0x6930,   /* -> ruler statistics object */
    STK_HOST_PLAYERS    = 0x70,     /* distinct battle player objects (up to 4) */
    STK_HOST_SEAT_FLAGS = 0x18,     /* copy of the four seat flags */
    STK_HOST_ACTION_REC = 0x10C,    /* action record queued when every SC position is gone */
};
/* PSO3_StageComp_ChildHost_Update (8021AE70, 1379 instructions). r3 stage child host.
 * Per-frame update of the battle board: remember the interactive state (+0x5DBC, previous +0x5DC0),
 * collect the distinct battle players, release the 4 x 32 overlay frames (+0x5B90), run the timers
 * (+0x6800 countdown, +0x67FC counter, +0x67F0/+0x67F4), set the battle-phase flag +0x5D94. Outside the
 * "player has 0x104" state: handle the stage reset (+0x5D90), diff the card slots, compute every seat's
 * display flags (+0x5DE4) and player-set changes. Then run the action queue; when it is idle rebuild the
 * stage objects, idle animations and field frames; refresh the hand and stack card frames, show/dim all
 * stacked (+0x5E1C) and field (+0x5910) frames by the seat flags, update the seven object lists and,
 * once all players lost their SC position, queue action record 0xC (+0x5DB8 latch).
 * r3 is left as the original leaves it (the last call's result). */
void port_StageComp_ChildHost_Update(CPUState* ctx) {
    const u32 host = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x2C0);
    const u32 motions = G_GAME_FIGURE_ANIM_TABLES;                                     /* r26: motion name table */
    const u32 list = sp + STK_HOST_PLAYERS;
    /* remember the interactive state, collect the distinct battle players */
    g_w32(ctx, host + HOST_PREV_INTERACTIVE, g_u32(ctx, host + HOST_INTERACTIVE));
    g_w32(ctx, host + HOST_INTERACTIVE, guest_call(ctx, PSO3_StageComp_ChildHost_IsStageInteractive_80216794, host));       /* IsStageInteractive */
    s32 count = 0;
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 player = vf13_p11(ctx, host, seat);
        if (!player) continue;
        int seen = 0;
        for (s32 k = 0; k < count; k++) {
            if (g_u32(ctx, list + (u32)k * 4) == player) { seen = 1; break; }
        }
        if (!seen) { g_w32(ctx, list + (u32)count * 4, player); count++; }
        guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, player);                             /* PSO3_Card_GetSeatIndex, result unused */
    }
    const u32 busy104 = guest_call(ctx, PSO3_Battle_AnyPlayerHas104);                     /* PSO3_Battle_AnyPlayerHas104 (r3 left over) */
    if (!vf12_p11(ctx, host, 0xFFFFFFFFu) || count == 0) {
        port_frame_leave(ctx, 0x2C0);                                     /* r3 = the CallVf12 result */
        return;
    }
    for (u32 seat = 0; seat < 4; seat++) {
        for (u32 s = 0; s < 0x20; s++) {
            const u32 at = host + seat * 0x80 + HOST_SLOT_CARDS_B + s * 4, obj = g_u32(ctx, at);
            if (!obj) continue;
            guest_call(ctx, g_u32(ctx, g_u32(ctx, obj) + 8), obj, 1);
            g_w32(ctx, at, 0);
        }
    }
    /* timers: countdown (clears the counters at 0), frame counter, the two short timers */
    const s32 countdown = g_s32(ctx, host + HOST_COUNTDOWN);
    if (countdown != 0) {
        g_w32(ctx, host + HOST_COUNTDOWN, (u32)(countdown - 1));
        if (g_s32(ctx, host + HOST_COUNTDOWN) == 0) {
            g_w32(ctx, host + HOST_COUNTER, 0);
            g_w32(ctx, host + HOST_TEXT_LENGTH, 0);
            g_w32(ctx, host + HOST_TEXT_CURSOR, 0);
        }
    }
    g_w32(ctx, host + HOST_COUNTER, g_u32(ctx, host + HOST_COUNTER) + 1);
    if (g_s32(ctx, host + HOST_TIMER_A) != 0) g_w32(ctx, host + HOST_TIMER_A, g_u32(ctx, host + HOST_TIMER_A) - 1);
    if (g_s32(ctx, host + HOST_TIMER_B) != 0) g_w32(ctx, host + HOST_TIMER_B, g_u32(ctx, host + HOST_TIMER_B) - 1);
    if (guest_call(ctx, PSO3_CheckThresholdForIndex_802537A0, g_u32(ctx, g_u32(ctx, host) + 0xB8))) g_w32(ctx, host + HOST_TIMER_B, 3);   /* CheckThresholdForIndex */
    /* battle-phase flag: some player is in a phase other than 8 / below 3 */
    g_w32(ctx, host + HOST_BATTLE_PHASE, 0);
    for (u32 seat = 0; seat < 4; seat++) {
        vf12_p11(ctx, host, seat);
        if (!guest_call(ctx, PSO3_Object_Get78Bit2)) continue;                     /* PSO3_Object_Get78Bit2 of it */
        if (pstate_p11(ctx, vf12_p11(ctx, host, seat)) < 3) continue;
        if (pstate_p11(ctx, vf12_p11(ctx, host, seat)) != 8) g_w32(ctx, host + HOST_BATTLE_PHASE, 1);
    }
    /* nobody has 0x104: stage reset, card slot diff, seat flags, mode switch */
    if (busy104 == 0) {
        u32 cleared = 0;
        if (guest_call(ctx, PSO3_ActionPool_CheckFirstState, sub20_p11(ctx, host))            /* ActionPool_CheckFirstState */
            && (guest_call(ctx, PSO3_Object_Get14_801DEA34, sub20_p11(ctx, host)) & 0x20)) {
            cleared = 1;
            g_w32(ctx, host + HOST_STAGE_RESET, 1);
            guest_call(ctx, PSO3_TObject_DeleteChildren_801348F0, g_u32(ctx, host + HOST_CHILDREN));
            guest_call(ctx, PSO3_TObject_DeleteChildren_801348F0, g_u32(ctx, host + HOST_LIST_C));
            g_w32(ctx, host + HOST_BUILT, 0);
        } else {
            if (g_u32(ctx, host + HOST_STAGE_RESET)) guest_call(ctx, PSO3_Boss9000_ReleaseAndAdvance);  /* Boss9000_ReleaseAndAdvance (r3 = last query result) */
            g_w32(ctx, host + HOST_STAGE_RESET, 0);
        }
        guest_call(ctx, PSO3_StageComp_ChildHost_DiffCardSlotsAndQueueActions, host);                               /* DiffCardSlotsAndQueueActions */
        for (u32 seat = 0; seat < 4; seat++) seat_flags_p11(ctx, host, sp, list, count, seat, cleared);
        const u32 mode = cleared ? 0xB : 0xC;
        const u32 old_mode = g_u32(ctx, host + HOST_MODE);
        g_w32(ctx, host + HOST_MODE, mode);
        if (old_mode != mode) {
            g_w32(ctx, host + HOST_INTERACTIVE, 0);
            guest_call(ctx, PSO3_StageComp_ChildHost_SpawnPlayerSetObjects, host, 4);                        /* SpawnPlayerSetObjects */
        }
    }
    /* run the action queue: pending = actions still running, idle = animations may run */
    guest_call(ctx, PSO3_Action_ExecAndNotifyFigures, sub20_p11(ctx, host), host, 1);
    u32 pending, idle;
    if ((sub20_p11(ctx, host) == 0 || guest_call(ctx, PSO3_ActionPool_GetCount, sub20_p11(ctx, host)) == 0)   /* ActionPool_GetCount */
        && guest_call(ctx, PSO3_Battle_AnyFigureBusy_801EAB7C, 0) == 0) {
        pending = 0;
        idle = 1;
    } else {
        pending = 1;
        idle = (guest_call(ctx, PSO3_Object_Get14_801DEA34, sub20_p11(ctx, host)) & 8) ? 1 : 0;
    }
    /* idle: rebuild the stage objects when needed, then refresh idle animations and the frames */
    if (busy104 == 0) {
        g_w32(ctx, host + CHILDHOST_CLEAR_B, 0);
        if (!pending) {
            guest_call(ctx, PSO3_AI_Sim_SnapshotBattleState, g_u32(ctx, host + HOST_RULER_STAT));
            if (interactive_p11(ctx, host)) {
                u32 has = 0, moved = 0, busy = 0;
                for (s32 k = 0; k < count; k++) {
                    const u32 player = g_u32(ctx, list + (u32)k * 4);
                    if (!player) continue;
                    const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, player);
                    if (!guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)seat)) continue;
                    if (pstate_p11(ctx, player) == 8 || pstate_p11(ctx, player) < 3) busy = 1;
                    const u32 rec = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, player, 0, 0xFFFFFFFFu);   /* GetCardSlotRec */
                    if (!rec || (g_u32(ctx, rec + 0x24) & 2)) continue;
                    const u32 id = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, (u32)(s32)g_s16(ctx, rec + 8));
                    if (guest_call(ctx, PSO3_List_ContainsShort3, g_u32(ctx, host + HOST_RULER_STAT), id)) has = 1;
                }
                if (busy) has = 0;
                for (u32 i = 0; i < 5; i++) {
                    const u32 a = MAP_SPOT_COORDS + i * 2, b = host + HOST_MAP_SPOTS + i * 2;
                    if (g_s8(ctx, a) != g_s8(ctx, b) || g_s8(ctx, a + 1) != g_s8(ctx, b + 1)) moved = 1;
                }
                guest_call(ctx, PSO3_StageComp_ChildHost_CopyRecord12, host + HOST_MAP_SPOTS, MAP_SPOT_COORDS);   /* CopyRecord12 */
                if (has != g_u32(ctx, host + HOST_MAP_SPOTS_ON) || moved) {
                    g_w32(ctx, host + HOST_MAP_SPOTS_ON, has);
                    g_w32(ctx, host + HOST_BUILT, 0);
                }
            }
            if (g_u32(ctx, host + HOST_BUILT) == 0) {
                guest_call(ctx, PSO3_StageComp_ChildHost_BuildStageObjects, host);                       /* BuildStageObjects */
                g_w32(ctx, host + HOST_BUILT, 1);
            }
            seat_idle_p11(ctx, host);
            field_frames_p11(ctx, host, motions);
        }
        if (!pending || idle) {
            hand_frames_p11(ctx, host, sp, motions, pending);
            stack_frames_p11(ctx, host, sp, pending);
        }
    }
    /* show or dim the stacked frames: seats 0..3 by their own flags, stack 4 by all flags together */
    u32 all = 0;
    for (u32 g = 0; g <= 4; g++) {
        u32 mask;
        if (g >= 4) mask = all;
        else { mask = g_u32(ctx, host + g * 4 + HOST_SEAT_FLAGS); all |= mask; }
        const u32 stack = host + g * 0x104, count_at = host + g * 4 + HOST_STACK_COUNT;
        for (s32 k = 0; k < g_s32(ctx, count_at); k++) {
            const u32 at = stack + HOST_STACK_CARDS + (u32)k * 4;
            const u32 rect_flags = g_u32(ctx, guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, g_u32(ctx, at)) + 8);
            u32 dim = 0;
            if (!(g >= 4 && (rect_flags & mask))) {
                if (!(g_u32(ctx, host + HOST_INTERACTIVE) && (mask & rect_flags))) dim = 1;
            }
            guest_call(ctx, PSO3_Object_Set70, g_u32(ctx, at), dim);
            const u32 frame = g_u32(ctx, at);
            guest_call(ctx, virtual_method_2(ctx, frame, 0x2C), frame);
        }
    }
    /* show or dim the field frames by the owning seat flags */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + STK_HOST_SEAT_FLAGS + i * 4, g_u32(ctx, host + HOST_SEAT_FLAGS + i * 4));
    for (u32 seat = 0; seat < 4; seat++) {
        for (u32 s = 0; s < 0x20; s++) {
            const u32 at = host + seat * 0x80 + HOST_SLOT_CARDS + s * 4;
            if (!g_u32(ctx, at)) continue;
            const s32 owner = owner_p11(ctx, g_u32(ctx, at), (s32)seat);
            u32 dim = 0;
            if (!g_u32(ctx, host + HOST_INTERACTIVE)) dim = 1;
            else {
                const u32 rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, g_u32(ctx, at));
                if (!(g_u32(ctx, sp + STK_HOST_SEAT_FLAGS + (u32)owner * 4) & g_u32(ctx, rect + 8))) dim = 1;
            }
            guest_call(ctx, PSO3_Object_Set70, g_u32(ctx, at), dim);
            const u32 frame = g_u32(ctx, at);
            guest_call(ctx, virtual_method_2(ctx, frame, 0x2C), frame);
        }
    }
    /* update the seven object lists */
    static const u16 lists_p11[7] = { HOST_LIST_A, HOST_LIST_B, HOST_CHILDREN, HOST_LIST_C, CHILDHOST_OVERLAY_A, HOST_LIST_D, CHILDHOST_OVERLAY_B };
    for (unsigned i = 0; i < 7; i++) guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, g_u32(ctx, host + lists_p11[i]));
    /* every player lost the SC position: queue action 0xC once */
    if (!g_u32(ctx, host + HOST_NO_SC_LATCH) && guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos_8021C7F0, host)) {   /* Battle_AllPlayersHaveNoSCPos */
        g_w32(ctx, host + HOST_NO_SC_LATCH, 1);
        const u32 queue = sub20_p11(ctx, host);
        if (queue) {
            guest_call(ctx, PSO3_ActionRecord_Init, sp + STK_HOST_ACTION_REC);
            g_w32(ctx, sp + STK_HOST_ACTION_REC, 0xC);
            guest_call(ctx, PSO3_ActionRecordQueue_Push, queue, sp + STK_HOST_ACTION_REC);
        }
    }
    port_frame_leave(ctx, 0x2C0);
}

/* constructor-only host fields */
enum {
    HOST_SLOT_STATE_A = 0x3310,  /* per seat (stride 0x4C0) x 16 (stride 0x4C): card slot state */
    HOST_SLOT_STATE_B = 0x4610,
    HOST_CAMERA_Y     = 0x5DB0,  /* second component of the camera vector (HOST_FACING + 4) */
    HOST_CAMERA_Z     = 0x5DB4,  /* third component (HOST_FACING + 8) */
};
/* PSO3_StageComp_ChildHost_Ctor (8021D01C, 257 instructions). r3 child host, r4 owner.
 * Construct the stage root, the action pool and the 8 x 0x1C action array, link the player object,
 * initialise the 4 x 16 card slot state pairs (+0x3310/+0x4610) and every per-seat table (seat flags,
 * frame rows, card ids = -1, idle animation tables with scale r2-0x42C8, five empty card stacks), spawn
 * the player-set objects, create the seven object lists, claim the r13-0x44A8 owner if free, set the
 * camera defaults and the ruler statistics object (+0x6930). Returns the host. */
void port_StageComp_ChildHost_Ctor(CPUState* ctx) {
    const u32 host = ctx->gpr[3], owner = ctx->gpr[4];
    port_frame_enter(ctx, 0x30);
    /* stage root, action pool, 8 x 0x1C action array, player link */
    guest_call(ctx, PSO3_StageComp_Root_Ctor, host, owner);
    g_w32(ctx, host + COMPONENT_VTABLE, G_STAGECOMP_CHILDHOST_VTABLE);
    guest_call(ctx, PSO3_Mem_ZeroViaThunkN, host + HOST_MAP_SPOTS, 0x80470000u);               /* PSO3_Mem_ZeroViaThunkN (r4 = the lis left over) */
    guest_call(ctx, PSO3_ActionPool_Ctor, host + HOST_ACTION_POOL);
    guest_call(ctx, SDK___construct_array, host + HOST_ACTIONS, PSO3_Struct_InitWithMinus1, PSO3_SysFree_Thunk22, 0x1C, 8);
    guest_call(ctx, PSO3_Battle_GetPlayerObj_Thunk2, owner, host);
    g_w32(ctx, host + HOST_INTERACTIVE, 0);
    g_w32(ctx, host + HOST_PREV_INTERACTIVE, 0);
    g_w32(ctx, host + HOST_STAGE_RESET, 0);
    guest_call(ctx, PSO3_Mem_ZeroThunkN, host + HOST_MAP_SPOTS);
    g_w32(ctx, host + CHILDHOST_CLEAR_B, 0);
    g_w32(ctx, host + HOST_NO_SC_LATCH, 0);
    /* the 4 x 16 card slot state pairs */
    for (u32 seat = 0; seat < 4; seat++) {
        for (u32 i = 0; i < 16; i++) {
            const u32 state = host + seat * HOST_SEAT_STRIDE + i * SLOTSTATE_SIZE;
            guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, state + HOST_SLOT_STATE_B);
            guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, state + HOST_SLOT_STATE_A);
            g_w32(ctx, host + seat * 0x40 + i * 4 + HOST_SLOT_FLAGS_IN, 0);
        }
    }
    /* per-seat tables: flags, slot frame rows, card ids -1, idle animation tables (scale r2-0x42C8) */
    const double scale = g_f32(ctx, POOL_ZERO_42C8);
    set_fpr(ctx, 0, scale);
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 row = host + seat * 4;
        g_w32(ctx, row + HOST_BIGCARD_SLOT, 0xFFFFFFFFu);
        g_w32(ctx, row + HOST_SEAT_SHOWN, 0);
        g_w32(ctx, row + HOST_SEAT_ACTION_OPEN, 0);
        g_w32(ctx, row + HOST_SEAT_FLAGS, 0x80);
        g_w32(ctx, row + HOST_SEAT_STATE, 0);
        g_w32(ctx, row + HOST_SEAT_PLAYER_VF18, 0);
        for (u32 k = 0; k < 0x20; k++) {
            g_w32(ctx, host + seat * 0x80 + k * 4 + HOST_SLOT_CARDS, 0);
            g_w32(ctx, host + seat * 0x80 + k * 4 + HOST_SLOT_CARDS_B, 0);
        }
        for (u32 k = 0; k < 16; k++) g_w16(ctx, host + seat * 0x20 + k * 2 + HOST_SLOT_RESET, 0xFFFF);
        for (u32 k = 0; k < 2; k++) g_w32(ctx, host + seat * 8 + k * 4 + HOST_IDLE_PICK, 0);
        g_w32(ctx, row + HOST_SEAT_ACTIVE_BLOCK, 0);
        g_w32(ctx, row + HOST_SEAT_IDLE_DONE, 0);
        for (u32 k = 0; k < 6; k++) {
            g_w32(ctx, host + seat * 0x18 + k * 4 + HOST_HAND_IDS + 4, k);
            write_f32(ctx, host + seat * 0x18 + k * 4 + HOST_HAND_LIFT + 4, scale);
        }
    }
    /* the five empty card stacks */
    for (u32 g = 0; g <= 4; g++) {
        for (u32 k = 0; k < 20; k++) g_w32(ctx, host + g * 0x50 + k * 4 + 0x6330, 0);
        g_w32(ctx, host + g * 4 + HOST_STACK_COUNT, 0);
        g_w32(ctx, host + g * 4 + HOST_SET_STATE, 0);
    }
    g_w32(ctx, host + HOST_MODE, 0xC);
    guest_call(ctx, PSO3_StageComp_ChildHost_SpawnPlayerSetObjects_Thunk, host);                                   /* SpawnPlayerSetObjects_Thunk */
    g_w32(ctx, host + 0x5D98, 0);
    g_w32(ctx, host + HOST_TIMER_A, 0);
    g_w32(ctx, host + HOST_TIMER_B, 0);
    /* the seven object lists */
    static const u16 lists_p11b[7] = { HOST_LIST_A, HOST_LIST_B, HOST_CHILDREN, HOST_LIST_C, CHILDHOST_OVERLAY_A, HOST_LIST_D, CHILDHOST_OVERLAY_B };
    for (unsigned i = 0; i < 7; i++) {
        u32 obj = guest_call(ctx, FN7_HEAP_ALLOC, 0x1C);
        if (obj) obj = guest_call(ctx, PSO3_TObject_Ctor_80134A60, obj, 0);
        g_w32(ctx, host + lists_p11b[i], obj);
    }
    /* claim the owner word, camera vector (0, 0, 1) and yaw defaults */
    if (!g_u32(ctx, HOST_OWNER)) g_w32(ctx, HOST_OWNER, host);
    set_fpr(ctx, 1, g_f32(ctx, POOL_ZERO_42C8));
    set_fpr(ctx, 0, g_f32(ctx, POOL_ONE_42C4));
    write_f32(ctx, host + HOST_FACING, ctx->fpr[1]);
    write_f32(ctx, host + HOST_CAMERA_Y, ctx->fpr[1]);
    write_f32(ctx, host + HOST_CAMERA_Z, ctx->fpr[0]);
    g_w32(ctx, host + HOST_FACING_YAW, 0x8000);
    g_w32(ctx, host + HOST_COUNTER, 0);
    g_w32(ctx, host + HOST_COUNTDOWN, 0);
    g_w32(ctx, host + HOST_TEXT_CURSOR, 0);
    g_w32(ctx, host + HOST_BUILT, 0);
    g_w32(ctx, host + HOST_MAP_SPOTS_ON, 0);
    g_w32(ctx, host + HOST_TEXT_LENGTH, 0);
    g_w32(ctx, host + HOST_COUNTER_A, 0);
    g_w32(ctx, host + HOST_COUNTER_B, 0);
    guest_call(ctx, PSO3_Object_ProcessK, 0x8000);                                 /* PSO3_Object_ProcessK (r3 is still the 0x8000) */
    /* ruler statistics object */
    u32 stat = guest_call(ctx, FN7_HEAP_ALLOC, 0xF0);
    if (stat) stat = guest_call(ctx, PSO3_TCardRulerStat_Ctor, stat, 0);
    g_w32(ctx, host + HOST_RULER_STAT, stat);
    ctx->gpr[3] = host;
    port_frame_leave(ctx, 0x30);
}

/* ===================================================================================== */
/* Figure attack aiming                                                                    */
/* ===================================================================================== */

/* aim records (one per figure index) */
enum {
    AIM_RECORD_SIZE = 0x58,
    AIM_TARGETS     = 0x28,   /* s32 number of target cells */
    AIM_MIN_ANGLE   = 0x2C,   /* f32 smallest angle (plus heading) */
    AIM_MAX_ANGLE   = 0x30,   /* f32 largest angle (plus heading) */
    AIM_SPAN        = 0x34,   /* f32 max - min */
    AIM_FARTHEST    = 0x38,   /* f32 farthest target distance */
    AIM_SECTORS     = 0x3C,   /* u32[7]: 60-degree sectors containing a target */
    AIM_FLAGS       = 0x54,   /* bit0: card 0x29E targeted, bit1: card in table 37 */
    STK_AIM_TARGET  = 0x08,   /* the attack record's target figure */
    STK_AIM_HEAD_UNITS = 0x0C, /* heading in angle units */
    STK_AIM_REL     = 0x10,   /* target position relative to the figure */
    STK_AIM_TPOS    = 0x1C,   /* target position */
    STK_AIM_FIGPOS  = 0x28,   /* figure position */
    STK_AIM_VISITED = 0x34,   /* 16 x 16 words: cells already measured */
    STK_AIM_MAGIC_A = 0x438,
    STK_AIM_MAGIC_B = 0x440,
    CARD_ID_BOSS_29E = 0x29E,
};
#define AIM_RECORDS         G_AIM_TABLE   /* aim record table */
#define AIM_TURN_DEG        G_AIM_TURN_DEG   /* f64 360.0 */
#define AIM_DEG_PER_UNIT    G_AIM_ANGLE_UNIT   /* f64 360/65536 */
#define AIM_ZERO            G_AIM_ZERO   /* f64 0.0 */
#define AIM_UNITS_PER_RAD   G_AIM_UNITS_PER_RAD   /* f64 10430.38 (32768/pi) */
#define AIM_MAGIC_BIAS      G_AIM_I2F_BIAS   /* f64 2^52 + 2^31 (int-to-double bias) */
#define POOL_NEG180_3F68    CONST_POOL(-0x3F68)   /* f32 -180.0: start of the maximum */
#define POOL_180_3F64       CONST_POOL(-0x3F64)   /* f32 180.0: start of the minimum */
#define POOL_ZERO_3F60      CONST_POOL(-0x3F60)   /* f32 0.0 */
#define POOL_TURN_3F5C      CONST_POOL(-0x3F5C)   /* f32 360.0 */
#define POOL_SECTOR_3F58    CONST_POOL(-0x3F58)   /* f32 60.0: degrees per sector */
/* PSO3_TCFigureCreatureBase_AimNextAttack (80253174, 232 instructions). r3 figure index, r4 figure.
 * Walk the figure's attack records (PSO3_CardFigure_NextAttackRecord) and, once per target grid cell,
 * measure the target relative to the figure: the angle against the figure's heading (doubles from
 * 0x8041AEE8.., wrapped into one turn), the distance; mark the angle sector (0..6) and the special
 * target flags (card 0x29E -> bit 0, PSO3_Table_ContainsShort37 -> bit 1) in the aim record
 * 0x804EB838 + index * 0x58, and store the target count, min/max angle (absolute) and span and the
 * farthest distance. Returns the aim record in r3 (nothing changes without a figure). */
void port_TCFigureCreatureBase_AimNextAttack(CPUState* ctx) {
    const u32 index = ctx->gpr[3], figure = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x4C0);
    if (!figure) {
        port_frame_leave(ctx, 0x4C0);
        return;
    }
    /* the figure heading in degrees, wrapped into one turn */
    guest_call(ctx, PSO3_TCFigureCreature_QueryOut14, figure, sp + STK_AIM_FIGPOS, sp + STK_AIM_HEAD_UNITS);
    double a = read_f64(ctx, AIM_DEG_PER_UNIT) * (magic107(ctx, sp + STK_AIM_MAGIC_A, g_u32(ctx, sp + STK_AIM_HEAD_UNITS) ^ 0x80000000u) - read_f64(ctx, AIM_MAGIC_BIAS));
    if (a < read_f64(ctx, AIM_ZERO)) a = read_f64(ctx, AIM_TURN_DEG) + a;
    else if (a >= read_f64(ctx, AIM_TURN_DEG)) a = a - read_f64(ctx, AIM_TURN_DEG);
    const double heading = round_to_single(a);                                      /* f31 */
    double max_angle = g_f32(ctx, POOL_NEG180_3F68);                         /* f30 */
    double min_angle = g_f32(ctx, POOL_180_3F64);                         /* f29 */
    double farthest = g_f32(ctx, POOL_ZERO_3F60);                          /* f28 */
    /* min/max start at +-180, the visited cells are cleared */
    guest_call(ctx, SDK_memset, sp + STK_AIM_VISITED, 0, 0x400);                    /* memset: 16 x 16 visited cells */
    const u32 rec = AIM_RECORDS + index * AIM_RECORD_SIZE, flags_at = rec + AIM_FLAGS;
    u32 more, again = 0;
    s32 targets = 0;
    /* every attack record: measure each target cell once (angle against the heading, distance, 60-degree sector, special card flags) */
    do {
        more = guest_call(ctx, PSO3_CardFigure_NextAttackRecord, figure, sp + STK_AIM_TARGET, again);
        u32 slot = 0;
        const u32 target = g_u32(ctx, sp + STK_AIM_TARGET);
        if (target && guest_call(ctx, FN7_SLOT_OBJ, target, 0xFFFFFFFFu))
            slot = guest_call(ctx, FN7_SLOT_SUB, guest_call(ctx, FN7_SLOT_OBJ, g_u32(ctx, sp + STK_AIM_TARGET), 0xFFFFFFFFu));
        if (slot) {
            const u32 cell = sp + STK_AIM_VISITED + (u32)(g_s8(ctx, slot + SLOTDATA_CELL_X) * 64 + g_s8(ctx, slot + SLOTDATA_CELL_Y) * 4);
            if (g_u32(ctx, cell) == 0) {
                guest_call(ctx, PSO3_TCFigureCreature_QueryOut14, g_u32(ctx, sp + STK_AIM_TARGET), sp + STK_AIM_TPOS, 0);
                const u32 x = g_u32(ctx, sp + STK_AIM_TPOS), y = g_u32(ctx, sp + 0x20), z = g_u32(ctx, sp + 0x24);
                g_w32(ctx, sp + STK_AIM_REL, x);
                g_w32(ctx, sp + 0x14, y);
                g_w32(ctx, sp + 0x18, z);
                ctx->gpr[5] = y;                                          /* left over in r5/r6 by the copy */
                ctx->gpr[6] = x;
                guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + STK_AIM_REL, sp + STK_AIM_FIGPOS);
                int straight = 0;
                set_fpr(ctx, 1, g_f32(ctx, sp + STK_AIM_REL));
                if (guest_call(ctx, PSO3_Float_InOpenRange)) {                       /* PSO3_Float_InOpenRange(f1) */
                    set_fpr(ctx, 1, g_f32(ctx, sp + 0x18));
                    if (guest_call(ctx, PSO3_Float_InOpenRange)) straight = 1;
                }
                double angle;                                             /* f0 */
                if (straight) angle = heading;
                else {
                    set_fpr(ctx, 1, g_f32(ctx, sp + STK_AIM_REL));
                    set_fpr(ctx, 2, g_f32(ctx, sp + 0x18));
                    guest_call(ctx, PSO3_atan2f_8001594C);
                    set_fpr_ps0(ctx, 1, read_f64(ctx, AIM_UNITS_PER_RAD) * ctx->fpr[1]);
                    const u32 units = fctiwz_store107(ctx, 1, ctx->fpr[1], sp + STK_AIM_MAGIC_A);
                    set_fpr_ps0(ctx, 1, magic107(ctx, sp + STK_AIM_MAGIC_B, units ^ 0x80000000u) - read_f64(ctx, AIM_MAGIC_BIAS));
                    angle = round_to_single(read_f64(ctx, AIM_DEG_PER_UNIT) * ctx->fpr[1]);
                }
                double rel = round_to_single(angle - heading);                      /* f27 */
                if (rel < g_f32(ctx, POOL_ZERO_3F60)) rel = round_to_single(g_f32(ctx, POOL_TURN_3F5C) + rel);
                else if (rel >= g_f32(ctx, POOL_TURN_3F5C)) rel = round_to_single(rel - g_f32(ctx, POOL_TURN_3F5C));
                if (rel < min_angle) min_angle = rel;
                if (rel > max_angle) max_angle = rel;
                guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, sp + STK_AIM_TPOS, sp + STK_AIM_FIGPOS);
                if (ctx->fpr[1] > farthest) farthest = ctx->fpr[1];
                s32 sector = (s32)fctiwz_store107(ctx, 0, round_to_single(rel / g_f32(ctx, POOL_SECTOR_3F58)), sp + STK_AIM_MAGIC_B);
                if (sector >= 6) sector = 6;
                g_w32(ctx, rec + AIM_SECTORS + (u32)sector * 4, 1);
                const s32 card = g_s16(ctx, slot + 6);
                if (card == CARD_ID_BOSS_29E) g_w32(ctx, flags_at, g_u32(ctx, flags_at) | 1);
                if (guest_call(ctx, PSO3_Table_ContainsShort37, (u32)card)) g_w32(ctx, flags_at, g_u32(ctx, flags_at) | 2);
                targets++;
            }
            g_w32(ctx, sp + STK_AIM_VISITED + (u32)(g_s8(ctx, slot + SLOTDATA_CELL_X) * 64 + g_s8(ctx, slot + SLOTDATA_CELL_Y) * 4), 1);
        }
        again = 1;
    } while (more);
    /* store the target count, angles, span and farthest distance */
    set_fpr(ctx, 2, round_to_single(max_angle - min_angle));
    set_fpr(ctx, 1, round_to_single(min_angle + heading));
    set_fpr(ctx, 0, round_to_single(max_angle + heading));
    g_w32(ctx, rec + AIM_TARGETS, (u32)targets);
    write_f32(ctx, rec + AIM_SPAN, ctx->fpr[2]);
    write_f32(ctx, rec + AIM_MIN_ANGLE, ctx->fpr[1]);
    write_f32(ctx, rec + AIM_MAX_ANGLE, ctx->fpr[0]);
    write_f32(ctx, rec + AIM_FARTHEST, farthest);
    ctx->gpr[3] = rec;
    port_frame_leave(ctx, 0x4C0);
}
/* ===================================================================================== */
/* Lobby butterfly                                                                        */
/* ===================================================================================== */

/* TObjButterflyLobby fields */
enum {
    BFLY_POS        = 0x38,   /* vec3 position */
    BFLY_POS_Y      = 0x3C,   /* its height */
    BFLY_YAW        = 0x60,   /* heading angle */
    BFLY_HEIGHT     = 0x9C,   /* resting height the flight oscillates around */
    BFLY_VEL_X      = 0xA4,
    BFLY_VEL_Y      = 0xA8,   /* vertical speed */
    BFLY_VEL_Z      = 0xAC,
    BFLY_WING_PHASE = 0xB0,   /* wing phase, wraps at the wing limit */
    BFLY_FLAP       = 0xB4,   /* wing phase step */
    BFLY_LIFT       = 0xB8,   /* climb / sink factor (clamped) */
    BFLY_TIMER      = 0xBC,   /* s16 frames until the next state */
    BFLY_SINE       = 0xBE,   /* s16 phase of the height sine */
    BFLY_STATE      = 0xC0,   /* 0 glide, 1 wander, 2 turn then wander */
    BFLY_LANDING    = 0xC1,   /* non-zero while landing */
    BFLY_TURN_DIR   = 0xC2,   /* turn left / right */
    STK_BFLY_NEXT   = 0x08,   /* candidate position (vec3, y at +4, z at +8) */
    STK_BFLY_NEXT_Y = 0x0C,
    STK_BFLY_NEXT_Z = 0x10,
    STK_BFLY_STEP   = 0x50,   /* float-to-int scratch */
    STK_BFLY_RAND   = 0x58,   /* int-to-double scratch for rand() */
};

/* fmadds/fnmsubs result as a value (for a result the original keeps in a callee-saved register) */
static double fma_single_p12(CPUState* ctx, double a, double c, double b) {
    double value = 0.0;
    ppc_fma(ctx, a, c, b, true, false, false, &value);
    return value;
}

/* rand() as the original converts it: r3 ^ 0x80000000 with the 0x43300000 word at sp+slot, the
 * magic double loaded into fpr[reg] (lfd) and the bias 0x80413BD0 into f3 (lfd) */
static double butterfly_rand_p12(CPUState* ctx, u32 slot, unsigned reg) {
    const u32 r = guest_call(ctx, SDK_rand);
    set_fpr_ps0(ctx, 3, read_f64(ctx, G_I2F_MAGIC_CREATURE_AIM));
    set_fpr_ps0(ctx, reg, magic107(ctx, slot, r ^ 0x80000000u));
    return ctx->fpr[reg];
}

/* rand in [0, 1) times the scale r2-0x4B68: f1 = r2-0x4B68 * (rand - bias), f0 = the constant at
 * r2+k, f2 = rand - bias. Returns whether the draw is below the constant (fcmpo f1, f0: lt). */
static int butterfly_chance_p12(CPUState* ctx, u32 slot, s32 k) {
    butterfly_rand_p12(ctx, slot, 2);
    set_fpr(ctx, 1, g_f32(ctx, G_POOL_RAND_SCALE_4B68));
    set_fpr(ctx, 0, g_f32(ctx, CONST_POOL(k)));
    set_fpr(ctx, 2, round_to_single(ctx->fpr[2] - ctx->fpr[3]));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[2]));
    return ctx->fpr[1] < ctx->fpr[0];
}

/* +0xBC timer = trunc(k + k * random) for the constant at r2+k */
static void butterfly_duration_p12(CPUState* ctx, u32 b, u32 sp, s32 k) {
    butterfly_chance_p12(ctx, sp + 0x58, k);
    fmadds_to_fpr(ctx, 0, ctx->fpr[0], ctx->fpr[1], ctx->fpr[0]);
    g_w16(ctx, b + BFLY_TIMER, fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 0x50));
}

/* +0xBC timer = trunc(r2-0x4B40 + k * random) for the constant at r2+k */
static void butterfly_offset_duration_p12(CPUState* ctx, u32 b, u32 sp, s32 k) {
    butterfly_rand_p12(ctx, sp + 0x58, 0);
    set_fpr(ctx, 1, g_f32(ctx, G_POOL_RAND_SCALE_4B68));
    set_fpr(ctx, 2, g_f32(ctx, CONST_POOL(k)));
    set_fpr(ctx, 3, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr(ctx, 0, g_f32(ctx, G_F32_TWO_2800));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[3]));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[2] * ctx->fpr[1]));
    fmadds_to_fpr(ctx, 0, ctx->fpr[0], ctx->fpr[1], ctx->fpr[2]);
    g_w16(ctx, b + BFLY_TIMER, fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 0x50));
}

/* After the timer: pick the flight mode for the next stretch (state 2 = turning, +0xC2 = which
 * way, with duration r2-0x4B00) */
static void butterfly_start_turn_p12(CPUState* ctx, u32 b, u32 sp) {
    g_w8(ctx, b + BFLY_STATE, 2);
    butterfly_duration_p12(ctx, b, sp, -0x4B00);
    g_w8(ctx, b + BFLY_TURN_DIR, butterfly_chance_p12(ctx, sp + 0x48, -0x4B6C) ? 0 : 1);
}

/* scale the horizontal velocity (+0xA4, +0xAC) by the constant at r2+k */
static void butterfly_damp_p12(CPUState* ctx, u32 b, s32 k) {
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_VEL_X));
    set_fpr(ctx, 1, g_f32(ctx, CONST_POOL(k)));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
    write_f32(ctx, b + BFLY_VEL_X, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_VEL_Z));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
    write_f32(ctx, b + BFLY_VEL_Z, ctx->fpr[0]);
}

/* Random wander push: build a local vector (x = r2-0x4B40 * spread * (r2-0x4B40 * rnd - r2-0x4B58)
 * with rnd = r2-0x4B68 * rand, y = 0 (r2-0x4B70), z = r2-0x4B40 * spread * rnd + r2-0x4B24) at
 * sp+vin, rotate it by the heading +0x60 into sp+vout, add its x/z to the velocity and damp it by
 * r2+damp. first = stack slot of the first rand conversion, spread = r2 offset. */
static void butterfly_wander_p12(CPUState* ctx, u32 b, u32 sp, u32 first, u32 vin, s32 spread, u32 vout, s32 damp) {
    const u32 rnd_a = guest_call(ctx, SDK_rand);
    set_fpr(ctx, 0, g_f32(ctx, G_POOL_ZERO_4B70));
    set_fpr_ps0(ctx, 2, read_f64(ctx, G_I2F_MAGIC_CREATURE_AIM));
    set_fpr_ps0(ctx, 1, magic107(ctx, sp + first, rnd_a ^ 0x80000000u));
    set_fpr(ctx, 4, g_f32(ctx, G_POOL_RAND_SCALE_4B68));
    set_fpr(ctx, 5, round_to_single(ctx->fpr[1] - ctx->fpr[2]));
    set_fpr(ctx, 3, g_f32(ctx, G_F32_TWO_2800));
    set_fpr(ctx, 2, g_f32(ctx, G_F32_ONE_27E8));
    write_f32(ctx, sp + vin + 4, ctx->fpr[0]);
    set_fpr(ctx, 4, round_to_single(ctx->fpr[4] * ctx->fpr[5]));
    set_fpr(ctx, 1, g_f32(ctx, CONST_POOL(spread)));
    fmsubs_to_fpr(ctx, 0, ctx->fpr[3], ctx->fpr[4], ctx->fpr[2]);
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[3] * ctx->fpr[0]));
    write_f32(ctx, sp + vin, ctx->fpr[0]);
    const u32 rnd_b = guest_call(ctx, SDK_rand);
    set_fpr_ps0(ctx, 1, read_f64(ctx, G_I2F_MAGIC_CREATURE_AIM));
    set_fpr(ctx, 3, g_f32(ctx, G_POOL_RAND_SCALE_4B68));
    set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x50, rnd_b ^ 0x80000000u));
    set_fpr(ctx, 2, g_f32(ctx, CONST_POOL(spread)));
    set_fpr(ctx, 4, round_to_single(ctx->fpr[0] - ctx->fpr[1]));
    set_fpr(ctx, 1, g_f32(ctx, G_F32_TWO_2800));
    set_fpr(ctx, 0, g_f32(ctx, G_F32_0_05_281C));
    set_fpr(ctx, 3, round_to_single(ctx->fpr[3] * ctx->fpr[4]));
    set_fpr(ctx, 2, round_to_single(ctx->fpr[2] * ctx->fpr[3]));
    fmadds_to_fpr(ctx, 0, ctx->fpr[1], ctx->fpr[2], ctx->fpr[0]);
    write_f32(ctx, sp + vin + 8, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, b + BFLY_YAW));
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + vin, sp + vout);
    guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);
    set_fpr(ctx, 2, g_f32(ctx, b + BFLY_VEL_X));
    set_fpr(ctx, 0, g_f32(ctx, sp + vout));
    set_fpr(ctx, 1, g_f32(ctx, CONST_POOL(damp)));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[2] + ctx->fpr[0]));
    write_f32(ctx, b + BFLY_VEL_X, ctx->fpr[0]);
    set_fpr(ctx, 2, g_f32(ctx, b + BFLY_VEL_Z));
    set_fpr(ctx, 0, g_f32(ctx, sp + vout + 8));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[2] + ctx->fpr[0]));
    write_f32(ctx, b + BFLY_VEL_Z, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_VEL_X));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
    write_f32(ctx, b + BFLY_VEL_X, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_VEL_Z));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
    write_f32(ctx, b + BFLY_VEL_Z, ctx->fpr[0]);
}

/* Turning: heading +0x60 = trunc(heading +/- (r2-0x4B18 + r2-0x4B18 * r2-0x4B68 * rand)).
 * rnd = stack slot of the rand conversion, head = slot of the heading conversion, out = fctiwz slot. */
static void butterfly_turn_p12(CPUState* ctx, u32 b, u32 sp, int left, u32 rnd, u32 head, u32 out) {
    butterfly_rand_p12(ctx, sp + rnd, 1);
    set_fpr(ctx, 0, g_f32(ctx, G_POOL_RAND_SCALE_4B68));
    set_fpr(ctx, 2, round_to_single(ctx->fpr[1] - ctx->fpr[3]));
    set_fpr(ctx, 1, g_f32(ctx, G_F32_200_0_2828));
    set_fpr(ctx, 2, round_to_single(ctx->fpr[0] * ctx->fpr[2]));
    set_fpr_ps0(ctx, 0, magic107(ctx, sp + head, g_u32(ctx, b + BFLY_YAW) ^ 0x80000000u));
    fmadds_to_fpr(ctx, 1, ctx->fpr[1], ctx->fpr[2], ctx->fpr[1]);
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr(ctx, 0, round_to_single(left ? ctx->fpr[0] + ctx->fpr[1] : ctx->fpr[0] - ctx->fpr[1]));
    g_w32(ctx, b + BFLY_YAW, fctiwz_store107(ctx, 0, ctx->fpr[0], sp + out));
}

/* vertical bounds of the flight: +0xB8 = clamp(scale * (height - +0x3C), r2-0x4B4C or r2-0x4B5C .. r2-0x4B48) */
static void butterfly_climb_p12(CPUState* ctx, u32 b, double wave, s32 scale, s32 low) {
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_POS_Y));
    set_fpr(ctx, 2, g_f32(ctx, CONST_POOL(scale)));
    set_fpr(ctx, 1, round_to_single(wave - ctx->fpr[0]));
    set_fpr(ctx, 0, g_f32(ctx, CONST_POOL(low)));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[2] * ctx->fpr[1]));
    write_f32(ctx, b + BFLY_LIFT, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, b + BFLY_LIFT));
    if (ctx->fpr[1] < ctx->fpr[0]) write_f32(ctx, b + BFLY_LIFT, ctx->fpr[0]);
    else {
        set_fpr(ctx, 0, g_f32(ctx, G_F32_4_0_27F8));
        if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, b + BFLY_LIFT, ctx->fpr[0]);
    }
}

#define POOL_AMPLITUDE_4B54 CONST_POOL(-0x4B54)   /* f32 3.2: height of the sine */
#define POOL_WING_LIMIT_4B50 CONST_POOL(-0x4B50)  /* f32 5.0: wing phase wrap */
#define POOL_ZERO_4B70      G_POOL_ZERO_4B70   /* f32 0.0 */
#define POOL_RAND_SCALE_4B68 G_POOL_RAND_SCALE_4B68  /* f32 1/32768: scale of rand() */
#define POOL_BAND_UP_4B08   CONST_POOL(-0x4B08)   /* f32 12.0: height band above the target */
#define POOL_BAND_DOWN_4B04 CONST_POOL(-0x4B04)   /* f32 6.0: height band below the target */
#define POOL_NUDGE_4B0C     CONST_POOL(-0x4B0C)   /* f32 10.0: nudge after a blocked climb */
#define POOL_PHASE_STEP_4AF0 CONST_POOL(-0x4AF0)  /* f32 40.0: phase step range */
#define POOL_PHASE_BASE_4AF4 CONST_POOL(-0x4AF4)  /* f32 160.0: phase step base */
/* STVOICE_OWNER fields (named in readability round 3). */
enum {
    STVOICE_OWNER_DIRECTOR = 0xB8,   /* camera director object of the voice owner */
    STVOICE_OWNER_PLAYER_ID = 0xDC,   /* s32 player id the camera follows */
};

/* CARDSLOT_STATE fields (named in readability round 3). */
enum {
    SD_GRID_DIR = 0x1B,   /* s8 facing of the card slot */
    SD_GRID_X = 0x19,   /* s8 grid x of the card slot */
    SD_GRID_Y = 0x1A,   /* s8 grid y of the card slot */
};

/* STVOICE fields (named in readability round 3). */
enum {
    STVOICE_CREATURE_TRIED = 0x34,   /* set once the creature spawn was attempted */
    STVOICE_CREATURE_MADE = 0x38,   /* set when the creature was created */
};

/* ACTLIST fields (named in readability round 3). */
enum {
    ACTLIST_VF_KIND = 0x14,   /* virtual method returning the idle camera choice kind */
    ACTLIST_CHILD = 0x10,   /* child list object (sub choice source) */
};

/* PSO3_TObjButterflyLobby_Update (801CFACC, 603 instructions). r3 butterfly.
 * Lobby butterfly flight. Height target = +0x9C + r2-0x4B54 * sin(+0xBE). Unless +0xC1 (landing)
 * it climbs/sinks toward it (+0xB8 clamped, flap +0xB4, vertical speed +0xA8, wing phase +0xB0
 * wrapping at r2-0x4B50); while landing it sinks until the phase wraps, then clears +0xC1.
 * Horizontal motion by state +0xC0: 0 = glide (damp r2-0x4B2C), 1 = wander (random push rotated
 * by the heading +0x60, or damp r2-0x4B1C while landing), 2 = turn left/right (+0xC2) then wander.
 * Moves +0x38 by the velocity one axis at a time through csnVector (blocked moves are dropped;
 * a blocked climb resets +0x9C to the height and nudges it by r2-0x4B0C), keeps the height within
 * r2-0x4B08/r2-0x4B04 of the target, counts down the state timer +0xBC (picking the next state
 * at 0) and advances the sine phase +0xBE by a random step. Returns that step in r3, f1 =
 * r2-0x4AF0. (The original keeps the height target in f31; the caller's f31 is untouched.) */
void port_TObjButterflyLobby_Update(CPUState* ctx) {
    const u32 b = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x80);
    /* height target = resting height + amplitude * sin(sine phase) */
    guest_call(ctx, PSO3_TObjButterflyLobby_UpdateVisibility, b);
    guest_call(ctx, PSO3_Nj_Sin_80384780, (u32)g_s16(ctx, b + BFLY_SINE));              /* PSO3_Nj_Sin -> f1 */
    set_fpr(ctx, 2, g_f32(ctx, POOL_AMPLITUDE_4B54));
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_HEIGHT));
    const double wave = fma_single_p12(ctx, ctx->fpr[2], ctx->fpr[1], ctx->fpr[0]);

    /* flying: climb or sink toward the target, flap, advance the wing phase (wraps at the limit) */
    if (g_u8(ctx, b + BFLY_LANDING) == 0) {
        butterfly_climb_p12(ctx, b, wave, -0x4B50, -0x4B4C);
        set_fpr(ctx, 1, g_f32(ctx, G_F32_0_01_2804));
        set_fpr(ctx, 0, g_f32(ctx, b + BFLY_LIFT));
        set_fpr(ctx, 2, g_f32(ctx, G_F32_TWO_2800));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
        set_fpr(ctx, 0, g_f32(ctx, G_F32_0_3_27FC));
        set_fpr(ctx, 3, g_f32(ctx, G_F32_0_027));
        set_fpr(ctx, 4, g_f32(ctx, G_F32_0_1_27E4));
        fmadds_to_fpr(ctx, 1, ctx->fpr[2], ctx->fpr[1], ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, POOL_WING_LIMIT_4B50));
        write_f32(ctx, b + BFLY_FLAP, ctx->fpr[1]);
        set_fpr(ctx, 2, g_f32(ctx, b + BFLY_LIFT));
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_VEL_Y));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[3] * ctx->fpr[2]));
        fmadds_to_fpr(ctx, 1, ctx->fpr[4], ctx->fpr[2], ctx->fpr[1]);
        write_f32(ctx, b + BFLY_VEL_Y, ctx->fpr[1]);
        set_fpr(ctx, 2, g_f32(ctx, b + BFLY_WING_PHASE));
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_FLAP));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[2] + ctx->fpr[1]));
        write_f32(ctx, b + BFLY_WING_PHASE, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_WING_PHASE));
        if (ctx->fpr[1] > ctx->fpr[0]) {
            set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_4B70));
            write_f32(ctx, b + BFLY_WING_PHASE, ctx->fpr[0]);
        }
    } else {
        /* landing: sink until the wing phase wraps, then land (clear the flag) */
        butterfly_climb_p12(ctx, b, wave, -0x4B34, -0x4B5C);
        set_fpr(ctx, 1, g_f32(ctx, G_F32_0_1_27E4));
        set_fpr(ctx, 0, g_f32(ctx, b + BFLY_LIFT));
        set_fpr(ctx, 2, g_f32(ctx, G_F32_TWO_2800));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
        set_fpr(ctx, 0, g_f32(ctx, G_F32_0_32));
        set_fpr(ctx, 3, g_f32(ctx, G_F32_0_027));
        set_fpr(ctx, 4, g_f32(ctx, G_F32_HALF_27D4));
        fmadds_to_fpr(ctx, 1, ctx->fpr[2], ctx->fpr[1], ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, POOL_WING_LIMIT_4B50));
        write_f32(ctx, b + BFLY_FLAP, ctx->fpr[1]);
        set_fpr(ctx, 2, g_f32(ctx, b + BFLY_LIFT));
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_VEL_Y));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[3] * ctx->fpr[2]));
        fnmsubs_to_fpr(ctx, 1, ctx->fpr[4], ctx->fpr[2], ctx->fpr[1]);
        write_f32(ctx, b + BFLY_VEL_Y, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_VEL_Y));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[3]));
        write_f32(ctx, b + BFLY_VEL_Y, ctx->fpr[1]);
        set_fpr(ctx, 2, g_f32(ctx, b + BFLY_WING_PHASE));
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_FLAP));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[2] + ctx->fpr[1]));
        write_f32(ctx, b + BFLY_WING_PHASE, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_WING_PHASE));
        if (ctx->fpr[1] > ctx->fpr[0]) {
            set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_4B70));
            write_f32(ctx, b + BFLY_WING_PHASE, ctx->fpr[0]);
            g_w8(ctx, b + BFLY_LANDING, 0);
        }
    }

    /* horizontal motion by state: glide / wander / turn then wander */
    switch (g_u8(ctx, b + BFLY_STATE)) {
    case 0:
        butterfly_damp_p12(ctx, b, -0x4B2C);
        break;
    case 1:
        if (g_u8(ctx, b + BFLY_LANDING) == 0) butterfly_wander_p12(ctx, b, sp, 0x48, 0x38, -0x4B28, 0x2C, -0x4B20);
        else butterfly_damp_p12(ctx, b, -0x4B1C);
        break;
    case 2:
        if (g_u8(ctx, b + BFLY_TURN_DIR) == 0) butterfly_turn_p12(ctx, b, sp, 1, 0x50, 0x48, 0x58);
        else butterfly_turn_p12(ctx, b, sp, 0, 0x58, 0x50, 0x48);
        if (g_u8(ctx, b + BFLY_LANDING) == 0) butterfly_wander_p12(ctx, b, sp, 0x58, 0x20, -0x4B14, 0x14, -0x4B1C);
        else butterfly_damp_p12(ctx, b, -0x4B10);
        break;
    default:
        break;
    }

    /* move one axis at a time: y (+0xA8), x (+0xA4), z (+0xAC) */
    guest_call(ctx, FN7_VEC3_COPY, sp + STK_BFLY_NEXT, b + BFLY_POS);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_BFLY_NEXT_Y));
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_VEL_Y));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, sp + STK_BFLY_NEXT_Y, ctx->fpr[0]);
    if (guest_call(ctx, PSO3_csnVector, b + BFLY_POS, sp + STK_BFLY_NEXT, 0xFFFFFFFFu) == 0) {
        guest_call(ctx, FN7_VEC3_COPY, b + BFLY_POS, sp + STK_BFLY_NEXT);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_POS_Y));
        set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_4B70));
        write_f32(ctx, b + BFLY_HEIGHT, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_VEL_Y));
        const int sinking = ctx->fpr[1] < ctx->fpr[0];
        set_fpr(ctx, 1, g_f32(ctx, b + BFLY_HEIGHT));
        set_fpr(ctx, 0, g_f32(ctx, POOL_NUDGE_4B0C));
        set_fpr(ctx, 0, round_to_single(sinking ? ctx->fpr[1] + ctx->fpr[0] : ctx->fpr[1] - ctx->fpr[0]));
        write_f32(ctx, b + BFLY_HEIGHT, ctx->fpr[0]);
    }
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_BFLY_NEXT));
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_VEL_X));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, sp + STK_BFLY_NEXT, ctx->fpr[0]);
    if (guest_call(ctx, PSO3_csnVector, b + BFLY_POS, sp + STK_BFLY_NEXT, 0xFFFFFFFFu) == 0) guest_call(ctx, FN7_VEC3_COPY, b + BFLY_POS, sp + STK_BFLY_NEXT);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_BFLY_NEXT_Z));
    set_fpr(ctx, 0, g_f32(ctx, b + BFLY_VEL_Z));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, sp + STK_BFLY_NEXT_Z, ctx->fpr[0]);
    if (guest_call(ctx, PSO3_csnVector, b + BFLY_POS, sp + STK_BFLY_NEXT, 0xFFFFFFFFu) == 0) guest_call(ctx, FN7_VEC3_COPY, b + BFLY_POS, sp + STK_BFLY_NEXT);

    /* keep the height within the band around the target */
    set_fpr(ctx, 0, g_f32(ctx, POOL_BAND_UP_4B08));
    set_fpr(ctx, 1, g_f32(ctx, b + BFLY_POS_Y));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] + wave));
    if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, b + BFLY_POS_Y, ctx->fpr[0]);
    else {
        set_fpr(ctx, 0, g_f32(ctx, POOL_BAND_DOWN_4B04));
        set_fpr(ctx, 0, round_to_single(wave - ctx->fpr[0]));
        if (ctx->fpr[1] < ctx->fpr[0]) write_f32(ctx, b + BFLY_POS_Y, ctx->fpr[0]);
    }

    /* state timer */
    const s32 timer = g_s16(ctx, b + BFLY_TIMER);
    if (timer != 0) g_w16(ctx, b + BFLY_TIMER, (u32)(timer - 1));
    else {
        switch (g_u8(ctx, b + BFLY_STATE)) {
        case 0:
            g_w8(ctx, b + BFLY_STATE, 1);
            butterfly_offset_duration_p12(ctx, b, sp, -0x4B60);
            break;
        case 1:
            if (butterfly_chance_p12(ctx, sp + STK_BFLY_RAND, -0x4B6C)) butterfly_start_turn_p12(ctx, b, sp);
            else {
                g_w8(ctx, b + BFLY_STATE, 0);
                butterfly_duration_p12(ctx, b, sp, -0x4AFC);
            }
            break;
        case 2:
            if (butterfly_chance_p12(ctx, sp + STK_BFLY_RAND, -0x4AF8)) butterfly_start_turn_p12(ctx, b, sp);
            else {
                g_w8(ctx, b + BFLY_STATE, 1);
                butterfly_offset_duration_p12(ctx, b, sp, -0x4AFC);
            }
            break;
        default:
            break;
        }
    }

    /* sine phase step = trunc(r2-0x4AF4 + r2-0x4AF0 * r2-0x4B68 * rand) */
    butterfly_rand_p12(ctx, sp + STK_BFLY_RAND, 0);
    set_fpr(ctx, 2, g_f32(ctx, POOL_RAND_SCALE_4B68));
    set_fpr(ctx, 1, g_f32(ctx, POOL_PHASE_STEP_4AF0));
    set_fpr(ctx, 3, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr(ctx, 0, g_f32(ctx, POOL_PHASE_BASE_4AF4));
    const s32 phase = g_s16(ctx, b + BFLY_SINE);
    set_fpr(ctx, 2, round_to_single(ctx->fpr[2] * ctx->fpr[3]));
    fmadds_to_fpr(ctx, 0, ctx->fpr[1], ctx->fpr[2], ctx->fpr[0]);
    const u32 step = fctiwz_store107(ctx, 0, ctx->fpr[0], sp + STK_BFLY_STEP);
    g_w16(ctx, b + BFLY_SINE, (u32)phase + step);
    ctx->gpr[3] = step;
    port_frame_leave(ctx, 0x80);
}

/* ===================================================================================== */
/* Stage voice / battle camera director                                                   */
/* ===================================================================================== */

#define VOICE_A8_P12        PSO3_ObjRef_GetA8   /* PSO3_ObjRef_GetA8(voice) -> stage child host */
#define VOICE_VF12_P12      PSO3_TObject_CallVf12_801DD254   /* PSO3_TObject_CallVf12(host, -1) -> battle player */
#define VOICE_SUB20_P12     PSO3_Obj_GetSub20_801DEA0C   /* PSO3_Obj_GetSub20(host) -> action pool */
#define VOICE_OWNER_P12     PSO3_BattleCtx_GetSlotOwner140   /* PSO3_BattleCtx_GetSlotOwner140(host, slot) */
#define VOICE_OWNER_POS_P12 PSO3_BattleCtx_GetSlotOwnerPos   /* PSO3_BattleCtx_GetSlotOwnerPos(host, slot, pos, rot) */
#define VOICE_POSROT_P12    PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC   /* PSO3_TCFigureCreatureBase_GetPosAndRot(fig, pos, rot) */
#define VOICE_FIELD74_P12   PSO3_Table9b08_SetField74   /* PSO3_Table9b08_SetField74(director, mode) */
#define VOICE_TARGET_P12    PSO3_AI_SetPlayerTarget   /* PSO3_AI_SetPlayerTarget(director, player) */
#define VOICE_ORFLAGS_P12   PSO3_Obj_OrFlags14   /* PSO3_Obj_OrFlags14(pool, bits) */
#define VOICE_QUEUE_P12     PSO3_StageComp_Voice_QueueVoiceAction   /* PSO3_StageComp_Voice_QueueVoiceAction(voice, action) */
#define VOICE_EMITTER_P12   PSO3_StageComp_Voice_SetVoiceEmitter   /* PSO3_StageComp_Voice_SetVoiceEmitter(director, id, pos, f1 angle) */
#define VOICE_GLOBAL_P12    PSO3_Battle_GetGlobal4900   /* PSO3_Battle_GetGlobal4900(-1) -> board */
#define VOICE_ACTIVE_P12    PSO3_ActionList_GetActiveRecord_801E5F24   /* PSO3_ActionList_GetActiveRecord(list) */
#define VOICE_KIND2_P12     PSO3_List_FindLastKind2_801E58CC   /* PSO3_List_FindLastKind2(list) */
#define VOICE_SLOTREC_P12   PSO3_BattlePlayer_GetCardSlotRec_801EF5EC   /* PSO3_BattlePlayer_GetCardSlotRec(player, 0, -1) */

/* action record fields (ActionPool_GetRecord result, 0x15C bytes) and pool */
enum {
    AREC_HANDLE   = 0x0C,    /* s16: the acting card (-1 = none) */
    AREC_PLAYER   = 0x50,    /* s8: the acting player */
    AREC_FIELD_52 = 0x52,    /* u8 */
    AREC_CARD     = 0x58,    /* s16: the card the record refers to */
    AREC_FLAGS    = 0x154,   /* u32 */
    AQ_LIST_COUNT = 0x3120,  /* pool: s32 number of declared records */
    ACTREC_ATTACKER = 0x3C,  /* record: s16 slot of the attacking card */
    ACTREC_DEFENDER = 0x88,  /* record: s16 slot of the target card */
};
/* stage voice (camera director) object fields */
enum {
    STVOICE_FRAME     = 0x10,   /* frame counter */
    STVOICE_HOLD      = 0x14,   /* frames the current camera is held */
    STVOICE_CHOICE    = 0x18,   /* idle camera choice (action list kind) */
    STVOICE_SUB_CHOICE = 0x1C,  /* idle camera sub choice */
    STVOICE_MODE      = 0x20,   /* camera mode */
    STVOICE_PLAYER    = 0x24,   /* player id the camera is for */
    STVOICE_TURN      = 0x28,   /* turn number the camera was set in */
    STVOICE_STARTED   = 0x2C,   /* set after the first update */
    STVOICE_CHANGED   = 0x30,   /* set when the camera changed (queues a voice action) */
    STVOICE_LAST_SLOT = 0x3C,   /* s16 last slot the camera looked at */
};
/* loop state of PSO3_StageComp_Voice_Update (the original's r22..r28) */
typedef struct {
    u32 voice, sp;     /* r31, frame */
    u32 pool;          /* r26: action pool of the child host (Obj_GetSub20) */
    u32 rec;           /* r27: current action record */
    u32 turn;          /* r25: the pool's turn number (+0x08) or the voice's +0x28 */
    u32 remote;        /* r28: nonzero = do not retarget the AI player */
    u32 index;         /* r22: next action record index */
    u32 again;         /* r24: look at the next record */
    u32 handled;       /* r23: an action chose the camera this frame */
} VoiceLoop_p12;

static u32 voice_host_p12(CPUState* ctx, u32 voice) { return guest_call(ctx, VOICE_A8_P12, voice); }
static u32 voice_pool_p12(CPUState* ctx, u32 voice) { return guest_call(ctx, VOICE_SUB20_P12, voice_host_p12(ctx, voice)); }
static u32 voice_director_p12(CPUState* ctx, u32 voice) { return g_u32(ctx, g_u32(ctx, voice) + STVOICE_OWNER_DIRECTOR); }

/* +0x24 = the player id (+0xDC of the voice owner) and retarget the AI on it; r5 passes through */
static void voice_target_p12(CPUState* ctx, u32 voice) {
    const u32 owner = g_u32(ctx, voice);
    const u32 player = g_u32(ctx, owner + STVOICE_OWNER_PLAYER_ID);
    g_w32(ctx, voice + STVOICE_PLAYER, player);
    guest_call(ctx, VOICE_TARGET_P12, g_u32(ctx, owner + STVOICE_OWNER_DIRECTOR), (u32)(s32)(s16)player);
}

/* emitter angle f1 = r2-0x4898 * ((rot & 0xFFFF) / divisor) from a 16-bit rotation word, the
 * int-to-float slot at slot; leaves f0 = the quotient, f2 = bias (or the scale when scale_in_f2)
 * and f3 = the scale otherwise, as the original's register choice */
static void voice_angle_p12(CPUState* ctx, u32 slot, u32 rot, s32 divisor, int scale_in_f2) {
    const double bias = read_f64(ctx, G_BUTTERFLY_LOBBY_I2F_BIAS_F64);
    set_fpr_ps0(ctx, 2, bias);
    const double m = magic107(ctx, slot, (rot & 0xFFFFu) ^ 0x80000000u);
    const double div = g_f32(ctx, CONST_POOL(divisor)), scale = g_f32(ctx, G_F64_1_44115E18);
    set_fpr(ctx, 1, round_to_single(m - bias));
    set_fpr(ctx, scale_in_f2 ? 2 : 3, scale);
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] / div));
    set_fpr(ctx, 1, round_to_single(scale * ctx->fpr[0]));
}

/* action kinds 5/6, attack (+0x154 bit 4 set): aim the camera from the attacker slot +0x0C at the
 * target slot +0x58 once per attack, set the seat voice volume, camera mode 0x0F */
static void voice_attack_p12(CPUState* ctx, VoiceLoop_p12* v) {
    const u32 voice = v->voice, rec = v->rec, sp = v->sp;
    g_w32(ctx, voice + STVOICE_HOLD, 0);
    g_w32(ctx, voice + STVOICE_CHOICE, 0xFFFFFFFFu);
    int fresh = 1;
    if (voice_pool_p12(ctx, voice)) fresh = (s32)guest_call(ctx, PSO3_StageComp_Voice_GetField0, voice_pool_p12(ctx, voice)) > 0;   /* GetField0 */
    if (fresh && g_s32(ctx, voice + STVOICE_MODE) == 0xF && g_u32(ctx, voice + STVOICE_TURN) == v->turn &&
        g_s16(ctx, rec + AREC_HANDLE) == g_s16(ctx, voice + STVOICE_LAST_SLOT)) fresh = 0;
    if (!fresh) {
        if (!guest_call(ctx, PSO3_AnimCtl_IsPlaying_Thunk, v->pool))
            guest_call(ctx, PSO3_Table_CheckNonNull, voice_director_p12(ctx, voice));
        v->handled = 1;
        return;
    }
    g_w16(ctx, voice + STVOICE_LAST_SLOT, (u32)g_s16(ctx, rec + AREC_HANDLE));
    const u32 owner = guest_call(ctx, VOICE_OWNER_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, rec + AREC_HANDLE));
    if (voice_pool_p12(ctx, voice) &&
        guest_call(ctx, VOICE_OWNER_POS_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, rec + AREC_HANDLE), sp + 0x150, sp + 0x138) &&
        guest_call(ctx, VOICE_OWNER_POS_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, rec + AREC_CARD), sp + 0x144, sp + 0x12C)) {
        s32 shot = -1;
        u32 aim = 5;
        if (guest_call(ctx, PSO3_Object_Get14_801DEA34, voice_pool_p12(ctx, voice)) & 0x20) aim = 0xC;
        else if (guest_call(ctx, PSO3_Object_Get14_801DEA34, voice_pool_p12(ctx, voice)) & 0x100) aim = 0xE;
        else if (g_s8(ctx, G_GAME_TURN_SE_MODE + 6) >= 4) aim = 0xE;
        else {
            shot = (s32)guest_call(ctx, PSO3_StageComp_Voice_GetField20, voice_pool_p12(ctx, voice));               /* GetField20 */
            if (shot >= 0 || shot == -2) {
                aim = 0xD;
                if (shot == -2) shot = -1;
            }
        }
        guest_call(ctx, PSO3_TCFigureCreature_InitAim, voice_director_p12(ctx, voice), owner, sp + 0x150, sp + 0x144, aim,   /* InitAim */
                   shot >= 0 ? (u32)shot : 0);
    }
    if (v->remote == 0) voice_target_p12(ctx, voice);
    if (owner) {
        const u32 base = guest_call(ctx, PSO3_StageComp_Voice_GetField4, voice_pool_p12(ctx, voice));            /* GetField4 */
        const u32 n = guest_call(ctx, virtual_method(ctx, owner, 0xF4), owner);
        const double bias = read_f64(ctx, G_BUTTERFLY_LOBBY_I2F_BIAS_F64);
        set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x188, (n + base) ^ 0x80000000u));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[0] - bias));
        guest_call(ctx, PSO3_StageComp_Voice_SetSeatVoiceVolume, voice_director_p12(ctx, voice), g_u32(ctx, voice));   /* SetSeatVoiceVolume(f1) */
    }
    guest_call(ctx, VOICE_FIELD74_P12, voice_director_p12(ctx, voice), 0xF);
    guest_call(ctx, PSO3_AttackPreview_CollectCardIds_Thunk, rec);
    guest_call(ctx, VOICE_ORFLAGS_P12, v->pool, 0x200);
    guest_call(ctx, VOICE_QUEUE_P12, voice, 0xA);
    g_w32(ctx, voice + STVOICE_MODE, 0xF);
    g_w32(ctx, voice + STVOICE_CHANGED, 1);
    g_w32(ctx, voice + STVOICE_TURN, v->turn);
    v->handled = 1;
}

/* action kinds 5/6 before the attack lands: unless the pool still has a flagged action (then
 * look at the next record), point the voice emitter at the target figure, camera mode 7 */
static void voice_attack_wait_p12(CPUState* ctx, VoiceLoop_p12* v) {
    const u32 voice = v->voice, rec = v->rec, sp = v->sp;
    if (!voice_pool_p12(ctx, voice) || guest_call(ctx, PSO3_ActionPool_FindFlagged, voice_pool_p12(ctx, voice))) {
        v->again = 1;
        v->index++;
        return;
    }
    g_w32(ctx, voice + STVOICE_HOLD, 0);
    g_w32(ctx, voice + STVOICE_CHOICE, 0xFFFFFFFFu);
    if (!(g_s32(ctx, voice + STVOICE_MODE) == 7 && g_s16(ctx, rec + AREC_HANDLE) == g_s16(ctx, voice + STVOICE_LAST_SLOT))) {
        g_w16(ctx, voice + STVOICE_LAST_SLOT, (u32)g_s16(ctx, rec + AREC_HANDLE));
        const u32 fig = guest_call(ctx, VOICE_OWNER_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, rec + AREC_CARD));
        const u32 slot = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, voice_host_p12(ctx, voice), (u32)g_s16(ctx, rec + AREC_CARD));   /* GetSlotEntry5910 */
        if (fig && slot && guest_call(ctx, VOICE_POSROT_P12, fig, sp + 0x120, sp + 0x114)) {
            const u32 data = guest_call(ctx, FN7_SLOT_SUB, slot);
            voice_angle_p12(ctx, sp + 0x188, g_u32(ctx, sp + 0x118), -0x4894, 0);
            guest_call(ctx, VOICE_EMITTER_P12, voice_director_p12(ctx, voice), (u32)g_s16(ctx, data + 6), sp + 0x120,
                       g_u32(ctx, voice), data);
            guest_call(ctx, VOICE_QUEUE_P12, voice, 0xA);
            if (v->remote == 0) voice_target_p12(ctx, voice);
            guest_call(ctx, VOICE_FIELD74_P12, voice_director_p12(ctx, voice), 7);
            guest_call(ctx, VOICE_ORFLAGS_P12, v->pool, 0x200);
            g_w32(ctx, voice + STVOICE_MODE, 7);
            g_w32(ctx, voice + STVOICE_CHANGED, 1);
        }
    }
    v->handled = 1;
}

/* action kinds 2/4, summon/move: +0x52 == 7 points the emitter at the card's cell (facing from the
 * team or the slot owner) with camera mode 5 (no record or +0x54 == 2) or 6; +0x52 == 0x0F follows
 * the player's figure (moved onto its board cell when the board can project it), camera mode 7 */
static void voice_move_p12(CPUState* ctx, VoiceLoop_p12* v) {
    const u32 voice = v->voice, rec = v->rec, sp = v->sp;
    g_w32(ctx, voice + STVOICE_HOLD, 0);
    v->handled = 1;
    if (g_u8(ctx, rec + AREC_FIELD_52) == 7) {
        const s32 mode = g_s32(ctx, voice + STVOICE_MODE);
        if (!((mode == 5 || mode == 6) && g_s16(ctx, rec + AREC_CARD) == g_s16(ctx, voice + STVOICE_LAST_SLOT))) {
            g_w32(ctx, voice + STVOICE_CHOICE, 0xFFFFFFFFu);
            g_w16(ctx, voice + STVOICE_LAST_SLOT, (u32)g_s16(ctx, rec + AREC_CARD));
            const u32 player = guest_call(ctx, VOICE_VF12_P12, voice_host_p12(ctx, voice), 0xFFFFFFFFu);
            const u32 slot = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_Thunk, player, rec + AREC_PLAYER);
            if (slot) {
                u32 facing = guest_call(ctx, PSO3_TeamMask_ToIndex_Thunk, (u32)g_s8(ctx, slot + SD_GRID_DIR)) + 0x8000u;
                if (g_s16(ctx, slot + 4) == 0) {
                    const u32 fig = guest_call(ctx, VOICE_OWNER_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, slot + 8));
                    if (fig && guest_call(ctx, VOICE_POSROT_P12, fig, sp + 0x108, sp + 0xFC)) facing = g_u32(ctx, sp + 0x100);
                }
                if (guest_call(ctx, VOICE_GLOBAL_P12, 0xFFFFFFFFu)) {
                    const double bias = read_f64(ctx, G_BUTTERFLY_LOBBY_I2F_BIAS_F64);
                    set_fpr_ps0(ctx, 2, bias);
                    set_fpr(ctx, 0, g_f32(ctx, G_F32_ZERO_2AB0));
                    set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0x188, (u32)g_s8(ctx, slot + SD_GRID_X) ^ 0x80000000u));
                    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
                    write_f32(ctx, sp + 0xF0, ctx->fpr[1]);
                    write_f32(ctx, sp + 0xF4, ctx->fpr[0]);
                    set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x190, (u32)g_s8(ctx, slot + SD_GRID_Y) ^ 0x80000000u));
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - bias));
                    write_f32(ctx, sp + 0xF8, ctx->fpr[0]);
                    const u32 board = guest_call(ctx, VOICE_GLOBAL_P12, 0xFFFFFFFFu, 0x80410000u);
                    const u32 project = g_u32(ctx, g_u32(ctx, board + BOARD_VTABLE) + BOARD_VF_CELL_POS);
                    if (guest_call(ctx, project, board, sp + 0xE4, sp + 0xF0, 0, 0)) {
                        voice_angle_p12(ctx, sp + 0x190, facing, -0x4894, 1);
                        guest_call(ctx, VOICE_EMITTER_P12, voice_director_p12(ctx, voice), (u32)g_s16(ctx, slot + 6), sp + 0xE4);
                    }
                }
            }
            if (v->remote == 0) voice_target_p12(ctx, voice);
            const u32 camera = (!slot || g_s16(ctx, rec + 0x54) == 2) ? 5 : 6;
            guest_call(ctx, VOICE_FIELD74_P12, voice_director_p12(ctx, voice), camera);
            g_w32(ctx, voice + STVOICE_MODE, camera);
            guest_call(ctx, VOICE_ORFLAGS_P12, v->pool, 0x200);
            g_w32(ctx, voice + STVOICE_CHANGED, 1);
        }
    }
    if (g_u8(ctx, rec + AREC_FIELD_52) != 0xF) return;
    if (g_s32(ctx, voice + STVOICE_MODE) == 7 && g_s16(ctx, rec + AREC_CARD) == g_s16(ctx, voice + STVOICE_LAST_SLOT)) return;
    g_w32(ctx, voice + STVOICE_CHOICE, 0xFFFFFFFFu);
    g_w16(ctx, voice + STVOICE_LAST_SLOT, (u32)g_s16(ctx, rec + AREC_CARD));
    const u32 entry = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, voice_host_p12(ctx, voice), 0, (u32)g_s8(ctx, rec + AREC_PLAYER));   /* GetPlayerSlotEntry */
    if (!entry) return;
    const u32 fig = guest_call(ctx, PSO3_Obj_Get140, entry);
    if (!fig) return;
    if (!guest_call(ctx, VOICE_POSROT_P12, fig, sp + 0xD8, sp + 0xCC)) return;
    if (guest_call(ctx, VOICE_GLOBAL_P12, 0xFFFFFFFFu)) {
        const double bias = read_f64(ctx, G_BUTTERFLY_LOBBY_I2F_BIAS_F64);
        const u32 d1 = guest_call(ctx, FN7_SLOT_SUB, guest_call(ctx, FN7_SLOT_OBJ, fig, 0xFFFFFFFFu));
        set_fpr_ps0(ctx, 1, bias);
        set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x190, (u32)g_s8(ctx, d1 + SD_GRID_X) ^ 0x80000000u));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - bias));
        write_f32(ctx, sp + 0xC0, ctx->fpr[0]);
        const u32 d2 = guest_call(ctx, FN7_SLOT_SUB, guest_call(ctx, FN7_SLOT_OBJ, fig, 0xFFFFFFFFu, G_BUTTERFLY_LOBBY_I2F_BIAS_F64));
        set_fpr(ctx, 0, g_f32(ctx, G_F32_ZERO_2AB0));
        set_fpr_ps0(ctx, 2, bias);
        set_fpr_ps0(ctx, 1, magic107(ctx, sp + 0x188, (u32)g_s8(ctx, d2 + SD_GRID_Y) ^ 0x80000000u));
        write_f32(ctx, sp + 0xC4, ctx->fpr[0]);
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - bias));
        write_f32(ctx, sp + 0xC8, ctx->fpr[0]);
        const u32 board = guest_call(ctx, VOICE_GLOBAL_P12, 0xFFFFFFFFu, G_BUTTERFLY_LOBBY_I2F_BIAS_F64);
        const u32 project = g_u32(ctx, g_u32(ctx, board + BOARD_VTABLE) + BOARD_VF_CELL_POS);
        if (guest_call(ctx, project, board, sp + 0xB4, sp + 0xC0, 0, 0)) guest_call(ctx, FN7_VEC3_COPY, sp + 0xD8, sp + 0xB4);
    }
    const u32 data = guest_call(ctx, FN7_SLOT_SUB, entry);
    voice_angle_p12(ctx, sp + 0x190, g_u32(ctx, sp + 0xD0), -0x4894, 0);
    guest_call(ctx, VOICE_EMITTER_P12, voice_director_p12(ctx, voice), (u32)g_s16(ctx, data + 6), sp + 0xD8,
               g_u32(ctx, voice), data);
    if (v->remote == 0) voice_target_p12(ctx, voice);
    guest_call(ctx, VOICE_FIELD74_P12, voice_director_p12(ctx, voice), 7);
    guest_call(ctx, VOICE_ORFLAGS_P12, v->pool, 0x200);
    g_w32(ctx, voice + STVOICE_MODE, 7);
    g_w32(ctx, voice + STVOICE_CHANGED, 1);
}

/* action kind 7: once the pool's +0x00 is 1 and the record has no sub-kind, fill the pre-dice panel
 * from the target figure and move the card camera to it */
static void voice_camera_p12(CPUState* ctx, VoiceLoop_p12* v) {
    const u32 voice = v->voice, rec = v->rec, sp = v->sp;
    v->handled = 1;
    if (g_s8(ctx, rec + AREC_FIELD_52) != 0) return;
    if (guest_call(ctx, PSO3_StageComp_Voice_GetField0, v->pool) != 1) return;              /* GetField0 */
    g_w32(ctx, voice + STVOICE_HOLD, 0);
    g_w32(ctx, voice + STVOICE_CHOICE, 0xFFFFFFFFu);
    g_w32(ctx, voice + STVOICE_CHANGED, 1);
    const u32 fig = guest_call(ctx, VOICE_OWNER_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, rec + AREC_CARD));
    if (!fig) return;
    guest_call(ctx, PSO3_TCAeLayPreDice_FillPlayerPanelFromCard, fig);
    if (!guest_call(ctx, VOICE_POSROT_P12, fig, sp + 0xA8, sp + 0x9C)) return;
    const u32 rot = g_u32(ctx, sp + 0xA0);
    const u32 data = guest_call(ctx, FN7_SLOT_SUB, guest_call(ctx, FN7_SLOT_OBJ, fig, 0xFFFFFFFFu));
    voice_angle_p12(ctx, sp + 0x190, rot, -0x4894, 1);
    guest_call(ctx, PSO3_TCardCameraDirector_SetModeAndPos, voice_director_p12(ctx, voice), sp + 0xA8, (u32)g_s16(ctx, data + 6), G_BUTTERFLY_LOBBY_I2F_BIAS_F64);   /* SetModeAndPos(f1) */
    guest_call(ctx, VOICE_ORFLAGS_P12, v->pool, 0x200);
}

/* follow the active record's slot owner with the camera (mode 0x0E) and hold for 0x14 frames */
static void voice_follow_active_p12(CPUState* ctx, u32 voice, u32 list, u32 pos, u32 rot) {
    const u32 active = guest_call(ctx, VOICE_ACTIVE_P12, list);
    if (guest_call(ctx, VOICE_OWNER_POS_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, active + AREC_HANDLE), pos, rot)) {
        guest_call(ctx, PSO3_Vec3_Copy_ThunkH, voice_director_p12(ctx, voice), pos);
        guest_call(ctx, PSO3_CheckDistInRangeAndCopy, voice_director_p12(ctx, voice), pos);
    }
    g_w32(ctx, voice + STVOICE_HOLD, 0x14);
}

/* queue voice action 0x0A, and 0x0B too when +0x30 is set (clearing it) */
static void voice_queue_actions_p12(CPUState* ctx, u32 voice) {
    guest_call(ctx, VOICE_QUEUE_P12, voice, 0xA);
    if (g_s32(ctx, voice + STVOICE_CHANGED) == 0) return;
    g_w32(ctx, voice + STVOICE_CHANGED, 0);
    guest_call(ctx, VOICE_QUEUE_P12, voice, 0xB);
}

/* idle choice 8: three-figure battle camera (attacker +0x3C, first defender that is a different
 * figure among the +0x88 entries (stride 0x15C, count +0x3120), and the player's own figure) */
static void voice_battle_camera_p12(CPUState* ctx, u32 voice, u32 sp, u32 pool, u32 choice, u32 sub_choice) {
    if (!pool) return;
    if (g_s32(ctx, pool + AQ_LIST_COUNT) == 0) return;
    if (g_s32(ctx, voice + STVOICE_CHOICE) == 8) return;
    g_w32(ctx, voice + STVOICE_CHOICE, choice);
    g_w32(ctx, voice + STVOICE_SUB_CHOICE, sub_choice);
    g_w32(ctx, voice + STVOICE_MODE, 0x12);
    g_w32(ctx, voice + STVOICE_PLAYER, g_u32(ctx, g_u32(ctx, voice) + STVOICE_OWNER_PLAYER_ID));
    const u32 player = guest_call(ctx, VOICE_VF12_P12, voice_host_p12(ctx, voice), 0xFFFFFFFFu);
    const u32 rec = guest_call(ctx, VOICE_SLOTREC_P12, player, 0, 0xFFFFFFFFu);
    u32 own = 0;
    if (rec) own = guest_call(ctx, VOICE_OWNER_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, rec + 8));
    const u32 attacker = guest_call(ctx, VOICE_OWNER_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, pool + ACTREC_ATTACKER));
    u32 defender = guest_call(ctx, VOICE_OWNER_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, pool + ACTREC_DEFENDER));
    s32 n = 1;
    u32 off = 0x15C;
    while (attacker == defender && n < g_s32(ctx, pool + AQ_LIST_COUNT)) {
        const u32 host = voice_host_p12(ctx, voice);
        const s32 cell = g_s16(ctx, pool + off + ACTREC_DEFENDER);
        off += 0x15C;
        n++;
        defender = guest_call(ctx, VOICE_OWNER_P12, host, (u32)cell);
    }
    if (!attacker || !defender || !own) return;
    if (!guest_call(ctx, VOICE_POSROT_P12, attacker, sp + 0x78, sp + 0x54)) return;
    if (!guest_call(ctx, VOICE_POSROT_P12, defender, sp + 0x6C, sp + 0x48)) return;
    if (!guest_call(ctx, VOICE_POSROT_P12, own, sp + 0x60, sp + 0x3C)) return;
    u32 side;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) {
        const u32 first = guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, (u32)g_s16(ctx, pool + ACTREC_ATTACKER));
        const u32 me = guest_call(ctx, VOICE_VF12_P12, voice_host_p12(ctx, voice), 0xFFFFFFFFu);
        const s32 seat = (s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, me);
        if ((s16)first == seat) side = 0;
        else {
            side = 2;
            u32 at = 0;
            for (s32 i = 0; i < g_s32(ctx, pool + AQ_LIST_COUNT); i++, at += 0x15C) {
                if ((s16)guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, (u32)g_s16(ctx, pool + at + ACTREC_DEFENDER)) == seat) { side = 1; break; }
            }
        }
    } else side = 1;
    g_w32(ctx, sp + 0x15C, side);
    guest_call(ctx, FN7_VEC3_COPY, sp + 0x160, sp + 0x78);
    guest_call(ctx, FN7_VEC3_COPY, sp + 0x16C, sp + 0x6C);
    guest_call(ctx, FN7_VEC3_COPY, sp + 0x178, sp + 0x60);
    g_w16(ctx, sp + 0x184, (u32)g_s16(ctx, guest_call(ctx, FN7_SLOT_SUB, guest_call(ctx, FN7_SLOT_OBJ, attacker, 0xFFFFFFFFu)) + 6));
    g_w16(ctx, sp + 0x186, (u32)g_s16(ctx, guest_call(ctx, FN7_SLOT_SUB, guest_call(ctx, FN7_SLOT_OBJ, defender, 0xFFFFFFFFu)) + 6));
    guest_call(ctx, PSO3_TCardCameraDirector_SetCameraMode_Thunk3, voice_director_p12(ctx, voice), sp + 0x15C);
    voice_queue_actions_p12(ctx, voice);
}

/* other idle choices: camera mode from the table 0x8046CD0C[choice][sub_choice] */
static void voice_table_camera_p12(CPUState* ctx, u32 voice, u32 sp, u32 list, u32 choice, u32 sub_choice) {
    const u32 row = g_u32(ctx, G_BUTTERFLY_LOBBY_ROW_TABLE + choice * 4);
    ctx->gpr[3] = row;
    if (g_s32(ctx, row + sub_choice * 4) == 0xE) {
        if (g_s32(ctx, guest_call(ctx, VOICE_ACTIVE_P12, list)) != 3) return;
        if (!guest_call(ctx, VOICE_KIND2_P12, list)) return;
    }
    g_w32(ctx, voice + STVOICE_CHOICE, choice);
    g_w32(ctx, voice + STVOICE_SUB_CHOICE, sub_choice);
    const s32 c = g_s32(ctx, voice + STVOICE_CHOICE);
    if (c >= 0xB || c < 0) return;
    const u32 table = g_u32(ctx, G_BUTTERFLY_LOBBY_ROW_TABLE + (u32)c * 4);
    ctx->gpr[3] = table;
    if (!table) return;
    const s32 mode = g_s32(ctx, table + g_u32(ctx, voice + STVOICE_SUB_CHOICE) * 4);
    if (mode == 0) return;
    if (g_s32(ctx, voice + STVOICE_MODE) == mode && g_s32(ctx, voice + STVOICE_PLAYER) == g_s32(ctx, g_u32(ctx, voice) + STVOICE_OWNER_PLAYER_ID)) {
        ctx->gpr[3] = g_u32(ctx, voice);
        return;
    }
    g_w32(ctx, voice + STVOICE_MODE, (u32)mode);
    {
        const u32 owner = g_u32(ctx, voice);
        const u32 player = g_u32(ctx, owner + STVOICE_OWNER_PLAYER_ID);
        g_w32(ctx, voice + STVOICE_PLAYER, player);
        guest_call(ctx, VOICE_TARGET_P12, g_u32(ctx, owner + STVOICE_OWNER_DIRECTOR), (u32)(s32)(s16)player, (u32)mode);
    }
    const s32 now = g_s32(ctx, voice + STVOICE_MODE);
    if (now == 0x12) return;
    if (now == 0x11) {
        const u32 player = guest_call(ctx, VOICE_VF12_P12, voice_host_p12(ctx, voice), 0xFFFFFFFFu);
        const u32 rec = guest_call(ctx, VOICE_SLOTREC_P12, player, 0, 0xFFFFFFFFu);
        u32 fig = 0;
        if (rec) fig = guest_call(ctx, VOICE_OWNER_P12, voice_host_p12(ctx, voice), (u32)g_s16(ctx, rec + 8));
        if (fig && guest_call(ctx, VOICE_POSROT_P12, fig, sp + 0x30, sp + 0x24)) {
            const u32 me = guest_call(ctx, VOICE_VF12_P12, voice_host_p12(ctx, voice), 0xFFFFFFFFu);
            const u32 seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, me);
            const u32 flag = guest_call(ctx, PSO3_Battle_PlayerHasFlag4_801EA788, seat);
            voice_angle_p12(ctx, sp + 0x190, g_u32(ctx, sp + 0x28), -0x488C, 0);
            guest_call(ctx, PSO3_TCardCameraDirector_SetModeAndPos2, voice_director_p12(ctx, voice), flag, sp + 0x30, (u32)g_s16(ctx, rec + 6));   /* SetModeAndPos2(f1) */
            if (guest_call(ctx, PSO3_Battle_PlayerHasFlag4_801EA788, (u32)g_s8(ctx, rec))) {
                const s32 subject = (s32)guest_call(ctx, PSO3_CFigure_GetSpeechSubject, fig, sp + 8);
                if (subject == 2) guest_call(ctx, PSO3_Speech_Raise, (u32)g_s8(ctx, rec), 2);
                else if (subject == 1) guest_call(ctx, PSO3_Speech_Raise, (u32)g_s8(ctx, rec), 9);
            }
        }
    }
    if (g_s32(ctx, voice + STVOICE_MODE) == 0xE) voice_follow_active_p12(ctx, voice, list, sp + 0x18, sp + 0xC);
    guest_call(ctx, VOICE_FIELD74_P12, voice_director_p12(ctx, voice), g_u32(ctx, voice + STVOICE_MODE));
    voice_queue_actions_p12(ctx, voice);
}

static void voice_update_p12(CPUState* ctx, u32 voice, u32 sp) {
    if (guest_call(ctx, PSO3_Object_SetFlagF0, 0)) return;
    if (guest_call(ctx, PSO3_Global_Test3fbc)) return;
    g_w32(ctx, voice + STVOICE_FRAME, g_u32(ctx, voice + STVOICE_FRAME) + 1);
    if (g_s32(ctx, voice + STVOICE_STARTED) == 0) {
        guest_call(ctx, PSO3_TCameraCtrl_SetModeSnap, 0xB);
        guest_call(ctx, VOICE_TARGET_P12, voice_director_p12(ctx, voice), 0);
        guest_call(ctx, VOICE_FIELD74_P12, voice_director_p12(ctx, voice), 0);
        g_w32(ctx, voice + STVOICE_MODE, 0);
        g_w32(ctx, voice + STVOICE_HOLD, 0);
        g_w32(ctx, voice + STVOICE_STARTED, 1);
    }
    if (g_s32(ctx, voice + STVOICE_CREATURE_TRIED) == 0) {
        g_w32(ctx, voice + STVOICE_CREATURE_TRIED, 1);
        if (guest_call(ctx, PSO3_TCFigureCreature_CreateForPlayerSub8C, 0x8046D120u)) {
            g_w32(ctx, voice + STVOICE_CREATURE_MADE, 1);
            return;
        }
    }
    if (!voice_host_p12(ctx, voice)) return;
    if (!guest_call(ctx, VOICE_VF12_P12, voice_host_p12(ctx, voice), 0xFFFFFFFFu)) return;
    if (guest_call(ctx, PSO3_Battle_AnyPlayerHas104)) return;

    VoiceLoop_p12 v;
    v.voice = voice;
    v.sp = sp;
    v.pool = voice_pool_p12(ctx, voice);
    v.remote = guest_call(ctx, PSO3_Object_GetA0_801DF484, guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, voice_host_p12(ctx, voice)));   /* GetA0(GetWord0) */
    v.turn = g_u32(ctx, voice + STVOICE_TURN);
    if (v.pool) v.turn = guest_call(ctx, PSO3_StageComp_Voice_GetField8, v.pool);           /* GetField8 */
    v.index = 0;
    v.again = 1;
    v.handled = 0;
    v.rec = 0;

    /* walk the pending action records while the figures are animating */
    while (v.again) {
        v.again = 0;
        if (!guest_call(ctx, PSO3_TCFigure_IsAnimPlaying_8021CB48, voice_host_p12(ctx, voice))) break;
        if (!v.pool) break;
        v.rec = guest_call(ctx, PSO3_ActionPool_GetRecord_802175C8, v.pool, v.index);
        if (!v.rec) break;
        switch (g_u32(ctx, v.rec)) {                                      /* jump table 0x8046D1E8 */
        case 2: case 4:
            voice_move_p12(ctx, &v);
            break;
        case 5: case 6:
            if (g_u32(ctx, v.rec + AREC_FLAGS) & 0x10) voice_attack_p12(ctx, &v);
            else voice_attack_wait_p12(ctx, &v);
            break;
        case 7:
            voice_camera_p12(ctx, &v);
            break;
        case 9:
            g_w32(ctx, voice + STVOICE_MODE, 0x12);
            v.handled = 1;
            g_w32(ctx, voice + STVOICE_CHANGED, 1);
            break;
        default:
            break;
        }
    }

    /* idle camera: choose from the player's action list */
    if (!voice_host_p12(ctx, voice)) return;
    const u32 list = guest_call(ctx, VOICE_VF12_P12, voice_host_p12(ctx, voice), 0xFFFFFFFFu);
    if (!list) return;
    if (!guest_call(ctx, PSO3_StageComp_ChildHost_IsStageInteractive_80216794, voice_host_p12(ctx, voice))) return;
    if (v.remote != 0 || v.handled != 0) return;
    g_w16(ctx, voice + STVOICE_LAST_SLOT, 0xFFFFu);
    const u32 choice = guest_call(ctx, g_u32(ctx, g_u32(ctx, list + 8) + ACTLIST_VF_KIND), list);
    u32 sub_choice = 0;
    const u32 child = g_u32(ctx, list + ACTLIST_CHILD);
    if (child) sub_choice = guest_call(ctx, g_u32(ctx, g_u32(ctx, child + 8) + ACTLIST_VF_KIND), child);
    if (g_s32(ctx, voice + STVOICE_MODE) == 0xE && g_s32(ctx, guest_call(ctx, VOICE_ACTIVE_P12, list)) == 3 &&
        guest_call(ctx, VOICE_KIND2_P12, list))
        voice_follow_active_p12(ctx, voice, list, sp + 0x90, sp + 0x84);
    if (choice == g_u32(ctx, voice + STVOICE_CHOICE) && sub_choice == g_u32(ctx, voice + STVOICE_SUB_CHOICE) &&
        g_s32(ctx, voice + STVOICE_PLAYER) == g_s32(ctx, g_u32(ctx, voice) + STVOICE_OWNER_PLAYER_ID)) {
        ctx->gpr[3] = g_u32(ctx, voice);
        return;
    }
    const s32 hold = g_s32(ctx, voice + STVOICE_HOLD);
    if (hold != 0 && choice != 8) {
        g_w32(ctx, voice + STVOICE_HOLD, (u32)(hold - 1));
        ctx->gpr[3] = (u32)hold;
        return;
    }
    g_w32(ctx, voice + STVOICE_HOLD, 0);
    const u32 pool = voice_pool_p12(ctx, voice);
    if (choice == 8) voice_battle_camera_p12(ctx, voice, sp, pool, choice, sub_choice);
    else voice_table_camera_p12(ctx, voice, sp, list, choice, sub_choice);
}

/* PSO3_StageComp_Voice_Update (801DD7BC, 1119 instructions). r3 stage voice/camera component.
 * Per frame (unless the scene is paused or busy): counts +0x10, first-frame camera reset (+0x2C),
 * one-time player creature creation (+0x34; +0x38 = 1 when created). While the stage figures
 * animate it walks the action pool's records: kind 9 = camera 0x12, kinds 5/6 = attack aim or
 * target emitter, kinds 2/4 = summon/move emitter, kind 7 = card camera (records waiting on a
 * flagged action advance to the next). When nothing chose a camera and the stage is interactive,
 * the player's action list picks the idle camera (+0x18/+0x1C choice): 8 = three-figure battle
 * camera, otherwise mode 0x8046CD0C[choice][sub] with AI retarget, mode 0x11 speech, mode 0x0E
 * follow; +0x14 holds the camera for some frames, +0x3C is the last slot, +0x20 the camera mode.
 * Queues voice actions 0x0A/0x0B on changes. r3 is left as the original leaves it. */
void port_StageComp_Voice_Update(CPUState* ctx) {
    const u32 voice = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x1D0);
    /* the whole update lives in voice_update_p12 and the helpers above it */
    voice_update_p12(ctx, voice, sp);
    port_frame_leave(ctx, 0x1D0);
}
/* ===================================================================================== */
/* Map folder focus, card-stack anchors, map preview grid and the 16x16 cell selector    */
/* ===================================================================================== */

/* virtual call through the table pointer at obj+table, slot `slot`, with r3 = obj */
static u32 vcall0_p13(CPUState* ctx, u32 obj, u32 table, u32 slot) {
    return guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + table) + slot), obj);
}

/* TCMapFolder fields */
enum {
    MAPF_CHILDREN     = 0x1C,    /* 32 child objects */
    MAPF_CHILD_TABLE  = 0x0C,    /* child virtual table pointer */
    MAPF_FOLLOW_SET   = 0x9C,    /* negative: pick the player to follow */
    MAPF_COMMITTED_WAIT = 0xA0,  /* committed waiting flag */
    MAPF_WAITING      = 0xA4,    /* waiting flag of the picked player */
    MAPF_LINK         = 0xA8,    /* link value stored in the players' +0x61A0 */
    MAPF_CHANGED      = 0xAC,    /* frames the settings differ from the committed ones */
    MAPF_COUNTDOWN    = 0xB0,
    PBLK_HAND_COUNT   = 0x1958,     /* player block: hand card count */
    POOL_RECORDS      = 0x24,       /* action pool: -> the record array */
    MAPF_IDLE         = 0xB4,    /* idle frames (max 6000) */
    MAPF_COMMITTED_MASK = 0xBC,  /* s32[4]: committed team mask */
    MAPF_TEAM_MASK    = 0xCC,    /* s32[4]: per player slot (-1 = not in the followed team) */
    MAPF_COMMITTED_TARGET = 0xDC,
    MAPF_TARGET       = 0xE0,    /* followed player */
    MAPF_COMMITTED_STATE = 0xE4,
    MAPF_STATE        = 0xE8,    /* action state of the followed player */
    MAPF_COMMITTED_TEAM_A = 0xEC,
    MAPF_TEAM_A       = 0xF0,
    MAPF_TEAM_B       = 0xF4,
    MAPF_COMMITTED_TEAM_B = 0xF8,
    MAPF_COMMIT_FRAMES = 15,     /* changed frames before the new settings apply */
    MAPF_IDLE_MAX     = 0x1770,  /* 6000 */
    PLAYER_STATE_VF   = 0x14,    /* player virtual method returning its action state (table at +8) */
    PLAYER_STATE_ACTING = 10,    /* action state 10 */
};
/* PSO3_TCMapFolder_Update (801DF998, 583 instructions). r3 map folder.
 * Counts down +0xB0. While +0x9C is negative, pick the player the map view should follow:
 * score every player (able to act: 3, +0x10 for the local card-battle player, +8 when not
 * participating, +4/+1/+2/+1 for an open action phase and its sub-states; otherwise 2 for the
 * local player or 1 for any active one), take the best (preferring the current +0xE0), then let a
 * playing board animation (its card's owner), a player in action state 10 or with an action
 * record of kind 2/3 override it; fall back to the first active player. Record the follow target
 * (+0xE0, +0xA4 waiting flag, +0xE8 its state, +0xF0/+0xF4 team) and the per-player team mask
 * +0xCC[4]. Then commit the pending settings to +0xA0/+0xBC.. after 15 changed frames (or at once
 * when unchanged), count idle frames +0xB4 (max 6000), mark/clear each player's +0x61A0 link and
 * update the 32 child objects (+0x1C[i], virtual +0x14 of the table at +0xC). */
void port_TCMapFolder_Update(CPUState* ctx) {
    const u32 folder = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50), score = sp + 8;
    guest_call(ctx, PSO3_Stub_NoOp);
    guest_call(ctx, PSO3_Battle_GetPlayerObjWithThunk);
    /* count down the hold timer */
    const u32 countdown = g_u32(ctx, folder + MAPF_COUNTDOWN);
    if (countdown) g_w32(ctx, folder + MAPF_COUNTDOWN, countdown - 1);
    /* no fixed follow target: pick the player the map view follows (best score, preferring the current one) */
    if (g_s32(ctx, folder + MAPF_FOLLOW_SET) < 0) {
        s32 local = g_s32(ctx, G_GAME_HUD_SEAT);                           /* r25: the local player */
        s32 pick = -1;                                                    /* r30 */
        u32 waiting = 0;                                                  /* r28 */
        s32 team = -1;                                                    /* r29 */
        if (local < 0 || local >= 4) {
            local = 0;
            ctx->gpr[3] = countdown;                                      /* r3 still holds the +0xB0 load */
            const s32 me = (s32)guest_call(ctx, PSO3_Object_ProcessL);
            if (me >= 0 && guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)me))
                local = (s32)guest_call(ctx, PSO3_Object_ProcessL);
        }
        for (u32 i = 0; i < 4; i++) {
            const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
            if (!p || !guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, i) || !guest_call(ctx, PSO3_Battle_IsPlayerActionPhaseOpen, i, 1)) continue;   /* IsPlayerActionPhaseOpen */
            team = (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, p, 0xFFFFFFFFu);
            if (guest_call(ctx, PSO3_Battle_IsPlayerActionPhaseOpen, i, 0)) break;
        }
        /* score every player: able to act 3 (+0x10 local card-battle player, +8 not participating, +1..+4 for an open action phase); otherwise 2 local / 1 other */
        s32 best = 0;                                                     /* r24 */
        for (u32 i = 0; i < 4; i++) {
            const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
            g_w32(ctx, score + i * 4, 0);
            if (p && guest_call(ctx, PSO3_Battle_PlayerMayActNow_801EBF54, p, 0xFFFFFFFFu, 0)) {
                pick = (s32)i;
                u32 v = 3;
                if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) && g_s32(ctx, G_GAME_HUD_SEAT) == (s32)i) v = 0x13;
                if (!guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, p)) v += 8;
                if (guest_call(ctx, PSO3_Battle_IsPlayerActionPhaseOpen, i, 1)) {
                    if (guest_call(ctx, PSO3_Object_Get54B_801E0708, p) & 1) v += 1;
                    if (g_u32(ctx, p + i * PLAYER_BLOCK_STRIDE + PBLK_HAND_COUNT)) v += 2;
                    v += 4;
                    if (guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, i)) {
                        const u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, i);
                        if (!(g_u32(ctx, block + 8) & 1)) v += 1;
                    }
                }
                g_w32(ctx, score + i * 4, v);
            } else if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, i)) {
                g_w32(ctx, score + i * 4, (s32)i == local ? 2u : 1u);
            }
            const s32 s = g_s32(ctx, score + i * 4);
            if (s > best) best = s;
        }
        /* best score wins (the current target on a tie) */
        for (u32 j = 0; j < 4; j++) {
            if (g_s32(ctx, score + j * 4) != best) continue;
            pick = (s32)j;
            if ((s32)j == g_s32(ctx, folder + MAPF_TARGET)) break;
        }
        if (pick == -1) {
            /* (not reachable: some score always equals the best) the scan left r3/r4/r5 like this */
            ctx->gpr[3] = 16; ctx->gpr[4] = score; ctx->gpr[5] = 4;
            if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) {
                if (local >= 0 && local < 4) pick = local;
                else {
                    pick = 0;
                    for (u32 i = 0; i < 4; i++) if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, i)) { pick = (s32)i; break; }
                }
            }
        }
        /* a board animation that is playing: follow the owner of its card */
        /* a playing board animation: follow the owner of its card */
        u32 board = 0;
        const u32 a8 = guest_call(ctx, PSO3_Obj_GetA8, folder);
        if (a8) board = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, a8);
        if (board && guest_call(ctx, PSO3_AnimCtl_IsPlaying_8021767C, board, 0xFFFFFFFFu) &&
            !guest_call(ctx, PSO3_ActionPool_FindNthPhase56Record, board, 0xFFFFFFFFu, 0)) {
            const u32 act = g_u32(ctx, board + POOL_RECORDS);
            waiting = 1;
            s32 card = g_s16(ctx, act + AREC_HANDLE);
            if (card == -1) card = g_s16(ctx, act + AREC_CARD);
            if (guest_call(ctx, PSO3_Object_Get14_801DEA34, board) & 0x10) {
                const u32 rec = guest_call(ctx, PSO3_ActionPool_GetRecord_Thunk, board, 0xFFFFFFFFu, 0x1000, 0);
                if (rec) card = g_s16(ctx, rec + AREC_CARD);
            }
            const s16 owner = (s16)guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, (u32)card);
            if (owner >= 0) pick = owner;
        }
        /* a player whose turn it is and who is in state 10 */
        for (u32 i = 0; i < 4; i++) {
            const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
            if (!p || !guest_call(ctx, PSO3_BattlePlayer_QueryStage_801EEEF8, p) ||
                !guest_call(ctx, PSO3_Battle_IsPlayersPhaseTurn_801EBDB0, p, 0xFFFFFFFFu) ||
                !guest_call(ctx, PSO3_Battle_PlayerMayActNow_801EBF54, p, 0xFFFFFFFFu, 0)) continue;
            if (vcall0_p13(ctx, p, 8, PLAYER_STATE_VF) != PLAYER_STATE_ACTING) continue;
            pick = (s32)i; waiting = 0;
            if ((s32)i == g_s32(ctx, folder + MAPF_TARGET)) break;
        }
        /* ... or whose active action record is of kind 3 or 2 */
        for (u32 i = 0; i < 4; i++) {
            const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
            if (!p || !guest_call(ctx, PSO3_BattlePlayer_QueryStage_801EEEF8, p) || !guest_call(ctx, PSO3_Battle_PlayerMayActNow_801EBF54, p, 0xFFFFFFFFu, 0) ||
                !guest_call(ctx, PSO3_Battle_IsPlayersPhaseTurn_801EBDB0, p, 0xFFFFFFFFu)) continue;
            int hit = g_s32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, p)) == 3;
            if (!hit) hit = g_s32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, p)) == 2;
            if (!hit) hit = vcall0_p13(ctx, p, 8, PLAYER_STATE_VF) == PLAYER_STATE_ACTING;
            if (!hit) continue;
            pick = (s32)i; waiting = 0;
            if ((s32)i == g_s32(ctx, folder + MAPF_TARGET)) break;
        }
        /* ... or linked to a 61A0 object that accepts it (virtual 12) with an action of kind 3 or 2 */
        for (u32 i = 0; i < 4; i++) {
            const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
            if (!p || !guest_call(ctx, PSO3_BattlePlayer_QueryStage_801EEEF8, p) || !guest_call(ctx, PSO3_Battle_PlayerMayActNow_801EBF54, p, 0xFFFFFFFFu, 0) ||
                !guest_call(ctx, PSO3_Battle_IsPlayersPhaseTurn_801EBDB0, p, 0xFFFFFFFFu)) continue;
            int hit = 0;
            if (guest_call(ctx, PSO3_Obj_Get61A0_80158288, p)) {
                const u32 link = guest_call(ctx, PSO3_Obj_Get61A0_80158288, p);
                if (guest_call(ctx, PSO3_Object_CallVf12_Thunk, link, p)) {
                    hit = g_s32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, p)) == 3;
                    if (!hit) hit = g_s32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, p)) == 2;
                }
            }
            if (!hit) hit = vcall0_p13(ctx, p, 8, PLAYER_STATE_VF) == PLAYER_STATE_ACTING;
            if (!hit) continue;
            pick = (s32)i; waiting = 0;
            if ((s32)i == g_s32(ctx, folder + MAPF_TARGET)) break;
        }
        if (pick == -1) {
            for (u32 i = 0; i < 4; i++) {
                const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
                if (!p || guest_call(ctx, PSO3_Object_Get78Bit0, p) || !guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, i)) continue;
                if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) && local != (s32)i) continue;
                pick = (s32)i;
                break;
            }
        }
        /* record the team mask of the followed team */
        s32 lead_team = -1;                                               /* r20 */
        u32 lead_part = 1;                                                /* r21 */
        if (pick >= 0) {
            const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)pick);
            if (p) {
                lead_team = (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, p, 0xFFFFFFFFu);
                lead_part = guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, p);
            }
        }
        if (pick >= 0) {
            if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) {
                for (u32 i = 0; i < 4; i++) {
                    const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
                    g_w32(ctx, folder + MAPF_TEAM_MASK + i * 4, 0xFFFFFFFFu);
                    if (!p || !guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, i) || (s32)i != pick) continue;
                    if (lead_team != -1 && lead_team != (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, p, 0xFFFFFFFFu)) continue;
                    const s32 t = (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, p, 0xFFFFFFFFu);
                    g_w32(ctx, folder + MAPF_TEAM_MASK + i * 4, i);
                    lead_team = t;
                }
            } else {
                for (u32 i = 0; i < 4; i++) {
                    const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
                    g_w32(ctx, folder + MAPF_TEAM_MASK + i * 4, 0xFFFFFFFFu);
                    if (!p || !guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, i)) continue;
                    if (lead_team != -1) {
                        if (lead_team != (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, p, 0xFFFFFFFFu)) continue;
                        if (lead_part != guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, p)) continue;
                    }
                    lead_team = (s32)guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, p, 0xFFFFFFFFu);
                    lead_part = guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, p);
                    g_w32(ctx, folder + MAPF_TEAM_MASK + i * 4, i);
                }
            }
        }
        if (pick >= 0) {
            g_w32(ctx, folder + MAPF_TARGET, (u32)pick);
            g_w32(ctx, folder + MAPF_WAITING, waiting);
            const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)pick);
            if (p) g_w32(ctx, folder + MAPF_STATE, vcall0_p13(ctx, p, 8, PLAYER_STATE_VF));
        } else {
            g_w32(ctx, folder + MAPF_STATE, 0xFFFFFFFFu);
        }
        g_w32(ctx, folder + MAPF_TEAM_A, (u32)team);
        g_w32(ctx, folder + MAPF_TEAM_B, (u32)team);
    }
    /* commit the follow settings */
    if (guest_call(ctx, PSO3_TCMapFolder_AreAllPlayersIdle, folder) || g_u32(ctx, folder + MAPF_WAITING)) {
        if (guest_call(ctx, PSO3_TCMapFolder_HasSettingsChanged, folder)) {
            g_w32(ctx, folder + MAPF_CHANGED, g_u32(ctx, folder + MAPF_CHANGED) + 1);
            if (g_s32(ctx, folder + MAPF_CHANGED) > MAPF_COMMIT_FRAMES) {
                g_w32(ctx, folder + MAPF_COMMITTED_WAIT, g_u32(ctx, folder + MAPF_WAITING));
                g_w32(ctx, folder + MAPF_COMMITTED_STATE, g_u32(ctx, folder + MAPF_STATE));
                g_w32(ctx, folder + MAPF_COMMITTED_TEAM_A, g_u32(ctx, folder + MAPF_TEAM_A));
                g_w32(ctx, folder + MAPF_COMMITTED_TEAM_B, g_u32(ctx, folder + MAPF_TEAM_B));
                g_w32(ctx, folder + MAPF_COMMITTED_TARGET, g_u32(ctx, folder + MAPF_TARGET));
                for (u32 k = 0; k < 16; k += 4) g_w32(ctx, folder + MAPF_COMMITTED_MASK + k, g_u32(ctx, folder + MAPF_TEAM_MASK + k));
                g_w32(ctx, folder + MAPF_CHANGED, 0);
                g_w32(ctx, folder + MAPF_IDLE, 0);
            }
        } else {
            g_w32(ctx, folder + MAPF_COMMITTED_TARGET, g_u32(ctx, folder + MAPF_TARGET));
            g_w32(ctx, folder + MAPF_COMMITTED_WAIT, g_u32(ctx, folder + MAPF_WAITING));
            g_w32(ctx, folder + MAPF_CHANGED, 0);
            const s32 idle = g_s32(ctx, folder + MAPF_IDLE);
            if (idle < MAPF_IDLE_MAX) g_w32(ctx, folder + MAPF_IDLE, (u32)(idle + 1));
        }
    } else {
        g_w32(ctx, folder + MAPF_CHANGED, 0);
        const s32 idle = g_s32(ctx, folder + MAPF_IDLE);
        if (idle < MAPF_IDLE_MAX) g_w32(ctx, folder + MAPF_IDLE, (u32)(idle + 1));
    }
    for (u32 i = 0; i < 4; i++) {
        const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
        ctx->gpr[5] = p;                                                  /* the original keeps it in r5 too */
        if (!p) continue;
        if ((s32)i == g_s32(ctx, folder + MAPF_COMMITTED_TARGET) || g_s32(ctx, folder + MAPF_COMMITTED_MASK + i * 4) >= 0)
            guest_call(ctx, PSO3_Object_Set61a0, p, g_u32(ctx, folder + MAPF_LINK));
        else
            guest_call(ctx, PSO3_Object_Clear61a0IfMatch, p, g_u32(ctx, folder + MAPF_LINK));
    }
    guest_call(ctx, PSO3_Stub_NoOp);
    /* update the 32 child objects */
    for (u32 k = 0; k < 32; k++) {
        const u32 child = g_u32(ctx, folder + MAPF_CHILDREN + k * 4);
        ctx->gpr[3] = child;
        if (!child) continue;
        vcall0_p13(ctx, child, MAPF_CHILD_TABLE, PLAYER_STATE_VF);
        guest_call(ctx, PSO3_Stub_NoOp);
    }
    guest_call(ctx, PSO3_Stub_NoOp);
    port_frame_leave(ctx, 0x50);
}

/* stack anchors */
enum {
    ANCH_STORY_POS = 0x0C, ANCH_STORY_DIR = 0x18,   /* default anchor record: story character stack */
    ANCH_HAND_POS  = 0x24, ANCH_HAND_DIR  = 0x30,   /* hand creatures */
    ANCH_ITEM_POS  = 0x3C, ANCH_ITEM_DIR  = 0x48,   /* items / assists */
    ANCH_FIELD_POS = 0x84, ANCH_FIELD_DIR = 0x90,   /* field */
    ANCHKIND_STORY = 4, ANCHKIND_HAND = 6, ANCHKIND_ITEM_STACKED = 3, ANCHKIND_ITEM = 2, ANCHKIND_FIELD = 5,
    STACKMODE_WIDE = 0x10000,   /* story character / field stacks */
    STACKMODE_HAND = 4,
    STACKMODE_ITEMS = 2,
    ITEM_STACK_FLAGS = 0x1E3,   /* slot record flag bits that make the items stack */
    STK_ANCH_WIDTH = 0x08,      /* width of one stack entry */
    STK_ANCH_DIR   = 0x14,      /* stack direction / size (vec3) */
    STK_ANCH_POS   = 0x20,      /* stack anchor position (vec3) */
    STK_ANCH_MAGIC_A = 0x30,    /* int-to-double conversion scratch */
    STK_ANCH_MAGIC_B = 0x38,
};
#define POOL_HAND_RAISE_42BC  CONST_POOL(-0x42BC)   /* f32 0.001: z raise of the hand anchor */
#define POOL_FIELD_RAISE_42B8 CONST_POOL(-0x42B8)   /* f32 0.0011: z raise of the field anchor */
#define POOL_HALF_42B4        CONST_POOL(-0x42B4)   /* f32 0.5 */
#define POOL_LIFT_X_42AC      CONST_POOL(-0x42AC)   /* f32 100.0: x shift of a lifted card */
#define POOL_LIFT_Y_42A8      CONST_POOL(-0x42A8)   /* f32 10.0 */
#define POOL_LIFT_SCALE_42A4  G_POOL_LIFT_SCALE_42A4   /* f32 5.0 */
#define POOL_FINAL_RAISE_42A0 CONST_POOL(-0x42A0)   /* f32 0.005: final z raise */
/* PSO3_StageComp_ChildHost_GetCardStackAnchor (80219A8C, 417 instructions). r3 child host,
 * r4 out position (vec3), r5 out stack mode word, r6 card slot, r7 player, r8 optional out
 * direction/size (vec3). Find the stack the slot belongs to (0: story character, 1-6: hand
 * creatures, 7-14: items/assists, else field), its anchor (GetSlotAnchor, or the default anchor
 * record of CallVf12OnSlot; result 0 when the default is used), then lay the slot out within the
 * stack: count the stack's cards and sum their widths (virtual +0x14 of each entry's +0x88 table),
 * and place the slot at its share along the stack direction; shift by the slot's height offset
 * when it is lifted, and raise z. Returns 1 when a real anchor was found, else 0. */
void port_StageComp_ChildHost_GetCardStackAnchor(CPUState* ctx) {
    const u32 host = ctx->gpr[3], out = ctx->gpr[4], mode_out = ctx->gpr[5], player = ctx->gpr[7], out2 = ctx->gpr[8];
    const s32 slot = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0xD0), pos = sp + STK_ANCH_POS, dir = sp + STK_ANCH_DIR;
    #define FN13_ANCHOR PSO3_StageComp_ChildHost_GetSlotAnchor   /* PSO3_StageComp_ChildHost_GetSlotAnchor(host, kind, pos, dir, player, 0) */
    u32 result = 1;                                                       /* r31 */
    const u32 anchors = guest_call(ctx, PSO3_TObject_CallVf12OnSlot, host, player);
    if (!anchors) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0xD0);
        return;
    }
    s32 first, end;
    /* which stack: 0 story character, 1-6 hand creatures, 7-14 items / assists, 15 field; anchor from the host, else the default anchor record */
    if (slot == 0) {
        if (!guest_call(ctx, FN13_ANCHOR, host, ANCHKIND_STORY, pos, dir, player, 0)) {
            guest_call(ctx, FN7_VEC3_COPY, pos, anchors + ANCH_STORY_POS);
            guest_call(ctx, FN7_VEC3_COPY, dir, anchors + ANCH_STORY_DIR);
            result = 0;
        }
        g_w32(ctx, mode_out, STACKMODE_WIDE);
        first = 0; end = 1;
    } else if (slot < 7) {
        if (!guest_call(ctx, FN13_ANCHOR, host, ANCHKIND_HAND, pos, dir, player, 0)) {
            guest_call(ctx, FN7_VEC3_COPY, pos, anchors + ANCH_HAND_POS);
            guest_call(ctx, FN7_VEC3_COPY, dir, anchors + ANCH_HAND_DIR);
            result = 0;
        } else {
            set_fpr(ctx, 1, g_f32(ctx, pos + 8));
            set_fpr(ctx, 0, g_f32(ctx, POOL_HAND_RAISE_42BC));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, pos + 8, ctx->fpr[0]);
        }
        g_w32(ctx, mode_out, STACKMODE_HAND);
        first = 1; end = 7;
    } else if (slot < 15) {
        int stacked = 0;
        for (u32 c = 7; c < 15; c++) {
            const u32 owner = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, host, 0xFFFFFFFFu);
            const u32 rec = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, owner, c, player);
            if (rec && (g_u32(ctx, rec + SLOTREC_FLAGS) & ITEM_STACK_FLAGS)) { stacked = 1; break; }
        }
        if (!(stacked && guest_call(ctx, FN13_ANCHOR, host, ANCHKIND_ITEM_STACKED, pos, dir, player, 0)) &&
            !guest_call(ctx, FN13_ANCHOR, host, ANCHKIND_ITEM, pos, dir, player, 0)) {
            guest_call(ctx, FN7_VEC3_COPY, pos, anchors + ANCH_ITEM_POS);
            guest_call(ctx, FN7_VEC3_COPY, dir, anchors + ANCH_ITEM_DIR);
            result = 0;
        }
        g_w32(ctx, mode_out, STACKMODE_ITEMS);
        first = 7; end = 15;
    } else {
        if (!guest_call(ctx, FN13_ANCHOR, host, ANCHKIND_FIELD, pos, dir, player, 0)) {
            guest_call(ctx, FN7_VEC3_COPY, pos, anchors + ANCH_FIELD_POS);
            guest_call(ctx, FN7_VEC3_COPY, dir, anchors + ANCH_FIELD_DIR);
            result = 0;
        } else {
            set_fpr(ctx, 1, g_f32(ctx, pos + 8));
            set_fpr(ctx, 0, g_f32(ctx, POOL_FIELD_RAISE_42B8));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, pos + 8, ctx->fpr[0]);
        }
        g_w32(ctx, mode_out, STACKMODE_WIDE);
        first = 0xF; end = 0x10;
    }
    /* walk the stack: f31 sum of widths, f28 widths before the slot, f30 the slot's width, f29 its lift */
    /* walk the stack: sum of the entry widths, the widths before the slot, the slot width and its lift */
    const double zero = g_f32(ctx, POOL_ZERO_42C8);
    double sum = zero, before = zero, mine = zero, lift = zero;
    s32 count = 0, index = -1;                                            /* r30, r29 */
    const u32 row = host + player * 0x18;
    for (s32 c = first; c < end; c++) {
        double off = zero;                                                /* f27 */
        s32 id;                                                           /* r18 */
        if (c >= 1 && c < 7) {
            const u32 at = row + (u32)c * 4;
            id = g_s32(ctx, at + HOST_HAND_IDS) + 1;
            off = g_f32(ctx, at + HOST_HAND_LIFT);
        } else id = c;
        const u32 entry = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, host, (u32)id, player);
        if (!entry) continue;
        if (g_s16(ctx, guest_call(ctx, FN7_SLOT_SUB, entry) + 8) == -1) continue;
        if (id == slot) { lift = off; index = count; before = sum; }
        count++;
        if (guest_call(ctx, g_u32(ctx, g_u32(ctx, entry + AEFRM_VTABLE) + 0x14), entry, sp + STK_ANCH_WIDTH)) {
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_ANCH_WIDTH));
            sum = round_to_single(sum + ctx->fpr[0]);
            if (id == slot) mine = ctx->fpr[0];
        }
    }
    if (index == -1) index = count + 1;
    /* lay the slot out along the stack direction (one card: at the anchor) */
    const int side = guest_call(ctx, PSO3_Object_GetAt5e08_801E06D0, host, player) == 8 ? 0 : 1;   /* PSO3_Object_GetAt5e08; r18 */
    if (count <= 1) {
        guest_call(ctx, FN7_VEC3_COPY, out, pos);
        if (!side) {
            guest_call(ctx, FN7_VEC3_COPY, out, pos);
            set_fpr(ctx, 0, g_f32(ctx, dir));
            set_fpr(ctx, 1, g_f32(ctx, out));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - mine));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, out, ctx->fpr[0]);
        }
        if (out2) guest_call(ctx, FN7_VEC3_COPY, out2, dir);
    } else {
        const double bias = read_f64(ctx, G_STAGECOMP_I2F_BIAS_F64);
        const u32 n = (u32)count ^ 0x80000000u, k = (u32)index ^ 0x80000000u;
        set_fpr(ctx, 5, g_f32(ctx, dir));
        if (sum < ctx->fpr[5]) {
            /* the stack fits: spread the cards evenly over the depth dir.z */
            set_fpr_ps0(ctx, 3, bias);
            set_fpr(ctx, 1, g_f32(ctx, dir + 8));
            set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + STK_ANCH_MAGIC_A, n) - bias));
            set_fpr(ctx, 4, round_to_single(ctx->fpr[1] / ctx->fpr[0]));
            if (side) {
                set_fpr(ctx, 0, g_f32(ctx, pos));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[0] + before));
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_ANCH_MAGIC_A, k));
                write_f32(ctx, out, ctx->fpr[1]);
                set_fpr(ctx, 1, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
                set_fpr(ctx, 0, g_f32(ctx, pos + 8));
                fnmsubs_to_fpr(ctx, 0, ctx->fpr[4], ctx->fpr[1], ctx->fpr[0]);
                write_f32(ctx, out + 8, ctx->fpr[0]);
            } else {
                set_fpr(ctx, 0, g_f32(ctx, pos));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] + ctx->fpr[5]));
                set_fpr(ctx, 2, round_to_single(ctx->fpr[0] - before));
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_ANCH_MAGIC_A, k));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[2] - mine));
                write_f32(ctx, out, ctx->fpr[0]);
                set_fpr(ctx, 0, g_f32(ctx, pos + 8));
                fmadds_to_fpr(ctx, 0, ctx->fpr[4], ctx->fpr[1], ctx->fpr[0]);
                write_f32(ctx, out + 8, ctx->fpr[0]);
            }
            set_fpr(ctx, 0, g_f32(ctx, pos + 4));
            write_f32(ctx, out + 4, ctx->fpr[0]);
            if (out2) {
                set_fpr_ps0(ctx, 1, bias);
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_ANCH_MAGIC_A, n));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[1]));
                set_fpr(ctx, 0, round_to_single(sum / ctx->fpr[0]));
                write_f32(ctx, out2, ctx->fpr[0]);
                set_fpr(ctx, 0, g_f32(ctx, dir + 4));
                write_f32(ctx, out2 + 4, ctx->fpr[0]);
                write_f32(ctx, out2 + 8, ctx->fpr[4]);
            }
        } else {
            /* too wide: overlap the cards along dir.x */
            set_fpr(ctx, 0, g_f32(ctx, POOL_HALF_42B4));
            set_fpr_ps0(ctx, 3, bias);
            fnmsubs_to_fpr(ctx, 4, ctx->fpr[0], mine, ctx->fpr[5]);
            set_fpr(ctx, 1, g_f32(ctx, dir + 8));
            set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_ANCH_MAGIC_A, n));
            set_fpr(ctx, 2, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
            set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_ANCH_MAGIC_B, n));
            set_fpr(ctx, 4, round_to_single(ctx->fpr[4] / ctx->fpr[2]));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
            set_fpr(ctx, 6, round_to_single(ctx->fpr[1] / ctx->fpr[0]));
            if (side) {
                set_fpr(ctx, 0, g_f32(ctx, pos));
                set_fpr_ps0(ctx, 1, magic107(ctx, sp + STK_ANCH_MAGIC_B, k));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[3]));
                fmadds_to_fpr(ctx, 2, ctx->fpr[4], ctx->fpr[1], ctx->fpr[0]);
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_ANCH_MAGIC_A, k));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
                write_f32(ctx, out, ctx->fpr[2]);
                set_fpr(ctx, 0, g_f32(ctx, pos + 8));
                fnmsubs_to_fpr(ctx, 0, ctx->fpr[6], ctx->fpr[1], ctx->fpr[0]);
                write_f32(ctx, out + 8, ctx->fpr[0]);
            } else {
                set_fpr(ctx, 0, g_f32(ctx, pos));
                set_fpr_ps0(ctx, 1, magic107(ctx, sp + STK_ANCH_MAGIC_B, k));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[3]));
                fnmsubs_to_fpr(ctx, 2, ctx->fpr[4], ctx->fpr[1], ctx->fpr[0]);
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_ANCH_MAGIC_A, k));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[0] - ctx->fpr[3]));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[5] + ctx->fpr[2]));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - mine));
                write_f32(ctx, out, ctx->fpr[0]);
                set_fpr(ctx, 0, g_f32(ctx, pos + 8));
                fmadds_to_fpr(ctx, 0, ctx->fpr[6], ctx->fpr[1], ctx->fpr[0]);
                write_f32(ctx, out + 8, ctx->fpr[0]);
            }
            set_fpr(ctx, 0, g_f32(ctx, pos + 4));
            write_f32(ctx, out + 4, ctx->fpr[0]);
            if (out2) {
                write_f32(ctx, out2, ctx->fpr[4]);
                set_fpr(ctx, 0, g_f32(ctx, dir + 4));
                write_f32(ctx, out2 + 4, ctx->fpr[0]);
                write_f32(ctx, out2 + 8, ctx->fpr[6]);
            }
        }
    }
    /* a lifted card: shift x (left for stack kinds 2, 4 and 8, right otherwise) and lower y */
    /* a lifted card: shift x (left for stack kinds 2, 4 and 8, right otherwise) and lower y */
    set_fpr(ctx, 0, g_f32(ctx, POOL_EPS_42B0));
    if (lift > ctx->fpr[0]) {
        const s32 kind = (s32)guest_call(ctx, PSO3_Object_GetAt5e08_801E06D0, host, player);
        set_fpr(ctx, 2, g_f32(ctx, out));
        set_fpr(ctx, 0, g_f32(ctx, POOL_LIFT_X_42AC));
        set_fpr(ctx, 1, g_f32(ctx, POOL_LIFT_SCALE_42A4));
        if (kind == 4 || kind == 2 || kind == 8) set_fpr(ctx, 2, round_to_single(ctx->fpr[2] - ctx->fpr[0]));
        else set_fpr(ctx, 2, round_to_single(ctx->fpr[2] + ctx->fpr[0]));
        set_fpr(ctx, 0, g_f32(ctx, POOL_LIFT_Y_42A8));
        fmadds_to_fpr(ctx, 0, ctx->fpr[1], lift, ctx->fpr[0]);
        write_f32(ctx, out, ctx->fpr[2]);
        set_fpr(ctx, 1, g_f32(ctx, out + 4));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
        write_f32(ctx, out + 4, ctx->fpr[0]);
    }
    set_fpr(ctx, 1, g_f32(ctx, out + 8));
    set_fpr(ctx, 0, g_f32(ctx, POOL_FINAL_RAISE_42A0));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, out + 8, ctx->fpr[0]);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0xD0);
}

/* TPagedInfoScreen fields */
enum {
    PINFO_MAP     = 0x28,   /* map index to preview */
    PINFO_ALPHA_A = 0x34,   /* fade (0..255) */
    PINFO_YAW     = 0x74,   /* f32 view direction in degrees */
    PINFO_READY   = 0x78,   /* non-zero: the preview may draw */
    PINFO_ALPHA_B = 0x84,   /* f32 fade factor */
    PINFO_OWNER   = 0x8C,   /* -> owner whose map model is drawn */
    PINFO_LIST    = 0x90,   /* -> card list holding the maps */
    PINFO_OWNER_PULSE = 0x58, /* owner: frame counter of the pulsing tint */
    STK_PREV_H    = 0x08,   /* map height in cells */
    STK_PREV_W    = 0x0C,   /* map width in cells */
    STK_PREV_TINT = 0x10,   /* tint material of a cell value 3/4/6/7 */
    STK_PREV_PULSE = 0x20,  /* pulsing tint material of a kind 3 cell */
    STK_PREV_BASE = 0x30,   /* base material (alpha in word 0) */
    STK_PREV_MAGIC = 0x40,  /* int-to-double conversion scratch (also +0x48..+0x58) */
};
#define PREVIEW_BASE_MATERIAL G_PREVIEW_BASE_MATERIAL   /* 4 words: base cell material */
#define PREVIEW_TINTS         G_PREVIEW_TINTS   /* 4 x 16 bytes: tint per cell value 3, 4, 6, 7 */
#define PREVIEW_PULSE_TINTS   G_PREVIEW_PULSE_TINTS   /* 16 bytes per shade: tint of kind-3 cells */
#define POOL_VIEW_STEP_37B0   CONST_POOL(-0x37B0)   /* f32 45.0: degrees per view direction */
#define POOL_SIX_37AC         CONST_POOL(-0x37AC)   /* f32 6.0: grid scale numerator */
#define POOL_TWO_37A8         CONST_POOL(-0x37A8)   /* f32 2.0 */
#define POOL_HALF_37A4        CONST_POOL(-0x37A4)   /* f32 0.5 */
#define POOL_ONE_37A0         G_POOL_ONE_37A0   /* f32 1.0 */
#define POOL_ZERO_379C        CONST_POOL(-0x379C)   /* f32 0.0 */
#define POOL_ALPHA_SCALE_3798 CONST_POOL(-0x3798)   /* f32 0.8 */
#define POOL_255_3794         CONST_POOL(-0x3794)   /* f32 255.0 */
#define POOL_NEG_TWO_3790     CONST_POOL(-0x3790)   /* f32 -2.0 */
#define POOL_UNITS_PER_DEG_378C CONST_POOL(-0x378C) /* f32 182.044: angle units per degree */
#define POOL_PULSE_RATE_3788  CONST_POOL(-0x3788)   /* f32 12.0 */
/* PSO3_TPagedInfoScreen_DrawMapPreviewGrid (802B98DC, 389 instructions). r3/r4 viewport args,
 * r5 info screen. When the screen's card list (+0x90) is ready, +0x78 is set and the owner's
 * (+0x8C) map model is loaded: get the map size for map +0x28, set up the projected viewport and a
 * scale of 1/max(w, h), then draw every non-empty cell (Thunk11) in the order picked by the view
 * direction round(+0x74 / r2-0x37B0): a floor tile (model part 4) unless the cell kind is 1/2/3/5,
 * part 6 for kind 5, a pulsing part 4 tinted from table 0x804808B4 for kind 3, and part 5 tinted
 * from table 0x80480874 for cell values 3, 4, 6, 7; all with alpha from +0x34 and +0x84. */
void port_TPagedInfoScreen_DrawMapPreviewGrid(CPUState* ctx) {
    const u32 view = ctx->gpr[3], view2 = ctx->gpr[4], screen = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0xB0);
    #define FN13_AUX     PSO3_BinModel_GetEntryAux0C_8001B69C   /* PSO3_BinModel_GetEntryAux0C(model, part) */
    #define FN13_ENTRY   PSO3_BinModel_GetEntry_8001B6B0   /* PSO3_BinModel_GetEntry(model, part) */
    #define FN13_TEXLIST PSO3_Nj_SetTexList_80388E20   /* PSO3_Nj_SetTexList(list) */
    #define FN13_MATERIAL PSO3_Nj_SetConstantMaterial_8038D528  /* PSO3_Nj_SetConstantMaterial(rgba) */
    #define FN13_PUSH    PSO3_Nj_PushMatrixFrom_80387E78   /* PSO3_Nj_PushMatrixFrom(0) */
    #define FN13_POP     PSO3_Nj_PopMatrixN_80387EE0   /* PSO3_Nj_PopMatrixN(n) */
    const u32 list = g_u32(ctx, screen + PINFO_LIST), owner = g_u32(ctx, screen + PINFO_OWNER);
    /* draw only when the list is ready, the preview is enabled and the owner has its map model */
    do {
        if (!guest_call(ctx, PSO3_Object_Check4cIs4, list)) break;
        if (!g_u32(ctx, screen + PINFO_READY)) break;
        const u32 model = guest_call(ctx, PSO3_Word0_TestBit10_Thunk2, owner);
        if (!model) break;
        /* view direction (0..7) from the yaw, then the map size and the cell walk order for it */
        set_fpr(ctx, 1, g_f32(ctx, screen + PINFO_YAW));
        set_fpr(ctx, 0, g_f32(ctx, POOL_VIEW_STEP_37B0));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] / ctx->fpr[0]));
        const s32 facing = (s32)fctiwz_store107(ctx, 0, ctx->fpr[0], sp + STK_PREV_MAGIC);   /* r16 */
        guest_call(ctx, PSO3_CardList_GetEntry88_Thunk2, list, g_u32(ctx, screen + PINFO_MAP), sp + STK_PREV_W, sp + STK_PREV_H);   /* PSO3_CardList_GetEntry88_Thunk2: w, h */
        ctx->gpr[3] = g_u32(ctx, sp + STK_PREV_W);
        if (g_s32(ctx, sp + STK_PREV_W) <= 0 || g_s32(ctx, sp + STK_PREV_H) <= 0) break;
        s32 x0, dx, y0, dy;
        if (facing < 4) { x0 = g_s32(ctx, sp + STK_PREV_W) - 1; dx = -1; } else { x0 = 0; dx = 1; }
        if (facing > 1 && facing < 6) { y0 = 0; dy = 1; } else { y0 = g_s32(ctx, sp + STK_PREV_H) - 1; dy = -1; }
        const int across = !((u32)(facing - 1) <= 1 || facing == 5 || facing == 6);   /* r19: x varies fastest */
        /* viewport, then scale 1/max(width, height) and centre the grid */
        guest_call(ctx, PSO3_Gx_DrawProjectedViewport, view, view2, screen);
        const double bias = read_f64(ctx, G_PROJ_MAGIC_BIAS);
        {
            const s32 h = g_s32(ctx, sp + STK_PREV_H), w = g_s32(ctx, sp + STK_PREV_W);
            const s32 m = w > h ? w : h;
            set_fpr_ps0(ctx, 1, bias);
            set_fpr(ctx, 2, g_f32(ctx, POOL_SIX_37AC));
            set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_PREV_MAGIC, (u32)m ^ 0x80000000u));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[1]));
            set_fpr(ctx, 1, round_to_single(ctx->fpr[2] / ctx->fpr[0]));
            set_fpr_ps0(ctx, 2, ctx->fpr[1]);
            set_fpr_ps0(ctx, 3, ctx->fpr[1]);
            guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
        }
        guest_call(ctx, FN13_PUSH, 0);
        {
            const s32 w = g_s32(ctx, sp + STK_PREV_W), h = g_s32(ctx, sp + STK_PREV_H);
            set_fpr_ps0(ctx, 2, bias);
            set_fpr(ctx, 5, g_f32(ctx, POOL_TWO_37A8));
            set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x48, (u32)w ^ 0x80000000u));
            set_fpr(ctx, 1, round_to_single(ctx->fpr[0] - ctx->fpr[2]));
            set_fpr(ctx, 4, g_f32(ctx, POOL_HALF_37A4));
            set_fpr(ctx, 3, g_f32(ctx, POOL_ONE_37A0));
            set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x50, (u32)h ^ 0x80000000u));
            set_fpr(ctx, 1, round_to_single(ctx->fpr[5] * ctx->fpr[1]));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[2]));
            set_fpr(ctx, 2, g_f32(ctx, POOL_ZERO_379C));
            fnmsubs_to_fpr(ctx, 1, ctx->fpr[1], ctx->fpr[4], ctx->fpr[3]);
            set_fpr(ctx, 0, round_to_single(ctx->fpr[5] * ctx->fpr[0]));
            fmsubs_to_fpr(ctx, 3, ctx->fpr[0], ctx->fpr[4], ctx->fpr[3]);
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);                              /* PSO3_Nj_TranslateM: centre the grid */
        }
        /* base material 0x80420D44 with alpha +0x34 / r2-0x3794 * +0x84 * r2-0x3798 (f31) */
        set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x58, g_u32(ctx, screen + PINFO_ALPHA_A) ^ 0x80000000u));
        set_fpr_ps0(ctx, 2, bias);
        set_fpr(ctx, 1, g_f32(ctx, POOL_255_3794));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[0] - ctx->fpr[2]));
        set_fpr(ctx, 0, g_f32(ctx, screen + PINFO_ALPHA_B));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[2] / ctx->fpr[1]));
        set_fpr(ctx, 2, g_f32(ctx, POOL_ALPHA_SCALE_3798));
        for (u32 i = 0; i < 16; i += 4) g_w32(ctx, sp + STK_PREV_BASE + i, g_u32(ctx, PREVIEW_BASE_MATERIAL + i));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
        const double alpha = round_to_single(ctx->fpr[2] * ctx->fpr[0]);
        write_f32(ctx, sp + STK_PREV_BASE, alpha);
        /* every non-empty cell: floor tile, kind-specific model, tinted marker */
        s32 x = x0, y = y0, col = 0, row = 0;                             /* r26, r22, r28, r25 */
        for (;;) {
            const s32 cell = (s8)guest_call(ctx, PSO3_CardList_GetEntry88_Thunk11, list, g_u32(ctx, screen + PINFO_MAP), (u32)x, (u32)y);   /* Thunk11 */
            if (cell) {
                guest_call(ctx, FN13_PUSH, 0);
                set_fpr(ctx, 5, g_f32(ctx, POOL_TWO_37A8));
                set_fpr_ps0(ctx, 4, bias);
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x58, (u32)x ^ 0x80000000u));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[0] - ctx->fpr[4]));
                set_fpr(ctx, 3, g_f32(ctx, POOL_NEG_TWO_3790));
                set_fpr(ctx, 2, g_f32(ctx, POOL_ZERO_379C));
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x50, (u32)y ^ 0x80000000u));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[5] * ctx->fpr[1]));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[4]));
                set_fpr(ctx, 3, round_to_single(ctx->fpr[3] * ctx->fpr[0]));
                guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
                guest_call(ctx, FN13_MATERIAL, sp + STK_PREV_BASE);
                const u32 group = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk12, list, g_u32(ctx, screen + PINFO_MAP), (u32)x, (u32)y) & 0xF0;   /* Thunk12 */
                if (!(group == 0x10 || group == 0x20 || group == 0x50 || group == 0x30)) {
                    const u32 tex = guest_call(ctx, FN13_AUX, model, 4);
                    const u32 obj = guest_call(ctx, FN13_ENTRY, model, 4);
                    guest_call(ctx, FN13_TEXLIST, tex);
                    guest_call(ctx, PSO3_Nj_DrawObject_80389B50, obj);
                }
                const s32 value = (s8)guest_call(ctx, PSO3_CardList_GetEntry88_Thunk12, list, g_u32(ctx, screen + PINFO_MAP), (u32)x, (u32)y);
                const u32 kind = (u32)value & 0xF0, shade = (u32)value & 0xF;
                if (kind == 0x50) {
                    const u32 tex = guest_call(ctx, FN13_AUX, model, 6);
                    const u32 obj = guest_call(ctx, FN13_ENTRY, model, 6);
                    guest_call(ctx, FN13_TEXLIST, tex);
                    guest_call(ctx, PSO3_Nj_DrawObject_80389B50, obj);
                } else if (kind == 0x30) {
                    const u32 src = PREVIEW_PULSE_TINTS + shade * 16;
                    for (u32 i = 0; i < 16; i += 4) g_w32(ctx, sp + STK_PREV_PULSE + i, g_u32(ctx, src + i));
                    set_fpr_ps0(ctx, 1, bias);
                    set_fpr(ctx, 2, g_f32(ctx, POOL_PULSE_RATE_3788));
                    set_fpr(ctx, 3, g_f32(ctx, POOL_UNITS_PER_DEG_378C));
                    write_f32(ctx, sp + STK_PREV_PULSE, alpha);
                    set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x58, g_u32(ctx, owner + PINFO_OWNER_PULSE) ^ 0x80000000u));
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - ctx->fpr[1]));
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[2] * ctx->fpr[0]));
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[3] * ctx->fpr[0]));
                    const u32 angle = fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 0x50);
                    guest_call(ctx, PSO3_Nj_Sin_80384780, angle);                  /* PSO3_Nj_Sin -> f1 */
                    set_fpr(ctx, 0, g_f32(ctx, POOL_ONE_37A0));
                    set_fpr_ps0(ctx, 4, read_f64(ctx, G_MAP_PREVIEW_F64_0_3));
                    set_fpr(ctx, 1, round_to_single(ctx->fpr[0] + ctx->fpr[1]));
                    set_fpr(ctx, 2, g_f32(ctx, POOL_HALF_37A4));
                    set_fpr_ps0(ctx, 0, read_f64(ctx, G_MAP_PREVIEW_F64_0_7));
                    set_fpr(ctx, 3, g_f32(ctx, sp + STK_PREV_PULSE));
                    set_fpr(ctx, 5, round_to_single(ctx->fpr[1] * ctx->fpr[2]));
                    set_fpr(ctx, 2, g_f32(ctx, sp + 0x24));
                    set_fpr(ctx, 1, g_f32(ctx, sp + 0x28));
                    {
                        double pulse;                                     /* fmadd (double) */
                        if (ppc_fma(ctx, ctx->fpr[4], ctx->fpr[5], ctx->fpr[0], false, false, false, &pulse)) set_fpr_ps0(ctx, 4, pulse);
                    }
                    set_fpr(ctx, 0, g_f32(ctx, sp + 0x2C));
                    set_fpr(ctx, 4, round_to_single(ctx->fpr[4]));
                    set_fpr(ctx, 3, round_to_single(ctx->fpr[3] * ctx->fpr[4]));
                    set_fpr(ctx, 2, round_to_single(ctx->fpr[2] * ctx->fpr[4]));
                    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[4]));
                    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[4]));
                    write_f32(ctx, sp + STK_PREV_PULSE, ctx->fpr[3]);
                    write_f32(ctx, sp + 0x24, ctx->fpr[2]);
                    write_f32(ctx, sp + 0x28, ctx->fpr[1]);
                    write_f32(ctx, sp + 0x2C, ctx->fpr[0]);
                    const u32 tex = guest_call(ctx, FN13_AUX, model, 6);
                    guest_call(ctx, FN13_TEXLIST, tex);
                    guest_call(ctx, FN13_MATERIAL, sp + STK_PREV_PULSE);
                    const u32 obj = guest_call(ctx, FN13_ENTRY, model, 4);
                    guest_call(ctx, FN13_TEXLIST, tex);
                    guest_call(ctx, PSO3_Nj_DrawObject_80389B50, obj);
                }
                if ((u32)(cell - 3) <= 1 || cell == 6 || cell == 7) {
                    const u32 tex = guest_call(ctx, FN13_AUX, model, 5);
                    const u32 obj = guest_call(ctx, FN13_ENTRY, model, 5);
                    guest_call(ctx, FN13_TEXLIST, tex);
                    const u32 tint = cell == 3 ? 0u : cell == 4 ? 1u : cell == 6 ? 2u : 3u;
                    const u32 src = PREVIEW_TINTS + tint * 16;
                    for (u32 i = 0; i < 16; i += 4) g_w32(ctx, sp + STK_PREV_TINT + i, g_u32(ctx, src + i));
                    write_f32(ctx, sp + STK_PREV_TINT, alpha);
                    guest_call(ctx, FN13_MATERIAL, sp + STK_PREV_TINT);
                    guest_call(ctx, PSO3_Nj_DrawObject_80389B50, obj);
                }
                guest_call(ctx, FN13_POP, 1);
            }
            if (across) {
                col++; x += dx;
                if (col < g_s32(ctx, sp + STK_PREV_W)) continue;
                row++; x = x0; y += dy; col = 0;
                if (row >= g_s32(ctx, sp + STK_PREV_H)) break;
            } else {
                row++; y += dy;
                if (row < g_s32(ctx, sp + STK_PREV_H)) continue;
                col++; y = y0; x += dx; row = 0;
                if (col >= g_s32(ctx, sp + STK_PREV_W)) break;
            }
        }
        guest_call(ctx, FN13_POP, 1);
        guest_call(ctx, PSO3_Gx_ApplyScissorViewportAndAlphaZ);
    } while (0);
    port_frame_leave(ctx, 0xB0);
}

/* TMapGrid16 fields */
enum {
    GRID_VTABLE_ROW  = 0x08,   /* -> table; +0x48 tests a pressed button */
    GRID_VF_PRESSED  = 0x48,   /* virtual method: was this button pressed */
    GRID_CELL_X      = 0x20,   /* selected cell column (-1 = none) */
    GRID_CELL_Y      = 0x24,   /* selected cell row */
    GRID_TARGET_X    = 0x28,   /* f32 target cursor position (x, y, z) */
    GRID_TARGET_Y    = 0x2C,
    GRID_TARGET_Z    = 0x30,
    GRID_CURSOR      = 0x34,   /* f32 cursor position (eased toward the target) */
    GRID_CURSOR_Y    = 0x38,
    ACTREC_CELL_X    = 0x70,   /* action record: chosen cell */
    ACTREC_CELL_Y    = 0x74,
    GRIDKEY_CANCEL   = 2,
    GRIDKEY_CONFIRM  = 4,
    SE_GRID_MOVE     = 0x51442,
    SE_GRID_CANCEL   = 0x51427,
    SE_GRID_CONFIRM  = 0x5143E,
    SE_GRID_ERROR    = 0x51428,
    STK_GRID_Y       = 0x08,   /* cell row being tested / best row */
    STK_GRID_X       = 0x0C,   /* cell column being tested / best column */
    STK_GRID_PRESET  = 0x10,   /* camera facing preset record: +4 argument of the pressed test, +8 / +0xC arguments of the direction search */
    STK_GRID_MAGIC_A = 0x38,   /* int-to-double conversion scratch */
    STK_GRID_MAGIC_B = 0x40,
};
/* PSO3_TMapGrid16_UpdateCellSelect (801F1120, 348 instructions). r3 16x16 map grid selector.
 * Marks the active player's selection (Set21C). When the player has a 61A0 link: if the current
 * cell (+0x20/+0x24) is not usable and not the action record's cell (+0x70/+0x74), pick the
 * usable cell nearest to the current cell (or a start point from the action's +4/+6 by team);
 * then move the cursor by the camera-facing directions that were pressed (virtual +0x48 of the
 * table at +8, FindBestCellInDirection, sound 0x51442), store the cell as float target +0x28..
 * and in the action field 194 record, and handle cancel (2: clear and Vf78, sound 0x51427) or
 * confirm (4: Vf78 with sound 0x5143E, or the error sound 0x51428); otherwise ease the cursor
 * position +0x34 toward the target. */
void port_TMapGrid16_UpdateCellSelect(CPUState* ctx) {
    const u32 grid = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x90);
    #define FN13_FIND_ACTIVE PSO3_ActionList_FindActive   /* PSO3_ActionList_FindActive(grid) */
    #define FN13_USABLE      PSO3_TMapGrid16_IsCellUsable   /* PSO3_TMapGrid16_IsCellUsable(grid, x, y, flag) */
    #define FN13_RECORD      PSO3_ActionList_GetActiveRecord_801E5F24   /* PSO3_ActionList_GetActiveRecord(grid) */
    #define FN13_FIELD194    PSO3_ActionList_GetActiveField194_801E5E20   /* PSO3_ActionList_GetActiveField194(grid) */
    #define FN13_SE_PLAY     PSO3_SE_Play_80130608   /* PSO3_SE_Play(id, 0, 0, 0) */
    /* mark the active player's selection; nothing more without a 61A0 link */
    guest_call(ctx, PSO3_BattlePlayer_Set21C, guest_call(ctx, FN13_FIND_ACTIVE, grid), 1);
    if (!guest_call(ctx, PSO3_Obj_Get61A0_80158288, guest_call(ctx, FN13_FIND_ACTIVE, grid))) {
        port_frame_leave(ctx, 0x90);
        return;
    }
    const u32 flag = guest_call(ctx, PSO3_Object_Get78Bit2, guest_call(ctx, FN13_FIND_ACTIVE, grid)) != 0;   /* PSO3_Object_Get78Bit2; r31 */
    const double bias = read_f64(ctx, G_MAGIC_I2F_BIAS);
    /* keep the current cell when it is usable or already the action record's cell */
    int keep = 0;
    {
        const s32 x = g_s32(ctx, grid + GRID_CELL_X);
        if (x >= 0) {
            const s32 y = g_s32(ctx, grid + GRID_CELL_Y);
            if (y >= 0) {
                if (guest_call(ctx, FN13_USABLE, grid, (u32)x, (u32)y, flag)) keep = 1;
                else {
                    const u32 rec = guest_call(ctx, FN13_RECORD, grid);
                    if (g_s32(ctx, grid + GRID_CELL_X) == g_s32(ctx, rec + ACTREC_CELL_X)) {
                        const u32 rec2 = guest_call(ctx, FN13_RECORD, grid);
                        if (g_s32(ctx, grid + GRID_CELL_Y) == g_s32(ctx, rec2 + ACTREC_CELL_Y)) keep = 1;
                    }
                }
            }
        }
    }
    /* else pick the usable cell nearest to the current cell (or to a team start point) */
    if (!keep) {
        double cx, cy;                                                    /* f31, f30: search centre */
        const s32 x = g_s32(ctx, grid + GRID_CELL_X);
        const s32 y = x >= 0 ? g_s32(ctx, grid + GRID_CELL_Y) : -1;
        if (x >= 0 && y >= 0) {
            set_fpr_ps0(ctx, 1, bias);
            cx = round_to_single(magic107(ctx, sp + STK_GRID_MAGIC_A, (u32)x ^ 0x80000000u) - bias);
            set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_GRID_MAGIC_B, (u32)y ^ 0x80000000u));
            cy = round_to_single(ctx->fpr[0] - bias);
        } else if (guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, guest_call(ctx, FN13_FIND_ACTIVE, grid), 0xFFFFFFFFu)) {
            u32 act = guest_call(ctx, PSO3_ActionList_FindActive_Thunk, grid);
            set_fpr(ctx, 0, g_f32(ctx, G_F32_HALF_2BC4));
            set_fpr_ps0(ctx, 2, bias);
            set_fpr_ps0(ctx, 1, magic107(ctx, sp + STK_GRID_MAGIC_B, (u32)(g_s16(ctx, act + 4) - 1) ^ 0x80000000u));
            cx = round_to_single(round_to_single(ctx->fpr[1] - bias) * ctx->fpr[0]);
            act = guest_call(ctx, PSO3_ActionList_FindActive_Thunk, grid);
            set_fpr_ps0(ctx, 1, bias);
            set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_GRID_MAGIC_A, (u32)(g_s16(ctx, act + 6) - 3) ^ 0x80000000u));
            cy = round_to_single(ctx->fpr[0] - bias);
        } else {
            const u32 act = guest_call(ctx, PSO3_ActionList_FindActive_Thunk, grid);
            set_fpr_ps0(ctx, 2, bias);
            set_fpr(ctx, 0, g_f32(ctx, G_F32_HALF_2BC4));
            cy = g_f32(ctx, G_F32_TWO_2BC8);
            set_fpr_ps0(ctx, 1, magic107(ctx, sp + STK_GRID_MAGIC_B, (u32)(g_s16(ctx, act + 4) - 1) ^ 0x80000000u));
            cx = round_to_single(round_to_single(ctx->fpr[1] - bias) * ctx->fpr[0]);
        }
        const u32 team = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, guest_call(ctx, FN13_FIND_ACTIVE, grid), 0xFFFFFFFFu);
        set_fpr(ctx, 0, g_f32(ctx, G_F32_0_0001));
        cy = round_to_single(team ? cy + ctx->fpr[0] : cy - ctx->fpr[0]);
        double best = g_f32(ctx, G_F64_NEG_5_27766E13);                          /* f29: best squared distance */
        for (s32 i = 15; i >= 0; i--) {
            g_w32(ctx, sp + STK_GRID_Y, (u32)i);
            for (s32 j = 15; j >= 0; j--) {
                g_w32(ctx, sp + STK_GRID_X, (u32)j);
                if (!guest_call(ctx, FN13_USABLE, grid, (u32)j, (u32)i, 0)) continue;
                set_fpr_ps0(ctx, 2, bias);
                set_fpr_ps0(ctx, 0, magic107(ctx, sp + STK_GRID_MAGIC_A, (u32)i ^ 0x80000000u));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - bias));
                set_fpr_ps0(ctx, 1, magic107(ctx, sp + STK_GRID_MAGIC_B, (u32)j ^ 0x80000000u));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] - cy));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - bias));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[0]));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - cx));
                fmadds_to_fpr(ctx, 1, ctx->fpr[1], ctx->fpr[1], ctx->fpr[0]);
                int take = ctx->fpr[1] < best;
                if (!take) {
                    set_fpr(ctx, 0, g_f32(ctx, G_F32_ZERO_2BB0));
                    take = best < ctx->fpr[0];
                }
                if (!take) continue;
                g_w32(ctx, grid + GRID_CELL_X, (u32)j);
                best = ctx->fpr[1];
                g_w32(ctx, grid + GRID_CELL_Y, (u32)i);
                u32 v = g_u32(ctx, grid + GRID_CELL_X);
                g_w32(ctx, guest_call(ctx, FN13_RECORD, grid) + ACTREC_CELL_X, v);
                v = g_u32(ctx, grid + GRID_CELL_Y);
                g_w32(ctx, guest_call(ctx, FN13_RECORD, grid) + ACTREC_CELL_Y, v);
            }
            g_w32(ctx, sp + STK_GRID_X, 0xFFFFFFFFu);
        }
        g_w32(ctx, sp + STK_GRID_Y, 0xFFFFFFFFu);
    }
    /* cursor movement by the pressed camera-facing directions */
    g_w32(ctx, sp + STK_GRID_X, 0xFFFFFFFFu);
    g_w32(ctx, sp + STK_GRID_Y, 0xFFFFFFFFu);
    for (u32 k = 0; (s32)k < (s32)guest_call(ctx, PSO3_Global_Return4, grid); k++) {
        guest_call(ctx, PSO3_Battle_GetCameraFacingPreset, grid, k, sp + STK_GRID_PRESET);
        if (!guest_call(ctx, g_u32(ctx, g_u32(ctx, grid + GRID_VTABLE_ROW) + GRID_VF_PRESSED), grid, g_u32(ctx, sp + STK_GRID_PRESET + 4), 0, 0)) continue;
        guest_call(ctx, FN13_SE_PLAY, SE_GRID_MOVE, 0, 0, 0);
        guest_call(ctx, PSO3_TMapGrid16_FindBestCellInDirection, grid, g_u32(ctx, grid + GRID_CELL_X), g_u32(ctx, grid + GRID_CELL_Y),
                   g_u32(ctx, sp + STK_GRID_PRESET + 8), g_u32(ctx, sp + STK_GRID_PRESET + 0xC), sp + STK_GRID_X, sp + STK_GRID_Y, flag);
    }
    /* store the target cursor position and the chosen cell */
    const s32 nx = g_s32(ctx, sp + STK_GRID_X);
    if (nx != -1 && g_s32(ctx, sp + STK_GRID_Y) != -1) {
        g_w32(ctx, grid + GRID_CELL_X, (u32)nx);
        set_fpr(ctx, 0, g_f32(ctx, G_F32_ONE_2BB8));
        g_w32(ctx, grid + GRID_CELL_Y, g_u32(ctx, sp + STK_GRID_Y));
        write_f32(ctx, grid + GRID_CURSOR_Y, ctx->fpr[0]);
    }
    set_fpr_ps0(ctx, 2, bias);
    set_fpr(ctx, 0, g_f32(ctx, G_F32_HALF_2BC4));
    set_fpr_ps0(ctx, 1, magic107(ctx, sp + STK_GRID_MAGIC_B, g_u32(ctx, grid + GRID_CELL_X) ^ 0x80000000u));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[2]));
    write_f32(ctx, grid + GRID_TARGET_X, ctx->fpr[1]);
    set_fpr_ps0(ctx, 1, magic107(ctx, sp + STK_GRID_MAGIC_A, g_u32(ctx, grid + GRID_CELL_Y) ^ 0x80000000u));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[2]));
    write_f32(ctx, grid + GRID_TARGET_Z, ctx->fpr[1]);
    write_f32(ctx, grid + GRID_TARGET_Y, ctx->fpr[0]);
    {
        u32 v = g_u32(ctx, grid + GRID_CELL_X);
        g_w32(ctx, guest_call(ctx, FN13_FIELD194, grid) + ACTREC_CELL_X, v);
        v = g_u32(ctx, grid + GRID_CELL_Y);
        g_w32(ctx, guest_call(ctx, FN13_FIELD194, grid) + ACTREC_CELL_Y, v);
    }
    /* cancel clears the cell and finishes; confirm finishes when the cell is usable (else the error sound) */
    if (guest_call(ctx, g_u32(ctx, g_u32(ctx, grid + GRID_VTABLE_ROW) + GRID_VF_PRESSED), grid, GRIDKEY_CANCEL, 0, 0)) {   /* cancel */
        g_w32(ctx, guest_call(ctx, FN13_FIELD194, grid) + ACTREC_CELL_X, 0xFFFFFFFFu);
        g_w32(ctx, guest_call(ctx, FN13_FIELD194, grid) + ACTREC_CELL_Y, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_ActionList_CallActiveVf78, grid);
        guest_call(ctx, FN13_SE_PLAY, SE_GRID_CANCEL, 0, 0, 0);
        port_frame_leave(ctx, 0x90);
        return;
    }
    if (guest_call(ctx, g_u32(ctx, g_u32(ctx, grid + GRID_VTABLE_ROW) + GRID_VF_PRESSED), grid, GRIDKEY_CONFIRM, 0, 0)) {   /* confirm */
        if (guest_call(ctx, FN13_USABLE, grid, g_u32(ctx, grid + GRID_CELL_X), g_u32(ctx, grid + GRID_CELL_Y), 0)) {
            guest_call(ctx, FN13_SE_PLAY, SE_GRID_CONFIRM, 0, 0, 0);
            u32 v = g_u32(ctx, grid + GRID_CELL_X);
            g_w32(ctx, guest_call(ctx, FN13_FIELD194, grid) + ACTREC_CELL_X, v);
            v = g_u32(ctx, grid + GRID_CELL_Y);
            g_w32(ctx, guest_call(ctx, FN13_FIELD194, grid) + ACTREC_CELL_Y, v);
            guest_call(ctx, PSO3_ActionList_CallActiveVf78, grid);
            port_frame_leave(ctx, 0x90);
            return;
        }
        guest_call(ctx, FN13_SE_PLAY, SE_GRID_ERROR, 0, 0, 0);
    }
    set_fpr(ctx, 1, g_f32(ctx, G_F32_HALF_2BC4));
    /* ease the cursor toward the target */
    guest_call(ctx, PSO3_Vec3_LerpInPlace, grid + GRID_CURSOR, grid + GRID_TARGET_X);
    port_frame_leave(ctx, 0x90);
}
/* ===================================================================================== */
/* Part 14: boss screen effect, enemy stepping, stage slot diff, rule list, slot text,   */
/* NPC talk state                                                                         */
/* ===================================================================================== */

/* fmadds into a host-local (callee-saved) float: keep the old value when the recompiler's fma
 * reports an exception, exactly as the register would */
static double fmadds_p14(CPUState* ctx, double a, double c, double b, double keep) {
    double value;
    return ppc_fma(ctx, a, c, b, true, false, false, &value) ? value : keep;
}

/* TCFigureEffectRBoss fields */
enum {
    RBOSS_TIME      = 0x1C,   /* elapsed frames (numerator of the cut-off age) */
    RBOSS_DURATION  = 0x20,   /* total frames (denominator) */
    RBOSS_GRID_SIZE = 0x30,   /* cells per side */
    RBOSS_SPAN      = 0x34,   /* age span in frames */
    RBOSS_AGES      = 0x38,   /* -> u16[size * size] cell ages (0 = no grid, nothing is drawn) */
};
#define RBOSS_FADE_IN  SMALL_DATA(-0x3FE4)   /* s32 500: frames a cell fades in */
#define RBOSS_FADE_OUT SMALL_DATA(-0x3FDC)   /* s32 800: frames an outline fades out */
/* lazily initialised statics (each has an init flag byte) */
#define RBOSS_FLASH_ALPHA_INIT   SMALL_DATA(-0x3FE8)   /* s8: RBOSS_FLASH_ALPHA is set */
#define RBOSS_FLASH_ALPHA        SMALL_DATA(-0x3FEC)   /* f32 alpha of the black screen flash (from r2-0x3530) */
#define RBOSS_FADE_IN_INIT       SMALL_DATA(-0x3FE0)   /* s8: RBOSS_FADE_IN is set */
#define RBOSS_FADE_OUT_INIT      SMALL_DATA(-0x3FD8)   /* s8: RBOSS_FADE_OUT is set */
#define RBOSS_OUTLINE_SCALE_INIT SMALL_DATA(-0x3FD0)   /* s8: RBOSS_OUTLINE_SCALE is set */
#define RBOSS_OUTLINE_SCALE      SMALL_DATA(-0x3FD4)   /* f32 outline size factor (from r2-0x3518) */
#define RBOSS_OUTLINE_GROW_INIT  SMALL_DATA(-0x3FC8)   /* s8: RBOSS_OUTLINE_GROW is set */
#define RBOSS_OUTLINE_GROW       SMALL_DATA(-0x3FCC)   /* f32 outline growth factor (from r2-0x355C) */
#define RBOSS_OUTLINE_COLOR_INIT SMALL_DATA(-0x3FC0)   /* s8: RBOSS_OUTLINE_COLOR is set */
#define RBOSS_OUTLINE_COLOR      SMALL_DATA(-0x3FC4)   /* u32 0xFF00: outline colour (alpha is or-ed in) */
/* PSO3_TCFigureEffectRBoss_Render (802CE078, 368 instructions). r3 effect.
 * Only while the cell age grid (+0x38, +0x30 x +0x30 u16 entries) exists: draw the black screen
 * flash (alpha r13-0x3FEC, lazily r2-0x3530) and the opaque scene children of 0x804AA294, render the
 * table model (0x8046D298 entry 0) in opaque and translucent passes, then the two cell passes.
 * The cut-off age is +0x1C / +0x20 of +0x34 frames (capped at +0x34 - 1). Pass 1 draws one quad
 * per cell younger than the cut, fading in over r13-0x3FE4 (500) frames; pass 2 draws a pulsing
 * outline for cells more than 30 frames past the cut, fading over r13-0x3FDC (800) frames, its size
 * and alpha from a sine of the fade. (The original keeps eight floats in f24-f31.) */
void port_TCFigureEffectRBoss_Render(CPUState* ctx) {
    const u32 fx = ctx->gpr[3];
    if (!g_u32(ctx, fx + RBOSS_AGES)) return;
    const u32 sp = port_frame_enter(ctx, 0x100);
    double f24 = ctx->fpr[24], f25, f26, f27, f28, f29, f30, f31;
    /* black screen flash, opaque scene children and the table model (opaque, then translucent pass) */
    guest_call(ctx, SDK_GXSetZMode, 1, 7, 1);
    if (g_s8(ctx, RBOSS_FLASH_ALPHA_INIT) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, G_F32_NEG_10000_0_3E10));
        g_w8(ctx, RBOSS_FLASH_ALPHA_INIT, 1);
        write_f32(ctx, RBOSS_FLASH_ALPHA, ctx->fpr[0]);
    }
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    set_fpr(ctx, 1, g_f32(ctx, RBOSS_FLASH_ALPHA));
    guest_call(ctx, PSO3_TCFigureEffectRBoss_DrawScreenFlash, 0xFF000000u);                            /* DrawScreenFlash(color, f1 alpha) */
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    guest_call(ctx, PSO3_Gx_ApplyAlphaZState_8009F09C);
    guest_call(ctx, PSO3_TObject_RenderChildrenOpaque, G_GAME_SPECIALCAM_OBJ);
    const u32 model = guest_call(ctx, PSO3_Table8046d298_Get8, 0);
    if (model) {
        guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + 0x20);
        guest_call(ctx, PSO3_RenderState_Save);
        guest_call(ctx, PSO3_Gfx_SetOpaqueZState);
        guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 1);
        guest_call(ctx, virtual_method(ctx, model, 0x20), model);
        guest_call(ctx, PSO3_RenderState_Restore);
        guest_call(ctx, PSO3_RenderState_Save);
        guest_call(ctx, PSO3_Gfx_ResetZState_8009EFB0);
        guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 2);
        guest_call(ctx, virtual_method(ctx, model, 0x20), model);
        guest_call(ctx, PSO3_RenderState_Restore);
        guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + 0x20, 0xFFFFFFFFu);
    }
    /* cut-off age: +0x1C / +0x20 of the +0x34 frame span */
    const double bias = read_f64(ctx, G_BIAS_80422708);
    const s32 span = g_s32(ctx, fx + RBOSS_SPAN);
    set_fpr_ps0(ctx, 2, bias);
    set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + 0x40, g_u32(ctx, fx + RBOSS_TIME) ^ 0x80000000u) - bias));
    set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + 0x48, g_u32(ctx, fx + RBOSS_DURATION) ^ 0x80000000u) - bias));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] / ctx->fpr[0]));
    set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + 0x50, (u32)span ^ 0x80000000u) - bias));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
    s32 cut = (s32)fctiwz_store107(ctx, 0, ctx->fpr[1], sp + 0x58);
    if (!(cut < span)) cut = span - 1;
    if (g_s8(ctx, RBOSS_FADE_IN_INIT) == 0) { g_w32(ctx, RBOSS_FADE_IN, 0x1F4); g_w8(ctx, RBOSS_FADE_IN_INIT, 1); }
    if (g_s8(ctx, RBOSS_FADE_OUT_INIT) == 0) { g_w32(ctx, RBOSS_FADE_OUT, 0x320); g_w8(ctx, RBOSS_FADE_OUT_INIT, 1); }
    /* grid geometry: cell size f27, step f26, origin f29 (x) / f28 (z) */
    const s32 n = g_s32(ctx, fx + RBOSS_GRID_SIZE);
    set_fpr_ps0(ctx, 2, bias);
    set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + 0x58, (u32)n ^ 0x80000000u) - bias));
    set_fpr(ctx, 3, g_f32(ctx, G_POOL_F32_320_0));
    set_fpr(ctx, 1, g_f32(ctx, G_F32_TWO_3E18));
    f27 = round_to_single(ctx->fpr[3] / ctx->fpr[0]);
    set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + 0x50, (0u - (u32)n) ^ 0x80000000u) - bias));
    f26 = round_to_single(ctx->fpr[1] * f27);
    f28 = round_to_single(ctx->fpr[0] * f27);
    /* pass 1 setup: quad origin / size from the grid */
    guest_call(ctx, PSO3_Gfx_ResetRenderStateForEffect, 0);
    set_fpr(ctx, 1, g_f32(ctx, G_POOL_F32_320_0));
    set_fpr(ctx, 0, g_f32(ctx, G_POOL_F32_200_0));
    f29 = round_to_single(ctx->fpr[1] + f28);
    f31 = bias;
    f28 = round_to_single(ctx->fpr[0] + f28);
    /* pass 1: cells younger than the cut, fading in */
    u32 idx = 0;
    for (s32 row = 0; row < g_s32(ctx, fx + RBOSS_GRID_SIZE); row++) {
        set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + 0x58, (u32)row ^ 0x80000000u) - f31));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * f26));
        f30 = round_to_single(ctx->fpr[0] + f28);
        for (s32 col = 0; col < g_s32(ctx, fx + RBOSS_GRID_SIZE); col++, idx += 2) {
            const s32 fade = g_s32(ctx, RBOSS_FADE_IN);
            const s32 age = (s32)g_u16(ctx, g_u32(ctx, fx + RBOSS_AGES) + idx) - cut;
            if (age <= 0) continue;
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_F32_0_98));
            set_fpr_ps0(ctx, 3, bias);
            set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + 0x58, (u32)col ^ 0x80000000u) - ctx->fpr[3]));
            write_f32(ctx, sp + 0x1C, ctx->fpr[0]);
            write_f32(ctx, sp + 0x18, f30);
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * f26));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] + f29));
            write_f32(ctx, sp + 0x14, ctx->fpr[0]);
            if (age < fade) {
                set_fpr(ctx, 2, g_f32(ctx, G_POOL_F32_255_0));
                set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + 0x58, (u32)age ^ 0x80000000u) - ctx->fpr[3]));
                set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + 0x50, (u32)fade ^ 0x80000000u) - ctx->fpr[3]));
                set_fpr(ctx, 0, round_to_single(ctx->fpr[1] / ctx->fpr[0]));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[2] * ctx->fpr[0]));
                const u32 alpha = guest_call(ctx, SDK___cvt_fp2unsigned);           /* __cvt_fp2unsigned(f1) */
                set_fpr_ps0(ctx, 1, f27);
                set_fpr_ps0(ctx, 2, f27);
                guest_call(ctx, PSO3_TCFigureEffect_DrawQuad, sp + 0x14, (alpha << 24) | 0x00FFFFFFu);
            } else {
                set_fpr_ps0(ctx, 1, f27);
                set_fpr_ps0(ctx, 2, f27);
                guest_call(ctx, PSO3_TCFigureEffect_DrawQuad, sp + 0x14, 0xFFFFFFFFu);
            }
        }
    }
    guest_call(ctx, PSO3_Gx_ApplyBlendFogAlphaZ);
    guest_call(ctx, PSO3_Gfx_ResetRenderStateForEffect, 1);
    /* grid diagonal (the square root result is not used) */
    {
        const s32 m = g_s32(ctx, fx + RBOSS_GRID_SIZE);
        set_fpr_ps0(ctx, 2, bias);
        set_fpr(ctx, 1, g_f32(ctx, G_POOL_F32_0_5));
        set_fpr(ctx, 3, round_to_single(magic107(ctx, sp + 0x50, (u32)m ^ 0x80000000u) - bias));
        set_fpr_ps0(ctx, 0, magic107(ctx, sp + 0x58, (u32)m ^ 0x80000000u));
        set_fpr(ctx, 3, round_to_single(ctx->fpr[3] * ctx->fpr[1]));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[0] - ctx->fpr[2]));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[3] * ctx->fpr[3]));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[2] * ctx->fpr[1]));
        fmadds_to_fpr(ctx, 1, ctx->fpr[2], ctx->fpr[2], ctx->fpr[0]);
        ctx->gpr[3] = (u32)m ^ 0x80000000u;
        guest_call(ctx, PSO3_sqrtf_80015100);
    }
    /* pass 2: pulsing outlines of cells more than 30 frames past the cut */
    f31 = bias;
    idx = 0;
    for (s32 row = 0; row < g_s32(ctx, fx + RBOSS_GRID_SIZE); row++) {
        set_fpr(ctx, 0, round_to_single(magic107(ctx, sp + 0x58, (u32)row ^ 0x80000000u) - f31));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * f26));
        f30 = round_to_single(ctx->fpr[0] + f28);
        for (s32 col = 0; col < g_s32(ctx, fx + RBOSS_GRID_SIZE); col++, idx += 2) {
            const s32 limit = g_s32(ctx, RBOSS_FADE_OUT);
            const s32 age = (s32)g_u16(ctx, g_u32(ctx, fx + RBOSS_AGES) + idx) - cut;
            const s32 fade = age - 0x1E;
            ctx->gpr[3] = (u32)age;
            if (fade <= 0) continue;
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_F32_0_98));
            set_fpr_ps0(ctx, 3, bias);
            set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + 0x58, (u32)col ^ 0x80000000u) - ctx->fpr[3]));
            write_f32(ctx, sp + 0x10, ctx->fpr[0]);
            write_f32(ctx, sp + 0x0C, f30);
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * f26));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] + f29));
            write_f32(ctx, sp + 8, ctx->fpr[0]);
            ctx->gpr[3] = 0x80420000u;
            if (!(fade < limit)) continue;
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_F32_1_0));
            set_fpr(ctx, 2, round_to_single(magic107(ctx, sp + 0x58, (u32)fade ^ 0x80000000u) - ctx->fpr[3]));
            set_fpr(ctx, 1, round_to_single(magic107(ctx, sp + 0x50, (u32)limit ^ 0x80000000u) - ctx->fpr[3]));
            set_fpr(ctx, 2, round_to_single(ctx->fpr[2] / ctx->fpr[1]));
            if (ctx->fpr[2] > ctx->fpr[0]) set_fpr_ps0(ctx, 2, ctx->fpr[0]);    /* clamp the fade to 1 */
            if (g_s8(ctx, RBOSS_OUTLINE_SCALE_INIT) == 0) {
                set_fpr(ctx, 0, g_f32(ctx, G_F32_3_0));
                g_w8(ctx, RBOSS_OUTLINE_SCALE_INIT, 1);
                write_f32(ctx, RBOSS_OUTLINE_SCALE, ctx->fpr[0]);
            }
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_F32_1_0));
            set_fpr(ctx, 4, round_to_single(ctx->fpr[0] - ctx->fpr[2]));
            set_fpr(ctx, 0, g_f32(ctx, RBOSS_OUTLINE_SCALE));
            f25 = round_to_single(ctx->fpr[4] * ctx->fpr[0]);
            if (g_s8(ctx, RBOSS_OUTLINE_GROW_INIT) == 0) {
                set_fpr(ctx, 0, g_f32(ctx, G_POOL_F32_0_5));
                g_w8(ctx, RBOSS_OUTLINE_GROW_INIT, 1);
                write_f32(ctx, RBOSS_OUTLINE_GROW, ctx->fpr[0]);
            }
            set_fpr(ctx, 0, g_f32(ctx, G_FLASH_PERIOD_180));
            set_fpr(ctx, 1, g_f32(ctx, G_FLASH_ANGLE_UNITS));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[2]));
            set_fpr(ctx, 3, g_f32(ctx, RBOSS_OUTLINE_GROW));
            set_fpr(ctx, 2, g_f32(ctx, G_POOL_F32_1_0));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
            f24 = fmadds_p14(ctx, ctx->fpr[4], ctx->fpr[3], ctx->fpr[2], f24);
            const u32 angle = fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 0x58);
            guest_call(ctx, PSO3_Nj_Sin_80384780, angle);                          /* PSO3_Nj_Sin -> f1 */
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_F32_255_0));
            set_fpr(ctx, 1, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
            const u32 alpha = guest_call(ctx, SDK___cvt_fp2unsigned);               /* __cvt_fp2unsigned(f1) */
            if (g_s8(ctx, RBOSS_OUTLINE_COLOR_INIT) == 0) {
                g_w8(ctx, RBOSS_OUTLINE_COLOR_INIT, 1);
                g_w32(ctx, RBOSS_OUTLINE_COLOR, 0xFF00u);
            }
            set_fpr(ctx, 1, round_to_single(f27 + f25));
            set_fpr_ps0(ctx, 3, f24);
            set_fpr_ps0(ctx, 4, f24);
            set_fpr_ps0(ctx, 2, ctx->fpr[1]);
            guest_call(ctx, PSO3_Gx_DrawQuadList, sp + 8, g_u32(ctx, RBOSS_OUTLINE_COLOR) | (alpha << 24));
        }
    }
    guest_call(ctx, PSO3_Gx_ApplyBlendFogAlphaZ);
    port_frame_leave(ctx, 0x100);
}

enum { ENEMY_POS = 0x38 };   /* vec3 position */
/* one probe step of TryStepToTarget: rotate the local step vector by the angle at angle_field
 * (read after pushing matrix 0x8053D340), add the enemy position +0x38 and, when the floor ray
 * hits, move the enemy there. Returns 1 when moved. */
static u32 try_step_p14(CPUState* ctx, u32 enemy, u32 angle_field, u32 vec) {
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, angle_field));
    guest_call(ctx, PSO3_Nj_CalcVectorCur_80388018, vec, vec);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, vec, enemy + ENEMY_POS);
    if (!guest_call(ctx, PSO3_TObjEnemyBase_RaycastFloor, enemy, vec, 0)) return 0;
    guest_call(ctx, FN7_VEC3_COPY, enemy + ENEMY_POS, vec);
    return 1;
}

/* enemy / probe fields used by TryStepToTarget */
enum {
    OBJ_FACING       = 0x60,   /* facing angle of an enemy / target */
    ENEMY_KIND       = 0x1C,   /* u16 enemy kind (< 0x1000: may step) */
    ENEMY_WANT_POS   = 0x44,   /* vec3 position the enemy wants to stand on */
    PROBE_HALF_Z     = 0x0C,   /* probe half extent */
    PROBE_HALF_X     = 0x10,
    PROBE_FLAGS      = 0x18,   /* bit 0x20000000: step along the longer axis only */
    PROBE_POS        = 0x1C,   /* vec3 probe position */
    STK_STEP_VEC     = 0x08,   /* unit step vector */
    STK_STEP_DELTA   = 0x14,   /* offset from the probe to the enemy's wanted position */
    TURN_SNAP_ANGLE  = 0x3000, /* facing at least this far off the target: snap to the wanted position */
};
#define POOL_ZERO_6CF0   CONST_POOL(-0x6CF0)   /* f32 0.0 */
#define POOL_EPSILON_6CDC CONST_POOL(-0x6CDC)  /* f32 1e-5 */
#define POOL_STEP_6CD8   G_POOL_STEP_6CD8   /* f32 0.1 (the other steps: -0x6CD4 -0.1, -0x6CD0 -0.01, -0x6CCC 0.01) */
#define TRY_STEP_ENABLED G_TRY_STEP_ENABLED   /* non-zero: sideways stepping allowed */
#define ANGLE_UNITS_PER_RAD_EB G_ANGLE_UNITS_PER_RAD_EB     /* f64 10430.38 (32768/pi) */
/* PSO3_TObjEnemyBase_TryStepToTarget (800B130C, 330 instructions). r3 enemy, r4 target, r5 probe.
 * Returns 0 without target or probe. When stepping is enabled (r13-0x7FA0) and the enemy kind
 * (+0x1C) is below 0x1000: turn the offset to the target (enemy +0x44 minus probe +0x1C) into the
 * target's frame (0x804A0680) and, if it lies within the reach ellipse (probe +0xC/+0x10 plus the
 * table radius), try sideways / forward unit steps (r2-0x6CD8 / -0x6CD4 / -0x6CD0 / -0x6CCC)
 * around it; return 1 once one landed on the floor. Otherwise, when the enemy faces at least 0x3000
 * away from that offset, snap it to +0x44 (if on the floor) and return 1, else return 0.
 * (The original keeps four floats in f28-f31.) */
void port_TObjEnemyBase_TryStepToTarget(CPUState* ctx) {
    const u32 enemy = ctx->gpr[3], target = ctx->gpr[4], probe = ctx->gpr[5];
    if (!target || !probe) { ctx->gpr[3] = 0; return; }
    const u32 sp = port_frame_enter(ctx, 0x80), delta = sp + STK_STEP_DELTA, step = sp + STK_STEP_VEC;
    const u32 local = G_COLL_SCRATCH;                                        /* offset in the target's frame */
    u32 moved = 0;
    /* offset from the probe to the enemy's wanted position */
    guest_call(ctx, FN7_VEC3_COPY, delta, enemy + ENEMY_WANT_POS);
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, delta, probe + PROBE_POS);
    if (g_s32(ctx, TRY_STEP_ENABLED) != 0 && g_u16(ctx, enemy + ENEMY_KIND) < 0x1000) {
        /* stepping allowed: express the offset in the target frame and test it against the reach ellipse */
        const double half_x = g_f32(ctx, probe + PROBE_HALF_X), half_z = g_f32(ctx, probe + PROBE_HALF_Z);
        guest_call(ctx, PSO3_Table_GetFloatC, enemy, 0);                           /* PSO3_Table_GetFloatC -> f1 */
        const double reach_x = fmadds_p14(ctx, half_x, half_x, ctx->fpr[1], ctx->fpr[29]);
        guest_call(ctx, PSO3_Table_GetFloatC, enemy, 0);
        const double reach_z = fmadds_p14(ctx, half_z, half_z, ctx->fpr[1], ctx->fpr[28]);
        guest_call(ctx, FN7_VEC3_COPY, local, delta);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, 0u - g_u32(ctx, target + OBJ_FACING));
        guest_call(ctx, PSO3_Nj_CalcVectorCur_80388018, local, local);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        set_fpr(ctx, 0, g_f32(ctx, POOL_EPSILON_6CDC));
        set_fpr(ctx, 2, g_f32(ctx, local));
        set_fpr(ctx, 3, g_f32(ctx, local + 8));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[2] * ctx->fpr[2]));
        set_fpr(ctx, 4, round_to_single(ctx->fpr[3] * ctx->fpr[3]));
        set_fpr(ctx, 5, round_to_single(reach_x - ctx->fpr[1]));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] + ctx->fpr[4]));
        set_fpr(ctx, 4, round_to_single(reach_z - ctx->fpr[4]));
        if (ctx->fpr[1] < ctx->fpr[0]) {
            /* right on top of the target: step straight ahead in the enemy's own frame */
            set_fpr(ctx, 1, g_f32(ctx, POOL_ZERO_6CF0));
            set_fpr(ctx, 0, g_f32(ctx, G_POOL_STEP_6CD8));
            write_f32(ctx, step, ctx->fpr[1]);
            write_f32(ctx, step + 4, ctx->fpr[1]);
            write_f32(ctx, step + 8, ctx->fpr[0]);
            moved = try_step_p14(ctx, enemy, enemy + OBJ_FACING, step);
        } else if (g_u32(ctx, probe + PROBE_FLAGS) & 0x20000000u) {
            /* single step along the probe's longer axis */
            set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_6CF0));
            write_f32(ctx, step + 8, ctx->fpr[0]);
            write_f32(ctx, step + 4, ctx->fpr[0]);
            write_f32(ctx, step, ctx->fpr[0]);
            if (half_z < half_x) {
                const int less = ctx->fpr[0] < ctx->fpr[3];
                set_fpr(ctx, 0, g_f32(ctx, CONST_POOL(less ? -0x6CD8 : -0x6CD4)));
                write_f32(ctx, step + 8, ctx->fpr[0]);
            } else {
                const int less = ctx->fpr[0] < ctx->fpr[2];
                set_fpr(ctx, 0, g_f32(ctx, CONST_POOL(less ? -0x6CD8 : -0x6CD4)));
                write_f32(ctx, step, ctx->fpr[0]);
            }
            moved = try_step_p14(ctx, enemy, target + OBJ_FACING, step);
        } else if (ctx->fpr[5] < ctx->fpr[4]) {
            /* x step away from the target, then z step */
            set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_6CF0));
            set_fpr(ctx, 1, g_f32(ctx, CONST_POOL(ctx->fpr[2] < ctx->fpr[0] ? -0x6CD4 : -0x6CD8)));
            set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_6CF0));
            write_f32(ctx, step, ctx->fpr[1]);
            write_f32(ctx, step + 4, ctx->fpr[0]);
            write_f32(ctx, step + 8, ctx->fpr[0]);
            if (try_step_p14(ctx, enemy, target + OBJ_FACING, step)) moved = 1;
            set_fpr(ctx, 1, g_f32(ctx, POOL_ZERO_6CF0));
            set_fpr(ctx, 0, g_f32(ctx, local + 8));
            write_f32(ctx, step, ctx->fpr[1]);
            write_f32(ctx, step + 4, ctx->fpr[1]);
            set_fpr(ctx, 0, g_f32(ctx, CONST_POOL(ctx->fpr[0] < ctx->fpr[1] ? -0x6CD0 : -0x6CCC)));
            write_f32(ctx, step + 8, ctx->fpr[0]);
            if (try_step_p14(ctx, enemy, target + OBJ_FACING, step)) moved = 1;
        } else {
            /* z step away from the target, then x step */
            set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_6CF0));
            write_f32(ctx, step, ctx->fpr[0]);
            write_f32(ctx, step + 4, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, CONST_POOL(ctx->fpr[3] < ctx->fpr[0] ? -0x6CD4 : -0x6CD8)));
            write_f32(ctx, step + 8, ctx->fpr[0]);
            if (try_step_p14(ctx, enemy, target + OBJ_FACING, step)) moved = 1;
            set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_6CF0));
            set_fpr(ctx, 1, g_f32(ctx, local));
            set_fpr(ctx, 1, g_f32(ctx, CONST_POOL(ctx->fpr[1] < ctx->fpr[0] ? -0x6CD0 : -0x6CCC)));
            set_fpr(ctx, 0, g_f32(ctx, POOL_ZERO_6CF0));
            write_f32(ctx, step, ctx->fpr[1]);
            write_f32(ctx, step + 4, ctx->fpr[0]);
            write_f32(ctx, step + 8, ctx->fpr[0]);
            if (try_step_p14(ctx, enemy, target + OBJ_FACING, step)) moved = 1;
        }
        if (moved) {
            ctx->gpr[3] = moved;
            port_frame_leave(ctx, 0x80);
            return;
        }
    }
    /* no step landed: if the enemy faces at least 0x3000 away from the offset, snap it to the wanted position */
    set_fpr(ctx, 1, g_f32(ctx, delta));
    set_fpr(ctx, 2, g_f32(ctx, delta + 8));
    guest_call(ctx, PSO3_atan2f_8001594C);                                         /* PSO3_atan2f -> f1 */
    const u32 facing = g_u32(ctx, enemy + OBJ_FACING);
    set_fpr_ps0(ctx, 0, read_f64(ctx, ANGLE_UNITS_PER_RAD_EB) * ctx->fpr[1]);
    const u32 angle = fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 0x20);
    if ((s32)guest_call(ctx, PSO3_S16_AbsDiff, angle, facing) < TURN_SNAP_ANGLE) {
        ctx->gpr[3] = 0;
    } else {
        if (guest_call(ctx, PSO3_TObjEnemyBase_RaycastFloor, enemy, enemy + ENEMY_WANT_POS, 0))
            guest_call(ctx, FN7_VEC3_COPY, enemy + ENEMY_POS, enemy + ENEMY_WANT_POS);
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x80);
}

/* card slot states (HOST_SLOT_STATE_A / _B) */
enum {
    SLOTSTATE_BYTE2   = 0x02,    /* compared to detect a replaced card */
    SLOTSTATE_CARD    = 0x08,    /* s16 card id (-1 = empty) */
    SLOTSTATE_FLAGS   = 0x0C,    /* flag bits */
    STK_ACT_GONE      = 0x434,   /* queued action records */
    STK_ACT_REPLACED  = 0x2D8,
    STK_ACT_MOVED     = 0x17C,
    STK_ACT_NEW       = 0x20,
};
#define SEAT_FLAG_VALUES G_SEAT_FLAG_VALUES   /* u32[4]: flag per player merged when slot bit 0x10 is set */
#define SEAT_SYNC_MASKS  G_SEAT_SYNC_MASKS   /* u32[4]: flag masks sent over the network for the local player */
#define SEAT_SYNC_VALUES G_SEAT_SYNC_VALUES   /* u32[4]: value sent when the masked flags are set */
/* PSO3_StageComp_ChildHost_DiffCardSlotsAndQueueActions (8021A60C, 321 instructions). r3 child
 * host. The host keeps 4 x 16 card-slot states (0x4C bytes, groups 0x4C0 apart) at +0x3310 (current)
 * and +0x4610 (previous). Save current into previous and rebuild current from the battle players'
 * slot records (flag bits merged; the owner's record copied whole; bit 0x10 adds the per-player
 * flag 0x80476F28). Then queue actions for the differences: 3 = card gone, 2 = card replaced
 * (byte +2 changed), 1 = card moved (cell +0x19/+0x1A changed), 4 = new card; for the local
 * player (r13-0x5BB8) send flag changes of the four 0x80476F38 masks over the network. Finally
 * read each player's six values (+0x6650, by virtual +0x2C of its +8 table) with their indices
 * (+0x65F0) and bubble-sort them descending. */
void port_StageComp_ChildHost_DiffCardSlotsAndQueueActions(CPUState* ctx) {
    const u32 host = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x5E0);
    #define SLOT_COPY_P14  PSO3_CardSlotState_Copy_801EDB50   /* PSO3_CardSlotState_Copy(dst, src) */
    #define ACT_INIT_P14   PSO3_ActionRecord_Init   /* PSO3_ActionRecord_Init(record) */
    #define ACT_PUSH_P14   PSO3_ActionRecordQueue_Push   /* PSO3_ActionRecordQueue_Push(queue, record) */
    /* save the current states as the previous ones and clear the current ones */
    for (u32 p = 0; p < 4; p++) {
        for (u32 s = 0; s < 16; s++) {
            const u32 slot = host + p * HOST_SEAT_STRIDE + s * SLOTSTATE_SIZE;
            guest_call(ctx, SLOT_COPY_P14, slot + HOST_SLOT_STATE_B, slot + HOST_SLOT_STATE_A);
            guest_call(ctx, PSO3_CardSlotState_Init_801DEAC0, slot + HOST_SLOT_STATE_A);
            g_w32(ctx, slot + HOST_SLOT_STATE_A + SLOTSTATE_FLAGS, g_u32(ctx, host + p * 0x40 + s * 4 + HOST_SLOT_FLAGS_IN) & 0x1E0u);
        }
    }
    /* rebuild the current states from the battle players' slot records */
    for (u32 q = 0; q < 4; q++) {
        const u32 group = host + q * HOST_SEAT_STRIDE;
        for (u32 pl = 0; pl < 4; pl++) {
            const u32 player = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, pl);
            if (!player) continue;
            if (!guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, pl)) continue;
            if (!guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, q)) continue;
            for (u32 s = 0; s < 16; s++) {
                const u32 slot = group + s * SLOTSTATE_SIZE + HOST_SLOT_STATE_A;
                const u32 rec = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, player, s, q);
                if (!rec) continue;
                const u32 bits = g_u32(ctx, rec + SLOTREC_FLAGS);
                u32 merged = (bits & 0xFFFFE01Fu) | g_u32(ctx, slot + SLOTSTATE_FLAGS);
                if (bits & 0x10) merged |= g_u32(ctx, SEAT_FLAG_VALUES + pl * 4);
                if (pl == q) {
                    guest_call(ctx, SLOT_COPY_P14, slot, rec);
                    g_w32(ctx, slot + SLOTSTATE_FLAGS, g_u32(ctx, slot + SLOTSTATE_FLAGS) | merged);
                } else {
                    g_w32(ctx, slot + SLOTSTATE_FLAGS, merged);
                }
            }
        }
    }
    /* queue actions for the differences: 3 card gone, 2 card replaced, 1 card moved, 4 new card (and send the local player's flag changes) */
    const u32 queue = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, host);
    for (u32 p = 0; p < 4; p++) {
        const u32 group = host + p * HOST_SEAT_STRIDE;
        for (u32 s = 0; s < 16; s++) {
            const u32 old = group + s * SLOTSTATE_SIZE + HOST_SLOT_STATE_B, cur = group + s * SLOTSTATE_SIZE + HOST_SLOT_STATE_A;
            const s32 old_id = g_s16(ctx, old + SLOTSTATE_CARD);
            if (old_id != -1) {
                u32 k, match = 0;
                for (k = 0; k < 16; k++) {
                    match = group + k * SLOTSTATE_SIZE + HOST_SLOT_STATE_A;
                    if (g_s16(ctx, match + SLOTSTATE_CARD) == old_id) break;
                }
                if (k == 16) {
                    guest_call(ctx, ACT_INIT_P14, sp + STK_ACT_GONE);
                    g_w32(ctx, sp + STK_ACT_GONE, 3);
                    guest_call(ctx, SLOT_COPY_P14, sp + 0x484, old);
                    guest_call(ctx, ACT_PUSH_P14, queue, sp + STK_ACT_GONE);
                } else if (g_s8(ctx, old + SLOTSTATE_BYTE2) != g_s8(ctx, match + SLOTSTATE_BYTE2)) {
                    guest_call(ctx, ACT_INIT_P14, sp + STK_ACT_REPLACED);
                    g_w32(ctx, sp + STK_ACT_REPLACED, 2);
                    guest_call(ctx, SLOT_COPY_P14, sp + 0x2DC, old);
                    guest_call(ctx, SLOT_COPY_P14, sp + 0x328, match);
                    guest_call(ctx, ACT_PUSH_P14, queue, sp + STK_ACT_REPLACED);
                } else {
                    for (u32 j = 0; j < 4; j++) {
                        const u32 mask = g_u32(ctx, SEAT_SYNC_MASKS + j * 4);
                        if ((g_u32(ctx, old + SLOTSTATE_FLAGS) & mask) == (g_u32(ctx, cur + SLOTSTATE_FLAGS) & mask)) continue;
                        if (g_s32(ctx, G_GAME_HUD_SEAT) != (s32)j) continue;
                        if (g_s8(ctx, cur) < 0 || g_s8(ctx, cur + 1) < 0 || g_s16(ctx, cur + SLOTSTATE_CARD) == -1) continue;
                        guest_call(ctx, PSO3_GetGlobalByte6CC8_ThunkI, sp + 8);
                        const u32 mask2 = g_u32(ctx, SEAT_SYNC_MASKS + j * 4);
                        g_w32(ctx, sp + 0x14, (u32)g_s8(ctx, cur + 1));
                        g_w32(ctx, sp + 0x10, (u32)g_s8(ctx, cur));
                        g_w32(ctx, sp + 0x18, (g_u32(ctx, cur + SLOTSTATE_FLAGS) & mask2) ? g_u32(ctx, SEAT_SYNC_VALUES + j * 4) : 0);
                        guest_call(ctx, PSO3_Net_SendTracedSwapped51, sp + 8);
                    }
                    if (g_s8(ctx, old + SLOTDATA_CELL_X) != g_s8(ctx, match + SLOTDATA_CELL_X) || g_s8(ctx, old + SLOTDATA_CELL_Y) != g_s8(ctx, match + SLOTDATA_CELL_Y)) {
                        guest_call(ctx, ACT_INIT_P14, sp + STK_ACT_MOVED);
                        g_w32(ctx, sp + STK_ACT_MOVED, 1);
                        guest_call(ctx, SLOT_COPY_P14, sp + 0x180, old);
                        guest_call(ctx, SLOT_COPY_P14, sp + 0x1CC, match);
                        guest_call(ctx, ACT_PUSH_P14, queue, sp + STK_ACT_MOVED);
                    }
                }
            }
            const s32 cur_id = g_s16(ctx, cur + SLOTSTATE_CARD);
            if (cur_id != -1) {
                u32 k;
                for (k = 0; k < 16; k++)
                    if (g_s16(ctx, group + k * SLOTSTATE_SIZE + HOST_SLOT_STATE_B + SLOTSTATE_CARD) == cur_id) break;
                if (k == 16) {
                    guest_call(ctx, ACT_INIT_P14, sp + STK_ACT_NEW);
                    g_w32(ctx, sp + STK_ACT_NEW, 4);
                    guest_call(ctx, SLOT_COPY_P14, sp + 0x70, cur);
                    guest_call(ctx, ACT_PUSH_P14, queue, sp + STK_ACT_NEW);
                }
            }
        }
    }
    for (u32 p = 0; p < 4; p++) {
        const u32 row = host + p * 0x18;
        /* each player's six hand values by virtual +0x2C, sorted descending with their indices */
        for (u32 i = 0; i < 6; i++) {
            const u32 player = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, host, p);
            const u32 rec = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, player, i + 1, p);
            g_w32(ctx, row + i * 4 + HOST_HAND_IDS + 4, i);
            const u32 obj = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, host, p);
            guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + 8) + 0x2C), obj, rec);   /* -> f1 */
            write_f32(ctx, row + i * 4 + HOST_HAND_LIFT + 4, ctx->fpr[1]);
        }
        u32 swapped;
        do {
            swapped = 0;
            for (u32 k = 1; k < 6; k++) {
                const u32 e = row + k * 4;
                set_fpr(ctx, 0, g_f32(ctx, e + HOST_HAND_LIFT + 4));
                set_fpr(ctx, 1, g_f32(ctx, e + HOST_HAND_LIFT));
                if (ctx->fpr[0] < ctx->fpr[1]) {
                    write_f32(ctx, e + HOST_HAND_LIFT + 4, ctx->fpr[1]);
                    swapped = 1;
                    write_f32(ctx, e + HOST_HAND_LIFT, ctx->fpr[0]);
                    const u32 a = g_u32(ctx, e + HOST_HAND_IDS + 4), b = g_u32(ctx, e + HOST_HAND_IDS);
                    g_w32(ctx, e + HOST_HAND_IDS + 4, b);
                    g_w32(ctx, e + HOST_HAND_IDS, a);
                }
            }
        } while (swapped);
    }
    ctx->gpr[3] = 24;                                                     /* sort loop's last offset */
    port_frame_leave(ctx, 0x5E0);
    #undef SLOT_COPY_P14
    #undef ACT_INIT_P14
    #undef ACT_PUSH_P14
}

/* rule row check against the entered decks: always enabled, but a failing rule clears the menu's
 * all-valid flag (+0x388) and colors the row (0xFFFF8080) */
static int deck_check_p14(CPUState* ctx, u32 menu, u32 kind, u32 opt, u32* color) {
    const u32 slots = guest_call(ctx, PSO3_TCCRuleSelectMenu_GetEntrySlots, G_RULEMENU_ITEM_FLAGS);          /* GetEntrySlots (r3 = table left over) */
    if (!guest_call(ctx, PSO3_TCCRuleSelectMenu_CheckDecksAgainstRule, menu, slots, kind, opt)) {          /* CheckDecksAgainstRule */
        g_w32(ctx, menu + 0x388, 0);
        *color = 0xFFFF8080u;
    }
    return 1;
}

/* more TCCRuleSelectMenu fields */
enum {
    RULEMENU_HOST_MODE = 0x384,   /* 1 = host (adds the two command rows) */
    RULEMENU_ALL_VALID = 0x388,   /* cleared when a rule fails the deck check */
    RULEMENU_DEFAULTS  = 0x350,   /* u32[rows]: default option per row */
    STK_RULE_LINE      = 0xD0,    /* the "name  value" line */
    STK_RULE_NAME      = 0x6C,    /* padded name */
    STK_RULE_VALUE     = 0x08,    /* padded value */
};
#define RULE_NAME_IDS      G_RULE_NAME_IDS   /* u32[13]: text id of every rule name */
#define RULE_VALUE_IDS     G_RULE_OPTION_TEXT_IDS   /* per rule kind (0x28 bytes): text id of every option */
#define RULE_LOCKED        G_RULEMENU_BASE_COPY   /* u32[rows]: 0 = row locked */
#define RULE_DECK_ENTRY    G_RULEMENU_ITEM_FLAGS   /* u32[rows]: 0 = no deck entered for the row */
#define RULE_WINDOW_LAYOUT G_RULE_WINDOW_LAYOUT   /* window layout of the rule list */
/* PSO3_TCCRuleSelectMenu_BuildRuleList (8029C05C, 293 instructions). r3 rule menu, r4 cursor,
 * r5 existing window (0 = create one, title text 0x18, list 0x8041EAF4), r6 refresh flag.
 * Clamp the row count (+0x2E0) to 1..13, then add one "name  value" item per valid rule row
 * (names 0x8041E87C, values 0x8041E8B0[kind][option]; padded layout when r13-0x5A04 is set,
 * marked when the option differs from the default +0x350). Rows locked by the tables 0x804F3548 /
 * 0x804F357C are disabled, rows failing the deck check are colored. In host mode (+0x384 == 1)
 * add the two command rows 0x45 / 0x44. Lay out, place the cursor and priority, set the window
 * flags and return the window (0 on failure). */
void port_TCCRuleSelectMenu_BuildRuleList(CPUState* ctx) {
    const u32 menu = ctx->gpr[3], cursor = ctx->gpr[4], given = ctx->gpr[5], refresh = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x170);
    const u32 line = sp + STK_RULE_LINE, name_buf = sp + STK_RULE_NAME, value_buf = sp + STK_RULE_VALUE;
    #define RULE_TEXT_P14 PSO3_RuleText_Get   /* PSO3_RuleText_Get(id) */
    #define SNPRINTF_P14  SDK_snprintf
    #define STRNCPY_P14   SDK_strncpy
    /* clamp the row count to 1..13 and create (or clear) the window */
    g_w32(ctx, menu + RULEMENU_ALL_VALID, 1);
    const s32 count0 = g_s32(ctx, menu + RULEMENU_ROWS);
    if (count0 <= 0) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x170);
        return;
    }
    if (count0 > 13) g_w32(ctx, menu + RULEMENU_ROWS, 13);
    const s32 rows = g_s32(ctx, menu + RULEMENU_HOST_MODE) == 1 ? g_s32(ctx, menu + RULEMENU_ROWS) + 2 : g_s32(ctx, menu + RULEMENU_ROWS);
    u32 win = given;
    if (!given) {
        const u32 title = guest_call(ctx, RULE_TEXT_P14, 0x18);
        win = guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, RULE_WINDOW_LAYOUT, (u32)rows, title);
        if (!win) {
            ctx->gpr[3] = 0;
            port_frame_leave(ctx, 0x170);
            return;
        }
    } else {
        guest_call(ctx, PSO3_TWindowMenu_ClearItems, given);
        if (refresh) guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, given);
    }
    /* one "name  value" item per valid rule row: disabled when locked / no deck, coloured when the deck check fails, marked when the option is not the default */
    u32 count = 0;
    for (s32 i = 0; i < g_s32(ctx, menu + RULEMENU_ROWS); i++) {
        const s32 kind = (s32)guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampRuleIndex, menu, (u32)i); /* ClampRuleIndex */
        if (kind < 0 || kind >= 13) continue;
        const u32 row = menu + (u32)i * 4;
        const u32 opt = guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampOption, menu, (u32)i, g_u32(ctx, row + RULEMENU_OPTIONS));   /* ClampOption */
        u32 name = guest_call(ctx, RULE_TEXT_P14, g_u32(ctx, RULE_NAME_IDS + (u32)kind * 4));
        u32 value = guest_call(ctx, RULE_TEXT_P14, g_u32(ctx, RULE_VALUE_IDS + (u32)kind * 0x28 + opt * 4));
        u32 color = 0xFFFFFFFFu;
        int enabled;
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_Thunk2)) {
            if (!g_u32(ctx, RULE_DECK_ENTRY + (u32)i * 4)) enabled = 0;
            else enabled = deck_check_p14(ctx, menu, (u32)kind, opt, &color);
        } else if (!g_u32(ctx, RULE_LOCKED + (u32)i * 4)) {
            value = guest_call(ctx, RULE_TEXT_P14, 0x46);
            enabled = 0;
            name = value;
        } else if (!g_u32(ctx, RULE_DECK_ENTRY + (u32)i * 4)) {
            enabled = 0;
        } else {
            enabled = deck_check_p14(ctx, menu, (u32)kind, opt, &color);
        }
        if (g_s32(ctx, menu + RULEMENU_HOST_MODE) == 0) { enabled = 1; color = 0xFFFFFFFFu; }
        guest_call(ctx, SDK_memset, line, 0, 0x64);
        if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0) {
            const u32 fmt = g_u32(ctx, row + RULEMENU_OPTIONS) == g_u32(ctx, row + RULEMENU_DEFAULTS) ? G_STR_PCT_16S_PCT_18S : G_STR_PCT_16S_CA_PCT_18S_EB6C;
            clear_cr1eq107(ctx);
            guest_call(ctx, SNPRINTF_P14, line, 0x63, fmt, name, value);
        } else {
            guest_call(ctx, SDK_memset, name_buf, 0, 0x64);
            guest_call(ctx, SDK_memset, value_buf, 0, 0x64);
            guest_call(ctx, STRNCPY_P14, name_buf, name, 0x63);
            guest_call(ctx, STRNCPY_P14, value_buf, value, 0x63);
            guest_call(ctx, PSO3_Str_PadWithCharToWidth, 1, name_buf, 0x20, 0xA0, 0x63);
            guest_call(ctx, PSO3_Str_PadWithCharToWidth, 0, value_buf, 0x20, 0x8D, 0x63);
            const u32 fmt = g_u32(ctx, row + RULEMENU_OPTIONS) == g_u32(ctx, row + RULEMENU_DEFAULTS) ? G_STR_PCT_S_PCT_S_EB7C : G_STR_PCT_S_CA_PCT_S_EB84;
            clear_cr1eq107(ctx);
            guest_call(ctx, SNPRINTF_P14, line, 0x63, fmt, name_buf, value_buf);
        }
        if (enabled) guest_call(ctx, PSO3_TWindow_AddItemImpl, win, line, 5, count, color);
        else guest_call(ctx, PSO3_TWindow_AddItemDisabled, win, line, 5, count);
        count++;
    }
    g_w32(ctx, menu + RULEMENU_ROWS, count);
    if (g_s32(ctx, menu + RULEMENU_HOST_MODE) == 1) {
        u32 text = guest_call(ctx, RULE_TEXT_P14, 0x45);
        guest_call(ctx, PSO3_TWindow_SetEntryTextAndFlags, win, text, 4, count, 0xFFFFFFFFu);
        count++;
        text = guest_call(ctx, RULE_TEXT_P14, 0x44);
        guest_call(ctx, PSO3_TWindow_SetEntryTextAndFlags, win, text, 4, count, 0xFFFFFFFFu);
    }
    /* layout, cursor, priority and window flags */
    set_fpr(ctx, 1, g_f32(ctx, G_RULELIST_SCROLL_BOTTOM_X));
    set_fpr(ctx, 2, g_f32(ctx, G_RULELIST_SCROLL_BOTTOM_Y));
    guest_call(ctx, PSO3_TWindow_SetScrollBottom, win, G_RULELIST_SCROLL_BOTTOM_X);                       /* PSO3_TWindow_SetScrollBottom (r4 = lfsu base) */
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, win);
    guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, win, (u32)(s32)(s16)cursor);
    set_fpr(ctx, 1, g_f32(ctx, G_F32_30500_0));
    guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, win);
    if (g_s32(ctx, menu + RULEMENU_HOST_MODE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide))
        guest_call(ctx, PSO3_TWindowBase_SetFlag40, win);
    if (g_s32(ctx, menu + RULEMENU_HOST_MODE) == 0) guest_call(ctx, PSO3_TWindow_SetFlag74Bit7, win);
    ctx->gpr[3] = win;
    port_frame_leave(ctx, 0x170);
}

/* battle preparation entry slots */
enum {
    ENTRY_SLOT_SIZE  = 0x110,   /* stride of the entry slots */
    ENTRY_LINES      = 0x80,    /* first of four 0x21-byte text lines */
    ENTRY_ID_A       = 0x104,
    ENTRY_ID_B       = 0x108,
    T110_SUBKIND     = 0x01,    /* Table110 record: entry type under kind 2 (1 = player, 2 = story) */
    T110_PLAYER      = 0x02,    /* s8 player index (names the entry's player) */
    T110_TEAM        = 0x03,    /* owner / team byte */
    T110_NAME        = 0x04,    /* deck name text */
    T110_TEXT        = 0x18,    /* second text line */
    T110_MARK        = 0x31,    /* s8 mark flag */
    T110_VALUE       = 0x32,    /* s8 value (shown plus one) */
    T110_DECK        = 0x38,    /* s16 deck / name id */
    DECKEDIT_STATE   = 0x5A10,  /* s8 per slot (stride 2): deck-edit state */
    DECKEDIT_NOTE    = 0x5A11,  /* s8 per slot (stride 2): ready note / restriction */
};
#define ENTRY_SLOTS    G_ENTRY_ROW_TABLE   /* entry slot table */
#define ENTRY_PLAYER_NAMES G_ENTRY_PLAYER_NAMES   /* u32[4]: player name strings */
/* BattlePrep fields (named in readability round 3). */
enum {
    ENTRY_LINE1 = 0xA1,   /* second 0x21-byte text line of the entry slot */
    ENTRY_LINE2 = 0xC2,   /* third 0x21-byte text line of the entry slot */
    ENTRY_LINE3 = 0xE3,   /* fourth 0x21-byte text line of the entry slot */
};

/* PSO3_BattlePrep_BuildSlotText (8028A7BC, 289 instructions). r3 entry slot.
 * Clear the slot's four 0x21-byte text lines (0x804F19E0 + slot*0x110 + 0x80..) and its two ids
 * (+0x104/+0x108 = -1), then fill them by the slot record (Table110) kind: 1 = another player's
 * entry (player name from 0x8047EFE0, deck name, text 0x10); 0, or 1 for the local player = the
 * deck-edit state ("%s%s" of r13-0x4264 and the state text, plus the ready note); 2 = a CPU or
 * story entry (name string, labels, deck name, or the level line "Lv"). */
void port_BattlePrep_BuildSlotText(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    if (g_s8(ctx, G_BATTLEPREP_SLOT_PREFIX_INIT) == 0) {
        g_w8(ctx, G_BATTLEPREP_SLOT_PREFIX_INIT, 1);
        g_w32(ctx, G_BATTLEPREP_SLOT_PREFIX_TEXT, G_STR_BLANK_SLOT_TEXT);
    }
    /* clear the four text lines and the two ids */
    const u32 rec = guest_call(ctx, PSO3_Table110_Get, slot);
    const u32 base = ENTRY_SLOTS + slot * ENTRY_SLOT_SIZE;
    const u32 line0 = base + ENTRY_LINES, line1 = base + ENTRY_LINE1, line2 = base + ENTRY_LINE2, line3 = base + ENTRY_LINE3;
    guest_call(ctx, SDK_memset, line0, 0, 0x84);
    g_w32(ctx, base + ENTRY_ID_A, 0xFFFFFFFFu);
    g_w32(ctx, base + ENTRY_ID_B, 0xFFFFFFFFu);
    const s32 kind = g_s8(ctx, guest_call(ctx, PSO3_Table110_Get, slot));
    /* kind 1: another player's entry (name, deck name, text 0x10); kind 0, or the local player: the deck-edit state */
    int deck_state = kind == 0;
    if (kind == 1) {
        const s32 local = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
        const s32 owner = g_s8(ctx, rec + T110_TEAM);
        if (owner == local) {
            deck_state = 1;
        } else {
            guest_call(ctx, STRNCPY_P14, line0, g_u32(ctx, ENTRY_PLAYER_NAMES + (u32)owner * 4), 0x20);
            guest_call(ctx, STRNCPY_P14, line1, rec + T110_NAME, 0x20);
            const u32 text = guest_call(ctx, RULE_TEXT_P14, 0x10);
            guest_call(ctx, STRNCPY_P14, line2, text, 0x20);
        }
    }
    if (deck_state) {
        const u32 edit = guest_call(ctx, PSO3_GetGlobal4150);
        if (!edit || !guest_call(ctx, PSO3_TCDeckEdit_Get5A44)) {                     /* PSO3_TCDeckEdit_Get5A44 (r3 = edit) */
            const u32 text = guest_call(ctx, RULE_TEXT_P14, 0x1C);
            clear_cr1eq107(ctx);
            guest_call(ctx, SNPRINTF_P14, line1, 0x20, G_STR_PCT_S_PCT_S, g_u32(ctx, G_BATTLEPREP_SLOT_PREFIX_TEXT), text);
        } else {
            u32 id;
            switch (g_s8(ctx, edit + slot * 2 + DECKEDIT_STATE)) {
            case -1: id = 0x1E; break;
            case 0: id = 0x20; break;
            case 1: id = 0x22; break;
            case 2: id = 0x1D; break;
            case 3: id = 0x1F; break;
            default: id = 0x23; break;
            }
            const u32 state = guest_call(ctx, RULE_TEXT_P14, id);
            u32 note = 0;
            switch (g_s8(ctx, edit + slot * 2 + DECKEDIT_NOTE)) {
            case -1: note = g_u32(ctx, G_DECKSLOT_BLANK_TEXT); break;
            case 0: note = guest_call(ctx, RULE_TEXT_P14, 0x24); break;
            case 1: note = guest_call(ctx, RULE_TEXT_P14, 0x25); break;
            default: break;
            }
            clear_cr1eq107(ctx);
            guest_call(ctx, SNPRINTF_P14, line1, 0x20, G_STR_PCT_S_PCT_S, g_u32(ctx, G_BATTLEPREP_SLOT_PREFIX_TEXT), state);
            clear_cr1eq107(ctx);
            guest_call(ctx, SNPRINTF_P14, line2, 0x20, G_U32_25730000_37A0, note);
        }
    /* kind 2: a CPU or story entry: name, labels, deck name or the level line */
    } else if (kind == 2) {
        guest_call(ctx, SDK_memset, sp + 0x10, 0, 8);
        const s32 mark = g_s8(ctx, rec + T110_MARK);
        if (mark == 1) guest_call(ctx, STRNCPY_P14, sp + 0x10, g_u32(ctx, G_DECKSLOT_MARK_TEXT_D), 7);
        else if (mark == 0) guest_call(ctx, STRNCPY_P14, sp + 0x10, g_u32(ctx, G_DECKSLOT_MARK_TEXT_H), 7);
        const s32 type = g_s8(ctx, rec + T110_SUBKIND);
        if (type == 2) {
            const u32 who = guest_call(ctx, PSO3_NameString_Get, 4, (u32)g_s16(ctx, rec + T110_DECK));
            if (who) {
                const u32 label = guest_call(ctx, RULE_TEXT_P14, 0x1D);
                clear_cr1eq107(ctx);
                guest_call(ctx, SNPRINTF_P14, line0, 0x20, G_STR_PCT_S_37A4, label);
                const u32 tag = g_s8(ctx, rec + T110_MARK) != 0 ? G_U32_09433800_37AC : G_U32_09433900;
                clear_cr1eq107(ctx);
                guest_call(ctx, SNPRINTF_P14, line1, 0x20, G_STR_PCT_S_PCT_S_TAB_C7, tag, who);
                guest_call(ctx, STRNCPY_P14, line2, rec + T110_TEXT, 0x20);
            }
        } else if (type == 1) {
            if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) {
                guest_call(ctx, STRNCPY_P14, line0, g_u32(ctx, ENTRY_PLAYER_NAMES + (u32)g_s8(ctx, rec + T110_PLAYER) * 4), 0x20);
                guest_call(ctx, STRNCPY_P14, line1, rec + T110_NAME, 0x20);
                if (!guest_call(ctx, PSO3_Battle_IsFlag4404Set) || g_u8(ctx, rec + T110_TEAM) != 4)
                    guest_call(ctx, STRNCPY_P14, line2, rec + T110_TEXT, 0x20);
            } else {
                guest_call(ctx, PSO3_Number_ToDigitWords, (u32)(g_s8(ctx, rec + T110_VALUE) + 1), sp + 8, 1, 1);
                guest_call(ctx, STRNCPY_P14, line0, g_u32(ctx, ENTRY_PLAYER_NAMES + (u32)g_s8(ctx, rec + T110_PLAYER) * 4), 0x20);
                guest_call(ctx, STRNCPY_P14, line1, rec + T110_NAME, 0x20);
                guest_call(ctx, STRNCPY_P14, line2, rec + T110_TEXT, 0x20);
                const u32 text = guest_call(ctx, RULE_TEXT_P14, 0xF);
                clear_cr1eq107(ctx);
                guest_call(ctx, SNPRINTF_P14, line3, 0x20, G_STR_PCT_S_PCT_D, text, (u32)(g_s8(ctx, rec + T110_VALUE) + 1));
            }
        }
    }
    port_frame_leave(ctx, 0x40);
    #undef RULE_TEXT_P14
    #undef SNPRINTF_P14
    #undef STRNCPY_P14
}

/* talking NPC kinds: 0x3E9..0x3EB, 0x41A..0x41B and 0x41F */
static int talker_kind_p14(s32 kind) {
    return (kind >= 0x3E9 && kind < 0x3EC) || (kind >= 0x41A && kind < 0x41C) || kind == 0x41F;
}

/* start a talk packet: init, the partner's id (+0x2A8 u16 +0x1C) at +2 and its position at +0xC */
static void talk_packet_p14(CPUState* ctx, u32 npc, u32 packet) {
    guest_call(ctx, PSO3_TObjNpcBase_InitTalkPacket, packet);
    const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, g_u32(ctx, npc + NPC_PARTNER));
    g_w16(ctx, packet + 2, id);
    guest_call(ctx, FN7_VEC3_COPY, packet + 0xC, g_u32(ctx, npc + NPC_PARTNER) + NPC_POS);
}

/* start the NPC's quest thread on the script context in thread_var (r13 word) */
static void start_quest_p14(CPUState* ctx, u32 npc, u32 thread_var) {
    u32 thread = guest_call(ctx, FN7_HEAP_ALLOC, 0x194);
    if (thread) thread = guest_call(ctx, PSO3_TQuestThread_Ctor, thread, g_u32(ctx, thread_var), g_u32(ctx, npc + NPC_SCRIPT));
    g_w32(ctx, npc + NPC_THREAD, thread);
}

/* talk fields of TObjNpcBase (NPC_PHASE is the talk sub-state here) */
enum {
    NPC_TALK_TURN = 0, NPC_TALK_OPEN = 1, NPC_TALK_WAIT = 2, NPC_TALK_END = 3,
};
#define NPC_UNITS_PER_RAD G_NPC_UNITS_PER_RAD   /* f64 10430.38 (32768/pi) */
#define NPC_QUEST_SCRIPT  G_QUEST_FILE_MODE_RUN   /* script context for kinds 100..999 */
#define NPC_SHARED_SCRIPT G_QUEST_FILE_MODE_LOAD   /* script context for kinds from 1000 */
/* TObjFieldBase fields (named in readability round 3). */
enum {
    OBJ_POSITION = 0x38,   /* float[3] position of the partner player object */
};

/* PSO3_TObjNpcBase_StateTalk (800A5CDC, 288 instructions). r3 NPC.
 * Unless the local player (r13-0x5BB8) talks to it (+0x94) with a partner (+0x2A8) and a script
 * (+0x3A8 > 0), go to state 3. Talk sub-state +0x328: 0 = turn toward the partner (talker kinds
 * face at once, others turn by S16_StepToward until within +0x350 [8]) and send the talk packet;
 * 1 = open the talk window (kind -> NpcTalk 7/9/8/0x11/0x12/0x13) and start the quest thread
 * (r13-0x5490 for kinds 100..999, r13-0x548C from 1000); 2 = when the thread ended, close the
 * window / reset the camera and release the player; 3 = clear the talk state. Then run collisions. */
void port_TObjNpcBase_StateTalk(CPUState* ctx) {
    const u32 npc = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    if (!((s32)g_u16(ctx, npc + NPC_TALK_PLAYER) == g_s32(ctx, G_GAME_HUD_SEAT) && g_u32(ctx, npc + NPC_PARTNER) != 0 &&
          g_s32(ctx, npc + NPC_SCRIPT) > 0))
        g_w16(ctx, npc + NPC_PHASE, NPC_TALK_END);
    /* talk sub-state: turn toward the partner, open the talk window and quest thread, wait for the thread, clear */
    switch (g_s16(ctx, npc + NPC_PHASE)) {
    case NPC_TALK_TURN: {
        guest_call(ctx, FN7_VEC3_COPY, sp + 8, g_u32(ctx, npc + NPC_PARTNER) + OBJ_POSITION);
        guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + 8, npc + NPC_POS);
        set_fpr(ctx, 1, g_f32(ctx, sp + 8));
        set_fpr(ctx, 2, g_f32(ctx, sp + 0x10));
        guest_call(ctx, PSO3_atan2f_8001594C);                                     /* PSO3_atan2f -> f1 */
        const s32 kind = g_s32(ctx, npc + NPC_KIND);
        set_fpr_ps0(ctx, 0, read_f64(ctx, NPC_UNITS_PER_RAD) * ctx->fpr[1]);
        const u32 face = fctiwz_store107(ctx, 0, ctx->fpr[0], sp + 0x48);
        if (talker_kind_p14(kind)) {
            g_w16(ctx, npc + NPC_PHASE, NPC_TALK_OPEN);
            guest_call(ctx, virtual_method(ctx, npc, NPC_VF_SET_WALKING), npc, 0);
            talk_packet_p14(ctx, npc, sp + 0x2C);
            const u32 turn = face + 0x10000;
            g_w16(ctx, sp + 0x32, turn - 0x8000);
            guest_call(ctx, PSO3_TObjNpcBase_SendTalkPacket, sp + 0x2C, turn);
        } else {
            const s32 diff = (s32)guest_call(ctx, PSO3_S16_AbsDiff, g_u32(ctx, npc + NPC_FACING), face);
            const s32 step_max = g_s32(ctx, g_u32(ctx, npc + NPC_PARAMS) + 8);   /* the original keeps it in r5 */
            if (diff < step_max) {
                g_w16(ctx, npc + NPC_PHASE, NPC_TALK_OPEN);
                g_w32(ctx, npc + NPC_FACING, face);
                guest_call(ctx, virtual_method(ctx, npc, NPC_VF_SET_WALKING), npc, 0);
                talk_packet_p14(ctx, npc, sp + 0x14);
                const u32 turn = g_u32(ctx, npc + NPC_FACING) + 0x10000;
                g_w16(ctx, sp + 0x1A, turn - 0x8000);
                guest_call(ctx, PSO3_TObjNpcBase_SendTalkPacket, sp + 0x14, turn);
            } else {
                /* PSO3_S16_StepToward(cur, target, r5 = the largest step): the original passes the turn threshold it
                 * loaded for the compare above (800A5E30 lwz r5, 8(r4)). Without it r5 was whatever the previous call
                 * left there, and the NPC could stop turning short of its target - it never reached the talk window
                 * (2026-11-24, play_1124_052739.q1). */
                const u32 step = guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, npc + NPC_FACING), face, (u32)step_max);
                g_w32(ctx, npc + NPC_FACING, step);
            }
        }
        break;
    }
    case NPC_TALK_OPEN: {
        g_w16(ctx, npc + NPC_PHASE, NPC_TALK_WAIT);
        if (!guest_call(ctx, PSO3_Mode_StubbedModeFlag)) {
            u32 talk = 0;
            switch (g_s32(ctx, npc + NPC_KIND)) {
            case 0x3E9: talk = 7; break;
            case 0x3EA: talk = 9; break;
            case 0x3EB: talk = 8; break;
            case 0x41A: talk = 0x11; break;
            case 0x41B: talk = 0x12; break;
            case 0x41F: talk = 0x13; break;
            default: break;
            }
            if (talk) {
                const u32 window = guest_call(ctx, PSO3_NpcTalk_New, talk);
                g_w32(ctx, npc + NPC_TALK_WINDOW, window);
                guest_call(ctx, PSO3_TObjPlayer_SetFlagForSlotAndNotify);                             /* PSO3_TObjPlayer_SetFlagForSlotAndNotify (r3 = window) */
            } else {
                guest_call(ctx, PSO3_Collision_ProbeProjectedPointAlt);
            }
        }
        const s32 kind = g_s32(ctx, npc + NPC_KIND);
        const u32 script = g_u32(ctx, NPC_QUEST_SCRIPT);
        if (kind >= 0x64 && kind < 0x3E8 && script && guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, script)) {
            start_quest_p14(ctx, npc, NPC_QUEST_SCRIPT);
        } else if (g_s32(ctx, npc + NPC_KIND) >= 0x3E8) {
            const u32 shared = g_u32(ctx, NPC_SHARED_SCRIPT);
            if (shared && guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, shared)) start_quest_p14(ctx, npc, NPC_SHARED_SCRIPT);
        }
        break;
    }
    case NPC_TALK_WAIT: {
        const u32 thread = g_u32(ctx, npc + NPC_THREAD);
        int ended;
        if (thread && !guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, thread)) ended = 1;
        else ended = g_u32(ctx, npc + NPC_THREAD) == 0;
        if (!ended) break;
        g_w16(ctx, npc + NPC_PHASE, NPC_TALK_END);
        g_w32(ctx, npc + NPC_REST_TIMER, 0);
        if (talker_kind_p14(g_s32(ctx, npc + NPC_KIND))) {
            guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk12, 3);                              /* PSO3_TObjPlayer_GetBySlot_Thunk12 (r3 = 3 left over) */
            const u32 window = g_u32(ctx, npc + NPC_TALK_WINDOW);
            if (window) {
                guest_call(ctx, FN7_MARK_DELETE, window);
                g_w32(ctx, npc + NPC_TALK_WINDOW, 0);
            }
        } else {
            guest_call(ctx, PSO3_Camera_ResetIfMode0, 3);                              /* PSO3_Camera_ResetIfMode0 (r3 = 3 left over) */
        }
        const u32 partner = g_u32(ctx, npc + NPC_PARTNER);
        if (partner) {
            const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, partner) & 0xFFFFu;
            const s32 me = g_s32(ctx, G_GAME_HUD_SEAT);
            if (me == (s32)id) {
                const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, (u32)me);
                if (player && guest_call(ctx, PSO3_TObj_TestFlag334Bit1, player))
                    guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk3, player);
            }
        }
        break;
    }
    case NPC_TALK_END: {
        const u32 battle = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, g_u16(ctx, npc + NPC_TALK_PLAYER));
        if (battle) guest_call(ctx, PSO3_Object_Clear0Bit0, battle);
        g_w16(ctx, npc + NPC_STATE, 0);
        g_w16(ctx, npc + NPC_PHASE, NPC_TALK_TURN);
        g_w16(ctx, npc + NPC_TARGET_SLOT, 0xFFFF);
        g_w16(ctx, npc + NPC_TALK_PLAYER, 0xFFFF);
        g_w32(ctx, npc + NPC_PARTNER, 0);
        g_w32(ctx, npc + NPC_THREAD, 0);
        break;
    }
    default:
        break;
    }
    /* collisions run every frame */
    guest_call(ctx, PSO3_TObjEnemy_RunCollisions, npc);
    port_frame_leave(ctx, 0x60);
}
/* ===================================================================================== */
/* Memory-card character save, opponent-record window, Dark Falz boss action flags        */
/* ===================================================================================== */

/* the memory-card slot number the save routine works on (set from PSO3_GetGlobalByte5E38) */
#define MC_SLOT_P15 G_CARD_CHAR_SLOT

/* After a failed memory-card step: drop the network connection when online (PSO3_GetGlobal53CC == 1). */
static void mc_disconnect_p15(CPUState* ctx) {
    if (guest_call(ctx, PSO3_GetGlobal53CC) == 1)
        guest_call(ctx, PSO3_Net_DisconnectIfConnected);
}

/* Free the card file buffer when it was allocated (the original only calls the free when non-null). */
static void mc_free_p15(CPUState* ctx, u32 buffer) {
    if (buffer) guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buffer);
}

/* Retry `step` (FinishAndClose or ReadFile) until it returns 0, drawing a wait frame between tries.
 * When the card disappears (Probe != 1) it disconnects, frees `buffer` (when `free_buffer`) and
 * returns 0; otherwise returns 1. */
static int mc_wait_close_p15(CPUState* ctx, u32 buffer, int free_buffer) {
    while (guest_call(ctx, PSO3_MemCard_FinishAndClose, g_u32(ctx, MC_SLOT_P15)) != 0) {
        if (guest_call(ctx, PSO3_MemCard_Probe, g_u32(ctx, MC_SLOT_P15)) != 1) {
            mc_disconnect_p15(ctx);
            if (free_buffer) mc_free_p15(ctx, buffer);
            return 0;
        }
        guest_call(ctx, PSO3_MemCard_DrawWaitFrame);
        guest_call(ctx, PSO3_Frame_End_800FC81C);
    }
    return 1;
}


/* opponent record window (owner object) */
enum {
    OPREC_WINDOW      = 0x74,    /* -> the menu window */
    OPREC_STATE       = 0xB0,    /* state word, cleared when the window is opened */
    OPREC_MODE        = 0xA8,    /* index into the deck-edit mode table */
    OPREC_RESULTS     = 0xE0,    /* s32[27]: deck check result per record (0 = usable) */
    OPREC_DECK_RESULTS = 0x144,  /* s32[2]: check result of the built-in decks */
    OPREC_FLAGS       = 0xAD0,   /* bit0: story mode 2 with no records */
    OPREC_RECORD_SIZE = 0x84,    /* stride of an opponent record in the battle stats */
    OPREC_NAME        = 0x12E0,  /* record name / card list */
    OPREC_CARDS       = 0x12F4,  /* record cards */
    BUILTIN_DECK_SIZE = 0x70,
};
/* Shared tail of the opponent-record window: cursor 0, scroll bottom from the float pair 0x8041E200
 * (lfsu leaves r4 = 0x8041E200), layout, flags 0x200 / 0x1000, and clear the state word +0xB0. */
static void oprec_finish_p15(CPUState* ctx, u32 self) {
    guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, g_u32(ctx, self + OPREC_WINDOW), 0);
    set_fpr(ctx, 1, g_f32(ctx, G_TWINDOW_SCROLL_BOTTOM_POS));
    set_fpr(ctx, 2, g_f32(ctx, G_TWINDOW_SCROLL_BOTTOM_Y));
    guest_call(ctx, PSO3_TWindow_SetScrollBottom, g_u32(ctx, self + OPREC_WINDOW), G_TWINDOW_SCROLL_BOTTOM_POS);
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, g_u32(ctx, self + OPREC_WINDOW));
    guest_call(ctx, PSO3_Object_Set74Bit200, g_u32(ctx, self + OPREC_WINDOW));
    guest_call(ctx, PSO3_Object_Set74Bit1000, g_u32(ctx, self + OPREC_WINDOW));
    g_w32(ctx, self + OPREC_STATE, 0);
}

#define BUILTIN_DECKS     G_USERDECK_TABLE   /* two built-in decks */
#define OPREC_WINDOW_LAYOUT G_OPREC_WINDOW_LAYOUT /* window layout of the record list */
#define DECKEDIT_MODES   G_RULEWIN_SLOT_TABLE    /* s32 deck-edit mode per owner mode */
/* BuiltinDeck fields (named in readability round 3). */
enum {
    BUILTIN_DECK_CARDS = 0xC,   /* card list of the built-in deck (handed to Deck_Validate) */
};

/* PSO3_TWindow_OpponentRecord_Open (8028CFB4, 259 instructions). r3 owner, r4 player context.
 * When the menu window (+0x74) already exists, re-open it (sound, clear its confirm/flag bits).
 * Otherwise build it from the battle stats of r4: each valid opponent record (0x84 bytes from
 * +0x12E0) is checked with Deck_Validate into +0xE0[i] (plus 0x2000 / 0x1000 when the deck-edit
 * restriction byte 0x5A11[mode*2] of r13 global 4150 is 0 / 1 and the record's card check says 1 / 0),
 * listed enabled when the result is 0 and disabled otherwise; then the two built-in decks at
 * 0x8042468C (0x70 bytes each) are validated into +0x144[j] and listed as items 0x19 + j. In story
 * mode 2 with no records, a single disabled entry (rule text 0x8D) is shown and +0xAD0 bit 0 set.
 * Returns 1, or 0 when there are no stats or the window cannot be created. */
void port_TWindow_OpponentRecord_Open(CPUState* ctx) {
    const u32 self = ctx->gpr[3], player = ctx->gpr[4];
    port_frame_enter(ctx, 0x40);
    if (g_u32(ctx, self + OPREC_WINDOW)) {
        guest_call(ctx, PSO3_TWindow_OpenWithSE, g_u32(ctx, self + OPREC_WINDOW));
        guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, g_u32(ctx, self + OPREC_WINDOW));
        guest_call(ctx, PSO3_TWindowMainMenu_Menu_ClearFlag4, g_u32(ctx, self + OPREC_WINDOW));
        guest_call(ctx, PSO3_Object_Clear74Bits678B, g_u32(ctx, self + OPREC_WINDOW));
        guest_call(ctx, PSO3_Object_Clear74Bits567C, g_u32(ctx, self + OPREC_WINDOW));
        ctx->gpr[3] = 1;
        port_frame_leave(ctx, 0x40);
        return;
    }
    /* first open: build the window from the battle stats */
    guest_call(ctx, SDK_memset, self + OPREC_RESULTS, 0, 0x6C);
    g_w32(ctx, self + OPREC_FLAGS, g_u32(ctx, self + OPREC_FLAGS) & ~1u);
    const u32 stats = guest_call(ctx, PSO3_GetBattleStats, player);
    if (!stats) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x40);
        return;
    }
    const s32 count = (s32)guest_call(ctx, PSO3_OpponentRecords_CountValid, stats, 0xFFFFFFFFu);
    if (g_s32(ctx, G_STORY_MODE_WORD_EZ) == 2 && count == 0) {
        const u32 title = guest_call(ctx, PSO3_RuleText_Get, 0x15);
        g_w32(ctx, self + OPREC_WINDOW, guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, OPREC_WINDOW_LAYOUT, 1, title));   /* TWindowMenu_CreateWithScroll_Thunk */
        const u32 text = guest_call(ctx, PSO3_RuleText_Get, 0x8D);
        guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + OPREC_WINDOW), text, 4, 0);
        oprec_finish_p15(ctx, self);
        g_w32(ctx, self + OPREC_FLAGS, g_u32(ctx, self + OPREC_FLAGS) | 1);
        ctx->gpr[3] = 1;
        port_frame_leave(ctx, 0x40);
        return;
    }

    /* deck-edit restriction for this mode: -1 none, 0 / 1 restricted kinds */
    const s32 mode = g_s32(ctx, DECKEDIT_MODES + g_u32(ctx, self + OPREC_MODE) * 4);
    s32 restrict_kind = -1;
    const u32 global = guest_call(ctx, PSO3_GetGlobal4150, DECKEDIT_MODES);         /* PSO3_GetGlobal4150 (r3 = table address left over) */
    if (mode != -1 && global && guest_call(ctx, PSO3_TCDeckEdit_Get5A44) != 0)
        restrict_kind = g_s8(ctx, global + (u32)mode * 2 + DECKEDIT_NOTE);

    /* check every valid opponent record against the entered decks */
    s32 usable = 0;
    for (s32 i = 0; i < count; i++) {
        const u32 record = stats + (u32)i * OPREC_RECORD_SIZE, list = record + OPREC_NAME, field = self + OPREC_RESULTS + (u32)i * 4;
        const u32 cards = guest_call(ctx, PSO3_List_CountValidCards, list);
        g_w32(ctx, field, guest_call(ctx, PSO3_Deck_Validate, player, 0, record + OPREC_CARDS, cards, 0, 0, 0));
        const s32 check = (s32)guest_call(ctx, PSO3_CardTable_GetRecordByIdViaThunk4, list);
        if (restrict_kind == 0 && check == 1) g_w32(ctx, field, g_u32(ctx, field) | 0x2000);
        if (restrict_kind == 1 && check == 0) g_w32(ctx, field, g_u32(ctx, field) | 0x1000);
        if (g_u32(ctx, field) == 0) usable++;
    }
    /* no usable record: two extra rows unless in mode 2 */
    const s32 extra = (usable == 0 && g_s32(ctx, G_STORY_MODE_WORD_EZ) != 2) ? 2 : 0;
    const u32 title = guest_call(ctx, PSO3_RuleText_Get, 0x15);
    g_w32(ctx, self + OPREC_WINDOW, guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, OPREC_WINDOW_LAYOUT, (u32)(count + extra), title));
    if (!g_u32(ctx, self + OPREC_WINDOW)) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x40);
        return;
    }
    for (s32 i = 0; i < count; i++) {
        const u32 name = stats + OPREC_NAME + (u32)i * OPREC_RECORD_SIZE;
        if (g_u32(ctx, self + OPREC_RESULTS + (u32)i * 4) == 0)
            guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + OPREC_WINDOW), name, 4, (u32)i);
        else
            guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + OPREC_WINDOW), name, 4, (u32)i);
    }

    /* the two built-in decks */
    for (u32 j = 0; j < 2; j++) {
        const u32 deck = BUILTIN_DECKS + j * BUILTIN_DECK_SIZE;
        u32 result = guest_call(ctx, PSO3_Deck_Validate_Thunk, player, 0, deck + BUILTIN_DECK_CARDS, g_u32(ctx, deck + 8), 0, 0)
                     & 0xFFFFFB7Fu;
        if (result & 0x3000) continue;
        const s32 kind = g_s32(ctx, deck + 4);
        if (restrict_kind == 0 && kind == 1) result |= 0x2000;
        if (restrict_kind == 1 && kind == 0) result |= 0x1000;
        g_w32(ctx, self + OPREC_DECK_RESULTS + j * 4, result);
        const u32 name = guest_call(ctx, PSO3_Text_GetGroup34Safe, g_u32(ctx, deck));
        if (result == 0)
            guest_call(ctx, PSO3_TWindow_AddItemImpl, g_u32(ctx, self + OPREC_WINDOW), name, 4, j + 0x19, 0xFFFFFF00u);
        else
            guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + OPREC_WINDOW), name, 4, j + 0x19);
    }
    oprec_finish_p15(ctx, self);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x40);
}

/* One-time initialised sound parameter (guard byte at r13+guard, value word at r13+guard-4), then
 * PSO3_TCFigureCreatureBase_PlaySeAtPos(figure, se, value). */
static void dboss_se_p15(CPUState* ctx, u32 figure, s32 guard, u32 init, u32 se) {
    if (g_s8(ctx, SMALL_DATA(guard)) == 0) {
        g_w32(ctx, SMALL_DATA(guard - 4), init);
        g_w8(ctx, SMALL_DATA(guard), 1);
    }
    guest_call(ctx, PSO3_TCFigureCreatureBase_PlaySeAtPos, figure, se, g_u32(ctx, SMALL_DATA(guard - 4)));
}

/* Camera-focus object from the boss model (r13-0x3D4C): aux/entry `entry`, motion `motion`. */
static void dboss_focus_p15(CPUState* ctx, u32 figure, u32 entry, u32 motion) {
    const u32 aux = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_SD_DBOSS_MODEL), entry);
    const u32 model = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_SD_DBOSS_MODEL), entry);
    const u32 anim = guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, G_SD_DBOSS_MODEL), motion);
    const u32 object = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x58);
    if (object) guest_call(ctx, PSO3_TCFigureCamFocus_Ctor, object, figure, 0xFFFFFFFFu, aux, model, anim);
}

/* Dark Falz boss figure */
enum {
    DBOSS_TIMING_A = 0x206,   /* u16 effect timing */
    DBOSS_TIMING_LEAD = 0x208, /* u16 lead-in (timing A - 8, at least 1) */
    DBOSS_TIMING_B = 0x20A,   /* u16 effect timing */
    DBOSS_CARD_2A9 = 0x2A9, DBOSS_CARD_2BA = 0x2BA,   /* cards that select the longer motion 4 */
};
/* PSO3_TCFigureDBoss_OnActionFlags (802E0EA0, 259 instructions). r3 boss figure, r4 action flags.
 * Pick the motion for the flags (1 -> 0, 2/8 -> 1, 4 -> 1, 0x20 -> 2, 0x10/0x400 -> 3 or 4, 0x40 -> 6;
 * later flags win) and start the matching effects: 0x10 sets the timing pair +0x206/+0x20A (0x1C/0x55,
 * or 0x49/0x73 when the owner holds card 0x2A9 or 0x2BA, also forced when the card's motion frame is in
 * clip, with two move effects), then a sound and move effect for motion 4 or 3; 0x400 plays a sound and
 * resets the timing (+0x208 = max(1, +0x206 - 8)); 0x20 plays a sound; 0x40 plays a sound, a camera
 * focus and two focus objects plus two effect objects 0x40049413/14. Sets the motion when one was
 * chosen. Returns 0. */
void port_TCFigureDBoss_OnActionFlags(CPUState* ctx) {
    const u32 figure = ctx->gpr[3], flags = ctx->gpr[4];
    port_frame_enter(ctx, 0x20);
    s32 motion = -1;
    if (flags & 1) motion = 0;
    if (flags & 2) motion = 1;
    if (flags & 8) motion = 1;
    /* 0x10: attack timing pair (longer for the cards 0x2A9 / 0x2BA or a motion frame in clip), sound and move effects */
    if (flags & 0x10) {
        g_w16(ctx, figure + DBOSS_TIMING_A, 0x1C);
        motion = 3;
        g_w16(ctx, figure + DBOSS_TIMING_B, 0x55);
        if (guest_call(ctx, PSO3_TCFigureCreatureBase_OwnerHasCardInHand, figure, DBOSS_CARD_2A9) != 0
            || guest_call(ctx, PSO3_TCFigureCreatureBase_OwnerHasCardInHand, figure, DBOSS_CARD_2BA) != 0) {
            g_w16(ctx, figure + DBOSS_TIMING_B, 0x73);
            motion = 4;
            g_w16(ctx, figure + DBOSS_TIMING_A, 0x49);
        }
        const u32 slot = guest_call(ctx, FN7_SLOT_OBJ, figure, 0xFFFFFFFFu);
        const u32 data = guest_call(ctx, FN7_SLOT_SUB, slot);
        if (guest_call(ctx, PSO3_Motion_IsFrameInClip_802CF610, (u32)(s32)g_s16(ctx, data + 6)) != 0) {
            g_w16(ctx, figure + DBOSS_TIMING_A, 0x49);
            motion = 4;
            u32 t = g_u16(ctx, figure + DBOSS_TIMING_A);
            guest_call(ctx, PSO3_TCFigureCreatureBase_MoveEffectTask_New, figure, 0xF0, t, t + 0x1D, 0x80483CE4u, 0xFFFFFFFFu, 0x80483CF0u, 1);    /* MoveEffectTask_New */
            t = g_u16(ctx, figure + DBOSS_TIMING_A);
            guest_call(ctx, PSO3_TCFigureCreatureBase_MoveEffectTask_New, figure, 0x109, t, t + 0x1D, 0x80483CE4u, 0xFFFFFFFFu, 0x80483CF0u, 1);
        }
        if (motion == 4) {
            dboss_se_p15(ctx, figure, -0x3D34, 0x1D, 0x4004940Bu);
            guest_call(ctx, PSO3_TCFigureCreatureBase_MoveEffectTask_New, figure, 0x93, 0x0F, 0x2D, 0, 1, 0, 1);
        } else if (motion < 4 && motion >= 3) {
            dboss_se_p15(ctx, figure, -0x3D2C, 3, 0x4004940Au);
            guest_call(ctx, PSO3_TCFigureCreatureBase_MoveEffectTask_New, figure, 0xF3, 0, 0x23, 0, 0xFFFFFFFFu, 0, 1);
        }
    }
    /* 0x400: sound and reset timing */
    if (flags & 0x400) {
        dboss_se_p15(ctx, figure, -0x3D24, 3, 0x4004940Au);
        g_w16(ctx, figure + DBOSS_TIMING_A, 0x1C);
        g_w16(ctx, figure + DBOSS_TIMING_B, 0x55);
        s32 lead = (s32)g_u16(ctx, figure + DBOSS_TIMING_A) - 8;
        if (lead < 1) lead = 1;
        g_w16(ctx, figure + DBOSS_TIMING_LEAD, (u32)lead);
        motion = 3;
    }
    if (flags & 4) motion = 1;
    /* 0x20: sound; 0x40: sound, camera focus and effect objects */
    if (flags & 0x20) {
        dboss_se_p15(ctx, figure, -0x3D1C, 2, 0x4004940Du);
        motion = 2;
    }
    if (flags & 0x40) {
        dboss_se_p15(ctx, figure, -0x3D14, 0, 0x40049409u);
        motion = 6;
        guest_call(ctx, PSO3_TCFigureCamFocus_Create, figure, 4, 0, 0, 0);
        dboss_focus_p15(ctx, figure, 1, 3);
        dboss_focus_p15(ctx, figure, 3, 4);
        if (g_s8(ctx, G_DBOSS_ACTION_PARAM_INIT_FLAG) == 0) {
            g_w32(ctx, G_DBOSS_ACTION_PARAM_EA, 0xEA);
            g_w8(ctx, G_DBOSS_ACTION_PARAM_INIT_FLAG, 1);
        }
        guest_call(ctx, PSO3_Object_CreateWithVec3WithAlloc_802D16B0, 0x40049413u, g_u32(ctx, G_DBOSS_ACTION_PARAM_EA), 0);
        guest_call(ctx, PSO3_Object_CreateWithVec3WithAlloc_802D16B0, 0x40049414u, g_u32(ctx, G_DBOSS_ACTION_PARAM_EA), 0);
    }
    if (motion >= 0) guest_call(ctx, PSO3_TObjMotion_Set16_B8, figure, (u32)motion);
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x20);
}
