/* battle6.c - battle batch 6: battle HUD / card-draw / battle-resource helpers (0x80219xxx - 0x80229xxx).
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not). Functions that save callee-saved registers (stmw / stw r31) need no code
 * for that: the port wrapper writes those frame words and a port simply never touches r29..r31.
 * Float arguments are passed in ctx->fpr[1..] (set with setf before a call); a float result comes back in fpr[1].
 * Two of the drawing functions (0x8021D634, 0x80225688) are held, see their rows. */

#include "port.h"
#include "leafops.h"
#include <math.h>

void port_BattleHud_IsSetPhaseReady(CPUState* ctx);
void port_Object_CallVf12AndGetSeatB(CPUState* ctx);
void port_Object_CallVf12AndGetSeatA(CPUState* ctx);
void port_Battle_ProjectToScreen(CPUState* ctx);
void port_Battle_AllPlayersHaveNoSCPos(CPUState* ctx);
void port_BattleCtx_GetSlotOwner140(CPUState* ctx);
void port_BattleCtx_GetPlayerSlotEntry(CPUState* ctx);
void port_BattleCtx_ResolveSlotOwner(CPUState* ctx);
void port_BattleCtx_GetSlotEntry5910(CPUState* ctx);
void port_CardDraw_DrawCardFromAeFrame_bat6(CPUState* ctx);
void port_TCardReadyFrame_SetPosition(CPUState* ctx);
void port_Card_SetBarRatio(CPUState* ctx);
void port_Card_OnFigureEvent(CPUState* ctx);
void port_ActionPool_ResolveDefenseTargets_Thunk(CPUState* ctx);
void port_CardSlotState_Copy_Thunk(CPUState* ctx);
void port_ScissorScope_Dtor(CPUState* ctx);
void port_ScissorScope_Ctor(CPUState* ctx);
void port_BattleRes_GetLayerElement3C(CPUState* ctx);
void port_CardDraw_RegisterSlotC(CPUState* ctx);
void port_CardDraw_DrawCardSpriteSimple2(CPUState* ctx);
void port_CardDraw_DrawCardSpriteSimple3(CPUState* ctx);
void port_AeTimeline_DrawNodeWithParticle(CPUState* ctx);
void port_BattleRes_GetLazy(CPUState* ctx);
void port_TCardModTex_Render_bat6(CPUState* ctx);
void port_TCardModTex_ReleaseFinishedAeObjects(CPUState* ctx);
void port_BattleUi_QueueFx12(CPUState* ctx);
void port_BattleTable_GetEntry8(CPUState* ctx);
void port_StageTable_GetSceneCullFlags(CPUState* ctx);
void port_Battle_GetTimeRemaining(CPUState* ctx);
void port_TCGame_ApplySceneLight(CPUState* ctx);

/* ---- names for the offsets used below (values are byte offsets into the guest objects) ---- */
enum {
    /* the draw record handed to the card-draw functions (r3) */
    DREC_ENTRY_TABLE  = 0x04,   /* -> table of 0x3C-byte card entries (position floats at +8 / +0xC) */
    DREC_WORD_C       = 0x0C,   /* copied into the third word of the draw position record */
    DREC_FLAGS        = 0x10,   /* u16; bit 4 = set bit 27 of the frame id */
    DREC_COLOR_A      = 0x14,   /* four f32 colour channels 0..1, packed by pack_color */
    DREC_COLOR_B      = 0x18,
    DREC_COLOR_C      = 0x1C,
    DREC_COLOR_D      = 0x20,
    DREC_FLAG_BIT4    = 4,
    CARD_ENTRY_SIZE   = 0x3C,
    CARD_ENTRY_X      = 0x08,   /* f32 position of a card entry */
    CARD_ENTRY_Y      = 0x0C,

    /* the battle object (r3 of the BattleCtx functions): slot tables */
    BCTX_SLOT_ENTRIES = 0x5910, /* u32 slot entries: [player * 0x80 + index * 4], player 0..3, index 0..0x1F */
    BCTX_SLOT_IDS     = 0x5B10, /* s16 slot ids: [player * 0x20 + index * 2], index 0..0xF, -1 = none */

    /* the card record returned by 0x80144FA0 (PSO3_CardSlot_GetSubD8) */
    CREC_OWNER_PLAYER = 0x00,   /* s8: the owning player slot */
    CREC_FIELD_2      = 0x02,   /* s8 */
    CREC_KIND         = 0x04,   /* s16: 2 = a story-character style card */
    CREC_SC_POS_A     = 0x19,   /* s8, negative = none */
    CREC_SC_POS_B     = 0x1A,   /* s8, negative = none */

    /* an AE frame object (DrawCardFromAeFrame) */
    AEFRM_COLOR_SRC   = 0x54,   /* the object's colour word, modulated with the record colour */
    AEFRM_POS_X       = 0x5C,
    AEFRM_POS_Y       = 0x60,
    AEFRM_SCALE       = 0x78,   /* f32 scale */
    AEFRM_RECT_FIELD_A = 0x10,  /* two words of the rect pointer, summed to form the frame id */
    AEFRM_RECT_FIELD_B = 0x14,

    /* the card ready-frame / bar object (this) */
    CARDUI_BAR_RATIO  = 0x50,   /* f32 ratio of the bar */
    CARDUI_BAR_RATIO2 = 0x78,   /* f32 copy of the ratio */
    CARDUI_BAR        = 0x88,   /* -> the bar object (its vtable has the fill methods) */
    CARDUI_SUBSTATE   = 0xD8,   /* embedded card slot state (copied by CardSlotState_Copy) */
    CARDUI_SIGNED_D9  = 0xD9,   /* s8, 1..6 selects the frame position */
    CARDUI_HALF_E0    = 0xE0,   /* s16 passed to ResolveDefenseTargets */
    CARDUI_VALUE      = 0x124,  /* f32 current value */
    CARDUI_MAX_VALUE  = 0x128,  /* f32 maximum value */
    CARDUI_FRAME_POS  = 0x13C,  /* word, frame position 10.. */
    CARDUI_FLAG_8C    = 0x8C,   /* word set to 1 by the state copy */
    CARDUI_FLAG_138   = 0x138,  /* word set to 1 by the figure event */
    CARDUI_CHILD      = 0x140,  /* -> child figure object */
    CHILD_VTABLE      = 0x18,
    CHILD_VF_F0       = 0xF0,   /* vtable slot: answers nonzero when the child handles the event */
    BAR_VTABLE_FILL   = 0x18,   /* bar vtable slots */
    BAR_VTABLE_SETRATIO = 0x38,
    BAR_VTABLE_SETRATIO_F = 0x1C,

    /* the battle HUD / stage host object (HOST_* as in the other port files) */
    HOST_INTERACTIVE  = 0x5DBC, /* the stage is interactive now */
    HOST_TIMER_A      = 0x67F0, /* countdown */
    HOST_TIMER_B      = 0x67F4, /* countdown */
    /* the battle camera object: vtable pointer and its projection slot */
    BCAM_VTABLE       = 0x0C,
    BCAM_VF_PROJECT   = 0x2C,   /* (cam, point, record, 0, out) */
    /* a queued object (vtable at +0) and a resource object (vtable at +0x18) */
    QOBJ_VF_DRAW      = 0x10,
    AEOBJ_VTABLE      = 0x18,
    AEOBJ_VF_DTOR     = 0x08,   /* deleting destructor (obj, 1) */

    /* a scissor scope (this of ScissorScope_Ctor / Dtor) */
    SCISSOR_X         = 0x00,   /* the saved GXGetScissor rectangle: x, y, w, h */
    SCISSOR_Y         = 0x04,
    SCISSOR_W         = 0x08,
    SCISSOR_H         = 0x0C,
    SCISSOR_ACTIVE    = 0x10,   /* nonzero = the scope set a scissor and must restore it */

