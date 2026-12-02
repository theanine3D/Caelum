/* Batch63 readable ports: player object helpers, class tables, packets, destructors (temp/audit_1108/b63) (pso_ep3_ports_batch63.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets of the player object (TObjPlayer) and of the generic object base. */
enum {
    OBJ_POS = 0x38,               /* f32[3] world position */
    PLAYER_SLOT = 0xE4,           /* u16 player slot id */
    PLAYER_SLOT_OBJ = 0xF0,       /* looked-up TObjPlayer of that slot */
    PLAYER_ELEMENT_FLAGS = 0x2E4, /* element/hit-type flags (OrElementFlags2E4) */
    PLAYER_VOICE_TARGET = 0x40C,  /* object that receives the voice-set value */
    PLAYER_COLOR1 = 0x41C,        /* colour 1 (Set0E sub-object) */
    PLAYER_COLOR2 = 0x420,        /* colour 2 */
    PLAYER_OBJ_548 = 0x548,       /* owned UI object, deleted with the player */
    PLAYER_ACTION_COUNTER = 0x5E0, /* TPlyOnCountOver counter (u32 at +4) */
    PLAYER_MOTION_FLAGS = 0x5EC,  /* motion flag word (bit 4 = walk stop pending) */
    PLAYER_STRUCT_830 = 0x830,    /* embedded struct initialised per slot */
    PLAYER_CHAR_VISUAL = 0x85C,   /* embedded character visual */
    PLAYER_VISUAL_CFC = 0xCFC     /* set to 0xFF when a visual is applied */
};
/* Roster entry: the tail part starts after the first 0x20 bytes. */
enum { ROSTER_ENTRY_TAIL = 0x20 };
/* Sub-header copied between sub-objects: header, four s16 (+4..+0xA), three words (+0xC..+0x14). */
enum { SUBHDR_S16_0 = 4, SUBHDR_S16_1 = 6, SUBHDR_S16_2 = 8, SUBHDR_S16_3 = 0xA, SUBHDR_WORD_0 = 0xC, SUBHDR_WORD_1 = 0x10, SUBHDR_WORD_2 = 0x14 };
/* TObject-derived UI objects: vtable pointer at +0x18. */
enum { TOBJ_VTABLE = 0x18 };
enum { WINDOWCTRL_OBJ = 0x24, WINDOWCTRL_WINDOW_B = 0x28, WINDOWCTRL_WINDOW_A = 0x2C };
enum { MAKEBACK_STATE = 0x30, CHARAMAKEBACK_FIELD_1C = 0x1C, CHARAMAKEBACK_FIELD_24 = 0x24, CHARAMAKEBACK_FIELD_28 = 0x28, CHARAMAKEBACK_PARENT = 0x20, CHARAMAKEBACK_PARENT_ARG = 0x2C, CHARAMAKEBACK_FLAGS = 0x34 };
enum { CHARASELECT_PACKAGE = 0x1C };
enum { TCMCHAR_VOICE_BUFFER = 0xFC };
/* TCMCharacter data block: template pointer-to-member row (6 words) and the live copy. */
enum { TCMCHAR_PTMF_TEMPLATE = 0x574, TCMCHAR_PTMF_TABLE = 0x58C, TCMCHAR_PTMF_SIZE = 0xC };
/* Player record table: object pointers at +0, two parallel u32[4] tables, objects are allocated 0x10 bytes before the pointer. */
enum { REC4_TABLE_B = 0x10, REC4_TABLE_C = 0x20, REC4_OBJ_PREFIX = 0x10 };
/* Player-object packet slot of the facing angle. */
enum { PLAYER_FACING = 0x60 };
enum { CHARINFO_STATE = 8 };
/* Stack slots. */
enum {
    STK_RAND_HI = 8,   /* 0x43300000 : high word of the int->double trick */
    STK_RAND_LO = 0xC, /* biased rand() result */
    STK_FCTIW_HI = 0x10,
    STK_FCTIW_LO = 0x14, /* fctiw result: the returned int */
    STK_PKT = 8,       /* packet base (packet header, then the fields below) */
    STK_PKT_ID = 0xA,  /* u16 id from GetU16_1C */
    STK_PKT_FLAG = 0xC, /* u16 flag 0/1 (object flag 0x100000 set) */
    STK_PKT_ARG = 0xE, /* u16 argument */
    STK_PKT_E0 = 0x10, /* u16 Get3E0 value */
    STK_PKT_SCENE = 0x12, /* u16 scene id of the object */
    STK_PKT_POS = 0x14 /* f32[3] position */
};
/* Constant-pool floats (r2-relative). */
#define CP_ZERO_689C (GUEST_R2 - 0x689C)   /* f32 0.0 */
#define CP_ZERO_6880 (GUEST_R2 - 0x6880)   /* f32 0.0 */
#define CP_ONE_687C (GUEST_R2 - 0x687C)    /* f32 1.0 */
#define CP_RAND_SCALE (GUEST_R2 - 0x69A8)  /* f32 3.0517578125e-05 = 1/32768: rand() scale */
#define CP_DEGREES_FULL (GUEST_R2 - 0x69AC) /* f32 360.0 */
#define CP_ANGLE_UNITS_PER_DEG (GUEST_R2 - 0x69B0) /* f32 182.04444 = 65536/360: degrees -> angle units */
/* Small-data words. */
#define SD_NET_OBJ G_NET_OBJECT       /* network object (zero when offline) */
#define SD_TCMCHAR_INIT_FLAG SMALL_DATA(-0x4EA4) /* byte: ptmf table copied */
#define SD_TCMCHAR_STATE G_SD_TCMCHAR_STATE /* state index into the ptmf table */
/* Guest data tables / vtables. */
#define PLAYER_VOICE_JUMP_TABLE G_PLAYER_VOICE_JUMP_TABLE   /* jump table by class id (0..11) */
#define PLAYER_VTABLE_450B04 G_PLAYER_VTABLE_450B04
#define PLAYER_VTABLE_450AF8 G_PLAYER_VTABLE_450AF8
#define PLAYER_VTABLE_450B10 G_PLAYER_VTABLE_450B10
#define CLASS_TABLE_IDX_14D0 G_CLASS_TABLE_IDX_14D0      /* u32[12], indexed by class index */
#define CLASS_TABLE_ROWS_1510 G_CLASS_TABLE_ROWS_1510     /* u32[12] row pointers (u8 rows) */
#define CLASS_TABLE_STRIDE30 G_CLASS_TABLE_STRIDE30      /* entries of 0x30 bytes per class id */
#define CLASS_TABLE_STRIDE20 G_CLASS_TABLE_STRIDE20      /* entries of 0x20 bytes per class id */
#define CLASS_TABLE_STRIDE24 G_CLASS_TABLE_STRIDE24      /* entries of 0x24 bytes per class id */
#define PLAYER_REC4_TABLE G_PLAYER_REC4_TABLE         /* four object pointers; +0x10 and +0x20 hold two parallel u32[4] tables */
#define TCMCHAR_PTMF_BASE G_TCMCHAR_PTMF_BASE         /* TCMCharacter data block; ptmf table at +0x58C, template at +0x574 */


