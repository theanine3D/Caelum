/* Battle batch 2e: frame drawing, replicated card state and stat helpers.
 * Guest PAL memory/call ordering. Rendering/allocation/event services have host
 * effects; replay proof is required before staging. */
#include "port.h"
#include "leafops.h"

/* Field offsets of the objects handled in this file. */
enum {
    /* battle event packet (wire layout after byte swap) */
    BEVT_ROUTE = 0x8,        /* RoutedNotify: route/seat word */
    BEVT_KIND = 0xC,         /* RoutedNotify: signed event kind byte */
    BEVT_NOTIFY_MODE = 0xD,  /* RoutedNotify: 0 none, 1 broadcast only, else broadcast then local */
    BEVT_SEAT = 0x8,         /* seat index (s16 or s8 depending on packet) */
    BEVT_SLOT = 0x9,         /* card slot, -1 = all */
    BEVT_PAYLOAD = 0xC,      /* first payload byte */
    BEVT_STATE_FLAG = 0x13,  /* ApplyPlayerState: new phase-three flag byte */
    BEVT_SLOT_MASK = 0xA,    /* InvalidateCardSlots: u16 bit mask of nine slots */
    BEVT_HEAD_ID = 0x10,     /* ApplyCardSlotHeadA: s16, -1 = reset slot */
    /* player object (G_PLAYER_TABLE entries) */
    BCLIENT_RECORDS = 0x8C,   /* array of 16 sentinel records */
    BCLIENT_RECORD_STRIDE = 0x10,
    PLAYER_STATE_REC = 0x38,   /* event state record */
    PLAYER_PHASE_FLAG = 0x3F,  /* signed byte inside the state record */
    BCLIENT_CARDSTATES = 0x1E4, /* nine card states */
    BCLIENT_CARDSTATE_STRIDE = 0x100,
    BCLIENT_CARDREFS = 0xAE4,   /* nine card references */
    BCLIENT_CARDREF_STRIDE = 0x74,
    /* G_PLAYER_VALID entries (player status records) */
    PLAYERREC_FLAG_B = 0x12,   /* u8 set to 1 on the phase-three transition */
    PLAYERREC_SIZE = 0x14,
    /* card definition record */
    CARDREC_TYPE = 0x44,       /* card type byte (0..3 valid wildcard types) */
    CARDREC_AP = 0x4F,         /* s8 attack power (fallback of GetRange) */
    CARDREC_TP = 0x53,         /* s8 tech power (fallback of GetStat53) */
    CARDREC_ATTRS = 0x58,      /* eight attribute bytes */
    CARDREC_ATTRS_B = 0x60,    /* eight attribute bytes of the compared record */
    CARDREC_ABILITIES = 0x68,  /* eight ability bytes */
    /* card DB node */
    CARDNODE_VTABLE = 0x18,
    CARDNODE_RECORD = 0x1C,
    CARDNODE_STATS = 0x64,     /* four packed stat fields, 4 bytes apart */
    CARDNODE_PRESET = 0x8C,    /* six-word attribute preset copy */
    CARDNODE_PACKED = 0x9C,    /* packed word, preset index in bits 8..11 */
    /* scripted camera */
    SCAM_POS = 0xCC,           /* eye vec3, then target vec3 at 0xD8 */
    SCAM_TARGET = 0xD8,
    CAMCARD_NEW_A = 0x120,
    CAMCARD_NEW_B = 0x138,
    SCAM_EASE_EYE = 0x100,     /* f32 ease factor for the eye */
    SCAM_EASE_TARGET = 0x104,  /* f32 ease factor for the target */
    /* frame / animation objects */
    LIVE_BYTE_22 = 0x22,       /* live card state: s8 preferred by GetRange */
    LIVE_BYTE_23 = 0x23,       /* live card state: s8 preferred by GetStat53 */
    AEVT_UPDATE = 0xC,         /* Ae object vtable slot: update(obj) */
    DODAI_VTABLE = 0x88,
    DODAI_ANIMATION = 0x90,
    AELAYER_EMBEDDED = 0x1C,
    AELAYER_FLAGS = 0x20,
    /* battle HUD (ClosePanel) */
    HUD_PANEL_AD_LINE = 0xA4,  /* TAdDrawLineTask panel: closed by setting flag 4 */
    HUD_PANEL_AC = 0xAC,       /* AC panels: refuse to close while busy unless forced */
    /* knockback smoke effect */
    SMOKE_AGE = 0x1C,          /* ticks since spawn */
    SMOKE_CREATURE = 0x20,     /* creature whose position is sampled */
    SMOKE_MAX_AGE = 15,
    STK_SMOKE_POS = 0x8,       /* vec3: creature position */
    STK_SMOKE_CONV_HI = 0x18, /* magic double high word */
    STK_SMOKE_CONV_LO = 0x1C, /* magic double low word */
    SMOKE_PARTICLE_ID = 0xF3,
    /* sentinel-terminated action record */
    ACTION_SEAT = 0x0,         /* s16 seat */
    ACTION_BASE_CARD = 0x4,    /* s16 base card id */
    ACTION_CARD_LIST = 0x50,   /* s16 card ids, terminated by -1 */
    /* kind-dispatch table: entries of {s16 kind, handler at +4}, ended by a negative kind */
    DISPATCH_PACKET_KIND = 0x4, /* s8 kind inside the packet */
    DISPATCH_ENTRY_FN = 0x4,
    DISPATCH_ENTRY_SIZE = 0x8,
    CARDSTATE_HEAD_SIZE = 0x70, /* bytes copied by ApplyCardSlotHeadA */
    CSTAT_KIND = 0x2,          /* packed stat: s8 kind (value / 1000) */
    CSTAT_VALUE = 0x3,         /* packed stat: s8 magnitude */
    /* ability record */
    ABREC_TYPE = 0x44,         /* record type byte */
    ABREC_FLAG_8F = 0x8F,      /* must be zero for the thunk to succeed */
    /* card sprite draw: stack arguments */
    STK_SPRITE_ARG0 = 0x8,
    STK_SPRITE_ARG1 = 0xC,
    STK_SPRITE_ARG2 = 0x10,
    /* Fujiyaji logo draw: stack slots */
    STK_LOGO_RGBA = 0x8,       /* r,g,b,a floats at +0, +4, +8, +0xC */
    STK_LOGO_G = 0xC,
    STK_LOGO_B = 0x10,
    STK_LOGO_A = 0x14,
    STK_LOGO_NJSTATE = 0x18,   /* Nj state save object */
};
#define CARD_FINDINDEX_NONE (-1)
#define SMOKE_RAND_BIAS 0x80000000u /* rand ^ bit31: signed-to-double conversion trick */
#define SMOKE_DOUBLE_HI 0x43300000  /* high word of the 2^52 magic double */
#define SMOKE_MAGIC_DOUBLE_ADDR G_SMOKE_MAGIC_DOUBLE_ADDR /* f64 2^52 + 2^31 style conversion constant */
#define SMOKE_SCALE_POOL (GUEST_R2 - 0x3F40) /* f32 3.0517578125e-05 (2^-15): random scale */
#define SMOKE_CHANCE_POOL (GUEST_R2 - 0x3F3C) /* f32 0.2: emit probability */
#define LOGO_HALF_POOL (GUEST_R2 - 0x420C)  /* f32 0.5 */
#define LOGO_FACTOR_POOL (GUEST_R2 - 0x41C0) /* f32 0.4 */
#define SDA_BATTLE_ROUTE SMALL_DATA(-0x442C)  /* u32: route of the local HUD seat */
#define SDA_PHASE3_CALLBACKS SMALL_DATA(-0x6D2C) /* zero-terminated callback list */
#define SDA_CAM_EASE_TOLERANCE SMALL_DATA(-0x6CA0) /* f32 distance tolerance */
#define LOGO_SCALE_SDA SMALL_DATA(-0x6D8C)   /* f32 0.7: logo scale */
#define F32_ONE_POOL (GUEST_R2 - 0x4208)     /* f32 1.0 */
#define LOGO_TEXLIST G_LOGO_TEXLIST
#define LOGO_MODEL G_LOGO_MODEL
#define NJ_RENDER_BITS_ENABLED 0x10
#define NJ_RENDER_BITS_DISABLED 0x810
#define NJ_RENDER_CLEAR_BITS 0x220u
#define NJ_ATTR_ALL 0xFFFFFFFFu
#define NJ_ATTR_FLAG_800 0x800
#define BOARD_HEIGHT_ADDR G_BOARD_HEIGHT_ADDR /* s16 board height (G_GAME_BOARD_DIMS is the width) */
#define CARDSPRITE_FLAG_MASK 0x07FFFFFFu
#define CARDSPRITE_MODE 0x10
#define DRAWCB_VARIANT_SHIFT 12
#define DRAWCB_VALUE_LIMIT 99
#define CARDNODE_VTABLE_ADDR G_CARDNODE_VTABLE_ADDR
#define CARDNODE_PRESET_TABLE G_CARDNODE_PRESET_TABLE /* 24-byte presets, indexed from 1 */
#define NOTIFY_CALLBACK_LIST G_NOTIFY_CALLBACK_LIST  /* zero-terminated list of callbacks */
static void set_fpr_single(CPUState* ctx, unsigned reg, f64 value)
{
    ctx->fpr[reg] = (f64)(f32)value; ctx->ps1[reg] = ctx->fpr[reg];
}