    /* the resource manager G_GAME_SPRITE_VIEW (and the queued-draw list in it) */
    RMGR_DRAW_ENTRIES = 0x120,  /* -> array of 0x2C-byte queued draw entries */
    RMGR_DRAW_PTRS    = 0x124,  /* -> array of pointers to the queued entries */
    RMGR_DRAW_COUNT   = 0x128,  /* number of queued entries */
    RMGR_RES_SLOTS    = 0x144,  /* resource objects 0xB..0x10, one word each */
    RMGR_FIELD_11C    = 0x11C,  /* cleared after drawing */
    RES_FIRST         = 0xB,
    RES_END           = 0x11,
    RES_FLAG_EXISTS   = 2,      /* flag bit of the resource flag table */
    RES_FLAG_LAZY     = 4,
    QDRAW_SIZE        = 0x2C,
    QDRAW_MAX         = 0x80,

    /* a queued draw entry */
    QDRAW_OBJECT      = 0x00,   /* object / text pointer */
    QDRAW_CLIP        = 0x04,   /* -> scissor rectangle or 0 */
    QDRAW_POS         = 0x08,   /* position record (x, y, z) */
    QDRAW_POS_Y       = 0x0C,
    QDRAW_DEPTH       = 0x10,   /* f32 sort key / z */
    QDRAW_COLOR       = 0x14,
    QDRAW_SUB         = 0x18,   /* sub id (frame); negative = text */
    QDRAW_FLAG_1C     = 0x1C,
    QDRAW_KIND        = 0x20,   /* kind; 0x12.. = object draw */
    QDRAW_SCALE_X     = 0x24,
    QDRAW_SCALE_Y     = 0x28,
    QDRAW_KIND_OBJECT = 0x12,
    QDRAW_KIND_CHILDREN = 0x15,

    /* the battle table (r13-0x4450) */
    BTAB_MODE         = 0x44,   /* 7 = skip the scaling of +0x34..+0x40 */
    BTAB_SCALE_A      = 0x48,
    BTAB_SCALE_B      = 0x50,
    BTAB_ELAPSED      = 0x160,  /* elapsed time word */
    BTAB_ENTRY_A      = 0x34,   /* entry floats scaled by BTAB_SCALE_A (..+0x40) */
    BTAB_ENTRY_A_LAST = 0x40,
    BTAB_ENTRY_B      = 0x24,   /* entry floats scaled by BTAB_SCALE_B (..+0x30) */
    BTAB_ENTRY_B_LAST = 0x30,
    DEMO_TURN_LIMIT   = 0x124,  /* s8 turn limit of G_LIVE_TCARD_DEMO_RECORD */

    /* stack slots (sp + ...) */
    STK_DRAW_ARG0     = 0x08,   /* three stack words handed to DrawCardSprite: 0, 1, 0 */
    STK_DRAW_ARG1     = 0x0C,
    STK_DRAW_ARG2     = 0x10,
    STK_FRAME_H       = 0x18,   /* frame size from CardGlyph_GetSize */
    STK_FRAME_W       = 0x1C,
    STK_POS_X         = 0x20,   /* draw position record: x, y, word */
    STK_POS_Y         = 0x24,
    STK_POS_W         = 0x28,
    STK_PROJ_REC      = 0x08,   /* ProjectToScreen: copy of the input vector */
    STK_BAR_RATIO     = 0x08,   /* SetBarRatio: the ratio */
    STK_BAR_REC       = 0x0C,   /* SetBarRatio: record filled by the bar */
    STK_BAR_REC_MAX   = 0x10,   /* its float at +4 */
    STK_ELEM_REC      = 0x08,   /* GetLayerElement3C: element record */
    STK_ELEM_FLOAT_A  = 0x10,
    STK_ELEM_FLOAT_B  = 0x14,
    STK_PT2_X         = 0x08,   /* ScissorScope_Ctor: second point (x2, y2, 0) */
    STK_PT2_Y         = 0x0C,
    STK_PT2_Z         = 0x10,
    STK_PT1_X         = 0x14,   /* first point (x, y, 0) */
    STK_PT1_Y         = 0x18,
    STK_PT1_Z         = 0x1C,
    STK_RGBA          = 0x08,   /* DrawNodeWithParticle: four colour floats */
    STK_RGBA_G        = 0x0C,
    STK_RGBA_B        = 0x10,
    STK_RGBA_A        = 0x14,
    STK_NODE_REC      = 0x18,   /* the record built from the node */
    STK_PARTICLE_DST  = 0x2C,
    STK_SAVED_SCISSOR_X = 0x24, /* Render: scissor saved by GXGetScissor */
    STK_SAVED_SCISSOR_Y = 0x20,
    STK_SAVED_SCISSOR_W = 0x1C,
    STK_SAVED_SCISSOR_H = 0x18,
    STK_FX_VEC_X      = 0x08,   /* QueueFx12: local vector (0, 0, depth) */
    STK_FX_VEC_Y      = 0x0C,
    STK_FX_VEC_Z      = 0x10
};
#define RES_FLAGS_TABLE  G_RES_FLAGS_TABLE  /* u32 flags per resource number (bit 1 = exists, bit 2 = lazy-create) */
#define RES_IDS_TABLE    G_RES_IDS_TABLE  /* u32 resource ids / pointers per resource number */
/* the bit 27 of a frame id: set when the draw record asks for it */
#define FRAME_ID_BIT27   0x08000000u

/* ---- helpers ---- */
static f64 read_f64(CPUState* ctx, u32 a) { return lf_f64(((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4)); }
static void w_f32(CPUState* ctx, u32 a, float v) { union { float f; u32 u; } x; x.f = v; g_w32(ctx, a, x.u); }
static void setf(CPUState* ctx, u32 n, float v) { ctx->fpr[n] = (f64)v; ctx->ps1[n] = ctx->fpr[n]; }
static float getf(CPUState* ctx, u32 n) { return (float)ctx->fpr[n]; }
/* fctiwz of a float: the truncated integer (low word of the converted double) */
static u32 fz(CPUState* ctx, float v) {
    ctx->fpr[0] = (f64)v;
    lf_fctiw(ctx, 0, 0, 1);
    return (u32)lf_f64bits(ctx->fpr[0]);
}
/* the packed colour of a draw record: the four floats at +0x14..+0x20, each scaled by `scale` and truncated, packed
 * as (a << 24) | (b << 16) | (c << 8) | d */
static u32 pack_color(CPUState* ctx, u32 rec, float scale) {
    const float a = (float)(scale * g_f32(ctx, rec + DREC_COLOR_A));
    const float b = (float)(scale * g_f32(ctx, rec + DREC_COLOR_B));
    const float c = (float)(scale * g_f32(ctx, rec + DREC_COLOR_C));
    const float d = (float)(scale * g_f32(ctx, rec + DREC_COLOR_D));
    const u32 va = fz(ctx, a), vb = fz(ctx, b), vc = fz(ctx, c), vd = fz(ctx, d);
    return (va << 24) | (vb << 16) | (vc << 8) | vd;
}
/* an unsigned integer converted with the 0x43300000 magic number, minus the constant `magic` (a double) */
static float magic_f(u32 low, f64 magic) { return (float)(lf_f64(((u64)0x43300000u << 32) | low) - magic); }

/* =====================================================================================
 * 0x802195F4  PSO3_BattleHud_IsSetPhaseReady  (33 instructions)
 * r3 = the HUD, r4 = a flag. Returns 1 at once when the word at +0x5DBC is 0, the word at +0x67F0 is nonzero, or
 * (flag == 0 and the word at +0x67F4 is nonzero). Otherwise returns 1 if 0x802E5EE4(hud, flag) is nonzero. Else
 * runs 0x8021D430(hud) and returns 1 when 0x8021C7F0 of its result is 0 (nobody has a story-character position).
 * ===================================================================================== */
void port_BattleHud_IsSetPhaseReady(CPUState* ctx)
{
    const u32 hud = ctx->gpr[3], flag = ctx->gpr[4];
    if (g_s32(ctx, hud + HOST_INTERACTIVE) == 0 || g_s32(ctx, hud + HOST_TIMER_A) != 0 ||
        (flag == 0 && g_s32(ctx, hud + HOST_TIMER_B) != 0)) {
        ctx->gpr[3] = 1;
        return;
    }
    if (guest_call(ctx, PSO3_Object_CheckGlobal, hud, flag) != 0) { ctx->gpr[3] = 1; return; }
    const u32 r = guest_call(ctx, PSO3_Stub_Nop_AM, hud);
    const u32 n = guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos_8021C7F0, r);
    ctx->gpr[3] = (n == 0) ? 1u : 0u;
}

