/* Hot-function batch117 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch117.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
/* Fields of the menu-sequence request record handled by h117_g1_applyconfig (self), and its stack slots. */
enum {
    APPLYCFG_SENDER = 0x5,       /* s8: player index that sent the request */
    APPLYCFG_KIND = 0x8,         /* s8: 0 = network packet path, 1 = local apply path */
    APPLYCFG_SLOT = 0x9,         /* s8: player slot */
    APPLYCFG_SEQ_INDEX = 0xA,    /* s8: index into the menu sequence object table */
    APPLYCFG_MODE = 0xC,         /* s8: 0 clear, 1 set local, 2 set remote (record+0xC is also passed to PlayerSlot_SetConfig) */
    APPLYCFG_MODE2_FLAG = 0xD,   /* u8: in mode 2, 1 forces the slot-map lookup */
    APPLYCFG_PLAYER = 0xF,       /* s8: target player index */
    SEQ_VTABLE = 0x18,           /* menu sequence object: vtable pointer */
    VT_SEQ_METHOD = 0x28,        /* vtable slot called on the sequence object (mode 0) */
    STK_PACKET = 0x88,           /* stack: 0x8C byte copy of the record to send */
    STK_PACKET_FLAG = 0x90,      /* stack: byte 8 of that packet copy (kind) set to 1 */
    STK_CLEAR_BUF = 0x8          /* stack: buffer passed to PlayerSlot_Clear_Thunk */
};

static void h117_g1_applyconfig(CPUState* ctx, const u32 sp, const u32 self) {
    const u32 kMenuSeqTable = G_MENUSEQ_OWNER_TABLE;       /* lis -0x7fb1; addi 0x25d0: menu sequence objects by index */
    const u32 kSlotMapTable = G_RULEWIN_SLOT_TABLE;       /* lis -0x7fbe; addi -0x1e40: slot -> table index */
    const u32 kLocalConfig = G_DECK_RECORD_SOURCE;        /* lis -0x7fb1; addi 0x2490: local config record */
    u32 seq, cfg;                                /* r30, r29 */

    guest_call(ctx, PSO3_ByteSwap16At2And16And32Alt5, self);
    seq = g_u32(ctx, kMenuSeqTable + ((u32)g_s8(ctx, self + APPLYCFG_SEQ_INDEX) << 2));
    ctx->gpr[30] = seq;
    if (guest_call(ctx, PSO3_Deck_CheckRecordAndName, self) == 0) {
        guest_call(ctx, PSO3_Battle_IsFlag4404Set);
        return;
    }
    if (guest_call(ctx, PSO3_Table_CheckEntryA, self) == 0) {
        guest_call(ctx, PSO3_Battle_IsFlag4404Set);
        return;
    }
    const s32 kind = g_s8(ctx, self + APPLYCFG_KIND);
    if (kind == 0) {
        if (guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC) == 0) return;
        if (guest_call(ctx, PSO3_State_CompareCurrent, 5) != 0) {
            seq = guest_call(ctx, PSO3_Table_GetPointer, 5);
            ctx->gpr[30] = seq;
            if (guest_call(ctx, PSO3_Field34_Equals, seq, 0x0A) != 0) return;
            if (guest_call(ctx, PSO3_Field34_Equals, seq, 0x0B) != 0) return;
            if (guest_call(ctx, PSO3_Field34_Equals, seq, 0x0F) != 0) return;
        }
        if (guest_call(ctx, PSO3_Table110_GetForLocalPlayer, (u32)g_s8(ctx, self + APPLYCFG_SLOT), (u32)g_s8(ctx, self + APPLYCFG_SENDER)) == 0) return;
        guest_call(ctx, PSO3_GetGlobalByte6CC8_ThunkE, sp + STK_PACKET);              /* PSO3_GetGlobalByte6CC8_ThunkE: packet header */
        guest_call(ctx, SDK_memmove, sp + STK_PACKET, self, 0x8C);  /* memmove(packet, self, 0x8c) */
        g_w8(ctx, sp + STK_PACKET_FLAG, 1);
        guest_call(ctx, PSO3_Net_SendPacketTraced_Thunk9, sp + STK_PACKET);              /* PSO3_Net_SendPacketTraced_Thunk9: network send */
        return;
    }
    if (kind != 1) return;

    const s32 mode = g_s8(ctx, self + APPLYCFG_MODE);
    if (mode == 1) {
        cfg = 1;
        ctx->gpr[29] = cfg;
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
            if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) != 0) {
                const u32 idx = g_u32(ctx, kSlotMapTable + ((u32)g_s8(ctx, self + APPLYCFG_SLOT) << 2));
                cfg = guest_call(ctx, PSO3_Table_GetEntry10c, idx);
            } else {
                const s32 local = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
                cfg = (local - g_s8(ctx, self + APPLYCFG_PLAYER)) == 0;
            }
            ctx->gpr[29] = cfg;
        }
        const s32 local = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
        if (g_s8(ctx, self + APPLYCFG_PLAYER) == local)
            guest_call(ctx, PSO3_PlayerSlot_SetConfig, (u32)g_s8(ctx, self + APPLYCFG_SLOT), self + APPLYCFG_MODE, kLocalConfig, cfg);
        else
            guest_call(ctx, PSO3_PlayerSlot_SetConfig, (u32)g_s8(ctx, self + APPLYCFG_SLOT), self + APPLYCFG_MODE, 0, cfg);
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
            const s32 lp = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
            if (g_s8(ctx, self + APPLYCFG_SENDER) != lp) { ctx->gpr[3] = (u32)lp; return; }
        }
        if (seq) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, seq, 4);
            ctx->gpr[3] = seq;
        }
    } else if (mode > 1) {
        if (mode >= 3) return;
        /* mode 2 */
        cfg = 1;
        ctx->gpr[29] = cfg;
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
            if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) != 0 || g_u8(ctx, self + APPLYCFG_MODE2_FLAG) == 1) {
                const u32 idx = g_u32(ctx, kSlotMapTable + ((u32)g_s8(ctx, self + APPLYCFG_SLOT) << 2));
                cfg = guest_call(ctx, PSO3_Table_GetEntry10c, idx);
                ctx->gpr[29] = cfg;
            }
        }
        guest_call(ctx, PSO3_PlayerSlot_SetConfig, (u32)g_s8(ctx, self + APPLYCFG_SLOT), self + APPLYCFG_MODE, 0, cfg);
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
            const s32 lp = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
            if (g_s8(ctx, self + APPLYCFG_SENDER) != lp) { ctx->gpr[3] = (u32)lp; return; }
        }
        if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) != 0) {
            if (guest_call(ctx, PSO3_Global_Get20OrNull) != 0) return;
        }
        if (seq) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, seq, 3);
            ctx->gpr[3] = seq;
        }
    } else if (mode == 0) {
        u32 arg;
        if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) != 0) {
            const u32 idx = g_u32(ctx, kSlotMapTable + ((u32)g_s8(ctx, self + APPLYCFG_SLOT) << 2));
            arg = guest_call(ctx, PSO3_Table_GetEntry10c, idx);
        } else {
            arg = 1;
        }
        guest_call(ctx, PSO3_PlayerSlot_Clear_Thunk, (u32)g_s8(ctx, self + APPLYCFG_SLOT), sp + STK_CLEAR_BUF, arg);
        if (seq) {
            const u32 method = g_u32(ctx, g_u32(ctx, seq + SEQ_VTABLE) + VT_SEQ_METHOD);   /* virtual method at vtable+0x28 */
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, seq);
        }
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
            const s32 lp = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
            if (g_s8(ctx, self + APPLYCFG_SENDER) != lp) { ctx->gpr[3] = (u32)lp; return; }
        }
        if (seq) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, seq, 3);
            ctx->gpr[3] = seq;
        }
    }
}

/* helper from draft 3 */
/* clears the object pointer at self+off: runs `fn` on it when set, then stores 0 (r3 ends as the pointer / fn result) */
static void h117_g3_drop(CPUState* ctx, u32 self, u32 off, u32 fn) {
    const u32 p = g_u32(ctx, self + off);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, fn, p);
        ctx->gpr[0] = 0;
        g_w32(ctx, self + off, 0);
    }
}

/* helper from draft 4 */
/* Board mesh height grid (port_BoardMesh_BuildHeightGrid): mesh/cell fields, vtable slot and stack slots. */
enum {
    MESH_VTABLE = 0xC,           /* mesh object: vtable pointer */
    VT_MESH_PROBE = 0x2C,        /* vtable slot: probe(self, out vec, in vec, alt result, 0) */
    CELL_HEIGHT = 0x14,          /* grid cell: largest probed height (float) */
    CELL_PROBE_VEC = 0x10,       /* grid cell: result vector of the centre probe (3 floats) */
    CELL_PROBE_ALT = 0xC10,      /* grid cell: second result of the centre probe */
    STK_PROBE_OUT = 0x14,        /* stack: probe result vector (its y component, +4, is the height) */
    STK_PROBE_HEIGHT = 0x18,     /* stack: height float of the probe result */
    STK_PROBE_IN = 0x20,         /* stack: probe position x */
    STK_PROBE_IN_Y = 0x24,       /* stack: probe position y */
    STK_PROBE_IN_Z = 0x28,       /* stack: probe position z */
    STK_PROBE_ALT = 0x8,         /* stack: scratch buffer for the corner probes' second result */
    STK_INTBUF_A = 0x30,         /* stack: int-to-float magic double scratch */
    STK_INTBUF_B = 0x38,
    STK_INTBUF_C = 0x40
};

static void h117_g4_probe(CPUState* ctx, u32 self, u32 sp, u32 arg6) {
    const u32 method = g_u32(ctx, g_u32(ctx, self + MESH_VTABLE) + VT_MESH_PROBE);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, sp + STK_PROBE_OUT, sp + STK_PROBE_IN, arg6, 0);
}

/** After a probe: raise the stored grid height at `cell` when the probed height (sp+0x18) is larger. */
static void h117_g4_raise(CPUState* ctx, u32 sp, u32 cell) {
    const float probed = g_f32(ctx, sp + STK_PROBE_HEIGHT);
    const float stored = g_f32(ctx, cell);
    set_fpr(ctx, 1, probed);
    if (probed > stored) write_f32(ctx, cell, probed);
}

/** Writes the 0x43300000 magic pair for an int at `at` and returns (float)(that double - bias) (int to float idiom). */
static float h117_g4_int2f(CPUState* ctx, u32 at, u32 value, double bias) {
    g_w32(ctx, at, 0x43300000u);
    g_w32(ctx, at + 4, value ^ 0x80000000u);
    return (float)(read_f64(ctx, at) - bias);
}

/* helper from draft 5 */
/* Static helpers of group 5: the "load a pointer field, release it with a callee, clear the field" pattern that the
 * original repeats inline. It leaves the field value (or the callee's result) in r3 exactly like the original. */
static void h117_g5_release(CPUState* ctx, u32 field, u32 callee) {
    const u32 object = g_u32(ctx, field);
    ctx->gpr[3] = object;
    if (object != 0) {
        guest_call(ctx, callee, object);
        g_w32(ctx, field, 0);
    }
}

/** 8009325C PSO3_ByteSwap16And32_Alt10 (14 instructions). Byte-swaps, in place, the 16-bit value at +2 and the 32-bit value at +4 of a record.
 *  Arguments: r3 = record. Returns the callee's r3 (record + 4). */
