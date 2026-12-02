/* Hot-function batch121 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch121.md). */
#include "port.h"
#include "layout.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* ---- TAdChrSelASlotGC (character-select slot window): fields of the window object ---- */
enum {
    ADCS_MODE          = 0x20,   /* s32 layout mode: 0 = four slots, 1 = four slots + three extra, 2 = three extra */
    ADCS_STATE         = 0x24,   /* u32 screen state written by the state functions */
    ADCS_SPRITES       = 0x2C,   /* -> the sprite/clip object that holds the slot positions */
    ADCS_LOADER        = 0x30,   /* -> the loader whose state gates the slot setup */
    ADCS_TABLE_A       = 0x34,   /* -> slot position table of the first row */
    ADCS_TABLE_B       = 0x38,   /* -> slot position table of the second row */
    ADCS_LABELS_A      = 0x3C,   /* -> text object of the first label row */
    ADCS_LABELS_B      = 0x40,   /* -> text object of the second label row */
    ADCS_LABEL_ARRAY   = 0x44,   /* -> array that receives the sprite entry of each valid slot */
    ADCS_UIOBJ_48      = 0x48,   /* -> UI objects, deleted on reset */
    ADCS_UIOBJ_4C      = 0x4C,
    ADCS_UIOBJ_50      = 0x50,
    ADCS_MSG_WINDOW    = 0x54,   /* -> the message window */
    ADCS_WINDOW_FIRST  = 0x58,   /* window pointers +0x58..+0x7C (step 4) */
    ADCS_WINDOW_LAST   = 0x7C,
    ADCS_ST_RESET      = 1,      /* ADCS_STATE values */
    ADCS_ST_LEFT       = 2,
    ADCS_ST_POSITIONS_PUSHED = 0xD,
    ADCS_ST_POPULATED  = 0xE,
};
#define ADCS_POS_ROW_A      G_ADCS_POS_ROW_A   /* vec2[4]: slot positions of mode 0 (x 131, y 182..311) */
#define ADCS_SPRITE_POS_A   G_ADCS_SPRITE_POS_A   /* vec2 (126, 156): sprite position of mode 0 */
#define ADCS_CLIP_VEC_A     G_ADCS_CLIP_VEC_A   /* vec2 (134, 118): clip vector of modes 0 and 1 */
#define ADCS_POS_ROW_B      G_ADCS_POS_ROW_B   /* vec2[4]: slot positions of mode 1 (also the extra row of mode 2) */
#define ADCS_POS_EXTRA      G_ADCS_POS_EXTRA   /* vec2[3]: the extra row of mode 1 */
#define ADCS_SPRITE_POS_B0  G_ADCS_SPRITE_POS_B0   /* sprite position, entry 0 of modes 1 / entry 1 of mode 2 */
#define ADCS_SPRITE_POS_B1  G_ADCS_SPRITE_POS_B1   /* sprite position, entry 1 of mode 1 */
#define ADCS_CLIP_VEC_B     G_ADCS_CLIP_VEC_B   /* clip vector of mode 2 */

/* ---- TObject-derived objects: the vtable pointer sits at +0x18 ---- */
enum { TOBJ_VTABLE = 0x18 };

/* ---- constants of the functions below (values read with tools/port_peek.py) ---- */
#define HAIR_TABLE          G_HAIR_TABLE   /* 16-byte hair-movement entries: key, three selector bytes, rot ptr, rope ptr, rope arg */
enum {
    HAIRSIM_OWNER = 0x1C,        /* hair-move sim -> the owner object */
    HAIROWNER_LIMIT = 0x88D,     /* owner: u8 highest table key in use */
    HAIROWNER_SEL_9C = 0x89C,    /* owner: s16 selector compared with entry byte 1 / 2 */
    HAIROWNER_SEL_9A = 0x89A,    /* owner: s16 selector compared with entry byte 3 */
    HAIROWNER_HAIR_AC = 0x8AC,   /* owner: -> hair objects */
    HAIROWNER_HAIR_B0 = 0x8B0,
    HAIROWNER_HAIR_B4 = 0x8B4,
    HAIRTAB_SEL_1 = 1, HAIRTAB_SEL_2 = 2, HAIRTAB_SEL_3 = 3,
    HAIRTAB_ROT = 4,             /* -> bone-rotation data (EZBoneRotPlayer) */
    HAIRTAB_ROPE = 8,            /* -> rope data (EZRope player) */
    HAIRTAB_ROPE_ARG = 0xC,
    HAIRTAB_STRIDE = 0x10,
};
enum {
    BONEROT_NODES = 0x1C,        /* TObjEZBoneRotBase: node tree (arg5) */
    BONEROT_TABLE = 0x20,        /* bone table (arg6); records start at +0x10 */
    BONEROT_WRITE_AREA = 0x24,
    BONEROT_FIELD_84 = 0x84,
    BONEROT_NODE_COUNT = 0x88,
    BONEROT_READ_CURSOR = 0x8C,
    BONEROT_WRITE_CURSOR = 0x90,
    BONEROT_FIELD_94 = 0x94,     /* f32, starts at 0.0 */
};
enum { BONEROT_REC_FIRST = 0x10, BONEROT_REC_STRIDE = 0x10 };   /* bone table: first record, record size */
enum {   /* TObjPlayer / battle player-state fields (same names as obj_rain.c, cfigure_claw.c, battle.c) */
    PLAYER_HANDLE_6E = 0x6E, PLAYER_FIELD_70 = 0x70, PLAYER_CONTROLLED = 0xCC,
    PLAYER_LAST_STATE = 0x250, PLAYER_LAST_CARD_TABLE = 0x2A4, PLAYER_ARR_C_SAVE = 0x3A4,
    VT_DELETING_DTOR = 8,
    RULE_NO_SHUFFLE_A = 0x149, RULE_NO_SHUFFLE_B = 0x14A   /* setup/rules block: s8 flags */
};
enum { VEC2ALT_SRC_VEC_A = 4, VEC2ALT_SRC_VEC_B = 0xC, VEC2ALT_SRC_COLOR = 0x14, VEC2ALT_REC_STRIDE = 0x20,
       VEC2ALT_REC_U0 = 0x2C, VEC2ALT_REC_V0 = 0x30, VEC2ALT_REC_U1 = 0x34, VEC2ALT_REC_V1 = 0x38 };
#define BONEROT_F_ZERO      (GUEST_R2 - 0x74EC)   /* f32 0.0 */
#define SHARK_GRID_F1       (GUEST_R2 - 0x44E8)   /* f32 7.0 */
#define SHARK_GRID_F2       (GUEST_R2 - 0x44F0)   /* f32 12.0 */
#define SHARK_GRID_F3       (GUEST_R2 - 0x44E0)   /* f32 1.0 */
#define SHARK_NAMES         G_SHARK_NAMES   /* model name pointers and bind entries of the shark figure */
#define SHARK_TABLES        G_SHARK_TABLES   /* per-variant grid / model pointer tables */
#define SHARK_SHARED_MODEL  G_SHARK_SHARED_MODEL   /* the shared shark model, loaded once */
enum { SHARK_VARIANT = 0x540 };   /* shark figure: variant index */

#define VEC2ALT_TABLE       G_VEC2ALT_TABLE   /* f32 pairs, 8 bytes per index */
#define VEC2ALT_F_SCALE     (GUEST_R2 - 0x4F14)   /* f32 0.00390625 */
#define VEC2ALT_F_SIZE      (GUEST_R2 - 0x4F10)   /* f32 20.0 */
enum { VEC2ALT_INDEX = 0x144, VEC2ALT_VEC_A = 0x148, VEC2ALT_VEC_B = 0x150 };
enum { COUNTDOWN_DELAY = 0x1C, COUNTDOWN_CHILD = 0x20, UPDCHILD_OBJECT = 0x28 };
#define VT8046CA58_VTABLE   G_VT8046CA58_VTABLE

/* ---- TCFigureLappy ---- */
enum {
    LAPPY_TEXLIST = 0xFC,
    LAPPY_MODE = 0xB8,           /* s16; 4 = fading board mode */
    LAPPY_COLOR_A = 0x164, LAPPY_COLOR_B = 0x168,
    LAPPY_BOARD = 0x538,         /* -> the board object */
    LAPPY_VARIANT = 0x550,       /* s32 variant / state index */
    LAPPY_BOARD_ANGLE = 0x54C,   /* Y rotation of the board point */
    LAPPY_VT_COLOR = 0xD4,       /* vtable slot that returns the colour */
    LAPPY_STK_POINT = 0x20,      /* ProjectBoardPosToScreen: the fixed point copy */
    LAPPY_STK_ROTATED = 0x14,    /* ... the rotated point */
    LAPPY_STK_SCREEN = 8,        /* ... the projected point */
    LAPPY_STK_CONV = 8,          /* MotionTick: int-to-double scratch (hi word 0x43300000) */
};
#define LAPPY_BOARD_POINT   G_LAPPY_BOARD_POINT   /* vec3 (0, 0, 100.0) */
#define LAPPY_SCALE_TABLE   G_LAPPY_SCALE_TABLE   /* 12-byte scale vectors indexed by the variant */
#define LAPPY_INT_BIAS      G_LAPPY_INT_BIAS   /* f64 magic number 2^52 for unsigned int to float */
#define LAPPY_F_255         (GUEST_R2 - 0x4594)   /* f32 255.0 */
#define LAPPY_F_30          (GUEST_R2 - 0x4590)   /* f32 30.0 */
#define LAPPY_F_ALPHA_FLOOR (GUEST_R2 - 0x458C)   /* f32 0.0 */
#define LAPPY_F_2           SMALL_DATA(-0x6EF8)   /* f32 2.0 */
#define LAPPY_TICK_SEEN     SMALL_DATA(-0x46B4)
#define LAPPY_GROUP_VERTS   SMALL_DATA(-0x46B8)

/* ---- misc small objects ---- */
enum {
    BATTLE_PHASE = 0x2C,         /* battle object: phase */
    RING_SIZE = 4, RING_WRITE_PTR = 0xC, RING_COUNT = 0x10,
    RINGHOST_RING = 0x90,
    TABLEHOST_HEADER = 0x1C,
    FXQUEUE_MEMBER = 0x28,
    WINDOW_CHILD = 0xBC, WIDGET_TARGET = 0x84,
    BATTLE_SESSION_WAIT = 0x2000,   /* SESSION_STATE_FLAGS bit: waiting for the team to resume */
};
#define SHORT_TABLE_37      G_SHORT_TABLE_37   /* s16[37] */
#define OWNEDTASK4_VTABLE   G_OWNEDTASK4_VTABLE
#define NEWOBJ_VTABLE       G_NEWOBJ_VTABLE
#define NEWOBJ_FIRST_INSTANCE G_NEWOBJ_FIRST_INSTANCE
#define FXQUEUE_VTABLE      G_FXQUEUE_VTABLE

/* ---- player session (TObjPlayerSession) ---- */
enum {
    SESS_LIVECARD = 0x1C, SESS_OBJECTS = 0x20, SESS_PLAYER = 0x40, SESS_TYPE = 0x44, SESS_DECK = 0x84,
    SESSION_SERVER = 0x1ED4, SESS_SETUP = 0x1ED8,
    SESSION_TEAM = 0x48,         /* team id (written from the setup row) */
    SESSION_POOL_2 = 0x4C,       /* s16 pool for cost pool 2 */
    SESSION_POOL_1 = 0x4E,       /* s16 pool for cost pool 1 */
    SESSION_WORD_54 = 0x54,
    SESSION_WORD_56 = 0x56,
    SESSION_HAND = 0x62,         /* s16[6]: card ids in the hand (-1 = empty) */
    SESSION_SLOT_CARDS = 0x72,   /* s16[8]: card id placed in each field slot */
    SESSION_TURN_TIMER = 0xC8,   /* s8: turns the controlled card stays */
    SESSION_COUNTER_244 = 0x244, /* u32, reset to 0 at turn start */
    SESSION_SKIP_TURNS = 0x24C,  /* s8: turns still to skip */
    SESSION_FACING = 0x24D,      /* s8 start facing (0..3) */
};
#define SESS_VTABLE         G_SESS_VTABLE


/* ---- more small objects ---- */
enum {
    SERVER_ACTION_COUNT = 0xCC8, TURN_FLAG = 0x1B28, BATTLE_COUNTER_40 = 0x40,
    BATTLE_SEAT_CLEARED = 0xCCC,     /* battle object: 4 words (per seat), cleared at turn end */
    BATTLE_SETUP = 0xDDC,            /* battle server -> the battle setup record block */
    BATTLE_SLOT_RECORDS = 0x401,     /* in the setup block: 0x14-byte slot records */
    BATTLE_SLOT_WORDS = 0x454,       /* in the setup block: one word per slot */
    EVENT_PLAYER = 0x20,             /* event record: s8 player index */
    EVENT_RECORD = 0x10,             /* event record: the 20-byte record copied into the slot */
    EVENT_SLOT_STRIDE = 0x14,
    MPCS_OBJECTS = 0x20,             /* MultiPlyChrSelect slot table: UI object per entry (stride 4) */
    MPCS_NAME_TEXT = 0x30,           /* ... the name text rewritten on release */
    LAYOUT_MODE = 0x34, LAYOUT_SUB = 0x6C, LAYOUT_SUB_LAYOUT = 0x1C,
    PAGED_DATA = 0x24, PAGED_SCREEN = 0x28, PAGED_MENUSEQ = 0x2C, PAGED_OBJ20 = 0x20,
    FREEHOST_BUF_A = 0x5C, FREEHOST_BUF_B = 0x60, FREEHOST_FIELD_64 = 0x64, FREEHOST_FIELD_68 = 0x68,
    SCRIPT_TABLE74 = 0x20, SCRIPT_ENTRIES = 0x24,
    SCRIPTCMD_SHORT_4 = 4, SCRIPTCMD_SHORT_6 = 6,
};
#define MPCS_SLOT_TABLE     G_MPCS_SLOT_TABLE   /* four entries of {s32 used (-1 = free), s32 slot} */
#define MPCS_LAST_FREED     (GUEST_R13 - 0x4160u)   /* u32 index of the last released entry */
#define LAYOUT_ELEM_IDS     G_LAYOUT_ELEM_IDS   /* element id table [mode==2][member][team] */
#define CARDMAP_VTABLE      G_CARDMAP_VTABLE
#define CARDMAP_GLOBAL_BLOCK G_LABELREC_TABLE
#define PAGED_VTABLE        G_PAGED_VTABLE

/* helper from draft 3 */
static void h121_g3_clear(CPUState* ctx, u32 self, u32 off, u32 func) {
    const u32 p = g_u32(ctx, self + off);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, func, p);
        g_w32(ctx, self + off, 0);
    }
}

static void h121_g3_call_if(CPUState* ctx, u32 self, u32 off, u32 func) {
    const u32 p = g_u32(ctx, self + off);
    ctx->gpr[3] = p;
    if (p) guest_call(ctx, func, p);
}

static void h121_g3_vec2(CPUState* ctx, u32 self, u32 src) {
    const u32 p = g_u32(ctx, self + ADCS_SPRITES);
    ctx->gpr[3] = p;
    if (p) guest_call(ctx, PSO3_Vec2_Copy_Thunk2, p, 0, src);
}

/* helper from draft 5 */
/* ---- group 5 helpers ---- */

/* Mode 0/1: lay out the four slot labels of a row. `base` is the table of 8-byte label records
 * (ADCS_POS_ROW_A for mode 0, ADCS_POS_ROW_B for mode 1); for every slot i the label is built and drawn
 * into the text object at ADCS_LABELS_A, then the slot's sprite entry is pushed to the array at ADCS_LABEL_ARRAY. */
static void h121_g5_slot_row(CPUState* ctx, u32 self, u32 base) {
    for (u32 i = 0; i < 4; i++) {
        const u32 off = i * 8;
        ctx->gpr[29] = i;                       /* slot index (r29) */
        ctx->gpr[30] = off;                     /* byte offset of this slot's record (r30) */
        if (g_u32(ctx, self + ADCS_LABELS_A) != 0) {
            const u32 label = guest_call(ctx, PSO3_TAdChrSelASlotGC_BuildSlotLabel, self, i, i, base + off);   /* BuildSlotLabel */
            guest_call(ctx, PSO3_Font_MeasureAndDrawText, g_u32(ctx, self + ADCS_LABELS_A), label);               /* Font_MeasureAndDrawText */
        }
        if (guest_call(ctx, PSO3_TAdChrSelASlotGC_IsSlotCharValid, self, i)) {                                   /* IsSlotCharValid */
            const u32 array = g_u32(ctx, self + ADCS_LABEL_ARRAY);
            ctx->gpr[3] = array;
            if (array != 0) guest_call(ctx, PSO3_Array_Push2F, array, base + off);            /* Array_Push2F */
        }
    }
}

