/* Hot-function batch112 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch112.md). */
#include "port.h"
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
#define CB_SELF   ctx->gpr[29]   /* battle / ability context */
#define CB_HANDLE ctx->gpr[21]   /* card handle (s16 compare against -1) */
#define CB_KIND   ctx->gpr[30]   /* flag kind to classify */
#define CB_OUT    ctx->gpr[31]   /* out word, set to 1 for the "always blocked" kinds */
#define CB_ARG22  ctx->gpr[22]
#define CB_ARG23  ctx->gpr[23]
#define CB_ARG24  ctx->gpr[24]
#define CB_COND   ctx->gpr[25]   /* result of EvalConditionByHandles */
#define CB_PLAYER ctx->gpr[26]   /* player's table pointer */
#define CB_ENTRY  ctx->gpr[27]   /* card entry */
#define CB_REC    ctx->gpr[28]   /* ability record of the entry */
enum { CDK_PLAYER_ENTRY = 0x2C,   /* battle ctx: u32[player] -> that player's card entry */
       CDK_RECORD_KIND = 0x44,    /* card record: s8 kind */
       CARDREC_RANK = 0x45 };     /* card table record: s8 rank */
static u32 h112_g1_classify(CPUState* ctx) {
    CB_ENTRY = guest_call(ctx, PSO3_BattleCtx_FindCardEntry, CB_SELF, ctx->gpr[4]);   /* BattleCtx_FindCardEntry */
    g_w32(ctx, CB_OUT, 0);
    if (CB_KIND == 0) return 0;
    if ((s16)CB_HANDLE != -1) {
        if (CB_ENTRY == 0) return 0;
        if (!guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, CB_SELF, CB_ENTRY)) return 0;   /* AbilityCtx_IsEntryLive */
    }
    CB_REC = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, CB_SELF, (u32)g_s16(ctx, CB_ENTRY));   /* GetRecordById */
    if (CB_REC == 0) return 0;
    const s32 player = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, CB_HANDLE);   /* CardHandle_GetPlayerIndex */
    CB_PLAYER = 0;
    if (player != -1) CB_PLAYER = g_u32(ctx, CB_SELF + ((u32)player << 2) + CDK_PLAYER_ENTRY);
    if ((s16)CB_HANDLE == -1) { CB_ENTRY = 0; CB_PLAYER = 0; }
    CB_COND = guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles_802788F0, CB_SELF, CB_ARG23, CB_ARG22, CB_HANDLE, CB_ARG24, CB_COND);
    const u32 cond = ctx->gpr[3];
    switch ((s32)CB_KIND) {
    case 2:
        return cond;
    case 0x0E: case 0x4A: case 0x4B:
        g_w32(ctx, CB_OUT, 1);
        return 0;
    case 0x20:
        if (CB_ENTRY == 0 || CB_REC == 0) return 0;
        return g_s8(ctx, CB_REC + CARDREC_RANK) > 2 ? 0 : cond;
    case 0x21:
        if (CB_ENTRY == 0 || CB_REC == 0) return 0;
        return g_s8(ctx, CB_REC + CARDREC_RANK) < 3 ? 0 : cond;
    case 0x4C: {
        if (CB_ENTRY == 0) return cond;
        if (CB_PLAYER == 0) return 0;
        const u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, CB_SELF, (u32)g_s16(ctx, CB_PLAYER));
        if (rec == 0 || g_s8(ctx, rec + CDK_RECORD_KIND) != 0) return 0;
        const s32 hp = (s32)guest_call(ctx, PSO3_AbilityCtx_GetEffectiveHP_802780A8, CB_SELF, (u32)g_s16(ctx, CB_PLAYER));   /* GetEffectiveHP */
        if (g_s16(ctx, CB_PLAYER + 2) * 2 < hp) return 0;
        return cond;
    }
    case 0x4D: {
        if (CB_ENTRY == 0) return cond;
        if (CB_PLAYER == 0) return 0;
        const u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, CB_SELF, (u32)g_s16(ctx, CB_PLAYER));
        if (rec == 0 || g_s8(ctx, rec + CDK_RECORD_KIND) != 0) return 0;
        CB_ENTRY = 0;                       /* count of live entries among slots 7..14 */
        CB_REC = 7;
        CB_KIND = 0x70;
        do {
            if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, CB_SELF, CB_PLAYER + CB_KIND)) CB_ENTRY++;
            CB_REC++;
            CB_KIND += 0x10;
        } while ((s32)CB_REC < 0xF);
        return (s32)CB_ENTRY < 3 ? 0 : cond;
    }
    default:
        return 0;
    }
}

/* helper from draft 1 */
static void h112_g1_release(CPUState* ctx, u32 self, u32 off, u32 fn) {
    ctx->gpr[3] = g_u32(ctx, self + off);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, fn, ctx->gpr[3]);
        g_w32(ctx, self + off, 0);
    }
}

/* helper from draft 5 */
/* fnmsubs / fmsubs / fmadds on registers (single precision): dest = a*c (+/-) b, optionally negated.
 * fmadds f_d,f_a,f_c,f_b: sub=0 neg=0.  fnmsubs: sub=1 neg=1 (= b - a*c). */
static void h112_g5_fma(CPUState* c, unsigned d, unsigned a, unsigned cc, unsigned b, int sub, int neg) {
    double value;
    if (ppc_fma(c, c->fpr[a], c->fpr[cc], c->fpr[b], true, sub != 0, neg != 0, &value)) set_fpr(c, d, value);
}
/* fctiwz f0,f0 followed by stfd f0,at: converts f0 (round toward zero), keeps the raw double bits in f0 and
 * stores both words to guest memory. */
static void h112_g5_fctiwz_store(CPUState* c, u32 at) {
    union { u64 u; double d; } x;
    x.d = c->fpr[0];
    u64 converted;
    if (ppc_fctiw(c, c->fpr[0], true, &converted)) { x.u = converted; c->fpr[0] = x.d; }
    g_w32(c, at, (u32)(x.u >> 32));
    g_w32(c, at + 4, (u32)x.u);
}

/** 80032A14 PSO3_TEffHit_Update (54 instructions). Effect object update: state 0 spawns four hit particles
 *  (type 4+i, i = 0..3; i == 2 uses a position lifted by a constant, i == 3 uses type 0xD) and moves to state 1;
 *  state 1 counts frames (+0x68) and marks the object for deletion once the count is above 60. Arg r3 = effect. */
void port_TEffHit_Update(CPUState* ctx) {
    enum { EFFHIT_POS = 0x20, EFFHIT_FRAMES = 0x68, EFFHIT_STATE = 0x70,
           STK_POS = 8, STK_POS_Y = 0xC, STK_POS_Z = 0x10, HIT_LIFETIME_FRAMES = 0x3C, HIT_TYPE_BASE = 4, HIT_TYPE_LAST = 0xD };
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    /* state 1: count frames and delete the effect once it is old enough; state 0: spawn the hit particles */
    const s32 state = g_s32(ctx, self + EFFHIT_STATE);
    if (state == 1) {
        const u32 frames = g_u32(ctx, self + EFFHIT_FRAMES) + 1;
        g_w32(ctx, self + EFFHIT_FRAMES, frames);
        if ((s32)g_u32(ctx, self + EFFHIT_FRAMES) > HIT_LIFETIME_FRAMES) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else if (state == 0) {
        g_w32(ctx, self + EFFHIT_STATE, 1);
        for (ctx->gpr[31] = 0; (s32)ctx->gpr[31] < 4; ctx->gpr[31]++) {
            const u32 i = ctx->gpr[31];
            if (i == 2) {
                set_fpr(ctx, 1, g_f32(ctx, self + EFFHIT_POS));
                set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7AC0));   /* f32 15.0: height the third particle is lifted by */
                write_f32(ctx, sp + STK_POS, ctx->fpr[1]);
                set_fpr(ctx, 1, g_f32(ctx, self + EFFHIT_POS + 4));
                set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
                write_f32(ctx, sp + STK_POS_Y, ctx->fpr[0]);   /* lifted y */
                set_fpr(ctx, 0, g_f32(ctx, self + EFFHIT_POS + 8));
                write_f32(ctx, sp + STK_POS_Z, ctx->fpr[0]);
                guest_call(ctx, PSO3_Particle_Create_800348C4, sp + STK_POS, i + HIT_TYPE_BASE);
            } else if (i == 3) {
                guest_call(ctx, PSO3_Particle_Create_800348C4, self + EFFHIT_POS, HIT_TYPE_LAST);
            } else {
                guest_call(ctx, PSO3_Particle_Create_800348C4, self + EFFHIT_POS, i + HIT_TYPE_BASE);
            }
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8009D990 PSO3_TLogo_Update (147 instructions). Per-frame state machine of the start-up logo scene (self = r3).
 *  State (self+0x20, 0..7) selects the step: 0 = video-config screen or card logo, 1 = wait for the config screen to
 *  finish, 2 = modem check or card logo, 4 = swap card logo for the second one, 5/6 = wait and delete the logo,
 *  7 = request scene 10. States 3 and > 7 do nothing. The jump table is at 0x80446D70.
 *  Result r3: whatever the original leaves (new object, 0, scene-request result, table base for state 3, self for > 7). */
static u32 h112_g2_new_card_logo(CPUState* ctx, u32 self, u32 flag) {
    /* operator new (0x2c bytes) + TCardLogo ctor; a failed allocation stores 0 */
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
    const u32 obj = mem ? guest_call(ctx, PSO3_TCardLogo_Ctor, mem, self, flag) : 0;
    ctx->gpr[3] = obj;
    return obj;
}

void port_TLogo_Update(CPUState* ctx) {
    enum { LOGO_STATE = 0x20, LOGO_VICONFIG = 0x24, LOGO_TRIALMODEM = 0x28, LOGO_CARDLOGO = 0x2C };
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 state = g_u32(ctx, self + LOGO_STATE);
    if (state <= 7) {
        ctx->gpr[3] = G_SWITCHDATA_D_6D70; /* lis -0x7fbc; addi 0x6d70: jump table base is left in r3 */
        switch (state) {
        case 0:
            if (guest_call(ctx, PSO3_TAdVIConfigGC_RestoreIfHeld) != 0 && guest_call(ctx, PSO3_TLogo_GetGlobal7330) != 0) {
                /* video-config screen (0x4c bytes) */
                const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x4C);
                const u32 obj = mem ? guest_call(ctx, PSO3_TAdVIConfigGC_Ctor, mem, self) : 0;
                g_w32(ctx, self + LOGO_VICONFIG, obj);
                g_w32(ctx, self + LOGO_STATE, 1);
                ctx->gpr[3] = obj;
            } else {
                g_w32(ctx, self + LOGO_CARDLOGO, h112_g2_new_card_logo(ctx, self, 0));
                g_w32(ctx, self + LOGO_STATE, 4);
            }
            break;
        case 1: {
            const u32 config = g_u32(ctx, self + LOGO_VICONFIG);
            ctx->gpr[3] = config;
            if (config != 0 && guest_call(ctx, PSO3_TLogo_Get_48, config) != 0) {
                g_w32(ctx, self + LOGO_CARDLOGO, h112_g2_new_card_logo(ctx, self, 0));
                g_w32(ctx, self + LOGO_STATE, 4);
            }
            break;
        }
        case 2:
            if (guest_call(ctx, PSO3_Net_IsLinkStateUsable, 1) == 0) {
                const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x30);
                const u32 obj = mem ? guest_call(ctx, PSO3_TAdTrialModemChkGC_Ctor, mem, self) : 0;
                g_w32(ctx, self + LOGO_TRIALMODEM, obj);
                g_w32(ctx, self + LOGO_STATE, 3);
                ctx->gpr[3] = obj;
            } else {
                g_w32(ctx, self + LOGO_CARDLOGO, h112_g2_new_card_logo(ctx, self, 0));
                g_w32(ctx, self + LOGO_STATE, 4);
            }
            break;
        case 3:
            break;
        case 4:
            if (guest_call(ctx, PSO3_TLogo_Get_24, g_u32(ctx, self + LOGO_CARDLOGO)) != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + LOGO_CARDLOGO));
                g_w32(ctx, self + LOGO_CARDLOGO, h112_g2_new_card_logo(ctx, self, 1));
                g_w32(ctx, self + LOGO_STATE, 5);
            }
            break;
        case 5:
        case 6: /* identical code in the original */
            if (guest_call(ctx, PSO3_TLogo_Get_24, g_u32(ctx, self + LOGO_CARDLOGO)) != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + LOGO_CARDLOGO));
                ctx->gpr[3] = 0;
                g_w32(ctx, self + LOGO_CARDLOGO, 0);
                g_w32(ctx, self + LOGO_STATE, 7);
            }
            break;
        case 7:
            guest_call(ctx, PSO3_Scene_Request_8000EA98, 0x0A);
            break;
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BF6F0 PSO3_TObjQuestCol_IsTriggered (12 instructions). Returns 1 when GetEdgeState(obj, f1 = obj[0xAC])
 *  returns 1, else 0. */
void port_TObjQuestCol_IsTriggered(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    enum { QCOL_EDGE_PARAM = 0xAC };
    set_fpr(ctx, 1, g_f32(ctx, self + QCOL_EDGE_PARAM));
    const u32 edge = guest_call(ctx, PSO3_TObjQuestColBase_GetEdgeState, self);
    ctx->gpr[3] = (edge == 1) ? 1u : 0u;       /* subfic r0,r3,1; cntlzw; srwi 5 */
    port_frame_leave(ctx, 0x10);
}

/** 8010CE00 PSO3_TQuestThread_Update (190 instructions). Per-frame update of the quest-thread UI object: a state
 *  machine on the word at +0x190 (0..12; larger values do nothing). Arg: r3 = self. The result is whatever the last
 *  call of the taken state left in r3 (self when no call is made). */
void port_TQuestThread_Update(CPUState* ctx) {
    enum { QT_PARENT = 0x10, QT_VARS = 0x1C, QT_SUBWIN = 0x24, QT_WIN = 0x2C, QT_SLOT = 0x30,
           QT_NAMEINPUT = 0x178, QT_LISTWIN = 0x17C, QT_WIN180 = 0x180, QT_WIN184 = 0x184, QT_WIN188 = 0x188,
           QT_STATE = 0x190 };
    const u32 SD_PLAYER_SLOT = G_GAME_HUD_SEAT;     /* -0x5bb8(r13) */
    const u32 PAD = G_PAD_STATE;                   /* lis -0x7fb6; addi 0x2918; addi 0x20 */
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 parent = g_u32(ctx, self + QT_PARENT);
    ctx->gpr[5] = parent;
    const u32 state = g_u32(ctx, self + QT_STATE);
    switch (state) {
    case 0:
    case 1:
        ctx->gpr[3] = guest_call(ctx, PSO3_QuestVars_RunWithSaveRestore, self + QT_VARS);          /* QuestVars_RunWithSaveRestore */
        g_w32(ctx, self + QT_STATE, ctx->gpr[3]);
        break;
    case 2:
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);                                  /* MarkForDelete(self) */
        break;
    case 3:
        guest_call(ctx, PSO3_TQuestThread_Delete, parent);                                /* TQuestThread_Delete(parent) */
        break;
    case 4: {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, SD_PLAYER_SLOT));   /* TObjPlayer_GetBySlot */
        if (player == 0) break;
        if (guest_call(ctx, PSO3_TObj_HasFlag334_100, player) != 0) break;                /* TObj_HasFlag334_100 */
        if (guest_call(ctx, PSO3_Pad_IsPressed, PAD, 4) == 0) break;                /* Pad_IsPressed */
        const u32 obj = guest_call(ctx, PSO3_Object_GetField28B);                        /* Object_GetField28B */
        ctx->gpr[30] = obj;
        if (guest_call(ctx, PSO3_TObject_IsAliveChain_Thunk, obj) == 0) guest_call(ctx, PSO3_TObject_IsAliveChain_Thunk5, obj);   /* IsAliveChain_Thunk / _Thunk5 */
        else g_w32(ctx, self + QT_STATE, 0);
        break;
    }
    case 5: {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, SD_PLAYER_SLOT));
        if (player != 0 && guest_call(ctx, PSO3_Pad_IsPressed, PAD, 4) != 0) g_w32(ctx, self + QT_STATE, 0);
        if (guest_call(ctx, PSO3_Pad_IsPressed, PAD, 8) == 0) {
            if (guest_call(ctx, PSO3_Object_GetFlag, g_u32(ctx, SD_PLAYER_SLOT)) != 0) break;  /* Object_GetFlag */
        }
        guest_call(ctx, PSO3_ShortCut_Call15481cIfActive);                                        /* ShortCut_Call15481cIfActive */
        guest_call(ctx, PSO3_TGroupEditor_ClearOptionFlag2);                                        /* TGroupEditor_ClearOptionFlag2 */
        guest_call(ctx, PSO3_Window_CloseAndDeleteThunk);                                        /* Window_CloseAndDeleteThunk */
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        break;
    }
    case 7: {
        if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, self + QT_WIN)) == 0) break;   /* TWindowBase_GetFlag2 */
        const u32 entry = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + QT_WIN)); /* Window_GetCurrentEntry */
        g_w32(ctx, g_u32(ctx, self + QT_SUBWIN) + (g_u8(ctx, self + QT_SLOT) << 2), entry);
        guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + QT_WIN));             /* Window_Close */
        g_w32(ctx, self + QT_WIN, 0);
        g_w32(ctx, self + QT_STATE, 0);
        guest_call(ctx, PSO3_Window_ApplyPreset_b, g_u32(ctx, SD_PLAYER_SLOT));            /* Window_ApplyPreset_b */
        guest_call(ctx, PSO3_ShortCut_Call15481cIfActive);
        guest_call(ctx, PSO3_TGroupEditor_ClearOptionFlag2);
        break;
    }
    case 8:
        if (guest_call(ctx, PSO3_Global_Get24OrNull2) == 0) g_w32(ctx, self + QT_STATE, 0);   /* Global_Get24OrNull2 */
        break;
    case 9:
        if (guest_call(ctx, PSO3_TQuestThread_ValidateInputName, g_u32(ctx, self + QT_NAMEINPUT)) == 0) break;  /* ValidateInputName */
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + QT_NAMEINPUT));
        g_w32(ctx, self + QT_NAMEINPUT, 0);
        g_w32(ctx, self + QT_STATE, 0);
        break;
    case 10: {
        const u32 entry = guest_call(ctx, PSO3_Window_GetCurrentEntryIfFlag2, g_u32(ctx, self + QT_LISTWIN));  /* Window_GetCurrentEntryIfFlag2 */
        if ((s32)entry < 0) break;
        guest_call(ctx, PSO3_TQuestThread_SetGlobal5484, entry);                                 /* TQuestThread_SetGlobal5484 (r3 = entry) */
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + QT_LISTWIN));
        g_w32(ctx, self + QT_LISTWIN, 0);
        g_w32(ctx, self + QT_STATE, 0);
        break;
    }
    case 11: {
        if (guest_call(ctx, PSO3_TWindowBase_GetFlag2_Thunk, g_u32(ctx, self + QT_WIN180)) == 0) break;   /* GetFlag2_Thunk */
        const u32 entry = guest_call(ctx, PSO3_Window_GetCurrentEntry_Thunk2, g_u32(ctx, self + QT_WIN180)); /* GetCurrentEntry_Thunk2 */
        g_w32(ctx, g_u32(ctx, self + QT_SUBWIN) + (g_u8(ctx, self + QT_SLOT) << 2), entry);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + QT_WIN180));
        g_w32(ctx, self + QT_WIN180, 0);
        g_w32(ctx, self + QT_STATE, 0);
        break;
    }
    case 12: {
        const u32 entry = guest_call(ctx, PSO3_TWindow_SelectedEntryArg, g_u32(ctx, self + QT_WIN184));   /* TWindow_SelectedEntryArg */
        const u32 at = g_u32(ctx, self + QT_SUBWIN) + (g_u8(ctx, self + QT_SLOT) << 2);
        if (entry != g_u32(ctx, at)) {
            g_w32(ctx, at, entry);
            guest_call(ctx, PSO3_TItem_FindAndBuildRecord, g_u32(ctx, self + QT_WIN188), entry);       /* TItem_FindAndBuildRecord */
        }
        if (guest_call(ctx, PSO3_Field74_Bit1, g_u32(ctx, self + QT_WIN184)) == 0) {       /* Field74_Bit1 */
            if (guest_call(ctx, PSO3_TWindowBase_GetFlag4_b, g_u32(ctx, self + QT_WIN184)) == 0) break; /* TWindowBase_GetFlag4_b */
        }
        if (guest_call(ctx, PSO3_TWindowBase_GetFlag4_b, g_u32(ctx, self + QT_WIN184)) != 0)
            g_w32(ctx, g_u32(ctx, self + QT_SUBWIN) + (g_u8(ctx, self + QT_SLOT) << 2), 0xFFFFFFFFu);
        guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + QT_WIN184));
        g_w32(ctx, self + QT_WIN184, 0);
        guest_call(ctx, PSO3_Window_Close, g_u32(ctx, self + QT_WIN188));
        g_w32(ctx, self + QT_WIN188, 0);
        g_w32(ctx, self + QT_STATE, 0);
        guest_call(ctx, PSO3_Window_ApplyPreset_b, g_u32(ctx, SD_PLAYER_SLOT));
        guest_call(ctx, PSO3_Object_ClearStateBitsB);                                        /* Object_ClearStateBitsB */
        guest_call(ctx, PSO3_ShortCut_Call15481cIfActive);
        guest_call(ctx, PSO3_TGroupEditor_ClearOptionFlag2);
        break;
    }
    default:                                                                 /* 6 and > 12: nothing */
        break;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801557DC PSO3_WEntry_IsActive_Thunk (39 instructions). Returns 1 when the global window-entry manager exists, the shortcut/object
 *  gate checks pass, its current entry (0x3C) is not active and its field 0x40 is zero; 0 otherwise. */