/* =====================================================================================
 * 0x80219814  PSO3_Object_CallVf12AndGetSeatB  (17 instructions)
 * r3 = this. Asks 0x801DD254(this, -1), turns its result into a halfword with 0x801DD2DC, hands that to
 * 0x8021AE48(this, value) and returns bit 19 of the answer.
 * ===================================================================================== */
void port_Object_CallVf12AndGetSeatB(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 a = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, self, 0xFFFFFFFFu);
    const u32 b = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, a);
    const u32 r = guest_call(ctx, PSO3_GetU32At5de4Indexed_8021AE48, self, (u32)(s32)(int16_t)b);
    ctx->gpr[3] = (r >> 19) & 1u;
}

/* =====================================================================================
 * 0x80219858  PSO3_Object_CallVf12AndGetSeatA  (17 instructions)
 * Same as 0x80219814 but returns bit 6 of the 0x8021AE48 answer.
 * ===================================================================================== */
void port_Object_CallVf12AndGetSeatA(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 a = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, self, 0xFFFFFFFFu);
    const u32 b = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, a);
    const u32 r = guest_call(ctx, PSO3_GetU32At5de4Indexed_8021AE48, self, (u32)(s32)(int16_t)b);
    ctx->gpr[3] = (r >> 6) & 1u;
}

/* =====================================================================================
 * 0x80219A08  PSO3_Battle_ProjectToScreen  (33 instructions)
 * r3 = the output point, r4 = the input vector, r5 = optional result flag. Copies the input vector
 * to a local record (0x8000EF4C at sp+8), zeroes *r5 if given,
 * and if the battle camera object (0x801E0740(-1)) exists calls its virtual method +0x2C with
 * (camera, point, record, 0, r5) and returns its answer; otherwise returns 0. Frame 0x20.
 * ===================================================================================== */
void port_Battle_ProjectToScreen(CPUState* ctx)
{
    const u32 point = ctx->gpr[3], input = ctx->gpr[4], out = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* copy the input vector to a local record, clear the optional result flag */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_PROJ_REC, input);
    if (out != 0) g_w32(ctx, out, 0);
    u32 res = 0;
    /* with a battle camera: call its virtual method +0x2C (cam->vtable at +0xC) to project the record */
    if (guest_call(ctx, PSO3_Battle_GetGlobal4900, 0xFFFFFFFFu) != 0) {
        const u32 cam = guest_call(ctx, PSO3_Battle_GetGlobal4900, 0xFFFFFFFFu);
        res = guest_call(ctx, g_u32(ctx, g_u32(ctx, cam + BCAM_VTABLE) + BCAM_VF_PROJECT), cam, point, sp + STK_PROJ_REC, 0u, out);
    }
    ctx->gpr[3] = res;
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x8021C7F0  PSO3_Battle_AllPlayersHaveNoSCPos  (45 instructions)
 * r3 = the battle. For each of the four seats that 0x801EB9E4(seat) calls active: gets its slot entry
 * (0x8021C940(battle, 0, seat)); a missing entry answers 0. Seats whose entry has a nonzero 0x801DEB90 that
 * 0x80201254 accepts are skipped, as are seats whose record (0x80144FA0(entry)) has a negative byte at +0x19 or
 * +0x1A. Any other seat answers 0; if none does, answers 1.
 * ===================================================================================== */
void port_Battle_AllPlayersHaveNoSCPos(CPUState* ctx)
{
    const u32 battle = ctx->gpr[3];
    for (u32 seat = 0; seat < 4; seat++) {
        /* skip seats that are not active */
        if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, seat) == 0) continue;
        const u32 e = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, battle, 0u, seat);
        if (e == 0) { ctx->gpr[3] = 0; return; }
        /* seats whose figure humor flags are set are skipped */
        if (guest_call(ctx, PSO3_Obj_Get140, e) != 0) {
            const u32 t = guest_call(ctx, PSO3_Obj_Get140, e);
            if (guest_call(ctx, PSO3_TCFigureHumor_GetFlags100, t) != 0) continue;
        }
        /* seats whose card record has a story-character position are skipped, any other seat answers 0 */
        u32 rec = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);
        if (g_s8(ctx, rec + CREC_SC_POS_A) < 0) continue;
        rec = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);
        if (g_s8(ctx, rec + CREC_SC_POS_B) < 0) continue;
        ctx->gpr[3] = 0;
        return;
    }
    ctx->gpr[3] = 1;
}

/* =====================================================================================
 * 0x8021C90C  PSO3_BattleCtx_GetSlotOwner140  (13 instructions)
 * r3 = the battle. Resolves the slot owner (0x8021C9AC); if there is one, returns 0x801DEB90(owner), else 0.
 * ===================================================================================== */
void port_BattleCtx_GetSlotOwner140(CPUState* ctx)
{
    const u32 owner = guest_call(ctx, PSO3_BattleCtx_ResolveSlotOwner, ctx->gpr[3], ctx->gpr[4]);
    ctx->gpr[3] = (owner != 0) ? guest_call(ctx, PSO3_Obj_Get140, owner) : 0u;
}

/* =====================================================================================
 * 0x8021C940  PSO3_BattleCtx_GetPlayerSlotEntry  (27 instructions)
 * r3 = the battle, r4 = index 0..15, r5 = player 0..3. Reads the halfword slot id at
 * battle + player * 0x20 + index * 2 + 0x5B10; answers 0 for an out-of-range player / index or an id of -1,
 * else the slot entry of that id (0x8021CA44).
 * ===================================================================================== */
void port_BattleCtx_GetPlayerSlotEntry(CPUState* ctx)
{
    const u32 battle = ctx->gpr[3];
    const s32 idx = (s32)ctx->gpr[4], player = (s32)ctx->gpr[5];
    /* out-of-range player / index: no entry */
    if (player < 0 || player >= 4 || idx < 0 || idx >= 0x10) { ctx->gpr[3] = 0; return; }
    /* the slot id of that player and index; -1 = none, else look up its entry */
    const s32 id = g_s16(ctx, battle + ((u32)player << 5) + ((u32)idx << 1) + BCTX_SLOT_IDS);
    if (id == -1) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, battle, (u32)id);
}

/* =====================================================================================
 * 0x8021C9AC  PSO3_BattleCtx_ResolveSlotOwner  (38 instructions)
 * r3 = the battle (r4 passes straight through to 0x8021CA44). Gets the slot entry; if its record
 * (0x80144FA0) has the halfword +4 equal to 2 and both bytes +0x19 / +0x1A are non-negative the entry itself is
 * the answer, otherwise the answer is the player slot entry 0x8021C940(battle, 0, record byte +0).
 * ===================================================================================== */
void port_BattleCtx_ResolveSlotOwner(CPUState* ctx)
{
    const u32 battle = ctx->gpr[3];
    const u32 e = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, battle, ctx->gpr[4]);
    if (e == 0) { ctx->gpr[3] = 0; return; }
    u32 rec = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);
    /* kind 2: the entry is its own owner unless it has a story-character position (then its player's entry) */
    if (g_s16(ctx, rec + CREC_KIND) == 2) {
        bool other = false;
        rec = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);
        if (g_s8(ctx, rec + CREC_SC_POS_A) < 0) {
            other = true;
        } else {
            rec = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);
            if (g_s8(ctx, rec + CREC_SC_POS_B) < 0) other = true;
        }
        if (!other) { ctx->gpr[3] = e; return; }
        rec = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, e);
        ctx->gpr[3] = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, battle, 0u, (u32)g_s8(ctx, rec + CREC_OWNER_PLAYER));
        return;
    }
    ctx->gpr[3] = e;
}

