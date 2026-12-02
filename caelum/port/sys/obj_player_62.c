/* Batch62 readable ports: player object helpers, character-making menus, load control update, menu renders (temp/audit_1108/b62) (pso_ep3_ports_batch62.md). */
#include "port.h"
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
#define Q62G1_F(n) (ctx->fpr[n])
static void q62_g1_lfs(CPUState* ctx, unsigned r, u32 a) { set_fpr(ctx, r, g_f32(ctx, a)); }
static void q62_g1_fadds(CPUState* ctx, unsigned d, unsigned a, unsigned b) { set_fpr(ctx, d, (float)(ctx->fpr[a] + ctx->fpr[b])); }
static void q62_g1_fsubs(CPUState* ctx, unsigned d, unsigned a, unsigned b) { set_fpr(ctx, d, (float)(ctx->fpr[a] - ctx->fpr[b])); }
static void q62_g1_fmuls(CPUState* ctx, unsigned d, unsigned a, unsigned b) { set_fpr(ctx, d, (float)(ctx->fpr[a] * ctx->fpr[b])); }
static void q62_g1_fdivs(CPUState* ctx, unsigned d, unsigned a, unsigned b) { set_fpr(ctx, d, (float)(ctx->fpr[a] / ctx->fpr[b])); }
/* fctiwz f0, f<r> then stfd f0, at */
static void q62_g1_fctiwz0_stfd(CPUState* ctx, unsigned r, u32 at) {
    u64 bits;
    if (ppc_fctiw(ctx, ctx->fpr[r], true, &bits)) { union { u64 u; double d; } x; x.u = bits; ctx->fpr[0] = x.d; }
    { union { u64 u; double d; } y; y.d = ctx->fpr[0]; g_w32(ctx, at, (u32)(y.u >> 32)); g_w32(ctx, at + 4, (u32)y.u); }
}

/* helper from draft 2 */
static void q62_g2_lfs2(CPUState* c, unsigned r, u32 neg) { set_fpr(c, r, g_f32(c, GUEST_R2 - neg)); }

/* helper from draft 3 */
/* Batch62 group 3 draft. */

static void q62_g3_fma(CPUState* c, unsigned dest, unsigned a, unsigned b, unsigned add, bool sub, bool neg) {
    double value;
    if (ppc_fma(c, c->fpr[a], c->fpr[b], c->fpr[add], true, sub, neg, &value)) set_fpr(c, dest, value);
}

/* helper from draft 5 */
/** helpers for group 5 */
static void q62_g5_fnmsubs(CPUState* ctx, unsigned dest, double a, double b, double c) {   /* -(a*b - c), single */
    double value;
    if (ppc_fma(ctx, a, b, c, true, true, true, &value)) set_fpr(ctx, dest, value);
}
static double q62_g5_ps1_after_psq(double v) {   /* psq_st/psq_l round trip of ps1 (single, denormal -> 0) */
    union { float f; u32 u; } s = { (float)v };
    if ((s.u & 0x7F800000u) == 0 && (s.u & 0x007FFFFFu) != 0) s.u = 0;
    return (double)s.f;
}

/* Field offsets, stack slots and constants used by the functions below. */
enum {
    /* TLoadCtrl (load-screen controller) fields */
    LOADCTRL_INPUT_ACTIVE = 0x1C,   /* non-zero: poll pad and input every frame */
    LOADCTRL_FRAME_COUNT  = 0x20,  /* frames counted since the load screen started */
    /* TLoadCtrl_Update stack slots (light direction and colour vectors, 3 words each) */
    STK_LIGHT_COLOR       = 0x08,
    STK_LIGHT_DIR         = 0x14,
    /* TObjPlayer fields */
    PLAYER_POS            = 0x38,   /* vec3 current position */
    PLAYER_PREV_POS       = 0x44,   /* vec3 copy of the previous position */
    PLAYER_MATUSED        = 0x374,  /* material-used sub-struct */
    PLAYER_INVENTORY      = 0xD00,  /* inventory UI object */
    PLAYER_CONTROLLER     = 0x40C   /* controller object */
};
#define LOADCTRL_EFFECT_FRAME   2    /* frame on which the loading effect is spawned */
#define LOAD_LIGHT_DIR_SRC      G_LOAD_LIGHT_DIR_SRC   /* 3 words: light direction */
#define LOAD_LIGHT_COLOR_SRC    G_LOAD_LIGHT_COLOR_SRC   /* 3 words: light colour */
#define PLAYER_FLAG_200000      0x00200000u
#define PLAYER_FLAG_HIDE_WEAPON 0x1000

/** 80019E00 PSO3_TLoadCtrl_Update (82 instructions). Count the load-screen frame, spawn the loading effect when the
 * counter reaches 2, run pad/input/sound updates and set the camera mode and light. */
void port_TLoadCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    g_w32(ctx, sp + 0x2C, old31);   /* save r31 in its frame slot */
    ctx->gpr[31] = self;
    if (g_u32(ctx, G_LOAD_CTRL_GLOBAL_B) != 0) {
        const u32 obj = g_u32(ctx, G_LOAD_FADE_OBJ);
        if (obj != 0) {
            if (guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, obj) == 0) g_w32(ctx, G_LOAD_FADE_OBJ, 0);
        }
        const u32 counter = g_u32(ctx, self + LOADCTRL_FRAME_COUNT) + 1;
        g_w32(ctx, self + LOADCTRL_FRAME_COUNT, counter);
        if ((s32)counter == LOADCTRL_EFFECT_FRAME) {
            const s32 mode = g_s32(ctx, G_LOAD_FADE_MODE);
            int kind = 0;   /* 0 none, 1 quest-loading effect, 2 loading effect */
            if (mode == 2) kind = 0;
            else if (mode < 2) {
                if (mode == 0) kind = 2;
                else if (mode > 0) kind = 1;
                else kind = 0;
            } else {
                if (mode >= 5) kind = 0;
                else kind = 2;
            }
            if (kind == 2) {
                if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) != 0x16) {
                    const u32 obj2 = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xBC);
                    if (obj2 != 0) guest_call(ctx, PSO3_TCCAeEffLoading_Ctor, obj2, self, 0xA);
                }
            } else if (kind == 1) {
                const u32 obj2 = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x50);
                if (obj2 != 0) guest_call(ctx, PSO3_TCCAeEffQuestLoading_Ctor, obj2, self, 0xA);
            }
        }
        if (g_u32(ctx, self + LOADCTRL_INPUT_ACTIVE) != 0) {
            guest_call(ctx, PSO3_Pad_Update_800C97E8);
            guest_call(ctx, PSO3_Input_UpdateFrame_800C9790);
        }
        guest_call(ctx, PSO3_Sound_FrameUpdate_80130860);
        const u32 srcA = LOAD_LIGHT_DIR_SRC; /* lis -0x7fc2; addi 0x688c */
        const u32 srcB = LOAD_LIGHT_COLOR_SRC; /* lis -0x7fc2; addi 0x6898 */
        const u32 a0 = g_u32(ctx, srcA), a1 = g_u32(ctx, srcA + 4), a2 = g_u32(ctx, srcA + 8);
        const u32 b0 = g_u32(ctx, srcB), b1 = g_u32(ctx, srcB + 4), b2 = g_u32(ctx, srcB + 8);
        /* copy both 3-word vectors onto the stack, then set camera mode 9 and the light */
        g_w32(ctx, sp + STK_LIGHT_DIR, a0);
        g_w32(ctx, sp + STK_LIGHT_DIR + 4, a1);
        g_w32(ctx, sp + STK_LIGHT_DIR + 8, a2);
        g_w32(ctx, sp + STK_LIGHT_COLOR, b0);
        g_w32(ctx, sp + STK_LIGHT_COLOR + 4, b1);
        g_w32(ctx, sp + STK_LIGHT_COLOR + 8, b2);
        guest_call(ctx, PSO3_TCameraCtrl_RequestMode, 9);
        guest_call(ctx, PSO3_Light_SetDirAndColor, sp + STK_LIGHT_DIR, sp + STK_LIGHT_COLOR);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/* Name tag modes (value returned by GetCurrentGameData_Thunk3) and data used by BuildNameTagText. */
enum {
    PLAYER_VTABLE      = 0x18,   /* TObjPlayer: pointer to its vtable-like method table */
    VT_GET_NAME_TEXT   = 0x30,   /* table slot: returns the player's name string */
    VT_GET_INDEX       = 0x40,   /* table slot: returns the player's index number */
    NAMETAG_NAME_ONLY  = 0,      /* tag shows the name */
    NAMETAG_NAME_AND_NUMBER = 1, /* name, space, mode label and index + 1 padded to 3 digits */
    NAMETAG_BATTLE_STATS = 2,    /* two labelled numbers from the battle table entry */
    NAMETAG_TURN_STATE = 3,      /* turn-state text */
    NAMETAG_NONE       = 4,      /* no tag text, returns 0 */
    NAMETAG_TEXT_ID_A  = 0x1E9,  /* text group 2 id: first battle stat label */
    NAMETAG_TEXT_ID_B  = 0x1EA   /* text group 2 id: second battle stat label */
};
#define NAMETAG_MODE_LABELS G_NAMETAG_MODE_LABELS   /* table of label string pointers indexed by clamped 3B8 mode */

/** 80052D3C PSO3_TNameTagAura_BuildNameTagText (91 instructions). Build the name tag string for a player slot by mode; returns the string buffer base (0 when no player or mode 4). */
void port_TNameTagAura_BuildNameTagText(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* callee-saved registers get the values the game function leaves in them */
    ctx->gpr[27] = self;
    const s32 mode = (s32)guest_call(ctx, PSO3_GetCurrentGameData_Thunk3, self);
    ctx->gpr[29] = (u32)mode;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, self);
    ctx->gpr[31] = player;
    if (!player) {
        ctx->gpr[3] = 0;
    } else {
        u32 m = g_u32(ctx, g_u32(ctx, player + PLAYER_VTABLE) + VT_GET_NAME_TEXT);
        ctx->gpr[12] = m; ctx->ctr = m;
        const u32 text = guest_call(ctx, m, player);
        ctx->gpr[28] = text;
        const u32 clampedMode = guest_call(ctx, PSO3_TObjPlayer_GetMode3B8Clamped, player);
        ctx->gpr[30] = clampedMode;
        m = g_u32(ctx, g_u32(ctx, player + PLAYER_VTABLE) + VT_GET_INDEX);
        ctx->gpr[12] = m; ctx->ctr = m;
        const u32 index = guest_call(ctx, m, player);
        ctx->gpr[31] = index;
        guest_call(ctx, PSO3_StrBuf_Reset);
        int skipBase = 0;
        if (mode == NAMETAG_NAME_ONLY) {
            guest_call(ctx, PSO3_StrBuf_Append, text);
        } else if (mode == NAMETAG_NAME_AND_NUMBER) {
            guest_call(ctx, PSO3_StrBuf_Append, text);
            guest_call(ctx, PSO3_StrBuf_AppendSpace);
            const u32 label = g_u32(ctx, NAMETAG_MODE_LABELS + (clampedMode << 2));
            guest_call(ctx, PSO3_StrBuf_Append, label);
            guest_call(ctx, PSO3_StrBuf_WriteIntPadded, index + 1, 3);
        } else if (mode == NAMETAG_BATTLE_STATS) {
            const u32 battle = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, self);
            ctx->gpr[28] = battle;
            if (battle) {
                guest_call(ctx, PSO3_Text_GetGroup2, NAMETAG_TEXT_ID_A);
                guest_call(ctx, PSO3_StrBuf_Append, ctx->gpr[3]);
                guest_call(ctx, PSO3_Table_GetEntryField104, battle);
                guest_call(ctx, PSO3_StrBuf_AppendInt, ctx->gpr[3] & 0xFFFFu);
                guest_call(ctx, PSO3_Text_GetGroup2, NAMETAG_TEXT_ID_B);
                guest_call(ctx, PSO3_StrBuf_Append, ctx->gpr[3]);
                guest_call(ctx, PSO3_Table_GetEntryField10c, battle);
                guest_call(ctx, PSO3_StrBuf_AppendInt, ctx->gpr[3] & 0xFFFFu);
            }
        } else if (mode == NAMETAG_TURN_STATE) {
            if (guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, self)) {
                guest_call(ctx, PSO3_GetTurnStatePtr_Thunk);
                guest_call(ctx, PSO3_StrBuf_Append, ctx->gpr[3]);
            }
        } else if (mode == NAMETAG_NONE) {
            ctx->gpr[3] = 0;
            skipBase = 1;
        }
        if (!skipBase) guest_call(ctx, PSO3_StrBuf_GetBase);
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80059A1C PSO3_Player_IsValidType (11 instructions). Returns 1 unless PSO3_Player_CheckType(self) is -1. */
void port_Player_IsValidType(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 type = guest_call(ctx, PSO3_Player_CheckType, self);
    ctx->gpr[3] = (type != 0xFFFFFFFFu) ? 1 : 0;   /* subfic -1; addic -1; subfe */
    port_frame_leave(ctx, 0x10);
}

/** 800CAE80 PSO3_TObjPlayer_IsGlobal54A8Eq1 (11 instructions). Returns 1 when the global at 54A8 equals 1, else 0. */
void port_TObjPlayer_IsGlobal54A8Eq1(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 value = guest_call(ctx, PSO3_GetGlobal54A8_8001FAA0);
    ctx->gpr[3] = (value == 1) ? 1u : 0u;
    port_frame_leave(ctx, 0x10);
}

/** 800CB8EC PSO3_TObjPlayer_ByteSwapSubHeader (8 instructions). Calls PSO3_ByteSwap16AtPlus2(self). */
void port_TObjPlayer_ByteSwapSubHeader(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    port_frame_leave(ctx, 0x10);
}

/** 800CC8B0 PSO3_TObjPlayer_SetFlag334_1000000 (9 instructions). OrFlags334(self, 0x1000000). */
void port_TObjPlayer_SetFlag334_1000000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = 0x01000000u;   /* lis r4, 0x100 */
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, 0x01000000u);
    port_frame_leave(ctx, 0x10);
}

/** 800CDDC4 PSO3_TObjPlayer_Sub23_CopyRet (12 instructions). Runs SubHeader_CopyRet(self), returns self. */
void port_TObjPlayer_Sub23_CopyRet(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800CDF2C PSO3_TObjPlayer_ClearFlag334_200000 (9 instructions). Clear flag 0x200000 in the player's flags at 334. */
void port_TObjPlayer_ClearFlag334_200000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = PLAYER_FLAG_200000; /* lis 0x20 */
    guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, self, PLAYER_FLAG_200000);
    port_frame_leave(ctx, 0x10);
}