void port_WEntry_IsActive_Thunk(CPUState* ctx) {
    enum { WENTRY_CUR_ENTRY = 0x3C, WENTRY_BLOCKER = 0x40 };
    (void)port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_WINCTRL_INSTANCE) == 0) {
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_Object_GetFlag, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) {
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_ShortCut_Invoke_ThunkC, g_u32(ctx, G_GAME_HUD_SEAT)) != 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 entry = g_u32(ctx, g_u32(ctx, G_WINCTRL_INSTANCE) + WENTRY_CUR_ENTRY);
        if (entry == 0) {
            ctx->gpr[3] = 0;
        } else if (guest_call(ctx, PSO3_WEntry_IsActive, entry) != 0) {
            ctx->gpr[3] = 0;
        } else {
            ctx->gpr[3] = g_u32(ctx, g_u32(ctx, G_WINCTRL_INSTANCE) + WENTRY_BLOCKER) == 0;
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* Fields of the character-select player plate object (TAdChrSelPlyPlateGC), as offsets from self. */
enum {
    PLATE_FRAME_COUNTER = 0x1C,   /* u32: frames since the plate opened */
    PLATE_COUNT = 0x20,           /* u32: number of active plates (= active pad count) */
    PLATE_SLOT_QUADS = 0x34,      /* 4 groups x 3 quads of 4 floats (stride 0x20, group stride 0x60) */
    PLATE_QUAD_GROUP_STRIDE = 0x60,
    PLATE_QUAD_STRIDE = 0x20,
    PLATE_CORNERS_A = 0x334,      /* fixed corner values, 4 floats each (stride 0x20) */
    PLATE_CORNERS_B = 0x354,
    PLATE_CORNERS_C = 0x374,
    PLATE_CHANNELS = 0x444,       /* 4 plates x 3 u32 fade channels (0..0xFF) */
    PLATE_COLORS = 0x474,         /* 4 x 3 colour words: channel << 24 | 0x00FFFFFF */
    PLATE_CELLS = 0x4AC,          /* [plate slot][column] = cell index, 0xC per slot */
    PLATE_ACTIVE_CELLS = 0x4DC,   /* [slot] u32, non-zero when the grid slot is active */
    PLATE_SEL_COL = 0x4EC,        /* u32: selected column */
    PLATE_LOCKED = 0x4F8,         /* u32: 1 once the plate is locked by a button press */
    PLATE_UNLOCK_REQ = 0x4FC,     /* u32: set to clear the lock */
    PLATE_PAD0_ACTIVE = 0x534     /* u32: pad port 0 is active */
};
/* Slot-quad layout values: f32 constants of the pool and the slot index global. */
#define PLATE_SEL_SLOT_ADDR  G_PLATE_SEL_SLOT_ADDR   /* s32: selected plate slot (0..3) */
#define PLATE_MODE_ADDR      G_PLATE_MODE_ADDR   /* s32: input mode, 0 = grid, 1 = list */

/** 8019EFA4 PSO3_TAdChrSelPlyPlateGC_LayoutSlotQuads (59 instructions). Fills the layout of 4 x 3 slot quads (four floats
 *  each, stride 0x20, groups of 0x60 at self+0x34) from the current slot index at -0x4d70(r13) (clamped to 3), then the
 *  fixed corner values at self+0x334.. / 0x354.. / 0x374... r3 = self is kept; f1 = constant at -0x51cc(r2). */
void port_TAdChrSelPlyPlateGC_LayoutSlotQuads(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Constants: f64 2^52 + 2^31 (int-to-float bias), f32 0.0 / 38.0 / 1/256 / 0.703125. */
    const double bias = read_f64(ctx, G_PLATE_INT_MAGIC); /* lis -0x7fbf; lfd 0x2238: 2^52 + 2^31 */
    const float f6 = g_f32(ctx, GUEST_R2 - 0x51CC); /* f32 0.0: left edge */
    const float f5 = g_f32(ctx, GUEST_R2 - 0x51B0); /* f32 38.0: slot height */
    const float f3 = g_f32(ctx, GUEST_R2 - 0x51B4); /* f32 0.00390625 (1/256): scale to texture units */
    const float f1 = g_f32(ctx, GUEST_R2 - 0x51AC); /* f32 0.703125: quad width */
    /* Each of the 12 quads: x = 0, y/v from the clamped selected slot, width constant, bottom edge. */
    for (u32 group = 0; group < 4; group++) {
        for (u32 quad = 0; quad < 3; quad++) {
            const s32 slot = g_s32(ctx, PLATE_SEL_SLOT_ADDR);
            const s32 clamped = slot < 4 ? slot : 3;
            const u32 q = self + group * PLATE_QUAD_GROUP_STRIDE + quad * PLATE_QUAD_STRIDE;
            g_w32(ctx, sp + 0x0C, (u32)clamped ^ 0x80000000u); /* int-to-float magic double */
            g_w32(ctx, sp + 0x08, 0x43300000u);
            float f0 = (float)(read_f64(ctx, sp + 8) - bias);
            write_f32(ctx, q + PLATE_SLOT_QUADS + 0x00, f6);
            f0 = (float)(f5 * f0);
            const float f2 = (float)(f0 * f3);
            f0 = (float)(f5 + f0);
            write_f32(ctx, q + PLATE_SLOT_QUADS + 0x04, f2);
            f0 = (float)(f0 * f3);
            write_f32(ctx, q + PLATE_SLOT_QUADS + 0x08, f1);
            write_f32(ctx, q + PLATE_SLOT_QUADS + 0x0C, f0);
        }
    }
    /* Fixed corner values of the three highlight frames (f32 0.0625, 0.875, 0.125, 0.9453125, 0.0, 0.1875). */
    const float c5 = g_f32(ctx, GUEST_R2 - 0x51A8), c4 = g_f32(ctx, GUEST_R2 - 0x51A4);
    const float c3 = g_f32(ctx, GUEST_R2 - 0x51A0), c2 = g_f32(ctx, GUEST_R2 - 0x519C);
    const float c1 = g_f32(ctx, GUEST_R2 - 0x51CC), c0 = g_f32(ctx, GUEST_R2 - 0x5198);
    write_f32(ctx, self + PLATE_CORNERS_A + 0x00, c5); write_f32(ctx, self + PLATE_CORNERS_A + 0x04, c4);
    write_f32(ctx, self + PLATE_CORNERS_A + 0x08, c3); write_f32(ctx, self + PLATE_CORNERS_A + 0x0C, c2);
    write_f32(ctx, self + PLATE_CORNERS_B + 0x00, c1); write_f32(ctx, self + PLATE_CORNERS_B + 0x04, c4);
    write_f32(ctx, self + PLATE_CORNERS_B + 0x08, c5); write_f32(ctx, self + PLATE_CORNERS_B + 0x0C, c2);
    write_f32(ctx, self + PLATE_CORNERS_C + 0x00, c3); write_f32(ctx, self + PLATE_CORNERS_C + 0x04, c4);
    write_f32(ctx, self + PLATE_CORNERS_C + 0x08, c0); write_f32(ctx, self + PLATE_CORNERS_C + 0x0C, c2);
    set_fpr(ctx, 1, c1);
    set_fpr(ctx, 2, c2); set_fpr(ctx, 3, c3); set_fpr(ctx, 4, c4); set_fpr(ctx, 5, c5); set_fpr(ctx, 0, c0);
    port_frame_leave(ctx, 0x10);
}

/** 8019F244 PSO3_TAdChrSelPlyPlateGC_UpdateGridInput (116 instructions). Per-frame update of the character-select
 *  plate: bumps the frame counter (+0x1C), lays out the slot quads, and, while the current grid slot is active and the
 *  plate is not locked (+0x4F8 == 0), turns the four d-pad / stick directions (repeat-aware) into MoveGridCursor calls.
 *  Finally a press of button 4 locks the plate (+0x4F8 = 1). Arg r3 = plate object. Return r3 = last callee result. */
void port_TAdChrSelPlyPlateGC_UpdateGridInput(CPUState* ctx) {
    enum { PAD_UP = 0x10, PAD_DOWN = 0x20, PAD_LEFT = 0x80, PAD_RIGHT = 0x40, PAD_LOCK = 4 };
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* 1. Count the frame and refresh the slot quad layout. */
    g_w32(ctx, self + PLATE_FRAME_COUNTER, g_u32(ctx, self + PLATE_FRAME_COUNTER) + 1);
    guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_LayoutSlotQuads, self);                          /* LayoutSlotQuads */
    /* 2. While the selected slot is active and the plate unlocked, d-pad / stick moves the grid cursor. */
    if (g_u32(ctx, self + PLATE_ACTIVE_CELLS + (g_u32(ctx, self + PLATE_SEL_COL) << 2)) != 0 && g_u32(ctx, self + PLATE_LOCKED) == 0) {
        const u32 pad = G_PAD_MAIN;                             /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */
        ctx->gpr[31] = pad;
        if (guest_call(ctx, PSO3_Pad_IsPressedRepeatWithStick, pad, PAD_UP, 6, 1)) {
            const u32 slot = g_u32(ctx, self + PLATE_SEL_COL);
            const u32 row = g_u32(ctx, PLATE_SEL_SLOT_ADDR);
            const u32 arg5 = g_u32(ctx, self + row * 0xC + (slot << 2) + PLATE_CELLS);
            const u32 arg8 = g_u32(ctx, self + (slot << 2) + PLATE_ACTIVE_CELLS);
            guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_MoveGridCursor, self, slot, arg5, 0, 0xFFFFFFFFu, arg8);
        }
        if (guest_call(ctx, PSO3_Pad_IsPressedRepeatWithStick, pad, PAD_DOWN, 6, 1)) {
            const u32 slot = g_u32(ctx, self + PLATE_SEL_COL);
            const u32 row = g_u32(ctx, PLATE_SEL_SLOT_ADDR);
            const u32 arg5 = g_u32(ctx, self + row * 0xC + (slot << 2) + PLATE_CELLS);
            const u32 arg8 = g_u32(ctx, self + (slot << 2) + PLATE_ACTIVE_CELLS);
            guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_MoveGridCursor, self, slot, arg5, 0, 1, arg8);
        }
        if (guest_call(ctx, PSO3_Pad_IsPressedRepeatWithStick, pad, PAD_LEFT, 6, 1)) {
            const u32 slot = g_u32(ctx, self + PLATE_SEL_COL);
            const u32 row = g_u32(ctx, PLATE_SEL_SLOT_ADDR);
            const u32 arg5 = g_u32(ctx, self + row * 0xC + (slot << 2) + PLATE_CELLS);
            guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_MoveGridCursor, self, slot, arg5, 1, 0, 2);
        }
        if (guest_call(ctx, PSO3_Pad_IsPressedRepeatWithStick, pad, PAD_RIGHT, 6, 1)) {
            const u32 slot = g_u32(ctx, self + PLATE_SEL_COL);
            const u32 row = g_u32(ctx, PLATE_SEL_SLOT_ADDR);
            const u32 arg5 = g_u32(ctx, self + row * 0xC + (slot << 2) + PLATE_CELLS);
            guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_MoveGridCursor, self, slot, arg5, 0xFFFFFFFFu, 0, 2);
        }
    }
    /* 3. A press of the lock button locks the plate. */
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN, PAD_LOCK) && g_u32(ctx, self + PLATE_LOCKED) == 0)
        g_w32(ctx, self + PLATE_LOCKED, 1);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019F50C PSO3_TAdChrSelPlyPlateGC_CountActivePads (20 instructions). Counts the pad ports 0..3 that are active. */
void port_TAdChrSelPlyPlateGC_CountActivePads(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    u32 count = 0;
    for (u32 port = 0; port < 4; port++) {
        ctx->gpr[30] = port;
        ctx->gpr[31] = count;
        if (guest_call(ctx, PSO3_Pad_IsPortActive, port) != 0) count++;                /* Pad_IsPortActive */
    }
    ctx->gpr[3] = count;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019F55C PSO3_Pad_CountAssigned (13 instructions). Counts the 4 entries of the pad-assignment table at
 *  0x80466B38 that are not -1. Returns the count in r3. */
void port_Pad_CountAssigned(CPUState* ctx) {
    enum { PAD_SLOT_COUNT = 4, PAD_UNASSIGNED = -1 };
    const u32 table = G_CHRSEL_SLOTS_A;                               /* lis -0x7fba; addi 0x6b38 */
    u32 count = 0;
    for (u32 i = 0; i < PAD_SLOT_COUNT; i++)
        if (g_s32(ctx, table + i * 4) != PAD_UNASSIGNED) count++;
    ctx->gpr[3] = count;
}

/** 8019FAC8 PSO3_TAdChrSelPlyPlateGC_Update (141 instructions). Per-frame update of the character-select player
 *  plate (GameCube): assigns the first free plate slot / cell when the pad-0 port is inactive and fewer plates
 *  than active pads exist, runs the grid or list input handler, fades the 4x3 colour channels (-0x16 each, floor 0),
 *  marks the selected cell 0xFF, rebuilds the 0x474 colour words (channel << 24 | 0x00FFFFFF) and stores the
 *  active-pad count at +0x20. Arg r3 = plate object. Returns the active-pad count. */
void port_TAdChrSelPlyPlateGC_Update(CPUState* ctx) {
    enum { STK_FREE_CELL_ROW = 0x08, STK_FREE_CELL_COL = 0x0C };   /* FindFirstFreeCell out words */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 self = ctx->gpr[3];
    const u32 SEL_SLOT = PLATE_SEL_SLOT_ADDR;           /* selected plate slot */
    const u32 MODE = PLATE_MODE_ADDR;                   /* input mode: 0 = grid, 1 = list */
    /* 1. If pad port (clamped selected slot) is inactive and fewer plates than active pads exist, claim a free plate slot / cell. */
    ctx->gpr[31] = self;
    ctx->gpr[3] = guest_call(ctx, PSO3_ChrSel_ClampSelectedSlot);                               /* ChrSel_ClampSelectedSlot */
    if (guest_call(ctx, PSO3_Pad_IsPortActive, ctx->gpr[3]) == 0) {                     /* Pad_IsPortActive(r3) */
        const u32 active = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_CountActivePads);                      /* CountActivePads */
        if ((s32)g_u32(ctx, self + PLATE_COUNT) < (s32)active) {
            const u32 slot = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_FindFirstFreePlateSlot, self);              /* FindFirstFreePlateSlot */
            const s32 mode = g_s32(ctx, MODE);
            g_w32(ctx, SEL_SLOT, slot);
            if (mode == 0) {
                guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_FindFirstFreeCell, self, sp + STK_FREE_CELL_ROW);                   /* FindFirstFreeCell(plate, out) */
                g_w32(ctx, self + PLATE_SEL_COL, g_u32(ctx, sp + STK_FREE_CELL_COL) - 1);
                const u32 sel = g_u32(ctx, SEL_SLOT);
                g_w32(ctx, self + sel * 12 + g_u32(ctx, self + PLATE_SEL_COL) * 4 + PLATE_CELLS, g_u32(ctx, sp + STK_FREE_CELL_ROW) - 1);
            }
        }
    }
    /* 2. Remember whether pad 0 is active; if so run the list or grid input handler. */
    if (guest_call(ctx, PSO3_Pad_IsPortActive, 0) == 0) g_w32(ctx, self + PLATE_PAD0_ACTIVE, 0);
    else g_w32(ctx, self + PLATE_PAD0_ACTIVE, 1);
    if (g_u32(ctx, self + PLATE_PAD0_ACTIVE) != 0) {
        const s32 mode = g_s32(ctx, MODE);
        if (mode == 1) {
            guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_UpdateListInput, self);                               /* UpdateListInput */
        } else if (mode == 0) {
            guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_UpdateGridInput, self);                               /* UpdateGridInput */
            if (guest_call(ctx, PSO3_ChrSel_ClampSelectedSlot) == 3) {                          /* ClampSelectedSlot */
                if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, 3) != 0) {                   /* Table80466b38_IsNotMinusOne(3) */
                    ctx->gpr[30] = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_CountActivePads);              /* CountActivePads */
                    const u32 assigned = guest_call(ctx, PSO3_Pad_CountAssigned);        /* Pad_CountAssigned */
                    if ((s32)assigned < (s32)ctx->gpr[30]) {
                        const u32 slot = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_FindFirstFreePlateSlot, self);
                        g_w32(ctx, SEL_SLOT, slot);
                    }
                }
            }
        }
    }
    /* 3. Fade the 4 plates x 3 channels by 0x16 per frame, floor 0. */
    for (u32 plate = 0; plate < 4; plate++) {
        for (u32 ch = 0; ch < 3; ch++) {
            const u32 at = self + plate * 12 + PLATE_CHANNELS + ch * 4;
            g_w32(ctx, at, g_u32(ctx, at) - 0x16);
            if (g_s32(ctx, at) < 0) g_w32(ctx, at, 0);
        }
    }
    /* 4. The selected cell lights up fully (0xFF). */
    {
        const u32 sel = g_u32(ctx, SEL_SLOT);
        const u32 col4 = g_u32(ctx, self + PLATE_SEL_COL) << 2;
        u32 cell = g_u32(ctx, self + sel * 12 + col4 + PLATE_CELLS);
        g_w32(ctx, self + cell * 12 + col4 + PLATE_CHANNELS, 0xFF);
    }
    /* 5. Rebuild the colour words: channel in the alpha byte, white RGB. */
    for (u32 plate = 0; plate < 4; plate++) {
        for (u32 ch = 0; ch < 3; ch++) {
            const u32 at = self + plate * 12 + ch * 4;
            g_w32(ctx, at + PLATE_COLORS, (g_u32(ctx, at + PLATE_CHANNELS) << 24) | 0x00FFFFFFu);
        }
    }
    /* 6. An unlock request clears the lock; store the active-pad count. */
    if (g_u32(ctx, self + PLATE_UNLOCK_REQ) != 0) {
        g_w32(ctx, self + PLATE_LOCKED, 0);
        g_w32(ctx, self + PLATE_UNLOCK_REQ, 0);
    }
    ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_CountActivePads);
    g_w32(ctx, self + PLATE_COUNT, ctx->gpr[3]);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801AE8F4 PSO3_TAdChrSelBSlotGC_Render (9 instructions). Calls PSO3_TAdDrawLineCtrl_GetInstance and returns its result (the
 *  original only compares it with 1 and sets no register but r3). */