/* =====================================================================================
 * 0x8021CA44  PSO3_BattleCtx_GetSlotEntry5910  (38 instructions)
 * r3 = the battle, r4 = a slot id (halfword, -1 = none). The id splits into a player (0x801E9B7C) and an index
 * (0x801E9B54); both in range (player 0..3, index 0..0x1F) gives the word at
 * battle + player * 0x80 + index * 4 + 0x5910, else 0.
 * ===================================================================================== */
void port_BattleCtx_GetSlotEntry5910(CPUState* ctx)
{
    const u32 battle = ctx->gpr[3], id = ctx->gpr[4];
    if ((s32)(int16_t)id == -1) { ctx->gpr[3] = 0; return; }
    /* split the id into player and index */
    const s32 player = (int16_t)guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, id);
    const s32 index = (s32)guest_call(ctx, PSO3_Card_DecodeId_801E9B54, id);
    if (player >= 4 || player < 0 || index >= 0x20 || index < 0) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = g_u32(ctx, battle + ((u32)player << 7) + ((u32)index << 2) + BCTX_SLOT_ENTRIES);
}

/* =====================================================================================
 * 0x8021D634  PSO3_CardDraw_DrawCardFromAeFrame  (104 instructions)
 * r3 = the draw record, r4 = frame index, r5 = the AE object (0 = nothing to draw). Builds a colour from the
 * record's four floats (x255, truncated), asks 0x80228548 for the tinted colour of the object, looks up the
 * frame size (0x802246C4(12, frame, ...)), applies the object's scale about the frame centre and draws with
 * 0x80226418. Frame 0x60.
 * ===================================================================================== */
void port_CardDraw_DrawCardFromAeFrame_bat6(CPUState* ctx)
{
    const u32 rec = ctx->gpr[3], obj = ctx->gpr[5];
    if (obj == 0) return;
    const u32 sp = port_frame_enter(ctx, 0x60);

    /* the frame id is the sum of two words of the object's rect; the draw position starts at the object's position */
    u32 frame = g_u32(ctx, guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, obj) + AEFRM_RECT_FIELD_A);
    frame += g_u32(ctx, guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, obj) + AEFRM_RECT_FIELD_B);
    g_w32(ctx, sp + STK_POS_X, g_u32(ctx, obj + AEFRM_POS_X));
    g_w32(ctx, sp + STK_POS_Y, g_u32(ctx, obj + AEFRM_POS_Y));
    g_w32(ctx, sp + STK_POS_W, g_u32(ctx, rec + DREC_WORD_C));
    if (g_u16(ctx, rec + DREC_FLAGS) & DREC_FLAG_BIT4) frame |= FRAME_ID_BIT27;

    /* the record colour (f32 255.0 scale) modulated with the object's colour; nothing is drawn when its top nibble is 0 */
    const u32 color = pack_color(ctx, rec, g_f32(ctx, G_F32_255_0_30B8));        /* f32 255.0 */
    const u32 tint = guest_call(ctx, PSO3_Color_Modulate_80228548, g_u32(ctx, obj + AEFRM_COLOR_SRC), color);
    if ((tint & 0xF0000000u) != 0) {
        const float one = g_f32(ctx, G_F32_ONE_30BC);                          /* f32 1.0 */
        w_f32(ctx, sp + STK_FRAME_H, one);
        w_f32(ctx, sp + STK_FRAME_W, one);
        /* scale about the frame centre: move the position by half the size change */
        if (guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xCu, frame, sp + STK_FRAME_W, sp + STK_FRAME_H) != 0) {
            const float f4 = (float)(g_f32(ctx, obj + AEFRM_SCALE) - one);
            const float f6 = g_f32(ctx, G_F32_HALF_30C0);                       /* f32 0.5 */
            const float f3 = (float)(g_f32(ctx, sp + STK_FRAME_W) * f4);
            const float f1 = (float)(g_f32(ctx, sp + STK_FRAME_H) * f4);
            const float f2 = g_f32(ctx, sp + STK_POS_X), f0 = g_f32(ctx, sp + STK_POS_Y);
            w_f32(ctx, sp + STK_FRAME_H, one);
            w_f32(ctx, sp + STK_FRAME_W, one);
            w_f32(ctx, sp + STK_POS_X, fmaf(-f6, f3, f2));       /* fnmsubs: f2 - f6 * f3, rounded once */
            w_f32(ctx, sp + STK_POS_Y, fmaf(-f6, f1, f0));
        }
        /* draw with the object's scale in f1 / f2 */
        const float scale = g_f32(ctx, obj + AEFRM_SCALE);
        g_w32(ctx, sp + STK_DRAW_ARG0, 0);
        g_w32(ctx, sp + STK_DRAW_ARG1, 1);
        g_w32(ctx, sp + STK_DRAW_ARG2, 0);
        setf(ctx, 1, scale);
        setf(ctx, 2, scale);
        guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_POS_X, tint, 0xCu, frame, 1u, 1u, 0u, 0u);
    }
    port_frame_leave(ctx, 0x60);
}

/* =====================================================================================
 * 0x8021E3F8  PSO3_TCardReadyFrame_SetPosition  (27 instructions)
 * r3 = this, r4 / r5 = values passed on, r6 = flags. With bit 0 of the flags set and r5 == 0, when the signed byte
 * at +0xD9 is 1..6 the word at +0x13C becomes (byte - 1) * 3 + 10. With bit 1 set the word at +0x13C becomes 10.
 * Then calls 0x80212F5C(this, r4, r5, 0).
 * ===================================================================================== */
void port_TCardReadyFrame_SetPosition(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], flags = ctx->gpr[6];
    /* flag bit 0: derive the frame position from the byte at +0xD9; flag bit 1: reset it to 10 */
    if ((flags & 1) && a5 == 0) {
        const s32 v = g_s8(ctx, self + CARDUI_SIGNED_D9);
        if (v >= 1 && v < 7) g_w32(ctx, self + CARDUI_FRAME_POS, (u32)((v - 1) * 3 + 10));
    }
    if (flags & 2) g_w32(ctx, self + CARDUI_FRAME_POS, 10);
    ctx->gpr[3] = guest_call(ctx, PSO3_TCAeFrm_SetPosition, self, a4, a5, 0u);
}

/* =====================================================================================
 * 0x80220E2C  PSO3_Card_SetBarRatio  (53 instructions)
 * r3 = this, r4 = mode, f1 / f2 = current and maximum value. Stores f1 at +0x124 and f2 at +0x128, asks the bar
 * object's method +0x18 (through the pointer at +0x88) to fill a record at sp+0xC. When it answers nonzero the
 * ratio is min(1.0, f2 / record.f[+4]) (1.0 unless record.f[+4] > f2). Mode 0: stores the ratio at +0x50, calls the
 * bar method +0x38(this, &ratio) and copies the ratio to +0x78; any other mode calls method +0x1C(this, ratio).
 * Frame 0x30; f31 is only a local here.
 * ===================================================================================== */
