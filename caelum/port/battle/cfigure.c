/* p1a.c - readable ports of the battle-client figure ("CFigure", the 3D character model on the board) event
 * handlers (priority 1 of the builder plan: these differ between the PAL and the USA/Japan discs).
 *
 *   0x8020CB14  PSO3_CFigure_OnBattleEvent          - the per-frame reaction of a figure to a battle event
 *   0x8020A500  PSO3_CFigure_OnBattleEventPhase56   - the attack / defense phase part (event kinds 5 and 6)
 *
 * Both run once per frame of an event's animation: `tick` counts the frames since the event started, and most
 * of the work is "at frame N push a move-path command / spawn a damage number / raise a speech line".
 * All callees go through guest_call in the original's order (see port.h for the rules of a port). The
 * callee-saved registers the originals spill (stmw) are written by the port wrapper; the f31 save of the
 * phase-5/6 handler is written here (port_save_fpr) and f31 is given back as its epilogue does.
 *
 * Figure objects keep their vtable at +0x18. */
#include "port.h"

/* ---- small-data / constant-pool words (r13 = 0x80581F20, r2 = 0x80587340) ---- */
static const u32 K_FigureEventTimeStamp = G_FIGURE_EVENT_TIME_STAMP;  /* r13-0x6DC8: u32 copied to figure +0x124 on a hit reaction */
static const u32 K_DefenseExtraFrames   = G_DEFENSE_EXTRA_FRAMES;  /* r13-0x6DB4: s32 frames added to the defense window */
static const u32 K_RumbleKillA          = G_RUMBLE_KILL_A;  /* r13-0x6DC4: s32 rumble parameter (figure destroyed) */
static const u32 K_RumbleKillB          = G_RUMBLE_KILL_B;  /* r13-0x6DC0 */
static const u32 K_RumbleHitA           = G_RUMBLE_HIT_A;  /* r13-0x6DBC: s32 rumble parameter (figure damaged) */
static const u32 K_RumbleHitB           = G_RUMBLE_HIT_B;  /* r13-0x6DB8 */
static const u32 K_F_One                = G_F_ONE;  /* r2-0x43FC: f32 scale constant (move / height scale) */
static const u32 K_F_Alt                = G_F_ALT;  /* r2-0x43E4: f32 the assist variant of the scale */
static const u32 K_F_OffsetXY           = G_F_OFFSET_XY;  /* r2-0x441C: f32 the start offset of the knock-back vector */
static const u32 K_BattleSettings       = G_GAME_TURN_SE_MODE;  /* battle settings record; s8 at +6 = effect level */
static const u32 K_MAGIC                = 0x43300000u;  /* the high word of the int -> double bias trick */

/* ---- callees ---- */
static const u32 K_Vec3_Copy                  = PSO3_Vec3_Copy_8000EF4C;
static const u32 K_Particle_Create            = PSO3_Particle_Create_800348C4;
static const u32 K_CardSlot_GetSubD8          = PSO3_CardSlot_GetSubD8_80144FA0;
static const u32 K_Rumble_QueueEvent13        = PSO3_Rumble_QueueEvent13_8014DF08;
static const u32 K_TObject_CallVf12           = PSO3_TObject_CallVf12_801DD254;
static const u32 K_Obj_GetWord0               = PSO3_Obj_GetWord0_801DEA04;
static const u32 K_Obj_OrFlags14              = PSO3_Obj_OrFlags14;
static const u32 K_CardSlotState_Init         = PSO3_CardSlotState_Init_801DEAC0;
static const u32 K_Obj_Get140                 = PSO3_Obj_Get140;
static const u32 K_TeamMask_ToIndex_Thunk     = PSO3_TeamMask_ToIndex_Thunk;
static const u32 K_Battle_GetCardRecordForPlayer = PSO3_Battle_GetCardRecordForPlayer_801E97F0;
static const u32 K_Card_CheckHighNibble       = PSO3_Card_CheckHighNibble;
static const u32 K_CardRef_ToCardId           = PSO3_CardRef_ToCardId_801E9C00;
static const u32 K_Battle_PlayerQueryIfPresent = PSO3_Battle_PlayerQueryIfPresent_801EB364;
static const u32 K_CardSlotState_Copy         = PSO3_CardSlotState_Copy_801EDB50;
static const u32 K_Object_GetAtC              = PSO3_Object_GetAtC;
static const u32 K_Object_Get0Plus1           = PSO3_Object_Get0Plus1;
static const u32 K_Object_ProcessA            = PSO3_Object_ProcessA;
static const u32 K_TCFrameItem_Get_20         = PSO3_TCFrameItem_Get_20_80201DA0;
static const u32 K_Fig_Sub_DtorFree           = PSO3_TCFigureCreatureBase_Sub_DtorFree;
static const u32 K_Fig_EquipVisual_Init       = PSO3_TCFigureCreatureBase_EquipVisual_Init;
static const u32 K_Card_QueryIfNotFlag        = PSO3_Card_QueryIfNotFlag;
static const u32 K_Fig_IsSpecialCreatureCardId = PSO3_TCFigureCreatureBase_IsSpecialCreatureCardId;
static const u32 K_Fig_GetModuleForSlot       = PSO3_TCFigureCreatureBase_GetModuleForSlot;
static const u32 K_Fig_PlaySeAtPos            = PSO3_TCFigureCreatureBase_PlaySeAtPos;
static const u32 K_Fig_SpawnDamageNumbersSplit = PSO3_TCFigureCreatureBase_SpawnDamageNumbersSplit;
static const u32 K_CFigure_GetSpeechSubject   = PSO3_CFigure_GetSpeechSubject;
static const u32 K_CFigure_FindTeammate       = PSO3_CFigure_FindTeammate;
static const u32 K_CFigure_FindEligibleTeammate = PSO3_CFigure_FindEligibleTeammate;
static const u32 K_CFigure_IsOwnPlayerEligible = PSO3_CFigure_IsOwnPlayerEligible;
static const u32 K_CFigure_OnBattleEventPhase56 = PSO3_CFigure_OnBattleEventPhase56;
static const u32 K_Fig_CallVf88ForEquipSlots  = PSO3_TCFigureCreatureBase_CallVf88ForEquipSlots;
static const u32 K_Fig_SyncEquipVisuals       = PSO3_TCFigureCreatureBase_SyncEquipVisuals;
static const u32 K_Fig_GetSlotSubD8           = PSO3_TCFigureCreatureBase_GetSlotSubD8;
static const u32 K_Fig_GetPosAndYaw           = PSO3_TCFigureCreatureBase_GetPosAndYaw;
static const u32 K_Fig_FindAssistEntryForCard = PSO3_TCFigureCreatureBase_FindAssistEntryForCard;
static const u32 K_Fig_FindAssistEntryById    = PSO3_TCFigureCreatureBase_FindAssistEntryById;
static const u32 K_Fig_ResetToGridPosition    = PSO3_TCFigureCreatureBase_ResetToGridPosition;
static const u32 K_Fig_MovePath_GetFirstWalk  = PSO3_TCFigureCreatureBase_MovePath_GetFirstWalk;
static const u32 K_Fig_MovePath_PushPos       = PSO3_TCFigureCreatureBase_MovePath_PushPos;
static const u32 K_Fig_MovePath_PushCmd       = PSO3_TCFigureCreatureBase_MovePath_PushCmd;
static const u32 K_Fig_MovePath_PushGridSteps = PSO3_TCFigureCreatureBase_MovePath_PushGridSteps;
static const u32 K_Fig_GetOwnerCardData       = PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960;
static const u32 K_Fig_GetBattleSlotEntry     = PSO3_TCFigureCreatureBase_GetBattleSlotEntry_802109C8;
static const u32 K_Fig_GetCardSlotObj         = PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC;
static const u32 K_Object_Get18               = PSO3_Object_Get18;
static const u32 K_Object_GetAt66b0           = PSO3_Object_GetAt66b0_80212978;
static const u32 K_TCFigure_Get6930           = PSO3_TCFigure_Get6930_80212988;
static const u32 K_Object_Check38Positive     = PSO3_Object_Check38Positive;
static const u32 K_Object_Check0NonNeg        = PSO3_Object_Check0NonNeg;
static const u32 K_Object_Set2Floats4c54      = PSO3_Object_Set2Floats4c54;
static const u32 K_Object_Get10B              = PSO3_Object_Get10B;
static const u32 K_ActionPool_FindDefenseTargets = PSO3_ActionPool_FindDefenseTargets;
static const u32 K_Battle_ProjectToScreen_Thunk = PSO3_Battle_ProjectToScreen_Thunk;
static const u32 K_CardSlotState_CopyChecked  = PSO3_CardSlotState_CopyChecked;
static const u32 K_Card_FindBlockingForPlayer = PSO3_Card_FindBlockingForPlayer;
static const u32 K_Card_FindBlockingForPlayerAlt = PSO3_Card_FindBlockingForPlayerAlt;
static const u32 K_Card_GetBlockingRecord     = PSO3_Card_GetBlockingRecord;
static const u32 K_Object_Set1cReturn1        = PSO3_Object_Set1cReturn1;
static const u32 K_Object_Get66e8             = PSO3_Object_Get66e8;
static const u32 K_BattleCtx_GetSlotOwner140  = PSO3_BattleCtx_GetSlotOwner140;
static const u32 K_BattleCtx_GetPlayerSlotEntry = PSO3_BattleCtx_GetPlayerSlotEntry_8021C940;
static const u32 K_BattleCtx_ResolveSlotOwner = PSO3_BattleCtx_ResolveSlotOwner;
static const u32 K_CardSlotState_Copy_Thunk   = PSO3_CardSlotState_Copy_Thunk;
static const u32 K_Ctx_GetTeammateSC          = PSO3_Ctx_GetTeammateSC_80272F2C;
static const u32 K_Pathfind_ReachAndCost      = PSO3_Pathfind_ReachAndCost;
static const u32 K_AbilityCtx_GetEffectiveHP  = PSO3_AbilityCtx_GetEffectiveHP_802780A8;
static const u32 K_Card_HasPassThroughEffect  = PSO3_Card_HasPassThroughEffect_80278B78;
static const u32 K_TEff2DScreen_New           = PSO3_TEff2DScreen_New;
static const u32 K_Global_Test3fbc            = PSO3_Global_Test3fbc;
static const u32 K_Global_Test4000            = PSO3_Global_Test4000;
static const u32 K_Fig_SpawnHitParticle       = PSO3_Heap_AllocThunk14;   /* PSO3_Heap_AllocThunk14: allocates a particle at a vec3 */
static const u32 K_Speech_Raise               = PSO3_Speech_Raise;
static const u32 K_Nj_UnitMatrix              = PSO3_Nj_UnitMatrix_80387358;
static const u32 K_Nj_CalcVector              = PSO3_Nj_CalcVector_80387438;
static const u32 K_Nj_RotateY                 = PSO3_Nj_RotateY_80387898;
static const u32 K_Nj_PushMatrix              = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_Nj_PopMatrix               = PSO3_Nj_PopMatrix_80388200;