void port_ByteSwap16And32_Alt10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* swap the u16 at +2, then the u32 at +4 */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 2);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);     /* PSO3_ByteSwap32InPlace; its r3 is ours */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/* TODragonfly field object (port_TODragonfly_Ctor): fields, constants from the float pool and stack slots. */
enum {
    DFLY_NAME_WORD = 0x0,          /* word copied from r13-0x7BD8 (set by the flyer constructors) */
    DFLY_VTABLE = 0x18,            /* vtable pointer */
    DFLY_START_POS = 0x38,         /* vec3: start position (copied to DFLY_HOVER_POS) */
    DFLY_BASE_Y = 0x68,            /* f32: height the hover height is derived from */
    DFLY_FLAP_COUNT_A = 0x84,      /* u32: random count of the first flap range */
    DFLY_FLAP_COUNT_B = 0x88,      /* u32: random count of the second flap range */
    DFLY_ZERO_CC = 0xCC,           /* u32: cleared */
    DFLY_HOVER_HEIGHT = 0xD0,      /* f32: DFLY_BASE_Y + hover rise */
    DFLY_HOVER_POS = 0xD4,         /* vec3: copy of DFLY_START_POS */
    DFLY_CLEARED_E0 = 0xE0,        /* f32: set to 0.0 (the three floats E0/E4/E8 are the resting offset) */
    DFLY_CLEARED_E4 = 0xE4,
    DFLY_CLEARED_E8 = 0xE8,
    DFLY_BOB_AMPLITUDE = 0xEC,     /* f32: bobbing amplitude */
    DFLY_BOB_OFFSET = 0xF0,        /* f32: amplitude * sin(phase B) */
    DFLY_FLAP_PERIOD = 0xF4,       /* f32: wing-flap period */
    DFLY_FLAP_PHASE_A = 0xF8,      /* s32: integer phase (angle units) from the period */
    DFLY_FLAP_PHASE_B = 0xFC,      /* s32: random integer phase (angle units) */
    DFLY_STK_MAGIC_A = 0x8,        /* stack: int-to-float magic double scratch (hi word 0x43300000) */
    DFLY_STK_MAGIC_A_LO = 0xC,
    DFLY_STK_FCTIW_A = 0x10,       /* stack: fctiwz result double */
    DFLY_STK_FCTIW_A_LO = 0x14,
    DFLY_STK_MAGIC_B = 0x18,
    DFLY_STK_MAGIC_B_LO = 0x1C,
    DFLY_STK_FCTIW_B = 0x20,
    DFLY_STK_FCTIW_B_LO = 0x24,
    DFLY_STK_MAGIC_C = 0x28,
    DFLY_STK_MAGIC_C_LO = 0x2C
};
#define DFLY_F32_HOVER_RISE   (GUEST_R2 - 0x6C54)   /* f32 50.0: how far above the base the dragonfly hovers */
#define DFLY_F32_ZERO         (GUEST_R2 - 0x6C68)   /* f32 0.0 */
#define DFLY_F32_FLAP_STEP    (GUEST_R2 - 0x6C7C)   /* f32 0.1: period growth per count */
#define DFLY_F32_ONE          (GUEST_R2 - 0x6C80)   /* f32 1.0: base flap period */
#define DFLY_F32_FRAMES       (GUEST_R2 - 0x6C70)   /* f32 30.0: frames per second */
#define DFLY_F32_DEGREES      (GUEST_R2 - 0x6C74)   /* f32 360.0 */
#define DFLY_F32_ANGLE_UNIT   (GUEST_R2 - 0x6C78)   /* f32 182.0444: angle units (65536) per 360 degrees */
#define DFLY_F32_RAND_SCALE   (GUEST_R2 - 0x6C6C)   /* f32 3.0517578e-05 = 1/32768: scales rand() to 0..1 */

/** 800B4258 PSO3_TODragonfly_Ctor (89 instructions). Constructs a dragonfly field object: runs the flyer base constructor,
 *  sets the vtable (0x8044D938) and the hover height, copies the start position and derives the wing-flap timing
 *  (+0xF4 period float, +0xF8 / +0xFC integer phases) and the bobbing offset (+0xF0 = amplitude * sin(phase)).
 *  Argument r3 = object, returns the object. */
void port_TODragonfly_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const double bias = read_f64(ctx, G_BIAS);            /* lis -0x7fc1; lfd -0x4180: the 0x4330000080000000 magic double */
    ctx->gpr[31] = self;
    /* run the flyer base constructor, then install the dragonfly vtable */
    guest_call(ctx, PSO3_TObjFlyerBase_Ctor, self, g_u32(ctx, G_WEIGHT_OWNER_PTR));     /* PSO3_TObjFlyerBase_Ctor(self, r13[-0x5054]) */
    g_w32(ctx, self + DFLY_VTABLE, VTABLE_TODragonfly);                   /* lis -0x7fbb; addi -0x26c8: vtable pointer */
    /* hover height = base height + 50.0; remember the start position */
    set_fpr(ctx, 1, g_f32(ctx, DFLY_F32_HOVER_RISE));
    g_w32(ctx, self + DFLY_NAME_WORD, g_u32(ctx, G_CLASSNAME_TODRAGONFLY));
    g_w32(ctx, self + DFLY_ZERO_CC, 0);
    set_fpr(ctx, 0, g_f32(ctx, self + DFLY_BASE_Y));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, self + DFLY_HOVER_HEIGHT, ctx->fpr[0]);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + DFLY_HOVER_POS, self + DFLY_START_POS);
    /* clear the resting offsets (0.0), load the pool constants used below */
    set_fpr(ctx, 1, g_f32(ctx, DFLY_F32_ZERO));
    g_w32(ctx, sp + DFLY_STK_MAGIC_A, 0x43300000u);
    set_fpr(ctx, 5, bias);
    write_f32(ctx, self + DFLY_CLEARED_E8, ctx->fpr[1]);
    set_fpr(ctx, 6, g_f32(ctx, DFLY_F32_FLAP_STEP));
    write_f32(ctx, self + DFLY_CLEARED_E4, ctx->fpr[1]);
    set_fpr(ctx, 0, g_f32(ctx, DFLY_F32_ONE));
    write_f32(ctx, self + DFLY_CLEARED_E0, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, DFLY_F32_FRAMES));
    const u32 count = g_u32(ctx, self + DFLY_FLAP_COUNT_A);
    set_fpr(ctx, 2, g_f32(ctx, DFLY_F32_DEGREES));
    g_w32(ctx, sp + DFLY_STK_MAGIC_A_LO, count ^ 0x80000000u);
    set_fpr(ctx, 3, g_f32(ctx, DFLY_F32_ANGLE_UNIT));
    /* flap period = 1.0 + 0.1 * count */
    set_fpr(ctx, 4, read_f64(ctx, sp + DFLY_STK_MAGIC_A));
    set_fpr(ctx, 4, (float)(ctx->fpr[4] - ctx->fpr[5]));
    fmadds_to_fpr(ctx, 0, 6, 4, 0);                                /* f0 = f6 * f4 + f0 */
    write_f32(ctx, self + DFLY_FLAP_PERIOD, ctx->fpr[0]);
    /* phase A = (360 / (30 / period)) * 182.04 as an integer (angle units) */
    set_fpr(ctx, 0, g_f32(ctx, self + DFLY_FLAP_PERIOD));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] / ctx->fpr[0]));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] / ctx->fpr[0]));
    set_fpr(ctx, 0, (float)(ctx->fpr[3] * ctx->fpr[0]));
    {
        u64 res;                                            /* fctiwz f0; stfd 0x10(r1); lwz 0x14(r1) */
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &res)) { union { u64 u; double d; } v = { res }; ctx->fpr[0] = v.d; }
        union { double d; u64 u; } bits = { ctx->fpr[0] };
        g_w32(ctx, sp + DFLY_STK_FCTIW_A, (u32)(bits.u >> 32)); g_w32(ctx, sp + DFLY_STK_FCTIW_A_LO, (u32)bits.u);
        g_w32(ctx, self + DFLY_FLAP_PHASE_A, (u32)bits.u);
    }
    /* phase B = random 0..360 degrees in angle units: rand() * (1/32768) * 360 * 182.04 */
    const u32 rnd = guest_call(ctx, SDK_rand);           /* rand() */
    g_w32(ctx, sp + DFLY_STK_MAGIC_B_LO, rnd ^ 0x80000000u);
    set_fpr(ctx, 5, bias);
    g_w32(ctx, sp + DFLY_STK_MAGIC_B, 0x43300000u);
    set_fpr(ctx, 0, g_f32(ctx, DFLY_F32_RAND_SCALE));
    set_fpr(ctx, 1, read_f64(ctx, sp + DFLY_STK_MAGIC_B));
    set_fpr(ctx, 3, g_f32(ctx, DFLY_F32_DEGREES));
    set_fpr(ctx, 4, (float)(ctx->fpr[1] - ctx->fpr[5]));
    set_fpr(ctx, 1, g_f32(ctx, DFLY_F32_ANGLE_UNIT));
    g_w32(ctx, sp + DFLY_STK_MAGIC_C, 0x43300000u);
    set_fpr(ctx, 2, g_f32(ctx, DFLY_F32_FLAP_STEP));
    set_fpr(ctx, 4, (float)(ctx->fpr[0] * ctx->fpr[4]));
    set_fpr(ctx, 0, g_f32(ctx, DFLY_F32_ONE));
    set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[3]));
    {
        u64 res;                                            /* fctiwz f1; stfd 0x20(r1); lwz 0x24(r1) */
        if (ppc_fctiw(ctx, ctx->fpr[1], true, &res)) { union { u64 u; double d; } v = { res }; ctx->fpr[1] = v.d; }
        union { double d; u64 u; } bits = { ctx->fpr[1] };
        g_w32(ctx, sp + DFLY_STK_FCTIW_B, (u32)(bits.u >> 32)); g_w32(ctx, sp + DFLY_STK_FCTIW_B_LO, (u32)bits.u);
        g_w32(ctx, self + DFLY_FLAP_PHASE_B, (u32)bits.u);
    }
    /* bobbing amplitude = 1.0 + 0.1 * count B; bob offset = amplitude * sin(phase B) */
    const u32 count2 = g_u32(ctx, self + DFLY_FLAP_COUNT_B);
    g_w32(ctx, sp + DFLY_STK_MAGIC_C_LO, count2 ^ 0x80000000u);
    set_fpr(ctx, 1, read_f64(ctx, sp + DFLY_STK_MAGIC_C));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[5]));
    fmadds_to_fpr(ctx, 0, 2, 1, 0);                                /* f0 = f2 * f1 + f0 */
    write_f32(ctx, self + DFLY_BOB_AMPLITUDE, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + DFLY_FLAP_PHASE_B));  /* PSO3_Nj_Sin(phase) -> f1 */
    set_fpr(ctx, 0, g_f32(ctx, self + DFLY_BOB_AMPLITUDE));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    write_f32(ctx, self + DFLY_BOB_OFFSET, ctx->fpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

enum { OBJ_SUB_7CC = 0x7CC };   /* embedded sub-object handled by Object_ProcessSub7cc */

/** 800EF0A4 PSO3_Object_ProcessSub7cc (9 instructions). Calls PSO3_Object_Get14D (0x800EF0C8) on the sub-object at self + 0x7CC; returns its result. */
void port_Object_ProcessSub7cc(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* forward to the embedded sub-object */
    guest_call(ctx, PSO3_Object_Get14D, self + OBJ_SUB_7CC);
    port_frame_leave(ctx, 0x10);
}

/* Class stat tables (port_ClassStat_GetBase): one row per class/level, 12 bytes (3 floats) per row. */
#define STAT_ROW_SIZE 12
#define STAT_CLASS_3 3
#define STAT_CLASS_14 14
#define STAT_CLASS_15 15
#define STAT_TABLE_CLASS_14 G_STAT_TABLE_CLASS_14     /* rows indexed by the row argument */
#define STAT_TABLE_CLASS_3 G_STAT_TABLE_CLASS_3
#define STAT_TABLE_CLASS_15_A G_STAT_TABLE_CLASS_15_A   /* used when flags bit 0 is set */
#define STAT_TABLE_CLASS_15_B G_STAT_TABLE_CLASS_15_B
#define STAT_TABLE_DEFAULT G_STAT_TABLE_DEFAULT      /* indexed by the class itself */

/** 800EF134 PSO3_ClassStat_GetBase (55 instructions). Looks up a float base stat in the class stat tables (12 bytes per row).
 *  Arguments: r3 = class (3, 14 and 15 have their own tables, anything else uses the default table indexed by class),
 *  r4 = column (s16), r5 = row (s16), r6 = flags (bit 0 chooses between the two class-15 tables).
 *  Returns f1 = the float; r3 = the row address. */
void port_ClassStat_GetBase(CPUState* ctx) {
    const s32 cls = (s32)ctx->gpr[3];
    const u32 column = (u32)(s32)(s16)ctx->gpr[4];
    const u32 row = (u32)(s32)(s16)ctx->gpr[5];
    const u32 flags = ctx->gpr[6];
    u32 rowAddr;
    /* pick the row: classes 14, 3 and 15 have their own tables, the rest use the default table */
    if (cls == STAT_CLASS_14)
        rowAddr = STAT_TABLE_CLASS_14 + row * STAT_ROW_SIZE;           /* lis -0x7fc1; addi -0x2138 */
    else if (cls < STAT_CLASS_14 && cls == STAT_CLASS_3)
        rowAddr = STAT_TABLE_CLASS_3 + row * STAT_ROW_SIZE;           /* lis -0x7fc1; addi -0x215c */
    else if (cls > STAT_CLASS_14 && cls < 16)                  /* class 15 */
        rowAddr = ((flags & 1) ? STAT_TABLE_CLASS_15_A : STAT_TABLE_CLASS_15_B) + row * STAT_ROW_SIZE; /* lis -0x7fc1; addi -0x2108 / -0x20e4 */
    else
        rowAddr = STAT_TABLE_DEFAULT + (u32)cls * STAT_ROW_SIZE;      /* default table: lis -0x7fc1; addi -0x2240, indexed by the class */
    /* r3 = row address, f1 = the float in the requested column */
    ctx->gpr[3] = rowAddr;
    set_fpr(ctx, 1, g_f32(ctx, rowAddr + (column << 2)));
}

/** 800F6E14 PSO3_ByteSwapU16At2U32At4Alt2 (13 instructions). Byte-swaps the record at `self` (u16 at +2, u32 at +4), then the u32 at +8. Returns the last callee's r3. */
void port_ByteSwapU16At2U32At4Alt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap_U16At2_U32At4, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F6EA4 PSO3_Rec8_Copy_b_Thunk5 (15 instructions). Copies the 8-byte record at arg4 into self (Rec8_Copy_b), then the word at +8 as well; returns self. */
void port_Rec8_Copy_b_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_Rec8_Copy_b, self, src);
    const u32 tail = g_u32(ctx, src + 8);
    ctx->gpr[0] = tail;
    g_w32(ctx, self + 8, tail);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F9344 PSO3_Nop_Thunk12 (12 instructions). Calls an empty function and returns its argument. Arguments: r3 = object. Returns r3 = object. */