void port_Card_SetBarRatio(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4];
    const f64 f31 = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* store the current / maximum value, let the bar fill a record, then derive the ratio */
    w_f32(ctx, self + CARDUI_VALUE, (float)ctx->fpr[1]);
    w_f32(ctx, self + CARDUI_MAX_VALUE, (float)f31);
    if (guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CARDUI_BAR) + BAR_VTABLE_FILL), self, sp + STK_BAR_REC) != 0) {
        f64 f1 = (f64)g_f32(ctx, sp + STK_BAR_REC_MAX);
        const f64 one = (f64)g_f32(ctx, G_F32_ONE_30E4);                       /* f32 1.0 */
        w_f32(ctx, sp + STK_BAR_RATIO, (float)one);
        if (f1 > f31) {
            f1 = (f64)(float)(f31 / f1);
            if (f1 < one) w_f32(ctx, sp + STK_BAR_RATIO, (float)f1);
        }
        /* mode 0 stores the ratio and hands its address to the bar; any other mode passes it in f1 */
        if (mode == 0) {
            g_w32(ctx, self + CARDUI_BAR_RATIO, g_u32(ctx, sp + STK_BAR_RATIO));
            guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CARDUI_BAR) + BAR_VTABLE_SETRATIO), self, sp + STK_BAR_RATIO);
            g_w32(ctx, self + CARDUI_BAR_RATIO2, g_u32(ctx, sp + STK_BAR_RATIO));
        } else {
            setf(ctx, 1, g_f32(ctx, sp + STK_BAR_RATIO));
            guest_call(ctx, g_u32(ctx, g_u32(ctx, self + CARDUI_BAR) + BAR_VTABLE_SETRATIO_F), self);
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 * 0x80220F00  PSO3_Card_OnFigureEvent  (38 instructions)
 * r3 = this, r5 = the event record, r6 = a flag. Result = 1 when the child object at +0x140 exists and its
 * virtual method +0xF0 answers nonzero, else 0. When the result is 0, the event's first word is 0xD, the flag is 0
 * and the byte at +2 of this card's record (0x80144FA0) is 1, the word at +0x138 is set to 1.
 * ===================================================================================== */
void port_Card_OnFigureEvent(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], ev = ctx->gpr[5], flag = ctx->gpr[6];
    u32 res = 0;
    /* the child figure handles the event -> 1 */
    const u32 child = g_u32(ctx, self + CARDUI_CHILD);
    if (child != 0 && guest_call(ctx, g_u32(ctx, g_u32(ctx, child + CHILD_VTABLE) + CHILD_VF_F0), child) != 0) res = 1;
    /* unhandled event 0xD with the flag clear: mark the card when its record byte +2 is 1 */
    if (res == 0 && g_s32(ctx, ev) == 0xD && flag == 0) {
        const u32 rec = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, self);
        if (g_s8(ctx, rec + CREC_FIELD_2) == 1) g_w32(ctx, self + CARDUI_FLAG_138, 1);
    }
    ctx->gpr[3] = res;
}

/* =====================================================================================
 * 0x80221100  PSO3_ActionPool_ResolveDefenseTargets_Thunk  (13 instructions)
 * r3 = this. Runs 0x80201DA0(this) and hands its result and the signed halfword at this+0xE0 to 0x802190C4.
 * ===================================================================================== */
void port_ActionPool_ResolveDefenseTargets_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 r = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    ctx->gpr[3] = guest_call(ctx, PSO3_ActionPool_ResolveDefenseTargets, r, (u32)g_s16(ctx, self + CARDUI_HALF_E0));
}

/* =====================================================================================
 * 0x80221134  PSO3_CardSlotState_Copy_Thunk  (14 instructions)
 * r3 = this. Runs 0x801EDB50(this + 0xD8) and sets the word at +0x8C to 1.
 * ===================================================================================== */
void port_CardSlotState_Copy_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_CardSlotState_Copy_801EDB50, self + CARDUI_SUBSTATE);
    g_w32(ctx, self + CARDUI_FLAG_8C, 1);
}

/* =====================================================================================
 * 0x802216B4  PSO3_ScissorScope_Dtor  (25 instructions)
 * r3 = this, r4 = delete flag. For a non-null scope that was active (word +0x10 nonzero) the saved scissor
 * rectangle (+0, +4, +8, +0xC) is set again (0x80338A1C); with a positive halfword flag the memory is freed
 * (0x8002C634). Returns this.
 * ===================================================================================== */
void port_ScissorScope_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    if (self != 0) {
        /* an active scope restores the scissor it saved */
        if (g_s32(ctx, self + SCISSOR_ACTIVE) != 0)
            guest_call(ctx, SDK_GXSetScissor, g_u32(ctx, self + SCISSOR_X), g_u32(ctx, self + SCISSOR_Y), g_u32(ctx, self + SCISSOR_W), g_u32(ctx, self + SCISSOR_H));
        /* a positive delete flag frees the memory */
        if ((s32)(int16_t)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x80221718  PSO3_ScissorScope_Ctor  (54 instructions)
 * r3 = this, r4 = transform flag, r5 = active flag (stored at +0x10), f1..f4 = the rectangle (x, y, x2, y2).
 * Builds two points (x, y, 0) and (x2, y2, 0) on the stack; with the transform flag they are run through the
 * current matrix (0x80386F90, 0x80387438). When inactive returns this. Otherwise saves the current scissor into
 * the object (0x80338AAC) and sets the new one (0x80338A1C) from the converted floats (0x803406D8).
 * Returns this. Frame 0x30.
 * ===================================================================================== */
void port_ScissorScope_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], xform = ctx->gpr[4], active = ctx->gpr[5];
    const float f1 = getf(ctx, 1), f2 = getf(ctx, 2), f3 = getf(ctx, 3), f4 = getf(ctx, 4);
    const float zero = g_f32(ctx, G_F32_ZERO_3130);                             /* f32 0.0 */
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* the two corner points (x, y, 0) and (x2, y2, 0) */
    g_w32(ctx, self + SCISSOR_ACTIVE, active);
    w_f32(ctx, sp + STK_PT1_X, f1);
    w_f32(ctx, sp + STK_PT1_Y, f2);
    w_f32(ctx, sp + STK_PT1_Z, zero);
    w_f32(ctx, sp + STK_PT2_X, f3);
    w_f32(ctx, sp + STK_PT2_Y, f4);
    w_f32(ctx, sp + STK_PT2_Z, zero);
    /* optionally run them through the current matrix */
    if (xform != 0) {
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0u, sp + STK_PT1_X, sp + STK_PT1_X);
        guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0u, sp + STK_PT2_X, sp + STK_PT2_X);
    }
    /* active: save the current scissor into the object and set the new one (floats converted to unsigned) */
    if (g_s32(ctx, self + SCISSOR_ACTIVE) != 0) {
        guest_call(ctx, SDK_GXGetScissor, self + SCISSOR_X, self + SCISSOR_Y, self + SCISSOR_W, self + SCISSOR_H);
        setf(ctx, 1, g_f32(ctx, sp + STK_PT2_Y));
        const u32 c0 = guest_call(ctx, SDK___cvt_fp2unsigned);
        setf(ctx, 1, g_f32(ctx, sp + STK_PT2_X));
        const u32 c1 = guest_call(ctx, SDK___cvt_fp2unsigned);
        setf(ctx, 1, g_f32(ctx, sp + STK_PT1_Y));
        const u32 c2 = guest_call(ctx, SDK___cvt_fp2unsigned);
        setf(ctx, 1, g_f32(ctx, sp + STK_PT1_X));
        const u32 c3 = guest_call(ctx, SDK___cvt_fp2unsigned);
        guest_call(ctx, SDK_GXSetScissor, c3, c2, c1, c0);
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 * 0x80224654  PSO3_BattleRes_GetLayerElement3C  (28 instructions)
 * r3 = resource index (passed to 0x802255C4 with flag 0), r4 = element number, r5 / r6 = pointers for two
 * floats. If the resource exists and 0x8024FB68(resource, element, record at sp+8) succeeds, stores the record's
 * floats at +8 and +0xC of the record (sp+0x10, sp+0x14) to *r5 and *r6 and returns 1; otherwise returns 0.
 * Frame 0x60.
 * ===================================================================================== */
void port_BattleRes_GetLayerElement3C(CPUState* ctx)
{
    const u32 idx = ctx->gpr[3], elem = ctx->gpr[4], out_a = ctx->gpr[5], out_b = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x60);
    u32 res = 0;
    const u32 r = guest_call(ctx, PSO3_BattleRes_GetLazy_802255C4, idx, 0u);
    if (r != 0 && guest_call(ctx, PSO3_AeLayer_GetElement3C, r, elem, sp + STK_ELEM_REC) != 0) {
        g_w32(ctx, out_a, g_u32(ctx, sp + STK_ELEM_FLOAT_A));
        g_w32(ctx, out_b, g_u32(ctx, sp + STK_ELEM_FLOAT_B));
        res = 1;
    }
    ctx->gpr[3] = res;
    port_frame_leave(ctx, 0x60);
}