/** 800CDF74 PSO3_TObjPlayer_Sub22_CopyRet (12 instructions). Calls SubHeader_CopyRet on this and returns this. */
void port_TObjPlayer_Sub22_CopyRet(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800CF23C PSO3_TObjPlayer_ByteSwapPair32 (13 instructions). Byte-swaps the two words at this and this+4 in place. */
void port_TObjPlayer_ByteSwapPair32(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800CFB90 PSO3_TObjPlayer_HideWeapon (9 instructions). ORs flag 0x1000 into the player flags (OrFlags334). */
void port_TObjPlayer_HideWeapon(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, PLAYER_FLAG_HIDE_WEAPON);
    port_frame_leave(ctx, 0x10);
}

/** 800D1D44 PSO3_TObjPlayer_Entry_CtorRet (12 instructions). Runs Entry_Init(self), returns self. */
void port_TObjPlayer_Entry_CtorRet(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_Entry_Init, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800D1DFC PSO3_TObjPlayer_Entry_Ctor1e2c (12 instructions). Clears the two-word struct (Clear2WordsG) and returns this. */
void port_TObjPlayer_Entry_Ctor1e2c(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_Clear2WordsG, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800D2528 PSO3_TObjPlayer_Controller_GetValue_b (9 instructions). Call Controller_Call19513c on the object at +0x40C. */
void port_TObjPlayer_Controller_GetValue_b(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = g_u32(ctx, self + PLAYER_CONTROLLER);
    guest_call(ctx, PSO3_TObjPlayer_Controller_Call19513c, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 800D3BC0 PSO3_TObjPlayer_ClearFlag334_20000 (9 instructions). ClearFlags334(self, 0x20000). */
void port_TObjPlayer_ClearFlag334_20000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = 0x00020000u;   /* lis r4, 2 */
    guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, self, 0x00020000u);
    port_frame_leave(ctx, 0x10);
}

/** 800D3BE4 PSO3_TObjPlayer_SetFlag334_20000 (9 instructions). Set flag 0x20000 in the player's flags at 334. */
void port_TObjPlayer_SetFlag334_20000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = 0x00020000u; /* lis 2 */
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, 0x00020000u);
    port_frame_leave(ctx, 0x10);
}

/** 800D5628 PSO3_TObjPlayer_ClearEquipSlots (7 instructions). Zeroes 13 words at r3 (leaf; r3 ends at self+0x34). */
void port_TObjPlayer_ClearEquipSlots(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    ctx->gpr[0] = 0xD;
    ctx->gpr[4] = 0;
    for (int i = 0; i < 0xD; i++) {
        g_w32(ctx, p, 0);
        p += 4;
    }
    ctx->ctr = 0;
    ctx->gpr[3] = p;
}

/** 800D5C08 PSO3_TObjPlayer_DropEntry_CtorRet (12 instructions). Runs SetZero(self), returns self. */
void port_TObjPlayer_DropEntry_CtorRet(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_SetZero, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TechLevels fields (named in readability round 3). */
enum {
    TECHLEVELS_DISABLE_BITS = 0x10,   /* u32 bits of the tech table at +0x428; bit 2 = techs disabled */
};

/** 800D9134 PSO3_TObjPlayer_ClearBit2At10 (10 instructions). Clears bit 2 of the flags word at this+0x10 (Flags_AndNot). */
void port_TObjPlayer_ClearBit2At10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + TECHLEVELS_DISABLE_BITS, 2);
    port_frame_leave(ctx, 0x10);
}

/** 800D9430 PSO3_TObjPlayer_Thunk_b26a0 (8 instructions). Thunk to 800B26A0 with the same self. */
void port_TObjPlayer_Thunk_b26a0(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Object_Clear9cA4, self);
    port_frame_leave(ctx, 0x10);
}

/** 800D9860 PSO3_TObjPlayer_SyncPrevPos (11 instructions). Copies the vec3 at this+0x38 to this+0x44 (Vec3_Copy). */
void port_TObjPlayer_SyncPrevPos(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + PLAYER_PREV_POS, self + PLAYER_POS);
    port_frame_leave(ctx, 0x10);
}

/** 800D9D10 PSO3_TObjPlayer_ClearList340 (11 instructions). Zero the word at +0 and clear the 4 bytes at +4. */
void port_TObjPlayer_ClearList340(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w32(ctx, self, 0);
    guest_call(ctx, PSO3_Struct_Clear4Bytes, self + 4);
    port_frame_leave(ctx, 0x10);
}

/** 800D9D48 PSO3_TObjPlayer_ClearBitsAndU32At4 (10 instructions). Zero the word at +4, then Bits32_Clear(self). */
void port_TObjPlayer_ClearBitsAndU32At4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w32(ctx, self + 4, 0);
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self);
    port_frame_leave(ctx, 0x10);
}

/** 800DA3D4 PSO3_TObjPlayer_SetMatUsed4 (9 instructions). Calls MatUsed_Set4 on this+0x374. */
void port_TObjPlayer_SetMatUsed4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjPlayer_MatUsed_Set4, self + PLAYER_MATUSED);
    port_frame_leave(ctx, 0x10);
}

/** 800DA408 PSO3_TObjPlayer_SetMatUsed3 (9 instructions). Call MatUsed_Set3 on the sub-object at +0x374. */
void port_TObjPlayer_SetMatUsed3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_TObjPlayer_MatUsed_Set3, self + PLAYER_MATUSED);
    port_frame_leave(ctx, 0x10);
}

/** 800DA43C PSO3_TObjPlayer_SetMatUsed2 (9 instructions). MatUsed_Set2(self + PLAYER_MATUSED). */
void port_TObjPlayer_SetMatUsed2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = self + PLAYER_MATUSED;
    guest_call(ctx, PSO3_TObjPlayer_MatUsed_Set2, self + PLAYER_MATUSED);
    port_frame_leave(ctx, 0x10);
}

/** 800DA470 PSO3_TObjPlayer_SetMatUsed1 (9 instructions). Set material-used state 1 on the sub-struct at self+0x374. */
void port_TObjPlayer_SetMatUsed1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = self + PLAYER_MATUSED;
    guest_call(ctx, PSO3_TObjPlayer_MatUsed_Set1, self + PLAYER_MATUSED);
    port_frame_leave(ctx, 0x10);
}

/** 800DA4A4 PSO3_TObjPlayer_SetMatUsed0 (9 instructions). Calls MatUsed_Set0 on this+0x374. */
void port_TObjPlayer_SetMatUsed0(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjPlayer_MatUsed_Set0, self + PLAYER_MATUSED);
    port_frame_leave(ctx, 0x10);
}

/** 800DA4D8 PSO3_TObjPlayer_UpdateWeaponVisibility_Thunk (8 instructions). Tail-style thunk to UpdateWeaponVisibilityForArea with this unchanged. */
void port_TObjPlayer_UpdateWeaponVisibility_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjPlayer_UpdateWeaponVisibilityForArea, self);
    port_frame_leave(ctx, 0x10);
}

/** 800DA780 PSO3_TObjPlayer_DestroyInventory (11 instructions). Marks the object at +0xD00 for delete if set. */
void port_TObjPlayer_DestroyInventory(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 inv = g_u32(ctx, self + PLAYER_INVENTORY);
    ctx->gpr[3] = inv;
    if (inv != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, inv);
    port_frame_leave(ctx, 0x10);
}

/** 800DAC7C PSO3_TObjPlayer_Thunk_186728 (8 instructions). Tail-forward self to Nj_ReleaseTexture_Thunk5. */
void port_TObjPlayer_Thunk_186728(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk5, self);
    port_frame_leave(ctx, 0x10);
}

/** 800DB1B8 PSO3_TObjPlayer_EquipSlots_Ctor (12 instructions). Calls ClearEquipSlots and returns this. */
void port_TObjPlayer_EquipSlots_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ClearEquipSlots, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB388 PSO3_TObjPlayer_Sub3b8_Ctor (12 instructions). Runs Struct_InitFFFF(self), returns self. */
void port_TObjPlayer_Sub3b8_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_InitFFFF, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB3D4 PSO3_TObjPlayer_MaterialState_Ctor (12 instructions). Init the 4-float struct and return self. */
void port_TObjPlayer_MaterialState_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_Init4Floats, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB404 PSO3_TObjPlayer_Vec3_Ctor (12 instructions). Calls ZeroVec3 and returns this. */
void port_TObjPlayer_Vec3_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPlayer_ZeroVec3, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* lfs fR, -neg(r2) */

/** 800DB434 PSO3_TObjPlayer_Sub464_Ctor (12 instructions). Clear10Bytes2(self) and return self. */
void port_TObjPlayer_Sub464_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + 0xC, old31);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_Clear10Bytes2, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DCB10 PSO3_TObjPlayer_OrFlags334_Thunk3 (9 instructions). OrFlags334(self, 0x00200000). */
void port_TObjPlayer_OrFlags334_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[4] = PLAYER_FLAG_200000; /* lis r4, 0x20 */
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, PLAYER_FLAG_200000);
    port_frame_leave(ctx, 0x10);
}

enum { CMCHAR_POS = 0x38 };   /* TCMCharacter: vec3 position */
enum {   /* battle player record (BATREC_SIZE bytes each, the one in r13-0x4EC0) */
    BATREC_MODEL_INDEX = 0xA,    /* s16 index into the model table */
    BATREC_PART_INDEX  = 0xC,    /* s16 index into the part and tinted part tables */
    BATREC_TEXLIST_PART = 0x178, /* texture list of the part overlays */
    BATREC_TEXLIST_MODEL = 0x2EC, /* texture list of the env-mapped model */
    BATREC_TEXLIST_BASE = 0x460  /* texture list of the base character */
};
#define CMCHAR_MODEL_TABLE G_CMCHAR_MODEL_TABLE   /* 8-byte entries, model pointer at +4, indexed by cfg s16 at +0xA */
#define CMCHAR_PART_TABLE  G_CMCHAR_PART_TABLE   /* 8-byte entries, part pointer at +4, indexed by cfg s16 at +0xC */
#define CMCHAR_TINT_TABLE  G_CMCHAR_TINT_TABLE   /* 8-byte entries, tinted part pointer at +4, indexed by cfg s16 at +0xC */
#define CMCHAR_TEXFLAG     0x1F          /* texture number/flag passed to Nj_SetTexNumAndFlag */

/** 80188688 PSO3_TCMCharacter_DrawCharacter (95 instructions). With fog off, if a battle slot is ready draw the
 * character, its env-mapped parts and the tinted overlay between matrix push/pop, then re-enable fog. */
