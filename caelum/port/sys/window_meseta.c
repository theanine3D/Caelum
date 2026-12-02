/* Hot-function batch113 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch113.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Names used by the functions below: field offsets, stack slots, constants and tables (pass 2 of the readability cleanup). */
enum { TOBJECT_VTABLE = 0x18 };                 /* TObject: -> vtable */
enum { STK_I2D = 8, STK_I2D_LO = 0xC };         /* stack double for the int-to-float trick: high word, low word */
enum { STK_SAVED_FPR = 0x40 };                  /* 16-byte save slots of f24..f31 */
/* TWindowSubGameEnd */
/* TWindowSubGameEnd: state, parent window, constructor argument 4 (the window whose vtable method +0x24 is called), quit-prompt window */
enum { GAMEEND_STATE = 0x1C, GAMEEND_PARENT = 0x20, GAMEEND_ARG4 = 0x24, GAMEEND_PROMPT = 0x28 };
/* TWindowSubSymbolChatParts and its window parts */
enum { SYMCHAT_CELL_COUNT = 0x7A,               /* s16 number of grid cells */
       SYMCHAT_PTR_ARG7 = 0x7C, SYMCHAT_PTR_ARG8 = 0x80, SYMCHAT_PTR_ARG9 = 0x84,   /* -> the 7th / 8th / 9th SetFlagAndRect arguments */
       SYMCHAT_PARAM_RANGE_MIN = 0x40, SYMCHAT_PARAM_RANGE_MAX = 0x48 };            /* parameter block: f32 visible range */
enum { WINPART_X = 0xC, WINPART_Y = 0x10 };     /* window part: f32 position */
#define F64_INT_BIAS G_F64_INT_BIAS_803F37D0                /* f64 2^52 + 2^31: int-to-double conversion constant */
#define F32_8_0 CONST_POOL_BELOW(0x5860)        /* f32 8.0 */
#define F32_32_0 CONST_POOL_BELOW(0x5870)       /* f32 32.0 */
#define F32_40_0 CONST_POOL_BELOW(0x5894)       /* f32 40.0: grid pitch */
#define F32_9_0 CONST_POOL_BELOW(0x588C)        /* f32 9.0 */
#define F32_10_0 CONST_POOL_BELOW(0x5880)       /* f32 10.0 */
/* windows with two children */
enum { WINDOWPAIR_FIRST = 0x20, WINDOWPAIR_SECOND = 0x24 };   /* -> the two child windows (each may be null) */
/* TTecRaFoieEff */
enum { TECRAFOIEEFF_ID = 0x1C };                /* id byte */
#define TECRAFOIEEFF_VTABLE G_TECRAFOIEEFF_VTABLE         /* lis -0x7fba; addi 0x65b4 */
/* TAdChrSelBSlotGC */
enum { BSLOT_STATE = 0x1C, BSLOT_PREV_STATE = 0x20, BSLOT_FRAME = 0x24,   /* state index, previous state index, frames in the state */
       BSLOT_STATE_COUNT = 0x1E, BSLOT_PTMF_TABLE_SIZE = 0x168 };         /* 0x1E records of 12 bytes */
#define BSLOT_PTMF_TABLE G_BSLOT_PTMF_TABLE            /* lis -0x7fb9; addi -0x7760: member-function records per state (copied to 0x80468A08 on first use) */
#define BSLOT_INIT_FLAG SMALL_DATA(-0x4CD8)     /* byte: the record table was copied */
/* random-number constants (r2 pool) */
#define F32_0_0 CONST_POOL_BELOW(0x4868)        /* f32 0.0 */
#define F32_INV_32768 CONST_POOL_BELOW(0x4864)  /* f32 1/32768: scales rand() to 0..1 */
#define F32_0_5 CONST_POOL_BELOW(0x4858)        /* f32 0.5 */
/* the particle-motion record (same layout as nj_rndb.c): position vec3, velocity vec3, results, swirl values, mode */
enum { PMOT_POS = 0, PMOT_POS_Y = 4, PMOT_POS_Z = 8, PMOT_VEL = 0x0C, PMOT_VEL_Y = 0x10, PMOT_VEL_Z = 0x14,
       PMOT_RESULT_B = 0x24, PMOT_RESULT_A = 0x28, PMOT_SWIRL_A = 0x2C, PMOT_SWIRL_B = 0x30, PMOT_MODE = 0x34 };   /* swirl: the two random values filled by Rand_CallCRand */
/* TWaveEmitter */
enum { WAVEEMIT_VEC_X = 4, WAVEEMIT_VEC_Y = 8, WAVEEMIT_VEC_Z = 0xC,   /* vec3 rotated at the end */
       WAVEEMIT_INT_PARAM = 0x10, WAVEEMIT_CONST_PARAM = 0x14, WAVEEMIT_RANDOM = 0x18 };
#define WAVE_RAND_SCALE G_WAVE_RAND_SCALE     /* f32 500.0: range of the random value at +0x18 */
#define WAVE_RAND_BASE G_WAVE_RAND_BASE      /* f32 350.0: its minimum */
#define WAVE_RANGE_SELECT G_PMOT_DOUBLE_FLAG   /* u32: non-zero selects the second random-int range */
#define F32_100_0 CONST_POOL_BELOW(0x482C)      /* f32 100.0: +8 */
#define F32_300_0 CONST_POOL_BELOW(0x4828)      /* f32 300.0: added to +0x18 for +0xC */
#define F32_150_0 CONST_POOL_BELOW(0x4820)      /* f32 150.0 */
#define F32_120_0 CONST_POOL_BELOW(0x4824)      /* f32 120.0 */
#define F32_360_0 CONST_POOL_BELOW(0x4838)      /* f32 360.0 */
#define F32_380_0 CONST_POOL_BELOW(0x481C)      /* f32 380.0 */
#define F32_60_0 CONST_POOL_BELOW(0x4818)       /* f32 60.0 */
#define F32_ANGLE_PER_DEGREE CONST_POOL_BELOW(0x4840)   /* f32 182.0444: 65536 / 360, degrees to the game's angle units */
/* OwnedTask / misc object fields */
enum { REQ_STATE = 0x14 };                    /* TCardRequestBase: state step */
enum { OWNEDTASK_VTABLE = 8, OBJECT_GLOBAL164 = 0x110, THUNKM_VEC3 = 0x18, OBJECT_SUBA4 = 0xA4, CARDASSIST_CARD_ID = 0x10 };
#define OWNEDTASK_VTABLE_ADDR G_VTABLE_TCARDREQUESTBASE       /* lis -0x7fb9; addi -0x2a38 */
/* TCFigureDarkGunner */
enum { DGUNNER_FLAGS = 0x55C, DGUNNER_ATTACK = 0x560, DGUNNER_GLOW = 0x568,
       DGUNNER_BASE_POINT = 0x57C, DGUNNER_BASE_Y = 0x580,
       DGUNNER_POINT_4 = 0x588, DGUNNER_POINT_5 = 0x594, DGUNNER_POINT_6 = 0x5A0, DGUNNER_POINT_7 = 0x5AC,   /* vec3 of bones 4..7 */
       DGUNNER_PARTS = 0x5B8 };                 /* 4 pointers to the part objects */
enum { DGUNNER_FLAG_GLOW_UP = 0x80000, DGUNNER_FLAG_PARTS_ON = 0x200000, DGUNNER_FLAG_SPARKS = 0x400000 };
enum { DGUNNER_PARTICLE = 0xD6 };               /* particle id spawned by the sparks */
enum { STK_DG_POS = 8, STK_DG_POS_Y = 0xC, STK_DG_ROT = 0x14, STK_DG_ROT_Y = 0x18, STK_DG_ROT_Z = 0x1C };   /* stack vec3s: position, rotation */
#define DGUNNER_TICK_CACHE SMALL_DATA(-0x47DC)  /* s32: the figure tick last seen */
#define DGUNNER_GROUP_A G_DGUNNER_GROUP_A     /* -> vertex group shifted on a tick change */
#define DGUNNER_GROUP_B G_DGUNNER_GROUP_B     /* -> second vertex group */
#define DGUNNER_BLEND SMALL_DATA(-0x47D0)       /* f32 blend factor of the bone points */
#define DGUNNER_BLEND_INIT_FLAG SMALL_DATA(-0x47CC)   /* byte: the blend factor was initialised */
#define DGUNNER_GLOW_STEP CONST_POOL_BELOW(0x46B8)    /* f32 0.5: glow ramp step */
#define DGUNNER_GLOW_MAX CONST_POOL_BELOW(0x46BC)     /* f32 10.0 */
#define DGUNNER_GLOW_MIN CONST_POOL_BELOW(0x46D0)     /* f32 0.0 */
#define DGUNNER_VCALL_F1 CONST_POOL_BELOW(0x46B4)     /* f32 150.0: arguments of the vtable +0x2C call */
#define DGUNNER_VCALL_F2 CONST_POOL_BELOW(0x46B0)     /* f32 400.0 */
#define DGUNNER_VCALL_F3 CONST_POOL_BELOW(0x46AC)     /* f32 15.0 */
#define DGUNNER_BLEND_INITIAL CONST_POOL_BELOW(0x46C0)   /* f32 1.0 */
/* battle packets */
enum { PKT_TYPE = 4, PKT_ENTRY_SIZE = 0x10, PKT_ENTRY_PTMF = 4 };   /* packet: s8 type at +4; table entry: s16 type, ptmf at +4 */
enum { STK_PKT_SELF = 8, STK_PKT_TABLE = 0xC, STK_PKT_DESC = 0x180 };   /* stack: this pointer, entry table, descrambler record */
#define PKT_TABLE_TEMPLATE G_PKT_TABLE_TEMPLATE          /* lis -0x7fbe; addi -0x58e4: the base entry table */
#define PKT_PTMF_SOURCE G_STORY_ASSIST_CARDS             /* lis -0x7fb8; addi -0x4f90: object holding the member-function records */
#define BATTLE_LOCAL_LOCK SMALL_DATA(-0x6A30)   /* s32: non-zero blocks local control in scene 0xF */
/* reset-pair table */
enum { RESETPAIR_SIZE = 8, RESETPAIR_LAST_INDEX = 0x3F, RESETPAIR_LAST_OFFSET = 0x1F8 };
/* ability context / attack record (Attack_TestGroupA) */
enum { ABILCTX_ENTRIES = 0x2C };                /* ability context: pointer per slot index */
enum { ATK_HANDLE = 4, ATK_ABILITIES = 0x50 };  /* attack record: s16 card handle; 8 x s16 ability ids */
enum { ABILREC_FLAGS = 0xC8, ABILREC_FLAG_STRIDE = 0x20 };   /* ability record: up to 3 flag bytes, 0x20 apart */
enum { CARDLIVE_LAST_SLOT = 0x80, CARDLIVE_SLOT_SIZE = 0x10 };   /* live state of a card: 9 slots, walked from the last */
enum { CARDSLOT_FLAG = 0x70, CARDSLOT_KIND = 0x75, CARDSLOT_ABILITY = 0x76 };   /* fields of a live-state slot */
enum { STK_ATK_TARGET = 8, STK_ATK_OUT_A = 0xA, STK_ATK_ABORT = 0xC, STK_ATK_OUT_B = 0x10 };   /* stack outputs / abort word */
/* TCCAdAeMultiPlyMoveFile */
enum { MOVEFILE_STATE = 0x34, MOVEFILE_RUN_FLAG = 0x60, MOVEFILE_LAYOUT = 0x6C, MOVEFILE_OWNER = 0x70,
       MOVEFILE_CARD_OBJ = 0x450, MOVEFILE_COL = 0x454, MOVEFILE_ROW = 0x456,
       MOVEFILE_POS = 0x45C, MOVEFILE_POS_Y = 0x460, MOVEFILE_VEL = 0x468, MOVEFILE_VEL_Y = 0x46C,
       MOVEFILE_ANIM_FRAME = 0x470, MOVEFILE_FLAGS = 0x498, MOVEFILE_SLOT_POS = 0x2D0,
       MOVEFILE_SLOT_ROW_STRIDE = 0x60, MOVEFILE_SLOT_COL_STRIDE = 0x30 };