/* =====================================================================================
 * 0x80224BD0  PSO3_CardDraw_RegisterSlotC  (22 instructions)
 * r3 / r4 = passed on, r5 = a halfword, r6 = a value clamped to -99..99, r7 = a 4-bit group. Packs
 * ((r5 | r7 << 12) as halfword) << 16 | (clamped r6 & 0xFFFF) and registers it with 0x8024EF14(r3, r4, 0x8022238C,
 * packed).
 * ===================================================================================== */
void port_CardDraw_RegisterSlotC(CPUState* ctx)
{
    /* clamp the value to -99..99 */
    s32 v = (s32)ctx->gpr[6];
    if (v > 0x63) v = 0x63;
    if (v < -0x63) v = -0x63;
    /* pack (halfword | group << 12) into the high half and the clamped value into the low half */
    const u32 hi = ((u32)(int16_t)ctx->gpr[5] | (ctx->gpr[7] << 12)) & 0xFFFFu;
    const u32 packed = (hi << 16) | ((u32)v & 0xFFFFu);
    ctx->gpr[3] = guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, ctx->gpr[3], ctx->gpr[4], PSO3_CardDraw_DrawSpriteSlotC, packed);
}

/* The common body of the two simple card-sprite draws (0x80224F30 kind 0xE, 0x80225094 kind 0xC).
 * r3 = the draw record, r4 = card index, r5 = (frame << 16) | sub-index. Looks up the frame size
 * (0x802246C4(kind, frame, &w, &h)); when found builds the packed colour from the record's floats, takes the card's
 * position from its entry (record+4 table, 0x3C bytes each) and draws with 0x80226418, scaling the position by the
 * frame size and a size derived from the sub-index. Frame 0x70. */
static void card_sprite_simple(CPUState* ctx, u32 kind)
{
    const u32 rec = ctx->gpr[3], idx = ctx->gpr[4], packed = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x70);
    u32 frame = (packed >> 16) & 0xFFFFu;
    const u32 sub = packed & 0xFFFFu;
    /* the frame size (width / height) */
    if (guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, kind, frame, sp + STK_FRAME_W, sp + STK_FRAME_H) != 0) {
        const u32 color = pack_color(ctx, rec, g_f32(ctx, G_F32_255_0_313C));    /* f32 255.0 */
        const float zero = g_f32(ctx, G_F32_ZERO_3130);                         /* f32 0.0 */
        w_f32(ctx, sp + STK_POS_X, zero);
        w_f32(ctx, sp + STK_POS_Y, zero);
        g_w32(ctx, sp + STK_POS_W, g_u32(ctx, rec + DREC_WORD_C));
        /* the card's own position, divided by the frame size below */
        const u32 ent = g_u32(ctx, rec + DREC_ENTRY_TABLE) + idx * CARD_ENTRY_SIZE;
        const float px = g_f32(ctx, ent + CARD_ENTRY_X), py = g_f32(ctx, ent + CARD_ENTRY_Y);
        if (g_u16(ctx, rec + DREC_FLAGS) & DREC_FLAG_BIT4) frame |= FRAME_ID_BIT27;
        g_w32(ctx, sp + STK_DRAW_ARG0, 0);
        g_w32(ctx, sp + STK_DRAW_ARG1, 1);
        g_w32(ctx, sp + STK_DRAW_ARG2, 0);
        const float div = g_f32(ctx, G_F32_65535_0);                          /* f32 65535.0 */
        const float x = (float)(px / g_f32(ctx, sp + STK_FRAME_W));
        const float y = (float)(py / g_f32(ctx, sp + STK_FRAME_H));
        /* sub-index as a signed int via the 0x43300000 magic double, scaled by 1/65535 and the x factor */
        const f64 magic = read_f64(ctx, 0x80420000u + (u32)(s32)-0x6878);
        float s = magic_f(sub ^ 0x80000000u, magic);
        s = (float)(s / div);
        s = (float)(s * x);
        setf(ctx, 1, s);
        setf(ctx, 2, y);
        setf(ctx, 3, div);
        ctx->gpr[3] = guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_POS_X, color, kind, frame, 1u, 1u, 0u, 0u);
    }
    port_frame_leave(ctx, 0x70);
}

/* =====================================================================================
 * 0x80224F30  PSO3_CardDraw_DrawCardSpriteSimple2  (89 instructions)
 * Simple card-sprite draw of kind 0xE; see card_sprite_simple.
 * ===================================================================================== */
void port_CardDraw_DrawCardSpriteSimple2(CPUState* ctx) { card_sprite_simple(ctx, 0xE); }

/* =====================================================================================
 * 0x80225094  PSO3_CardDraw_DrawCardSpriteSimple3  (89 instructions)
 * Simple card-sprite draw of kind 0xC; see card_sprite_simple.
 * ===================================================================================== */
void port_CardDraw_DrawCardSpriteSimple3(CPUState* ctx) { card_sprite_simple(ctx, 0xC); }

/* =====================================================================================
 * 0x802253F4  PSO3_AeTimeline_DrawNodeWithParticle  (82 instructions)
 * r3 = the node, r5 = flags (top nibble = particle kind, low halfword = particle number). Builds a record at
 * sp+0x18 (0x8022553C(record, node)), packs the node's colour floats (x255) and asks 0x80224EDC(kind, colour) for
 * a colour; its four bytes become four floats in sp+8..sp+0x14 (each / 255), which 0x80035654(sp+0x2C, floats)
 * stores, and finally 0x80250564(record, number) runs. Frame 0xC0.
 * ===================================================================================== */
void port_AeTimeline_DrawNodeWithParticle(CPUState* ctx)
{
    const u32 node = ctx->gpr[3], flags = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0xC0);
    guest_call(ctx, PSO3_Struct60_Copy_8022553C, sp + STK_NODE_REC, node);
    const float k255 = g_f32(ctx, G_F32_255_0_313C);                             /* f32 255.0 */
    const u32 color = pack_color(ctx, node, k255);
    const u32 res = guest_call(ctx, PSO3_Color_Modulate_Thunk_80224EDC, (flags >> 28) & 0xFu, color);
    const f64 magic = read_f64(ctx, 0x80420000u + (u32)(s32)-0x6880);
    /* the four colour bytes become floats 0..1 */
    w_f32(ctx, sp + STK_RGBA, (float)(magic_f((res >> 24) & 0xFFu, magic) / k255));
    w_f32(ctx, sp + STK_RGBA_G, (float)(magic_f((res >> 16) & 0xFFu, magic) / k255));
    w_f32(ctx, sp + STK_RGBA_B, (float)(magic_f((res >> 8) & 0xFFu, magic) / k255));
    w_f32(ctx, sp + STK_RGBA_A, (float)(magic_f(res & 0xFFu, magic) / k255));
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, sp + STK_PARTICLE_DST, sp + STK_RGBA);
    ctx->gpr[3] = guest_call(ctx, PSO3_AeTimeline_DrawNode_80250564, sp + STK_NODE_REC, (u32)(s32)(int16_t)(flags & 0xFFFFu));
    port_frame_leave(ctx, 0xC0);
}

/* =====================================================================================
 * 0x802255C4  PSO3_BattleRes_GetLazy  (44 instructions)
 * r3 = resource number (0xB..0x10), r4 = create flag. Without the resource manager (r13-0x4488) or for a number
 * outside that range answers 0. Slot = manager + (number - 0xB) * 4 + 0x144; an empty slot is filled with
 * 0x802E5010(manager, id from the table at 0x80477420) when the flag is set and the flags word of the table at
 * 0x8047743C has bits 1 and 2 set. Returns the slot's content.
 * ===================================================================================== */