/** 8022BC68 PSO3_BattleEvent_RoutedNotify (52): dispatch signed event
 * kind to the ordered callback list, then refresh the locally owned route. */
void port_BattleEvent_RoutedNotify(CPUState* ctx)
{
    u32 packet = ctx->gpr[3], route = g_u32(ctx, packet + BEVT_ROUTE);
    s32 kind = (s8)g_u8(ctx, packet + BEVT_KIND);
    /* mode != 0: call every registered callback with the mode as third argument */
    if ((s8)g_u8(ctx, packet + BEVT_NOTIFY_MODE)) {
        for (u32 i = 0, fn; (fn = g_u32(ctx, NOTIFY_CALLBACK_LIST + i)); i += 4)
            guest_call(ctx, fn, route, kind, (s32)(s8)g_u8(ctx, packet + BEVT_NOTIFY_MODE));
        if (g_u8(ctx, packet + BEVT_NOTIFY_MODE) == 1) return;
    }
    /* route addressed to the local HUD seat: remember it and notify with mode 0 */
    if ((route & 3) == g_u32(ctx, G_GAME_HUD_SEAT)) {
        g_w32(ctx, SDA_BATTLE_ROUTE, route);
        for (u32 i = 0, fn; (fn = g_u32(ctx, NOTIFY_CALLBACK_LIST + i)); i += 4)
            guest_call(ctx, fn, route, kind, 0);
    }
    guest_call(ctx, PSO3_Battle_RefreshAllPlayers);
}
/** 8022D368 PSO3_BattleEvent_ApplyPlayerRecords16 (39): swap packet,
 * copy sixteen records for a valid seat, mark dirty and refresh. */
