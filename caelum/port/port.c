/* port.c - the table of ported functions; see port.h. */
#include "port.h"
#include "../runtime/host_gfx.h"
#include "leaves_gen.h"      /* generated leaf ports (tools/leafgen.py) */
#include "generated/ports_protos.h"      /* cluster ports (tools/portmerge.py) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { u32 addr; void (*fn)(CPUState*); const char* name; unsigned long long calls; } Port;

/* The stack frame an ORIGINAL sets up (tools/frameinfo.py -> generated/ports_frames.inc), replayed before its
 * port runs so the words the original leaves in memory (back chain, saved LR, spilled callee-saved
 * registers) are there too. See port.h (port_frame_enter) and tools/frameinfo.py. */
typedef struct { u8 kind, reg; s16 off; } PortFrameOp;
typedef struct { u32 addr; u16 size, nops; PortFrameOp op[40]; } PortFrame;
static const PortFrame port_frames[] = {
#include "generated/ports_frames.inc"
};

int port_wf_depth;
u32 port_wf_caller[32], port_wf_size[32];
unsigned char port_wf_made[32], port_wf_used[32];

/* tools/gen_fast_dispatch.py reads the 0x80xxxxxx literals of this file too (hook addresses) */
static Port ports[] = {
    { 0x8024A940u, port_Combat_ApplyDamageModifiers, "PSO3_Combat_ApplyDamageModifiers", 0 },
    { 0x8023792Cu, port_Card_ApplyOneHit,            "PSO3_Card_ApplyOneHit", 0 },
    { 0x80237C14u, port_Card_ApplyDamage,            "PSO3_Card_ApplyDamage", 0 },
    { 0x80236868u, port_Card_GetDefense,             "PSO3_Card_GetDefense", 0 },
    { 0x8023638Cu, port_Card_ComputeDamageComponents, "PSO3_Card_ComputeDamageComponents", 0 },
    { 0x802456E8u, port_Combat_TryPreventLethal,     "PSO3_Combat_TryPreventLethal", 0 },
    { 0x802384B0u, port_Card_OnDestroyed,            "PSO3_Card_OnDestroyed", 0 },
    { 0x80244318u, port_Combat_ResolveInterceptor,   "PSO3_Combat_ResolveInterceptor", 0 },
    { 0x80236534u, port_Card_FindStatusSlot,         "PSO3_Card_FindStatusSlot", 0 },
    { 0x80236614u, port_Card_QueryStatusEffect,      "PSO3_Card_QueryStatusEffect", 0 },
    { 0x80236A64u, port_Card_SetHP,                  "PSO3_Card_SetHP", 0 },
    { 0x802369ACu, port_Team_SyncSharedHP,           "PSO3_Team_SyncSharedHP", 0 },
    { 0x80238980u, port_Card_TickStatusEffects,      "PSO3_Card_TickStatusEffects", 0 },
    { 0x80236D80u, port_Card_ComputeIncomingPower,   "PSO3_Card_ComputeIncomingPower", 0 },
    { 0x80237F78u, port_Attack_Execute,              "PSO3_Attack_Execute", 0 },
    { 0x80238904u, port_CardState_ClearGuardFlags,   "PSO3_CardState_ClearGuardFlags", 0 },
    { 0x80236EE8u, port_Card_ComputeAttackPower,     "PSO3_Card_ComputeAttackPower", 0 },
    { 0x80236638u, port_Card_ApplyStatusSlot,        "PSO3_Card_ApplyStatusSlot", 0 },
    { 0x80236B04u, port_Battle_RefreshAllCards,      "PSO3_Battle_RefreshAllCards", 0 },
    { 0x80236BA0u, port_Battle_UpdateTargetableFlags, "PSO3_Battle_UpdateTargetableFlags", 0 },
    { 0x80238220u, port_Attack_Finalize,             "PSO3_Attack_Finalize", 0 },
    { 0x802382D4u, port_Attack_DeclareTargets,       "PSO3_Attack_DeclareTargets", 0 },
    { 0x80236188u, port_Card_SetHPAndMax, "PSO3_Object_Set20And1c", 0 },
    { 0x80236194u, port_Card_IsCombatant, "PSO3_Card_IsCombatant", 0 },
    { 0x802361D0u, port_Card_RecordLossCounters, "PSO3_Card_RecordLossCounters", 0 },
    { 0x802362CCu, port_Card_ResetAttackState, "PSO3_Card_ResetAttackState", 0 },
    { 0x80236300u, port_Card_BeginTurn, "PSO3_CardAbility_ExecuteForTurnPlayer_Thunk", 0 },
    { 0x8023633Cu, port_Card_PrepareAndApply, "PSO3_CardAbility_PrepareAndApply_Thunk", 0 },
    { 0x8023636Cu, port_Card_GetSide, "PSO3_Card_GetSide", 0 },
    { 0x80236374u, port_Card_IsSpecies15, "PSO3_Card_CheckSlot96Equals15", 0 },
    { 0x802364D0u, port_Card_GetSession, "PSO3_Card_GetSession", 0 },
    { 0x802364D8u, port_Card_FindBestStatusSlot, "PSO3_Card_FindBestStatusSlot_BROKEN", 0 },
    { 0x80237680u, port_Card_ReplicateStatusSlots, "PSO3_Card_ReplicateStatusSlots", 0 },
    { 0x80237794u, port_Card_ReplicateState, "PSO3_Card_ReplicateState", 0 },
    { 0x80238200u, port_Card_SetField62, "PSO3_Object_SetField62", 0 },
    { 0x802387CCu, port_Card_ClearFlags700, "PSO3_Object_Clear50Bits", 0 },
    { 0x802387DCu, port_Card_ResolvePersistence, "PSO3_CardAbility_ResolvePersistenceAndPower", 0 },
    { 0x80238A58u, port_CardState_ResetAndRef, "PSO3_CardState_ResetAndRef", 0 },
    { 0x80238AB4u, port_Card_GetInstanceId, "PSO3_Card_GetInstanceId", 0 },
    { 0x80238ABCu, port_Card_Move, "PSO3_Battle_SendCmd2CWithCost", 0 },
    { 0x80238C40u, port_Card_CanMoveTo, "PSO3_Card_CanMoveWithReachCopy", 0 },
    { 0x80238CF0u, port_LiveCard_FillCardEntry, "PSO3_LiveCard_FillCardEntry", 0 },
    { 0x80238D7Cu, port_Card_TestFlags, "PSO3_Object_Mask50", 0 },
    { 0x80238D88u, port_Card_GetPlayerSlot, "PSO3_Card_GetPlayerSlot", 0 },
    { 0x80238D90u, port_Card_GetDefRecord, "PSO3_Card_GetDefRecord", 0 },
    { 0x80238D98u, port_Card_GetMaxHP, "PSO3_Card_GetMaxHP", 0 },
    { 0x80238DA0u, port_Card_GetHP, "PSO3_Card_GetHP", 0 },
    { 0x8024E558u, port_Mem_Zero9C, "PSO3_Mem_ZeroThunkM", 0 },
    { 0x8024E580u, port_Def_TestBits, "PSO3_BitSet_Test", 0 },
    { 0x8024E598u, port_Def_ClearBits, "PSO3_Object_Clear8", 0 },
    { 0x8024E5A8u, port_Def_SetBits, "PSO3_Object_Or8", 0 },
    { 0x8024E5B8u, port_Def_AddDefenseCard, "PSO3_Card_AddTargetId", 0 },
    { 0x8024E634u, port_Def_AddAttacker, "PSO3_List_Append36Short2", 0 },
    { 0x8024E668u, port_Def_ClearDefenseCards, "PSO3_Record_InitTargets", 0 },
    { 0x8024E698u, port_Def_ClearAttackers, "PSO3_Record_Init36Minus1B", 0 },
    { 0x8024E6C4u, port_Def_ResetAndZero, "PSO3_CardRef_ResetAndZero", 0 },
    { 0x8024E708u, port_Def_Reset, "PSO3_CardRef_Reset", 0 },
    { 0x8024E758u, port_Atk_StampTurn, "PSO3_Object_SetByte1b", 0 },
    { 0x8024E78Cu, port_Atk_CanExecute, "PSO3_Card_CanExecuteAttack", 0 },
    { 0x8024E7DCu, port_Atk_TestBits, "PSO3_BitSet_TestAt24", 0 },
    { 0x8024E7F4u, port_Atk_ClearBits, "PSO3_BitSet_ClearAt24", 0 },
    { 0x8024E804u, port_Atk_SetBits, "PSO3_BitSet_SetAt24", 0 },
    { 0x8024E814u, port_Atk_ClassifyAction, "PSO3_Card_GetRecordByIdResolved_Thunk", 0 },
    { 0x8024E8B4u, port_Atk_AddActionCard, "PSO3_BitSet_SetAt24_Thunk", 0 },
    { 0x8024E920u, port_Atk_AddTarget, "PSO3_List_Append36Short", 0 },
    { 0x8024E954u, port_Atk_ClearTargets, "PSO3_Record_InitPlus28", 0 },
    { 0x8024E97Cu, port_Atk_ZeroPower, "PSO3_Card_ZeroAttackPowerBlock", 0 },
    { 0x8024E9ACu, port_Atk_ResetAndZero, "PSO3_CardState_ResetAndZero", 0 },
    { 0x8024E9E8u, port_Atk_Reset, "PSO3_CardState_Reset", 0 },
    { 0x802431B0u, port_BattlePkt_Init09, "PSO3_ActionCtx_PrepareExecWithGlobal", 0 },
    { 0x80243240u, port_Pose_Clear, "PSO3_Struct_Clear3Bytes", 0 },
    { 0x80243254u, port_Rules_TestByte38, "PSO3_Object_TestByte38", 0 },
    { 0x8024326Cu, port_Card_RenumberStatusSlots, "PSO3_Card_SortStatusSlotsByRank", 0 },
    { 0x80243364u, port_Card_GetBoardPose, "PSO3_Card_GetBoardPose", 0 },
    { 0x8024346Cu, port_Card_IsStatusBlocked, "PSO3_Card_IsStatusBlocked", 0 },
    { 0x802436D4u, port_Battle_ResolveCardRefOrReport, "PSO3_Battle_ResolveCardRefOrReport", 0 },
    { 0x8024376Cu, port_Range_ResolveRangeId, "PSO3_Range_ResolveRangeId", 0 },
    { 0x802437E8u, port_Card_RemoveEffectsFromSource, "PSO3_CardAbility_RemoveEffect_Thunk", 0 },
    { 0x8024386Cu, port_Battle_RemoveEffectsFromSource, "PSO3_Session_GetStoryCharacterRecord", 0 },
    { 0x80244110u, port_Card_CheckDestroyed, "PSO3_Card_CheckDestroyed", 0 },
    { 0x8024416Cu, port_Battle_SendCardEvent7E, "PSO3_Battle_SendCardEvent7E", 0 },
    { 0x80244200u, port_Player_HasStatus48, "PSO3_Player_HasDicePlusOneEffect", 0 },
    { 0x80244E64u, port_Card_ShouldBeDestroyed, "PSO3_Card_ShouldBeDestroyed", 0 },
    { 0x8024506Cu, port_StatusSlot_IsFromTrigger2021, "PSO3_Card_GetRecordByIdResolved_Thunk2", 0 },
    { 0x80245F68u, port_CardAbility_NotifyEvent, "PSO3_CardAbility_NotifyEvent", 0 },
    { 0x80245FE4u, port_CardAbility_BroadcastEvent, "PSO3_CardAbility_BroadcastEvent", 0 },
    { 0x802391BCu, port_StatusSlot_Clear, "PSO3_Struct10_Clear", 0 },
    { 0x80243924u, port_CardAbility_RemoveEffect, "PSO3_CardAbility_RemoveEffect", 0 },
    { 0x80243E18u, port_Card_IsImmuneOnTeam, "PSO3_Card_IsImmuneOnTeam", 0 },
    { 0x80244038u, port_Ability_ApplyMultiplierR, "PSO3_Ability_ApplyMultiplierR", 0 },
    { 0x80244EDCu, port_CardAbility_EvaluatePersistence, "PSO3_CardAbility_EvaluatePersistence", 0 },
    { 0x80245138u, port_Card_ApplySlotDivisors, "PSO3_Card_ApplySlotDivisors", 0 },
    { 0x802451E0u, port_Card_ApplySlotMultipliers, "PSO3_Card_ApplySlotMultipliers", 0 },
    { 0x80245278u, port_Card_SweepLapsedEffects, "PSO3_Card_SweepLapsedEffects", 0 },
    { 0x80245370u, port_Battle_SweepAllLapsedEffects, "PSO3_Battle_SweepAllLapsedEffects", 0 },
    { 0x802454ACu, port_CardAbility_PrepareAndApply, "PSO3_CardAbility_PrepareAndApply", 0 },
    { 0x80245570u, port_CardAbility_TurnEvents, "PSO3_CardAbility_ExecuteForTurnPlayerAlt", 0 },
    { 0x80245914u, port_Combat_ApplySupportBonus, "PSO3_Combat_ApplySupportBonus", 0 },
    { 0x80245B48u, port_CardAbility_ApplySlotEffect, "PSO3_CardAbility_ApplySlotEffect", 0 },
    { 0x80246088u, port_StatusSlot_GetAbility, "PSO3_Card_GetRecordByIdResolved_Thunk3", 0 },
    { 0x802460F0u, port_CardEffect_NullifyVsSpecies, "PSO3_CardEffect_NullifyVsSpecies", 0 },
    { 0x802480D0u, port_StatusSlot_Copy, "PSO3_StatusSlot_Copy", 0 },
    { 0x8024813Cu, port_CardEffect_Apply_Thunk, "PSO3_CardEffect_Apply_Thunk", 0 },
    { 0x8024815Cu, port_Battle_SendCardStatsEvent, "PSO3_Battle_SendCardStatsEvent", 0 },
    { 0x8024825Cu, port_Card_NotifyStatChange, "PSO3_Card_NotifyStatChange", 0 },
    { 0x802492E4u, port_Card_FindStatusSlotEx, "PSO3_Card_FindStatusSlotEx", 0 },
    { 0x802493FCu, port_StatusSlot_IsSourceSuppressed, "PSO3_StatusSlot_IsSourceSuppressed", 0 },
    { 0x80249454u, port_Card_HasStatusFromOtherSource, "PSO3_Card_HasStatusEffectFromOtherSource", 0 },
    { 0x8024A5A4u, port_Battle_RecalcAtkLevel, "PSO3_Battle_RecalcAtkLevel", 0 },
    { 0x8024B170u, port_Card_GetOwnStoryCharacter, "PSO3_Card_GetStoryCharacterForSession", 0 },
    { 0x80249928u, port_CardAbility_OnAttackDeclared, "PSO3_CardAbility_Execute", 0 },
    { 0x8024AB2Cu, port_CardAbility_OnDestroyed, "PSO3_CardAbility_ExecuteAndSendEvent7E", 0 },
    { 0x8024B058u, port_Action_BuildDefense, "PSO3_ActionCtx_BuildRemappedPair", 0 },
    { 0x8024B1A8u, port_Action_BuildAttack, "PSO3_ActionCtx_BuildRemapped", 0 },
    { 0x8024B2A0u, port_CardAbility_ApplyLinkStatuses, "PSO3_CardAbility_ApplyLinkStatuses", 0 },
    { 0x8024B598u, port_CardAbility_FireEvent1, "PSO3_CardAbility_ApplyToStoryCharacter", 0 },
    { 0x80249B1Cu, port_CardAbility_OnTurnPlayerAttack, "PSO3_CardAbility_ExecuteForTurnPlayer", 0 },
    { 0x80249D24u, port_CardAbility_QueuedEvent0A, "PSO3_CardAbility_BroadcastEvent_Base0a", 0 },
    { 0x80249F34u, port_CardAbility_QueuedEvent3D, "PSO3_CardAbility_BroadcastEvent_Base22", 0 },
    { 0x8024A244u, port_CardAbility_AttackEvent03, "PSO3_CardAbility_ExecuteWithStatus", 0 },
    { 0x8024AC5Cu, port_CardAbility_AttackEvent02, "PSO3_CardAbility_BroadcastEvent_Base02", 0 },
    { 0x8024AFA4u, port_CardAbility_DefenseCardsEvent01, "PSO3_CardAbility_BroadcastEvent_Base01", 0 },
    { 0x8024B380u, port_CardAbility_QueuedActionCards, "PSO3_CardAbility_BroadcastEvent_Queued01", 0 },
    { 0x802450E8u, port_Float_Round, "PSO3_Float_Round", 0 },
    { 0x8024510Cu, port_Float_AddAndRound, "PSO3_Float_AddAndRound", 0 },
    { 0x802494BCu, port_Magnitude_NextToken, "PSO3_MagnitudeExpr_NextToken", 0 },
    { 0x80249690u, port_CardAbility_ParseMagnitude, "PSO3_CardAbility_ParseMagnitude", 0 },
    { 0x8024CB78u, port_CardAbility_RunTrigger, "PSO3_CardAbility_ApplyAbnormalStatus", 0 },
    { 0x8024D16Cu, port_Board_CountSameCardId, "PSO3_Board_CountSameCardId", 0 },
    { 0x8024D218u, port_Board_MaxIncomingPower, "PSO3_Board_MaxChannelValue", 0 },
    { 0x8024D308u, port_Board_CountPlayedWithEffect, "PSO3_Board_CountMatchingAllPlayers", 0 },
    { 0x8024D3B8u, port_Card_CountPlayedWithEffect, "PSO3_CardCount_AttachedByAbilityOpcode", 0 },
    { 0x8024D4F0u, port_Select_AllSetCards, "PSO3_CardAbility_SelectAllBoardCards", 0 },
    { 0x8024D57Cu, port_Select_DamagedByLastHit, "PSO3_CardAbility_SelectDamagedThisAttack", 0 },
    { 0x8024D6A0u, port_Select_ByHPRange, "PSO3_CardAbility_SelectByHPRange", 0 },
    { 0x8024D78Cu, port_Select_WithoutPassThrough, "PSO3_CardAbility_SelectCardsWithoutPassThrough", 0 },
    { 0x8024D874u, port_Select_WithPassThrough, "PSO3_CardAbility_SelectCardsWithPassThrough", 0 },
    { 0x8024D95Cu, port_Select_ByStatus, "PSO3_CardAbility_SelectByStatusEffect", 0 },
    { 0x8024DBACu, port_Select_Wounded, "PSO3_CardAbility_SelectWoundedCards", 0 },
    { 0x8024DC98u, port_Select_TeamSetCards, "PSO3_CardAbility_SelectAlliedCreatures", 0 },
    { 0x8024DD58u, port_Select_TeamCards, "PSO3_CardAbility_SelectTeamCards", 0 },
    { 0x8024DE74u, port_Select_BySpecies, "PSO3_CardAbility_SelectBySpecies", 0 },
    { 0x8024DFB4u, port_Select_StoryCharactersBySpecies, "PSO3_CardAbility_SelectSCsBySpecies", 0 },
    { 0x8024E03Cu, port_Select_PlayerStoryCharacter, "PSO3_CardAbility_SelectPlayerSC", 0 },
    { 0x8024E090u, port_Select_ActionCardIfType2or3, "PSO3_CardAbility_SelectTargetIfActionOrAssist", 0 },
    { 0x8024E110u, port_Select_ActionCardWithHolder, "PSO3_CardAbility_SelectTargetPlusOwnerSC", 0 },
    { 0x8024E1CCu, port_Select_ByCostRange, "PSO3_CardAbility_SelectByCostRange", 0 },
    { 0x8024E284u, port_Select_KeepInRange, "PSO3_CardAbility_FilterTargetsPostPass", 0 },
    { 0x8024E3C4u, port_SC_LookupAffinityPair, "PSO3_SC_LookupAffinityPair", 0 },
    { 0x802483ECu, port_CardAbility_BuildVariables, "PSO3_CardAbility_BuildVariables", 0 },
    { 0x80248968u, port_CardCond_Evaluate, "PSO3_CardCond_Evaluate", 0 },
    /* port 153: the dd5 B418 difference was the condition filter's swapped arg2/arg3 (fixed
     * together with four smaller per-mode fixes; see README) */
    { 0x8024B608u, port_CardAbility_ResolveTargets, "PSO3_CardAbility_ResolveTargets", 0 },
    { 0x802461CCu, port_CardEffect_Apply, "PSO3_CardEffect_Apply", 0 },
    /* rendering: the Ninja matrix stack (ninja.c) */
    { 0x80386F90u, port_Nj_CalcPoint, "PSO3_Nj_CalcPoint", 0 },
    { 0x80386FE8u, port_Nj_GetMatrix, "PSO3_Nj_GetMatrix", 0 },
    { 0x803871E0u, port_Nj_Scale, "PSO3_Nj_Scale", 0 },
    { 0x80387358u, port_Nj_UnitMatrix, "PSO3_Nj_UnitMatrix", 0 },
    { 0x80387898u, port_Nj_RotateY, "PSO3_Nj_RotateY", 0 },
    { 0x80387920u, port_Nj_RotateZ, "PSO3_Nj_RotateZ", 0 },
    { 0x803879A8u, port_Nj_SetMatrix, "PSO3_Nj_SetMatrix", 0 },
    { 0x80387CA8u, port_Nj_TranslateM, "PSO3_Nj_TranslateM", 0 },
    { 0x80387D2Cu, port_Nj_RotateX, "PSO3_Nj_RotateX", 0 },
    { 0x80387DB4u, port_Nj_MultiMatrix, "PSO3_Nj_MultiMatrix", 0 },
    { 0x80387E78u, port_Nj_PushMatrixFrom, "PSO3_Nj_PushMatrixFrom", 0 },
    { 0x80387EE0u, port_Nj_PopMatrixN, "PSO3_Nj_PopMatrixN", 0 },
    { 0x803881B4u, port_Nj_PushMatrix, "PSO3_Nj_PushMatrix", 0 },
    { 0x80388200u, port_Nj_PopMatrix, "PSO3_Nj_PopMatrix", 0 },
    { 0x80388228u, port_Nj_ScaleV, "PSO3_Nj_ScaleV", 0 },
    { 0x80388288u, port_Nj_Translate, "PSO3_Nj_Translate", 0 },
    /* rendering: the game's GX quad helpers (gxquad.c) */
    { 0x802D29B0u, port_Gx_Write3Floats, "PSO3_Gx_Write3Floats", 0 },
    { 0x802D2994u, port_Gx_Write2Floats, "PSO3_Gx_Write2Floats", 0 },
    { 0x802D29A4u, port_Gx_WriteWord, "PSO3_Gx_WriteWord", 0 },
    { 0x802D1AD4u, port_Gx_DrawQuadList, "PSO3_Gx_DrawQuadList", 0 },
    { 0x802D1DD8u, port_TCFigureEffect_DrawQuad, "PSO3_TCFigureEffect_DrawQuad", 0 },
    { 0x802D1C90u, port_TCFigureEffect_DrawGradientQuad, "PSO3_TCFigureEffect_DrawGradientQuad", 0 },
    /* rendering: Ninja math + the draw path (ninja.c, ninja_draw.c) */
    { 0x80387CD4u, port_Nj_TranslateCore, "PSO3_Nj_TranslateCore", 0 },
    { 0x8038732Cu, port_Nj_MatrixIdentityPS, "PSO3_Nj_MatrixIdentityPS", 0 },
    { 0x80384780u, port_Nj_Sin, "PSO3_Nj_Sin", 0 },
    { 0x8038479Cu, port_Nj_Cos, "PSO3_Nj_Cos", 0 },
    { 0x8038D670u, port_Nj_DrawSpriteQuad, "PSO3_Nj_DrawSpriteQuad", 0 },
    { 0x80389BF0u, port_Nj_DrawModel, "PSO3_Nj_DrawModel", 0 },
    { 0x80389B50u, port_Nj_DrawObject, "PSO3_Nj_DrawObject", 0 },
    { 0x8038AAA0u, port_Nj_SetVertexArrays, "PSO3_Nj_SetVertexArrays", 0 },
    /* rendering: drawing a Ninja model (ninja_model.c) */
    { 0x8038ABBCu, port_Nj_DrawModelMeshes, "PSO3_Nj_DrawModelMeshes", 0 },
    { 0x8038AEC8u, port_Nj_LoadMatricesToGX, "PSO3_Nj_LoadMatricesToGX", 0 },
    { 0x8038992Cu, port_Nj_BeginModelBatch, "PSO3_Nj_BeginModelBatch", 0 },
    { 0x80389AA4u, port_Nj_FlushModelBatch, "PSO3_Nj_FlushModelBatch", 0 },
    { 0x80389A70u, port_Nj_FlushBatchIfAny, "Nj_unnamed_80389A70", 0 },
    { 0x80389BC8u, port_Nj_DrawObjectNodeCB, "PSO3_Nj_DrawObjectNodeCB", 0 },
    { 0x8038AD5Cu, port_Nj_DrawBegin, "Nj_unnamed_8038AD5C", 0 },
    { 0x8038AE50u, port_Nj_DrawEnd, "Nj_unnamed_8038AE50", 0 },
    /* rendering: a mesh material (ninja_material.c) */
    { 0x8038A4F8u, port_Nj_ApplyMeshMaterial, "PSO3_Nj_ApplyMeshMaterial", 0 },
    /* rendering: 2D drawing and the fog (ninja_2d.c) */
    { 0x8039190Cu, port_Nj_Draw2DSprites, "PSO3_Nj_Draw2DSprites", 0 },
    { 0x80391318u, port_Nj_Load2DScreenMatrix, "PSO3_Nj_Load2DScreenMatrix", 0 },
    { 0x80391630u, port_Nj_Set2DVertexFormat, "PSO3_Nj_Set2DVertexFormat", 0 },
    { 0x80391468u, port_Nj_Begin2DOpaque, "PSO3_Nj_Begin2DOpaque", 0 },
    { 0x8039148Cu, port_Nj_Begin2DBlend, "PSO3_Nj_Begin2DBlend", 0 },
    { 0x80391218u, port_Nj_FogSetEnabled1, "PSO3_Nj_FogSetEnabled1", 0 },
    { 0x80391224u, port_Nj_FogSetEnabled0, "PSO3_Nj_FogSetEnabled0", 0 },
    { 0x80391230u, port_Nj_FogSetColor, "PSO3_Nj_FogSetColor", 0 },
    { 0x80391264u, port_Nj_FogSetRange, "PSO3_Nj_FogSetRange", 0 },
    { 0x80391270u, port_Nj_FogSetMode, "PSO3_Nj_FogSetMode", 0 },
    { 0x80391278u, port_Nj_FogApply, "PSO3_Nj_FogApply", 0 },
    /* rendering: the model batch, the object tree, the GX state cache (ninja_model.c) */
    { 0x80389950u, port_Nj_QueueModel, "PSO3_Nj_QueueModel", 0 },
    { 0x8038AB78u, port_Nj_CacheSync, "Nj_unnamed_8038AB78", 0 },
    { 0x80389C40u, port_Nj_MatLookup, "Nj_unnamed_80389C40", 0 },
    { 0x8038B0F0u, port_Nj_SetRotation, "Nj_unnamed_8038B0F0", 0 },
    { 0x8038B140u, port_Nj_TransformObjectTree, "PSO3_Nj_TransformObjectTree", 0 },
    /* rendering: the 2D state helpers (ninja_2d.c) */
    { 0x8038B494u, port_Nj_ApplyBlendMode, "PSO3_Nj_ApplyBlendMode", 0 },
    { 0x80391420u, port_Nj_2DOpaqueState, "Nj_unnamed_80391420", 0 },
    { 0x80391444u, port_Nj_2DBlendState, "Nj_unnamed_80391444", 0 },
    { 0x80391748u, port_Nj_2DOpaqueSetup, "Nj_unnamed_80391748", 0 },
    { 0x8039176Cu, port_Nj_2DBlendSetup, "Nj_unnamed_8039176C", 0 },
    { 0x803915B8u, port_Nj_2DFormatUntextured, "Nj_unnamed_803915B8", 0 },
    { 0x803916D0u, port_Nj_2DChannels, "Nj_unnamed_803916D0", 0 },
    { 0x80391790u, port_Nj_2DTevUntextured, "Nj_unnamed_80391790", 0 },
    { 0x803917D4u, port_Nj_2DTev, "Nj_unnamed_803917D4", 0 },
    { 0x803918A8u, port_Nj_2DNoTexGen, "Nj_unnamed_803918A8", 0 },
    { 0x803918CCu, port_Nj_2DTexGen, "Nj_unnamed_803918CC", 0 },
    /* rendering: the material command handlers (ninja_matcmd.c) */
    { 0x8038A284u, port_Nj_MatVtxAttrFmt, "Nj_unnamed_8038A284", 0 },
    { 0x80389C30u, port_Nj_Field2, "Nj_unnamed_80389C30", 0 },
    { 0x80389C7Cu, port_Nj_MatVtxDesc, "Nj_unnamed_80389C7C", 0 },
    { 0x80389D08u, port_Nj_MatChannel, "Nj_unnamed_80389D08", 0 },
    { 0x80389E14u, port_Nj_MatCounts, "Nj_unnamed_80389E14", 0 },
    { 0x8038A254u, port_Nj_MatBlend, "Nj_unnamed_8038A254", 0 },
    { 0x8038A080u, port_Nj_MatColour, "Nj_unnamed_8038A080", 0 },
    { 0x8038A1D4u, port_Nj_MatColour2, "Nj_unnamed_8038A1D4", 0 },
    { 0x8038A214u, port_Nj_MatColour3, "Nj_unnamed_8038A214", 0 },
    { 0x8038A2F8u, port_Nj_MatTexture, "Nj_unnamed_8038A2F8", 0 },
    { 0x8038A350u, port_Nj_MatTevStage, "Nj_unnamed_8038A350", 0 },
    { 0x8038A424u, port_Nj_MatTexGen, "Nj_unnamed_8038A424", 0 },
    /* rendering: more of the matrix stack (ninja.c) */
    { 0x80388080u, port_Nj_RotateXYZ, "PSO3_Nj_RotateXYZ", 0 },
    { 0x8038706Cu, port_Nj_InvertMatrix, "PSO3_Nj_InvertMatrix", 0 },
    { 0x803910DCu, port_Nj_CurrentToColumnMajor, "Nj_unnamed_803910DC", 0 },
    /* rendering: draw-state setters (ninja_state.c) */
    { 0x80390FF8u, port_Nj_LoadTexNum, "PSO3_Nj_LoadTexNum", 0 },
    { 0x8038D904u, port_Nj_SetSpriteTexAndColor, "PSO3_Nj_SetSpriteTexAndColor", 0 },
    { 0x8038D954u, port_Nj_SetColorARGB, "PSO3_Nj_SetColorARGB", 0 },
    { 0x8038D610u, port_Nj_Begin2D, "PSO3_Nj_Begin2D", 0 },
    { 0x8038D650u, port_Nj_End2D, "PSO3_Nj_End2D", 0 },
    { 0x8038D51Cu, port_Nj_SetConstantAttr, "PSO3_Nj_SetConstantAttr", 0 },
    { 0x8038D528u, port_Nj_SetConstantMaterial, "PSO3_Nj_SetConstantMaterial", 0 },
    { 0x8038B390u, port_Nj_ColorBlendingMode, "PSO3_Nj_ColorBlendingMode", 0 },
    /* rendering: the lights (ninja_state.c) */
    { 0x8038DA0Cu, port_Nj_SetLightAmbient, "PSO3_Nj_SetLightAmbient", 0 },
    { 0x8038DBA8u, port_Nj_SetLightColor, "PSO3_Nj_SetLightColor", 0 },
    { 0x8038DC78u, port_Nj_SetLightVector, "PSO3_Nj_SetLightVector", 0 },
    { 0x8038DD3Cu, port_Nj_LoadLight, "PSO3_Nj_LoadLight", 0 },
    /* rendering: the matrix/vector helpers (ninja.c) */
    { 0x80386FBCu, port_Nj_CalcPoints, "PSO3_Nj_CalcPoints", 0 },
    { 0x80387438u, port_Nj_CalcVector, "PSO3_Nj_CalcVector", 0 },
    { 0x80387DF0u, port_Nj_MultiMatrixPre, "PSO3_Nj_MultiMatrixPre", 0 },
    { 0x80387300u, port_Nj_TranslateV, "PSO3_Nj_TranslateV", 0 },
    { 0x80387F0Cu, port_Nj_CalcPointCur, "PSO3_Nj_CalcPointCur", 0 },
    { 0x80388018u, port_Nj_CalcVectorCur, "PSO3_Nj_CalcVectorCur", 0 },
    /* rendering: the viewport, the env-map draw begin/end (ninja_state.c) */
    { 0x8038B558u, port_Nj_ApplyViewport, "PSO3_Nj_ApplyViewport", 0 },
    { 0x80392DB0u, port_Nj_AlphaRef, "Nj_unnamed_80392DB0", 0 },
    { 0x80393774u, port_Nj_EnvMapBegin, "PSO3_Nj_EnvMapBegin", 0 },
    { 0x80393888u, port_Nj_EnvMapEnd, "PSO3_Nj_EnvMapEnd", 0 },
    /* rendering: the Vec3 helpers (ninja.c) */
    { 0x80386F6Cu, port_Nj_Vec3_Add, "PSO3_Nj_Vec3_Add", 0 },
    { 0x803879F4u, port_Nj_Vec3_Sub, "PSO3_Nj_Vec3_Sub", 0 },
    { 0x80387044u, port_Nj_Vec3_Dot, "PSO3_Nj_Vec3_Dot", 0 },
    { 0x80387384u, port_Nj_Vec3_LengthSq, "PSO3_Nj_Vec3_LengthSq", 0 },
    { 0x8038725Cu, port_Nj_Vec3_Length, "PSO3_Nj_Vec3_Length", 0 },
    { 0x80387E3Cu, port_Nj_Vec3_Normalize, "PSO3_Nj_Vec3_Normalize", 0 },
    /* rendering: the env-map object draw, indexed strips (ninja_state.c) */
    { 0x80393ADCu, port_Nj_DrawObjectEnvMap, "PSO3_Nj_DrawObjectEnvMap", 0 },
    { 0x80393B1Cu, port_Nj_DrawIndexedStrips, "PSO3_Nj_DrawIndexedStrips", 0 },
    /* rendering: texture-list setters, motion interpolation switch (ninja_state.c) */
    { 0x80388E20u, port_Nj_SetTexList, "PSO3_Nj_SetTexList", 0 },
    { 0x80388E3Cu, port_Nj_SetTextureNum, "PSO3_Nj_SetTextureNum", 0 },
    { 0x8038888Cu, port_Nj_SetTextureInfo, "PSO3_Nj_SetTextureInfo", 0 },
    { 0x803888A0u, port_Nj_SetTextureName, "PSO3_Nj_SetTextureName", 0 },
    { 0x80393FE4u, port_Nj_MotionRotAltInterpOn, "PSO3_Nj_MotionRotAltInterpOn", 0 },
    { 0x80393FF0u, port_Nj_MotionRotAltInterpOff, "PSO3_Nj_MotionRotAltInterpOff", 0 },
    /* rendering: screen projection, the motion draws (ninja_draw.c) */
    { 0x803873A0u, port_Nj_ProjectToScreen, "PSO3_Nj_ProjectToScreen", 0 },
    { 0x8038B060u, port_Nj_DrawMotionNode, "PSO3_Nj_DrawMotionNode", 0 },
    { 0x8038AFF0u, port_Nj_DrawMotion, "PSO3_Nj_DrawMotion", 0 },
    { 0x80393F14u, port_Nj_DrawMotionEnvMap, "PSO3_Nj_DrawMotionEnvMap", 0 },
    /* rendering: frame end, render mode, print settings, memcpy (ninja_state.c) */
    { 0x8038B624u, port_Nj_EndFrameCopyDisp, "PSO3_Nj_EndFrameCopyDisp", 0 },
    { 0x8038D514u, port_Nj_Control3D, "PSO3_Nj_Control3D", 0 },
    { 0x803864DCu, port_Nj_SetPrintSize, "PSO3_Nj_SetPrintSize", 0 },
    { 0x80386508u, port_Nj_SetPrintColor, "PSO3_Nj_SetPrintColor", 0 },
    { 0x8038CED4u, port_Nj_MemCopy, "PSO3_Nj_MemCopy", 0 },
    /* rendering: texture lists, the system heap, the light id check, the env-map node callback, Vec3_Distance */
    { 0x803906A8u, port_Nj_Vec3_Distance, "PSO3_Nj_Vec3_Distance", 0 },
    { 0x8038D9C4u, port_gjLight_CheckId, "gjLight_CheckId", 0 },
    { 0x8038CF94u, port_SysHeap_Alloc, "PSO3_SysHeap_Alloc", 0 },
    { 0x8038CFECu, port_SysHeap_Free, "PSO3_SysHeap_Free", 0 },
    { 0x803887F4u, port_Nj_ReleaseTexture, "PSO3_Nj_ReleaseTexture", 0 },
    { 0x80391150u, port_nuReLoadTexture, "nuReLoadTexture", 0 },
    { 0x8038C524u, port_Njtl_BuildTextureTable, "PSO3_Njtl_BuildTextureTable", 0 },
    { 0x803938F4u, port_CHNK_MemoryAssert, "CHNK_MemoryAssert", 0 },
    /* rendering: GVM / GVR texture loading (ninja_state.c) */
    { 0x8038C7E0u, port_Gvr_UploadToGX, "PSO3_Gvr_UploadToGX", 0 },
    { 0x8038BEE0u, port_GVR_LoadFile, "GVR_LoadFile", 0 },
    /* rendering: the Ninja chunk file reader (ninja_state.c) */
    { 0x8038CA84u, port_Nj_ParseChunk, "PSO3_Nj_ParseChunk", 0 },
    /* rendering: the env-map polygon-list walker and its strip drawers (ninja_state.c) */
    { 0x803931ACu, port_Nj_EnvMapPolygons, "Nj_unnamed_803931AC", 0 },
    { 0x8039292Cu, port_Nj_EnvMapStrips, "Nj_unnamed_8039292C", 0 },
    { 0x80393C00u, port_Nj_EnvMapStripsSkip, "Nj_unnamed_80393C00", 0 },
    { 0x80392794u, port_Nj_EnvMapStripsUV, "Nj_unnamed_80392794", 0 },
    { 0x803948BCu, port_Nj_EnvMapStripsColourUV, "Nj_unnamed_803948BC", 0 },
    /* rendering: the state commands of the env-map polygon list (ninja_state.c) */
    { 0x80392B74u, port_Nj_EnvMapBlendCmd, "Nj_unnamed_80392B74", 0 },
    { 0x80392B8Cu, port_Nj_EnvMapTextureCmd, "Nj_unnamed_80392B8C", 0 },
    { 0x80392C18u, port_Nj_EnvMapTevUntextured, "Nj_unnamed_80392C18", 0 },
    { 0x80392C64u, port_Nj_EnvMapTevTextured, "Nj_unnamed_80392C64", 0 },
    { 0x80392CE4u, port_Nj_EnvMapChannels, "Nj_unnamed_80392CE4", 0 },
    { 0x80392DE4u, port_Nj_EnvMapBlendState, "Nj_unnamed_80392DE4", 0 },
    /* rendering: the env-map material colour, the 2D polygon emitters (ninja_state.c) */
    { 0x80392A28u, port_Nj_EnvMapColourCmd, "Nj_unnamed_80392A28", 0 },
    { 0x80391E34u, port_Nj_Emit2DProjected, "Nj_unnamed_80391E34", 0 },
    { 0x80391FD8u, port_Nj_Emit2DProjectedUV, "Nj_unnamed_80391FD8", 0 },
    { 0x80391C84u, port_Nj_Emit2DUV, "Nj_unnamed_80391C84", 0 },
    { 0x80391A78u, port_Nj_Draw2DStripTextured, "Nj_unnamed_80391A78", 0 },
    /* rendering: more 2D emitters, the projected sprite quad, the 2D texture load (ninja_state.c) */
    { 0x8038DDF8u, port_Nj_Emit2DColour, "Nj_unnamed_8038DDF8", 0 },
    { 0x8038D7B0u, port_Nj_DrawSpriteQuadProjected, "Nj_unnamed_8038D7B0", 0 },
    { 0x803914B4u, port_Nj_2DLoadTexture, "Nj_unnamed_803914B4", 0 },
    /* rendering: the game's line / strip drawers and their leaf helpers (gxquad.c) */
    { 0x800FBE68u, port_GX_Position3f32, "PSO3_GX_Position3f32", 0 },
    { 0x800FBE5Cu, port_GX_WriteFifo32, "PSO3_GX_WriteFifo32", 0 },
    { 0x800FC1E4u, port_Gx_Write2FloatsAlt5, "PSO3_Gx_Write2FloatsAlt5", 0 },
    { 0x800FC1F4u, port_Struct_CopyWord, "PSO3_Struct_CopyWord", 0 },
    { 0x800FBF78u, port_Global_Set7a58_C, "PSO3_Global_Set7a58_C", 0 },
    { 0x8002AE98u, port_Vec2_Copy, "PSO3_Vec2_Copy", 0 },
    { 0x800FBD6Cu, port_Gfx_DrawLineStrip2D, "PSO3_Gfx_DrawLineStrip2D", 0 },
    { 0x800FBE7Cu, port_Gfx_DrawLines3D, "PSO3_Gfx_DrawLines3D", 0 },
    { 0x800FC024u, port_Gfx_DrawColoredStrip2D, "PSO3_Gfx_DrawColoredStrip2D", 0 },
    { 0x800FC200u, port_Gfx_DrawTriStrip, "PSO3_Gfx_DrawTriStrip", 0 },
    { 0x800FBD24u, port_Nj_DrawWithSetup, "PSO3_Nj_DrawWithSetup", 0 },
    { 0x801BC2ACu, port_ScreenFlash_Draw, "PSO3_ScreenFlash_Draw", 0 },
    /* rendering: 2D begin / end helpers, the texture-by-id setter (ninja_state.c) */
    { 0x80391F78u, port_Nj_2DUntexturedBegin, "Nj_unnamed_80391F78", 0 },
    { 0x8039214Cu, port_Nj_2DTexturedBegin, "Nj_unnamed_8039214C", 0 },
    { 0x80391E14u, port_Nj_2DEnd, "Nj_unnamed_80391E14", 0 },
    { 0x80391FB8u, port_Nj_2DEnd, "Nj_unnamed_80391FB8", 0 },
    { 0x803913F8u, port_Nj_LoadCurrentPosMtx, "Nj_unnamed_803913F8", 0 },
    { 0x80389408u, port_Nj_SetTextureById, "Nj_unnamed_80389408", 0 },
    /* rendering: the sprite quad of the effects and its FIFO helpers; the 0x80032000 FIFO helpers (gxquad.c) */
    { 0x80251D94u, port_Gx_Write3FloatsAlt3, "PSO3_Gx_Write3FloatsAlt3", 0 },
    { 0x80251D84u, port_Gx_Write2FloatsAlt3, "PSO3_Gx_Write2FloatsAlt3", 0 },
    { 0x80251894u, port_AeSprite_DrawQuad, "PSO3_AeSprite_DrawQuad", 0 },
    { 0x80032000u, port_Gx_Write2FloatsAlt6, "PSO3_Gx_Write2FloatsAlt6", 0 },
    { 0x80032010u, port_Gx_WriteWordD, "PSO3_Gx_WriteWordD", 0 },
    { 0x8003201Cu, port_Gx_Write3FloatsAlt5, "PSO3_Gx_Write3FloatsAlt5", 0 },
    /* rendering: the frame-buffer texture quads (gxquad.c) */
    { 0x80032174u, port_Gx_Setup2DTexturedBlendState, "PSO3_Gx_Setup2DTexturedBlendState", 0 },
    { 0x800323E0u, port_Gx_DrawFramebufferTexQuad, "PSO3_Gx_DrawFramebufferTexQuad", 0 },
    /* rendering: the projected HUD overlay quads (gxquad.c) */
    { 0x80251554u, port_Ui_DrawProjectedOverlay, "PSO3_Ui_DrawProjectedOverlay", 0 },
    /* rendering: the screen-quad state, the movie-card frame, the projected point quads (gxquad.c) */
    { 0x801E20F4u, port_Gx_WriteWordC, "PSO3_Gx_WriteWordC", 0 },
    { 0x801E20E4u, port_Gx_Write2FloatsAlt4, "PSO3_Gx_Write2FloatsAlt4", 0 },
    { 0x801E2100u, port_Gx_Write3FloatsAlt4, "PSO3_Gx_Write3FloatsAlt4", 0 },
    { 0x802BF464u, port_Gx_Write2FloatsAlt2, "PSO3_Gx_Write2FloatsAlt2", 0 },
    { 0x802BF474u, port_Gx_Write3FloatsAlt2, "PSO3_Gx_Write3FloatsAlt2", 0 },
    { 0x80251B98u, port_Gx_SetupScreenQuadState, "PSO3_Gx_SetupScreenQuadState", 0 },
    { 0x802BE5E0u, port_TMovieCard_DrawFrame, "PSO3_TMovieCard_DrawFrame", 0 },
    { 0x801E1124u, port_Gx_DrawAtProjectedPoint, "PSO3_Gx_DrawAtProjectedPoint", 0 },
    /* rendering: the 2D screen effect radial burst (gxquad.c) */
    { 0x802C752Cu, port_Gx_Write2FloatsAlt, "PSO3_Gx_Write2FloatsAlt", 0 },
    { 0x802C753Cu, port_Gx_WriteWordB, "PSO3_Gx_WriteWordB", 0 },
    { 0x802C7548u, port_Gx_Write3FloatsAlt, "PSO3_Gx_Write3FloatsAlt", 0 },
    { 0x802C6DF0u, port_TEff2DScreen_DrawRadialBurst, "PSO3_TEff2DScreen_DrawRadialBurst", 0 },
    /* rendering: the debug text flush (ninja_state.c) */
    { 0x80386BE8u, port_Nj_PrintFlush, "PSO3_Nj_PrintFlush", 0 },
    /* rendering: the indirect-effect editor quads (dev tool, gxquad.c) */
    { 0x80197FBCu, port_GXFifo_WriteF32x2, "PSO3_GXFifo_WriteF32x2", 0 },
    { 0x80197FCCu, port_GXFifo_WriteU32, "PSO3_GXFifo_WriteU32", 0 },
    { 0x80197FD8u, port_GXFifo_WriteF32x3, "PSO3_GXFifo_WriteF32x3", 0 },
    { 0x80197E04u, port_TEffIndirectEditor_DrawIndirectQuad, "PSO3_TEffIndirectEditor_DrawIndirectQuad", 0 },
    { 0x80197FECu, port_TEffIndirectEditor_DrawTexturePreview, "PSO3_TEffIndirectEditor_DrawTexturePreview", 0 },
    { 0x801982C4u, port_TEffIndirectEditor_DrawCapturePreview, "PSO3_TEffIndirectEditor_DrawCapturePreview", 0 },
    /* rendering: the boot-time render state (gxquad.c) */
    { 0x8000E7E0u, port_Gx_Write2Halfs, "PSO3_Gx_Write2Halfs", 0 },
    { 0x8000E680u, port_GX_RenderStateInit, "PSO3_GX_RenderStateInit", 0 },
    /* rendering: the GX library - state setters, matrix loads, arrays, GXBegin (gx_sdk.c) */
    { 0x80334854u, port___GXSetDirtyState, "__GXSetDirtyState", 0 },
    { 0x803348F4u, port_GXBegin, "GXBegin", 0 },
    { 0x80334B58u, port_GXSetCullMode, "GXSetCullMode", 0 },
    { 0x80338104u, port_GXSetZMode, "GXSetZMode", 0 },
    { 0x80338058u, port_GXSetBlendMode, "GXSetBlendMode", 0 },
    { 0x803380ACu, port_GXSetColorUpdate, "GXSetColorUpdate", 0 },
    { 0x80338138u, port_GXSetZCompLoc, "GXSetZCompLoc", 0 },
    { 0x803344DCu, port_GXPixModeSync, "GXPixModeSync", 0 },
    { 0x80337894u, port_GXSetAlphaCompare, "GXSetAlphaCompare", 0 },
    { 0x80334A6Cu, port_GXSetLineWidth, "GXSetLineWidth", 0 },
    { 0x80335E2Cu, port_GXSetNumChans, "GXSetNumChans", 0 },
    { 0x803341C0u, port_GXSetNumTexGens, "GXSetNumTexGens", 0 },
    { 0x80337B44u, port_GXSetNumTevStages, "GXSetNumTevStages", 0 },
    { 0x803375B0u, port_GXSetTevColorIn, "GXSetTevColorIn", 0 },
    { 0x803375F4u, port_GXSetTevColorOp, "GXSetTevColorOp", 0 },
    { 0x8033765Cu, port_GXSetTevColor, "GXSetTevColor", 0 },
    { 0x803377A8u, port_GXSetTevSwapMode, "GXSetTevSwapMode", 0 },
    { 0x803377FCu, port_GXSetTevSwapModeTable, "GXSetTevSwapModeTable", 0 },
    { 0x803387D0u, port_GXSetCurrentMtx, "GXSetCurrentMtx", 0 },
    { 0x80338730u, port_GXLoadPosMtxImm, "GXLoadPosMtxImm", 0 },
    { 0x80338780u, port_GXLoadNrmMtxImm, "GXLoadNrmMtxImm", 0 },
    { 0x80333EE0u, port_GXInvalidateVtxCache, "GXInvalidateVtxCache", 0 },
    { 0x80333E54u, port_GXSetArray, "GXSetArray", 0 },
    { 0x803336B0u, port_GXClearVtxDesc, "GXClearVtxDesc", 0 },
    /* rendering: the GX library - the dirty-state senders (gx_sdk.c) */
    { 0x80334BE0u, port___GXSetGenMode, "__GXSetGenMode", 0 },
    { 0x803349E4u, port___GXSendFlushPrim, "__GXSendFlushPrim", 0 },
    { 0x80338B5Cu, port___GXSetMatrixIndex, "__GXSetMatrixIndex", 0 },
    { 0x80333090u, port___GXXfVtxSpecs, "__GXXfVtxSpecs", 0 },
    { 0x80333538u, port___GXSetVCD, "__GXSetVCD", 0 },
    { 0x80333DB8u, port___GXSetVAT, "__GXSetVAT", 0 },
    { 0x8033358Cu, port___GXCalculateVLim, "__GXCalculateVLim", 0 },
    { 0x80337434u, port___GXUpdateBPMask, "__GXUpdateBPMask", 0 },
    { 0x80336A60u, port___SetSURegs, "__SetSURegs", 0 },
    { 0x80336B18u, port___GXSetSUTexSize, "__GXSetSUTexSize", 0 },
    /* rendering: the GX library - vertex formats, tex gens, TEV order / op, channels (gx_sdk.c) */
    { 0x803331E8u, port_GXSetVtxDesc, "GXSetVtxDesc", 0 },
    { 0x803336E8u, port_GXSetVtxAttrFmt, "GXSetVtxAttrFmt", 0 },
    { 0x80333EF0u, port_GXSetTexCoordGen, "GXSetTexCoordGen", 0 },
    { 0x8033796Cu, port_GXSetTevOrder, "GXSetTevOrder", 0 },
    { 0x80337524u, port_GXSetTevOp, "GXSetTevOp", 0 },
    { 0x80335E70u, port_GXSetChanCtrl, "GXSetChanCtrl", 0 },
    { 0x80335D38u, port_GXSetChanMatColor, "GXSetChanMatColor", 0 },
    { 0x80335C44u, port_GXSetChanAmbColor, "GXSetChanAmbColor", 0 },
    { 0x80338808u, port_GXLoadTexMtxImm, "GXLoadTexMtxImm", 0 },
    /* rendering: the GX library - texture objects and TLUTs (gx_sdk.c) */
    { 0x80337500u, port___GXFlushTextureState, "__GXFlushTextureState", 0 },
    { 0x80336160u, port_GXInitTexObj, "GXInitTexObj", 0 },
    { 0x803363D4u, port_GXInitTexObjCI, "GXInitTexObjCI", 0 },
    { 0x8033641Cu, port_GXInitTexObjLOD, "GXInitTexObjLOD", 0 },
    { 0x803365B0u, port_GXGetTexObjFmt, "GXGetTexObjFmt", 0 },
    { 0x803365B8u, port_GXLoadTexObjPreLoaded, "GXLoadTexObjPreLoaded", 0 },
    { 0x80336750u, port_GXLoadTexObj, "GXLoadTexObj", 0 },
    { 0x803367A4u, port_GXInitTlutObj, "GXInitTlutObj", 0 },
    { 0x803367ECu, port_GXLoadTlut, "GXLoadTlut", 0 },
    { 0x803369A8u, port_GXInitTlutRegion, "GXInitTlutRegion", 0 },
    { 0x803369F0u, port_GXInvalidateTexAll, "GXInvalidateTexAll", 0 },
    { 0x80336A4Cu, port_GXSetTlutRegionCallback, "GXSetTlutRegionCallback", 0 },
    /* rendering: the GX library - fog, scissor, viewport, projection, display lists, lights (gx_sdk.c) */
    { 0x80337B74u, port_GXSetFog, "GXSetFog", 0 },
    { 0x80337F58u, port_GXSetFogRangeAdj, "GXSetFogRangeAdj", 0 },
    { 0x80338A1Cu, port_GXSetScissor, "GXSetScissor", 0 },
    { 0x80338AACu, port_GXGetScissor, "GXGetScissor", 0 },
    { 0x80338AF4u, port_GXSetScissorBoxOffset, "GXSetScissorBoxOffset", 0 },
    { 0x803388BCu, port_GXSetViewportJitter, "GXSetViewportJitter", 0 },
    { 0x803389C0u, port_GXSetViewport, "GXSetViewport", 0 },
    { 0x803389E4u, port_GXGetViewportv, "GXGetViewportv", 0 },
    { 0x8033855Cu, port_GXSetProjection, "GXSetProjection", 0 },
    { 0x803386D0u, port_GXGetProjectionv, "GXGetProjectionv", 0 },
    { 0x80338378u, port_GXCallDisplayList, "GXCallDisplayList", 0 },
    { 0x80335BC8u, port_GXLoadLightObjImm, "GXLoadLightObjImm", 0 },
    { 0x80335920u, port_GXInitLightAttnK, "GXInitLightAttnK", 0 },
    { 0x80335B90u, port_GXInitLightPos, "GXInitLightPos", 0 },
    { 0x80335BA0u, port_GXInitLightDir, "GXInitLightDir", 0 },
    { 0x80335BBCu, port_GXInitLightColor, "GXInitLightColor", 0 },
    /* rendering: the GX library - indirect texturing, Z textures, pixel format (gx_sdk.c) */
    { 0x80336ED4u, port_GXSetTevIndirect, "GXSetTevIndirect", 0 },
    { 0x80337388u, port_GXSetTevDirect, "GXSetTevDirect", 0 },
    { 0x803373D0u, port_GXSetTevIndWarp, "GXSetTevIndWarp", 0 },
    { 0x80336F70u, port_GXSetIndTexMtx, "GXSetIndTexMtx", 0 },
    { 0x803370D0u, port_GXSetIndTexCoordScale, "GXSetIndTexCoordScale", 0 },
    { 0x8033724Cu, port_GXSetIndTexOrder, "GXSetIndTexOrder", 0 },
    { 0x80337360u, port_GXSetNumIndStages, "GXSetNumIndStages", 0 },
    { 0x803378E8u, port_GXSetZTexture, "GXSetZTexture", 0 },
    { 0x80338170u, port_GXSetPixelFmt, "GXSetPixelFmt", 0 },
    /* rendering: the GX library - the EFB copies (gx_sdk.c) */
    { 0x80334D24u, port_GXSetDispCopySrc, "GXSetDispCopySrc", 0 },
    { 0x80334DB4u, port_GXSetTexCopySrc, "GXSetTexCopySrc", 0 },
    { 0x80334E44u, port_GXSetDispCopyDst, "GXSetDispCopyDst", 0 },
    { 0x80336098u, port___GetImageTileCount, "__GetImageTileCount", 0 },
    { 0x80334E80u, port_GXSetTexCopyDst, "GXSetTexCopyDst", 0 },
    { 0x8033529Cu, port_GXSetDispCopyYScale, "GXSetDispCopyYScale", 0 },
    { 0x80335364u, port_GXSetCopyClear, "GXSetCopyClear", 0 },
    { 0x803353CCu, port_GXSetCopyFilter, "GXSetCopyFilter", 0 },
    { 0x80335610u, port_GXCopyDisp, "GXCopyDisp", 0 },
    { 0x8033576Cu, port_GXCopyTex, "GXCopyTex", 0 },
    /* rendering: the GX library - the remaining setters (gx_sdk.c; names of the unnamed ones inferred) */
    { 0x80334AB4u, port_GXSetPointSize, "GXSetPointSize", 0 },
    { 0x80334AFCu, port_GXEnableTexOffsets, "GXEnableTexOffsets", 0 },
    { 0x80334BA4u, port_GXSetCoPlanar, "GXSetCoPlanar", 0 },
    { 0x80334FD4u, port_GXSetDispCopyFrame2Field, "GXSetDispCopyFrame2Field", 0 },
    { 0x80334FFCu, port_GXSetCopyClamp, "GXSetCopyClamp", 0 },
    { 0x803355F4u, port_GXSetDispCopyGamma, "GXSetDispCopyGamma", 0 },
    { 0x803358E8u, port_GXClearBoundingBox, "GXClearBoundingBox", 0 },
    { 0x80336A38u, port_GXSetTexRegionCallback, "GXSetTexRegionCallback", 0 },
    { 0x803380D8u, port_GXSetAlphaUpdate, "GXSetAlphaUpdate", 0 },
    { 0x80338258u, port_GXSetDither, "GXSetDither", 0 },
    { 0x80338284u, port_GXSetDstAlpha, "GXSetDstAlpha", 0 },
    { 0x803382C0u, port_GXSetFieldMask, "GXSetFieldMask", 0 },
    { 0x803382F8u, port_GXSetFieldMode, "GXSetFieldMode", 0 },
    { 0x80338B34u, port_GXSetClipMode, "GXSetClipMode", 0 },
    { 0x803376D0u, port_GXSetTevKColorSel, "GXSetTevKColorSel", 0 },
    { 0x8033773Cu, port_GXSetTevKAlphaSel, "GXSetTevKAlphaSel", 0 },
    { 0x80338610u, port_GXSetProjectionv, "GXSetProjectionv", 0 },
    { 0x80334294u, port_GXFlush, "GXFlush", 0 },
    /* rendering: the GX library - __GXInitGX, the PE pokes, GXSetVtxAttrFmtv, GXGetYScaleFactor (gx_sdk.c) */
    { 0x80333A40u, port_GXSetVtxAttrFmtv, "GXSetVtxAttrFmtv", 0 },
    { 0x80334500u, port_GXPokeAlphaMode, "GXPokeAlphaMode", 0 },
    { 0x80334514u, port_GXPokeAlphaRead, "GXPokeAlphaRead", 0 },
    { 0x80334528u, port_GXPokeAlphaUpdate, "GXPokeAlphaUpdate", 0 },
    { 0x803345CCu, port_GXPokeColorUpdate, "GXPokeColorUpdate", 0 },
    { 0x803345FCu, port_GXPokeDither, "GXPokeDither", 0 },
    { 0x80334544u, port_GXPokeBlendMode, "GXPokeBlendMode", 0 },
    { 0x803345E8u, port_GXPokeDstAlpha, "GXPokeDstAlpha", 0 },
    { 0x80334618u, port_GXPokeZMode, "GXPokeZMode", 0 },
    { 0x80339428u, port_GXClearGPMetric, "GXClearGPMetric", 0 },
    { 0x80335064u, port_GXGetYScaleFactor, "GXGetYScaleFactor", 0 },
    { 0x80332198u, port___GXInitGX, "__GXInitGX", 0 },
    /* rendering: the GX library - GXInit, the FIFOs, the TMEM layout (gx_sdk.c) */
    { 0x80332F90u, port___GXFifoReadEnable, "__GXFifoReadEnable", 0 },
    { 0x80332FB4u, port___GXFifoReadDisable, "__GXFifoReadDisable", 0 },
    { 0x80332FD4u, port___GXFifoLink, "__GXFifoLink", 0 },
    { 0x80333010u, port___GXWriteFifoIntEnable, "__GXWriteFifoIntEnable", 0 },
    { 0x8033304Cu, port___GXWriteFifoIntReset, "__GXWriteFifoIntReset", 0 },
    { 0x80333088u, port_GXGetGPFifo, "GXGetGPFifo", 0 },
    { 0x80332F44u, port___GXFifoInit, "__GXFifoInit", 0 },
    { 0x80332C6Cu, port_GXInitFifoLimits, "GXInitFifoLimits", 0 },
    { 0x80332BFCu, port_GXInitFifoPtrs, "GXInitFifoPtrs", 0 },
    { 0x80332B90u, port_GXInitFifoBase, "GXInitFifoBase", 0 },
    { 0x80332C78u, port_GXSetCPUFifo, "GXSetCPUFifo", 0 },
    { 0x80332D88u, port_GXSetGPFifo, "GXSetGPFifo", 0 },
    { 0x80334200u, port_GXSetMisc, "GXSetMisc", 0 },
    { 0x803347D4u, port___GXPEInit, "__GXPEInit", 0 },
    { 0x80336888u, port_GXInitTexCacheRegion, "GXInitTexCacheRegion", 0 },
    { 0x80336C94u, port___GXSetTmemConfig, "__GXSetTmemConfig", 0 },
    { 0x80331908u, port_GXInit, "GXInit", 0 },
    /* rendering: the GX library - performance counters, callbacks, interrupts, abort / shutdown, TMEM region callbacks (gx_sdk.c) */
    { 0x803316D8u, port___GXDefaultTexRegionCallback, "__GXDefaultTexRegionCallback", 0 },
    { 0x80331754u, port___GXDefaultTlutRegionCallback, "__GXDefaultTlutRegionCallback", 0 },
    { 0x80338BE0u, port_GXSetGPMetric, "GXSetGPMetric", 0 },
    { 0x80332F00u, port_GXSetBreakPtCallback, "GXSetBreakPtCallback", 0 },
    { 0x80334640u, port_GXSetDrawSyncCallback, "GXSetDrawSyncCallback", 0 },
    { 0x8033470Cu, port_GXSetDrawDoneCallback, "GXSetDrawDoneCallback", 0 },
    { 0x80334684u, port_GXTokenInterruptHandler, "GXTokenInterruptHandler", 0 },
    { 0x80334750u, port_GXFinishInterruptHandler, "GXFinishInterruptHandler", 0 },
    { 0x80332A5Cu, port_GXCPInterruptHandler, "GXCPInterruptHandler", 0 },
    { 0x8033445Cu, port_GXDrawDone, "GXDrawDone", 0 },
    { 0x803342F0u, port___GXAbort, "__GXAbort", 0 },
    { 0x80331778u, port___GXShutdown, "__GXShutdown", 0 },
    /* rendering: the GX library - the calculators (gx_sdk.c) */
    { 0x80338374u, port_GX_ViewportHook, "GX_ViewportHook", 0 },
    { 0x80335930u, port_GXInitLightSpot, "GXInitLightSpot", 0 },
    { 0x80335AC0u, port_GXInitLightDistAttn, "GXInitLightDistAttn", 0 },
    { 0x80335F3Cu, port_GXGetTexBufferSize, "GXGetTexBufferSize", 0 },
    { 0x80334C04u, port_GXAdjustForOverscan, "GXAdjustForOverscan", 0 },
    { 0x80337D90u, port_GXInitFogAdjTable, "GXInitFogAdjTable", 0 },
    { 0x803383E8u, port_GXProject, "GXProject", 0 },
    /* rendering: Ninja's camera, view and rounding helpers (ninja.c; Ninja SDK names FLAGGED: inferred) */
    { 0x803846F8u, port_Nj_Trunc, "Nj_Trunc", 0 },
    { 0x8038473Cu, port_Nj_RoundAway, "Nj_RoundAway", 0 },
    { 0x803847B8u, port_Nj_InitCamera, "Nj_InitCamera", 0 },
    { 0x803847F8u, port_Nj_SetCamera, "Nj_SetCamera", 0 },
    { 0x80384870u, port_Nj_CameraTranslate, "Nj_CameraTranslate", 0 },
    { 0x80384890u, port_Nj_LookAtPoint, "Nj_LookAtPoint", 0 },
    { 0x80384900u, port_Nj_CameraRoll, "Nj_CameraRoll", 0 },
    { 0x80384968u, port_Nj_TranslateNeg, "Nj_TranslateNeg", 0 },
    { 0x80384998u, port_Nj_GetEye, "Nj_GetEye", 0 },
    { 0x8038499Cu, port_Nj_LookAt, "Nj_LookAt", 0 },
    { 0x803849CCu, port_Nj_ClipZ, "Nj_ClipZ", 0 },
    { 0x80384A28u, port_Nj_SetScreenSize, "Nj_SetScreenSize", 0 },
    { 0x80384A7Cu, port_Nj_SetPerspective, "Nj_SetPerspective", 0 },
    { 0x80384B24u, port_Nj_SetScreen, "Nj_SetScreen", 0 },
    /* rendering: Ninja's projection set-up and camera motion (ninja.c; names FLAGGED: inferred) */
    { 0x80384BB4u, port_Nj_SetProjection, "Nj_SetProjection", 0 },
    { 0x80384DA8u, port_Nj_CameraMotion, "Nj_CameraMotion", 0 },
    { 0x80384FECu, port_Nj_CameraMotionPair, "Nj_CameraMotionPair", 0 },
    { 0x8038501Cu, port_Nj_CMotion_Vec, "Nj_CMotion_Vec", 0 },
    { 0x80385094u, port_Nj_CMotion_Angle, "Nj_CMotion_Angle", 0 },
    { 0x8038510Cu, port_Nj_CMotion_Rot, "Nj_CMotion_Rot", 0 },
    { 0x80385184u, port_Nj_CMotion_Quat, "Nj_CMotion_Quat", 0 },
    { 0x803851F4u, port_Nj_InterpQuat, "Nj_InterpQuat", 0 },
    { 0x80385254u, port_Nj_InterpVec3, "Nj_InterpVec3", 0 },
    { 0x80385304u, port_Nj_InterpVec2, "Nj_InterpVec2", 0 },
    { 0x80385398u, port_Nj_InterpAngle, "Nj_InterpAngle", 0 },
    { 0x80385BB8u, port_Nj_CMotion_SetElements, "Nj_CMotion_SetElements", 0 },
    { 0x80385BFCu, port_Nj_CMotion_Next, "Nj_CMotion_Next", 0 },
    { 0x80385C38u, port_Nj_CMotion_Begin, "Nj_CMotion_Begin", 0 },
    { 0x80385D20u, port_Nj_CMotion_Select, "Nj_CMotion_Select", 0 },
    { 0x80385D38u, port_Nj_KeySearch32, "Nj_KeySearch32", 0 },
    { 0x80385D78u, port_Nj_KeySearch16, "Nj_KeySearch16", 0 },
    { 0x80385DB8u, port_Nj_KeyPair16, "Nj_KeyPair16", 0 },
    { 0x80385ECCu, port_Nj_KeyPair32, "Nj_KeyPair32", 0 },
    /* rendering: Ninja's motion interpolators and node transforms (ninja.c; names FLAGGED: inferred) */
    { 0x80385440u, port_Nj_InterpAngle3, "Nj_InterpAngle3", 0 },
    { 0x803855A0u, port_Nj_InterpAngle3S16, "Nj_InterpAngle3S16", 0 },
    { 0x80385700u, port_Nj_InterpSpline, "Nj_InterpSpline", 0 },
    { 0x80385914u, port_Nj_Motion_SetupBlend, "Nj_Motion_SetupBlend", 0 },
    { 0x8038597Cu, port_Nj_Motion_NodeTransformBlend, "Nj_Motion_NodeTransformBlend", 0 },
    { 0x80385B2Cu, port_Nj_Motion_NodeBlend, "Nj_Motion_NodeBlend", 0 },
    { 0x80385FE0u, port_Nj_Motion_Setup, "Nj_Motion_Setup", 0 },
    { 0x80386028u, port_Nj_Motion_Begin, "Nj_Motion_Begin", 0 },
    { 0x8038611Cu, port_Nj_Motion_Node, "Nj_Motion_Node", 0 },
    { 0x803861A8u, port_Nj_Motion_NodeTransform, "Nj_Motion_NodeTransform", 0 },
    { 0x80386448u, port_Nj_CMotion_None, "Nj_CMotion_None", 0 },
    { 0x80386450u, port_Nj_CMotion_None, "Nj_CMotion_None2", 0 },
    /* rendering: Ninja's quaternions and matrix helpers (ninja.c; names FLAGGED: inferred) */
    { 0x8038701Cu, port_Nj_GetTranslation, "Nj_GetTranslation", 0 },
    { 0x8038709Cu, port_Nj_Vec3_Cross, "Nj_Vec3_Cross", 0 },
    { 0x803870F0u, port_Nj_RotateZYX, "Nj_RotateZYX", 0 },
    { 0x80387168u, port_Nj_RotateYXZ, "Nj_RotateYXZ", 0 },
    { 0x80387230u, port_Nj_ScaleVM, "Nj_ScaleVM", 0 },
    { 0x80387280u, port_Nj_RotateAxis, "Nj_RotateAxis", 0 },
    { 0x80387464u, port_Nj_CalcVectors, "Nj_CalcVectors", 0 },
    { 0x80387490u, port_Nj_QuatLerp, "Nj_QuatLerp", 0 },
    { 0x80387A18u, port_Nj_EulerToQuatXYZ, "Nj_EulerToQuatXYZ", 0 },
    { 0x80387B60u, port_Nj_EulerToQuatZXY, "Nj_EulerToQuatZXY", 0 },
    { 0x80387F6Cu, port_Nj_RotateQuatV, "Nj_RotateQuatV", 0 },
    { 0x80387FC4u, port_Nj_RotateQuat, "Nj_RotateQuat", 0 },
    { 0x8031F188u, port_MTXQuat, "PSO3_MTXQuat", 0 },
    /* rendering / debug print: more Ninja helpers (ninja.c; names FLAGGED: inferred) */
    { 0x803864A8u, port_Nj_PrintBuf_Init, "Nj_PrintBuf_Init", 0 },
    { 0x80386F20u, port_Nj_PrintBuf_Check, "Nj_PrintBuf_Check", 0 },
    { 0x803875F8u, port_Nj_MirrorAlongDir, "Nj_MirrorAlongDir", 0 },
    { 0x803882E8u, port_Nj_SwapWord, "Nj_SwapWord", 0 },
    { 0x80388678u, port_Nj_MapString, "Nj_MapString", 0 },
    { 0x8038878Cu, port_Nj_Is8To10, "Nj_Is8To10", 0 },
    /* rendering: Ninja's texture management (ninja_tex.c; names FLAGGED: inferred) */
    { 0x80388320u, port_Nj_Gvr_ParseHeader, "Nj_Gvr_ParseHeader", 0 },
    { 0x80388430u, port_Nj_Tex_LoadInfo, "Nj_Tex_LoadInfo", 0 },
    { 0x8038848Cu, port_Nj_Tex_UploadWait, "Nj_Tex_UploadWait", 0 },
    { 0x803884C0u, port_Nj_Tex_Resolve, "Nj_Tex_Resolve", 0 },
    { 0x803886C0u, port_Nj_Tex_FileName, "Nj_Tex_FileName", 0 },
    { 0x803887B4u, port_Nj_Tex_Load, "Nj_Tex_Load", 0 },
    { 0x803888CCu, port_Nj_Tex_InitSlots, "Nj_Tex_InitSlots", 0 },
    { 0x80388A10u, port_Nj_Tex_InitImages, "Nj_Tex_InitImages", 0 },
    { 0x80388BE4u, port_Nj_Tex_FindSlot, "Nj_Tex_FindSlot", 0 },
    { 0x80388C30u, port_Nj_Tex_AllocSlot, "Nj_Tex_AllocSlot", 0 },
    { 0x80388D10u, port_Nj_Tex_FindSlotAttr, "Nj_Tex_FindSlotAttr", 0 },
    { 0x80388D68u, port_Nj_Tex_ReleaseSlot, "Nj_Tex_ReleaseSlot", 0 },
    { 0x80388DDCu, port_Nj_Tex_Init, "Nj_Tex_Init", 0 },
    { 0x80388E30u, port_Nj_Tex_CurrentList, "Nj_Tex_CurrentList", 0 },
    { 0x80388E74u, port_Nj_Tex_HeapInfo, "Nj_Tex_HeapInfo", 0 },
    { 0x80388EC0u, port_Nj_Tex_ResetStatus, "Nj_Tex_ResetStatus", 0 },
    { 0x80388EE8u, port_Nj_Tex_CopyFlush, "Nj_Tex_CopyFlush", 0 },
    { 0x80388F2Cu, port_Nj_Tex_UpdateImage, "Nj_Tex_UpdateImage", 0 },
    { 0x80388F94u, port_Nj_Tex_ReplaceImage, "Nj_Tex_ReplaceImage", 0 },
    /* rendering: Ninja's texture slots, images and palettes (ninja_tex.c; names FLAGGED: inferred) */
    { 0x80388FC4u, port_Nj_Tex_Share, "Nj_Tex_Share", 0 },
    { 0x80389150u, port_Nj_Tex_NewImage, "Nj_Tex_NewImage", 0 },
    { 0x8038925Cu, port_Nj_Tex_Link, "Nj_Tex_Link", 0 },
    { 0x8038927Cu, port_Nj_Tex_Upload, "Nj_Tex_Upload", 0 },
    { 0x803892FCu, port_Nj_Tex_SlotFree, "Nj_Tex_SlotFree", 0 },
    { 0x80389328u, port_Nj_Tex_SlotMake, "Nj_Tex_SlotMake", 0 },
    { 0x80389404u, port_Nj_Tex_SlotSetup, "Nj_Tex_SlotSetup", 0 },
    { 0x80389464u, port_Nj_Tex_Reload, "Nj_Tex_Reload", 0 },
    { 0x803894FCu, port_Nj_Tex_ReloadNum, "Nj_Tex_ReloadNum", 0 },
    { 0x80389578u, port_Nj_Tex_Release, "Nj_Tex_Release", 0 },
    { 0x80389610u, port_Nj_SwapWord, "Nj_SwapWord2", 0 },
    { 0x80389648u, port_Nj_Tex_SetWord8, "Nj_Tex_SetWord8", 0 },
    { 0x80389650u, port_Nj_Tex_SetWord8Num, "Nj_Tex_SetWord8Num", 0 },
    { 0x80389688u, port_Nj_Tex_LoadPalette, "Nj_Tex_LoadPalette", 0 },
    { 0x8038973Cu, port_Nj_Tex_LoadTlut, "Nj_Tex_LoadTlut", 0 },
    { 0x8038978Cu, port_Nj_Tex_InitHeader, "Nj_Tex_InitHeader", 0 },
    { 0x8038983Cu, port_Nj_Tex_BufferSize, "Nj_Tex_BufferSize", 0 },
    { 0x80389894u, port_Nj_Tex_AllocImage, "Nj_Tex_AllocImage", 0 },
    { 0x803898ECu, port_Nj_Tex_FreeImage, "Nj_Tex_FreeImage", 0 },
    { 0x8038991Cu, port_Nj_Tex_Zero, "Nj_Tex_Zero", 0 },
    { 0x80389924u, port_Nj_Tex_Zero, "Nj_Tex_Busy", 0 },
    /* rendering: Ninja's state setters, motion tree, frame flip and video set-up (ninja_state.c; names FLAGGED: inferred) */
    { 0x8038A4C4u, port_Nj_SetAlphaRef, "Nj_SetAlphaRef", 0 },
    { 0x8038AA98u, port_Nj_SetArrayHook, "Nj_SetArrayHook", 0 },
    { 0x8038AF88u, port_Nj_SetDrawMode, "Nj_SetDrawMode", 0 },
    { 0x8038AF90u, port_Nj_SetStateECE0, "Nj_SetStateECE0", 0 },
    { 0x8038AF98u, port_Nj_SetReserved77, "Nj_SetReserved77", 0 },
    { 0x8038AFACu, port_Nj_SetReserved78, "Nj_SetReserved78", 0 },
    { 0x8038AFC0u, port_Nj_SetAfterDrawHook, "Nj_SetAfterDrawHook", 0 },
    { 0x8038AFC8u, port_Nj_SetAltBlend, "Nj_SetAltBlend", 0 },
    { 0x8038AFE8u, port_Nj_SetMotionNodeHook, "Nj_SetMotionNodeHook", 0 },
    { 0x8038B29Cu, port_Nj_DrawMotionTree, "Nj_DrawMotionTree", 0 },
    { 0x8038B334u, port_Nj_SelectTexList, "Nj_SelectTexList", 0 },
    { 0x8038B34Cu, port_Nj_DefaultParams, "Nj_DefaultParams", 0 },
    { 0x8038B504u, port_Nj_SetAlphaRefValue, "Nj_SetAlphaRefValue", 0 },
    { 0x8038B50Cu, port_Nj_InitVideo, "Nj_InitVideo", 0 },
    { 0x8038B668u, port_Nj_EndFrame, "Nj_EndFrame", 0 },
    { 0x8038B688u, port_Nj_FlipFrame, "Nj_FlipFrame", 0 },
    { 0x8038B740u, port_Nj_CallVSyncHook, "Nj_CallVSyncHook", 0 },
    { 0x8038B770u, port_Nj_SetVideoConfig, "Nj_SetVideoConfig", 0 },
    { 0x8038B7DCu, port_Nj_SetVideoMode, "Nj_SetVideoMode", 0 },
    /* rendering: Ninja's texture loaders by kind, chunk stream leaves, memory and system heap wrappers (ninja_tex.c; names FLAGGED: inferred) */
    { 0x8038BE38u, port_Nj_Tex_LoadByKind, "Nj_Tex_LoadByKind", 0 },
    { 0x8038C078u, port_Nj_Tex_LoadMemory, "Nj_Tex_LoadMemory", 0 },
    { 0x8038C1C4u, port_Nj_Tex_LoadSlotOnly, "Nj_Tex_LoadSlotOnly", 0 },
    { 0x8038C290u, port_Nj_Tex_LoadEmpty, "Nj_Tex_LoadEmpty", 0 },
    { 0x8038C3ACu, port_Nj_Tex_LoadList, "Nj_Tex_LoadList", 0 },
    { 0x8038C444u, port_Nj_SwapWord, "Nj_SwapWord3", 0 },
    { 0x8038CA1Cu, port_Nj_SwapWord, "Nj_SwapWord4", 0 },
    { 0x8038CA54u, port_Nj_SwapValue, "Nj_SwapValue", 0 },
    { 0x8038C47Cu, port_Nj_Chunk_Begin, "Nj_Chunk_Begin", 0 },
    { 0x8038C488u, port_Nj_Chunk_Take, "Nj_Chunk_Take", 0 },
    { 0x8038C49Cu, port_Nj_Chunk_Seek, "Nj_Chunk_Seek", 0 },
    { 0x8038C4D4u, port_Nj_Copy2, "Nj_Copy2", 0 },
    { 0x8038C4F0u, port_Nj_Copy4, "Nj_Copy4", 0 },
    { 0x8038C658u, port_Nj_Gvm_RecordSize, "Nj_Gvm_RecordSize", 0 },
    { 0x8038C6A8u, port_Nj_Chunk_ToGvrt, "Nj_Chunk_ToGvrt", 0 },
    { 0x8038CEF4u, port_Nj_MemCopy16, "Nj_MemCopy16", 0 },
    { 0x8038CF18u, port_Nj_MemCopy32, "Nj_MemCopy32", 0 },
    { 0x8038CF3Cu, port_Nj_MemSet, "Nj_MemSet", 0 },
    { 0x8038CF60u, port_SysHeap_Init, "SysHeap_Init", 0 },
    { 0x8038CFC0u, port_SysHeap_Calloc, "SysHeap_Calloc", 0 },
    { 0x8038D018u, port_SysHeap_Check, "SysHeap_Check", 0 },
    { 0x8038D060u, port_SysHeap_OsAlloc, "SysHeap_OsAlloc", 0 },
    { 0x8038D088u, port_SysHeap_OsFree, "SysHeap_OsFree", 0 },
    { 0x8038D0B0u, port_SysHeap_OsCalloc, "SysHeap_OsCalloc", 0 },
    { 0x8038D104u, port_SysHeap_Realloc, "SysHeap_Realloc", 0 },
    /* rendering: Ninja's GX / video start-up, view defaults, sine table, TV format (ninja_state.c; unnamed ones FLAGGED) */
    { 0x8038B834u, port_Nj_InitGX, "PSO3_Nj_InitGX", 0 },
    { 0x8038B9F0u, port_Nj_ShowFirstFrame, "Nj_ShowFirstFrame", 0 },
    { 0x8038BA3Cu, port_Nj_InitView, "Nj_InitView", 0 },
    { 0x8038BA5Cu, port_Nj_InitViewDefaults, "Nj_InitViewDefaults", 0 },
    { 0x8038BB24u, port_Nj_TlutRegion, "Nj_TlutRegion", 0 },
    { 0x8038BB38u, port_Nj_XfbSize, "Nj_XfbSize", 0 },
    { 0x8038BB84u, port_Nj_SetVSyncHook, "Nj_SetVSyncHook", 0 },
    { 0x8038BB8Cu, port_njSetTvFormat, "njSetTvFormat", 0 },
    { 0x8038BC48u, port_Nj_InitSinCos, "Nj_InitSinCos", 0 },
    { 0x8038BD3Cu, port_Nj_SetFogFlags, "Nj_SetFogFlags", 0 },
    { 0x8038BD44u, port_Nj_InitTexNames, "Nj_InitTexNames", 0 },
    /* rendering: Ninja's matrix stack set-up, fast paired-single matrix helpers, lights, fog defaults, 2D wrappers (ninja.c; names FLAGGED: inferred) */
    { 0x8038D43Cu, port_Nj_InitMatrixStack, "Nj_InitMatrixStack", 0 },
    { 0x8038D4A0u, port_Nj_InitLights, "Nj_InitLights", 0 },
    { 0x8038DAC0u, port_Nj_LightEnable, "Nj_LightEnable", 0 },
    { 0x8038DB38u, port_Nj_LightPos, "Nj_LightPos", 0 },
    { 0x803912D8u, port_Nj_FogDefaults, "Nj_FogDefaults", 0 },
    { 0x80390EA8u, port_Nj_TranslateCurPS, "Nj_TranslateCurPS", 0 },
    { 0x80390F0Cu, port_Nj_SinCosFast, "Nj_SinCosFast", 0 },
    { 0x80390F2Cu, port_Nj_RotateXCurPS, "Nj_RotateXCurPS", 0 },
    { 0x80390F84u, port_Nj_LoadPosMtx, "Nj_LoadPosMtx", 0 },
    { 0x80390FBCu, port_Nj_LoadTexMtx, "Nj_LoadTexMtx", 0 },
    { 0x80391138u, port_Nj_PushColumnMajor, "Nj_PushColumnMajor", 0 },
    { 0x803911C8u, port_Nj_UnitCurrent, "Nj_UnitCurrent", 0 },
    { 0x80391200u, port_Nj_PushUnit, "Nj_PushUnit", 0 },
    { 0x803914B0u, port_Nj_Nop, "Nj_2DEndNop", 0 },
    { 0x80391C64u, port_Nj_2DCallEnd, "Nj_2DUVEnd", 0 },
    { 0x8038DDD8u, port_Nj_2DCallEnd, "Nj_2DColourEnd", 0 },
    { 0x80391DD0u, port_Nj_2DTexturedSetup, "Nj_2DTexturedSetup", 0 },
    { 0x8038DF7Cu, port_Nj_2DColourSetup, "Nj_2DColourSetup", 0 },
    { 0x80391C18u, port_Nj_Draw2DUV, "Nj_Draw2DUV", 0 },
    { 0x8038DD8Cu, port_Nj_Draw2DColour, "Nj_Draw2DColour", 0 },
    { 0x80392190u, port_Nj_SetCurrent3x3, "Nj_SetCurrent3x3", 0 },
    /* rendering: Ninja's env-map vertex builder and transforms, setters, env-map motion draw (ninja_draw.c; names FLAGGED: inferred) */
    { 0x803925F8u, port_Nj_EnvMapXformPN, "Nj_EnvMapXformPN", 0 },
    { 0x80392378u, port_Nj_EnvMapXformWeighted, "Nj_EnvMapXformWeighted", 0 },
    { 0x80392718u, port_Nj_EnvMapXformCalc, "Nj_EnvMapXformCalc", 0 },
    { 0x80393650u, port_Nj_EnvMapVertices, "Nj_EnvMapVertices", 0 },
    { 0x80392A10u, port_Nj_EnvMapSetStages, "Nj_EnvMapSetStages", 0 },
    { 0x80392A1Cu, port_Nj_EnvMapSetTexGens, "Nj_EnvMapSetTexGens", 0 },
    { 0x803931A4u, port_Nj_EnvMapSetStripHook, "Nj_EnvMapSetStripHook", 0 },
    { 0x80393D4Cu, port_Nj_EnvMapSetBuffer, "Nj_EnvMapSetBuffer", 0 },
    { 0x80393D60u, port_Nj_EnvMapSetSkip, "Nj_EnvMapSetSkip", 0 },
    { 0x80393D68u, port_Nj_EnvMapClearSkip, "Nj_EnvMapClearSkip", 0 },
    { 0x80393D74u, port_Nj_EnvMapClearSkip600, "Nj_EnvMapClearSkip600", 0 },
    { 0x80393D84u, port_Nj_EnvMapSetEndHook, "Nj_EnvMapSetEndHook", 0 },
    { 0x80393AA4u, port_Nj_DrawModelEnvMap, "Nj_DrawModelEnvMap", 0 },
    { 0x80393E1Cu, port_Nj_EnvMapMotionTree, "Nj_EnvMapMotionTree", 0 },
    { 0x80393D8Cu, port_Nj_EnvMapMotionBlend, "Nj_EnvMapMotionBlend", 0 },
    { 0x80393FFCu, port_Nj_EnvMapMotionWalk, "Nj_EnvMapMotionWalk", 0 },
    { 0x80393EB4u, port_Nj_DrawMotionBlendEnvMap, "Nj_DrawMotionBlendEnvMap", 0 },
    { 0x80393F74u, port_Nj_DrawEnvMap3, "Nj_DrawEnvMap3", 0 },
    { 0x803921E0u, port_Nj_EnvMapWalk, "Nj_EnvMapWalk", 0 },
    /* rendering: the game's render-state helpers - cull / blend / fog, the alpha + Z record, the screen view (render_state.c) */
    { 0x8009EB1Cu, port_Gx_SetTevSwapModeAndTable, "PSO3_Gx_SetTevSwapModeAndTable", 0 },
    { 0x8009EBBCu, port_Render_CullOff, "PSO3_Render_CullOff", 0 },
    { 0x8009EBE0u, port_Gfx_SetCullFront, "PSO3_Gfx_SetCullFront", 0 },
    { 0x8009EC04u, port_Render_CullBackOn, "PSO3_Render_CullBackOn", 0 },
    { 0x8009EC28u, port_Nj_SetWhiteMaterial, "PSO3_Nj_SetWhiteMaterial", 0 },
    { 0x8009EC70u, port_Record16Pair_InitAndCopy, "PSO3_Record16Pair_InitAndCopy", 0 },
    { 0x8009ECDCu, port_Record16_Copy, "PSO3_Record16_Copy", 0 },
    { 0x8009ED18u, port_Record16Pair_InitAndRegisterNinja, "PSO3_Record16Pair_InitAndRegisterNinja", 0 },
    { 0x8009ED9Cu, port_RenderState_ApplySavedDrawMode, "PSO3_Call38af88With804a07d8", 0 },
    { 0x8009EDC8u, port_Nj_SetModel, "PSO3_Nj_SetModel", 0 },
    { 0x8009EDF4u, port_RenderState_Restore, "PSO3_RenderState_Restore", 0 },
    { 0x8009EE24u, port_RenderState_Save, "PSO3_RenderState_Save", 0 },
    { 0x8009EE54u, port_Nj_ResetTexNum, "PSO3_Nj_ResetTexNum", 0 },
    { 0x8009EE8Cu, port_Nj_SetTexNum, "PSO3_Nj_SetTexNum", 0 },
    { 0x8009EECCu, port_Gx_SetZModeAndCompLoc, "PSO3_Gx_SetZModeAndCompLoc", 0 },
    { 0x8009EF30u, port_Gx_SetZAndAlphaMode, "PSO3_Gx_SetZAndAlphaMode", 0 },
    { 0x8009EFB0u, port_Gfx_ResetZState, "PSO3_Gfx_ResetZState", 0 },
    { 0x8009F014u, port_Gfx_SetOpaqueZState, "PSO3_Gfx_SetOpaqueZState", 0 },
    { 0x8009F09Cu, port_Gx_ApplyAlphaZState, "PSO3_Gx_ApplyAlphaZState", 0 },
    { 0x8009F51Cu, port_Nj_SetBlendAdd, "PSO3_Nj_SetBlendAdd", 0 },
    { 0x8009F550u, port_Nj_SetBlendAddInv, "PSO3_Nj_SetBlendAddInv", 0 },
    { 0x8009F584u, port_Nj_SetBlendSrcAlpha, "PSO3_Nj_SetBlendSrcAlpha", 0 },
    { 0x8009F5B8u, port_Nj_SetAlphaBlendDefault, "PSO3_Nj_SetAlphaBlendDefault", 0 },
    { 0x8009F5ECu, port_S16_AbsDiff, "PSO3_S16_AbsDiff", 0 },
    { 0x8009F610u, port_Math_SubHalfwords, "PSO3_Math_SubHalfwords", 0 },
    { 0x800FB938u, port_Fog_Disable, "PSO3_Fog_Disable", 0 },
    { 0x800FB95Cu, port_Fog_Enable, "PSO3_Fog_Enable", 0 },
    { 0x800FB980u, port_Gx_SetCopyClearRGBA, "PSO3_Gx_SetCopyClearRGBA", 0 },
    { 0x8001E62Cu, port_GetGlobal5DA4OrZeroB, "PSO3_GetGlobal5DA4OrZeroB", 0 },
    { 0x8001E674u, port_Gx_ApplyScreenShift, "PSO3_Gx_ApplyScreenShift", 0 },
    { 0x8001E750u, port_Struct48_CopyRows, "PSO3_Struct48_CopyRows", 0 },
    { 0x8001E7A8u, port_Gx_ResetFullScreenView, "PSO3_Gx_ResetFullScreenView", 0 },
    /* rendering: the game's motion draw wrappers, normal-matrix walkers and Frame_End (render_draw.c) */
    { 0x800A0608u, port_TObjMotion_DrawWithCallback, "PSO3_TObjMotion_DrawWithCallback", 0 },
    { 0x800A0690u, port_TCFigureCreatureBase_DrawMotionEnvMap, "PSO3_TCFigureCreatureBase_DrawMotionEnvMap", 0 },
    { 0x800A0704u, port_TObjMotion_DrawSkinned, "PSO3_TObjMotion_DrawSkinned", 0 },
    { 0x800A0784u, port_Nj_DrawMotionWithBlendA, "PSO3_Nj_DrawMotionWithBlendA", 0 },
    { 0x800A0558u, port_Nj_GetMatrix_Thunk, "PSO3_Nj_GetMatrix_Thunk", 0 },
    { 0x800FB758u, port_Nj_LoadInvTransposeNrmMtxA, "PSO3_Nj_LoadInvTransposeNrmMtxA", 0 },
    { 0x800FB870u, port_Nj_LoadInvTransposeNrmMtxB, "PSO3_Nj_LoadInvTransposeNrmMtxB", 0 },
    { 0x800FB708u, port_Nj_SetupInvTransposeNrmMtxA_Thunk, "PSO3_Nj_SetupInvTransposeNrmMtxA_Thunk", 0 },
    { 0x800FB820u, port_Nj_SetupInvTransposeNrmMtxB_Thunk, "PSO3_Nj_SetupInvTransposeNrmMtxB_Thunk", 0 },
    { 0x800FC81Cu, port_Frame_End, "PSO3_Frame_End", 0 },
    /* rendering: the game's full-screen overlay, flipped sprite, scissor rectangle, RGBA strip, frame copy, Ninja state record (render_draw.c) */
    { 0x800FB9D0u, port_Gfx_DrawFullScreenOverlay, "PSO3_Gfx_DrawFullScreenOverlay", 0 },
    { 0x800FBA28u, port_Sprite_DrawUVFlip, "PSO3_Sprite_DrawUVFlip", 0 },
    { 0x800FBBB8u, port_Gx_SetScissorFromRect, "PSO3_Gx_SetScissorFromRect", 0 },
    { 0x800FBF8Cu, port_Gfx_DrawColoredStripRGBA, "PSO3_Gfx_DrawColoredStripRGBA", 0 },
    { 0x800C8F54u, port_Gfx_CopyFrameAndWait, "PSO3_Gfx_CopyFrameAndWait", 0 },
    { 0x80149E50u, port_Nj_SetTexListIfNotNull, "PSO3_Nj_SetTexListIfNotNull", 0 },
    { 0x80221934u, port_NjStateSave_Dtor, "PSO3_NjStateSave_Dtor", 0 },
    /* rendering: the game's text drawing (render_text.c) */
    { 0x8015961Cu, port_Font_DrawText, "PSO3_Font_DrawText", 0 },
    /* rendering: the 2D animation layer draw (render_draw.c) */
    { 0x8024ED4Cu, port_TAeLayer_DrawTransformed, "PSO3_TAeLayer_DrawTransformed", 0 },
    /* rendering: scene light, card draw state, motion shadow, camera / node points, screen border quads (render_draw.c) */
    { 0x8008ECB8u, port_Light_ApplySceneLight, "PSO3_Light_ApplySceneLight", 0 },
    { 0x802219F8u, port_CardDraw_EndState, "PSO3_CardDraw_EndState", 0 },
    { 0x800A0478u, port_TCFigureCreatureBase_DrawMotionShadow, "PSO3_TCFigureCreatureBase_DrawMotionShadow", 0 },
    { 0x8001E818u, port_Camera_WorldToView, "PSO3_Camera_WorldToView", 0 },
    { 0x8007B54Cu, port_TObj_GetModelNodePos, "PSO3_TObj_GetModelNodePos", 0 },
    { 0x80049298u, port_Screen_DrawBorderQuads, "PSO3_Screen_DrawBorderQuads", 0 },
    /* rendering: the simple string drawer (render_text.c) */
    { 0x800A2C18u, port_Font_DrawString, "PSO3_Font_DrawString", 0 },
    /* rendering: a model tree's reach, the window icon sprite (render_draw.c) */
    { 0x8020CA20u, port_NjNode_MaxReach, "PSO3_NjNode_MaxReach", 0 },
    { 0x8016067Cu, port_WinIcon_DrawSprite, "PSO3_WinIcon_DrawSprite", 0 },
    /* rendering: the equipped item's model draw, the 2D animation timeline (render_draw.c) */
    { 0x8007B67Cu, port_TItemEquip_DrawModel, "PSO3_TItemEquip_DrawModel", 0 },
    { 0x80250564u, port_AeTimeline_DrawNode, "PSO3_AeTimeline_DrawNode", 0 },
    /* rendering: an object's area lighting, the per-frame update + render (render_draw.c) */
    { 0x8008EDA0u, port_TObjEnemyBase_ApplyObjectLighting, "PSO3_TObjEnemyBase_ApplyObjectLighting", 0 },
    { 0x8004D54Cu, port_Frame_UpdateAndRender, "PSO3_Frame_UpdateAndRender", 0 },
    /* rendering: the card sprite (render_draw.c) */
    { 0x80226418u, port_TCardModTex_DrawCardSprite, "PSO3_TCardModTex_DrawCardSprite", 0 },
    /* rendering: the object-tree walkers, the colour modulate (render_draw.c) */
    { 0x80134750u, port_TObject_RenderChildren, "PSO3_TObject_RenderChildren", 0 },
    { 0x801346F0u, port_TObject_RenderChildrenPass2, "PSO3_TObject_RenderChildrenPass2", 0 },
    { 0x801348F0u, port_TObject_DeleteChildren, "PSO3_TObject_DeleteChildren", 0 },
    { 0x801347B0u, port_TObject_UpdateChildren, "PSO3_TObject_UpdateChildren", 0 },
    { 0x80228548u, port_Color_Modulate, "PSO3_Color_Modulate", 0 },
    /* rendering: the animation-element tracks and transform, element lookups, the colour lerp (render_draw.c) */
    { 0x80250BFCu, port_AeTrack_Eval1, "PSO3_AeTrack_Eval1", 0 },
    { 0x80250C84u, port_AeTrack_Eval2, "PSO3_AeTrack_Eval2", 0 },
    { 0x80250D30u, port_AeTrack_Eval3, "PSO3_AeTrack_Eval3", 0 },
    { 0x80250ABCu, port_AeTrack_EvalQuad, "PSO3_AeTrack_EvalQuad", 0 },
    { 0x802507F8u, port_AeAnim_FindHook, "PSO3_AeAnim_FindHook", 0 },
    { 0x8024F0E0u, port_LayoutElem_Find, "PSO3_LayoutElem_Find", 0 },
    { 0x8024FC64u, port_AeLayer_GetElement10, "PSO3_AeLayer_GetElement10", 0 },
    { 0x80228724u, port_Color_LerpARGB, "PSO3_Color_LerpARGB", 0 },
    { 0x80250864u, port_AeAnim_BuildElementXform, "PSO3_AeAnim_BuildElementXform", 0 },
    /* rendering: item draw closers, frame-item renders, quad-sprite batches, the fade render (render_draw.c) */
    { 0x8005C6FCu, port_TItem_EndIndirectDraw, "PSO3_TItem_EndIndirectDraw", 0 },
    { 0x8005C77Cu, port_TItem_EndShadowDraw, "PSO3_TItem_EndShadowDraw", 0 },
    { 0x8005C82Cu, port_TItem_EndNoFog, "PSO3_TItem_EndNoFog", 0 },
    { 0x8007AE9Cu, port_TItem_EndRenderStates, "PSO3_TItem_EndRenderStates", 0 },
    { 0x80212D98u, port_TCFrameItem_Render, "PSO3_TCFrameItem_Render", 0 },
    { 0x8021DEB0u, port_TCAeFrm_Render, "PSO3_TCAeFrm_Render", 0 },
    { 0x800FD970u, port_QuadSprite_PushInstance, "PSO3_QuadSprite_PushInstance", 0 },
    { 0x800FD9A4u, port_QuadSprite_ResetLists, "PSO3_QuadSprite_ResetLists", 0 },
    { 0x800FE714u, port_TQuadSpriteSclCol_Render, "PSO3_TQuadSpriteSclCol_Render", 0 },
    { 0x800FEA6Cu, port_TQuadSpriteSclColRot_Render, "PSO3_TQuadSpriteSclColRot_Render", 0 },
    { 0x80268784u, port_TFadeStateMachine_Render, "PSO3_TFadeStateMachine_Render", 0 },
    /* rendering: the particle element render (render_draw.c) */
    { 0x8003846Cu, port_ParticleElem0_Render, "PSO3_ParticleElem0_Render", 0 },
    /* rendering: the glyph cache lookup, the glyph sprite (render_text.c) */
    { 0x800A2924u, port_FontCache_CheckGeneration, "PSO3_FontCache_CheckGeneration", 0 },
    { 0x800A2988u, port_FontCache_TestGeneration, "PSO3_FontCache_TestGeneration", 0 },
    { 0x800A2AF8u, port_Font_SetupGlyphSprite, "PSO3_Font_SetupGlyphSprite", 0 },
    { 0x800A2324u, port_Font_SetGlyphQuadWidth, "PSO3_Font_SetGlyphQuadWidth", 0 },
    /* rendering: the battle sprite UV lookup (render_draw.c) */
    { 0x80226004u, port_BattleRes_GetSpriteUV, "PSO3_BattleRes_GetSpriteUV", 0 },
    /* rendering: layer element 0x3C, light parameter copy, item shadow transform, the glow node (render_draw.c) */
    { 0x8024FB68u, port_AeLayer_GetElement3C, "PSO3_AeLayer_GetElement3C", 0 },
    { 0x8008E8F8u, port_LightParams_Copy, "PSO3_LightParams_Copy", 0 },
    { 0x80089F30u, port_TItemType02_ApplyDrawTransform, "PSO3_TItemType02_ApplyDrawTransform", 0 },
    { 0x802E28E8u, port_StageComp_SEProp_DrawWithGlowNode, "PSO3_StageComp_SEProp_DrawWithGlowNode", 0 },
    /* rendering: text escape codes, Shift-JIS glyph index, character width class (render_text.c) */
    { 0x800A2068u, port_TNECFontEORFunction_ParseEscapeCodes, "PSO3_TNECFontEORFunction_ParseEscapeCodes", 0 },
    { 0x800A2700u, port_SJIS_ToGlyphIndex, "PSO3_SJIS_ToGlyphIndex", 0 },
    { 0x800A2678u, port_Text_GetCharWidthClass, "PSO3_Text_GetCharWidthClass", 0 },
    /* rendering: typewriter text, the font-10 UI text sprite, the card glyph size (render_draw.c) */
    { 0x80161D80u, port_TTypewriterText_DrawTypewriterText, "PSO3_TTypewriterText_DrawTypewriterText", 0 },
    { 0x80226FE8u, port_UiText_DrawFont10, "PSO3_UiText_DrawFont10", 0 },
    { 0x802246C4u, port_CardGlyph_GetSize, "PSO3_CardGlyph_GetSize", 0 },
    /* rendering: the card sprite queue, the item node tree, the ready-frame glow, shadow / texgen helpers (render_draw.c) */
    { 0x80226C34u, port_CardModTex_QueueSprite, "PSO3_CardModTex_QueueSprite", 0 },
    { 0x8005CFA0u, port_TItem_DrawNodeTree, "PSO3_TItem_DrawNodeTree", 0 },
    { 0x80220F98u, port_TCardReadyFrame_Render, "PSO3_TCardReadyFrame_Render", 0 },
    { 0x800320E8u, port_Shadow_IsEnabled, "PSO3_Shadow_IsEnabled", 0 },
    { 0x80251D5Cu, port_Gx_SetTexCoordGenViaThunk5, "PSO3_Gx_SetTexCoordGenViaThunk5", 0 },
    { 0x800316D4u, port_Gx_SetTexCoordGenViaThunk4, "PSO3_Gx_SetTexCoordGenViaThunk4", 0 },
    /* rendering: layout element and Ae-frame helpers (render_draw.c) */
    { 0x8024EEE4u, port_LayoutElem_Clear, "PSO3_LayoutElem_Clear", 0 },
    { 0x8024EF14u, port_LayoutElem_SetDrawCallback, "PSO3_LayoutElem_SetDrawCallback", 0 },
    { 0x8024F038u, port_LayoutElem_SetText, "PSO3_LayoutElem_SetText", 0 },
    { 0x8024EFF0u, port_LayoutElem_SetTextByIndex, "PSO3_LayoutElem_SetTextByIndex", 0 },
    { 0x8024EEACu, port_AeAnim_ResetChannelFrames, "PSO3_AeAnim_ResetChannelFrames", 0 },
    { 0x8024F264u, port_Ae_SetF20, "PSO3_Ae_SetF20", 0 },
    { 0x8024ED20u, port_TCAeFrm_Get8, "PSO3_TCAeFrm_Get8", 0 },
    { 0x802132E4u, port_TCAeFrm_GetRectPtr, "PSO3_TCAeFrm_GetRectPtr", 0 },
    { 0x8021DA70u, port_TCAeFrm_SetLoadingFrame, "PSO3_TCAeFrm_SetLoadingFrame", 0 },
    { 0x802132ECu, port_TCAeFrm_HasOwner, "PSO3_TCAeFrm_HasOwner", 0 },
    { 0x8021DF34u, port_TCAeFrm_IsTransformDirty, "PSO3_TCAeFrm_IsTransformDirty", 0 },
    { 0x8021D7D4u, port_TCAeFrm_ModifyColor, "PSO3_TCAeFrm_ModifyColor", 0 },
    { 0x8021D818u, port_TCAeFrm_GetExtent, "PSO3_TCAeFrm_GetExtent", 0 },
    { 0x8021D8C8u, port_TCAeFrm_GetScale, "PSO3_TCAeFrm_GetScale", 0 },
    /* rendering: Ae layer frame advance, figure draw colour, texture group index, board fade (render_draw.c) */
    { 0x8024F4B4u, port_TAeLayer_AdvanceFrame, "PSO3_TAeLayer_AdvanceFrame", 0 },
    { 0x80200404u, port_TCFigureHumor_GetDrawColor, "PSO3_TCFigureHumor_GetDrawColor", 0 },
    { 0x8022763Cu, port_TCardModTex_GetTexIndexForGroup, "PSO3_TCardModTex_GetTexIndexForGroup", 0 },
    { 0x801DBB1Cu, port_StageComp_AnimModelB_GetFadeScale, "PSO3_StageComp_AnimModelB_GetFadeScale", 0 },
    /* rendering: the second particle render, the camera front test, the geyser render (render_draw.c) */
    { 0x80039CB8u, port_ParticleElem1_Render, "PSO3_ParticleElem1_Render", 0 },
    { 0x8022841Cu, port_Camera_ProjectAndTestFront, "PSO3_Camera_ProjectAndTestFront", 0 },
    { 0x802793A4u, port_TObjKazariGeyserMizu_Render, "PSO3_TObjKazariGeyserMizu_Render", 0 },
    /* rendering: the projected-shadow setup (render_draw.c) */
    { 0x800316FCu, port_Gfx_SetupShadowTev, "PSO3_Gfx_SetupShadowTev", 0 },
    { 0x8003134Cu, port_Camera_GetViewOffsetNorm, "PSO3_Camera_GetViewOffsetNorm", 0 },
    { 0x80031B20u, port_Camera_FovToShadowScale, "PSO3_Camera_FovToShadowScale", 0 },
    { 0x800318A4u, port_Shadow_BuildLightMatrixFromCamera, "PSO3_Shadow_BuildLightMatrixFromCamera", 0 },
    /* rendering: mesh UV scroll, card draw callbacks, Ae-frame highlight and position (render_draw.c) */
    { 0x801B37F8u, port_Mesh_OffsetUVArrays, "PSO3_Mesh_OffsetUVArrays", 0 },
    { 0x801B37B8u, port_Mesh_OffsetUVArrays_Thunk, "PSO3_Mesh_OffsetUVArrays_Thunk", 0 },
    { 0x80224E6Cu, port_LayoutElem_SetPackedDrawCallback, "PSO3_LayoutElem_SetPackedDrawCallback", 0 },
    { 0x80224E40u, port_LayoutElem_SetDrawCallback_Thunk4, "PSO3_LayoutElem_SetDrawCallback_Thunk4", 0 },
    { 0x80213018u, port_TCAeFrm_SetHighlight, "PSO3_TCAeFrm_SetHighlight", 0 },
    { 0x8021D9C8u, port_TCAeFrm_GetPosition, "PSO3_TCAeFrm_GetPosition", 0 },
    { 0x8021D958u, port_TCAeFrm_GetTopLeft, "PSO3_TCAeFrm_GetTopLeft", 0 },
    /* rendering: indirect texture setup, the board reflection draw, card texture lookups (render_draw.c) */
    { 0x8019637Cu, port_Gx_SetupIndirectTexture, "PSO3_Gx_SetupIndirectTexture", 0 },
    { 0x801DB81Cu, port_StageComp_AnimModelB_DrawWithReflection, "PSO3_StageComp_AnimModelB_DrawWithReflection", 0 },
    { 0x80227EE0u, port_TCardModTex_GetLoadedTexList, "PSO3_TCardModTex_GetLoadedTexList", 0 },
    { 0x8022766Cu, port_TCardModTex_FindLoaderSlot, "PSO3_TCardModTex_FindLoaderSlot", 0 },
    /* rendering: board cell lookups, particle colours, Ae-layer frame draw, expire checks (render_draw.c) */
    { 0x80035654u, port_TParticleCtrl_CopyRgba, "PSO3_TParticleCtrl_CopyRgba", 0 },
    { 0x8024F2A0u, port_AeObj_UpdateParticleCtrl34, "PSO3_AeObj_UpdateParticleCtrl34", 0 },
    { 0x8021767Cu, port_AnimCtl_IsPlaying, "PSO3_AnimCtl_IsPlaying", 0 },
    { 0x8021CB48u, port_TCFigure_IsAnimPlaying, "PSO3_TCFigure_IsAnimPlaying", 0 },
    { 0x801DCC3Cu, port_StageComp_AnimModelB_GetBoardCell, "PSO3_StageComp_AnimModelB_GetBoardCell", 0 },
    { 0x801DCCA0u, port_StageComp_AnimModelB_GetSelectedCell, "PSO3_StageComp_AnimModelB_GetSelectedCell", 0 },
    { 0x80037BBCu, port_TExpireEffectA_CheckExpire, "PSO3_TExpireEffectA_CheckExpire", 0 },
    { 0x800393D8u, port_TExpireEffectB_CheckExpire, "PSO3_TExpireEffectB_CheckExpire", 0 },
    { 0x8024F2ECu, port_Ae_Get4, "PSO3_Ae_Get4", 0 },
    { 0x8024F300u, port_TAeLayer_GetDrawParams, "PSO3_TAeLayer_GetDrawParams", 0 },
    { 0x8024F3C0u, port_TAeLayer_DrawFrame, "PSO3_TAeLayer_DrawFrame", 0 },
    { 0x80214E1Cu, port_TCAeFrmDice_Render, "PSO3_TCAeFrmDice_Render", 0 },
    { 0x80213150u, port_TCAeFrm_ReleaseAeSlot, "PSO3_TCAeFrm_ReleaseAeSlot", 0 },
    /* rendering: card digits and textures, the Ninja state save / restore, TEV stage B, shadow off (render_draw.c) */
    { 0x8021E934u, port_LayoutElem_SetDigits, "PSO3_LayoutElem_SetDigits", 0 },
    { 0x80227380u, port_TCardModTex_ResolveTexIndex, "PSO3_TCardModTex_ResolveTexIndex", 0 },
    { 0x802272B0u, port_CardModTex_GetTexture, "PSO3_CardModTex_GetTexture", 0 },
    { 0x8022185Cu, port_TParticleCtrl_CopyRgba_Thunk, "PSO3_TParticleCtrl_CopyRgba_Thunk", 0 },
    { 0x802217F0u, port_Nj_SetupConstantMaterialWith3D, "PSO3_Nj_SetupConstantMaterialWith3D", 0 },
    { 0x802118F0u, port_Gx_SetupTevStagesB, "PSO3_Gx_SetupTevStagesB", 0 },
    { 0x801B3D00u, port_Gx_DisableIndirect, "PSO3_Gx_DisableIndirect", 0 },
    { 0x80031994u, port_Shadow_Disable, "PSO3_Shadow_Disable", 0 },
    { 0x80212A08u, port_Gx_SetTexCoordGen_Thunk3, "PSO3_Gx_SetTexCoordGen_Thunk3", 0 },
    { 0x8021199Cu, port_Gx_SetTexCoordGenViaThunk3A, "PSO3_Gx_SetTexCoordGenViaThunk3A", 0 },
    /* rendering: sprite clipping, light colours, the SJIS glyph map, layout number / sprite callbacks (render_draw.c) */
    { 0x80158960u, port_Sprite_ClipToWindowRect, "PSO3_Sprite_ClipToWindowRect", 0 },
    { 0x8009001Cu, port_TObjEnemyBase_UnpackLightColors, "PSO3_TObjEnemyBase_UnpackLightColors", 0 },
    { 0x80224740u, port_CardFont_SjisToGlyph, "PSO3_CardFont_SjisToGlyph", 0 },
    { 0x80224B34u, port_LayoutElem_SetGlyphNumber, "PSO3_LayoutElem_SetGlyphNumber", 0 },
    { 0x80224A14u, port_LayoutElem_SetDrawCallback_Thunk14, "PSO3_LayoutElem_SetDrawCallback_Thunk14", 0 },
    { 0x80224A78u, port_LayoutElem_SetDrawCallback_Thunk15, "PSO3_LayoutElem_SetDrawCallback_Thunk15", 0 },
    { 0x80213070u, port_TCAeFrm_SetKind38, "PSO3_TCAeFrm_SetKind38", 0 },
    { 0x80212A30u, port_TCAeFrm_SetSecondaryOwner, "PSO3_TCAeFrm_SetSecondaryOwner", 0 },
    { 0x8024EFA4u, port_LayoutElem_SetKind2, "PSO3_LayoutElem_SetKind2", 0 },
    { 0x80186B14u, port_Nj_SetTexNumAndFlag, "PSO3_Nj_SetTexNumAndFlag", 0 },
    { 0x80186AE8u, port_Nj_ResetTexNumAndFlag, "PSO3_Nj_ResetTexNumAndFlag", 0 },
    { 0x80195FD0u, port_Gx_DisableIndirect_b, "PSO3_Gx_DisableIndirect_b", 0 },
    { 0x80224EDCu, port_Color_Modulate_Thunk, "PSO3_Color_Modulate_Thunk", 0 },
    { 0x8002065Cu, port_TCameraCtrl_IsInfOrNan, "PSO3_TCameraCtrl_IsInfOrNan", 0 },
    /* rendering: the Ae-frame update - frame item motion / colour, the Ae object sync (render_draw.c) */
    { 0x8024F2E0u, port_CardObj_SetXY18, "PSO3_CardObj_SetXY18", 0 },
    { 0x8024F2CCu, port_CardObj_SetScale28, "PSO3_CardObj_SetScale28", 0 },
    { 0x8024F2D8u, port_Object_GetFloat20, "PSO3_Object_GetFloat20", 0 },
    { 0x8021DA78u, port_Global_Get44a0, "PSO3_Global_Get44a0", 0 },
    { 0x80214604u, port_Object_ProcessM, "PSO3_Object_ProcessM", 0 },
    { 0x80212A7Cu, port_TCFrameItem_Update, "PSO3_TCFrameItem_Update", 0 },
    { 0x8021DAD0u, port_TCAeFrm_Update, "PSO3_TCAeFrm_Update", 0 },
    /* rendering: the fade state machine step, the card-figure overlay draw setup (render_draw.c) */
    { 0x8026887Cu, port_TFadeStateMachine_Update, "PSO3_TFadeStateMachine_Update", 0 },
    { 0x80211570u, port_CardFigure_BeginOverlayDraw, "PSO3_CardFigure_BeginOverlayDraw", 0 },
    { 0x802110C4u, port_CardFigure_EndOverlayDraw, "PSO3_CardFigure_EndOverlayDraw", 0 },
    /* rendering: the two particle elements' steps (render_draw.c) */
    { 0x80037C60u, port_ParticleElem0_Update, "PSO3_ParticleElem0_Update", 0 },
    { 0x8003940Cu, port_ParticleElem1_Update, "PSO3_ParticleElem1_Update", 0 },
    /* rendering: weapon trail draws, the env-map model renderer, player / figure body draws (render_draw.c) */
    { 0x8001E930u, port_Obj_Get1C, "PSO3_Obj_Get1C", 0 },
    { 0x8000EFECu, port_TestFlagsAt30, "PSO3_TestFlagsAt30", 0 },
    { 0x80063BCCu, port_TItemEffCane_TestFlags1C0, "PSO3_TItemEffCane_TestFlags1C0", 0 },
    { 0x800D8188u, port_TObjPlayer_DrawExtra_Nop, "PSO3_TObjPlayer_DrawExtra_Nop", 0 },
    { 0x800DCC1Cu, port_TParticleCtrl_CopyRgba_Thunk3, "PSO3_TParticleCtrl_CopyRgba_Thunk3", 0 },
    { 0x800DCBD8u, port_Nj_ApplyMaterialState, "PSO3_Nj_ApplyMaterialState", 0 },
    { 0x8007A8BCu, port_TItemDualTrail_DrawWithTrails, "PSO3_TItemDualTrail_DrawWithTrails", 0 },
    { 0x8007A95Cu, port_TItemDualTrail_RenderModelPass3, "PSO3_TItemDualTrail_RenderModelPass3", 0 },
    { 0x8007AA9Cu, port_TItemDualTrail_RenderModel, "PSO3_TItemDualTrail_RenderModel", 0 },
    { 0x802D0A64u, port_TEnvMapModelRenderer_Render, "PSO3_TEnvMapModelRenderer_Render", 0 },
    { 0x801F4C88u, port_TCFigureHumor_DrawBody, "PSO3_TCFigureHumor_DrawBody", 0 },
    { 0x801F4D74u, port_TCFigurePlayer_DrawModel, "PSO3_TCFigurePlayer_DrawModel", 0 },
    { 0x801F4BA4u, port_TOwnerStateSync_Render, "PSO3_TOwnerStateSync_Render", 0 },
    { 0x80200DF4u, port_TCFigureHumor_DrawBodyIfOwned, "PSO3_TCFigureHumor_DrawBodyIfOwned", 0 },
    { 0x80200DA4u, port_TCFigureHumor_DrawModel, "PSO3_TCFigureHumor_DrawModel", 0 },
    { 0x800CDBDCu, port_TObjPlayer_DrawEnvMapped, "PSO3_TObjPlayer_DrawEnvMapped", 0 },
    { 0x80267A28u, port_TCAeLayBattle0_Render, "PSO3_TCAeLayBattle0_Render", 0 },
    { 0x8005D164u, port_TItem_DrawTreeWithModels, "PSO3_TItem_DrawTreeWithModels", 0 },
    /* rendering: the creature figure's second render, the player's attached parts (render_draw.c) */
    { 0x8020DB60u, port_TCFigureCreatureBase_Render2, "PSO3_TCFigureCreatureBase_Render2", 0 },
    { 0x800D818Cu, port_TObjPlayer_DrawAttachedParts, "PSO3_TObjPlayer_DrawAttachedParts", 0 },
    /* rendering: the creature figure's main render (render_draw.c) */
    { 0x8020DD20u, port_TCFigureCreatureBase_Render, "PSO3_TCFigureCreatureBase_Render", 0 },
    /* rendering: the particle pool allocator, the Ae animation traversal, the dice frame update (render_draw.c) */
    { 0x80033F08u, port_ParticlePool_Alloc, "PSO3_ParticlePool_Alloc", 0 },
    { 0x80250374u, port_AeAnim_Traverse, "PSO3_AeAnim_Traverse", 0 },
    { 0x80214818u, port_TCAeFrmDice_Update, "PSO3_TCAeFrmDice_Update", 0 },
    /* rendering: creature-figure card lookups, draw-line task helpers, anim state (render_draw.c) */
    { 0x80210960u, port_TCFigureCreatureBase_GetOwnerCardData, "PSO3_TCFigureCreatureBase_GetOwnerCardData", 0 },
    { 0x802109FCu, port_TCFigureCreatureBase_GetCardSlotObj, "PSO3_TCFigureCreatureBase_GetCardSlotObj", 0 },
    { 0x80210994u, port_TCFigureCreatureBase_GetSlotCardData, "PSO3_TCFigureCreatureBase_GetSlotCardData", 0 },
    { 0x8020C8B8u, port_TCFigureCreatureBase_GetSlotCardSubD8, "PSO3_TCFigureCreatureBase_GetSlotCardSubD8", 0 },
    { 0x802109C8u, port_TCFigureCreatureBase_GetBattleSlotEntry, "PSO3_TCFigureCreatureBase_GetBattleSlotEntry", 0 },
    { 0x802129A0u, port_TCFigureCreatureBase_GetMapFolderEntry, "PSO3_TCFigureCreatureBase_GetMapFolderEntry", 0 },
    { 0x8020E76Cu, port_TCFigureCreatureBase_IsCardDataEmpty, "PSO3_TCFigureCreatureBase_IsCardDataEmpty", 0 },
    { 0x80201254u, port_TCFigureHumor_GetFlags100, "PSO3_TCFigureHumor_GetFlags100", 0 },
    { 0x8020DD18u, port_TCFigureCreatureBase_GetU32_164Slot53, "PSO3_TCFigureCreatureBase_GetU32_164Slot53", 0 },
    { 0x80018220u, port_TAdDrawLineTask_ClearFlag10, "PSO3_TAdDrawLineTask_ClearFlag10", 0 },
    { 0x80017DA8u, port_TAdDrawLineCtrl_GetInstance, "PSO3_TAdDrawLineCtrl_GetInstance", 0 },
    { 0x8021CADCu, port_AnimCtl_IsPlayingAndGetSub20, "PSO3_AnimCtl_IsPlayingAndGetSub20", 0 },
    /* rendering: the spot-light shadow projection, the tinted env-map draw, the phase frame render (render_draw.c) */
    { 0x800319E4u, port_Shadow_SetupSpotProjection, "PSO3_Shadow_SetupSpotProjection", 0 },
    { 0x801865A0u, port_ChrModel_DrawEnvMapTinted, "PSO3_ChrModel_DrawEnvMapTinted", 0 },
    { 0x802159FCu, port_TCAeFrmPhase_Render, "PSO3_TCAeFrmPhase_Render", 0 },
    /* rendering: the mag fade state, battle layer update, bone capture, particle slots, weapon trails (render_draw.c) */
    { 0x801D7158u, port_TParticleCtrl_CopyRgba_Thunk4, "PSO3_TParticleCtrl_CopyRgba_Thunk4", 0 },
    { 0x801D7188u, port_ParticleCtrl_CopyRgba_Thunk4, "PSO3_ParticleCtrl_CopyRgba_Thunk4", 0 },
    { 0x801D707Cu, port_TParticleCtrl_CopyRgbaViaThunk4, "PSO3_TParticleCtrl_CopyRgbaViaThunk4", 0 },
    { 0x801D70B8u, port_ItemMag_SetFade, "PSO3_ItemMag_SetFade", 0 },
    { 0x801D71DCu, port_TParticleCtrl_CopyRgba_Thunk2, "PSO3_TParticleCtrl_CopyRgba_Thunk2", 0 },
    { 0x801D7228u, port_ParticleCtrl_CopyRgba_Thunk3, "PSO3_ParticleCtrl_CopyRgba_Thunk3", 0 },
    { 0x80264110u, port_TCAeLayBattle0_UpdateLayers, "PSO3_TCAeLayBattle0_UpdateLayers", 0 },
    { 0x80211AA8u, port_TCFigure_BeginBoneCapture, "PSO3_TCFigure_BeginBoneCapture", 0 },
    { 0x8020BCACu, port_TCFigureCreatureBase_StopParticleSlot, "PSO3_TCFigureCreatureBase_StopParticleSlot", 0 },
    { 0x802056D0u, port_TCFigureRiRi_MotionNodeCallback, "PSO3_TCFigureRiRi_MotionNodeCallback", 0 },
    { 0x800794B8u, port_TItemWeapon_UpdateTrailEffect, "PSO3_TItemWeapon_UpdateTrailEffect", 0 },
    /* rendering: the phase frame update (render_draw.c) */
    { 0x80215608u, port_TCAeFrmPhase_Update, "PSO3_TCAeFrmPhase_Update", 0 },
    /* rendering: motion clips, creature-figure pose / time / hover / state, Ae object update (render_draw.c) */
    { 0x802CF610u, port_Motion_IsFrameInClip, "PSO3_Motion_IsFrameInClip", 0 },
    { 0x802CF580u, port_Motion_IsFrameInClipViaThunk, "PSO3_Motion_IsFrameInClipViaThunk", 0 },
    { 0x802107ACu, port_TCFigureCreatureBase_GetPosAndRot, "PSO3_TCFigureCreatureBase_GetPosAndRot", 0 },
    { 0x80210A98u, port_TCFigureCreatureBase_GetFrameTime, "PSO3_TCFigureCreatureBase_GetFrameTime", 0 },
    { 0x80212624u, port_TCFigureMotion_GetPosAndRot, "PSO3_TCFigureMotion_GetPosAndRot", 0 },
    { 0x802126B8u, port_TCFigureMotion_AdvanceMotion, "PSO3_TCFigureMotion_AdvanceMotion", 0 },
    { 0x8020C844u, port_TCFigureCreatureBase_GetHoverOffset, "PSO3_TCFigureCreatureBase_GetHoverOffset", 0 },
    { 0x8020BF00u, port_TCFigureCreatureBase_IsDeadOrOverDamaged, "PSO3_TCFigureCreatureBase_IsDeadOrOverDamaged", 0 },
    { 0x8020BF70u, port_TCFigureCreatureBase_SyncOwnerState, "PSO3_TCFigureCreatureBase_SyncOwnerState", 0 },
    { 0x8024FCE0u, port_TAeObject_Update, "PSO3_TAeObject_Update", 0 },
    /* rendering: the creature figure's status aura (render_draw.c) */
    { 0x8020A0ECu, port_TCFigureCreatureBase_UpdateStatusAura, "PSO3_TCFigureCreatureBase_UpdateStatusAura", 0 },
    /* rendering: the object motion player (render_draw.c) */
    { 0x800A0A68u, port_TObjMotion_TestFlagB0, "PSO3_TObjMotion_TestFlagB0", 0 },
    { 0x80042A50u, port_TObjMotion_ClearFlagsB0, "PSO3_TObjMotion_ClearFlagsB0", 0 },
    { 0x800A0244u, port_TObjMotion_GetMotionPtr, "PSO3_TObjMotion_GetMotionPtr", 0 },
    { 0x800A021Cu, port_TObjMotion_CacheMotionPtr, "PSO3_TObjMotion_CacheMotionPtr", 0 },
    { 0x800A0A54u, port_TObjMotion_SetMotionFlag80, "PSO3_TObjMotion_SetMotionFlag80", 0 },
    { 0x800A0804u, port_TObjMotion_BeginMotion, "PSO3_TObjMotion_BeginMotion", 0 },
    { 0x800A0BACu, port_TObjMotion_AdvanceMotion, "PSO3_TObjMotion_AdvanceMotion", 0 },
    /* rendering: the figure animation flags (render_draw.c) */
    { 0x8021A110u, port_StageComp_ChildHost_GetFigureAnimFlags, "PSO3_StageComp_ChildHost_GetFigureAnimFlags", 0 },
    /* rendering: the node sine sway, the player texture loader (render_draw.c) */
    { 0x8005A1A8u, port_Obj_UpdateSineMotionAlt3, "PSO3_Obj_UpdateSineMotionAlt3", 0 },
    { 0x802C8A40u, port_TCCPlayerTexLoad_Update, "PSO3_TCCPlayerTexLoad_Update", 0 },
    /* rendering: struct copies, float bits, window rect scale, ready-frame timer / scale (render_draw.c) */
    { 0x80201DA0u, port_TCFrameItem_Get_20, "PSO3_TCFrameItem_Get_20", 0 },
    { 0x8024FBD8u, port_Struct3c_CopyU16Floats, "PSO3_Struct3c_CopyU16Floats", 0 },
    { 0x800A2ED0u, port_Struct20_CopyFloats, "PSO3_Struct20_CopyFloats", 0 },
    { 0x8022790Cu, port_Struct20_CopyWordFloats, "PSO3_Struct20_CopyWordFloats", 0 },
    { 0x8009F508u, port_BitsToFloat, "PSO3_BitsToFloat", 0 },
    { 0x8009F4F4u, port_Math_FloatBits, "PSO3_Math_FloatBits", 0 },
    { 0x801585A0u, port_Window_ScaleRect, "PSO3_Window_ScaleRect", 0 },
    { 0x8021F29Cu, port_TCardReadyFrame_IsReadyByTimer, "PSO3_TCardReadyFrame_IsReadyByTimer", 0 },
    { 0x8021F224u, port_TCardReadyFrame_GetScale, "PSO3_TCardReadyFrame_GetScale", 0 },
    { 0x8021E464u, port_TCardReadyFrame_TickReadyTimer, "PSO3_TCardReadyFrame_TickReadyTimer", 0 },
    /* rendering: the ready frame update (render_draw.c) */
    { 0x80220914u, port_TCardReadyFrame_Update, "PSO3_TCardReadyFrame_Update", 0 },
    /* rendering: flagged child render, the item render dispatch (render_draw.c) */
    { 0x80134688u, port_TObject_RenderFlaggedChildren, "PSO3_TObject_RenderFlaggedChildren", 0 },
    { 0x8005E338u, port_TItem_Render, "PSO3_TItem_Render", 0 },
    /* rendering: board to world, photon colours (render_draw.c) */
    { 0x801DB9ACu, port_StageComp_AnimModelB_BoardToWorld, "PSO3_StageComp_AnimModelB_BoardToWorld", 0 },
    { 0x80077DE4u, port_ItemPMT_GetPhotonColor, "PSO3_ItemPMT_GetPhotonColor", 0 },
    { 0x8007B068u, port_TItemEquip_GetPhotonColor, "PSO3_TItemEquip_GetPhotonColor", 0 },
    /* rendering: window rect animation, the card drawn at a calculated point (render_draw.c) */
    { 0x80150CB0u, port_Window_AnimateRectStep, "PSO3_Window_AnimateRectStep", 0 },
    { 0x802251F8u, port_CardDraw_DrawCardAtCalculatedPoint, "PSO3_CardDraw_DrawCardAtCalculatedPoint", 0 },
    /* rendering: the figure idle animation picker (render_draw.c) */
    { 0x80216528u, port_StageComp_ChildHost_PickIdleAnim, "PSO3_StageComp_ChildHost_PickIdleAnim", 0 },
    { 0x802166E8u, port_StageComp_ChildHost_IsIdleAnimHolding, "PSO3_StageComp_ChildHost_IsIdleAnimHolding", 0 },
    { 0x8021671Cu, port_StageComp_ChildHost_IsIdleAnimFinished, "PSO3_StageComp_ChildHost_IsIdleAnimFinished", 0 },
    /* rendering: the player text-texture cache, the screen capture flag (render_draw.c) */
    { 0x802C8D90u, port_TCardPsoText2_ResetThunk, "PSO3_TCardPsoText2_ResetThunk", 0 },
    { 0x802C9244u, port_TCardPsoText2_Reset_Thunk, "PSO3_TCardPsoText2_Reset_Thunk", 0 },
    { 0x802C91DCu, port_TCardPsoText2_Reset_Thunk2, "PSO3_TCardPsoText2_Reset_Thunk2", 0 },
    { 0x802C937Cu, port_TCardPsoText2_ResetViaThunk2, "PSO3_TCardPsoText2_ResetViaThunk2", 0 },
    { 0x800314C8u, port_TScreenCaptureEffect_GetFlag10, "PSO3_TScreenCaptureEffect_GetFlag10", 0 },
    /* rendering: the Ae object loader, the battle board render (render_draw.c) */
    { 0x8024F890u, port_TAeObject_UpdateLoad, "PSO3_TAeObject_UpdateLoad", 0 },
    { 0x801DBC00u, port_StageComp_AnimModelB_RenderBoard, "PSO3_StageComp_AnimModelB_RenderBoard", 0 },
    /* rendering: the particle emitter update (render_draw.c) */
    { 0x80034C10u, port_TParticleCtrl_Update, "PSO3_TParticleCtrl_Update", 0 },
    /* rendering: the battle HUD icon list (render_draw.c) */
    { 0x80286388u, port_TIconList_Update, "PSO3_TIconList_Update", 0 },
    /* rendering: the card frame renderer (target selector) update (render_draw.c) */
    { 0x8030C504u, port_TCardAeFrmRenderer_Update, "PSO3_TCardAeFrmRenderer_Update", 0 },
    /* rendering: boxed / wrapped layout text (render_draw.c) */
    { 0x8022341Cu, port_LayoutElem_DrawTextBoxed, "PSO3_LayoutElem_DrawTextBoxed", 0 },
    /* rendering: the second particle element update (render_draw.c) */
    { 0x8003A930u, port_ParticleElem2_Update, "PSO3_ParticleElem2_Update", 0 },
    /* rendering: the battle HUD set-card entry (render_draw.c) */
    { 0x802642C0u, port_BattleHud_DrawSetCardEntry, "PSO3_BattleHud_DrawSetCardEntry", 0 },
    /* rendering: the second particle element render (render_draw.c) */
    { 0x8003AEACu, port_ParticleElem2_Render, "PSO3_ParticleElem2_Render", 0 },
    /* rendering: the battle HUD set-card row layout (render_draw.c) */
    { 0x80263B10u, port_BattleHud_LayoutSetCardRow, "PSO3_BattleHud_LayoutSetCardRow", 0 },
    /* rendering: the dice charge gauge (render_draw.c) */
    { 0x802BCCA0u, port_TCAeLayDiceCharge_Update, "PSO3_TCAeLayDiceCharge_Update", 0 },
    /* rendering: the player texture controller (render_draw.c) */
    { 0x802C9BC0u, port_TCCPlayerTexCtrl_Update, "PSO3_TCCPlayerTexCtrl_Update", 0 },
    /* rendering: the card range overlay (render_draw.c) */
    { 0x8021ED8Cu, port_Board_DrawRangeOverlay, "PSO3_Board_DrawRangeOverlay", 0 },
    /* rendering: layout digits (render_draw.c) */
    { 0x8021E520u, port_LayoutElem_DrawDigits, "PSO3_LayoutElem_DrawDigits", 0 },
    /* rendering: the win / lose banner (render_draw.c) */
    { 0x8021602Cu, port_TCAeLayWinLose_Update, "PSO3_TCAeLayWinLose_Update", 0 },
    /* rendering: the turn banner (render_draw.c) */
    { 0x802B5960u, port_TCAeLayTurn_Update, "PSO3_TCAeLayTurn_Update", 0 },
    /* rendering: the big card's flip (render_draw.c) */
    { 0x80213F6Cu, port_TCAeFrmBigCard_UpdateCardFlip, "PSO3_TCAeFrmBigCard_UpdateCardFlip", 0 },
    /* rendering: the fog controller (render_draw.c) */
    { 0x8004EF58u, port_TFogCtrl_Update, "PSO3_TFogCtrl_Update", 0 },
    /* rendering: the alternate registered particle spawner (render_draw.c) */
    { 0x8003A400u, port_ParticleElem_SpawnRegisteredAlt, "PSO3_ParticleElem_SpawnRegisteredAlt", 0 },
    /* rendering: the first particle element's constructor (render_draw.c) */
    { 0x80038A70u, port_ParticleElem0_Ctor, "PSO3_ParticleElem0_Ctor", 0 },
    /* rendering: the anim scripts' UV float pair (render_draw.c) */
    { 0x8011BC84u, port_AnimScript_EvalAndCallPair, "PSO3_AnimScript_EvalAndCallPair", 0 },
    /* rendering: the one-line battle frame's text (render_draw.c) */
    { 0x802150B4u, port_TCAeFrmOneLine_Update, "PSO3_TCAeFrmOneLine_Update", 0 },
    /* rendering: the pre-dice pose banner (render_draw.c, RETRY 2) */
    { 0x802AB304u, port_TCAeLayPreDice_Update, "PSO3_TCAeLayPreDice_Update", 0 },
    /* rules: the battle player's per-card state record (state.c) */
    { 0x801EC26Cu, port_BattlePlayer_ComputeCardState, "PSO3_BattlePlayer_ComputeCardState", 0 },
    { 0x8024A61Cu, port_Combat_ApplyPowerOverrides,  "PSO3_Combat_ApplyPowerOverrides", 0 },
    /* rules: the assist list (assist.c) */
    { 0x80269288u, port_Player_IsAssistImmune, "PSO3_Player_IsAssistImmune", 0 },
    { 0x802696F4u, port_AssistMgr_RefreshCodes, "PSO3_AssistMgr_RefreshCodes", 0 },
    { 0x802695A4u, port_AssistList_Rebuild, "PSO3_AssistList_Rebuild", 0 },
    { 0x80269354u, port_AssistList_BuildEffectCodes, "PSO3_AssistList_BuildEffectCodes", 0 },
    { 0x8026925Cu, port_AssistList_GetEffectCodeAt, "PSO3_AssistList_GetEffectCodeAt", 0 },
    /* rules: Story Character ownership and the card record cache (state.c) */
    { 0x801E9AA4u, port_Card_IsStoryCharOwned, "PSO3_Card_IsStoryCharOwned", 0 },
    { 0x801E97F0u, port_Battle_GetCardRecordForPlayer, "PSO3_Battle_GetCardRecordForPlayer", 0 },
    { 0x801DF514u, port_TCMapFolder_GetSeatOrActivePlayerObj, "PSO3_TCMapFolder_GetSeatOrActivePlayerObj", 0 },
    { 0x80027B64u, port_Collision_RayTriangle, "PSO3_Collision_RayTriangle", 0 },
    /* rules: record copies (state.c) */
    { 0x801ECE78u, port_ActionRec_Copy, "PSO3_ActionRec_Copy", 0 },
    { 0x801E31E8u, port_CardState_Copy, "PSO3_CardState_Copy", 0 },
    { 0x8022553Cu, port_Struct60_Copy, "PSO3_Struct60_Copy", 0 },
    { 0x801EDB50u, port_CardSlotState_Copy, "PSO3_CardSlotState_Copy", 0 },
    { 0x801EFDB4u, port_TCardRuler_PhaseTimerReset, "PSO3_TCardRuler_PhaseTimerReset", 0 },
    { 0x80316990u, port_Buffer_ReadByte, "PSO3_Buffer_ReadByte", 0 },
    { 0x80316AFCu, port_Random_StepLfsr, "PSO3_Random_StepLfsr", 0 },
    { 0x803169D4u, port_Mem_CopyThunk2, "PSO3_Mem_CopyThunk2", 0 },
    { 0x8002A6D4u, port_V2Crypt_Crypt, "PSO3_V2Crypt_Crypt", 0 },
    { 0x8002A794u, port_V2Crypt_Mix, "PSO3_V2Crypt_Mix", 0 },
    { 0x8002A73Cu, port_V2Crypt_Next, "PSO3_V2Crypt_Next", 0 },
    { 0x80316AE8u, port_Stream_ReadByteAdvance, "PSO3_Stream_ReadByteAdvance", 0 },
    { 0x80197310u, port_Gx_ComputeOffset2, "PSO3_Gx_ComputeOffset2", 0 },
    { 0x801D959Cu, port_TV3Crypt_V3Crypt_Mix, "PSO3_TV3Crypt_V3Crypt_Mix", 0 },
    { 0x801D9600u, port_TV3Crypt_V3Crypt_Init, "PSO3_TV3Crypt_V3Crypt_Init", 0 },
    { 0x8008CEB8u, port_Kbd_IsCtrlHeld, "PSO3_Kbd_IsCtrlHeld", 0 },
    { 0x800CA3C8u, port_Pad_UpdateHoldCounter, "PSO3_Pad_UpdateHoldCounter", 0 },
    { 0x800CA3ECu, port_Pad_UpdateHoldCounters, "PSO3_Pad_UpdateHoldCounters", 0 },
    { 0x8014B418u, port_EnvSound_GetField, "PSO3_EnvSound_GetField", 0 },
    { 0x8008D014u, port_Kbd_IsShiftHeld, "PSO3_Kbd_IsShiftHeld", 0 },
    { 0x8008CFE8u, port_Kbd_IsAltHeld, "PSO3_Kbd_IsAltHeld", 0 },
    { 0x80018538u, port_UIObject_SetFlag0x10, "PSO3_UIObject_SetFlag0x10", 0 },
    { 0x800C64F0u, port_SplitScreen_IsActive, "PSO3_SplitScreen_IsActive", 0 },
    { 0x800C9290u, port_Kbd_IsKeyDown_Thunk, "PSO3_Kbd_IsKeyDown_Thunk", 0 },
    { 0x800C91C8u, port_Kbd_NoModifiers_ThunkA, "PSO3_Kbd_NoModifiers_ThunkA", 0 },
    { 0x800CA14Cu, port_Kbd_PopQueuedChar, "PSO3_Kbd_PopQueuedChar", 0 },
    { 0x8012D754u, port_TObj_GetU16_1C_Thunk, "PSO3_TObj_GetU16_1C_Thunk", 0 },
    { 0x800FDA74u, port_TQuadSpriteBase_Ctor, "PSO3_TQuadSpriteBase_Ctor", 0 },
    { 0x8038D318u, port_Nj_GetPeripheral, "PSO3_Nj_GetPeripheral", 0 },
    { 0x8001C7F8u, port_TBinModel_Release, "PSO3_TBinModel_Release", 0 },
    { 0x800C9DDCu, port_Pad_MapControllers, "PSO3_Pad_MapControllers", 0 },
    { 0x800C6D68u, port_BattleScene_FrameTick, "PSO3_BattleScene_FrameTick", 0 },
    { 0x80133938u, port_TAdDrawLineTask_RenderAndClear, "PSO3_TAdDrawLineTask_RenderAndClear", 0 },
    { 0x801975ECu, port_IndirectInfo_Load, "PSO3_IndirectInfo_Load", 0 },
    { 0x8004D334u, port_RelFile_ApplyRelocations, "PSO3_RelFile_ApplyRelocations", 0 },
    { 0x8008D0CCu, port_Kbd_IsKeyDown, "PSO3_Kbd_IsKeyDown", 0 },
    { 0x8008D108u, port_Kbd_GetLayoutKind, "PSO3_Kbd_GetLayoutKind", 0 },
    { 0x8008CE54u, port_Kbd_NoModifiers, "PSO3_Kbd_NoModifiers", 0 },
    { 0x8012EA50u, port_SplitScreen_GateValue, "PSO3_SplitScreen_GateValue", 0 },
    { 0x8000F0E0u, port_TObjFieldBase_GetU16_1C, "PSO3_TObjFieldBase_GetU16_1C", 0 },
    { 0x800FDE8Cu, port_QuadSprites_Init, "PSO3_QuadSprites_Init", 0 },
    { 0x8001B848u, port_SysHeap_Free_Thunk3, "PSO3_SysHeap_Free_Thunk3", 0 },
    { 0x80346500u, port_rand, "rand", 0 },
    { 0x800A5494u, port_OperatorNew, "PSO3_OperatorNew", 0 },
    { 0x8000E414u, port_Mem_FillForward, "PSO3_Mem_FillForward", 0 },
    { 0x80318FB4u, port_DCStoreRange, "DCStoreRange", 0 },
    { 0x80318F84u, port_DCFlushRange, "DCFlushRange", 0 },
    { 0x80318F58u, port_DCInvalidateRange, "DCInvalidateRange", 0 },
    { 0x8034791Cu, port_strncpy, "strncpy", 0 },
    { 0x80031C80u, port_Shadow_RenderToTexture, "PSO3_Shadow_RenderToTexture", 0 },
    { 0x80347A18u, port_strlen, "strlen", 0 },
    { 0x800A546Cu, port_OperatorDelete, "PSO3_OperatorDelete", 0 },
    { 0x8012DE5Cu, port_TShopSequenceFactory_Ret0Slot4, "PSO3_TShopSequenceFactory_Ret0Slot4", 0 },
    { 0x80134514u, port_Heap_Alloc, "PSO3_Heap_Alloc", 0 },
    { 0x8031E738u, port_OSGetSystemTime, "__OSGetSystemTime", 0 },
    { 0x800C6E3Cu, port_Task_RunUpdateMasks, "PSO3_Task_RunUpdateMasks", 0 },
    { 0x802CA36Cu, port_TAmemCacheRead_CreateIfBattle, "PSO3_TAmemCacheRead_CreateIfBattle", 0 },
    { 0x8004CCACu, port_FileCache_ReleaseByOwner, "PSO3_FileCache_ReleaseByOwner", 0 },
    { 0x80348A40u, port_ParseDecimal, "PSO3_ParseDecimal", 0 },  /* PORT_VERIFY 113 calls, 0 differed (audit) */
    { 0x8001594Cu, port_atan2f, "PSO3_atan2f", 0 },
    { 0x800C94D4u, port_Pad_HeldComboCheck, "PSO3_Pad_HeldComboCheck", 0 },
    { 0x800C9790u, port_Input_UpdateFrame, "PSO3_Input_UpdateFrame", 0 },
    { 0x80133440u, port_ObjList_Present, "PSO3_ObjList_Present", 0 },
    { 0x80133834u, port_ObjList_Draw, "PSO3_ObjList_Draw", 0 },
    { 0x8009E8B4u, port_Heap_AllocFrom, "PSO3_Heap_AllocFrom", 0 },
    { 0x8009E7E0u, port_Heap_FreeTo, "PSO3_Heap_FreeTo", 0 },
    { 0x80015100u, port_sqrtf, "PSO3_sqrtf", 0 },
    { 0x8000E3E4u, port_memset, "memset", 0 },
    { 0x8031A420u, port_OSDisableInterrupts, "OSDisableInterrupts", 0 },
    { 0x8031A448u, port_OSRestoreInterrupts, "OSRestoreInterrupts", 0 },
    { 0x802CA6D0u, port_Object_Clear40, "PSO3_Object_Clear40", 0 },
    { 0x8008D444u, port_Kbd_ClearRaw, "PSO3_Kbd_ClearRaw", 0 },
    { 0x8022CDD4u, port_Scene_IsInBattleStage, "PSO3_Scene_IsInBattleStage", 0 },
    { 0x8002A7E8u, port_V2Crypt_Init, "PSO3_V2Crypt_Init", 0 },
    { 0x800C9074u, port_Pad_RecalibrateOnReconnect, "PSO3_Pad_RecalibrateOnReconnect", 0 },
    { 0x80340358u, port_destroy_arr, "__destroy_arr", 0 },
    { 0x8014BAFCu, port_Sound_FXKeyOff_Thunk, "PSO3_Sound_FXKeyOff_Thunk", 0 },
    { 0x8012D6FCu, port_Lobby_IsCounterFree, "PSO3_Lobby_IsCounterFree", 0 },
    { 0x80134A60u, port_TObject_Ctor, "PSO3_TObject_Ctor", 0 },
    { 0x8026B090u, port_AI_FindWeightRecord, "PSO3_AI_FindWeightRecord", 0 },
    { 0x800FEA28u, port_TQuadSpriteSclCol_Ctor, "PSO3_TQuadSpriteSclCol_Ctor", 0 },
    { 0x800C7050u, port_State14_CardBattle_Tick, "PSO3_State14_CardBattle_Tick", 0 },
    { 0x8000E9C8u, port_Scene_GetCurrent, "PSO3_Scene_GetCurrent", 0 },
    { 0x8011BAB0u, port_Scene_GetCurrentSub, "PSO3_Scene_GetCurrentSub", 0 },
    { 0x8002C634u, port_SysFree, "PSO3_SysFree", 0 },
    { 0x8000EF4Cu, port_Vec3_Copy, "PSO3_Vec3_Copy", 0 },
    { 0x8009FA50u, port_Vec3_Sub, "PSO3_Vec3_Sub", 0 },
    { 0x80230910u, port_CardHandle_GetPlayerIndex, "PSO3_CardHandle_GetPlayerIndex", 0 },
    { 0x801E9B54u, port_Card_DecodeId, "PSO3_Card_DecodeId", 0 },
    { 0x802175C8u, port_ActionPool_GetRecord, "PSO3_ActionPool_GetRecord", 0 },
    { 0x80217294u, port_ActionPool_GetInstance, "PSO3_ActionPool_GetInstance", 0 },
    { 0x8023D5C8u, port_CardTable_GetRecordById, "PSO3_CardTable_GetRecordById", 0 },
    { 0x801EF5ECu, port_BattlePlayer_GetCardSlotRec, "PSO3_BattlePlayer_GetCardSlotRec", 0 },
    /* generated leaf ports: one row per liftable call-free function */
#include "leaves_table.inc"
#include "generated/ports_table.inc"
};