void port_BattleRes_GetLazy(CPUState* ctx)
{
    const s32 num = (s32)ctx->gpr[3];
    const u32 create = ctx->gpr[4];
    const u32 mgr = g_u32(ctx, G_GAME_SPRITE_VIEW);
    if (mgr == 0 || num < RES_FIRST || num >= RES_END) { ctx->gpr[3] = 0; return; }
    const u32 off = (u32)(num - RES_FIRST) * 4;
    /* an empty slot is created on request when the resource's flags allow it */
    if (g_u32(ctx, mgr + off + RMGR_RES_SLOTS) == 0 && create != 0) {
        const u32 fl = g_u32(ctx, RES_FLAGS_TABLE + off);
        if ((fl & RES_FLAG_LAZY) && (fl & RES_FLAG_EXISTS)) {
            const u32 r = guest_call(ctx, PSO3_TmpBuf_AcquireCardARamA2, mgr, g_u32(ctx, RES_IDS_TABLE + off));
            g_w32(ctx, g_u32(ctx, G_GAME_SPRITE_VIEW) + off + RMGR_RES_SLOTS, r);
        }
    }
    ctx->gpr[3] = g_u32(ctx, g_u32(ctx, G_GAME_SPRITE_VIEW) + off + RMGR_RES_SLOTS);
}

/* =====================================================================================
 * 0x80225688  PSO3_TCardModTex_Render  (129 instructions)
 * r3 = this (the queued-draw list: pointer array at +0x124, count at +0x128). Sorts the queued entries by the
 * float at +0x10 (descending: an entry with a larger value moves before a smaller one, restarting the pass after
 * every swap), then draws each by its kind (word at +0x20 and +0x18): kinds >= 0x12 call the object's virtual
 * method +0x10 (0x15 frees through 0x80134750 and reopens 0x800FB938), kinds 0..0x11 with a nonnegative +0x18
 * draw a sprite (0x80226418), and the others run the scissor / 3D variants (0x80338AAC / 0x80338A1C /
 * 0x800A2F14 / 0x800523B4). Finally clears +0x11C and +0x128, runs 0x800FB95C and sets r13-0x4498 = 1.
 * Frame 0x40.
 * ===================================================================================== */
void port_TCardModTex_Render_bat6(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    guest_call(ctx, PSO3_Fog_Disable_800FB938);

    /* sort the queued entries by their depth key (restart after every swap) */
    bool swapped = true;
    while (swapped) {
        swapped = false;
        const s32 n = g_s32(ctx, self + RMGR_DRAW_COUNT);
        for (s32 i = 1; i < n; i++) {
            const u32 arr = g_u32(ctx, self + RMGR_DRAW_PTRS);
            const u32 a = g_u32(ctx, arr + 4 * (u32)i);
            const u32 b = g_u32(ctx, arr + 4 * (u32)(i - 1));
            if (g_f32(ctx, a + QDRAW_DEPTH) < g_f32(ctx, b + QDRAW_DEPTH)) {
                g_w32(ctx, arr + 4 * (u32)i, b);
                g_w32(ctx, g_u32(ctx, self + RMGR_DRAW_PTRS) + 4 * (u32)(i - 1), a);
                swapped = true;
                break;
            }
        }
    }

    /* draw every entry by its kind */
    for (s32 j = 0; j < g_s32(ctx, self + RMGR_DRAW_COUNT); j++) {
        const u32 e = g_u32(ctx, g_u32(ctx, self + RMGR_DRAW_PTRS) + 4 * (u32)j);
        const s32 kind = g_s32(ctx, e + QDRAW_KIND), sub = g_s32(ctx, e + QDRAW_SUB);
        if (kind >= 0 && sub >= 0) {
            if (kind >= QDRAW_KIND_OBJECT) {
                if (kind == QDRAW_KIND_CHILDREN) {
                    guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, e));
                    guest_call(ctx, PSO3_Fog_Disable_800FB938);
                } else {
                    const u32 obj = g_u32(ctx, e);
                    guest_call(ctx, g_u32(ctx, g_u32(ctx, obj) + QOBJ_VF_DRAW), obj);
                }
            } else {
                /* a sprite: scale in f1 / f2 */
                g_w32(ctx, sp + STK_DRAW_ARG0, 0);
                g_w32(ctx, sp + STK_DRAW_ARG1, 1);
                g_w32(ctx, sp + STK_DRAW_ARG2, 0);
                setf(ctx, 1, g_f32(ctx, e + QDRAW_SCALE_X));
                setf(ctx, 2, g_f32(ctx, e + QDRAW_SCALE_Y));
                guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, e + QDRAW_POS, g_u32(ctx, e + QDRAW_COLOR), (u32)kind, (u32)sub, g_u32(ctx, e + QDRAW_FLAG_1C), 0u, 0u, 0u);
            }
        } else if (kind >= 0) {
            /* text with an optional clip rectangle: save the scissor, set the clip, draw, restore */
            const u32 clip = g_u32(ctx, e + QDRAW_CLIP);
            if (clip != 0) {
                guest_call(ctx, SDK_GXGetScissor, sp + STK_SAVED_SCISSOR_X, sp + STK_SAVED_SCISSOR_Y, sp + STK_SAVED_SCISSOR_W, sp + STK_SAVED_SCISSOR_H);
                guest_call(ctx, SDK_GXSetScissor, g_u32(ctx, clip + SCISSOR_X), g_u32(ctx, clip + SCISSOR_Y), g_u32(ctx, clip + SCISSOR_W), g_u32(ctx, clip + SCISSOR_H));
            }
            const u32 e2 = g_u32(ctx, g_u32(ctx, self + RMGR_DRAW_PTRS) + 4 * (u32)j);
            setf(ctx, 1, g_f32(ctx, e2 + QDRAW_POS));
            setf(ctx, 2, g_f32(ctx, e2 + QDRAW_POS_Y));
            setf(ctx, 3, g_f32(ctx, e2 + QDRAW_DEPTH));
            guest_call(ctx, PSO3_Font_DrawString_Thunk, g_u32(ctx, e2 + QDRAW_OBJECT), g_u32(ctx, e2 + QDRAW_COLOR));
            const u32 e3 = g_u32(ctx, g_u32(ctx, self + RMGR_DRAW_PTRS) + 4 * (u32)j);
            if (g_u32(ctx, e3 + QDRAW_CLIP) != 0)
                guest_call(ctx, SDK_GXSetScissor, g_u32(ctx, sp + STK_SAVED_SCISSOR_X), g_u32(ctx, sp + STK_SAVED_SCISSOR_Y), g_u32(ctx, sp + STK_SAVED_SCISSOR_W), g_u32(ctx, sp + STK_SAVED_SCISSOR_H));
        } else {
            /* small-font text */
            setf(ctx, 1, g_f32(ctx, e + QDRAW_POS));
            setf(ctx, 2, g_f32(ctx, e + QDRAW_POS_Y));
            setf(ctx, 3, g_f32(ctx, e + QDRAW_DEPTH));
            guest_call(ctx, PSO3_FontSmall_DrawString, g_u32(ctx, e + QDRAW_COLOR), g_u32(ctx, e + QDRAW_OBJECT));
        }
    }
    /* empty the list */
    g_w32(ctx, self + RMGR_FIELD_11C, 0);
    g_w32(ctx, self + RMGR_DRAW_COUNT, 0);
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    g_w32(ctx, SMALL_DATA(-0x4498), 1);
    port_frame_leave(ctx, 0x40);
}

/* =====================================================================================
 * 0x80225C00  PSO3_TCardModTex_ReleaseFinishedAeObjects  (38 instructions)
 * r3 = this. For the six slots 0xB..0x10 whose flags word in the table at 0x8047743C has bit 1 set and whose
 * object (this + (n - 0xB) * 4 + 0x144) exists and has finished (0x80250128 answers 0): deletes the object
 * through its virtual destructor (vtable +0x18, slot +8, flag 1) and clears the slot.
 * ===================================================================================== */
void port_TCardModTex_ReleaseFinishedAeObjects(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    for (u32 n = RES_FIRST; n < RES_END; n++) {
        const u32 off = (n - RES_FIRST) * 4;
        if (!(g_u32(ctx, RES_FLAGS_TABLE + off) & RES_FLAG_EXISTS)) continue;
        const u32 slot = off + RMGR_RES_SLOTS;
        u32 obj = g_u32(ctx, self + slot);
        if (obj == 0) continue;
        if (guest_call(ctx, PSO3_TAeObject_Get_1C, obj) != 0) continue;
        obj = g_u32(ctx, self + slot);
        if (obj != 0)
            guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + AEOBJ_VTABLE) + AEOBJ_VF_DTOR), obj, 1u);
        g_w32(ctx, self + slot, 0);
    }
}