void port_BattleEvent_ApplyPlayerRecords16(CPUState* ctx)
{
    u32 packet = ctx->gpr[3]; guest_call(ctx, PSO3_ByteSwap16At2And16Alt9, packet);
    s32 seat = g_s16(ctx, packet + BEVT_SEAT); if (seat < 0 || seat >= 4) return;
    u32 player = g_u32(ctx, G_PLAYER_TABLE + seat * 4);
    if (player) {
        for (u32 i = 0; i < 16; ++i)
            guest_call(ctx, PSO3_Record14_Copy, player + BCLIENT_RECORDS + i * BCLIENT_RECORD_STRIDE, packet + BEVT_PAYLOAD + i * BCLIENT_RECORD_STRIDE);
        g_w32(ctx, G_BATTLE_SEAT_RECORDS_APPLIED + seat * 4, 1);
    }
    guest_call(ctx, PSO3_Battle_RefreshAllPlayers);
}
/** 8022D5DC PSO3_BattleEvent_ApplyPlayerState (58): apply state and
 * notify seat callbacks on the phase-three zero-to-nonzero transition. */
void port_BattleEvent_ApplyPlayerState(CPUState* ctx)
{
    u32 packet = ctx->gpr[3]; guest_call(ctx, PSO3_ByteSwap16At2And16Alt15, packet);
    s32 seat = g_s16(ctx, packet + BEVT_SEAT); if (seat < 0 || seat >= 4) return;
    u32 player = g_u32(ctx, G_PLAYER_TABLE + seat * 4);
    if (player) {
        s32 old = (s8)g_u8(ctx, player + PLAYER_PHASE_FLAG);
        guest_call(ctx, PSO3_BattleEventRec_Copy, player + PLAYER_STATE_REC, packet + BEVT_PAYLOAD);
        if (g_u8(ctx, G_GAME_BATTLE_MODE_BYTE) == 3 && (s8)g_u8(ctx, packet + BEVT_STATE_FLAG) != old && old == 0) {
            g_w8(ctx, G_PLAYER_VALID + seat * PLAYERREC_SIZE + PLAYERREC_FLAG_B, 1);
            for (u32 i = 0, fn; (fn = g_u32(ctx, SDA_PHASE3_CALLBACKS + i)); i += 4)
                guest_call(ctx, fn, seat);
        }
    }
    g_w32(ctx, G_BATTLE_SEAT_STATE_APPLIED + seat * 4, 1); guest_call(ctx, PSO3_Battle_RefreshAllPlayers);
}
/** 80230940 PSO3_Card_AttrCompatible (79): r3/r4=records,r5=id,
 * r6=wildcard policy; test eight attributes with original special-case order. */
void port_Card_AttrCompatible(CPUState* ctx)
{
    u32 a = ctx->gpr[3], b = ctx->gpr[4], id = ctx->gpr[5], wild = ctx->gpr[6];
    if (!a) { ctx->gpr[3] = 0; return; }
    u32 ignore3 = guest_call(ctx, PSO3_Table_ContainsSortedId_802308C4, id, b) && !wild && g_u8(ctx, b + CARDREC_TYPE) == 2;
    if (b) {
        for (u32 i = 0; i < 8; ++i) {
            s32 attr = (s8)g_u8(ctx, b + CARDREC_ATTRS_B + i);
            if (!attr || (ignore3 && attr == 3)) continue;
            for (u32 j = 0; j < 8; ++j)
                if (attr == (s8)g_u8(ctx, a + CARDREC_ATTRS + j)) { ctx->gpr[3] = 1; return; }
        }
        if (wild) { s32 type = (s8)g_u8(ctx, b + CARDREC_TYPE); if (type < 0 || type > 3) wild = 0; }
        if (wild) for (u32 i = 0; i < 8; ++i)
            if ((s8)g_u8(ctx, a + CARDREC_ATTRS + i) == 3) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}
/** 80230A7C PSO3_Card_HasAnySharedAbility (30): null is compatible;
 * otherwise compare nonzero ability bytes across the two eight-byte lists. */
void port_Card_HasAnySharedAbility(CPUState* ctx)
{
    u32 a = ctx->gpr[3], b = ctx->gpr[4]; ctx->gpr[3] = 1;
    if (!a || !b) return;
    for (u32 i = 0; i < 8; ++i) {
        s32 attr = (s8)g_u8(ctx, a + CARDREC_ABILITIES + i); if (!attr) continue;
        for (u32 j = 0; j < 8; ++j) if (attr == (s8)g_u8(ctx, b + CARDREC_ABILITIES + j)) return;
    }
    ctx->gpr[3] = 0;
}
static void redecode2e(CPUState* ctx, u32 obj)
{
    for (u32 i = CARDNODE_STATS; i <= CARDNODE_STATS + 0xC; i += 4) guest_call(ctx, PSO3_CardStat_UnpackField, obj + i);
    u32 index = (g_u32(ctx, obj + CARDNODE_PACKED) >> 8) & 15;
    if (index) {
        u32 src = CARDNODE_PRESET_TABLE + (index - 1) * 0x18;
        for (u32 i = 0; i < 24; i += 4) g_w32(ctx, obj + CARDNODE_PRESET + i, g_u32(ctx, src + i));
        ctx->gpr[3] = 24;
    }
}
/** 8023D74C PSO3_CardDB_NodeRedecode (34): decode four stats and
 * optional six-word attribute preset selected by the packed record nibble. */
void port_CardDB_NodeRedecode(CPUState* ctx) { redecode2e(ctx, ctx->gpr[3]); }
/** 8023D7D4 PSO3_CardTable_InsertNode (44): construct base, copy record,
 * decode stats/preset, return constructed node. */
void port_CardTable_InsertNode(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], record = ctx->gpr[4], parent = ctx->gpr[5];
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, obj, parent); g_w32(ctx, obj + CARDNODE_VTABLE, CARDNODE_VTABLE_ADDR);
    guest_call(ctx, PSO3_CardRecord_Copy_801E98A0, obj + CARDNODE_RECORD, record); redecode2e(ctx, obj); ctx->gpr[3] = obj;
}
/** 8023D884 PSO3_CardStat_UnpackField (56): split signed decimal stat
 * into kind and signed byte magnitude, retaining unspecified kinds' byte. */