int port_on(void) {
    static int v = -1;
    if (v < 0) {
#ifdef PSO_DEBUG_BUILD
        const char* e = getenv("PSO_PORT");
        v = e && atoi(e) != 0;
#else
        v = 1;                                  /* no switching off: the recompiled bodies are not compiled in */
#endif
        if (v) printf("pso_recomp: PSO_PORT: %u readable function(s) replace their recompiled originals\n",
                      (unsigned)(sizeof ports / sizeof ports[0]));
    }
    return v;
}

/* PSO_PORT_SKIP=<from>-<to>[,...] (1-based positions in the table above - NOT the docs' port
 * numbers: entries are not in that order): those ports are left out and their originals run. For
 * bisecting a difference down to one port. */
#ifdef PSO_PORT_BLOCKLIST
/* other game builds (NTSC-U ...): functions whose body differs from the PAL one the ports were written for
 * (tools/region_port.py writes port_blocklist.inc); their ports are never installed until re-ported for that build */
static const u32 s_blocked[] = {
#include "port_blocklist.inc"
    0, 0
};
/* the generated leaf ports of such a build are translated from that build's own instructions, so they stay on */
static const u32 s_leaf_ok[] = {
#include "port_leafaddrs.inc"
    0
};
static bool port_leaf_regenerated(u32 a) {
    unsigned lo = 0, hi = sizeof s_leaf_ok / sizeof s_leaf_ok[0] - 1;
    while (lo < hi) {
        const unsigned mid = (lo + hi) >> 1;
        if (s_leaf_ok[mid] < a) lo = mid + 1; else hi = mid;
    }
    return lo < sizeof s_leaf_ok / sizeof s_leaf_ok[0] - 1 && s_leaf_ok[lo] == a;
}
static bool port_blocked(u32 a) {
    for (unsigned k = 0; k + 2 < sizeof s_blocked / sizeof s_blocked[0]; k += 2)
        if (a >= s_blocked[k] && a < s_blocked[k + 1]) return true;
    return false;
}
#endif