/** 8005D250 PSO3_TObjPlayer_GetBySlot_Thunk9 (14 instructions). Stores slot (16 bit) at +0xE4 and the looked-up player at +0xF0. */
void port_TObjPlayer_GetBySlot_Thunk9(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* remember the slot, then cache the player object that belongs to it */
    g_w16(ctx, self + PLAYER_SLOT, (u16)arg4);
    const u32 obj = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, arg4 & 0xFFFFu);
    g_w32(ctx, self + PLAYER_SLOT_OBJ, obj);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80092900 PSO3_PlayerRoster_CopyEntry (31 instructions). Copies the first 0x20 bytes of a roster entry, then the tail part; returns dest. */
void port_PlayerRoster_CopyEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* first 0x20 bytes, copied word pair by word pair */
    u32 a = g_u32(ctx, src + 0);
    u32 b = g_u32(ctx, src + 4);
    g_w32(ctx, self + 0, a);
    g_w32(ctx, self + 4, b);
    b = g_u32(ctx, src + 8);
    g_w32(ctx, self + 8, b);
    b = g_u32(ctx, src + 0xC);
    g_w32(ctx, self + 0xC, b);
    a = g_u32(ctx, src + 0x10);
    b = g_u32(ctx, src + 0x14);
    g_w32(ctx, self + 0x10, a);
    g_w32(ctx, self + 0x14, b);
    a = g_u32(ctx, src + 0x18);
    b = g_u32(ctx, src + 0x1C);
    g_w32(ctx, self + 0x18, a);
    g_w32(ctx, self + 0x1C, b);
    /* then the tail part of the entry */
    guest_call(ctx, PSO3_PlayerRoster_CopyEntry_Tail, self + ROSTER_ENTRY_TAIL, src + ROSTER_ENTRY_TAIL);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80095DC4 PSO3_Window_ApplyPresetForPlayerSlot (14 instructions). Clears motion flags of the slot's player if present, then applies the window preset. */
void port_Window_ApplyPresetForPlayerSlot(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the player of the HUD seat, if any, loses its motion flags first */
    u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
    if (player != 0) guest_call(ctx, PSO3_TObjMotion_ClearFlags30_Thunk, player);
    /* then the window preset of that seat is applied */
    guest_call(ctx, PSO3_Window_ApplyPreset_ThunkA, g_u32(ctx, G_GAME_HUD_SEAT));
    port_frame_leave(ctx, 0x10);
}

/** 800BCF70 PSO3_TObjInfoCol_IsLocalPlayerWithin (25 instructions). Returns 1 when the local player's squared distance is less than the radius in f1. */
void port_TObjInfoCol_IsLocalPlayerWithin(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double radius = ctx->fpr[1];
    const double saved_f31 = ctx->fpr[31];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->fpr[31] = radius; /* CHECK: fmr f31,f1 only touches fpr (ps1[31] not mirrored) */
    ctx->gpr[31] = self;
    /* local player = player of the HUD seat */
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
    u32 result = 0;
    if (player != 0) {
        /* squared distance player <-> this object, compared with the radius kept in f31 */
        guest_call(ctx, PSO3_Vec3_DistSq, player + OBJ_POS, self + OBJ_POS);
        if (ctx->fpr[1] < ctx->fpr[31]) result = 1; /* fcmpo f1,f31; bge skips when not less */
    }
    ctx->gpr[3] = result;
    ctx->fpr[31] = saved_f31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800CBBE4 PSO3_TObjPlayer_IsFlag890Bit4NotBusy (20 instructions). Returns 1 when not challenge/battle rules and flag 0x890 bit 4 is set. */
void port_TObjPlayer_IsFlag890Bit4NotBusy(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules, self) == 0 && guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit4, self) != 0) ctx->gpr[3] = 1;
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CF270 PSO3_TObjPlayer_Sub0D_Copy (17 instructions). Copies the base header, then two words at +4/+8; returns self. */
void port_TObjPlayer_Sub0D_Copy(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self);
    const u32 a = g_u32(ctx, src + 4);
    const u32 b = g_u32(ctx, src + 8);
    ctx->gpr[4] = a;
    ctx->gpr[3] = self;
    g_w32(ctx, self + 4, a);
    g_w32(ctx, self + 8, b);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CF598 PSO3_TObjPlayer_RandomizeIfStatus10 (33 instructions). If HasStatus10InField, returns a scaled rand() as int; else returns arg4. */