void port_CardStat_UnpackField(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; s32 value = g_s16(ctx, obj), kind = value / 1000;
    g_w8(ctx, obj + CSTAT_KIND, kind); value = g_s16(ctx, obj); s32 rem = value - value / 1000 * 1000;
    kind = (s8)g_u8(ctx, obj + CSTAT_KIND);
    if (rem == 999) {
        g_w8(ctx, obj + CSTAT_VALUE, 0);
        if (kind >= 1 && kind <= 4) g_w8(ctx, obj + CSTAT_KIND, kind + 4);
    } else if (kind >= 0 && kind <= 4) {
        g_w8(ctx, obj + CSTAT_VALUE, kind == 0 ? 0 : kind == 3 ? -rem : rem);
    }
}
/** 8023D964 PSO3_TCardDBNode_Dtor (22): destroy base and optionally
 * free the allocation, returning the original node. */
void port_TCardDBNode_Dtor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        g_w32(ctx, obj + CARDNODE_VTABLE, CARDNODE_VTABLE_ADDR); guest_call(ctx, PSO3_TObject_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, obj);
    }
    ctx->gpr[3] = obj;
}
/** 8025284C PSO3_TScriptedCamera_Mode4_EaseEyeAndTarget (63): return
 * true if both vectors are within tolerance; otherwise single-FMA ease them. */
void port_TScriptedCamera_Mode4_EaseEyeAndTarget(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, obj + SCAM_POS, obj + CAMCARD_NEW_A);
    set_fpr_single(ctx, 0, g_f32(ctx, SDA_CAM_EASE_TOLERANCE));
    if (ctx->fpr[1] <= ctx->fpr[0]) {
        guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, obj + SCAM_TARGET, obj + CAMCARD_NEW_B);
        set_fpr_single(ctx, 0, g_f32(ctx, SDA_CAM_EASE_TOLERANCE));
        if (ctx->fpr[1] <= ctx->fpr[0]) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
    for (u32 i = 0; i < 6; ++i) {
        u32 dest = obj + SCAM_POS + i * 4, src = obj + (i < 3 ? CAMCARD_NEW_A + i * 4 : CAMCARD_NEW_B + (i - 3) * 4);
        set_fpr_single(ctx, 0, g_f32(ctx, src)); set_fpr_single(ctx, 1, g_f32(ctx, dest));
        set_fpr_single(ctx, 2, g_f32(ctx, obj + (i < 3 ? SCAM_EASE_EYE : SCAM_EASE_TARGET)));
        set_fpr_single(ctx, 0, ctx->fpr[0] - ctx->fpr[1]);
        lf_fma(ctx, 0, 2, 0, 1, 1, 0, 0);
        g_w32(ctx, dest, lf_f32bits((f32)ctx->fpr[0]));
    }
}

/** 802545B4 PSO3_BattleHud_ClosePanel (82): r3=hud,r4=panel,r5=force;
 * close the selected panel, refusing busy AC panels unless forced. */
void port_BattleHud_ClosePanel(CPUState* ctx)
{
    u32 hud = ctx->gpr[3], panel = ctx->gpr[4], force = ctx->gpr[5];
    /* offset of the panel object per panel index (0 = none) */
    static const u32 offsets[15] = {0,0xA4,0xB4,0xB0,0xBC,0xA0,0xAC,0xAC,0xAC,0xAC,0xB8,0xB8,0xAC,0xA8,0xA8};
    if (panel <= 14 && offsets[panel]) {
        u32 offset = offsets[panel], obj = g_u32(ctx, hud + offset);
        if (obj) {
            if (offset == HUD_PANEL_AD_LINE) guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4, obj);
            else {
                if (offset == HUD_PANEL_AC) {
                    if (!force && guest_call(ctx, PSO3_Object_Check19, obj)) { ctx->gpr[3] = 0; return; }
                    obj = g_u32(ctx, hud + offset);
                }
                if (obj) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj); g_w32(ctx, hud + offset, 0); }
            }
        }
    }
    ctx->gpr[3] = 1;
}
/** 80255830 PSO3_TCardEfc_KnockbackSmoke_Update (35): lifetime fifteen
 * ticks; sample creature position and probabilistically emit smoke. */
