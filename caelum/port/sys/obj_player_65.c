#include "enhance_ar.h"
/* Batch65 readable ports: player state, inventory, walk / run control, character making and selection (temp/audit_1108/b65) (pso_ep3_ports_batch65.md). */
#include "port.h"

/* Names shared with the other port files (same field of the same class = same name). */
enum {
    OBJ_VTABLE            = 0x18,   /* TObject: vtable pointer */
    OBJ_ID                = 0x1C,   /* TObjPlayer / TObjFieldBase: u16 object id (the player slot) */
    PLAYER_POS_Y          = 0x3C,   /* f32 world position y */
    PLAYER_HP             = 0x32C,  /* s16 current HP (copy of the stat at +0x2B8) */
    PLAYER_TP             = 0x32E,  /* s16 current TP (copy of the stat at +0x2BA) */
    PLAYER_STATE          = 0x33C,  /* u32 animation / movement state */
    PLAYER_STATUS_OBJ     = 0x3B4,  /* status marker object, created on demand */
    PLAYER_MOTION_REQUEST = 0x3BC,  /* s16 requested motion id (-1 = none) */
    PLAYER_COLOR2         = 0x420,  /* colour 2 */
    PLAYER_OBJ_548        = 0x548,  /* owned UI object, deleted with the player */
    CAMOBJ_EYE            = 0x3C,   /* camera object: vec3 camera position */
    CAMOBJ_AT             = 0x48,   /* camera object: vec3 look-at point */
    GAMEDATA_TIME_PLAYED  = 0xC,    /* game data: play time */
    GAMEDATA_WORD         = 0x44C,
    GAMEDATA_DECKREFS     = 0x450,  /* four deck reference slots of 0x18 bytes */
    JUKEBOX_FLAGS         = 0xB0,   /* TObjJukeBox: bit 0 = player already locked */
};
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 3 */
/* b65 group 3 draft: TObjPlayer helpers and character-making check. */

static void q65_g3_stfd(CPUState* c, u32 a, double v) {              /* stfd: both words of the double */
    union { double d; u64 u; } x = { v };
    g_w32(c, a, (u32)(x.u >> 32)); g_w32(c, a + 4, (u32)x.u);
}

/* the original's  lwz r12,0x18(rN); lwz r12,0x138(r12); mtctr r12; bctrl  with (self, a4, a5) */
static u32 q65_g3_vcall138(CPUState* c, u32 self, u32 a4, u32 a5) {
    const u32 method = g_u32(c, g_u32(c, self + OBJ_VTABLE) + 0x138);
    c->gpr[12] = method; c->ctr = method;
    return guest_call(c, method, self, a4, a5);
}

/* helper from draft 5 */
/* b65 group 5 draft: TObjPlayer actions, camera targets, record pickup, control kind, tech levels, create, run update. */

/** q65_g5_: loads a vtable method (object->vtable[+0x18]->[off]) like the original (lwz r12; lwz r12; mtctr). */
static u32 q65_g5_method(CPUState* ctx, u32 obj, u32 off) {
    const u32 method = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + off);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    return method;
}

/* TObjPlayer fields used below (layout.h has no player offsets). */
enum {
    PLAYER_FLAGS          = 0x30,   /* u32 status word: bits 0..5 status effects, 0x10000000 set by SetControlKind, ... */
    PLAYER_MODE           = 0x324,  /* s16 control mode: 1 / 3 local, 2, 6 spectate-like (set from the control kind) */
    PLAYER_ACTION_ID      = 0x326,  /* s16 current action id passed to DoAction */
    PLAYER_MARKER         = 0x360,  /* footstep marker sub-object (GetPlayerMarkerKind) */
    PLAYER_MARKER_FX      = 0x380,  /* particle / pointer sub-object of the marker */
    PLAYER_SYNCED_STATUS  = 0x3C8,  /* u32 copy of the low status bits last sent to the network */
    PLAYER_ITEMS          = 0xD00,  /* -> TPlyItem (inventory container) */
    PLAYER_EQUIP_SLOTS    = 0xD04,  /* equip slot array, cleared by CreateInventory */
    PLITEMS_ITEM_LIST     = 0x1C4,  /* TPlyItem: -> TItemList */
    PLITEMS_OBJECT        = 0x1C8,  /* TPlyItem: -> TObject */
};
/* More TObjPlayer fields (names from the guest helper each one is passed to; ctor order of TObjPlayer_Ctor2). */
enum {
    PLAYER_POS_X          = 0x38,   /* f32 world position (y at +0x3C, z at +0x40) */
    PLAYER_POS_Z          = 0x40,
    PLAYER_FACING         = 0x60,   /* s32 facing angle (16-bit angle units), turned toward PLAYER_MOVE_ANGLE */
    PLAYER_HUD            = 0xA4,   /* -> HUD gauge object (f32 scale at +4) */
    PLAYER_STATS          = 0x2B0,  /* -> the live level-stat struct (PLAYER_LEVEL_STATS) */
    PLAYER_VEL_X          = 0x308,  /* f32 velocity (x, y, z) applied by ApplyVelocity / TryMoveWithCollision */
    PLAYER_VEL_Y          = 0x30C,
    PLAYER_VEL_Z          = 0x310,
    PLAYER_FLAGS334       = 0x334,  /* u32 second flag word (TestFlags334 / ClearFlags334 / OrFlags334) */
    PLAYER_CHAR_BYTES     = 0x338,  /* u8[4] copied from the character record (bytes 0x173, 0x18F, 0x1AB; +3 cleared) */
    PLAYER_ACTION_LIST    = 0x340,  /* action list (List450b10) */
    PLAYER_SUB34C         = 0x34C,
    PLAYER_MAT_USAGE      = 0x374,  /* material usage record */
    PLAYER_STATUS_MODE    = 0x3CC,  /* u32 status mode (arg & 3), see SetStatusMode3CC */
    PLAYER_MOVE_ANGLE     = 0x3EC,  /* s32 angle of the current move direction */
    PLAYER_TARGET_X       = 0x3F4,  /* f32 target point x (also the sin result of SinCosC) */
    PLAYER_TARGET_Z       = 0x3FC,  /* f32 target point z (also the cos result of SinCosC) */
    PLAYER_MOTION_SET     = 0x40C,  /* -> PlyMotionSet for the current mode (field / lobby / battle) */
    PLAYER_BITS41C        = 0x41C,
    PLAYER_LOCKON_CURSOR  = 0x424,  /* -> TLockOnCursor, created by CreateLockOnCursor */
    PLAYER_TECH_LEVELS    = 0x428,  /* tech level table */
    PLAYER_TARGET_PAIRS   = 0x4AC,  /* target pairs (u16 player id set by InitTechLevels) */
    PLAYER_ARRAY500       = 0x500,
    PLAYER_INPUT_STATE    = 0x550,  /* struct: +0x1C s32 stick angle, +0x24 f32 stick magnitude (0..1) */
    PLAYER_MAG_HOLDER     = 0x5B0,
    PLAYER_SCALE_EFFECT   = 0x5E0,  /* move-speed object: GetFloat0 = speed, +4 = how long the stick has been held */
    PLAYER_MOVE_FLAGS     = 0x5EC,  /* bit set: 4 = arrived / blocked, 8 = fast step requested */
    PLAYER_SUB5F0         = 0x5F0,
    PLAYER_VEC5FC         = 0x5FC,
    PLAYER_MATERIAL_STATE = 0x608,
    PLAYER_SUB634         = 0x634,
    PLAYER_BITS_ENTRY     = 0x63C,
    PLAYER_OBJ644         = 0x644,
    PLAYER_VEC64C         = 0x64C,
    PLAYER_MOTION5        = 0x658,
    PLAYER_SCALE_VEC      = 0x66C,
    PLAYER_TARGET_REF     = 0x678,
    PLAYER_POS_HISTORY    = 0x6AC,
    PLAYER_ENTRY730       = 0x730,
    PLAYER_LOOK_ENTRY     = 0x744,
    PLAYER_SUB754         = 0x754,
    PLAYER_SKILLS         = 0x7C4,
    PLAYER_U32_7C8        = 0x7C8,
    PLAYER_STATUS_STRUCT  = 0x7CC,  /* status struct (ctor Status550_Ctor) */
    PLAYER_ENTRY828       = 0x828,
    PLAYER_TARGET_ENTRY   = 0x830,
    PLAYER_VEC84C         = 0x84C,
    PLAYER_BITS858        = 0x858,
    PLAYER_LEVEL_STATS    = 0xD38,  /* level stat struct built by InitLevelStats (HP/TP scale float at +0x10) */
    PLAYER_CLASS_STATS    = 0xD5C,
    PLAYER_RACE_STATS     = 0xD8C,
    PLAYER_STRUCT_DAC     = 0xDAC,
    PLAYER_SAVE_BLOCK     = 0xDB4,  /* -> this player's 0x600-byte block in the save table */
};
#define PLAYER_OBJ_SIZE          0xDB8u   /* heap size of a TObjPlayer */
#define PLAYER_SAVE_BLOCK_SIZE   0x600u   /* bytes per player in the save table */
#define PLAYER_TECH_COUNT        0x13     /* 19 techs */
#define LOCKON_CURSOR_SIZE       0x52C
#define MEDCENTER_MES_SIZE       0x234
#define PLAYER_FLAG30_DEAD       0x800u   /* flag word +0x30: knocked out */
#define PLAYER_FLAG334_REVIVE    0x800u   /* flag word +0x334: warped to the spawn, revive pending */
/* actions started with DoAction(self, id, 5) by the move controls */
enum { PLAYER_ACT_IDLE = 1, PLAYER_ACT_WALK = 2, PLAYER_ACT_RUN = 4 };
/* TObjPlayer_Ctor2 arguments: character record (arg7) field offsets */
enum {
    CHARREC_EQUIP_HP    = 1,        /* u8 */
    CHARREC_EQUIP_TP    = 2,        /* u8 */
    CHARREC_MODE        = 3,        /* u8 -> SetMode3B8 */
    CHARREC_LEVEL_STATS = 0x34C,
    CHARREC_VISUAL      = 0x370,    /* the CharVisual block */
    CHARREC_CARD_ROWS   = 0x3C0,
};
/* float constants of the r2 pool used by the player move code */
#define F32_ZERO         CONST_POOL_BELOW(0x69B8)  /* f32 0.0 */
#define F32_ZERO_VZ      CONST_POOL_BELOW(0x6904)  /* f32 0.0: the y velocity while walking / running */
#define F32_ZERO_ARG     CONST_POOL_BELOW(0x6830)  /* f32 0.0 */
#define F32_STEP_SPEED   CONST_POOL_BELOW(0x68C4)  /* f32 1.5: fixed step speed of CanStepForward */
#define F32_1_5_ARG      CONST_POOL_BELOW(0x682C)  /* f32 1.5 */
#define F32_2_0          CONST_POOL_BELOW(0x68C0)  /* f32 2.0: arrival radius = 2 steps */
#define F32_ONE          CONST_POOL_BELOW(0x6910)  /* f32 1.0: motion frame of the first footstep */
#define F32_RUN_FRAME    CONST_POOL_BELOW(0x6900)  /* f32 10.0: motion frame of the second run footstep */
#define F32_WALK_FRAME   CONST_POOL_BELOW(0x68E4)  /* f32 15.0: motion frame of the second walk footstep */
#define F32_STICK_DEAD   CONST_POOL_BELOW(0x6908)  /* f32 0.1: stick magnitude below this = stand still */
#define F32_STICK_HALF   CONST_POOL_BELOW(0x68C8)  /* f32 0.5: stick magnitude that splits walk from run */
#define F32_WALK_HOLD    CONST_POOL_BELOW(0x68F8)  /* f32 24.0: frames the stick must be held to start running */
#define F32_HALF_HUD     CONST_POOL_BELOW(0x69A4)  /* f32 0.5: HP-bar scale */
#define F32_0_1_NEAR     CONST_POOL_BELOW(0x62A0)  /* f32 0.1: scale of the distance term in NormalizeVector */
#define INT_TO_F32_MAGIC G_INT_TO_F32_MAGIC               /* f64 0x4330000080000000 (2^52 + 2^31): s32 -> float bias */
#define INT_TO_F32_MAGIC_B G_INT_TO_F32_MAGIC_B             /* the same bias constant */
/* character select / slot menu */
#define CHRSEL_POPUP_COPY_POS   G_CHRSEL_POPUP_COPY_POS        /* f32 x, y = 432.0, 172.0: yes/no popup position */
#define CHRSEL_POPUP_DELETE_POS G_CHRSEL_POPUP_DELETE_POS        /* f32 x, y = 91.0, 160.0 */
#define CHRSEL_SLOT_MENU_POS    G_CHRSEL_SLOT_MENU_POS        /* f32 x, y = 428.0, 132.0 */
#define CHRSEL_POPUP_NEW_POS    G_CHRSEL_POPUP_NEW_POS        /* f32 x, y = 428.0, 132.0 */
#define CHRSEL_TEXT_GROUP       0x16               /* text group of the slot menu / info strings */
#define AESEL_TEXT_GROUP        0x26               /* text group of the character names */
#define AESEL_NAME_TEXT_IDS     G_AESEL_NAME_TEXT_IDS        /* u32[]: text id of each slot's name (15, 16, 17, ...) */
#define AESEL_SLOT_LAYER_IDS    G_AESEL_SLOT_LAYER_IDS        /* u32[12]: AE layer id of each slot (0xF1, 0x106, 0xDC, ...) */
#define AESEL_PAD_TEXT_IDS      G_AESEL_PAD_TEXT_IDS        /* u32[]: pad-count caption text ids (0x8D, 0x8E, ...) */
#define AESEL_SLOT_COUNT        12
enum {
    AESEL_PACKAGE = 0x1C,   /* -> AE package */
    AESEL_PANEL   = 0x20,   /* -> panel layer 0x16F */
    AESEL_BACK    = 0x24,   /* -> backdrop layer 0x6A */
    AESEL_SLOTS   = 0x28,   /* -> layer[12] */
    AESEL_CURRENT = 0x60,   /* s32 highlighted slot */
    AESEL_PREV    = 0x64,   /* s32 previously highlighted slot */
    AESEL_NAME_PTR = 0x70,  /* -> name string shown in the panel */
    AESEL_STATE   = 0x80,   /* s32 step: 0 build, 1 fade in, 2 idle, 3 fade out */
    AESEL_FLAGS   = 0x84,   /* bit 0: refresh the slot highlight + caption */
    AESEL_LAYER_BACKDROP = 0x6A, AESEL_LAYER_PANEL = 0x16F,
    AESEL_ELEM_NAME = 0x171, AESEL_ELEM_TITLE = 0x172, AESEL_ELEM_PADS = 0x173,
};
enum { AESEL_ST_BUILD = 0, AESEL_ST_FADE_IN = 1, AESEL_ST_IDLE = 2, AESEL_ST_FADE_OUT = 3 };
/* TAdSinglePlyChrSelectGC fields and states */
enum {
    CHRSEL_STATE   = 0x20,  /* s32 state machine */
    CHRSEL_PARENT  = 0x28,  /* -> parent select object */
    CHRSEL_LIST    = 0x2C,  /* -> the slot list (cursor slot at +0xA4, confirm at +0xAC) */
    CHRSEL_PREVIEW = 0x30,
    CHRSEL_MENU    = 0x38,  /* -> slot menu window */
    CHRSEL_POPUP_NEW    = 0x44,
    CHRSEL_POPUP_DELETE = 0x48,
    CHRSEL_POPUP_COPY   = 0x4C,
    CHRSEL_POPUP_MENU   = 0x50,
    CHRSEL_FADE    = 0x54,
    CHRSEL_LAST_SLOT = 0x58,  /* s32 slot the info panel shows */
    CHRSEL_CHOICE  = 0x5C,  /* s32 chosen menu entry */
    CHRSEL_INFO    = 0x60,  /* -> info panel */
};
enum {
    CHRSEL_ST_CLOSED = 0, CHRSEL_ST_SLOT_LIST = 5, CHRSEL_ST_SLOT_MENU = 6, CHRSEL_ST_CONFIRM_DELETE = 7,
    CHRSEL_ST_CONFIRM_NEW = 8, CHRSEL_ST_CONFIRM_COPY = 9, CHRSEL_ST_MENU_CONFIRM = 0xA, CHRSEL_ST_BACK = 0xB,
    CHRSEL_ST_ENTER = 0xC,
};
/* LocalSeatTable fields (named in readability round 3). */
enum {
    SEATS_PLAYER_ID = 0x10,   /* s32[4] player id per local seat (<0 = unused) */
};

/* TCameraCtrl fields (named in readability round 3). */
enum {
    CAMCTRL_TARGET_PLAYER = 0x90,   /* -> the TObjPlayer the camera follows (single screen) */
    CAMCTRL_CELL_EYE = 0xD4,   /* vec3[4] eye per local-player cell */
    CAMCTRL_CELL_TARGET = 0x104,   /* vec3[4] look-at target per local-player cell */
};