void port_TObjPlayer_RandomizeIfStatus10(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = arg4;
    if (guest_call(ctx, PSO3_TObjPlayer_HasStatus10InField, self) == 0) {
        ctx->gpr[3] = arg4;
    } else {
        /* rand() -> double via the 0x43300000 bias trick, scaled to 0..360 degrees in angle units, rounded to int */
        const u32 r = guest_call(ctx, SDK_rand);
        const u32 biased = r ^ 0x80000000u; /* xoris r3,r3,0x8000 */
        g_w32(ctx, sp + STK_RAND_LO, biased);
        g_w32(ctx, sp + STK_RAND_HI, 0x43300000u);
        ctx->gpr[0] = 0x43300000u;
        ctx->gpr[4] = 0x803F0000u; /* lis -0x7fc1 */
        set_fpr(ctx, 3, read_f64(ctx, G_GAME_MAGIC_S32_H /* lis -0x7fc1; addi -0x2b60 */));
        set_fpr(ctx, 2, g_f32(ctx, CP_RAND_SCALE));
        set_fpr(ctx, 0, read_f64(ctx, sp + STK_RAND_HI));
        set_fpr(ctx, 1, g_f32(ctx, CP_DEGREES_FULL));
        set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[3]));
        set_fpr(ctx, 0, g_f32(ctx, CP_ANGLE_UNITS_PER_DEG));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + STK_FCTIW_HI, (u32)(bits.u >> 32));
        g_w32(ctx, sp + STK_FCTIW_LO, (u32)bits.u);
        ctx->gpr[3] = g_u32(ctx, sp + STK_FCTIW_LO);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800CFBD8 PSO3_TObjPlayer_ClearFlags334_Thunk (14 instructions). Clears flags 0x400 via ClearFlags334, then runs ProcessSub340C on the player. */
void port_TObjPlayer_ClearFlags334_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, self, 0x400);
    guest_call(ctx, PSO3_Object_ProcessSub340C, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D07BC PSO3_TObjPlayer_GetClassId_Thunk (26 instructions). Maps the player class id to a group 0/1/2. */
void port_TObjPlayer_GetClassId_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 cls = (s8)guest_call(ctx, PSO3_TObjPlayer_GetClassId);
    u32 result;
    if (cls == 5) result = 1;
    else if (cls > 5) result = (cls == 9) ? 1 : 0;
    else if (cls == 3) result = 0;
    else if (cls > 3) result = 2;
    else if (cls >= 2) result = 1;
    else result = 0;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/** 800D22E4 PSO3_TObjPlayer_SetupHitTypeFlags (29 instructions). Clears +0x2E4 then ORs element flags by player flags 0x10 / 0x40. */
void port_TObjPlayer_SetupHitTypeFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + PLAYER_ELEMENT_FLAGS, 0);
    /* element 4 or 1 by flag 0x10, plus element 0x20 by flag 0x40 */
    u32 flags = guest_call(ctx, PSO3_TObjPlayer_GetFlags890, self);
    if (flags & 0x10u) guest_call(ctx, PSO3_TObjEnemyBase_OrElementFlags2E4, self, 4);
    else guest_call(ctx, PSO3_TObjEnemyBase_OrElementFlags2E4, self, 1);
    flags = guest_call(ctx, PSO3_TObjPlayer_GetFlags890, self);
    if (flags & 0x40u) guest_call(ctx, PSO3_TObjEnemyBase_OrElementFlags2E4, self, 0x20);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2374 PSO3_TObjPlayer_SetClassType3D8FromFlags (26 instructions). SetClassType3D8 with 2 if flag 0x10, else 1 if flag 0x08, else 0. */