void port_TCMCharacter_DrawCharacter(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* save r30/r31 in their frame slots */
    g_w32(ctx, sp + 8, saved_r30);
    g_w32(ctx, sp + 0xC, saved_r31);
    ctx->gpr[31] = self;
    /* draw without fog */
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    if (guest_call(ctx, PSO3_Battle_FindReadySlot, self) == 0) {
        g_w32(ctx, G_TCMCHAR_DRAWING_FLAG, 0);
    } else {
        /* flag: character is being drawn */
        g_w32(ctx, G_TCMCHAR_DRAWING_FLAG, 1);
        /* place the character: translate to its position, rotate, then draw the base model */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_TranslateV_80387300, 0, self + CMCHAR_POS);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, G_TCMCHAR_TURNTABLE_YAW));
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_CMCHAR_CUR_PART_REC) + BATREC_TEXLIST_BASE);
        guest_call(ctx, PSO3_TObjMotion_SetFlagAndDraw, self);
        /* env-mapped part 0x3A, attached to its joint matrix */
        u32 entry = guest_call(ctx, PSO3_TObjPlayer_GetEntry30_8005A6E8, self, 0x3A);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, entry);
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_CMCHAR_CUR_PART_REC) + BATREC_TEXLIST_MODEL);
        u32 cfg = g_u32(ctx, G_CMCHAR_CUR_PART_REC);
        u32 off = (u32)((s32)g_s16(ctx, cfg + BATREC_MODEL_INDEX) << 3);
        u32 model = g_u32(ctx, CMCHAR_MODEL_TABLE + off + 4);
        guest_call(ctx, PSO3_TObjPlayer_DrawEnvMapped_800CDBDC, model);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);

        /* optional second env-mapped part (joint 0x3B) from the table at 0x804D4B78 */
        cfg = g_u32(ctx, G_CMCHAR_CUR_PART_REC);
        off = (u32)((s32)g_s16(ctx, cfg + BATREC_PART_INDEX) << 3);
        u32 part = g_u32(ctx, CMCHAR_PART_TABLE + off + 4);
        ctx->gpr[30] = part;
        if (part != 0) {
            guest_call(ctx, PSO3_Nj_SetTexNumAndFlag_80186B14, CMCHAR_TEXFLAG);
            entry = guest_call(ctx, PSO3_TObjPlayer_GetEntry30_8005A6E8, self, 0x3B);
            guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, entry);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_CMCHAR_CUR_PART_REC) + BATREC_TEXLIST_PART);
            guest_call(ctx, PSO3_TObjPlayer_DrawEnvMapped_800CDBDC, part);
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            guest_call(ctx, PSO3_Nj_ResetTexNumAndFlag_80186AE8);
        }

        /* optional tinted overlay part (joint 0x3B) from the table at 0x804D4B28 */
        cfg = g_u32(ctx, G_CMCHAR_CUR_PART_REC);
        off = (u32)((s32)g_s16(ctx, cfg + BATREC_PART_INDEX) << 3);
        part = g_u32(ctx, CMCHAR_TINT_TABLE + off + 4);
        ctx->gpr[30] = part;
        if (part != 0) {
            guest_call(ctx, PSO3_Nj_SetTexNumAndFlag_80186B14, CMCHAR_TEXFLAG);
            entry = guest_call(ctx, PSO3_TObjPlayer_GetEntry30_8005A6E8, self, 0x3B);
            guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, entry);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_CMCHAR_CUR_PART_REC) + BATREC_TEXLIST_PART);
            guest_call(ctx, PSO3_ChrModel_DrawEnvMapTinted_Thunk, part, g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038));
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            guest_call(ctx, PSO3_Nj_ResetTexNumAndFlag_80186AE8);
        }
        /* pop the character matrix and turn fog back on */
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Constants, field offsets and stack slots for the character-making menus below. */
enum {   /* float / word constants in the r2 pool, as offsets BELOW r2 (CONST_POOL(-x)) */
    CP_F0_0        = 0x56B4,   /* f32 0.0 */
    CP_F0_1        = 0x5608,   /* f32 0.1 */
    CP_F0_1667     = 0x5698,   /* f32 0.1667: fade-in step */
    CP_F0_2        = 0x5628,   /* f32 0.2: pulse amplitude */
    CP_F0_25       = 0x5648,   /* f32 0.25: sine scale */
    CP_F0_33       = 0x56D8,   /* f32 0.33: fade start threshold */
    CP_F0_34       = 0x5634,   /* f32 0.34: slider fade length */
    CP_F0_35       = 0x559C,   /* f32 0.35: hint blink amplitude */
    CP_F0_6        = 0x562C,   /* f32 0.6: dimmed scale */
    CP_F0_66       = 0x56D0,   /* f32 0.66: fade end / second threshold */
    CP_F103        = 0x5630,   /* f32 103.0: slider x */
    CP_F113        = 0x55FC,   /* f32 113.0 */
    CP_F146        = 0x5640,   /* f32 146.0: first bar y */
    CP_F149        = 0x5618,   /* f32 149.0 */
    CP_F150        = 0x5674,   /* f32 150.0: slider y */
    CP_F152        = 0x55F8,   /* f32 152.0 */
    CP_F167        = 0x560C,   /* f32 167.0 */
    CP_F17         = 0x5624,   /* f32 17.0: slider x step */
    CP_F19         = 0x5598,   /* f32 19.0: hint y step */
    CP_F1_0        = 0x56D4,   /* f32 1.0 */
    CP_F1_1        = 0x5604,   /* f32 1.1 */
    CP_F20         = 0x55D8,   /* f32 20.0 */
    CP_F255        = 0x5600,   /* f32 255.0: max colour/alpha */
    CP_F299        = 0x561C,   /* f32 299.0 */
    CP_F305        = 0x5614,   /* f32 305.0 */
    CP_F324        = 0x5610,   /* f32 324.0 */
    CP_F347        = 0x5620,   /* f32 347.0 */
    CP_F376        = 0x55A0,   /* f32 376.0: name y */
    CP_F44         = 0x563C,   /* f32 44.0: bar y step */
    CP_F48         = 0x56BC,   /* f32 48.0 */
    CP_F56         = 0x5638,   /* f32 56.0: bar x */
    CP_F6          = 0x55C8,   /* f32 6.0 */
    CP_F604        = 0x55A4,   /* f32 604.0: right edge of the name box */
    CP_F75         = 0x5684,   /* f32 75.0 */
    CP_F9          = 0x56C0,   /* f32 9.0 */
    CP_FN0_0833    = 0x569C,   /* f32 -0.0833: fade-out step */
    CP_FN2_4375    = 0x56B0,   /* f32 -2.4375: depth passed to the apply function */
    CP_FN2_75      = 0x56B8,   /* f32 -2.75 */
    CP_U0FFFFFF    = 0x55A8,   /* word 0x00FFFFFF: colour RGB mask */
    CP_W2          = 0x56DC,   /* word 2 */
    CP_W3          = 0x56E0,   /* word 3 */
    CP_W5          = 0x56E4   /* word 5 */
};
#define CHARMAKE_MODE_OFF   (-0x4E7C)   /* r13 global: character-making mode 0, 1 or 2 (selects the hint/cursor setup) */
#define MAINMENU_SEEDED_OFF (-0x4E77)   /* r13 global byte: set once the main menu handler table is seeded */
#define HAIR_BAR_Y_TABLE       G_HAIR_BAR_Y_TABLE   /* 10 f32: bar y target by item count */
#define ASSIGN_BAR_Y_TABLE     G_ASSIGN_BAR_Y_TABLE   /* 10 f32: same values, for the assign menu */
#define HAIR_BAR_Y_START_TABLE G_HAIR_BAR_Y_START_TABLE   /* 4 f32: 0, 244, 244, 244 (bar y starts, by bar index) */
#define HAIR_SLIDER_RECT       G_HAIR_SLIDER_RECT   /* 8 f32: corner coordinates of the hair-colour sliders */
#define HAIR_SLIDER_COLORS     G_HAIR_SLIDER_COLORS   /* 4 words: ARGB colours FF000000, 00FF0000, 0000FF00, 80808000 */
#define F64_BIAS_SIGNED        G_AUTOMK_I2D_MAGIC   /* f64 0x4330000080000000: int to float bias for signed values */
#define ASSIGN_ICON_TABLE_A    G_ASSIGN_ICON_TABLE_A   /* icon words by slot: 41, 40, 39, 38 ... */
#define ASSIGN_ICON_TABLE_B    G_ASSIGN_ICON_TABLE_B   /* icon words by slot (7 entries): 33..38, 41 */
#define ASSIGN_PAGE_MARK_PARAMS G_ASSIGN_PAGE_MARK_PARAMS  /* 6 f32: page marker scale/colour (0.75, 0.75, 1.0, 0.5, ...) */
#define ASSIGN_HEADER_POS      G_ASSIGN_HEADER_POS   /* 2 f32 (56, 146): header position */
#define HAIR_PANEL_POS_TABLE   G_HAIR_PANEL_POS_TABLE   /* 2 f32 each (x, y): panel positions */
#define MAINMENU_STATE         G_CMM_TBL_HANDLERS   /* main menu static block: PTMF seed at +0x250, handler table at +0x268 */
enum { MAINMENU_PTMF_SEED = 0x250, MAINMENU_PTMF_TABLE = 0x268 };   /* offsets in MAINMENU_STATE */
enum {   /* character record edited by the costume menus (same names as obj_cmmain_menu.c / sys_init_73.c) */
    CHAR_HAIR_STYLE = 0x40,     /* s16 hair style (fifth appearance part) */
    AUTOREC_COLOUR_R = 0x42     /* s16 colour components start here */
};
enum {   /* TObjCMHairMenu fields */
    HAIR_CHAR = 0x1C,        /* character data object */
    HAIR_SELECTED = 0x24,    /* selected option */
    HAIR_ITEM_COUNT = 0x28,  /* number of items */
    HAIR_PHASE = 0x2C,       /* animation angle for the pulsing */
    HAIR_FADE = 0x34         /* f32 fade-in value (0 to 1) */
};
enum {   /* TObjCMHairMenu_Render stack slots (x/y f32 pairs and the colour strip build area) */
    HAIR_STK_TMP_COLOR_A = 0x8,
    HAIR_STK_TMP_COLOR_B = 0xC,
    HAIR_STK_PANEL_X = 0x10,
    HAIR_STK_PANEL_Y = 0x14,
    HAIR_STK_SLIDER_X = 0x18,
    HAIR_STK_SLIDER_Y = 0x1C,
    HAIR_STK_MARK_X = 0x20,
    HAIR_STK_MARK_Y = 0x24,
    HAIR_STK_BAR_SIZE_X = 0x28,
    HAIR_STK_BAR_SIZE_Y = 0x2C,
    HAIR_STK_BAR_X = 0x30,
    HAIR_STK_BAR_Y = 0x34,
    HAIR_STK_STRIP_POS = 0x38,
    HAIR_STK_STRIP_COLORS = 0x3C,
    HAIR_STK_STRIP_TEX = 0x40,
    HAIR_STK_COLOR_D = 0x48,
    HAIR_STK_COLOR_C = 0x4C,
    HAIR_STK_COLOR_B = 0x50,
    HAIR_STK_COLOR_A = 0x54,
    HAIR_STK_V0_X = 0x58,
    HAIR_STK_V0_Y = 0x5C,
    HAIR_STK_V1_X = 0x60,
    HAIR_STK_V1_Y = 0x64,
    HAIR_STK_V2_X = 0x68,
    HAIR_STK_V2_Y = 0x6C,
    HAIR_STK_V3_X = 0x70,
    HAIR_STK_V3_Y = 0x74,
    HAIR_STK_FCONV_HI = 0x78,
    HAIR_STK_FCONV_LO = 0x7C
};
enum {   /* TObjCMAssignMenu fields */
    ASSIGN_CHAR = 0x1C,
    ASSIGN_MODE = 0x24,
    ASSIGN_SLOT_COUNT = 0x30,
    ASSIGN_SLOT_MASK = 0x34,
    ASSIGN_PHASE = 0x38,
    ASSIGN_ANIM_TIME = 0x40,
    ASSIGN_BAR_COUNT = 0x44,
    ASSIGN_PAGE_COUNT = 0x48,   /* pages shown (page marker icon id offset) */
    ASSIGN_ROWS = 0x4C,         /* number of page rows */
    ASSIGN_SLIDER_COUNT = 0x50,
    ASSIGN_SLIDER_SELECTED = 0x54
};
enum { ICONS_STK_POS_X = 0x8, ICONS_STK_POS_Y = 0xC };   /* DrawSlotIcons A/B: running icon position */
enum {   /* TObjCMAssignMenu_Render stack slots */
    ASSIGN_STK_ARROW_X = 0x8,
    ASSIGN_STK_ARROW_Y = 0xC,
    ASSIGN_STK_SLIDER_X = 0x10,
    ASSIGN_STK_SLIDER_Y = 0x14,
    ASSIGN_STK_BAR_SIZE_X = 0x18,
    ASSIGN_STK_BAR_SIZE_Y = 0x1C,
    ASSIGN_STK_BAR_X = 0x20,
    ASSIGN_STK_BAR_Y = 0x24
};
enum {   /* TObjCMMainMenu fields */
    MAINMENU_CHAR = 0x1C,
    MAINMENU_PAGE_LIST = 0x24,
    MAINMENU_PAGE_INDEX = 0x2C,
    MAINMENU_BLINK_PHASE = 0x34,
    MAINMENU_NAME_ALPHA = 0x44,
    MAINMENU_CHILDREN = 0x50
};
enum { NAME_STK_FCONV_HI = 0x8, NAME_STK_FCONV_LO = 0xC };   /* DrawCharName: int to float conversion scratch */
enum {   /* DrawHintsAndCursor stack slots */
    HINTS_STK_FCONV_HI = 0x20, HINTS_STK_FCONV_LO = 0x24,   /* int to float conversion scratch */
    HINTS_STK_PARAM_SPECIAL = 0x14, HINTS_STK_PARAM_NOCHAR = 0x18, HINTS_STK_PARAM_DEFAULT = 0x10,
    HINTS_STK_PARAM_MODE1 = 0xC, HINTS_STK_PARAM_MODE2 = 0x8   /* cursor-table parameters by mode */
};
enum { MMR_STK_SEED = 0x8, MMR_STK_PTMF = 0x14 };   /* MainMenu_Render: PTMF seed copy, selected handler copy */