void port_TCardEfc_KnockbackSmoke_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], sp = port_frame_enter(ctx, 0x20), age = g_u32(ctx, obj + SMOKE_AGE) + 1;
    /* age the effect; expire it after SMOKE_MAX_AGE ticks */
    g_w32(ctx, obj + SMOKE_AGE, age);
    if ((s32)age > SMOKE_MAX_AGE) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
    else {
        guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, g_u32(ctx, obj + SMOKE_CREATURE), sp + STK_SMOKE_POS, 0);
        /* int-to-double conversion of rand() via the 2^52 magic double (stack slots 0x18/0x1C) */
        u32 random = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + STK_SMOKE_CONV_LO, random ^ SMOKE_RAND_BIAS); g_w32(ctx, sp + STK_SMOKE_CONV_HI, SMOKE_DOUBLE_HI);
        ctx->fpr[3] = lf_f64(((u64)g_u32(ctx, SMOKE_MAGIC_DOUBLE_ADDR) << 32) | g_u32(ctx, SMOKE_MAGIC_DOUBLE_ADDR + 4));
        set_fpr_single(ctx, 1, g_f32(ctx, SMOKE_SCALE_POOL));
        ctx->fpr[2] = lf_f64(((u64)g_u32(ctx, sp + STK_SMOKE_CONV_HI) << 32) | g_u32(ctx, sp + STK_SMOKE_CONV_LO));
        set_fpr_single(ctx, 0, g_f32(ctx, SMOKE_CHANCE_POOL));
        set_fpr_single(ctx, 2, ctx->fpr[2] - ctx->fpr[3]); set_fpr_single(ctx, 1, ctx->fpr[1] * ctx->fpr[2]);
        /* emit a smoke particle when the scaled random value is below the 0.2 threshold */
        if (ctx->fpr[1] < ctx->fpr[0]) guest_call(ctx, PSO3_Particle_Create_800348C4, sp + STK_SMOKE_POS, SMOKE_PARTICLE_ID);
    }
    port_frame_leave(ctx, 0x20);
}
static void card_stat2e(CPUState* ctx, u32 live_offset, u32 record_offset)
{
    u32 context = ctx->gpr[3], id = ctx->gpr[4], rec = guest_call(ctx, PSO3_Card_GetLiveState, context, id);
    if (rec) ctx->gpr[3] = (s32)(s8)g_u8(ctx, rec + live_offset);
    else {
        rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, context, id);
        ctx->gpr[3] = rec ? (u32)(s32)(s8)g_u8(ctx, rec + record_offset) : 0;
    }
}
/** 80256F5C PSO3_Card_GetStat53 (26): prefer live stat23, fallback record53. */
void port_Card_GetStat53(CPUState* ctx) { card_stat2e(ctx, LIVE_BYTE_23, CARDREC_TP); }
/** 80256FC4 PSO3_Card_GetRange (26): prefer live stat22, fallback record4f. */
void port_Card_GetRange(CPUState* ctx) { card_stat2e(ctx, LIVE_BYTE_22, CARDREC_AP); }
/** 8025702C PSO3_Action_SumCardStat (73): sum selected stat over action
 * base, optional player leader, and the sentinel-terminated action-card list. */
void port_Action_SumCardStat(CPUState* ctx)
{
    u32 context = ctx->gpr[3], action = ctx->gpr[4];
    u32 kind = guest_call(ctx, PSO3_AbilityCtx_CondKindIsSpecial, context, action);
    if (kind != 1 && kind != 2) { ctx->gpr[3] = 0; return; }
    /* kind 1 sums range, kind 2 sums stat53 */
    u32 get = kind == 1 ? PSO3_Card_GetRange : PSO3_Card_GetStat53;
    s32 base = g_s16(ctx, action + ACTION_BASE_CARD);
    u32 sum = guest_call(ctx, get, context, base); s32 seat = g_s16(ctx, action + ACTION_SEAT);
    u32 state = guest_call(ctx, PSO3_Battle_IsPlayerSlotLive_ThunkC, context, seat);
    if (state == 0xFFFFFFFFu) { ctx->gpr[3] = 0; return; }
    if (state == 0 && (s16)guest_call(ctx, PSO3_TeamSlots_FindIndexById, context, base) == CARD_FINDINDEX_NONE) {
        u32 leader = guest_call(ctx, PSO3_Battle_IsPlayerSlotLive_ThunkD, context, seat);
        sum += guest_call(ctx, get, context, leader);
    }
    for (u32 ptr = action + ACTION_CARD_LIST; g_s16(ctx, ptr) != -1; ptr += 2)
        sum += guest_call(ctx, get, context, (s32)g_s16(ctx, ptr));
    ctx->gpr[3] = sum;
}
/** 80257234 PSO3_AbilityCtx_GetRecordById_Thunk3 (19): type4 with zero8f. */
void port_AbilityCtx_GetRecordById_Thunk3(CPUState* ctx)
{
    u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, ctx->gpr[3], ctx->gpr[4]);
    ctx->gpr[3] = rec && g_u8(ctx, rec + ABREC_TYPE) == 4 && !g_u8(ctx, rec + ABREC_FLAG_8F);
}
/** 802579B4 PSO3_Battle_IsPlayerSlotLive_ThunkC (21): query live seat's
 * state, otherwise return -1. */