/** 8001FB9C PSO3_TObjPlayer_AttachCameraTargets (111 instructions). Picks the camera target slot for a player, attaches it, sets the split-screen flags and copies the two Vec3s. */
void port_TObjPlayer_AttachCameraTargets(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 r28 = 0, r29 = 0, r31 = 0;
    ctx->gpr[30] = self;
    ctx->gpr[31] = 0;
    ctx->gpr[28] = 0;
    if (self != 0) {
        r29 = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self) & 0xFFFFu;
        ctx->gpr[29] = r29;
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) {
            r31 = 0;
        } else {
            const u32 base = guest_call(ctx, PSO3_Global_GetAddr467c10);
            for (u32 i = 0; i < 4; i++) {
                const u32 v = g_u32(ctx, base + SEATS_PLAYER_ID + 4 * i);
                if (v == r29) r31 = r28;
                if ((s32)v >= 0) r28++;
            }
        }
        ctx->gpr[28] = r28;
        ctx->gpr[31] = r31;
        /* lis -0x7fb7; addi 0x65a8 -> 0x804965A8; lis -0x7fbd; addi 0x4ad8 -> 0x80434AD8 */
        r29 = g_u32(ctx, G_CAM_OBJ_TABLE + (((u32)g_u8(ctx, G_CAM_MODE_BLOCK) + r31) << 2));
        ctx->gpr[29] = r29;
        if (r29 != 0) {
            if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) {
                const u32 g = g_u32(ctx, G_GAME_CAMERA_OBJ);
                g_w32(ctx, g + CAMCTRL_TARGET_PLAYER, self);
            }
            guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk5, r29, self);
            const u32 m = q65_g5_method(ctx, r29, 0x20);
            guest_call(ctx, m, r29, self);
            if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
                const u32 st = G_CAM_MODE_BLOCK;      /* lis -0x7fb7; addi 0x65a8 */
                u32 mask = 0xFFFFEFFFu;
                mask = (r31 & 0x20) ? 0 : (mask << (r31 & 31));
                const u32 v1 = g_u32(ctx, st + 8) | 0x800;
                g_w32(ctx, st + 8, v1);
                const u32 v2 = v1 | 0x1000;
                const u32 v3 = v2 | 0x2000;
                g_w32(ctx, st + 8, v2);
                const u32 v4 = v3 | 0x4000;
                const u32 v5 = v4 | 0x8000;
                g_w32(ctx, st + 8, v3);
                g_w32(ctx, st + 8, v4);
                g_w32(ctx, st + 8, v5);
                g_w32(ctx, st + 8, v5 & mask);
            } else {
                const u32 st = G_CAM_MODE_BLOCK;      /* lis -0x7fb7; addi 0x65a8 */
                g_w32(ctx, st + 8, g_u32(ctx, st + 8) | 0x800);
            }
        }
        ctx->gpr[3] = G_CAM_OBJ_TABLE;               /* lis -0x7fbd; addi 0x4ad8 */
        r29 = g_u32(ctx, G_CAM_OBJ_TABLE + (r31 << 2));
        ctx->gpr[29] = r29;
        if (r29 != 0) {
            guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk5, r29, self);
            const u32 m = q65_g5_method(ctx, r29, 0x20);
            guest_call(ctx, m, r29, self);
        }
        const u32 g = g_u32(ctx, G_GAME_CAMERA_OBJ);
        if (g != 0) {
            const u32 off = r31 * 0xC;
            ctx->gpr[30] = off;
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, g + off + CAMCTRL_CELL_EYE, r29 + CAMOBJ_EYE);
            const u32 g2 = g_u32(ctx, G_GAME_CAMERA_OBJ);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, g2 + off + CAMCTRL_CELL_TARGET, r29 + CAMOBJ_AT);
        }
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800CDD58 PSO3_TObjPlayer_Sub6x23_PlayerInvisible (27 instructions). Builds a 6x23 sub-packet on the stack, and if
 *  its target check passes clears flag 0x40000 on the player in the packet's slot. */
void port_TObjPlayer_Sub6x23_PlayerInvisible(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_InitSub23, sp + 8);
    guest_call(ctx, PSO3_TObjPlayer_Sub23_CopyRet, sp + 8, self);
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeader, sp + 8);
    if (guest_call(ctx, PSO3_FieldObjTargetCheck_26, sp + 8) != 0) {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + 0xA));
        if (player != 0) {
            guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, player, 0x00040000u /* lis r4,4 */);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800CDEA0 PSO3_TObjPlayer_Sub6x22_PlayerVisible (35 instructions). Parses a 0x22 sub-packet into a local, and for a valid target player not yet flagged sets flag 0x40000, notifies and clears flag 0x200000. */
void port_TObjPlayer_Sub6x22_PlayerVisible(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_InitSub22, sp + 8);
    guest_call(ctx, PSO3_TObjPlayer_Sub22_CopyRet, sp + 8, self);
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeader, sp + 8);
    if (guest_call(ctx, PSO3_FieldObjTargetCheck_27, sp + 8) != 0) {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, (u32)g_u16(ctx, sp + 0xA));
        ctx->gpr[31] = player;
        if (player != 0) {
            if (guest_call(ctx, PSO3_TObjPlayer_TestFlag334_4, player) == 0) {
                guest_call(ctx, PSO3_TObjPlayer_OrFlags334, player, 0x00040000u);
                guest_call(ctx, PSO3_TObjPlayer_SetFlag30_2000000AndNotify, player);
                guest_call(ctx, PSO3_TObjPlayer_ClearFlag334_200000, player);
            }
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800CE734 PSO3_TObjPlayer_SyncStatusFlagChanges (102 instructions). Compares the status word at +0x30 with the
 *  last-synced copy at +0x3C8 and sends the matching status set/clear packets for the low 6 bits that changed. */
void port_TObjPlayer_SyncStatusFlagChanges(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[30] = self;
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x69B8));
    write_f32(ctx, sp + 0x34, ctx->fpr[0]);
    const u32 status = g_u32(ctx, self + PLAYER_FLAGS);
    /* which of the 6 status bits differ from what was last sent */
    const u32 diff = (g_u32(ctx, self + PLAYER_SYNCED_STATUS) ^ status) & 0x3F;
    ctx->gpr[31] = diff;
    if (diff != 0) {
        if ((diff & 3) != 0) {
            if ((status & 3) == 0) {
                g_w32(ctx, sp + 0x30, 0);
                g_w32(ctx, sp + 0x20, 0);
                g_w32(ctx, sp + 0x24, g_u32(ctx, sp + 0x34));
                guest_call(ctx, PSO3_TObjPlayer_SendSub0D_StatusClear, self, sp + 0x20, 0);
            } else {
                if (status & 1) g_w32(ctx, sp + 0x30, 0x0F);
                if (status & 2) g_w32(ctx, sp + 0x30, 0x10);
                const u32 v = g_u32(ctx, sp + 0x30);
                g_w32(ctx, sp + 0x28, v);
                g_w32(ctx, sp + 0x2C, g_u32(ctx, sp + 0x34));
                q65_g3_vcall138(ctx, self, sp + 0x28, v);
            }
        }
        if ((diff & 0x3C) != 0) {
            const u32 cur = g_u32(ctx, self + PLAYER_FLAGS);
            ctx->gpr[3] = cur;
            if ((cur & 0x3C) == 0) {
                g_w32(ctx, sp + 0x30, 1);
                g_w32(ctx, sp + 0x10, 1);
                g_w32(ctx, sp + 0x14, g_u32(ctx, sp + 0x34));
                guest_call(ctx, PSO3_TObjPlayer_SendSub0D_StatusClear, self, sp + 0x10, 1);
            } else {
                if (cur & 0x08) g_w32(ctx, sp + 0x30, 0x11);
                if (cur & 0x10) g_w32(ctx, sp + 0x30, 0x12);
                if (cur & 0x20) g_w32(ctx, sp + 0x30, 2);
                if (cur & 0x04) g_w32(ctx, sp + 0x30, 3);
                const u32 v = g_u32(ctx, sp + 0x30);
                g_w32(ctx, sp + 0x18, v);
                g_w32(ctx, sp + 0x1C, g_u32(ctx, sp + 0x34));
                q65_g3_vcall138(ctx, self, sp + 0x18, v);
            }
        }
        if ((diff & 0x40) != 0) {   /* dead in practice: diff is masked to 6 bits */
            g_w32(ctx, sp + 8, 7);
            g_w32(ctx, sp + 0x0C, g_u32(ctx, sp + 0x34));
            g_w32(ctx, sp + 0x30, 7);
            q65_g3_vcall138(ctx, self, sp + 8, 7);
        }
        g_w32(ctx, self + PLAYER_SYNCED_STATUS, g_u32(ctx, self + PLAYER_FLAGS));
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 800D0488 PSO3_TObjPlayer_HandleActionInput (129 instructions). Maps an input to an action kind (jump table 0..6) and starts the matching action; returns 1 when handled. */
void port_TObjPlayer_HandleActionInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result = 0;
    ctx->gpr[28] = self;
    ctx->gpr[30] = arg4;
    ctx->gpr[29] = arg5;
    const u32 kind = (u32)(s32)(s16)guest_call(ctx, PSO3_Bits32_Test_Thunk14, self, arg4, arg5);
    ctx->gpr[31] = kind;
    const u32 val = (u32)(s32)(s16)guest_call(ctx, PSO3_Bits32_Test_Thunk15, self, arg4, arg5);
    ctx->gpr[30] = val;
    guest_call(ctx, PSO3_Object_SetByteAt4, self + PLAYER_ACTION_LIST, kind & 0xFF);
    guest_call(ctx, PSO3_TObjPlayer_Call9ae68At4, self + PLAYER_ACTION_LIST, val & 0xFF);
    if (kind > 6) {
        result = 0;
    } else {
        switch (kind) {
        case 0:
            result = 0;
            break;
        case 1:
            if (arg5 == 0) { result = 0; break; }
            if (guest_call(ctx, PSO3_TObjPlayer_CanLockOnAttack, self) == 0) { result = 0; break; }
            {
                const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
                const u32 m = q65_g5_method(ctx, arg5, 0x34);
                guest_call(ctx, m, arg5, id);
            }
            result = 1;
            break;
        case 2:
            guest_call(ctx, PSO3_TObjPlayer_SetU16, self + PLAYER_STATUS_STRUCT, val);
            if (guest_call(ctx, PSO3_TObjPlayer_CanStartActionWithSlotKind, self, val) == 0) { result = 0; break; }
            guest_call(ctx, PSO3_Object_GetSubFloat24, self + PLAYER_INPUT_STATE);
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x69A0));
            if (ctx->fpr[1] >= ctx->fpr[0]) {          /* fcmpo; cror gt|eq; bne */
                const u32 sub = guest_call(ctx, PSO3_Object_GetSubField1c, self + PLAYER_INPUT_STATE);
                const u32 rnd = guest_call(ctx, PSO3_TObjPlayer_RandomizeIfStatus10, self, sub);
                g_w32(ctx, self + PLAYER_FACING, rnd);
            }
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 5, 5);
            result = 1;
            break;
        case 3:
            if (guest_call(ctx, PSO3_TObjPlayer_TryActionIfGrounded, self, val) == 0) { result = 0; break; }
            guest_call(ctx, PSO3_TObjPlayer_SetU16At4, self + PLAYER_TECH_LEVELS, val);
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 8, 5);
            result = 1;
            break;
        case 4:
            if (guest_call(ctx, PSO3_TObj_IsBattleOrSubOutsideListIfFlag, self) == 0) { result = 0; break; }
            if (guest_call(ctx, PSO3_TObjPlayer_DispatchActionUse, self, val) == 0) { result = 0; break; }
            result = 1;
            break;
        case 5:
            if (guest_call(ctx, PSO3_TObjPlayer_CanUsePhotonBlast, self, val) == 0) { result = 0; break; }
            guest_call(ctx, PSO3_TObjPlayer_SetU16At2, self + PLAYER_TARGET_PAIRS, val);
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 9, 5);
            result = 1;
            break;
        default: /* 6 */
            if (guest_call(ctx, PSO3_TObjPlayer_CanSlotAct, guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self)) == 0) { result = 0; break; }
            guest_call(ctx, PSO3_QuestThread_CreateIfState1, guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self));
            result = 0;
            break;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800D08D0 PSO3_PlayerMarker_GetKindIfFlag (58 instructions). If the player is not flagged 0x2000000 and the motion
 *  frame (f1, f2) was crossed, acts on the marker kind: particles, pointer thunks or footstamp rebuild/free. */
void port_PlayerMarker_GetKindIfFlag(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double save30 = ctx->fpr[30], save31 = ctx->fpr[31];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    q65_g3_stfd(ctx, sp + 0x18, ctx->fpr[31]);
    ctx->fpr[31] = ctx->fpr[2];
    q65_g3_stfd(ctx, sp + 0x10, ctx->fpr[30]);
    ctx->fpr[30] = ctx->fpr[1];
    ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_TObjPlayer_IsFlag30_2000000, self) == 0) {
        ctx->fpr[1] = ctx->fpr[30];
        ctx->fpr[2] = ctx->fpr[31];
        const u32 hit = guest_call(ctx, PSO3_TObjMotion_FrameCrossed_Thunk, self);
        ctx->gpr[31] = hit;
        if (hit != 0) {
            const s32 kind = (s32)guest_call(ctx, PSO3_TPlyOnCountOver_GetPlayerMarkerKind, self + PLAYER_MARKER);
            switch (kind) {
            case 0:
                if (guest_call(ctx, PSO3_Object_Check4NotMinus1, self + PLAYER_MARKER) != 0)
                    guest_call(ctx, PSO3_TPlayerFootStamp_RebuildOrFree, self, hit);
                break;
            case 1: guest_call(ctx, PSO3_Particle_CreateAtObjViaThunk2, self + PLAYER_MARKER_FX); break;
            case 2: guest_call(ctx, PSO3_TObjPlayer_GetPtr24_ThunkA, self + PLAYER_MARKER_FX); break;
            case 3: guest_call(ctx, PSO3_TObjPlayer_GetPtr24_ThunkB, self + PLAYER_MARKER_FX); break;
            case 4: guest_call(ctx, PSO3_TPlayerFootStamp_RebuildOrFree, self, hit); break;
            default: break;
            }
        }
    }
    ctx->fpr[31] = save31;
    ctx->fpr[30] = save30;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800D5584 PSO3_TObjPlayer_CreateInventory (41 instructions). Lazily creates the player's item container, item list and object, then clears the equip slots. */
void port_TObjPlayer_CreateInventory(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 r0 = g_u32(ctx, self + PLAYER_ITEMS);
    if (r0 == 0) {
        u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1CC);
        if (mem) r0 = guest_call(ctx, PSO3_TPlyItem_Ctor, mem, self);
        else r0 = mem;
        g_w32(ctx, self + PLAYER_ITEMS, r0);
    }
    r0 = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    if (r0) r0 = guest_call(ctx, PSO3_TItemList_Ctor, r0, g_u32(ctx, self + PLAYER_ITEMS));
    g_w32(ctx, g_u32(ctx, self + PLAYER_ITEMS) + PLITEMS_ITEM_LIST, r0);
    r0 = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (r0) r0 = guest_call(ctx, PSO3_TObject_Ctor_80134A60, r0, self);
    g_w32(ctx, g_u32(ctx, self + PLAYER_ITEMS) + PLITEMS_OBJECT, r0);
    guest_call(ctx, PSO3_TObjPlayer_ClearEquipSlots, self + PLAYER_EQUIP_SLOTS);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TPlyItem fields (named in readability round 3). */
enum {
    PLITEMS_COUNT = 0x1C,   /* s16 number of carried items (full at 0x1E) */
};

/** 800D6774 PSO3_TObjPlayer_CanPickUpRecord (60 instructions). Meseta records: capacity check against 999999; items: via the global 5580 update and the item record star count versus byte 5; fallback: slot value < 30. */
void port_TObjPlayer_CanPickUpRecord(CPUState* ctx) {
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    int fallback = 1;
    ctx->gpr[29] = rec;
    ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_Record_IsValidKindPair, rec) != 0) {
        if (g_u8(ctx, rec) == 4) {
            const u32 meseta = guest_call(ctx, PSO3_TObjPlayer_GetMeseta, self);
            const u32 cap = 0x000F423Fu;               /* 999999: the meseta cap (lis 0xf; addi 0x423f) */
            const u32 x = cap ^ meseta;
            const u32 t = (u32)((s32)x >> 1);
            const u32 v = t - (x & cap);
            ctx->gpr[3] = v >> 31;
            fallback = 0;
        } else {
            const u32 slotObj = g_u32(ctx, self + PLAYER_ITEMS);
            const u32 r = guest_call(ctx, PSO3_TObjPlayer_SetGlobal5580AndUpdate1C4, slotObj, rec);
            if (r != 0) {
                const u32 item = guest_call(ctx, PSO3_ObjRef1C_GetIfAlive, r);
                ctx->gpr[30] = item;
                if (item == 0) {
                    ctx->gpr[3] = 0;
                } else {
                    u32 stars = guest_call(ctx, PSO3_TItem_BuildItemRecordAndStars, item);
                    ctx->gpr[31] = stars;
                    const u32 m = q65_g5_method(ctx, item, 0x90);
                    const u32 sub = guest_call(ctx, m, item);
                    stars = stars - sub;
                    ctx->gpr[31] = stars;
                    const u32 b5 = guest_call(ctx, PSO3_Record_GetByte5, rec);
                    const u32 sign = (u32)((s32)stars >> 31);
                    ctx->gpr[3] = sign + (b5 >> 31) + (stars >= b5 ? 1u : 0u);   /* subfc; adde */
                }
                fallback = 0;
            }
        }
    }
    if (fallback) {
        const u32 obj = g_u32(ctx, self + PLAYER_ITEMS);
        ctx->gpr[3] = (g_s16(ctx, obj + PLITEMS_COUNT) < 0x1E) ? 1 : 0;
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800D7880 PSO3_TObjPlayer_RegisterInSlotTable (36 instructions). Release any player already in this slot, store self in the slot table, register; returns whether Register returned 0xFFFF. */
void port_TObjPlayer_RegisterInSlotTable(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 slot = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self) & 0xFFFFu;
    const u32 other = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
    if (other != 0) {
        u32 method = g_u32(ctx, other + OBJ_VTABLE);
        method = g_u32(ctx, method + 8);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, other, 1);
    }
    slot = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    const u32 table = G_OBJPLY_BY_ID_TABLE; /* lis -0x7fb6; addi 0x2d78 */
    g_w32(ctx, table + ((slot << 2) & 0x0003FFFCu), self);
    const u32 reg = guest_call(ctx, PSO3_TObjFieldBase_Register, self) & 0xFFFFu;
    ctx->gpr[3] = (reg == 0xFFFFu) ? 1 : 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800D8940 PSO3_TObjPlayer_Update (105 instructions). Per-frame player update: action phases, motion, hit volume and collision by state, particles, facing. */