/* every port call asks it: the check is inline, the one-time setup below is not (pso_ep3_perf_profile.md rank 3) */
static unsigned char port_skip_tab[sizeof ports / sizeof ports[0]];
static int port_skip_ready;
static void port_skip_init(void);
static inline bool port_skipped(unsigned i) {
    if (__builtin_expect(!port_skip_ready, 0)) port_skip_init();
    return port_skip_tab[i] != 0;
}
static __attribute__((noinline, cold)) void port_skip_init(void) {
#define skip port_skip_tab                      /* the old local name: the setup below is unchanged */
    {
        port_skip_ready = 1;
#ifdef PSO_DEBUG_BUILD
        const char* e = getenv("PSO_PORT_SKIP");
#else
        const char* e = NULL;
#endif
        while (e && *e) {
            unsigned a = (unsigned)strtoul(e, (char**)&e, 10), b = a;
            if (*e == '-') b = (unsigned)strtoul(e + 1, (char**)&e, 10);
            for (unsigned k = a; k <= b && k >= 1 && k <= sizeof skip; k++) skip[k - 1] = 1;
            if (*e != ',') break;
            e++;
        }
#ifdef PSO_PORT_BLOCKLIST
        for (unsigned k = 0; k < sizeof skip; k++)
            if (port_blocked(ports[k].addr) && !port_leaf_regenerated(ports[k].addr)) skip[k] = 1;
#endif
        unsigned n = 0;
        for (unsigned k = 0; k < sizeof skip; k++) n += skip[k];
        if (n) printf("pso_recomp: PSO_PORT_SKIP: %u port(s) left out\n", n);
    }
#undef skip
}