enum { AELAYER_ELEM = 0x1C };                   /* TAeLayer: the embedded layout element / card object (flags, position) at +0x1C */
enum { HELDSLOT_KIND = 4, HELDSLOT_SIZE = 8 };  /* held-plate slot record: u32 state, u32 kind */
#define MOVEFILE_FRAME_COUNTER SMALL_DATA(-0x3DA4)   /* s32 frames since the layout was built */
#define HELD_SLOT_TABLE G_MOVEFILE_HELD_PAIRS             /* lis -0x7fb1; addi 0x5f58: 4 slot records */
#define HELD_PLATE_PTRS G_MOVEFILE_HELD_WORDS             /* lis -0x7fb1; addi 0x5f78: 4 plate pointers */
#define HELD_PLATE_KEYS G_HELD_PLATE_KEYS             /* lis -0x7fbe; addi 0x3c90: TAeLayer key per plate */
#define HELD_PLATE_LAYOUTS G_HELD_PLATE_LAYOUTS          /* lis -0x7fbe; addi 0x3bf0: layout entry table */

/* helper from draft 2 */
static void h113_g2_randbias(CPUState* ctx, u32 sp, u32 at, unsigned bias_reg, unsigned val_reg) {
    /* rand() -> the 0x43300000 magic double at sp + at (low word = rand ^ 0x80000000); the bias double lives at
       0x804149F0 (lis -0x7fbf; lfd 0x49f0) */
    const u32 r = guest_call(ctx, SDK_rand) ^ 0x80000000u;
    ctx->gpr[3] = r;
    ctx->gpr[0] = 0x43300000u;
    ctx->gpr[4] = 0x80410000u;
    g_w32(ctx, sp + at + 4, r);
    ctx->fpr[bias_reg] = read_f64(ctx, G_TWO52_BIAS);            /* lis -0x7fbf; lfd 0x49f0 */
    g_w32(ctx, sp + at, 0x43300000u);
    ctx->fpr[val_reg] = read_f64(ctx, sp + at);
}
static u32 h113_g2_ctiwz(CPUState* ctx, unsigned reg, u32 at) {
    u64 bits = 0;
    if (!ppc_fctiw(ctx, ctx->fpr[reg], true, &bits)) port_branch("RandomizeParams: float conversion refused");
    union { u64 u; f64 d; } x = { bits };
    ctx->fpr[reg] = x.d;
    g_w32(ctx, at, (u32)(bits >> 32));
    g_w32(ctx, at + 4, (u32)bits);
    return (u32)bits;
}

/* helper from draft 4 */
static u32 h113_g4_vcall24(CPUState* ctx, u32 self) {
    const u32 obj = g_u32(ctx, self + GAMEEND_ARG4);
    const u32 method = g_u32(ctx, g_u32(ctx, obj + TOBJECT_VTABLE) + 0x24);
    ctx->gpr[3] = obj;
    ctx->gpr[12] = method; ctx->ctr = method;
    return guest_call(ctx, method, obj);
}

/* helper from draft 4 */
/* Body of PSO3_Attack_TestGroupA; returns the value left in r3. */
static u32 h113_g4_testA(CPUState* ctx, u32 self, u32 attack, u32 slot_idx, u32 sp) {
    /* both handles must be valid */
    guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)g_s16(ctx, attack + ATK_HANDLE));            /* CardHandle_GetPlayerIndex */
    if ((s16)ctx->gpr[3] == -1 || (s16)slot_idx == -1) return 0;
    ctx->gpr[31] = guest_call(ctx, PSO3_AbilityCtx_CondKindIsSpecial, self, attack);            /* AbilityCtx_CondKindIsSpecial */
    const u32 special = ctx->gpr[31];
    ctx->gpr[24] = g_u32(ctx, self + (((u32)(s32)(s16)slot_idx) << 2) + ABILCTX_ENTRIES);
    const u32 entry = ctx->gpr[24];
    if (!entry || !guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, self, entry)) return 0; /* AbilityCtx_IsEntryLive */
    if (g_s16(ctx, entry) == -1) return 0;
    if (!guest_call(ctx, PSO3_Attack_GetRangeAndTargetMode, self, attack, sp + STK_ATK_OUT_A, sp + STK_ATK_OUT_B, sp + STK_ATK_TARGET)) return 0;   /* Attack_GetRangeAndTargetMode */
    const s32 target = g_s16(ctx, sp + STK_ATK_TARGET);
    if (target != -1 && target != g_s16(ctx, attack + ATK_HANDLE)) {
        if (!guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles_802788F0, self, (u32)target, (u32)g_s16(ctx, attack + ATK_HANDLE), (u32)g_s16(ctx, entry), 0xFFFFFFFFu, 0xFFFFFFFFu))
            return 0;                                                   /* StatusSlot_EvalConditionByHandles */
    }
    /* clear the abort word, then walk the attack's ability records from the last one to the first */
    g_w32(ctx, sp + STK_ATK_ABORT, 0);
    s32 last = -1;                                                      /* last of the leading run of used (!= -1) slots at attack+0x50 */
    for (s32 i = 0; i < 8; i++) {
        if (g_s16(ctx, attack + ATK_ABILITIES + 2 * i) == -1) break;
        last = i;
    }
    ctx->gpr[23] = (u32)last;
    ctx->gpr[27] = (u32)last << 1;
    while ((s32)ctx->gpr[23] >= 0) {
        ctx->gpr[24] = ctx->gpr[27] + ATK_ABILITIES;
        ctx->gpr[25] = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, self, (u32)g_s16(ctx, attack + ctx->gpr[24]));   /* AbilityCtx_GetRecordById */
        const u32 rec = ctx->gpr[25];
        if (rec) {
            s32 sub = -1;                                               /* last of the leading run of non-zero bytes, stride 0x20 */
            for (s32 j = 0; j < 3; j++) {
                if (g_u8(ctx, rec + ABILREC_FLAGS + ABILREC_FLAG_STRIDE * j) == 0) break;
                sub = j;
            }
            ctx->gpr[22] = (u32)sub;
            ctx->gpr[26] = (u32)sub << 5;
            while ((s32)ctx->gpr[22] >= 0) {
                const u32 flag = g_u8(ctx, rec + ctx->gpr[26] + ABILREC_FLAGS);
                if (guest_call(ctx, PSO3_AttackFlag_ClassifyGroupA, self, slot_idx, flag, sp + STK_ATK_ABORT, (u32)g_s16(ctx, attack + ATK_HANDLE),
                               (u32)g_s16(ctx, attack + ctx->gpr[24]), ctx->gpr[22], special))
                    return 1;                                           /* AttackFlag_ClassifyGroupA */
                if (g_u32(ctx, sp + STK_ATK_ABORT) != 0) return 0;
                ctx->gpr[22] -= 1;
                ctx->gpr[26] -= ABILREC_FLAG_STRIDE;
            }
        }
        ctx->gpr[23] -= 1;
        ctx->gpr[27] -= 2;
    }
    /* then the live-state slots of the attacker's card */
    ctx->gpr[26] = guest_call(ctx, PSO3_Card_GetLiveState, self, (u32)g_s16(ctx, attack + ATK_HANDLE));   /* Card_GetLiveState */
    if (!ctx->gpr[26]) return 0;
    ctx->gpr[22] = 8;
    ctx->gpr[27] = CARDLIVE_LAST_SLOT;
    do {
        const u32 slot = ctx->gpr[26] + ctx->gpr[27];
        const u32 flag = (u32)(s32)(s8)g_u8(ctx, slot + CARDSLOT_FLAG);
        const u32 kind = (u32)(s32)(s8)g_u8(ctx, slot + CARDSLOT_KIND);
        if (guest_call(ctx, PSO3_AttackFlag_ClassifyGroupA, self, slot_idx, flag, sp + STK_ATK_ABORT, (u32)g_s16(ctx, attack + ATK_HANDLE),
                       (u32)g_s16(ctx, slot + CARDSLOT_ABILITY), kind, special))
            return 1;                                                   /* AttackFlag_ClassifyGroupA */
        if (g_u32(ctx, sp + STK_ATK_ABORT) != 0) return 0;
        ctx->gpr[22] -= 1;
        ctx->gpr[27] -= CARDLIVE_SLOT_SIZE;
    } while ((s32)ctx->gpr[22] >= 0);
    return 0;
}

/* Field offsets of the objects handled in this file. */
enum {
    /* TMainCursor (self) */
    MAINCURSOR_FLAGS = 0x20,         /* flag word cleared of bits 0x0B at the start of ValidateAction */
    MAINCURSOR_ACTION = 0x60,        /* the held action record */
    /* TObjPlayer (owner of a cursor) */
    PLAYER_STATUS_SHORT = 0x32E,     /* s16 compared with the technique cost */
    PLAYER_SUBOBJ = 0x424,           /* sub-object (card/action list) */
    PLAYER_TECH_LIST = 0x428,        /* PlySlotList10 of technique levels */
    PLAYER_BYTE_LIST = 0x4AC,        /* list queried by Object_GetByteAt44 */
    PLAYER_PALETTE = 0x500,          /* palette searched by PaletteFindSlot */
    PLAYERSUB_OBJ_AT_CE = 0x4EC,     /* argument of Object_GetAtCE */
    PLAYERSUB_START_CARD = 0x4F8,    /* TLOC_Start card id slot */
    TECHPARAMS_COST = 0x10,          /* s16 in the Tech_ComputeLevelParams result */
    /* TValueAnimator (self) */
    VALUEANIM_INT = 0x24,            /* truncated int result */
    VALUEANIM_CURRENT = 0x28,        /* f32 current value */
    VALUEANIM_TARGET = 0x2C,         /* f32 target value */
    VALUEANIM_STEP = 0x30,           /* f32 step per update */
    VALUEANIM_FLAGS = 0x02,          /* u16 flags, 0x8 = play key sound */
    /* TWindowMeseta (self) */
    WINDOW_SUBWINDOW = 0x24,         /* window parts block */
    WINDOW_FRAME_ALPHA = 0x64,       /* f32 passed to the frame draw in f1 */
    WINDOW_MESETA = 0x6C,            /* s32 displayed meseta value */
    /* TWindowSubGameEnd (self) */
    WINDOW_STATE = 0x1C              /* state of the quit-game window state machine */
};

/** 8009A294 PSO3_TMainCursor_ValidateAction (169 instructions). Checks that the action held by the main cursor (self+0x60)
 *  is still usable by the owner player; every failed check calls TMainCursor_MarkInvalid(self). */