/* =====================================================================================
 * 0x80226B48  PSO3_BattleUi_QueueFx12  (59 instructions)
 * r3 = the effect object. Needs bit 0 of r13-0x3214 and the resource manager (r13-0x4488) with fewer than 0x80
 * queued entries (count at +0x128), else returns 0. Fills the next 0x2C-byte entry of the array at +0x120: its
 * first 12 bytes from a local (0, 0, 0x8024F2D8(effect)), the object at +0, kind 0x12 at +0x20, 0 at +0x18, and
 * appends a pointer to it in the pointer array at +0x124. Returns 1. Frame 0x30.
 * ===================================================================================== */
void port_BattleUi_QueueFx12(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3];
    if (!(g_u32(ctx, G_NJ_DRAW_MODE) & 1)) { ctx->gpr[3] = 0; return; }
    const u32 mgr = g_u32(ctx, G_GAME_SPRITE_VIEW);
    if (mgr == 0) { ctx->gpr[3] = 0; return; }
    const u32 n = g_u32(ctx, mgr + RMGR_DRAW_COUNT);
    if ((s32)n >= QDRAW_MAX) { ctx->gpr[3] = 0; return; }
    const u32 sp = port_frame_enter(ctx, 0x30);
    const float zero = g_f32(ctx, G_F32_ZERO_3130);                             /* f32 0.0 */
    /* the local vector (0, 0, effect depth) is the entry's position */
    w_f32(ctx, sp + STK_FX_VEC_X, zero);
    w_f32(ctx, sp + STK_FX_VEC_Y, zero);
    guest_call(ctx, PSO3_Object_GetFloat20_8024F2D8, obj);
    w_f32(ctx, sp + STK_FX_VEC_Z, getf(ctx, 1));
    const u32 off = n * QDRAW_SIZE;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, g_u32(ctx, g_u32(ctx, G_GAME_SPRITE_VIEW) + RMGR_DRAW_ENTRIES) + off + QDRAW_POS, sp + STK_FX_VEC_X);
    /* fill the entry: object, kind 0x12, sub id 0 */
    u32 ent = g_u32(ctx, g_u32(ctx, G_GAME_SPRITE_VIEW) + RMGR_DRAW_ENTRIES) + off;
    g_w32(ctx, ent + QDRAW_OBJECT, obj);
    g_w32(ctx, ent + QDRAW_KIND, QDRAW_KIND_OBJECT);
    g_w32(ctx, ent + QDRAW_SUB, 0);
    /* count it and append its pointer to the pointer array */
    const u32 m = g_u32(ctx, G_GAME_SPRITE_VIEW);
    g_w32(ctx, m + RMGR_DRAW_COUNT, g_u32(ctx, m + RMGR_DRAW_COUNT) + 1);
    const u32 m2 = g_u32(ctx, G_GAME_SPRITE_VIEW);
    g_w32(ctx, g_u32(ctx, m2 + RMGR_DRAW_PTRS) + n * 4, g_u32(ctx, m2 + RMGR_DRAW_ENTRIES) + off);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 * 0x80228DEC  PSO3_BattleTable_GetEntry8  (65 instructions)
 * r3 = an entry, r4 = a flag. With the battle table (r13-0x4450) present: unless its word +0x44 is 7 or the flag
 * is 0, multiplies the four floats at entry+0x34..+0x40 by the table float +0x48; always multiplies the four
 * floats at entry+0x24..+0x30 by the table float +0x50. Then runs 0x8001DB4C and, if 0x801DF278 answers a
 * pointer, 0x801DF174(pointer, entry, flag).
 * ===================================================================================== */
void port_BattleTable_GetEntry8(CPUState* ctx)
{
    const u32 entry = ctx->gpr[3], flag = ctx->gpr[4];
    u32 tab = g_u32(ctx, G_CURRENT_TCGAME);
    if (tab == 0) return;
    /* scale the two groups of four entry floats by the table's factors */
    if (g_s32(ctx, tab + BTAB_MODE) != 7 && flag != 0) {
        for (u32 off = BTAB_ENTRY_A; off <= BTAB_ENTRY_A_LAST; off += 4) {
            const float m = g_f32(ctx, g_u32(ctx, G_CURRENT_TCGAME) + BTAB_SCALE_A);
            w_f32(ctx, entry + off, (float)(g_f32(ctx, entry + off) * m));
        }
    }
    for (u32 off = BTAB_ENTRY_B; off <= BTAB_ENTRY_B_LAST; off += 4) {
        const float m = g_f32(ctx, g_u32(ctx, G_CURRENT_TCGAME) + BTAB_SCALE_B);
        w_f32(ctx, entry + off, (float)(g_f32(ctx, entry + off) * m));
    }
    guest_call(ctx, PSO3_Global_GetSignedHalf5da0);
    const u32 p = guest_call(ctx, PSO3_Table8046d298_Get8);
    if (p != 0) guest_call(ctx, PSO3_Stub_NoOp_Thunk, p, entry, flag);
}

/* =====================================================================================
 * 0x8022940C  PSO3_StageTable_GetSceneCullFlags  (11 instructions)
 * Takes the current scene number (0x802304C4) and returns the first word of its 0x20-byte row in the stage table
 * at r13-0x4458.
 * ===================================================================================== */
void port_StageTable_GetSceneCullFlags(CPUState* ctx)
{
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4);
    ctx->gpr[3] = g_u32(ctx, g_u32(ctx, G_STAGE_SCENE_TABLE) + (scene << 5));
}

/* =====================================================================================
 * 0x80229554  PSO3_Battle_GetTimeRemaining  (52 instructions)
 * Without a battle table (r13-0x4450) returns 0. The turn limit byte at 0x804D718C (0x804D7068 + 0x124) of 0, or
 * our seat (r13-0x5BB8) >= 4, means "no limit": 0x83D60. Otherwise the limit is byte * 300 * (0x19 if
 * 0x8000E8D8() is nonzero, else 0x1E); if the elapsed word at table +0x160 exceeds it the answer is 0, else
 * limit - elapsed (0x8000E8D8 is asked again for the second value).
 * ===================================================================================== */
void port_Battle_GetTimeRemaining(CPUState* ctx)
{
    const u32 base = G_LIVE_TCARD_DEMO_RECORD;
    if (g_u32(ctx, G_CURRENT_TCGAME) == 0) { ctx->gpr[3] = 0; return; }
    if (g_s8(ctx, base + DEMO_TURN_LIMIT) == 0 || g_s32(ctx, G_GAME_HUD_SEAT) >= 4) { ctx->gpr[3] = 0x83D60u; return; }
    u32 per = (guest_call(ctx, PSO3_Video_IsModeFlag_8000E8D8) != 0) ? 0x19u : 0x1Eu;
    u32 lim = (u32)g_s8(ctx, base + DEMO_TURN_LIMIT) * (per * 0x12Cu);
    if (g_u32(ctx, g_u32(ctx, G_CURRENT_TCGAME) + BTAB_ELAPSED) > lim) { ctx->gpr[3] = 0; return; }
    per = (guest_call(ctx, PSO3_Video_IsModeFlag_8000E8D8) != 0) ? 0x19u : 0x1Eu;
    lim = (u32)g_s8(ctx, base + DEMO_TURN_LIMIT) * (per * 0x12Cu);
    ctx->gpr[3] = lim - g_u32(ctx, g_u32(ctx, G_CURRENT_TCGAME) + BTAB_ELAPSED);
}

/* =====================================================================================
 * 0x80229990  PSO3_TCGame_ApplySceneLight  (8 instructions)
 * A tail call: runs 0x8008ECB8 with the caller's own arguments and returns its result.
 * ===================================================================================== */
void port_TCGame_ApplySceneLight(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_Light_ApplySceneLight_8008ECB8, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], ctx->gpr[9], ctx->gpr[10]);
}