/** 8018C09C PSO3_TObjCMHairMenu_Render (460 instructions). Draws the hair menu: fading overlays, four option bars, the name strips and the hair-colour sliders. */
void port_TObjCMHairMenu_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gpr[9];
    double saved_fpr[9], saved_ps1[9];
    for (unsigned k = 0; k < 9; k++) { saved_gpr[k] = ctx->gpr[23 + k]; saved_fpr[k] = ctx->fpr[23 + k]; saved_ps1[k] = ctx->ps1[23 + k]; }
    const u32 sp = port_frame_enter(ctx, 0x140);
    for (unsigned k = 0; k < 9; k++) port_save_fpr(ctx, sp + 0xB0 + 0x10 * k, 23 + k);

    /* pulse factor (f27 = min(1, 0.25 * sin(phase) + character value)) used to brighten the selected item */
    ctx->gpr[25] = self;
    {
        const u32 obj = g_u32(ctx, self + HAIR_CHAR);
        const u32 ang = g_u32(ctx, self + HAIR_PHASE);
        ctx->gpr[27] = (u32)(s32)g_s16(ctx, obj + CHAR_HAIR_STYLE);
        guest_call(ctx, PSO3_Nj_Sin_80384780, ang << 10);
    }
    q62_g1_lfs(ctx, 2, CONST_POOL(-CP_F0_25));
    q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F1_0));
    fmadds_to_fpr(ctx, 27, 2, 1, 0);
    if (Q62G1_F(27) > Q62G1_F(0)) Q62G1_F(27) = Q62G1_F(0);

    /* f31 = bar y target for this item count (index clamped to 0..9) from the table */
    {
        s32 idx = (s32)g_u32(ctx, self + HAIR_ITEM_COUNT) - 1;
        if (idx < 0) idx = 0;
        else if (idx >= 10) idx = 9;
        ctx->gpr[0] = (u32)idx << 2;
        q62_g1_lfs(ctx, 2, self + HAIR_FADE);
        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_F0_33));
        ctx->gpr[3] = HAIR_BAR_Y_TABLE /* lis -0x7fc0; addi 0x7d6c */;
        set_fpr(ctx, 31, g_f32(ctx, ctx->gpr[3] + ctx->gpr[0]));
    }

    /* section 1: the four sliding bars, only while the fade value is above the first threshold */
    if (!(Q62G1_F(2) <= Q62G1_F(1))) {
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F0_66));
        if (Q62G1_F(2) >= Q62G1_F(0)) q62_g1_lfs(ctx, 26, CONST_POOL(-CP_F1_0));
        else { q62_g1_fsubs(ctx, 0, 2, 1); q62_g1_fdivs(ctx, 26, 0, 1); }
        q62_g1_lfs(ctx, 28, CONST_POOL(-CP_F75));
        ctx->gpr[24] = 0;
        q62_g1_lfs(ctx, 29, CONST_POOL(-CP_F1_0));
        ctx->gpr[23] = 0;
        q62_g1_fsubs(ctx, 0, 31, 28);
        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_F146));
        write_f32(ctx, sp + HAIR_STK_BAR_SIZE_Y, Q62G1_F(29));
        q62_g1_lfs(ctx, 24, CONST_POOL(-CP_F48));
        fmadds_to_fpr(ctx, 30, 26, 0, 28);
        write_f32(ctx, sp + HAIR_STK_BAR_Y, Q62G1_F(1));
        q62_g1_lfs(ctx, 25, CONST_POOL(-CP_F44));
        do {
            ctx->gpr[26] = 0;
            if (ctx->gpr[24] == 0) Q62G1_F(23) = Q62G1_F(30);
            else {
                ctx->gpr[3] = HAIR_BAR_Y_START_TABLE /* lis -0x7fc0; addi 0x7d94 */;
                q62_g1_lfs(ctx, 1, CONST_POOL(-CP_F75));
                q62_g1_lfs(ctx, 0, ctx->gpr[3] + ctx->gpr[23]);
                q62_g1_fsubs(ctx, 0, 0, 1);
                fmadds_to_fpr(ctx, 23, 26, 0, 1);
            }
            write_f32(ctx, sp + HAIR_STK_BAR_X, Q62G1_F(28));
            if ((s32)ctx->gpr[24] == (s32)g_u32(ctx, self + HAIR_SELECTED)) {
                ctx->gpr[26] = 2;
                guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + HAIR_PHASE) << 10);
                q62_g1_lfs(ctx, 2, CONST_POOL(-CP_F9));
                q62_g1_lfs(ctx, 0, sp + HAIR_STK_BAR_X);
                fmadds_to_fpr(ctx, 0, 2, 1, 0);
                write_f32(ctx, sp + HAIR_STK_BAR_X, Q62G1_F(0));
            }
            q62_g1_lfs(ctx, 0, sp + HAIR_STK_BAR_X);
            q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_75));
            q62_g1_fsubs(ctx, 0, 23, 0);
            q62_g1_fdivs(ctx, 0, 0, 24);
            write_f32(ctx, sp + HAIR_STK_BAR_SIZE_X, Q62G1_F(0));
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterialViaThunk2, ctx->gpr[26] + 6, sp + HAIR_STK_BAR_X, sp + HAIR_STK_BAR_SIZE_X);
            write_f32(ctx, sp + HAIR_STK_BAR_X, Q62G1_F(23));
            q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_75));
            write_f32(ctx, sp + HAIR_STK_BAR_SIZE_X, Q62G1_F(29));
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterialViaThunk2, ctx->gpr[26] + 7, sp + HAIR_STK_BAR_X, sp + HAIR_STK_BAR_SIZE_X);
            q62_g1_lfs(ctx, 0, sp + HAIR_STK_BAR_Y);
            ctx->gpr[24] += 1;
            ctx->gpr[23] += 4;
            q62_g1_fadds(ctx, 0, 0, 25);
            write_f32(ctx, sp + HAIR_STK_BAR_Y, Q62G1_F(0));
        } while ((s32)ctx->gpr[24] < 4);
    }

    /* section 2: the four highlight marks */
    q62_g1_lfs(ctx, 1, self + HAIR_FADE);
    q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F0_0));
    if (!(Q62G1_F(1) <= Q62G1_F(0))) {
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F0_33));
        if (Q62G1_F(1) >= Q62G1_F(0)) q62_g1_lfs(ctx, 23, CONST_POOL(-CP_F1_0));
        else q62_g1_fdivs(ctx, 23, 1, 0);
        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_F56));
        ctx->gpr[23] = 0;
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F146));
        write_f32(ctx, sp + HAIR_STK_MARK_X, Q62G1_F(1));
        q62_g1_lfs(ctx, 26, CONST_POOL(-CP_F44));
        write_f32(ctx, sp + HAIR_STK_MARK_Y, Q62G1_F(0));
        do {
            ctx->gpr[0] = g_u32(ctx, self + HAIR_SELECTED);
            ctx->gpr[3] = 0;
            if ((s32)ctx->gpr[23] == (s32)ctx->gpr[0]) ctx->gpr[3] = (u32)-1;
            Q62G1_F(2) = Q62G1_F(23);
            q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_4375));
            ctx->gpr[3] += 1;
            guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[3], sp + HAIR_STK_MARK_X);
            q62_g1_lfs(ctx, 0, sp + HAIR_STK_MARK_Y);
            ctx->gpr[23] += 1;
            q62_g1_fadds(ctx, 0, 0, 26);
            write_f32(ctx, sp + HAIR_STK_MARK_Y, Q62G1_F(0));
        } while ((s32)ctx->gpr[23] < 4);
    }

    /* section 3: the hair-colour panel and sliders */
    q62_g1_lfs(ctx, 1, self + HAIR_FADE);
    q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F0_66));
    if (!(Q62G1_F(1) <= Q62G1_F(0))) {
        q62_g1_fsubs(ctx, 3, 1, 0);
        q62_g1_lfs(ctx, 2, CONST_POOL(-CP_F0_34));
        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_F103));
        ctx->gpr[23] = 0;
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F150));
        q62_g1_fdivs(ctx, 26, 3, 2);
        write_f32(ctx, sp + HAIR_STK_SLIDER_X, Q62G1_F(1));
        q62_g1_lfs(ctx, 29, CONST_POOL(-CP_F17));
        write_f32(ctx, sp + HAIR_STK_SLIDER_Y, Q62G1_F(0));
        q62_g1_fmuls(ctx, 28, 26, 26);
        for (;;) {
            ctx->gpr[0] = g_u32(ctx, self + HAIR_ITEM_COUNT);
            if (!((s32)ctx->gpr[23] < (s32)ctx->gpr[0])) break;
            ctx->gpr[3] = g_u32(ctx, self + HAIR_SELECTED);
            Q62G1_F(23) = Q62G1_F(28);
            ctx->gpr[24] = 0x1F;
            if (ctx->gpr[3] != 0) {
                q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F0_6));
                q62_g1_fmuls(ctx, 23, 28, 0);
            }
            if ((s32)ctx->gpr[23] == (s32)ctx->gpr[27]) {
                ctx->gpr[0] = g_u32(ctx, G_CMCHAR_LOAD_STATE);
                ctx->gpr[24] = 0x20;
                if (ctx->gpr[0] == 2) {
                    if (ctx->gpr[3] == 0) q62_g1_fmuls(ctx, 23, 23, 27);
                } else {
                    ctx->gpr[0] = g_u32(ctx, self + HAIR_PHASE);
                    guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[0] << 12);
                    guest_call(ctx, PSO3_fabsf_80013FE8);
                    q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F0_2));
                    fmadds_to_fpr(ctx, 0, 0, 1, 0);
                    q62_g1_fmuls(ctx, 23, 23, 0);
                }
            }
            Q62G1_F(2) = Q62G1_F(23);
            q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_4375));
            guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[24], sp + HAIR_STK_SLIDER_X);
            q62_g1_lfs(ctx, 0, sp + HAIR_STK_SLIDER_X);
            ctx->gpr[23] += 1;
            q62_g1_fadds(ctx, 0, 0, 29);
            write_f32(ctx, sp + HAIR_STK_SLIDER_X, Q62G1_F(0));
        }
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F347));
        Q62G1_F(24) = Q62G1_F(28);
        ctx->gpr[0] = g_u32(ctx, self + HAIR_SELECTED);
        q62_g1_fsubs(ctx, 23, 31, 0);
        if (ctx->gpr[0] == 0) q62_g1_fmuls(ctx, 2, 28, 27);
        else {
            q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F0_6));
            q62_g1_fmuls(ctx, 2, 28, 0);
            Q62G1_F(24) = Q62G1_F(2);
        }
        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_F299));
        ctx->gpr[3] = ctx->gpr[27] + 0x14;
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F149));
        q62_g1_fadds(ctx, 3, 1, 23);
        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_4375));
        write_f32(ctx, sp + HAIR_STK_PANEL_Y, Q62G1_F(0));
        write_f32(ctx, sp + HAIR_STK_PANEL_X, Q62G1_F(3));
        guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[3], sp + HAIR_STK_PANEL_X);

        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_F305));
        Q62G1_F(2) = Q62G1_F(24);
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F150));
        q62_g1_fadds(ctx, 3, 1, 23);
        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_4375));
        write_f32(ctx, sp + HAIR_STK_PANEL_Y, Q62G1_F(0));
        ctx->gpr[3] = 0x1E;
        write_f32(ctx, sp + HAIR_STK_PANEL_X, Q62G1_F(3));
        guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, 0x1E, sp + HAIR_STK_PANEL_X);

        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_F324));
        Q62G1_F(2) = Q62G1_F(24);
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F167));
        q62_g1_fadds(ctx, 3, 1, 23);
        q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_4375));
        write_f32(ctx, sp + HAIR_STK_PANEL_Y, Q62G1_F(0));
        write_f32(ctx, sp + HAIR_STK_PANEL_X, Q62G1_F(3));
        ctx->gpr[3] = g_u32(ctx, self + HAIR_ITEM_COUNT) + 0x13;
        guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[3], sp + HAIR_STK_PANEL_X);

        /* three more items (ids 16 to 18): position per item from the table (8 bytes each), scaled by the pulse when selected */
        ctx->gpr[23] = HAIR_PANEL_POS_TABLE /* lis -0x7fba; addi 0x5640 */;
        q62_g1_lfs(ctx, 29, CONST_POOL(-CP_F0_6));
        ctx->gpr[24] = 1;
        do {
            ctx->gpr[0] = g_u32(ctx, self + HAIR_SELECTED);
            if ((s32)ctx->gpr[24] == (s32)ctx->gpr[0]) q62_g1_fmuls(ctx, 2, 28, 27);
            else q62_g1_fmuls(ctx, 2, 28, 29);
            ctx->gpr[0] = ctx->gpr[24] - 1;
            q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_4375));
            ctx->gpr[0] <<= 3;
            ctx->gpr[3] = ctx->gpr[24] + 0xF;
            ctx->gpr[4] = ctx->gpr[23] + ctx->gpr[0];
            guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[3], ctx->gpr[4]);
            ctx->gpr[24] += 1;
        } while ((s32)ctx->gpr[24] < 4);

        /* strips are drawn with the fullscreen view reset, then restored with ApplyScreenShift at the end */
        guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8);
        guest_call(ctx, PSO3_TObjCMName_GetGlobalFloat74B8);
        q62_g1_lfs(ctx, 0, CONST_POOL(-CP_F255));
        ctx->gpr[30] = HAIR_SLIDER_RECT /* lis -0x7fc0; addi 0x7da4 */;
        q62_g1_lfs(ctx, 2, ctx->gpr[30] + 4);
        q62_g1_fmuls(ctx, 27, 0, 26);
        q62_g1_lfs(ctx, 0, ctx->gpr[30] + 0xC);
        ctx->gpr[3] = HAIR_SLIDER_COLORS /* lis -0x7fc0; addi 0x7dc4 */;
        ctx->gpr[4] = g_u32(ctx, ctx->gpr[3] + 0xC);
        ctx->gpr[7] = sp + HAIR_STK_V0_X;
        q62_g1_fsubs(ctx, 4, 0, 2);
        q62_g1_lfs(ctx, 7, CONST_POOL(-CP_F0_1));
        q62_g1_fctiwz0_stfd(ctx, 27, sp + HAIR_STK_FCONV_HI);                        /* fctiwz f0,f27 ... stfd f0,0x78(r1) (the store comes later; same data) */
        q62_g1_lfs(ctx, 5, CONST_POOL(-CP_F1_1));
        Q62G1_F(28) = Q62G1_F(1);
        fmadds_to_fpr(ctx, 3, 7, 4, 2);
        fmadds_to_fpr(ctx, 2, 5, 4, 2);
        q62_g1_lfs(ctx, 8, CONST_POOL(-CP_F44));
        ctx->gpr[6] = sp + HAIR_STK_COLOR_D;
        q62_g1_lfs(ctx, 9, ctx->gpr[30]);
        q62_g1_lfs(ctx, 0, ctx->gpr[30] + 8);
        ctx->gpr[5] = 0;
        ctx->gpr[29] = sp + HAIR_STK_COLOR_A;
        q62_g1_fsubs(ctx, 10, 0, 9);
        q62_g1_lfs(ctx, 11, ctx->gpr[30] + 0x18);
        q62_g1_lfs(ctx, 4, ctx->gpr[30] + 0x10);
        q62_g1_fmuls(ctx, 1, 3, 28);
        write_f32(ctx, sp + HAIR_STK_V3_Y, Q62G1_F(3));
        q62_g1_fmuls(ctx, 0, 2, 28);
        q62_g1_fsubs(ctx, 12, 4, 11);
        write_f32(ctx, sp + HAIR_STK_V0_Y, Q62G1_F(3));
        fmadds_to_fpr(ctx, 6, 7, 10, 9);
        ctx->gpr[0] = g_u32(ctx, sp + HAIR_STK_FCONV_LO);
        fmadds_to_fpr(ctx, 4, 5, 10, 9);
        write_f32(ctx, sp + HAIR_STK_V2_Y, Q62G1_F(2));
        fmadds_to_fpr(ctx, 3, 5, 12, 11);
        write_f32(ctx, sp + HAIR_STK_V1_Y, Q62G1_F(2));
        fmadds_to_fpr(ctx, 2, 7, 12, 11);
        ctx->gpr[3] = ctx->gpr[29];
        g_w32(ctx, sp + HAIR_STK_TMP_COLOR_B, ctx->gpr[4]);
        q62_g1_fmuls(ctx, 26, 8, 28);
        g_w32(ctx, sp + HAIR_STK_STRIP_POS, ctx->gpr[7]);
        ctx->gpr[4] = sp + HAIR_STK_TMP_COLOR_B;
        g_w32(ctx, sp + HAIR_STK_STRIP_COLORS, ctx->gpr[6]);
        g_w32(ctx, sp + HAIR_STK_STRIP_TEX, ctx->gpr[5]);
        write_f32(ctx, sp + HAIR_STK_V0_X, Q62G1_F(6));
        write_f32(ctx, sp + HAIR_STK_V1_X, Q62G1_F(4));
        write_f32(ctx, sp + HAIR_STK_V2_X, Q62G1_F(3));
        write_f32(ctx, sp + HAIR_STK_V3_X, Q62G1_F(2));
        write_f32(ctx, sp + HAIR_STK_V0_Y, Q62G1_F(1));
        write_f32(ctx, sp + HAIR_STK_V1_Y, Q62G1_F(0));
        write_f32(ctx, sp + HAIR_STK_V2_Y, Q62G1_F(0));
        write_f32(ctx, sp + HAIR_STK_V3_Y, Q62G1_F(1));
        g_w8(ctx, sp + HAIR_STK_TMP_COLOR_B + 3, ctx->gpr[0]);
        ctx->gpr[3] = guest_call(ctx, PSO3_Struct_CopyWord_800FC1F4, ctx->gpr[29], sp + HAIR_STK_TMP_COLOR_B);
        ctx->gpr[28] = sp + HAIR_STK_COLOR_B;
        ctx->gpr[3] = guest_call(ctx, PSO3_Struct_CopyWord_800FC1F4, ctx->gpr[28], ctx->gpr[3]);
        ctx->gpr[27] = sp + HAIR_STK_COLOR_C;
        ctx->gpr[3] = guest_call(ctx, PSO3_Struct_CopyWord_800FC1F4, ctx->gpr[27], ctx->gpr[3]);
        ctx->gpr[3] = guest_call(ctx, PSO3_Struct_CopyWord_800FC1F4, sp + HAIR_STK_COLOR_D, ctx->gpr[3]);
        ctx->gpr[23] = 0;
        do {
            q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_75));
            guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D_800FC024, sp + HAIR_STK_STRIP_POS, 4, 6);
            q62_g1_lfs(ctx, 0, sp + HAIR_STK_V0_Y);
            ctx->gpr[23] += 1;
            q62_g1_lfs(ctx, 2, sp + HAIR_STK_V1_Y);
            q62_g1_fadds(ctx, 3, 0, 26);
            q62_g1_lfs(ctx, 1, sp + HAIR_STK_V2_Y);
            q62_g1_lfs(ctx, 0, sp + HAIR_STK_V3_Y);
            q62_g1_fadds(ctx, 2, 2, 26);
            q62_g1_fadds(ctx, 1, 1, 26);
            q62_g1_fadds(ctx, 0, 0, 26);
            write_f32(ctx, sp + HAIR_STK_V0_Y, Q62G1_F(3));
            write_f32(ctx, sp + HAIR_STK_V1_Y, Q62G1_F(2));
            write_f32(ctx, sp + HAIR_STK_V2_Y, Q62G1_F(1));
            write_f32(ctx, sp + HAIR_STK_V3_Y, Q62G1_F(0));
        } while ((s32)ctx->gpr[23] < 3);

        q62_g1_lfs(ctx, 30, CONST_POOL(-CP_F255));
        q62_g1_lfs(ctx, 31, CONST_POOL(-CP_F0_0));
        ctx->gpr[26] = 0;
        ctx->gpr[3] = G_INITIAL_STACK;
        Q62G1_F(29) = read_f64(ctx, F64_BIAS_SIGNED /* lis -0x7fc0; lfd 0x7e10 */);
        ctx->gpr[24] = 0;
        ctx->gpr[23] = 0;
        ctx->gpr[31] = 0x43300000u;
        do {
            ctx->gpr[3] = g_u32(ctx, self + HAIR_CHAR);
            ctx->gpr[0] = ctx->gpr[23] + AUTOREC_COLOUR_R;
            g_w32(ctx, sp + HAIR_STK_FCONV_HI, ctx->gpr[31]);
            ctx->gpr[0] = (u32)(s32)g_s16(ctx, ctx->gpr[3] + ctx->gpr[0]);
            ctx->gpr[0] ^= 0x80000000u;
            g_w32(ctx, sp + HAIR_STK_FCONV_LO, ctx->gpr[0]);
            Q62G1_F(0) = read_f64(ctx, sp + HAIR_STK_FCONV_HI);
            q62_g1_fsubs(ctx, 0, 0, 29);
            q62_g1_fdivs(ctx, 6, 0, 30);
            if (!(Q62G1_F(31) == Q62G1_F(6))) {
                ctx->gpr[5] = ctx->gpr[26] ^ 0x80000000u;
                ctx->gpr[7] = HAIR_SLIDER_RECT /* lis -0x7fc0; addi 0x7da4 */;
                ctx->gpr[3] = 0x43300000u;
                q62_g1_lfs(ctx, 5, ctx->gpr[7]);
                ctx->gpr[4] = G_INITIAL_STACK;
                q62_g1_lfs(ctx, 4, ctx->gpr[30] + 8);
                ctx->gpr[6] = F64_BIAS_SIGNED /* lis -0x7fc0; addi 0x7e10 */;
                q62_g1_lfs(ctx, 1, ctx->gpr[30] + 0x10);
                ctx->gpr[0] = 4;
                q62_g1_lfs(ctx, 0, ctx->gpr[30] + 0x18);
                ctx->gpr[4] = sp + HAIR_STK_V0_X;
                q62_g1_fsubs(ctx, 3, 1, 4);
                g_w32(ctx, sp + HAIR_STK_FCONV_LO, ctx->gpr[5]);
                q62_g1_fsubs(ctx, 2, 0, 5);
                Q62G1_F(1) = read_f64(ctx, ctx->gpr[6]);
                g_w32(ctx, sp + HAIR_STK_FCONV_HI, ctx->gpr[3]);
                ctx->gpr[3] = 0;
                Q62G1_F(0) = read_f64(ctx, sp + HAIR_STK_FCONV_HI);
                fmadds_to_fpr(ctx, 3, 6, 3, 4);
                fmadds_to_fpr(ctx, 2, 6, 2, 5);
                write_f32(ctx, sp + HAIR_STK_V0_X, Q62G1_F(5));
                q62_g1_fsubs(ctx, 0, 0, 1);
                write_f32(ctx, sp + HAIR_STK_V1_X, Q62G1_F(4));
                q62_g1_fmuls(ctx, 1, 0, 26);
                write_f32(ctx, sp + HAIR_STK_V2_X, Q62G1_F(3));
                write_f32(ctx, sp + HAIR_STK_V3_X, Q62G1_F(2));
                for (unsigned n = 0; n < 4; n++) {                      /* mtctr 4; bdnz */
                    ctx->gpr[5] = ctx->gpr[7] + ctx->gpr[3];
                    ctx->gpr[0] = ctx->gpr[3] + 4;
                    q62_g1_lfs(ctx, 0, ctx->gpr[5] + 4);
                    ctx->gpr[3] += 8;
                    fmadds_to_fpr(ctx, 0, 28, 0, 1);
                    write_f32(ctx, ctx->gpr[4] + ctx->gpr[0], Q62G1_F(0));
                }
                q62_g1_fctiwz0_stfd(ctx, 27, sp + HAIR_STK_FCONV_HI);                /* fctiwz f0,f27; stfd f0,0x78(r1) */
                ctx->gpr[3] = G_INITIAL_STACK;
                ctx->gpr[4] = HAIR_SLIDER_COLORS /* lis -0x7fc0; addi 0x7dc4 */;
                ctx->gpr[3] = ctx->gpr[29];
                ctx->gpr[0] = g_u32(ctx, ctx->gpr[4] + ctx->gpr[24]);
                ctx->gpr[4] = sp + HAIR_STK_TMP_COLOR_A;
                g_w32(ctx, sp + HAIR_STK_TMP_COLOR_A, ctx->gpr[0]);
                ctx->gpr[0] = g_u32(ctx, sp + HAIR_STK_FCONV_LO);
                g_w8(ctx, sp + HAIR_STK_TMP_COLOR_A + 3, ctx->gpr[0]);
                ctx->gpr[3] = guest_call(ctx, PSO3_Struct_CopyWord_800FC1F4, ctx->gpr[3], ctx->gpr[4]);
                ctx->gpr[3] = guest_call(ctx, PSO3_Struct_CopyWord_800FC1F4, ctx->gpr[28], ctx->gpr[3]);
                ctx->gpr[3] = guest_call(ctx, PSO3_Struct_CopyWord_800FC1F4, ctx->gpr[27], ctx->gpr[3]);
                ctx->gpr[3] = guest_call(ctx, PSO3_Struct_CopyWord_800FC1F4, sp + HAIR_STK_COLOR_D, ctx->gpr[3]);
                q62_g1_lfs(ctx, 1, CONST_POOL(-CP_FN2_4375));
                guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D_800FC024, sp + HAIR_STK_STRIP_POS, 4, 6);
            }
            ctx->gpr[26] += 1;
            ctx->gpr[23] += 2;
            ctx->gpr[24] += 4;
        } while ((s32)ctx->gpr[26] < 3);
        guest_call(ctx, PSO3_Gx_ApplyScreenShift_8001E674);
    }

    for (unsigned k = 0; k < 9; k++) { ctx->gpr[23 + k] = saved_gpr[k]; ctx->fpr[23 + k] = saved_fpr[k]; ctx->ps1[23 + k] = (double)(float)saved_ps1[k]; }
    port_frame_leave(ctx, 0x140);
}

