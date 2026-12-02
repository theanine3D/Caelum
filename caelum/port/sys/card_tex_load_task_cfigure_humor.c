/* Hot-function batch119 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch119.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static float h119_g1_r2f(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }
static u32 h119_g1_vcall(CPUState* ctx, u32 method, u32 self) {
    ctx->gpr[12] = method;
    ctx->ctr = method;
    return guest_call(ctx, method, self);
}

/* helper from draft 2 */
/* Repair round 2 (2026-11-25): corrected ports of PSO3_TCardTexLoadTask_Update (8006A430, from b115/draft4.c) and
 * PSO3_TCFigureHumor_Ctor (80200FA8, from b118/draft3.c), both proven wrong by replay A/B.
 *   8006A430: the call at 8006A58C (Flags_AndNotViaThunkAlt2) also takes r5 = task +0x28 (loaded at 8006A514; the
 *             callee hands it on as r4 to Flags_AndNotViaThunk 8006ADA4, which stores it at +0x20); the draft left
 *             r5 stale. Also r3 at exit now mirrors the original on the state-1 early exits (0 / the loader).
 *   80200FA8: the call at 80201124 (Card_IsStoryCharOwned) has an LR-keyed host hook (enhance_ar_hooks.h, lr ==
 *             0x80201128: the Enhance "battle character" seat answers without running the callee); guest_call's
 *             sentinel LR bypassed it. The port now asks enhance_ar_character_seat itself, as port/ui/misc.c does. */
#include "enhance_ar.h"

/* Small-data (r13-relative) globals. */
#define SDA_CARDTEX_LOADER  (-0x5AA8)   /* card texture loader object (zero-initialised global) */
#define SDA_CARDTEX_LOADER2 (-0x5AAC)   /* second loader object (state 1 / 3 gate) */
#define SDA_CARDTEX_BUFFERS (-0x5AA4)   /* base of the texture buffers (0x2C00 bytes each) */
#define SDA_FIGURE_GLOBAL   (-0x6F30)   /* global stored at figure +0 (initial value 0x8041784C) */
#define SDA_HUMOR_PLAYER    (-0x46D0)   /* player object of the humor figure in slots 0-3 */
/* Constant-pool floats (GUEST_R2 - x). */
#define R2_F32_1_0    0x45AC            /* f32 1.0 */
#define R2_F32_3_0    0x459C            /* f32 3.0 */
#define R2_F32_20_0   0x45A0            /* f32 20.0 */
#define R2_F32_0_0    0x45A8            /* f32 0.0 */
#define R2_F32_0_1    0x4274            /* f32 0.1: alpha threshold */
#define R2_F32_255_0  0x4288            /* f32 255.0: byte to unit float */
#define R2_F32_0_0_B  0x427C            /* f32 0.0 */
/* Pathfinder / path record fields. */
enum { PF_BOARD = 0x6C };                                   /* pathfinder: board object (s16 width at +0, s16 height at +2) */
enum { REC_BEST_BUDGET = 4, REC_X = 8, REC_Y = 9, REC_BLOCKED_COUNT = 0x38, REC_BEST_COST = 0x3C };   /* path record */
#define PATH_DIR_TABLE G_PATH_DIR_TABLE      /* 4 (dx, dy) signed byte pairs: (1,0) (0,-1) (-1,0) (0,1) */

/** 8006A430 PSO3_TCardTexLoadTask_Update (132 instructions). Per-frame state machine of the card texture load task:
 *  state 1 starts the load request, 2 reads the loader results and creates the TCardTexLoad object, 3 waits for it and
 *  finishes (state back to 0). Argument r3 = task object; no return value (r3 mirrors the original's leftover). */