void port_TObjPlayer_SetClassType3D8FromFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 flags = guest_call(ctx, PSO3_TObjPlayer_GetFlags890, self);
    if (flags & 0x10u) guest_call(ctx, PSO3_TObjPlayer_SetClassType3D8, self, 2);
    else if (flags & 0x08u) guest_call(ctx, PSO3_TObjPlayer_SetClassType3D8, self, 1);
    else guest_call(ctx, PSO3_TObjPlayer_SetClassType3D8, self, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D23E4 PSO3_TObjPlayer_SetRaceType3D4FromFlags (26 instructions). Picks race type 0/1/2 from flags bits 0x20 / 0x40 and sets it. */
void port_TObjPlayer_SetRaceType3D4FromFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 flags = guest_call(ctx, PSO3_TObjPlayer_GetFlags890, self);
    if (flags & 0x20) guest_call(ctx, PSO3_TObjPlayer_SetRaceType3D4, self, 0);
    else if (flags & 0x40) guest_call(ctx, PSO3_TObjPlayer_SetRaceType3D4, self, 1);
    else guest_call(ctx, PSO3_TObjPlayer_SetRaceType3D4, self, 2);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2454 PSO3_TObjPlayer_SetControllerVoiceSetByClass (43 instructions). Jump table on class id picks the voice set stored via the field-store thunk. */
void port_TObjPlayer_SetControllerVoiceSetByClass(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_GetClassId);
    const s32 cls = (s8)ctx->gpr[3];
    if ((u32)cls <= 0xB) {
        /* jump table entry for the class decides which voice set is used */
        const u32 table = PLAYER_VOICE_JUMP_TABLE; /* lis -0x7fbb; addi 0xac8 */
        const u32 target = g_u32(ctx, table + ((u32)cls << 2));
        int voice = -1;
        ctx->gpr[3] = table;
        ctx->ctr = target; /* CHECK: computed jump; table targets assumed 800D2490->0, 24A0->1, 24B0->2, 24C0->4, 24D0->3, 24E0->5, anything else = skip */
        switch (target) {
            case 0x800D2490u: voice = 0; break;
            case 0x800D24A0u: voice = 1; break;
            case 0x800D24B0u: voice = 2; break;
            case 0x800D24C0u: voice = 4; break;
            case 0x800D24D0u: voice = 3; break;
            case 0x800D24E0u: voice = 5; break;
            default: break;
        }
        if (voice >= 0) guest_call(ctx, PSO3_Field_Store_Thunk, g_u32(ctx, self + PLAYER_VOICE_TARGET), (u32)voice);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D7DE8 PSO3_TObjPlayer_ByteSwapSub1F (13 instructions). Byte-swaps the u16 at +2 and the u32 at +4. */
void port_TObjPlayer_ByteSwapSub1F(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D8EE8 PSO3_TObjPlayer_SetColorsFromCharData (20 instructions). Sets colour 1 via Set0E at +0x41C and stores colour 2 at +0x420. */
void port_TObjPlayer_SetColorsFromCharData(CPUState* ctx) {
    const u32 self = ctx->gpr[3], char_data = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = char_data;
    ctx->gpr[30] = self;
    const u32 color1 = guest_call(ctx, PSO3_TObjPlayer_CharData_GetColor1, char_data);
    guest_call(ctx, PSO3_Object_Set0E, self + PLAYER_COLOR1, color1);
    const u32 color2 = guest_call(ctx, PSO3_TObjPlayer_CharData_GetColor2, char_data);
    g_w32(ctx, self + PLAYER_COLOR2, color2);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D977C PSO3_TObjPlayer_ByteSwapSub3F (25 instructions). Byte-swaps the 16/32-bit fields of the sub-header. */
void port_TObjPlayer_ByteSwapSub3F(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + SUBHDR_S16_0);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + SUBHDR_S16_1);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + SUBHDR_S16_2);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + SUBHDR_S16_3);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + SUBHDR_WORD_0);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + SUBHDR_WORD_1);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + SUBHDR_WORD_2);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D9FEC PSO3_TObjPlayer_DestroyObj548 (16 instructions). Marks object at +0x548 for delete and clears the pointer. */
void port_TObjPlayer_DestroyObj548(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 obj = g_u32(ctx, self + PLAYER_OBJ_548);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, self + PLAYER_OBJ_548, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DAC9C PSO3_TObjPlayer_ApplyCharVisual (18 instructions). Copies the char visual at +0x85C, sets +0xCFC=0xFF, validates appearance, creates hair sim. */
void port_TObjPlayer_ApplyCharVisual(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_CharVisual_Copy, self + PLAYER_CHAR_VISUAL);
    g_w32(ctx, self + PLAYER_VISUAL_CFC, 0xFF);
    guest_call(ctx, PSO3_ChrCreate_ValidateAppearanceAndParts, self);
    guest_call(ctx, PSO3_TCharaMaking_CreateHairMoveSimIfHair, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DAED8 PSO3_TObjPlayer_Sub_Dtor (15 instructions). Frees self when it is non-null and the delete flag (s16 r4) is positive; returns self. */
void port_TObjPlayer_Sub_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DAF14 PSO3_TObjPlayer_Obj450b04_Dtor (18 instructions). Sets vtable 0x80450B04 at +8, frees self when flag s16 r4 > 0; returns self. */
void port_TObjPlayer_Obj450b04_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0) {
        g_w32(ctx, self + 8, PLAYER_VTABLE_450B04 /* lis -0x7fbb; addi 0xb04 */);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DAF5C PSO3_TObjPlayer_Sub_Dtor_b (15 instructions). Frees self when flag > 0; returns self. */
void port_TObjPlayer_Sub_Dtor_b(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DAF98 PSO3_TObjPlayer_Obj450af8_Dtor (18 instructions). Resets the vtable at +4, frees self when flag > 0; returns self. */
void port_TObjPlayer_Obj450af8_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0) {
        g_w32(ctx, self + 4, PLAYER_VTABLE_450AF8); /* lis -0x7fbb; addi 0xaf8 */
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DAFE0 PSO3_TObjPlayer_Sub_Dtor_c (15 instructions). Frees self if non-null and the (s16) flag arg is positive; returns self. */
void port_TObjPlayer_Sub_Dtor_c(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, flag);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB314 PSO3_TObjPlayer_Obj450af8_Ctor (15 instructions). Sets vtable 0x80450AF8 at +4, calls ClearU32(self); returns self. */
void port_TObjPlayer_Obj450af8_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + 4, PLAYER_VTABLE_450AF8 /* lis -0x7fbb; addi 0xaf8 */);
    guest_call(ctx, PSO3_TObjPlayer_ClearU32, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB6E8 PSO3_TObjPlayer_List450b10_Ctor (18 instructions). Sets vtable +8, inits sub-object at +4, clears +0, returns self. */
void port_TObjPlayer_List450b10_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, self + 8, PLAYER_VTABLE_450B10 /* lis -0x7fbb; addi 0xb10 */);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_ProcessD, self + 4);
    g_w32(ctx, self, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DCB58 PSO3_TObjPlayer_SetFlagAndNotifyForSlots (24 instructions). If the slot's player exists and the object check fails, clears +4, sets the flag and notifies, sets +2 = 4. */
void port_TObjPlayer_SetFlagAndNotifyForSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, self));
    ctx->gpr[31] = player;
    if (player != 0) {
        if (guest_call(ctx, PSO3_Object_Check4Is1, self) == 0) {
            g_w32(ctx, self + 4, 0);
            guest_call(ctx, PSO3_TObjPlayer_SetFlag30_2000000AndNotify, player);
            g_w16(ctx, self + 2, 4);
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E8A98 PSO3_PlayerAct_Walk_Stop (25 instructions). If bit 4 of flags at +0x5EC is set: clear it, reset +0x5E0 counter, DoAction(1, 5). */
void port_PlayerAct_Walk_Stop(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_MOTION_FLAGS, 4) != 0) {
        /* walk stop pending: clear the bit, reset the counter, request action 1 (arg 5) */
        guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + PLAYER_MOTION_FLAGS, 4);
        guest_call(ctx, PSO3_TPlyOnCountOver_SetU32At4, self + PLAYER_ACTION_COUNTER, 0);
        guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 1, 5);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E900C PSO3_TObjPlayer_CopySubHeaderRet_Thunk28 (27 instructions). Copies the sub-header (+4..+0x17) from src to dst; returns dst. */