/* Mode 1/2: lay out the three label records of the second row (text object at ADCS_LABELS_B). */
static void h121_g5_extra_row(CPUState* ctx, u32 self, u32 base) {
    for (u32 j = 0; j < 3; j++) {
        ctx->gpr[28] = j;
        ctx->gpr[30] = j * 8;
        if (g_u32(ctx, self + ADCS_LABELS_B) != 0) {
            const u32 label = guest_call(ctx, PSO3_TAdChrSelASlotGC_BuildSlotLabel, self, j, j + 4, base + j * 8);
            guest_call(ctx, PSO3_Font_MeasureAndDrawText, g_u32(ctx, self + ADCS_LABELS_B), label);
        }
    }
}

/* Allocates a 0x18-byte Vec3Grid (2 columns, f1/f2/f3 from the constant pool) the way the shark model loader does. */
static u32 h121_g5_new_grid(CPUState* ctx) {
    u32 grid = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x18);                                    /* SysAlloc */
    if (grid != 0) {
        ctx->fpr[1] = ctx->ps1[1] = g_f32(ctx, SHARK_GRID_F1);
        ctx->fpr[2] = ctx->ps1[2] = g_f32(ctx, SHARK_GRID_F2);
        ctx->fpr[3] = ctx->ps1[3] = g_f32(ctx, SHARK_GRID_F3);
        grid = guest_call(ctx, PSO3_Vec3Grid_Alloc, grid, 2);                                  /* Vec3Grid_Alloc */
    }
    return grid;
}

/** 80059CBC PSO3_TObjWaitEntryHairMoveSim_ApplyHairTable (62 instructions). Walks the 16-byte hair-movement table at
 *  0x8043D0E8 (entries until a negative first byte or one above the owner's byte at +0x88D); for the entries whose key
 *  equals that byte it picks a hair object from the owner (+0x8B0 / +0x8AC / +0x8B4, chosen by the owner's selector halves
 *  +0x89C / +0x89A) and creates the bone-rotation player (entry+4) or the rope player (entry+8). r3 = self (this). */
void port_TObjWaitEntryHairMoveSim_ApplyHairTable(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 entry = HAIR_TABLE;                                     /* lis -0x7fbc; addi -0x2f18 */
    u32 hair = old29;
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = entry;
    for (;;) {
        const u32 key = g_u8(ctx, entry);
        ctx->gpr[4] = key;
        if ((s8)key < 0) break;
        const u32 owner = g_u32(ctx, self + HAIRSIM_OWNER);               /* r6 */
        const u32 limit = g_u8(ctx, owner + HAIROWNER_LIMIT);              /* r5 */
        ctx->gpr[6] = owner;
        ctx->gpr[5] = limit;
        ctx->gpr[3] = (u32)(s32)(s8)key;
        if (!((s8)key <= (s8)limit)) break;
        ctx->gpr[3] = (u32)(s32)(s8)limit;
        if ((s8)limit == (s8)key) {
            int found = 1;
            s32 sel = g_s16(ctx, owner + HAIROWNER_SEL_9C);
            ctx->gpr[3] = (u32)sel;
            if (sel == (s32)(s8)g_u8(ctx, entry + HAIRTAB_SEL_1)) hair = g_u32(ctx, owner + HAIROWNER_HAIR_B0);
            else if (sel == (s32)(s8)g_u8(ctx, entry + HAIRTAB_SEL_2)) hair = g_u32(ctx, owner + HAIROWNER_HAIR_AC);
            else {
                sel = g_s16(ctx, owner + HAIROWNER_SEL_9A);
                ctx->gpr[3] = (u32)sel;
                if (sel == (s32)(s8)g_u8(ctx, entry + HAIRTAB_SEL_3)) hair = g_u32(ctx, owner + HAIROWNER_HAIR_B4);
                else found = 0;
            }
            if (found) {
                ctx->gpr[29] = hair;
                guest_call(ctx, PSO3_TObjWaitEntryHairMoveSim_EmptyStub, hair);              /* EmptyStub */
                const u32 rot = g_u32(ctx, entry + HAIRTAB_ROT);
                ctx->gpr[5] = rot;
                if (rot != 0) {
                    guest_call(ctx, PSO3_TObjEZBoneRotPlayer_Create, g_u32(ctx, self + HAIRSIM_OWNER), hair, rot);  /* EZBoneRotPlayer_Create */
                } else {
                    const u32 rope = g_u32(ctx, entry + HAIRTAB_ROPE);
                    ctx->gpr[4] = rope;
                    if (rope != 0)
                        guest_call(ctx, PSO3_TObjHMS_EZRope_Player_Create, g_u32(ctx, self + HAIRSIM_OWNER), rope, g_u32(ctx, entry + HAIRTAB_ROPE_ARG));  /* EZRope_Player_Create */
                }
            }
        }
        entry += HAIRTAB_STRIDE;
        ctx->gpr[31] = entry;
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8005A480 PSO3_TObjEZBoneRotBase_Reset (16 instructions). Clears the node counter (+0x88), points the read cursor
 *  (+0x8C) at the first record of the table at (+0x20)+0x10 and the write cursor (+0x90) at self+0x24, then flattens
 *  the node tree at +0x1C (ItemNode_Flatten). */
void port_TObjEZBoneRotBase_Reset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w32(ctx, self + BONEROT_NODE_COUNT, 0);
    g_w32(ctx, self + BONEROT_READ_CURSOR, g_u32(ctx, g_u32(ctx, self + BONEROT_TABLE) + BONEROT_REC_FIRST));
    g_w32(ctx, self + BONEROT_WRITE_CURSOR, self + BONEROT_WRITE_AREA);
    ctx->gpr[4] = g_u32(ctx, self + BONEROT_NODES);
    guest_call(ctx, PSO3_ItemNode_Flatten, self, ctx->gpr[4]);
    port_frame_leave(ctx, 0x10);
}

/** 8005A518 PSO3_TObjEZBoneRotBase_Ctor (34 instructions). Constructs the bone-rotation object: base TObject ctor, vtable, stores the two
 *  arguments (+0x1C, +0x20), walks the bone list of arg6 up to its first negative entry, resets the object, clears +0x84 and sets +0x94 from
 *  the float pool. Returns self. */
void port_TObjEZBoneRotBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);                        /* PSO3_TObject_Ctor(self, parent) */
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjEZBoneRotBase);   /* vtable */
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TOBJEZBONEROTBASE));
    g_w32(ctx, self + BONEROT_NODES, arg5);
    g_w32(ctx, self + BONEROT_TABLE, arg6);
    u32 entry = g_u32(ctx, g_u32(ctx, self + BONEROT_TABLE) + BONEROT_REC_FIRST);          /* walk the list to the first negative word */
    while ((s32)g_u32(ctx, entry) >= 0) entry += BONEROT_REC_STRIDE;
    ctx->gpr[4] = entry;
    guest_call(ctx, PSO3_TObjEZBoneRotBase_Reset, self);                              /* PSO3_TObjEZBoneRotBase_Reset(self) */
    ctx->gpr[0] = 0;
    set_fpr(ctx, 0, g_f32(ctx, BONEROT_F_ZERO));   /* f32 0.0 */
    g_w32(ctx, self + BONEROT_FIELD_84, 0);
    ctx->gpr[3] = self;
    write_f32(ctx, self + BONEROT_FIELD_94, ctx->fpr[0]);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801AD328 PSO3_TAdChrSelASlotGC_PopulateSlots (154 instructions). Character-select slot window: if the
 * layout mode (+0x20) is valid it positions the slot sprites, draws the slot labels for the mode
 * (0: four slots, 1: four slots + three extra, 2: three extra) and sets state +0x24 = 14. r3 = window. */
void port_TAdChrSelASlotGC_PopulateSlots(CPUState* ctx) {
    /* r3 = window; r28..r31 are saved and restored like the original's prologue/epilogue */
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    /* the original asks AlwaysTrue(self, mode) first; only then does it lay anything out */
    if (guest_call(ctx, PSO3_TAdChrSelASlotGC_AlwaysTrue, self, g_u32(ctx, self + ADCS_MODE))) {                  /* AlwaysTrue */
        const s32 mode = g_s32(ctx, self + ADCS_MODE);
        /* per mode: place the sprite entries, draw the label rows, then mark the screen populated */
        if (mode == 0) {
            const u32 sprites = g_u32(ctx, self + ADCS_SPRITES);
            ctx->gpr[3] = sprites;
            if (sprites != 0) guest_call(ctx, PSO3_Vec2_Copy_Thunk11, sprites, 0, ADCS_SPRITE_POS_A /* lis -0x7fbf; addi 0x26b0 */);
            h121_g5_slot_row(ctx, self, ADCS_POS_ROW_A /* lis -0x7fbf; addi 0x2690 */);
            g_w32(ctx, self + ADCS_STATE, ADCS_ST_POPULATED);
        } else if (mode == 1) {
            u32 sprites = g_u32(ctx, self + ADCS_SPRITES);
            ctx->gpr[3] = sprites;
            if (sprites != 0) {
                guest_call(ctx, PSO3_Vec2_Copy_Thunk11, sprites, 0, ADCS_SPRITE_POS_B0 /* lis -0x7fbf; addi 0x26f8 */);
                guest_call(ctx, PSO3_Vec2_Copy_Thunk11, g_u32(ctx, self + ADCS_SPRITES), 1, ADCS_SPRITE_POS_B1 /* lis -0x7fbf; addi 0x2700 */);
            }
            h121_g5_slot_row(ctx, self, ADCS_POS_ROW_B /* lis -0x7fbf; addi 0x26c0 */);
            ctx->gpr[3] = 0x80410000u;                                                   /* lis r3, -0x7fbf */
            h121_g5_extra_row(ctx, self, ADCS_POS_EXTRA /* lis -0x7fbf; addi 0x26e0 */);
            g_w32(ctx, self + ADCS_STATE, ADCS_ST_POPULATED);
        } else if (mode == 2) {
            const u32 sprites = g_u32(ctx, self + ADCS_SPRITES);
            ctx->gpr[3] = sprites;
            if (sprites != 0) guest_call(ctx, PSO3_Vec2_Copy_Thunk11, sprites, 1, ADCS_SPRITE_POS_B0 /* lis -0x7fbf; addi 0x26f8 */);
            ctx->gpr[3] = 0x80410000u;                                                   /* lis r3, -0x7fbf */
            h121_g5_extra_row(ctx, self, ADCS_POS_ROW_B /* lis -0x7fbf; addi 0x26c0 */);
            g_w32(ctx, self + ADCS_STATE, ADCS_ST_POPULATED);
        } else {
            g_w32(ctx, self + ADCS_STATE, ADCS_ST_POPULATED);                                                /* invalid mode: just the state */
        }
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801AD590 PSO3_TAdChrSelASlotGC_PushSlotPositions (102 instructions). Once the loader state is >= 12, pushes the slot
 *  position pairs (history vec2 tables at 0x80412690 / 0x804126C0 / 0x804126E0) into the two slot objects (+0x34, +0x38)
 *  according to the mode at +0x20 (0, 1 or 2), then sets the state at +0x24 to 13. */
void port_TAdChrSelASlotGC_PushSlotPositions(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 state = (s32)guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCS_LOADER));   /* Loader_GetState */
    /* only once the loader has reached state 12 are the slot objects ready to take positions */
    if (state >= 0xC) {
        const s32 mode = (s32)g_u32(ctx, self + ADCS_MODE);
        const u32 tabA = ADCS_POS_ROW_A;                            /* lis -0x7fbf; addi 0x2690 */
        const u32 tabB = ADCS_POS_ROW_B;                            /* lis -0x7fbf; addi 0x26c0 */
        const u32 tabC = ADCS_POS_EXTRA;                            /* lis -0x7fbf; addi 0x26e0 */
        if (mode == 0) {
            ctx->gpr[3] = g_u32(ctx, self + ADCS_TABLE_A);
            if (ctx->gpr[3] != 0) {
                for (u32 i = 0; i < 4; i++)
                    guest_call(ctx, PSO3_TAdChrSel_PushVec2History, g_u32(ctx, self + ADCS_TABLE_A), tabA + 8 * i);
            }
        } else if (mode == 1) {
            ctx->gpr[3] = g_u32(ctx, self + ADCS_TABLE_A);
            if (ctx->gpr[3] != 0) {
                for (u32 i = 0; i < 4; i++)
                    guest_call(ctx, PSO3_TAdChrSel_PushVec2History, g_u32(ctx, self + ADCS_TABLE_A), tabB + 8 * i);
            }
            ctx->gpr[3] = g_u32(ctx, self + ADCS_TABLE_B);
            if (ctx->gpr[3] != 0) {
                for (u32 i = 0; i < 3; i++)
                    guest_call(ctx, PSO3_TAdChrSel_PushVec2History, g_u32(ctx, self + ADCS_TABLE_B), tabC + 8 * i);
            }
        } else if (mode == 2) {
            ctx->gpr[3] = g_u32(ctx, self + ADCS_TABLE_B);
            if (ctx->gpr[3] != 0) {
                for (u32 i = 0; i < 3; i++)
                    guest_call(ctx, PSO3_TAdChrSel_PushVec2History, g_u32(ctx, self + ADCS_TABLE_B), tabB + 8 * i);
            }
        }
        g_w32(ctx, self + ADCS_STATE, ADCS_ST_POSITIONS_PUSHED);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TAdChrSelASlotGC fields (named in readability round 3). */
enum {
    SLOT_FRAME = 0x1C,   /* s32 frames in the current state */
};

/** 801ADC80 PSO3_TAdChrSelASlotGC_StateEnter (169 instructions). Leaves a state of the character-select slot screen: closes the ten
 *  windows at +0x58..+0x7C, clears the slot tables of the state in +0x20 (0, 1 or 2), clears the three entries of the object at +0x2C, then
 *  either closes the message window at +0x54 and sets +0x24 = 2 (loader state > 0) or creates the message window when +0x1C > 10. */
void port_TAdChrSelASlotGC_StateEnter(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    for (u32 off = ADCS_WINDOW_FIRST; off <= ADCS_WINDOW_LAST; off += 4) {                    /* ten window pointers */
        const u32 win = g_u32(ctx, self + off);
        ctx->gpr[3] = win;
        if (win) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + off, 0);
        }
    }
    /* reset the slot tables / label objects that belong to the current mode */
    const s32 state = g_s32(ctx, self + ADCS_MODE);
    u32 p;
    if (state == 0) {
        if ((p = g_u32(ctx, self + ADCS_TABLE_A)) != 0) guest_call(ctx, PSO3_TAdChrSel_ResetSlotTable, p);
        if ((p = g_u32(ctx, self + ADCS_LABELS_A)) != 0) guest_call(ctx, PSO3_TAdChrSel_ClearSlots43C, p);
        if ((p = g_u32(ctx, self + ADCS_LABEL_ARRAY)) != 0) guest_call(ctx, PSO3_Array_Clear1a8, p);
    } else if (state == 1) {
        if ((p = g_u32(ctx, self + ADCS_TABLE_A)) != 0) guest_call(ctx, PSO3_TAdChrSel_ResetSlotTable, p);
        if ((p = g_u32(ctx, self + ADCS_TABLE_B)) != 0) guest_call(ctx, PSO3_TAdChrSel_ResetSlotTable, p);
        if ((p = g_u32(ctx, self + ADCS_LABELS_A)) != 0) guest_call(ctx, PSO3_TAdChrSel_ClearSlots43C, p);
        if ((p = g_u32(ctx, self + ADCS_LABELS_B)) != 0) guest_call(ctx, PSO3_TAdChrSel_ClearSlots43C, p);
        if ((p = g_u32(ctx, self + ADCS_LABEL_ARRAY)) != 0) guest_call(ctx, PSO3_Array_Clear1a8, p);
        ctx->gpr[3] = p = g_u32(ctx, self + ADCS_UIOBJ_4C);
        if (p) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, p);
            g_w32(ctx, self + ADCS_UIOBJ_4C, 0);
        }
        ctx->gpr[3] = p = g_u32(ctx, self + ADCS_UIOBJ_50);
        if (p) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, p);
            g_w32(ctx, self + ADCS_UIOBJ_50, 0);
        }
    } else if (state == 2) {
        if ((p = g_u32(ctx, self + ADCS_TABLE_B)) != 0) guest_call(ctx, PSO3_TAdChrSel_ResetSlotTable, p);
        if ((p = g_u32(ctx, self + ADCS_LABELS_B)) != 0) guest_call(ctx, PSO3_TAdChrSel_ClearSlots43C, p);
    }
    p = g_u32(ctx, self + ADCS_SPRITES);
    if (p) {
        guest_call(ctx, PSO3_Object_Clear118, p, 0);                          /* PSO3_Object_Clear118(obj, index) */
        guest_call(ctx, PSO3_Object_Clear118, g_u32(ctx, self + ADCS_SPRITES), 1);
        guest_call(ctx, PSO3_Object_Clear118, g_u32(ctx, self + ADCS_SPRITES), 2);
    }
    /* loader busy: close the message window and leave; otherwise (re)create the message window */
    const s32 loader = (s32)guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCS_LOADER));   /* Loader_GetState */
    if (loader > 0) {
        p = g_u32(ctx, self + ADCS_MSG_WINDOW);
        ctx->gpr[3] = p;
        if (p) {
            guest_call(ctx, PSO3_Window_Close, p);
            g_w32(ctx, self + ADCS_MSG_WINDOW, 0);
        }
        g_w32(ctx, self + ADCS_STATE, ADCS_ST_LEFT);
    } else if (g_s32(ctx, self + SLOT_FRAME) > 10 && g_u32(ctx, self + ADCS_MSG_WINDOW) == 0) {
        const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 0);    /* CreateMessageWindow(self, 0, 0) */
        g_w32(ctx, self + ADCS_MSG_WINDOW, win);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801ADF24 PSO3_TAdChrSelASlotGC_StateReset (177 instructions). Re-initialises the slot's clip object, deletes the UI objects at +0x48..+0x50, closes the windows at +0x54..+0x7C (zeroing each pointer), clears the slot tables chosen by the mode word at +0x20, resets the clip object's vec2 for modes 0..2 and sets +0x24 to 1. */