void port_Nop_Thunk12(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nop_80026208, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 800F9374 PSO3_Nop_Thunk11 (12 instructions). Calls the no-op 0x80026208 with self and returns self. */
void port_Nop_Thunk11(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nop_80026208, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80109FB4 PSO3_MoveAndByteSwap32_2_Thunk (18 instructions). Reads the entry `index` of the 8-byte table at 0x80453614, calls PSO3_MoveAndByteSwap32_2, then calls the function pointer stored at entry+4 with the value just read as its r3. */
void port_MoveAndByteSwap32_2_Thunk(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    const u32 entry = 0x80450000u + 0x3614u /* lis -0x7fbb; addi 0x3614 */ + (index << 3);
    const u32 method = g_u32(ctx, entry + 4);
    ctx->gpr[3] = entry;
    ctx->gpr[31] = method;
    const u32 value = guest_call(ctx, PSO3_MoveAndByteSwap32_2, entry);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8011B74C PSO3_ClearHandSlot (15 instructions). Resets a hand slot: byte 0 = 0, byte 1 = 0xFF, word +4 = 0, then clears the card event data at +8. */
void port_ClearHandSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    g_w8(ctx, self, 0);
    g_w8(ctx, self + 1, 0xFF);
    g_w32(ctx, self + 4, 0);
    guest_call(ctx, PSO3_ClearCardEventData, self + 8, 0, self);        /* PSO3_ClearCardEventData; r4 = 0, r5 = self left over */
    port_frame_leave(ctx, 0x10);
}

/** 801238B4 PSO3_Table_Sum18B (11 instructions). Sums the 18 words of the table at 0x804A80E0 (lis -0x7fb5; addi -0x7f20)
 *  and returns the sum in r3. */
void port_Table_Sum18B(CPUState* ctx) {
    const u32 table = G_TABLE_ENEMY_SET_COUNTS;                          /* lis -0x7fb5; addi -0x7f20 */
    u32 sum = 0, word = 0;
    for (u32 i = 0; i < 18; i++) {
        word = g_u32(ctx, table + 4 * i);
        sum += word;
    }
    ctx->gpr[0] = word;
    ctx->gpr[4] = 0x48;
    ctx->gpr[5] = table;
    ctx->gpr[3] = sum;
}

/** 801238E0 PSO3_Table_Sum18 (11 instructions). Returns the 32-bit sum of the 18 words at 0x804A8098. */
void port_Table_Sum18(CPUState* ctx) {
    const u32 table = 0x804B0000u - 0x7F68u;    /* lis -0x7fb5; addi -0x7f68 = 0x804A8098 */
    u32 sum = 0, word = 0;
    for (u32 i = 0; i < 18; i++) {
        word = g_u32(ctx, table + 4 * i);
        sum += word;
    }
    ctx->gpr[0] = word;
    ctx->gpr[4] = 18 * 4;
    ctx->gpr[5] = table;
    ctx->ctr = 0;
    ctx->gpr[3] = sum;
}

/* ObjLayer5070 fields (named in readability round 3). */
enum {
    OBJLAYER_FLAGS = 0x1C,   /* u32 flag word; bit 0 = locked while the children update */
};

/** 801337EC PSO3_ObjLayer5070_UpdateLocked (18 instructions). Sets lock bit 0 of self+0x1C, updates the children of the object in the global at r13-0x5070, then clears the bit. */
void port_ObjLayer5070_UpdateLocked(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + OBJLAYER_FLAGS, g_u32(ctx, self + OBJLAYER_FLAGS) | 1);
    guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, g_u32(ctx, G_GAME_OBJ_ROOT_B));
    const u32 flags = g_u32(ctx, self + OBJLAYER_FLAGS) & 0xFFFFFFFEu;
    ctx->gpr[0] = flags;
    g_w32(ctx, self + OBJLAYER_FLAGS, flags);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8014A578 PSO3_Window_CopyLayoutSlotD (12 instructions). Copies slot 77E0 to 77DC, then sets the layout slot (r13-0x77E0) to 0x11 and the flag at r13-0x4FF0 to 1. */
void port_Window_CopyLayoutSlotD(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = 0x11;
    ctx->gpr[0] = 1;
    g_w32(ctx, G_SESSION_MODE, 0x11);
    g_w32(ctx, G_SESSION_STATE, 1);
    port_frame_leave(ctx, 0x10);
}

/* attacker card fields (names as in layout.h) */
enum { ATK_IMMUNE_BITS = 0x5C, ATKBIT_SILENT = 0x40 };

/* TAdChrSelPlyPlateGC fields (same names as sys/ad_chr_sel_ply_plate_gc.c) */
enum { PLATE_CHANNELS = 0x444, PLATE_ACTIVE_CELLS = 0x4DC, PLATE_SEL_WORDS = 0x500 };

/** 8019EA74 PSO3_Ae_ClearSlotFields (22 instructions). Clears the per-slot fields of four 12-byte entries and the slot's word at +0x4DC,
 *  and fills four global floats with a constant. Arguments: r3 = object, r4 = slot. Returns r3 = object + slot * 4. */
void port_Ae_ClearSlotFields(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 slotOff = ctx->gpr[4] << 2;
    const u32 floats = G_CHRSEL_FLOATS;             /* lis -0x7fba; addi 0x6be0 */
    const u32 entry = self + slotOff;
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x51CCu));
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, entry + i * 0xC + PLATE_CHANNELS, 0);
        write_f32(ctx, floats + i * 4, ctx->fpr[0]);
        g_w32(ctx, entry + i * 0xC + PLATE_SEL_WORDS, 0);
    }
    ctx->ctr = 0;
    g_w32(ctx, entry + PLATE_ACTIVE_CELLS, 0);
    ctx->gpr[3] = entry;
}

/** 801A0A0C PSO3_Object_ProcessTwo (13 instructions). Initialises the two 31-entry lists at object+0 and object+0xF8
 *  (PSO3_List_Init31 each). Argument r3 = object. */