void port_Battle_IsPlayerSlotLive_ThunkC(CPUState* ctx)
{
    u32 seat = ctx->gpr[4];
    if (guest_call(ctx, PSO3_Battle_IsPlayerSlotLive, ctx->gpr[3], seat))
        guest_call(ctx, PSO3_Object_Get20D, g_u32(ctx, G_PLAYER_TABLE + (u32)(s32)(s16)seat * 4));
    else ctx->gpr[3] = 0xFFFFFFFFu;
}
/** 80257A60 PSO3_Battle_IsPlayerSlotLive (26): signed-short seat bounds,
 * nonnull player and state different from -1. */
void port_Battle_IsPlayerSlotLive(CPUState* ctx)
{
    s32 seat = (s16)ctx->gpr[4]; u32 live = 0;
    if (seat >= 0 && seat < 4) {
        u32 player = g_u32(ctx, G_PLAYER_TABLE + seat * 4);
        if (player) live = guest_call(ctx, PSO3_Object_Get20D, player) != 0xFFFFFFFFu;
    }
    ctx->gpr[3] = live;
}
/** 80258AE4 PSO3_BattleEvent_DispatchByKind (31): descramble and trace,
 * then dispatch signed byte kind through a signed-short sentinel table. */
void port_BattleEvent_DispatchByKind(CPUState* ctx)
{
    u32 table = ctx->gpr[3], packet = ctx->gpr[4];
    guest_call(ctx, PSO3_Packet_Descramble, packet); guest_call(ctx, PSO3_Battle_PacketTraceHook, packet);
    s32 kind = (s8)g_u8(ctx, packet + DISPATCH_PACKET_KIND); u32 offset = 0;
    while (g_s16(ctx, table + offset) >= 0) {
        s32 entry = g_s16(ctx, table + offset);
        if (entry == kind) { guest_call(ctx, g_u32(ctx, table + offset + DISPATCH_ENTRY_FN), packet, table + offset, kind); return; }
        offset += DISPATCH_ENTRY_SIZE;
    }
    ctx->gpr[3] = offset;
}
/** 80258D18 PSO3_CostMap_ThresholdToRegion (51): clear output, then
 * include cells on the selected side of signed-byte threshold. */
void port_CostMap_ThresholdToRegion(CPUState* ctx)
{
    u32 costs = ctx->gpr[3], region = ctx->gpr[4], threshold = ctx->gpr[5], mode = ctx->gpr[6];
    /* clear the output region, then set every cell whose cost passes the threshold test */
    guest_call(ctx, PSO3_GridRegion_Clear, region);
    for (s32 y = 0; y < g_s16(ctx, BOARD_HEIGHT_ADDR); ++y)
        for (s32 x = 0; x < g_s16(ctx, G_GAME_BOARD_DIMS); ++x) {
            s32 cost = (s8)g_u8(ctx, costs + (u32)y + (u32)x * 16);
            if (mode == 1 ? cost <= (s32)threshold : cost >= (s32)threshold)
                guest_call(ctx, PSO3_GridRegion_SetBit, region, x, y);
        }
}

/** 8021D578 PSO3_TCAeFrmDodai_Dtor (22): r3=frame,r4=delete flag;
 * restore vtable, destroy frame base, optionally free, return object. */
void port_TCAeFrmDodai_Dtor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    if (obj) {
        g_w32(ctx, obj + DODAI_VTABLE, G_TCAEFRMDODAI_VTABLE); guest_call(ctx, PSO3_TCAeFrm_Dtor, obj, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, obj);
    }
    ctx->gpr[3] = obj;
}
/** 8021D5D0 PSO3_TCAeFrmDodai_Ctor (25): r3=frame,r4/r5=base arguments;
 * construct named base frame and enable its animation; return object. */
void port_TCAeFrmDodai_Ctor(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    guest_call(ctx, PSO3_TCAeFrm_Ctor, obj, a, b); g_w32(ctx, obj + DODAI_VTABLE, G_TCAEFRMDODAI_VTABLE);
    guest_call(ctx, PSO3_TCFrameItem_SetClassName, obj, obj, G_STR_TCAE_FRM_DODAI);
    u32 animation = g_u32(ctx, obj + DODAI_ANIMATION);
    if (animation) guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, animation, 1);
    ctx->gpr[3] = obj;
}
/** 80221548 PSO3_TCardAeLayer_Update (24): r3=layer; update embedded
 * animation and delete the layer when its auto-delete/end flags coincide. */