void port_TObjPlayer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_RunActionPhases, self);
    guest_call(ctx, PSO3_TObjPlayer_LocalFrameUpdate, self);
    guest_call(ctx, PSO3_TObjPlayer_RecordPositionHistory, self);
    guest_call(ctx, PSO3_TObjPlayer_OnEnterMap, self);
    guest_call(ctx, PSO3_TObjPlayer_DoAction, self, (u32)(s32)g_s16(ctx, self + PLAYER_ACTION_ID), 1);
    guest_call(ctx, PSO3_TObjMotion_AdvanceMotion_800A0BAC, self);
    guest_call(ctx, PSO3_TObjEnemyBase_UpdateHitCenter, self);
    guest_call(ctx, PSO3_TObjEnemyBase_CopyHitCenterTo74, self);
    guest_call(ctx, PSO3_ItemEquip_Get2B0_Thunk, self + PLAYER_VEC84C, self);
    if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x800)) {
        guest_call(ctx, PSO3_TObjFieldBase_UpdateVolumeWorldPos, self);
    } else {
        const s32 state = g_s16(ctx, self + PLAYER_MODE);
        if (guest_call(ctx, PSO3_Get0_800121c4, self + PLAYER_ENTRY828) == 0) {
            if (state == 1 || state == 3) {
                guest_call(ctx, PSO3_TObjFieldBase_UpdateVolumeWorldPos, self);
                guest_call(ctx, PSO3_TObjEnemyBase_CollideWithEnemies, self);
                guest_call(ctx, PSO3_TObjEnemyBase_CollideWithStaticObjs, self);
            } else if (state == 2 || state == 6) {
                guest_call(ctx, PSO3_TObjFieldBase_UpdateVolumeWorldPos, self);
            }
        } else {
            if (state == 1 || state == 3) {
                guest_call(ctx, PSO3_TObjEnemyBase_CollideWithPlayers, self);
                guest_call(ctx, PSO3_TObjEnemyBase_CollideWithEnemies, self);
                guest_call(ctx, PSO3_TObjEnemyBase_CollideWithStaticObjs, self);
            } else if (state == 2) {
                if (guest_call(ctx, PSO3_TObj_TestFlags334, self, 4)) guest_call(ctx, PSO3_TObjFieldBase_UpdateVolumeWorldPos, self);
                else guest_call(ctx, PSO3_TObjEnemyBase_CollideWithPlayers, self);
            } else if (state == 6) {
                guest_call(ctx, PSO3_TObjFieldBase_UpdateVolumeWorldPos, self);
            }
        }
    }
    guest_call(ctx, PSO3_TObjPlayer_UpdateStatusParticles, self);
    guest_call(ctx, PSO3_TObjPlayer_UpdateFacingVector, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800D8B54 PSO3_TObjPlayer_SetControlKind (48 instructions). Maps a control kind to a mode halfword at +0x324, sets flag 0x10000000, rebuilds the collision body and registers in the slot table; returns 1 on failure of registration (0 for unknown kinds). */
void port_TObjPlayer_SetControlKind(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_TObjPlayer_Set3E4, self, arg4);
    const s32 k = (s32)arg4;
    u32 mode;
    if (k < 4) mode = 1;
    else if (k == 4) mode = 2;
    else if (k == 5) mode = 3;
    else if (k == 6) mode = 6;
    else if (k == 7) mode = 7;
    else {
        ctx->gpr[3] = 0;
        ctx->gpr[30] = old30; ctx->gpr[31] = old31;
        port_frame_leave(ctx, 0x10);
        return;
    }
    g_w16(ctx, self + PLAYER_MODE, mode);
    g_w32(ctx, self + PLAYER_FLAGS, g_u32(ctx, self + PLAYER_FLAGS) | 0x10000000u);
    guest_call(ctx, PSO3_TObjPlayer_SetupCollisionBody, self);
    const u32 reg = guest_call(ctx, PSO3_TObjPlayer_RegisterInSlotTable, self);
    ctx->gpr[3] = (reg != 1) ? 1 : 0;              /* subfic 1; addic -1; subfe */
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800D8C1C PSO3_TObjPlayer_ResetState (158 instructions). Resets all player sub-states, then handles the
 *  "dead on scene enter" respawn path (warp to the area spawn) and the medical-center revive path. */
void port_TObjPlayer_ResetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    static const u32 steps[] = {
        PSO3_TObjRootBase_ResetTransforms, PSO3_TItemDualTrail_ResetState, PSO3_TObjMotion_ResetState, PSO3_TNpcGroupA_ResetState, PSO3_TObjPlayer_ResetTransientState, PSO3_TObjPlayer_Nop_dac78, PSO3_TObjPlayer_PlaceOnMapEnter, PSO3_TObjPlayer_ResetPoseForScene,
        PSO3_TObjPlayer_Nop_da5f8, PSO3_TObjPlayer_UpdateWeaponVisibility_Thunk, PSO3_TObjPlayer_UpdateLobbyFlag20000, PSO3_TObjPlayer_OnMapReady, PSO3_TObjPlayer_Nop_da160, PSO3_TObjPlayer_OnStatusRefresh, PSO3_TObjPlayer_UpdateLockOnCursor, PSO3_TObjPlayer_Thunk_cfbd8,
        PSO3_TObjPlayer_OnSceneReady, PSO3_TObjPlayer_Nop_d8ee0 };
    ctx->gpr[29] = self;
    /* run every sub-state reset in the original order */
    for (unsigned i = 0; i < sizeof steps / sizeof steps[0]; i++) guest_call(ctx, steps[i], self);
    /* local player entering a scene while knocked out (or with no HP): respawn at the area spawn point */
    u32 r = guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self);
    if (r != 0) {
        r = guest_call(ctx, PSO3_TObjPlayer_IsSubScene0Or12, r);                 /* r3 left as the previous result */
        if (r != 0) {
            r = guest_call(ctx, PSO3_TObj_TestFlags334, self, PLAYER_FLAG334_REVIVE);
            if (r == 0) {
                int go = 0;
                r = guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, PLAYER_FLAG30_DEAD);
                if (r != 0) go = 1;
                else {
                    r = guest_call(ctx, PSO3_TObjEnemyBase_GetS16_32C, self);
                    if (!((s16)r > 0)) go = 1;
                }
                if (go) {
                    r = guest_call(ctx, PSO3_TObjMotion_ClearFlags30, self, PLAYER_FLAG30_DEAD);
                    r = guest_call(ctx, PSO3_TObjPlayer_IsGlobal54A8Eq1, r);     /* r3 left as the previous result */
                    if (r != 0) {
                        guest_call(ctx, PSO3_TObjPlayer_SendSubReviveAck, self);
                    } else {
                        r = guest_call(ctx, PSO3_TObjPlayer_IsModeFlag1, r);
                        if (r == 0) guest_call(ctx, PSO3_TObjPlayer_SetMeseta, self, 0);
                        r = guest_call(ctx, PSO3_TObjPlayer_GetAreaFloorScale, self);
                        /* meseta penalty unless the mode flag is set, then warp to the spawn entry of this area */
                        ctx->gpr[30] = r;
                        const u32 floorScale = r;
                        r = guest_call(ctx, PSO3_TObjPlayer_GetAreaSpawnEntry, self);
                        ctx->gpr[31] = r;
                        const u32 spawn = r;
                        r = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
                        guest_call(ctx, PSO3_TObjPlayer_SendSub24_WarpPos, r, spawn, floorScale);
                        guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, PLAYER_FLAG334_REVIVE);
                        guest_call(ctx, PSO3_TObjPlayer_Set_3B0, self, 0);
                    }
                }
            }
        }
    }
    /* second pass: revive path after the warp (medical center message, music, window presets) */
    r = guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self);
    if (r != 0) {
        r = guest_call(ctx, PSO3_TObj_TestFlags334, self, PLAYER_FLAG334_REVIVE);
        if (r != 0) {
            guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, self, PLAYER_FLAG334_REVIVE);
            r = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
            guest_call(ctx, PSO3_Window_ApplyPreset_b, r & 0xFFFFu);
            guest_call(ctx, PSO3_TObjPlayer_GetPosAndU16, self, 0x0F);
            guest_call(ctx, PSO3_TObjPlayer_SnapToFloorAtPos, self);
            guest_call(ctx, PSO3_TObjPlayer_SendSubReviveAck, self);
            guest_call(ctx, PSO3_TObjPlayer_SendSubRevive, self);
            r = guest_call(ctx, PSO3_TObjPlayer_IsFlag890Bit4NotBusy, self);
            if (r != 0) guest_call(ctx, PSO3_TObjPlayer_UpdateClassTable7C4, self);
            /* mode 1 / 0: play the matching lobby BGM; mode 0 also costs the meseta and opens the medical center message */
            const s32 mode = (s32)guest_call(ctx, PSO3_TObjPlayer_Get3B0, self);
            if (mode == 1) {
                guest_call(ctx, PSO3_LobbyBgm_PlayIndex, 1);
            } else if (mode == 0) {
                guest_call(ctx, PSO3_LobbyBgm_PlayIndex, 2);
                guest_call(ctx, PSO3_TObjPlayer_OnHitStun, self);
                guest_call(ctx, PSO3_TObjPlayer_SetMeseta, self, 0);
                r = guest_call(ctx, PSO3_Heap_Alloc_80134514, MEDCENTER_MES_SIZE);
                if (r != 0) guest_call(ctx, PSO3_TMedicalCenterMes_Ctor, r, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
            }
            guest_call(ctx, PSO3_TObjPlayer_Set_3B0, self, 0);
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TObjPlayer fields (named in readability round 3). */
enum {
    PLAYER_STAT_HP = 0x2B8,   /* s16 first derived stat (max HP); copied to PLAYER_HP */
    PLAYER_STAT_TP = 0x2BA,   /* s16 second derived stat (max TP); copied to PLAYER_TP */
};

/** 800D915C PSO3_TObjPlayer_InitFromCharData (57 instructions). Copies two halfwords, runs the flag/state setup calls, then copies three bytes from the char record. */
void port_TObjPlayer_InitFromCharData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], char_rec = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = char_rec;
    /* copy two stat halfwords (+0x2B8 / +0x2BA) to the copies at +0x32C / +0x32E */
    g_w16(ctx, self + PLAYER_HP, (u16)g_s16(ctx, self + PLAYER_STAT_HP));
    g_w16(ctx, self + PLAYER_TP, (u16)g_s16(ctx, self + PLAYER_STAT_TP));
    /* spectate-like mode outside sub-scene 0xF: mark the player and notify */
    u32 r = guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, self);
    if (r != 0) {
        r = guest_call(ctx, PSO3_TObjPlayer_IsSubScene0F_800CBFEC, r);
        if (r == 0) {
            r = guest_call(ctx, PSO3_TObjPlayer_IsGlobal54A8Eq1, r);
            if (r == 0) guest_call(ctx, PSO3_TObjPlayer_SetFlag30_2000000AndNotify, self);
        }
    }
    if (guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit4, self) != 0) guest_call(ctx, PSO3_TObjPlayer_SetFlag334_10000, self);
    if (guest_call(ctx, PSO3_TObjPlayer_IsFlag890Bit4NotBusy, self) != 0) guest_call(ctx, PSO3_TObjPlayer_UpdateClassTable7C4, self);
    /* take the mode byte and the slot id from the record, then copy the three character bytes */
    guest_call(ctx, PSO3_TObjPlayer_SetMode3B8, self, g_u8(ctx, char_rec + CHARREC_MODE));
    const u32 v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    guest_call(ctx, PSO3_TObjPlayer_SetU16_b, self + PLAYER_MAG_HOLDER, v);
    guest_call(ctx, PSO3_TObjPlayer_SetFlag334_1000000, self);
    g_w8(ctx, self + PLAYER_CHAR_BYTES, (u8)guest_call(ctx, PSO3_TObjPlayer_CharRec_GetByte173, char_rec));
    g_w8(ctx, self + PLAYER_CHAR_BYTES + 1, (u8)guest_call(ctx, PSO3_TObjPlayer_CharRec_GetByte18F, char_rec));
    g_w8(ctx, self + PLAYER_CHAR_BYTES + 2, (u8)guest_call(ctx, PSO3_TObjPlayer_CharRec_GetByte1AB, char_rec));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D9360 PSO3_TObjPlayer_CreateLockOnCursor (52 instructions). Allocate and construct the lock-on cursor (self+0x424) when in mode-flag-1 or state 1/3 and none exists. */
void port_TObjPlayer_CreateLockOnCursor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* a cursor is needed in mode-flag 1, or in state 1 / 3, when none exists yet */
    int make = 0;
    if (guest_call(ctx, PSO3_TObjPlayer_IsModeFlag1, self) != 0) {
        if (g_u32(ctx, self + PLAYER_LOCKON_CURSOR) == 0) make = 1;
    } else {
        if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self) != 0 || guest_call(ctx, PSO3_TObjPlayer_IsState324Eq3, self) != 0) {
            if (g_u32(ctx, self + PLAYER_LOCKON_CURSOR) == 0) make = 1;
        }
    }
    /* allocate and construct it (object + id), store it in the player */
    if (make) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, LOCKON_CURSOR_SIZE);
        ctx->gpr[31] = obj;
        if (obj != 0) {
            const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
            obj = guest_call(ctx, PSO3_TLockOnCursor_Ctor, obj, self, id);
            ctx->gpr[31] = obj;
        }
        g_w32(ctx, self + PLAYER_LOCKON_CURSOR, obj);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjPlayer fields (named in readability round 3). */
enum {
    PLAYER_TARGET_Y = 0x3F8,   /* f32 target point y (x at 0x3F4, z at 0x3FC) */
};

/** 800D9C48 PSO3_TObjPlayer_ResetTransientState (45 instructions). Clears the player's transient sub-structs,
 *  counters and float vectors. */
void port_TObjPlayer_ResetTransientState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* clear the sub-structs and counters */
    guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + PLAYER_BITS858, 2);
    guest_call(ctx, PSO3_TObjPlayer_ClearBitsAndU32At4, self + PLAYER_BITS_ENTRY);
    guest_call(ctx, PSO3_TObjPlayer_ClearU32, self + PLAYER_OBJ644);
    guest_call(ctx, PSO3_Struct30_InitFloats, self + PLAYER_STATUS_STRUCT);
    guest_call(ctx, PSO3_TObjPlayer_Entry_Init, self + PLAYER_ENTRY730);
    guest_call(ctx, PSO3_Struct_Init4Floats, self + PLAYER_MATERIAL_STATE);
    g_w32(ctx, self + PLAYER_OBJ_548, 0);
    guest_call(ctx, PSO3_TObjPlayer_ClearList340, self + PLAYER_ACTION_LIST);
    g_w32(ctx, self + 0x3D0, 0);
    guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, self, 0x283);
    /* zero the move targets, velocity and angle fields (f32 0.0 from the pool) */
    const double zero = g_f32(ctx, F32_ZERO);
    set_fpr(ctx, 0, zero);
    g_w32(ctx, self + 0x3F0, 0);
    g_w32(ctx, self + PLAYER_MOVE_ANGLE, 0);
    g_w32(ctx, self + 0x3E8, 0);
    write_f32(ctx, self + PLAYER_TARGET_Z, zero);
    write_f32(ctx, self + PLAYER_TARGET_Y, zero);
    write_f32(ctx, self + PLAYER_TARGET_X, zero);
    write_f32(ctx, self + PLAYER_VEL_Z, zero);
    write_f32(ctx, self + PLAYER_VEL_Y, zero);
    write_f32(ctx, self + PLAYER_VEL_X, zero);
    guest_call(ctx, PSO3_TObjPlayer_ZeroVec3, self + PLAYER_VEC5FC);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D9DAC PSO3_TObjPlayer_InitState (97 instructions). Create the motion set for the current mode, zero/default the player state fields and call the reset helpers. */