void port_Object_ProcessTwo(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_List_Init31, self);
    guest_call(ctx, PSO3_List_Init31, self + 0xF8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** Probe the board mesh through its virtual method (vtable slot 0x2C of the object's vtable at +0xC):
 *  method(self, out vec at sp+0x14, in vec at sp+0x20, arg6, 0). */

#define MULTISAVE_SLOTS 4           /* slots of table 0x80466B38 */
#define MULTISAVE_BIG_VALUE 3       /* a clamped slot value above this selects the layout-slot-D path */

/** 801A96DC PSO3_TAdMultiSaveGC_FinishAndLeave (29 instructions). Marks the screen object (r3) for deletion; if any of the four slots of table 0x80466B38 holds a clamped value above 3, copies the layout slot D (scene 0x11), otherwise sets scene sub-mode 0x0B. */
void port_TAdMultiSaveGC_FinishAndLeave(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* mark this screen for deletion */
    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    /* look for a used slot whose clamped value is above 3 */
    u32 found = 0;
    u32 slot;
    for (slot = 0; slot < MULTISAVE_SLOTS; slot++) {
        ctx->gpr[30] = slot;
        if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, slot) != 0) {
            if ((s32)guest_call(ctx, PSO3_Table80466b38_GetClamped, slot) > MULTISAVE_BIG_VALUE)
                found = 1;
        }
    }
    ctx->gpr[31] = found;
    /* leave: layout slot D if found, otherwise scene sub-mode 0x0B */
    if (found) guest_call(ctx, PSO3_Window_CopyLayoutSlotD);
    else guest_call(ctx, PSO3_Scene_SetSubMode0B);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* B-slot character select screen (port_TAdChrSelBSlotGC_StateEnter): fields (windows named by offset). */
enum {
    BSLOT_STATE = 0x1C,          /* s32: next state chosen by StateEnter */
    BSLOT_COUNTER = 0x24,        /* s32: frame counter, reset when stepping back */
    BSLOT_OBJECT_118 = 0x28,     /* sub-object cleared with Object_Clear118(obj, 2) */
    BSLOT_SLOT_TABLE = 0x2C,     /* sub-object reset with TAdChrSel_ResetSlotTable */
    BSLOT_SLOTS_43C = 0x30,      /* sub-object cleared with TAdChrSel_ClearSlots43C */
    BSLOT_ARRAY_1A8 = 0x34,      /* sub-object cleared with Array_Clear1a8 */
    BSLOT_MESSAGE_WINDOW = 0x40, /* message window, created once the counter is above 10 */
    BSLOT_WIN_44 = 0x44, BSLOT_WIN_48 = 0x48, BSLOT_WIN_4C = 0x4C, BSLOT_WIN_50 = 0x50, BSLOT_WIN_54 = 0x54,
    BSLOT_WIN_58 = 0x58, BSLOT_WIN_5C = 0x5C, BSLOT_WIN_60 = 0x60, BSLOT_WIN_64 = 0x64, BSLOT_WIN_68 = 0x68,
    BSLOT_UIOBJ_6C = 0x6C, BSLOT_UIOBJ_70 = 0x70,   /* objects released with UIObject_DeleteWrap */
    BSLOT_WIN_74 = 0x74, BSLOT_WIN_78 = 0x78, BSLOT_WIN_7C = 0x7C,
    BSLOT_STEP_ABOVE = 0x0D,     /* transition step above this: leave to state 2 */
    BSLOT_STEP_BELOW = 0x0C,     /* transition step below this: back to state 1 */
    BSLOT_COUNTER_MSG = 0x0A     /* counter above this creates the message window */
};

/** 801AFAB0 PSO3_TAdChrSelBSlotGC_StateEnter (161 instructions). Closes / deletes every window and sub-object of the
 * B-slot character select screen, then picks the next state from the transition step (>13: state 2; <12: state 1 and
 * counter reset; otherwise creates the message window once the counter is above 10). */
void port_TAdChrSelBSlotGC_StateEnter(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* close / delete every window and UI object of the screen */
    h117_g5_release(ctx, self + BSLOT_WIN_44, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_48, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_4C, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_UIOBJ_6C, PSO3_UIObject_DeleteWrap);
    h117_g5_release(ctx, self + BSLOT_UIOBJ_70, PSO3_UIObject_DeleteWrap);
    h117_g5_release(ctx, self + BSLOT_WIN_74, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_78, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_7C, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_50, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_54, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_58, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_5C, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_60, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_64, PSO3_Window_Close);
    h117_g5_release(ctx, self + BSLOT_WIN_68, PSO3_Window_Close);

    /* reset the sub-objects (each only when present) */
    ctx->gpr[3] = g_u32(ctx, self + BSLOT_SLOT_TABLE);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_TAdChrSel_ResetSlotTable, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, self + BSLOT_SLOTS_43C);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_TAdChrSel_ClearSlots43C, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, self + BSLOT_ARRAY_1A8);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_Array_Clear1a8, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, self + BSLOT_OBJECT_118);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_Object_Clear118, ctx->gpr[3], 2);

    /* choose the next state from the transition step */
    const s32 step = (s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self);           /* GetTransitionStep */
    if (step > BSLOT_STEP_ABOVE) {
        h117_g5_release(ctx, self + BSLOT_MESSAGE_WINDOW, PSO3_Window_Close);
        g_w32(ctx, self + BSLOT_STATE, 2);
    } else {
        const s32 step2 = (s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self);
        if (step2 < BSLOT_STEP_BELOW) {
            h117_g5_release(ctx, self + BSLOT_MESSAGE_WINDOW, PSO3_Window_Close);
            ctx->gpr[3] = 0;
            g_w32(ctx, self + BSLOT_COUNTER, 0);
            g_w32(ctx, self + BSLOT_STATE, 1);
        } else if ((s32)g_u32(ctx, self + BSLOT_COUNTER) > BSLOT_COUNTER_MSG && g_u32(ctx, self + BSLOT_MESSAGE_WINDOW) == 0) {
            u32 scene = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, ctx->gpr[3]);      /* GetParentScene (r3 = step left over) */
            if (scene == 0)
                scene = guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreateAndMark, 2);
            scene = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene, scene);
            g_w32(ctx, self + BSLOT_MESSAGE_WINDOW, guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, scene, 1, 1));   /* CreateMessageWindow */
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801DCE64 PSO3_BoardMesh_BuildHeightGrid (170 instructions). Fills the 16x16 height grid of a board mesh object: for each
 *  cell (i, j) it probes the mesh through virtual method +0x2C at the cell centre (the result vector is copied to
 *  cell+0x10, a second result goes to cell+0xC10) and at the four corners offset by +-f31, keeping the largest probed
 *  height in the cell's height float (+0x14). Cell = self + j*0xC0 + i*12. Argument r3 = mesh object.
 *  CHECK: callee-saved r23-r31 / f26-f31 are not mirrored in the registers (kept in C locals; they are never changed). */
void port_BoardMesh_BuildHeightGrid(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xD0);
    const float f30 = g_f32(ctx, GUEST_R2 - 0x4910);
    const float f31 = g_f32(ctx, GUEST_R2 - 0x4908);
    const double bias = read_f64(ctx, G_GAME_MAGIC_S32_B);            /* lis -0x7fbf; lfd 0x4980 */
    for (u32 i = 0; i < 16; i++) {
        const u32 row = i * 12;                             /* r31 */
        const float i1 = h117_g4_int2f(ctx, sp + STK_INTBUF_A, i, bias);
        const float fi = h117_g4_int2f(ctx, sp + STK_INTBUF_B, i, bias);
        const float xp = (float)((double)f31 + (double)i1); /* f28 */
        const float xm = (float)((double)fi - (double)f31); /* f27 */
        for (u32 j = 0; j < 16; j++) {
            const u32 col = j * 0xC0;                       /* r30 */
            const u32 cell = self + col + row;              /* r26 */
            const u32 height = cell + CELL_HEIGHT;
            float zp, zm;                                   /* f26 */
            float fj;

            /* centre probe: (i, f30, j) */
            const float cx = h117_g4_int2f(ctx, sp + STK_INTBUF_B, i, bias);
            const float cz = h117_g4_int2f(ctx, sp + STK_INTBUF_A, j, bias);
            write_f32(ctx, sp + STK_PROBE_IN, cx);
            write_f32(ctx, sp + STK_PROBE_IN_Y, f30);
            write_f32(ctx, sp + STK_PROBE_IN_Z, cz);
            h117_g4_probe(ctx, self, sp, cell + CELL_PROBE_ALT);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, cell + CELL_PROBE_VEC, sp + STK_PROBE_OUT);

            /* corner probes: z = j + f31 (zp) then z = j - f31 (zm) */
            fj = h117_g4_int2f(ctx, sp + STK_INTBUF_C, j, bias);
            write_f32(ctx, sp + STK_PROBE_IN, xp);
            write_f32(ctx, sp + STK_PROBE_IN_Y, f30);
            zp = (float)((double)f31 + (double)fj);
            write_f32(ctx, sp + STK_PROBE_IN_Z, zp);
            h117_g4_probe(ctx, self, sp, sp + STK_PROBE_ALT);
            h117_g4_raise(ctx, sp, height);

            write_f32(ctx, sp + STK_PROBE_IN, xm);
            write_f32(ctx, sp + STK_PROBE_IN_Y, f30);
            write_f32(ctx, sp + STK_PROBE_IN_Z, zp);
            h117_g4_probe(ctx, self, sp, sp + STK_PROBE_ALT);
            h117_g4_raise(ctx, sp, height);

            fj = h117_g4_int2f(ctx, sp + STK_INTBUF_C, j, bias);
            write_f32(ctx, sp + STK_PROBE_IN, xp);
            write_f32(ctx, sp + STK_PROBE_IN_Y, f30);
            zm = (float)((double)fj - (double)f31);
            write_f32(ctx, sp + STK_PROBE_IN_Z, zm);
            h117_g4_probe(ctx, self, sp, sp + STK_PROBE_ALT);
            h117_g4_raise(ctx, sp, height);

            write_f32(ctx, sp + STK_PROBE_IN, xm);
            write_f32(ctx, sp + STK_PROBE_IN_Y, f30);
            write_f32(ctx, sp + STK_PROBE_IN_Z, zm);
            h117_g4_probe(ctx, self, sp, sp + STK_PROBE_ALT);
            h117_g4_raise(ctx, sp, height);
        }
    }
    port_frame_leave(ctx, 0xD0);
}

#define TBOARDVIEWHELPERS_VTABLE_BASE G_RULER_ALT_VTABLE   /* vtable word installed at +8 while destructing */
enum { BVH_VTABLE = 0x8 };

/** 801E8114 PSO3_TBoardViewHelpers_Dtor (22 instructions). Destructor: sets the vtable word at +8, runs the
 * TCardRulerAction destructor, and frees the object when the (signed 16-bit) flag argument is positive. Returns self. */
void port_TBoardViewHelpers_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        /* install the vtable, run the base destructor, free if requested */
        g_w32(ctx, self + BVH_VTABLE, TBOARDVIEWHELPERS_VTABLE_BASE /* lis -0x7fb9; addi -0x2768 */);
        guest_call(ctx, PSO3_TCardRulerAction_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Module table (port_ModuleTable_FindWidgetOwner): 0x18-byte records ending at the first one whose handler is 0. */
#define MODULE_TABLE G_MODULE_TABLE    /* lis -0x7fb9; addi 0x3134 */
enum {
    MODULE_SIZE = 0x18,
    MODULE_HANDLER = 0x8,           /* vtable-like handler: method(widget, object) */
    MODULE_REFCOUNT = 0x10          /* s32: users of the module; 0 = not initialised yet */
};

/** 8021248C PSO3_ModuleTable_FindWidgetOwner (58 instructions). Looks up module `(r4, r5)` and, via the vtable at its +8, hands it the widget (r3) with the object of PSO3_Object_Get66d4. Returns that call's r3, or 0 if the module table is off / the module is missing. */
void port_ModuleTable_FindWidgetOwner(CPUState* ctx) {
    const u32 widget = ctx->gpr[3], idArg1 = ctx->gpr[4], idArg2 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = widget;
    /* module table switched off: nothing to do */
    if (g_u32(ctx, G_MODULES_INIT_DONE) == 0) { ctx->gpr[3] = 0; goto done; }
    /* find the module by id */
    const u32 module = guest_call(ctx, PSO3_ModuleTable_FindById, idArg1, idArg2);
    ctx->gpr[31] = module;
    if (module == 0) { ctx->gpr[3] = 0; goto done; }
    {
        /* the 0x18-byte records at 0x80473134 end at the first one whose +8 is 0; a record matches when its
         * +0x10 count is positive and its +0 pointer equals module[0] */
        u32 rec = MODULE_TABLE;        /* lis -0x7fb9; addi 0x3134 */
        u32 found = 0;
        while (g_u32(ctx, rec + MODULE_HANDLER) != 0) {
            if ((s32)g_u32(ctx, rec + MODULE_REFCOUNT) > 0 && g_u32(ctx, rec) == g_u32(ctx, module)) { found = 1; break; }
            rec += MODULE_SIZE;
        }
        ctx->gpr[4] = found;
        ctx->gpr[5] = rec;
        if (!found) {
            const u32 count = g_u32(ctx, module + MODULE_REFCOUNT);
            ctx->gpr[3] = count;
            if (count == 0) {
                g_w32(ctx, module + MODULE_REFCOUNT, count + 1);
                const u32 init = g_u32(ctx, module);
                ctx->gpr[12] = init;
                ctx->ctr = init;
                guest_call(ctx, init, count);   /* module's first word is a function pointer; called with r3 = 0 */
            }
        }
    }
    {
        /* hand the widget and the global object to the module's handler */
        guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, widget);
        const u32 obj = guest_call(ctx, PSO3_Object_Get66d4);   /* PSO3_Object_Get66d4 (r3 passes through) */
        const u32 method = g_u32(ctx, module + MODULE_HANDLER);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, widget, obj);
    }
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802125F8 PSO3_ModuleTable_FindWidgetOwner_Thunk (11 instructions). Calls PSO3_ModuleTable_FindWidgetOwner(r3, 0x80473134, r4)
 *  with the module table address as second argument. Arguments: r3, r4. Returns the callee's r3. */