void port_TCardAeLayer_Update(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], embedded = obj + AELAYER_EMBEDDED;
    guest_call(ctx, g_u32(ctx, g_u32(ctx, embedded) + AEVT_UPDATE), embedded);
    if (guest_call(ctx, PSO3_CardObjFlags_Test80, embedded) && (g_u32(ctx, obj + AELAYER_FLAGS) & 8))
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
}
/** 802215A8 PSO3_TCardAeLayer_Render (11): queue embedded layer or null. */
void port_TCardAeLayer_Render(CPUState* ctx)
{
    u32 obj = ctx->gpr[3]; guest_call(ctx, PSO3_BattleUi_QueueFx12_80226B48, obj ? obj + AELAYER_EMBEDDED : 0);
}

/** 80224ADC PSO3_CardDraw_RegisterSlotA (22): r3/r4=layout arguments,
 * r5=index,r6=value,r7=variant; clamp value to[-99,99] and pack callback data. */
void port_CardDraw_RegisterSlotA(CPUState* ctx)
{
    u32 obj = ctx->gpr[3], arg = ctx->gpr[4], index = ctx->gpr[5], variant = ctx->gpr[7];
    s32 value = (s32)ctx->gpr[6]; if (value > DRAWCB_VALUE_LIMIT) value = DRAWCB_VALUE_LIMIT; if (value < -DRAWCB_VALUE_LIMIT) value = -DRAWCB_VALUE_LIMIT;
    u32 upper = (u16)((u32)(s32)(s16)index | (variant << DRAWCB_VARIANT_SHIFT));
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, obj, arg, PSO3_CardDraw_DrawSpriteSlotA, (upper << 16) | (u16)(s16)value);
}

/** 80226E28 PSO3_CardModTex_DrawFujiyajiLogo (80): r3=disabled,r4=seat;
 * draw colored movement arrow when enabled by renderer mask, restoring Ninja
 * state on every path. Retain intermediate state writes and per-channel scaling. */
void port_CardModTex_DrawFujiyajiLogo(CPUState* ctx)
{
    u32 disabled = ctx->gpr[3], seat = ctx->gpr[4], sp = port_frame_enter(ctx, 0x40);
    guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + STK_LOGO_NJSTATE);
    guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk2_80227048, seat, sp + STK_LOGO_RGBA);
    u32 mask = disabled ? 2 : 1;
    if (g_u32(ctx, G_NJ_DRAW_MODE) & mask) {
        u32 bits = g_u32(ctx, G_NJ_RENDER_MODE) | (disabled ? NJ_RENDER_BITS_DISABLED : NJ_RENDER_BITS_ENABLED);
        if (disabled) {
            set_fpr_single(ctx, 1, g_f32(ctx, sp + STK_LOGO_RGBA)); set_fpr_single(ctx, 0, g_f32(ctx, LOGO_HALF_POOL));
            set_fpr_single(ctx, 2, g_f32(ctx, sp + STK_LOGO_G)); set_fpr_single(ctx, 3, g_f32(ctx, LOGO_FACTOR_POOL));
            set_fpr_single(ctx, 4, ctx->fpr[1] * ctx->fpr[0]);
            set_fpr_single(ctx, 1, g_f32(ctx, sp + STK_LOGO_B)); set_fpr_single(ctx, 0, g_f32(ctx, sp + STK_LOGO_A));
            set_fpr_single(ctx, 2, ctx->fpr[2] * ctx->fpr[3]);
            set_fpr_single(ctx, 1, ctx->fpr[1] * ctx->fpr[3]); set_fpr_single(ctx, 0, ctx->fpr[0] * ctx->fpr[3]);
            g_w32(ctx, G_NJ_RENDER_MODE, bits);
            g_w32(ctx, sp + STK_LOGO_RGBA, lf_f32bits((f32)ctx->fpr[4])); g_w32(ctx, sp + STK_LOGO_G, lf_f32bits((f32)ctx->fpr[2]));
            g_w32(ctx, sp + STK_LOGO_B, lf_f32bits((f32)ctx->fpr[1])); g_w32(ctx, sp + STK_LOGO_A, lf_f32bits((f32)ctx->fpr[0]));
            g_w32(ctx, G_NJ_RENDER_MODE, bits & ~NJ_RENDER_CLEAR_BITS);
            guest_call(ctx, PSO3_Nj_SetConstantAttr_8038D51C, NJ_ATTR_ALL, NJ_ATTR_FLAG_800);
        } else {
            g_w32(ctx, G_NJ_RENDER_MODE, bits); g_w32(ctx, G_NJ_RENDER_MODE, bits & ~NJ_RENDER_CLEAR_BITS);
        }
        guest_call(ctx, PSO3_Nj_SetConstantMaterial_8038D528, sp + STK_LOGO_RGBA); guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, LOGO_TEXLIST);
        set_fpr_single(ctx, 1, g_f32(ctx, LOGO_SCALE_SDA));
        ctx->fpr[2] = ctx->fpr[1]; ctx->fpr[3] = ctx->fpr[1];
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0); guest_call(ctx, 0x80393AA4, LOGO_MODEL);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + STK_LOGO_NJSTATE, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x40);
}

/** 80226F68 PSO3_TCardModTex_DrawCardSpriteWithModulate (32): r3=sprite,
 * r4=color,r5=flags,r6=palette; modulate and draw, including three stack args. */