void port_TMainCursor_ValidateAction(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 k_action = self + MAINCURSOR_ACTION;                   /* the held action record */
    const u32 k_jump_base = 0x80446C24u;                /* lis -0x7fbc; addi 0x6c24 (jump table) */
    const u32 k_mask = 0x00548000u;                     /* lis 0x55; addi -0x8000 */
    u32 owner;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + MAINCURSOR_FLAGS, 0x0B);    /* Flags_AndNot */
    owner = guest_call(ctx, PSO3_TMainCursor_GetOwnerPlayer, self);         /* GetOwnerPlayer */
    ctx->gpr[31] = owner;
    do {
        if (owner == 0) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }
        u32 sub = g_u32(ctx, owner + PLAYER_SUBOBJ);            /* the owner's sub-object (card/action list) */
        ctx->gpr[3] = sub;
        if (sub == 0) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }
        const u32 obj = guest_call(ctx, PSO3_Object_GetAtCE, sub + PLAYERSUB_OBJ_AT_CE);   /* Object_GetAtCE */
        if ((s32)guest_call(ctx, PSO3_GetByte0_8009a5cc_Thunk3, k_action, obj) == 0) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }
        if ((guest_call(ctx, PSO3_TMainCursor_Action_GetKind, k_action) & 0xFF) != 1) {   /* Action_GetKind */
            const u32 id = guest_call(ctx, PSO3_TMainCursor_Action_GetId, k_action) & 0xFF;   /* Action_GetId */
            ctx->gpr[28] = id;
            const u32 kind = guest_call(ctx, PSO3_TMainCursor_Action_GetKind, k_action) & 0xFF;
            if ((s32)guest_call(ctx, PSO3_TMainCursor_PaletteFindSlot_Thunk, owner + PLAYER_PALETTE, owner, kind, id) == -1) {   /* PaletteFindSlot */
                const u32 owner_sub = g_u32(ctx, owner + PLAYER_SUBOBJ);
                guest_call(ctx, PSO3_TLOC_Start_SetCardId, owner_sub + PLAYERSUB_START_CARD, 0xFFFF);   /* TLOC_Start_SetCardId */
                guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self);
                break;
            }
        }
        const u32 raw = guest_call(ctx, PSO3_TMainCursor_Action_GetKind, k_action);
        const u32 kind = raw & 0xFF;
        if (kind > 7) break;                            /* r3 = raw GetKind result */
        ctx->gpr[3] = k_jump_base;
        switch (kind) {
        case 0:
            guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self);
            break;
        case 2:
            if (guest_call(ctx, PSO3_TObjPlayer_CanStartAction, owner) == 0) guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self);   /* CanStartAction */
            break;
        case 3: {
            const u32 id = guest_call(ctx, PSO3_TMainCursor_Action_GetId, k_action) & 0xFF;
            const u32 level = guest_call(ctx, PSO3_PlySlotList10_GetTechLevel, owner + PLAYER_TECH_LIST, id);   /* PlySlotList10_GetTechLevel */
            if (guest_call(ctx, PSO3_U8_IsNotFF, level) != 0) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }   /* U8_IsNotFF */
            if (guest_call(ctx, PSO3_TObj_HasFlag334_100, owner) == 0) {      /* TObj_HasFlag334_100 */
                if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, owner, 0x20006) != 0) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }
            }
            if (guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, owner, k_mask) != 0) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }
            if (guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList) == 0) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }   /* Scene_IsBattleOrSubOutsideList */
            const u32 field = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);    /* TObjFieldBase_GetU16_1C */
            ctx->gpr[28] = field;
            const u32 id2 = guest_call(ctx, PSO3_TMainCursor_Action_GetId, k_action) & 0xFF;
            const u32 lv = guest_call(ctx, PSO3_PlySlotList10_GetTechLevel, owner + PLAYER_TECH_LIST, id2) & 0xFF;
            ctx->gpr[29] = lv;
            const u32 id3 = guest_call(ctx, PSO3_TMainCursor_Action_GetId, k_action) & 0xFF;
            const u32 params = guest_call(ctx, PSO3_Tech_ComputeLevelParams, id3, lv, field);   /* Tech_ComputeLevelParams */
            const s32 need = g_s16(ctx, params + TECHPARAMS_COST);
            const s32 have = g_s16(ctx, owner + PLAYER_STATUS_SHORT);
            ctx->gpr[3] = (u32)need;
            if (have - need < 0) guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self);
            break;
        }
        case 5: {
            const s32 wanted = (s8)guest_call(ctx, PSO3_Global_ReturnMinus1C);   /* Global_ReturnMinus1C */
            ctx->gpr[29] = (u32)wanted;
            const u32 id = guest_call(ctx, PSO3_TMainCursor_Action_GetId, k_action) & 0xFF;
            const s32 got = (s8)guest_call(ctx, PSO3_Object_GetByteAt44, owner + PLAYER_BYTE_LIST, id);   /* Object_GetByteAt44 */
            if (got != wanted) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }
            if (guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, owner, k_mask) != 0) { guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self); break; }
            if (guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList) == 0) guest_call(ctx, PSO3_TMainCursor_MarkInvalid, self);
            break;
        }
        default:                                        /* kinds 1, 4, 6, 7: nothing */
            break;
        }
    } while (0);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80142200 PSO3_StaticInit_8045a4d0 (17 instructions). Clears two 16-word tables at 0x804AA4D0 (+0 and +0x40) and the word at +0x80.
 * Leaf, no frame; returns the table base in r3. */
void port_StaticInit_8045a4d0(CPUState* ctx) {
    const u32 table = G_TECH_HIT_LIST; /* lis -0x7fb5; addi -0x5b30 */
    for (u32 i = 0; i < 0x40; i += 4) {
        g_w32(ctx, table + i, 0);
        g_w32(ctx, table + i + 0x40, 0);
    }
    g_w32(ctx, table + 0x80, 0);
    ctx->gpr[3] = table;
}

/** 8016111C PSO3_TValueAnimator_UpdateValue (53 instructions). Moves the current value (+0x28) toward the target (+0x2c)
 *  by the step (+0x30), plays a key sound when flagged, and stores the truncated int at +0x24. */
void port_TValueAnimator_UpdateValue(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const double f30 = ctx->fpr[30], p30 = ctx->ps1[30], f31 = ctx->fpr[31], p31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    set_fpr(ctx, 1, g_f32(ctx, self + VALUEANIM_TARGET));
    if (!(g_f32(ctx, self + VALUEANIM_TARGET) == g_f32(ctx, self + VALUEANIM_CURRENT))) {
        if (g_u16(ctx, self + VALUEANIM_FLAGS) & 0x8)                 /* sound flag */
            guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0xF0000, self, 0, 0, 0);   /* SE_PlayKeyed */
        const float target = g_f32(ctx, self + VALUEANIM_TARGET), cur = g_f32(ctx, self + VALUEANIM_CURRENT);
        set_fpr(ctx, 2, target);
        set_fpr(ctx, 1, g_f32(ctx, self + VALUEANIM_STEP));         /* the step */
        set_fpr(ctx, 30, (float)(target - cur));
        guest_call(ctx, PSO3_fabsf_80013FE8);                   /* fabsf(step) */
        set_fpr(ctx, 31, ctx->fpr[1]);
        ctx->fpr[1] = ctx->ps1[1] = ctx->fpr[30];
        guest_call(ctx, PSO3_fabsf_80013FE8);                   /* fabsf(difference) */
        if (ctx->fpr[1] < ctx->fpr[31]) {
            write_f32(ctx, self + VALUEANIM_CURRENT, g_f32(ctx, self + VALUEANIM_TARGET));
        } else {
            set_fpr(ctx, 1, g_f32(ctx, self + VALUEANIM_CURRENT));
            const float stepped = (float)(g_f32(ctx, self + VALUEANIM_CURRENT) + g_f32(ctx, self + VALUEANIM_STEP));
            write_f32(ctx, self + VALUEANIM_CURRENT, stepped);
        }
        double v = g_f32(ctx, self + VALUEANIM_CURRENT);
        u64 bits;
        union { u64 u; double d; } x;
        if (ppc_fctiw(ctx, v, true, &bits)) { x.u = bits; v = x.d; }
        x.d = v;
        g_w32(ctx, sp + 8, (u32)(x.u >> 32));
        g_w32(ctx, sp + 0xC, (u32)x.u);
        g_w32(ctx, self + VALUEANIM_INT, g_u32(ctx, sp + 0xC));
    }
    ctx->fpr[30] = f30; ctx->ps1[30] = p30; ctx->fpr[31] = f31; ctx->ps1[31] = p31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 8016F618 PSO3_TWindowMeseta_CallHelper316324 (8 instructions). Thunk: calls PSO3_Global_Get3998 (0x80316324, loads the
 * small-data global at r13-0x3998) and returns its result. */
void port_TWindowMeseta_CallHelper316324(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Global_Get3998);
    port_frame_leave(ctx, 0x10);
}

/** 8016F638 PSO3_TWindowMeseta_DrawFrame (12 instructions). r3 = window object, r4 = rectangle/draw record. Draws the
 * three-slice window frame: PSO3_WinIcon_DrawThreeSlice(r4, r4 + 0x10, 3) with f1 = the float at window + 0x64. */
void port_TWindowMeseta_DrawFrame(CPUState* ctx) {
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, self + WINDOW_FRAME_ALPHA));
    guest_call(ctx, PSO3_WinIcon_DrawThreeSlice, rec, rec + 0x10, 3);
    port_frame_leave(ctx, 0x10);
}

/** 8016F668 PSO3_TWindowMeseta_Render (20 instructions). Draws the Meseta window: builds the draw parameters, draws the
 *  frame (three-slice icon) and updates all window parts. Argument: r3 = window. */
void port_TWindowMeseta_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    const u32 params = guest_call(ctx, PSO3_TWindow_BuildDrawParams_Thunk, self);
    ctx->gpr[31] = params;
    guest_call(ctx, PSO3_TWindowMeseta_DrawFrame, self, params);
    guest_call(ctx, PSO3_WinParts_UpdateAll, self, self + WINDOW_SUBWINDOW, params);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Calls the window's vtable method at +0x24 on the window object stored at self+0x24 (lwz r3,0x24(r31); lwz r12,0x18(r3);
 * lwz r12,0x24(r12); bctrl). */

/** 8016F6B8 PSO3_TWindowMeseta_Update (26 instructions). Meseta window tick: when the global meseta value (0x80316324) changed, store it in
 *  the window (+0x6C) and start the smooth-parameter animation towards it; then close-with-SE thunk and draw the window parts (self+0x24). */
void port_TWindowMeseta_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 value = guest_call(ctx, PSO3_TWindowMeseta_CallHelper316324, self);
    if ((s32)value != g_s32(ctx, self + WINDOW_MESETA)) {
        g_w32(ctx, self + WINDOW_MESETA, value);
        const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 1);   /* PSO3_TWindowBase_GetEntry(self, 1) */
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x5BE8 /* f32 9.0: smooth-param rate */));
        guest_call(ctx, PSO3_SmoothParam_UpdateTowardsB, entry, g_u32(ctx, self + WINDOW_MESETA));   /* PSO3_SmoothParam_UpdateTowardsB(entry, value, f1) */
    }
    guest_call(ctx, PSO3_TWindow_Thunk150ebc, self);
    guest_call(ctx, PSO3_WinParts_DrawAll, self, self + WINDOW_SUBWINDOW);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801793A8 PSO3_TWindowSubGameEnd_Update (124 instructions). Per-frame state machine of the "quit game" window:
 *  state (self+0x1C) 0 quit prompt, 1 / 2 / 4 / 6 wait for a menu choice, 3 quit-confirm popup, 5 final confirm popup,
 *  7 and above idle. Argument: r3 = window. */
void port_TWindowSubGameEnd_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 state = g_u32(ctx, self + WINDOW_STATE);
    switch (state) {
    case 0:
        ctx->gpr[4] = G_SWITCHDATA_D_C328;                                      /* lis -0x7fba; addi -0x3cd8: jump table base */
        guest_call(ctx, PSO3_TWindowSubGameEnd_ShowQuitPrompt, self);                             /* ShowQuitPrompt */
        break;
    case 1: {
        if (guest_call(ctx, PSO3_WindowRef_GetFlag4, g_u32(ctx, self + GAMEEND_PROMPT))) {    /* WindowRef_GetFlag4 */
            h113_g4_vcall24(ctx, self);
            break;
        }
        if (!guest_call(ctx, PSO3_WindowRef_GetFlag2, g_u32(ctx, self + GAMEEND_PROMPT))) break;   /* WindowRef_GetFlag2 */
        const u32 entry = guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, g_u32(ctx, self + GAMEEND_PROMPT));   /* WindowRef_GetCurrentEntry */
        ctx->gpr[30] = entry;
        if (entry == 0) {
            if (g_s32(ctx, G_GAMEEND_QUIT_STARTED) != 1) {
                const u32 task = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x28);    /* Heap_Alloc */
                if (task)
                    guest_call(ctx, PSO3_TTask80438f98_Ctor, task, g_u32(ctx, G_WINDOWCTRL_OWNER), PSO3_TWindowSubGameEnd_DoQuitGame);   /* lis -0x7fe8; addi -0x6fc0 = DoQuitGame */
                guest_call(ctx, PSO3_Window_ApplyPreset_ThunkK, g_u32(ctx, self + GAMEEND_PARENT));  /* Window_ApplyPreset_ThunkK */
                guest_call(ctx, PSO3_Net_Snd05_Disconnect_Thunk);                           /* Net_Snd05_Disconnect_Thunk */
                g_w32(ctx, G_GAMEEND_QUIT_STARTED, 1);
            }
            g_w32(ctx, self + GAMEEND_STATE, 7);
        }
        if (entry == 1) h113_g4_vcall24(ctx, self);
        break;
    }
    case 2:
        if (guest_call(ctx, PSO3_WindowRef_GetFlag4, g_u32(ctx, self + GAMEEND_PROMPT))) {    /* GetFlag4 */
            h113_g4_vcall24(ctx, self);
            break;
        }
        if (!guest_call(ctx, PSO3_WindowRef_GetFlag2, g_u32(ctx, self + GAMEEND_PROMPT))) break;   /* GetFlag2 */
        g_w32(ctx, self + GAMEEND_STATE, guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, g_u32(ctx, self + GAMEEND_PROMPT)));   /* GetCurrentEntry */
        break;
    case 3:
        ctx->gpr[4] = G_SWITCHDATA_D_C328;
        guest_call(ctx, PSO3_TWindowSubGameEnd_ShowQuitConfirmPopup, self);                             /* ShowQuitConfirmPopup */
        break;
    case 5:
        ctx->gpr[4] = G_SWITCHDATA_D_C328;
        guest_call(ctx, PSO3_TWindowSubGameEnd_ShowFinalConfirmPopup, self);                             /* ShowFinalConfirmPopup */
        break;
    case 4:
    case 6: {
        if (guest_call(ctx, PSO3_WindowRef_GetFlag4, g_u32(ctx, self + GAMEEND_PROMPT))) {    /* GetFlag4 */
            g_w32(ctx, self + GAMEEND_STATE, 0);
            break;
        }
        if (!guest_call(ctx, PSO3_WindowRef_GetFlag2, g_u32(ctx, self + GAMEEND_PROMPT))) break;   /* GetFlag2 */
        const u32 entry = guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, g_u32(ctx, self + GAMEEND_PROMPT));   /* GetCurrentEntry */
        ctx->gpr[30] = entry;
        if (entry == 0) {
            if (g_s32(ctx, G_GAMEEND_QUIT_STARTED) != 1) {
                guest_call(ctx, PSO3_Window_ApplyPreset_ThunkK, g_u32(ctx, self + GAMEEND_PARENT));  /* Window_ApplyPreset_ThunkK */
                if (g_u32(ctx, self + GAMEEND_STATE) == 4) {
                    guest_call(ctx, PSO3_Net_Snd05_Disconnect_Thunk);                       /* Net_Snd05_Disconnect_Thunk */
                    guest_call(ctx, PSO3_TWindowSubGameEnd_DoQuitGame, 0);                    /* DoQuitGame(0) */
                } else {
                    guest_call(ctx, PSO3_TWindowSubGameEnd_SetQuitGlobalFlag, 0);                    /* SetQuitGlobalFlag(0) */
                }
                g_w32(ctx, G_GAMEEND_QUIT_STARTED, 1);
            }
            g_w32(ctx, self + GAMEEND_STATE, 7);
        }
        if (entry == 1) g_w32(ctx, self + GAMEEND_STATE, 0);
        break;
    }
    default:
        break;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80180FF4 PSO3_TWindowSubSymbolChatParts_DrawPartsGridSprites (128 instructions). For every grid cell index r31 below
 * the s16 at +0x7a of the window it computes a position from the rows (outer index) and, when it lies inside the range
 * given by floats +0x40 / +0x48 of the parameter block, places up to four sprite parts (inner index) with
 * TWindowPart_SetFlagAndRect and updates them with WinParts_UpdateAll. r3 = window, r4 = parameter block. */