void port_TObjPlayer_CopySubHeaderRet_Thunk28(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = dst;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, dst, src);
    g_w16(ctx, dst + SUBHDR_S16_0, (u16)g_s16(ctx, src + SUBHDR_S16_0));
    g_w16(ctx, dst + SUBHDR_S16_1, (u16)g_s16(ctx, src + SUBHDR_S16_1));
    g_w16(ctx, dst + SUBHDR_S16_2, (u16)g_s16(ctx, src + SUBHDR_S16_2));
    g_w16(ctx, dst + SUBHDR_S16_3, (u16)g_s16(ctx, src + SUBHDR_S16_3));
    {
        const u32 w0 = g_u32(ctx, src + SUBHDR_WORD_0);
        const u32 w1 = g_u32(ctx, src + SUBHDR_WORD_1);
        g_w32(ctx, dst + SUBHDR_WORD_0, w0);
        g_w32(ctx, dst + SUBHDR_WORD_1, w1);
        ctx->gpr[4] = w0;
    }
    g_w32(ctx, dst + SUBHDR_WORD_2, g_u32(ctx, src + SUBHDR_WORD_2));
    ctx->gpr[3] = dst;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E91DC PSO3_TObjPlayer_CopySubHeaderRet_Thunk27 (27 instructions). Copies header then four s16, three words (+0xC,+0x10,+0x14); returns self. */
void port_TObjPlayer_CopySubHeaderRet_Thunk27(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self);
    g_w16(ctx, self + SUBHDR_S16_0, (u16)g_s16(ctx, src + SUBHDR_S16_0));
    ctx->gpr[3] = self;
    g_w16(ctx, self + SUBHDR_S16_1, (u16)g_s16(ctx, src + SUBHDR_S16_1));
    g_w16(ctx, self + SUBHDR_S16_2, (u16)g_s16(ctx, src + SUBHDR_S16_2));
    g_w16(ctx, self + SUBHDR_S16_3, (u16)g_s16(ctx, src + SUBHDR_S16_3));
    const u32 a = g_u32(ctx, src + SUBHDR_WORD_0);
    const u32 b = g_u32(ctx, src + SUBHDR_WORD_1);
    ctx->gpr[4] = a;
    g_w32(ctx, self + SUBHDR_WORD_0, a);
    g_w32(ctx, self + SUBHDR_WORD_1, b);
    g_w32(ctx, self + SUBHDR_WORD_2, g_u32(ctx, src + SUBHDR_WORD_2));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E9270 PSO3_TObjPlayer_InitAndSendSub3F (34 instructions). Builds a Sub3F packet on the stack (ids, flag, pos) and sends it; r3 = SendSub3F result. */