void port_TAdChrSelBSlotGC_Render(CPUState* ctx) {
    (void)port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance);
    port_frame_leave(ctx, 0x10);
}

/** 801EADF0 PSO3_PendingPackets_Track (89 instructions). Keeps four parallel 64-entry tables (id, arg, mode, flag) at
 *  0x804D5D88 (+0, +0x100, +0x200, +0x300) with the entry count at -0x48f0(r13). Args: r3 = id, r4 = arg, r5 = mode.
 *  Mode 0/1 appends (id, arg, mode, 0) unless the table is full; mode 2 removes the entries whose id equals r3 and
 *  whose mode word is 1, compacting the rest; other modes only print. Prints with OSReport (host-side: debug log). */
void port_PendingPackets_Track(CPUState* ctx) {
    enum { PKT_ARGS = 0x100, PKT_MODES = 0x200, PKT_FLAGS = 0x300, PKT_MAX = 0x40, PKT_MODE_REMOVE = 2 };   /* table offsets, capacity */
    const u32 TBL = G_H109_G4_PKT_IDS;                  /* lis -0x7fb3; addi 0x5d88 */
    const u32 COUNT = G_COUNT;
    const u32 id = ctx->gpr[3], arg = ctx->gpr[4], mode = ctx->gpr[5];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x30);
    ctx->gpr[27] = id; ctx->gpr[26] = arg; ctx->gpr[25] = mode; ctx->gpr[30] = TBL;
    ctx->gpr[6] = 0x804D0000u;                    /* lis r6, -0x7fb3 */
    ctx->gpr[3] = id;                             /* r3 is untouched when the table is full */
    if (g_s32(ctx, COUNT) < PKT_MAX) {
        ctx->cr &= ~0x02000000u;                  /* crclr 6 */
        if (mode != 0) guest_call(ctx, SDK_OSReport, G_STR_RCV_PACKET_WAIT_REQEST_ID_PCT_D_TYPE /* lis -0x7fbf; addi 0x4c88 */, id, mode, 0x804D0000u);
        else guest_call(ctx, SDK_OSReport, G_STR_RCV_PACKET_RESULT_FMT /* lis -0x7fbf; addi 0x4cb0 */, id, mode, 0x804D0000u);
        if (mode == PKT_MODE_REMOVE) {
            u32 kept = 0, dst = 0;
            ctx->gpr[29] = 0; ctx->gpr[25] = 0; ctx->gpr[28] = 0; ctx->gpr[26] = 0; ctx->gpr[31] = TBL;
            for (u32 i = 0; (s32)i < g_s32(ctx, COUNT); i++) {
                const u32 off = i * 4;
                const u32 a = g_u32(ctx, TBL + off);
                ctx->gpr[9] = a;
                ctx->gpr[3] = TBL + PKT_MODES;
                if (id == a && g_u32(ctx, TBL + PKT_MODES + off) == 1) {
                    ctx->cr &= ~0x02000000u;      /* crclr 6 */
                    guest_call(ctx, SDK_OSReport, G_PKT_MSG_ID_CHECKED /* lis -0x7fbf; addi 0x4cc4 */, id, i);
                } else {
                    const u32 b = g_u32(ctx, TBL + PKT_ARGS + off);
                    const u32 c = g_u32(ctx, TBL + PKT_MODES + off);
                    const u32 d = g_u32(ctx, TBL + PKT_FLAGS + off);
                    ctx->gpr[3] = TBL + PKT_FLAGS;
                    kept++;
                    g_w32(ctx, TBL + dst, a);
                    g_w32(ctx, TBL + PKT_ARGS + dst, b);
                    g_w32(ctx, TBL + PKT_MODES + dst, c);
                    g_w32(ctx, TBL + PKT_FLAGS + dst, d);
                    dst += 4;
                }
                ctx->gpr[28] = kept; ctx->gpr[26] = dst; ctx->gpr[29] = i + 1; ctx->gpr[25] = off + 4;
            }
            g_w32(ctx, COUNT, kept);
        } else if ((s32)mode < 2) {               /* 0 or 1 append; a negative mode does nothing */
            if ((s32)mode >= 0) {
                const u32 n = g_u32(ctx, COUNT);
                const u32 off = n << 2;
                g_w32(ctx, TBL + off, id);
                g_w32(ctx, TBL + PKT_ARGS + off, arg);
                g_w32(ctx, TBL + PKT_MODES + off, mode);
                g_w32(ctx, TBL + PKT_FLAGS + off, 0);
                g_w32(ctx, COUNT, n + 1);
                ctx->gpr[3] = TBL + PKT_FLAGS;
            }
        }
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 801F1EE0 PSO3_CardReq_MoveCard_MarkPathCells (201 instructions). Marks the board grid (arg r8, 16x16 cells of
 *  bytes starting at +8, index y*16+x) with path flags for a card move request. Args: r3 = mode (only 3 does work),
 *  r4 = card/actor record, r5/r6 = target x/y (negative = use the record's +0x19/+0x1A), r7 = move points,
 *  r8 = board grid, r9 = state selector for GetCardStatePtr, r10 = rule object (non-zero: use ReachAndCost,
 *  marks reachable cells with 2, path cells with 8, last path cell with 0x80; zero: use FindPathRecursive).
 *  Returns the callee result (ApplySlotMultipliers) or the first-word of the reach struct, else 0. */
void port_CardReq_MoveCard_MarkPathCells(CPUState* ctx) {
    /* Move-request record fields, board grid layout, cell flags and stack slots. */
    enum { MCREC_X = 0, MCREC_Y = 1, MCREC_OWNER = 6, MCREC_CARD = 8, MCREC_CUR_X = 0x19, MCREC_CUR_Y = 0x1A, MCREC_FLAGS = 0x28,
           CELL_REACHABLE = 2, CELL_PATH = 8, CELL_PATH_END = 0x80, MODE_MOVE = 3,
           STK_REACH_COST = 0x10, STK_PATH_LIST = 0x14, STK_TARGET_X = 0x1C, STK_TARGET_Y = 0x1D, STK_REACH_GRID = 0x54, STK_PATH_CELLS = 0x154 };
    const u32 mode = ctx->gpr[3];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x380);
    ctx->gpr[25] = ctx->gpr[4];     /* record */
    ctx->gpr[26] = ctx->gpr[5];     /* target x */
    ctx->gpr[27] = ctx->gpr[6];     /* target y */
    ctx->gpr[28] = ctx->gpr[7];     /* move points */
    ctx->gpr[29] = ctx->gpr[8];     /* board grid */
    ctx->gpr[30] = ctx->gpr[9];
    ctx->gpr[24] = ctx->gpr[10];
    ctx->gpr[31] = 0;
    if (mode == MODE_MOVE) {
        if (ctx->gpr[24] != 0) {
            const u32 rec = ctx->gpr[25], grid = ctx->gpr[29];
            ctx->gpr[3] = guest_call(ctx, PSO3_Card_CanMove_80273CE8, ctx->gpr[24], (u32)g_s8(ctx, rec + MCREC_X), (u32)g_s16(ctx, rec + MCREC_CARD), 1);
            if (ctx->gpr[3] != 0) {                                              /* Card_CanMove */
                guest_call(ctx, PSO3_Object_ProcessA, sp + STK_PATH_LIST);                         /* Object_ProcessA */
                g_w8(ctx, sp + STK_TARGET_X, ctx->gpr[26]);
                g_w8(ctx, sp + STK_TARGET_Y, ctx->gpr[27]);
                g_w8(ctx, sp + 0x1E, 0);
                if (guest_call(ctx, PSO3_Pathfind_ReachAndCost, ctx->gpr[24], (u32)g_s8(ctx, rec + MCREC_X), (u32)g_s16(ctx, rec + MCREC_CARD),
                               sp + STK_REACH_GRID, sp + STK_PATH_LIST, sp + STK_REACH_COST) != 0) {          /* Pathfind_ReachAndCost */
                    ctx->gpr[24] = guest_call(ctx, PSO3_Object_Get0Plus1, sp + STK_PATH_LIST);      /* Object_Get0Plus1 */
                    for (ctx->gpr[25] = 0; (s32)ctx->gpr[25] < (s32)ctx->gpr[24]; ctx->gpr[25]++) {
                        const u32 cell = guest_call(ctx, PSO3_Object_GetAtC, sp + STK_PATH_LIST, ctx->gpr[25]);   /* Object_GetAtC */
                        if (cell != 0) {
                            const u32 y = (u32)g_s8(ctx, cell + 1), x = (u32)g_s8(ctx, cell);
                            const u32 at = grid + ((y << 4) + x + 8);
                            g_w8(ctx, at, g_u8(ctx, at) | CELL_PATH);
                        }
                    }
                    if ((s32)ctx->gpr[24] > 0) {
                        const u32 cell = guest_call(ctx, PSO3_Object_GetAtC, sp + STK_PATH_LIST, ctx->gpr[24] - 1);
                        if (cell != 0) {
                            const u32 y = (u32)g_s8(ctx, cell + 1), x = (u32)g_s8(ctx, cell);
                            const u32 at = grid + (y << 4) + x;
                            g_w8(ctx, at + 8, g_u8(ctx, at + 8) | CELL_PATH_END);
                        }
                    }
                    ctx->gpr[31] = g_u32(ctx, sp + STK_REACH_COST);
                    for (u32 i = 0; (s32)i < 0x10; i++) {                        /* reach grid at sp+0x54 */
                        for (u32 j = 0; j < 0x10; j++) {
                            if (g_s8(ctx, sp + STK_REACH_GRID + i * 0x10 + j) != 0) {
                                const u32 at = grid + i + (j * 0x10 + 8);
                                g_w8(ctx, at, g_u8(ctx, at) | CELL_REACHABLE);
                            }
                        }
                    }
                }
            }
        } else {
            const u32 rec = ctx->gpr[25], grid = ctx->gpr[29];
            ctx->gpr[24] = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, (u32)g_s16(ctx, rec + MCREC_OWNER), 0xFFFFFFFFu);  /* GetCardRecordForPlayer */
            ctx->gpr[3] = guest_call(ctx, PSO3_BattleCtx_GetCardStatePtr, (u32)g_s8(ctx, rec + MCREC_Y), (u32)g_s8(ctx, rec + MCREC_X), ctx->gpr[30]);
            ctx->gpr[30] = ctx->gpr[3];                                          /* BattleCtx_GetCardStatePtr */
            if (ctx->gpr[30] != 0) ctx->gpr[28] = guest_call(ctx, PSO3_Card_ApplySlotDivisors, ctx->gpr[3], ctx->gpr[28]);  /* ApplySlotDivisors */
            if (ctx->gpr[24] != 0) {
                if ((g_u32(ctx, rec + MCREC_FLAGS) & 0x20) == 0) {
                    ctx->gpr[3] = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);                  /* GetBattleController4414 */
                    ctx->gpr[3] = guest_call(ctx, PSO3_Card_GetMovePoints_8027469C, ctx->gpr[3], (u32)g_s16(ctx, rec + MCREC_CARD));  /* Card_GetMovePoints */
                    if ((s32)ctx->gpr[28] > (s32)ctx->gpr[3]) ctx->gpr[28] = ctx->gpr[3];
                }
            } else {
                ctx->gpr[28] = 0;
            }
            const u32 rx = (u32)g_s8(ctx, rec + MCREC_CUR_X), ry = (u32)g_s8(ctx, rec + MCREC_CUR_Y);
            u32 tx = ctx->gpr[26], ty = ctx->gpr[27];
            if ((s32)ctx->gpr[26] < 0 || (s32)ctx->gpr[27] < 0) { tx = rx; ty = ry; }
            ctx->gpr[3] = rx;
            if ((s32)rx >= 0 && (s32)ry >= 0 && (s32)tx >= 0 && (s32)ty >= 0) {
                g_w32(ctx, sp + 8, grid);
                g_w32(ctx, sp + 0xC, g_u32(ctx, rec + MCREC_FLAGS));
                const u32 count = guest_call(ctx, PSO3_Board_FindPathRecursive, rx, ry, ctx->gpr[28], 1, sp + STK_PATH_CELLS, 2, tx, ty);  /* Board_FindPathRecursive */
                for (u32 k = 0; k < count && (s32)count > 0; k++) {
                    const u32 e = sp + STK_PATH_CELLS + k * 8;
                    const u32 at = grid + (g_u32(ctx, e + 4) << 4) + g_u32(ctx, e) + 8;
                    g_w8(ctx, at, g_u8(ctx, at) | CELL_PATH);
                }
                if ((s32)count > 0) {
                    const u32 y = g_u32(ctx, sp + 0x150 + count * 8), x = g_u32(ctx, sp + 0x14C + count * 8);
                    const u32 at = grid + (y << 4) + x;
                    g_w8(ctx, at + 8, g_u8(ctx, at + 8) | CELL_PATH_END);
                }
                ctx->gpr[31] = guest_call(ctx, PSO3_Card_ApplySlotMultipliers, ctx->gpr[30], count - 1);   /* Card_ApplySlotMultipliers */
            }
        }
    }
    ctx->gpr[3] = ctx->gpr[31];
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x380);
}

/** 801F2788 PSO3_Object_ProcessA (12 instructions). Calls Object_InitSentinels(obj) and returns obj. */
void port_Object_ProcessA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_InitSentinels, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80212450 PSO3_Table_CountThresholds (15 instructions). Walks the positive-terminated word table at 0x80419200,
 *  subtracting each entry from r3 until r3 goes negative; returns a flag that flips (1 -> 0 -> 1 ...) per entry
 *  subtracted, i.e. 1 when an even number of entries fit. Leaf. */
void port_Table_CountThresholds(CPUState* ctx) {
    s32 value = (s32)ctx->gpr[3];
    u32 table = G_TABLE_COUNT_THRESHOLDS_DATA;                      /* lis -0x7fbe; addi -0x6e00 */
    u32 flag = 1;
    for (;;) {
        const s32 entry = g_s32(ctx, table);
        if (entry <= 0) break;
        value -= entry;
        if (value < 0) break;
        flag = (flag == 0) ? 1 : 0;               /* cntlzw(r5) >> 5 */
        table += 4;
    }
    ctx->gpr[3] = flag;
}

/** 80212574 PSO3_ModuleTable_FindById (33 instructions). Finds the 0x18-byte record whose id (+0xC) equals the
 *  (possibly remapped through TableC34_LookupPair) id in a table starting at r3 that ends at the first record with
 *  +8 == 0. Args r3 = table, r4 = id. Returns the record, or the table start when none matches. */