void port_TCardTexLoadTask_Update(CPUState* ctx) {
    enum { T_INDEX = 0x1C, T_STATE = 0x20, T_FLAGS = 0x24, T_SIZE = 0x28, T_ARRAYS = 0x2C, T_GET28 = 0x3C, T_GET3C = 0x40, T_LOAD = 0x44,
           TOBJ_VTABLE = 0x18,         /* TObject header: vtable pointer */
           VT_DELETING_DTOR = 0x8 };    /* vtable slot 2: destroy(obj, 1) */
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 state = g_s32(ctx, self + T_STATE);
    if (state == 2) {
        /* state 2: the loader has finished its request */
        guest_call(ctx, PSO3_TCardTexLoadTask_TestFlag2, g_u32(ctx, SMALL_DATA(SDA_CARDTEX_LOADER)));          /* TestFlag2 */
        if ((s32)ctx->gpr[3] == 1) {
            u32 i = 0, off = 0;
            do {
                ctx->gpr[29] = i; ctx->gpr[30] = off;
                const u32 arr = guest_call(ctx, PSO3_TCardTexLoadTask_GetArray2C, g_u32(ctx, SMALL_DATA(SDA_CARDTEX_LOADER)), i);   /* GetArray2C */
                i++;
                g_w32(ctx, self + T_ARRAYS + off, arr);
                off += 4;
            } while (i != 4);
            ctx->gpr[29] = i; ctx->gpr[30] = off;
            g_w32(ctx, self + T_GET28, guest_call(ctx, PSO3_TCardTexLoadTask_Get_28, g_u32(ctx, SMALL_DATA(SDA_CARDTEX_LOADER))));
            g_w32(ctx, self + T_GET3C, guest_call(ctx, PSO3_TCardTexLoadTask_Get_3C, g_u32(ctx, SMALL_DATA(SDA_CARDTEX_LOADER))));
            if (g_u32(ctx, self + T_GET28) == 0) {
                g_w32(ctx, self + T_STATE, 0);
            } else {
                g_w32(ctx, self + T_STATE, 3);
                const u32 size = g_u32(ctx, self + T_SIZE);                   /* lwz r5, 0x28(r31) */
                if ((s32)size < 0x10000) {
                    /* r5 = size is an argument: AndNotViaThunkAlt2 passes it on to Flags_AndNotViaThunk (+0x20) */
                    guest_call(ctx, PSO3_Flags_AndNotViaThunkAlt2, g_u32(ctx, SMALL_DATA(SDA_CARDTEX_LOADER2)), g_u32(ctx, self + T_GET28), size);  /* AndNotViaThunkAlt2 */
                } else {
                    u32 load = g_u32(ctx, self + T_LOAD);
                    if (load) {                                   /* delete the old load object: vtable[+0x18]->[+8](obj, 1) */
                        const u32 method = g_u32(ctx, g_u32(ctx, load + TOBJ_VTABLE) + VT_DELETING_DTOR);
                        ctx->gpr[12] = method; ctx->ctr = method;
                        guest_call(ctx, method, load, 1);
                    }
                    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x54);  /* Heap_Alloc */
                    if (obj) obj = guest_call(ctx, PSO3_TCardTexLoad_Ctor, obj, self);   /* TCardTexLoad_Ctor */
                    g_w32(ctx, self + T_LOAD, obj);
                    load = g_u32(ctx, self + T_LOAD);
                    ctx->gpr[3] = load;                           /* lwz r3, 0x44(r31) */
                    if (load)
                        guest_call(ctx, PSO3_TCardTexLoad_Request, load, g_u32(ctx, self + T_SIZE) - 0x10000u, self + T_LOAD);  /* Request */
                }
            }
        }
    } else if (state < 2) {
        if (state >= 1) {
            /* state 1: kick off the request */
            const u32 a = g_u32(ctx, SMALL_DATA(SDA_CARDTEX_LOADER));
            ctx->gpr[3] = a;                                      /* lwz r3, -0x5aa8(r13): left in r3 on the early exits */
            if (a && g_u32(ctx, SMALL_DATA(SDA_CARDTEX_LOADER2))) {
                const u32 dst = g_u32(ctx, SMALL_DATA(SDA_CARDTEX_BUFFERS)) + g_u32(ctx, self + T_INDEX) * 0x2C00u;
                guest_call(ctx, PSO3_Flags_AndNotViaThunkAlt, a, dst, g_u32(ctx, self + T_FLAGS));   /* Flags_AndNotViaThunkAlt */
                g_w32(ctx, self + T_STATE, 2);
            }
        }
    } else if (state < 4) {
        /* state 3: wait until the load object has its texture list */
        if (g_s32(ctx, self + T_SIZE) >= 0x10000) {
            u32 load = g_u32(ctx, self + T_LOAD);
            int done = 0;
            if (load && guest_call(ctx, PSO3_TCardModTex_GetLoadedTexList_80227EE0, load) != 0 &&           /* GetLoadedTexList */
                (s32)guest_call(ctx, PSO3_TCardModTex_GetTexList_Thunk, g_u32(ctx, self + T_LOAD), g_u32(ctx, self + T_GET28)) != 0) {  /* GetTexList_Thunk */
                load = g_u32(ctx, self + T_LOAD);
                ctx->gpr[3] = load;                               /* lwz r3, 0x44(r31) */
                if (load) {
                    const u32 method = g_u32(ctx, g_u32(ctx, load + TOBJ_VTABLE) + VT_DELETING_DTOR);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, load, 1);
                }
                g_w32(ctx, self + T_STATE, 0);
                done = 1;
            }
            if (!done) guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, self);                    /* TObject_UpdateChildren */
        } else {
            guest_call(ctx, PSO3_TCardTexLoadTask_TestFlag2, g_u32(ctx, SMALL_DATA(SDA_CARDTEX_LOADER2)));        /* TestFlag2 */
            if ((s32)ctx->gpr[3] == 1) g_w32(ctx, self + T_STATE, 0);
        }
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* TCFigureHumor fields (named in readability round 3). */
enum {
    HUMOR_VT_PROJECT_BOARD_POS = 0xD0,   /* vtable slot: ProjectBoardPosToScreen */
};