static void h113_g5_frest(CPUState* ctx, u32 r, f64 ps0, f64 ps1) { ctx->fpr[r] = ps0; ctx->ps1[r] = (f64)(f32)ps1; }

/* DrawParams fields (named in readability round 3). */
enum {
    DRAWP_Y = 0x14,   /* f32 window origin y */
};

void port_TWindowSubSymbolChatParts_DrawPartsGridSprites(CPUState* ctx) {
    const u32 self = ctx->gpr[3], params = ctx->gpr[4];
    const u32 saved_regs[10] = { ctx->gpr[22], ctx->gpr[23], ctx->gpr[24], ctx->gpr[25], ctx->gpr[26],
                           ctx->gpr[27], ctx->gpr[28], ctx->gpr[29], ctx->gpr[30], ctx->gpr[31] };
    f64 saved_fpr[8], saved_ps1[8];
    const u32 sp = port_frame_enter(ctx, 0xC0);
    for (u32 k = 0; k < 8; k++) {
        saved_fpr[k] = ctx->fpr[24 + k];
        saved_ps1[k] = ctx->ps1[24 + k];
        port_save_fpr(ctx, sp + STK_SAVED_FPR + 0x10 * k, 24 + k);
    }
    /* r26 = parameter block, r25 = window, r29 / r28 / r27 = window entries 1 / 2 / 0 */
    ctx->gpr[26] = params;
    ctx->gpr[25] = self;
    ctx->gpr[30] = 0;
    ctx->gpr[29] = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 1);   /* window entry 1 */
    ctx->gpr[28] = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 2);   /* window entry 2 */
    ctx->gpr[27] = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 0);   /* window entry 0 */
    set_fpr(ctx, 30, g_f32(ctx, F32_8_0));
    set_fpr(ctx, 31, g_f32(ctx, F32_32_0));
    set_fpr(ctx, 25, g_f32(ctx, F32_40_0));
    ctx->gpr[31] = 0;
    set_fpr(ctx, 26, 0);
    ctx->fpr[26] = read_f64(ctx, F64_INT_BIAS);                 /* lis -0x7fc1; lfd 0x37d0: int-to-float bias double */
    ctx->gpr[23] = 0x43300000u;
    /* outer loop: one row position (r30) per iteration while cells remain */
    while ((s32)ctx->gpr[31] < g_s16(ctx, self + SYMCHAT_CELL_COUNT)) {
        g_w32(ctx, sp + STK_I2D, ctx->gpr[23]);
        g_w32(ctx, sp + STK_I2D_LO, ctx->gpr[30] ^ 0x80000000u);
        set_fpr(ctx, 2, g_f32(ctx, params + DRAWP_Y));
        set_fpr(ctx, 0, g_f32(ctx, params + SYMCHAT_PARAM_RANGE_MIN));
        set_fpr(ctx, 1, (float)(read_f64(ctx, sp + STK_I2D) - ctx->fpr[26]));
        set_fpr(ctx, 3, (float)(ctx->fpr[25] * ctx->fpr[1]));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] + ctx->fpr[3]));
        set_fpr(ctx, 1, (float)(ctx->fpr[31] + ctx->fpr[2]));
        set_fpr(ctx, 1, (float)(ctx->fpr[30] + ctx->fpr[1]));
        /* a row outside the visible range [+0x40, +0x48] of the parameter block is skipped (4 cells) */
        int skip = ctx->fpr[1] < ctx->fpr[0];               /* fcmpo; blt */
        if (!skip) {
            set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[30]));
            set_fpr(ctx, 0, g_f32(ctx, params + SYMCHAT_PARAM_RANGE_MAX));
            if (ctx->fpr[1] > ctx->fpr[0]) skip = 1;        /* fcmpo; ble not taken */
        }
        if (skip) {
            ctx->gpr[31] += 4;
        } else {
            set_fpr(ctx, 0, g_f32(ctx, F32_9_0));
            ctx->gpr[3] = 0x803F0000u;                      /* lis -0x7fc1 */
            set_fpr(ctx, 27, g_f32(ctx, F32_40_0));
            ctx->gpr[22] = 0;
            set_fpr(ctx, 24, (float)(ctx->fpr[0] + ctx->fpr[3]));
            ctx->fpr[28] = read_f64(ctx, F64_INT_BIAS);
            set_fpr(ctx, 29, g_f32(ctx, F32_10_0));
            ctx->gpr[24] = 0x43300000u;
            /* inner loop: place and update up to four sprite parts of the row */
            for (;;) {
                if ((s32)ctx->gpr[31] >= g_s16(ctx, self + SYMCHAT_CELL_COUNT)) break;
                g_w32(ctx, sp + STK_I2D, ctx->gpr[24]);
                g_w32(ctx, sp + STK_I2D_LO, ctx->gpr[22] ^ 0x80000000u);
                set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_I2D) - ctx->fpr[28]));
                fmadds_to_fpr(ctx, 0, 27, 0, 29);                  /* f0 = f27 * f0 + f29 */
                write_f32(ctx, ctx->gpr[29] + WINPART_X, ctx->fpr[0]);
                write_f32(ctx, ctx->gpr[29] + WINPART_Y, ctx->fpr[24]);
                const u32 p7 = g_u32(ctx, self + SYMCHAT_PTR_ARG7), p8 = g_u32(ctx, self + SYMCHAT_PTR_ARG8), p9 = g_u32(ctx, self + SYMCHAT_PTR_ARG9);
                const u32 a7 = (u32)g_s8(ctx, p7), a8 = g_u32(ctx, p8), a9 = g_u32(ctx, p9);
                guest_call(ctx, PSO3_TWindowPart_SetFlagAndRect, ctx->gpr[29], ctx->gpr[28], ctx->gpr[27], ctx->gpr[31] & 0xFFFFu, a7, a8, a9, 0);
                guest_call(ctx, PSO3_WinParts_UpdateAll, self, self + WINDOW_SUBWINDOW, params);
                ctx->gpr[22]++;
                ctx->gpr[31]++;
                if ((s32)ctx->gpr[22] >= 4) break;
            }
        }
        ctx->gpr[30]++;
    }
    for (u32 k = 0; k < 8; k++) h113_g5_frest(ctx, 24 + k, saved_fpr[k], saved_ps1[k]);
    for (u32 k = 0; k < 10; k++) ctx->gpr[22 + k] = saved_regs[k];
    port_frame_leave(ctx, 0xC0);
}

/** 801944DC PSO3_Window_BeginClose_Thunk2 (18 instructions). Begins closing the two child windows at +0x20 and +0x24 (each only when set). */
void port_Window_BeginClose_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* begin closing the first child, if any */
    ctx->gpr[3] = g_u32(ctx, self + WINDOWPAIR_FIRST);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Window_BeginClose, ctx->gpr[3]);
    /* then the second child */
    ctx->gpr[3] = g_u32(ctx, self + WINDOWPAIR_SECOND);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Window_BeginClose, ctx->gpr[3]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80194524 PSO3_TWindow_OpenWithSE_Thunk5 (18 instructions). r3 = object with two child windows at +0x20 and +0x24;
 * opens each non-null one with PSO3_TWindow_OpenWithSE (0x8014EBA8). */
void port_TWindow_OpenWithSE_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* open the first child, if any */
    u32 child = g_u32(ctx, self + WINDOWPAIR_FIRST);
    ctx->gpr[3] = child;
    if (child) guest_call(ctx, PSO3_TWindow_OpenWithSE, child);
    /* then the second child */
    child = g_u32(ctx, self + WINDOWPAIR_SECOND);
    ctx->gpr[3] = child;
    if (child) guest_call(ctx, PSO3_TWindow_OpenWithSE, child);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801960A0 PSO3_TTecRaFoieEff_Ctor (20 instructions). Constructs the TObject base, sets the vtable and the id byte,
 *  creates the indirect-control effect; returns self. */
void port_TTecRaFoieEff_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], id = ctx->gpr[4], parent = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = id;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);         /* TObject_Ctor */
    /* set the vtable and store the id byte */
    g_w32(ctx, self + TOBJECT_VTABLE, TECRAFOIEEFF_VTABLE);               /* lis -0x7fba; addi 0x65b4 (vtable) */
    g_w8(ctx, self + TECRAFOIEEFF_ID, id);
    /* create the indirect-control effect for the id */
    ctx->gpr[4] = G_SYSFREE_ARG_BLOCK;                          /* lis -0x7fba, left in r4 */
    guest_call(ctx, PSO3_TEffIndirectCtrl_CreateAndSetup, id);                   /* TEffIndirectCtrl_CreateAndSetup */
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AFEF0 PSO3_TAdChrSelBSlotGC_Update (312 instructions). Character-select slot update. Clamps the state index (+0x1C) to 0..0x1D (else 1),
 *  keeps the previous index in +0x20, forces state 1 when the transition step (r13-0x4CE0) is <= 0xD and the state is > 1. On the first call
 *  (flag byte r13-0x4CD8 == 0) it copies the 0x168-byte table of 12-byte member-function records at 0x804688A0 to 0x80468A08 (staged through
 *  stack temporaries as the original does) and sets the flag. Then it calls the member function of the current state (record = 0x80468A08 +
 *  state*12, through __ptmf_scall), resets the frame counter (+0x24) when the state changed and increments it. Returns the old counter. */