void port_TAdChrSelASlotGC_StateReset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;

    h121_g3_call_if(ctx, self, ADCS_SPRITES, PSO3_Ae_InitFiveClips);
    h121_g3_clear(ctx, self, ADCS_UIOBJ_48, PSO3_UIObject_MarkForDelete_80017B74);
    h121_g3_clear(ctx, self, ADCS_UIOBJ_4C, PSO3_UIObject_MarkForDelete_80017B74);
    h121_g3_clear(ctx, self, ADCS_UIOBJ_50, PSO3_UIObject_MarkForDelete_80017B74);
    for (u32 off = ADCS_MSG_WINDOW; off <= ADCS_WINDOW_LAST; off += 4)
        h121_g3_clear(ctx, self, off, PSO3_Window_Close);

    /* first switch on the mode word: which slot tables to reset */
    const s32 mode = (s32)g_u32(ctx, self + ADCS_MODE);
    if (mode == 0) {
        h121_g3_call_if(ctx, self, ADCS_TABLE_A, PSO3_TAdChrSel_ResetSlotTable);
        h121_g3_call_if(ctx, self, ADCS_LABELS_A, PSO3_TAdChrSel_ClearSlots43C);
    } else if (mode == 1) {
        h121_g3_call_if(ctx, self, ADCS_TABLE_A, PSO3_TAdChrSel_ResetSlotTable);
        h121_g3_call_if(ctx, self, ADCS_TABLE_B, PSO3_TAdChrSel_ResetSlotTable);
        h121_g3_call_if(ctx, self, ADCS_LABELS_A, PSO3_TAdChrSel_ClearSlots43C);
        h121_g3_call_if(ctx, self, ADCS_LABELS_B, PSO3_TAdChrSel_ClearSlots43C);
    } else if (mode == 2) {
        h121_g3_call_if(ctx, self, ADCS_TABLE_B, PSO3_TAdChrSel_ResetSlotTable);
        h121_g3_call_if(ctx, self, ADCS_LABELS_B, PSO3_TAdChrSel_ClearSlots43C);
    }

    /* second switch (the mode word is read again): reset the clip object's vec2 */
    const s32 mode2 = (s32)g_u32(ctx, self + ADCS_MODE);
    if (mode2 == 0 || mode2 == 1) h121_g3_vec2(ctx, self, ADCS_CLIP_VEC_A /* lis -0x7fbf; addi 0x26b8 */);
    else if (mode2 == 2) h121_g3_vec2(ctx, self, ADCS_CLIP_VEC_B /* lis -0x7fbf; addi 0x2708 */);

    g_w32(ctx, self + ADCS_STATE, ADCS_ST_RESET);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* ---- round 2 pass 3 names (raw offsets named; session / table names as in mem.c, tec_zonde_eff.c, nkrest.c) ---- */
enum {
    VEC2ALT_WORD_198 = 0x198, VEC2ALT_WORD_19C = 0x19C, VEC2ALT_WORD_1A0 = 0x1A0, VEC2ALT_WORD_1A4 = 0x1A4,   /* words copied from src +0x18..+0x20, then 1 */
    VEC2ALT_SRC_WORD_18 = 0x18, VEC2ALT_SRC_WORD_1C = 0x1C, VEC2ALT_SRC_WORD_20 = 0x20,
    VEC2ALT_COLORS = 0x11C,      /* u32[8]: the colour word of src +0x14, once per record */
    VEC2ALT_BUF_E0 = 0xE0,
    SESSION_MIN_CAP = 0x50,      /* s16 min(die1, SESSION_CAP) (H118G2_PL_MIN_CAP in mem.c) */
    SESSION_CAP = 0x52,          /* s16 limit for the cap above */
    SESSION_ROLL1 = 0x58, SESSION_ROLL2 = 0x59,   /* s8 raw dice (H118G2_PL_ROLL1 / ROLL2 in mem.c) */
    SESSION_BYTE_5A = 0x5A, SESSION_BYTE_5B = 0x5B, SESSION_BYTE_5C = 0x5C,
    SESSION_WORD_42 = 0x42,
    SESSION_CHAR_CARD_RESOLVED = 0x5E,   /* s16 effective card id of the character card */
    SESSION_CHAR_CARD = 0x60,    /* s16 character card id (the deck's signed half at +0x10c) */
    SESSION_TABLE_88 = 0x88,     /* s16[16], filled with -1 */
    SESSION_FLAG_CE = 0xCE,      /* s8: set when the setup row's byte (row + 0x52) is not 3 */
    SESSION_CARD_STATE = 0xD0, SESSION_CARD_REFS = 0x1D0,   /* sub-objects reset by LiveCard_Create */
    SETUP_ROW_FIRST = 0x290, SETUP_ROW_STRIDE = 0x58,   /* battle setup block: one row per player */
    SETUP_ROW_TEAM = 0x10, SETUP_ROW_DECK = 0x14, SETUP_ROW_KIND = 0x2E2,   /* SETUP_ROW_KIND is relative to the row index * 0x58 (row +0x52) */
    BATTLE_SETUP_DDC = 0xDDC,
    BATTLE_CURRENT_TEAM = 0x44,  /* battle object: team index compared with the slot session team (Session_GetTeamIndex) */
    ASSIST_STATE = 0x74, ASSIST_CARD_TABLE = 0x84, ASSIST_SETUP_ROW = 0x94, ASSIST_MIRROR_A = 0xA4, ASSIST_MIRROR_B = 0xB4,   /* assist list: u32[4] per array, one per player */
    TWINDOW_FLAGS = 0x1C,        /* TWindow: flag word (bit 2 = open) */
    TWINDOW_FLAGS74 = 0x74,      /* TWindow / widget: halfword of flag bits (same as nkrest.c) */
    OWNEDTASK_VTABLE = 8, OWNEDTASK_FIELD_14 = 0x14, OWNEDTASK_FIELD_18 = 0x18,
    PAGED_FIELD_1C = 0x1C,
    PAGED_DATA_SIZE = 0xDC, PAGED_SCREEN_SIZE = 0x108, PAGED_MENUSEQ_SIZE = 0x6C, PAGED_OBJ20_SIZE = 0x4C,
    CARDMAP_ARRAY = 0x88, CARDMAP_GLOBAL_SIZE = 0x660,
    CARDMAP_FIELD_1C = 0x1C, CARDMAP_FIELD_20 = 0x20, CARDMAP_FIELD_28 = 0x28, CARDMAP_FIELD_2C = 0x2C, CARDMAP_FIELD_30 = 0x30,
    CARDMAP_FIELD_34 = 0x34, CARDMAP_F_38 = 0x38, CARDMAP_F_3C = 0x3C, CARDMAP_FIELD_40 = 0x40, CARDMAP_FIELD_44 = 0x44,
    CARDMAP_FIELD_48 = 0x48, CARDMAP_FIELD_4C = 0x4C, CARDMAP_FIELD_50 = 0x50, CARDMAP_FIELD_54 = 0x54,
    NEWOBJ_BUFFER = 0x1C, NEWOBJ_FIELD_20 = 0x20, NEWOBJ_ARG = 0x24, NEWOBJ_BUFFER_SIZE = 0x400,
    SHARK_MODEL_SIZE = 0x444,    /* bytes of a TBinModel */
    SHARK_NAME_SHARED = 0x1EC, SHARK_NAME_VARIANTS = 0x18C,   /* in SHARK_NAMES */
    SHARK_BIND_ENTRIES = 0xDC, SHARK_BIND_PASS0 = 0x34, SHARK_BIND_PASS1 = 0x44,
    SHARK_TAB_MODELS = 0x30, SHARK_TAB_GRID1 = 0x18,   /* in SHARK_TABLES (grid table 0 is at +0) */
    SHARK_MODEL_FIELD_430 = 0x430, SHARK_MODEL_BIND_TABLE = 0x434,
    TABLEHOST_DATA = 0x30,       /* the entry data starts at header +0x30 + header[0] */
};
#define CARDMAP_FIRST_INSTANCE G_CARDMAP_FIRST_INSTANCE
#define CARDMAP_F_DEFAULT      (GUEST_R2 - 0x374Cu)

/** 801B8714 PSO3_Vec2_GetCopyAlt (66 instructions). Copies a 0x24-byte description (index, two Vec2, three words, 1) into self and builds
 *  eight 0x20-byte records of four scaled table floats each (table 0x80413418, 8 bytes per index in +0x144), plus eight words copied from src+0x14. */
void port_Vec2_GetCopyAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    g_w32(ctx, self + VEC2ALT_INDEX, g_u32(ctx, src));
    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, self + VEC2ALT_VEC_A, src + VEC2ALT_SRC_VEC_A);
    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, self + VEC2ALT_VEC_B, src + VEC2ALT_SRC_VEC_B);
    g_w32(ctx, self + VEC2ALT_WORD_198, g_u32(ctx, src + VEC2ALT_SRC_WORD_18));
    const u32 table = VEC2ALT_TABLE;                                   /* lis -0x7fbf; addi 0x3418 */
    const float f2 = g_f32(ctx, VEC2ALT_F_SCALE);   /* f32 0.00390625 = 1/256 */
    const float f1 = g_f32(ctx, VEC2ALT_F_SIZE);   /* f32 20.0 */
    g_w32(ctx, self + VEC2ALT_WORD_19C, g_u32(ctx, src + VEC2ALT_SRC_WORD_1C));
    g_w32(ctx, self + VEC2ALT_WORD_1A0, g_u32(ctx, src + VEC2ALT_SRC_WORD_20));
    g_w32(ctx, self + VEC2ALT_WORD_1A4, 1);
    float f0 = 0;
    for (u32 i = 0; i < 8; i++) {
        const u32 rec = self + i * VEC2ALT_REC_STRIDE;
        u32 entry = table + (g_u32(ctx, self + VEC2ALT_INDEX) << 3);
        f0 = g_f32(ctx, entry);
        f0 = (float)(f0 * f2);
        write_f32(ctx, rec + VEC2ALT_REC_U0, f0);
        entry = table + (g_u32(ctx, self + VEC2ALT_INDEX) << 3);
        f0 = g_f32(ctx, entry + 4);
        f0 = (float)(f0 * f2);
        write_f32(ctx, rec + VEC2ALT_REC_V0, f0);
        entry = table + (g_u32(ctx, self + VEC2ALT_INDEX) << 3);
        f0 = g_f32(ctx, entry);
        f0 = (float)(f1 + f0);
        f0 = (float)(f0 * f2);
        write_f32(ctx, rec + VEC2ALT_REC_U1, f0);
        entry = table + (g_u32(ctx, self + VEC2ALT_INDEX) << 3);
        f0 = g_f32(ctx, entry + 4);
        f0 = (float)(f1 + f0);
        f0 = (float)(f0 * f2);
        write_f32(ctx, rec + VEC2ALT_REC_V1, f0);
        g_w32(ctx, self + VEC2ALT_COLORS + i * 4, g_u32(ctx, src + VEC2ALT_SRC_COLOR));
    }
    set_fpr(ctx, 0, f0);
    set_fpr(ctx, 1, f1);
    set_fpr(ctx, 2, f2);
    ctx->gpr[3] = 32;
    ctx->gpr[4] = 0x100;
    ctx->gpr[5] = g_u32(ctx, src + VEC2ALT_SRC_COLOR);
    ctx->gpr[6] = table;
    ctx->gpr[7] = self + VEC2ALT_BUF_E0;
    ctx->gpr[0] = 0x138;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801D8EFC PSO3_TCountdownCallback_Update (27 instructions). While a child (+0x20) exists: counts the delay (+0x1C) down
 *  and when it reaches zero spawns the draw-line control (TAdDrawLineCtrl_Spawn_Thunk), then updates the children. */
void port_TCountdownCallback_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + COUNTDOWN_CHILD) != 0) {
        const u32 delay = g_u32(ctx, self + COUNTDOWN_DELAY);
        ctx->gpr[3] = delay;
        if (delay != 0) {
            g_w32(ctx, self + COUNTDOWN_DELAY, delay - 1);
            if (g_u32(ctx, self + COUNTDOWN_DELAY) == 0) {
                ctx->gpr[3] = g_u32(ctx, self + COUNTDOWN_CHILD);
                if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TAdDrawLineCtrl_Spawn_Thunk, ctx->gpr[3]);
            }
        }
        guest_call(ctx, PSO3_TObject_UpdateChildren_Thunk, g_u32(ctx, self + COUNTDOWN_CHILD));   /* UpdateChildren_Thunk */
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801D9044 PSO3_TObject_UpdateChildren_Thunk (11 instructions). Runs PSO3_TObject_UpdateChildren on the object at +0x28 when there is one. */
void port_TObject_UpdateChildren_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 child = g_u32(ctx, self + UPDCHILD_OBJECT);
    ctx->gpr[3] = child;
    if (child) guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, child);
    port_frame_leave(ctx, 0x10);
}

/** 801D97D4 PSO3_Vt8046ca58_Ctor (21 instructions). Runs the base init, installs the vtable 0x8046CA58 and calls its slot at +0x10 with (self, 0); returns self. */
void port_Vt8046ca58_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vt8046ca40_Init, self);
    g_w32(ctx, self, VT8046CA58_VTABLE /* lis -0x7fb9; addi -0x35a8 */);
    const u32 vtable = g_u32(ctx, self);
    const u32 method = g_u32(ctx, vtable + 0x10);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F0028 PSO3_ByteSwap16At2_Thunk38 (8 instructions). Tail-style thunk: byte-swaps the u16 at self+2 (PSO3_ByteSwap16AtPlus2). */
void port_ByteSwap16At2_Thunk38(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* byte-swap the u16 at self+2 (the call is the whole function) */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    port_frame_leave(ctx, 0x10);
}