void port_TCardModTex_DrawCardSpriteWithModulate(CPUState* ctx)
{
    u32 sprite = ctx->gpr[3], color = ctx->gpr[4], flags = ctx->gpr[5], palette = ctx->gpr[6];
    u32 sp = port_frame_enter(ctx, 0x30), base = guest_call(ctx, PSO3_Table4_GetPtr74d0_802270A0, palette);
    color = guest_call(ctx, PSO3_Color_Modulate_80228548, base, color);
    set_fpr_single(ctx, 1, g_f32(ctx, F32_ONE_POOL)); ctx->fpr[2] = ctx->fpr[1];
    g_w32(ctx, sp + STK_SPRITE_ARG0, 0); g_w32(ctx, sp + STK_SPRITE_ARG1, 1); g_w32(ctx, sp + STK_SPRITE_ARG2, 0);
    guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sprite, color, CARDSPRITE_MODE, flags & CARDSPRITE_FLAG_MASK, 1, 0, 0, 0);
    port_frame_leave(ctx, 0x30);
}

/** 8022A77C PSO3_BattleEvent_InvalidateCardSlots (43): r3=packet;
 * swap wire fields, validate seat and reset both state/ref of nine masked slots. */
void port_BattleEvent_InvalidateCardSlots(CPUState* ctx)
{
    u32 packet = ctx->gpr[3]; guest_call(ctx, PSO3_ByteSwap16At2And16Alt38, packet);
    s32 seat = g_s8(ctx, packet + BEVT_SEAT);
    if (seat < 0 || seat >= 4) return;
    u32 player = g_u32(ctx, G_PLAYER_TABLE + (u32)seat * 4);
    if (!player) return;
    for (u32 i = 0; i < 9; ++i) {
        if (!(g_u16(ctx, packet + BEVT_SLOT_MASK) & (1u << i))) continue;
        guest_call(ctx, PSO3_CardState_ResetAndZero, player + BCLIENT_CARDSTATES + i * BCLIENT_CARDSTATE_STRIDE);
        guest_call(ctx, PSO3_CardRef_ResetAndZero, player + BCLIENT_CARDREFS + i * BCLIENT_CARDREF_STRIDE);
    }
}
/** 8022A8BC PSO3_BattleEvent_ApplyCardSlotB (57): r3=packet; validate seat/
 * slot(-1=all), copy/reset card reference and refresh players even if player absent. */
void port_BattleEvent_ApplyCardSlotB(CPUState* ctx)
{
    u32 packet = ctx->gpr[3]; guest_call(ctx, PSO3_ByteSwap16At2_Thunk31, packet);
    s32 seat = g_s8(ctx, packet + BEVT_SEAT);
    if (seat < 0 || seat >= 4) return;
    s32 slot = g_s8(ctx, packet + BEVT_SLOT);
    u32 player = g_u32(ctx, G_PLAYER_TABLE + (u32)seat * 4);
    if (slot < -1 || slot >= 9) return;
    if (player) {
        if (slot == -1) {
            for (u32 i = 0; i < 9; ++i) guest_call(ctx, PSO3_CardRef_Reset_8024E708, player + BCLIENT_CARDREFS + i * BCLIENT_CARDREF_STRIDE);
        } else {
            u32 dest = player + BCLIENT_CARDREFS + (u32)slot * BCLIENT_CARDREF_STRIDE;
            if (g_s16(ctx, packet + BEVT_PAYLOAD) != -1) guest_call(ctx, PSO3_ActionRec_Copy_801ECE78, dest, packet + BEVT_PAYLOAD);
            else guest_call(ctx, PSO3_CardRef_Reset_8024E708, dest);
        }
    }
    guest_call(ctx, PSO3_Battle_RefreshAllPlayers);
}
/** 8022A9A0 PSO3_BattleEvent_ApplyCardSlotHeadA (58): r3=packet; copy70-
 * byte state head or reset selected/all slots, then refresh player views. */
void port_BattleEvent_ApplyCardSlotHeadA(CPUState* ctx)
{
    u32 packet = ctx->gpr[3]; guest_call(ctx, PSO3_ByteSwap16At2And32Alt45, packet);
    s32 seat = g_s8(ctx, packet + BEVT_SEAT);
    if (seat < 0 || seat >= 4) return;
    s32 slot = g_s8(ctx, packet + BEVT_SLOT);
    u32 player = g_u32(ctx, G_PLAYER_TABLE + (u32)seat * 4);
    if (slot < -1 || slot >= 9) return;
    if (player) {
        if (slot == -1) {
            for (u32 i = 0; i < 9; ++i) guest_call(ctx, PSO3_CardState_Reset_8024E9E8, player + BCLIENT_CARDSTATES + i * BCLIENT_CARDSTATE_STRIDE);
        } else {
            u32 dest = player + BCLIENT_CARDSTATES + (u32)slot * BCLIENT_CARDSTATE_STRIDE;
            if (g_s16(ctx, packet + BEVT_HEAD_ID) != -1) guest_call(ctx, SDK_memmove, dest, packet + BEVT_PAYLOAD, CARDSTATE_HEAD_SIZE);
            else guest_call(ctx, PSO3_CardState_Reset_8024E9E8, dest);
        }
    }
    guest_call(ctx, PSO3_Battle_RefreshAllPlayers);
}