void port_ModuleTable_FindById(CPUState* ctx) {
    enum { MODREC_STRIDE = 0x18, MODREC_END_MARK = 8, MODREC_ID = 0xC, STK_MAPPED_ID = 8 };
    const u32 table = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 id = ctx->gpr[4];
    ctx->gpr[31] = id;
    ctx->gpr[30] = table;
    g_w16(ctx, sp + STK_MAPPED_ID, 0xFFFF);
    if (guest_call(ctx, PSO3_TableC34_LookupPair_801E9A58, (u32)(s32)(s16)id, sp + STK_MAPPED_ID) != 0) {
        const s32 mapped = g_s16(ctx, sp + STK_MAPPED_ID);
        if (mapped != -1) { id = (u32)mapped; ctx->gpr[31] = id; }
    }
    u32 rec = table;
    for (;;) {
        if (g_u32(ctx, rec + MODREC_END_MARK) == 0) { rec = table; break; }   /* end of table: not found */
        if (id == g_u32(ctx, rec + MODREC_ID)) break;
        rec += MODREC_STRIDE;
    }
    ctx->gpr[3] = rec;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80214764 PSO3_SysFree_Thunk23 (15 instructions). Frees the block `self` (PSO3_SysFree) when self != 0 and the signed 16-bit
 *  flag/count in r4 is positive; returns self. */
void port_SysFree_Thunk23(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802147A0 PSO3_Record_Clear10 (10 instructions). Zeroes the four words at r3+0..0xC. Leaf. */
void port_Record_Clear10(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    g_w32(ctx, rec + 0, 0);
    g_w32(ctx, rec + 4, 0);
    g_w32(ctx, rec + 8, 0);
    g_w32(ctx, rec + 0xC, 0);
}

/** 8022DCC0 PSO3_ByteSwap16At2And16Alt38 (13 instructions). Byte-swaps the halfword at self+2 and the one at self+0xA
 *  (two helper calls). Result r3 = last helper's return. */
void port_ByteSwap16At2And16Alt38(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x0A);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022EF20 PSO3_ByteSwap16InPlace_Thunk20 (16 instructions). Byte-swaps the 16-bit fields at +6, +0xA and +8. */
void port_ByteSwap16InPlace_Thunk20(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0xA);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8025A034 PSO3_Record_Init36Minus1 (11 instructions). Sets the first 36 halfwords of the record to 0xFFFF and the
 *  words at +0x48 / +0x4C to 0. Arg r3 = record (unchanged on return). */
void port_Record_Init36Minus1(CPUState* ctx) {
    enum { REC_HALFWORD_COUNT = 0x24, REC_WORD_A = 0x48, REC_WORD_B = 0x4C };
    const u32 self = ctx->gpr[3];
    for (u32 i = 0; i < REC_HALFWORD_COUNT; i++) g_w16(ctx, self + i * 2, 0xFFFF);
    g_w32(ctx, self + REC_WORD_A, 0);
    g_w32(ctx, self + REC_WORD_B, 0);
}

/* Helper of 80277E1C: the whole body, returns the value the original leaves in r3. The callee-saved registers of the
 * original are mirrored in ctx->gpr[21..31] (names below). */
#define CB_SELF   ctx->gpr[29]   /* battle / ability context */
#define CB_HANDLE ctx->gpr[21]   /* card handle (s16 compare against -1) */
#define CB_KIND   ctx->gpr[30]   /* flag kind to classify */
#define CB_OUT    ctx->gpr[31]   /* out word, set to 1 for the "always blocked" kinds */
#define CB_ARG22  ctx->gpr[22]
#define CB_ARG23  ctx->gpr[23]
#define CB_ARG24  ctx->gpr[24]
#define CB_COND   ctx->gpr[25]   /* result of EvalConditionByHandles */
#define CB_PLAYER ctx->gpr[26]   /* player's table pointer */
#define CB_ENTRY  ctx->gpr[27]   /* card entry */
#define CB_REC    ctx->gpr[28]   /* ability record of the entry */

/** 80268534 PSO3_TStickDrivenObject_UpdateFromStick (107 instructions). Reads the stick deflection of the current battle camera's
 *  pad record (if any), turns the X stick into a +0x3C angle step, and eases the Y value at +0x44 toward its limits (+0xAC / +0xB0),
 *  then sets or clears bit 1 of the flags at +0xB4 depending on whether the stick is centred. */
void port_TStickDrivenObject_UpdateFromStick(CPUState* ctx) {
    enum { STICK_ANGLE = 0x3C, STICK_Y = 0x44, STICK_VEL_X = 0x88, STICK_VEL_Y = 0x8C, STICK_VEL_Z = 0x90,
           STICK_Y_MIN = 0xAC, STICK_Y_MAX = 0xB0, STICK_FLAGS = 0xB4, STICK_FLAG_ACTIVE = 2,
           SEAT_STRIDE = 0x50, SEAT_STICK_X = 0x38, SEAT_STICK_Y = 0x3A, STK_MAGIC_HI = 8, STK_MAGIC_LO = 0xC };
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[31] = 0;
    ctx->gpr[30] = 0;
    s32 stick_x = 0, stick_y = 0;                                  /* r31, r30: the two signed 16-bit stick values */
    const s32 pad_index = (s32)guest_call(ctx, PSO3_TBattleCamera_GetGlobal4348);
    if (pad_index >= 0) {
        const u32 rec = G_BATTLE_SEAT_TABLE /* lis -0x7fb6; addi 0x2ac8 */ + (u32)pad_index * SEAT_STRIDE;
        stick_x = g_s16(ctx, rec + SEAT_STICK_X);
        stick_y = g_s16(ctx, rec + SEAT_STICK_Y);
        ctx->gpr[31] = (u32)stick_x;
        ctx->gpr[30] = (u32)stick_y;
        ctx->gpr[3] = rec;
    }
    const u32 kBias = 0x8041B4D0u   /* f64 2^52 + 2^31: int-to-float bias */ /* lis -0x7fbe; addi -0x4b30 -> lfd operand */;

    /* angle += k * (double)stick_x  (int-to-float through the 0x43300000 magic double) */
    g_w32(ctx, sp + STK_MAGIC_LO, (u32)stick_x ^ 0x80000000u);
    ctx->gpr[3] = (u32)stick_x ^ 0x80000000u;
    set_fpr(ctx, 2, read_f64(ctx, kBias));
    set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - 0x3DB0));   /* f32 0.02: angle step per stick unit */
    g_w32(ctx, sp + STK_MAGIC_HI, 0x43300000u);
    set_fpr(ctx, 1, read_f64(ctx, sp + STK_MAGIC_HI));
    set_fpr(ctx, 0, g_f32(ctx, self + STICK_ANGLE));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
    fmadds_to_fpr(ctx, 0, 3, 1, 0);
    write_f32(ctx, self + STICK_ANGLE, ctx->fpr[0]);

    /* magnitude of the velocity (+0x88, +0x90); the result is not used afterwards but the call is made */
    set_fpr(ctx, 1, g_f32(ctx, self + STICK_VEL_X));
    set_fpr(ctx, 0, g_f32(ctx, self + STICK_VEL_Z));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
    guest_call(ctx, PSO3_sqrtf_80015100);                                  /* PSO3_sqrtf (f1 -> f1) */

    if ((s8)g_u8(ctx, G_STICKDRIVEN_STATIC_RATE_INIT) == 0) {                      /* one-time init of the static rate at -0x42F8(r13) */
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3DAC));   /* f32 0.03: initial Y rate */
        g_w8(ctx, G_STICKDRIVEN_STATIC_RATE_INIT, 1);
        write_f32(ctx, G_STICKDRIVEN_STATIC_RATE, ctx->fpr[0]);
    }

    /* y = y0 - rate * (k2 * stick_y) , compared with the limits at +0xAC and +0xB0 */
    g_w32(ctx, sp + STK_MAGIC_LO, (u32)stick_y ^ 0x80000000u);
    ctx->gpr[3] = (u32)stick_y ^ 0x80000000u;
    set_fpr(ctx, 1, read_f64(ctx, kBias));
    g_w32(ctx, sp + STK_MAGIC_HI, 0x43300000u);
    set_fpr(ctx, 2, g_f32(ctx, self + STICK_VEL_Y));
    set_fpr(ctx, 0, read_f64(ctx, sp + STK_MAGIC_HI));
    set_fpr(ctx, 3, g_f32(ctx, G_STICKDRIVEN_STATIC_RATE));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    set_fpr(ctx, 1, g_f32(ctx, self + STICK_Y));
    set_fpr(ctx, 4, g_f32(ctx, self + STICK_Y_MAX));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
    {
        double r2;
        if (ppc_fma(ctx, ctx->fpr[3], ctx->fpr[0], ctx->fpr[1], true, true, true, &r2)) set_fpr(ctx, 2, r2);   /* fnmsubs f2 = f1 - f3*f0 */
    }
    const double y = ctx->fpr[1], lim_hi = ctx->fpr[4], y_new = ctx->fpr[2];
    int adjust = 0;                                                /* 1 = go to the clamp stage (0x80268658) */
    if (y < lim_hi && stick_y > 0) {
        adjust = 1;
    } else {
        int check_low = 1;                                         /* the 0x80268644 test */
        if (!(lim_hi < y)) {                                       /* f4 <= f1 (ordered) */
            const double lim_lo = g_f32(ctx, self + STICK_Y_MIN);
            set_fpr(ctx, 0, lim_lo);
            if (!(y > lim_lo)) { adjust = 1; check_low = 0; }
        }
        if (check_low) {
            const double lim_lo = g_f32(ctx, self + STICK_Y_MIN);
            set_fpr(ctx, 0, lim_lo);
            if (lim_lo < y && stick_y < 0) adjust = 1;
        }
    }
    if (adjust) {
        if (y_new < lim_hi) {
            if (stick_y > 0) set_fpr(ctx, 4, y_new);
            write_f32(ctx, self + STICK_Y, ctx->fpr[4]);
        } else {
            const double lim_lo = g_f32(ctx, self + STICK_Y_MIN);
            set_fpr(ctx, 0, lim_lo);
            if (lim_lo < y_new) {
                if (stick_y < 0) set_fpr(ctx, 0, y_new);
                write_f32(ctx, self + STICK_Y, ctx->fpr[0]);
            } else {
                write_f32(ctx, self + STICK_Y, y_new);
            }
        }
    }

    if (stick_x == 0 && stick_y == 0) g_w32(ctx, self + STICK_FLAGS, g_u32(ctx, self + STICK_FLAGS) & ~(u32)STICK_FLAG_ACTIVE);
    else g_w32(ctx, self + STICK_FLAGS, g_u32(ctx, self + STICK_FLAGS) | (u32)STICK_FLAG_ACTIVE);
    guest_call(ctx, PSO3_TStickDrivenObject_EmptyStub, self);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80275258 PSO3_Plan_ComputeActionCost (226 instructions). AI planner: cost of the action entry `entry` (r4) for the
 *  planner context `self` (r3). r5 = flag (use the card's minimum cost), r6 = optional out pointer receiving the summed
 *  third byte of the cost-modifier records. Returns the cost (the larger of the computed cost and the minimum), or 0x63
 *  when the entry is empty (halfword 0 == -1) or a record is invalid. The entry holds: +0 card id, +4 handle,
 *  +0x50.. list of halfword ids (terminated by -1). */
#define H112G2_SYNC() do { \
    ctx->gpr[18] = r18; ctx->gpr[19] = self; ctx->gpr[20] = entry; ctx->gpr[21] = flag; ctx->gpr[22] = outp; \
    ctx->gpr[23] = r23; ctx->gpr[24] = sum46; ctx->gpr[25] = found; ctx->gpr[26] = minimum; ctx->gpr[27] = adjust; \
    ctx->gpr[28] = delta; ctx->gpr[29] = bonus; ctx->gpr[30] = cost; ctx->gpr[31] = r31; } while (0)
void port_Plan_ComputeActionCost(CPUState* ctx) {
    enum { ENT_CARD = 0, ENT_HANDLE = 4, ENT_IDS = 0x50, CTX_PLAYER_TABLE = 0x2C, CTX_ASSIST_LIST = 0x74, CTX_CARD_TABLE = 0x1C,
           REC_TYPE = 0x44, REC_COST = 0x45, REC_COST_B = 0x46, REC_KIND = 0x96, CARD_MIN_COST = 2,
           ABIL_COST_UP = 0x15, ABIL_COST_UP2 = 0x45, ABIL_COST_DOWN = 0x44, COST_INVALID = 0x63 };
    const u32 self = ctx->gpr[3], entry = ctx->gpr[4], flag = ctx->gpr[5], outp = ctx->gpr[6];
    u32 saved[14];
    for (int i = 0; i < 14; i++) saved[i] = ctx->gpr[18 + i];
    u32 r18 = saved[0], r23 = saved[5], r31 = saved[13];
    s32 cost = 0, bonus = 0, delta = 0, adjust = 0, minimum = 1, found = 0, sum46 = 0;
    port_frame_enter(ctx, 0x40);

    if ((s32)(int16_t)g_u16(ctx, entry) == -1) { ctx->gpr[3] = COST_INVALID; goto done; }
    if (outp) g_w32(ctx, outp, 0);
    H112G2_SYNC();
    r31 = guest_call(ctx, PSO3_Plan_GetCostPool, self, entry);                /* cost pool */
    const s32 handle = g_s16(ctx, entry + ENT_HANDLE);
    H112G2_SYNC();
    r18 = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, self, (u32)handle);          /* ability record of the handle */
    H112G2_SYNC();
    const s32 player = (int16_t)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)g_s16(ctx, entry + ENT_HANDLE));
    r23 = (u32)-1;
    if (player != -1 && r18 != 0 && g_u8(ctx, r18 + REC_TYPE) == 2) {
        const u32 owner = g_u32(ctx, self + (u32)player * 4 + CTX_PLAYER_TABLE);
        if (owner != 0) r23 = (u32)g_s16(ctx, owner);
    }
    H112G2_SYNC();
    /* ability 0x15 on the card or on the owner: +1 bonus (flag, not a count) */
    if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, (u32)g_s16(ctx, entry + ENT_HANDLE), ABIL_COST_UP, 0, 0, 0) == 0) {
        H112G2_SYNC();
        if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, r23, ABIL_COST_UP, 0, 0, 0) != 0) bonus = 1;
    } else bonus = 1;
    if (r31 == 2 || r31 == 0) {
        H112G2_SYNC();
        if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, (u32)g_s16(ctx, entry + ENT_HANDLE), ABIL_COST_UP2, 0, 0, 0) != 0) {
            bonus++;
        } else {
            H112G2_SYNC();
            if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, r23, ABIL_COST_UP2, 0, 0, 0) != 0) bonus++;
        }
    }
    if (g_s16(ctx, entry + ENT_IDS) == -1) {
        cost = bonus + 1;
    } else {
        H112G2_SYNC();
        if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, (u32)g_s16(ctx, entry + ENT_HANDLE), ABIL_COST_DOWN, 0, 0, 0) != 0) {
            adjust = -1;
        } else {
            H112G2_SYNC();
            if (guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, r23, ABIL_COST_DOWN, 0, 0, 0) != 0) adjust = -1;
        }
        r23 = 0;                                   /* byte offset into the id list */
        for (;;) {
            r31 = r23 + ENT_IDS;
            const s32 id = g_s16(ctx, entry + r31);
            if (id == -1) break;
            H112G2_SYNC();
            const u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, self, (u32)id);
            if (found != 0 || rec == 0 || g_u8(ctx, rec + REC_TYPE) != 4) { ctx->gpr[3] = COST_INVALID; goto done; }
            const s32 kind = g_s16(ctx, rec + REC_KIND);
            cost += (s32)(int8_t)g_u8(ctx, rec + REC_COST);
            cost += bonus;
            if (kind == 0x20 || kind == 0x21 || kind == 0x24) cost += adjust;
            sum46 += (s32)(int8_t)g_u8(ctx, rec + REC_COST_B);
            H112G2_SYNC();
            if (guest_call(ctx, PSO3_AbilityCtx_GetRecordById_Thunk, self, (u32)g_s16(ctx, entry + r31)) != 0) found = 1;
            r18 = rec;
            H112G2_SYNC();
            r31 = guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, self + CTX_ASSIST_LIST), (u32)g_s16(ctx, entry)); /* effect count */
            for (r18 = 0; (s32)r18 < (s32)r31; r18++) {
                H112G2_SYNC();
                const s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, self + CTX_ASSIST_LIST), r18);
                if (code == 0x0E) delta++;
                else if (code <= 0x0E && code >= 0x0D) delta--; /* 0x0D */
            }
            r23 += 2;
        }
    }
    H112G2_SYNC();
    r23 = guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, self + CTX_ASSIST_LIST), (u32)g_s16(ctx, entry)); /* effect count */
    for (r18 = 0; (s32)r18 < (s32)r23; r18++) {
        H112G2_SYNC();
        if ((s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, self + CTX_ASSIST_LIST), r18) == 0x48 && g_s16(ctx, entry + ENT_IDS) == -1) {
            cost = 0;
            minimum = 0;
        }
    }
    if (found != 0) {
        if (flag != 0) {
            const u32 card = g_u32(ctx, self + (u32)((s32)g_s16(ctx, entry) << 2) + CTX_CARD_TABLE);
            const s32 cardMin = (s32)(int8_t)g_u8(ctx, card + CARD_MIN_COST);
            if (cardMin > minimum) minimum = cardMin;
        } else {
            minimum = 0;
        }
    }
    if (outp) g_w32(ctx, outp, (u32)sum46);
    ctx->gpr[3] = (u32)((cost + delta) > minimum ? (cost + delta) : minimum);
done:
    for (int i = 0; i < 14; i++) ctx->gpr[18 + i] = saved[i];
    port_frame_leave(ctx, 0x40);
}
#undef H112G2_SYNC

/** 80277E1C PSO3_AttackFlag_ClassifyGroupB (163 instructions). Decides whether an attack-flag kind (r5) applies for
 *  card handle r4: looks up the card entry and its ability record, evaluates the status condition, then per kind
 *  returns the condition (kind 2, 0x20/0x21 by record byte +0x45, 0x4C by effective HP, 0x4D by >= 3 live slots) or
 *  0; kinds 0x0E / 0x4A / 0x4B store 1 into *r6 and return 0. Args r3 = context, r4 = handle, r5 = kind,
 *  r6 = out word ptr, r7..r10 = condition args. Return r3. */
void port_AttackFlag_ClassifyGroupB(CPUState* ctx) {
    u32 saved[11];
    for (u32 i = 0; i < 11; i++) saved[i] = ctx->gpr[21 + i];
    (void)port_frame_enter(ctx, 0x40);
    CB_SELF = ctx->gpr[3];
    CB_HANDLE = ctx->gpr[4];
    CB_KIND = ctx->gpr[5];
    CB_OUT = ctx->gpr[6];
    CB_ARG22 = ctx->gpr[7];
    CB_ARG23 = ctx->gpr[8];
    CB_ARG24 = ctx->gpr[9];
    CB_COND = ctx->gpr[10];
    ctx->gpr[3] = h112_g1_classify(ctx);
    for (u32 i = 0; i < 11; i++) ctx->gpr[21 + i] = saved[i];
    port_frame_leave(ctx, 0x40);
}
#undef CB_SELF
#undef CB_HANDLE
#undef CB_KIND
#undef CB_OUT
#undef CB_ARG22
#undef CB_ARG23
#undef CB_ARG24
#undef CB_COND
#undef CB_PLAYER
#undef CB_ENTRY
#undef CB_REC

/* Release helper of 802AF734: r3 = field; when non-zero call fn(r3) and clear the field. */

/** 80289C1C PSO3_Table110_Get_Thunk2 (20 instructions). For table-110 record `self`: returns the signed byte at +0x32 when the
 *  record's first byte is 2, otherwise -1. */
void port_Table110_Get_Thunk2(CPUState* ctx) {
    enum { T110_KIND = 0, T110_VALUE = 0x32, T110_KIND_VALUE = 2 };
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 rec = guest_call(ctx, PSO3_Table110_Get, self);
    if (g_u8(ctx, rec + T110_KIND) != T110_KIND_VALUE) {
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        const u32 rec2 = guest_call(ctx, PSO3_Table110_Get, self);
        ctx->gpr[3] = (u32)(s32)(s8)g_u8(ctx, rec2 + T110_VALUE);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80289C6C PSO3_BattlePrep_GetPadSlotState (81 instructions). State of a pad slot on the battle-prep screen.
 *  Args: r3 = slot index (1..5 except 3), r4 = pad port. Returns 0 (free; also in card battle / mode 2 when
 *  the port is 0), 1 (port inactive), 2 (slot already taken by this port) or 3 (not available). */
void port_BattlePrep_GetPadSlotState(CPUState* ctx) {
    enum { PAD_COUNT = 4, STORY_MODE_NO_PADS = 2, SLOT_FREE = 0, SLOT_PORT_INACTIVE = 1, SLOT_TAKEN = 2, SLOT_UNAVAILABLE = 3, T110_IN_USE = 1 };
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    const s32 slot = (s32)ctx->gpr[3], port = (s32)ctx->gpr[4];
    ctx->gpr[29] = ctx->gpr[3];
    ctx->gpr[30] = ctx->gpr[4];
    u32 result = 0;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {                                  /* Scene_IsCardBattle */
        result = port != 0 ? SLOT_UNAVAILABLE : SLOT_FREE;
    } else if ((s32)g_u32(ctx, G_STORY_MODE_WORD_EZ) == STORY_MODE_NO_PADS) {
        result = port != 0 ? SLOT_UNAVAILABLE : SLOT_FREE;
    } else if (guest_call(ctx, PSO3_Pad_IsPortActive, (u32)port) == 0) {                /* Pad_IsPortActive */
        result = SLOT_PORT_INACTIVE;
    } else if (slot < 1 || slot == 3 || slot > 5) {
        result = SLOT_UNAVAILABLE;
    } else {
        result = SLOT_FREE;
        for (ctx->gpr[31] = 0; (s32)ctx->gpr[31] < PAD_COUNT; ctx->gpr[31]++) {
            const u32 i = ctx->gpr[31];
            const u32 entry = guest_call(ctx, PSO3_Table110_Get, i);                /* Table110_Get */
            if (g_u8(ctx, entry + 1) == T110_IN_USE && port == (s32)guest_call(ctx, PSO3_Table110_Get_Thunk2, i)) {   /* Table110_Get_Thunk2 */
                u32 wanted;
                switch (i) {
                    case 0: wanted = 2; break;
                    case 1: wanted = 1; break;
                    case 2: wanted = 5; break;
                    case 3: wanted = 4; break;
                    default: wanted = 0xFFFFFFFFu; break;
                }
                if ((u32)slot == wanted) { result = SLOT_TAKEN; break; }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8028E82C PSO3_TCardEntryMenu_StateSelectDeck (201 instructions). Deck-selection state of the card-entry menu: on entering the
 *  state it reopens the opponent record window; each frame it echoes the highlighted deck (battle stats / rule violation
 *  window), sends the deck selection on confirm, handles cancel, and the pad button 0x400 (battle-stats check with a sound). */
static void h112_g4_8028E82C_body(CPUState* ctx, const u32 self, const u32 sp) {
    /* Fields of the card-entry menu (self) and stack out words. */
    enum { CEM_HIDE_OBJ = 0x64, CEM_DECK_WIN = 0x74, CEM_OPP_WIN = 0x78, CEM_RULE_WIN = 0x8C, CEM_SOURCE = 0x98, CEM_HIGHLIGHT = 0xB0,
           CEM_OPPONENT = 0xBC, CEM_DECK_RULES = 0xE0, CEM_FLAGS = 0xAD0, STK_STATS_B = 8, STK_STATS_A = 0xC, PAD_STATS_BUTTON = 0x400,
           SEAT_STRIDE = 0x50, PAD_BUTTON_STATE = 0x20 /* pad record: buttons, in a seat table entry */ };
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self)) {
        u32 w = g_u32(ctx, self + CEM_OPP_WIN);
        if (w) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + CEM_OPP_WIN, 0); }
        if (guest_call(ctx, PSO3_TWindow_OpponentRecord_Open, self, g_u32(ctx, self + CEM_OPPONENT)) == 0) {
            w = g_u32(ctx, self + CEM_DECK_WIN);
            if (w) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + CEM_DECK_WIN, 0); }
            w = g_u32(ctx, self + CEM_HIDE_OBJ);
            if (w) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, w);
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 4);
            return;
        }
    }
    if (g_u32(ctx, self + CEM_DECK_WIN) == 0) {
        guest_call(ctx, PSO3_TCCEntryCounter_SendLocalPlayerFF);
        return;
    }
    if ((g_u32(ctx, self + CEM_FLAGS) & 1) == 0) {
        int refresh = guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0;
        if (!refresh) {
            const u32 cur = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + CEM_DECK_WIN));
            refresh = g_s32(ctx, self + CEM_HIGHLIGHT) != (s32)cur;
        }
        if (refresh) {
            g_w32(ctx, self + CEM_HIGHLIGHT, guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + CEM_DECK_WIN)));
            guest_call(ctx, PSO3_BattleStats_GetWithLineTaskReset, self, g_u32(ctx, self + CEM_OPPONENT), g_u32(ctx, self + CEM_HIGHLIGHT),
                       G_CARDENTRY_VEC2_396_160 /* lis -0x7fbe; addi -0x1d88 */, 0);                 /* PSO3_BattleStats_GetWithLineTaskReset */
            guest_call(ctx, PSO3_GetBattleStats_Thunk4, self, g_u32(ctx, self + CEM_OPPONENT), g_u32(ctx, self + CEM_HIGHLIGHT), 0, sp + STK_STATS_A);
            const u32 v = g_u32(ctx, sp + STK_STATS_A);
            const u32 x = v ^ 1u;
            const u32 bit = (((u32)((s32)x >> 1)) - (x & v)) >> 31;
            const u32 w8c = g_u32(ctx, self + CEM_RULE_WIN);
            ctx->gpr[3] = w8c;
            if (w8c) {
                const u32 r4 = g_u32(ctx, self + (g_u32(ctx, self + CEM_HIGHLIGHT) << 2) + CEM_DECK_RULES);
                guest_call(ctx, PSO3_RuleSelect_ShowViolationWindow, w8c, r4, 0, bit);
            }
        }
    }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, self + CEM_DECK_WIN)) != 0) {                    /* PSO3_TWindowBase_GetFlag2: confirmed */
        g_w32(ctx, self + CEM_HIGHLIGHT, guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + CEM_DECK_WIN)));
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
            guest_call(ctx, PSO3_TCardEntryMenu_SendDeckSelection, self, 3, g_u32(ctx, self + CEM_OPPONENT), g_u32(ctx, self + CEM_HIGHLIGHT), 0);
        } else if (g_s32(ctx, G_STORY_MODE_WORD_EZ) == 2) {
            guest_call(ctx, PSO3_TCardEntryMenu_SendDeckSelection, self, 3, g_u32(ctx, self + CEM_OPPONENT), g_u32(ctx, self + CEM_HIGHLIGHT), 0);
            guest_call(ctx, PSO3_Window_BeginClose, g_u32(ctx, self + CEM_DECK_WIN));
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
        } else {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 9);
        }
        u32 w = g_u32(ctx, self + CEM_HIDE_OBJ);
        ctx->gpr[3] = w;
        if (w) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, w);
        w = g_u32(ctx, self + CEM_RULE_WIN);
        ctx->gpr[3] = w;
        if (w) guest_call(ctx, PSO3_Window_BeginCloseViaThunk2, w);
        return;
    }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, self + CEM_DECK_WIN)) != 0) {                    /* PSO3_TWindowBase_GetFlag4: cancelled */
        u32 w = g_u32(ctx, self + CEM_DECK_WIN);
        ctx->gpr[3] = w;
        if (w) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + CEM_DECK_WIN, 0); }
        w = g_u32(ctx, self + CEM_HIDE_OBJ);
        ctx->gpr[3] = w;
        if (w) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, w);
        w = g_u32(ctx, self + CEM_RULE_WIN);
        ctx->gpr[3] = w;
        if (w) guest_call(ctx, PSO3_Window_BeginCloseViaThunk2, w);
        if (g_s32(ctx, self + CEM_SOURCE) > 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 5);
        else guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 4);
        return;
    }
    const u32 pad_slot = guest_call(ctx, PSO3_Global_Return0, self);
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_BATTLE_SEAT_TABLE /* lis -0x7fb6; addi 0x2ac8 */ + pad_slot * SEAT_STRIDE + PAD_BUTTON_STATE, PAD_STATS_BUTTON) == 0)
        return;
    guest_call(ctx, PSO3_GetBattleStats_Thunk4, self, g_u32(ctx, self + CEM_OPPONENT), g_u32(ctx, self + CEM_HIGHLIGHT), 0, sp + STK_STATS_B);
    const u32 v = g_u32(ctx, sp + STK_STATS_B);
    const u32 x = v ^ 1u;
    if ((((u32)((s32)x >> 1)) - (x & v)) >> 31) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x51424u, 0, 0, 0);                                   /* PSO3_SE_Play (sound) */
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 8);
    } else {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x51435u, 0, 0, 0);
    }
}