/** 80201298 PSO3_TCFigureLappy_ProjectBoardPosToScreen (58 instructions). r3 = figure, r4/r5/r6 = out vectors.
 * When the figure is in mode 4 with a board (+0x538): rotates the fixed point (0x80417B5C) about Y by the
 * angle at +0x54c, projects it to screen (r4 = screen position copy, r6 = copy) and zeroes the vector in r5;
 * returns 1. Otherwise forwards to the creature base class. */
void port_TCFigureLappy_ProjectBoardPosToScreen(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out4 = ctx->gpr[4], out5 = ctx->gpr[5], out6 = ctx->gpr[6];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[28] = self; ctx->gpr[29] = out4; ctx->gpr[30] = out5; ctx->gpr[31] = out6;
    if (g_u32(ctx, self + LAPPY_BOARD) != 0 && g_s16(ctx, self + LAPPY_MODE) == 4) {
        const u32 point = LAPPY_BOARD_POINT;                                                   /* lis -0x7fbf; addi 0x7b5c */
        g_w32(ctx, sp + LAPPY_STK_POINT, g_u32(ctx, point));
        g_w32(ctx, sp + LAPPY_STK_POINT + 4, g_u32(ctx, point + 4));
        g_w32(ctx, sp + LAPPY_STK_POINT + 8, g_u32(ctx, point + 8));
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                                    /* Nj_PushMatrix */
        guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);                                                 /* Nj_UnitMatrix */
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + LAPPY_BOARD_ANGLE));                       /* Nj_RotateY */
        guest_call(ctx, PSO3_Nj_CalcPointCur_80387F0C, sp + LAPPY_STK_POINT, sp + LAPPY_STK_ROTATED);                              /* Nj_CalcPointCur */
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                                    /* Nj_PopMatrix */
        guest_call(ctx, PSO3_Battle_ProjectToScreen, sp + LAPPY_STK_SCREEN, sp + LAPPY_STK_ROTATED, 0);                              /* Battle_ProjectToScreen */
        const u32 copy = guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, out6, sp + LAPPY_STK_SCREEN);                     /* Vec3_Copy(r6, screen) */
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, out4, copy);                                        /* Vec3_Copy(r4, r6) */
        g_w32(ctx, out5 + 8, 0);
        g_w32(ctx, out5 + 4, 0);
        g_w32(ctx, out5, 0);
        ctx->gpr[3] = 1;
    } else {
        guest_call(ctx, PSO3_TCFigureCreatureBase_ProjectBoardPosToScreen, self, out4, out5, out6);                            /* TCFigureCreatureBase_ProjectBoardPosToScreen */
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 80201610 PSO3_TCFigureLappy_DrawModel (22 instructions). Sets the texture list of the figure, pushes the matrix, scales by the 12-byte vector table entry [+0x550], draws the creature and pops the matrix. */
void port_TCFigureLappy_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + LAPPY_TEXLIST));
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    const u32 index = g_u32(ctx, self + LAPPY_VARIANT);
    const u32 scale = LAPPY_SCALE_TABLE /* lis -0x7fb9; addi 0x105c */ + index * 0xCu;
    guest_call(ctx, PSO3_Nj_ScaleV_80388228, scale);
    guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionEnvMap, self);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8020174C PSO3_TCFigureLappy_MotionTick (70 instructions). r3 = figure. In state 9 it refreshes the
 * shared group-vertex shift when the global at -0x5bb4(r13) changed. In mode 4 with a board it fades the
 * colour alpha (vtable +0xd4 returns the colour; the alpha byte is converted to float, reduced by a
 * per-tick step, clamped at the floor constant, SetFlag0x10 when clamped) and writes colour = (alpha<<24)
 * | rgb into +0x164 and +0x168. */
void port_TCFigureLappy_MotionTick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const f64 oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    if (g_s32(ctx, self + LAPPY_VARIANT) == 9) {
        const u32 current = g_u32(ctx, LAPPY_TICK_SEEN);
        const u32 target = g_u32(ctx, G_GAME_FIGURE_TICK);
        ctx->gpr[3] = target;
        if (current != target) {
            g_w32(ctx, LAPPY_TICK_SEEN, target);
            guest_call(ctx, PSO3_Ui2D_ShiftGroupVertices, g_u32(ctx, LAPPY_GROUP_VERTS), 0xC, 0, 1);       /* Ui2D_ShiftGroupVertices */
        }
    }
    if (g_u32(ctx, self + LAPPY_BOARD) != 0 && g_s16(ctx, self + LAPPY_MODE) == 4) {
        u32 method = g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + LAPPY_VT_COLOR);
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 color = guest_call(ctx, method, self);                                /* vtable +0xd4: colour */
        set_fpr(ctx, 2, g_f32(ctx, LAPPY_F_255));              /* f32 255.0 */
        set_fpr(ctx, 1, g_f32(ctx, LAPPY_F_2));                /* f32 2.0 */
        set_fpr(ctx, 0, g_f32(ctx, LAPPY_F_30));               /* f32 30.0 */
        set_fpr(ctx, 1, (float)(ctx->fpr[2] / ctx->fpr[1]));                              /* fdivs f1, f2, f1 */
        g_w32(ctx, sp + LAPPY_STK_CONV + 4, color >> 24);
        ctx->fpr[3] = ctx->ps1[3] = read_f64(ctx, LAPPY_INT_BIAS /* lis -0x7fbf; addi 0x7b68 */);
        g_w32(ctx, sp + LAPPY_STK_CONV, 0x43300000u);
        ctx->fpr[2] = ctx->ps1[2] = read_f64(ctx, sp + LAPPY_STK_CONV);
        set_fpr(ctx, 1, (float)(ctx->fpr[1] / ctx->fpr[0]));                              /* fdivs f1, f1, f0 */
        set_fpr(ctx, 0, g_f32(ctx, LAPPY_F_ALPHA_FLOOR));
        set_fpr(ctx, 31, (float)(ctx->fpr[2] - ctx->fpr[3]));                             /* fsubs f31, f2, f3 */
        set_fpr(ctx, 31, (float)(ctx->fpr[31] - ctx->fpr[1]));                            /* fsubs f31, f31, f1 */
        if (ctx->fpr[31] < ctx->fpr[0]) {                                               /* fcmpo + bge: !(f31 < f0) skips */
            set_fpr(ctx, 31, ctx->fpr[0]);
            guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);                                         /* UIObject_SetFlag0x10 */
        }
        method = g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + LAPPY_VT_COLOR);
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 rgb = guest_call(ctx, method, self);
        u64 bits;
        if (ppc_fctiw(ctx, ctx->fpr[31], true, &bits)) {                                /* fctiwz f0, f31 */
            union { u64 u; f64 d; } conv = { bits };
            ctx->fpr[0] = conv.d;
        }
        union { u64 u; f64 d; } stored;
        stored.d = ctx->fpr[0];
        g_w32(ctx, sp + LAPPY_STK_CONV, (u32)(stored.u >> 32));                                      /* stfd f0, 8(r1) */
        g_w32(ctx, sp + LAPPY_STK_CONV + 4, (u32)stored.u);
        const u32 value = (g_u32(ctx, sp + LAPPY_STK_CONV + 4) << 24) | (rgb & 0x00FFFFFFu);           /* slwi 24; rlwimi 8..31 */
        g_w32(ctx, self + LAPPY_COLOR_B, value);
        g_w32(ctx, self + LAPPY_COLOR_A, value);
    }
    {   /* psq_l f31: both lanes come back through single precision */
        union { f32 f; u32 u; } a = { (f32)oldf31 }, b = { (f32)oldp31 };
        if (!(a.u & 0x7F800000u) && (a.u & 0x7FFFFFu)) a.u = 0;
        if (!(b.u & 0x7F800000u) && (b.u & 0x7FFFFFu)) b.u = 0;
        ctx->fpr[31] = a.f; ctx->ps1[31] = b.f;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80206340 PSO3_TCFigureShark_LoadModels (143 instructions). r3 = shark figure. Loads (once) the shared
 * model at -0x45d0(r13) and the per-variant model (index +0x540), then creates the two Vec3Grid mappings of
 * the variant and binds them to the model with SetGlobal97834_Call3e5bc. Returns 1 when both models are
 * usable (bit 10 of their first word), else 0. */
void port_TCFigureShark_LoadModels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 names = SHARK_NAMES;      /* lis -0x7fb9; addi 0x22f8 */
    const u32 tables = SHARK_TABLES;     /* lis -0x7fb3; addi 0x6ab0 */
    ctx->gpr[29] = self; ctx->gpr[30] = names; ctx->gpr[31] = tables;

    if (g_u32(ctx, SHARK_SHARED_MODEL) == 0) {
        u32 r = guest_call(ctx, PSO3_SysAlloc_8002C654, SHARK_MODEL_SIZE);                                    /* SysAlloc */
        if (r != 0) r = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, r, 2, g_u32(ctx, G_SHARK_SHARED_MODEL_ARG_PTR), 0, 0, 0, names + SHARK_NAME_SHARED); /* TBinModel_LoadByName */
        g_w32(ctx, SHARK_SHARED_MODEL, r);
    }
    if (g_u32(ctx, tables + SHARK_TAB_MODELS + g_u32(ctx, self + SHARK_VARIANT) * 4) == 0) {
        u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, SHARK_MODEL_SIZE);                                /* SysAlloc */
        if (model != 0) {
            const u32 name = g_u32(ctx, names + SHARK_NAME_VARIANTS + g_u32(ctx, self + SHARK_VARIANT) * 4);
            model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 2, name, 0, 0, 0, 0);           /* TBinModel_LoadByName */
        }
        g_w32(ctx, tables + SHARK_TAB_MODELS + g_u32(ctx, self + SHARK_VARIANT) * 4, model);
    }
    u32 ok = 0;
    if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, SHARK_SHARED_MODEL))) {                     /* Word0_TestBit10(shared) */
        if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, tables + SHARK_TAB_MODELS + g_u32(ctx, self + SHARK_VARIANT) * 4))) {
            for (int pass = 0; pass < 2; pass++) {
                /* pass 0: grid table at +0x00, bind entry names+0xdc+0x34, args 0xa / 0xd
                 * pass 1: grid table at +0x18, bind entry names+0xdc+0x44, args 5 / 8 */
                const u32 gridTable = tables + (pass ? SHARK_TAB_GRID1 : 0);
                const u32 entryOff = names + SHARK_BIND_ENTRIES + (pass ? SHARK_BIND_PASS1 : SHARK_BIND_PASS0);
                if (g_u32(ctx, gridTable + g_u32(ctx, self + SHARK_VARIANT) * 4) == 0) {
                    const u32 grid = h121_g5_new_grid(ctx);
                    const u32 entry = g_u32(ctx, entryOff);
                    g_w32(ctx, gridTable + g_u32(ctx, self + SHARK_VARIANT) * 4, grid);
                    const u32 bindBase = g_u32(ctx, g_u32(ctx, SHARK_SHARED_MODEL) + SHARK_MODEL_BIND_TABLE) + entry * 8;
                    const u32 index = g_u32(ctx, self + SHARK_VARIANT);
                    const u32 variantModel = g_u32(ctx, tables + SHARK_TAB_MODELS + index * 4);
                    const u32 newGrid = g_u32(ctx, gridTable + index * 4);
                    const u32 a4 = g_u32(ctx, g_u32(ctx, variantModel + SHARK_MODEL_FIELD_430) + 8);
                    const u32 a5 = g_u32(ctx, bindBase + 4);
                    guest_call(ctx, PSO3_SetGlobal97834_Call3e5bc, newGrid, a4, a5, pass ? 5 : 0xA, pass ? 8 : 0xD); /* SetGlobal97834_Call3e5bc */
                }
            }
            ctx->gpr[3] = 1;
            ok = 1;
        }
    }
    if (!ok) ctx->gpr[3] = 0;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8022DE38 PSO3_ByteSwap16At2_Thunk39 (8 instructions). Byte-swaps the u16 at self+2 (PSO3_ByteSwap16AtPlus2). */
void port_ByteSwap16At2_Thunk39(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* byte-swap the u16 at self+2 (the call is the whole function) */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    port_frame_leave(ctx, 0x10);
}

enum { PKT_SHORT_10 = 0x10, PKT_SHORT_12 = 0x12, PKT_SHORT_14 = 0x14, PKT_SHORT_16 = 0x16, PKT_TAIL = 0x18 };   /* packet struct: u16 fields and the tail passed to the no-op stub */

/** 8022E9A4 PSO3_ByteSwap16At2And16Alt11 (21 instructions). Byte-swaps the 16-bit fields at +2, +0x10, +0x12, +0x14 and +0x16 of a packet struct, then calls a no-op stub with self+0x18. Returns self+0x18 (the stub leaves r3 alone). */
void port_ByteSwap16At2And16Alt11(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* swap the u16 at +2, then the four u16 fields at +0x10..+0x16 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);             /* ByteSwap16AtPlus2 */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + PKT_SHORT_10);      /* ByteSwap16InPlace */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + PKT_SHORT_12);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + PKT_SHORT_14);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + PKT_SHORT_16);
    /* no-op stub with the tail address; r3 stays self + 0x18 */
    guest_call(ctx, PSO3_Stub_Nop_Z, self + PKT_TAIL);      /* Stub_Nop_Z */
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    STK_ABILITY_VALUE = 8,       /* s32 ability value, in/out of ApplyMultiplierR */
};
#define ABILITY_UNITS_PER_COUNT 0xCu   /* divisor = 12 * count */
#define ABILITY_MAX 8                  /* the value is clamped to 0..8 */

/** 8023C894 PSO3_Ability_ApplyMultiplierAndPublish (60 instructions). Clears bit-field 0x50 of the nine linked objects, computes the ability value (table value / (12 * count)) through ApplyMultiplierR, clamps it to 0..8, stores it in the battle record and publishes the player state. */
void port_Ability_ApplyMultiplierAndPublish(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;

    /* clear bit-field 0x50 of the live card and the eight session objects */
    u32 p = g_u32(ctx, self + SESS_LIVECARD);
    ctx->gpr[3] = p;
    if (p) guest_call(ctx, PSO3_Object_Clear50Bits, p);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    for (u32 i = 0; i < 8; i++) {
        ctx->gpr[0] = ctx->gpr[31] + SESS_OBJECTS;
        p = g_u32(ctx, self + SESS_OBJECTS + 4 * i);
        ctx->gpr[3] = p;
        if (p) guest_call(ctx, PSO3_Object_Clear50Bits, p);
        ctx->gpr[30] = i + 1;
        ctx->gpr[31] = 4 * (i + 1);
    }

    /* ability value = table value / (12 * count) for the current player index */
    const u32 battle = g_u32(ctx, self + SESSION_SERVER);
    const u32 idx = guest_call(ctx, PSO3_Object_Get34D, battle);
    ctx->gpr[30] = idx;
    const u32 base = g_u32(ctx, self + SESSION_SERVER);
    const u32 value = guest_call(ctx, PSO3_Object_GetAt1b68, base, idx);
    const u32 byteoff = idx << 2;
    ctx->gpr[31] = byteoff;
    const u32 rec = g_u32(ctx, self + SESSION_SERVER) + byteoff;
    const s32 count = (s32)g_u32(ctx, rec + SERVER_TEAM_COUNT);
    g_w32(ctx, sp + STK_ABILITY_VALUE, (u32)port_div((s32)value, (s32)((u32)count * ABILITY_UNITS_PER_COUNT)));
    const u32 ability = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_RULES);
    /* let the ability object apply its multiplier to the value */
    guest_call(ctx, PSO3_Ability_ApplyMultiplierR_80244038, ability, idx, sp + STK_ABILITY_VALUE, 0);

    /* clamp to 0..8, store it in the player record and publish the state */
    s32 v = g_s32(ctx, sp + STK_ABILITY_VALUE);
    if (v < 0) v = 0;
    else if (v > ABILITY_MAX) v = ABILITY_MAX;
    g_w32(ctx, sp + STK_ABILITY_VALUE, (u32)v);
    const u32 field = g_u32(ctx, self + SESSION_SERVER) + byteoff;
    g_w32(ctx, field + SERVER_TEAM_LEVEL, (u32)v);
    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0, field, (u32)v);

    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023CBC0 PSO3_LiveCard_Create (135 instructions). Resets a live-card player record (card state, card refs, 0xFF-filled tables, small
 *  counters), deletes the old object at +0x1C and the eight objects at +0x20..+0x3C through their virtual deleting destructor, allocates and
 *  constructs a new PSO3_LiveCard (0x200 bytes) into +0x1C and refills the hand (tail: PSO3_Player_RefillHandAndPublish). */