void port_TObjPlayer_InitAndSendSub3F(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = pos;
    ctx->gpr[28] = self;
    ctx->gpr[30] = arg5;
    const u32 flag = guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x100000u) != 0 ? 1u : 0u; /* addic/subfe = (r3 != 0) */
    ctx->gpr[31] = flag;
    guest_call(ctx, PSO3_TObjPlayer_InitSub3F, sp + STK_PKT);
    g_w16(ctx, sp + STK_PKT_ID, (u16)guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self));
    g_w16(ctx, sp + STK_PKT_FLAG, (u16)flag);
    g_w16(ctx, sp + STK_PKT_ARG, (u16)arg5);
    g_w16(ctx, sp + STK_PKT_E0, (u16)guest_call(ctx, PSO3_TObjPlayer_Get3E0, self));
    g_w16(ctx, sp + STK_PKT_SCENE, (u16)guest_call(ctx, PSO3_Obj_GetIdForScene, self));
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_PKT_POS, pos);
    guest_call(ctx, PSO3_TObjPlayer_SendSub3F, sp + STK_PKT);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800E92F8 PSO3_PlayerAct_Idle_Request (37 instructions). Builds a talk packet on the stack with idle state/ids/position and sends it. */
void port_PlayerAct_Idle_Request(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self;
    /* flag = (object flag 0x100000 set) */
    const u32 test = guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x100000);
    const u32 flag = test != 0 ? 1 : 0; /* addic/subfe: (r3 != 0) */
    ctx->gpr[31] = flag;
    /* fill the talk packet on the stack, then send it */
    guest_call(ctx, PSO3_TObjNpcBase_InitTalkPacket, sp + STK_PKT);
    const u32 u16_1c = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    g_w16(ctx, sp + STK_PKT_ID, u16_1c);
    g_w16(ctx, sp + STK_PKT_FLAG, flag);
    g_w16(ctx, sp + STK_PKT_ARG, g_u32(ctx, self + PLAYER_FACING));
    guest_call(ctx, PSO3_TObjPlayer_StoreCurrentSceneObj, self);
    guest_call(ctx, PSO3_TObjPlayer_StoreCurrentSub, self);
    const u32 v3e0 = guest_call(ctx, PSO3_TObjPlayer_Get3E0, self);
    g_w16(ctx, sp + STK_PKT_E0, v3e0);
    const u32 sceneId = guest_call(ctx, PSO3_Obj_GetIdForScene, self);
    g_w16(ctx, sp + STK_PKT_SCENE, sceneId);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_PKT_POS, self + OBJ_POS);
    guest_call(ctx, PSO3_TObjNpcBase_SendTalkPacket, sp + STK_PKT);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800EB704 PSO3_TObjPlayer_SetZero_Thunk (16 instructions). Calls SetZero, then zeroes the three floats at +4/+8/+0xC; returns self. */
void port_TObjPlayer_SetZero_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_SetZero, self);
    const double zero = (double)g_f32(ctx, CP_ZERO_689C);
    set_fpr(ctx, 0, zero);
    ctx->gpr[3] = self;
    write_f32(ctx, self + 0xC, zero);
    write_f32(ctx, self + 8, zero);
    write_f32(ctx, self + 4, zero);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800ECE80 PSO3_TObjPlayer_SetFloat_Thunk (21 instructions). Calls SetFloat then sets the object float fields 4, 8B, C. */
void port_TObjPlayer_SetFloat_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, CP_ZERO_6880));
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_SetFloat, self);
    set_fpr(ctx, 1, g_f32(ctx, CP_ZERO_6880));
    guest_call(ctx, PSO3_Object_SetFloat4, self);
    set_fpr(ctx, 1, g_f32(ctx, CP_ONE_687C));
    guest_call(ctx, PSO3_Object_SetFloat8B, self);
    set_fpr(ctx, 1, g_f32(ctx, CP_ONE_687C));
    guest_call(ctx, PSO3_Object_SetFloatC, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EEE24 PSO3_TObjPlayer_ClampIndex0To11_Thunk3 (16 instructions). Calls ClampIndex0To11(arg), returns table[(s8)arg] from 0x804514D0. */
void port_TObjPlayer_ClampIndex0To11_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11, self);
    const u32 idx = (u32)((s32)(s8)self << 2);
    ctx->gpr[0] = idx;
    ctx->gpr[3] = g_u32(ctx, CLASS_TABLE_IDX_14D0 /* lis -0x7fbb; addi 0x14d0 */ + idx);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EF34C PSO3_TObjPlayer_GetClassId_Thunk4 (13 instructions). Returns 0x803EDB80 + (s8)classId * 0x30. */
void port_TObjPlayer_GetClassId_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 classId = (s8)guest_call(ctx, PSO3_TObjPlayer_GetClassId, self);
    ctx->gpr[4] = (u32)(classId * 0x30);
    ctx->gpr[3] = CLASS_TABLE_STRIDE30 /* lis -0x7fc1; addi -0x2480 */ + (u32)(classId * 0x30);
    port_frame_leave(ctx, 0x10);
}

/** 800EF380 PSO3_TObjPlayer_GetClassId_Thunk3 (13 instructions). Returns 0x803EDA00 + (s8)GetClassId(self) * 32. */
void port_TObjPlayer_GetClassId_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 id = guest_call(ctx, PSO3_TObjPlayer_GetClassId, self);
    const u32 index = (u32)(s32)(s8)id;
    ctx->gpr[0] = CLASS_TABLE_STRIDE20 /* lis -0x7fc1; addi -0x2600 */;
    ctx->gpr[4] = index << 5;
    ctx->gpr[3] = CLASS_TABLE_STRIDE20 + (index << 5);
    ctx->gpr[0] = CLASS_TABLE_STRIDE20;
    port_frame_leave(ctx, 0x10);
}