/* card record (CardTable_GetRecordById) fields, same names as battle/card.c */
enum { CARDREC_RANK = 0x45, CARDREC_RANGE_MODE = 0x8C, CARDREC_CATEGORY = 0x96 };
/* offsets inside the figure particle id table (FIG_PARTICLES) */
enum { PTBL_SPARKLE_A = 0x18, PTBL_SPARKLE_B = 0x1C };

/* ---- the figure object (TCFigureCreatureBase) ---- */
enum {
    FIG_VTABLE      = 0x018,   /* u32 vtable pointer */
    FIG_POS         = 0x038,   /* f32[3] world position */
    FIG_ACTIVE      = 0x100,   /* u32 nonzero = the figure takes part in events */
    FIG_DEF_FRAMES  = 0x120,   /* u32 extra frames of the defense window (0 or 0x20) */
    FIG_HIT_STAMP   = 0x124,   /* u32 last hit-reaction time stamp */
    FIG_ASSIST_TICK = 0x128,   /* s32 assist animation frame counter */
    FIG_PARTICLES   = 0x130,   /* u32 -> particle id table (+0x18 / +0x1C: assist sparkles) */
    FIG_COLOR_MASK  = 0x164,   /* u32 */
    FIG_HEAD_POS    = 0x174,   /* f32[3] head / effect anchor position */
    FIG_YAW_A       = 0x188,   /* u32 yaw (angle units) */
    FIG_YAW_B       = 0x190,   /* u32 yaw copy */
    FIG_TEAM_MASK   = 0x194,   /* s32 facing team mask */
    FIG_FLAGS       = 0x19C,   /* u32 state flags (0x40 = no reaction) */
    FIG_KNOCK_DIST  = 0x1F8,   /* f32 knock-back distance */
    FIG_IDLE_ANIM   = 0x208,   /* u16 idle animation id */
    FIG_ATK_FRAMES  = 0x20A,   /* u16 attack animation length */
    FIG_HEIGHT      = 0x210,   /* u16 model height */
};
/* figure virtual methods (byte offsets into the vtable) */
enum {
    VF_FIND_ATTACK_ANIM = 0x64,         /* (fig, card id) -> anim index or -1 */
    VF_HIT_TARGETS      = 0x54,         /* (fig, owner list, count) */
    VF_FACE_TARGET      = 0x58,         /* (fig, target fig or 0) */
    VF_ASSIST_ON_A      = 0x7C,         /* (fig, event + 0x50) assist card type 0x15 */
    VF_ASSIST_ON_B      = 0x80,         /* (fig, event + 0x50) assist card type 0x17 */
    VF_START_ATTACK     = 0xBC,         /* (fig, action, event, has anim, anim) */
    VF_SET_EQUIP        = 0xC4,         /* (fig, card ref) */
    VF_DAMAGE_REACT     = 0xEC,         /* (fig) */
    VF_IS_HIT_FRAME     = 0xF8,         /* (fig, tick) -> nonzero on the hit frame */
};
/* ---- the battle event record (r5) ---- */
enum {
    EV_KIND        = 0x000,   /* u32 event kind 0..14 */
    EV_EQUIP       = 0x004,   /* card slot state of the attack's equipment */
    EV_SLOT_REF    = 0x00C,   /* s16 the acting card's slot reference */
    EV_TEAM_MASK   = 0x019,   /* u8 the facing team mask */
    EV_OLD_X       = 0x01D,   /* s8 grid x before a move */
    EV_OLD_Y       = 0x01E,   /* s8 grid y before a move */
    EV_SUB         = 0x050,   /* the sub-record handed to the assist methods */
    EV_PLAYER      = 0x050,   /* s8 client / player id */
    EV_SUB_KIND    = 0x052,   /* u8 the sub-event kind (7 = set / equip, 15 = assist) */
    EV_CARD_PLAYER = 0x056,   /* s16 the player of the card record */
    EV_CARD_REF    = 0x058,   /* s16 the card reference */
    EV_NEW_X       = 0x069,   /* s8 grid x after a move */
    EV_NEW_Y       = 0x06A,   /* s8 grid y after a move */
    EV_NEW_DIR     = 0x06B,   /* s8 facing after a move */
    EV_ATK_CARDS   = 0x13A,   /* s16[] the attack's action cards */
    EV_ATK_COUNT   = 0x14C,   /* s32 number of action cards */
};
/* ---- the card slot sub-record (CardSlot_GetSubD8) ---- */
enum {
    SD_PLAYER   = 0x00,   /* s8 player id */
    SD_SET_LOCK = 0x01,   /* s8 nonzero = locked */
    SD_DEAD     = 0x02,   /* s8 nonzero = destroyed */
    SD_TYPE     = 0x04,   /* s16 0 = story character, 1 = item / creature */
    SD_CARD_ID  = 0x06,   /* s16 card id */
    SD_SLOT_REF = 0x08,   /* s16 slot reference (-1 = empty) */
    SD_TEAM     = 0x15,   /* u8 facing team mask */
    SD_GRID_X   = 0x19,   /* s8 grid x */
    SD_GRID_Y   = 0x1A,   /* s8 grid y */
    SD_HP       = 0x1C,   /* s8 HP */
    SD_AP       = 0x1D,   /* s8 attack points */
    SD_TP       = 0x1E,   /* s8 technique points */
    SD_FLAGS    = 0x24,   /* u32 state flags (0x2 = guarding) */
    SD_COND     = 0x28,   /* u32 condition bits */
};

/* ---- helpers ---- */
static u32 sd8(CPUState* ctx, u32 slot) { return guest_call(ctx, K_CardSlot_GetSubD8, slot); }
static u32 own_slot(CPUState* ctx, u32 fig) { return guest_call(ctx, K_Fig_GetCardSlotObj, fig, 0xFFFFFFFFu); }
static u32 vfn(CPUState* ctx, u32 obj, u32 off) { return g_u32(ctx, g_u32(ctx, obj + FIG_VTABLE) + off); }
static u32 sx16(u32 word) { return (u32)(s32)(int16_t)word; }      /* extsh */
static void push_cmd(CPUState* ctx, u32 fig, u32 cmd, u32 arg) {
    guest_call(ctx, K_Fig_MovePath_PushCmd, fig, cmd, arg, 0u);
}
static void push_pos(CPUState* ctx, u32 fig, u32 kind, f32 x, f32 y) {
    ctx->fpr[1] = x; ctx->ps1[1] = x;
    ctx->fpr[2] = y; ctx->ps1[2] = y;
    guest_call(ctx, K_Fig_MovePath_PushPos, fig, kind);
}
/* the signed int -> float trick through the frame: writes 0x43300000 : (v ^ 0x80000000) at `at` */
static f32 magic_s32(CPUState* ctx, u32 at, s32 v) {
    g_w32(ctx, at, K_MAGIC);
    g_w32(ctx, at + 4, (u32)v ^ 0x80000000u);
    return (f32)v;
}
/* the unsigned variant: 0x43300000 : v */
static f32 magic_u32(CPUState* ctx, u32 at, u32 v) {
    g_w32(ctx, at, K_MAGIC);
    g_w32(ctx, at + 4, v);
    return (f32)v;
}
static void w_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x; x.f = v; g_w32(ctx, a, x.u); }
/* fmadds a * c + b, rounded once, as the recompiled instruction does it */
static f32 fmadds(CPUState* ctx, f32 a, f32 c, f32 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)((f64)a * c + b);
    return (f32)r;
}
/* the owner card's "scale" object gets a new float (PSO3_Object_Set2Floats4c54) */
static void set_owner_scale(CPUState* ctx, u32 fig, u32 const_at) {
    const u32 o = guest_call(ctx, K_Fig_GetOwnerCardData, fig);
    const u32 w = guest_call(ctx, K_Obj_GetWord0, o);
    const u32 b = guest_call(ctx, K_Object_Get10B, w);
    const f32 f = g_f32(ctx, const_at);
    ctx->fpr[1] = f; ctx->ps1[1] = f;
    guest_call(ctx, K_Object_Set2Floats4c54, b);
}
static void speech(CPUState* ctx, u32 id_at, u32 line) {
    guest_call(ctx, K_Speech_Raise, sx16(g_u32(ctx, id_at)), line);
}
/* "the item card is set": the figure's own slot item exists and its frame item's vf12 answers nonzero */
static int frame_item_ready(CPUState* ctx, u32 slot) {
    const u32 fi = guest_call(ctx, K_TCFrameItem_Get_20, slot);
    if (fi == 0) return 0;
    return guest_call(ctx, K_TObject_CallVf12, fi, 0xFFFFFFFFu) != 0;
}