void port_LiveCard_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_CardState_ResetAndZero, self + SESSION_CARD_STATE);
    guest_call(ctx, PSO3_CardRef_ResetAndZero, self + SESSION_CARD_REFS);
    guest_call(ctx, SDK_memset, self + PLAYER_LAST_CARD_TABLE, 0xFFFFFFFFu, 0x100);  /* memset(..., -1, n) */
    guest_call(ctx, SDK_memset, self + SESSION_MIRROR_A, 0xFFFFFFFFu, 0x900);
    guest_call(ctx, SDK_memset, self + SESSION_MIRROR_B, 0xFFFFFFFFu, 0x414);
    guest_call(ctx, SDK_memset, self + PLAYER_LAST_STATE, 0xFFFFFFFFu, 0x54);
    g_w16(ctx, self + SESSION_POOL_1, 0);
    g_w16(ctx, self + SESSION_POOL_2, 0);
    g_w16(ctx, self + SESSION_WORD_56, 0);
    g_w16(ctx, self + SESSION_WORD_54, 0);
    g_w16(ctx, self + SESSION_MIN_CAP, 0);
    g_w16(ctx, self + SESSION_CAP, 6);
    g_w32(ctx, self + SESSION_COUNTER_244, 0);
    for (u32 i = 0; i < 6; i++) g_w16(ctx, self + SESSION_HAND + i * 2, 0xFFFF);
    for (u32 i = 0; i < 8; i++) g_w16(ctx, self + SESSION_SLOT_CARDS + i * 2, 0xFFFF);
    g_w16(ctx, self + PLAYER_HANDLE_6E, 0xFFFF);
    g_w16(ctx, self + PLAYER_FIELD_70, 0xFFFF);
    for (u32 i = 0; i < 16; i++) g_w16(ctx, self + SESSION_TABLE_88 + i * 2, 0xFFFF);
    g_w32(ctx, self + SESSION_STATE_FLAGS, 0);
    g_w8(ctx, self + SESSION_TURN_TIMER, 0);
    g_w8(ctx, self + SESSION_SKIP_TURNS, 0);
    g_w8(ctx, self + SESSION_BYTE_5C, 0);
    g_w16(ctx, self + PLAYER_CONTROLLED, 0xFFFF);
    u32 obj = g_u32(ctx, self + SESS_LIVECARD);
    ctx->gpr[3] = obj;
    if (obj) {                                                       /* virtual deleting destructor (vtable +8), arg 1 */
        const u32 method = g_u32(ctx, g_u32(ctx, obj + TOBJ_VTABLE) + VT_DELETING_DTOR);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
        g_w32(ctx, self + SESS_LIVECARD, 0);
    }
    for (u32 i = 0; i < 8; i++) {
        ctx->gpr[27] = i;
        ctx->gpr[30] = i * 4;
        ctx->gpr[29] = 0;
        ctx->gpr[28] = i * 4 + 0x20;
        obj = g_u32(ctx, self + i * 4 + SESS_OBJECTS);
        ctx->gpr[3] = obj;
        if (obj) {
            const u32 method = g_u32(ctx, g_u32(ctx, obj + TOBJ_VTABLE) + VT_DELETING_DTOR);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, obj, 1);
            g_w32(ctx, self + i * 4 + SESS_OBJECTS, 0);
        }
    }
    g_w16(ctx, self + SESSION_WORD_42, 1);
    g_w8(ctx, self + SESSION_BYTE_5A, 2);
    g_w8(ctx, self + SESSION_BYTE_5B, 6);
    g_w8(ctx, self + SESSION_ROLL1, 0);
    g_w8(ctx, self + SESSION_ROLL2, 0);
    g_w32(ctx, self + SESSION_CARDS_LOST, 0);
    const u32 half = guest_call(ctx, PSO3_Object_GetSignedHalf14B, g_u32(ctx, self + SESS_DECK));
    ctx->gpr[27] = half;
    u32 live = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x200);
    if (live) {
        const u32 a5 = (u32)g_s16(ctx, self + SESSION_CHAR_CARD);
        const u32 a6 = (u32)g_s16(ctx, self + SESS_PLAYER);
        const u32 a7 = g_u32(ctx, self + SESSION_SERVER);
        live = guest_call(ctx, PSO3_LiveCard_Construct, live, half, a5, a6, a7);
    }
    g_w32(ctx, self + SESS_LIVECARD, live);
    g_w8(ctx, self + SESSION_FACING, 0);
    guest_call(ctx, PSO3_Player_RefillHandAndPublish, self);
    ctx->gpr[27] = old27;
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023CFD0 PSO3_PlayerSession_Ctor (203 instructions). Builds one player session of a card battle: r3 = self,
 *  r4 = player index (s16), r5 = battle server (+0x1ED4). Sets up the base object, the history arrays, registers the
 *  session in the server's player slot table (+0xE00), builds the deck, resolves the character card and its type
 *  (+0x44), clears the live-card state, publishes its pointers into the server tables (+0x1B3C / +0x1B44), and fills
 *  the story-character ability and the +0xCE flag. Returns self. */
void port_PlayerSession_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 arg4 = ctx->gpr[4];
    const u32 server = ctx->gpr[5];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = server;
    ctx->gpr[28] = arg4;
    ctx->gpr[27] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, server);                  /* TObject_Ctor */
    g_w32(ctx, self + TOBJ_VTABLE, SESS_VTABLE);                        /* lis -0x7fb8; addi -0x51c8: vtable */
    guest_call(ctx, PSO3_Stub_Nop_Y, self + PLAYER_LAST_STATE);                  /* Stub_Nop_Y */
    guest_call(ctx, SDK___construct_array, self + PLAYER_LAST_CARD_TABLE, PSO3_Object_ClearByteF_8022F2D0 /* lis -0x7fdd; addi -0xd30 */, 0, 0x10, 0x10);
    guest_call(ctx, SDK___construct_array, self + PLAYER_ARR_C_SAVE, PSO3_Object_ClearByteF_8022F2D0 /* lis -0x7fdd; addi -0xd30 */, 0, 0x10, 0x10);
    g_w32(ctx, self + SESSION_SERVER, server);
    const s32 index = (s32)(s16)arg4;                            /* r29 */
    const u32 slotOff = (u32)index << 2;                         /* r31 */
    ctx->gpr[29] = (u32)index;
    ctx->gpr[31] = slotOff;
    g_w32(ctx, self + SESS_SETUP, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + BATTLE_SETUP_DDC));
    {
        const u32 old = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + slotOff + SERVER_SESSIONS);
        ctx->gpr[3] = old;
        if (old != 0) {                                          /* delete the previous session in this slot */
            const u32 method = g_u32(ctx, g_u32(ctx, old + TOBJ_VTABLE) + VT_DELETING_DTOR);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, old, 1);
            g_w32(ctx, g_u32(ctx, self + SESSION_SERVER) + slotOff + SERVER_SESSIONS, 0);
        }
    }
    const u32 rowOff = (u32)(index * SETUP_ROW_STRIDE);                      /* r30 */
    ctx->gpr[30] = rowOff;
    g_w32(ctx, g_u32(ctx, self + SESSION_SERVER) + slotOff + SERVER_SESSIONS, self);
    u32 row = rowOff + SETUP_ROW_FIRST;                                    /* r29 */
    g_w16(ctx, self + SESS_PLAYER, arg4);
    row += g_u32(ctx, self + SESS_SETUP);
    ctx->gpr[29] = row;
    u32 deck = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x150);              /* SysAlloc */
    if (deck != 0)
        deck = guest_call(ctx, PSO3_Deck_Ctor, deck, (u32)g_s16(ctx, self + SESS_PLAYER), row + SETUP_ROW_DECK, g_u32(ctx, self + SESSION_SERVER));  /* Deck_Ctor */
    g_w32(ctx, self + SESS_DECK, deck);
    if ((s8)g_u8(ctx, g_u32(ctx, self + SESS_SETUP) + RULE_NO_SHUFFLE_A) != 0)
        guest_call(ctx, PSO3_Object_ClearByteC, g_u32(ctx, self + SESS_DECK));   /* ClearByteC */
    if ((s8)g_u8(ctx, g_u32(ctx, self + SESS_SETUP) + RULE_NO_SHUFFLE_B) != 0)
        guest_call(ctx, PSO3_Object_ClearByteD, g_u32(ctx, self + SESS_DECK));   /* ClearByteD */
    g_w16(ctx, self + SESSION_CHAR_CARD, guest_call(ctx, PSO3_Object_GetSignedHalf10c, g_u32(ctx, self + SESS_DECK)));   /* GetSignedHalf10c */
    g_w16(ctx, self + SESSION_CHAR_CARD_RESOLVED, guest_call(ctx, PSO3_Card_ResolveEffectiveCardId_8023FB7C, g_u32(ctx, self + SESSION_SERVER), (u32)g_s16(ctx, self + SESSION_CHAR_CARD)));  /* ResolveEffectiveCardId */
    ctx->gpr[26] = 0;
    {
        /* CardTable_GetRecordById_b is called for its side effects only: the original's character-type test (+0x44 of
         * the record) leaves r26 = 0 on every path, so the "force card id 1" store never happens. */
        const u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_b_8023FB34, g_u32(ctx, self + SESSION_SERVER), (u32)g_s16(ctx, self + SESSION_CHAR_CARD_RESOLVED));
        if (rec != 0) (void)g_u8(ctx, rec + RECORD_TYPE);
    }
    g_w32(ctx, self + SESSION_TEAM, g_u32(ctx, row + SETUP_ROW_TEAM));
    g_w32(ctx, self + SESS_TYPE, 0xFFFFFFFFu);
    {
        const u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved_8023FB58, g_u32(ctx, self + SESSION_SERVER), (u32)g_s16(ctx, self + SESSION_CHAR_CARD));  /* GetRecordByIdResolved */
        if (rec != 0) {
            const s32 type = (s8)g_u8(ctx, rec + RECORD_TYPE);
            if (type == 1) g_w32(ctx, self + SESS_TYPE, 1);
            else if (type == 0) g_w32(ctx, self + SESS_TYPE, 0);
        }
    }
    g_w32(ctx, self + SESS_LIVECARD, 0);
    for (u32 i = 0; i < 8; i++) g_w32(ctx, self + SESS_OBJECTS + 4 * i, 0);
    ctx->gpr[4] = 0;
    guest_call(ctx, PSO3_LiveCard_Create, self, 0);                       /* LiveCard_Create */
    {
        const u32 r5 = self + PLAYER_LAST_STATE, r6 = self + PLAYER_LAST_CARD_TABLE, r8 = self + SESSION_MIRROR_A, r9 = self + SESSION_MIRROR_B;
        const u32 r7 = rowOff + SETUP_ROW_FIRST;
        u32 tab = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS) + slotOff;
        g_w32(ctx, tab + ASSIST_STATE, r5);
        tab = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS) + slotOff;
        g_w32(ctx, tab + ASSIST_CARD_TABLE, r6);
        tab = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS) + slotOff;
        g_w32(ctx, tab + ASSIST_SETUP_ROW, g_u32(ctx, self + SESS_SETUP) + r7);
        tab = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS) + slotOff;
        g_w32(ctx, tab + ASSIST_MIRROR_A, r8);
        tab = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS) + slotOff;
        g_w32(ctx, tab + ASSIST_MIRROR_B, r9);
        const u32 fiveTab = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_COND_CTX);
        guest_call(ctx, PSO3_Table_SetFiveFields, fiveTab, arg4, r5, r6, g_u32(ctx, self + SESS_SETUP) + r7, r8, r9);   /* Table_SetFiveFields */
    }
    guest_call(ctx, PSO3_Object_Store78, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_COND_CTX), (u32)g_s16(ctx, self + SESS_PLAYER),
               g_u32(ctx, self + SESSION_TEAM));                         /* Object_Store78 */
    guest_call(ctx, SDK_memset, self + SESSION_DMG_DEALT, 0, 0x28);
    g_w8(ctx, self + SESSION_BONUSES_USED, 0);
    g_w8(ctx, self + SESSION_SAVES_USED, 0);
    guest_call(ctx, PSO3_CardAbility_ApplyToStoryCharacter, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_RULES), self, (u32)g_s16(ctx, self + SESSION_CHAR_CARD));  /* CardAbility_ApplyToStoryCharacter */
    g_w8(ctx, self + SESSION_FLAG_CE, (s8)g_u8(ctx, g_u32(ctx, self + SESS_SETUP) + rowOff + SETUP_ROW_KIND) != 3);
    ctx->gpr[3] = self;
    ctx->gpr[26] = old26;
    ctx->gpr[27] = old27;
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802400DC PSO3_Battle_RequestLocalControlEvent (59 instructions). If the local player may take control: byte-swaps
 *  the event record (r4), and when the object test (+0x38) is clear and the player index (s8 at +0x20) is 0..3 copies
 *  the 20-byte record at +0x10 into the server's slot table and clears that slot's word (+0x454). Then collects the four
 *  slot records into a local packet, byte-swaps it and sends it (Battle_SendEventPacket). */
void port_Battle_RequestLocalControlEvent(CPUState* ctx) {
    const u32 self = ctx->gpr[3], ev = ctx->gpr[4];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[28] = self;
    ctx->gpr[29] = ev;
    guest_call(ctx, PSO3_Battle_CanLocalControl, self);                          /* Battle_CanLocalControl */
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_ByteSwap16At2_Thunk35, ev);                        /* ByteSwap16At2_Thunk35 */
        if (guest_call(ctx, PSO3_Object_TestByte38, self) == 0) {           /* Object_TestByte38 */
            const s32 player = (s8)g_u8(ctx, ev + EVENT_PLAYER);
            if (player >= 0 && player < 4) {
                const u32 slots = g_u32(ctx, self + BATTLE_SETUP);
                guest_call(ctx, PSO3_Record24_Copy, slots + (u32)player * EVENT_SLOT_STRIDE + BATTLE_SLOT_RECORDS, ev + EVENT_RECORD);   /* Record24_Copy */
                g_w32(ctx, g_u32(ctx, self + BATTLE_SETUP) + ((u32)(s32)(s8)g_u8(ctx, ev + EVENT_PLAYER) << 2) + BATTLE_SLOT_WORDS, 0);
            }
        }
        guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk6, sp + 8);                    /* GetGlobalByte6CCC_Thunk6 */
        ctx->gpr[30] = sp + 8;
        ctx->gpr[29] = 0;
        ctx->gpr[31] = 0;
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[29] = i;
            ctx->gpr[31] = i * 0x14;
            guest_call(ctx, PSO3_Record24_Copy, sp + 8 + i * 0x14 + 8, g_u32(ctx, self + BATTLE_SETUP) + i * EVENT_SLOT_STRIDE + BATTLE_SLOT_RECORDS);
        }
        guest_call(ctx, PSO3_ByteSwap16At2_Thunk34, sp + 8);                    /* ByteSwap16At2_Thunk34 */
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + 8);              /* Battle_SendEventPacket: sends the packet */
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x70);
}

/** 80240D84 PSO3_Battle_ResumeActionQueue (22 instructions). Clears +0xCC8, sets +0x1B28 = 1, adds 2 to the byte at +0x40, then runs one
 *  replication batch: BeginReplicationBatch, ProcessActionQueue, FlushReplicationBatch. */