void port_TAdChrSelBSlotGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xF0);
    const u32 table = BSLOT_PTMF_TABLE;           /* lis -0x7fb9; addi -0x7760 */
    const u32 copy = table + BSLOT_PTMF_TABLE_SIZE;
    ctx->gpr[30] = self;
    ctx->gpr[31] = table;
    /* clamp the state index; remember it as the previous state */
    {
        const s32 state = g_s32(ctx, self + BSLOT_STATE);
        if (state < 0 || state >= BSLOT_STATE_COUNT) g_w32(ctx, self + BSLOT_STATE, 1);
    }
    g_w32(ctx, self + BSLOT_PREV_STATE, g_u32(ctx, self + BSLOT_STATE));
    /* a short transition step forces state 1 */
    const s32 step = (s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self);
    if (step <= 0xD && g_s32(ctx, self + BSLOT_STATE) > 1) g_w32(ctx, self + BSLOT_STATE, 1);
    const int init = (g_u8(ctx, BSLOT_INIT_FLAG) & 0xFF) == 0;
    if (init) {
        /* copy the record table word by word; some words travel through stack temporaries (left in the frame like the original) */
        for (u32 off = 0; off <= 0x164; off += 4) {
            const u32 word = g_u32(ctx, table + off);
            if (off == 0x64) g_w32(ctx, sp + 0xA0, word);
            else if (off >= 0x68 && off <= 0xB0) g_w32(ctx, sp + 8 + (off - 0x68), word);
            else if (off == 0x118) g_w32(ctx, sp + 0xA4, word);
            else if (off >= 0x11C && off <= 0x160) g_w32(ctx, sp + 0x54 + (off - 0x11C), word);
            else if (off == 0x164) g_w32(ctx, sp + 0x9C, word);
            g_w32(ctx, copy + off, word);
        }
        g_w8(ctx, BSLOT_INIT_FLAG, 1);
        /* argument registers the original leaves for the member call */
        ctx->gpr[4] = g_u32(ctx, table + 0x108); ctx->gpr[5] = g_u32(ctx, table + 0x104);
        ctx->gpr[6] = g_u32(ctx, table + 0x100); ctx->gpr[7] = g_u32(ctx, table + 0xFC);
        ctx->gpr[8] = g_u32(ctx, table + 0xF8);  ctx->gpr[9] = g_u32(ctx, table + 0xF4);
        ctx->gpr[10] = g_u32(ctx, table + 0xF0); ctx->gpr[11] = g_u32(ctx, table + 0xEC);
    }
    /* run the member function of the current state (record = copy + state * 12) */
    ctx->gpr[12] = copy + g_u32(ctx, self + BSLOT_STATE) * 12u;
    guest_call(ctx, SDK___ptmf_scall, self);                            /* __ptmf_scall(self) via the record in r12 */
    /* restart the frame counter on a state change, then count the frame */
    if (g_s32(ctx, self + BSLOT_STATE) != g_s32(ctx, self + BSLOT_PREV_STATE)) g_w32(ctx, self + BSLOT_FRAME, 0);
    const u32 counter = g_u32(ctx, self + BSLOT_FRAME);
    g_w32(ctx, self + BSLOT_FRAME, counter + 1);
    ctx->gpr[3] = counter;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xF0);
}

/** 801E1690 PSO3_SysFree_Thunk24 (15 instructions). Deleting-destructor tail: frees the object when it is non-null and
 *  the delete flag (r4, signed 16 bit) is positive. Returns the object. Arguments: r3 = object, r4 = flags. */
void port_SysFree_Thunk24(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* free the object only for a positive delete flag */
    if (self && (s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801E16CC PSO3_Rand_CallCRand (53 instructions). Initialises a particle-like record: zeroes the floats at +0..+0x14
 *  and +0x24, the word at +0x28, then fills +0x30 and +0x2C with two random values (0.17 * (rand*(1/32768) - 0.5) and
 *  0.015 * (...)) and zeroes +0x34. Returns the record. Argument: r3 = record. */
void port_Rand_CallCRand(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    set_fpr(ctx, 0, g_f32(ctx, F32_0_0));                       /* 0.0 */
    ctx->gpr[31] = self;
    write_f32(ctx, self + PMOT_POS, ctx->fpr[0]);
    write_f32(ctx, self + PMOT_POS_Y, ctx->fpr[0]);
    write_f32(ctx, self + PMOT_POS_Z, ctx->fpr[0]);
    write_f32(ctx, self + PMOT_VEL, ctx->fpr[0]);
    write_f32(ctx, self + PMOT_VEL_Y, ctx->fpr[0]);
    write_f32(ctx, self + PMOT_VEL_Z, ctx->fpr[0]);
    write_f32(ctx, self + PMOT_RESULT_B, ctx->fpr[0]);
    g_w32(ctx, self + PMOT_RESULT_A, 0);

    /* two jitter values: (rand / 32768 - 0.5) * scale */
    for (int pass = 0; pass < 2; pass++) {
        const u32 off = pass ? 0x10u : 8u;                              /* stack double: high word at off, low word at off+4 */
        const u32 scale = pass ? 0x4844u : 0x4848u;                     /* r2 constant: 0.015 / 0.17 */
        const u32 dest = pass ? PMOT_SWIRL_A : PMOT_SWIRL_B;
        const u32 value = guest_call(ctx, SDK_rand) ^ 0x80000000u;   /* rand(), xoris r3,r3,0x8000 */
        g_w32(ctx, sp + off + 4, value);
        g_w32(ctx, sp + off, 0x43300000u);
        set_fpr(ctx, 3, read_f64(ctx, G_TWO52_BIAS));                         /* lis -0x7fbf; lfd 0x49f0: 2^52 + 2^31 bias */
        set_fpr(ctx, 2, g_f32(ctx, F32_INV_32768));                   /* 1/32768 */
        set_fpr(ctx, 0, read_f64(ctx, sp + off));
        set_fpr(ctx, 1, g_f32(ctx, F32_0_5));                   /* 0.5 */
        set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[3]));              /* fsubs */
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - scale));
        {
            double v;
            if (ppc_fma(ctx, ctx->fpr[2], ctx->fpr[3], ctx->fpr[1], true, true, false, &v)) set_fpr(ctx, 1, v);   /* fmsubs f1 = f2*f3 - f1 */
        }
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));              /* fmuls */
        write_f32(ctx, self + dest, ctx->fpr[0]);
    }
    g_w32(ctx, self + PMOT_MODE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801E1D7C PSO3_TWaveEmitter_RandomizeParams (109 instructions). r3 = wave emitter. Fills its parameters with random
 * values: +0x18 = random float (scaled by r13-0x70D8, offset r13-0x70DC), +4 / +8 / +0xC from constants (+0xC = +0x18 plus a
 * constant), +0x10 = random int and +0x14 = a constant (the ranges depend on the global at r13-0x48F8); then a random
 * Y rotation (base angle = global164 << 9, plus a random angle) is applied to the vector at +4 through the Ninja matrix
 * stack (Push, Unit, RotateY, CalcVector, Pop). */
void port_TWaveEmitter_RandomizeParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* +0x18 = random float, +4 / +8 constants, +0xC = constant + +0x18 */
    h113_g2_randbias(ctx, sp, 8, 2, 0);
    set_fpr(ctx, 1, g_f32(ctx, F32_INV_32768));
    set_fpr(ctx, 4, g_f32(ctx, WAVE_RAND_SCALE));
    set_fpr(ctx, 5, (float)(ctx->fpr[0] - ctx->fpr[2]));
    set_fpr(ctx, 3, g_f32(ctx, WAVE_RAND_BASE));
    set_fpr(ctx, 2, g_f32(ctx, F32_0_0));
    set_fpr(ctx, 0, g_f32(ctx, F32_100_0));
    set_fpr(ctx, 5, (float)(ctx->fpr[1] * ctx->fpr[5]));
    set_fpr(ctx, 1, g_f32(ctx, F32_300_0));
    fmadds_to_fpr(ctx, 3, 4, 5, 3);
    write_f32(ctx, self + WAVEEMIT_RANDOM, ctx->fpr[3]);
    write_f32(ctx, self + WAVEEMIT_VEC_X, ctx->fpr[2]);
    write_f32(ctx, self + WAVEEMIT_VEC_Y, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + WAVEEMIT_RANDOM));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, self + WAVEEMIT_VEC_Z, ctx->fpr[0]);
    /* +0x10 = random int, +0x14 = constant; the ranges depend on the selector global */
    if (g_u32(ctx, WAVE_RANGE_SELECT) != 0) {
        h113_g2_randbias(ctx, sp, 8, 1, 0);
        set_fpr(ctx, 3, g_f32(ctx, F32_INV_32768));
        set_fpr(ctx, 2, g_f32(ctx, F32_150_0));
        set_fpr(ctx, 4, (float)(ctx->fpr[0] - ctx->fpr[1]));
        set_fpr(ctx, 1, g_f32(ctx, F32_120_0));
        set_fpr(ctx, 0, g_f32(ctx, F32_0_0));
        set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
        fmadds_to_fpr(ctx, 1, 2, 3, 1);
        const u32 lo = h113_g2_ctiwz(ctx, 1, sp + 0x10);
        ctx->gpr[0] = lo;
        g_w32(ctx, self + WAVEEMIT_INT_PARAM, lo);
        write_f32(ctx, self + WAVEEMIT_CONST_PARAM, ctx->fpr[0]);
    } else {
        h113_g2_randbias(ctx, sp, 0x10, 1, 0);
        set_fpr(ctx, 3, g_f32(ctx, F32_INV_32768));
        set_fpr(ctx, 2, g_f32(ctx, F32_360_0));
        set_fpr(ctx, 4, (float)(ctx->fpr[0] - ctx->fpr[1]));
        set_fpr(ctx, 1, g_f32(ctx, F32_380_0));
        set_fpr(ctx, 0, g_f32(ctx, F32_0_0));
        set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
        fmadds_to_fpr(ctx, 1, 2, 3, 1);
        const u32 lo = h113_g2_ctiwz(ctx, 1, sp + 8);
        ctx->gpr[0] = lo;
        g_w32(ctx, self + WAVEEMIT_INT_PARAM, lo);
        write_f32(ctx, self + WAVEEMIT_CONST_PARAM, ctx->fpr[0]);
    }
    /* random Y rotation: angle = (global164 << 9) + random int */
    u32 angle = guest_call(ctx, PSO3_Global_Get164OrNull_802296B8) << 9;
    ctx->gpr[30] = angle;
    h113_g2_randbias(ctx, sp, 0x10, 3, 0);
    set_fpr(ctx, 2, g_f32(ctx, F32_INV_32768));
    set_fpr(ctx, 1, g_f32(ctx, F32_60_0));
    set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[3]));
    set_fpr(ctx, 0, g_f32(ctx, F32_ANGLE_PER_DEGREE));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    const u32 rnd = h113_g2_ctiwz(ctx, 0, sp + 8);
    ctx->gpr[0] = rnd;
    angle += rnd;
    ctx->gpr[30] = angle;
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, angle);
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, self + WAVEEMIT_VEC_X, self + WAVEEMIT_VEC_X);  /* PSO3_Nj_CalcVector(matrix, in, out) */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801E5178 PSO3_TeamMask_ToIndex_Thunk (10 instructions). Converts a team mask to an index (0x801E51A0) and returns (index << 14) - 0x4000. */
void port_TeamMask_ToIndex_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* team mask -> index, then scale to the 16-bit angle range: (index << 14) - 0x4000 */
    const u32 index = guest_call(ctx, PSO3_TeamMask_ToIndex, ctx->gpr[3]);
    ctx->gpr[3] = (index << 14) - 0x4000u;
    port_frame_leave(ctx, 0x10);
}

/* OwnedTask fields (named in readability round 3). */
enum {
    OWNEDTASK_FIELD_18 = 0x18,   /* s32 set to -1 (none) by Create */
};

/** 801E5874 PSO3_OwnedTask_Create (21 instructions). r3 = task object. Runs PSO3_OwnedTask_Ctor, then sets the vtable
 * (0x8046D5C8) at +8, +0x14 = 0, +0x18 = -1, +0 = 2. Returns the object. */
void port_OwnedTask_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base constructor, then the vtable and the initial field values */
    guest_call(ctx, PSO3_OwnedTask_Ctor, self);
    g_w32(ctx, self + OWNEDTASK_VTABLE, OWNEDTASK_VTABLE_ADDR);                    /* lis -0x7fb9; addi -0x2a38 */
    g_w32(ctx, self + REQ_STATE, 0);
    g_w32(ctx, self + OWNEDTASK_FIELD_18, 0xFFFFFFFFu);
    g_w32(ctx, self, 2);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801EF300 PSO3_Object_Set110 (12 instructions). Stores the global at +0x164 of the object pointed to by r13-0x4450
 *  (or 0) into self+0x110. Argument: r3 = object. */