void port_TObjPlayer_InitState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* pick the motion set class for the current mode: 1 = field, 0 = lobby, 2 = battle */
    s32 mode = (s32)guest_call(ctx, PSO3_PlyMotionSet_GetMode, self);
    if (mode == 1) {
        u32 obj = guest_call(ctx, PSO3_Heap_AllocFrom_Thunk2, 0x8C);
        if (obj != 0) obj = guest_call(ctx, PSO3_PlyMotionSet_Field_Ctor, obj);
        g_w32(ctx, self + PLAYER_MOTION_SET, obj);
    } else {
        mode = (s32)guest_call(ctx, PSO3_PlyMotionSet_GetMode, (u32)mode);
        if (mode == 0) {
            u32 obj = guest_call(ctx, PSO3_Heap_AllocFrom_Thunk2, 0xC);
            if (obj != 0) obj = guest_call(ctx, PSO3_PlyMotionSet_Lobby_Ctor, obj);
            g_w32(ctx, self + PLAYER_MOTION_SET, obj);
        } else {
            mode = (s32)guest_call(ctx, PSO3_PlyMotionSet_GetMode, (u32)mode);
            if (mode == 2) {
                u32 obj = guest_call(ctx, PSO3_Heap_AllocFrom_Thunk2, 0xC);
                if (obj != 0) obj = guest_call(ctx, PSO3_PlyMotionSet_Battle_Ctor, obj);
                g_w32(ctx, self + PLAYER_MOTION_SET, obj);
            }
        }
    }
    /* zero the character bytes, ids and target links */
    g_w8(ctx, self + PLAYER_CHAR_BYTES + 3, 0);
    g_w8(ctx, self + PLAYER_CHAR_BYTES + 2, 0);
    g_w8(ctx, self + PLAYER_CHAR_BYTES + 1, 0);
    g_w8(ctx, self + PLAYER_CHAR_BYTES, 0);
    g_w32(ctx, self + PLAYER_STATE, 0);
    g_w32(ctx, self + 0x36C, 0);
    g_w32(ctx, self + 0x370, 0);
    guest_call(ctx, PSO3_TObjPlayer_ClearTarget3C4, self);
    guest_call(ctx, PSO3_TObjPlayer_SetVec3One, self + PLAYER_SCALE_VEC);
    const double f0 = g_f32(ctx, F32_ZERO);
    set_fpr(ctx, 0, f0);
    write_f32(ctx, self + 0x2B4, f0);
    g_w32(ctx, self + PLAYER_FLAGS334, 0);
    guest_call(ctx, PSO3_TObjPlayer_SetRaceType3D4, self, 0);
    guest_call(ctx, PSO3_TObjPlayer_SetClassType3D8, self, 0);
    g_w16(ctx, self + PLAYER_MOTION_REQUEST, 0xFFFF);
    write_f32(ctx, self + 0x3C0, f0);
    guest_call(ctx, PSO3_TObjPlayer_Set_3B0, self, 0);
    g_w32(ctx, self + 0x314, 0);
    g_w32(ctx, self + PLAYER_ITEMS, 0);
    g_w32(ctx, self + PLAYER_LOCKON_CURSOR, 0);
    g_w32(ctx, self + 0xE0, 0);
    g_w32(ctx, self + PLAYER_SAVE_BLOCK, 0);
    /* no scene object / sub id yet: 0xF = none */
    guest_call(ctx, PSO3_TObjPlayer_SetSub3DC, self, 0xF);
    guest_call(ctx, PSO3_TObjPlayer_SetSceneObj3E0, self, 0xF);
    g_w32(ctx, self + 0x54C, 0);
    g_w32(ctx, self + PLAYER_STATUS_OBJ, 0);
    g_w32(ctx, self + PLAYER_COLOR2, 0);
    g_w32(ctx, self + PLAYER_STATUS_MODE, 0);
    /* clear the transient state and tag the player as just created */
    guest_call(ctx, PSO3_TObjPlayer_ResetTransientState, self);
    guest_call(ctx, PSO3_TObjPlayer_SetFlag334_400000, self);
    if ((s32)guest_call(ctx, PSO3_Global_Get55c4) == 1) guest_call(ctx, PSO3_TObjPlayer_SetOne, self + PLAYER_ENTRY828);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DA168 PSO3_TObjPlayer_InitTechLevelsFromCharData (39 instructions). Sets u16 at +0x4ac to the player id, clamps the class index, then sets all 19 tech levels from char data base+bonus. */
void port_TObjPlayer_InitTechLevelsFromCharData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], data = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = data;
    /* player id into the target pairs, then the class index into the tech level table */
    const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    guest_call(ctx, PSO3_TObjPlayer_SetU16_c, self + PLAYER_TARGET_PAIRS, id);
    const u32 cls = guest_call(ctx, PSO3_TObjPlayer_GetClassId, self);
    guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11ViaThunk2, self + PLAYER_TECH_LEVELS, cls);
    guest_call(ctx, PSO3_PlySlotList10_GetFirstTechIfNotFF_Thunk, self + PLAYER_TECH_LEVELS, 0x1D);
    /* all 19 techs: character base level + bonus (clamped by SetTechLevelClamped) */
    u32 i = 0;
    ctx->gpr[30] = 0;
    do {
        const u32 base = guest_call(ctx, PSO3_TObjPlayer_CharData_GetTechBase, data, i);
        ctx->gpr[31] = base;
        const u32 bonus = guest_call(ctx, PSO3_TObjPlayer_CharData_GetTechBonus, data, i);
        guest_call(ctx, PSO3_TObjPlayer_SetTechLevelClamped, self, (bonus + base) & 0xFF, (u32)(s32)(s16)i);
        i++;
        ctx->gpr[30] = i;
    } while ((s32)i < PLAYER_TECH_COUNT);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TObjPlayer level stats fields (named in readability round 3). */
enum {
    LEVELSTATS_BODY_HEIGHT = 0x10,   /* f32 kept across rebuild; HUD gauge scale = 0.5 * this */
};

/** 800DA4FC PSO3_TObjPlayer_InitLevelStats (53 instructions). Rebuilds the player's level stat structs from the
 *  class/race tables and sets the HP-bar scale at the object in +0xA4. */
void port_TObjPlayer_InitLevelStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double save_ps0 = ctx->fpr[31], save_ps1 = ctx->ps1[31];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, sp + 0x10, 31);
    ctx->gpr[31] = self;
    /* rebuild the live level-stat struct, keeping its float at +0x10 */
    set_fpr(ctx, 31, g_f32(ctx, self + PLAYER_LEVEL_STATS + 0x10));
    guest_call(ctx, PSO3_Struct24_CopyMixed, self + PLAYER_LEVEL_STATS);
    write_f32(ctx, self + PLAYER_LEVEL_STATS + 0x10, ctx->fpr[31]);
    g_w32(ctx, self + PLAYER_STATS, self + PLAYER_LEVEL_STATS);
    /* race / class types and hit type flags from the player flags */
    guest_call(ctx, PSO3_TObjPlayer_SetRaceType3D4FromFlags, self);
    guest_call(ctx, PSO3_TObjPlayer_SetClassType3D8FromFlags, self);
    guest_call(ctx, PSO3_TObjPlayer_SetupHitTypeFlags, self);
    /* class and race stat tables, then recompute the stats from the level */
    u32 id = guest_call(ctx, PSO3_TObjPlayer_GetClassId_Thunk4, self);
    guest_call(ctx, PSO3_Struct30_CopyMixed, self + PLAYER_CLASS_STATS, id);
    id = guest_call(ctx, PSO3_TObjPlayer_GetClassId_Thunk3, self);
    guest_call(ctx, PSO3_Struct20_CopyMixed2, self + PLAYER_RACE_STATS, id);
    guest_call(ctx, PSO3_TObjPlayer_GetRaceHpScale, self);
    ctx->fpr[31] = ctx->fpr[1];                              /* fmr f31,f1 */
    guest_call(ctx, PSO3_TObjPlayer_GetRaceTpScale, self);
    ctx->fpr[2] = ctx->fpr[31];                              /* fmr f2,f31 */
    guest_call(ctx, PSO3_TObjPlayer_RecalcStatsFromLevel, self, g_u32(ctx, self + PLAYER_STATS), self + PLAYER_CLASS_STATS, self + PLAYER_RACE_STATS);
    /* HUD gauge scale = 0.5 * stats[+0x10] */
    const u32 stats = g_u32(ctx, self + PLAYER_STATS);
    set_fpr(ctx, 1, g_f32(ctx, F32_HALF_HUD));
    double f0 = g_f32(ctx, stats + LEVELSTATS_BODY_HEIGHT);
    const u32 hud = g_u32(ctx, self + PLAYER_HUD);
    f0 = (float)(ctx->fpr[1] * f0);                          /* fmuls f0,f1,f0 */
    write_f32(ctx, hud + 4, f0);
    ctx->gpr[3] = hud;
    ctx->fpr[31] = save_ps0;
    ctx->ps1[31] = (double)(float)save_ps1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800DA600 PSO3_TObjPlayer_SetStatusMode3CC (27 instructions). If state324==1 stores mode&3 at +0x3CC and re-inits the struct at +0x550 from it, else resets that struct. */
void port_TObjPlayer_SetStatusMode3CC(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    /* local state: remember the mode and rebuild the input struct for this player id */
    if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self)) {
        g_w32(ctx, self + PLAYER_STATUS_MODE, arg4 & 3);
        const u32 idx = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
        const u32 mode = (u32)(s32)(s16)g_u32(ctx, self + PLAYER_STATUS_MODE);
        guest_call(ctx, PSO3_Struct10_InitFromIndex, self + PLAYER_INPUT_STATE, idx, mode);
    } else {
        /* other states: just reset the struct */
        guest_call(ctx, PSO3_TObjPlayer_SetFieldC, self + PLAYER_INPUT_STATE, 0);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DA7AC PSO3_TObjPlayer_InitInventoryFromCharData (46 instructions). Creates the inventory, assigns/restores items from char data, sets the +0xDB4 pointer; returns u16(+0x1C)*0x600. */
void port_TObjPlayer_InitInventoryFromCharData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], chardata = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* item count and item array come from the character data */
    const u32 count = g_u8(ctx, chardata);
    ctx->gpr[31] = count;
    const u32 items = guest_call(ctx, PSO3_TObjPlayer_GetPtr4, chardata);
    ctx->gpr[30] = items;
    guest_call(ctx, PSO3_TObjPlayer_CreateInventory, self);
    const u32 zero = guest_call(ctx, PSO3_TObjPlayer_ReturnZero_b);
    guest_call(ctx, PSO3_TObjPlayer_Controller_SetValueAndSync, self, (u32)(s32)(s16)zero);
    /* hand out fresh item ids (unless the global flag says not to) and restore the equipped items */
    int skip = 0;
    if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, self) != 0) {
        if (guest_call(ctx, PSO3_TObjPlayer_IsSubScene0F_800CBFEC) != 0) skip = 1; /* r3 left unchanged (nonzero) by the original */
    }
    if (!skip) {
        if ((g_u32(ctx, G_PLAYER_ITEM_ID_FLAGS) & 1) == 0) guest_call(ctx, PSO3_TObjPlayer_AssignNewItemIds, self, items, count);
        guest_call(ctx, PSO3_TObjPlayer_RestoreEquippedItems, self, items, count);
    }
    /* point +0xDB4 at this player's 0x600-byte block in the save table */
    const u32 v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self) & 0xFFFFu;
    ctx->gpr[3] = v * PLAYER_SAVE_BLOCK_SIZE;
    g_w32(ctx, self + PLAYER_SAVE_BLOCK, g_u32(ctx, G_PLAYER_SAVE_TABLE) + v * PLAYER_SAVE_BLOCK_SIZE);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800DACE4 PSO3_TObjPlayer_Dtor (83 instructions). Resets the vtable, tears down every sub-object in reverse
 *  order, runs the base dtor and frees the object when (s16)flag > 0. Returns self. */
void port_TObjPlayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        /* back to the TObjPlayer vtable, release the controller */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjPlayer);
        ctx->gpr[4] = 0x80450000u;                           /* lis r4,-0x7fbb is still in r4 at the first call */
        guest_call(ctx, PSO3_TObjPlayer_Controller_Reset, self, 0x80450000u);
        static const u32 steps[] = {
            PSO3_TObjPlayer_Thunk_186728, PSO3_TObjPlayer_DestroyInventory, PSO3_TObjPlayer_Nop_da5fc, PSO3_TObjPlayer_Nop_da4f8, PSO3_TObjPlayer_Nop_da2cc, PSO3_TObjPlayer_Nop_da164, PSO3_TObjPlayer_DestroyObj548,
            PSO3_TObjPlayer_Nop_dabe8, PSO3_TObjPlayer_Nop_d9b78, PSO3_TObjPlayer_Nop_d935c, PSO3_TObjPlayer_Nop_d928c, PSO3_TObjPlayer_Nop_d8ee4, PSO3_TObjPlayer_Destroy };
        /* tear down the sub-systems (nops included, they are part of the original call order) */
        for (unsigned i = 0; i < sizeof steps / sizeof steps[0]; i++) guest_call(ctx, steps[i], self);
        /* destroy the member objects from the last constructed to the first */
        guest_call(ctx, PSO3_TObjPlayer_Sub_Dtor_c, self + PLAYER_STATUS_STRUCT, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_Object_DeleteIfField0EqualsAndFree, self + PLAYER_SUB754, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObjPlayer_Obj450af8_Dtor, self + PLAYER_OBJ644, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_SysFree_Thunk27, self + PLAYER_INPUT_STATE, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_SysFree_Thunk3, self + PLAYER_ARRAY500, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObjPlayer_Sub_Dtor_b, self + PLAYER_TARGET_PAIRS, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_SysFree_Thunk6, self + PLAYER_MARKER_FX, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObjPlayer_Obj450b04_Dtor, self + PLAYER_MAT_USAGE, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObjPlayer_Sub_DtorWrap, self + PLAYER_MARKER, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_SysFree_Thunk25, self + PLAYER_SUB34C, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObjPlayer_List450b10_Dtor, self + PLAYER_ACTION_LIST, 0xFFFFFFFFu);
        /* base destructor, then free the object when asked to */
        guest_call(ctx, PSO3_TObjEnemyBase_Dtor, self, 0);
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB94C PSO3_TObjPlayer_Ctor2 (163 instructions). Construct the enemy-base part and every member sub-object of the player, then init state, control kind, visuals, equipment, stats and name from the character data (r7); returns self. */
void port_TObjPlayer_Ctor2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], player_id = ctx->gpr[5], control_kind = ctx->gpr[6], char_rec = ctx->gpr[7];
    const u32 arg8 = ctx->gpr[8], arg9 = ctx->gpr[9], arg10 = ctx->gpr[10];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = player_id;
    ctx->gpr[30] = control_kind;
    ctx->gpr[31] = char_rec;
    /* base class, then construct every member object in field order */
    guest_call(ctx, PSO3_TObjEnemyBase_Ctor, self, arg4, player_id, control_kind, char_rec, arg8, arg9, arg10);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjPlayer); /* lis -0x7fbb; addi 0x87c */
    guest_call(ctx, PSO3_TObjPlayer_List450b10_Ctor, self + PLAYER_ACTION_LIST);
    guest_call(ctx, PSO3_TObjPlayer_Sub1d4bb4_Ctor, self + PLAYER_SUB34C);
    guest_call(ctx, PSO3_Bits32_CtorViaThunk2, self + PLAYER_MARKER);
    guest_call(ctx, PSO3_TObjPlayer_MatUsage_Init, self + PLAYER_MAT_USAGE);
    guest_call(ctx, PSO3_Struct_InitTriple, self + PLAYER_MARKER_FX);
    guest_call(ctx, PSO3_Bits32_Ctor, self + PLAYER_BITS41C);
    guest_call(ctx, PSO3_TObjPlayer_TechLevels428_Ctor, self + PLAYER_TECH_LEVELS);
    guest_call(ctx, PSO3_TNpcPlayer_TargetPairs_Construct, self + PLAYER_TARGET_PAIRS);
    guest_call(ctx, PSO3_ConstructArrayViaThunk18, self + PLAYER_ARRAY500);
    guest_call(ctx, PSO3_Struct10_InitSentinel, self + PLAYER_INPUT_STATE);
    guest_call(ctx, PSO3_TObjPlayer_MagHolder4AC_Ctor, self + PLAYER_MAG_HOLDER);
    guest_call(ctx, PSO3_TObjPlayer_ScaleEffect5B0_Ctor, self + PLAYER_SCALE_EFFECT);
    guest_call(ctx, PSO3_TObjPlayer_Sub464_Ctor, self + PLAYER_SUB5F0);
    guest_call(ctx, PSO3_TObjPlayer_Vec3_Ctor, self + PLAYER_VEC5FC);
    guest_call(ctx, PSO3_TObjPlayer_MaterialState_Ctor, self + PLAYER_MATERIAL_STATE);
    guest_call(ctx, PSO3_TObjPlayer_Sub3b8_Ctor, self + PLAYER_SUB634);
    guest_call(ctx, PSO3_TObjPlayer_BitsEntry_Ctor, self + PLAYER_BITS_ENTRY);
    guest_call(ctx, PSO3_TObjPlayer_Obj450af8_Ctor, self + PLAYER_OBJ644);
    guest_call(ctx, PSO3_TObjPlayer_ClearVec3, self + PLAYER_VEC64C);
    guest_call(ctx, PSO3_TObjPlayer_Motion5_Init, self + PLAYER_MOTION5);
    guest_call(ctx, PSO3_TObjPlayer_ScaleVec_Ctor, self + PLAYER_SCALE_VEC);
    guest_call(ctx, PSO3_TObjPlayer_TargetRef_Init, self + PLAYER_TARGET_REF);
    guest_call(ctx, PSO3_TObjPlayer_PosHistory_Ctor, self + PLAYER_POS_HISTORY);
    guest_call(ctx, PSO3_TObjPlayer_Entry_CtorRet, self + PLAYER_ENTRY730);
    guest_call(ctx, PSO3_TObjPlayer_LookEntry_Init, self + PLAYER_LOOK_ENTRY);
    guest_call(ctx, PSO3_TObjPlayer_SetFloatAndMatch, self + PLAYER_SUB754);
    guest_call(ctx, PSO3_TForceOperate_ClearSkillsIfClass, self + PLAYER_SKILLS);
    guest_call(ctx, PSO3_TObjPlayer_ClearU32_b, self + PLAYER_U32_7C8);
    guest_call(ctx, PSO3_TObjPlayer_Status550_Ctor, self + PLAYER_STATUS_STRUCT);
    guest_call(ctx, PSO3_TObjPlayer_Entry_Ctor1e2c, self + PLAYER_ENTRY828);
    guest_call(ctx, PSO3_TObjPlayer_TargetEntry_Ctor, self + PLAYER_TARGET_ENTRY);
    guest_call(ctx, PSO3_TObjPlayer_ZeroVec3_b, self + PLAYER_VEC84C);
    guest_call(ctx, PSO3_Bits32_Ctor, self + PLAYER_BITS858);
    guest_call(ctx, PSO3_TObjPlayer_EquipSlots_Ctor, self + PLAYER_EQUIP_SLOTS);
    guest_call(ctx, PSO3_Struct_Clear8Bytes3, self + PLAYER_STRUCT_DAC);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJPLAYER));
    /* default state, slot id, control kind */
    guest_call(ctx, PSO3_TObjPlayer_InitState, self);
    g_w16(ctx, self + OBJ_ID, player_id);
    guest_call(ctx, PSO3_TObjPlayer_SetControlKind, self, control_kind);
    /* appearance, equipment HP/TP and the five material counters from the character record */
    guest_call(ctx, PSO3_TObjPlayer_ApplyCharVisual, self, char_rec + CHARREC_VISUAL);
    guest_call(ctx, PSO3_TObjPlayer_SetEquipHP2BC, self, g_u8(ctx, char_rec + CHARREC_EQUIP_HP));
    guest_call(ctx, PSO3_TObjPlayer_SetEquipTP2BE, self, g_u8(ctx, char_rec + CHARREC_EQUIP_TP));
    guest_call(ctx, PSO3_TObjPlayer_SetMatUsed0, self, guest_call(ctx, PSO3_Object_GetByteE7, char_rec));
    guest_call(ctx, PSO3_TObjPlayer_SetMatUsed1, self, guest_call(ctx, PSO3_Object_GetByte103, char_rec));
    guest_call(ctx, PSO3_TObjPlayer_SetMatUsed2, self, guest_call(ctx, PSO3_Object_GetByte11f, char_rec));
    guest_call(ctx, PSO3_TObjPlayer_SetMatUsed3, self, guest_call(ctx, PSO3_Object_GetByte13b, char_rec));
    guest_call(ctx, PSO3_TObjPlayer_SetMatUsed4, self, guest_call(ctx, PSO3_Object_GetByte157, char_rec));
    /* level stats, lock-on cursor, model/motion, status mode and techs */
    guest_call(ctx, PSO3_TObjPlayer_InitLevelStats, self, char_rec + CHARREC_LEVEL_STATS);
    guest_call(ctx, PSO3_TObjPlayer_CreateLockOnCursor, self);
    guest_call(ctx, PSO3_TObjPlayer_InitModelAndMotionNoReset, self);
    guest_call(ctx, PSO3_TObjPlayer_SetStatusMode3CC, self, control_kind);
    guest_call(ctx, PSO3_TObjPlayer_InitTechLevelsFromCharData, self, char_rec);
    guest_call(ctx, PSO3_TObjPlayer_ResetCardRowsAndActions, self, char_rec + CHARREC_CARD_ROWS);
    /* inventory, scene, owner ids, colours and the character name */
    guest_call(ctx, PSO3_TObjPlayer_InitInventoryFromCharData, self, char_rec);
    guest_call(ctx, PSO3_TObjPlayer_StoreSceneIfValid, self);
    guest_call(ctx, PSO3_TObjPlayer_SetOwnerIds, self);
    guest_call(ctx, PSO3_TObjPlayer_InitFromCharData, self, char_rec);
    guest_call(ctx, PSO3_TObjPlayer_SetColorsFromCharData, self, char_rec);
    guest_call(ctx, PSO3_GameData_CopyCharacterName, guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self) & 0xFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800DBEF4 PSO3_TObjPlayer_Create (25 instructions). Allocates 0xDB8 bytes and runs the TObjPlayer ctor on it; returns the object, or 0 when the allocation fails. */