/** 80200FA8 PSO3_TCFigureHumor_Ctor (169 instructions). Constructs the "humor" figure object for a card slot: runs
 *  the figure base constructor, installs the vtable (0x80470CBC) and the global at r13-0x6F30, resets the slot data,
 *  copies the card's character appearance (0x50 bytes) to +0x8C4, builds the spawn record on the stack, resolves the
 *  owning player slot (+0x538) and, when no player object exists in that slot yet, allocates (0xDD0 bytes) and
 *  creates the player object (PSO3_TObjPlayer_CreateFromSpawnRecord), links it at +0x9A4 and positions it.
 *  Arguments: r3 = object (this), r4 = card slot object (r5/r6 pass through to the base ctor). Returns the object. */
void port_TCFigureHumor_Ctor(CPUState* ctx) {
    enum {
        HM_VTABLE = 0x18,           /* vtable pointer */
        HM_FLOAT_4E8 = 0x4E8,       /* float set from the constant pool */
        HM_OWNER_SLOT = 0x538,      /* player slot index of the card (-1 = none) */
        HM_WORD_53C = 0x53C, HM_WORD_540 = 0x540, HM_WORD_544 = 0x544, HM_WORD_548 = 0x548,
        HM_WORD_54C = 0x54C, HM_WORD_550 = 0x550,
        HM_SLOTDATA = 0x554,        /* slot data block (byte 0 = slot number, +4 item entry) */
        HM_SHORT_210 = 0x210,
        HM_SHORT_8A6 = 0x8A6, HM_SPAWN_8A0 = 0x8A0, HM_APPEARANCE = 0x8C4,
        HM_FLOAT_910 = 0x910, HM_FLOAT_998 = 0x998, HM_WORD_99C = 0x99C, HM_WORD_9A0 = 0x9A0,
        HM_PLAYER = 0x9A4,          /* the created player object */
        HM_ZERO_ARRAY = 0x970,      /* 10 words cleared */
        SD_CARD_ID = 0x6,           /* card slot sub-record (CardSlot_GetSubD8): s16 card id */
        OWNERSYNC_BACKPTR = 0xDCC   /* TObjPlayer: pointer to the word that points back at the owner */
    };
    const u32 self = ctx->gpr[3], card = ctx->gpr[4];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x100);
    ctx->gpr[30] = self;
    ctx->gpr[31] = card;
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, self, card, ctx->gpr[5], ctx->gpr[6]);
    g_w32(ctx, self + HM_VTABLE, VTABLE_TCFigureHumor);
    guest_call(ctx, PSO3_SlotData_Init, self + HM_SLOTDATA, 0x80470000u);     /* PSO3_SlotData_Init (r4 = lis leftover) */
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SDA_FIGURE_GLOBAL)));
    g_w32(ctx, self + HM_PLAYER, 0);
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + HM_VTABLE) + HUMOR_VT_PROJECT_BOARD_POS);   /* ProjectBoardPosToScreen */
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, sp + 0x14, sp + 8, 0);
    }
    guest_call(ctx, PSO3_TPlyPKEditor_ResetActionPalette, self + HM_SLOTDATA);
    g_w32(ctx, self + HM_WORD_53C, 0xFFFFFFFFu);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - R2_F32_1_0));
    write_f32(ctx, self + HM_FLOAT_4E8, ctx->fpr[0]);
    g_w32(ctx, self + HM_WORD_540, 0);
    g_w32(ctx, self + HM_WORD_544, 0);
    g_w32(ctx, self + HM_WORD_548, 0);
    {
        const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, card);
        const u32 charId = (u32)g_s8(ctx, sub);
        ctx->gpr[29] = charId;
        const u32 sub2 = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, card);
        const u32 appearance = guest_call(ctx, PSO3_TCFigureHumor_GetAppearanceForCard, (u32)g_s16(ctx, sub2 + SD_CARD_ID), charId);  /* GetAppearanceForCard */
        guest_call(ctx, SDK_memmove, self + HM_APPEARANCE, appearance, 0x50);
    }
    g_w16(ctx, self + HM_SHORT_8A6, 0x64);
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - R2_F32_3_0));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - R2_F32_20_0));
    set_fpr(ctx, 1, g_f32(ctx, self + HM_FLOAT_910));
    fmadds_to_fpr(ctx, 0, 2, 1, 0);                                              /* fmadds f0, f2, f1, f0 */
    {
        u64 bits = 0;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) { union { u64 u; f64 d; } x = { bits }; ctx->fpr[0] = x.d; }
        { union { u64 u; f64 d; } x; x.d = ctx->fpr[0]; g_w32(ctx, sp + 0xE8, (u32)(x.u >> 32)); g_w32(ctx, sp + 0xEC, (u32)x.u); }
        g_w16(ctx, self + HM_SHORT_210, g_u32(ctx, sp + 0xEC));
    }
    guest_call(ctx, PSO3_ClearCardEventData_Thunk5, sp + 0x20);
    guest_call(ctx, PSO3_CharVisual_Copy, sp + 0x20, self + HM_APPEARANCE);
    guest_call(ctx, PSO3_Struct24_CopyMixed, sp + 0xA8, self + HM_SPAWN_8A0);
    guest_call(ctx, PSO3_TObjPlayer_CopyItemEntry_Thunk2, g_u8(ctx, self + HM_SLOTDATA), self + HM_SLOTDATA + 4, sp + 0x70);  /* CopyItemEntry_Thunk2 */
    {
        const u32 slotObj = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu);   /* GetCardSlotObj */
        const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slotObj);
        g_w32(ctx, self + HM_OWNER_SLOT, (u32)g_s8(ctx, sub));
    }
    const u32 player0 = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, self + HM_OWNER_SLOT));
    if ((s32)g_u32(ctx, self + HM_OWNER_SLOT) < 0 || player0 != 0) {
        ctx->gpr[3] = self;
    } else {
        u32 player;
        u32 owned;
        {
            const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, card);
            const u32 charId = (u32)g_s8(ctx, sub);
            ctx->gpr[29] = charId;
            const u32 sub2 = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, card);
            const u32 cardId = (u32)g_s16(ctx, sub2 + SD_CARD_ID);
            /* CHECK: LR hook at 80201124 - enhance_ar_hooks.h answers Card_IsStoryCharOwned called from here
             * (lr 0x80201128) with the Enhance battle-character seat without running it; guest_call's sentinel LR
             * would miss the hook, so ask the shared helper first (as port/ui/misc.c does). */
            const int seat_own = enhance_ar_character_seat(ctx, charId);
            if (seat_own >= 0) {
                ctx->gpr[4] = charId;                                 /* mr r4, r29 (the callee does not run) */
                owned = (u32)seat_own;
                ctx->gpr[3] = owned;                                  /* the hook's answer in r3 */
            } else {
                owned = guest_call(ctx, PSO3_Card_IsStoryCharOwned_801E9AA4, cardId, charId);
            }
            ctx->gpr[28] = owned;
        }
        if (owned != 0) {
            player = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xDD0);
            ctx->gpr[29] = player;
            if (player != 0) {
                player = guest_call(ctx, PSO3_TObjPlayer_CreateFromSpawnRecord, player, self, sp + 0x20, g_u32(ctx, self + HM_OWNER_SLOT), owned);
                ctx->gpr[29] = player;
            }
        } else {
            const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, card);
            const u32 variant = guest_call(ctx, PSO3_CharModel_ResolveVariant, (u32)g_s16(ctx, sub + SD_CARD_ID));  /* CharModel_ResolveVariant */
            guest_call(ctx, PSO3_Global_Set6978, variant);
            player = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xDD0);
            ctx->gpr[29] = player;
            if (player != 0) {
                player = guest_call(ctx, PSO3_TObjPlayer_CreateFromSpawnRecord, player, self, sp + 0x20, g_u32(ctx, self + HM_OWNER_SLOT), owned);
                ctx->gpr[29] = player;
            }
            guest_call(ctx, PSO3_Global_Set6978_18, player);
        }
        {
            const s32 slot = g_s32(ctx, self + HM_OWNER_SLOT);
            if (slot >= 0 && slot < 4) g_w32(ctx, SMALL_DATA(SDA_HUMOR_PLAYER), player);
        }
        g_w32(ctx, self + HM_PLAYER, player);
        g_w32(ctx, player + OWNERSYNC_BACKPTR, self + HM_PLAYER);
        set_fpr(ctx, 1, g_f32(ctx, sp + 0x14));
        set_fpr(ctx, 2, g_f32(ctx, sp + 0x18));
        set_fpr(ctx, 3, g_f32(ctx, sp + 0x1C));
        guest_call(ctx, PSO3_TObjPlayer_SetPos, player);                            /* PSO3_TObjPlayer_SetPos (f1..f3) */
        guest_call(ctx, PSO3_TCFigureHumor_SetOwner, player, 0);
        g_w32(ctx, self + HM_WORD_54C, 0xFFFFFFFFu);
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - R2_F32_0_0));
        g_w32(ctx, self + HM_WORD_550, 0);
        g_w32(ctx, self + HM_WORD_99C, 0);
        g_w32(ctx, self + HM_WORD_9A0, 0);
        write_f32(ctx, self + HM_FLOAT_998, ctx->fpr[0]);
        for (u32 i = 0; i < 10; i++) g_w32(ctx, self + HM_ZERO_ARRAY + 4 * i, 0);
        ctx->ctr = 0;
        guest_call(ctx, PSO3_Object_GetNestedFloat10, player, 0);                         /* PSO3_Object_GetNestedFloat10 -> f1 (r4 = 0 left) */
        {
            u64 bits = 0;
            if (ppc_fctiw(ctx, ctx->fpr[1], true, &bits)) { union { u64 u; f64 d; } x = { bits }; ctx->fpr[0] = x.d; }
            { union { u64 u; f64 d; } x; x.d = ctx->fpr[0]; g_w32(ctx, sp + 0xE8, (u32)(x.u >> 32)); g_w32(ctx, sp + 0xEC, (u32)x.u); }
            g_w16(ctx, self + HM_SHORT_210, g_u32(ctx, sp + 0xEC));
        }
        ctx->gpr[3] = self;
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x100);
}