/* =====================================================================================================
 * 0x8020CB14  PSO3_CFigure_OnBattleEvent  (661 instructions)
 *
 * The per-frame reaction of a battle figure to a battle event.
 *   r3 = figure, r4 = action object (flags at +0x14), r5 = event record, r6 = tick (frames since start)
 * Returns 1 while the figure is still busy with the event (the caller keeps the event alive), else 0.
 * Kinds 5 and 6 (attack / defense) are handed to PSO3_CFigure_OnBattleEventPhase56. Otherwise by kind:
 *   12  guard pose: on tick 0 a guarding figure pushes the guard command (3, 0x40)
 *    7  hit reaction: guard pose at tick 45, or a "got hit" speech line at tick 5; busy until tick 90
 *   11  push move command 9
 *  2,4  card set: item cards (set / equip effects, a sound, the card-record speech), assist cards (an
 *       assist animation, a 2D screen effect, sparkles) and story-character equip changes
 *    1  move: on tick 0 path-find to the new grid cell and push the walk steps
 * =====================================================================================================*/
/* OnBattleEvent frame slots (sp offsets) */
enum {
    BE_STATE_COPY     = 0x0F4,   /* card slot state copy (0x4C bytes) made on a set event */
    BE_ASSIST_OUT_A   = 0x018,   /* FindAssistEntryForCard out: first value handed to ProjectToScreen */
    BE_ASSIST_OUT_B   = 0x014,   /* out: second value */
    BE_ASSIST_OUT_C   = 0x010,   /* out: third value */
    BE_SPARKLE_POS    = 0x020,   /* f32[3] sparkle position (head anchor, y raised) */
    BE_SPARKLE_Y      = 0x024,   /* its y component */
    BE_SPEECH_ID      = 0x01C,   /* s32 the speaker id GetSpeechSubject writes */
    BE_MAGIC_0        = 0x240,   /* int -> float bias pair (0x43300000 : value) */
    BE_MAGIC_1        = 0x248,   /* second bias pair */
    BE_EQUIP_TMP      = 0x06C,   /* temporary equipment-visual object */
    BE_TARGET_X       = 0x00C,   /* s32 destination grid x */
    BE_TARGET_Y       = 0x008,   /* s32 destination grid y */
    BE_PATH           = 0x02C,   /* the path-find result object */
    BE_PATH_GOAL_X    = 0x034,   /* u8 goal x written into the path request */
    BE_PATH_GOAL_Y    = 0x035,   /* u8 goal y */
    BE_PATH_GOAL_FLAG = 0x036,   /* u8 flag, 0 */
    BE_STEPS          = 0x094,   /* s32[2] per step: grid x, grid y */
    BE_REACH_SCRATCH  = 0x140,   /* scratch handed to Pathfind_ReachAndCost */
};
/* the card slot state also holds the facing after a move */
enum { SD_GRID_DIR = 0x1B };
#define CB14_FRAME 0x280u