void port_ModuleTable_FindWidgetOwner_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ModuleTable_FindWidgetOwner, a3, MODULE_TABLE /* lis -0x7fb9; addi 0x3134 */, a4, 0x80470000u /* lis -0x7fb9: r6 left over */);
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 8022E78C PSO3_ByteSwap16At2And16Alt55 (13 instructions). Byte-swaps the 16-bit value at +2 (0x8000FEBC), then the one at +0x10 (0x800FC900). */
void port_ByteSwap16At2And16Alt55(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x10);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022E834 PSO3_ByteSwap16At2And16Alt18 (15 instructions). Byte-swaps the 16-bit fields of a record: the halfword at
 *  +2 (PSO3_ByteSwap16AtPlus2), the one at +0x10 and the block at +0x14 (PSO3_ByteSwap16InPlace_Thunk3).
 *  Argument r3 = record. */
void port_ByteSwap16At2And16Alt18(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x10);
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk3, self + 0x14);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022ECC8 PSO3_ByteSwap16At2And16Alt16 (15 instructions). Byte-swaps the u16 at self+2, the u16 at +8 and the u16 at +0xC. Returns the last callee's r3. */
void port_ByteSwap16At2And16Alt16(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 8);
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk3, self + 0xC);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8023F7A0 PSO3_Battle_ProcessActionQueue (229 instructions). Walks the queued battle actions of the battle object starting at the
 *  current index (+0x1B24, valid 0..0x1F): skips actions whose card is not on the local side, resolves the first usable one, sends its
 *  event packet, broadcasts the card ability events and replicates card state to all players. If the queue is exhausted it starts the
 *  player turns instead. Arguments: r3 = battle object. Returns the r3 of the last call (PublishAllPlayers), or the object if the
 *  index is out of range.
 *  Host-side effects: network event packet (PSO3_Battle_SendEventPacket), card/player state replication packets. */
void port_Battle_ProcessActionQueue(CPUState* ctx) {
    enum { QUEUE_INDEX = 0x1B24, QUEUE_COUNT = 0xE20, QUEUE_CARDS = 0xE24, QUEUE_ACTIONS = 0xEA4, ACTION_SIZE = 0x64,
           PLAYERS = 0xE00, RESULT_WORDS = 0x1B2C, TEAM = 0x34, SERVER = 0xDE0, TURN_FLAG = 0x1B28,
           /* action-context copies kept in the battle object (ActionCtx_Copy targets) */
           SAVED_ACTION_CTX = 0x1EF0, SAVED_ACTION_CTX2 = 0x1DC4, SAVED_ACTION_CTX3 = 0x1E28, SAVED_ACTION_CTX4 = 0x1E8C,
           CUR_CTX_PTR = 0x1F54, CUR_CTX_PTR2 = 0x1F58,       /* pointers to the stack contexts ctxC / ctxB */
           STK_CTX_A = 0xDC, STK_PACKET_BUF = 0x6C, STK_CTX_B = 0x8, STK_CTX_C = 0x78, STK_CTX_C_INDEX = 0x74 };
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x150);
    const u32 ctxA = sp + STK_CTX_A, packet = sp + STK_PACKET_BUF, ctxB = sp + STK_CTX_B, ctxC = sp + STK_CTX_C;
    ctx->gpr[31] = self;
    const s32 start = g_s32(ctx, self + QUEUE_INDEX);
    if (start >= 0 && start < 0x20) {
        /* find the first queued action of the local side whose targets resolve to a card */
        for (;;) {
            const s32 index = g_s32(ctx, self + QUEUE_INDEX);
            if (!(index < g_s32(ctx, self + QUEUE_COUNT))) break;
            const u32 card = g_u32(ctx, self + ((u32)index << 2) + QUEUE_CARDS);
            ctx->gpr[29] = card;
            guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, ctxA);                       /* ActionCtx_PrepareExec */
            const u32 side = guest_call(ctx, PSO3_Object_Get44C_80240B98, self);      /* Object_Get44C */
            ctx->gpr[30] = side;
            if ((s32)guest_call(ctx, PSO3_Card_GetSide_8023636C, card) == (s32)side) { /* Card_GetSide */
                const u32 index2 = g_u32(ctx, self + QUEUE_INDEX);
                guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, ctxA, self + index2 * ACTION_SIZE + QUEUE_ACTIONS); /* ActionCtx_Copy */
                guest_call(ctx, PSO3_Action_ResolveTargets_8023F150, self, ctxA);             /* Action_ResolveTargets */
                if (guest_call(ctx, PSO3_Ctx_GetCardByHandle_Thunk, self, ctxA) != 0) break; /* Ctx_GetCardByHandle_Thunk */
            }
            g_w32(ctx, self + QUEUE_INDEX, g_u32(ctx, self + QUEUE_INDEX) + 1);
        }

        if (g_s32(ctx, self + QUEUE_INDEX) < g_s32(ctx, self + QUEUE_COUNT)) {
            for (u32 i = 0; i < 4; i++) g_w32(ctx, self + RESULT_WORDS + i * 4, 0);
            ctx->ctr = 0;
            guest_call(ctx, PSO3_BattleCmdHandler_29, packet);                     /* BattleCmdHandler_29 */
            guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, ctxB);                       /* ActionCtx_PrepareExec */
            const u32 index = g_u32(ctx, self + QUEUE_INDEX);
            ctx->gpr[30] = ctxC;
            g_w8(ctx, sp + STK_CTX_C_INDEX, index);
            guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, ctxC, self + index * ACTION_SIZE + QUEUE_ACTIONS);
            guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, self + SAVED_ACTION_CTX, ctxC);
            guest_call(ctx, PSO3_Action_ResolveTargets_8023F150, self, ctxC);                 /* Action_ResolveTargets */
            guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, ctxB, ctxC);
            guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, self + SAVED_ACTION_CTX2, ctxC);
            g_w32(ctx, self + CUR_CTX_PTR, ctxC);
            g_w32(ctx, self + CUR_CTX_PTR2, ctxB);
            guest_call(ctx, PSO3_ByteSwap16At2And16Thunk3, packet);                     /* ByteSwap16At2And16Thunk3 */
            guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, packet);               /* Battle_SendEventPacket */
            guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, self + SAVED_ACTION_CTX3, ctxC);
            guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, self + SAVED_ACTION_CTX4, ctxB);
            guest_call(ctx, PSO3_CardAbility_BroadcastEvent_Queued01_8024B380, g_u32(ctx, self + SERVER), ctxB); /* CardAbility_BroadcastEvent_Queued01 */

            /* three rounds of: recompute the acting card's attack power and targetable flags, then broadcast (rounds 1, 2) / replicate (round 3) */
            for (int round = 0; round < 3; round++) {
                u32 card = g_u32(ctx, self + (g_u32(ctx, self + QUEUE_INDEX) << 2) + QUEUE_CARDS);
                guest_call(ctx, PSO3_Card_ComputeAttackPower_80236EE8, card, 1, 0);             /* Card_ComputeAttackPower */
                card = g_u32(ctx, self + (g_u32(ctx, self + QUEUE_INDEX) << 2) + QUEUE_CARDS);
                guest_call(ctx, PSO3_Battle_UpdateTargetableFlags_80236BA0, card, card, ctxB);       /* Battle_UpdateTargetableFlags */
                if (round == 2) {
                    card = g_u32(ctx, self + (g_u32(ctx, self + QUEUE_INDEX) << 2) + QUEUE_CARDS);
                    guest_call(ctx, PSO3_Card_ReplicateState_80237794, card, 0);            /* Card_ReplicateState */
                    break;
                }
                card = g_u32(ctx, self + (g_u32(ctx, self + QUEUE_INDEX) << 2) + QUEUE_CARDS);
                if (guest_call(ctx, PSO3_BitSet_TestAt24_8024E7DC, card + ATK_IMMUNE_BITS, ATKBIT_SILENT) == 0) { /* BitSet_TestAt24 */
                    const u32 server = g_u32(ctx, self + SERVER);
                    card = g_u32(ctx, self + (g_u32(ctx, self + QUEUE_INDEX) << 2) + QUEUE_CARDS);
                    guest_call(ctx, round == 0 ? PSO3_CardAbility_BroadcastEvent_Base0a_80249D24 : PSO3_CardAbility_BroadcastEvent_Base22_80249F34, server, card, ctxB); /* BroadcastEvent_Base0a / Base22 */
                }
            }
            for (u32 i = 0; i < 4; i++) {
                ctx->gpr[29] = i; ctx->gpr[30] = i * 4;
                const u32 player = g_u32(ctx, self + PLAYERS + i * 4);
                if (player) guest_call(ctx, PSO3_CardSet_ReplicateAll, player, 0); /* CardSet_ReplicateAll */
            }
        } else {
            /* queue exhausted: begin the turns of the local team's players */
            g_w32(ctx, self + TURN_FLAG, 0);
            for (u32 i = 0; i < 4; i++) {
                ctx->gpr[29] = i; ctx->gpr[30] = i * 4;
                const u32 player = g_u32(ctx, self + PLAYERS + i * 4);
                if (player) {
                    const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, player);      /* Session_GetTeamIndex */
                    if (g_s32(ctx, self + TEAM) == (s32)team)
                        guest_call(ctx, PSO3_Battle_BeginPlayerTurn, self, (u32)(s32)(s16)i, 4, 0); /* Battle_BeginPlayerTurn */
                }
            }
            guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);                    /* TCardServer_BroadcastRulesIfChanged */
            guest_call(ctx, PSO3_Battle_PublishAllPlayers, self, 0);                    /* Battle_PublishAllPlayers */
        }
        guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
        guest_call(ctx, PSO3_Battle_PublishAllPlayers, self, 0);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x150);
}