void port_Battle_ResumeActionQueue(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    g_w32(ctx, self + SERVER_ACTION_COUNT, 0);
    g_w32(ctx, self + TURN_FLAG, 1);
    g_w8(ctx, self + BATTLE_COUNTER_40, g_u8(ctx, self + BATTLE_COUNTER_40) + 2);
    guest_call(ctx, PSO3_Battle_BeginReplicationBatch, self);
    guest_call(ctx, PSO3_Battle_ProcessActionQueue, self);
    guest_call(ctx, PSO3_Battle_FlushReplicationBatch, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80240DDC PSO3_Battle_ResumeQueueAndPublish (90 instructions). For player slot r4 (0..3) of the battle object r3: marks the slot's resume flag when it is on the current team, and once every present, story-linked player on the team has the flag, clears bit 0x2000 of each player's state word (+0x248), publishes each player's state, resumes the action queue and clears the four flags; otherwise sets bit 0x2000 on this slot's player and publishes it. */
void port_Battle_ResumeQueueAndPublish(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 slot = (s16)ctx->gpr[4];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (slot >= 0 && slot < 4) {
        const u32 slotAddr = self + (u32)slot * 4;          /* r28 */
        ctx->gpr[30] = (u32)slot * 4;
        ctx->gpr[28] = slotAddr;
        u32 player = g_u32(ctx, slotAddr + SERVER_SESSIONS);          /* player object of the slot */
        ctx->gpr[3] = player;
        if (player != 0) {
            u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, player);        /* Session_GetTeamIndex */
            if (g_u32(ctx, self + BATTLE_CURRENT_TEAM) == team) g_w32(ctx, slotAddr + BATTLE_SEAT_CLEARED, 1);   /* resume flag of the slot */
            u32 allReady = 1;                                       /* r27 */
            ctx->gpr[27] = 1;
            for (u32 i = 0; i < 4; i++) {                           /* r26 counter, r30 = i*4, r29 = self + i*4 */
                ctx->gpr[26] = i;
                ctx->gpr[30] = i * 4;
                ctx->gpr[29] = self + i * 4;
                const u32 other = g_u32(ctx, self + i * 4 + SERVER_SESSIONS);
                ctx->gpr[3] = other;
                if (other == 0) continue;
                u32 story = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, other);    /* Session_GetStoryCharacter */
                if (story == 0) continue;
                if (guest_call(ctx, PSO3_Object_Mask50_80238D7C, story, 2) != 0) continue;   /* Object_Mask50(story, 2) */
                u32 otherTeam = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, g_u32(ctx, self + i * 4 + SERVER_SESSIONS));
                if (g_u32(ctx, self + BATTLE_CURRENT_TEAM) != otherTeam) continue;
                if (g_u32(ctx, self + i * 4 + BATTLE_SEAT_CLEARED) != 0) continue;
                allReady = 0;
                ctx->gpr[27] = 0;
            }
            ctx->gpr[26] = 4;
            ctx->gpr[30] = 0x10;
            ctx->gpr[29] = self + 0xC;
            if (allReady) {
                for (u32 j = 0; j < 4; j++) {                       /* r28 counter, r30 = j*4 */
                    ctx->gpr[28] = j;
                    ctx->gpr[30] = j * 4;
                    const u32 off = j * 4 + SERVER_SESSIONS;
                    const u32 p = g_u32(ctx, self + off);
                    ctx->gpr[3] = p;
                    ctx->gpr[5] = off;                              /* r5 as the original leaves it (callee ignores it) */
                    ctx->gpr[4] = 0;
                    if (p != 0) {
                        g_w32(ctx, p + SESSION_STATE_FLAGS, g_u32(ctx, p + SESSION_STATE_FLAGS) & ~BATTLE_SESSION_WAIT);
                        guest_call(ctx, PSO3_Player_PublishState_8023BD98, g_u32(ctx, self + off), 0);   /* Player_PublishState(player, 0) */
                    }
                }
                ctx->gpr[28] = 4;
                ctx->gpr[30] = 0x10;
                guest_call(ctx, PSO3_Battle_ResumeActionQueue, self);                 /* Battle_ResumeActionQueue */
                for (u32 k = 0; k < 4; k++) g_w32(ctx, self + BATTLE_SEAT_CLEARED + k * 4, 0);   /* clear the four resume flags */
                ctx->gpr[3] = 0x10;                                 /* r3 = 4 * 4 after the ctr loop */
                ctx->gpr[4] = 0;
            } else {
                player = g_u32(ctx, slotAddr + SERVER_SESSIONS);
                g_w32(ctx, player + SESSION_STATE_FLAGS, g_u32(ctx, player + SESSION_STATE_FLAGS) | BATTLE_SESSION_WAIT);
                guest_call(ctx, PSO3_Player_PublishState_8023BD98, g_u32(ctx, slotAddr + SERVER_SESSIONS), 0);
            }
        }
    }
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802421C8 PSO3_Battle_EnterPhase5 (14 instructions). Publishes all players (PublishAllPlayers(self, 0)) and sets the
 *  battle phase (+0x2C) to 5. */
void port_Battle_EnterPhase5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Battle_PublishAllPlayers, self, 0);
    g_w32(ctx, self + BATTLE_PHASE, 5);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80252E80 PSO3_Table_ContainsShort37 (15 instructions). r3 = value (low 16 bits, signed): returns 1 when
 * it equals one of the 37 shorts at 0x8041ADE8, else 0. */
void port_Table_ContainsShort37(CPUState* ctx) {
    const s32 value = (s16)ctx->gpr[3];
    const u32 table = SHORT_TABLE_37;      /* lis -0x7fbe; addi -0x5218 */
    for (u32 i = 0; i < 37; i++) {
        if (value == g_s16(ctx, table + i * 2)) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}

enum { DELHOST_BLOCK = 0x14 };   /* object: -> the block freed together with the inner object */

/** 8025805C PSO3_Object_DeleteAndFree2 (23 instructions). If self is non-null: when it has a pointer at +0 deletes that
 *  (OperatorDelete) and frees the block at +0x14; then frees self itself when (s16)r4 > 0. Returns self. */
void port_Object_DeleteAndFree2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* delete the inner object and its block, then the object itself when the flag is positive */
    if (self != 0) {
        const u32 inner = g_u32(ctx, self);
        if (inner != 0) {
            guest_call(ctx, PSO3_OperatorDelete_800A546C, inner);                 /* OperatorDelete */
            guest_call(ctx, PSO3_SysFree_8002C634, g_u32(ctx, self + DELHOST_BLOCK));   /* SysFree */
        }
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    STK_AI_PARAMS = 8,           /* the 12-word parameter block (sp + 8 .. sp + 0x37) */
    STK_AI_ROW_F4 = 0x08, STK_AI_ROW_FC = 0x0C,
    STK_AI_POS_X = 0x10, STK_AI_POS_Y = 0x14, STK_AI_POS_Z = 0x18,   /* position copied from the vector arg (y = row + 0) */
    STK_AI_ARG_F1 = 0x1C,        /* the float argument */
    STK_AI_ROW_F10 = 0x20,
    STK_AI_POS2_X = 0x2C, STK_AI_POS2_Y = 0x30, STK_AI_POS2_Z = 0x34,   /* second position (y = row + 0x18) */
    STK_AI_CONV = 0x38, STK_AI_CONV_LO = 0x3C,   /* int-to-double scratch (hi word 0x43300000) */
    STK_AI_FCTIW = 0x40, STK_AI_FCTIW_LO = 0x44, /* float-to-int scratch */
    STK_AI_SAVED_F31 = 0x60,
    AIROW_STRIDE = 0x1C,         /* rows of the random table */
    AIROW_F0 = 0, AIROW_F4 = 4, AIROW_F8 = 8, AIROW_FC = 0xC, AIROW_F10 = 0x10, AIROW_F14 = 0x14, AIROW_F18 = 0x18,
    AIALT_ROW1 = 0x1C, AIALT_ROW2 = 0x38, AIALT_ROW3 = 0x54, AIALT_ROW4 = 0x70,   /* rows of the override table */
    AIOBJ_SIZE = 0xCC,           /* bytes allocated for the AiObjVec */
    AIOBJ_PARAM_WORDS = 12,
};
#define AIOBJ_ROW_TABLE     G_AIOBJ_ROW_TABLE   /* 0x1C-byte rows, chosen at random */
#define AIOBJ_ALT_TABLE     G_AIOBJ_ALT_TABLE   /* override rows for types 0x29B..0x29E, 0x2BE, 0x2BF */
#define AIOBJ_PARAM_TEMPLATE G_AIOBJ_PARAM_TEMPLATE  /* 12-word template of the parameter block (zeros in the DOL) */
#define AIOBJ_INT_BIAS      G_AIOBJ_INT_BIAS   /* f64 2^52 + 2^31 (4503601774854144.0): int-to-float bias */
#define AIOBJ_F_SCALE       (GUEST_R2 - 0x3D10)   /* f32 3.0517578125e-05 (1/32768): rand() to 0..1 */
#define AIOBJ_F_ROWS        (GUEST_R2 - 0x3D14)   /* f32 3.0: number of rows picked from */
#define AIOBJ_F_HALF        (GUEST_R2 - 0x3D18)   /* f32 0.0: added to the row heights */

/** 8026E218 PSO3_AiObj_CreateWithRandomVecAlt (109 instructions). Picks a random row (rand * constants) of the 0x1C-byte table at 0x8041C9FC, overridden for types 0x29B..0x29E / 0x2BE / 0x2BF by rows of the table at 0x8047E1D0; builds a 12-word parameter block on the stack from the row and the vector arg, allocates 0xCC bytes, constructs the AiObjVec in it and sets its vector (+0xB8). Args: r3,r4 ctor args, r5 -> vec3 (x at +0, z at +8), r6 type (s16), f1 float. Returns the object (or 0). */
void port_AiObj_CreateWithRandomVecAlt(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], vec = ctx->gpr[5];
    const s32 type = (s16)ctx->gpr[6];
    const double f1in = ctx->fpr[1];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const f64 saved31 = ctx->fpr[31], saved31p = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, sp + STK_AI_SAVED_F31, 31);
    ctx->fpr[31] = f1in;
    ctx->gpr[29] = a; ctx->gpr[30] = b; ctx->gpr[31] = vec; ctx->gpr[27] = (u32)type;
    const u32 alt = AIOBJ_ALT_TABLE /* lis -0x7fb8; addi -0x1e30 */;
    ctx->gpr[28] = alt;

    /* random row index = (int)(k1 * k2 * (float)rand()) into the table of 0x1C-byte rows */
    const u32 rnd = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + STK_AI_CONV_LO, rnd ^ 0x80000000u);
    g_w32(ctx, sp + STK_AI_CONV, 0x43300000u);
    const double bias = read_f64(ctx, AIOBJ_INT_BIAS /* lis -0x7fbe; addi -0x34c0 */);
    const float cnt = (float)(read_f64(ctx, sp + STK_AI_CONV) - bias);
    const float k1 = g_f32(ctx, AIOBJ_F_SCALE);
    const float k2 = g_f32(ctx, AIOBJ_F_ROWS);
    const float scaled = (float)(k1 * cnt);
    const float scaled2 = (float)(k2 * scaled);
    u64 bits = 0;
    if (!ppc_fctiw(ctx, (double)scaled2, true, &bits)) bits = 0; /* CHECK: refused conversion (invalid-operation exception) not modelled */
    g_w32(ctx, sp + STK_AI_FCTIW, (u32)(bits >> 32));
    g_w32(ctx, sp + STK_AI_FCTIW_LO, (u32)bits);
    const u32 row_index = (u32)bits;
    u32 row = AIOBJ_ROW_TABLE /* lis -0x7fbe; addi -0x3604 */ + row_index * AIROW_STRIDE;
    switch (type) {
        case 0x29B: row = alt + AIALT_ROW3; break;
        case 0x29C: case 0x2BE: row = alt + AIALT_ROW1; break;
        case 0x29D: case 0x2BF: row = alt + AIALT_ROW2; break;
        case 0x29E: row = alt + AIALT_ROW4; break;
        default: break;
    }
    ctx->gpr[27] = row;

    /* step 2: pick the row (type overrides above), then copy 12 words of the template at 0x8041CB10 into the block at sp + 8 */
    for (u32 i = 0; i < AIOBJ_PARAM_WORDS; i++)
        g_w32(ctx, sp + STK_AI_PARAMS + 4 * i, g_u32(ctx, AIOBJ_PARAM_TEMPLATE /* lis -0x7fbe; addi -0x34f0 */ + 4 * i));

    /* step 3: fill the block from the row and the vector arg (x, z; y = row height) */
    const float vx = g_f32(ctx, vec), vz = g_f32(ctx, vec + 8);
    const float half = g_f32(ctx, AIOBJ_F_HALF);
    write_f32(ctx, sp + STK_AI_ROW_F4, g_f32(ctx, row + AIROW_F4));
    write_f32(ctx, sp + STK_AI_ROW_FC, g_f32(ctx, row + AIROW_FC));
    write_f32(ctx, sp + STK_AI_POS_X, vx);
    write_f32(ctx, sp + STK_AI_POS_Z, vz);
    write_f32(ctx, sp + STK_AI_ARG_F1, f1in);
    write_f32(ctx, sp + STK_AI_POS_Y, (float)(g_f32(ctx, row + AIROW_F0) + half));
    write_f32(ctx, sp + STK_AI_ROW_F10, g_f32(ctx, row + AIROW_F10));
    write_f32(ctx, sp + STK_AI_POS2_X, vx);
    write_f32(ctx, sp + STK_AI_POS2_Z, vz);
    write_f32(ctx, sp + STK_AI_POS2_Y, (float)(g_f32(ctx, row + AIROW_F18) + half));

    /* step 4: allocate and construct the object, then set its vector (+0xB8) from the row */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, AIOBJ_SIZE);
    ctx->gpr[28] = obj;
    if (obj) {
        obj = guest_call(ctx, PSO3_AiObjVec_Ctor, obj, a, b, sp + STK_AI_PARAMS);
        ctx->gpr[28] = obj;
    }
    set_fpr(ctx, 1, g_f32(ctx, row + AIROW_F10));
    set_fpr(ctx, 2, g_f32(ctx, row + AIROW_F14));
    set_fpr(ctx, 3, g_f32(ctx, row + AIROW_F8));
    guest_call(ctx, PSO3_AiObj_SetVecB8, obj);
    ctx->gpr[3] = obj;

    ctx->fpr[31] = saved31;
    {
        union { f32 f; u32 u; } lane = { (f32)saved31p };
        if (!(lane.u & 0x7F800000u) && (lane.u & 0x007FFFFFu)) lane.u = 0;
        ctx->ps1[31] = (f64)lane.f;
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x70);
}

enum { TABLE110_TYPE_ACTIVE = 2, TABLE110_FLAG = 1, TABLE110_COUNT = 4 };   /* record: type byte (+0) = 2 means active; signed flag byte at +1 */

/** 80289DB0 PSO3_Table110_Get_Thunk (30 instructions). r3 = flag. Counts the four Table110 records whose
 * type byte is 2 and whose signed byte at +1 equals the flag, plus (for flag 0) the records whose type is not 2. */