/** 800EF41C PSO3_ClassTable_GetForPlayer (13 instructions). Returns the 0x24-byte class table entry for the player's class id. */
void port_ClassTable_GetForPlayer(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 cls = (s8)guest_call(ctx, PSO3_TObjPlayer_GetClassId);
    ctx->gpr[4] = (u32)(cls * 0x24);
    ctx->gpr[3] = CLASS_TABLE_STRIDE24 /* lis -0x7fc1; addi -0x2870 */ + (u32)(cls * 0x24);
    port_frame_leave(ctx, 0x10);
}

/** 800EF514 PSO3_TObjPlayer_ClampIndex0To11_Thunk2 (18 instructions). Table lookup: byte at ((u32*)0x80451510)[(s8)clamped] + (s16)arg4. */
void port_TObjPlayer_ClampIndex0To11_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4;
    const s32 idx = (s8)guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11, self);
    const u32 table = CLASS_TABLE_ROWS_1510 /* lis -0x7fbb; addi 0x1510 */;
    const u32 row = g_u32(ctx, table + (u32)(idx * 4));
    ctx->gpr[3] = g_u8(ctx, row + (u32)(s32)(s16)arg4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800FD058 PSO3_TObjPlayer_SendSubToRoom (15 instructions). If the net object exists, sends the sub packet (size = byte at +1 times 4). */
void port_TObjPlayer_SendSubToRoom(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 net = g_u32(ctx, SD_NET_OBJ);
    ctx->gpr[4] = self;
    ctx->gpr[5] = (u32)g_u8(ctx, self + 1) << 2;
    ctx->gpr[6] = net;
    if (net != 0) guest_call(ctx, PSO3_Net_SndPsoData, net, self, ctx->gpr[5]);
    port_frame_leave(ctx, 0x10);
}

/** 80126650 PSO3_SysInit_PlayerRec4_Term (40 instructions). For i=3..0: deletes the object (ptr-0x10) in table[i] if set and clears table[i], and clears the two parallel tables at +0x10 and +0x20. */
void port_SysInit_PlayerRec4_Term(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 base = PLAYER_REC4_TABLE; /* lis -0x7fb5; addi -0x7e70 */
    ctx->gpr[30] = base;
    s32 i = 3;
    ctx->gpr[31] = (u32)i;
    while (i >= 0) {
        if (g_u32(ctx, base + (u32)i * 4) != 0) {
            u32 p = g_u32(ctx, base + (u32)i * 4);
            ctx->gpr[3] = p;
            if (p != 0) {
                guest_call(ctx, PSO3_OperatorDelete_800A546C, p - REC4_OBJ_PREFIX);
            }
            ctx->gpr[3] = base;
            g_w32(ctx, base + (u32)i * 4, 0);
        }
        g_w32(ctx, base + REC4_TABLE_C + (u32)i * 4, 0);
        ctx->gpr[3] = base + REC4_TABLE_B;
        i--;
        ctx->gpr[31] = (u32)i;
        g_w32(ctx, base + REC4_TABLE_B + (u32)(i + 1) * 4, 0);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8013F298 PSO3_TObjPlayer_GetBySlot_Thunk15 (19 instructions). For slots 0..3: if the player exists, inits its struct at +0x830. */
void port_TObjPlayer_GetBySlot_Thunk15(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    for (u32 slot = 0; (s32)slot < 4; slot++) {
        ctx->gpr[31] = slot;
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
        if (player != 0) guest_call(ctx, PSO3_Struct18_Init2, player + PLAYER_STRUCT_830);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80158390 PSO3_TWindowCtrlPlayer_Dtor (41 instructions). Sets vtable, closes windows +0x2C/+0x28, deletes +0x24, base dtor, frees if flag > 0; returns self. */
void port_TWindowCtrlPlayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TWindowCtrlPlayer);
        u32 obj = g_u32(ctx, self + WINDOWCTRL_WINDOW_A);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            guest_call(ctx, PSO3_Window_Close, obj);
            g_w32(ctx, self + WINDOWCTRL_WINDOW_A, 0);
        }
        obj = g_u32(ctx, self + WINDOWCTRL_WINDOW_B);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            guest_call(ctx, PSO3_Window_Close, obj);
            g_w32(ctx, self + WINDOWCTRL_WINDOW_B, 0);
        }
        obj = g_u32(ctx, self + WINDOWCTRL_OBJ);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            g_w32(ctx, self + WINDOWCTRL_OBJ, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80188A94 PSO3_TCMCharacter_Update (33 instructions). One-time copy of 6 words (+0x574..) to +0x58C.., then calls the pointer-to-member function at +0x58C + state*12 via __ptmf_scall. */
void port_TCMCharacter_Update(CPUState* ctx) {
    const u32 base = TCMCHAR_PTMF_BASE; /* lis -0x7fba; addi -0x2ac8 */
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[11] = base;
    if ((s8)g_u8(ctx, SD_TCMCHAR_INIT_FLAG) == 0) {
        const u32 w0 = g_u32(ctx, base + TCMCHAR_PTMF_TEMPLATE + 0);
        const u32 w1 = g_u32(ctx, base + TCMCHAR_PTMF_TEMPLATE + 4);
        const u32 w2 = g_u32(ctx, base + TCMCHAR_PTMF_TEMPLATE + 8);
        const u32 w3 = g_u32(ctx, base + TCMCHAR_PTMF_TEMPLATE + 12);
        const u32 w4 = g_u32(ctx, base + TCMCHAR_PTMF_TEMPLATE + 16);
        const u32 w5 = g_u32(ctx, base + TCMCHAR_PTMF_TEMPLATE + 20);
        g_w32(ctx, base + TCMCHAR_PTMF_TABLE + 0, w0);
        g_w32(ctx, base + TCMCHAR_PTMF_TABLE + 4, w1);
        g_w32(ctx, base + TCMCHAR_PTMF_TABLE + 8, w2);
        g_w32(ctx, base + TCMCHAR_PTMF_TABLE + 12, w3);
        g_w32(ctx, base + TCMCHAR_PTMF_TABLE + 16, w4);
        g_w32(ctx, base + TCMCHAR_PTMF_TABLE + 20, w5);
        g_w8(ctx, SD_TCMCHAR_INIT_FLAG, 1);
    }
    ctx->gpr[12] = base + TCMCHAR_PTMF_TABLE + g_u32(ctx, SD_TCMCHAR_STATE) * TCMCHAR_PTMF_SIZE;
    guest_call(ctx, SDK___ptmf_scall); /* __ptmf_scall: r12 = ptmf, r3 = this unchanged */
    port_frame_leave(ctx, 0x10);
}

/** 80188B18 PSO3_TCMCharacter_FreeVoiceBuffer (14 instructions). Frees buffer at +0xFC and clears the pointer. */
void port_TCMCharacter_FreeVoiceBuffer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + TCMCHAR_VOICE_BUFFER));
    g_w32(ctx, self + TCMCHAR_VOICE_BUFFER, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801ACA90 PSO3_TAdChrSelASlotGC_IsSlotCharValid (17 instructions). True when the slot's char info exists and its word at +8 equals 1. */
void port_TAdChrSelASlotGC_IsSlotCharValid(CPUState* ctx) {
    const u32 slot = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 info = guest_call(ctx, PSO3_SaveSlot_GetCharInfo, slot);
    if (info == 0) ctx->gpr[3] = 0;
    else ctx->gpr[3] = (g_u32(ctx, info + CHARINFO_STATE) == 1) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 802FB77C PSO3_TCCAeCharaMakeBack_ApplyPendingParent (21 instructions). If bit 0 of +0x34 set: SetParent(+0x20, +0x2C) when +0x20 nonzero, then clear the bit. */
void port_TCCAeCharaMakeBack_ApplyPendingParent(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + CHARAMAKEBACK_FLAGS) & 1u) {
        const u32 parent = g_u32(ctx, self + CHARAMAKEBACK_PARENT);
        ctx->gpr[3] = parent;
        if (parent != 0) guest_call(ctx, PSO3_TObject_SetParent, parent, g_u32(ctx, self + CHARAMAKEBACK_PARENT_ARG));
        g_w32(ctx, self + CHARAMAKEBACK_FLAGS, g_u32(ctx, self + CHARAMAKEBACK_FLAGS) & ~1u);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FB9E8 PSO3_TCCAeCharaMakeBack_Ctor (26 instructions). Base TObject ctor, then sets vtable and zeroes fields; returns self. */
void port_TCCAeCharaMakeBack_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCAeCharaMakeBack); /* lis -0x7fb8; addi 0x66c4 */
    g_w32(ctx, self + 0, g_u32(ctx, G_TCCAE_CHARA_MAKE_BACK_VTABLE_PTR));
    g_w32(ctx, self + MAKEBACK_STATE, 0);
    g_w32(ctx, self + CHARAMAKEBACK_FIELD_1C, 0);
    g_w32(ctx, self + CHARAMAKEBACK_PARENT, 0);
    g_w32(ctx, self + CHARAMAKEBACK_FIELD_24, 0);
    g_w32(ctx, self + CHARAMAKEBACK_FLAGS, 0);
    g_w32(ctx, self + CHARAMAKEBACK_FIELD_28, arg5);
    g_w32(ctx, self + CHARAMAKEBACK_PARENT_ARG, 0);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FC3C8 PSO3_TCCAeCharaSelect_IsPackageReady (16 instructions). Returns 1 if the object at +0x1C exists and its Field28 bit 1 test is nonzero. */
void port_TCCAeCharaSelect_IsPackageReady(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, ctx->gpr[3] + CHARASELECT_PACKAGE);
    ctx->gpr[3] = obj;
    if (obj != 0 && guest_call(ctx, PSO3_Field28_Bit1_8024F884, obj) != 0) ctx->gpr[3] = 1;
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 802FCB70 PSO3_TCCAeCharaSelect_Dtor (22 instructions). If self: set vtable 0x80486798 at +0x18, base Dtor(self,0), free when s16 flag > 0; returns self. */
void port_TCCAeCharaSelect_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCAeCharaSelect);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030E034 PSO3_TObjJukeBox_IsLocalPlayerNear (25 instructions). Returns 1 if the local player's position distance-squared to self is < f1. */
void port_TObjJukeBox_IsLocalPlayerNear(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double saved_f31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 saved_r31 = ctx->gpr[31];
    ctx->fpr[31] = ctx->fpr[1];
    ctx->gpr[31] = self;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
    u32 result = 0;
    if (player != 0) {
        guest_call(ctx, PSO3_Vec3_DistSq, player + OBJ_POS, self + OBJ_POS);
        if (ctx->fpr[1] < ctx->fpr[31]) result = 1; /* fcmpo f1,f31; bge skip */
    }
    ctx->gpr[3] = result;
    ctx->fpr[31] = saved_f31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