void port_CFigure_OnBattleEvent(CPUState* ctx)
{
    const u32 fig = ctx->gpr[3], act = ctx->gpr[4], ev = ctx->gpr[5];
    const s32 tick = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, CB14_FRAME);
    const u32 speech_id = sp + BE_SPEECH_ID;       /* s32 the speaker id GetSpeechSubject writes */
    u32 busy = 0;

    if (g_u32(ctx, fig + FIG_ACTIVE) == 0) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, CB14_FRAME);
        return;
    }
    const u32 kind = g_u32(ctx, ev + EV_KIND);
    if (kind == 6 || kind == 5) {
        ctx->gpr[3] = guest_call(ctx, K_CFigure_OnBattleEventPhase56, fig, act, ev, (u32)tick);
        port_frame_leave(ctx, CB14_FRAME);
        return;
    }
    const s32 subject = (s32)guest_call(ctx, K_CFigure_GetSpeechSubject, fig, speech_id);

    switch (kind) {
    case 12: {                                         /* guard pose */
        if (tick != 0) break;
        const u32 slot = own_slot(ctx, fig);
        if (slot == 0) break;
        const u32 d8 = sd8(ctx, slot);
        if ((g_u32(ctx, d8 + SD_FLAGS) & 2) && !(g_u32(ctx, fig + FIG_FLAGS) & 0x40))
            push_cmd(ctx, fig, 3, 0x40);
        break;
    }
    case 7: {                                          /* hit reaction */
        const u32 slot = own_slot(ctx, fig);
        if (slot == 0) break;
        if (g_s16(ctx, ev + EV_CARD_REF) != g_s16(ctx, sd8(ctx, slot) + SD_SLOT_REF)) break;
        if (g_s8(ctx, sd8(ctx, slot) + SD_DEAD) != 0) break;
        const u32 d8 = sd8(ctx, own_slot(ctx, fig));
        if (g_u32(ctx, d8 + SD_FLAGS) & 2) {
            if (!(g_u32(ctx, fig + FIG_FLAGS) & 0x40) && tick == 0x2D)
                push_cmd(ctx, fig, 3, 0x40);
        } else if (tick == 5 && guest_call(ctx, K_CFigure_IsOwnPlayerEligible, fig) != 0) {
            int by_subject = 1;
            if ((s32)guest_call(ctx, K_CFigure_FindTeammate, fig) >= 0 &&
                (s32)guest_call(ctx, K_CFigure_FindEligibleTeammate, fig) < 0) {
                speech(ctx, speech_id, 8);
                by_subject = 0;
            }
            if (by_subject) {
                if (subject == 2) speech(ctx, speech_id, 1);
                else if (subject == 1) speech(ctx, speech_id, 8);
            }
        }
        if (tick < 0x5A) {
            busy = 1;
            g_w32(ctx, fig + FIG_HIT_STAMP, g_u32(ctx, K_FigureEventTimeStamp));
        }
        break;
    }
    case 11:                                           /* move command 9 */
        push_cmd(ctx, fig, 9, 0);
        break;
    case 2:
    case 4: {                                          /* a card is set */
        /* --- an item / creature card of this figure's player (sub kind 7) --- */
        u32 slot = own_slot(ctx, fig);
        if (slot != 0 && g_s16(ctx, sd8(ctx, slot) + SD_TYPE) == 1 &&
            g_s8(ctx, sd8(ctx, slot) + SD_PLAYER) == g_s8(ctx, ev + EV_PLAYER) &&
            g_u8(ctx, ev + EV_SUB_KIND) == 7 &&
            g_s8(ctx, sd8(ctx, own_slot(ctx, fig)) + SD_SET_LOCK) == 0 &&
            frame_item_ready(ctx, slot)) {
            if (tick == 0) {
                const u32 entry = guest_call(ctx, K_Fig_GetBattleSlotEntry, fig, sx16(g_u16(ctx, ev + EV_CARD_REF)));
                if (entry != 0 && sd8(ctx, entry) != 0) {
                    guest_call(ctx, K_CardSlotState_Copy, sp + BE_STATE_COPY, sd8(ctx, entry));
                    g_w8(ctx, sp + BE_STATE_COPY + SD_GRID_X, g_u8(ctx, ev + EV_NEW_X));      /* the copy's grid x / y / facing */
                    g_w8(ctx, sp + BE_STATE_COPY + SD_GRID_Y, g_u8(ctx, ev + EV_NEW_Y));
                    g_w8(ctx, sp + BE_STATE_COPY + SD_GRID_DIR, g_u8(ctx, ev + EV_NEW_DIR));
                    guest_call(ctx, K_CardSlotState_Copy_Thunk, entry, sp + BE_STATE_COPY);
                }
            }
            if (tick == 2)
                guest_call(ctx, K_Fig_PlaySeAtPos, fig, 0x00051454u, 0u);
            if (tick == 0x1E) {
                const u32 rec = guest_call(ctx, K_Battle_GetCardRecordForPlayer, sx16(g_u16(ctx, ev + EV_CARD_PLAYER)), 0xFFFFFFFFu);
                if (rec != 0 && g_s8(ctx, rec + CARDREC_RANK) >= 6 && subject == 2)
                    speech(ctx, speech_id, 3);
            }
            if (tick < 0x55) {
                set_owner_scale(ctx, fig, K_F_One);
                busy = 1;
            }
        }

        /* --- an assist card of this figure's player (sub kind 15) --- */
        slot = own_slot(ctx, fig);
        if (slot != 0 && g_s8(ctx, sd8(ctx, slot) + SD_PLAYER) == g_s8(ctx, ev + EV_PLAYER) &&
            g_u8(ctx, ev + EV_SUB_KIND) == 0xF &&
            g_s8(ctx, sd8(ctx, own_slot(ctx, fig)) + SD_SET_LOCK) == 0 &&
            frame_item_ready(ctx, slot)) {
            int special = 0;
            s32 delay = 0;
            if (tick == 0) g_w32(ctx, fig + FIG_ASSIST_TICK, 0);
            if (guest_call(ctx, K_Card_CheckHighNibble, sx16(g_u16(ctx, ev + EV_CARD_REF))) != 0) {
                guest_call(ctx, K_Obj_OrFlags14, act, 0x40u);
                special = 1;
                delay = 0x23;
            }
            if (!special || guest_call(ctx, K_Fig_MovePath_GetFirstWalk, fig, 0u) == 0)
                g_w32(ctx, fig + FIG_ASSIST_TICK, g_u32(ctx, fig + FIG_ASSIST_TICK) + 1);
            const s32 n = g_s32(ctx, fig + FIG_ASSIST_TICK) - delay;
            if (tick == 0 && special) {
                const u32 id = guest_call(ctx, K_CardRef_ToCardId, sx16(g_u16(ctx, ev + EV_CARD_REF)));
                if (guest_call(ctx, K_Fig_FindAssistEntryForCard, id, (u32)g_s8(ctx, ev + EV_PLAYER),
                               sp + BE_ASSIST_OUT_A, sp + BE_ASSIST_OUT_B, sp + BE_ASSIST_OUT_C) != 0) {
                    const u32 o = guest_call(ctx, K_Fig_GetOwnerCardData, fig);
                    const u32 x = guest_call(ctx, K_Object_Get66e8, o);
                    guest_call(ctx, K_Battle_ProjectToScreen_Thunk, act, x,
                               g_u32(ctx, sp + BE_ASSIST_OUT_A), g_u32(ctx, sp + BE_ASSIST_OUT_B), g_u32(ctx, sp + BE_ASSIST_OUT_C));
                }
            }
            if (n == 2) {
                guest_call(ctx, K_TEff2DScreen_New, 0u, 0x3Cu);
                guest_call(ctx, K_Fig_PlaySeAtPos, fig, 0x0005144Bu, 0u);
            }
            if (n < 0x3C) {
                if (n > 1) set_owner_scale(ctx, fig, K_F_Alt);
                busy = 1;
                if (n > 0xC && n < 0x23) {
                    const u32 id = guest_call(ctx, K_CardRef_ToCardId, sx16(g_u16(ctx, ev + EV_CARD_REF)));
                    const u32 rec = guest_call(ctx, K_Battle_GetCardRecordForPlayer, id, 0xFFFFFFFFu);
                    if (rec != 0) {
                        /* sparkle position = head anchor, y += scale * height */
                        guest_call(ctx, K_Vec3_Copy, sp + BE_SPARKLE_POS, fig + FIG_HEAD_POS);
                        const f32 h = magic_u32(ctx, sp + BE_MAGIC_0, g_u16(ctx, fig + FIG_HEIGHT));
                        w_f32(ctx, sp + BE_SPARKLE_Y, fmadds(ctx, g_f32(ctx, K_F_One), h, g_f32(ctx, sp + BE_SPARKLE_Y)));
                        const s32 rarity = g_s8(ctx, rec + CARDREC_RANGE_MODE);
                        if (rarity == 3)
                            guest_call(ctx, K_Particle_Create, sp + BE_SPARKLE_POS, g_u32(ctx, g_u32(ctx, fig + FIG_PARTICLES) + PTBL_SPARKLE_A));
                        else if (rarity > 3 && rarity < 6)
                            guest_call(ctx, K_Particle_Create, sp + BE_SPARKLE_POS, g_u32(ctx, g_u32(ctx, fig + FIG_PARTICLES) + PTBL_SPARKLE_B));
                    }
                }
            }
        }

        /* --- this story character's own equipment changes (sub kind 7, type 0) --- */
        slot = own_slot(ctx, fig);
        if (slot == 0) break;
        if (g_s16(ctx, sd8(ctx, slot) + SD_TYPE) != 0) break;
        if (g_s8(ctx, sd8(ctx, slot) + SD_PLAYER) != g_s8(ctx, ev + EV_PLAYER)) break;
        if (g_u8(ctx, ev + EV_SUB_KIND) != 7) break;
        if (!frame_item_ready(ctx, slot)) break;
        if (tick == 2) {
            const u32 sub = ev + EV_SUB;
            if (sub != 0) {
                const u32 rec = guest_call(ctx, K_Battle_GetCardRecordForPlayer, sx16(g_u16(ctx, sub + 6)), 0xFFFFFFFFu);
                if (rec != 0) {
                    const s32 type = g_s16(ctx, rec + CARDREC_CATEGORY);
                    if (type == 0x17)      guest_call(ctx, vfn(ctx, fig, VF_ASSIST_ON_B), fig, sub);
                    else if (type == 0x15) guest_call(ctx, vfn(ctx, fig, VF_ASSIST_ON_A), fig, sub);
                    guest_call(ctx, K_Fig_PlaySeAtPos, fig, 0x00051468u, 0u);
                    guest_call(ctx, vfn(ctx, fig, VF_SET_EQUIP), fig, sx16(g_u16(ctx, sub + 8)));
                    guest_call(ctx, K_Fig_EquipVisual_Init, sp + BE_EQUIP_TMP);
                    guest_call(ctx, K_Fig_CallVf88ForEquipSlots, fig, sp + BE_EQUIP_TMP, sub, 0u);
                    guest_call(ctx, K_Fig_SyncEquipVisuals, fig, sp + BE_EQUIP_TMP);
                    guest_call(ctx, K_Fig_Sub_DtorFree, sp + BE_EQUIP_TMP, 0xFFFFFFFFu);
                }
            }
        }
        if (tick == 0x1E) {
            const u32 rec = guest_call(ctx, K_Battle_GetCardRecordForPlayer, sx16(g_u16(ctx, ev + EV_CARD_PLAYER)), 0xFFFFFFFFu);
            if (rec != 0 && g_s8(ctx, rec + CARDREC_RANK) >= 6 && subject == 2)
                speech(ctx, speech_id, 3);
        }
        if (tick < 0x46) {
            set_owner_scale(ctx, fig, K_F_One);
            busy = 1;
        }
        break;
    }
    case 1: {                                          /* move to a new grid cell */
        if (g_s8(ctx, ev + EV_OLD_X) == g_s8(ctx, ev + EV_NEW_X) &&
            g_s8(ctx, ev + EV_OLD_Y) == g_s8(ctx, ev + EV_NEW_Y)) break;
        const u32 slot = own_slot(ctx, fig);
        if (slot == 0) break;
        if (g_s16(ctx, ev + EV_SLOT_REF) != g_s16(ctx, sd8(ctx, slot) + SD_SLOT_REF)) break;
        if (!frame_item_ready(ctx, slot)) break;
        if (tick != 0) break;

        const u32 path = sp + BE_PATH;        /* the path-find result object */
        const u32 steps_at = sp + BE_STEPS;    /* s32[2] per step: grid x, grid y */
        const s32 x = g_s8(ctx, ev + EV_NEW_X);
        g_w32(ctx, sp + BE_TARGET_X, (u32)x);
        const s32 y = g_s8(ctx, ev + EV_NEW_Y);
        g_w32(ctx, sp + BE_TARGET_Y, (u32)y);
        guest_call(ctx, K_Fig_FindAssistEntryById, fig, sp + BE_TARGET_X, sp + BE_TARGET_Y, sx16(g_u16(ctx, ev + EV_CARD_REF)));
        u32 pass_through = 0;
        guest_call(ctx, K_Object_ProcessA, path);
        g_w8(ctx, sp + BE_PATH_GOAL_X, g_u32(ctx, sp + BE_TARGET_X));
        g_w8(ctx, sp + BE_PATH_GOAL_Y, g_u32(ctx, sp + BE_TARGET_Y));
        g_w8(ctx, sp + BE_PATH_GOAL_FLAG, 0);
        u32 g = guest_call(ctx, K_TCFigure_Get6930, guest_call(ctx, K_TCFrameItem_Get_20, own_slot(ctx, fig)));
        guest_call(ctx, K_Pathfind_ReachAndCost, g, (u32)g_s8(ctx, ev + EV_PLAYER), sx16(g_u16(ctx, ev + EV_CARD_REF)),
                   sp + BE_REACH_SCRATCH, path, 0u);
        s32 steps;
        if (guest_call(ctx, K_Object_Check0NonNeg, path) != 0 && (s32)guest_call(ctx, K_Object_Get0Plus1, path) >= 2) {
            steps = 0;
            u32 off = 0;
            for (s32 i = (s32)guest_call(ctx, K_Object_Get0Plus1, path) - 1; i >= 0; i--) {
                const u32 cell = guest_call(ctx, K_Object_GetAtC, path, (u32)i);
                if (cell == 0) continue;
                steps++;
                g_w32(ctx, steps_at + off, (u32)g_s8(ctx, cell + 0));
                g_w32(ctx, steps_at + off + 4, (u32)g_s8(ctx, cell + 1));
                off += 8;
            }
            if (guest_call(ctx, K_Object_Check38Positive, path) != 0) {
                g = guest_call(ctx, K_TCFigure_Get6930, guest_call(ctx, K_TCFrameItem_Get_20, own_slot(ctx, fig)));
                if (guest_call(ctx, K_Card_HasPassThroughEffect, g, sx16(g_u16(ctx, ev + EV_CARD_REF))) != 0)
                    pass_through = 1;
            }
        } else {
            steps = -1;
        }
        if (steps > 0 &&
            guest_call(ctx, K_Fig_IsSpecialCreatureCardId, sx16(g_u16(ctx, sd8(ctx, own_slot(ctx, fig)) + SD_CARD_ID))) == 0) {
            guest_call(ctx, K_Fig_MovePath_PushGridSteps, fig, steps_at, (u32)steps, 0u, pass_through);
            push_cmd(ctx, fig, 3, 1);
            if (g_s32(ctx, sp + BE_TARGET_X) == x && g_s32(ctx, sp + BE_TARGET_Y) == y) break;
            const f32 fx = magic_s32(ctx, sp + BE_MAGIC_0, x);
            const f32 fy = magic_s32(ctx, sp + BE_MAGIC_1, y);
            push_pos(ctx, fig, 8, fx, fy);
        } else {
            /* no path (or a creature that does not walk): jump straight to the cell */
            const f32 fx = magic_s32(ctx, sp + BE_MAGIC_1, x);
            const f32 fy = magic_s32(ctx, sp + BE_MAGIC_0, y);
            push_pos(ctx, fig, 8, fx, fy);
        }
        break;
    }
    default:
        break;
    }
    ctx->gpr[3] = busy;
    port_frame_leave(ctx, CB14_FRAME);
}