/** 802430A8 PSO3_GetGlobalByte6CCC_Thunk6 (16 instructions). Runs GetGlobalByte6CCC on self, then sets byte +4 = 0x1C and byte +1 = 0x16; returns self. */
void port_GetGlobalByte6CCC_Thunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    g_w8(ctx, self + 4, 0x1C);
    g_w8(ctx, self + 1, 0x16);
    ctx->gpr[0] = 0x16;
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802430E8 PSO3_BattleCmdHandler_46 (16 instructions). Initialises the command record `self`: runs PSO3_GetGlobalByte6CCC on it, then sets byte +4 = 0x46 (command id) and byte +1 = 0x33. Returns self. */
void port_BattleCmdHandler_46(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    g_w8(ctx, self + 4, 0x46);
    g_w8(ctx, self + 1, 0x33);
    ctx->gpr[0] = 0x33;
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80243170 PSO3_GetGlobalByte6CCC_Thunk5 (16 instructions). Initialises a 5-byte command record: runs the global-byte initialiser,
 *  then stores type 0x5B at +1 and 7 at +4. Arguments: r3 = record. Returns r3 = record. */
void port_GetGlobalByte6CCC_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    g_w8(ctx, self + 4, 7);
    g_w8(ctx, self + 1, 0x5B);
    ctx->gpr[0] = 0x5B;
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 80252A58 PSO3_Vec3_Copy_ThunkA (30 instructions). Initialises an object: +0x54 = 0x31C7, +0xA4 = 4, floats f1/f2 at
 *  +0x100/+0x104, then copies vectors: +0x114 <- +0xCC, +0x120 <- arg4, +0x12C <- +0xD8, +0x138 <- arg5.
 *  Arguments: r3 = object, r4 / r5 = source vectors, f1 / f2 = floats. Returns whatever the last Vec3_Copy leaves in r3. */
void port_Vec3_Copy_ThunkA(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const double f1 = ctx->fpr[1], f2 = ctx->fpr[2];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = arg5;
    g_w32(ctx, self + 0x54, 0x31C7);
    g_w32(ctx, self + 0xA4, 4);
    write_f32(ctx, self + 0x100, f1);
    write_f32(ctx, self + 0x104, f2);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + 0x114, self + 0xCC);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + 0x120, arg4);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + 0x12C, self + 0xD8);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + 0x138, arg5);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80253620 PSO3_Vec3_Copy_ThunkT (31 instructions). Projects vector r5 along vector r4 until the Y component is cleared:
 *  out = (x5 - y5*x4/y4, 0, z5 - y5*z4/y4); if y4 == 0 it just copies r5 to the output.
 *  Arguments: r3 (unused), r4 = direction vec3, r5 = source vec3, r6 = output vec3. Returns f1 (last product) / the copy's results. */
void port_Vec3_Copy_ThunkT(CPUState* ctx) {
    const u32 dir = ctx->gpr[4], src = ctx->gpr[5], out = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const double f3 = g_f32(ctx, GUEST_R2 - 0x3F60u);
    const double f4 = g_f32(ctx, dir + 4);
    set_fpr(ctx, 3, f3);
    set_fpr(ctx, 4, f4);
    if (f3 == f4) {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, out, src);
    } else {
        double f1 = g_f32(ctx, src + 4);
        double f0 = g_f32(ctx, dir + 0);
        double f2 = g_f32(ctx, src + 0);
        f0 = (float)(f1 * f0);
        f0 = (float)(f0 / f4);
        f0 = (float)(f2 - f0);
        write_f32(ctx, out + 0, f0);
        f2 = g_f32(ctx, src + 4);
        f1 = g_f32(ctx, dir + 8);
        f0 = g_f32(ctx, dir + 4);
        f1 = (float)(f2 * f1);
        f2 = g_f32(ctx, src + 8);
        f0 = (float)(f1 / f0);
        f0 = (float)(f2 - f0);
        write_f32(ctx, out + 8, f0);
        write_f32(ctx, out + 4, f3);
        set_fpr(ctx, 0, f0); set_fpr(ctx, 1, f1); set_fpr(ctx, 2, f2);
    }
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 80255730 PSO3_Object_SetTwoFloats (17 instructions). SetFloatB0 (0x8025577C) with the incoming f1, then SetFloatAc (0x80255774) with f2. */
void port_Object_SetTwoFloats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double second = ctx->fpr[2];
    const double old_f31 = ctx->fpr[31], old_f31_ps1 = ctx->ps1[31];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    /* keep the second float in f31 across the first call */
    ctx->fpr[31] = ctx->ps1[31] = second;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_SetFloatB0, self);                         /* f1 / f2 still hold the arguments */
    /* now set the second float from the saved value */
    ctx->fpr[1] = ctx->ps1[1] = ctx->fpr[31];
    guest_call(ctx, PSO3_Object_SetFloatAc, self);
    ctx->fpr[31] = old_f31;
    ctx->ps1[31] = old_f31_ps1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define OWNEDTASK_BLOCK_SIZE 0x20   /* bytes allocated for the owned task */

/** 8025B2F4 PSO3_SysAlloc_ThunkF (18 instructions). Allocates 0x20 bytes (PSO3_SysAlloc) and, if that succeeded, builds an
 *  owned task for the active action in it (PSO3_OwnedTask_CreateForActiveAction(block, arg)). Argument r3 = action
 *  argument; returns the new task or 0. */
void port_SysAlloc_ThunkF(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* allocate the block, then build the task in it when that worked */
    u32 task = guest_call(ctx, PSO3_SysAlloc_8002C654, OWNEDTASK_BLOCK_SIZE);
    if (task != 0) task = guest_call(ctx, PSO3_OwnedTask_CreateForActiveAction, task, self);
    ctx->gpr[0] = task;
    ctx->gpr[3] = task;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define TSTICKDRIVENOBJECT_VTABLE G_VTABLE_TBATTLE_CAMERA_8047_DCE0   /* lis -0x7fb8; addi -0x2320 */
#define TPOSITIONADVANCER_VTABLE G_TPOSITIONADVANCER_VTABLE    /* lis -0x7fb8; addi -0x1da4 */
enum { CAMOBJ_VTABLE = 0x18 };                   /* vtable pointer of the TBattleCamera-derived objects */

/** 802686E0 PSO3_TStickDrivenObject_Dtor (22 instructions). Destructor: self (arg3, may be null), delete flags (arg4). Installs the vtable 0x8047DCE0 at +0x18, runs TBattleCamera_Dtor(self, 0) and frees the memory if the flags are positive (s16). Returns self. */
void port_TStickDrivenObject_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        /* install the vtable, run the base destructor, free if requested */
        ctx->gpr[5] = G_CARDRULER_HI;               /* lis -0x7fb8 */
        g_w32(ctx, self + CAMOBJ_VTABLE, TSTICKDRIVENOBJECT_VTABLE);    /* lis -0x7fb8; addi -0x2320 */
        ctx->gpr[0] = TSTICKDRIVENOBJECT_VTABLE;
        guest_call(ctx, PSO3_TBattleCamera_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Body of PlayerSlot_ApplyLocalConfig. self is a received slot-config packet (+5 sender index, +8 kind, +9 slot,
 * +0xA menu index, +0xC mode, +0xD flag, +0xF owner index). Every `return` is a path to the original's epilogue. */

/** 8026E9EC PSO3_TPositionAdvancer_Dtor (22 instructions). Destructor: sets the vtable (0x8047E25C) at +0x18, runs the TBattleCamera base destructor, frees the object when the delete flag (r4, signed 16-bit) is positive. Null `self` does nothing. Returns self. */
void port_TPositionAdvancer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        /* install the vtable, run the base destructor, free if requested */
        g_w32(ctx, self + CAMOBJ_VTABLE, TPOSITIONADVANCER_VTABLE);     /* lis -0x7fb8; addi -0x1da4 */
        guest_call(ctx, PSO3_TBattleCamera_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028AFC8 PSO3_Mem_ZeroThunkC_Thunk (19 instructions). Clears the four 0x110-byte records at 0x804F19E0 with PSO3_Mem_ZeroThunkC.
 *  No arguments. Returns the last callee's r3. */
void port_Mem_ZeroThunkC_Thunk(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = 0;
    ctx->gpr[30] = G_ENTRY_ROW_TABLE;                 /* lis -0x7fb1; addi 0x19e0 */
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_Mem_ZeroThunkC, ctx->gpr[30] + ctx->gpr[31]);
        ctx->gpr[29]++;
        ctx->gpr[31] += 0x110;
    } while ((s32)ctx->gpr[29] < 4);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
    (void)sp;
}

/** 8028B554 PSO3_PlayerSlot_ApplyLocalConfig (232 instructions). Handles a received player-slot config packet (arg3): byte-swaps it, checks the deck record and table entry, then by kind (+8) either forwards a 0x8C-byte reply packet over the network (kind 0) or applies (SetConfig, mode +0xC = 1 or 2) or clears (mode 0) the slot and pushes the menu sequence object (from the table by +0xA) to state 4 or 3. */
void port_PlayerSlot_ApplyLocalConfig(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x130);
    ctx->gpr[31] = self;
    /* the whole body is in h117_g1_applyconfig (its returns are the paths to this epilogue) */
    h117_g1_applyconfig(ctx, sp, self);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x130);
}

enum {
    CARDENTRY_RULE_SUBMENU = 0x84,   /* rule-select sub menu (TCCRuleSelectMenu) */
    CARDENTRY_STATE_BACK = 3         /* state the menu returns to */
};

/** 8028DF64 PSO3_TCardEntryMenu_StateRuleView (39 instructions). State handler of the card-entry menu's rule view: on the
 *  first frame of the state it creates the rule-select sub menu (stored at +0x84); if creation failed it goes back to
 *  state 3; when the sub menu asks to close it is marked for deletion, the pointer cleared and the menu returns to
 *  state 3. Argument r3 = menu. */
void port_TCardEntryMenu_StateRuleView(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* first frame of the state: create the rule-select sub menu */
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0 && g_u32(ctx, self + CARDENTRY_RULE_SUBMENU) == 0) {   /* IsStateJustChanged */
        const u32 sub = guest_call(ctx, PSO3_TCCRuleSelectMenu_New, self, 0);                       /* TCCRuleSelectMenu_New(self, 0) */
        g_w32(ctx, self + CARDENTRY_RULE_SUBMENU, sub);
    }
    /* creation failed: go back */
    if (g_u32(ctx, self + CARDENTRY_RULE_SUBMENU) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, CARDENTRY_STATE_BACK);         /* SetState(3) */
    /* the sub menu asks to close: delete it and go back */
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsCloseRequested, g_u32(ctx, self + CARDENTRY_RULE_SUBMENU)) != 0) {                /* IsCloseRequested(sub) */
        const u32 sub = g_u32(ctx, self + CARDENTRY_RULE_SUBMENU);
        if (sub != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, sub);                                       /* UIObject_MarkForDelete */
            g_w32(ctx, self + CARDENTRY_RULE_SUBMENU, 0);
        }
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, CARDENTRY_STATE_BACK);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028F5E8 PSO3_Mem_ZeroThunkCViaThunk2 (8 instructions). Calls PSO3_Mem_ZeroThunkC_Thunk (zeroes four 0x110-byte
 *  records); no arguments. */
void port_Mem_ZeroThunkCViaThunk2(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Mem_ZeroThunkC_Thunk);
    port_frame_leave(ctx, 0x10);
}

/** 8028F928 PSO3_Object_ProcessSub4268 (11 instructions). If the object pointer at r13-0x4268 is set, sets bit 0x40 of its halfword +0x74. */
void port_Object_ProcessSub4268(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, G_RULE_SLOT_WIDGET_8057DCB8);
    ctx->gpr[3] = obj;
    if (obj) {
        guest_call(ctx, PSO3_Object_Set74Bit40, obj);
        ctx->gpr[3] = obj;                       /* the callee leaves r3 unchanged */
    }
    port_frame_leave(ctx, 0x10);
}

/** 8028F9D8 PSO3_GetGlobalByte6CC8_ThunkE (16 instructions). Runs PSO3_GetGlobalByte6CC8 on the object, then sets byte +4
 *  to 0x2F and byte +1 to 0x23. Argument r3 = object; returns the object. */
void port_GetGlobalByte6CC8_ThunkE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CC8, self);
    g_w8(ctx, self + 4, 0x2F);
    g_w8(ctx, self + 1, 0x23);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCShopTradeSequence: windows and states used by the two wait states. */