/** 8018CBDC PSO3_TObjCMAssignMenu_DrawSlotIconsA (58 instructions). When the animation time (+0x40) exceeds the
 * start threshold, step through the set bits of the slot mask (+0x34) for each of the +0x30 slots and call
 * ApplyIfAboveThreshold with a per-slot x position that advances by a constant. */
void port_TObjCMAssignMenu_DrawSlotIconsA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_ps30 = ctx->ps1[30], saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, sp + 0x40, 31);
    port_save_fpr(ctx, sp + 0x30, 30);
    g_w32(ctx, sp + 0x1C, saved_r27);
    g_w32(ctx, sp + 0x20, saved_r28);
    g_w32(ctx, sp + 0x24, saved_r29);
    g_w32(ctx, sp + 0x28, saved_r30);
    g_w32(ctx, sp + 0x2C, saved_r31);
    ctx->gpr[27] = self;
    const float thresh = g_f32(ctx, GUEST_R2 - CP_F0_66);
    const float t = g_f32(ctx, self + ASSIGN_ANIM_TIME);
    set_fpr(ctx, 0, thresh);
    set_fpr(ctx, 1, t);
    /* fcmpo f1,f0; cror eq = lt|eq; beq: skip when t < thresh or t == thresh (NaN does not skip) */
    if (!(t < thresh || t == thresh)) {
        const float d = (float)((double)t - (double)thresh);
        set_fpr(ctx, 3, d);
        float f2 = g_f32(ctx, GUEST_R2 - CP_F0_34);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_F113));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F152));
        ctx->gpr[3] = G_INITIAL_STACK; /* lis r3, -0x7fc0 */
        const u32 table = ASSIGN_ICON_TABLE_A; /* lis -0x7fc0; addi 0x7d4c */
        ctx->gpr[30] = table;
        f2 = (float)((double)d / (double)f2);
        set_fpr(ctx, 2, f2);
        write_f32(ctx, sp + ICONS_STK_POS_X, g_f32(ctx, GUEST_R2 - CP_F113));
        const float step = g_f32(ctx, GUEST_R2 - CP_F17);
        set_fpr(ctx, 31, step);
        u32 off = 0;                 /* r31 */
        write_f32(ctx, sp + ICONS_STK_POS_Y, g_f32(ctx, GUEST_R2 - CP_F152));
        u32 bit = 1;                 /* r29 */
        const float f30 = (float)((double)f2 * (double)f2);
        set_fpr(ctx, 30, f30);
        s32 index = 0;               /* r28 */
        ctx->gpr[31] = off; ctx->gpr[29] = bit; ctx->gpr[28] = index;
        while (index < g_s32(ctx, self + ASSIGN_SLOT_COUNT)) {
            u32 mask = g_u32(ctx, self + ASSIGN_SLOT_MASK);
            ctx->gpr[3] = mask;
            while ((bit & mask) == 0) {
                bit <<= 1;
                off += 4;
            }
            set_fpr(ctx, 2, f30);
            const u32 target = g_u32(ctx, table + off);
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_FN2_4375));
            ctx->gpr[29] = bit; ctx->gpr[31] = off; ctx->gpr[28] = (u32)index;
            guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, target, sp + ICONS_STK_POS_X);
            const float x = g_f32(ctx, sp + ICONS_STK_POS_X);
            bit <<= 1;
            off += 4;
            index++;
            write_f32(ctx, sp + ICONS_STK_POS_X, (float)((double)x + (double)step));
            ctx->gpr[29] = bit; ctx->gpr[31] = off; ctx->gpr[28] = (u32)index;
        }
    }
    ctx->fpr[30] = saved_f30;
    ctx->ps1[30] = q62_g5_ps1_after_psq(saved_ps30);
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = q62_g5_ps1_after_psq(saved_ps31);
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 8018CCC4 PSO3_TObjCMAssignMenu_DrawSlotIconsB (63 instructions). For each set slot bit draw an icon via the menu apply function while advancing the x position. */
void port_TObjCMAssignMenu_DrawSlotIconsB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_ps30 = ctx->ps1[30], saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[27] = self;
    const float limit = g_f32(ctx, GUEST_R2 - CP_F0_66);
    const float cur = g_f32(ctx, self + ASSIGN_ANIM_TIME);
    set_fpr(ctx, 0, limit);
    set_fpr(ctx, 1, cur);
    /* only draw once the animation time passes the 0.66 threshold */
    if (!(cur <= limit)) { /* fcmpo + cror lt|eq + beq: skipped only when cur <= limit */
        const float f3 = (float)(cur - limit);
        const float f2 = (float)(f3 / g_f32(ctx, GUEST_R2 - CP_F0_34));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_F113));
        const float x0 = g_f32(ctx, GUEST_R2 - CP_F113), x1 = g_f32(ctx, GUEST_R2 - CP_F152);
        set_fpr(ctx, 0, x1);
        u32 slot = 0, offs = 0, bit = 1, n = 0;
        ctx->gpr[30] = 0; ctx->gpr[31] = 0;
        const float step = g_f32(ctx, GUEST_R2 - CP_F17);
        set_fpr(ctx, 31, step);
        ctx->gpr[29] = 1; ctx->gpr[28] = 0;
        write_f32(ctx, sp + ICONS_STK_POS_X, x0);
        write_f32(ctx, sp + ICONS_STK_POS_Y, x1);
        const float sq = (float)(f2 * f2);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 30, sq);
        while ((s32)n < g_s32(ctx, self + ASSIGN_SLOT_COUNT)) {
            const u32 flags = g_u32(ctx, self + ASSIGN_SLOT_MASK);
            ctx->gpr[3] = flags;
            while ((bit & flags) == 0) { bit <<= 1; slot++; offs += 4; }
            if ((s32)slot < 7) {
                set_fpr(ctx, 2, sq);
                set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_FN2_4375));
                const u32 arg = g_u32(ctx, ASSIGN_ICON_TABLE_B /* lis -0x7fc0; addi 0x7d30 */ + offs);
                ctx->gpr[28] = n; ctx->gpr[29] = bit; ctx->gpr[30] = slot; ctx->gpr[31] = offs;
                guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, arg, sp + ICONS_STK_POS_X);
            }
            const float pos = g_f32(ctx, sp + ICONS_STK_POS_X);
            bit <<= 1; offs += 4; slot++;
            set_fpr(ctx, 0, (float)(pos + step));
            n++;
            write_f32(ctx, sp + ICONS_STK_POS_X, (float)(pos + step));
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = saved_ps30; ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_ps31;
    port_frame_leave(ctx, 0x50);
}

/* CharData fields (named in readability round 3). */
enum {
    CHARDATA_FLAGS = 0x34,   /* u32 flags of the character data (bit 0x10 picks the row-1 variant) */
};

/** 8018CFA4 PSO3_TObjCMAssignMenu_Render (227 instructions). Draws the page rows, the pulsing highlight/overlay fades and the slot icons of the assign menu. */
void port_TObjCMAssignMenu_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    double saved_fpr[4], saved_ps1[4];
    for (int i = 0; i < 4; i++) { saved_fpr[i] = ctx->fpr[28 + i]; saved_ps1[i] = ctx->ps1[28 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x80);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjCMAssignMenu_DrawPageRows, self);
    ctx->gpr[0] = g_u32(ctx, self + ASSIGN_PHASE);
    guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[0] << 10);
    q62_g2_lfs2(ctx, 2, CP_F0_25);
    q62_g2_lfs2(ctx, 0, CP_F1_0);
    /* pulse factor f31 = min(1, 0.25 * sin(phase) + 1) */
    fmadds_to_fpr(ctx, 31, 2, 1, 0);                                /* fmadds f31, f2, f1, f0 */
    if (ctx->fpr[31] > ctx->fpr[0]) ctx->fpr[31] = ctx->fpr[0];   /* fcmpo f31,f0; ble skip; fmr f31,f0 */
    s32 idx = (s32)(g_u32(ctx, self + ASSIGN_BAR_COUNT) - 1);           /* addic. r0, r3, -1 */
    if (idx >= 0) { if (idx >= 10) idx = 9; }
    else idx = 0;
    /* bar y target by bar count and the pulse; draw the two overlay fades (materials 8 and 9) once past 0.33 */
    set_fpr(ctx, 2, g_f32(ctx, self + ASSIGN_ANIM_TIME));
    ctx->gpr[3] = ASSIGN_BAR_Y_TABLE;                              /* lis -0x7fc0; addi 0x7cf0 */
    q62_g2_lfs2(ctx, 1, CP_F0_33);
    set_fpr(ctx, 30, g_f32(ctx, ASSIGN_BAR_Y_TABLE + (u32)idx * 4));  /* lfsx f30, r3, r0 */
    if (!(ctx->fpr[2] < ctx->fpr[1] || ctx->fpr[2] == ctx->fpr[1])) {
        q62_g2_lfs2(ctx, 0, CP_F0_66);
        if (ctx->fpr[2] > ctx->fpr[0] || ctx->fpr[2] == ctx->fpr[0]) {
            q62_g2_lfs2(ctx, 4, CP_F1_0);
        } else {
            set_fpr(ctx, 0, (float)(ctx->fpr[2] - ctx->fpr[1]));
            set_fpr(ctx, 4, (float)(ctx->fpr[0] / ctx->fpr[1]));
        }
        q62_g2_lfs2(ctx, 1, CP_F75);
        q62_g2_lfs2(ctx, 3, CP_F1_0);
        q62_g2_lfs2(ctx, 2, CP_F146);
        set_fpr(ctx, 0, (float)(ctx->fpr[30] - ctx->fpr[1]));
        write_f32(ctx, sp + ASSIGN_STK_BAR_SIZE_Y, ctx->fpr[3]);
        write_f32(ctx, sp + ASSIGN_STK_BAR_Y, ctx->fpr[2]);
        fmadds_to_fpr(ctx, 28, 4, 0, 1);                            /* fmadds f28, f4, f0, f1 */
        write_f32(ctx, sp + ASSIGN_STK_BAR_X, ctx->fpr[1]);
        ctx->gpr[0] = g_u32(ctx, self + ASSIGN_PHASE);
        guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[0] << 10);
        q62_g2_lfs2(ctx, 3, CP_F9);
        set_fpr(ctx, 2, g_f32(ctx, sp + ASSIGN_STK_BAR_X));
        q62_g2_lfs2(ctx, 0, CP_F48);
        fmadds_to_fpr(ctx, 3, 3, 1, 2);                             /* fmadds f3, f3, f1, f2 */
        q62_g2_lfs2(ctx, 1, CP_FN2_75);
        set_fpr(ctx, 2, (float)(ctx->fpr[28] - ctx->fpr[3]));
        write_f32(ctx, sp + ASSIGN_STK_BAR_X, ctx->fpr[3]);
        set_fpr(ctx, 0, (float)(ctx->fpr[2] / ctx->fpr[0]));
        write_f32(ctx, sp + ASSIGN_STK_BAR_SIZE_X, ctx->fpr[0]);
        guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterialViaThunk2, 8, sp + ASSIGN_STK_BAR_X, sp + ASSIGN_STK_BAR_SIZE_X);
        q62_g2_lfs2(ctx, 0, CP_F1_0);
        write_f32(ctx, sp + ASSIGN_STK_BAR_X, ctx->fpr[28]);
        q62_g2_lfs2(ctx, 1, CP_FN2_75);
        write_f32(ctx, sp + ASSIGN_STK_BAR_SIZE_X, ctx->fpr[0]);
        guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterialViaThunk2, 9, sp + ASSIGN_STK_BAR_X, sp + ASSIGN_STK_BAR_SIZE_X);
    }
    /* header: appears after the animation time passes the zero threshold */
    set_fpr(ctx, 2, g_f32(ctx, self + ASSIGN_ANIM_TIME));
    q62_g2_lfs2(ctx, 0, CP_F0_0);
    if (!(ctx->fpr[2] < ctx->fpr[0] || ctx->fpr[2] == ctx->fpr[0])) {
        q62_g2_lfs2(ctx, 0, CP_F0_33);
        ctx->gpr[4] = ASSIGN_HEADER_POS;                          /* lis -0x7fba; addi 0x5638 */
        q62_g2_lfs2(ctx, 1, CP_FN2_4375);
        if (ctx->fpr[2] > ctx->fpr[0] || ctx->fpr[2] == ctx->fpr[0]) q62_g2_lfs2(ctx, 2, CP_F1_0);
        else set_fpr(ctx, 2, (float)(ctx->fpr[2] / ctx->fpr[0]));
        guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, 0, ASSIGN_HEADER_POS);
    }
    /* sliders show once the animation time passes 0.66: row of slider fades, page marker, three fixed marks */
    set_fpr(ctx, 1, g_f32(ctx, self + ASSIGN_ANIM_TIME));
    q62_g2_lfs2(ctx, 0, CP_F0_66);
    if (!(ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0])) {
        set_fpr(ctx, 3, (float)(ctx->fpr[1] - ctx->fpr[0]));
        q62_g2_lfs2(ctx, 2, CP_F0_34);
        q62_g2_lfs2(ctx, 1, CP_F103);
        ctx->gpr[30] = 0;
        q62_g2_lfs2(ctx, 0, CP_F150);
        set_fpr(ctx, 2, (float)(ctx->fpr[3] / ctx->fpr[2]));
        write_f32(ctx, sp + ASSIGN_STK_SLIDER_X, ctx->fpr[1]);
        q62_g2_lfs2(ctx, 28, CP_F17);
        write_f32(ctx, sp + ASSIGN_STK_SLIDER_Y, ctx->fpr[0]);
        set_fpr(ctx, 29, (float)(ctx->fpr[2] * ctx->fpr[2]));
        while ((s32)ctx->gpr[30] < g_s32(ctx, self + ASSIGN_SLIDER_COUNT)) {
            ctx->gpr[0] = g_u32(ctx, self + ASSIGN_SLIDER_SELECTED);
            set_fpr(ctx, 2, ctx->fpr[29]);                     /* fmr f2, f29 */
            ctx->fpr[2] = ctx->fpr[29];
            ctx->gpr[29] = 0x1F;
            if (ctx->gpr[30] == ctx->gpr[0]) {
                ctx->gpr[0] = g_u32(ctx, G_CMCHAR_LOAD_STATE);
                ctx->gpr[29] = 0x20;
                if ((s32)ctx->gpr[0] == 2) {
                    set_fpr(ctx, 2, (float)(ctx->fpr[29] * ctx->fpr[31]));
                } else {
                    ctx->gpr[0] = g_u32(ctx, self + ASSIGN_PHASE);
                    guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[0] << 12);
                    guest_call(ctx, PSO3_fabsf_80013FE8);           /* PSO3_fabsf (f1 in/out) */
                    q62_g2_lfs2(ctx, 0, CP_F0_2);
                    fmadds_to_fpr(ctx, 0, 0, 1, 0);                 /* fmadds f0, f0, f1, f0 */
                    set_fpr(ctx, 2, (float)(ctx->fpr[29] * ctx->fpr[0]));
                }
            }
            q62_g2_lfs2(ctx, 1, CP_FN2_4375);
            guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, ctx->gpr[29], sp + ASSIGN_STK_SLIDER_X);
            set_fpr(ctx, 0, g_f32(ctx, sp + ASSIGN_STK_SLIDER_X));
            ctx->gpr[30]++;
            set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[28]));
            write_f32(ctx, sp + ASSIGN_STK_SLIDER_X, ctx->fpr[0]);
        }
        ctx->gpr[0] = g_u32(ctx, self + ASSIGN_ROWS);
        if ((s32)ctx->gpr[0] > 1) {
            set_fpr(ctx, 4, g_f32(ctx, sp + ASSIGN_STK_SLIDER_X));
            q62_g2_lfs2(ctx, 3, CP_F6);
            set_fpr(ctx, 1, g_f32(ctx, sp + ASSIGN_STK_SLIDER_Y));
            set_fpr(ctx, 2, ctx->fpr[29]);
            q62_g2_lfs2(ctx, 0, CP_F20);
            set_fpr(ctx, 3, (float)(ctx->fpr[4] + ctx->fpr[3]));
            ctx->gpr[3] = g_u32(ctx, self + ASSIGN_PAGE_COUNT);
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, sp + ASSIGN_STK_SLIDER_X, ctx->fpr[3]);
            q62_g2_lfs2(ctx, 1, CP_FN2_4375);
            write_f32(ctx, sp + ASSIGN_STK_SLIDER_Y, ctx->fpr[0]);
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterial_Thunk2, ctx->gpr[3] + 0x14, sp + ASSIGN_STK_SLIDER_X, ASSIGN_PAGE_MARK_PARAMS);   /* lis -0x7fc0; addi 0x7d18 */
        }
        q62_g2_lfs2(ctx, 1, CP_F347);
        set_fpr(ctx, 2, (float)(ctx->fpr[29] * ctx->fpr[31]));
        q62_g2_lfs2(ctx, 0, CP_F149);
        set_fpr(ctx, 28, (float)(ctx->fpr[30] - ctx->fpr[1]));
        q62_g2_lfs2(ctx, 3, CP_F299);
        write_f32(ctx, sp + ASSIGN_STK_ARROW_Y, ctx->fpr[0]);
        q62_g2_lfs2(ctx, 1, CP_FN2_4375);
        set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[28]));
        write_f32(ctx, sp + ASSIGN_STK_ARROW_X, ctx->fpr[0]);
        guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, g_u32(ctx, self + ASSIGN_SLIDER_SELECTED) + 0x14, sp + ASSIGN_STK_ARROW_X);
        q62_g2_lfs2(ctx, 1, CP_F305);
        set_fpr(ctx, 2, ctx->fpr[29]);
        q62_g2_lfs2(ctx, 0, CP_F150);
        set_fpr(ctx, 3, (float)(ctx->fpr[1] + ctx->fpr[28]));
        q62_g2_lfs2(ctx, 1, CP_FN2_4375);
        write_f32(ctx, sp + ASSIGN_STK_ARROW_Y, ctx->fpr[0]);
        write_f32(ctx, sp + ASSIGN_STK_ARROW_X, ctx->fpr[3]);
        guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, 0x1E, sp + ASSIGN_STK_ARROW_X);
        q62_g2_lfs2(ctx, 1, CP_F324);
        set_fpr(ctx, 2, ctx->fpr[29]);
        q62_g2_lfs2(ctx, 0, CP_F167);
        set_fpr(ctx, 3, (float)(ctx->fpr[1] + ctx->fpr[28]));
        q62_g2_lfs2(ctx, 1, CP_FN2_4375);
        write_f32(ctx, sp + ASSIGN_STK_ARROW_Y, ctx->fpr[0]);
        write_f32(ctx, sp + ASSIGN_STK_ARROW_X, ctx->fpr[3]);
        guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, g_u32(ctx, self + ASSIGN_SLIDER_COUNT) + 0x13, sp + ASSIGN_STK_ARROW_X);
    }
    ctx->gpr[0] = g_u32(ctx, self + ASSIGN_MODE);
    const s32 mode = (s32)ctx->gpr[0];
    if (mode == 1) {
        ctx->gpr[3] = g_u32(ctx, self + ASSIGN_CHAR);
        ctx->gpr[0] = g_u32(ctx, ctx->gpr[3] + CHARDATA_FLAGS) & 0x10;
        if (ctx->gpr[0]) guest_call(ctx, PSO3_TObjCMAssignMenu_DrawSlotIconsB, self);
        else guest_call(ctx, PSO3_TObjCMAssignMenu_DrawSlotIconsA, self);
    } else if (mode == 0) {
        guest_call(ctx, PSO3_TObjCMAssignMenu_DrawSlotIconsB, self);
    }
    for (int i = 0; i < 4; i++) { ctx->fpr[28 + i] = saved_fpr[i]; ctx->ps1[28 + i] = saved_ps1[i]; }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x80);
}