static void port_invoke(CPUState* ctx, const Port* p);

/* PSO_PORT_VERIFY=<addr>[,<max reports>[,v][,<calls>]]: a write-level differential check for ONE
 * port. At each call the port runs first from a copy of the whole guest state; its RAM and
 * registers are kept, the state is rewound, and the ORIGINAL runs (so the game follows the
 * original's path). Every differing word outside the stack below r1 is printed, per call, up to
 * the report limit. Host-side state (GX pipe, audio) is not rewound - use it on functions that
 * only touch guest RAM. */
static u32 verify_addr;
static unsigned verify_max = 20, verify_reports, verify_void;
static unsigned long long verify_limit = ~0ull;
/* several ports at once (2026-11-23): PSO_PORT_VERIFY=<addr>+<addr>+...,<max>,,<calls> - each listed port is checked
 * beside its original with its own counters and report line (a listed port reached while another is being checked
 * runs plainly, as before) */
enum { VERIFY_MAX_PORTS = 64 };
static u32 verify_list[VERIFY_MAX_PORTS];
static unsigned verify_n, verify_cur;
static unsigned long long v_calls[VERIFY_MAX_PORTS], v_bad[VERIFY_MAX_PORTS];
#define verify_calls v_calls[verify_cur]
#define verify_bad v_bad[verify_cur]
static int verify_find(u32 a) {
    for (unsigned k = 0; k < verify_n; k++)
        if (verify_list[k] == a) return (int)k;
    return -1;
}