void port_Object_Set110(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 value = guest_call(ctx, PSO3_Global_Get164OrNull_802296B8);                     /* Global_Get164OrNull */
    g_w32(ctx, self + OBJECT_GLOBAL164, value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F9F8C PSO3_TCFigureDarkGunner_MotionTick (115 instructions). Per-frame update of the Dark Gunner figure: speed cache,
 *  group vertex shift, glow value (+0x568) ramp, bone points, light/fog, motion flags for the 4 parts, attack sequence,
 *  and a particle spawn when the figure is in a given state. */
void port_TCFigureDarkGunner_MotionTick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCFigureDarkGunner_CacheSpeedParam, self);                 /* CacheSpeedParam */
    /* when the figure tick changed, shift the two vertex groups */
    const u32 cached = g_u32(ctx, DGUNNER_TICK_CACHE);
    const u32 current = g_u32(ctx, G_GAME_FIGURE_TICK);
    ctx->gpr[0] = cached; ctx->gpr[3] = current;
    if ((s32)cached != (s32)current) {
        g_w32(ctx, DGUNNER_TICK_CACHE, current);
        guest_call(ctx, PSO3_Ui2D_ShiftGroupVertices, g_u32(ctx, DGUNNER_GROUP_A), 8, 0, 1);   /* Ui2D_ShiftGroupVertices */
        guest_call(ctx, PSO3_Ui2D_ShiftGroupVertices, g_u32(ctx, DGUNNER_GROUP_B), 8, 0, 0);
    }
    /* glow value: ramp towards the maximum or the minimum depending on the flag */
    if (g_u32(ctx, self + DGUNNER_FLAGS) & DGUNNER_FLAG_GLOW_UP) {           /* ramp up, clamp at the upper limit */
        set_fpr(ctx, 2, g_f32(ctx, DGUNNER_GLOW_STEP));
        set_fpr(ctx, 1, g_f32(ctx, self + DGUNNER_GLOW));
        set_fpr(ctx, 0, g_f32(ctx, DGUNNER_GLOW_MAX));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
        if (!(ctx->fpr[1] < ctx->fpr[0])) ctx->fpr[1] = ctx->ps1[1] = ctx->fpr[0];
        write_f32(ctx, self + DGUNNER_GLOW, ctx->fpr[1]);
    } else {                                            /* ramp down, clamp at the lower limit */
        set_fpr(ctx, 2, g_f32(ctx, self + DGUNNER_GLOW));
        set_fpr(ctx, 1, g_f32(ctx, DGUNNER_GLOW_STEP));
        set_fpr(ctx, 0, g_f32(ctx, DGUNNER_GLOW_MIN));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
        if (!(ctx->fpr[1] > ctx->fpr[0])) ctx->fpr[1] = ctx->ps1[1] = ctx->fpr[0];
        write_f32(ctx, self + DGUNNER_GLOW, ctx->fpr[1]);
    }
    guest_call(ctx, PSO3_TCFigureDarkGunner_UpdateBonePoints, self);                 /* UpdateBonePoints */
    guest_call(ctx, PSO3_Light_ApplySceneLight_8008ECB8);                       /* Light_ApplySceneLight */
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);                       /* Fog_Enable */
    /* the four part objects get their flag set or cleared together */
    u32 on = 0;
    ctx->gpr[30] = 0;
    if (g_u32(ctx, self + DGUNNER_FLAGS) & DGUNNER_FLAG_PARTS_ON) {
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x22) == 0) on = 1;
    }
    ctx->gpr[29] = on;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[28] = i;
        ctx->gpr[30] = i * 4;
        const u32 part = g_u32(ctx, self + DGUNNER_PARTS + i * 4);
        ctx->gpr[3] = part;
        if (part != 0) {
            if (on != 0) guest_call(ctx, PSO3_Object_Set340One, part);   /* Object_Set340One */
            else guest_call(ctx, PSO3_Object_Clear340, part);           /* Object_Clear340 */
        }
    }
    ctx->gpr[28] = 4; ctx->gpr[30] = 16;
    /* run the attack sequence while one is active */
    if (g_u32(ctx, self + DGUNNER_ATTACK) != 0) guest_call(ctx, PSO3_TCFigureDarkGunner_UpdateAttackSequence, self);   /* UpdateAttackSequence */
    /* every 4th tick with the spark flag: spawn a particle at the figure, lifted by the glow value */
    do {
        if ((g_u32(ctx, G_GAME_FIGURE_TICK) & 3) != 0) break;
        if ((g_u32(ctx, self + DGUNNER_FLAGS) & DGUNNER_FLAG_SPARKS) == 0) break;
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x22) != 0) break;
        set_fpr(ctx, 1, g_f32(ctx, DGUNNER_VCALL_F1));
        set_fpr(ctx, 2, g_f32(ctx, DGUNNER_VCALL_F2));
        set_fpr(ctx, 3, g_f32(ctx, DGUNNER_VCALL_F3));
        const u32 vtable = g_u32(ctx, self + TOBJECT_VTABLE);
        const u32 method = g_u32(ctx, vtable + 0x2C);
        ctx->gpr[12] = method; ctx->ctr = method;
        if (guest_call(ctx, method, self) == 0) break;
        guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, self, sp + STK_DG_POS, 0);  /* GetPosAndRot */
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_DG_POS_Y));
        set_fpr(ctx, 0, g_f32(ctx, self + DGUNNER_GLOW));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, sp + STK_DG_POS_Y, ctx->fpr[0]);
        guest_call(ctx, PSO3_Particle_Create_800348C4, sp + STK_DG_POS, DGUNNER_PARTICLE);     /* Particle_Create */
    } while (0);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 801FA158 PSO3_TCFigureDarkGunner_UpdateBonePoints (138 instructions). r3 = figure. Once-only init of a blend factor
 * (r13-0x47d0), then, in the figure's matrix frame (Nj push / translate / rotate), computes five bone points
 * (bones 4,5,6,7 into +0x588/+0x594/+0x5a0/+0x5ac, bone 0x29 into +0x57c), pulls each of the four points towards the
 * base point at +0x57c by the blend factor, and finally adds the float at +0x568 to +0x580. */
void port_TCFigureDarkGunner_UpdateBonePoints(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30); (void)sp;
    ctx->gpr[31] = self;
    if ((s8)g_u8(ctx, DGUNNER_BLEND_INIT_FLAG) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, DGUNNER_BLEND_INITIAL));
        g_w8(ctx, DGUNNER_BLEND_INIT_FLAG, 1);
        write_f32(ctx, DGUNNER_BLEND, ctx->fpr[0]);
    }
    /* enter the figure's matrix frame: position, then Z and Y rotation */
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, self, sp + STK_DG_POS, sp + STK_DG_ROT);
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);              /* lis -0x7fac; addi -0x2cc0 */
    guest_call(ctx, PSO3_Nj_Translate_80388288, sp + STK_DG_POS);
    guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, g_u32(ctx, sp + STK_DG_ROT_Z));
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, sp + STK_DG_ROT_Y));
    guest_call(ctx, PSO3_TObjMotion_GetF_C0, self);
    guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionShadow, self);
    /* bone points 4..7 and the base bone 0x29 */
    guest_call(ctx, PSO3_TCFigure_CalcBonePoint, self, 4, self + DGUNNER_POINT_4, 0);
    guest_call(ctx, PSO3_TCFigure_CalcBonePoint, self, 5, self + DGUNNER_POINT_5, 0);
    guest_call(ctx, PSO3_TCFigure_CalcBonePoint, self, 6, self + DGUNNER_POINT_6, 0);
    guest_call(ctx, PSO3_TCFigure_CalcBonePoint, self, 7, self + DGUNNER_POINT_7, 0);
    guest_call(ctx, PSO3_TCFigure_CalcBonePoint, self, 0x29, self + DGUNNER_BASE_POINT, 0);
    /* pull the four points towards the base point: p = base + blend * (p - base) */
    for (u32 k = 0; k < 12; k++) {                           /* each of the 4 points x (x, y, z) */
        const u32 target = self + DGUNNER_POINT_4 + 4 * k, base = self + DGUNNER_BASE_POINT + 4 * (k % 3);
        set_fpr(ctx, 2, g_f32(ctx, base));
        set_fpr(ctx, 0, g_f32(ctx, target));
        set_fpr(ctx, 1, g_f32(ctx, DGUNNER_BLEND));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[2]));
        fmadds_to_fpr(ctx, 0, 1, 0, 2);                             /* f0 = f1 * f0 + f2 */
        write_f32(ctx, target, ctx->fpr[0]);
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    /* finally raise the base point's Y by the glow value */
    set_fpr(ctx, 1, g_f32(ctx, self + DGUNNER_BASE_Y));
    set_fpr(ctx, 0, g_f32(ctx, self + DGUNNER_GLOW));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, self + DGUNNER_BASE_Y, ctx->fpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8021D444 PSO3_ByteSwap16At2And32Alt51 (19 instructions). Byte-swaps the u16 at +2 and the u32 words at +8, +0xC, +0x10, +0x14. */
void port_ByteSwap16At2And32Alt51(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* swap the u16 at +2, then the four words at +8..+0x14 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x10);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x14);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022DD78 PSO3_ByteSwap16At2And32Alt45 (13 instructions). Byte-swaps the 16-bit field at +2, then the block at +0xC. */
void port_ByteSwap16At2And32Alt45(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* swap the u16 at +2, then the block at +0xC */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                 /* ByteSwap16AtPlus2 */
    guest_call(ctx, PSO3_ByteSwap16And32_Alt4, self + 0xC);           /* ByteSwap16And32_Alt4 */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022E174 PSO3_ByteSwap16At2And16Alt48 (20 instructions). Byte-swaps the u16 at +2 and four 0x14-halfword blocks at
 * +8, +0x30, +0x58, +0x80 (stride 0x28). */
void port_ByteSwap16At2And16Alt48(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[29] = self;
    /* swap the u16 at +2, then four blocks (stride 0x28) from +8 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk, self + ctx->gpr[31] + 8);
        ctx->gpr[30]++;
        ctx->gpr[31] += 0x28;
    } while ((s32)ctx->gpr[30] < 4);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8022ED88 PSO3_ByteSwap16At2And32And16Alt6 (13 instructions). Byte-swaps the 16-bit value at +2, then the record at
 *  +8 (ByteSwap32And16Alt6). Argument: r3 = record. */
void port_ByteSwap16At2And32And16Alt6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* swap the u16 at +2, then the record at +8 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                                 /* ByteSwap16AtPlus2 */
    guest_call(ctx, PSO3_ByteSwap32And16Alt6, self + 8);                             /* ByteSwap32And16Alt6 */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022EDBC PSO3_ByteSwap16At2And16Alt9 (22 instructions). Swaps the u16 at +2 and at +8, then 16 records of stride 0x10
 * starting at +0xc (u16, u16, u32, nop, u16 each). */
void port_ByteSwap16At2And16Alt9(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[29] = self;
    /* swap the u16 at +2 and at +8, then 16 records (stride 0x10) from +0xC */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 8);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_ByteSwap16And32_Alt9, self + ctx->gpr[31] + 0xC);
        ctx->gpr[30]++;
        ctx->gpr[31] += 0x10;
    } while ((s32)ctx->gpr[30] < 0x10);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8022EE14 PSO3_ByteSwap16At2And32And16Alt5 (13 instructions). Swaps the u16 at +2, then the block at +8. */
void port_ByteSwap16At2And32And16Alt5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    /* swap the u16 at +2, then the block at +8 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32And16Alt5, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022EE84 PSO3_ByteSwap32And16Alt6 (15 instructions). r3 = record. Byte-swaps it in place: the group handled by
 * PSO3_ByteSwap16InPlace_Thunk22 (0x8022EEC0) at +0, the 32-bit word at +0x11C and the 16-bit word at +0x116. */
void port_ByteSwap32And16Alt6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* swap the leading group, the word at +0x11C and the halfword at +0x116 */
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk22, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x11C);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x116);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022EEC0 PSO3_ByteSwap16InPlace_Thunk22 (13 instructions). Byte-swaps the u16 at +0 and the u16 at +2. */
void port_ByteSwap16InPlace_Thunk22(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* swap the halfwords at +0 and +2 */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 2);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022F090 PSO3_ByteSwap32And16Alt11 (23 instructions). Byte-swaps a 32-bit value at +0x10, 31 halfwords from +0x14,
 *  and one halfword at +0x54. */
void port_ByteSwap32And16Alt11(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* swap the word at +0x10, 31 halfwords from +0x14, and the halfword at +0x54 */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x10);          /* ByteSwap32InPlace */
    u32 i = 0, off = 0;
    do {
        ctx->gpr[30] = i; ctx->gpr[31] = off;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + (off + 0x14));   /* ByteSwap16InPlace */
        i++; off += 2;
    } while ((s32)i < 0x1F);
    ctx->gpr[30] = i; ctx->gpr[31] = off;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x54);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8022F1E0 PSO3_ByteSwap32And16Alt5 (15 instructions). Byte-swaps a halfword at +0 and words at +8 and +0xC. */