/* CharAppearance fields (named in readability round 3). */
enum {
    APPEAR_COLOR24 = 0x18,   /* u32 ARGB name colour (0 alpha falls back to 0xFFDFF56E) */
};

/** 8018DFB4 PSO3_TObjCMMainMenu_DrawCharName (88 instructions). Fades the alpha float at +0x44 up or down and draws the name string. */
void port_TObjCMMainMenu_DrawCharName(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    ctx->gpr[29] = self;
    const u32 name = g_u32(ctx, self + MAINMENU_CHAR);
    ctx->gpr[31] = name;
    const s32 mode = g_s32(ctx, SMALL_DATA(CHARMAKE_MODE_OFF));
    bool up = false;   /* true: fade-in branch (validate path) */
    ctx->gpr[3] = self;
    if (mode == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_CharName_Validate, name);
        up = ctx->gpr[3] != 0;
    } else if (mode == 1) {
        const u32 list = g_u32(ctx, self + MAINMENU_PAGE_LIST);
        ctx->gpr[3] = list;
        if (g_s32(ctx, list + g_u32(ctx, self + MAINMENU_PAGE_INDEX) * 4) != 7) {
            ctx->gpr[3] = guest_call(ctx, PSO3_CharName_Validate, name);
            up = ctx->gpr[3] != 0;
        }
    }
    bool drawCheck = true;
    if (up) {
        set_fpr(ctx, 2, g_f32(ctx, self + MAINMENU_NAME_ALPHA));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_F0_1667));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F1_0));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
        write_f32(ctx, self + MAINMENU_NAME_ALPHA, ctx->fpr[1]);
        if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, self + MAINMENU_NAME_ALPHA, ctx->fpr[0]);
    } else {
        set_fpr(ctx, 2, g_f32(ctx, self + MAINMENU_NAME_ALPHA));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_FN0_0833));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F0_0));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
        write_f32(ctx, self + MAINMENU_NAME_ALPHA, ctx->fpr[1]);
        if (!(ctx->fpr[1] >= ctx->fpr[0])) {   /* bge not taken (and not unordered) */
            write_f32(ctx, self + MAINMENU_NAME_ALPHA, ctx->fpr[0]);
            /* fully faded out: skip drawing */
            drawCheck = false;
        }
    }
    if (drawCheck) {
        set_fpr(ctx, 1, g_f32(ctx, self + MAINMENU_NAME_ALPHA));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F0_0));
        if (!(ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0])) {
            ctx->gpr[3] = name;
            const u32 width = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, name);
            ctx->gpr[0] = 0x43300000u;
            g_w32(ctx, sp + NAME_STK_FCONV_LO, width);
            const u32 obj = g_u32(ctx, self + MAINMENU_CHAR);
            g_w32(ctx, sp + NAME_STK_FCONV_HI, 0x43300000u);
            ctx->fpr[2] = read_f64(ctx, G_INITIAL_STACK + 0x7E18u);   /* lis -0x7fc0; lfd 0x7e18 */
            ctx->fpr[1] = read_f64(ctx, sp + NAME_STK_FCONV_HI);
            const u32 col = g_u32(ctx, obj + APPEAR_COLOR24);
            ctx->gpr[3] = col;
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F604));
            u32 colour = col;
            ctx->gpr[30] = colour;
            set_fpr(ctx, 31, (float)(ctx->fpr[0] - ctx->fpr[1]));
            if ((col & 0xFF000000u) == 0) {
                colour = 0xFFE00000u - 0xA92u;   /* lis -0x20; addi -0xa92 = 0xFFDFF56E */
                ctx->gpr[30] = colour;
            }
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_F255));
            set_fpr(ctx, 0, g_f32(ctx, self + MAINMENU_NAME_ALPHA));
            const u32 mask = g_u32(ctx, GUEST_R2 - CP_U0FFFFFF);
            set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[0]));
            colour &= mask;
            ctx->gpr[30] = colour;
            const u32 alpha = guest_call(ctx, SDK___cvt_fp2unsigned);
            colour = (alpha << 24) | colour;
            ctx->gpr[30] = colour;
            guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8);
            guest_call(ctx, PSO3_TObjCMName_GetGlobalFloat74B8);
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F376));
            set_fpr(ctx, 2, (float)(ctx->fpr[0] * ctx->fpr[1]));
            ctx->fpr[1] = ctx->fpr[31];
            /* draw the name with the faded alpha (alpha byte = 255 * fade) */
            guest_call(ctx, PSO3_Font_DrawStringDefaultScale, name, colour);
            guest_call(ctx, PSO3_Gx_ApplyScreenShift_8001E674);
        }
    }
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = saved_ps31;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* CharAppearance fields (named in readability round 3). */
enum {
    APPEAR_SECTION = 0x30,   /* s8 section id, -1 = none chosen yet */
};

/** 8018E114 PSO3_TObjCMMainMenu_DrawHintsAndCursor (168 instructions). Draws two blinking hint strings (page 9, invalid name), then sets up the D4C50 table by mode. */
void port_TObjCMMainMenu_DrawHintsAndCursor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gpr[5];
    saved_gpr[0] = ctx->gpr[27]; saved_gpr[1] = ctx->gpr[28]; saved_gpr[2] = ctx->gpr[29]; saved_gpr[3] = ctx->gpr[30]; saved_gpr[4] = ctx->gpr[31];
    double saved_fpr[5], saved_ps1[5];
    for (int i = 0; i < 5; i++) { saved_fpr[i] = ctx->fpr[27 + i]; saved_ps1[i] = ctx->ps1[27 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x90);
    port_save_fpr(ctx, sp + 0x80, 31);
    port_save_fpr(ctx, sp + 0x70, 30);
    port_save_fpr(ctx, sp + 0x60, 29);
    port_save_fpr(ctx, sp + 0x50, 28);
    port_save_fpr(ctx, sp + 0x40, 27);
    ctx->gpr[31] = self;
    u32 list = g_u32(ctx, self + MAINMENU_PAGE_LIST);
    ctx->gpr[3] = list;
    s32 page = g_s32(ctx, list + g_u32(ctx, self + MAINMENU_PAGE_INDEX) * 4);
    /* choose the cursor table (D4C50) for the current mode and page */
    ctx->gpr[0] = (u32)page;
    if (page == 9) {
        ctx->gpr[3] = g_u32(ctx, self + MAINMENU_CHAR);
        ctx->gpr[3] = guest_call(ctx, PSO3_CharName_Validate, ctx->gpr[3]);
        if (ctx->gpr[3] == 0) {
            ctx->gpr[3] = (g_u32(ctx, self + MAINMENU_BLINK_PHASE)) << 10;
            guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[3]);                 /* Nj_Sin -> f1 */
            guest_call(ctx, PSO3_fabsf_80013FE8);                              /* fabsf(f1) -> f1 */
            set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - CP_F0_35));
            set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - CP_F1_0));
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F255));
            q62_g3_fma(ctx, 1, 3, 1, 2, true, true);                   /* fnmsubs f1, f3, f1, f2 */
            set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[1]));
            const u32 a = guest_call(ctx, SDK___cvt_fp2unsigned);
            const u32 colour = (a << 24) | 0x00FFFFFFu;                /* slwi 24; oris 0xff; ori 0xffff */
            ctx->gpr[29] = colour;
            guest_call(ctx, PSO3_TObjCMName_GetGlobalFloat74B8);
            set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - CP_F19));
            ctx->gpr[3] = G_INITIAL_STACK;                                 /* lis -0x7fc0 */
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F376));
            ctx->gpr[28] = 0;
            set_fpr(ctx, 29, (float)(ctx->fpr[2] * ctx->fpr[1]));
            ctx->fpr[30] = read_f64(ctx, G_INITIAL_STACK + 0x7E18u);           /* lis -0x7fc0; lfd 0x7e18 */
            set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - CP_F604));
            ctx->gpr[30] = 0x43300000u;
            q62_g3_fma(ctx, 28, 0, 1, 29, true, false);                /* fmsubs f28, f0, f1, f29 */
            u32 i = 0;
            do {
                ctx->gpr[28] = i;
                ctx->gpr[3] = i + 0x3B;
                const u32 entry = guest_call(ctx, PSO3_QuestList_GetEntry, i + 0x3B);
                ctx->gpr[27] = entry;
                const u32 width = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, entry);
                g_w32(ctx, sp + HINTS_STK_FCONV_LO, width);
                g_w32(ctx, sp + HINTS_STK_FCONV_HI, 0x43300000u);
                ctx->fpr[0] = read_f64(ctx, sp + HINTS_STK_FCONV_HI);
                set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[30]));
                set_fpr(ctx, 27, (float)(ctx->fpr[31] - ctx->fpr[0]));
                guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8, width);
                ctx->fpr[1] = ctx->fpr[27];
                ctx->fpr[2] = ctx->fpr[28];
                guest_call(ctx, PSO3_Font_DrawStringDefaultScale, entry, colour);
                guest_call(ctx, PSO3_Gx_ApplyScreenShift_8001E674);
                i++;
                ctx->gpr[28] = i;
                set_fpr(ctx, 28, (float)(ctx->fpr[28] + ctx->fpr[29]));
            } while ((s32)i < 2);
        }
    }
    const s32 mode = g_s32(ctx, SMALL_DATA(CHARMAKE_MODE_OFF));
    ctx->gpr[0] = (u32)mode;
    if (mode == 0) {
        /* mode 0: with the global flag clear use the default 8x3 table, else pick by page */
        ctx->gpr[3] = guest_call(ctx, PSO3_Global_Check4ed0Is1);
        if (ctx->gpr[3] == 0) {
            guest_call(ctx, PSO3_TableD4c50_Init8x3);
        } else {
            list = g_u32(ctx, self + MAINMENU_PAGE_LIST);
            ctx->gpr[3] = list;
            page = g_s32(ctx, list + g_u32(ctx, self + MAINMENU_PAGE_INDEX) * 4);
            /* a name that fails validation on page 9 gets the special cursor table, else by the first byte of the char data */
            ctx->gpr[0] = (u32)page;
            bool special = false;
            if (page == 9) {
                ctx->gpr[3] = g_u32(ctx, self + MAINMENU_CHAR);
                ctx->gpr[3] = guest_call(ctx, PSO3_CharName_Validate, ctx->gpr[3]);
                if (ctx->gpr[3] == 0) special = true;
            }
            if (special) {
                g_w32(ctx, sp + HINTS_STK_PARAM_SPECIAL, g_u32(ctx, GUEST_R2 - CP_W5));
                guest_call(ctx, PSO3_TableD4c50_InitAndApply, 1, sp + HINTS_STK_PARAM_SPECIAL);
            } else {
                const u32 obj = g_u32(ctx, self + MAINMENU_CHAR);
                ctx->gpr[3] = obj;
                if ((s8)g_u8(ctx, obj + APPEAR_SECTION) == -1) {
                    const u32 src = G_INITIAL_STACK + 0x7C98u;             /* lis -0x7fc0; addi 0x7c98 */
                    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4);
                    g_w32(ctx, sp + HINTS_STK_PARAM_NOCHAR, w0);
                    g_w32(ctx, sp + HINTS_STK_PARAM_NOCHAR + 4, w1);
                    guest_call(ctx, PSO3_TableD4c50_InitAndApply, 2, sp + HINTS_STK_PARAM_NOCHAR);
                } else {
                    g_w32(ctx, sp + HINTS_STK_PARAM_DEFAULT, g_u32(ctx, GUEST_R2 - 0x1CC8));
                    guest_call(ctx, PSO3_TableD4c50_InitAndApply, 1, sp + HINTS_STK_PARAM_DEFAULT);
                }
            }
        }
    } else if (mode == 1) {
        list = g_u32(ctx, self + MAINMENU_PAGE_LIST);
        ctx->gpr[3] = list;
        page = g_s32(ctx, list + g_u32(ctx, self + MAINMENU_PAGE_INDEX) * 4);
        ctx->gpr[0] = (u32)page;
        if (page == 8) {
            /* nothing */
        } else if (page == 7) {
            guest_call(ctx, PSO3_TableD4c50_Init8x3);
        } else {
            g_w32(ctx, sp + HINTS_STK_PARAM_MODE1, g_u32(ctx, GUEST_R2 - CP_W3));
            guest_call(ctx, PSO3_TableD4c50_InitAndApply, 1, sp + HINTS_STK_PARAM_MODE1);
        }
    } else if (mode == 2) {
        const u32 v = g_u32(ctx, self + 0x30);
        ctx->gpr[0] = v;
        bool apply = (v == 0);
        if (!apply) {
            const u32 m = g_u32(ctx, G_CMCHAR_LOAD_STATE);
            ctx->gpr[0] = m;
            apply = (m == 2);
        }
        if (apply) {
            g_w32(ctx, sp + HINTS_STK_PARAM_MODE2, g_u32(ctx, GUEST_R2 - CP_W2));
            guest_call(ctx, PSO3_TableD4c50_InitAndApply, 1, sp + HINTS_STK_PARAM_MODE2);
        } else {
            guest_call(ctx, PSO3_TableD4c50_Init8x3);
        }
    } else {
        guest_call(ctx, PSO3_TableD4c50_Init8x3);
    }
    for (int k = 0; k < 5; k++) { ctx->fpr[27 + k] = saved_fpr[k]; ctx->ps1[27 + k] = saved_ps1[k]; }
    ctx->gpr[27] = saved_gpr[0]; ctx->gpr[28] = saved_gpr[1]; ctx->gpr[29] = saved_gpr[2]; ctx->gpr[30] = saved_gpr[3]; ctx->gpr[31] = saved_gpr[4];
    port_frame_leave(ctx, 0x90);
}