static void verify_init(void) {
    static int init;
    if (init) return;
    init = 1;
#ifdef PSO_DEBUG_BUILD
    const char* e = getenv("PSO_PORT_VERIFY");
#else
    const char* e = NULL;
#endif
    if (!e || !*e) return;
    char* end;
    verify_addr = (u32)strtoul(e, &end, 16);
    verify_list[verify_n++] = verify_addr;
    while (*end == '+' && verify_n < VERIFY_MAX_PORTS) verify_list[verify_n++] = (u32)strtoul(end + 1, &end, 16);
    if (*end == ',') verify_max = (unsigned)strtoul(end + 1, &end, 10);
    if (*end == ',' && end[1] == 'v') { verify_void = 1; end += 2; }  /* ",v": void - r3 / f1 not compared */
    else if (*end == ',' && end[1] == ',') end++;
    if (*end == ',') verify_limit = strtoull(end + 1, NULL, 10);     /* calls checked; later calls run the port */
    printf("pso_recomp: PSO_PORT_VERIFY: port 0x%08X%s runs beside its original (report limit %u)\n", verify_addr,
           verify_n > 1 ? " (and the other listed ports)" : "", verify_max);
}

static void verify_call(CPUState* ctx, const Port* p) {
    const unsigned vk = verify_cur;                     /* this port's counters (a nested listed port may change verify_cur) */
    static u8 *ram0, *ramp;
    static u32 size;
    static int depth;                                   /* a recursive port reaches itself: run it plainly */
    if (depth) { port_invoke(ctx, p); return; }
    if (size != ctx->ram_size) {
        free(ram0); free(ramp);
        size = ctx->ram_size;
        ram0 = malloc(size); ramp = malloc(size);
        if (!ram0 || !ramp) { printf("pso_recomp: PSO_PORT_VERIFY: out of memory%c", 10); exit(4); }
    }
    const CPUState c0 = *ctx;
    memcpy(ram0, ctx->ram, size);
    /* the locked-cache scratchpad (0xE0000000, 16 KB; the Ninja matrix stack) is guest state too: rewound and
     * compared like RAM (2026-11-22 - before, an in-place MTXConcat on the current matrix ran the original on the
     * port's output and the scratchpad results went unchecked) */
    enum { LC_SIZE = 0x4000 };
    static u8 lc0[LC_SIZE], lcp[LC_SIZE];
    u8* const lc = dolrecomp_lc_mem;
    if (lc) memcpy(lc0, lc, LC_SIZE);
    const long tape = hostgfx_tape_mark();              /* pad replay position: both runs read the same records */
    depth++;
    port_invoke(ctx, p);                                /* the port */
    hostgfx_tape_rewind(tape);
    const CPUState cp = *ctx;
    memcpy(ramp, ctx->ram, size);
    memcpy(ctx->ram, ram0, size);                       /* rewind */
    if (lc) { memcpy(lcp, lc, LC_SIZE); memcpy(lc, lc0, LC_SIZE); }
    *ctx = c0;
    host_guest_call_original(ctx, p->addr, 0, NULL);    /* the original; its result stands */
    depth--;
    verify_cur = vk;
    verify_calls++;
    const u32 sp = c0.gpr[1];
    unsigned nd = 0;
    char line[160];
    for (u32 off = 0; off + 4 <= size; off += 4) {
        if (memcmp(ramp + off, ctx->ram + off, 4) == 0) continue;
        const u32 a = GC_RAM_BASE + off;
        if (a < sp && a >= sp - 0x10000u) continue;     /* stack frames below the caller's r1 */
        if (a == sp + 4) continue;                      /* the LR save slot: the original ran from the sentinel */
        if (nd == 0) {
            verify_bad++;
            if (verify_reports < verify_max)
                printf("pso_recomp: VERIFY %s call %llu (r3=0x%08X lr=0x%08X): differs%c", p->name, verify_calls,
                       c0.gpr[3], c0.lr, 10);
        }
        if (verify_reports < verify_max && nd < 64) {
            const u32 vp = ((u32)ramp[off] << 24) | ((u32)ramp[off + 1] << 16) | ((u32)ramp[off + 2] << 8) | ramp[off + 3];
            const u32 vo = ((u32)ctx->ram[off] << 24) | ((u32)ctx->ram[off + 1] << 16) | ((u32)ctx->ram[off + 2] << 8) |
                           ctx->ram[off + 3];
            const u32 v0 = ((u32)ram0[off] << 24) | ((u32)ram0[off + 1] << 16) | ((u32)ram0[off + 2] << 8) | ram0[off + 3];
            snprintf(line, sizeof line, "  0x%08X  before %08X  port %08X  original %08X", a, v0, vp, vo);
            printf("%s%c", line, 10);
        }
        nd++;
    }
    for (u32 off = 0; lc && off + 4 <= LC_SIZE; off += 4) {
        if (memcmp(lcp + off, lc + off, 4) == 0) continue;
        if (nd == 0) {
            verify_bad++;
            if (verify_reports < verify_max)
                printf("pso_recomp: VERIFY %s call %llu (r3=0x%08X lr=0x%08X): differs%c", p->name, verify_calls,
                       c0.gpr[3], c0.lr, 10);
        }
        if (verify_reports < verify_max && nd < 64)
            printf("  0x%08X  before %08X  port %08X  original %08X (scratchpad)%c", 0xE0000000u + off,
                   ((u32)lc0[off] << 24) | ((u32)lc0[off + 1] << 16) | ((u32)lc0[off + 2] << 8) | lc0[off + 3],
                   ((u32)lcp[off] << 24) | ((u32)lcp[off + 1] << 16) | ((u32)lcp[off + 2] << 8) | lcp[off + 3],
                   ((u32)lc[off] << 24) | ((u32)lc[off + 1] << 16) | ((u32)lc[off + 2] << 8) | lc[off + 3], 10);
        nd++;
    }
    static const int regs[] = { 1, 2, 3, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31 };
    for (unsigned k = 0; k < sizeof regs / sizeof regs[0]; k++)
        if (cp.gpr[regs[k]] != ctx->gpr[regs[k]] && !(verify_void && regs[k] == 3)) {
            if (nd == 0) verify_bad++;
            if (verify_reports < verify_max)
                printf("  r%d  port %08X  original %08X%c", regs[k], cp.gpr[regs[k]], ctx->gpr[regs[k]], 10);
            nd++;
        }
    if (!verify_void && memcmp(&cp.fpr[1], &ctx->fpr[1], 8) != 0) {
        if (nd == 0) verify_bad++;
        if (verify_reports < verify_max) printf("  f1  port %.9g  original %.9g%c", cp.fpr[1], ctx->fpr[1], 10);
        nd++;
    }
    if (nd) {
        if (verify_reports < verify_max) printf("  (%u difference(s))%c", nd, 10);
        verify_reports++;
    }
}