void port_Table110_Get_Thunk(CPUState* ctx) {
    const s32 flag = (s32)ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* count the records that are active with a matching flag (or, for flag 0, inactive) */
    u32 count = 0;
    ctx->gpr[29] = (u32)flag;
    for (u32 i = 0; i < TABLE110_COUNT; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = count;
        const u32 rec = guest_call(ctx, PSO3_Table110_Get, i);                                /* Table110_Get */
        if (g_u8(ctx, rec) == TABLE110_TYPE_ACTIVE) {
            if (g_s8(ctx, rec + TABLE110_FLAG) == flag) count++;
        } else if (flag == 0) {
            count++;
        }
    }
    ctx->gpr[3] = count;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum {
    RULEWIN_MENU = 0x6C,         /* -> the rule-detail menu window (0 until built) */
    RULEWIN_DECK_COUNT = 0x94,   /* s32 number of deck entries */
    RULEWIN_COUNT_A0 = 0xA0, RULEWIN_COUNT_A4 = 0xA4,   /* s32 counts gating the two rule-option entries */
    RULEWIN_RULE_SLOT = 0xA8,    /* index into the rule slot table */
    RULEWIN_CUR_DECK = 0xC4,     /* current deck index while the entries are added */
    RULEREC_OPT_A = 0x5A10, RULEREC_OPT_B = 0x5A11,   /* s8 rule options in the global record (2 bytes per slot) */
    STK_RULE_TEXT = 8,           /* 0x28-byte text buffer */
    RULEWIN_BUF_SIZE = 0x28, RULEWIN_BUF_LEN = 0x27,
    RULETEXT_DECK_EDIT = 0xA, RULETEXT_OPTION_C = 0xB, RULETEXT_TITLE = 0x12, RULETEXT_SCROLL = 0x2D,
    RULEITEM_GROUP = 5,          /* AddItem group argument */
    RULEITEM_OPTION_A = 4, RULEITEM_OPTION_C = 5, RULEITEM_SCROLL = 6,
};
#define RULEWIN_SLOT_TABLE  G_RULEWIN_SLOT_TABLE   /* s32 per +0xA8 index: rule slot, -1 = none */
#define RULEWIN_MENU_LAYOUT G_RULEWIN_MENU_LAYOUT   /* layout passed to the scroll-menu constructor */
#define RULEWIN_FMT_SCROLL  G_RULEWIN_FMT_SCROLL   /* format "%s%s%s" */
#define RULEWIN_SCROLL_X    G_RULEWIN_SCROLL_X   /* f32 210.0: scroll bottom, first value */
#define RULEWIN_SCROLL_Y    G_RULEWIN_SCROLL_Y   /* f32 168.0: scroll bottom, second value */
#define RULEWIN_COLOR_A     0xFF8080FFu
#define RULEWIN_COLOR_C     0xFFFF8080u

/** 8028D558 PSO3_TWindow_RuleDetail_Open (284 instructions). Opens the rule-detail menu window of the object r3: if the window already exists (+0x6C) it only re-opens it (sound, flag fix-ups) and returns 1; otherwise builds it - deck/player name entries, the two rule-option entries (enabled by the rule table at 0x5A10), the deck-edit entry, and a scroll entry - and returns 1, or 0 when the window cannot be created. Host effects: window creation, sound effect (OpenWithSE), text formatting. */
void port_TWindow_RuleDetail_Open(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 buf = sp + STK_RULE_TEXT;                                  /* 0x28-byte text buffer */
    const u32 fmtS = GUEST_R2 - 0x3B74u;                     /* addi r5, r2, -0x3b74 : "%s"-like format */
    u32 win;
    ctx->gpr[28] = self;
    win = g_u32(ctx, self + RULEWIN_MENU);
    /* step 1: window already built, only re-open it and reset its flags */
    if (win != 0) {
        guest_call(ctx, PSO3_TWindow_OpenWithSE, win);                          /* TWindow_OpenWithSE */
        guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, g_u32(ctx, self + RULEWIN_MENU));      /* ClearConfirmFlagAndRefresh */
        guest_call(ctx, PSO3_TWindowMainMenu_Menu_ClearFlag4, g_u32(ctx, self + RULEWIN_MENU));      /* Menu_ClearFlag4 */
        guest_call(ctx, PSO3_Object_Clear74Bits678B, g_u32(ctx, self + RULEWIN_MENU));      /* Clear74Bits678B */
        guest_call(ctx, PSO3_Object_Clear74Bits567C, g_u32(ctx, self + RULEWIN_MENU));      /* Clear74Bits567C */
        guest_call(ctx, PSO3_TWindowMenu_UndoStartClose, g_u32(ctx, self + RULEWIN_MENU));      /* UndoStartClose */
        ctx->gpr[3] = 1;
        ctx->gpr[28] = old28;
        port_frame_leave(ctx, 0x50);
        return;
    }

    /* step 2: rule slot of this window (RULEWIN_SLOT_TABLE indexed by the slot field); the rule record decides which entries stay enabled */
    s32 ruleIdx = (s32)g_u32(ctx, RULEWIN_SLOT_TABLE + g_u32(ctx, self + RULEWIN_RULE_SLOT) * 4);   /* r26 */
    u32 optB = 1, optA = 1, optC = 1;                        /* r31, r30, r29 */
    ctx->gpr[31] = 1; ctx->gpr[30] = 1; ctx->gpr[29] = 1; ctx->gpr[26] = (u32)ruleIdx;
    const u32 global = guest_call(ctx, PSO3_GetGlobal4150);         /* GetGlobal4150, r27 */
    ctx->gpr[27] = global;
    if (ruleIdx != -1 && global != 0 && guest_call(ctx, PSO3_TCDeckEdit_Get5A44) != 0) {   /* TCDeckEdit_Get5A44 */
        const u32 rec = global + (u32)ruleIdx * 2;
        const s32 a = g_s8(ctx, rec + RULEREC_OPT_A);
        if (a == 0) { optC = 0; optA = 0; }
        else if (a == 2) { optB = 0; }
        else if (a == -1 || a == 1) { /* no change */ }
        else { optC = 0; optA = 0; optB = 0; }               /* a < -1, a == 3, a >= 4 */
        const s32 b = g_s8(ctx, rec + RULEREC_OPT_B);
        if (b == 0) optC = 0;
        else if (b == 1) optA = 0;                           /* b < 0 or b >= 2: no change */
        ctx->gpr[31] = optB; ctx->gpr[30] = optA; ctx->gpr[29] = optC;
        ctx->gpr[4] = (u32)ruleIdx * 2;
    }

    {   /* create the window */
        const u32 title = guest_call(ctx, PSO3_RuleText_Get, RULETEXT_TITLE);              /* RuleText_Get(0x12) */
        win = guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, RULEWIN_MENU_LAYOUT /* lis -0x7fbe; addi -0x1dc8 */,
                         g_u32(ctx, self + RULEWIN_DECK_COUNT) + 3, title);              /* Menu_CreateWithScroll_Thunk */
    }
    g_w32(ctx, self + RULEWIN_MENU, win);
    ctx->gpr[27] = global;
    if (g_u32(ctx, self + RULEWIN_MENU) == 0) {
        ctx->gpr[3] = 0;
        ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
        ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
        port_frame_leave(ctx, 0x50);
        return;
    }

    /* entries for the decks / player name (card battle: only the local player) */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {                 /* Scene_IsCardBattle */
        guest_call(ctx, SDK_memset, buf, 0, RULEWIN_BUF_SIZE);          /* memset(buf, 0, 0x28) */
        u32 local = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);            /* Battle_GetLocalPlayerIndex */
        ctx->gpr[4] = (u32)(s32)(s16)local;
        u32 name = guest_call(ctx, PSO3_NameString_Get, 0, (u32)(s32)(s16)local);   /* NameString_Get(0, idx) */
        ctx->cr &= ~0x02000000u;                             /* crclr 6 */
        guest_call(ctx, SDK_snprintf, buf, RULEWIN_BUF_LEN, fmtS, name);
        if (guest_call(ctx, PSO3_TObjLocalPlayer_GetU16_1C) != 0) { optB = 0; ctx->gpr[31] = 0; }   /* TObjLocalPlayer_GetU16_1C */
        local = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
        const u32 slot = (u32)(s32)(s16)local;
        if (optB != 0) guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, slot);   /* TWindow_AddItem */
        else guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, slot);             /* AddItemDisabled */
    } else {
        s32 i = 0;                                           /* r26 */
        while (1) {
            ctx->gpr[26] = (u32)i;
            if (i >= g_s32(ctx, self + RULEWIN_DECK_COUNT)) break;
            const u32 name = guest_call(ctx, PSO3_NameString_Get, 1, (u32)i);        /* NameString_Get(1, i) */
            ctx->gpr[27] = name;
            if (name != 0) {
                g_w32(ctx, self + RULEWIN_CUR_DECK, (u32)i);
                guest_call(ctx, SDK_memset, buf, 0, RULEWIN_BUF_SIZE);
                ctx->cr &= ~0x02000000u;
                guest_call(ctx, SDK_snprintf, buf, RULEWIN_BUF_LEN, fmtS, name);
                int enabled = 0;
                if (optB != 0 && guest_call(ctx, PSO3_Battle_ValidateDeckWithTable110_Thunk, (u32)i) == 0) enabled = 1;   /* ValidateDeckWithTable110_Thunk */
                if (enabled) guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, (u32)i);
                else guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, (u32)i);
            }
            i++;
        }
    }

    /* the two rule-option entries and the scroll entry */
    {
        const u32 deckOk = guest_call(ctx, PSO3_Battle_ValidateDeckEntry);     /* Battle_ValidateDeckEntry -> r31 */
        ctx->gpr[31] = deckOk;
        guest_call(ctx, SDK_memset, buf, 0, RULEWIN_BUF_SIZE);
        u32 text = guest_call(ctx, PSO3_RuleText_Get, RULETEXT_DECK_EDIT);        /* RuleText_Get(0xA) */
        ctx->cr &= ~0x02000000u;
        guest_call(ctx, SDK_snprintf, buf, RULEWIN_BUF_LEN, fmtS, text);
        if (optA != 0 && deckOk != 0 && g_s32(ctx, self + RULEWIN_COUNT_A0) > 0)
            guest_call(ctx, PSO3_TWindow_AddItemImpl, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, RULEITEM_OPTION_A, RULEWIN_COLOR_A /* lis -0x7f; addi -0x7f01 */);   /* AddItemImpl */
        else
            guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, RULEITEM_OPTION_A);

        guest_call(ctx, SDK_memset, buf, 0, RULEWIN_BUF_SIZE);
        text = guest_call(ctx, PSO3_RuleText_Get, RULETEXT_OPTION_C);            /* RuleText_Get(0xB) */
        ctx->cr &= ~0x02000000u;
        guest_call(ctx, SDK_snprintf, buf, RULEWIN_BUF_LEN, fmtS, text);
        if (optC != 0 && deckOk != 0 && g_s32(ctx, self + RULEWIN_COUNT_A4) > 0)
            guest_call(ctx, PSO3_TWindow_AddItemImpl, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, RULEITEM_OPTION_C, RULEWIN_COLOR_C /* li r7, -0x7f80 */);
        else
            guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, RULEITEM_OPTION_C);

        guest_call(ctx, SDK_memset, buf, 0, RULEWIN_BUF_SIZE);
        const u32 s27 = g_u32(ctx, 0x80581F20u - 0x6AF4u);   /* lwz r27, -0x6af4(r13) */
        ctx->gpr[27] = s27;
        text = guest_call(ctx, PSO3_RuleText_Get, RULETEXT_SCROLL);           /* RuleText_Get(0x2D) */
        ctx->cr &= ~0x02000000u;
        guest_call(ctx, SDK_snprintf, buf, RULEWIN_BUF_LEN, RULEWIN_FMT_SCROLL /* lis -0x7fbe; addi -0x1d58 */, s27, s27, text);
        if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) != 0)               /* Battle_IsFlag4404Set */
            guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, RULEITEM_SCROLL);
        else
            guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + RULEWIN_MENU), buf, RULEITEM_GROUP, RULEITEM_SCROLL);
    }

    /* cursor to the first entry, set the scroll bottom and the window flags */
    guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, g_u32(ctx, self + RULEWIN_MENU), 0);        /* TWindowMenu_SetCursorClamped(win, 0) */
    ctx->fpr[1] = ctx->ps1[1] = g_f32(ctx, RULEWIN_SCROLL_X);             /* lis -0x7fbe; lfsu f1, -0x1e10(r4) */
    ctx->fpr[2] = ctx->ps1[2] = g_f32(ctx, RULEWIN_SCROLL_Y);
    guest_call(ctx, PSO3_TWindow_SetScrollBottom, g_u32(ctx, self + RULEWIN_MENU));           /* TWindow_SetScrollBottom(win; f1, f2) */
    guest_call(ctx, PSO3_Object_Set74Bit200, g_u32(ctx, self + RULEWIN_MENU));           /* Set74Bit200 */
    guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, g_u32(ctx, self + RULEWIN_MENU));           /* ClearConfirmFlagAndRefresh */
    guest_call(ctx, PSO3_Object_Set74Bit1000, g_u32(ctx, self + RULEWIN_MENU));           /* Set74Bit1000 */
    ctx->gpr[3] = 1;
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

enum { VECHOST_VEC_A = 0x28, VECHOST_VEC_B = 0x34, VECHOST_VEC_C = 0x40 };   /* object: three consecutive vectors, each a copy of the previous one */

/** 8028FC78 PSO3_Vec3_Copy_ThunkAA (17 instructions). Copies the 2-vector from r4 into self+0x28 (CopyVec2To28), then copies self+0x28 to self+0x34 and that to self+0x40 as 3-vectors. Returns self+0x40. */
void port_Vec3_Copy_ThunkAA(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* copy the arg into the first vector, then cascade it into the second and third */
    guest_call(ctx, PSO3_Object_CopyVec2To28, self, src);                 /* Object_CopyVec2To28 */
    const u32 d1 = guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + VECHOST_VEC_B, self + VECHOST_VEC_A);   /* Vec3_Copy(dst, src) returns dst */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + VECHOST_VEC_C, d1);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80292034 PSO3_Table_GetEntryAddr (27 instructions). If the object's mode word (+0x20) is 1: returns hdr + 0x30 + hdr[0] + 4 * hdr[1] (hdr = word at +0x1C) plus PSO3_Table_GetEntryPtr(self, index); otherwise 0. */