/* =====================================================================================================
 * 0x8020A500  PSO3_CFigure_OnBattleEventPhase56  (1,326 instructions)
 *
 * The attack / defense part of a figure's event reaction (event kind 5; kind 6 returns 0 at once).
 *   r3 = figure, r4 = action object (flags at +0x14), r5 = event record, r6 = tick
 * Returns 1 while the event still needs frames (an attack with more to show, or the timers say so), else 0.
 *
 * 1. Collects the figure's own card slot and the slots of its player's items (7..14) that block / are hit by
 *    the action (FindBlockingForPlayer[Alt]); the hit totals (damage, block, flags) and the slot states are
 *    gathered in the frame (slot states at sp+0x1FC, 0x4C bytes each, slot objects at sp+0xB4).
 * 2. Attacker side (no defense hit): pushes the attack animation, the jump forward and back, the damage
 *    numbers at the hit frame and the hit targets.
 *    Defender side: equipment visuals and facing the attacker; on the hit frame the defender reacts.
 * 3. On the hit frame: compares every gathered slot state with the action's result (CopyChecked) and shows
 *    the HP / AP / TP changes as damage numbers, speech lines, rumble and the death / damage motion.
 * =====================================================================================================*/
/* OnBattleEventPhase56 frame slots (sp offsets) */
enum {
    P56_SAVE_F31       = 0x540,   /* the saved f31 */
    P56_DEF_REF_A      = 0x010,   /* s16 FindDefenseTargets out: the defending slot ref */
    P56_DEF_REF_B      = 0x012,   /* s16 out: the target slot ref */
    P56_MAGIC_0        = 0x4A8,   /* int -> float bias pair */
    P56_MAGIC_1        = 0x4B0,   /* second bias pair */
    P56_HIT_POS        = 0x058,   /* f32[3] hit-particle position */
    P56_HIT_POS_Y      = 0x05C,   /* its y component */
    P56_EQUIP_TMP_ATK  = 0x08C,   /* temporary equipment-visual object (attacker side) */
    P56_EQUIP_TMP_DEF  = 0x064,   /* temporary equipment-visual object (defender side) */
    P56_KNOCK_VEC      = 0x04C,   /* f32[3] leap offset vector (x) */
    P56_KNOCK_VEC_Y    = 0x050,   /* its y */
    P56_KNOCK_VEC_Z    = 0x054,   /* its z (the knock-back distance, negated) */
    P56_HIT_CARDS      = 0x124,   /* s16[] slot refs the action hits */
    P56_HIT_FIGS       = 0x16C,   /* u32[] distinct figures the action hits */
    P56_CC_DAMAGE      = 0x020,   /* s32 CopyChecked out: total damage */
    P56_CC_HOW         = 0x024,   /* u32 out: how (0x4000 = skip TP / AP numbers) */
    P56_CC_COUNT       = 0x028,   /* u32 out: number-count argument for the damage numbers */
    P56_CC_FLAG        = 0x02C,   /* s32 out: nonzero = fixed-count HP numbers */
    P56_CC_OUT30       = 0x030,   /* out (unused here) */
    P56_CC_DONE        = 0x01C,   /* u32 out: nonzero = this result is finished */
    P56_STK_ARG9       = 0x008,   /* the ninth guest_call argument lives on the stack */
    P56_FACE_X         = 0x018,   /* f32 GetPosAndYaw out: x to face */
    P56_FACE_Y         = 0x014,   /* f32 out: y to face */
};
#define A500_FRAME 0x550u

/* frame locals (sp offsets) */
enum {
    L_BLOCK_KIND  = 0x03C,   /* s32 FindBlocking out: 1 = guard, 2 = counter */
    L_BLOCK_FLAGS = 0x040,   /* u32 FindBlocking out: action flags */
    L_BLOCK_HITB  = 0x044,   /* s32 FindBlocking out: hits on the defender */
    L_BLOCK_HITA  = 0x048,   /* s32 FindBlocking out: hits by the attacker */
    L_SPEECH_SELF = 0x038,   /* s32 the speaker id of this figure */
    L_SPEECH_ATK  = 0x034,   /* s32 the speaker id of the attacker figure */
    L_SLOT_OBJS   = 0x0B4,   /* u32[] gathered slot objects */
    L_RESULT      = 0x0D8,   /* card slot state: the action's result for one slot (0x4C bytes) */
    L_SLOT_STATES = 0x1FC,   /* card slot states before the hit, 0x4C each */
    L_CNT_COUNTER = 0x4D8,   /* s32 slots that counter */
    L_CNT_GUARD   = 0x4DC,   /* s32 slots that guard */
    L_NSLOTS      = 0x4E0,   /* s32 gathered slot count */
    L_ATK_OWNER   = 0x4E4,   /* u32 the attacking slot's owner record */
    L_SUBJ_SELF   = 0x4E8,   /* s32 speech subject of this figure */
    L_SUBJ_ATK    = 0x4CC,   /* s32 speech subject of the attacker */
    L_ATTACKER    = 0x4D4,   /* s32 1 = this figure is the attacker side */
    L_NO_TARGET   = 0x4D0,   /* s32 1 = nothing to react to */
    L_ANY_RESULT  = 0x4C8,   /* s32 a result slot was checked */
    L_DESTROYED   = 0x4C4,   /* s32 the figure's own slot was destroyed */
    L_ALL_DONE    = 0x4C0,   /* s32 every result says "done" */
    L_INDEX       = 0x4BC,   /* s32 the result loop index */
    L_BIT         = 0x4B8,   /* u32 the condition bit of the inner loop */
};