static void fz_report(void);
void port_verify_report(void) {
    fz_report();
    for (unsigned k = 0; k < verify_n; k++)
        printf("pso_recomp: PSO_PORT_VERIFY 0x%08X: %llu call(s), %llu differed%c", verify_list[k], v_calls[k], v_bad[k],
               10);
}

/* PSO_PORT_FUZZ=<addr>[,<addr>...]|all|last:<N>: differential fuzzing of ports in situ.
 *
 * Every real call of a selected port (the first PSO_PORT_FUZZ_CALLS, default 20) is first used as a
 * seed: PSO_PORT_FUZZ_TRIALS (default 6) mutated variants are run through the port and through its
 * ORIGINAL from the same copy of the whole guest state, and the results compared - all of RAM
 * (outside the stack below r1 and the LR slot), r1/r2/r13-r31 and r3 / f1. Then the state is rewound
 * and the real call proceeds untouched. So a port is checked on argument values and structure
 * contents the scripted battles never produce, with no battle needed beyond reaching the call.
 *
 * Mutations: pointer arguments are swapped for other pointers seen at that port; integer arguments
 * become 0 / 1 / -1 / v+-1 / a flipped bit / a small number; float arguments 0 / +-1 / -v / v/2;
 * (level 2, default; PSO_PORT_FUZZ_L2=0 off) words behind pointer arguments that do not look like
 * pointers get a small integer. Crashes (host fault, unknown dispatch, > 2M dispatches) are
 * trapped: a crash of both sides is not a difference, a crash of one side is.
 * PSO_PORT_FUZZ_SEED, PSO_PORT_FUZZ_VOLATILE=1 (r4-r12 / f0-f13 leftovers count as differences),
 * PSO_PORT_FUZZ_MAX (reports per port, default 3).
 * Host-side effects (GX pipe, audio, packets sent) are not rewound: fuzz RAM-only ports; rendering
 * ports belong to gx_ab. */