void port_Table_GetEntryAddr(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = index;
    if (guest_call(ctx, PSO3_Object_Check20Is1, self) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 hdr = g_u32(ctx, self + TABLEHOST_HEADER);
        const u32 word1 = g_u32(ctx, hdr + 4);
        const u32 word0 = g_u32(ctx, hdr + 0);
        const u32 start = hdr + (word0 + (word1 << 2) + TABLEHOST_DATA);
        ctx->gpr[31] = start;
        const u32 entry = guest_call(ctx, PSO3_Table_GetEntryPtr, self, index);
        ctx->gpr[3] = start + entry;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802920A0 PSO3_Table_GetEntryPtr (28 instructions). If the object passes Check20Is1 returns entry `index` of its table
 *  (+0x1C): the pointer stored at (table + (table[0] + 0x30) + index*4); an index outside 0..table[1]-1 means 0. Else 0. */
void port_Table_GetEntryPtr(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    s32 index = (s32)ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = (u32)index;
    if (guest_call(ctx, PSO3_Object_Check20Is1, self) == 0) {               /* Object_Check20Is1 */
        ctx->gpr[3] = 0;
    } else {
        const u32 table = g_u32(ctx, self + TABLEHOST_HEADER);
        if (index < 0 || !((s32)g_u32(ctx, table + 4) > index)) {
            index = 0;
            ctx->gpr[31] = 0;
        }
        const u32 off = g_u32(ctx, table) + TABLEHOST_DATA + ((u32)index << 2);
        ctx->gpr[3] = g_u32(ctx, table + off);
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80292D4C PSO3_EventScript_CurCmd_Thunk4 (15 instructions). Calls PSO3_Object_SetC4(self->+0x20, (s16)curcmd[+4]) with curcmd = PSO3_EventScript_CurCmd(self). */
void port_EventScript_CurCmd_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);
    guest_call(ctx, PSO3_Object_SetC4, g_u32(ctx, self + SCRIPT_TABLE74), (u32)g_s16(ctx, cmd + SCRIPTCMD_SHORT_4));
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80293228 PSO3_EventScript_CurCmd_Thunk (24 instructions). r3 = script. Reads the current command, looks
 * up the table-74 slot (+0x20, command short +4) and the entry address (+0x24, short +6), and tail-feeds
 * them to RingBuffer_PutByteAt90; returns its result. */
void port_EventScript_CurCmd_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);                                 /* EventScript_CurCmd */
    ctx->gpr[31] = cmd;
    const u32 slot = guest_call(ctx, PSO3_Table_GetSlot74, g_u32(ctx, self + SCRIPT_TABLE74), (u32)g_s16(ctx, cmd + SCRIPTCMD_SHORT_4));  /* Table_GetSlot74 */
    ctx->gpr[31] = slot;
    const u32 entry = guest_call(ctx, PSO3_Table_GetEntryAddr, g_u32(ctx, self + SCRIPT_ENTRIES), (u32)g_s16(ctx, cmd + SCRIPTCMD_SHORT_6)); /* Table_GetEntryAddr */
    guest_call(ctx, PSO3_RingBuffer_PutByteAt90, slot, entry);                                          /* RingBuffer_PutByteAt90 */
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802947A0 PSO3_RingBuffer_PutByteAt90 (9 instructions). Calls RingBuffer_PutByte on the ring buffer embedded at self+0x90 with the string pointer r4. */
void port_RingBuffer_PutByteAt90(CPUState* ctx) {
    const u32 self = ctx->gpr[3], str = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = self + RINGHOST_RING;
    guest_call(ctx, PSO3_RingBuffer_PutByte, self + RINGHOST_RING, str);          /* RingBuffer_PutByte */
    port_frame_leave(ctx, 0x10);
}

/** 80294E6C PSO3_RingBuffer_PutByte (25 instructions). r3 = ring {+0 base, +4 size, +0xc write pointer,
 * +0x10 byte count}, r4 = zero-terminated string: copies the bytes into the ring (wrapping at base+size)
 * and counts them. Does nothing when the ring has no buffer. */
void port_RingBuffer_PutByte(CPUState* ctx) {
    const u32 ring = ctx->gpr[3];
    u32 text = ctx->gpr[4];
    if (mem_read32(ctx, ring) == 0) return;
    while (mem_read8(ctx, text) != 0) {
        const u32 byte = mem_read8(ctx, text);
        text++;
        mem_write8(ctx, mem_read32(ctx, ring + RING_WRITE_PTR), (u8)byte);
        mem_write32(ctx, ring + RING_WRITE_PTR, mem_read32(ctx, ring + RING_WRITE_PTR) + 1);
        mem_write32(ctx, ring + RING_COUNT, mem_read32(ctx, ring + RING_COUNT) + 1);
        if (!(mem_read32(ctx, ring + RING_WRITE_PTR) < mem_read32(ctx, ring) + mem_read32(ctx, ring + RING_SIZE)))
            mem_write32(ctx, ring + RING_WRITE_PTR, mem_read32(ctx, ring));                        /* wrap to the start */
    }
}

/** 802B10A0 PSO3_MultiPlyChrSelect_ReleaseSlot (76 instructions). Args: r3 = team 0..1, r4 = member 0..3 (slot = team*4 + member, must be < 7). Releases the entry of the four-entry table at 0x804F26C8 that holds this slot: deletes its UI object (+0x20 + 4 * i), clears the entry, rewrites the name text at +0x30 via sprintf and stores i in r13-0x4160; then tells the layout element (global at r13-0x4170) to clear (team, member). */
void port_MultiPlyChrSelect_ReleaseSlot(CPUState* ctx) {
    const s32 team = (s32)ctx->gpr[3], member = (s32)ctx->gpr[4];
    u32 saved[10];
    for (u32 r = 22; r <= 31; r++) saved[r - 22] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    const u32 table = MPCS_SLOT_TABLE /* lis -0x7fb1; addi 0x26c8 */;
    ctx->gpr[30] = (u32)team;
    ctx->gpr[31] = (u32)member;
    ctx->gpr[27] = table;
    ctx->gpr[3] = 0x804F0000u;                  /* lis r3,-0x7fb1: the value r3 keeps on an early exit */

    const s32 slot = member + team * 4;
    if (team >= 0 && team < 2 && member >= 0 && member < 4 && slot >= 0 && slot < 7) {
        ctx->gpr[23] = (u32)slot;
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[22] = i;
            ctx->gpr[28] = i * 8;
            ctx->gpr[29] = i * 4;
            const u32 entry = table + i * 8;
            ctx->gpr[26] = entry;
            if (g_s32(ctx, entry) != -1) {
                ctx->gpr[24] = entry + 4;
                if ((s32)g_u32(ctx, entry + 4) == slot) {
                    ctx->gpr[25] = table + MPCS_OBJECTS;
                    const u32 obj = g_u32(ctx, table + MPCS_OBJECTS + i * 4);
                    ctx->gpr[3] = obj;
                    if (obj) {
                        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
                        g_w32(ctx, table + MPCS_OBJECTS + i * 4, 0);
                    }
                    g_w32(ctx, entry, 0xFFFFFFFFu);
                    g_w32(ctx, entry + 4, 0);
                    /* i is 0..3 here, so the name text is always rewritten */
                    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 9);
                    ctx->cr &= ~0x02000000u;    /* crclr cr1eq: no float arguments for the varargs call */
                    guest_call(ctx, SDK_sprintf, table + MPCS_NAME_TEXT, text, i + 1);
                    g_w32(ctx, MPCS_LAST_FREED, i);
                }
            }
        }
        const u32 layout = guest_call(ctx, PSO3_Global_Get4170);
        if (layout) {
            guest_call(ctx, PSO3_LayoutElem_Clear_Thunk, guest_call(ctx, PSO3_Global_Get4170), (u32)team, (u32)member);
        }
    }
    for (u32 r = 22; r <= 31; r++) ctx->gpr[r] = saved[r - 22];
    port_frame_leave(ctx, 0x30);
}

/** 802B1494 PSO3_LayoutElem_Clear_Thunk (38 instructions). For a layout object r3 with mode (+0x34) 1 or 2 and a sub-object at +0x6C, looks up the element id in the table at 0x8041F610 by [mode==2][r5 0..3][r4 0..1] and clears that element in the sub-object's layout (+0x1C). r4 must be 0..1 and r5 0..3. */
void port_LayoutElem_Clear_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 a = (s32)ctx->gpr[4], b = (s32)ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    if (a >= 0 && a < 2 && b >= 0 && b < 4) {
        const s32 mode = (s32)g_u32(ctx, self + LAYOUT_MODE);
        if (mode == 1 || mode == 2) {
            const u32 sub = g_u32(ctx, self + LAYOUT_SUB);
            const u32 notOne = (mode != 1) ? 1u : 0u;        /* subfic/addic/subfe: r0 = (mode != 1) */
            ctx->gpr[3] = 1u - (u32)mode;                    /* the subfic leaves r3 = 1 - mode */
            if (sub != 0) {
                /* lis -0x7fbe; addi -0x9f0 = 0x80420000 - 0x9F0 = 0x8041F610 */
                const u32 id = g_u32(ctx, LAYOUT_ELEM_IDS + (notOne << 5) + ((u32)b << 3) + ((u32)a << 2));
                guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, sub + LAYOUT_SUB_LAYOUT, id);        /* LayoutElem_Clear */
            }
        }
    }
    port_frame_leave(ctx, 0x10);
}

enum { OWNEDTASK_SIZE = 0x1C };   /* bytes of an OwnedTask */

/** 802B56A0 PSO3_SysAlloc_ThunkE (18 instructions). Allocates a 0x1C-byte block and, if that worked, constructs an OwnedTask in it (OwnedTask_Create4(block, r3)). Returns the task or 0. */
void port_SysAlloc_ThunkE(CPUState* ctx) {
    const u32 owner = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = owner;
    /* allocate; construct the task only when the allocation worked */
    const u32 block = guest_call(ctx, PSO3_SysAlloc_8002C654, OWNEDTASK_SIZE);    /* SysAlloc */
    if (block != 0) guest_call(ctx, PSO3_OwnedTask_Create4, block, owner);   /* OwnedTask_Create4 */
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802B58C0 PSO3_OwnedTask_Create4 (18 instructions). Constructor of a OwnedTask subclass: base ctor, vtable
 *  0x804806E0 (+8), clears +0x14 and +0x18. Returns self. */
void port_OwnedTask_Create4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_OwnedTask_Ctor, self);                          /* OwnedTask_Ctor */
    g_w32(ctx, self + OWNEDTASK_VTABLE, OWNEDTASK4_VTABLE);                           /* lis -0x7fb8; addi 0x6e0 */
    g_w32(ctx, self + OWNEDTASK_FIELD_14, 0);
    g_w32(ctx, self + OWNEDTASK_FIELD_18, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802B6FA0 PSO3_TPagedInfoScreen_Create (51 instructions). Constructs the paged info screen object: TObject ctor, vtable, then four
 *  heap-allocated children (zeroed object +0x24, paged screen +0x28, menu sequence +0x2C, object +0x20). Returns self. */
void port_TPagedInfoScreen_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + TOBJ_VTABLE, PAGED_VTABLE /* lis -0x7fb8; addi 0x7a8 */);
    g_w32(ctx, self + PAGED_FIELD_1C, 0);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, PAGED_DATA_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_Object_CreateZeroed, obj, self);
    g_w32(ctx, self + PAGED_DATA, obj);
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, PAGED_SCREEN_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_TPagedInfoScreen_Ctor, obj, self, g_u32(ctx, self + PAGED_DATA));
    g_w32(ctx, self + PAGED_SCREEN, obj);
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, PAGED_MENUSEQ_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_TCCMenuSeqBase_CreateThunk, obj, self, g_u32(ctx, self + PAGED_DATA));
    g_w32(ctx, self + PAGED_MENUSEQ, obj);
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, PAGED_OBJ20_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_TObj8047f230_Ctor, obj, self);
    g_w32(ctx, self + PAGED_OBJ20, obj);
    ctx->gpr[0] = obj;
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum { CARR_ELEM_SIZE = 8, CARR_ELEM_COUNT = 5, CARR_FIELD_50 = 0x50 };   /* five 8-byte elements, then a cleared word */

/** 802BAF4C PSO3_ConstructArray_Thunk14 (20 instructions). Constructs five 8-byte elements at self with the two element ctor/dtor functions
 *  0x802BB094 / 0x802BB04C, clears +0x50. Returns self. */
void port_ConstructArray_Thunk14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* construct the elements, then clear the trailing field */
    guest_call(ctx, SDK___construct_array, self, PSO3_Struct_Clear2Words /* lis -0x7fd4; addi -0x4f6c */, PSO3_SysFree_Thunk14 /* lis -0x7fd4; addi -0x4fb4 */, CARR_ELEM_SIZE, CARR_ELEM_COUNT);
    ctx->gpr[0] = 0;
    g_w32(ctx, self + CARR_FIELD_50, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802BBF20 PSO3_Object_CreateZeroed (46 instructions). Constructor of a TObject-derived card-map object: base constructor, vtable at +0x18, array at +0x88, registers the first instance in a global (r13-0x4120), zero/default-initialises the fields, creates the map data list and calls memset on the global at 0x804F2760. Returns self. */
void port_Object_CreateZeroed(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);                /* TObject_Ctor */
    g_w32(ctx, self + TOBJ_VTABLE, CARDMAP_VTABLE);                    /* lis -0x7fb8; addi 0x938 */
    guest_call(ctx, PSO3_ConstructArray_Thunk14, self + CARDMAP_ARRAY);               /* ConstructArray_Thunk14 */
    if (g_u32(ctx, G_CARDMAP_FIRST_INSTANCE) == 0) g_w32(ctx, G_CARDMAP_FIRST_INSTANCE, self);
    const u32 f0 = g_u32(ctx, CARDMAP_F_DEFAULT);           /* lfs f0, -0x374c(r2): copied bit for bit */
    g_w32(ctx, self + CARDMAP_FIELD_2C, 0);
    g_w32(ctx, self + CARDMAP_FIELD_30, 0);
    g_w32(ctx, self + CARDMAP_FIELD_34, 0);
    g_w32(ctx, self + CARDMAP_F_38, f0);
    g_w32(ctx, self + CARDMAP_F_3C, f0);
    g_w32(ctx, self + CARDMAP_FIELD_40, 0);
    g_w32(ctx, self + CARDMAP_FIELD_44, 1);
    g_w32(ctx, self + CARDMAP_FIELD_48, 0);
    g_w32(ctx, self + CARDMAP_FIELD_28, 0);
    g_w32(ctx, self + CARDMAP_FIELD_20, 0);
    g_w32(ctx, self + CARDMAP_FIELD_4C, 0);
    g_w32(ctx, self + CARDMAP_FIELD_50, 0);
    g_w32(ctx, self + CARDMAP_FIELD_54, 0);
    g_w32(ctx, self + CARDMAP_FIELD_1C, 0);
    g_w32(ctx, self + CARDMAP_FIELD_20, 0);
    guest_call(ctx, PSO3_TCardMapDataDL_Create, self, 0);                   /* TCardMapDataDL_Create (r4 = 0) */
    guest_call(ctx, SDK_memset, CARDMAP_GLOBAL_BLOCK /* lis -0x7fb1; addi 0x2760 */, CARDMAP_GLOBAL_SIZE, 0);   /* memset as the original passes it */
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802BC49C PSO3_SysFreeIfNotNullViaThunk (25 instructions). Frees the buffers at +0x5C and +0x60 (clearing the pointers) and zeroes +0x64 and +0x68. Returns the last freed pointer's callee result, or 0 if +0x60 was null. */
void port_SysFreeIfNotNullViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 p = g_u32(ctx, self + FREEHOST_BUF_A);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);                     /* SysFreeIfNotNull */
        g_w32(ctx, self + FREEHOST_BUF_A, 0);
    }
    p = g_u32(ctx, self + FREEHOST_BUF_B);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);
        g_w32(ctx, self + FREEHOST_BUF_B, 0);
    }
    g_w32(ctx, self + FREEHOST_FIELD_68, 0);
    g_w32(ctx, self + FREEHOST_FIELD_64, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802CFC3C PSO3_Object_CreateWithNew (26 instructions). TObject ctor, vtable, stores arg5 at +0x24, allocates a 0x400-byte buffer into +0x1C,
 *  clears +0x20 and registers self in the small-data global -0x400C(r13) when that is still empty. Returns self. */
void port_Object_CreateWithNew(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + TOBJ_VTABLE, NEWOBJ_VTABLE /* lis -0x7fb8; addi 0x13c8 */);
    g_w32(ctx, self + NEWOBJ_ARG, arg5);
    const u32 buffer = guest_call(ctx, PSO3_OperatorNew_800A5494, NEWOBJ_BUFFER_SIZE);
    g_w32(ctx, self + NEWOBJ_BUFFER, buffer);
    g_w32(ctx, self + NEWOBJ_FIELD_20, 0);
    ctx->gpr[0] = g_u32(ctx, NEWOBJ_FIRST_INSTANCE);
    if (ctx->gpr[0] == 0) g_w32(ctx, NEWOBJ_FIRST_INSTANCE, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum { NEWOBJ_SIZE = 0x28 };   /* bytes of the object built by Object_CreateWithNew */

/** 802CFCA4 PSO3_Heap_AllocThunk15 (18 instructions). Allocates a 0x28-byte object on the heap and, when
 * that worked, constructs it with Object_CreateWithNew(obj, r3, r4); returns the object (or 0). */
void port_Heap_AllocThunk15(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg3; ctx->gpr[31] = arg4;
    /* allocate, and construct only when the allocation worked */
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, NEWOBJ_SIZE);                                 /* Heap_Alloc */
    if (obj != 0) guest_call(ctx, PSO3_Object_CreateWithNew, obj, arg3, arg4);                        /* Object_CreateWithNew */
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802CFE58 PSO3_TFxQueue_Dtor (32 instructions). Args: r3 = self (null is allowed), r4 = delete flag (s16). Installs the vtable 0x804813E0, calls the member object's (+0x28) slot at +8 with 1, runs PSO3_TObject_Dtor(self, 0) and frees self when the flag is positive. Returns self. */
void port_TFxQueue_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + TOBJ_VTABLE, FXQUEUE_VTABLE /* lis -0x7fb8; addi 0x13e0 */);
        const u32 member = g_u32(ctx, self + FXQUEUE_MEMBER);
        ctx->gpr[3] = member;
        if (member) {
            const u32 method = g_u32(ctx, g_u32(ctx, member) + 8);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, member, 1);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F4D1C PSO3_TWindow_ResetOpenState_Thunk2 (14 instructions). r3 = window: clears flag bit 0x2 at +0x1c
 * and resets the child window (+0xbc) when there is one; returns the child pointer or the callee's result. */
void port_TWindow_ResetOpenState_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w32(ctx, self + TWINDOW_FLAGS, g_u32(ctx, self + TWINDOW_FLAGS) & ~0x2u);                           /* rlwinm 31,29 */
    const u32 child = g_u32(ctx, self + WINDOW_CHILD);
    ctx->gpr[3] = child;
    if (child != 0) guest_call(ctx, PSO3_TWindow_ResetOpenState, child);                                /* TWindow_ResetOpenState */
    port_frame_leave(ctx, 0x10);
}

/** 802F6F94 PSO3_Widget_SetByte18AndRefresh_Thunk2 (15 instructions). Clears bit 0x2 of the halfword at +0x74 and, when the widget at +0x84
 *  exists, calls PSO3_Widget_SetByte18AndRefresh(widget, 1). */
void port_Widget_SetByte18AndRefresh_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[0] = g_u16(ctx, self + TWINDOW_FLAGS74) & ~2u;
    g_w16(ctx, self + TWINDOW_FLAGS74, ctx->gpr[0]);
    const u32 widget = g_u32(ctx, self + WIDGET_TARGET);
    ctx->gpr[3] = widget;
    if (widget) guest_call(ctx, PSO3_Widget_SetByte18AndRefresh, widget, 1);
    port_frame_leave(ctx, 0x10);
}