void port_TObjPlayer_Create(CPUState* ctx) {
    const u32 player_id = ctx->gpr[3], control_kind = ctx->gpr[4], char_rec = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = char_rec;
    ctx->gpr[29] = player_id;
    ctx->gpr[30] = control_kind;
    /* allocate the player (0xDB8 bytes) and construct it; 0 when the heap is exhausted */
    guest_call(ctx, PSO3_TItem_Nop, char_rec);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, PLAYER_OBJ_SIZE);
    ctx->gpr[0] = obj;
    if (obj != 0) {
        const u32 vt = g_u32(ctx, G_ADLINE_TREE_A);
        obj = guest_call(ctx, PSO3_TObjPlayer_Ctor2, obj, vt, player_id, control_kind, char_rec);
        ctx->gpr[0] = obj;
    }
    ctx->gpr[3] = obj;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E7C8C PSO3_TObjPlayer_CanStepForward (54 instructions). Sets the walk velocity from the facing angle and tests whether the player can move forward. */
void port_TObjPlayer_CanStepForward(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164, self) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* velocity = 1.5 * (sin, 0, cos) of the move angle */
        guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + PLAYER_MOVE_ANGLE));
        set_fpr(ctx, 2, g_f32(ctx, F32_STEP_SPEED));
        set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_VZ));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
        write_f32(ctx, self + PLAYER_VEL_X, ctx->fpr[1]);
        write_f32(ctx, self + PLAYER_VEL_Y, ctx->fpr[0]);
        guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, self + PLAYER_MOVE_ANGLE));
        set_fpr(ctx, 0, g_f32(ctx, F32_STEP_SPEED));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
        write_f32(ctx, self + PLAYER_VEL_Z, ctx->fpr[0]);
        /* blocked by a wall: stop; otherwise try to move and report whether the step worked */
        if (guest_call(ctx, PSO3_TObjPlayer_IsFacingWall, self)) {
            guest_call(ctx, PSO3_TObjPlayer_ClearVelocity, self);
            ctx->gpr[3] = 0;
        } else {
            const u32 r = guest_call(ctx, PSO3_TObjPlayer_TryMoveWithCollision, self);
            ctx->gpr[31] = r;
            if (r == 0) {
                ctx->gpr[3] = 1;
            } else if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self) != 0 &&
                       guest_call(ctx, PSO3_TObj_TestFlag334Bit1, self) == 0 && r == 4) {
                ctx->gpr[3] = 1;
            } else {
                ctx->gpr[3] = 0;
            }
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E7D9C PSO3_PlayerAct_Run_Update (86 instructions). Turns toward the target point, sets the run velocity (sin/cos of the halfway angle times speed), flags arrival, moves with collision, then plays footstep sounds / marker. */
void port_PlayerAct_Run_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const double saved_f31_ps0 = ctx->fpr[31], saved_f31_ps1 = ctx->ps1[31], saved_f30_ps0 = ctx->fpr[30], saved_f30_ps1 = ctx->ps1[30];
    port_save_fpr(ctx, sp + 0x20, 31);
    port_save_fpr(ctx, sp + 0x10, 30);
    ctx->gpr[30] = self;
    /* turn toward the target point: move angle = angle to the point, facing eases toward it */
    const u32 pos = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, self);
    u32 ang = guest_call(ctx, PSO3_TObjPlayer_AngleToPoint, pos, self + PLAYER_TARGET_X);
    g_w32(ctx, self + PLAYER_MOVE_ANGLE, ang);
    ang = guest_call(ctx, PSO3_Angle_Interpolate, g_u32(ctx, self + PLAYER_FACING), g_u32(ctx, self + PLAYER_MOVE_ANGLE));
    g_w32(ctx, self + PLAYER_FACING, ang);
    const u32 half = guest_call(ctx, PSO3_TObjPlayer_AngleHalfway, g_u32(ctx, self + PLAYER_FACING), g_u32(ctx, self + PLAYER_MOVE_ANGLE));
    /* velocity = speed * (sin, 0, cos) of the angle halfway between facing and move angle */
    ctx->gpr[31] = half;
    guest_call(ctx, PSO3_Nj_Sin_80384780, half);                      /* Nj_Sin -> f1 */
    ctx->fpr[31] = ctx->fpr[1];
    guest_call(ctx, PSO3_Object_GetFloat0, self + PLAYER_SCALE_EFFECT);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[31]));
    set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_VZ));
    write_f32(ctx, self + PLAYER_VEL_X, ctx->fpr[1]);
    write_f32(ctx, self + PLAYER_VEL_Y, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_Cos_8038479C, half);                      /* Nj_Cos -> f1 */
    ctx->fpr[31] = ctx->fpr[1];
    guest_call(ctx, PSO3_Object_GetFloat0, self + PLAYER_SCALE_EFFECT);
    set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[31]));
    write_f32(ctx, self + PLAYER_VEL_Z, ctx->fpr[0]);
    /* squared distance to the target point (x, z) versus the squared arrival radius (2 steps) */
    set_fpr(ctx, 3, g_f32(ctx, self + PLAYER_TARGET_X));
    set_fpr(ctx, 2, g_f32(ctx, self + PLAYER_POS_X));
    set_fpr(ctx, 1, g_f32(ctx, self + PLAYER_TARGET_Z));
    set_fpr(ctx, 0, g_f32(ctx, self + PLAYER_POS_Z));
    set_fpr(ctx, 2, (float)(ctx->fpr[3] - ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
    set_fpr(ctx, 30, (float)(ctx->fpr[1] + ctx->fpr[0]));
    guest_call(ctx, PSO3_Object_GetFloat0, self + PLAYER_SCALE_EFFECT);
    set_fpr(ctx, 0, g_f32(ctx, F32_2_0));
    set_fpr(ctx, 31, (float)(ctx->fpr[0] * ctx->fpr[1]));
    guest_call(ctx, PSO3_Object_GetFloat0, self + PLAYER_SCALE_EFFECT);
    set_fpr(ctx, 0, g_f32(ctx, F32_2_0));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
    if (ctx->fpr[0] > ctx->fpr[30])                          /* fcmpo f0,f30; ble skip */
        guest_call(ctx, PSO3_Bits32_Set, self + PLAYER_MOVE_FLAGS, 4);
    /* move; a blocked move also counts as arrived */
    if (guest_call(ctx, PSO3_TObjPlayer_TryMoveWithCollision, self) == 0)
        guest_call(ctx, PSO3_TObjPlayer_ApplyVelocity, self);
    else
        guest_call(ctx, PSO3_Bits32_Set, self + PLAYER_MOVE_FLAGS, 4);
    /* footstep sound and ground marker at motion frames 1.0 and 10.0 */
    set_fpr(ctx, 1, g_f32(ctx, F32_ONE));
    set_fpr(ctx, 2, g_f32(ctx, F32_RUN_FRAME));
    guest_call(ctx, PSO3_TObjPlayer_PlaySeOnMotionFrame, self);
    set_fpr(ctx, 1, g_f32(ctx, F32_ONE));
    set_fpr(ctx, 2, g_f32(ctx, F32_RUN_FRAME));
    guest_call(ctx, PSO3_PlayerMarker_GetKindIfFlag, self);
    ctx->fpr[31] = saved_f31_ps0; ctx->ps1[31] = (double)(float)saved_f31_ps1;
    ctx->fpr[30] = saved_f30_ps0; ctx->ps1[30] = (double)(float)saved_f30_ps1;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800E80B0 PSO3_PlayerAct_Run_Request (29 instructions). If the player can step forward, recomputes the run
 *  sin/cos vector and sends the sub-0x42 packet (slot id + the two components). */
void port_PlayerAct_Run_Request(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TObjPlayer_CanStepForward, self) != 0) {
        /* new direction vector from the move angle, then tell the other machines (sub-command 0x42) */
        guest_call(ctx, PSO3_Nj_SinCosC, self, g_u32(ctx, self + PLAYER_MOVE_ANGLE), self + PLAYER_TARGET_X, self + PLAYER_TARGET_Z);
        guest_call(ctx, PSO3_TNpcPlayer_InitSub42, sp + 8);
        g_w16(ctx, sp + 0xA, guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self));
        set_fpr(ctx, 0, g_f32(ctx, self + PLAYER_TARGET_X));
        write_f32(ctx, sp + 0x0C, ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, self + PLAYER_TARGET_Z));
        write_f32(ctx, sp + 0x10, ctx->fpr[0]);
        guest_call(ctx, PSO3_TNpcPlayer_SendSub42_Inner, sp + 8);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E81D4 PSO3_PlayerAct_Run_Control (81 instructions). Run action: reads the sub-object field and float, then picks the next action (1, 2 or 4) from the float thresholds and the button/flag state. */
void port_PlayerAct_Run_Control(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const f64 saved_f31 = ctx->fpr[31], saved_p31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = self;
    /* read the stick: angle (field) and magnitude (f31) */
    u32 field = guest_call(ctx, PSO3_Object_GetSubField1c, self + PLAYER_INPUT_STATE);
    ctx->gpr[31] = field;
    guest_call(ctx, PSO3_Object_GetSubFloat24, self + PLAYER_INPUT_STATE);
    ctx->fpr[31] = ctx->fpr[1];
    const double f31 = ctx->fpr[31];
    do {
        if (guest_call(ctx, PSO3_TObjPlayer_HandleActionButtons, self) != 0 && guest_call(ctx, PSO3_TObjPlayer_TestFlag334_30, self) != 0) break;
        /* stick released: back to idle once the move has arrived */
        const float c1 = g_f32(ctx, F32_STICK_DEAD);
        set_fpr(ctx, 0, c1);
        if (f31 < c1) {
            if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_MOVE_FLAGS, 4) != 0) guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_IDLE, 5);
            break;
        }
        /* new move angle (randomised while confused) and the choice between walk and run */
        field = guest_call(ctx, PSO3_TObjPlayer_RandomizeIfStatus10, self, field);
        ctx->gpr[31] = field;
        const u32 flag = guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x00100000u);
        float c2 = 0;
        int low = 1;
        if (flag == 0) {
            c2 = g_f32(ctx, F32_STICK_HALF);
            set_fpr(ctx, 0, c2);
            low = (f31 < c2);
        }
        /* slow stick: walk, held counter reset; fast stick: run, counter advances */
        if (low) {
            guest_call(ctx, PSO3_TPlyOnCountOver_SetU32At4, self + PLAYER_SCALE_EFFECT, 0);
            if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_MOVE_FLAGS, 4) != 0) {
                g_w32(ctx, self + PLAYER_MOVE_ANGLE, field);
                guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_WALK, 5);
            }
        } else {
            guest_call(ctx, PSO3_Object_Inc4, self + PLAYER_SCALE_EFFECT);
            if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_MOVE_FLAGS, 4) != 0) {
                g_w32(ctx, self + PLAYER_MOVE_ANGLE, field);
                guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_RUN, 5);
            }
        }
    } while (0);
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = (f64)(f32)saved_p31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E84F8 PSO3_TObjPlayer_CanStepForwardAtSpeed (60 instructions). Like CanStepForward but the speed comes from the move-speed object at +0x5E0. */
void port_TObjPlayer_CanStepForwardAtSpeed(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31];
    const double saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164, self) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* speed from the move-speed object, velocity = speed * (sin, 0, cos) of the move angle */
        guest_call(ctx, PSO3_TPlyOnCountOver_MoveSpeed_ComputeDefault, self + PLAYER_SCALE_EFFECT, self);
        ctx->fpr[31] = ctx->fpr[1];
        guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + PLAYER_MOVE_ANGLE));
        set_fpr(ctx, 1, (float)(ctx->fpr[31] * ctx->fpr[1]));
        set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_VZ));
        write_f32(ctx, self + PLAYER_VEL_X, ctx->fpr[1]);
        write_f32(ctx, self + PLAYER_VEL_Y, ctx->fpr[0]);
        guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, self + PLAYER_MOVE_ANGLE));
        set_fpr(ctx, 0, (float)(ctx->fpr[31] * ctx->fpr[1]));
        write_f32(ctx, self + PLAYER_VEL_Z, ctx->fpr[0]);
        /* same wall / collision test as CanStepForward */
        if (guest_call(ctx, PSO3_TObjPlayer_IsFacingWall, self)) {
            guest_call(ctx, PSO3_TObjPlayer_ClearVelocity, self);
            ctx->gpr[3] = 0;
        } else {
            const u32 r = guest_call(ctx, PSO3_TObjPlayer_TryMoveWithCollision, self);
            ctx->gpr[31] = r;
            if (r == 0) {
                ctx->gpr[3] = 1;
            } else if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self) != 0 &&
                       guest_call(ctx, PSO3_TObj_TestFlag334Bit1, self) == 0 && r == 4) {
                ctx->gpr[3] = 1;
            } else {
                ctx->gpr[3] = 0;
            }
        }
    }
    /* CHECK: f31 saved/restored with psq_st/psq_l qr0 + stfd/lfd; mirrored as fpr/ps1 (ps1 rounded to float), stack copy not written */
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = (float)saved_ps31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E8684 PSO3_PlayerAct_Walk_Update (86 instructions). Turns toward the target point, sets walk velocity, moves with collision and plays walk SE/marker. */
void port_PlayerAct_Walk_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_f31 = ctx->fpr[31];
    const double saved_ps30 = ctx->ps1[30], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self;
    /* turn toward the target point: move angle = angle to the point, facing eases toward it */
    guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, self);
    u32 r = guest_call(ctx, PSO3_TObjPlayer_AngleToPoint, ctx->gpr[3], self + PLAYER_TARGET_X);
    g_w32(ctx, self + PLAYER_MOVE_ANGLE, r);
    r = guest_call(ctx, PSO3_Angle_Interpolate, g_u32(ctx, self + PLAYER_FACING), g_u32(ctx, self + PLAYER_MOVE_ANGLE));
    g_w32(ctx, self + PLAYER_FACING, r);
    const u32 half = guest_call(ctx, PSO3_TObjPlayer_AngleHalfway, g_u32(ctx, self + PLAYER_FACING), g_u32(ctx, self + PLAYER_MOVE_ANGLE));
    /* velocity = speed * (sin, 0, cos) of the angle halfway between facing and move angle */
    ctx->gpr[31] = half;
    guest_call(ctx, PSO3_Nj_Sin_80384780, half);
    ctx->fpr[31] = ctx->fpr[1];
    guest_call(ctx, PSO3_Object_GetFloat0, self + PLAYER_SCALE_EFFECT);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[31]));
    set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_VZ));
    write_f32(ctx, self + PLAYER_VEL_X, ctx->fpr[1]);
    write_f32(ctx, self + PLAYER_VEL_Y, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_Cos_8038479C, half);
    ctx->fpr[31] = ctx->fpr[1];
    guest_call(ctx, PSO3_Object_GetFloat0, self + PLAYER_SCALE_EFFECT);
    set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[31]));
    write_f32(ctx, self + PLAYER_VEL_Z, ctx->fpr[0]);
    /* squared distance to the target point (x, z) versus the squared arrival radius (2 steps) */
    set_fpr(ctx, 3, g_f32(ctx, self + PLAYER_TARGET_X));
    set_fpr(ctx, 2, g_f32(ctx, self + PLAYER_POS_X));
    set_fpr(ctx, 1, g_f32(ctx, self + PLAYER_TARGET_Z));
    set_fpr(ctx, 0, g_f32(ctx, self + PLAYER_POS_Z));
    set_fpr(ctx, 2, (float)(ctx->fpr[3] - ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
    ctx->fpr[30] = (float)(ctx->fpr[1] + ctx->fpr[0]);
    guest_call(ctx, PSO3_Object_GetFloat0, self + PLAYER_SCALE_EFFECT);
    set_fpr(ctx, 0, g_f32(ctx, F32_2_0));
    ctx->fpr[31] = (float)(ctx->fpr[0] * ctx->fpr[1]);
    guest_call(ctx, PSO3_Object_GetFloat0, self + PLAYER_SCALE_EFFECT);
    set_fpr(ctx, 0, g_f32(ctx, F32_2_0));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
    if (ctx->fpr[0] > ctx->fpr[30]) /* fcmpo f0,f30 ; ble */
        guest_call(ctx, PSO3_Bits32_Set, self + PLAYER_MOVE_FLAGS, 4);
    /* move; a blocked move also counts as arrived */
    if (guest_call(ctx, PSO3_TObjPlayer_TryMoveWithCollision, self) == 0) guest_call(ctx, PSO3_TObjPlayer_ApplyVelocity, self);
    else guest_call(ctx, PSO3_Bits32_Set, self + PLAYER_MOVE_FLAGS, 4);
    /* footstep sound and ground marker at motion frames 1.0 and 15.0 */
    set_fpr(ctx, 1, g_f32(ctx, F32_ONE));
    set_fpr(ctx, 2, g_f32(ctx, F32_WALK_FRAME));
    guest_call(ctx, PSO3_TObjPlayer_PlaySeOnMotionFrame, self);
    set_fpr(ctx, 1, g_f32(ctx, F32_ONE));
    set_fpr(ctx, 2, g_f32(ctx, F32_WALK_FRAME));
    guest_call(ctx, PSO3_PlayerMarker_GetKindIfFlag, self);
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = (float)saved_ps31;
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = (float)saved_ps30;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800E8988 PSO3_PlayerAct_Walk_Request (42 instructions). If the player can step forward, update sin/cos, set the walk flag in the 0x5EC bit set and send a 0x40-byte sub packet (id, x, z, loaded field). */
void port_PlayerAct_Walk_Request(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TObjPlayer_CanStepForwardAtSpeed, self) != 0) {
        /* new direction vector, reset the move flags (bit 8 when the fast flag is set), send sub-command 0x40 */
        const u32 r4 = g_u32(ctx, self + PLAYER_MOVE_ANGLE);
        guest_call(ctx, PSO3_Nj_SinCosC, self, r4, self + PLAYER_TARGET_X, self + PLAYER_TARGET_Z);
        guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self + PLAYER_MOVE_FLAGS);
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x00100000u) != 0) /* lis 0x10 */
            guest_call(ctx, PSO3_Bits32_Set, self + PLAYER_MOVE_FLAGS, 8);
        guest_call(ctx, PSO3_TNpcPlayer_InitSub40, sp + 8);
        const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
        g_w16(ctx, sp + 0xA, id);
        double f0 = g_f32(ctx, self + PLAYER_TARGET_X);
        set_fpr(ctx, 0, f0);
        write_f32(ctx, sp + 0xC, f0);
        f0 = g_f32(ctx, self + PLAYER_TARGET_Z);
        set_fpr(ctx, 0, f0);
        write_f32(ctx, sp + 0x10, f0);
        const u32 field = guest_call(ctx, PSO3_Field_Load, self + PLAYER_MOVE_FLAGS);
        g_w32(ctx, sp + 0x14, field);
        guest_call(ctx, PSO3_TNpcPlayer_SendSub40_Inner, sp + 8);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E8AFC PSO3_PlayerAct_Walk_Control (96 instructions). Walk action: like Run_Control, but when the second flag is clear it converts a halfword counter to float to choose between action 2 and 4. */