void port_CFigure_OnBattleEventPhase56(CPUState* ctx)
{
    const u32 fig = ctx->gpr[3], act = ctx->gpr[4], ev = ctx->gpr[5];
    const s32 tick = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, A500_FRAME);
    const f64 save31_0 = ctx->fpr[31], save31_1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + P56_SAVE_F31, 31);
    u32 result = 0;

    if (g_u32(ctx, ev + EV_KIND) == 6) goto done;

    {
        /* ---- 1. who attacks, who defends ---- */
        g_w32(ctx, sp + L_NSLOTS, 0);
        s32 hits_a = 0, hits_b = 0;
        u32 flags = 0;
        const u32 battle = guest_call(ctx, K_TCFrameItem_Get_20, own_slot(ctx, fig));
        g_w32(ctx, sp + L_CNT_GUARD, 0);
        g_w32(ctx, sp + L_CNT_COUNTER, 0);
        const u32 atk_owner = guest_call(ctx, K_BattleCtx_ResolveSlotOwner, battle, sx16(g_u16(ctx, ev + EV_SLOT_REF)));
        g_w32(ctx, sp + L_ATK_OWNER, atk_owner);
        const u32 attacker = atk_owner ? guest_call(ctx, K_Obj_Get140, atk_owner) : 0;   /* the attacker figure */
        u32 guard_owner = 0;
        u32 defender = 0;          /* the figure that defends this one (r24) */
        u32 target_fig = 0;        /* the figure this one's defense targets (r14) */
        if (guest_call(ctx, K_ActionPool_FindDefenseTargets, act, sp + P56_DEF_REF_B, sp + P56_DEF_REF_A) != 0) {
            const s32 own_ref = g_s16(ctx, sd8(ctx, own_slot(ctx, fig)) + SD_SLOT_REF);
            const u32 g = guest_call(ctx, K_TCFigure_Get6930, guest_call(ctx, K_Fig_GetOwnerCardData, fig));
            const u32 sc = guest_call(ctx, K_Ctx_GetTeammateSC, g, sx16(g_u16(ctx, sp + P56_DEF_REF_A)));
            if ((s32)(int16_t)sc == own_ref) {
                guard_owner = guest_call(ctx, K_BattleCtx_ResolveSlotOwner, guest_call(ctx, K_Fig_GetOwnerCardData, fig),
                                         sx16(g_u16(ctx, sp + P56_DEF_REF_A)));
                if (guard_owner != 0) defender = guest_call(ctx, K_Obj_Get140, guard_owner);
            }
        }
        const u32 slot = own_slot(ctx, fig);
        guest_call(ctx, K_CardSlotState_Init, sp + L_SLOT_STATES);
        g_w32(ctx, sp + L_BLOCK_KIND, 0);
        g_w32(ctx, sp + L_BLOCK_FLAGS, 0);
        g_w32(ctx, sp + L_BLOCK_HITB, 0);
        g_w32(ctx, sp + L_BLOCK_HITA, 0);
        if (slot != 0 && g_s16(ctx, sd8(ctx, slot) + SD_SLOT_REF) != -1) {
            u32 found = guest_call(ctx, K_Card_FindBlockingForPlayerAlt, act, sd8(ctx, slot),
                                   sp + L_BLOCK_HITA, sp + L_BLOCK_HITB, sp + L_BLOCK_FLAGS, sp + L_BLOCK_KIND);
            if (found == 0)
                found = guest_call(ctx, K_Card_FindBlockingForPlayer, act, sd8(ctx, slot),
                                   sp + L_BLOCK_HITA, sp + L_BLOCK_HITB, sp + L_BLOCK_FLAGS, sp + L_BLOCK_KIND);
            if (found != 0 || guard_owner != 0) {
                const s32 bk = g_s32(ctx, sp + L_BLOCK_KIND);
                if (bk == 2) g_w32(ctx, sp + L_CNT_COUNTER, 1);
                else if (bk == 1) g_w32(ctx, sp + L_CNT_GUARD, 1);
                hits_a = g_s32(ctx, sp + L_BLOCK_HITA);
                hits_b = g_s32(ctx, sp + L_BLOCK_HITB);
                flags = g_u32(ctx, sp + L_BLOCK_FLAGS);
                g_w32(ctx, sp + L_SLOT_OBJS, slot);
                guest_call(ctx, K_CardSlotState_Copy, sp + L_SLOT_STATES, sd8(ctx, slot));
                g_w32(ctx, sp + L_NSLOTS, 1);
                const u32 d8 = sd8(ctx, slot);
                const s32 tref = g_s16(ctx, sp + P56_DEF_REF_B);
                if (tref == g_s16(ctx, d8 + SD_SLOT_REF)) {
                    const u32 o = guest_call(ctx, K_BattleCtx_ResolveSlotOwner, guest_call(ctx, K_Fig_GetOwnerCardData, fig), (u32)tref);
                    if (o != 0) target_fig = guest_call(ctx, K_Obj_Get140, o);
                }
            }
        }
        /* a story character also collects its player's item slots 7..14 */
        if (slot != 0 && g_s16(ctx, sd8(ctx, slot) + SD_TYPE) == 0 && g_s16(ctx, sd8(ctx, slot) + SD_SLOT_REF) != -1) {
            const s32 n0 = g_s32(ctx, sp + L_NSLOTS);
            u32 state_off = (u32)(n0 * 0x4C), obj_off = (u32)n0 * 4;
            for (s32 i = 7; i < 15; i++) {
                const u32 entry = guest_call(ctx, K_BattleCtx_GetPlayerSlotEntry, battle, (u32)i,
                                             (u32)g_s8(ctx, sd8(ctx, slot) + SD_PLAYER));
                if (entry == 0) continue;
                if (g_s16(ctx, sd8(ctx, entry) + SD_SLOT_REF) == -1) continue;
                u32 found = guest_call(ctx, K_Card_FindBlockingForPlayerAlt, act, sd8(ctx, entry),
                                       sp + L_BLOCK_HITA, sp + L_BLOCK_HITB, sp + L_BLOCK_FLAGS, sp + L_BLOCK_KIND);
                if (found == 0)
                    found = guest_call(ctx, K_Card_FindBlockingForPlayer, act, sd8(ctx, entry),
                                       sp + L_BLOCK_HITA, sp + L_BLOCK_HITB, sp + L_BLOCK_FLAGS, sp + L_BLOCK_KIND);
                if (found == 0) continue;
                const s32 bk = g_s32(ctx, sp + L_BLOCK_KIND);
                if (bk == 2) g_w32(ctx, sp + L_CNT_COUNTER, g_u32(ctx, sp + L_CNT_COUNTER) + 1);
                else if (bk == 1) g_w32(ctx, sp + L_CNT_GUARD, g_u32(ctx, sp + L_CNT_GUARD) + 1);
                hits_a = (s32)((u32)hits_a + g_u32(ctx, sp + L_BLOCK_HITA));
                hits_b = (s32)((u32)hits_b + g_u32(ctx, sp + L_BLOCK_HITB));
                flags |= g_u32(ctx, sp + L_BLOCK_FLAGS);
                guest_call(ctx, K_CardSlotState_Copy, sp + L_SLOT_STATES + state_off, sd8(ctx, entry));
                g_w32(ctx, sp + L_SLOT_OBJS + obj_off, entry);
                obj_off += 4;
                g_w32(ctx, sp + L_NSLOTS, g_u32(ctx, sp + L_NSLOTS) + 1);
                state_off += 0x4C;
                const u32 d8 = sd8(ctx, entry);
                const s32 tref = g_s16(ctx, sp + P56_DEF_REF_B);
                if (tref == g_s16(ctx, d8 + SD_SLOT_REF)) {
                    const u32 o = guest_call(ctx, K_BattleCtx_ResolveSlotOwner, guest_call(ctx, K_Fig_GetOwnerCardData, fig), (u32)tref);
                    if (o != 0) target_fig = guest_call(ctx, K_Obj_Get140, o);
                }
            }
        }

        g_w32(ctx, sp + L_ATTACKER, 0);
        int reacts = 0;            /* r15: the hit frame needs the result pass */
        int keep_busy = 0;         /* r23 */
        g_w32(ctx, sp + L_NO_TARGET, 0);
        {
            int check;
            if (slot == 0 || (flags & 0x2010) == 0) {
                check = 1;
            } else {
                const s32 player = g_s8(ctx, sd8(ctx, slot) + SD_PLAYER);
                const s32 st = (s32)guest_call(ctx, K_Object_GetAt66b0, guest_call(ctx, K_Fig_GetOwnerCardData, fig), (u32)player);
                check = (st == 5 && !(flags & 0x10));
            }
            if (check && defender == 0) g_w32(ctx, sp + L_NO_TARGET, 1);
        }
        if (g_s32(ctx, sp + L_NO_TARGET) != 0) {
            if (tick != 0) goto done;      /* result 0 */
            reacts = 1;
        }
        if (hits_a != 0 && ((flags & 0x10) || hits_b == 0)) {
            g_w32(ctx, sp + L_ATTACKER, 1);
        } else if (hits_b == 0 && defender == 0) {
            goto done;                     /* result 0 */
        }

        g_w32(ctx, sp + L_SPEECH_SELF, 0xFFFFFFFFu);
        g_w32(ctx, sp + L_SUBJ_ATK, 0);
        g_w32(ctx, sp + L_SPEECH_ATK, 0xFFFFFFFFu);
        g_w32(ctx, sp + L_SUBJ_SELF, guest_call(ctx, K_CFigure_GetSpeechSubject, fig, sp + L_SPEECH_SELF));
        if (attacker != 0)
            g_w32(ctx, sp + L_SUBJ_ATK, guest_call(ctx, K_CFigure_GetSpeechSubject, attacker, sp + L_SPEECH_ATK));

        /* ---- 2. attacker side / defender side ---- */
        if (g_s32(ctx, sp + L_ATTACKER) != 0) {
            if (flags & 0x10) {
                s32 hit_frame = (s32)(g_u16(ctx, fig + FIG_ATK_FRAMES) + g_u32(ctx, fig + FIG_DEF_FRAMES)) - 1;
                if (hits_b > 0) hit_frame += 0xF;
                if (tick == hit_frame - 1) {
                    /* step back to the own grid cell */
                    const f32 gy = magic_s32(ctx, sp + P56_MAGIC_0, g_s8(ctx, sd8(ctx, slot) + SD_GRID_Y));
                    const f32 gx = magic_s32(ctx, sp + P56_MAGIC_1, g_s8(ctx, sd8(ctx, slot) + SD_GRID_X));
                    push_pos(ctx, fig, 2, gx, gy);
                    push_cmd(ctx, fig, 3, 1);
                    if (flags & 0x8000) {
                        guest_call(ctx, K_Vec3_Copy, sp + P56_HIT_POS, fig + FIG_POS);
                        const f32 h = magic_u32(ctx, sp + P56_MAGIC_1, g_u16(ctx, fig + FIG_HEIGHT));
                        w_f32(ctx, sp + P56_HIT_POS_Y, g_f32(ctx, sp + P56_HIT_POS_Y) + h);
                        guest_call(ctx, K_Fig_SpawnHitParticle, sp + P56_HIT_POS);
                        if (g_s32(ctx, sp + L_SUBJ_SELF) == 2) speech(ctx, sp + L_SPEECH_SELF, 0xC);
                        guest_call(ctx, K_Fig_SpawnDamageNumbersSplit, fig, sx16(g_u16(ctx, sd8(ctx, slot) + SD_SLOT_REF)),
                                   1u, 0u, 0x14u, 0x32u, 6u);
                    }
                }
                if (flags & 0x1000) {
                    guest_call(ctx, K_Obj_OrFlags14, act, 0x10u);
                    if (tick == hit_frame + g_s32(ctx, K_DefenseExtraFrames))
                        guest_call(ctx, K_Obj_OrFlags14, act, 8u);
                    const s32 extra = g_s32(ctx, K_DefenseExtraFrames);
                    hit_frame = (s32)((u32)hit_frame + 2u * (u32)extra);
                }
                if (tick < hit_frame + 0x1E) keep_busy = 1;

                /* the attack animation of the last action card that has one */
                s32 anim = -1;
                for (s32 i = 0; i < g_s32(ctx, ev + EV_ATK_COUNT); i++) {
                    const u32 id = guest_call(ctx, K_CardRef_ToCardId, sx16(g_u16(ctx, ev + EV_ATK_CARDS + 2u * (u32)i)));
                    const s32 r = (s32)guest_call(ctx, vfn(ctx, fig, VF_FIND_ATTACK_ANIM), fig, id);
                    if (r >= 0) anim = r;
                }
                if (tick == 0) {
                    guest_call(ctx, K_Fig_EquipVisual_Init, sp + P56_EQUIP_TMP_ATK);
                    guest_call(ctx, K_Fig_CallVf88ForEquipSlots, fig, sp + P56_EQUIP_TMP_ATK, ev + EV_EQUIP, 0u);
                    guest_call(ctx, K_Fig_SyncEquipVisuals, fig, sp + P56_EQUIP_TMP_ATK);
                    guest_call(ctx, K_Fig_ResetToGridPosition, fig, 0u, 0u);
                    if (guest_call(ctx, K_Fig_GetSlotSubD8, fig) == 0) {
                        const u32 mask = g_u8(ctx, ev + EV_TEAM_MASK);
                        const s32 smask = (s32)(int8_t)mask;
                        g_w8(ctx, sd8(ctx, slot) + SD_TEAM, mask);
                        if (smask != 0) {
                            g_w32(ctx, fig + FIG_TEAM_MASK, (u32)smask);
                            const u32 yaw = guest_call(ctx, K_TeamMask_ToIndex_Thunk, (u32)smask);
                            g_w32(ctx, fig + FIG_YAW_A, yaw);
                            g_w32(ctx, fig + FIG_YAW_B, yaw);
                        }
                    }
                    g_w32(ctx, fig + FIG_DEF_FRAMES, 0);
                    if (target_fig != 0) g_w32(ctx, fig + FIG_DEF_FRAMES, 0x20);
                    guest_call(ctx, vfn(ctx, fig, VF_START_ATTACK), fig, act, ev, anim >= 0 ? 1u : 0u, (u32)anim);
                    guest_call(ctx, K_Fig_Sub_DtorFree, sp + P56_EQUIP_TMP_ATK, 0xFFFFFFFFu);
                }
                if (tick == 1) {
                    guest_call(ctx, K_Card_QueryIfNotFlag, fig, 0x100000u);
                    const u32 mask = g_u8(ctx, ev + EV_TEAM_MASK);
                    const s32 smask = (s32)(int8_t)mask;
                    g_w8(ctx, sd8(ctx, slot) + SD_TEAM, mask);
                    if (smask != 0 && anim < 0) {
                        /* no attack animation: leap toward the target - offset rotated by the team facing */
                        g_w32(ctx, sp + P56_KNOCK_VEC, g_u32(ctx, K_F_OffsetXY));
                        g_w32(ctx, sp + P56_KNOCK_VEC_Y, g_u32(ctx, K_F_OffsetXY));
                        g_w32(ctx, sp + P56_KNOCK_VEC_Z, g_u32(ctx, fig + FIG_KNOCK_DIST) ^ 0x80000000u);
                        guest_call(ctx, K_Nj_PushMatrix);
                        guest_call(ctx, K_Nj_UnitMatrix, 0u);
                        const u32 idx = guest_call(ctx, K_TeamMask_ToIndex_Thunk, (u32)smask);
                        guest_call(ctx, K_Nj_RotateY, 0u, (u32)-(s32)idx);
                        guest_call(ctx, K_Nj_CalcVector, 0u, sp + P56_KNOCK_VEC, sp + P56_KNOCK_VEC);
                        guest_call(ctx, K_Nj_PopMatrix);
                        const s32 cy = g_s8(ctx, sd8(ctx, slot) + SD_GRID_Y);
                        const f32 ty = g_f32(ctx, sp + P56_KNOCK_VEC_Z) + magic_s32(ctx, sp + P56_MAGIC_1, cy);
                        const s32 cx = g_s8(ctx, sd8(ctx, slot) + SD_GRID_X);
                        const f32 tx = g_f32(ctx, sp + P56_KNOCK_VEC) + magic_s32(ctx, sp + P56_MAGIC_0, cx);
                        push_pos(ctx, fig, 0x40000002u, tx, ty);
                    }
                    if (target_fig != 0) {
                        push_cmd(ctx, fig, 3, 1);
                        push_cmd(ctx, fig, 0xA, 0x1E);
                    }
                    if (anim >= 0) push_cmd(ctx, fig, 3, 0x400);
                    else           push_cmd(ctx, fig, 3, 0x10);
                    if (anim >= 0) {
                        push_cmd(ctx, fig, 0, g_u16(ctx, fig + FIG_IDLE_ANIM));
                        push_cmd(ctx, fig, 7, (u32)anim);
                    }
                    push_cmd(ctx, fig, 3, 0x200000);
                }
                if (guest_call(ctx, vfn(ctx, fig, VF_IS_HIT_FRAME), fig, (u32)tick) != 0) {
                    reacts = 1;
                    /* the distinct figures the action hits */
                    const u32 list = sp + P56_HIT_FIGS;
                    const s32 cnt = (s32)guest_call(ctx, K_Card_GetBlockingRecord, act, sp + P56_HIT_CARDS);
                    s32 n = 0;
                    for (s32 i = 0; i < cnt; i++) {
                        u32 o = guest_call(ctx, K_BattleCtx_GetSlotOwner140, guest_call(ctx, K_Fig_GetOwnerCardData, fig),
                                           sx16(g_u16(ctx, sp + P56_HIT_CARDS + 2u * (u32)i)));
                        for (s32 k = 0; k < n; k++) {
                            if (g_u32(ctx, list + 4u * (u32)k) == o) { o = 0; break; }
                        }
                        if (o != 0) {
                            g_w32(ctx, list + 4u * (u32)n, o);
                            n++;
                        }
                    }
                    guest_call(ctx, vfn(ctx, fig, VF_HIT_TARGETS), fig, list, (u32)n);
                }
            }
        } else {
            if (tick < 0x73) keep_busy = 1;
            if (tick == 0) {
                guest_call(ctx, K_Fig_EquipVisual_Init, sp + P56_EQUIP_TMP_DEF);
                const s32 last = g_s32(ctx, sp + L_NSLOTS) - 1;
                guest_call(ctx, K_Fig_CallVf88ForEquipSlots, fig, sp + P56_EQUIP_TMP_DEF, sp + L_SLOT_STATES + (u32)(last * 0x4C), 0u);
                guest_call(ctx, K_Fig_SyncEquipVisuals, fig, sp + P56_EQUIP_TMP_DEF);
                guest_call(ctx, K_Fig_Sub_DtorFree, sp + P56_EQUIP_TMP_DEF, 0xFFFFFFFFu);
            }
            if (attacker != 0 && (defender != 0 || (flags & 0x10))) {
                if (tick == 0) {
                    guest_call(ctx, K_Fig_ResetToGridPosition, fig, defender, attacker);
                    const u32 yaw = guest_call(ctx, K_Fig_GetPosAndYaw, fig, attacker, 0u, 0u);
                    g_w32(ctx, fig + FIG_YAW_A, yaw);
                    g_w32(ctx, fig + FIG_YAW_B, yaw);
                    if (defender != 0 && attacker != 0) g_w32(ctx, fig + FIG_COLOR_MASK, 0x00FFFFFFu);
                }
                if (defender != 0 && tick == 1) push_cmd(ctx, fig, 3, 0x1000);
                if (guest_call(ctx, vfn(ctx, attacker, VF_IS_HIT_FRAME), attacker, (u32)tick) != 0) {
                    guest_call(ctx, vfn(ctx, fig, VF_FACE_TARGET), fig, attacker);
                    reacts = 1;
                }
            } else if (tick == 5) {
                guest_call(ctx, vfn(ctx, fig, VF_FACE_TARGET), fig, 0u);
                reacts = 1;
            }
        }

        /* ---- 3. the hit frame ---- */
        if (keep_busy) {
            guest_call(ctx, K_Obj_OrFlags14, act, 2u);
            if (g_s8(ctx, K_BattleSettings + 6) >= 4) guest_call(ctx, K_Obj_OrFlags14, act, 0x100u);
        }
        if (reacts) {
            int quiet = 0;         /* r22: high effect level and still busy - show nothing now */
            if ((s32)guest_call(ctx, K_Object_Get18, act) < 2 && keep_busy && g_s8(ctx, K_BattleSettings + 6) >= 4)
                quiet = 1;
            else
                guest_call(ctx, K_Obj_OrFlags14, act, 1u);

            /* r20 / r21: some HP / TP / AP difference (slot value minus result value) was negative / not negative;
             * r14: a condition bit of a result differs from the slot. Which of the two states is "before" is not
             * settled (CopyChecked fills the result from the action) - the names stay neutral. */
            int diff_neg = 0, diff_pos = 0, cond_changed = 0;
            g_w32(ctx, sp + L_ANY_RESULT, 0);
            g_w32(ctx, sp + L_DESTROYED, 0);
            g_w32(ctx, sp + L_ALL_DONE, 1);
            u32 obj_off = 0;
            g_w32(ctx, sp + L_INDEX, 0);
            for (; g_s32(ctx, sp + L_INDEX) < g_s32(ctx, sp + L_NSLOTS);
                 obj_off += 4, g_w32(ctx, sp + L_INDEX, g_u32(ctx, sp + L_INDEX) + 1)) {
                g_w32(ctx, sp + P56_CC_DAMAGE, 0);
                const u32 so_at = sp + L_SLOT_OBJS + obj_off;
                if (sd8(ctx, g_u32(ctx, so_at)) == 0) goto next;
                {
                    const u32 d8 = sd8(ctx, g_u32(ctx, so_at));
                    g_w32(ctx, sp + 8, sp + P56_CC_DONE);        /* the 9th argument */
                    if (guest_call(ctx, K_CardSlotState_CopyChecked, act, d8, sp + L_RESULT, sp + P56_CC_OUT30, sp + P56_CC_FLAG,
                                   sp + P56_CC_COUNT, sp + P56_CC_HOW, sp + P56_CC_DAMAGE) == 0) goto next;
                }
                {
                    const s32 ref = g_s16(ctx, sd8(ctx, g_u32(ctx, so_at)) + SD_SLOT_REF);
                    const s32 dmg = g_s32(ctx, sp + P56_CC_DAMAGE);
                    g_w32(ctx, sp + L_ANY_RESULT, 1);
                    int any_pos = 0;                       /* r16: a non-negative difference this slot */
                    if (dmg != 0 && !quiet) {
                        if (g_s32(ctx, sp + L_ATTACKER) != 0)
                            guest_call(ctx, K_Fig_SpawnDamageNumbersSplit, fig, (u32)ref, 1u, (u32)-dmg, 0x37u, 0x50u, 5u);
                        else
                            guest_call(ctx, K_Fig_SpawnDamageNumbersSplit, fig, (u32)ref, 1u, (u32)-dmg, 5u, 0x3Cu, 5u);
                    }
                    /* HP */
                    const s32 hp_slot = g_s8(ctx, sd8(ctx, g_u32(ctx, so_at)) + SD_HP);
                    const s32 hp_res = g_s8(ctx, sp + L_RESULT + SD_HP);
                    if (hp_res != hp_slot) {
                        const s32 d = g_s8(ctx, sd8(ctx, g_u32(ctx, so_at)) + SD_HP) - g_s8(ctx, sp + L_RESULT + SD_HP);
                        if (!quiet) {
                            if (g_s32(ctx, sp + P56_CC_FLAG) != 0)
                                guest_call(ctx, K_Fig_SpawnDamageNumbersSplit, fig, (u32)ref, 1u, (u32)d, 0x1Eu, 0x3Cu, 1u);
                            else
                                guest_call(ctx, K_Fig_SpawnDamageNumbersSplit, fig, (u32)ref, g_u32(ctx, sp + P56_CC_COUNT), (u32)d, 0u, 0x3Cu, 1u);
                        }
                        if (d < 0) {
                            diff_neg = 1;
                        } else {
                            const u32 f = g_u32(ctx, sp + L_RESULT + SD_FLAGS);
                            diff_pos = 1;
                            any_pos = 1;
                            g_w32(ctx, sp + L_RESULT + SD_FLAGS, f | 4);
                        }
                    }
                    /* condition bits */
                    for (s32 b = 0; b < 32; b++) {
                        const u32 bit = 1u << b;
                        g_w32(ctx, sp + L_BIT, bit);
                        const u32 now = g_u32(ctx, sd8(ctx, g_u32(ctx, so_at)) + SD_COND) & bit;
                        const u32 res = g_u32(ctx, sp + L_RESULT + SD_COND) & bit;
                        if (res != now && res != 0) cond_changed = 1;
                    }
                    if ((g_u32(ctx, sp + L_RESULT + SD_FLAGS) & 2) &&
                        g_s16(ctx, sp + L_RESULT + SD_SLOT_REF) == g_s16(ctx, sd8(ctx, slot) + SD_SLOT_REF))
                        g_w32(ctx, sp + L_DESTROYED, 1);
                    /* TP */
                    if (g_s8(ctx, sp + L_RESULT + SD_TP) != g_s8(ctx, sd8(ctx, g_u32(ctx, so_at)) + SD_TP)) {
                        const u32 d8 = sd8(ctx, g_u32(ctx, so_at));
                        const u32 how = g_u32(ctx, sp + P56_CC_HOW);
                        const s32 d = g_s8(ctx, d8 + SD_TP) - g_s8(ctx, sp + L_RESULT + SD_TP);
                        if (!(how & 0x4000)) {
                            if (!quiet)
                                guest_call(ctx, K_Fig_SpawnDamageNumbersSplit, fig, (u32)ref, g_u32(ctx, sp + P56_CC_COUNT), (u32)d, 0xAu, 0x32u, 2u);
                            if (d < 0) diff_neg = 1;
                            else { diff_pos = 1; any_pos = 1; }
                        }
                    }
                    /* AP */
                    if (g_s8(ctx, sp + L_RESULT + SD_AP) != g_s8(ctx, sd8(ctx, g_u32(ctx, so_at)) + SD_AP)) {
                        const u32 d8 = sd8(ctx, g_u32(ctx, so_at));
                        const u32 how = g_u32(ctx, sp + P56_CC_HOW);
                        const s32 d = g_s8(ctx, d8 + SD_AP) - g_s8(ctx, sp + L_RESULT + SD_AP);
                        if (!(how & 0x4000)) {
                            if (!quiet)
                                guest_call(ctx, K_Fig_SpawnDamageNumbersSplit, fig, (u32)ref, g_u32(ctx, sp + P56_CC_COUNT), (u32)d, 0xAu, 0x32u, 3u);
                            if (d < 0) diff_neg = 1;
                            else { diff_pos = 1; any_pos = 1; }
                        }
                    }
                    if (g_s8(ctx, sp + L_RESULT + SD_HP) < 0) g_w8(ctx, sp + L_RESULT + SD_HP, 0);
                    if (g_s8(ctx, sp + L_RESULT + SD_TP) < 0) g_w8(ctx, sp + L_RESULT + SD_TP, 0);
                    if (g_s8(ctx, sp + L_RESULT + SD_AP) < 0) g_w8(ctx, sp + L_RESULT + SD_AP, 0);
                    if (!quiet)
                        guest_call(ctx, K_CardSlotState_Copy, sd8(ctx, g_u32(ctx, so_at)), sp + L_RESULT);
                    if (quiet) goto next;
                    /* speech lines for this figure's own slot (not destroyed, story character or item) */
                    if (g_u32(ctx, sp + L_RESULT + SD_FLAGS) & 2) goto next;
                    if (g_s16(ctx, sp + L_RESULT + SD_SLOT_REF) != g_s16(ctx, sd8(ctx, slot) + SD_SLOT_REF)) goto next;
                    if (g_s16(ctx, sd8(ctx, slot) + SD_TYPE) != 0 && g_s16(ctx, sd8(ctx, slot) + SD_TYPE) != 1) goto next;
                    {
                        const u32 own = sd8(ctx, slot);
                        const u32 g = guest_call(ctx, K_TCFigure_Get6930, guest_call(ctx, K_Fig_GetOwnerCardData, fig));
                        const s32 max_hp = (s32)guest_call(ctx, K_AbilityCtx_GetEffectiveHP, g, sx16(g_u16(ctx, own + SD_SLOT_REF)));
                        /* the HP crosses half of the effective HP */
                        if ((s32)((u32)hp_slot << 1) >= max_hp && (s32)((u32)hp_res << 1) < max_hp &&
                            g_s32(ctx, sp + L_SUBJ_SELF) == 2)
                            speech(ctx, sp + L_SPEECH_SELF, 6);
                    }
                    {
                        const s32 change = hp_res - hp_slot;
                        if (change >= 5) {                /* an HP change of 5 or more */
                            if (g_u32(ctx, sp + L_ATK_OWNER) != 0) {
                                const s32 s = g_s32(ctx, sp + L_SUBJ_ATK);
                                if (s == 2)      speech(ctx, sp + L_SPEECH_ATK, 4);
                                else if (s == 1) speech(ctx, sp + L_SPEECH_ATK, 0xB);
                            }
                            if (g_s32(ctx, sp + L_SUBJ_SELF) == 2) speech(ctx, sp + L_SPEECH_SELF, 5);
                        }
                        if (change == 0 && !any_pos) {    /* no HP change: the guard / counter lines */
                            const s32 s = g_s32(ctx, sp + L_SUBJ_SELF);
                            if (s == 2) {
                                if (g_s32(ctx, sp + L_CNT_GUARD) > 0) speech(ctx, sp + L_SPEECH_SELF, 7);
                            } else if (s == 1) {
                                if (g_s32(ctx, sp + L_CNT_COUNTER) > 0) speech(ctx, sp + L_SPEECH_SELF, 0xA);
                            }
                        }
                    }
                }
            next:
                if (g_u32(ctx, sp + P56_CC_DONE) == 0) g_w32(ctx, sp + L_ALL_DONE, 0);
            }

            if (g_s32(ctx, sp + L_ANY_RESULT) != 0 || defender != 0) {
                s32 rumble_a = 0, rumble_b = 0;
                if (g_s32(ctx, sp + L_DESTROYED) != 0) {
                    if (!quiet) {
                        push_cmd(ctx, fig, 3, 0x20);
                        push_cmd(ctx, fig, 3, 0x40);
                    } else {
                        guest_call(ctx, K_Card_QueryIfNotFlag, fig, 0x20u);
                    }
                    rumble_a = g_s32(ctx, K_RumbleKillA);
                    rumble_b = g_s32(ctx, K_RumbleKillB);
                } else if (!diff_pos && !diff_neg &&
                           (g_s32(ctx, sp + L_NO_TARGET) != 0 || (g_s32(ctx, sp + L_ALL_DONE) != 0 && !cond_changed))) {
                    /* nothing changed: a miss */
                    if (g_s32(ctx, sp + L_ALL_DONE) != 0 && !cond_changed && g_s32(ctx, sp + L_ATTACKER) == 0 &&
                        (defender != 0 || (flags & 0x10))) {
                        if (!quiet)
                            guest_call(ctx, K_Fig_SpawnDamageNumbersSplit, fig, 0xFFFFFFFFu, 1u, 0u, 0xFu, 0x3Cu, 1u);
                        if (attacker != 0) {
                            const s32 m = (s32)guest_call(ctx, K_Fig_GetModuleForSlot, attacker);
                            u32 se;
                            if (m == 2)      se = 0x40038F48u;
                            else if (m == 3) se = 0x40038F49u;
                            else             se = 0x40038F47u;
                            guest_call(ctx, K_Fig_PlaySeAtPos, fig, se, 0u);
                        }
                    }
                } else {
                    if (diff_neg) {
                        if (!quiet) push_cmd(ctx, fig, 3, 0x20000);
                    } else if (diff_pos || cond_changed) {
                        if (!quiet) {
                            if (g_s32(ctx, sp + L_ATTACKER) != 0) push_cmd(ctx, fig, 0, 8);
                            push_cmd(ctx, fig, 3, 0x20);
                        }
                        rumble_a = g_s32(ctx, K_RumbleHitA);
                        rumble_b = g_s32(ctx, K_RumbleHitB);
                    }
                    guest_call(ctx, vfn(ctx, fig, VF_DAMAGE_REACT), fig);
                }
                if (rumble_a != 0) {
                    const s32 pl = g_s8(ctx, sd8(ctx, own_slot(ctx, fig)) + SD_PLAYER);
                    if (guest_call(ctx, K_Battle_PlayerQueryIfPresent, (u32)pl) == 0 && !quiet) {
                        const s32 pl2 = g_s8(ctx, sd8(ctx, own_slot(ctx, fig)) + SD_PLAYER);
                        guest_call(ctx, K_Rumble_QueueEvent13, sx16((u32)rumble_a), sx16((u32)rumble_b), (u32)pl2);
                    }
                }
                if (attacker != fig && attacker != 0 && ((flags & 0x10) || defender != 0) && !quiet) {
                    /* turn to face the attacker */
                    guest_call(ctx, K_Fig_GetPosAndYaw, fig, attacker, sp + P56_FACE_X, sp + P56_FACE_Y);
                    push_pos(ctx, fig, 5, g_f32(ctx, sp + P56_FACE_X), g_f32(ctx, sp + P56_FACE_Y));
                }
            }
            if (quiet) guest_call(ctx, K_Object_Set1cReturn1, act, 0u);
        }

        /* busy while the animation runs, or while a global effect / timer is active */
        if ((keep_busy || guest_call(ctx, K_Global_Test3fbc) != 0 || guest_call(ctx, K_Global_Test4000) != 0) &&
            g_s32(ctx, sp + L_NO_TARGET) == 0)
            result = 1;
    }

done:
    ctx->gpr[3] = result;
    ctx->fpr[31] = save31_0;
    ctx->ps1[31] = (f64)(f32)save31_1;
    port_frame_leave(ctx, A500_FRAME);
}