#include <setjmp.h>
#include <signal.h>

extern jmp_buf* host_guest_trap;
extern unsigned long long host_guest_budget;
void host_guest_trap_reset(void);

typedef struct {
    unsigned long long real, trials, bad, crash_one, crash_both, vol;
    unsigned reported, nptr;
    u32 ptrs[32];
    unsigned long long cold, replay, replay_bad, r3only;
} FzStat;
static FzStat fzs[sizeof ports / sizeof ports[0]];
static char fz_sig[sizeof ports / sizeof ports[0]][9];   /* PSO_PORT_FUZZ_SIG: p / i / ? per r3..r10 (tools/argsig.py) */
static struct {
    int init, on, all, l2, vol;
    unsigned calls, trials, maxrep, last_n;
    u32 sel[8192];
    unsigned nsel;
    u64 rng;
    int busy, cold_done;
    unsigned cold_after, every, since;     /* PSO_PORT_FUZZ_REPORT_EVERY: print the cumulative report every N seeded calls */
    unsigned long long dispatches;
    u32 pool[256];
    unsigned npool;
} fz;
static jmp_buf fz_jmp;
static volatile int fz_armed;

static void fz_sig_handler(int s) {
    signal(s, fz_sig_handler);                  /* the CRT resets a handler to SIG_DFL when it fires */
    if (fz_armed) { fz_armed = 0; longjmp(fz_jmp, 1); }
    signal(s, SIG_DFL);
    raise(s);
}