/** 8021DFF4 PSO3_TCAeFrm_RebuildSprite (202 instructions). Throws away the sprite object of the frame element
 *  (r3 = self, r4 = argument kept for the new animation player) and rebuilds it for the element type at +0x30:
 *  0x12 creates an animation clip player (TAeAnimClipPlayer) from the lazy battle resource and copies position,
 *  scale, alpha-float and colour into it; 0x13 / 0x14 draw the "ProcessM" layer transformed into +0x94 and store
 *  the frame number at +0xC4 (0x13 also the float at +0x9C). Finally the loading frame is set and +0xC8 gets a
 *  constant. Returns the last callee's r3 (0 when there is no sprite). */
void port_TCAeFrm_RebuildSprite(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x60);
    enum { F_SPRITE = 0x90, F_TYPE = 0x30, F_RES = 0x34, F_CLIP = 0x4C, F_COLOR = 0x54, F_X = 0x5C, F_Y = 0x60,
           F_ALPHAF = 0x64, F_SCALE = 0x78, FRM_HELPER_VT = 0x88, F_DRAWPARAM = 0x94, F_FLOAT9C = 0x9C, F_FRAME = 0xC4,
           F_C6 = 0xC6, F_C8 = 0xC8,
           FRMVT_GET_OWNER_AE = 0x48,   /* frame helper vtable: the owner's Ae object */
           VT_DELETING_DTOR = 0x8 };    /* vtable slot 2: destroy(obj, 1) */
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    ctx->gpr[29] = arg;
    ctx->gpr[31] = self;

    /* drop the old sprite: loading frame 0, then its vtable slot 2 (destroy) with r4 = 1 */
    if (g_u32(ctx, self + F_SPRITE) != 0) {
        guest_call(ctx, PSO3_TCAeFrm_SetLoadingFrame_8021DA70, 0);
        const u32 old = g_u32(ctx, self + F_SPRITE);
        if (old != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, old) + VT_DELETING_DTOR);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, old, 1);
        }
    }
    g_w32(ctx, self + F_SPRITE, 0);
    g_w16(ctx, self + F_C6, 0);

    const s32 type = g_s32(ctx, self + F_TYPE);
    if (type == 0x12) {
        u32 clip = 0;
        const s32 clipId = g_s32(ctx, self + F_CLIP);
        ctx->gpr[30] = 0;
        if (clipId >= 0) {
            clip = guest_call(ctx, PSO3_BattleRes_GetLazy_802255C4, g_u32(ctx, self + F_RES), 1);   /* BattleRes_GetLazy */
            ctx->gpr[30] = clip;
        }
        guest_call(ctx, PSO3_TCAeFrm_SetLoadingFrame_8021DA70, 0);
        if (clip == 0) {
            guest_call(ctx, PSO3_Object_ProcessM_80214604, self);                                  /* Object_ProcessM */
        } else {
            if (g_s32(ctx, self + F_CLIP) >= 0) {
                u32 player = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x88);                 /* SysAlloc */
                if (player != 0)
                    player = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2_8024F838, player, clip, g_u32(ctx, self + F_CLIP), arg, 1);  /* AnimClipPlayer ctor */
                g_w32(ctx, self + F_SPRITE, player);
            }
            const u32 sprite = g_u32(ctx, self + F_SPRITE);
            if (sprite != 0) {
                u32 r = guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, sprite);                    /* Get8 */
                g_w16(ctx, self + F_FRAME, r);
                set_fpr(ctx, 1, g_f32(ctx, self + F_X));
                set_fpr(ctx, 2, g_f32(ctx, self + F_Y));
                guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, g_u32(ctx, self + F_SPRITE));       /* CardObj_SetXY18 */
                set_fpr(ctx, 1, g_f32(ctx, self + F_SCALE));
                set_fpr(ctx, 2, ctx->fpr[1]);
                guest_call(ctx, PSO3_CardObj_SetScale28_8024F2CC, g_u32(ctx, self + F_SPRITE));       /* CardObj_SetScale28 */
                set_fpr(ctx, 1, g_f32(ctx, self + F_ALPHAF));
                if (ctx->fpr[1] > (double)h119_g1_r2f(ctx, R2_F32_0_1))
                    guest_call(ctx, PSO3_Ae_SetF20_8024F264, g_u32(ctx, self + F_SPRITE));   /* Ae_SetF20 */

                /* the colour word as four floats (r, g, b, a) = byte / const at sp + 8 */
                const u32 color = g_u32(ctx, self + F_COLOR);
                const double bias = read_f64(ctx, G_GAME_MAGIC_U32_B /* lis -0x7fbe; addi -0x6908 */);
                const float div = h119_g1_r2f(ctx, R2_F32_255_0);
                g_w32(ctx, sp + 0x18, 0x43300000u); g_w32(ctx, sp + 0x1C, color >> 24);
                g_w32(ctx, sp + 0x24, (color >> 16) & 0xFF);
                g_w32(ctx, sp + 0x20, 0x43300000u);
                g_w32(ctx, sp + 0x2C, (color >> 8) & 0xFF);
                g_w32(ctx, sp + 0x28, 0x43300000u);
                g_w32(ctx, sp + 0x34, color & 0xFF);
                g_w32(ctx, sp + 0x30, 0x43300000u);
                const float cr = (float)((float)(read_f64(ctx, sp + 0x18) - bias) / div);
                const float cg = (float)((float)(read_f64(ctx, sp + 0x20) - bias) / div);
                const float cb = (float)((float)(read_f64(ctx, sp + 0x28) - bias) / div);
                const float ca = (float)((float)(read_f64(ctx, sp + 0x30) - bias) / div);
                write_f32(ctx, sp + 8, cr); write_f32(ctx, sp + 0xC, cg); write_f32(ctx, sp + 0x10, cb); write_f32(ctx, sp + 0x14, ca);
                set_fpr(ctx, 3, cr); set_fpr(ctx, 2, cg); set_fpr(ctx, 1, cb); set_fpr(ctx, 0, ca); set_fpr(ctx, 4, div);
                guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + F_SPRITE), sp + 8);   /* AeObj_UpdateParticleCtrl34 */

                /* the same values again through the object's vtable slot 0x48 (a sub-object) */
                const u32 vt = g_u32(ctx, g_u32(ctx, self + FRM_HELPER_VT) + FRMVT_GET_OWNER_AE);
                u32 sub = h119_g1_vcall(ctx, vt, self);
                if (sub != 0) {
                    sub = h119_g1_vcall(ctx, g_u32(ctx, g_u32(ctx, self + FRM_HELPER_VT) + FRMVT_GET_OWNER_AE), self);
                    guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, sub, sp + 8);
                    sub = h119_g1_vcall(ctx, g_u32(ctx, g_u32(ctx, self + FRM_HELPER_VT) + FRMVT_GET_OWNER_AE), self);
                    set_fpr(ctx, 1, g_f32(ctx, self + F_X));
                    set_fpr(ctx, 2, g_f32(ctx, self + F_Y));
                    guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, sub);
                    const double scale = g_f32(ctx, self + F_SCALE);                  /* f31 */
                    sub = h119_g1_vcall(ctx, g_u32(ctx, g_u32(ctx, self + FRM_HELPER_VT) + FRMVT_GET_OWNER_AE), self);
                    set_fpr(ctx, 1, scale);
                    set_fpr(ctx, 2, scale);
                    guest_call(ctx, PSO3_CardObj_SetScale28_8024F2CC, sub);
                    const double alpha = g_f32(ctx, self + F_ALPHAF);                 /* f31 */
                    set_fpr(ctx, 0, h119_g1_r2f(ctx, R2_F32_0_1));
                    if (alpha > (double)h119_g1_r2f(ctx, R2_F32_0_1)) {
                        sub = h119_g1_vcall(ctx, g_u32(ctx, g_u32(ctx, self + FRM_HELPER_VT) + FRMVT_GET_OWNER_AE), self);
                        set_fpr(ctx, 1, alpha);
                        guest_call(ctx, PSO3_Ae_SetF20_8024F264, sub);
                    }
                }
            }
        }
    } else if (type == 0x13 || type == 0x14) {
        const u32 layer = guest_call(ctx, PSO3_Object_ProcessM_80214604, self);                     /* Object_ProcessM */
        ctx->gpr[30] = layer;
        if (layer != 0) {
            const u32 ok = guest_call(ctx, PSO3_TAeLayer_DrawTransformed_8024ED4C, layer, g_u32(ctx, self + F_CLIP), self + F_DRAWPARAM);  /* TAeLayer_DrawTransformed */
            if (ok != 0) {
                const u32 frame = guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, layer);
                g_w16(ctx, self + F_FRAME, frame);
            }
            if (type == 0x13) {
                guest_call(ctx, PSO3_Object_GetFloat20_8024F2D8, layer);                                /* Object_GetFloat20 -> f1 */
                write_f32(ctx, self + F_FLOAT9C, ctx->fpr[1]);
            }
        }
    }

    /* common end */
    const u32 sprite = g_u32(ctx, self + F_SPRITE);
    ctx->gpr[3] = sprite;
    if (sprite != 0) guest_call(ctx, PSO3_TCAeFrm_SetLoadingFrame_8021DA70, sprite);
    write_f32(ctx, self + F_C8, h119_g1_r2f(ctx, R2_F32_0_0_B));
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x60);
}