void port_PlayerAct_Walk_Control(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const f64 saved_f31 = ctx->fpr[31], saved_p31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self;
    /* read the stick: angle (field) and magnitude (f31) */
    u32 field = guest_call(ctx, PSO3_Object_GetSubField1c, self + PLAYER_INPUT_STATE);
    ctx->gpr[31] = field;
    guest_call(ctx, PSO3_Object_GetSubFloat24, self + PLAYER_INPUT_STATE);
    ctx->fpr[31] = ctx->fpr[1];
    const double f31 = ctx->fpr[31];
    do {
        if (guest_call(ctx, PSO3_TObjPlayer_HandleActionButtons, self) != 0 && guest_call(ctx, PSO3_TObjPlayer_TestFlag334_30, self) != 0) break;
        /* stick released: back to idle once the move has arrived */
        const float c1 = g_f32(ctx, F32_STICK_DEAD);
        set_fpr(ctx, 0, c1);
        if (f31 < c1) {
            if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_MOVE_FLAGS, 4) != 0) guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_IDLE, 5);
            break;
        }
        field = guest_call(ctx, PSO3_TObjPlayer_RandomizeIfStatus10, self, field);
        /* stick past half: count how long it is held; the held time decides walk or run */
        const float c2 = g_f32(ctx, F32_STICK_HALF);
        set_fpr(ctx, 0, c2);
        ctx->gpr[31] = field;
        if (f31 > c2) guest_call(ctx, PSO3_Object_Inc4, self + PLAYER_SCALE_EFFECT);
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x00100000u) != 0) {
            if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_MOVE_FLAGS, 4) != 0) {
                g_w32(ctx, self + PLAYER_MOVE_ANGLE, field);
                guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_WALK, 5);
            }
        } else {
            if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_MOVE_FLAGS, 4) != 0) {
                g_w32(ctx, self + PLAYER_MOVE_ANGLE, field);
                /* held time (frames, halfword at +4 of the speed object) as float: below 24 walks, otherwise runs */
                const u32 half = guest_call(ctx, PSO3_Object_Get4H, self + PLAYER_SCALE_EFFECT);
                g_w32(ctx, sp + 0x0C, half ^ 0x80000000u);
                g_w32(ctx, sp + 0x08, 0x43300000u);
                const double bias = read_f64(ctx, INT_TO_F32_MAGIC);   /* s32 -> float conversion */
                ctx->fpr[2] = bias;
                const float c3 = g_f32(ctx, F32_WALK_HOLD);
                set_fpr(ctx, 0, c3);
                const float v = (float)(read_f64(ctx, sp + 8) - bias);
                set_fpr(ctx, 1, v);
                if (v < c3) guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_WALK, 5);
                else guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_RUN, 5);
            }
        }
    } while (0);
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = (f64)(f32)saved_p31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800ECDE4 PSO3_TObjPlayer_SetFloatAndMatch (27 instructions). Resets five float slots, clears the record at +0x58, zeroes field 4 and runs the equals/mark thunk. */
void port_TObjPlayer_SetFloatAndMatch(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* five float records at +8, +0x18 .. +0x48 */
    guest_call(ctx, PSO3_TObjPlayer_SetFloat_Thunk3, self + 0x08);
    guest_call(ctx, PSO3_TObjPlayer_SetFloat_Thunk3, self + OBJ_VTABLE);
    guest_call(ctx, PSO3_TObjPlayer_SetFloat_Thunk3, self + 0x28);
    guest_call(ctx, PSO3_TObjPlayer_SetFloat_Thunk3, self + 0x38);
    guest_call(ctx, PSO3_TObjPlayer_SetFloat_Thunk3, self + 0x48);
    guest_call(ctx, PSO3_Record_Clear18, self + 0x58);
    g_w32(ctx, self + 4, 0);
    guest_call(ctx, PSO3_Field0_EqualsAndMark_Thunk, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EF564 PSO3_TObjPlayer_ClampIndex0To11ViaThunk2 (23 instructions). Fills bytes self[0x5C + i] for i in
 *  [0, count) with the clamped-index thunk's result for (arg, i). */
void port_TObjPlayer_ClampIndex0To11ViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = arg;
    /* bytes self[0x5C + i], i < 19: the clamped index (0..11) of tech i for this class */
    const u32 count = guest_call(ctx, PSO3_Global_Return13, self);
    ctx->gpr[31] = count;
    u32 i = 0;
    ctx->gpr[30] = i;
    while ((s32)i < (s32)count) {
        const u32 value = guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11_Thunk2, arg, (u32)(s32)(s16)i);
        const u32 off = i + 0x5C;
        i++;
        ctx->gpr[30] = i;
        g_w8(ctx, self + off, value);
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EFD5C PSO3_TObjPlayer_SetBytesAndFloats (57 instructions). Fills two byte arrays (+0x5c, +0x70) with the ReturnFF value, resets the player's small state fields and runs the list processing / slot-list clear. */
void port_TObjPlayer_SetBytesAndFloats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* both byte arrays (+0x5C, +0x70) start filled with the "none" value */
    const u32 count = guest_call(ctx, PSO3_Global_Return13, self);
    ctx->gpr[31] = count;
    const u32 fill = guest_call(ctx, PSO3_Global_ReturnFF, count);
    if ((s32)count > 0) {
        for (u32 i = 0; i < count; i++) {
            g_w8(ctx, self + i + 0x5C, fill);
            g_w8(ctx, self + i + 0x70, fill);
        }
    }
    /* small state fields: bytes, halfwords and the three floats back to their defaults */
    guest_call(ctx, PSO3_TObjPlayer_SetByte0, self, 0xFF);
    guest_call(ctx, PSO3_TObjPlayer_SetByte1, self, 0);
    guest_call(ctx, PSO3_TObjPlayer_SetU16At4, self, 0);
    guest_call(ctx, PSO3_ClampShort0To10At6, self, 0);
    guest_call(ctx, PSO3_Object_SetHalf8, self, 0);
    guest_call(ctx, PSO3_TObjPlayer_SetU32AtC, self, 0);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x6830));
    guest_call(ctx, PSO3_TObjPlayer_SetFloatAt14, self);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x6830));
    guest_call(ctx, PSO3_Object_SetFloat18, self);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x682C));
    guest_call(ctx, PSO3_Object_SetFloat1cB, self);
    /* run the list pass and clear the slot list */
    guest_call(ctx, PSO3_List_Process19, self);
    guest_call(ctx, PSO3_PlySlotList10_Clear, self);
    g_w16(ctx, self + 0xA, 0);
    g_w8(ctx, self + 3, 0);
    g_w8(ctx, self + 2, 0);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* GameData fields (named in readability round 3). */
enum {
    GAMEDATA_WORD_448 = 0x448,   /* word cleared by NewCharacter next to GAMEDATA_WORD */
    GAMEDATA_KEYSHORTCUTS = 0x1264,   /* key shortcut table, initialised by InitKeyShortcuts */
};

/** 80119E2C PSO3_NewCharacter (79 instructions). Wipes identity and game data, stamps creation time/defaults, clears decks, chat, flags, shortcuts and battle stats. */
void port_NewCharacter(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* wipe the identity (0x41C bytes) and the whole game data (0x358C bytes) */
    guest_call(ctx, PSO3_Pad_StopAllRumble);
    const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0x0000FFFFu /* lis 1; addi -1 */);
    ctx->gpr[31] = ident;
    const u32 game = guest_call(ctx, PSO3_GetCurrentGameData, 0x0000FFFFu /* lis 1; addi -1 */);
    ctx->gpr[30] = game;
    guest_call(ctx, SDK_memset, ident, 0, 0x41C);
    guest_call(ctx, PSO3_CharVisual_CopyFromIdentity_Thunk);
    guest_call(ctx, PSO3_CharSave_InitNewSlotFromIdentity);
    guest_call(ctx, SDK_memset, game, 0, 0x358C);
    /* creation time (seconds since 2000) and the fixed defaults */
    guest_call(ctx, PSO3_GetCalendarTime, G_CHAR_TIME_RECORD /* lis -0x7fb6; addi 0x7d1c */);
    guest_call(ctx, PSO3_Time_ToSecondsSince2000, G_CHAR_TIME_RECORD /* lis -0x7fb6; addi 0x7d1c */, game + 4);
    g_w32(ctx, game + 8, 0xA205B064u /* lis -0x5dfa; addi -0x4f9c */);
    g_w32(ctx, game + GAMEDATA_TIME_PLAYED, 0);
    g_w32(ctx, game + 0, 0);
    g_w32(ctx, game + 0x14, 1);
    /* default records copied from the tables, card collection cleared */
    u32 rec = guest_call(ctx, PSO3_Table_GetRecord1ccB, 0);
    guest_call(ctx, SDK_memmove, game + 0x18, rec, 0x1C);
    rec = guest_call(ctx, PSO3_Table_GetRecord1cc, 0);
    guest_call(ctx, SDK_memmove, game + 0x34, rec, 0x10);
    guest_call(ctx, PSO3_CardColl_Clear);
    /* four deck reference slots of 0x18 bytes at +0x450 */
    u32 off = 0;
    ctx->gpr[31] = 0;
    ctx->gpr[29] = 0;
    g_w32(ctx, game + GAMEDATA_WORD_448, 0);
    g_w32(ctx, game + GAMEDATA_WORD, 0);
    for (u32 i = 0; i < 4; i++) {
        guest_call(ctx, PSO3_InitDeckRefSlot, game + (off + GAMEDATA_DECKREFS));
        off += 0x18;
        ctx->gpr[31] = off;
        ctx->gpr[29] = i + 1;
    }
    /* symbol chat, game flags, key shortcuts and the battle statistics */
    guest_call(ctx, PSO3_InitSymbolChat, game);
    guest_call(ctx, PSO3_InitGameFlags, game);
    guest_call(ctx, PSO3_InitKeyShortcuts, game + GAMEDATA_KEYSHORTCUTS);
    if (guest_call(ctx, PSO3_GetBattleStats, 0)) guest_call(ctx, PSO3_BattleStats_ResetAll);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* SlotEntry fields (named in readability round 3). */
enum {
    SLOTENTRY_POS_Z = 0xC,   /* f32 target z (x at +4, y at +8) */
    SLOTENTRY_AMOUNT = 0x10,   /* s16 amount added to the accumulator (scaled by distance) */
};

/** 8014DA80 PSO3_TObjPlayer_NormalizeVector (75 instructions). Walks the 16 24-byte entries at the global table;
 *  active entries for this slot add either a distance-based amount (min 10) or the entry's +0x10 value to the s16
 *  accumulator at out[0]. */
void port_TObjPlayer_NormalizeVector(CPUState* ctx) {
    const u32 out = ctx->gpr[3], slot = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[28] = slot;
    ctx->gpr[27] = out;
    /* 16 entries of 0x18 bytes: add each active one that applies to this slot */
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
    ctx->gpr[31] = player;
    u32 entry = guest_call(ctx, PSO3_Global_GetAddr4ac800, player);
    ctx->gpr[30] = entry;
    for (u32 i = 0; i < 0x10; i++, entry += 0x18) {
        ctx->gpr[29] = i;
        ctx->gpr[30] = entry;
        if (guest_call(ctx, PSO3_Object_GetByte0Bit0, entry) == 0) continue;
        const u32 b = g_u8(ctx, entry);
        ctx->gpr[3] = b;
        if ((b & 0x10) == 0) {
            if ((s32)slot != (s32)g_s16(ctx, entry + 2)) continue;
        }
        /* flag 2 and a live player: amount from the distance (direction normalised, minimum 10); else the stored value */
        if (player != 0 && (b & 2) != 0) {
            set_fpr(ctx, 1, g_f32(ctx, entry + 4));
            write_f32(ctx, sp + 8, (float)(ctx->fpr[1] - g_f32(ctx, player + PLAYER_POS_X)));
            set_fpr(ctx, 1, g_f32(ctx, entry + 8));
            write_f32(ctx, sp + 0x0C, (float)(ctx->fpr[1] - g_f32(ctx, player + PLAYER_POS_Y)));
            set_fpr(ctx, 1, g_f32(ctx, entry + SLOTENTRY_POS_Z));
            write_f32(ctx, sp + 0x10, (float)(ctx->fpr[1] - g_f32(ctx, player + PLAYER_POS_Z)));
            guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + 8);
            const u32 hs = (u32)(s32)g_s16(ctx, entry + SLOTENTRY_AMOUNT);
            g_w32(ctx, sp + 0x18, 0x43300000u);
            g_w32(ctx, sp + 0x1C, hs ^ 0x80000000u);
            const double f2 = read_f64(ctx, INT_TO_F32_MAGIC_B);
            const double f3 = g_f32(ctx, F32_0_1_NEAR);
            const double f0 = (float)(read_f64(ctx, sp + 0x18) - f2);
            double r;
            if (!ppc_fma(ctx, f3, ctx->fpr[1], f0, true, true, true, &r)) r = (double)(float)(-(f3 * ctx->fpr[1] - f0));
            u64 bits;
            union { double d; u64 u; } raw = { r };
            bits = raw.u;
            ppc_fctiw(ctx, r, true, &bits);
            g_w32(ctx, sp + 0x20, (u32)(bits >> 32));
            g_w32(ctx, sp + 0x24, (u32)bits);
            u32 amount = g_u32(ctx, sp + 0x24);
            if (!((s32)(s16)amount >= 10)) amount = 10;
            ctx->gpr[3] = amount;
            g_w16(ctx, out, (u32)(s32)g_s16(ctx, out) + amount);
        } else {
            const u32 acc = (u32)(s32)g_s16(ctx, out);
            ctx->gpr[3] = acc;
            g_w16(ctx, out, acc + (u32)(s32)g_s16(ctx, entry + SLOTENTRY_AMOUNT));
        }
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* TWindowCtrlPlayer fields (named in readability round 3). */
enum {
    WINDOWCTRL_SEAT = 0x20,   /* u32 player seat index this HUD window set belongs to */
    WINDOWCTRL_OBJ = 0x24,   /* u32 main menu window (same name as obj_player_63.c) */
    WINDOWCTRL_WINDOW_B = 0x28,   /* u32 message window (same name as obj_player_63.c) */
    WINDOWCTRL_WINDOW_A = 0x2C,   /* u32 status window (same name as obj_player_63.c) */
};

/** 80158434 PSO3_TWindowCtrlPlayer_Ctor (51 instructions). Builds the object, fills its fields and creates the main menu, message and (in some scenes) status windows. Returns self. */
void port_TWindowCtrlPlayer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* base object, vtable and zeroed window slots (+0x24 menu, +0x28 message, +0x2C status) */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowCtrlPlayer);
    g_w32(ctx, self + 0, g_u32(ctx, G_TWINDOWCTRLPLAYER_CLASS_NAME_PTR));
    g_w16(ctx, self + 0x1C, 0);
    g_w32(ctx, self + WINDOWCTRL_SEAT, arg5);
    g_w32(ctx, self + WINDOWCTRL_OBJ, 0);
    g_w32(ctx, self + WINDOWCTRL_WINDOW_B, 0);
    g_w32(ctx, self + WINDOWCTRL_WINDOW_A, 0);
    /* main menu window (0x70 bytes) */
    u32 menu = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x70);
    if (menu != 0) menu = guest_call(ctx, PSO3_TWindowMainMenu1P_Ctor, menu, self, g_u32(ctx, self + WINDOWCTRL_SEAT));
    g_w32(ctx, self + WINDOWCTRL_OBJ, menu);
    /* message window, then the status window in scenes 0 and 0xF */
    u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x20);
    pos = guest_call(ctx, PSO3_TWindowMessageInfomation_Create, pos, G_WINDOWCTRL_MSGINFO_PARAMS /* lis -0x7fc1; addi 0x2cec */, g_u32(ctx, self + WINDOWCTRL_SEAT));
    g_w32(ctx, self + WINDOWCTRL_WINDOW_B, pos);
    u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    if (sub == 0 || guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xF) {
        pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x1C);
        pos = guest_call(ctx, PSO3_TWindowStatus_Create, pos, g_u32(ctx, self + WINDOWCTRL_SEAT));
        g_w32(ctx, self + WINDOWCTRL_WINDOW_A, pos);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801861A8 PSO3_TCCAeCharaMakeBack_CreateWithEffTag (25 instructions). Create the CharaMakeBack object (global -0x4ED8(r13)) and the effect tag stored at 0x804B0314. */