static u64 fz_rand(void) {
    fz.rng ^= fz.rng << 13; fz.rng ^= fz.rng >> 7; fz.rng ^= fz.rng << 17;
    return fz.rng;
}
static unsigned fz_pick(unsigned n) { return (unsigned)(fz_rand() % n); }

static void fz_init(void) {
    if (fz.init) return;
    fz.init = 1;
#ifdef PSO_DEBUG_BUILD
    const char* e = getenv("PSO_PORT_FUZZ");
#else
    const char* e = NULL;
#endif
    if (!e || !*e) return;
    fz.on = 1;
    fz.calls = getenv("PSO_PORT_FUZZ_CALLS") ? (unsigned)atoi(getenv("PSO_PORT_FUZZ_CALLS")) : 20;
    fz.trials = getenv("PSO_PORT_FUZZ_TRIALS") ? (unsigned)atoi(getenv("PSO_PORT_FUZZ_TRIALS")) : 6;
    fz.maxrep = getenv("PSO_PORT_FUZZ_MAX") ? (unsigned)atoi(getenv("PSO_PORT_FUZZ_MAX")) : 3;
    fz.every = getenv("PSO_PORT_FUZZ_REPORT_EVERY") ? (unsigned)atoi(getenv("PSO_PORT_FUZZ_REPORT_EVERY")) : 0;
    fz.cold_after = getenv("PSO_PORT_FUZZ_COLD") ? (unsigned)atoi(getenv("PSO_PORT_FUZZ_COLD")) : 0;
    fz.l2 = !(getenv("PSO_PORT_FUZZ_L2") && atoi(getenv("PSO_PORT_FUZZ_L2")) == 0);
    fz.vol = getenv("PSO_PORT_FUZZ_VOLATILE") && atoi(getenv("PSO_PORT_FUZZ_VOLATILE")) != 0;
    fz.rng = 0x9E3779B97F4A7C15ull ^ (getenv("PSO_PORT_FUZZ_SEED") ? strtoull(getenv("PSO_PORT_FUZZ_SEED"), NULL, 0) : 1);
    if (!strcmp(e, "all")) fz.all = 1;
    else if (!strncmp(e, "last:", 5)) fz.last_n = (unsigned)atoi(e + 5);
    else
        while (*e && fz.nsel < 8192) {
            char* end;
            fz.sel[fz.nsel++] = (u32)strtoul(e, &end, 16);
            if (*end != ',') break;
            e = end + 1;
        }
    for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; i++) memcpy(fz_sig[i], "????????", 9);
    if (getenv("PSO_PORT_FUZZ_SIG")) {
        const char* s = getenv("PSO_PORT_FUZZ_SIG");
        static char sigbuf[1 << 17];
        if (*s == '@') {                        /* a file (a Windows environment value is limited to 32 KB) */
            FILE* sf = fopen(s + 1, "rb");
            size_t n = sf ? fread(sigbuf, 1, sizeof sigbuf - 1, sf) : 0;
            if (sf) fclose(sf);
            sigbuf[n] = 0;
            s = sigbuf;
        }
        while (*s) {
            char* end;
            const u32 a = (u32)strtoul(s, &end, 16);
            if (*end != '=') break;
            for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; i++)
                if (ports[i].addr == a) memcpy(fz_sig[i], end + 1, 8);
            s = end + 9;
            if (*s == ',') s++;
        }
    }
    signal(SIGSEGV, fz_sig_handler); signal(SIGFPE, fz_sig_handler); signal(SIGILL, fz_sig_handler);
    printf("pso_recomp: PSO_PORT_FUZZ: %s, first %u real call(s) of a port, %u trial(s) each, level %d\n",
           getenv("PSO_PORT_FUZZ"), fz.calls, fz.trials, fz.l2 ? 2 : 1);
}

static int fz_selected(unsigned i) {
    if (fz.all) return 1;
    if (fz.last_n) return i + fz.last_n >= sizeof ports / sizeof ports[0];
    for (unsigned k = 0; k < fz.nsel; k++)
        if (fz.sel[k] == ports[i].addr) return 1;
    return 0;
}

static int fz_is_ptr(const CPUState* ctx, u32 v) { return v >= GC_RAM_BASE && v < GC_RAM_BASE + ctx->ram_size - 0x400; }

/* run the port (which == 0) or its original (1) once; 1 = trapped */
static int fz_run(CPUState* ctx, int which, const Port* p) {
    jmp_buf jb;
    int trapped = 0;
    host_guest_budget = 2000000ull;
    host_guest_trap = &jb;
    const int wf_depth = port_wf_depth;
    fz_armed = 1;
    if (setjmp(fz_jmp) == 0) {
        if (setjmp(jb) == 0) {
            if (which == 0) port_invoke(ctx, p);
            else host_guest_call_original(ctx, p->addr, 0, NULL);
        } else trapped = 1;
    } else trapped = 1;
    fz_armed = 0;
    host_guest_trap = NULL;
    if (trapped) { host_guest_trap_reset(); port_wf_depth = wf_depth; }
    return trapped;
}

static u32 fz_mut_int(u32 v) {
    switch (fz_pick(13)) {
    case 9: return (u32)(fz_rand() & 0xFFFF);
    case 10: return (u32)(fz_rand() & 0xFF) << (8 * fz_pick(3));
    case 11: return v | (1u << fz_pick(16));
    case 12: return v & ~(1u << fz_pick(16));
    case 0: return 0;
    case 1: return 1;
    case 2: return 0xFFFFFFFFu;
    case 3: return v + 1;
    case 4: return v - 1;
    case 5: return v ^ (1u << fz_pick(16));
    case 6: return (u32)fz_pick(300);
    case 7: return v ? v * 2 : 2;
    default: return (u32)fz_pick(8);
    }
}

static void fz_trials(CPUState* ctx, unsigned pi, int cold) {
    static u8 *ram0, *ramm, *ramp;
    static u32 size;
    const Port* p = &ports[pi];
    FzStat* st = &fzs[pi];
    static int trace = -1;        /* PSO_PORT_FUZZ_TRACE=1: name each port before its trials (the last line names a port that hangs) */
    if (trace < 0) trace = getenv("PSO_PORT_FUZZ_TRACE") && atoi(getenv("PSO_PORT_FUZZ_TRACE")) != 0;
    if (trace) { printf("pso_recomp: FUZZ trace 0x%08X %s%s%c", p->addr, p->name, cold ? " (cold)" : "", 10); fflush(stdout); }
    if (size != ctx->ram_size) {
        free(ram0); free(ramm); free(ramp);
        size = ctx->ram_size;
        ram0 = malloc(size); ramm = malloc(size); ramp = malloc(size);
        if (!ram0 || !ramm || !ramp) { printf("pso_recomp: PSO_PORT_FUZZ: out of memory%c", 10); exit(4); }
    }
    const CPUState c0 = *ctx;
    memcpy(ram0, ctx->ram, size);
    for (int r = 3; r <= 10; r++)               /* pointer pool of this port */
        if (fz_is_ptr(ctx, c0.gpr[r]) && st->nptr < 32) st->ptrs[st->nptr++] = c0.gpr[r];
    const u32 sp = c0.gpr[1];
    for (unsigned t = 0; t < fz.trials; t++) {
        CPUState cm = c0;
        if (cold) {                             /* never reached by the run: synthesize the arguments */
            for (int r = 3; r <= 8; r++) {
                const char kind = fz_sig[pi][r - 3];
                if (kind == 'p' || (kind == '?' && fz.npool && (r == 3 || fz_pick(2))))   /* r3 of an untyped function is a pointer far more often than not */
                    cm.gpr[r] = fz.npool ? fz.pool[fz_pick(fz.npool)] : GC_RAM_BASE + 0x400000u;
                else cm.gpr[r] = fz_pick(3) ? fz_pick(6) : fz_mut_int(fz_pick(40));
                if (!fz_is_ptr(ctx, cm.gpr[r]) && cm.gpr[r] >= 0x7FFF0000u && cm.gpr[r] < 0xFFFFFF00u) cm.gpr[r] = 1;
            }
            for (int r = 1; r <= 4; r++) { static const f64 c[] = { 0.0, 1.0, -1.0, 0.5, 100.0 }; cm.fpr[r] = c[fz_pick(5)]; cm.ps1[r] = cm.fpr[r]; }
        }
        const int replay = !cold && t == 0;      /* trial 0: the real call, unmutated - any difference is a port bug */
        const unsigned nm = (cold || replay) ? 0 : 1 + fz_pick(2);
        for (unsigned k = 0; k < nm; k++) {
            const int r = 3 + (int)fz_pick(8);
            const u32 v = cm.gpr[r];
            if (fz_is_ptr(ctx, v)) {
                if (st->nptr) cm.gpr[r] = st->ptrs[fz_pick(st->nptr)];
            } else {
                cm.gpr[r] = fz_mut_int(v);
                if (fz_is_ptr(ctx, cm.gpr[r]) || (cm.gpr[r] >= 0x7FFF0000u && cm.gpr[r] < 0xFFFFFF00u)) cm.gpr[r] = fz_pick(8);
            }
        }
        if (!replay && fz_pick(4) == 0) {
            const int r = 1 + (int)fz_pick(4);
            const f64 v = cm.fpr[r];
            static const f64 c[] = { 0.0, 1.0, -1.0 };
            switch (fz_pick(4)) {
            case 0: cm.fpr[r] = c[fz_pick(3)]; break;
            case 1: cm.fpr[r] = -v; break;
            case 2: cm.fpr[r] = v * 0.5; break;
            default: cm.fpr[r] = v + 1.0; break;
            }
            cm.ps1[r] = cm.fpr[r];
        }
        if (fz.l2 && !replay) {
            for (int r = 3; r <= 10; r++) {
                const u32 a = cm.gpr[r];
                if (!fz_is_ptr(ctx, a) || fz_pick(3)) continue;
                const u32 w = (a + 4 * fz_pick(0x80)) & ~3u;
                if (w < GC_RAM_BASE || w + 4 > GC_RAM_BASE + size) continue;
                const u32 cur = g_u32(ctx, w);
                if (fz_is_ptr(ctx, cur) || cur == 0 || (cur & 0xFFF00000u) == 0xE0000000u) continue;
                g_w32(ctx, w, fz_pick(2) ? fz_mut_int(cur) & 0xFFFF : cur ^ (1u << fz_pick(8)));
            }
        }
        const CPUState cin = cm;
        memcpy(ramm, ctx->ram, size);           /* the mutated starting RAM */
        *ctx = cin;
        const int cp = fz_run(ctx, 0, p);       /* the port */
        const CPUState rp = *ctx;
        memcpy(ramp, ctx->ram, size);
        memcpy(ctx->ram, ramm, size);
        *ctx = cin;
        const int co = fz_run(ctx, 1, p);       /* the original */
        st->trials++;
        if (cold) st->cold++;
        unsigned nd = 0;
        int r3d = 0;
        if (cp && co) st->crash_both++;
        else if (cp != co) { st->crash_one++; if (st->reported < fz.maxrep)
            printf("  fuzz %s r3=%08X r4=%08X r5=%08X: %s crashed alone\n", p->name, cin.gpr[3], cin.gpr[4], cin.gpr[5],
                   cp ? "the PORT" : "the ORIGINAL"); }
        else {
            for (u32 off = 0; off + 4 <= size; off += 4) {
                if (memcmp(ramp + off, ctx->ram + off, 4) == 0) continue;
                const u32 a = GC_RAM_BASE + off;
                if (a < sp && a >= sp - 0x10000u) continue;
                if (a == sp + 4) continue;
                if (st->reported < fz.maxrep && nd < 8)
                    printf("  fuzz %s r3=%08X r4=%08X r5=%08X: 0x%08X port %08X original %08X\n", p->name, cin.gpr[3],
                           cin.gpr[4], cin.gpr[5], a,
                           ((u32)ramp[off] << 24) | ((u32)ramp[off + 1] << 16) | ((u32)ramp[off + 2] << 8) | ramp[off + 3],
                           ((u32)ctx->ram[off] << 24) | ((u32)ctx->ram[off + 1] << 16) | ((u32)ctx->ram[off + 2] << 8) |
                               ctx->ram[off + 3]);
                nd++;
            }
            static const int regs[] = { 1, 2, 3, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31 };
            for (unsigned k = 0; k < sizeof regs / sizeof regs[0]; k++)
                if (rp.gpr[regs[k]] != ctx->gpr[regs[k]]) {
                    if (regs[k] == 3) { r3d = 1; continue; }      /* judged below: a void function leaves r3 as a leftover */
                    if (st->reported < fz.maxrep)
                        printf("  fuzz %s r3=%08X r4=%08X r5=%08X: r%d port %08X original %08X\n", p->name, cin.gpr[3],
                               cin.gpr[4], cin.gpr[5], regs[k], rp.gpr[regs[k]], ctx->gpr[regs[k]]);
                    nd++;
                }
            if (memcmp(&rp.fpr[1], &ctx->fpr[1], 8) != 0) r3d |= 2;      /* f1: a leftover unless the function returns a float */
            unsigned nv = 0;
            for (int r = 4; r <= 12; r++) nv += rp.gpr[r] != ctx->gpr[r];
            for (int r = 0; r <= 13; r++) nv += memcmp(&rp.fpr[r], &ctx->fpr[r], 8) != 0;
            if (nv) { st->vol++; if (fz.vol) nd++; }
        }
        if (!nd && r3d) st->r3only++;           /* only r3 / f1 differ: a bug if the function returns that value, noise if not */
        if (replay) { st->replay++; if (nd) st->replay_bad++; }
        if (nd) { st->bad++; st->reported++; }
        memcpy(ctx->ram, ram0, size);           /* rewind for the next trial / the real call */
        *ctx = c0;
    }
}

static void fz_report(void) {
    if (fz.on) {
        unsigned long long tot = 0, bad = 0;
        for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; i++) {
            if (!fzs[i].real && !fzs[i].cold) continue;
            tot += fzs[i].trials; bad += fzs[i].bad;
            printf("pso_recomp: FUZZ %-40s %3llu real call(s) %5llu trial(s) %4llu differed  crashes both %llu one-sided %llu  "
                   "volatile leftovers %llu  replay %llu/%llu differed  r3-only %llu%s%c", ports[i].name, fzs[i].real, fzs[i].trials,
                   fzs[i].bad, fzs[i].crash_both, fzs[i].crash_one, fzs[i].vol, fzs[i].replay_bad, fzs[i].replay, fzs[i].r3only,
                   fzs[i].cold ? "  (COLD: synthesized args)" : "", 10);
        }
        printf("pso_recomp: FUZZ total %llu trial(s), %llu differed%c", tot, bad, 10);
    }
}

/* Run port `p`: replay its original's prologue if generated/ports_frames.inc has a row for it, then the port. */
static void port_invoke(CPUState* ctx, const Port* p) {
    const u32 ui_sp=ctx->gpr[1];
    static const PortFrame* frame_of[sizeof ports / sizeof ports[0]];
    static int built;
    const unsigned pi = (unsigned)(p - ports);
    if (!built) {
        built = 1;
        for (unsigned k = 0; k < sizeof ports / sizeof ports[0]; k++)
            for (unsigned f = 0; f < sizeof port_frames / sizeof port_frames[0]; f++)
                if (port_frames[f].addr == ports[k].addr && port_frames[f].size) frame_of[k] = &port_frames[f];
    }
    const PortFrame* f = frame_of[pi];
    const int d = port_wf_depth;
    if (d >= 31) { p->fn(ctx);
        if((p->addr>=0x8014E000u&&p->addr<0x80184000u)||p->addr==PSO3_Font_DrawString_800A2C18)hostgfx_ui_return(ui_sp,p->addr);
        return; }
    port_wf_made[d] = 0;
    port_wf_used[d] = 0;
    port_wf_depth = d + 1;
    u32 caller = 0;
    if (f) {
        caller = ctx->gpr[1];
        const u32 sp = caller - f->size;
        g_w32(ctx, sp, caller);                 /* stwu r1,-size(r1) */
        for (unsigned k = 0; k < f->nops; k++) {
            const u32 at = sp + (u32)(s32)f->op[k].off;
            const unsigned r = f->op[k].reg;
            switch (f->op[k].kind) {
            case 1: g_w32(ctx, at, ctx->gpr[r]); break;
            case 2: for (unsigned x = r; x < 32; x++) g_w32(ctx, at + 4 * (x - r), ctx->gpr[x]); break;
            case 3: { union { f64 d; u64 u; } v = { ctx->fpr[r] }; g_w32(ctx, at, (u32)(v.u >> 32)); g_w32(ctx, at + 4, (u32)v.u); } break;
            case 4:
                for (unsigned lane = 0; lane < 2; lane++) {
                    union { f32 f; u32 u; } s = { (f32)(lane ? ctx->ps1[r] : ctx->fpr[r]) };
                    if ((s.u & 0x7F800000u) == 0 && (s.u & 0x007FFFFFu) != 0) s.u = 0;
                    g_w32(ctx, at + 4 * lane, s.u);
                }
                break;
            case 5: g_w32(ctx, at, ctx->lr); break;
            }
        }
        port_wf_made[d] = 1;                    /* r1 stays: the port moves it with port_frame_enter */
        port_wf_caller[d] = caller;
        port_wf_size[d] = f->size;
    }
    p->fn(ctx);
    if((p->addr>=0x8014E000u&&p->addr<0x80184000u)||p->addr==PSO3_Font_DrawString_800A2C18)hostgfx_ui_return(ui_sp,p->addr);
    if (f) ctx->gpr[1] = caller;
    port_wf_depth = d;
}

/* address -> index in ports[]: open-addressing hash, built on first use (the table has thousands of
 * rows and every cross-chunk call in the game region asks it) */
/* Each slot holds the address beside the index, so a probe reads one cache line instead of also loading
 * ports[k].addr (pso_ep3_perf_profile.md rank 3). Same hash, same probe order, same result as before. */
enum { PORT_HSIZE = 1 << 15 };
typedef struct { u32 addr; int idx; } PortSlot;
static PortSlot port_slots[PORT_HSIZE];
static int port_slots_built;
static __attribute__((noinline, cold)) void port_index_build(void) {
    port_slots_built = 1;
    for (unsigned k = 0; k < PORT_HSIZE; k++) port_slots[k].idx = -1;
    for (unsigned k = 0; k < sizeof ports / sizeof ports[0]; k++) {
        unsigned h = (ports[k].addr >> 2) * 2654435761u >> 17 & (PORT_HSIZE - 1);
        while (port_slots[h].idx >= 0) h = (h + 1) & (PORT_HSIZE - 1);
        port_slots[h].addr = ports[k].addr;
        port_slots[h].idx = (int)k;
    }
}
static inline int port_index(u32 address) {
    if (__builtin_expect(!port_slots_built, 0)) port_index_build();
    unsigned h = (address >> 2) * 2654435761u >> 17 & (PORT_HSIZE - 1);
    while (port_slots[h].idx >= 0) {
        if (port_slots[h].addr == address) return port_slots[h].idx;
        h = (h + 1) & (PORT_HSIZE - 1);
    }
    return -1;
}

bool port_dispatch(CPUState* ctx, u32 address) {
    verify_init();
    fz_init();
    {
        const int pi = port_index(address);
        if (pi < 0) return false;
        const unsigned i = (unsigned)pi;
        {
            if (port_skipped(i)) return false;
            ports[i].calls++;
            if (fz.on && !fz.busy) {
                fz.dispatches++;
                for (int r = 3; r <= 8; r++)
                    if (fz_is_ptr(ctx, ctx->gpr[r]))
                        fz.pool[fz.npool < 256 ? fz.npool++ : (unsigned)(fz_rand() % 256)] = ctx->gpr[r];
                if (fzs[i].real < fz.calls && fz_selected(i)) {
                    fz.busy = 1; fzs[i].real++;
                    fz_trials(ctx, i, 0);
                    fz.busy = 0;
                    if (fz.every && ++fz.since >= fz.every) { fz.since = 0; fz_report(); fflush(stdout); }
                }
                if (fz.cold_after && !fz.cold_done && fz.dispatches >= fz.cold_after) {
                    fz.cold_done = 1; fz.busy = 1;
                    for (unsigned k = 0; k < sizeof ports / sizeof ports[0]; k++)
                        if (fz_selected(k) && !fzs[k].real && !port_skipped(k)) {
                            printf("pso_recomp: FUZZ cold %s\n", ports[k].name); fflush(stdout);
                            fz_trials(ctx, k, 1);
                        }
                    fz.busy = 0;
                }
            }
            const int vk = verify_n ? verify_find(address) : -1;
            if (vk >= 0 && v_calls[vk] < verify_limit) { verify_cur = (unsigned)vk; verify_call(ctx, &ports[i]); }
            else port_invoke(ctx, &ports[i]);
            return true;
        }
    }
    return false;
}

static struct { const char* tag; unsigned long long n; } branches[512];

void port_branch(const char* tag) {
    for (unsigned i = 0; i < sizeof branches / sizeof branches[0]; i++) {
        if (branches[i].tag == tag) { branches[i].n++; return; }
        if (!branches[i].tag) { branches[i].tag = tag; branches[i].n = 1; return; }
    }
}

void port_report(void) {
    if (!port_on()) return;
    port_verify_report();
    for (unsigned i = 0; i < sizeof ports / sizeof ports[0]; i++)
        printf("pso_recomp: port: %-40s %llu call(s)\n", ports[i].name, ports[i].calls);
    for (unsigned i = 0; i < sizeof branches / sizeof branches[0] && branches[i].tag; i++)
        printf("pso_recomp: port branch: %-36s %llu\n", branches[i].tag, branches[i].n);
}