void port_TCardEntryMenu_StateSelectDeck(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    h112_g4_8028E82C_body(ctx, self, sp);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8028EC98 PSO3_TCardEntryMenu_StateSelectSource (137 instructions). State "select source" of the card-entry menu:
 *  on entering the state it closes its windows/objects and re-opens the rule-detail window; then it polls the choice
 *  window at +0x6c and moves to the next state / sends the deck selection. Arg: r3 = self. */
void port_TCardEntryMenu_StateSelectSource(CPUState* ctx) {
    enum { M_SEL_HIDE = 0x64, M_WIN = 0x6C, M_OBJ70 = 0x70, M_OBJ7C = 0x7C, M_OBJ90 = 0x90, M_ARG94 = 0x94, M_ARG98 = 0x98,
           M_ARGA0 = 0xA0, M_ARGA4 = 0xA4, M_CHOICE = 0xBC, M_KIND = 0xD8, M_VALUE = 0xDC };
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {                           /* IsStateJustChanged */
        guest_call(ctx, PSO3_UI_CloseWindow4194);                                        /* UI_CloseWindow4194 */
        guest_call(ctx, PSO3_Window_BeginClose_Thunk4);                                        /* Window_BeginClose_Thunk4 */
        static const u32 objs[3] = { M_OBJ90, M_OBJ7C, M_OBJ70 };
        for (int k = 0; k < 3; k++) {
            const u32 obj = g_u32(ctx, self + objs[k]);
            ctx->gpr[3] = obj;
            if (obj != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);                           /* MarkForDelete */
                g_w32(ctx, self + objs[k], 0);
            }
        }
        const u32 hide = g_u32(ctx, self + M_SEL_HIDE);
        ctx->gpr[3] = hide;
        if (hide != 0) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, hide);                   /* UIObj_HideAndSnapPos */
        guest_call(ctx, PSO3_TWindow_RuleDetail_Open, self);                                  /* TWindow_RuleDetail_Open */
        g_w32(ctx, SMALL_DATA(-0x4254), 0);
    }
    const u32 win = g_u32(ctx, self + M_WIN);
    ctx->gpr[3] = win;
    if (win == 0) {
        guest_call(ctx, PSO3_TCCEntryCounter_SendLocalPlayerFF);                                        /* TCCEntryCounter_SendLocalPlayerFF */
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, win) != 0) {                     /* TWindowBase_GetFlag2 */
        const u32 entry = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + M_WIN));   /* Window_GetCurrentEntry */
        if ((s32)entry < 4) {
            g_w32(ctx, self + M_VALUE, g_u32(ctx, self + M_ARG94));
            g_w32(ctx, self + M_KIND, 0);
            g_w32(ctx, self + M_CHOICE, entry);
            if ((s32)g_u32(ctx, self + M_ARG98) > 0) {
                guest_call(ctx, PSO3_TWindowMenu_StartClose, g_u32(ctx, self + M_WIN));      /* TWindowMenu_StartClose */
                guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 5);                       /* SetState */
            } else {
                guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 6);
            }
            const u32 hide = g_u32(ctx, self + M_SEL_HIDE);
            ctx->gpr[3] = hide;
            if (hide != 0) guest_call(ctx, PSO3_Vec3_Copy_ThunkAA, hide, G_CARDENTRY_VEC2_396_160);  /* Vec3_Copy_ThunkAA; lis -0x7fbe; addi -0x1d88 */
        } else if (entry == 4 || entry == 5) {
            g_w32(ctx, self + M_VALUE, g_u32(ctx, self + (entry == 4 ? M_ARGA0 : M_ARGA4)));
            g_w32(ctx, self + M_KIND, entry == 4 ? 1 : 2);
            guest_call(ctx, PSO3_TWindowMenu_StartClose, g_u32(ctx, self + M_WIN));
            const u32 hide = g_u32(ctx, self + M_SEL_HIDE);
            ctx->gpr[3] = hide;
            if (hide != 0) guest_call(ctx, PSO3_Vec3_Copy_ThunkAA, hide, G_CARDENTRY_VEC2_171_160);  /* lis -0x7fbe; addi -0x1d80 */
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 5);
        } else {
            guest_call(ctx, PSO3_TCardEntryMenu_SendDeckSelection, self, 4, 0, 0, 0);                  /* TCardEntryMenu_SendDeckSelection */
        }
        const u32 hide = g_u32(ctx, self + M_SEL_HIDE);
        ctx->gpr[3] = hide;
        if (hide != 0) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, hide);
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, self + M_WIN)) != 0) {   /* TWindowBase_GetFlag4 */
        guest_call(ctx, PSO3_TCardEntryMenu_SendDeckSelection, self, 2, 0, 0, 0);
        const u32 hide = g_u32(ctx, self + M_SEL_HIDE);
        ctx->gpr[3] = hide;
        if (hide != 0) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, hide);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80292D1C PSO3_Object_TestHighBit (12 instructions). r3 = high bit of (-x & ~x) for x = Object_GetC4(self[0x20]). */
void port_Object_TestHighBit(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const u32 x = guest_call(ctx, PSO3_Object_GetC4, g_u32(ctx, self + 0x20));
    ctx->gpr[0] = (0u - x) & ~x;
    ctx->gpr[3] = ctx->gpr[0] >> 31;
    port_frame_leave(ctx, 0x10);
}

/** 80294CA4 PSO3_Table_GetEntryByIndex (19 instructions). Returns table[index] (pointer array at self+0xC) when
 *  Table_IsIndexValid(self, index) is true, otherwise 0. r3 = self, r4 = index. */
void port_Table_GetEntryByIndex(CPUState* ctx) {
    enum { TABLE_ENTRIES = 0x0C };
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = index;
    if (guest_call(ctx, PSO3_Table_IsIndexValid, self, index) != 0)
        ctx->gpr[3] = g_u32(ctx, g_u32(ctx, self + TABLE_ENTRIES) + (index << 2));
    else
        ctx->gpr[3] = 0;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029C99C PSO3_TCCRuleSelectMenu_StateRuleList (196 instructions). Rule-list state of the rule-select menu: on entry it resets
 *  the window objects; each frame it shows the description of the highlighted rule, echoes the cursor to the remote side
 *  (card battle), and reacts to confirm / cancel by switching the menu state. */
static void h112_g4_8029C99C_body(CPUState* ctx, const u32 self) {
    enum { RL_VTABLE = 0x18, RL_LIST_WIN = 0x60, RL_CLOSE_WIN = 0x64, RL_TEXT_WIN = 0x68, RL_OBJ = 0x6C, RL_PAGE_BASE = 0x2E0,
           RL_SELECTED = 0x2E4, RL_MODE = 0x384, RL_INPUT_FLAGS = 0x3AC, RL_RULE_COUNT = 0xD, RL_MODE_CARD_BATTLE = 1,
           RL_INPUT_CONFIRM = 8 };
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self)) {
        u32 w = g_u32(ctx, self + RL_CLOSE_WIN);
        if (w) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + RL_CLOSE_WIN, 0); }
        w = g_u32(ctx, self + RL_OBJ);
        if (w) { guest_call(ctx, PSO3_UIObject_DeleteWrap, w); g_w32(ctx, self + RL_OBJ, 0); }
        w = g_u32(ctx, self + RL_LIST_WIN);
        if (w) {
            guest_call(ctx, PSO3_Object_Clear74Bits567C, w);
            guest_call(ctx, PSO3_TWindowMainMenu_Menu_ClearFlag4, g_u32(ctx, self + RL_LIST_WIN));
            guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, g_u32(ctx, self + RL_LIST_WIN));
            if (g_s32(ctx, self + RL_MODE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide) != 0)
                guest_call(ctx, PSO3_TWindowBase_SetFlag40, g_u32(ctx, self + RL_LIST_WIN));
        }
    }
    const u32 win = g_u32(ctx, self + RL_LIST_WIN);
    if (win == 0) {
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 0xA);
        return;
    }
    ctx->gpr[3] = win;
    if ((s8)g_u8(ctx, G_RULELIST_FIRST_CURSOR_INIT_FLAG) == 0) {                      /* remember the first cursor entry in -0x4200(r13) */
        const u32 first = guest_call(ctx, PSO3_Window_GetCurrentEntry, win);
        g_w32(ctx, G_RULELIST_LAST_CURSOR_ENTRY, first);
        g_w8(ctx, G_RULELIST_FIRST_CURSOR_INIT_FLAG, 1);
    }
    const u32 cur = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + RL_LIST_WIN));
    ctx->gpr[30] = cur;
    if (g_u32(ctx, self + RL_TEXT_WIN) != 0 && g_s32(ctx, G_RULELIST_LAST_CURSOR_ENTRY) != (s32)cur) {          /* cursor moved: show the rule text */
        u32 index;
        if ((s32)cur < RL_RULE_COUNT) index = guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampRuleIndex, self, cur);
        else index = (cur + RL_RULE_COUNT) - g_u32(ctx, self + RL_PAGE_BASE);
        const u32 rule = g_u32(ctx, G_RULEMENU_TEXT_IDS /* lis -0x7fbe; addi -0x1548 */ + (index << 2));
        const u32 text = guest_call(ctx, PSO3_RuleText_Get, rule);
        guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + RL_TEXT_WIN), text, 0x80);
    }
    g_w32(ctx, G_RULELIST_LAST_CURSOR_ENTRY, cur);
    if (g_s32(ctx, self + RL_MODE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC) != 0) {
        const u32 e = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + RL_LIST_WIN));
        guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 0, (u32)(s32)(s16)e);
    }
    if (g_s32(ctx, self + RL_MODE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide) != 0) {
        const u32 method = g_u32(ctx, g_u32(ctx, self + RL_VTABLE) + 0x1C);                     /* vtable slot 7 */
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self, g_u32(ctx, self + RL_LIST_WIN));
    }
    if (g_u32(ctx, self + RL_INPUT_FLAGS) & RL_INPUT_CONFIRM) {                            /* confirm pressed outside the list: jump to the last entry */
        if (g_s32(ctx, self + RL_MODE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC) != 0)
            guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 1, RL_RULE_COUNT);
        guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, g_u32(ctx, self + RL_LIST_WIN), RL_RULE_COUNT);
        guest_call(ctx, PSO3_TWindowMenu_OnConfirm, g_u32(ctx, self + RL_LIST_WIN));
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 6);
        return;
    }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, self + RL_LIST_WIN)) != 0) {                      /* PSO3_TWindowBase_GetFlag2: confirmed */
        const s32 mode = g_s32(ctx, self + RL_MODE);
        if (mode == 0) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 0xA);
            return;
        }
        const u32 sel = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + RL_LIST_WIN));
        ctx->gpr[30] = sel;
        if (g_s32(ctx, self + RL_MODE) == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC) != 0)
            guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 1, (u32)(s32)(s16)sel);
        if ((s32)sel < RL_RULE_COUNT) {
            g_w32(ctx, self + RL_SELECTED, sel);
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 4);
        } else if ((s32)sel == 0xE) {
            g_w32(ctx, self + RL_SELECTED, sel);
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 5);
        } else if ((s32)sel == RL_RULE_COUNT) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 6);
        }
        return;
    }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, self + RL_LIST_WIN)) != 0) {                      /* PSO3_TWindowBase_GetFlag4: cancelled */
        const s32 mode = g_s32(ctx, self + RL_MODE);
        if (mode == 0) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 0xA);
            return;
        }
        if (mode == 1 && guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC) != 0)
            guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 2, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 7);
    }
}