void port_TCCAeCharaMakeBack_CreateWithEffTag(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the CharaMakeBack object (0x38 bytes) goes into the small-data global -0x4ED8 */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x38);
    if (obj != 0) {
        const u32 r4 = g_u32(ctx, G_ADLINE_TREE_A);
        obj = guest_call(ctx, PSO3_TCCAeCharaMakeBack_Ctor, obj, r4, 0xA);
    }
    const u32 base = 0x804B0310u; /* lis -0x7fb5; addi 0x310 */
    g_w32(ctx, G_CHARAMAKE_BACK_OBJ, obj);
    g_w32(ctx, base + 8, 0);
    /* the effect tag next to it */
    const u32 tag = guest_call(ctx, PSO3_TChCrEffTag_Create, g_u32(ctx, G_ADLINE_TREE_A));
    g_w32(ctx, base + 4, tag);
    port_frame_leave(ctx, 0x10);
}

/** 801870C8 PSO3_TCharaMaking_CheckFinished (37 instructions). When the character-making state says finished (3)
 *  creates the save screen and deletes self; when it says 4 deletes self and opens char select. Returns 1 if it
 *  acted, else 0. */
void port_TCharaMaking_CheckFinished(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* state 3 (finished): create the save screen (arg 1 when the global at -0x4EDC is 1) and delete self */
    u32 r = guest_call(ctx, PSO3_Global_Check4e7cIs3, g_u32(ctx, G_CHARAMAKE_MAIN_MENU));
    if (r != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_Thunk21, r);                     /* r3 left as the previous result */
        u32 arg = 0;
        if (g_u32(ctx, G_CHARAMAKE_NEW_CHARACTER_FLAG) == 1) arg = 1;
        guest_call(ctx, PSO3_TSaveChCr_Create, arg);
        guest_call(ctx, PSO3_TCameraCtrl_SetViewParams_Thunk2, ctx->gpr[3]);           /* r3 left as the previous result */
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = 1;
    } else {
        /* state 4: delete self and go back to the character select */
        r = guest_call(ctx, PSO3_Global_Check4e7cIs4, g_u32(ctx, G_CHARAMAKE_MAIN_MENU));
        if (r != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
            guest_call(ctx, PSO3_TChCrCharSelect_Create, g_u32(ctx, G_ADLINE_TREE_A));
            ctx->gpr[3] = 1;
        } else {
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80187210 PSO3_TCharaMaking_Dtor (30 instructions). Resets the vtable and two small-data globals, detaches the parent, runs the base dtor and frees when the delete flag (halfword arg) is positive. Returns self. */
void port_TCharaMaking_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self != 0) {
        /* vtable back, forget the char-making globals and detach from the parent */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCharaMaking);
        const u32 parent = g_u32(ctx, G_CHARAMAKE_BACK_OBJ);
        g_w32(ctx, G_CHCR_OBJECT_STATE_8057D038, 0);
        g_w32(ctx, G_CHARAMAKE_MAIN_MENU, 0);
        if (parent != 0) guest_call(ctx, PSO3_TObject_SetParent_Thunk2, parent);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCharaMaking fields (named in readability round 3). */
enum {
    CHARAMAKE_LIGHT_ANGLE_A = 0x1C,   /* light angle A (set to 0x1555) */
    CHARAMAKE_LIGHT_ANGLE_B = 0x20,   /* light angle B (set to 0x9000) */
};

/** 80187288 PSO3_TCharaMaking_Ctor (38 instructions). Base object ctor, vtable, create the TCMCharacter, link the CharaMakeBack object, create the main menu, set light direction fields; returns self. */
void port_TCharaMaking_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCharaMaking); /* lis -0x7fba; addi -0x2ae4 */
    g_w32(ctx, self, g_u32(ctx, G_TCHARAMAKING_CLASS_NAME_PTR));
    /* the character model object (0x10C bytes), linked to the CharaMakeBack object when it exists */
    const u32 chara = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x10C);
    if (chara != 0) guest_call(ctx, PSO3_TCMCharacter_Ctor, chara, self);
    const u32 back = g_u32(ctx, G_CHARAMAKE_BACK_OBJ);
    if (back != 0) guest_call(ctx, PSO3_Object_Set2cSetFlag34, back, self);
    /* main menu, then the light direction angles */
    const u32 menu = guest_call(ctx, PSO3_TObjCMMainMenu_Create, self);
    g_w32(ctx, G_CHARAMAKE_MAIN_MENU, menu);
    g_w32(ctx, self + CHARAMAKE_LIGHT_ANGLE_A, 0x1555);
    g_w32(ctx, self + CHARAMAKE_LIGHT_ANGLE_B, 0x00009000u); /* lis 1; addi -0x7000 */
    guest_call(ctx, PSO3_TCharaMaking_UpdateLightDir, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjMotion fields (named in readability round 3). */
enum {
    MOTION_MTX_BUF = 0xE0,   /* u32 -> 0xC00-byte matrix buffer, freed in dtor */
};

/** 801891CC PSO3_TCMCharacter_Dtor (58 instructions). Release part textures, voice buffer, model tables and globals, run the TObjMotion dtor, free self when the delete flag (r4, signed 16-bit) is positive; returns self. */
void port_TCMCharacter_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = delete_flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TCMCHARACTER); /* lis -0x7fba; addi -0x247c */
        /* release the textures of every part slot (0x46C bytes each) that is in use */
        u32 part = G_CM_PART_TABLE;               /* lis -0x7fb5; addi 0x1528 */
        const u32 end = G_CMCHAR_TINT_TABLE;          /* part + addis 2 (0x20000) + 0x3600 */
        ctx->gpr[30] = end;
        ctx->gpr[31] = part;
        while (part < end) {
            if (g_u32(ctx, part) != 0) guest_call(ctx, PSO3_TCMCharacter_ReleasePartTextures, part);
            part += 0x46C;
            ctx->gpr[31] = part;
        }
        /* voice buffer, model tables and the character-making globals */
        guest_call(ctx, PSO3_TCMCharacter_FreeVoiceBuffer, self);
        guest_call(ctx, PSO3_TBinModel_Release, g_u32(ctx, G_CM_MODEL), 1);
        g_w32(ctx, G_CM_MODEL, 0);
        guest_call(ctx, PSO3_TCMCharacter_ClearPartModelTables, self);
        g_w32(ctx, G_CM_MORPH_C, 0);
        g_w32(ctx, G_CM_MORPH_B, 0);
        g_w32(ctx, G_CM_MORPH_A, 0);
        g_w32(ctx, self + 0x34, 0);
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + MOTION_MTX_BUF));
        g_w32(ctx, G_CMCHAR_LOAD_STATE, 0);
        g_w32(ctx, G_CM_SELF, 0);
        g_w32(ctx, G_QVM_G_WRITING, 0);
        g_w32(ctx, G_TCMCHAR_DRAWING_FLAG, 0);
        /* motion base destructor, free when asked to */
        guest_call(ctx, PSO3_TObjMotion_Dtor, self, 0);
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* CharaMakingStarter fields (named in readability round 3). */
enum {
    CHARAMAKESTART_WAIT_OBJ = 0x20,   /* -> object waited on; timer only runs once it is done */
    CHARAMAKESTART_TIMER = 0x1C,   /* s32 countdown; at <=0 char making is created */
};

/* CharVisual fields (named in readability round 3). */
enum {
    CHARVIS_ITEM_SLOT = 0x30,   /* s8 item-drop slot, set to 0xFF (none) */
};

/** 8018A56C PSO3_TCharaMaking_CreateFromIdentity (39 instructions). Counts down a timer; at zero copies the default visual into the current identity (+0x370), creates the char-making object and marks self for delete. */
void port_TCharaMaking_CreateFromIdentity(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    u32 r3 = g_u32(ctx, self + CHARAMAKESTART_WAIT_OBJ);
    ctx->gpr[3] = r3;
    do {
        if (r3 != 0 && guest_call(ctx, PSO3_Object_Check80Is4, r3) == 0) break;
        /* count the timer down; nothing happens until it reaches zero */
        r3 = g_u32(ctx, self + CHARAMAKESTART_TIMER);
        const s32 left = (s32)r3 - 1;
        g_w32(ctx, self + CHARAMAKESTART_TIMER, (u32)left);
        ctx->gpr[3] = r3;
        if (left > 0) break;
        /* timer expired: load the default visual into the current identity, open char making, delete self */
        const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0x0000FFFFu /* lis 1; addi -1 */);
        const u32 vis = ident + CHARREC_VISUAL;
        ctx->gpr[31] = vis;
        u32 t = guest_call(ctx, PSO3_Table_GetPointer3, g_u32(ctx, G_CHRSEL_SELECTION));
        t = guest_call(ctx, PSO3_Table13_GetPtr, t);
        guest_call(ctx, PSO3_CharVisual_Copy, vis, t);
        g_w8(ctx, vis + CHARVIS_ITEM_SLOT, 0xFF);
        g_w8(ctx, vis + 0, 0);
        guest_call(ctx, PSO3_TCharaMaking_Create, g_u32(ctx, G_ADLINE_TREE_A), vis);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } while (0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A1C70 PSO3_TAdSinglePlyChrSelectGC_CreateSlotMenu (85 instructions). Build the slot window menu (4 entries when a backup exists, else entries 1,3,4 of text group 0x16), fit and lay it out; returns the menu. */
void port_TAdSinglePlyChrSelectGC_CreateSlotMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4;
    u32 menu;
    /* with a backup (or in the dressing room): 4 entries, otherwise entries 1, 3, 4 only */
    if (hostgfx_dressing_room() || guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_IsBackupAvailable, self) != 0) {
        menu = guest_call(ctx, PSO3_TWindowMenu_Create4, arg4, 4);
        ctx->gpr[31] = menu;
        guest_call(ctx, PSO3_TWindow_AddItem, menu, guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 1), 6, 0);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 2), 6, 1);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 3), 6, 2);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 4), 6, 3);
    } else {
        menu = guest_call(ctx, PSO3_TWindowMenu_Create4, arg4, 3);
        ctx->gpr[31] = menu;
        guest_call(ctx, PSO3_TWindow_AddItem, menu, guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 1), 6, 0);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 3), 6, 2);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 4), 6, 3);
    }
    /* size the window to its entries and lay them out */
    guest_call(ctx, PSO3_TWindowMenu_FitToEntries, menu);
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, menu);
    ctx->gpr[3] = menu;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A2314 PSO3_TAdSinglePlyChrSelectGC_StateSlotMenu (75 instructions). Slot menu state handler: pick state 0xC/9/5/0xA from the chosen entry (opening yes/no popups), or go back to state 5 on cancel. */
void port_TAdSinglePlyChrSelectGC_StateSlotMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* parent closed: leave. Entry chosen: switch on it. Cancel: back to the slot list */
    if ((s32)guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 1) {
        g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_CLOSED);
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, self + CHRSEL_MENU)) != 0) {
        const u32 entry = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + CHRSEL_MENU));
        g_w32(ctx, self + CHRSEL_CHOICE, entry);
        /* 0 enter, 1 copy (yes/no popup), 2 back to the list, 3 second yes/no popup */
        switch ((s32)g_u32(ctx, self + CHRSEL_CHOICE)) {
        case 0:
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_ENTER);
            break;
        case 1: {
            guest_call(ctx, PSO3_TWindowMenu_StartClose, g_u32(ctx, self + CHRSEL_MENU));
            const u32 popup = guest_call(ctx, PSO3_Popup_CreateYesNoWithCopy, g_u32(ctx, self + CHRSEL_PARENT), CHRSEL_POPUP_COPY_POS, 0); /* lis -0x7fbf; addi 0x22e0 */
            g_w32(ctx, self + CHRSEL_POPUP_COPY, popup);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_CONFIRM_COPY);
            break;
        }
        case 2:
            guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_SetField700, g_u32(ctx, self + CHRSEL_LIST), 1);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_SLOT_LIST);
            break;
        case 3: {
            guest_call(ctx, PSO3_TWindowMenu_StartClose, g_u32(ctx, self + CHRSEL_MENU));
            const u32 popup = guest_call(ctx, PSO3_Popup_CreateYesNoWithMenuCursor, g_u32(ctx, self + CHRSEL_PARENT), CHRSEL_POPUP_COPY_POS, 0); /* lis -0x7fbf; addi 0x22e0 */
            g_w32(ctx, self + CHRSEL_POPUP_MENU, popup);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_MENU_CONFIRM);
            break;
        }
        default:
            break;
        }
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, self + CHRSEL_MENU)) != 0) {
        guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_SetField700, g_u32(ctx, self + CHRSEL_LIST), 1);
        g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_SLOT_LIST);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A2440 PSO3_TAdSinglePlyChrSelectGC_StateBrowseSlots (212 instructions). Browse state of the character-slot select: closes and clears the open windows/popups, handles cancel/back, refreshes the preview and info texts when the cursor slot changes, and on confirm opens the delete popup, slot menu or new-char popup. */