/** 80278D10 PSO3_Pathfind_FloodStep (204 instructions). Recursive flood fill of a path search on the board at +0x6C:
 *  marks the visited square (map r28, 16 bytes per row), tests the step cost against the limit r24, records the path
 *  through PSO3_PathRecord_Push (0x80279368) when the target record (r29) matches this square, then tries the next
 *  three directions (table at 0x8041CDEC) with one less budget. Arguments: r3 pathfinder, r4, r5 x, r6 y, r7 dir,
 *  r8 cost limit, r9 budget, r10 allow-blocked flag, stack (+8..+0x18): flag27, map28, record29, steps30, extra31.
 *  Returns 1 when a path was recorded below this square, else 0. */
void port_Pathfind_FloodStep(CPUState* ctx) {
    const u32 caller_sp = ctx->gpr[1];
    const u32 pf = ctx->gpr[3], arg4 = ctx->gpr[4];
    const s32 x = (s32)ctx->gpr[5], y = (s32)ctx->gpr[6];
    u32 dir = ctx->gpr[7];
    const s32 limit = (s32)ctx->gpr[8];
    s32 budget = (s32)ctx->gpr[9];
    const u32 allowBlocked = ctx->gpr[10];
    const u32 flag27 = g_u32(ctx, caller_sp + 8), map28 = g_u32(ctx, caller_sp + 0xC), rec29 = g_u32(ctx, caller_sp + 0x10);
    s32 steps30 = (s32)g_u32(ctx, caller_sp + 0x14), extra31 = (s32)g_u32(ctx, caller_sp + 0x18);
    u32 old[32];
    for (int i = 16; i <= 31; i++) old[i] = ctx->gpr[i];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[19] = pf; ctx->gpr[20] = arg4; ctx->gpr[21] = (u32)x; ctx->gpr[22] = (u32)y; ctx->gpr[23] = dir;
    ctx->gpr[24] = (u32)limit; ctx->gpr[25] = (u32)budget; ctx->gpr[26] = allowBlocked;
    ctx->gpr[27] = flag27; ctx->gpr[28] = map28; ctx->gpr[29] = rec29;
    ctx->gpr[30] = (u32)steps30; ctx->gpr[31] = (u32)extra31;
    u32 found = 0;                              /* r18 */
    u32 blocked = 0;                            /* r17 */
    u32 result = 0;

    /* reject squares on or outside the border of the board */
    if (x < 1) goto fail;
    const u32 board = g_u32(ctx, pf + PF_BOARD);
    ctx->gpr[3] = board;
    if (x >= (s32)g_s16(ctx, board + 0) - 1) goto fail;
    if (y < 1) goto fail;
    if (y >= (s32)g_s16(ctx, board + 2) - 1) goto fail;
    ctx->gpr[18] = 0; ctx->gpr[17] = 0;
    if (guest_call(ctx, PSO3_Board_IsSquareFree, board, (u32)x, (u32)y) != 0) {
        s32 cost;
        if (flag27 != 0) cost = (s32)guest_call(ctx, PSO3_Pathfind_StepCost, pf, arg4, (u32)(extra31 + steps30 + 1), (u32)steps30);
        else cost = (s32)guest_call(ctx, PSO3_Pathfind_StepCost, pf, arg4, (u32)(extra31 + steps30 + 1), 0);
        ctx->gpr[16] = (u32)cost;
        if (cost > limit) goto fail;
        g_w8(ctx, map28 + ((u32)x << 4) + (u32)y, 1);
        ctx->gpr[3] = 1;
        if (rec29 != 0 && (s32)g_s8(ctx, rec29 + REC_X) == x && (s32)g_s8(ctx, rec29 + REC_Y) == y) {
            if (g_u32(ctx, rec29) == 0xFFFFFFFFu || (s32)g_u32(ctx, rec29 + REC_BEST_COST) > cost) {
                found = 1;
                ctx->gpr[18] = 1;
                guest_call(ctx, PSO3_Object_InitSentinels, rec29);
                g_w32(ctx, rec29 + REC_BEST_BUDGET, (u32)budget);
                g_w32(ctx, rec29 + REC_BEST_COST, (u32)cost);
                g_w8(ctx, sp + 0x24, (u32)x);
                g_w8(ctx, sp + 0x25, (u32)y);
                g_w8(ctx, sp + 0x26, dir);
                guest_call(ctx, PSO3_PathRecord_Push, rec29, sp + 0x24);
            }
        }
    } else {
        if (allowBlocked == 0) goto fail;
        blocked = 1;
        ctx->gpr[17] = 1;
    }
    budget -= 1;
    ctx->gpr[25] = (u32)budget;
    if (blocked != 0) steps30 += 1;
    if (blocked == 0) extra31 += 1;
    ctx->gpr[30] = (u32)steps30;
    ctx->gpr[31] = (u32)extra31;
    /* recurse into the next three directions (same, +1, +2 rotation) with one less budget */
    if (budget > 0) {
        const u32 table = PATH_DIR_TABLE;       /* lis -0x7fbe; addi -0x3214 */
        ctx->gpr[16] = table + 1;
        for (int k = 0; k < 3; k++) {
            u32 off;
            if (k == 0) {
                off = dir << 1;
            } else {
                const u32 next = dir + (k == 1 ? 1u : 2u);   /* addi r5,r23,1 then addi r5,r23,2 on the updated r23 */
                off = (next << 1) & 6;
                dir = next & 3;
                ctx->gpr[23] = dir;
            }
            const s32 dx = (s32)g_s8(ctx, table + off), dy = (s32)g_s8(ctx, table + 1 + off);
            g_w32(ctx, sp + 8, flag27);
            g_w32(ctx, sp + 0xC, map28);
            g_w32(ctx, sp + 0x10, rec29);
            g_w32(ctx, sp + 0x14, (u32)steps30);
            g_w32(ctx, sp + 0x18, (u32)extra31);
            const u32 r = guest_call(ctx, PSO3_Pathfind_FloodStep, pf, arg4, (u32)(x + dx), (u32)(y + dy), dir, (u32)limit, (u32)budget, allowBlocked);
            if (r != 0) { found = 1; ctx->gpr[18] = 1; }
        }
    }
    /* something was found below this square: add this square to the path record */
    if (rec29 != 0 && found != 0) {
        g_w8(ctx, sp + 0x20, (u32)x);
        g_w8(ctx, sp + 0x21, (u32)y);
        g_w8(ctx, sp + 0x22, dir);
        guest_call(ctx, PSO3_PathRecord_Push, rec29, sp + 0x20);
        if (blocked != 0) g_w32(ctx, rec29 + REC_BLOCKED_COUNT, g_u32(ctx, rec29 + REC_BLOCKED_COUNT) + 1);
    }
    result = found;
    ctx->gpr[3] = result;
    goto leave;
fail:
    ctx->gpr[3] = 0;
leave:
    for (int i = 16; i <= 31; i++) ctx->gpr[i] = old[i];
    port_frame_leave(ctx, 0x70);
}