void port_ByteSwap32And16Alt5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* swap the halfword at +0 and the words at +8 and +0xC */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);                 /* ByteSwap16InPlace */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);             /* ByteSwap32InPlace */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022F5B4 PSO3_ByteSwap16And32_Alt4 (34 instructions). r3 = record. Byte-swaps in place: 16-bit words at +4 and +6,
 * eight 16-bit words from +8, the 32-bit word at +0x24, and 36 16-bit words from +0x28. */
void port_ByteSwap16And32_Alt4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* swap the halfwords at +4 / +6, eight halfwords from +8, the word at +0x24, 36 halfwords from +0x28 */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + ctx->gpr[31] + 8);
        ctx->gpr[30]++;
        ctx->gpr[31] += 2;
    } while ((s32)ctx->gpr[30] < 8);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0x24);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + ctx->gpr[31] + 0x28);
        ctx->gpr[30]++;
        ctx->gpr[31] += 2;
    } while ((s32)ctx->gpr[30] < 0x24);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80233CD0 PSO3_Vec3_Copy_ThunkM (9 instructions). r3 = object, r4 = source vector. Copies the vector into the
 * object's vector at +0x18 (PSO3_Vec3_Copy). Returns object + 0x18. */
void port_Vec3_Copy_ThunkM(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r3 = the object's vector; copy the source into it */
    ctx->gpr[3] = self + THUNKM_VEC3;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + THUNKM_VEC3, src);
    port_frame_leave(ctx, 0x10);
}

/** 8023D2FC PSO3_GetGlobalByte6CCC_Thunk16 (18 instructions). Initialises a command record: base init (byte 0 from the
 *  global), byte +4 = 0x4F, byte +1 = 3, halfword +0xA = 0. Returns the record. Argument: r3 = record. */
void port_GetGlobalByte6CCC_Thunk16(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    /* command record: kind bytes and a zeroed halfword */
    g_w8(ctx, self + 4, 0x4F);
    g_w8(ctx, self + 1, 3);
    g_w16(ctx, self + 0xA, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023DA14 PSO3_Battle_OnPacketReceived (13 instructions). Byte-swaps the packet's header word (0x8023DAB4) then recreates and applies the card server state (0x8023DA48). */
void port_Battle_OnPacketReceived(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* convert the header from big endian, then apply the packet to the card server */
    guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkS, self);
    guest_call(ctx, PSO3_TCardServerBase_RecreateAndApply, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023DAB4 PSO3_ByteSwap32InPlace_ThunkS (9 instructions). Byte-swaps the 32-bit word at +8. Argument: r3 = record. */
void port_ByteSwap32InPlace_ThunkS(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);                             /* ByteSwap32InPlace */
    port_frame_leave(ctx, 0x10);
}

/** 8023ED88 PSO3_Battle_ApplyPacket (242 instructions). r3 = battle object, r4 = received packet. Builds on the stack
 * a table of 16-byte entries (s16 packet type at +0, a pointer-to-member-function record at +4) - the base copied from
 * 0x8041A71C and patched with member-function records read from the object at 0x8047B070 - descrambles the packet
 * (PSO3_Packet_Descramble), calls the trace hook, then walks the table for the entry whose type equals the signed byte
 * at packet + 4 and calls its member function (__ptmf_scall with this = r3, argument = the packet). The walk stops
 * at the first negative type (r3 then holds the byte offset reached). The original also uses r14..r30 as scratch
 * registers (restored by its lmw); the port keeps them untouched. */
typedef struct { u16 dst; u16 src; } h113_g2_Patch;  /* sp offset <- word at 0x8047B070 + src */
static const h113_g2_Patch h113_g2_patches[] = {
    {0x1EC,0xEC},{0x90,0xE4},{0x18C,0xF0},{0x98,0xEC},{0x190,0xF4},{0xA0,0xF0},
    {0x194,0xF8},{0xA4,0xF4},{0x198,0xFC},{0xA8,0xF8},{0x19C,0x100},{0xB0,0xFC},
    {0x1A0,0x104},{0xB4,0x100},{0x1A4,0x108},{0xB8,0x104},{0x1A8,0x10C},{0xC0,0x108},
    {0x1AC,0x110},{0xC4,0x10C},{0x1B0,0x114},{0xC8,0x110},{0x1B4,0x118},{0xD0,0x114},
    {0x1B8,0x11C},{0xD4,0x118},{0x1BC,0x120},{0xD8,0x11C},{0x1C0,0x124},{0xE0,0x120},
    {0x1C4,0x128},{0xE4,0x124},{0x1C8,0x12C},{0xE8,0x128},{0x1CC,0x130},{0xF0,0x12C},
    {0x1D0,0x134},{0xF4,0x130},{0x1D4,0x138},{0xF8,0x134},{0x1D8,0x13C},{0x100,0x138},
    {0x1DC,0x140},{0x104,0x13C},{0x1E0,0x144},{0x108,0x140},{0x1E4,0x148},{0x110,0x144},
    {0x114,0x148},{0x1E8,0x14C},{0x10,0x84},{0x14,0x88},{0x18,0x8C},{0x20,0x90},
    {0x24,0x94},{0x28,0x98},{0x30,0x9C},{0x34,0xA0},{0x38,0xA4},{0x40,0xA8},
    {0x44,0xAC},{0x48,0xB0},{0x50,0xB4},{0x54,0xB8},{0x58,0xBC},{0x60,0xC0},
    {0x64,0xC4},{0x68,0xC8},{0x70,0xCC},{0x74,0xD0},{0x78,0xD4},{0x80,0xD8},
    {0x84,0xDC},{0x88,0xE0},{0x94,0xE8},{0x118,0x14C},{0x120,0x150},{0x124,0x154},
    {0x128,0x158},{0x130,0x15C},{0x134,0x160},{0x138,0x164},{0x140,0x168},{0x144,0x16C},
    {0x148,0x170},{0x150,0x174},{0x154,0x178},{0x158,0x17C},{0x160,0x180},{0x164,0x184},
    {0x168,0x188},{0x170,0x18C},{0x174,0x190},{0x178,0x194},
};
void port_Battle_ApplyPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x240);
    const u32 tmpl = PKT_TABLE_TEMPLATE;                         /* lis -0x7fbe; addi -0x58e4 */
    const u32 src = PKT_PTMF_SOURCE;                          /* lis -0x7fb8; addi -0x4f90 */
    const u32 desc = G_GAME_ITEM_RENDER_PTMF_LAST;                         /* lis -0x7fbd; addi -0x1628 */
    ctx->gpr[31] = pkt;
    /* build the entry table on the stack: the template, then the member-function records patched in */
    g_w32(ctx, sp + STK_PKT_SELF, self);
    for (u32 k = 0; k < 96; k++) g_w32(ctx, sp + STK_PKT_TABLE + 4 * k, g_u32(ctx, tmpl + 4 * k));   /* 48 x 8-byte copy */
    for (u32 i = 0; i < sizeof(h113_g2_patches) / sizeof(h113_g2_patches[0]); i++)
        g_w32(ctx, sp + h113_g2_patches[i].dst, g_u32(ctx, src + h113_g2_patches[i].src));
    g_w32(ctx, sp + STK_PKT_DESC, g_u32(ctx, desc));
    g_w32(ctx, sp + STK_PKT_DESC + 4, g_u32(ctx, desc + 4));
    g_w32(ctx, sp + STK_PKT_DESC + 8, g_u32(ctx, desc + 8));
    /* descramble the packet and trace it */
    guest_call(ctx, PSO3_Packet_Descramble, pkt, g_u32(ctx, desc), desc);
    guest_call(ctx, PSO3_Battle_PacketTraceHook, pkt);                           /* PSO3_Battle_PacketTraceHook (blr) */
    /* find the entry whose type equals the packet type and call its member function */
    const s32 type = g_s8(ctx, pkt + PKT_TYPE);
    u32 off = 0;
    for (;;) {
        const u32 entry = sp + STK_PKT_TABLE + off;
        const s32 key = g_s16(ctx, entry);
        if (key < 0) break;
        if (type == key) {
            ctx->gpr[12] = entry + PKT_ENTRY_PTMF;
            guest_call(ctx, SDK___ptmf_scall, g_u32(ctx, sp + STK_PKT_SELF), pkt);
            ctx->gpr[31] = saved_r31;
            port_frame_leave(ctx, 0x240);
            return;
        }
        off += PKT_ENTRY_SIZE;
    }
    ctx->gpr[3] = off;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x240);
}

/** 80240CF0 PSO3_Battle_CanLocalControl (23 instructions). Returns 1 unless the scene is 0xF; in scene 0xF returns 1 only when the flag at r13-0x6A30 is 0
 *  and the words at r13-0x5BB8 and r13-0x5BAC are equal. */
void port_Battle_CanLocalControl(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if ((s32)guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xF) {
        if (g_s32(ctx, BATTLE_LOCAL_LOCK) != 0) ctx->gpr[3] = 0;
        else {
            ctx->gpr[3] = g_u32(ctx, G_GAME_HUD_SEAT);
            ctx->gpr[3] = (s32)ctx->gpr[3] == g_s32(ctx, G_HUD_SEAT_OTHER) ? 1 : 0;
        }
    } else {
        guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8);                    /* result unused */
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x10);
}

/** 80242EC0 PSO3_Pkt_ByteSwapHdr16_32 (13 instructions). Packet header: swaps the u16 at +2 and the u32 at +8. */
void port_Pkt_ByteSwapHdr16_32(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    /* swap the u16 at +2 and the u32 at +8 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802431F8 PSO3_GetGlobalByte6CCC_Thunk14 (18 instructions). r3 = object. Runs PSO3_GetGlobalByte6CCC on it, calls the
 * empty stub (0x8022F378) with object + 8, then sets byte +4 = 3 and byte +1 = 8. Returns the object. */
void port_GetGlobalByte6CCC_Thunk14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base init, empty stub on +8, then the two kind bytes */
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    guest_call(ctx, PSO3_Stub_Nop_X, self + 8);
    g_w8(ctx, self + 4, 3);
    g_w8(ctx, self + 1, 8);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80258794 PSO3_Mem_MoveThunk8 (28 instructions). Shifts the 64-entry table of 8-byte records at 0x804EB9A8 up by one
 * (memmove of 8 bytes, entry 62 to 63 first, down to entry 0 to 1), then stores r3 / r4 as the new first record. Returns
 * the table base. */
void port_Mem_MoveThunk8(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    const u32 table = G_RESET_PAIRS;                           /* lis -0x7fb1; addi -0x4658 */
    ctx->gpr[27] = a3;
    ctx->gpr[28] = a4;
    ctx->gpr[29] = RESETPAIR_LAST_INDEX;
    ctx->gpr[30] = table;
    ctx->gpr[31] = RESETPAIR_LAST_OFFSET;
    /* shift every entry up by one, from the last, then store the new first entry */
    do {
        guest_call(ctx, SDK_memmove, table + ctx->gpr[31], table + ((ctx->gpr[29] - 1) << 3), RESETPAIR_SIZE);
        ctx->gpr[29]--;
        ctx->gpr[31] -= RESETPAIR_SIZE;
    } while ((s32)ctx->gpr[29] >= 1);
    g_w32(ctx, table, a3);
    g_w32(ctx, table + 4, a4);
    ctx->gpr[3] = table;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8026B880 PSO3_TCardAssistServer_GetCardRecord (9 instructions). Returns the card table record for the id at +0x10. */
void port_TCardAssistServer_GetCardRecord(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_CardTable_GetRecordById_b_8023FB34, g_u32(ctx, self + CARDASSIST_CARD_ID));   /* CardTable_GetRecordById_b */
    port_frame_leave(ctx, 0x10);
}

/** 802779FC PSO3_Attack_TestGroupA (163 instructions). Tests whether the attack described by a record (r4) of the ability
 *  context (r3) triggers a group-A effect: walks the attack's ability records from the last to the first (and their
 *  up-to-3 sub-slots from the last to the first), then the 9 live-state slots of the attacker's card, classifying each
 *  with AttackFlag_ClassifyGroupA. Returns 1 as soon as one classifies true, 0 when one sets the abort word or none does.
 *  Arguments: r3 = ability context, r4 = attack record, r5 = slot index (signed 16 bit). */
void port_Attack_TestGroupA(CPUState* ctx) {
    const u32 self = ctx->gpr[3], attack = ctx->gpr[4], slot_idx = ctx->gpr[5];
    u32 saved[10];
    for (int i = 0; i < 10; i++) saved[i] = ctx->gpr[22 + i];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[28] = self;
    ctx->gpr[29] = attack;
    ctx->gpr[30] = slot_idx;
    /* the whole test runs in the helper; r28..r30 keep the arguments like the original */
    const u32 result = h113_g4_testA(ctx, self, attack, slot_idx, sp);
    ctx->gpr[3] = result;
    for (int i = 0; i < 10; i++) ctx->gpr[22 + i] = saved[i];
    port_frame_leave(ctx, 0x40);
}

/** 80292300 PSO3_Object_CheckSubA4 (11 instructions). Returns (Object_TestXor(self + OBJECT_SUBA4) != 0). */
void port_Object_CheckSubA4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 r = guest_call(ctx, PSO3_Object_TestXor, self + OBJECT_SUBA4);
    ctx->gpr[3] = r != 0;
    port_frame_leave(ctx, 0x10);
}