void port_TCCRuleSelectMenu_StateRuleList(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    h112_g4_8029C99C_body(ctx, self);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802A527C PSO3_Object_DispatchByState128 (17 instructions). By obj[0x128]: 1 -> AdvancePhase3(obj),
 *  2 -> AdvancePhase4(obj), anything else does nothing. */
void port_Object_DispatchByState128(CPUState* ctx) {
    enum { OBJ_STATE = 0x128, OBJ_STATE_PHASE3 = 1, OBJ_STATE_PHASE4 = 2 };
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const s32 state = g_s32(ctx, self + OBJ_STATE);
    if (state == OBJ_STATE_PHASE4) guest_call(ctx, PSO3_Object_AdvancePhase4, self);
    else if (state == OBJ_STATE_PHASE3) guest_call(ctx, PSO3_Object_AdvancePhase3, self);
    port_frame_leave(ctx, 0x10);
}

/** 802A5618 PSO3_TCCAdAeMultiPlyConfirm_DrawChar (194 instructions). Draws the character model of player slot
 *  r5 on the multi-player confirm screen. Initialises four lazy float statics (-0x41C8/-0x41C0/-0x41B8/-0x41B0
 *  of r13), then, if the slot's object (table 0x8047FEC0) exists and its +0xFC is 3, builds a position
 *  (0x804F2598 = x,y,z floats; 0x804F25A4 = 3 words) depending on the object's state (+0x104: 3, 4, 5, 6 or other),
 *  copies it into the object (CopyPosTo) and calls TMenuCharModel_DrawCharacter. */
void port_TCCAdAeMultiPlyConfirm_DrawChar(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 P = 0x804F2598u;      /* lis -0x7fb1; addi 0x2598 : position floats */
    const u32 Q = 0x804F25A4u;      /* lis -0x7fb1; stwu 0x25a4 : three words */
    const u32 BIAS = G_BIAS_8041EEA8;   /* lis -0x7fbe; addi -0x1158 : int-to-float magic double */
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 slot = ctx->gpr[5];
    ctx->gpr[29] = slot;
    if (g_s8(ctx, G_CONFIRM_DRAWCHAR_STATIC_A_INIT) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x39DC));
        g_w8(ctx, G_CONFIRM_DRAWCHAR_STATIC_A_INIT, 1);
        write_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_A, ctx->fpr[0]);
    }
    if (g_s8(ctx, G_CONFIRM_DRAWCHAR_STATIC_B_INIT) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x39D8));
        g_w8(ctx, G_CONFIRM_DRAWCHAR_STATIC_B_INIT, 1);
        write_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_B, ctx->fpr[0]);
    }
    if (g_s8(ctx, G_CONFIRM_DRAWCHAR_STATIC_C_INIT) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x39D4));
        g_w8(ctx, G_CONFIRM_DRAWCHAR_STATIC_C_INIT, 1);
        write_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_C, ctx->fpr[0]);
    }
    if (g_s8(ctx, G_CONFIRM_DRAWCHAR_STATIC_D_INIT) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x39D0));
        g_w8(ctx, G_CONFIRM_DRAWCHAR_STATIC_D_INIT, 1);
        write_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_D, ctx->fpr[0]);
    }
    ctx->gpr[30] = slot << 2;
    ctx->gpr[31] = G_STATUS_PANEL_TABLE;     /* lis -0x7fb8; addi -0x140 : table of slot objects */
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[31] + ctx->gpr[30]);
    if (ctx->gpr[3] != 0 && guest_call(ctx, PSO3_Object_CheckFcIs3, ctx->gpr[3]) != 0) {     /* Object_CheckFcIs3 */
        ctx->gpr[3] = g_u32(ctx, ctx->gpr[31] + ctx->gpr[30]);
        const s32 state = (s32)guest_call(ctx, PSO3_Object_Get104, ctx->gpr[3]);          /* Object_Get104 */
        const u32 r6 = slot ^ 0x80000000u;
        if (state == 3) {
            set_fpr(ctx, 2, g_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_A));
            g_w32(ctx, Q, 0);
            set_fpr(ctx, 1, g_f32(ctx, G_MENUCHAR_INIT_F1));
            write_f32(ctx, P, ctx->fpr[2]);
            set_fpr(ctx, 0, g_f32(ctx, G_MENUCHAR_INIT_F2));
            write_f32(ctx, P + 4, ctx->fpr[1]);
            write_f32(ctx, P + 8, ctx->fpr[0]);
            g_w32(ctx, Q + 4, 0);
            g_w32(ctx, Q + 8, 0);
        } else if (state == 4) {
            g_w32(ctx, sp + 0x14, r6);
            set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x39C0));
            g_w32(ctx, sp + 0x10, 0x43300000u);
            ctx->fpr[6] = read_f64(ctx, BIAS);
            ctx->fpr[0] = read_f64(ctx, sp + 0x10);
            set_fpr(ctx, 4, g_f32(ctx, G_MENUCHAR_INIT_F1));
            set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[6]));
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x39C4));
            g_w32(ctx, Q, 0);
            set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - 0x39C8));
            h112_g5_fma(ctx, 0, 2, 1, 0, 1, 1);                                    /* fnmsubs f0,f2,f1,f0 */
            set_fpr(ctx, 1, g_f32(ctx, G_MENUCHAR_INIT_F2));
            g_w32(ctx, sp + 0xC, r6);
            set_fpr(ctx, 7, g_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_B));
            set_fpr(ctx, 0, (float)(ctx->fpr[3] * ctx->fpr[0]));
            g_w32(ctx, sp + 8, 0x43300000u);
            set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - 0x39CC));
            ctx->fpr[5] = read_f64(ctx, sp + 8);
            set_fpr(ctx, 2, g_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_A));
            h112_g5_fctiwz_store(ctx, sp + 0x18);                                  /* fctiwz f0; stfd f0,0x18(sp) */
            set_fpr(ctx, 5, (float)(ctx->fpr[5] - ctx->fpr[6]));
            write_f32(ctx, P + 4, ctx->fpr[4]);
            h112_g5_fma(ctx, 2, 3, 7, 2, 1, 1);                                    /* fnmsubs f2,f3,f7,f2 */
            h112_g5_fma(ctx, 0, 7, 5, 2, 0, 0);                                    /* fmadds f0,f7,f5,f2 */
            const u32 word = g_u32(ctx, sp + 0x1C);
            write_f32(ctx, P + 8, ctx->fpr[1]);
            write_f32(ctx, P, ctx->fpr[0]);
            g_w32(ctx, Q + 4, word);
            g_w32(ctx, Q + 8, 0);
        } else if (state == 5) {
            g_w32(ctx, sp + 0x14, r6);
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x39BC));
            g_w32(ctx, sp + 0x10, 0x43300000u);
            ctx->fpr[5] = read_f64(ctx, BIAS);
            ctx->fpr[0] = read_f64(ctx, sp + 0x10);
            set_fpr(ctx, 4, g_f32(ctx, G_MENUCHAR_INIT_F1));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[5]));
            set_fpr(ctx, 3, g_f32(ctx, G_MENUCHAR_INIT_F2));
            g_w32(ctx, Q, 0);
            set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x39C8));
            h112_g5_fma(ctx, 0, 1, 0, 1, 1, 1);                                    /* fnmsubs f0,f1,f0,f1 */
            g_w32(ctx, sp + 0x1C, r6);
            set_fpr(ctx, 6, g_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_C));
            g_w32(ctx, sp + 0x18, 0x43300000u);
            set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
            set_fpr(ctx, 1, g_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_A));
            ctx->fpr[2] = read_f64(ctx, sp + 0x18);
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[6]));
            write_f32(ctx, P + 4, ctx->fpr[4]);
            h112_g5_fctiwz_store(ctx, sp + 8);                                     /* fctiwz f0; stfd f0,8(sp) */
            set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[5]));
            write_f32(ctx, P + 8, ctx->fpr[3]);
            h112_g5_fma(ctx, 0, 6, 2, 1, 0, 0);                                    /* fmadds f0,f6,f2,f1 */
            const u32 word = g_u32(ctx, sp + 0xC);
            g_w32(ctx, Q + 8, 0);
            write_f32(ctx, P, ctx->fpr[0]);
            g_w32(ctx, Q + 4, word);
        } else if (state == 6) {
            g_w32(ctx, sp + 0x14, r6);
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x39BC));
            g_w32(ctx, sp + 0x10, 0x43300000u);
            ctx->fpr[6] = read_f64(ctx, BIAS);
            ctx->fpr[0] = read_f64(ctx, sp + 0x10);
            set_fpr(ctx, 4, g_f32(ctx, G_MENUCHAR_INIT_F1));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[6]));
            set_fpr(ctx, 3, g_f32(ctx, G_MENUCHAR_INIT_F2));
            g_w32(ctx, Q, 0);
            set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x39C8));
            h112_g5_fma(ctx, 0, 1, 0, 1, 1, 1);                                    /* fnmsubs f0,f1,f0,f1 */
            g_w32(ctx, sp + 0x1C, r6);
            set_fpr(ctx, 7, g_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_D));
            g_w32(ctx, sp + 0x18, 0x43300000u);
            set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
            set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x39B8));
            set_fpr(ctx, 1, g_f32(ctx, G_CONFIRM_DRAWCHAR_STATIC_F32_A));
            ctx->fpr[5] = read_f64(ctx, sp + 0x18);
            h112_g5_fctiwz_store(ctx, sp + 8);                                     /* fctiwz f0; stfd f0,8(sp) */
            write_f32(ctx, P + 4, ctx->fpr[4]);
            set_fpr(ctx, 4, (float)(ctx->fpr[5] - ctx->fpr[6]));
            h112_g5_fma(ctx, 1, 2, 7, 1, 1, 1);                                    /* fnmsubs f1,f2,f7,f1 */
            write_f32(ctx, P + 8, ctx->fpr[3]);
            h112_g5_fma(ctx, 0, 7, 4, 1, 0, 0);                                    /* fmadds f0,f7,f4,f1 */
            const u32 word = g_u32(ctx, sp + 0xC);
            g_w32(ctx, Q + 8, 0);
            write_f32(ctx, P, ctx->fpr[0]);
            g_w32(ctx, Q + 4, word);
        }
        guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, g_u32(ctx, ctx->gpr[31] + ctx->gpr[30]), P);  /* TObjFieldBase_CopyPosTo */
        guest_call(ctx, PSO3_TMenuCharModel_DrawCharacter, g_u32(ctx, ctx->gpr[31] + ctx->gpr[30]),
                   G_MENUCHAR_DRAW_PARAMS /* lis -0x7fb8; addi -0x130 */, g_u8(ctx, G_MENUCHAR_DRAW_FLAG));   /* DrawCharacter */
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 802A5920 PSO3_TMenuCharModel_DrawAtCopiedPos (36 instructions). Draws the menu character model in slot r5 of the model table
 *  at 0x8047FEC0 when it exists and its +0xFC field is 3: copies its position from the table's vector at +0x9C and draws it. */
void port_TMenuCharModel_DrawAtCopiedPos(CPUState* ctx) {
    enum { CM_DRAW_ARG = 0x10, CM_COPIED_POS = 0x9C };   /* offsets in the model table at 0x8047FEC0 */
    const u32 index = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x20);
    const u32 table = G_STATUS_PANEL_TABLE /* lis -0x7fb8; addi -0x140 */;
    ctx->gpr[30] = table;
    if ((s8)g_u8(ctx, G_MENUCHAR_COPIEDPOS_INIT_FLAG) == 0) {                      /* one-time init of the position vector's Y/Z */
        const float f1 = g_f32(ctx, G_MENUCHAR_INIT_F1), f0 = g_f32(ctx, G_MENUCHAR_INIT_F2);
        ctx->gpr[3] = table + CM_COPIED_POS;
        write_f32(ctx, table + CM_COPIED_POS + 4, f1);
        write_f32(ctx, table + CM_COPIED_POS + 8, f0);
        g_w8(ctx, G_MENUCHAR_COPIEDPOS_INIT_FLAG, 1);
        set_fpr(ctx, 1, f1);
        set_fpr(ctx, 0, f0);
    }
    ctx->gpr[31] = index << 2;
    ctx->gpr[29] = table;
    const u32 slot_addr = table + (index << 2);
    const u32 model = g_u32(ctx, slot_addr);
    ctx->gpr[3] = model;
    if (model != 0 && guest_call(ctx, PSO3_Object_CheckFcIs3, model) != 0) {
        guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, g_u32(ctx, slot_addr), table + CM_COPIED_POS);
        guest_call(ctx, PSO3_TMenuCharModel_DrawCharacter, g_u32(ctx, slot_addr), table + CM_DRAW_ARG, g_u8(ctx, G_MENUCHAR_DRAW_FLAG));
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802A5A40 PSO3_TMenuCharModel_DrawWithStateSave (70 instructions). Draws the character model object number r5 from the
 *  table at 0x8047FEC0 (if present and in state 3) with saved Nj state. r3 = menu, r4 = slot index (record stride 0x3c at
 *  menu[4]), r5 = model index. First call initialises two position vectors at 0x8047FF20; the position used is chosen by
 *  comparing the float at (record->0x24)+4 with the constant at -0x39b4(r2). */
void port_TMenuCharModel_DrawWithStateSave(CPUState* ctx) {
    enum { CM_DRAW_ARG = 0x10, CM_POS_PAIRS = 0x60, CM_POS_STRIDE = 0x0C, MENU_RECORDS = 4, MENU_RECORD_STRIDE = 0x3C, MENU_RECORD_POS = 0x24,
           STK_NJ_STATE = 8, NJ_ATTR_SET = 0x810, NJ_ATTR_CLEAR = 0x20 };
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4], model = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 tab = G_STATUS_PANEL_TABLE; /* lis -0x7fb8; addi -0x140 */
    ctx->gpr[30] = tab;
    if ((s8)g_u8(ctx, G_MENUCHAR_DRAWSTATE_INIT_FLAG) == 0) {
        const float a = g_f32(ctx, G_MENUCHAR_INIT_F1), b = g_f32(ctx, G_MENUCHAR_INIT_F2);
        set_fpr(ctx, 0, a); set_fpr(ctx, 1, b);
        write_f32(ctx, tab + CM_POS_PAIRS + 4, a);
        write_f32(ctx, tab + CM_POS_PAIRS + 8, b);
        write_f32(ctx, tab + CM_POS_PAIRS + 0x10, a);
        write_f32(ctx, tab + CM_POS_PAIRS + 0x14, b);
        g_w8(ctx, G_MENUCHAR_DRAWSTATE_INIT_FLAG, 1);
    }
    const u32 rec = g_u32(ctx, g_u32(ctx, self + MENU_RECORDS) + slot * MENU_RECORD_STRIDE + MENU_RECORD_POS);
    const float limit = g_f32(ctx, GUEST_R2 - 0x39B4);
    const float value = g_f32(ctx, rec + 4);
    set_fpr(ctx, 0, limit); set_fpr(ctx, 1, value);
    const u32 posSel = !(value < limit) ? 1 : 0; /* fcmpo + bge: NaN also selects 1 */
    ctx->gpr[28] = posSel;
    ctx->gpr[29] = tab;
    ctx->gpr[31] = model << 2;
    const u32 obj = g_u32(ctx, tab + (model << 2));
    ctx->gpr[3] = obj;
    if (obj != 0 && guest_call(ctx, PSO3_Object_CheckFcIs3, obj) != 0) {
        guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, g_u32(ctx, tab + (model << 2)), tab + CM_POS_PAIRS + posSel * CM_POS_STRIDE);
        guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + STK_NJ_STATE);
        guest_call(ctx, PSO3_Object_DispatchByState128, g_u32(ctx, tab + (model << 2)));
        u32 attr = g_u32(ctx, G_NJ_RENDER_MODE) | NJ_ATTR_SET;
        g_w32(ctx, G_NJ_RENDER_MODE, attr);
        attr &= ~(u32)NJ_ATTR_CLEAR; /* rlwinm 0,27,25 clears bit 0x20 */
        g_w32(ctx, G_NJ_RENDER_MODE, attr);
        guest_call(ctx, PSO3_Nj_SetConstantAttr_8038D51C, 0xFF00, 0x800); /* lis 1; addi -0x100 */
        const u32 matl = guest_call(ctx, PSO3_Object_GetAt118, g_u32(ctx, tab + (model << 2)));
        guest_call(ctx, PSO3_Nj_SetConstantMaterial_8038D528, matl);
        guest_call(ctx, PSO3_TMenuCharModel_DrawCharacter, g_u32(ctx, tab + (model << 2)), tab + CM_DRAW_ARG, g_u8(ctx, G_MENUCHAR_DRAW_FLAG));
        guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + STK_NJ_STATE, 0xFFFFFFFFu);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802ACF24 PSO3_TCCAdMultiPlyChrSelect_FormatSlotLabel (26 instructions). Clears the 128-byte label buffer at 0x804F2648, formats
 *  "<text 0x17/0>" with the number (arg + 1) via sprintf, and returns the buffer address. */
void port_TCCAdMultiPlyChrSelect_FormatSlotLabel(CPUState* ctx) {
    enum { LABEL_BUFFER_SIZE = 0x80, TEXT_SLOT_LABEL = 0x17 };
    const u32 arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    const u32 buffer = 0x804F2648u /* lis -0x7fb1; addi 0x2648 */;
    ctx->gpr[31] = arg4;
    guest_call(ctx, SDK_memset, buffer, 0, LABEL_BUFFER_SIZE);
    const u32 format = guest_call(ctx, PSO3_Text_GetString_8008DBDC, TEXT_SLOT_LABEL, 0);
    ctx->cr &= ~0x02000000u;                                       /* crclr 6: no float arguments */
    guest_call(ctx, SDK_sprintf, buffer, format, arg4 + 1);
    ctx->gpr[3] = buffer;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802ACF8C PSO3_TAdChrSel_GetSlotEntry_Thunk (23 instructions). r3 = screen, r4 = index: 0 or 2 -> slot entry of
 *  screen[0x5c]; 1 -> the same entry + 4; anything else -> -1. */
void port_TAdChrSel_GetSlotEntry_Thunk(CPUState* ctx) {
    enum { CS_PLATE = 0x5C };
    const u32 self = ctx->gpr[3];
    const s32 index = (s32)ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    if (index == 1) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CS_PLATE)) + 4;
    } else if (index >= 0 && index < 3) {
        guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CS_PLATE));
    } else {
        ctx->gpr[3] = 0xFFFFFFFFu;
    }
    port_frame_leave(ctx, 0x10);
}

/** 802AF734 PSO3_TAdChrSel_HandleInput (314 instructions). Character-select screen input handler. First frees the
 *  popups/windows left from the last frame (fields +0x94, +0x90, +0x7C, +0x9C, +0x74), then: cancel (button 2) plays
 *  a sound and steps the slot selection back or leaves; otherwise it refreshes the slot preview when the selection
 *  changed and handles the confirm action (state values go to +0x20: 0x1A/0x1C duplicate request, 9 start game, 5
 *  scroll menu, 7 delete popup, 4 yes/no popup, 0x19 invalid slot). Arg r3 = screen object. */
void port_TAdChrSel_HandleInput(CPUState* ctx) {
    /* Fields of the character-select screen (self); state values stored at CS_STATE. */
    enum { CS_STATE = 0x20, CS_REQ_STATE = 0x28, CS_REQ_FLAG = 0x2C, CS_LAST_ENTRY = 0x30, CS_LAST_ROW = 0x34, CS_FIELD_3C = 0x3C,
           CS_FIELD_40 = 0x40, CS_FIELD_48 = 0x48, CS_PLATE = 0x5C, CS_PREVIEW = 0x60, CS_PARENT = 0x68, CS_FADE = 0x74, CS_SCROLL_WIN = 0x7C,
           CS_DELETE_POPUP = 0x90, CS_YESNO_POPUP = 0x94, CS_OBJ_9C = 0x9C, CS_FILE_SELECT = 0xA0,
           ST_LEAVE = 0x1B, ST_REQUEST = 0x1A, ST_REQUEST_ALT = 0x1C, ST_START_GAME = 9, ST_SCROLL_MENU = 5, ST_DELETE_POPUP = 7, ST_YESNO = 4, ST_INVALID_SLOT = 0x19,
           STK_MOD = 8, STK_DIV = 0xC };
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 pads = G_PAD_MAIN;                                /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */
    ctx->gpr[31] = self;
    h112_g1_release(ctx, self, CS_YESNO_POPUP, PSO3_UIObject_DeleteWrap);               /* DeleteWrap */
    h112_g1_release(ctx, self, CS_DELETE_POPUP, PSO3_UIObject_DeleteWrap);
    h112_g1_release(ctx, self, CS_SCROLL_WIN, PSO3_Window_Close);               /* Window_Close */
    h112_g1_release(ctx, self, CS_OBJ_9C, PSO3_UIObject_DeleteWrap);
    h112_g1_release(ctx, self, CS_FADE, PSO3_UIObject_MarkForDelete_80017B74);               /* UIObject_MarkForDelete */
    if (guest_call(ctx, PSO3_Pad_IsPressed, pads, 2)) {                 /* cancel pressed */
        guest_call(ctx, PSO3_SE_Play_80130608, 0x51426u, 0, 0, 0);         /* SE_Play */
        if ((s32)guest_call(ctx, PSO3_Pad_CountAssigned) > 0) {             /* Pad_CountAssigned */
            guest_call(ctx, PSO3_Table4_GetValidValue);                        /* Table4_GetValidValue */
            guest_call(ctx, PSO3_TableScale_DivMod4, ctx->gpr[3], sp + STK_DIV, sp + STK_MOD);   /* DivMod4 */
            guest_call(ctx, PSO3_MultiPlyChrSelect_ReleaseSlot_Thunk2);                        /* ReleaseSlot_Thunk2 */
            guest_call(ctx, PSO3_Object_Set4ec, g_u32(ctx, self + CS_PLATE), g_u32(ctx, sp + STK_DIV));   /* Object_Set4ec */
            guest_call(ctx, PSO3_Table4ac_Set2D, g_u32(ctx, self + CS_PLATE), g_u32(ctx, sp + STK_MOD));     /* Table4ac_Set2D */
        } else if (guest_call(ctx, PSO3_Global_Get4d08) == 0) {          /* Global_Get4d08 */
            g_w32(ctx, self + CS_STATE, ST_LEAVE);
        }
    } else if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CS_PARENT)) == 1) {   /* Parent_GetState */
        guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);                            /* ResetSlots */
        guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);                            /* ReleaseAllSlots */
        g_w32(ctx, self + CS_STATE, 0);
    } else {
        const u32 plate = g_u32(ctx, self + CS_PLATE);
        const u32 slotRow = guest_call(ctx, PSO3_Object_Get4ec, plate);                 /* Object_Get4ec */
        const u32 entry = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry_Thunk, self, slotRow);           /* GetSlotEntry_Thunk */
        ctx->gpr[29] = entry;
        const u32 sel = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CS_PLATE));   /* GetSlotEntry */
        int changed = g_u32(ctx, self + CS_LAST_ENTRY) != sel;
        if (!changed) changed = g_u32(ctx, self + CS_LAST_ROW) != guest_call(ctx, PSO3_Object_Get4ec, g_u32(ctx, self + CS_PLATE));
        if (changed) {
            if (g_u32(ctx, self + CS_FILE_SELECT) != 0) {
                ctx->gpr[30] = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CS_PLATE));
                const u32 row = guest_call(ctx, PSO3_Object_Get4ec, g_u32(ctx, self + CS_PLATE));
                guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_MoveCursorTo, g_u32(ctx, self + CS_FILE_SELECT), row, ctx->gpr[30]);   /* MoveCursorTo */
            }
            guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CS_PREVIEW), 1);    /* Preview_SetMode */
            g_w32(ctx, self + CS_FIELD_40, 0);
            if (guest_call(ctx, PSO3_SaveSlot_GetCharInfo, entry) != 0) {              /* SaveSlot_GetCharInfo */
                guest_call(ctx, PSO3_SaveSlot_SelectAndCopy, entry);                     /* SaveSlot_SelectAndCopy */
                guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CS_PREVIEW), 2);
                ctx->gpr[3] = g_u32(ctx, self + CS_FILE_SELECT);
                if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TAdPlyStatusGC_UpdateLayoutA, ctx->gpr[3], g_u32(ctx, self + CS_FIELD_48));
                if (guest_call(ctx, PSO3_Object_TestGlobalFlag, 1) != 0 && g_u32(ctx, self + CS_FIELD_3C) != 0)
                    g_w32(ctx, self + CS_FIELD_40, 1);
            } else {
                ctx->gpr[3] = g_u32(ctx, self + CS_FILE_SELECT);
                if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_ClearNames, ctx->gpr[3]);   /* ClearNames */
            }
            g_w32(ctx, self + CS_LAST_ENTRY, guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CS_PLATE)));
            g_w32(ctx, self + CS_LAST_ROW, guest_call(ctx, PSO3_Object_Get4ec, g_u32(ctx, self + CS_PLATE)));
        }
        if (guest_call(ctx, PSO3_Object_Get4f8, g_u32(ctx, self + CS_PLATE)) != 0) {        /* Object_Get4f8: confirm mode */
            int handled = 0;
            if (guest_call(ctx, PSO3_Object_Get4ec, g_u32(ctx, self + CS_PLATE)) == 1 &&
                guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CS_PLATE)) == 3) {
                handled = 1;
                if ((s32)guest_call(ctx, PSO3_Pad_CountAssigned) > 0) {
                    g_w32(ctx, self + CS_REQ_STATE, ST_REQUEST_ALT);
                    g_w32(ctx, self + CS_STATE, ST_REQUEST);
                    g_w32(ctx, self + CS_REQ_FLAG, 1);
                    guest_call(ctx, PSO3_SE_Play_80130608, 0x51424u, 0, 0, 0);
                } else {
                    guest_call(ctx, PSO3_Object_Set4f8, g_u32(ctx, self + CS_PLATE), 0);     /* Object_Set4f8 */
                    guest_call(ctx, PSO3_SE_Play_80130608, 0x52B06u, 0, 0, 0);
                }
            }
            if (!handled) {
                guest_call(ctx, PSO3_SaveSlot_SelectAndCopy, entry);                              /* SelectAndCopy */
                if (guest_call(ctx, PSO3_Object_Get4ec, g_u32(ctx, self + CS_PLATE)) == 1) {
                    if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk3, entry) == 0) {               /* SaveSlot_IsUsed_Thunk3 */
                        guest_call(ctx, PSO3_SE_Play_80130608, 0x51424u, 0, 0, 0);
                        guest_call(ctx, PSO3_TAdChrSel_GetSlotEntryViaThunk, g_u32(ctx, self + CS_PLATE));    /* GetSlotEntryViaThunk */
                        guest_call(ctx, PSO3_Global_Copy4d70, g_u32(ctx, self + CS_PLATE));    /* Global_Copy4d70 */
                        guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_ConfirmSelection, g_u32(ctx, self + CS_PLATE), 1); /* ConfirmSelection */
                        h112_g1_release(ctx, self, CS_PARENT, PSO3_UIObject_MarkForDelete_80017B74);
                        h112_g1_release(ctx, self, CS_FILE_SELECT, PSO3_UIObject_MarkForDelete_80017B74);
                        g_w32(ctx, self + CS_STATE, ST_START_GAME);
                    } else {
                        g_w32(ctx, self + CS_SCROLL_WIN, guest_call(ctx, PSO3_Window_BuildVerticalScrollMenu, self));   /* BuildVerticalScrollMenu */
                        g_w32(ctx, self + CS_STATE, ST_SCROLL_MENU);
                    }
                } else if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk3, entry) != 0) {
                    const u32 slot = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CS_PLATE));
                    if (guest_call(ctx, PSO3_TAdChrSelASlotGC_IsSlotCharValid, g_u32(ctx, self + CS_PARENT), slot) != 0) {   /* IsSlotCharValid */
                        u32 fade = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x38);             /* Heap_Alloc */
                        if (fade != 0) fade = guest_call(ctx, PSO3_TAdFadeGC_Ctor, fade, g_u32(ctx, G_GAME_OBJ_ROOT_E), 0);   /* TAdFadeGC_Ctor */
                        g_w32(ctx, self + CS_FADE, fade);
                        const u32 clamped = guest_call(ctx, PSO3_ChrSel_ClampSelectedSlot);          /* ClampSelectedSlot */
                        const u32 popup = guest_call(ctx, PSO3_ChrSel_ConfirmDeletePopup, g_u32(ctx, self + CS_PARENT),
                                                     G_AD_CHR_SEL_POPUP_POS_A /* lis -0x7fbe; addi -0xad0 */, clamped);
                        g_w32(ctx, self + CS_DELETE_POPUP, popup);
                        g_w32(ctx, self + CS_STATE, ST_DELETE_POPUP);
                    } else {
                        guest_call(ctx, PSO3_SE_Play_80130608, 0x51424u, 0, 0, 0);
                        guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_ConfirmSelection, g_u32(ctx, self + CS_PLATE), 1);
                        g_w32(ctx, self + CS_STATE, ST_INVALID_SLOT);
                    }
                } else {
                    const u32 popup = guest_call(ctx, PSO3_Popup_CreateClampedYesNoAlt, g_u32(ctx, self + CS_PARENT),
                                                 G_AD_CHR_SEL_POPUP_POS_B /* lis -0x7fbe; addi -0xac8 */);   /* Popup_CreateClampedYesNoAlt */
                    g_w32(ctx, self + CS_YESNO_POPUP, popup);
                    g_w32(ctx, self + CS_STATE, ST_YESNO);
                }
            }
        } else {
            int request = 0;
            if (guest_call(ctx, PSO3_Object_Get530, g_u32(ctx, self + CS_PLATE)) != 0 &&          /* Object_Get530 */
                (s32)guest_call(ctx, PSO3_Pad_CountAssigned) > 0 &&
                guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, 0) != 0) {                                /* Table80466b38_IsNotMinusOne */
                request = 1;
            } else if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, 0) != 0 && (s32)guest_call(ctx, PSO3_Pad_CountAssigned) > 3) {
                request = 1;
            }
            if (request) {
                g_w32(ctx, self + CS_REQ_STATE, ST_REQUEST_ALT);
                ctx->gpr[3] = 0x1A;
                g_w32(ctx, self + CS_STATE, ST_REQUEST);
                g_w32(ctx, self + CS_REQ_FLAG, 1);
            }
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802B13A4 PSO3_TCCAdMultiPlyChrSelect_IsSelectionReady (25 instructions). Returns 1 when the +0x34 state equals 1
 *  and the counter at -0x415c(r13) is >= 0x48, or when the state equals 2; else 0. Arg: r3 = self. */