enum {
    TRADE_WINDOW_FIRST = 0x44,       /* first player's window */
    TRADE_WINDOW_SECOND = 0x48,      /* second player's window */
    TRADE_STATE_AFTER_FIRST = 0x0D,  /* shop state once the first player answered */
    TRADE_STATE_AFTER_SECOND = 0x0F, /* shop state once the second player answered */
    TRADE_TEXT_TEARDOWN = 0x1D       /* text id passed to the session teardown */
};

/** 80298830 PSO3_TCShopTradeSequence_St0E_WaitSecondPlayer (42 instructions). Trade sequence state 0x0E: while the second player's window (+0x48) exists, if it reports flag2 go to state 0x0F; else if it reports flag4 close both windows (+0x48, +0x44) and tear the card trade session down with text 0x1D. */
void port_TCShopTradeSequence_St0E_WaitSecondPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* nothing to do without the second player's window */
    u32 win = g_u32(ctx, self + TRADE_WINDOW_SECOND);
    ctx->gpr[3] = win;
    if (win) {
        /* flag 2: answered, flag 4: cancelled */
        if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, win) != 0) {
            guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, TRADE_STATE_AFTER_SECOND);
        } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, self + TRADE_WINDOW_SECOND)) != 0) {
            /* close both windows, then end the trade session */
            win = g_u32(ctx, self + TRADE_WINDOW_SECOND);
            ctx->gpr[3] = win;
            if (win) {
                guest_call(ctx, PSO3_Window_Close, win);
                ctx->gpr[0] = 0;
                g_w32(ctx, self + TRADE_WINDOW_SECOND, 0);
            }
            win = g_u32(ctx, self + TRADE_WINDOW_FIRST);
            ctx->gpr[3] = win;
            if (win) {
                guest_call(ctx, PSO3_Window_Close, win);
                ctx->gpr[0] = 0;
                g_w32(ctx, self + TRADE_WINDOW_FIRST, 0);
            }
            const u32 text = guest_call(ctx, PSO3_TCShopTradeSequence_GetText, self, TRADE_TEXT_TEARDOWN);
            ctx->gpr[4] = text;
            guest_call(ctx, PSO3_CardTrade_SessionTeardown, self, text);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80298944 PSO3_TCShopTradeSequence_St0C_WaitFirstPlayer (36 instructions). State 0x0C of the card-trade sequence: waits on the window at +0x44. When its flag 2 is set, switches the shop window to state 0x0D; otherwise when its flag 4 is set, closes it and tears the trade session down with text 0x1D. */
void port_TCShopTradeSequence_St0C_WaitFirstPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* nothing to do without the first player's window */
    u32 window = g_u32(ctx, self + TRADE_WINDOW_FIRST);
    ctx->gpr[3] = window;
    if (window != 0) {
        /* flag 2: answered, flag 4: cancelled */
        if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, window) != 0) {
            guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, TRADE_STATE_AFTER_FIRST);
        } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, self + TRADE_WINDOW_FIRST)) != 0) {
            /* close the window, then end the trade session */
            window = g_u32(ctx, self + TRADE_WINDOW_FIRST);
            ctx->gpr[3] = window;
            if (window != 0) {
                guest_call(ctx, PSO3_Window_Close, window);
                g_w32(ctx, self + TRADE_WINDOW_FIRST, 0);
            }
            const u32 text = guest_call(ctx, PSO3_TCShopTradeSequence_GetText, self, TRADE_TEXT_TEARDOWN);
            guest_call(ctx, PSO3_CardTrade_SessionTeardown, self, text);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Character select screens (TAdChrSelMoveFile / TAdChrSelSingle share this layout). */
enum {
    CHRSEL_COUNTER = 0x1C,       /* s32: frame counter (Single) */
    CHRSEL_STATE = 0x20,         /* s32: screen state */
    CHRSEL_LAST_ENTRY = 0x30,    /* slot entry shown last (-1 = none) */
    CHRSEL_FLAG_3C = 0x3C,
    CHRSEL_FLAG_40 = 0x40,
    CHRSEL_REQUEST_50 = 0x50,    /* nonzero: go on to state 0x15 */
    CHRSEL_PLATES = 0x5C,        /* the slot plates object */
    CHRSEL_PREVIEW = 0x60,       /* character preview object */
    CHRSEL_PARENT = 0x68,        /* parent screen object (Parent_GetState) */
    CHRSEL_SELECT = 0x6C,        /* selection object (Get1C returns its step) */
    CHRSEL_FADE = 0x74,          /* fade object */
    CHRSEL_POPUP_8C = 0x8C,
    CHRSEL_POPUP_90 = 0x90,
    CHRSEL_POPUP_94 = 0x94,
    CHRSEL_STATUS = 0xA4,        /* player status layout object */
    CHRSEL_STATE_LEAVE = 0x0B,   /* back to the previous screen */
    CHRSEL_STATE_0C = 0x0C,
    CHRSEL_STATE_0D = 0x0D,
    CHRSEL_STATE_INVALID_POPUP = 0x0F,  /* character cannot be used: message popup */
    CHRSEL_STATE_DELETE_POPUP = 0x10,   /* delete confirmation popup with fade */
    CHRSEL_STATE_15 = 0x15,
    CHRSEL_LEAVE_FRAMES = 0x0A   /* Single: leave after this many frames */
};
#define CHRSEL_SE_CANCEL 0x51426            /* sound effect played on cancel */
#define CHRSEL_DELETE_POPUP_TEXT G_CHRSEL_DELETE_POPUP_TEXT /* lis -0x7fbe; addi -0xac0: text table of the delete popup */
#define CHRSEL_SLOT_POS_TABLE G_CHRSEL_SLOT_POS_TABLE   /* lis -0x7fbe; addi -0xb58: 8 bytes (2 floats) per slot */

/** 802AE76C PSO3_TAdChrSelMoveFile_HandleInput (207 instructions). Per-frame input of the character-select "move file" screen: frees the old popup objects, then B/cancel (pad test 2) returns to state 0x0B; otherwise follows the cursor (updates the preview and the status layout) and, on confirm, goes to 0x0F (character invalid), 0x10 (delete confirmation popup with fade) or sets the enter flag. Plays SE 0x51426 on cancel. */
void port_TAdChrSelMoveFile_HandleInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* free the popups / fade left from the previous frame */
    h117_g3_drop(ctx, self, CHRSEL_POPUP_94, PSO3_UIObject_DeleteWrap);
    h117_g3_drop(ctx, self, CHRSEL_POPUP_90, PSO3_UIObject_DeleteWrap);
    h117_g3_drop(ctx, self, CHRSEL_FADE, PSO3_UIObject_MarkForDelete_80017B74);
    /* cancel button: back to state 0x0B */
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN, 2) != 0) {   /* PSO3_Pad_IsPressed; lis -0x7fb6; addi 0x2ac8; addi 0x20 */
        guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);   /* Preview_SetMode */
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL, 0, 0, 0);
        h117_g3_drop(ctx, self, CHRSEL_PARENT, PSO3_UIObject_MarkForDelete_80017B74);
        h117_g3_drop(ctx, self, CHRSEL_STATUS, PSO3_UIObject_MarkForDelete_80017B74);
        g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_LEAVE);
        goto done;
    }
    if ((s32)guest_call(ctx, PSO3_Get1C_801a56a4, g_u32(ctx, self + CHRSEL_SELECT)) <= 1) {
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL, 0, 0, 0);
        if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 1) {    /* Parent_GetState */
            guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);
            guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);                /* ReleaseAllSlots */
            h117_g3_drop(ctx, self, CHRSEL_PARENT, PSO3_UIObject_MarkForDelete_80017B74);
            h117_g3_drop(ctx, self, CHRSEL_STATUS, PSO3_UIObject_MarkForDelete_80017B74);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_LEAVE);
        } else {
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_0C);
        }
        goto done;
    }
    {
        const u32 plates = g_u32(ctx, self + CHRSEL_PLATES);
        const u32 sel = guest_call(ctx, PSO3_Object_Get4ec, plates);
        const u32 slot = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry_Thunk, self, sel);             /* GetSlotEntry_Thunk */
        ctx->gpr[30] = slot;
        const u32 cur = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CHRSEL_PLATES));   /* GetSlotEntry */
        if (g_u32(ctx, self + CHRSEL_LAST_ENTRY) != cur) {
            if (g_u32(ctx, self + CHRSEL_STATUS) != 0) {
                const u32 entry = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CHRSEL_PLATES));
                guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_MoveCursorTo, g_u32(ctx, self + CHRSEL_STATUS), 1, entry);   /* MoveCursorTo */
            }
            guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);
            g_w32(ctx, self + CHRSEL_FLAG_40, 0);
            if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk, slot) != 0) {                     /* SaveSlot_IsUsed_Thunk */
                guest_call(ctx, PSO3_SaveSlot_SelectAndCopy, slot);                            /* SaveSlot_SelectAndCopy */
                guest_call(ctx, PSO3_Object_Set110AndNotify, g_u32(ctx, self + CHRSEL_PREVIEW), slot);   /* Set110AndNotify */
                guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 2);
                const u32 status = g_u32(ctx, self + CHRSEL_STATUS);
                ctx->gpr[3] = status;
                if (status != 0) guest_call(ctx, PSO3_TAdPlyStatusGC_UpdateLayoutC, status, 1);      /* UpdateLayoutC */
                if (guest_call(ctx, PSO3_Player_TestFlag420, slot, 1) != 0 && g_u32(ctx, self + CHRSEL_FLAG_3C) != 0)   /* Player_TestFlag420 */
                    g_w32(ctx, self + CHRSEL_FLAG_40, 1);
            } else {
                const u32 status = g_u32(ctx, self + CHRSEL_STATUS);
                ctx->gpr[3] = status;
                if (status != 0) guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_ClearNames, status);        /* ClearNames */
            }
            const u32 now = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, g_u32(ctx, self + CHRSEL_PLATES));
            g_w32(ctx, self + CHRSEL_LAST_ENTRY, now);
        }
        if (g_u32(ctx, self + CHRSEL_REQUEST_50) != 0) {
            guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_15);
            goto done;
        }
        if (guest_call(ctx, PSO3_Object_Get4f8, g_u32(ctx, self + CHRSEL_PLATES)) == 0) goto done;
        guest_call(ctx, PSO3_SaveSlot_SelectAndCopy, slot);
        if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk4, slot) == 0) {                         /* SaveSlot_IsUsed_Thunk4 */
            guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));         /* TAdEnter_SetFlag4FC */
            goto done;
        }
        if (guest_call(ctx, PSO3_TAdChrSelBSlotGC_IsSlotCharValid, g_u32(ctx, self + CHRSEL_SELECT), slot) == 0) {   /* IsSlotCharValid */
            const u32 text = guest_call(ctx, PSO3_TObjCMName_ReturnZeroB);                     /* ReturnZeroB */
            const u32 popup = guest_call(ctx, PSO3_Popup_CreateYesNoA2, self, text);        /* Popup_CreateYesNoA2 */
            g_w32(ctx, self + CHRSEL_POPUP_8C, popup);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_INVALID_POPUP);
            goto done;
        }
        {
            u32 fade = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x38);
            if (fade != 0) fade = guest_call(ctx, PSO3_TAdFadeGC_Ctor, fade, g_u32(ctx, G_GAME_OBJ_ROOT_E), 0);
            ctx->gpr[0] = fade;
            g_w32(ctx, self + CHRSEL_FADE, fade);
            const u32 zero = guest_call(ctx, PSO3_TObjCMName_ReturnZeroB);
            const u32 popup = guest_call(ctx, PSO3_ChrSel_ConfirmDeletePopup, g_u32(ctx, self + CHRSEL_PARENT), CHRSEL_DELETE_POPUP_TEXT, zero);   /* ConfirmDeletePopup; lis -0x7fbe; addi -0xac0 */
            g_w32(ctx, self + CHRSEL_POPUP_90, popup);
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_DELETE_POPUP);
        }
    }
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AEC2C PSO3_TAdChrSelSingle_HandleInput (157 instructions). Tears down the single-player character select
 * widgets, then either leaves (state 0xB) when the cancel button is pressed / a timeout runs out, or lays out the
 * three slot sprites depending on the parent state. */