/* MainMenuHandlerTable fields (named in readability round 3). */
enum {
    MMR_HANDLER_MODE1_W0 = 0xC,   /* u32 word 0 of the mode 1 handler PTMF record (12 bytes per mode) */
    MMR_HANDLER_MODE1_W1 = 0x10,   /* u32 word 1 of the mode 1 handler PTMF record */
    MMR_HANDLER_MODE1_W2 = 0x14,   /* u32 word 2 of the mode 1 handler PTMF record */
    MMR_HANDLER_MODE2_W0 = 0x18,   /* u32 word 0 of the mode 2 handler PTMF record */
    MMR_HANDLER_MODE2_W1 = 0x1C,   /* u32 word 1 of the mode 2 handler PTMF record */
    MMR_HANDLER_MODE2_W2 = 0x20,   /* u32 word 2 of the mode 2 handler PTMF record */
    MMR_HANDLER_MODE3_W0 = 0x24,   /* u32 word 0 of the mode 3 handler PTMF record */
    MMR_HANDLER_MODE3_W1 = 0x28,   /* u32 word 1 of the mode 3 handler PTMF record */
    MMR_HANDLER_MODE3_W2 = 0x2C,   /* u32 word 2 of the mode 3 handler PTMF record */
    MMR_HANDLER_MODE4_W0 = 0x30,   /* u32 word 0 of the mode 4 handler PTMF record */
    MMR_HANDLER_MODE4_W1 = 0x34,   /* u32 word 1 of the mode 4 handler PTMF record */
    MMR_HANDLER_MODE4_W2 = 0x38,   /* u32 word 2 of the mode 4 handler PTMF record */
    MMR_HANDLER_MODE5_W0 = 0x3C,   /* u32 word 0 of the mode 5 handler PTMF record */
    MMR_HANDLER_MODE5_W1 = 0x40,   /* u32 word 1 of the mode 5 handler PTMF record */
    MMR_HANDLER_MODE5_W2 = 0x44,   /* u32 word 2 of the mode 5 handler PTMF record */
    MMR_HANDLER_MODE6_W0 = 0x48,   /* u32 word 0 of the mode 6 handler PTMF record */
    MMR_HANDLER_MODE6_W1 = 0x4C,   /* u32 word 1 of the mode 6 handler PTMF record */
    MMR_HANDLER_MODE6_W2 = 0x50,   /* u32 word 2 of the mode 6 handler PTMF record */
};

/** 8018E684 PSO3_TObjCMMainMenu_Render (82 instructions). Draws the main menu (hints, char name, children, items), seeds the handler table once, then runs the selected pointer-to-member handler. */
void port_TObjCMMainMenu_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 tab = MAINMENU_STATE;                            /* lis -0x7fba; addi 0x52c0 */
    ctx->gpr[30] = self;
    ctx->gpr[31] = tab;
    guest_call(ctx, PSO3_Gfx_ResetZState_8009EFB0, self);
    guest_call(ctx, PSO3_TObjCMMainMenu_DrawHintsAndCursor, self);
    guest_call(ctx, PSO3_TObjCMMainMenu_DrawCharName, self);
    guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, self + MAINMENU_CHILDREN));
    guest_call(ctx, PSO3_TObjCMMainMenu_DrawMenuItems, self);
    if ((s8)g_u8(ctx, SMALL_DATA(MAINMENU_SEEDED_OFF)) == 0) {
        const u32 src = G_GAME_ITEM_RENDER_PTMF_LAST;                        /* lis -0x7fbd; lwzu -0x1628 */
        /* first time only: build the 7 handler records (12 bytes each) from the seed and the item render PTMF */
        const u32 w0 = g_u32(ctx, tab + MAINMENU_PTMF_SEED);
        const u32 w1 = g_u32(ctx, tab + MAINMENU_PTMF_SEED + 4);
        const u32 w2 = g_u32(ctx, tab + MAINMENU_PTMF_SEED + 8);
        const u32 base = tab + MAINMENU_PTMF_TABLE;
        g_w32(ctx, tab + MAINMENU_PTMF_TABLE, w0);
        g_w32(ctx, tab + MAINMENU_PTMF_TABLE + 4, w1);
        const u32 w3 = g_u32(ctx, tab + MAINMENU_PTMF_SEED + 0xC);
        g_w32(ctx, tab + MAINMENU_PTMF_TABLE + 8, w2);
        const u32 w4 = g_u32(ctx, tab + MAINMENU_PTMF_SEED + 0x10);
        const u32 a = g_u32(ctx, src), b = g_u32(ctx, src + 4), c = g_u32(ctx, src + 8);
        const u32 w5 = g_u32(ctx, tab + MAINMENU_PTMF_SEED + 0x14);
        g_w32(ctx, sp + MMR_STK_SEED, a); g_w32(ctx, sp + MMR_STK_SEED + 4, b); g_w32(ctx, sp + MMR_STK_SEED + 8, c);
        g_w32(ctx, base + MMR_HANDLER_MODE1_W0, a); g_w32(ctx, base + MMR_HANDLER_MODE1_W1, b); g_w32(ctx, base + MMR_HANDLER_MODE1_W2, c);
        g_w32(ctx, base + MMR_HANDLER_MODE2_W0, w3); g_w32(ctx, base + MMR_HANDLER_MODE2_W1, w4); g_w32(ctx, base + MMR_HANDLER_MODE2_W2, w5);
        g_w32(ctx, base + MMR_HANDLER_MODE3_W0, a); g_w32(ctx, base + MMR_HANDLER_MODE3_W1, b); g_w32(ctx, base + MMR_HANDLER_MODE3_W2, c);
        g_w32(ctx, base + MMR_HANDLER_MODE4_W0, a); g_w32(ctx, base + MMR_HANDLER_MODE4_W1, b); g_w32(ctx, base + MMR_HANDLER_MODE4_W2, c);
        g_w32(ctx, base + MMR_HANDLER_MODE5_W0, a); g_w32(ctx, base + MMR_HANDLER_MODE5_W1, b); g_w32(ctx, base + MMR_HANDLER_MODE5_W2, c);
        g_w32(ctx, base + MMR_HANDLER_MODE6_W0, a); g_w32(ctx, base + MMR_HANDLER_MODE6_W1, b); g_w32(ctx, base + MMR_HANDLER_MODE6_W2, c);
        g_w8(ctx, SMALL_DATA(MAINMENU_SEEDED_OFF), 1);
    }
    /* copy the handler record for the current mode to the stack */
    const u32 ent = tab + MAINMENU_PTMF_TABLE + g_u32(ctx, SMALL_DATA(CHARMAKE_MODE_OFF)) * 0xC;
    const u32 e0 = g_u32(ctx, ent), e1 = g_u32(ctx, ent + 4), e2 = g_u32(ctx, ent + 8);
    g_w32(ctx, sp + MMR_STK_PTMF, e0); g_w32(ctx, sp + MMR_STK_PTMF + 4, e1); g_w32(ctx, sp + MMR_STK_PTMF + 8, e2);
    /* run the handler for the current mode: if the pointer-to-member is set, call it on self */
    if (guest_call(ctx, SDK___ptmf_test, sp + MMR_STK_PTMF)) {
        ctx->gpr[12] = sp + MMR_STK_PTMF;
        guest_call(ctx, SDK___ptmf_scall, self);                 /* __ptmf_scall (r12 = the ptmf) */
    }
    guest_call(ctx, PSO3_Gx_ApplyAlphaZState_8009F09C);
    guest_call(ctx, PSO3_TObjCMMainMenu_Nop_18d938, self);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TObjCMIcon_Render: stack slots, data tables and record layouts */
enum {
    STK_SORT_VALUES = 0x10,    /* 7 floats: squared row values, ascending */
    STK_SORT_INDEX  = 0x2C,    /* 7 words: row index for each sorted value */
    STK_ICON_X      = 8,       /* float: current x position of the next icon */
    STK_ICON_FCONV_HI = 0x48,  /* int to float conversion scratch */
    STK_ICON_FCONV_LO = 0x4C,
    STK_ICON_SCALED = 0xC,     /* float: layout scale times the global float */
    ICON_ROW_VALUE  = 4,       /* row record (12 bytes): float value that is squared for sorting */
    ICON_ROW_Y      = 8,       /* row record: float y offset */
    ICON_LAYOUT_SCALE = 4,     /* layout record: float scale factor */
    ICON_LIST_ENTRIES = 4      /* list record (0x14 bytes): count word, then icon ids from +4 */
};
#define ICON_ROW_TABLE   G_PROPORTION_TABLE   /* 7 row records, 12 bytes each */
#define ICON_LAYOUT_TABLE G_ICON_LAYOUT_TABLE  /* layout record (base y at +0, scale at +4) */
#define ICON_LIST_TABLE  G_ICON_ID_TABLE   /* per-row icon lists, 0x14 bytes each */
#define ICON_INT_BIAS_F64 G_ICON_I2D_MAGIC  /* f64 bias for int to float conversion */

/** 8018FA10 PSO3_TObjCMIcon_Render (143 instructions). Sort the 7 icon rows by squared value, then draw each row's icon entries at accumulated positions. */
void port_TObjCMIcon_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* save callee-saved r19-r31 and f26-f31 (restored at the end) */
    u32 old[32];
    for (unsigned i = 19; i <= 31; i++) old[i] = ctx->gpr[i];
    double oldf[32], oldps[32];
    for (unsigned i = 26; i <= 31; i++) { oldf[i] = ctx->fpr[i]; oldps[i] = ctx->ps1[i]; }
    const u32 sp = port_frame_enter(ctx, 0xF0);
    /* fArr: sorted squared values (7 floats), iArr: matching row indices (7 words) */
    const u32 fArr = sp + STK_SORT_VALUES, iArr = sp + STK_SORT_INDEX;
    ctx->gpr[23] = self;
    /* sort: iArr holds row indices ordered by ascending squared value in fArr */
    u32 row = 0;
    for (; (s32)row < 7; row++) {
        const u32 rec = ICON_ROW_TABLE + 12 * row;
        float cur = (float)(g_f32(ctx, rec + ICON_ROW_VALUE) * g_f32(ctx, rec + ICON_ROW_VALUE));
        u32 curIdx = row;
        u32 count = 0;
        if ((s32)row > 0) {
            for (u32 j = 0; j < row; j++) {
                const float other = g_f32(ctx, fArr + 4 * j);
                if (cur < other) {
                    const float saved = cur;
                    const u32 savedIdx = curIdx;
                    curIdx = g_u32(ctx, iArr + 4 * j);
                    cur = other;
                    g_w32(ctx, iArr + 4 * j, savedIdx);
                    write_f32(ctx, fArr + 4 * j, saved);
                }
                count++;
            }
        }
        g_w32(ctx, iArr + 4 * count, curIdx);
        write_f32(ctx, fArr + 4 * count, cur);
    }
    /* draw pass: set up the z state, then place the icons of each row */
    guest_call(ctx, PSO3_Gfx_ResetZState_8009EFB0);
    guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 2);
    const u32 tab27 = ICON_LAYOUT_TABLE;
    const u32 tab30 = ICON_LIST_TABLE;
    const u32 rows31 = ICON_ROW_TABLE;
    const double bias = read_f64(ctx, ICON_INT_BIAS_F64);   /* f64 bias for int to float conversion */
    const float baseY = (float)(g_f32(ctx, tab27) - g_f32(ctx, G_ICON_ACCUM));
    const float c29 = g_f32(ctx, GUEST_R2 - 0x550C), c30 = g_f32(ctx, GUEST_R2 - 0x5508);
    set_fpr(ctx, 31, bias); set_fpr(ctx, 26, baseY); set_fpr(ctx, 29, c29); set_fpr(ctx, 30, c30);
    ctx->gpr[27] = tab27; ctx->gpr[28] = iArr; ctx->gpr[29] = fArr; ctx->gpr[30] = tab30; ctx->gpr[31] = rows31;
    ctx->gpr[20] = 0x43300000u;
    for (u32 k = 0; (s32)k < 7; k++) {
        ctx->gpr[26] = k; ctx->gpr[22] = 4 * k;
        /* rows are drawn in sorted order */
        const u32 idx = g_u32(ctx, iArr + 4 * k);
        const float fk = g_f32(ctx, fArr + 4 * k);
        set_fpr(ctx, 27, fk);
        const u32 rowp = rows31 + idx * 12;
        const float f0 = (float)(baseY + g_f32(ctx, rowp + ICON_ROW_Y));
        const u32 rec25 = tab30 + idx * 0x14;
        ctx->gpr[25] = rec25;
        write_f32(ctx, sp + STK_ICON_X, f0);
        guest_call(ctx, PSO3_TObjCMName_GetGlobalFloat74B8);
        const float g = (float)ctx->fpr[1];
        const float prod = (float)(g_f32(ctx, tab27 + ICON_LAYOUT_SCALE) * g);
        g_w32(ctx, sp + STK_ICON_FCONV_HI, 0x43300000u);
        ctx->gpr[24] = 0; ctx->gpr[21] = 0;
        write_f32(ctx, sp + STK_ICON_SCALED, prod);
        const u32 q = (u32)port_div((s32)k, 7) ^ 0x80000000u;
        g_w32(ctx, sp + STK_ICON_FCONV_LO, q);
        const float t0 = (float)(read_f64(ctx, sp + STK_ICON_FCONV_HI) - bias);
        const float t1 = (float)(c30 - t0);
        const float f28 = (float)(c29 - t1);
        set_fpr(ctx, 28, f28);
        /* draw every icon of this row, advancing the x position by the icon width */
        u32 n = 0, off = 0;
        while ((s32)n < g_s32(ctx, rec25)) {
            ctx->gpr[24] = n; ctx->gpr[21] = off;
            const u32 val = g_u32(ctx, rec25 + off + ICON_LIST_ENTRIES);
            const u32 arg = guest_call(ctx, PSO3_TObjCMIcon_ReturnArg, self, val);
            ctx->gpr[19] = arg;
            set_fpr(ctx, 1, f28);
            set_fpr(ctx, 2, fk);
            guest_call(ctx, PSO3_TObjCMMenu_ApplyIfAboveThreshold, arg, sp + STK_ICON_X);
            const u32 w = guest_call(ctx, PSO3_TableStride20_FindShort, arg);
            const u32 xv = (w + 4) ^ 0x80000000u;
            g_w32(ctx, sp + STK_ICON_FCONV_HI, 0x43300000u);
            const float cur = g_f32(ctx, sp + STK_ICON_X);
            g_w32(ctx, sp + STK_ICON_FCONV_LO, xv);
            n++; off += 4;
            const float add = (float)(read_f64(ctx, sp + STK_ICON_FCONV_HI) - bias);
            set_fpr(ctx, 1, add);
            const float res = (float)(cur + add);
            set_fpr(ctx, 0, res);
            write_f32(ctx, sp + STK_ICON_X, res);
        }
    }
    /* restore the z state and the saved registers */
    guest_call(ctx, PSO3_Gx_ApplyAlphaZState_8009F09C);
    for (unsigned i = 19; i <= 31; i++) ctx->gpr[i] = old[i];
    for (unsigned i = 26; i <= 31; i++) { ctx->fpr[i] = oldf[i]; ctx->ps1[i] = oldps[i]; }
    port_frame_leave(ctx, 0xF0);
}