void port_TAdSinglePlyChrSelectGC_StateBrowseSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 p;
    /* close and clear every window / popup / fade left over from the other states */
    p = g_u32(ctx, self + CHRSEL_MENU);
    if (p != 0) { guest_call(ctx, PSO3_Window_Close, p); g_w32(ctx, self + CHRSEL_MENU, 0); }
    p = g_u32(ctx, self + CHRSEL_POPUP_NEW);
    if (p != 0) { guest_call(ctx, PSO3_UIObject_DeleteWrap, p); g_w32(ctx, self + CHRSEL_POPUP_NEW, 0); }
    p = g_u32(ctx, self + CHRSEL_POPUP_DELETE);
    if (p != 0) { guest_call(ctx, PSO3_UIObject_DeleteWrap, p); g_w32(ctx, self + CHRSEL_POPUP_DELETE, 0); }
    p = g_u32(ctx, self + CHRSEL_POPUP_MENU);
    if (p != 0) { guest_call(ctx, PSO3_UIObject_DeleteWrap, p); g_w32(ctx, self + CHRSEL_POPUP_MENU, 0); }
    p = g_u32(ctx, self + CHRSEL_POPUP_COPY);
    if (p != 0) { guest_call(ctx, PSO3_UIObject_DeleteWrap, p); g_w32(ctx, self + CHRSEL_POPUP_COPY, 0); }
    p = g_u32(ctx, self + CHRSEL_FADE);
    if (p != 0) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, p); g_w32(ctx, self + CHRSEL_FADE, 0); }
    do {
        /* cancel button: play the back sound and leave (state 0xB) */
        if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, 2) != 0 ||
            guest_call(ctx, PSO3_Pad_IsPressedWithStick, G_PAD_RECORD_COPY /* lis -0x7fb6; addi 0x2918; addi 0x160 */, 2) != 0) {
            guest_call(ctx, PSO3_SE_Play_80130608, 0x00051426u /* lis 5; addi 0x1426 */, 0, 0, 0);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_BACK);
            break;
        }
        if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 1) {
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_CLOSED);
            break;
        }
        /* cursor moved to another slot: refresh the preview and the info texts */
        u32 flag = 0;
        ctx->gpr[30] = 0;
        u32 slot = guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + CHRSEL_LIST));
        if ((s32)g_u32(ctx, self + CHRSEL_LAST_SLOT) != (s32)slot) {
            if (g_u32(ctx, self + CHRSEL_INFO) != 0) {
                slot = guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + CHRSEL_LIST));
                guest_call(ctx, PSO3_LayoutElem_ClearAndSetKind4, g_u32(ctx, self + CHRSEL_INFO), slot);
            }
            guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);
            slot = guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + CHRSEL_LIST));
            if (guest_call(ctx, PSO3_SaveSlot_GetCharInfo, slot) != 0) {
                slot = guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + CHRSEL_LIST));
                guest_call(ctx, PSO3_SaveSlot_SelectAndCopy, slot);
                guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 2);
                p = g_u32(ctx, self + CHRSEL_INFO);
                if (p != 0) guest_call(ctx, PSO3_TAdPlyStatusGC_UpdateLayoutB, p, 0);
                if (guest_call(ctx, PSO3_Object_TestGlobalFlag, 1) != 0) {
                    flag = 1;
                    ctx->gpr[30] = 1;
                    if (g_u32(ctx, self + CHRSEL_INFO) != 0) {
                        const u32 s = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 5);
                        guest_call(ctx, PSO3_TAdSinglePlyChrSelect_SetInfoText, g_u32(ctx, self + CHRSEL_INFO), 0, s);
                    }
                    if (g_u32(ctx, self + CHRSEL_INFO) != 0) {
                        const u32 s = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 6);
                        guest_call(ctx, PSO3_TAdSinglePlyChrSelect_SetInfoText, g_u32(ctx, self + CHRSEL_INFO), 1, s);
                    }
                }
            } else {
                p = g_u32(ctx, self + CHRSEL_INFO);
                if (p != 0) guest_call(ctx, PSO3_TCCAdAeSinglePlyFileSelect_ClearNames, p);
            }
            if (flag == 0) {
                if (g_u32(ctx, self + CHRSEL_INFO) != 0) {
                    const u32 s = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 0);
                    guest_call(ctx, PSO3_TAdSinglePlyChrSelect_SetInfoText, g_u32(ctx, self + CHRSEL_INFO), 0, s);
                }
                p = g_u32(ctx, self + CHRSEL_INFO);
                if (p != 0) guest_call(ctx, PSO3_TAdSinglePlyChrSelect_SetInfoText, p, 1, g_u32(ctx, SMALL_DATA(-0x7380)));
            }
            slot = guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + CHRSEL_LIST));
            g_w32(ctx, self + CHRSEL_LAST_SLOT, slot);
        }
        /* slot confirmed: used slot with a valid character -> delete popup (with fade), used -> slot menu, empty -> new-character popup */
        if (guest_call(ctx, PSO3_TLevelSelect_Get_AC, g_u32(ctx, self + CHRSEL_LIST)) != 1) break;
        slot = guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + CHRSEL_LIST));
        guest_call(ctx, PSO3_SaveSlot_SelectAndCopy, slot);
        slot = guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + CHRSEL_LIST));
        if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk3, slot) != 0) {
            slot = guest_call(ctx, PSO3_TLevelSelect_Get_A4, g_u32(ctx, self + CHRSEL_LIST));
            if (guest_call(ctx, PSO3_TAdChrSelASlotGC_IsSlotCharValid, g_u32(ctx, self + CHRSEL_PARENT), slot) != 0) {
                u32 fade = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x38);
                if (fade != 0) fade = guest_call(ctx, PSO3_TAdFadeGC_Ctor, fade, g_u32(ctx, G_GAME_OBJ_ROOT_E), 0);
                g_w32(ctx, self + CHRSEL_FADE, fade);
                const u32 popup = guest_call(ctx, PSO3_ChrSel_ConfirmDeletePopup, g_u32(ctx, self + CHRSEL_PARENT), CHRSEL_POPUP_DELETE_POS, 0);
                g_w32(ctx, self + CHRSEL_POPUP_DELETE, popup);
                g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_CONFIRM_DELETE);
            } else {
                const u32 menu = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_CreateSlotMenu, self, CHRSEL_SLOT_MENU_POS);
                g_w32(ctx, self + CHRSEL_MENU, menu);
                g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_SLOT_MENU);
            }
        } else {
            const u32 popup = guest_call(ctx, PSO3_Popup_CreateClampedYesNoAlt, g_u32(ctx, self + CHRSEL_PARENT), CHRSEL_POPUP_NEW_POS);
            g_w32(ctx, self + CHRSEL_POPUP_NEW, popup);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_ST_CONFIRM_NEW);
        }
    } while (0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCCAeCharaMakeBack fields (named in readability round 3). */
enum {
    CHARAMAKEBACK_AE_PACKAGE = 0x1C,   /* -> AE package created for the current language */
    CHARAMAKEBACK_FADE_OBJ = 0x24,   /* -> fade object (TObj8047f230) started with UiFade_Start */
    CHARAMAKEBACK_FADE_ARG = 0x28,   /* u32 third argument given to UiFade_Start */
    CHARAMAKEBACK_LAYER = 0x20,   /* -> layer object (TAeLayer, id 0xAF) with the caption text */
    MAKEBACK_STATE = 0x30,   /* u32 state, set to 1 once the layers are created */
};

/** 802FB7D0 PSO3_TCCAeCharaMakeBack_TryCreateLayers (80 instructions). Creates the AE package, the fade object and the layer object once the field-28 bit allows it, sets the pad text and marks +0x30 = 1. */
void port_TCCAeCharaMakeBack_TryCreateLayers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* create the AE package for the current language on first use */
    if (g_u32(ctx, self + CHARAMAKEBACK_AE_PACKAGE) == 0) {
        const u32 arg4 = g_u32(ctx, GUEST_R2 - 0x2F70);
        const u32 pkg = guest_call(ctx, PSO3_AePackage_CreateForLang, self, arg4, 0, 5);
        g_w32(ctx, self + CHARAMAKEBACK_AE_PACKAGE, pkg);
    }
    /* once the field-28 bit allows: fade object, layer 0x6B, layer object (id 0xAF) */
    if (guest_call(ctx, PSO3_Field28_Bit1_Thunk4, self) != 0) {
        if (g_u32(ctx, self + CHARAMAKEBACK_FADE_OBJ) == 0) {
            u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x4C);
            if (obj != 0) obj = guest_call(ctx, PSO3_TObj8047f230_Ctor, obj, self);
            g_w32(ctx, self + CHARAMAKEBACK_FADE_OBJ, obj);
            guest_call(ctx, PSO3_UiFade_Start, g_u32(ctx, self + CHARAMAKEBACK_FADE_OBJ), 1, g_u32(ctx, self + CHARAMAKEBACK_FADE_ARG));
        }
        const u32 pkg = g_u32(ctx, self + CHARAMAKEBACK_AE_PACKAGE);
        ctx->gpr[3] = pkg;
        if (pkg != 0) {
            guest_call(ctx, PSO3_TAeLayer_Create, pkg, 0x6B, 1);
            u32 layer = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA4);
            if (layer != 0) layer = guest_call(ctx, PSO3_TAeLayer_Ctor_Thunk, layer, self, g_u32(ctx, self + CHARAMAKEBACK_AE_PACKAGE), 0xAF, 1);
            g_w32(ctx, self + CHARAMAKEBACK_LAYER, layer);
            /* story mode: caption text 0xB5 chosen by the number of assigned pads */
            if ((s32)g_u32(ctx, G_STORY_MODE_WORD_EZ) == 1 && g_u32(ctx, self + CHARAMAKEBACK_LAYER) != 0) {
                const u32 tbl = 0x8042C8A0u;           /* lis -0x7fbd; addi -0x3760 */
                const u32 w0 = g_u32(ctx, tbl), w1 = g_u32(ctx, tbl + 4), w2 = g_u32(ctx, tbl + 8), w3 = g_u32(ctx, tbl + 0xC);
                g_w32(ctx, sp + 8, w0);
                g_w32(ctx, sp + 0xC, w1);
                g_w32(ctx, sp + 0x10, w2);
                g_w32(ctx, sp + 0x14, w3);
                const u32 pads = guest_call(ctx, PSO3_Pad_CountAssigned_Thunk3);
                const u32 text = g_u32(ctx, sp + 8 + (pads << 2));
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + CHARAMAKEBACK_LAYER) + 0x1C, 0xB5, text);
            }
        }
        g_w32(ctx, self + MAKEBACK_STATE, 1);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TCCAeCharaSelect fields (named in readability round 3). */
enum {
    AESEL_FADE = 0x6C,   /* f32 fade value 0.0 .. 1.0 */
};

/* AeObj fields (named in readability round 3). */
enum {
    AEOBJ_PTCL_CTRL = 0x1C,   /* embedded particle control passed to AeObj_UpdateParticleCtrl34 */
};

/** 802FC810 PSO3_TCCAeCharaSelect_Step_Build (141 instructions). Builds the character-select layers: the package
 * (created for the language when +0x1C is empty), the backdrop layer 0x6A, twelve slot layers (ids from 0x8042C984),
 * the panel layer 0x16F with its title / name texts (and the pad count text in mode 1), then highlights the current
 * slot and sets state +0x80 = 1. (Written in the main session: the draft missed it.) */
void port_TCCAeCharaSelect_Step_Build(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + AESEL_PACKAGE) == 0) {
        const u32 pkg = guest_call(ctx, PSO3_AePackage_CreateForLang, self, g_u32(ctx, GUEST_R2 - 0x2F60), 0, 5);   /* AePackage_CreateForLang */
        g_w32(ctx, self + AESEL_PACKAGE, pkg);
    }
    /* wait until the package is loaded; template colour (f32[4], x from +0x6C) for the layers */
    if (guest_call(ctx, PSO3_TCCAeCharaSelect_IsPackageReady, self) == 0) goto done;              /* IsPackageReady */
    {
        const u32 tpl = 0x8042C9C8u /* lis -0x7fbd; addi -0x3638 */;
        for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + 0x18 + 4 * i, g_u32(ctx, tpl + 4 * i));
        set_fpr(ctx, 0, g_f32(ctx, self + AESEL_FADE));
        write_f32(ctx, sp + 0x18, ctx->fpr[0]);
    }
    {
        const u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + AESEL_PACKAGE), AESEL_LAYER_BACKDROP, 1);       /* TAeLayer_Create */
        g_w32(ctx, self + AESEL_BACK, layer);
        if (g_u32(ctx, self + AESEL_BACK) == 0) goto done;
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + AESEL_BACK) + AEOBJ_PTCL_CTRL, sp + 0x18);              /* AeObj_UpdateParticleCtrl34 */
    }
    /* the twelve slot layers (ids from the table), each with flag 0x20 set */
    ctx->gpr[29] = AESEL_SLOT_LAYER_IDS;
    for (u32 i = 0; i < AESEL_SLOT_COUNT; i++) {
        ctx->gpr[28] = i; ctx->gpr[30] = 4 * i;
        const u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + AESEL_PACKAGE), g_u32(ctx, ctx->gpr[29] + 4 * i), 0x10);
        g_w32(ctx, self + AESEL_SLOTS + 4 * i, layer);
        if (g_u32(ctx, self + AESEL_SLOTS + 4 * i) == 0) goto done;
        guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + AESEL_SLOTS + 4 * i) + AEOBJ_PTCL_CTRL);                 /* CardObjFlags_Set20 */
    }
    ctx->gpr[28] = AESEL_SLOT_COUNT; ctx->gpr[30] = 4 * AESEL_SLOT_COUNT;
    {
        /* panel layer with the title text, the highlighted slot's name and (story mode) the pad count text */
        const u32 panel = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + AESEL_PACKAGE), AESEL_LAYER_PANEL, 1);
        g_w32(ctx, self + AESEL_PANEL, panel);
        if (g_u32(ctx, self + AESEL_PANEL) != 0) {
            guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + AESEL_PANEL) + AEOBJ_PTCL_CTRL, sp + 0x18);
            u32 elem = g_u32(ctx, self + AESEL_PANEL);
            if (elem) elem += 0x1C;
            ctx->gpr[29] = elem;
            const u32 title = guest_call(ctx, PSO3_Text_GetString_8008DBDC, AESEL_TEXT_GROUP, 0);                              /* Text_GetString */
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, AESEL_ELEM_TITLE, title);                                    /* LayoutElem_SetTextWrapped */
            const u32 id = g_u32(ctx, AESEL_NAME_TEXT_IDS + (g_u32(ctx, self + AESEL_CURRENT) << 2));
            g_w32(ctx, self + AESEL_NAME_PTR, guest_call(ctx, PSO3_Text_GetString_8008DBDC, AESEL_TEXT_GROUP, id));
            u32 box = g_u32(ctx, self + AESEL_PANEL);
            if (box) box += 0x1C;
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, box, AESEL_ELEM_NAME, self + AESEL_NAME_PTR);                               /* LayoutElem_SetTextBoxed */
            if (g_s32(ctx, G_STORY_MODE_WORD_EZ) == 1) {
                const u32 tpl = AESEL_PAD_TEXT_IDS;
                for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + 8 + 4 * i, g_u32(ctx, tpl + 4 * i));
                const u32 n = guest_call(ctx, PSO3_Pad_CountAssigned_Thunk3);                                     /* Pad_CountAssigned_Thunk3 */
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + AESEL_PANEL) + AEOBJ_PTCL_CTRL, AESEL_ELEM_PADS, g_u32(ctx, sp + 8 + (n << 2)));
            }
        }
    }
    {
        /* highlight the current slot and advance to the fade-in step */
        const u32 slot = g_u32(ctx, self + AESEL_SLOTS + (g_u32(ctx, self + AESEL_CURRENT) << 2));
        ctx->gpr[3] = slot;
        if (slot != 0) {
            guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, slot + AEOBJ_PTCL_CTRL, sp + 0x18);
            guest_call(ctx, PSO3_AeFlags4_ClearE0, g_u32(ctx, self + AESEL_SLOTS + (g_u32(ctx, self + AESEL_CURRENT) << 2)) + AEOBJ_PTCL_CTRL);   /* AeFlags4_ClearE0 */
        }
        g_w32(ctx, self + AESEL_STATE, AESEL_ST_FADE_IN);
    }
done:
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802FCA44 PSO3_TCCAeCharaSelect_Update (75 instructions). Runs the step for the current state (0 build, 1 fade-in, 2 idle, 3 fade-out), then on the refresh flag updates the card animations and caption text and clears the flag. */
void port_TCCAeCharaSelect_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* run the step of the current state */
    switch ((s32)g_u32(ctx, self + AESEL_STATE)) {
    case AESEL_ST_BUILD: guest_call(ctx, PSO3_TCCAeCharaSelect_Step_Build, self); break;
    case AESEL_ST_FADE_IN: guest_call(ctx, PSO3_TCCAeCharaSelect_Step_FadeIn, self); break;
    case AESEL_ST_IDLE: guest_call(ctx, PSO3_TCCAeCharaSelect_Step_Idle, self); break;
    case AESEL_ST_FADE_OUT: guest_call(ctx, PSO3_TCCAeCharaSelect_Step_FadeOut, self); break;
    default: break;
    }
    /* refresh requested: un-highlight the previous slot, highlight the current one, update the name text */
    if ((g_u32(ctx, self + AESEL_FLAGS) & 1) != 0) {
        u32 r3 = g_u32(ctx, self + (g_u32(ctx, self + AESEL_PREV) << 2) + AESEL_SLOTS);
        ctx->gpr[3] = r3;
        if (r3 != 0) guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, r3 + AEOBJ_PTCL_CTRL);
        r3 = g_u32(ctx, self + (g_u32(ctx, self + AESEL_CURRENT) << 2) + AESEL_SLOTS);
        ctx->gpr[3] = r3;
        if (r3 != 0) {
            guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, r3 + AEOBJ_PTCL_CTRL, 0);
            r3 = g_u32(ctx, self + (g_u32(ctx, self + AESEL_CURRENT) << 2) + AESEL_SLOTS);
            guest_call(ctx, PSO3_AeFlags4_Clear161, r3 + AEOBJ_PTCL_CTRL);
        }
        if (g_u32(ctx, self + AESEL_PANEL) != 0) {
            const u32 table = AESEL_NAME_TEXT_IDS;
            const u32 str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, AESEL_TEXT_GROUP, g_u32(ctx, table + (g_u32(ctx, self + AESEL_CURRENT) << 2)));
            g_w32(ctx, self + AESEL_NAME_PTR, str);
            u32 elem = g_u32(ctx, self + AESEL_PANEL);
            if (elem != 0) elem += 0x1C;
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, AESEL_ELEM_NAME, self + AESEL_NAME_PTR);
        }
        g_w32(ctx, self + AESEL_FLAGS, g_u32(ctx, self + AESEL_FLAGS) & ~1u);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030DEB8 PSO3_TObjJukeBox_ReleasePlayer (28 instructions). If the held bit (+0xB0 bit0) is set, clears it and re-applies the window preset and shortcut for the slot player when valid. */
void port_TObjJukeBox_ReleasePlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 flags = g_u32(ctx, self + JUKEBOX_FLAGS);
    ctx->gpr[4] = flags;
    /* held bit set: clear it, then restore the window preset and shortcut of the seat's player when it is valid */
    if (flags & 1) {
        g_w32(ctx, self + JUKEBOX_FLAGS, flags & ~1u);
        const u32 slot = g_u32(ctx, G_GAME_HUD_SEAT);
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
        ctx->gpr[31] = player;
        if (player != 0 && guest_call(ctx, PSO3_TObj_TestFlag334Bit1, player) != 0) {
            guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk3, player);
            guest_call(ctx, PSO3_Window_ApplyPreset_ThunkA, g_u32(ctx, G_GAME_HUD_SEAT));
            guest_call(ctx, PSO3_Window_ApplyPreset_b, g_u32(ctx, G_GAME_HUD_SEAT));
            guest_call(ctx, PSO3_ShortCut_Call15481cIfActive);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