void port_TCCAdMultiPlyChrSelect_IsSelectionReady(CPUState* ctx) {
    enum { SELECT_READY_FRAMES = 0x48 };
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 ready;
    if (guest_call(ctx, PSO3_Field34_Equals, self, 1) != 0 && g_s32(ctx, G_MULTIPLY_FILE_SELECT_READY_FRAMES) >= SELECT_READY_FRAMES) ready = 1;
    else ready = guest_call(ctx, PSO3_Field34_Equals, self, 2) != 0 ? 1 : 0;
    ctx->gpr[3] = ready;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B16C0 PSO3_TCCAdAeMultiPlyFileSelect_RefreshSlotTexts (116 instructions). For file-select states 1 and 2: rebuilds the 7
 *  slot name/info strings (+0x7C, 0x44 bytes apart) from the save slots and hands them to the layout elements; when the
 *  parent scene is not in a valid state it clears the names instead. */
void port_TCCAdAeMultiPlyFileSelect_RefreshSlotTexts(CPUState* ctx) {
    /* Menu fields (self), per-slot text entries (0x44 bytes each, 7 slots) and layout records (8 bytes each). */
    enum { FS_STATE = 0x34, FS_LAYOUT_OBJ = 0x6C, FS_ENTRIES = 0x7C, FS_ENTRIES_SIZE = 0x1DC, FS_SLOT_COUNT = 7, FS_ENTRY_STRIDE = 0x44, FS_LAYOUT_STRIDE = 8,
           FSE_NAME = 0, FSE_INFO = 0x14, FSE_HAS_INFO = 0x40, FS_NAME_LEN = 0x13, FS_INFO_LEN = 0x28, FS_ELEM_OFFSET = 0x1C, FS_LAYOUT_VARIANT_STRIDE = 0x38,
           TEXT_RATING_LABEL_GROUP = 0x26 };
    const u32 self = ctx->gpr[3];
    u32 saved[9];
    for (int i = 0; i < 9; i++) saved[i] = ctx->gpr[23 + i];       /* stmw r23 */
    (void)port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
    u32 valid = 0;                                                 /* r31 */
    const u32 scene = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene);
    if (scene != 0 && guest_call(ctx, PSO3_Object_CheckStateRange2, scene) != 0) valid = 1;
    ctx->gpr[31] = valid;
    const s32 state = g_s32(ctx, self + FS_STATE);
    if (state == 1 || state == 2) {
        const u32 variant = state != 1;                            /* r26: subfic/addic/subfe = (1 - state) != 0 */
        guest_call(ctx, SDK_memset, self + FS_ENTRIES, 0, FS_ENTRIES_SIZE);
        const u32 layout = 0x8041F5A0u /* lis -0x7fbe; addi -0xa60 */ + variant * FS_LAYOUT_VARIANT_STRIDE;   /* r25 */
        ctx->gpr[25] = layout;
        u32 entry_off = 0;                                         /* r27: 0x44 per slot */
        u32 layout_off = 0;                                        /* r28: 8 per slot */
        for (u32 slot = 0; (s32)slot < FS_SLOT_COUNT; slot++) {                /* r30 */
            ctx->gpr[30] = slot;
            ctx->gpr[28] = layout_off;
            ctx->gpr[27] = entry_off;
            const u32 info = guest_call(ctx, PSO3_SaveSlot_GetCharInfo, slot);
            ctx->gpr[26] = info;
            u32 rating = 0;                                        /* r23 */
            ctx->gpr[23] = 0;
            const u32 used = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk5, slot);
            if (used != 0) {
                const u32 p = guest_call(ctx, PSO3_Object_GetAt1390, used);
                if (p != 0) {
                    rating = guest_call(ctx, PSO3_LossRating_GetDisplay, p);
                    ctx->gpr[23] = rating;
                }
            }
            const u32 entry = self + entry_off;                    /* r24 */
            ctx->gpr[24] = entry;
            if (info != 0 && valid != 0) {
                guest_call(ctx, SDK_strncpy, entry + FS_ENTRIES + FSE_NAME, g_u32(ctx, info), FS_NAME_LEN);        /* strncpy: name */
                const u32 label = guest_call(ctx, PSO3_Text_GetString_8008DBDC, TEXT_RATING_LABEL_GROUP, 4);
                ctx->cr &= ~0x02000000u;                                                       /* crclr 6 */
                guest_call(ctx, SDK_snprintf, entry + FS_ENTRIES + FSE_INFO, FS_INFO_LEN, G_STR_PCT_S_PCT_4D /* lis -0x7fbe; addi -0x8bc */, label, rating + 1);
                g_w32(ctx, entry + FS_ENTRIES + FSE_HAS_INFO, 1);
            } else {
                const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0xE, 0x1C);
                guest_call(ctx, SDK_strncpy, entry + FS_ENTRIES + FSE_NAME, text, FS_NAME_LEN);
                guest_call(ctx, SDK_strncpy, entry + FS_ENTRIES + FSE_INFO, GUEST_R2 - 0x3900u, FS_INFO_LEN);
                g_w32(ctx, entry + FS_ENTRIES + FSE_HAS_INFO, 0);
            }
            const u32 rec = layout + layout_off;                   /* r26 */
            ctx->gpr[26] = rec;
            u32 elem = g_u32(ctx, self + FS_LAYOUT_OBJ);
            if (elem != 0) elem += FS_ELEM_OFFSET;
            ctx->gpr[3] = elem;
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, g_u32(ctx, rec), entry + FS_ENTRIES + FSE_NAME);
            if (g_s32(ctx, entry + FS_ENTRIES + FSE_HAS_INFO) != 0) {
                elem = g_u32(ctx, self + FS_LAYOUT_OBJ);
                if (elem != 0) elem += FS_ELEM_OFFSET;
                ctx->gpr[3] = elem;
                guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, g_u32(ctx, rec + 4), entry + FS_ENTRIES + FSE_INFO);
            }
            entry_off += FS_ENTRY_STRIDE;
            layout_off += FS_LAYOUT_STRIDE;
        }
        if (valid == 0) guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_ClearNames, self);
    }
    for (int i = 0; i < 9; i++) ctx->gpr[23 + i] = saved[i];
    port_frame_leave(ctx, 0x30);
}

/** 802B2584 PSO3_TCCAdAeMultiPlyFileSelect_State1_Update (38 instructions). State 1 of the multiplayer file-select
 *  menu: on entry resets the frame counter (-0x415c(r13)) and builds the layout; goes to state 2 when a layer is
 *  missing or when the card object at +0x64 has flag 0x80 set. Arg: r3 = self. */
void port_TCCAdAeMultiPlyFileSelect_State1_Update(CPUState* ctx) {
    enum { FS_CARD_OBJ = 0x64, CARDOBJ_FLAGS = 0x1C, FS_STATE_RUNNING = 2 };   /* card object at +0x64, its flags word at +0x1C */
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {                           /* IsStateJustChanged */
        g_w32(ctx, G_MULTIPLY_FILE_SELECT_READY_FRAMES, 0);
        guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_BuildLayout_Narrow, self);                                  /* BuildLayout_Narrow */
    }
    if (guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_AreLayersMissing, self) != 0) {                           /* AreLayersMissing */
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, FS_STATE_RUNNING);                               /* SetState */
    } else {
        const u32 counter = g_u32(ctx, G_MULTIPLY_FILE_SELECT_READY_FRAMES);
        g_w32(ctx, G_MULTIPLY_FILE_SELECT_READY_FRAMES, counter + 1);
        guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_RefreshSlotTexts, self, counter);                         /* RefreshSlotTexts (r4 = old counter) */
        if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + FS_CARD_OBJ) + CARDOBJ_FLAGS) != 0)   /* CardObjFlags_Test80 */
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, FS_STATE_RUNNING);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B261C PSO3_TCCAdAeMultiPlyFileSelect_UpdateStates (34 instructions). r3 = menu: if self[0x60] is 0 set menu state
 *  3 first; then by state self[0x34]: 1 -> State1_Update, 2 -> State2_Update, 3 -> RequestClose, others nothing. */
void port_TCCAdAeMultiPlyFileSelect_UpdateStates(CPUState* ctx) {
    enum { FS_STATE = 0x34, FS_LAYER = 0x60 };
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + FS_LAYER) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
    switch ((s32)g_u32(ctx, self + FS_STATE)) {
    case 1: guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_State1_Update, self); break;
    case 2: guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_State2_Update, self); break;
    case 3: guest_call(ctx, PSO3_TCCMenuSeqBase_RequestClose, self); break;
    default: break;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C5AC8 PSO3_RuleMenu_FindPlayerById (33 instructions). When the rule-select menu's deck check is enabled,
 *  returns the index (0..3) of the first of four 0x8C-byte entries at 0x804F2FE8 whose byte +0x66 is non-zero
 *  and whose word +0x58 equals the id in r3; -1 if none or the check is disabled. */
void port_RuleMenu_FindPlayerById(CPUState* ctx) {
    enum { RM_PLAYER_COUNT = 4, RM_ENTRY_STRIDE = 0x8C, RME_PLAYER_ID = 0x58, RME_ACTIVE = 0x66 };
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    const u32 id = ctx->gpr[3];
    ctx->gpr[31] = id;
    if (guest_call(ctx, PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled, id) == 0) {                              /* TCCRuleSelectMenu_IsDeckCheckEnabled */
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        const u32 base = G_RESULT_TABLE;                                         /* lis -0x7fb1; addi 0x2fe8 */
        ctx->gpr[3] = 0xFFFFFFFFu;
        for (u32 i = 0; i < RM_PLAYER_COUNT; i++) {
            const u32 entry = base + i * RM_ENTRY_STRIDE;
            if (g_s8(ctx, entry + RME_ACTIVE) != 0 && (s32)id == g_s32(ctx, entry + RME_PLAYER_ID)) { ctx->gpr[3] = i; break; }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CDB38 PSO3_TCardFigureFx_Update (207 instructions). Per-frame update of a card-figure effect: while the frame
 *  counter (+0x2c) is inside [+0x24, +0x28) it positions the effect (interpolating between two vectors at +0x3c..
 *  and +0x48.. by the fraction t = (cur - start) / (end - start)), draws the motion shadow / computes the bone
 *  point, creates or moves the particle controller (+0x1c) and sets its flags; outside the range it destroys the
 *  controller. Then advances the counter by +0x38 and marks itself deleted at the end. Arg: r3 = self.
 *  Host-side effects: Nj matrix stack push/pop, particle objects. Needs the figure's +0x20 owner to have flag word
 *  +0x100 set (else does nothing). */
void port_TCardFigureFx_Update(CPUState* ctx) {
    enum { FX_PARTICLE = 0x1C, FX_OWNER = 0x20, FX_START = 0x24, FX_END = 0x28, FX_CUR = 0x2C, FX_PARAM = 0x30,
           FX_BONE = 0x34, FX_STEP = 0x38, FX_OFFSET_A = 0x3C, FX_OFFSET_B = 0x48, OBJ_VTABLE = 0x18 };
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_f31 = ctx->fpr[31];
    const double saved_ps30 = (float)ctx->ps1[30], saved_ps31 = (float)ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TCFigureHumor_GetFlags100, g_u32(ctx, self + FX_OWNER)) == 0) goto finish;   /* TCFigureHumor_GetFlags100 */
    {
        const s32 cur = g_s32(ctx, self + FX_CUR);
        if (cur >= g_s32(ctx, self + FX_START) && cur < g_s32(ctx, self + FX_END)) {
            u32 frame = 0;                                                   /* r30: motion frame counter or 0 */
            ctx->gpr[30] = 0;
            u32 slot = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, g_u32(ctx, self + FX_OWNER), 0xFFFFFFFFu);    /* GetCardSlotObj(owner, -1) */
            u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slot);                    /* CardSlot_GetSubD8 */
            if (guest_call(ctx, PSO3_Motion_IsFrameInClip_802CF610, (u32)g_s16(ctx, sub + 6)) != 0) {   /* Motion_IsFrameInClip */
                slot = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, g_u32(ctx, self + FX_OWNER), 0xFFFFFFFFu);
                sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slot);
                if (guest_call(ctx, PSO3_Motion_IsFrameInClip_Thunk_802CF5C4, (u32)g_s16(ctx, sub + 6)) == 0) goto finish;   /* _Thunk */
                frame = guest_call(ctx, PSO3_CineFigure_GetMotionFrameCounter_802CF498);                        /* CineFigure_GetMotionFrameCounter */
                ctx->gpr[30] = frame;
            }
            /* t = (cur - start) / (end - start), u = 1 - t, through the 0x43300000 magic double */
            const u32 start = g_u32(ctx, self + FX_START);
            const u32 num = g_u32(ctx, self + FX_CUR) - start;
            const u32 den = g_u32(ctx, self + FX_END) - start;
            const u32 bias_addr = G_BIAS_80422708;                               /* lis -0x7fbe; lfd 0x2708 */
            set_fpr(ctx, 3, read_f64(ctx, bias_addr));
            g_w32(ctx, sp + 0x38, 0x43300000u);
            g_w32(ctx, sp + 0x3C, num ^ 0x80000000u);
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3554));   /* f32 1.0 */
            set_fpr(ctx, 2, read_f64(ctx, sp + 0x38));
            g_w32(ctx, sp + 0x40, 0x43300000u);
            g_w32(ctx, sp + 0x44, den ^ 0x80000000u);
            set_fpr(ctx, 1, read_f64(ctx, sp + 0x40));
            set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[3]));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[3]));
            set_fpr(ctx, 31, (float)(ctx->fpr[2] / ctx->fpr[1]));              /* f31 = t */
            set_fpr(ctx, 30, (float)(ctx->fpr[0] - ctx->fpr[31]));             /* f30 = 1 - t */
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                    /* Nj_PushMatrix */
            guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);                                 /* Nj_UnitMatrix(0) */
            guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, g_u32(ctx, self + FX_OWNER), sp + 0x2C, sp + 0x20);   /* GetPosAndRot(owner, &pos, &rot) */
            if (frame != 0) {
                guest_call(ctx, PSO3_Nj_MultiMatrix_80387DB4, 0, frame);                      /* Nj_MultiMatrix(0, frame) */
                const u32 nested = guest_call(ctx, PSO3_Object_GetNested14_802CF560);             /* Object_GetNested14 */
                guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, nested);                     /* Nj_RotateY(0, nested) */
            } else {
                guest_call(ctx, PSO3_Nj_Translate_80388288, sp + 0x2C);                     /* Nj_Translate(&pos) */
                guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, sp + 0x24));      /* Nj_RotateY(0, rot) */
            }
            /* offset(k) = a[k] * (1 - t) + b[k] * t, a at +0x3c, b at +0x48 */
            for (u32 k = 0; k < 3; k++) {
                set_fpr(ctx, 0, g_f32(ctx, self + FX_OFFSET_A + 4 * k));
                set_fpr(ctx, 1, g_f32(ctx, self + FX_OFFSET_B + 4 * k));
                set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[30]));
                fmadds_to_fpr(ctx, 0, 1, 31, 0);
                write_f32(ctx, sp + 0x14 + 4 * k, ctx->fpr[0]);
            }
            guest_call(ctx, PSO3_Nj_Translate_80388288, sp + 0x14);                         /* Nj_Translate(&offset) */
            const u32 src = 0x804226ECu;                                     /* lis -0x7fbe; addi 0x26ec */
            const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
            g_w32(ctx, sp + 8, w0);
            g_w32(ctx, sp + 0xC, w1);
            g_w32(ctx, sp + 0x10, w2);
            if ((s32)g_u32(ctx, self + FX_BONE) >= 0) {
                guest_call(ctx, PSO3_TObjMotion_GetF_C0, g_u32(ctx, self + FX_OWNER));   /* TObjMotion_GetF_C0 (sets f1) */
                guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionShadow, g_u32(ctx, self + FX_OWNER));   /* DrawMotionShadow */
                guest_call(ctx, PSO3_TCFigure_CalcBonePoint, g_u32(ctx, self + FX_OWNER), g_u32(ctx, self + FX_BONE), sp + 8, 0);   /* CalcBonePoint */
            } else {
                guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + 8, sp + 8);             /* Nj_CalcPoint(0, &p, &p) */
            }
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                    /* Nj_PopMatrix */
            if (g_u32(ctx, self + FX_PARTICLE) == 0) {
                if (g_s32(ctx, self + FX_END) - g_s32(ctx, self + FX_START) == 1) {
                    guest_call(ctx, PSO3_ParticleCtrl_NewFromTables, sp + 8, sp + 0x20, g_u32(ctx, self + FX_PARAM), 0);   /* ParticleCtrl_NewFromTables */
                    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);                      /* MarkForDelete(self) */
                    goto finish;
                }
                const u32 particle = guest_call(ctx, PSO3_ParticleCtrl_Create, sp + 8, sp + 0x20, g_u32(ctx, self + FX_PARAM), 0);   /* ParticleCtrl_Create */
                g_w32(ctx, self + FX_PARTICLE, particle);
                const u32 p = g_u32(ctx, self + FX_PARTICLE);
                ctx->gpr[3] = p;
                if (p != 0) guest_call(ctx, PSO3_TObject_SetParent, p, self);           /* TObject_SetParent */
            }
            {
                const u32 p = g_u32(ctx, self + FX_PARTICLE);
                ctx->gpr[3] = p;
                if (p != 0) guest_call(ctx, PSO3_TObj_SetPos70, p, sp + 8);         /* TObj_SetPos70 */
            }
            if (g_s32(ctx, self + FX_STEP) == 0 && g_u32(ctx, self + FX_PARTICLE) != 0) {
                const u32 owner = guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960, g_u32(ctx, self + FX_OWNER));   /* GetOwnerCardData */
                const u32 sub20 = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, owner);       /* Obj_GetSub20 */
                if (guest_call(ctx, PSO3_ActionPool_CheckFirstState, sub20) != 0)                /* ActionPool_CheckFirstState */
                    guest_call(ctx, PSO3_Flags2C_Set1, g_u32(ctx, self + FX_PARTICLE));    /* Flags2C_Set1 */
                else
                    guest_call(ctx, PSO3_TObjFlags2C_Clear1, g_u32(ctx, self + FX_PARTICLE));    /* TObjFlags2C_Clear1 */
            }
        } else {
            const u32 p = g_u32(ctx, self + FX_PARTICLE);
            ctx->gpr[3] = p;
            if (p != 0) {                                                    /* destroy the controller: vtable slot 2 (+8), arg 1 */
                const u32 method = g_u32(ctx, g_u32(ctx, p + OBJ_VTABLE) + 8);
                ctx->gpr[12] = method;
                ctx->ctr = method;
                guest_call(ctx, method, p, 1);
                g_w32(ctx, self + FX_PARTICLE, 0);
            }
        }
        if (g_s32(ctx, self + FX_CUR) >= g_s32(ctx, self + FX_END))
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);                              /* MarkForDelete(self) */
        const u32 now = g_u32(ctx, self + FX_CUR);
        ctx->gpr[3] = now;
        g_w32(ctx, self + FX_CUR, now + g_u32(ctx, self + FX_STEP));
    }