/** 802DD418 PSO3_Field34_Equals_ThunkA (25 instructions). Returns 1 when field +0x34 equals 1 and the counter at r13-0x3DA4
 *  is at least 0x28, or when field +0x34 equals 2; else 0. Argument: r3 = menu object. */
void port_Field34_Equals_ThunkA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* state 1 only counts after 0x28 frames; state 2 always */
    u32 result;
    if (guest_call(ctx, PSO3_Field34_Equals, self, 1) != 0 && g_s32(ctx, MOVEFILE_FRAME_COUNTER) >= 0x28) result = 1;
    else result = guest_call(ctx, PSO3_Field34_Equals, self, 2) != 0 ? 1 : 0;
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802DD560 PSO3_TCCAdAeMultiPlyMoveFile_AnimateHeldCard (45 instructions). While bit 0 of +0x498 is set, moves the held card sprite: counts frames in +0x470;
 *  after 30 frames snaps the position (+0x45C) to the slot position (self + 0x2D0 + [+0x456]*0x60 + [+0x454]*0x30) and resets the counter, otherwise adds the
 *  velocity (+0x468/+0x46C) to the position (+0x45C/+0x460) and, when the card object (+0x450) exists, calls SetXY18(obj+0x1C, x, y). */
void port_TCCAdAeMultiPlyMoveFile_AnimateHeldCard(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + MOVEFILE_FLAGS) & 1) {
        /* count the frame; after 30 frames snap to the slot position, else move by the velocity */
        const u32 count = g_u32(ctx, self + MOVEFILE_ANIM_FRAME) + 1;
        g_w32(ctx, self + MOVEFILE_ANIM_FRAME, count);
        if ((s32)count > 0x1E) {
            const u32 slot = self + (u32)((g_s16(ctx, self + MOVEFILE_ROW) * MOVEFILE_SLOT_ROW_STRIDE) + (g_s16(ctx, self + MOVEFILE_COL) * MOVEFILE_SLOT_COL_STRIDE) + MOVEFILE_SLOT_POS);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + MOVEFILE_POS, slot);        /* PSO3_Vec3_Copy(dest, src) */
            g_w32(ctx, self + MOVEFILE_ANIM_FRAME, 0);
        } else {
            set_fpr(ctx, 1, g_f32(ctx, self + MOVEFILE_POS));
            set_fpr(ctx, 0, g_f32(ctx, self + MOVEFILE_VEL));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, self + MOVEFILE_POS, ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, self + MOVEFILE_POS_Y));
            set_fpr(ctx, 0, g_f32(ctx, self + MOVEFILE_VEL_Y));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, self + MOVEFILE_POS_Y, ctx->fpr[0]);
            /* move the card object's sprite to the new position */
            ctx->gpr[3] = g_u32(ctx, self + MOVEFILE_CARD_OBJ);
            if (ctx->gpr[3] != 0) {
                set_fpr(ctx, 1, g_f32(ctx, self + MOVEFILE_POS));
                set_fpr(ctx, 2, g_f32(ctx, self + MOVEFILE_POS_Y));
                guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, ctx->gpr[3] + AELAYER_ELEM);    /* PSO3_CardObj_SetXY18(obj+0x1C, f1, f2) */
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802DE1E0 PSO3_TCCAdAeMultiPlyMoveFile_RebuildHeldPlates (89 instructions). For up to four slots (state words at
 * 0x804F5F58 + 8*i, kind at +4, plate pointers at 0x804F5F78 + 4*i): when the slot state is 0 and its plate exists and
 * carries flag 0x80, the old plate is deleted and a new TAeLayer is created from the table at 0x80423C90; on failure the
 * slot is marked -1 and the loop stops. On success the plate gets flag 0x80 and a layout element (kind 4) is set up in
 * the layout at self+0x6c from the table at 0x80423BF0, and the slot state becomes 1. r3 = owner object. */
void port_TCCAdAeMultiPlyMoveFile_RebuildHeldPlates(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 ret = self;
    const u32 saved_regs[8] = { ctx->gpr[24], ctx->gpr[25], ctx->gpr[26], ctx->gpr[27], ctx->gpr[28], ctx->gpr[29], ctx->gpr[30], ctx->gpr[31] };
    const u32 sp = port_frame_enter(ctx, 0x30); (void)sp;
    const u32 slots = HELD_SLOT_TABLE;                           /* lis -0x7fb1; addi 0x5f58 */
    const u32 plates = HELD_PLATE_PTRS;                          /* lis -0x7fb1; addi 0x5f78 */
    ctx->gpr[28] = self;
    ctx->gpr[31] = slots;
    ctx->gpr[29] = 0;
    ctx->gpr[27] = 0;
    ctx->gpr[26] = 0;
    ctx->gpr[25] = plates;
    do {
        const u32 slot = slots + ctx->gpr[26];
        const u32 pi = ctx->gpr[27];
        ctx->gpr[30] = slot;
        /* only slots in state 0 are rebuilt */
        if (g_u32(ctx, slot) == 0) {
            ctx->gpr[25] = plates;
            u32 plate = g_u32(ctx, plates + pi);
            ret = plate;
            if (plate != 0) {
                ret = guest_call(ctx, PSO3_CardObjFlags_Test80, plate + AELAYER_ELEM);   /* has flag 0x80 */
                if (ret != 0) {
                    plate = g_u32(ctx, plates + pi);
                    ret = plate;
                    if (plate != 0) {
                        ret = guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, plate);  /* mark for delete */
                        g_w32(ctx, plates + pi, 0);
                    }
                    /* create the replacement plate layer; on failure mark the slot -1 and stop */
                    const u32 owner = g_u32(ctx, self + MOVEFILE_OWNER);
                    const u32 key = g_u32(ctx, HELD_PLATE_KEYS + pi);   /* lis -0x7fbe; addi 0x3c90 */
                    ret = guest_call(ctx, PSO3_TAeLayer_Create, owner, key, 1);
                    g_w32(ctx, plates + pi, ret);
                    ret = g_u32(ctx, plates + pi);
                    if (ret == 0) {
                        g_w32(ctx, slot, 0xFFFFFFFFu);
                        const u32 slot_again = slots + ctx->gpr[26];
                        g_w32(ctx, slot_again + HELDSLOT_KIND, 0);
                        ret = slot_again;
                        break;
                    }
                    /* flag the new plate and set up its layout element (kind 4) from the layout table */
                    const u32 kind = g_u32(ctx, slot + HELDSLOT_KIND);
                    ctx->gpr[24] = kind;
                    ret = guest_call(ctx, PSO3_CardObjFlags_Set80, ret + AELAYER_ELEM);   /* set flag 0x80 */
                    const u32 menu_state = g_u32(ctx, self + MOVEFILE_STATE);
                    u32 r5 = g_u32(ctx, plates + pi);
                    const u32 r7 = ((1u - menu_state) != 0) ? 1u : 0u;
                    if (r5 != 0) r5 += AELAYER_ELEM;
                    u32 t = kind << 30;
                    const u32 hi = kind >> 31;
                    t -= hi;
                    u32 r3 = ((t << 2) | (t >> 30)) + hi;
                    const s32 quarter = (s32)kind / 4;               /* srawi 2; addze */
                    const u32 r4 = HELD_PLATE_LAYOUTS + (r7 << 5);         /* lis -0x7fbe; addi 0x3bf0 */
                    r3 = r4 + (r3 << 3);
                    const u32 entry = g_u32(ctx, r3 + ((u32)quarter << 2));
                    const u32 layout = g_u32(ctx, self + MOVEFILE_LAYOUT);
                    ret = guest_call(ctx, PSO3_LayoutElem_SetKind4, layout + AELAYER_ELEM, entry, r5, 0);
                    g_w32(ctx, slot, 1);
                }
            }
        }
        ctx->gpr[29]++;
        ctx->gpr[26] += HELDSLOT_SIZE;
        ctx->gpr[27] += 4;
    } while ((s32)ctx->gpr[29] < 4);
    ctx->gpr[3] = ret;
    ctx->gpr[24] = saved_regs[0]; ctx->gpr[25] = saved_regs[1]; ctx->gpr[26] = saved_regs[2]; ctx->gpr[27] = saved_regs[3];
    ctx->gpr[28] = saved_regs[4]; ctx->gpr[29] = saved_regs[5]; ctx->gpr[30] = saved_regs[6]; ctx->gpr[31] = saved_regs[7];
    port_frame_leave(ctx, 0x30);
}

/** 802DEC20 PSO3_TCCAdAeMultiPlyMoveFile_State1_Update (43 instructions). State 1 of the move-file menu: builds the layout
 *  on entry, switches to state 2 when layers are missing or the held card object has flag 0x80. */
void port_TCCAdAeMultiPlyMoveFile_State1_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {      /* IsStateJustChanged */
        g_w32(ctx, MOVEFILE_FRAME_COUNTER, 0);
        guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_BuildLayout_Internal, self);             /* BuildLayout_Internal */
    }
    if (guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_AreLayersMissing, self) != 0) {      /* AreLayersMissing */
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 2);          /* SetState */
    } else {
        g_w32(ctx, MOVEFILE_FRAME_COUNTER, g_u32(ctx, MOVEFILE_FRAME_COUNTER) + 1);
        guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_RebuildHeldPlates, self);             /* RebuildHeldPlates */
        guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_RefreshSlotTexts, self, 0);          /* RefreshSlotTexts */
        guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_AnimateHeldCard, self);             /* AnimateHeldCard */
        if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + MOVEFILE_LAYOUT) + AELAYER_ELEM) != 0)   /* CardObjFlags_Test80 */
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 2);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802DECCC PSO3_TCCAdAeMultiPlyMoveFile_UpdateStates (34 instructions). Per-frame update of the move-file menu: if +0x60
 *  is 0 the state is set to 3; then state 1 / 2 run their update, state 3 requests the close. Argument: r3 = menu. */
void port_TCCAdAeMultiPlyMoveFile_UpdateStates(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + MOVEFILE_RUN_FLAG) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);    /* MenuSeqBase_SetState */
    const s32 state = g_s32(ctx, self + MOVEFILE_STATE);
    if (state == 1) guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_State1_Update, self);                 /* State1_Update */
    else if (state == 2) guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_State2_Update, self);            /* State2_Update */
    else if (state == 3) guest_call(ctx, PSO3_TCCMenuSeqBase_RequestClose, self);            /* MenuSeqBase_RequestClose */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F9958 PSO3_LayoutElem_SetDrawCallback_Thunk2 (18 instructions). Calls LayoutElem_SetDrawCallback(a, b, callback, arg)
 *  with callback 0x802F9E18 when r6 is non-zero, else 0x802F9E3C; the old r5 becomes the callback argument. */
void port_LayoutElem_SetDrawCallback_Thunk2(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], arg = ctx->gpr[5], flag = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[7] = 0x80300000u;                          /* lis -0x7fd0, left in r7 */
    /* choose the draw callback by the flag; the old r5 is passed on as its argument */
    if (flag != 0)
        guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, a, b, PSO3_TCAeLayDiceCharge_Draw_ThunkA /* lis -0x7fd0; addi -0x61e8 */, arg);
    else
        guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, a, b, PSO3_TCAeLayDiceCharge_Draw_ThunkB /* lis -0x7fd0; addi -0x61c4 */, arg);
    port_frame_leave(ctx, 0x10);
}