enum { CAL_ENABLED = 0x1C, CAL_ORIGIN_X = 0x20, CAL_ORIGIN_Y = 0x24 };   /* TCalendarTextDisplay fields */
enum {   /* TCalendarTextDisplay_Render stack slots */
    CAL_STK_X = 0x8, CAL_STK_Y = 0xC,                     /* float: draw position */
    CAL_STK_TIME = 0x10,                                   /* calendar time: year u16 */
    CAL_STK_MONTH = 0x12, CAL_STK_DAY = 0x13,
    CAL_STK_HOUR = 0x14, CAL_STK_MINUTE = 0x15, CAL_STK_SECOND = 0x16,
    CAL_STK_TEXT_SEL = 0x17,                               /* byte that selects the am/pm text (+0xD) */
    CAL_STK_BUF = 0x1C,                                    /* formatted line */
    CAL_STK_FCONV_HI = 0x40, CAL_STK_FCONV_LO = 0x44,      /* int to float conversion scratch */
    CAL_STK_SAVED_R31 = 0x4C
};
#define CAL_INT_BIAS_F64 G_CAL_INT_BIAS_F64   /* f64 int to float conversion bias */
#define CAL_FMT_DATE_YMD G_CAL_FMT_DATE_YMD   /* sprintf format: year, month, day, am/pm text */
#define CAL_FMT_DATE_MDY G_CAL_FMT_DATE_MDY   /* sprintf format: month, day, year, am/pm text */
#define CAL_FMT_TIME     G_CAL_FMT_TIME   /* sprintf format: hour, minute, second */

/** 801A5B7C PSO3_TCalendarTextDisplay_Render (125 instructions). Draw the calendar header string, then the date
 * (two layouts selected by the language flag) and the time, each right-aligned/offset by measured width. */
void port_TCalendarTextDisplay_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    g_w32(ctx, sp + CAL_STK_SAVED_R31, saved_r31);
    /* only draw when the display is enabled */
    if (g_u32(ctx, self + CAL_ENABLED) != 0) {
        const u32 buf = sp + CAL_STK_BUF;
        const u32 kMagic = CAL_INT_BIAS_F64;   /* f64 int to float conversion bias */
        /* copy the draw origin (x, y) to the stack; y advances by one line after each string */
        g_w32(ctx, sp + CAL_STK_X, g_u32(ctx, self + CAL_ORIGIN_X));
        g_w32(ctx, sp + CAL_STK_Y, g_u32(ctx, self + CAL_ORIGIN_Y));
        /* header string, right-aligned by its measured width */
        u32 str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x14, 0xC);
        ctx->gpr[31] = str;
        u32 w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, str);
        g_w32(ctx, sp + CAL_STK_FCONV_LO, w);
        g_w32(ctx, sp + CAL_STK_FCONV_HI, 0x43300000u);
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x50F8));
        set_fpr(ctx, 3, read_f64(ctx, kMagic));
        set_fpr(ctx, 2, read_f64(ctx, sp + CAL_STK_FCONV_HI));
        set_fpr(ctx, 0, g_f32(ctx, sp + CAL_STK_X));
        set_fpr(ctx, 3, (float)(ctx->fpr[2] - ctx->fpr[3]));
        set_fpr(ctx, 2, g_f32(ctx, sp + CAL_STK_Y));
        q62_g5_fnmsubs(ctx, 1, ctx->fpr[1], ctx->fpr[3], ctx->fpr[0]);
        guest_call(ctx, PSO3_Font_DrawStringViaThunk, str);

        set_fpr(ctx, 1, g_f32(ctx, sp + CAL_STK_Y));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x50F4));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, sp + CAL_STK_Y, ctx->fpr[0]);
        /* current date and time into sp + 0x10 (year u16, month, day, hour, minute, second bytes) */
        guest_call(ctx, PSO3_GetCalendarTime, sp + CAL_STK_TIME);
        const u32 lang = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
        const u32 hour = g_u8(ctx, sp + CAL_STK_TEXT_SEL);
        /* date line: layout depends on the language flag; hour + 0xD selects the am/pm style text */
        if (lang == 0) {
            str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x14, hour + 0xD);
            guest_call(ctx, SDK_sprintf, buf, CAL_FMT_DATE_YMD,
                       g_u16(ctx, sp + CAL_STK_TIME), g_u8(ctx, sp + CAL_STK_MONTH), g_u8(ctx, sp + CAL_STK_DAY), str);
            ctx->gpr[31] = buf;
            w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, buf);
        } else {
            str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x14, hour + 0xD);
            guest_call(ctx, SDK_sprintf, buf, CAL_FMT_DATE_MDY,
                       g_u8(ctx, sp + CAL_STK_MONTH), g_u8(ctx, sp + CAL_STK_DAY), g_u16(ctx, sp + CAL_STK_TIME), str);
            ctx->gpr[31] = buf;
            w = guest_call(ctx, PSO3_Text_MeasureCharWidthClass, buf);
        }
        g_w32(ctx, sp + CAL_STK_FCONV_LO, w);
        g_w32(ctx, sp + CAL_STK_FCONV_HI, 0x43300000u);
        set_fpr(ctx, 2, read_f64(ctx, kMagic));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x50F0));
        set_fpr(ctx, 1, read_f64(ctx, sp + CAL_STK_FCONV_HI));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[1]));
        set_fpr(ctx, 0, g_f32(ctx, sp + CAL_STK_X));
        set_fpr(ctx, 2, g_f32(ctx, sp + CAL_STK_Y));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] + ctx->fpr[1]));
        guest_call(ctx, PSO3_Font_DrawStringViaThunk, buf);

        set_fpr(ctx, 1, g_f32(ctx, sp + CAL_STK_Y));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x50EC));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, sp + CAL_STK_Y, ctx->fpr[0]);
        /* time line: hh:mm:ss, right-aligned like the header */
        guest_call(ctx, SDK_sprintf, buf, CAL_FMT_TIME,
                   g_u8(ctx, sp + CAL_STK_HOUR), g_u8(ctx, sp + CAL_STK_MINUTE), g_u8(ctx, sp + CAL_STK_SECOND));
        w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, buf);
        g_w32(ctx, sp + CAL_STK_FCONV_LO, w);
        g_w32(ctx, sp + CAL_STK_FCONV_HI, 0x43300000u);
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x50F8));
        set_fpr(ctx, 3, read_f64(ctx, kMagic));
        set_fpr(ctx, 2, read_f64(ctx, sp + CAL_STK_FCONV_HI));
        set_fpr(ctx, 0, g_f32(ctx, sp + CAL_STK_X));
        set_fpr(ctx, 3, (float)(ctx->fpr[2] - ctx->fpr[3]));
        set_fpr(ctx, 2, g_f32(ctx, sp + CAL_STK_Y));
        q62_g5_fnmsubs(ctx, 1, ctx->fpr[1], ctx->fpr[3], ctx->fpr[0]);
        guest_call(ctx, PSO3_Font_DrawStringViaThunk, buf);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 801BC068 PSO3_TObjPlayer_MatUsage_Init (11 instructions). Store the vtable-like pointer at +8 and clear the first 8 bytes; r3 stays self. */
void port_TObjPlayer_MatUsage_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w32(ctx, self + 8, G_PLAYER_VTABLE_450B04 /* lis -0x7fbb; addi 0xb04 */);
    for (u32 i = 0; i < 8; i++) g_w8(ctx, self + i, 0);
    ctx->gpr[4] = self + 8;
    ctx->gpr[5] = 0;
    ctx->gpr[0] = 8;
}

enum {   /* TObjLobbyMain fields */
    LOBBY_VTABLE = 0x18, LOBBY_VT_IS_VISIBLE = 0x28,   /* method table pointer; slot: visibility check */
    LOBBY_POS = 0x38,           /* vec3 position */
    LOBBY_YAW = 0x60,           /* yaw angle */
    LOBBY_MOTION_FRAME = 0xB0,  /* float: current motion frame */
    LOBBY_VIS_ARG_A = 0xC0, LOBBY_VIS_ARG_B = 0xC4,   /* floats passed to the visibility check */
    LOBBY_SCALE_MODE = 0xC8,    /* 2: no scaling */
    LOBBY_ENTRY_INDEX = 0xD0,   /* s16 index into the model entry table */
    LOBBY_SCALE = 0xD4,         /* float scale on x and z */
    LOBBY_KIND_OBJECT = 6       /* entry kind: draw as a static object, not a motion */
};
#define LOBBY_ENTRY_KIND_TABLE G_LOBBY_ENTRY_KIND_TABLE   /* word per entry index: kind / motion index */

/** 801D0F58 PSO3_TObjLobbyMain_Render (59 instructions). When the lobby model is loaded and the visible check (vtable +0x28) passes, draw it with translate/rotate/scale and either motion or object. */
void port_TObjLobbyMain_Render_q62(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* draw only once the lobby model has been loaded */
    if (g_u32(ctx, G_LOBBY_MAIN_TEXLIST) != 0) {
        const u32 m = g_u32(ctx, g_u32(ctx, self + LOBBY_VTABLE) + LOBBY_VT_IS_VISIBLE);
        set_fpr(ctx, 1, g_f32(ctx, self + LOBBY_VIS_ARG_A));
        set_fpr(ctx, 2, g_f32(ctx, self + LOBBY_VIS_ARG_B));
        ctx->gpr[12] = m; ctx->ctr = m;
        const u32 visible = guest_call(ctx, m, self);
        if (visible != 0) {
            /* place the model: position, yaw and (unless scale mode 2) uniform xz scale */
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            guest_call(ctx, PSO3_Nj_Translate_80388288, self + LOBBY_POS);
            guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + LOBBY_YAW));
            if (g_s32(ctx, self + LOBBY_SCALE_MODE) != 2) {
                const float scale = g_f32(ctx, self + LOBBY_SCALE);
                set_fpr(ctx, 1, scale);
                set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x4AE0));
                set_fpr(ctx, 3, scale);
                guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
            }
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_LOBBY_MAIN_TEXLIST));
            /* kind 6: static object; any other kind is a motion index */
            const s32 entryIdx = g_s16(ctx, self + LOBBY_ENTRY_INDEX);
            const u32 kind = g_u32(ctx, LOBBY_ENTRY_KIND_TABLE + ((u32)entryIdx << 2));
            if (kind == LOBBY_KIND_OBJECT) {
                const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_LOBBY_MAIN_BINMODEL), (u32)entryIdx);
                guest_call(ctx, PSO3_Nj_DrawObject_80389B50, entry);
            } else {
                const u32 motion = guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, G_LOBBY_MAIN_BINMODEL), kind);   /* r4 = the motion index */
                ctx->gpr[31] = motion;
                const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_LOBBY_MAIN_BINMODEL), (u32)(s32)g_s16(ctx, self + LOBBY_ENTRY_INDEX));
                set_fpr(ctx, 1, g_f32(ctx, self + LOBBY_MOTION_FRAME));
                guest_call(ctx, PSO3_Nj_DrawMotion_8038AFF0, entry, motion);
            }
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        } else {
            /* not visible: return 0 */
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {   /* TMenuCharModel fields */
    MCM_VTABLE = 0x18, MCM_VT_DTOR = 8, MCM_OBJ_VTABLE = 0x18,   /* method table pointer; slot 8: deleting destructor */
    MCM_BUFFER = 0xE0,         /* owned buffer */
    MCM_SLOT_INDEX = 0x108,    /* index into the global model table at 0x8047FEC0 */
    MCM_SYS_BLOCK = 0x188,     /* system-allocated block */
    MCM_OWNED_OBJECT = 0x18C   /* owned object */
};

/** 802A61C4 PSO3_TMenuCharModel_Dtor (61 instructions). Releases table slot, buffers and owned object, runs the base dtor, frees self when flags > 0. */
void port_TMenuCharModel_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        /* reset to the base class method table, then clear this model slot in the global table */
        g_w32(ctx, self + MCM_VTABLE, G_CARDRULER_HI - 0x8Cu);                       /* lis -0x7fb8; addi -0x8c = 0x8047FF74 */
        const u32 slot = (G_CARDRULER_HI - 0x140u) + (g_u32(ctx, self + MCM_SLOT_INDEX) << 2);   /* lis -0x7fb8; addi -0x140 = 0x8047FEC0 */
        if (g_u32(ctx, slot) != 0) g_w32(ctx, slot, 0);
        /* free the buffer */
        u32 p = g_u32(ctx, self + MCM_BUFFER);
        if (p != 0) {
            guest_call(ctx, PSO3_OperatorDelete_800A546C, p);
            g_w32(ctx, self + MCM_BUFFER, 0);
        }
        /* destroy the owned object through its destructor slot */
        p = g_u32(ctx, self + MCM_OWNED_OBJECT);
        if (p != 0) {
            const u32 vt = g_u32(ctx, p + MCM_OBJ_VTABLE);
            const u32 method = g_u32(ctx, vt + MCM_VT_DTOR);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, p, 1);
            g_w32(ctx, self + MCM_OWNED_OBJECT, 0);
        }
        /* free the system block and update the global that tracked it */
        p = g_u32(ctx, self + MCM_SYS_BLOCK);
        if (p != 0) {
            guest_call(ctx, PSO3_SysFreeWrap, p, 1);
            g_w32(ctx, self + MCM_SYS_BLOCK, 0);
            const u32 g = guest_call(ctx, PSO3_Global_Get4ad0);
            if (g != 0) guest_call(ctx, PSO3_Global_Set4acc, g, g_u32(ctx, self + MCM_SYS_BLOCK));
        }
        /* base destructor, then free self when flags > 0 */
        guest_call(ctx, PSO3_TObjMotion_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