finish:
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = saved_ps30;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_ps31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/** 802DC0DC PSO3_SaveSlot_GetCharInfo_ThunkA (22 instructions). For slot r3 in 0..3: returns 1 when
 *  SaveSlot_GetCharInfo(slot) is non-null and its word +8 equals 1, else 0. */
void port_SaveSlot_GetCharInfo_ThunkA(CPUState* ctx) {
    enum { SAVE_SLOT_COUNT = 4, CHARINFO_STATE = 8, CHARINFO_STATE_VALID = 1 };
    port_frame_enter(ctx, 0x10);
    const s32 slot = (s32)ctx->gpr[3];
    if (slot < 0 || slot >= SAVE_SLOT_COUNT) {
        ctx->gpr[3] = 0;
    } else {
        const u32 info = guest_call(ctx, PSO3_SaveSlot_GetCharInfo, (u32)slot);
        if (info == 0) ctx->gpr[3] = 0;
        else ctx->gpr[3] = g_u32(ctx, info + CHARINFO_STATE) == CHARINFO_STATE_VALID ? 1u : 0u;
    }
    port_frame_leave(ctx, 0x10);
}

/** 802DD47C PSO3_LayoutElem_SetTextBoxed_Thunk (35 instructions). Stores r5 at self + r4 * 16 + 0x2b0, then, when
 *  the layout state (+0x34) is 1 or 2 and the object at +0x6c exists, calls LayoutElem_SetTextBoxed(obj + 0x1c,
 *  table[state == 2][r4], &stored word). Args: r3 = self, r4 = index, r5 = value. The original's `beq` after the
 *  state test uses cr0 from the null check (never equal there), so obj + 0x1c is always used. */
void port_LayoutElem_SetTextBoxed_Thunk(CPUState* ctx) {
    enum { LE_STATE = 0x34, LE_LAYOUT_OBJ = 0x6C, LE_VALUES = 0x2B0, LE_ELEM_OFFSET = 0x1C };
    const u32 self = ctx->gpr[3], index = ctx->gpr[4], value = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    const u32 slot = self + (index << 4) + LE_VALUES;
    ctx->gpr[3] = self + (index << 4);
    g_w32(ctx, slot, value);
    const u32 state = g_u32(ctx, self + LE_STATE);
    if (state == 1 || state == 2) {
        const u32 obj = g_u32(ctx, self + LE_LAYOUT_OBJ);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            const u32 second = (state != 1) ? 1 : 0;                         /* subfic/addic/subfe: state != 1 */
            const u32 text = g_u32(ctx, G_AD_PLY_PLATE_TEXT_IDS /* lis -0x7fbe; addi 0x3c70 */ + (second << 3) + (index << 2));
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, obj + LE_ELEM_OFFSET, text, slot);            /* LayoutElem_SetTextBoxed */
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802DD868 PSO3_UIObject_MarkForDeleteThunk (63 instructions). For a (r3 in 0..1, r4 in 0..3) pair whose combined
 *  index r3*4+r4 is below 7: walks the 4 entries of the 8-byte pair table at 0x804F5F58 and, for each entry whose
 *  first word is not -1 and second word equals the index, marks the UI object in the parallel table at 0x804F5F78
 *  for deletion, clears its slot and resets the pair to (-1, 0). Then, if the global object (Global_Get3da8) exists,
 *  calls ClearLayout_Thunk(obj, r3, r4). Return r3: unchanged argument on early exit. */
void port_UIObject_MarkForDeleteThunk(CPUState* ctx) {
    enum { PAIR_COUNT = 4, PAIR_STRIDE = 8, PAIR_ANY_INDEX = 7, ROW_COUNT = 2, COL_COUNT = 4 };   /* (slot, index) pairs at 0x804F5F58, objects at 0x804F5F78 */
    u32 saved[10];
    for (u32 i = 0; i < 10; i++) saved[i] = ctx->gpr[22 + i];
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    (void)port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    if ((s32)arg3 >= 0 && (s32)arg3 < ROW_COUNT && (s32)arg4 >= 0 && (s32)arg4 < COL_COUNT) {
        const u32 index = arg4 + (arg3 << 2);
        ctx->gpr[23] = index;
        if ((s32)index >= 0 && (s32)index < PAIR_ANY_INDEX) {
            const u32 pairs = G_MOVEFILE_HELD_PAIRS;                       /* lis -0x7fb1; addi 0x5f58 */
            const u32 objs = G_MOVEFILE_HELD_WORDS;                        /* lis -0x7fb1; addi 0x5f78 */
            ctx->gpr[22] = 0; ctx->gpr[26] = pairs; ctx->gpr[29] = 0; ctx->gpr[28] = 0;
            for (u32 i = 0; i < PAIR_COUNT; i++) {
                const u32 pair = pairs + i * PAIR_STRIDE;
                ctx->gpr[22] = i; ctx->gpr[25] = pair; ctx->gpr[28] = i * PAIR_STRIDE; ctx->gpr[29] = i * 4;
                if (g_s32(ctx, pair) != -1) {
                    ctx->gpr[24] = pair + 4;
                    if ((s32)index == g_s32(ctx, pair + 4)) {
                        ctx->gpr[27] = objs;
                        ctx->gpr[3] = g_u32(ctx, objs + i * 4);
                        if (ctx->gpr[3] != 0) {
                            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);   /* UIObject_MarkForDelete */
                            g_w32(ctx, objs + i * 4, 0);
                        }
                        ctx->gpr[3] = 0xFFFFFFFFu;
                        g_w32(ctx, pair, 0xFFFFFFFFu);
                        g_w32(ctx, pair + 4, 0);
                    }
                }
            }
            ctx->gpr[22] = 4; ctx->gpr[28] = 0x20; ctx->gpr[29] = 0x10;
            if (guest_call(ctx, PSO3_Global_Get3da8) != 0) {             /* Global_Get3da8 */
                const u32 obj = guest_call(ctx, PSO3_Global_Get3da8);
                guest_call(ctx, PSO3_Object_ClearLayout_Thunk, obj, arg3, arg4);   /* ClearLayout_Thunk */
            }
        }
    }
    for (u32 i = 0; i < 10; i++) ctx->gpr[22 + i] = saved[i];
    port_frame_leave(ctx, 0x30);
}

/** 802DD964 PSO3_Object_ClearLayout_Thunk (38 instructions). For r3 = object whose state (+0x34) is 1 or 2, with a
 *  layout (+0x6C), r4 in 0..1 and r5 in 0..3: clears the layout element at table 0x80423BF0 + (state != 1) * 32 +
 *  r5 * 8 + r4 * 4 through LayoutElem_Clear(layout + 0x1C, element). Otherwise nothing happens. */
void port_Object_ClearLayout_Thunk(CPUState* ctx) {
    enum { OBJ_STATE = 0x34, OBJ_LAYOUT = 0x6C, LAYOUT_ELEM_OFFSET = 0x1C, STATE_TABLE_STRIDE = 32 };
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    (void)port_frame_enter(ctx, 0x10);
    if ((s32)arg4 >= 0 && (s32)arg4 < 2 && (s32)arg5 >= 0 && (s32)arg5 < 4) {
        const u32 state = g_u32(ctx, self + OBJ_STATE);
        if (state == 1 || state == 2) {
            const u32 layout = g_u32(ctx, self + OBJ_LAYOUT);
            ctx->gpr[3] = 1 - state;                             /* subfic r3, r0, 1 */
            if (layout != 0) {
                const u32 half = state != 1 ? STATE_TABLE_STRIDE : 0;            /* subfe idiom: (1 - state) != 0 */
                const u32 element = g_u32(ctx, G_HELD_PLATE_LAYOUTS /* lis -0x7fbe; addi 0x3bf0 */ + half + (arg5 << 3) + (arg4 << 2));
                guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, layout + LAYOUT_ELEM_OFFSET, element);   /* LayoutElem_Clear */
            }
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802DDB44 PSO3_TCCAdAeMultiPlyMoveFile_RefreshSlotTexts (164 instructions). Rebuilds the 7 slot name / info texts
 *  (record stride 0x44 at self+0x78: name 0x78, info 0x8c, "has info" flag 0xb8) of the move-file menu and pushes them
 *  into the layout via SetTextWrapped. r3 = menu, r4 = force-refresh flag. Only runs for menu state (self[0x34]) 1 or 2;
 *  afterwards, unless the global-state flag B is set, clears the names. Host effects: none (memset, strncpy, snprintf
 *  into guest RAM; layout text updates). */
#define H112G2_SYNC() do { \
    ctx->gpr[20] = r20; ctx->gpr[21] = r21; ctx->gpr[22] = r22; ctx->gpr[23] = r23; ctx->gpr[24] = r24; \
    ctx->gpr[25] = r25; ctx->gpr[26] = self; ctx->gpr[27] = r27; ctx->gpr[28] = r28; ctx->gpr[29] = r29; \
    ctx->gpr[30] = r30; ctx->gpr[31] = r31; } while (0)
void port_TCCAdAeMultiPlyMoveFile_RefreshSlotTexts(CPUState* ctx) {
    /* Menu fields (self) and per-slot text entries (7 slots x 0x44 bytes starting at MF_ENTRIES). */
    enum { MF_STATE = 0x34, MF_LAYOUT_OBJ = 0x6C, MF_ENTRIES = 0x78, MF_ENTRIES_SIZE = 0x1DC, MF_FLAGS = 0x498, MF_ENTRY_STRIDE = 0x44, MF_LAYOUT_STRIDE = 8,
           MFE_NAME = 0, MFE_INFO = 0x14, MFE_HAS_INFO = 0x40, MF_NAME_LEN = 0x13, MF_INFO_LEN = 0x28, MF_ELEM_OFFSET = 0x1C, MF_SLOT_COUNT = 7 };
    const u32 self = ctx->gpr[3];
    u32 saved[12];
    for (int i = 0; i < 12; i++) saved[i] = ctx->gpr[20 + i];
    u32 r20 = ctx->gpr[4], r21 = saved[1], r22 = saved[2], r23 = saved[3], r24 = saved[4], r25 = saved[5];
    u32 r27 = saved[7], r28 = saved[8], r29 = saved[9], r30 = saved[10], r31 = saved[11];
    port_frame_enter(ctx, 0x40);
    const u32 force = r20;

    H112G2_SYNC();
    const u32 scene = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, self);
    r23 = 0;
    if (scene != 0 && guest_call(ctx, PSO3_Object_CheckStateRange2, scene) != 0) r23 = 1;
    r30 = (r23 & 0xFF) != 0;                                   /* A: scene state in range */
    H112G2_SYNC();
    const u32 global = guest_call(ctx, PSO3_Global_Get4cdc);
    r23 = 0;
    if (global != 0) {
        H112G2_SYNC();
        if (guest_call(ctx, PSO3_Object_CheckStateRange, global) != 0) r23 = 1;
    }
    r29 = (r23 & 0xFF) != 0;                                   /* B: global object state in range */
    u32 want = 0;
    if (force != 0) want = 1;
    else if ((g_u32(ctx, self + MF_FLAGS) & 1) == 0 && r30 != 0 && r29 != 0) want = 1;
    ctx->gpr[3] = want;
    r28 = want & 0xFF;
    const u32 menuState = g_u32(ctx, self + MF_STATE);
    if (menuState == 1 || menuState == 2) {
        const u32 variant = menuState != 1;                    /* subfic r3,state,1 != 0 */
        r22 = variant;
        if (r28 != 0) {
            H112G2_SYNC();
            guest_call(ctx, SDK_memset, self + MF_ENTRIES, 0, MF_ENTRIES_SIZE);
        }
        r31 = G_MOVEFILE_SLOT_TEXT_ID_TABLE + variant * 0x38;                    /* lis -0x7fbe; addi 0x3b80: text-id pair table */
        r27 = 0; r25 = 0; r24 = 0;
        do {
            r23 = r27 < 3 ? r30 : r29;
            u32 usedSlot;
            if ((s32)r27 < 3) {
                r22 = r27 + 4;
                H112G2_SYNC();
                r21 = guest_call(ctx, PSO3_SaveSlot_GetCharInfo, r22);       /* char info */
                H112G2_SYNC();
                usedSlot = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk5, r22);
            } else {
                r22 = r27 - 3;
                H112G2_SYNC();
                r21 = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk, r22);
                H112G2_SYNC();
                usedSlot = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk7, r22);
            }
            r20 = 0;
            if (usedSlot != 0) {
                H112G2_SYNC();
                const u32 rating = guest_call(ctx, PSO3_Object_GetAt1390, usedSlot);
                if (rating != 0) {
                    H112G2_SYNC();
                    r20 = guest_call(ctx, PSO3_LossRating_GetDisplay, rating);
                }
            }
            if (r28 != 0) {
                if (r21 != 0 && r23 != 0) {
                    r22 = self + r24;
                    H112G2_SYNC();
                    guest_call(ctx, SDK_strncpy, r22 + MF_ENTRIES + MFE_NAME, g_u32(ctx, r21), MF_NAME_LEN);   /* strncpy name */
                    H112G2_SYNC();
                    const u32 label = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 4);
                    ctx->cr &= ~0x02000000u;                                           /* crclr 6 */
                    H112G2_SYNC();
                    guest_call(ctx, SDK_snprintf, r22 + MF_ENTRIES + MFE_INFO, MF_INFO_LEN, G_STR_PCT_S_PCT_4D_3CC8, label, r20 + 1);
                    g_w32(ctx, r22 + MF_ENTRIES + MFE_HAS_INFO, 1);
                } else {
                    H112G2_SYNC();
                    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x0E, 0x1C);
                    r22 = self + r24;
                    H112G2_SYNC();
                    guest_call(ctx, SDK_strncpy, r22 + MF_ENTRIES + MFE_NAME, text, MF_NAME_LEN);
                    H112G2_SYNC();
                    guest_call(ctx, SDK_strncpy, r22 + MF_ENTRIES + MFE_INFO, GUEST_R2 - 0x32C0, MF_INFO_LEN);
                    g_w32(ctx, r22 + MF_ENTRIES + MFE_HAS_INFO, 0);
                }
            }
            u32 layout = g_u32(ctx, self + MF_LAYOUT_OBJ);
            if (layout != 0) layout += MF_ELEM_OFFSET;
            r23 = r31 + r25;
            r22 = self + r24;
            H112G2_SYNC();
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, layout, g_u32(ctx, r23), r22 + MF_ENTRIES + MFE_NAME);
            if (g_u32(ctx, r22 + MF_ENTRIES + MFE_HAS_INFO) != 0) {
                layout = g_u32(ctx, self + MF_LAYOUT_OBJ);
                if (layout != 0) layout += MF_ELEM_OFFSET;
                H112G2_SYNC();
                guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, layout, g_u32(ctx, r23 + 4), r22 + MF_ENTRIES + MFE_INFO);
            }
            r27++; r24 += MF_ENTRY_STRIDE; r25 += MF_LAYOUT_STRIDE;
        } while ((s32)r27 < MF_SLOT_COUNT);
        if (r29 == 0) {
            H112G2_SYNC();
            guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_ClearNames, self);
        }
    }
    for (int i = 0; i < 12; i++) ctx->gpr[20 + i] = saved[i];
    port_frame_leave(ctx, 0x40);
}
#undef H112G2_SYNC

/** 802F9DD0 PSO3_CardInfo_DrawAbilityScrollList_ThunkC (9 instructions). Calls PSO3_CardInfo_DrawAbilityScrollList with the same
 *  first three arguments and 1 as the fourth. */
void port_CardInfo_DrawAbilityScrollList_ThunkC(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    (void)port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_CardInfo_DrawAbilityScrollList, a3, a4, a5, 1);
    port_frame_leave(ctx, 0x10);
}