void port_TAdChrSelSingle_HandleInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* tear down the popups, the fade and reset the preview */
    h117_g5_release(ctx, self + CHRSEL_POPUP_8C, PSO3_UIObject_DeleteWrap);
    h117_g5_release(ctx, self + CHRSEL_POPUP_90, PSO3_UIObject_DeleteWrap);
    g_w8(ctx, G_MPCS_ACTIVE_FLAG, 0);
    guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);   /* Preview_SetMode */
    h117_g5_release(ctx, self + CHRSEL_FADE, PSO3_UIObject_MarkForDelete_80017B74);
    g_w32(ctx, self + CHRSEL_LAST_ENTRY, 0xFFFFFFFFu);

    /* cancel button: leave the screen */
    if (guest_call(ctx, PSO3_Object_CheckStateRange3, g_u32(ctx, self + CHRSEL_SELECT)) == 0
        && guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, 2) != 0) {
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL, 0, 0, 0);         /* PSO3_SE_Play (cancel sound) */
        h117_g5_release(ctx, self + CHRSEL_PARENT, PSO3_UIObject_MarkForDelete_80017B74);
        h117_g5_release(ctx, self + CHRSEL_STATUS, PSO3_UIObject_MarkForDelete_80017B74);
        g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_LEAVE);
    } else {
        guest_call(ctx, PSO3_Ae_ClearSlotFields, g_u32(ctx, self + CHRSEL_PLATES), 2);          /* Ae_ClearSlotFields */
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_STATUS);
        if (ctx->gpr[3]) guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_RefreshLayout, ctx->gpr[3]);        /* RefreshLayout */
        /* lay out the three slot sprites depending on the parent state */
        const u32 layout = (s32)guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) >= 0x0E;   /* Parent_GetState */
        for (u32 slot = 0; slot < 3; slot++)                    /* PSO3_Vec2_Copy_Thunk: table 0x8041F4A8 (lis -0x7fbe; addi -0xb58) + slot * 8 */
            guest_call(ctx, PSO3_Vec2_Copy_Thunk, g_u32(ctx, self + CHRSEL_PLATES), CHRSEL_SLOT_POS_TABLE + slot * 8, slot, layout);
        if (guest_call(ctx, PSO3_Get1C_801a56a4, g_u32(ctx, self + CHRSEL_SELECT)) == 0x14) {
            g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_0D);
        } else if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 1) {
            const u32 counter = g_u32(ctx, self + CHRSEL_COUNTER) + 1;
            g_w32(ctx, self + CHRSEL_COUNTER, counter);
            ctx->gpr[3] = counter - 1;                          /* r3 = old counter */
            if ((s32)counter > CHRSEL_LEAVE_FRAMES) {
                const u32 prev = counter - 1;
                guest_call(ctx, PSO3_ChrSelPlate_ResetSlots, prev);                         /* ChrSelPlate_ResetSlots (r3 = old counter left over) */
                guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots, ctx->gpr[3]);                  /* ReleaseAllSlots */
                guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL, 0, 0, 0);
                h117_g5_release(ctx, self + CHRSEL_PARENT, PSO3_UIObject_MarkForDelete_80017B74);
                h117_g5_release(ctx, self + CHRSEL_STATUS, PSO3_UIObject_MarkForDelete_80017B74);
                g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_LEAVE);
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    CLAMPGAP_LIMIT = 0x50,       /* f32: upper limit the high end of the range is derived from */
    CLAMPGAP_RANGE = 0x6C,       /* range record passed to Float_ClampGap (its +4 is the float at 0x70) */
    CLAMPGAP_VALUE = 0x70,       /* f32: value copied to CLAMPGAP_COPY when the clamp changed it */
    CLAMPGAP_COPY = 0x88,
    CLAMPGAP_CLAMPER = 0x94,     /* object whose Float_ClampGap runs */
    CLAMPGAP_STK_LOW = 0x8,      /* stack pair: low end */
    CLAMPGAP_STK_HIGH = 0xC      /* stack pair: high end = limit - margin */
};
#define CLAMPGAP_F32_LOW (GUEST_R2 - 0x3838u)      /* f32 0.0 */
#define CLAMPGAP_F32_MARGIN (GUEST_R2 - 0x3834u)   /* f32 20.0 */

/** 802B5114 PSO3_Float_ClampGap_ThunkD (24 instructions). Builds the pair {const, self.f50 - const2} on the stack and calls Float_ClampGap(self+0x94 object, self+0x6C, pair); if it reports a change, copies float +0x70 to +0x88. */
void port_Float_ClampGap_ThunkD(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const double c0 = g_f32(ctx, CLAMPGAP_F32_LOW);
    const double c1 = g_f32(ctx, CLAMPGAP_F32_MARGIN);
    ctx->gpr[31] = self;
    /* pair on the stack: {0.0, limit - 20.0} */
    write_f32(ctx, sp + CLAMPGAP_STK_LOW, c0);
    const double f50 = g_f32(ctx, self + CLAMPGAP_LIMIT);
    set_fpr(ctx, 1, f50);
    set_fpr(ctx, 0, (float)(f50 - c1));
    write_f32(ctx, sp + CLAMPGAP_STK_HIGH, (float)(f50 - c1));
    /* clamp; when it changed something copy the value over */
    if (guest_call(ctx, PSO3_Float_ClampGap, g_u32(ctx, self + CLAMPGAP_CLAMPER), self + CLAMPGAP_RANGE, sp + CLAMPGAP_STK_LOW) != 0) {
        const double v = g_f32(ctx, self + CLAMPGAP_VALUE);
        set_fpr(ctx, 0, v);
        write_f32(ctx, self + CLAMPGAP_COPY, v);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define ALLOCMOVE_SLOTS 5   /* arrays in the table (8 bytes each) */
enum { ARRAY_DATA = 0x0, ARRAY_COUNT = 0x4 };   /* {pointer, word count} record */

/** 802BAD8C PSO3_AllocAndMove_Thunk (17 instructions). For slot 0..4 calls PSO3_AllocAndMove(r3 + slot*8, r5, r6); other slots do nothing.
 *  Arguments: r3 = table, r4 = slot (signed), r5, r6. Returns the callee's r3 (or the table when the slot is out of range). */
void port_AllocAndMove_Thunk(CPUState* ctx) {
    const u32 table = ctx->gpr[3], r5 = ctx->gpr[5], r6 = ctx->gpr[6];
    const s32 slot = (s32)ctx->gpr[4];
    const u32 lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* slot in range: call AllocAndMove on that table entry */
    if (slot >= 0 && slot < ALLOCMOVE_SLOTS) {
        guest_call(ctx, PSO3_AllocAndMove, table + ((u32)slot << 3), r5, r6, r6);
        ctx->lr = PSO3_AllocAndMove_Thunk + 0x34;
    }
    ctx->lr = ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 0x10);
    (void)sp;
}

/** 802BAF9C PSO3_AllocAndMove (22 instructions). Array {ptr, count} at r3: frees the old block
 *  (PSO3_SysFreeIfNotNull_Thunk), allocates count*4 bytes (PSO3_SysAlloc2), copies count words from r4 (memmove)
 *  and stores the new count. Arguments: r3 = array record, r4 = source, r5 = word count. Returns memmove's r3. */
void port_AllocAndMove(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4], count = ctx->gpr[5];
    const u32 old28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = src;
    ctx->gpr[30] = count;
    /* free the old block, allocate count words, copy them in, store the count */
    guest_call(ctx, PSO3_SysFreeIfNotNull_Thunk, self);
    const u32 bytes = count << 2;
    ctx->gpr[31] = bytes;
    const u32 block = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, bytes);
    g_w32(ctx, self + ARRAY_DATA, block);
    guest_call(ctx, SDK_memmove, g_u32(ctx, self + ARRAY_DATA), src, bytes);
    g_w32(ctx, self + ARRAY_COUNT, count);
    ctx->gpr[28] = old28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {
    FLYCOM_NAME_WORD = 0x0,      /* word copied from r13-0x64F8 */
    FLYCOM_VTABLE = 0x18,
    FLYCOM_FLOAT_AC = 0xAC,
    FLYCOM_FLOAT_B0 = 0xB0,
    VT_FLYCOM_INIT = 0x1C,       /* vtable slot called as init(self, arg5) */
    FLYCOM_SIZE = 0xB4           /* bytes allocated by TObjFlyCom_Create */
};
#define FLYCOM_VOLUME_TABLE G_FLYCOM_VOLUME_TABLE       /* lis -0x7fb7; addi -0x58a8: volume definitions for AllocVolumes */
#define FLYCOM_F32_ZERO (GUEST_R2 - 0x2BDCu)  /* f32 0.0 */

/** 803117C4 PSO3_TObjFlyCom_Ctor (34 instructions). Constructor: TObjFieldBase_Ctor, vtable 0x8048A784 at +0x18, word from r13-0x64F8 at +0, virtual method (vtable+0x1C)(self, arg5), AllocVolumes(self, 0x8048A758, 1), AssignIdAndRegister, then floats +0xAC and +0xB0 = constant. Returns self. */
void port_TObjFlyCom_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* base constructor, then our vtable */
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + FLYCOM_VTABLE, VTABLE_TObjFlyCom);             /* lis -0x7fb7; addi -0x587c */
    g_w32(ctx, self + FLYCOM_NAME_WORD, g_u32(ctx, G_CLASSNAME_PTR_TOBJFLYCOM));
    /* virtual init call, volumes, id registration */
    const u32 vtable = g_u32(ctx, self + FLYCOM_VTABLE);
    const u32 method = g_u32(ctx, vtable + VT_FLYCOM_INIT);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, arg5);
    guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, self, FLYCOM_VOLUME_TABLE, 1);   /* PSO3_TObjFieldBase_AllocVolumes; lis -0x7fb7; addi -0x58a8 */
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);
    /* floats +0xAC and +0xB0 start at 0.0 */
    const double k = g_f32(ctx, FLYCOM_F32_ZERO);
    set_fpr(ctx, 0, k);
    write_f32(ctx, self + FLYCOM_FLOAT_AC, k);
    write_f32(ctx, self + FLYCOM_FLOAT_B0, k);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8031184C PSO3_TObjFlyCom_Create (19 instructions). Allocates 0xB4 bytes and, when the allocation worked, constructs a TObjFlyCom in it (r4 = word at r13-0x5054, r5 = parent). Returns the object or 0. */
void port_TObjFlyCom_Create(CPUState* ctx) {
    const u32 parent = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = parent;
    /* allocate, then construct in place when that worked */
    u32 object = guest_call(ctx, PSO3_Heap_Alloc_80134514, FLYCOM_SIZE);
    if (object != 0)
        object = guest_call(ctx, PSO3_TObjFlyCom_Ctor, object, g_u32(ctx, G_WEIGHT_OWNER_PTR), parent);
    ctx->gpr[3] = object;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
