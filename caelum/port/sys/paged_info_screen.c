/* Batch91 readable ports: 2026-11-10 recordings audit (rendering) (pso_ep3_ports_batch91.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static u32 a91_g1_ctiw(CPUState* ctx, double v, u32 at) {
    u64 converted;
    ctx->fpr[0] = v;
    if (ppc_fctiw(ctx, v, true, &converted)) {
        union { u64 u; double d; } value = { converted };
        ctx->fpr[0] = value.d;
    }
    union { double d; u64 u; } bits = { ctx->fpr[0] };
    g_w32(ctx, at, (u32)(bits.u >> 32));
    g_w32(ctx, at + 4, (u32)bits.u);
    return (u32)bits.u;
}

/* float constants of the easing weight (constant pool, r2-x) */
#define EASE_STEPS CONST_POOL_BELOW(0x37C8)       /* f32 20.0: number of easing frames */
#define EASE_DEG_PER_STEP CONST_POOL_BELOW(0x37CC) /* f32 182.04444: 65536 / 360, degrees to angle units */
#define EASE_HALF_TURN CONST_POOL_BELOW(0x37D0)   /* f32 180.0: degrees */
#define EASE_ONE CONST_POOL_BELOW(0x37D4)         /* f32 1.0 */
#define EASE_HALF CONST_POOL_BELOW(0x37E0)        /* f32 0.5 */

/* the easing weight: int count -> magic double -> float math -> fctiwz twice -> Nj_Cos -> f3 = c * (1 + cos); returns f3.
 * p1/p2 are the two magic-double stack slots, o1/o2 the two fctiwz result slots (the offsets differ between the two copies). */
static float a91_g1_ease(CPUState* ctx, u32 sp, u32 count, u32 p1, u32 o1, u32 p2, u32 o2) {
    double f0, f1, f2, f4, f3;
    u32 lo;
    g_w32(ctx, sp + p1 + 4, count ^ 0x80000000u);
    f2 = read_f64(ctx, G_BIAS_80420BC0);                                   /* lis -0x7fbe; lfd 0xbc0 */
    g_w32(ctx, sp + p1, 0x43300000u);
    f0 = g_f32(ctx, EASE_STEPS);
    f1 = read_f64(ctx, sp + p1);
    f3 = g_f32(ctx, EASE_DEG_PER_STEP);
    f1 = (float)(f1 - f2);
    g_w32(ctx, sp + p2, 0x43300000u);
    f4 = g_f32(ctx, EASE_HALF_TURN);
    f0 = (float)(f1 / f0);
    f0 = (float)(f3 * f0);
    lo = a91_g1_ctiw(ctx, f0, sp + o1);
    g_w32(ctx, sp + p2 + 4, lo ^ 0x80000000u);
    f0 = read_f64(ctx, sp + p2);
    f0 = (float)(f0 - f2);
    f0 = (float)(f4 * f0);
    lo = a91_g1_ctiw(ctx, f0, sp + o2);
    guest_call(ctx, PSO3_Nj_Cos_8038479C, lo);                              /* PSO3_Nj_Cos -> f1 */
    set_fpr(ctx, 2, g_f32(ctx, EASE_ONE));
    set_fpr(ctx, 0, g_f32(ctx, EASE_HALF));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
    set_fpr(ctx, 3, (float)(ctx->fpr[0] * ctx->fpr[1]));
    return (float)ctx->fpr[3];
}

/* if (obj) { MarkForDelete(obj); slot = 0; } */
static void a91_g1_drop(CPUState* ctx, u32 slotAddr) {
    ctx->gpr[3] = g_u32(ctx, slotAddr);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
        g_w32(ctx, slotAddr, 0);
    }
}

enum { LAYOUT_ELEM_OFFSET = 0x1C, PLY_YAW = 0x60, PLAYER_VELOCITY = 0x308 };   /* embedded layout element inside a layer / card object; TObjPlayer facing angle; TObjPlayer velocity vector */

/* LayoutElem_SetKind4(this+0x2c ... +0x1c, id, obj ? obj+0x1c : 0, 0) with obj = *(self+slot) */
static void a91_g1_bind(CPUState* ctx, u32 self, u32 layoutSlot, u32 id, u32 objSlot) {
    u32 obj = g_u32(ctx, self + objSlot);
    if (obj) obj += LAYOUT_ELEM_OFFSET;
    guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + layoutSlot) + LAYOUT_ELEM_OFFSET, id, obj, 0);
}

/* helper from draft 3 */
static void a91_g3_ctiw(CPUState* c, unsigned d, double value) {
    u64 bits;
    if (ppc_fctiw(c, value, true, &bits)) {
        union { u64 u; double f; } x = { bits };
        c->fpr[d] = x.f;
    }
}

/* stfd */
static void a91_g3_std(CPUState* c, u32 a, double v) {
    union { double f; u64 u; } x = { v };
    g_w32(c, a, (u32)(x.u >> 32));
    g_w32(c, a + 4, (u32)x.u);
}

/* int -> float of both coordinates through the 0x43300000 magic double (x at sp+xo, y at sp+yo, high word first),
 * then PSO3_atan2f(f1 = x, f2 = y); the result is in f1 */
static void a91_g3_atan(CPUState* c, u32 sp, u32 xo, u32 yo, u32 x, u32 y) {
    const double bias = read_f64(c, G_F64_MAGIC_SIGNED_C850);
    g_w32(c, sp + xo + 4, x ^ 0x80000000u);
    g_w32(c, sp + xo, 0x43300000u);
    set_fpr(c, 1, (float)(read_f64(c, sp + xo) - bias));
    g_w32(c, sp + yo + 4, y ^ 0x80000000u);
    g_w32(c, sp + yo, 0x43300000u);
    set_fpr(c, 2, (float)(read_f64(c, sp + yo) - bias));
    guest_call(c, PSO3_atan2f_8001594C);
}

/* after atan2f: fctiwz(K1 * f1) is stored at sp+stdo, its low word is turned back into a double through the
 * magic at sp+magic; returns that double minus the bias */
static double a91_g3_post(CPUState* c, u32 sp, u32 magic, u32 stdo) {
    g_w32(c, sp + magic, 0x43300000u);
    c->fpr[0] = read_f64(c, G_F64_RAD_TO_ANGLE16) * c->fpr[1];
    a91_g3_ctiw(c, 2, c->fpr[0]);
    a91_g3_std(c, sp + stdo, c->fpr[2]);
    g_w32(c, sp + magic + 4, g_u32(c, sp + stdo + 4) ^ 0x80000000u);
    return read_f64(c, sp + magic) - read_f64(c, G_F64_MAGIC_SIGNED_C850);
}

/* helper from draft 5 */
/* group 5 helpers */
static void a91_g5_frest(CPUState* c, unsigned n, double f, double p) {   /* psq_l fN (qr0) then lfd fN */
    c->ps1[n] = (double)(float)p;
    c->fpr[n] = f;
}

#define TEXT_RECORD_OWNER G_TEXT_RECORD_OWNER   /* r13-0x5DFC: pointer to the global whose record table GetRecord30C searches */

/** 8001B130 PSO3_TextSlot_Get3 (10 instructions). Looks up record 0x30C of the global at -0x5DFC(r13) with the slot index. */
void port_TextSlot_Get3(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the record for this slot index comes back in r3 */
    guest_call(ctx, PSO3_Global_GetRecord30C, g_u32(ctx, TEXT_RECORD_OWNER), slot);
    port_frame_leave(ctx, 0x10);
}

enum { WINDOWBASE_TARGET = 0x20 };   /* the object the thunk forwards to (word at self + 0x20) */

/** 8008C714 PSO3_TWindowBase_SetPriorityAndReinsert_Thunk (9 instructions). Forwards self->0x20 to SetPriorityAndReinsert. */
void port_TWindowBase_SetPriorityAndReinsert_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward: SetPriorityAndReinsert(self->target, arg4) */
    guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, g_u32(ctx, self + WINDOWBASE_TARGET), arg4);
    port_frame_leave(ctx, 0x10);
}

/** 80098C4C PSO3_Text_GetStringViaThunk4 (10 instructions). Calls PSO3_Text_GetString(4, self). */
void port_Text_GetStringViaThunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* r3 = text group 4, r4 = self; the string comes back in r3 */
    guest_call(ctx, PSO3_Text_GetString_8008DBDC, 4, self);
    port_frame_leave(ctx, 0x10);
}

/** 80099390 PSO3_Text_GetGroup6_Thunk (8 instructions). Tail-style thunk to PSO3_Text_GetGroup6 with the same registers. */
void port_Text_GetGroup6_Thunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    port_frame_enter(ctx, 0x10);
    /* pass every argument register through unchanged */
    guest_call(ctx, PSO3_Text_GetGroup6, a3, a4, a5, a6, a7, a8, a9, a10);
    port_frame_leave(ctx, 0x10);
}

enum { MAINCURSOR_FLAGS = 0x20, MAINCURSOR_OWNER = 0x24 };   /* TMainCursor: u32 flag word; owner id half */
enum { MAINCURSOR_FLAG_INVALID = 1, MAINCURSOR_FLAG_2 = 2, MAINCURSOR_FLAG_BLOCKED = 4, MAINCURSOR_FLAG_8 = 8 };

/** 8009A6B0 PSO3_TMainCursor_MarkInvalid (10 instructions). Sets bit 1 in the 32-bit flag set at self + 0x20. */
void port_TMainCursor_MarkInvalid(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* flags |= INVALID */
    guest_call(ctx, PSO3_Bits32_Set, self + MAINCURSOR_FLAGS, MAINCURSOR_FLAG_INVALID);
    port_frame_leave(ctx, 0x10);
}

/** 8009A7CC PSO3_TMainCursor_TestFlag2 (10 instructions). Tests bit 2 of the flag word at this+0x20. */
void port_TMainCursor_TestFlag2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r3 = flags & 2 */
    guest_call(ctx, PSO3_Bits32_Test_8001968C, self + MAINCURSOR_FLAGS, MAINCURSOR_FLAG_2);
    port_frame_leave(ctx, 0x10);
}

/** 8009A7F4 PSO3_TMainCursor_TestFlag8 (10 instructions). Tests bit 8 of the flag word at this+0x20. */
void port_TMainCursor_TestFlag8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r3 = flags & 8 */
    guest_call(ctx, PSO3_Bits32_Test_8001968C, self + MAINCURSOR_FLAGS, MAINCURSOR_FLAG_8);
    port_frame_leave(ctx, 0x10);
}

/** 8009A94C PSO3_TMainCursor_TestFlag4Blocked (10 instructions). Bits32_Test(&self->flags (+0x20), 4). */
void port_TMainCursor_TestFlag4Blocked(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r3 = flags & 4 */
    guest_call(ctx, PSO3_Bits32_Test_8001968C, self + MAINCURSOR_FLAGS, MAINCURSOR_FLAG_BLOCKED);
    port_frame_leave(ctx, 0x10);
}

/** 8009A974 PSO3_TMainCursor_TestFlag1Invalid (10 instructions). Returns PSO3_Bits32_Test(self + MAINCURSOR_FLAGS, MAINCURSOR_FLAG_INVALID). */
void port_TMainCursor_TestFlag1Invalid(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* r3 = flags & 1 */
    guest_call(ctx, PSO3_Bits32_Test_8001968C, self + MAINCURSOR_FLAGS, MAINCURSOR_FLAG_INVALID);
    port_frame_leave(ctx, 0x10);
}

/** 8009ADF8 PSO3_TMainCursor_SetOwnerId (9 instructions). Forwards this+0x24 to PSO3_Object_SetHalf0I. */
void port_TMainCursor_SetOwnerId(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the owner field is handed to Object_SetHalf0I */
    guest_call(ctx, PSO3_Object_SetHalf0I, self + MAINCURSOR_OWNER);
    port_frame_leave(ctx, 0x10);
}

#define TOBJPARTICLE_SIZE 0x98u   /* heap block size of a TObjParticle */

/** 800BE168 PSO3_TObjParticle_Create (24 instructions). Allocates and constructs a particle object unless the split screen is active. */
void port_TObjParticle_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* no particle object while the split screen is active (r3 = 0) */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        ctx->gpr[3] = 0;
    } else {
        /* allocate and construct; a failed allocation leaves null */
        const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, TOBJPARTICLE_SIZE);
        u32 result = mem;
        if (mem != 0) result = guest_call(ctx, PSO3_TObjParticle_Ctor, mem, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
        ctx->gpr[0] = result;
        ctx->gpr[3] = result;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { STK_RECORD = 8 };   /* the 0xB0 sub-record built on the stack */
enum { STK_RECORD_PLAYER_SLOT = 0x0A, STK_RECORD_WORD = 0x0C };   /* record: u16 player slot; u32 argument for ProcessSub34cF */
#define SUB6XB0_F32_1 (GUEST_R2 - 0x6910)   /* f32 1.0: first argument of the sin/cos thunk */

/** 800DE1D8 PSO3_Sub6xB0_PlayerStateUpdateWithEffect (35 instructions). Builds a 0xB0 sub-record from the packet, and if it is valid and its player is active applies it and runs the sin/cos thunk. */
void port_Sub6xB0_PlayerStateUpdateWithEffect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* build the record from the packet header and fix its byte order */
    guest_call(ctx, PSO3_Record_InitKindB0, sp + STK_RECORD);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk15, sp + STK_RECORD, self);
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt31, sp + STK_RECORD);
    /* a valid record whose player is active in the current map is applied, then the sin/cos thunk runs */
    if (guest_call(ctx, PSO3_FieldObjTargetCheck_04, sp + STK_RECORD) != 0) {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + STK_RECORD_PLAYER_SLOT));
        ctx->gpr[31] = player;
        if (player != 0) {
            if (guest_call(ctx, PSO3_TObjPlayer_IsActiveInCurrentMap, player) != 0) {
                guest_call(ctx, PSO3_Object_ProcessSub34cF, player, g_u32(ctx, sp + STK_RECORD_WORD));
                set_fpr(ctx, 1, g_f32(ctx, SUB6XB0_F32_1));
                guest_call(ctx, PSO3_Nj_SinCos_Thunk2, g_u32(ctx, player + PLY_YAW), player + PLAYER_VELOCITY);
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800F2D44 PSO3_Struct20_CopyRows (10 instructions). Copies 32 bytes (4 rows of 2 words) from r4 to r3. */
void port_Struct20_CopyRows(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    u32 d = dst - 4, s = src - 4;
    u32 w0 = 0, w4 = 0;
    /* four rows of two words; the registers keep the last words and the end pointers like the original unrolled loop */
    for (u32 i = 0; i < 4; i++) {
        w4 = g_u32(ctx, s + 4);
        s += 8;
        w0 = g_u32(ctx, s);
        g_w32(ctx, d + 4, w4);
        d += 8;
        g_w32(ctx, d, w0);
    }
    ctx->gpr[0] = w0;
    ctx->gpr[4] = w4;
    ctx->gpr[5] = s;
    ctx->gpr[6] = d;
}

/** 801552A4 PSO3_Window_ApplyPreset8045af18_Thunk (8 instructions). Tail thunk: calls PSO3_Window_ApplyPreset8045af18 with the same arguments. */
void port_Window_ApplyPreset8045af18_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward self to the real preset function */
    guest_call(ctx, PSO3_Window_ApplyPreset8045af18_8015536C, self);
    port_frame_leave(ctx, 0x10);
}

/** 801711A0 PSO3_TWindowMessagePage_Create_Thunk2 (9 instructions). Calls PSO3_TWindowMessagePage_Create with r6 = word at -0x5BB8(r13). */
void port_TWindowMessagePage_Create_Thunk2(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    port_frame_enter(ctx, 0x10);
    /* the only changed argument: r6 = the HUD seat word */
    const u32 a6 = g_u32(ctx, G_GAME_HUD_SEAT);
    ctx->gpr[6] = a6;
    guest_call(ctx, PSO3_TWindowMessagePage_Create, a3, a4, a5, a6, a7, a8, a9, a10);
    port_frame_leave(ctx, 0x10);
}

/** 80173A24 PSO3_TVerticalMenuWindowC_Update (8 instructions). Thunk: runs TVerticalMenuWindow_Update with unchanged arguments. */
void port_TVerticalMenuWindowC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward the four arguments unchanged */
    guest_call(ctx, PSO3_TVerticalMenuWindow_Update, self, arg4, arg5, arg6);
    port_frame_leave(ctx, 0x10);
}

#define DRAWLINE_INSTANCE_SKIP 1   /* the draw-line ctrl instance value that suppresses the cursors */

/** 80199658 PSO3_TAdSelectCurGC_Render (27 instructions). Draws the cursors with blend modes set, unless the draw-line ctrl instance is 1. */
void port_TAdSelectCurGC_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance) != DRAWLINE_INSTANCE_SKIP) {
        /* set the cursor blend modes, draw, then put the defaults back */
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 0xA);
        guest_call(ctx, PSO3_TAdSelectCurGC_DrawCursors, self);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 6);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define LIST31_COUNT 0x1F   /* entries of the list */

/** 801A0B58 PSO3_List_Init31 (9 instructions). Fills 31 8-byte entries at r3 with {-1, 0}. */
void port_List_Init31(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    /* each 8-byte entry becomes { -1 (free), 0 } */
    for (u32 i = 0; i < LIST31_COUNT; i++) {
        g_w32(ctx, p, 0xFFFFFFFFu);
        g_w32(ctx, p + 4, 0);
        p += 8;
    }
    ctx->gpr[0] = LIST31_COUNT;
    ctx->gpr[4] = 0;
    ctx->gpr[5] = 0xFFFFFFFFu;
    ctx->gpr[3] = p;
}

/** 801B49A8 PSO3_TAdDialingGC_Render (13 instructions). Calls the nop hook, then updates the status text. */
void port_TAdDialingGC_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* the nop hook, then the dialing status text */
    guest_call(ctx, PSO3_TAdDialingGC_Nop_1b48b8);
    guest_call(ctx, PSO3_TAdDialingGC_UpdateStatusText, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { AGREEMENT_PANEL = 0x18 };            /* agreement screens: the panel object whose vtable renders */
enum { AGREEMENT_VSLOT_RENDER = 0x30 };     /* its vtable slot called with the render arguments */

/** 801B5B18 PSO3_TAdLicAgreementGC_Render (11 instructions). Calls vtable slot 0x30 of the object at self+0x18. */
void port_TAdLicAgreementGC_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* call the panel's vtable slot with (self, arg4); r12/ctr hold the target like a bctrl */
    const u32 vt = g_u32(ctx, self + AGREEMENT_PANEL);
    const u32 method = g_u32(ctx, vt + AGREEMENT_VSLOT_RENDER);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, arg4);
    port_frame_leave(ctx, 0x10);
}

#define TOBJENEHOLD_SIZE 0xA0   /* heap block size of the hold effect */

/** 801DB644 PSO3_TObjEneHoldEffect_Spawn (20 instructions). Allocates 0xA0 bytes and constructs the effect in it (null on alloc failure). */
void port_TObjEneHoldEffect_Spawn(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a3; ctx->gpr[30] = a4; ctx->gpr[31] = a5;
    /* allocate; construct only when the allocation worked */
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, TOBJENEHOLD_SIZE);
    if (mem) guest_call(ctx, PSO3_TObjEneHoldEffect_Ctor, mem, a3, a4, a5);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* the ruler object (TCardRuler family) */
enum {
    RULER_CARD_KEY = 0x18,       /* second key of ActionPool_FindCard (from the active field +4) */
    RULER_CARD_ID = 0x1C,        /* first key of FindCard: card id, <0 or 0x10 means none */
    RULER_FIELD_6C = 0x14,       /* copy of the active field +0x6C */
    RULER_CARD_STAT_A = 0x20,    /* card +0x19 (signed byte), -1 without a card */
    RULER_CARD_STAT_B = 0x24,    /* card +0x1A (signed byte), -1 without a card */
    RULER_STATE = 0x28,          /* state machine step 0..9 */
    RULER_CARD_INFO = 0x30,      /* s16 copied from card +8, 0xFFFF without a card */
    RULER_SHORT_LAST2 = 0x32,    /* last value of the short list (second copy) */
    RULER_SHORT_LAST = 0x3A,     /* last value of the short list */
    RULER_SHORT_LIST = 0x3C,     /* s16 list filled from the active field +0xE / +0x12 (up to 9 entries) */
    RULER_SHORT_COUNT = 0x4C,    /* u8 entries in RULER_SHORT_LIST */
    RULER_LIST_LAST = 0x134,     /* last value of the long list, 0xFFFF when empty */
    RULER_FIELD_78 = 0x138,      /* copy of the active field +0x78 */
    RULER_LIST = 0x13C,          /* s16 list filled from the active field +0x10 / +0x22 (up to 0x25 entries) */
    RULER_LIST_COUNT = 0x184,    /* u32 entries in RULER_LIST */
};
/* the active field record returned by ActionList_GetActiveField194 */
enum {
    ACTIVEFIELD_KEY = 4, ACTIVEFIELD_ID = 8,
    ACTIVEFIELD_SHORT_HEAD = 0xE, ACTIVEFIELD_LIST_HEAD = 0x10, ACTIVEFIELD_SHORT = 0x12, ACTIVEFIELD_LIST = 0x22,
    ACTIVEFIELD_6C = 0x6C, ACTIVEFIELD_78 = 0x78,
};
enum { CARDREC_INFO = 8, CARDREC_STAT_A = 0x19, CARDREC_STAT_B = 0x1A };   /* card record fields copied into the ruler */

/** 801E41C8 PSO3_Ruler_StateDispatchA (257 instructions). State machine step: when the active record matches, handles state 0..8 (jump table 0x8046D404) and then forwards to the child. */
void port_Ruler_StateDispatchA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
#define A91G4_AF() guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self)
    /* run the state step only while the active record still matches */
    ctx->gpr[31] = self;
    u32 rec = g_u32(ctx, guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self));
    ctx->gpr[30] = rec;
    u32 a = A91G4_AF();
    if ((s32)g_u32(ctx, a) == (s32)rec && g_u32(ctx, self + RULER_STATE) <= 8) {
        /* jump table 0x8046D404 (lis -0x7fb9; addi -0x2bfc): 0,2,4,6,7 -> end; 1 -> 801E4238; 3 -> 801E4588; 5 -> 801E452C; 8 -> 801E421C */
        switch (g_u32(ctx, self + RULER_STATE)) {
        case 8:   /* last step: remember the field +0x78, go to state 9 */
            a = A91G4_AF();
            g_w32(ctx, self + RULER_FIELD_78, g_u32(ctx, a + ACTIVEFIELD_78));
            g_w32(ctx, self + RULER_STATE, 9);
            break;
        case 1: {   /* first step: load the active card, its short list and its long list, go to state 2 */
            g_w32(ctx, self + RULER_STATE, 2);
            a = A91G4_AF();
            g_w32(ctx, self + RULER_CARD_ID, g_u32(ctx, a + ACTIVEFIELD_ID));
            a = A91G4_AF();
            g_w32(ctx, self + RULER_CARD_KEY, g_u32(ctx, a + ACTIVEFIELD_KEY));
            const s32 v = (s32)g_u32(ctx, self + RULER_CARD_ID);
            if (v < 0 || v == 0x10) {
                g_w16(ctx, self + RULER_CARD_INFO, 0xFFFF);
                g_w32(ctx, self + RULER_FIELD_6C, 0);
                break;
            }
            a = A91G4_AF();
            g_w32(ctx, self + RULER_FIELD_6C, g_u32(ctx, a + ACTIVEFIELD_6C));
            a = A91G4_AF();
            bool doList = (g_s16(ctx, a + ACTIVEFIELD_LIST_HEAD) != -1);
            if (!doList) {
                a = A91G4_AF();
                doList = (g_s16(ctx, a + ACTIVEFIELD_LIST) != -1);
            }
            if (doList) {
                g_w32(ctx, self + RULER_LIST_COUNT, 0);
                g_w16(ctx, self + RULER_LIST_LAST, 0xFFFF);
                a = A91G4_AF();
                if (g_s16(ctx, a + ACTIVEFIELD_LIST_HEAD) != -1) {
                    a = A91G4_AF();
                    const u32 idx = g_u32(ctx, self + RULER_LIST_COUNT);
                    const u32 val = g_s16(ctx, a + ACTIVEFIELD_LIST_HEAD);
                    g_w32(ctx, self + RULER_LIST_COUNT, idx + 1);
                    g_w16(ctx, self + idx * 2 + RULER_LIST, val);
                    a = A91G4_AF();
                    g_w16(ctx, self + RULER_LIST_LAST, g_s16(ctx, a + ACTIVEFIELD_LIST_HEAD));
                }
                u32 i = 0, off = 0;
                ctx->gpr[29] = 0; ctx->gpr[30] = 0;
                while ((s32)i < 0x24) {
                    a = A91G4_AF();
                    if (g_s16(ctx, a + off + ACTIVEFIELD_LIST) == -1) break;
                    a = A91G4_AF();
                    const u32 idx = g_u32(ctx, self + RULER_LIST_COUNT);
                    const u32 val = g_s16(ctx, a + off + ACTIVEFIELD_LIST);
                    g_w32(ctx, self + RULER_LIST_COUNT, idx + 1);
                    g_w16(ctx, self + idx * 2 + RULER_LIST, val);
                    a = A91G4_AF();
                    const u32 val2 = g_s16(ctx, a + off + ACTIVEFIELD_LIST);
                    i++; off += 2;
                    ctx->gpr[29] = i; ctx->gpr[30] = off;
                    g_w16(ctx, self + RULER_LIST_LAST, val2);
                }
            }
            a = A91G4_AF();
            bool doList2 = (g_s16(ctx, a + ACTIVEFIELD_SHORT_HEAD) != -1);
            if (!doList2) {
                a = A91G4_AF();
                doList2 = (g_s16(ctx, a + ACTIVEFIELD_SHORT) != -1);
            }
            if (doList2) {
                g_w8(ctx, self + RULER_SHORT_COUNT, 0);
                a = A91G4_AF();
                if (g_s16(ctx, a + ACTIVEFIELD_SHORT_HEAD) != -1) {
                    a = A91G4_AF();
                    const u32 cnt = g_u8(ctx, self + RULER_SHORT_COUNT);
                    const u32 val = g_s16(ctx, a + ACTIVEFIELD_SHORT_HEAD);
                    g_w8(ctx, self + RULER_SHORT_COUNT, cnt + 1);
                    g_w16(ctx, self + (u32)((s32)(s8)cnt * 2) + RULER_SHORT_LIST, val);
                    a = A91G4_AF();
                    g_w16(ctx, self + RULER_SHORT_LAST, g_s16(ctx, a + ACTIVEFIELD_SHORT_HEAD));
                    a = A91G4_AF();
                    g_w16(ctx, self + RULER_SHORT_LAST2, g_s16(ctx, a + ACTIVEFIELD_SHORT_HEAD));
                }
                u32 i = 0, off = 0;
                ctx->gpr[29] = 0; ctx->gpr[30] = 0;
                while ((s32)i < 8) {
                    a = A91G4_AF();
                    if (g_s16(ctx, a + off + ACTIVEFIELD_SHORT) == -1) break;
                    a = A91G4_AF();
                    const u32 cnt = g_u8(ctx, self + RULER_SHORT_COUNT);
                    const u32 val = g_s16(ctx, a + off + ACTIVEFIELD_SHORT);
                    g_w8(ctx, self + RULER_SHORT_COUNT, cnt + 1);
                    g_w16(ctx, self + (u32)((s32)(s8)cnt * 2) + RULER_SHORT_LIST, val);
                    a = A91G4_AF();
                    g_w16(ctx, self + RULER_SHORT_LAST, g_s16(ctx, a + off + ACTIVEFIELD_SHORT));
                    a = A91G4_AF();
                    const u32 val2 = g_s16(ctx, a + off + ACTIVEFIELD_SHORT);
                    i++; off += 2;
                    ctx->gpr[29] = i; ctx->gpr[30] = off;
                    g_w16(ctx, self + RULER_SHORT_LAST2, val2);
                }
            }
            u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, g_u32(ctx, self + RULER_CARD_ID), g_u32(ctx, self + RULER_CARD_KEY));
            if (card) g_w16(ctx, self + RULER_CARD_INFO, g_s16(ctx, card + CARDREC_INFO));
            else g_w16(ctx, self + RULER_CARD_INFO, 0xFFFF);
            u32 r3 = guest_call(ctx, PSO3_ActionList_FindActive, self);
            r3 = guest_call(ctx, PSO3_Object_GetByIndex5c_801EF3B0, r3, 0xFFFFFFFFu);
            const u32 r4 = r3 ? g_u32(ctx, self + RULER_CARD_ID) : 0;
            const u32 r5 = g_u32(ctx, self + RULER_CARD_KEY);
            card = guest_call(ctx, PSO3_ActionPool_FindCard, self, r4, r5);
            if (card) {
                g_w32(ctx, self + RULER_CARD_STAT_A, (u32)(s32)g_s8(ctx, card + CARDREC_STAT_A));
                g_w32(ctx, self + RULER_CARD_STAT_B, (u32)(s32)g_s8(ctx, card + CARDREC_STAT_B));
            } else {
                g_w32(ctx, self + RULER_CARD_STAT_B, 0xFFFFFFFFu);
                g_w32(ctx, self + RULER_CARD_STAT_A, 0xFFFFFFFFu);
            }
            break;
        }
        case 5: {   /* look the card up again for the long list tail, go to state 6 */
            g_w32(ctx, self + RULER_STATE, 6);
            a = A91G4_AF();
            const u32 id = g_u32(ctx, a + ACTIVEFIELD_ID);
            ctx->gpr[29] = id;
            a = A91G4_AF();
            const u32 arg5 = g_u32(ctx, a + ACTIVEFIELD_KEY);
            if ((s32)id >= 0 && id != 0x10) {
                const u32 card = guest_call(ctx, PSO3_ActionPool_FindCard, self, id, arg5);
                if (card) { g_w16(ctx, self + RULER_LIST_LAST, g_s16(ctx, card + CARDREC_INFO)); break; }
            }
            g_w16(ctx, self + RULER_LIST_LAST, 0xFFFF);
            break;
        }
        case 3:   /* copy the active field values, go to state 4 */
            g_w32(ctx, self + RULER_STATE, 4);
            a = A91G4_AF();
            g_w32(ctx, self + RULER_FIELD_78, g_u32(ctx, a + ACTIVEFIELD_78));
            a = A91G4_AF();
            g_w32(ctx, self + RULER_FIELD_6C, g_u32(ctx, a + ACTIVEFIELD_6C));
            break;
        default: break; /* 0, 2, 4, 6, 7 -> straight to the forward call */
        }
    }
#undef A91G4_AF
    /* whatever the state did, the child gets its slot-3 call */
    guest_call(ctx, PSO3_TCardRequestBase_ForwardSlot3ToChild, self);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { LISTNODE_NEXT = 0x10 };          /* next-node pointer of these list nodes (word 0 is the kind) */
#define LISTNODE_KIND_2 2               /* the kind being searched for */

/** 801E58CC PSO3_List_FindLastKind2 (11 instructions). Walks the list through the next pointer at +0x10 and returns the last node whose kind (word 0) is 2, or 0. */
void port_List_FindLastKind2(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    u32 found = 0;
    while (node != 0) {
        ctx->gpr[0] = g_u32(ctx, node);
        if (g_s32(ctx, node) == LISTNODE_KIND_2) found = node;
        node = g_u32(ctx, node + LISTNODE_NEXT);
    }
    ctx->gpr[4] = found;
    ctx->gpr[3] = found;
}

/** 801E6074 PSO3_List_Walk10 (8 instructions). Follows the +0x10 next pointers; returns the last node (0 for a null start). */
void port_List_Walk10(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    while (node != 0) {
        const u32 next = g_u32(ctx, node + LISTNODE_NEXT);
        ctx->gpr[0] = next;
        if (next == 0) break;      /* beqlr: returns the current node */
        node = next;
    }
    ctx->gpr[3] = node;
}

/* LayoutElem glyph-number drawing */
enum { LAYOUT_RECORDS = 4, LAYOUT_COLOR_R = 0x14, LAYOUT_COLOR_G = 0x18, LAYOUT_COLOR_B = 0x1C, LAYOUT_COLOR_A = 0x20 };   /* element: -> record array; f32 colour 0..1 */
enum { LAYOUTREC_SIZE = 0x3C, LAYOUTREC_WIDTH = 8, LAYOUTREC_HEIGHT = 0xC };   /* record stride; f32 box width / height */
enum { GLYPH_BASE_MAX = 0x300, GLYPH_MAX_DIGITS = 0x3C, GLYPH_MINUS = 0xB, GLYPH_SET = 0xE };   /* highest glyph base; digit buffer size; minus sign glyph offset; glyph set id */
enum {
    STK_GLYPH_H = 0x18, STK_GLYPH_W = 0x1C,   /* GetSize outputs (f32) */
    STK_PEN_X = 0x20, STK_PEN_Y = 0x24,       /* running draw position (f32) */
    STK_DRAW_STATE = 0x2C,                    /* Vec4i block cleared before and ended after the draw */
    STK_GLYPHS = 0x40,                        /* u32 glyph ids, least significant digit first */
};
#define GLYPH_F32_0 (GUEST_R2 - 0x4210)       /* f32 0.0 */
#define GLYPH_F32_0_5 (GUEST_R2 - 0x420C)     /* f32 0.5 */
#define GLYPH_F32_1 (GUEST_R2 - 0x4208)       /* f32 1.0: largest scale */
#define GLYPH_F32_255 (GUEST_R2 - 0x4204)     /* f32 255.0: colour to byte */

/** 8022207C PSO3_LayoutElem_DrawGlyphNumber (196 instructions). Draws a signed decimal number (up to 60 digits) with card glyph sprites, right to left, scaled to fit the layout record. */
void port_LayoutElem_DrawGlyphNumber(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4], packed = ctx->gpr[5];
    u32 old[32];
    double saved_f30 = ctx->fpr[30], saved_p30 = ctx->ps1[30];
    double saved_f31 = ctx->fpr[31], saved_p31 = ctx->ps1[31];
    for (unsigned i = 23; i <= 31; i++) old[i] = ctx->gpr[i];
    const u32 sp = port_frame_enter(ctx, 0x1B0);

    /* r31 = byte offset of the record, r27 = the element, r24 = value, r30 = glyph base, r29 = tint argument */
    const u32 r31 = index * LAYOUTREC_SIZE;
    u32 r27 = self;
    const u32 rec = g_u32(ctx, self + LAYOUT_RECORDS) + r31;
    s32 r24 = (s16)(packed & 0xFFFF);
    const u32 r30 = (packed >> 16) & 0xFFF;
    u32 r29 = packed >> 28;
    set_fpr(ctx, 2, g_f32(ctx, GLYPH_F32_0_5));
    set_fpr(ctx, 1, g_f32(ctx, GLYPH_F32_0));
    set_fpr(ctx, 0, (float)(g_f32(ctx, rec + LAYOUTREC_WIDTH) * ctx->fpr[2]));
    write_f32(ctx, sp + STK_PEN_Y, ctx->fpr[1]);
    write_f32(ctx, sp + STK_PEN_X, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + 0xC));
    write_f32(ctx, sp + 0x28, ctx->fpr[0]);
    ctx->gpr[3] = rec;
    ctx->gpr[27] = r27; ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31;

    if ((s32)r30 <= GLYPH_BASE_MAX) {
        u32 r28 = 0, r26 = 0;
        s32 r23 = -1;
        const u32 r25 = sp + STK_GLYPHS;
        ctx->fpr[30] = ctx->ps1[30] = ctx->fpr[1];
        ctx->fpr[31] = ctx->ps1[31] = ctx->fpr[1];
        ctx->gpr[24] = (u32)r24;
        /* split the value into decimal digits, remember their glyph sizes (total width, tallest) */
        for (;;) {
            s32 digit;
            if (r24 < 0) {
                r24 = -r24;
                r23 = GLYPH_MINUS;
            }
            digit = r24 - (r24 / 10) * 10;
            r24 = r24 / 10;
            const u32 glyph = r30 + (u32)digit;
            g_w32(ctx, r25 + r26, glyph);
            r28++;
            r26 += 4;
            ctx->gpr[23] = (u32)r23; ctx->gpr[24] = (u32)r24; ctx->gpr[25] = r25; ctx->gpr[26] = r26; ctx->gpr[28] = r28;
            guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, GLYPH_SET, glyph, sp + STK_GLYPH_W, sp + STK_GLYPH_H);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_GLYPH_W));
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_GLYPH_H));
            set_fpr(ctx, 31, (float)(ctx->fpr[31] + ctx->fpr[0]));
            if (ctx->fpr[1] > ctx->fpr[30]) set_fpr(ctx, 30, ctx->fpr[1]);
            if (r24 != 0 && (s32)r28 < GLYPH_MAX_DIGITS) continue;
            break;
        }
        /* a negative value gets a minus glyph as the last (leftmost) entry */
        if (r23 >= 0) {
            const u32 glyph = (u32)r23 + r30;      /* r23 = 0xB: the minus sign glyph */
            g_w32(ctx, sp + STK_GLYPHS + (r28 << 2), glyph);
            r28++;
            ctx->gpr[23] = (u32)r23; ctx->gpr[28] = r28;
            guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, GLYPH_SET, glyph, sp + STK_GLYPH_W, sp + STK_GLYPH_H);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_GLYPH_W));
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_GLYPH_H));
            set_fpr(ctx, 31, (float)(ctx->fpr[31] + ctx->fpr[0]));
            if (ctx->fpr[1] > ctx->fpr[30]) set_fpr(ctx, 30, ctx->fpr[1]);
        }
        /* scale down so the number fits the record's box, never above 1.0 */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_PEN_X));
        set_fpr(ctx, 2, g_f32(ctx, sp + STK_PEN_Y));
        set_fpr(ctx, 3, g_f32(ctx, GLYPH_F32_0));
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        {
            const u32 rec2 = g_u32(ctx, r27 + LAYOUT_RECORDS) + r31;
            set_fpr(ctx, 0, g_f32(ctx, GLYPH_F32_1));
            set_fpr(ctx, 1, g_f32(ctx, rec2 + LAYOUTREC_WIDTH));
            set_fpr(ctx, 2, g_f32(ctx, rec2 + LAYOUTREC_HEIGHT));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] / ctx->fpr[31]));
            set_fpr(ctx, 2, (float)(ctx->fpr[2] / ctx->fpr[30]));
            if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[2] < ctx->fpr[0]) {
                set_fpr(ctx, 0, g_f32(ctx, GLYPH_F32_1));
                if (ctx->fpr[1] > ctx->fpr[0]) set_fpr(ctx, 1, ctx->fpr[0]);
                set_fpr(ctx, 0, g_f32(ctx, GLYPH_F32_1));
                if (ctx->fpr[2] > ctx->fpr[0]) set_fpr(ctx, 2, ctx->fpr[0]);
                set_fpr(ctx, 3, g_f32(ctx, GLYPH_F32_1));
                guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
            }
        }
        set_fpr(ctx, 1, -ctx->fpr[31]);
        set_fpr(ctx, 2, g_f32(ctx, GLYPH_F32_0_5));
        set_fpr(ctx, 0, g_f32(ctx, GLYPH_F32_0));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
        write_f32(ctx, sp + STK_PEN_Y, ctx->fpr[0]);
        write_f32(ctx, sp + STK_PEN_X, ctx->fpr[1]);
        guest_call(ctx, PSO3_Vec4i_Zero_802212EC, sp + STK_DRAW_STATE);
        {
            u64 b0 = 0, b1 = 0, b2 = 0, b3 = 0;
            set_fpr(ctx, 4, g_f32(ctx, GLYPH_F32_255));
            set_fpr(ctx, 1, g_f32(ctx, r27 + LAYOUT_COLOR_R));
            set_fpr(ctx, 0, g_f32(ctx, r27 + LAYOUT_COLOR_G));
            set_fpr(ctx, 2, g_f32(ctx, r27 + LAYOUT_COLOR_B));
            set_fpr(ctx, 1, (float)(ctx->fpr[4] * ctx->fpr[1]));
            set_fpr(ctx, 0, (float)(ctx->fpr[4] * ctx->fpr[0]));
            set_fpr(ctx, 3, g_f32(ctx, r27 + LAYOUT_COLOR_A));
            set_fpr(ctx, 2, (float)(ctx->fpr[4] * ctx->fpr[2]));
            set_fpr(ctx, 3, (float)(ctx->fpr[4] * ctx->fpr[3]));
            if (!ppc_fctiw(ctx, ctx->fpr[1], true, &b0)) port_branch("DrawGlyphNumber: float conversion refused");
            if (!ppc_fctiw(ctx, ctx->fpr[0], true, &b1)) port_branch("DrawGlyphNumber: float conversion refused");
            if (!ppc_fctiw(ctx, ctx->fpr[2], true, &b2)) port_branch("DrawGlyphNumber: float conversion refused");
            if (!ppc_fctiw(ctx, ctx->fpr[3], true, &b3)) port_branch("DrawGlyphNumber: float conversion refused");
            g_w32(ctx, sp + 0x150, (u32)(b0 >> 32)); g_w32(ctx, sp + 0x154, (u32)b0);
            g_w32(ctx, sp + 0x158, (u32)(b1 >> 32)); g_w32(ctx, sp + 0x15C, (u32)b1);
            g_w32(ctx, sp + 0x148, (u32)(b2 >> 32)); g_w32(ctx, sp + 0x14C, (u32)b2);
            g_w32(ctx, sp + 0x140, (u32)(b3 >> 32)); g_w32(ctx, sp + 0x144, (u32)b3);
            /* colour floats (0..1) -> packed RGBA bytes */
            const u32 color = (u32)b3 | (((u32)b2 << 8) | (((u32)b0 << 24) | ((u32)b1 << 16)));
            ctx->gpr[23] = (u32)r23;

            const u32 tinted = guest_call(ctx, PSO3_Color_Modulate_Thunk_80224EDC, r29, color);
            s32 i = (s32)r28 - 1;
            u32 off = (u32)i << 2;
            const u32 r26b = sp + STK_GLYPHS;
            set_fpr(ctx, 31, g_f32(ctx, GLYPH_F32_0));
            ctx->gpr[24] = tinted; ctx->gpr[26] = r26b;
            /* draw from the last glyph (leftmost) to the first (units digit), advancing by each width */
            while (i >= 0) {
                const u32 glyph = g_u32(ctx, r26b + off);
                write_f32(ctx, sp + STK_GLYPH_W, ctx->fpr[31]);
                if ((s32)glyph >= 0) {
                    set_fpr(ctx, 1, g_f32(ctx, GLYPH_F32_1));
                    set_fpr(ctx, 2, ctx->fpr[1]);
                    g_w32(ctx, sp + 8, sp + STK_DRAW_STATE);
                    g_w32(ctx, sp + 0xC, 1);
                    g_w32(ctx, sp + 0x10, 0);
                    ctx->gpr[23] = (u32)i; ctx->gpr[27] = off;
                    guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_PEN_X, tinted, GLYPH_SET, glyph, 1, 1, sp + STK_GLYPH_W, sp + STK_GLYPH_H);
                }
                set_fpr(ctx, 1, g_f32(ctx, sp + STK_PEN_X));
                i--;
                set_fpr(ctx, 0, g_f32(ctx, sp + STK_GLYPH_W));
                off -= 4;
                set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_PEN_X, ctx->fpr[0]);
            }
            guest_call(ctx, PSO3_CardDraw_EndState_802219F8, sp + STK_DRAW_STATE);
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        }
    } else {
        /* r30 > 0x300: nothing drawn; r3/f1 keep the record pointer and the constant */
    }
    a91_g5_frest(ctx, 31, saved_f31, saved_p31);
    a91_g5_frest(ctx, 30, saved_f30, saved_p30);
    for (unsigned i = 23; i <= 31; i++) ctx->gpr[i] = old[i];
    port_frame_leave(ctx, 0x1B0);
}

/* TInfoDspThinking */
enum { THINK_ANCHORED = 0x1C, THINK_ACTIVE = 0x20, THINK_DOT_PHASE = 0x24, THINK_FADE_COUNTER = 0x28 };   /* flag: 0 shifts the overlay by THINK_X_SHIFT; flag: draws at all; dot pulse step; fade-in counter */
enum { THINK_FADE_WRAP = 0x3C, THINK_FADE_START = 0x35, THINK_PULSE_PERIOD = 0x19, THINK_OVERLAY_MODE = 0x22, THINK_RENDER_FLAG = 0x10 };
enum { STK_MATERIAL = 8, STK_OVERLAY_RECT = 0x18, STK_DOT_RECORD = 0x38 };   /* constant material; overlay record (x at +0, f32 at +0x10); copied dot record */
#define THINK_MATERIAL_DEFAULT G_THINK_MATERIAL_DEFAULT     /* f32[4] 1.0: the plain constant material */
#define THINK_RECORDS14 G_THINK_RECORDS14            /* table of 0x14-byte dot records */
#define THINK_RECORDS20 G_THINK_RECORDS20            /* table of 0x20-byte overlay records */
#define THINK_BIAS_F64 G_THINK_BIAS_F64             /* f64 magic bias 2^52 + 2^31 (int -> float) */
#define THINK_F32_0_2 (GUEST_R2 - 0x41A8)      /* f32 0.2: dim colour of the fade-in end */
#define THINK_X_SHIFT (GUEST_R2 - 0x41A4)      /* f32 326.0: x offset added when THINK_ANCHORED is 0 */
#define THINK_F32_NEG_1 (GUEST_R2 - 0x41A0)    /* f32 -1.0 */
#define THINK_F32_0_5 (GUEST_R2 - 0x419C)      /* f32 0.5 */
#define THINK_F32_1 (GUEST_R2 - 0x4198)        /* f32 1.0 */
#define THINK_ANGLE_PER_DEGREE (GUEST_R2 - 0x4194) /* f32 182.04444: 65536 / 360 */
#define THINK_F32_360 (GUEST_R2 - 0x4190)      /* f32 360.0 */
#define THINK_F32_25 (GUEST_R2 - 0x418C)       /* f32 25.0: pulse period in steps */

/** 80228880 PSO3_TInfoDspThinking_Render (232 instructions). Draws the three-row pulsing "thinking" dots overlay from the record tables, animating with the counters at +0x24/+0x28. */
void port_TInfoDspThinking_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[32];
    double of[32], op[32];
    for (unsigned i = 25; i <= 31; i++) old[i] = ctx->gpr[i];
    for (unsigned i = 25; i <= 31; i++) { of[i] = ctx->fpr[i]; op[i] = ctx->ps1[i]; }
    const u32 sp = port_frame_enter(ctx, 0xF0);
    ctx->gpr[30] = self;

    /* nothing is drawn unless the overlay is active */
    if (g_u32(ctx, self + THINK_ACTIVE) != 0) {
        /* first the dimming backdrop: material, fade counter, one full-screen overlay */
        const u32 tbl = THINK_MATERIAL_DEFAULT;                  /* lis -0x7fbe; addi -0x67c8 */
        const u32 w0 = g_u32(ctx, tbl), w1 = g_u32(ctx, tbl + 4), w2 = g_u32(ctx, tbl + 8), w3 = g_u32(ctx, tbl + 0xC);
        g_w32(ctx, sp + STK_MATERIAL, w0); g_w32(ctx, sp + 0xC, w1); g_w32(ctx, sp + 0x10, w2); g_w32(ctx, sp + 0x14, w3);
        u32 v = g_u32(ctx, self + THINK_FADE_COUNTER) + 1;
        g_w32(ctx, self + THINK_FADE_COUNTER, v);
        if ((s32)v > THINK_FADE_WRAP) g_w32(ctx, self + THINK_FADE_COUNTER, 0);
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, G_GAME_RSTATE_BASE /* lis -0x7fb6; addi 0x660 */, G_NJ_ENV_VALUE /* lis -0x7fac; addi -0x2c90 */);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | THINK_RENDER_FLAG);
        if ((s32)g_u32(ctx, self + THINK_FADE_COUNTER) > THINK_FADE_START) {
            set_fpr(ctx, 0, g_f32(ctx, THINK_F32_0_2));
            write_f32(ctx, sp + 0xC, ctx->fpr[0]);
            write_f32(ctx, sp + 0x10, ctx->fpr[0]);
            write_f32(ctx, sp + 0x14, ctx->fpr[0]);
        }
        guest_call(ctx, PSO3_Nj_SetConstantMaterial_8038D528, sp + STK_MATERIAL);
        guest_call(ctx, PSO3_TInfoDspThinking_CopyRecord14, sp + STK_DOT_RECORD, THINK_RECORDS14);   /* CopyRecord14 */
        guest_call(ctx, PSO3_TInfoDspThinking_CopyRecord20, sp + STK_OVERLAY_RECT, THINK_RECORDS20);   /* CopyRecord20 */
        g_w32(ctx, sp + 0x34, sp + STK_DOT_RECORD);
        if (g_u32(ctx, self + THINK_ANCHORED) == 0) {
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_OVERLAY_RECT));
            set_fpr(ctx, 0, g_f32(ctx, THINK_X_SHIFT));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, sp + STK_OVERLAY_RECT, ctx->fpr[0]);
        }
        set_fpr(ctx, 1, g_f32(ctx, THINK_F32_NEG_1));
        guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlay, sp + STK_OVERLAY_RECT, 0, THINK_OVERLAY_MODE);                /* Gfx_DrawFullScreenOverlay */
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, G_NJ_ENV_VALUE /* lis -0x7fac; addi -0x2c90 */, G_GAME_RSTATE_BASE /* lis -0x7fb6; addi 0x660 */);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
        /* then the three pulsing dot rows, each phase-shifted by cos of the dot phase */
        v = g_u32(ctx, self + THINK_DOT_PHASE) + 1;
        g_w32(ctx, self + THINK_DOT_PHASE, v);
        if ((s32)v >= THINK_PULSE_PERIOD) g_w32(ctx, self + THINK_DOT_PHASE, 0);
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE));
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, G_GAME_RSTATE_BASE /* lis -0x7fb6; addi 0x660 */, G_NJ_ENV_VALUE /* lis -0x7fac; addi -0x2c90 */);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | THINK_RENDER_FLAG);
        const u32 r26 = THINK_RECORDS14;                  /* lis -0x7fb8; addi -0x7c5c */
        const u32 r27 = THINK_RECORDS20;                  /* lis -0x7fb8; addi -0x7bd0 */
        const u32 r28 = sp + STK_DOT_RECORD;
        const u32 bias_addr = THINK_BIAS_F64;            /* lis -0x7fbe; addi -0x67b8 */
        set_fpr(ctx, 28, g_f32(ctx, THINK_F32_NEG_1));
        set_fpr(ctx, 29, g_f32(ctx, THINK_ANGLE_PER_DEGREE));
        set_fpr(ctx, 30, g_f32(ctx, THINK_F32_360));
        ctx->fpr[31] = read_f64(ctx, bias_addr);
        set_fpr(ctx, 25, g_f32(ctx, THINK_F32_25));
        set_fpr(ctx, 26, g_f32(ctx, THINK_F32_1));
        set_fpr(ctx, 27, g_f32(ctx, THINK_F32_0_5));
        ctx->gpr[25] = 0x43300000u; ctx->gpr[26] = r26; ctx->gpr[27] = r27; ctx->gpr[28] = r28;
        u32 r31 = 0, r29 = 0;
        do {
            ctx->gpr[29] = r29; ctx->gpr[31] = r31;
            u32 r0 = (u32)((s32)r29 / 6);
            g_w32(ctx, sp + 0x50, 0x43300000u);
            r0 = (g_u32(ctx, self + THINK_DOT_PHASE) + r0) ^ 0x80000000u;
            g_w32(ctx, sp + 0x54, r0);
            set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 0x50) - ctx->fpr[31]));
            set_fpr(ctx, 0, (float)(ctx->fpr[30] * ctx->fpr[0]));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] / ctx->fpr[25]));
            set_fpr(ctx, 0, (float)(ctx->fpr[29] * ctx->fpr[0]));
            u64 bits = 0;
            if (!ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) port_branch("TInfoDspThinking_Render: float conversion refused");
            { union { u64 u; double d; } x = { bits }; ctx->fpr[0] = x.d; }
            g_w32(ctx, sp + 0x58, (u32)(bits >> 32)); g_w32(ctx, sp + 0x5C, (u32)bits);
            guest_call(ctx, PSO3_Nj_Cos_8038479C, (u32)bits);
            set_fpr(ctx, 0, (float)(ctx->fpr[26] - ctx->fpr[1]));
            set_fpr(ctx, 0, (float)(ctx->fpr[27] * ctx->fpr[0]));
            write_f32(ctx, sp + 0xC, ctx->fpr[0]);
            write_f32(ctx, sp + 0x10, ctx->fpr[0]);
            write_f32(ctx, sp + 0x14, ctx->fpr[0]);
            guest_call(ctx, PSO3_Nj_SetConstantMaterial_8038D528, sp + STK_MATERIAL);
            guest_call(ctx, PSO3_TInfoDspThinking_CopyRecord14, sp + STK_DOT_RECORD, r26 + (r31 + 1) * 0x14);
            guest_call(ctx, PSO3_TInfoDspThinking_CopyRecord20, sp + STK_OVERLAY_RECT, r27 + ((r31 + 1) << 5));
            g_w32(ctx, sp + 0x34, r28);
            if (g_u32(ctx, self + THINK_ANCHORED) == 0) {
                set_fpr(ctx, 1, g_f32(ctx, sp + STK_OVERLAY_RECT));
                set_fpr(ctx, 0, g_f32(ctx, THINK_X_SHIFT));
                set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_OVERLAY_RECT, ctx->fpr[0]);
            }
            set_fpr(ctx, 1, g_f32(ctx, THINK_F32_NEG_1));
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlay, sp + STK_OVERLAY_RECT, 0, THINK_OVERLAY_MODE);
            set_fpr(ctx, 1, ctx->fpr[28]);
            write_f32(ctx, sp + 0x28, ctx->fpr[28]);
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlay, sp + STK_OVERLAY_RECT, 0, THINK_OVERLAY_MODE);
            guest_call(ctx, PSO3_TInfoDspThinking_CopyRecord14, sp + STK_DOT_RECORD, r26 + (r31 + 4) * 0x14);
            guest_call(ctx, PSO3_TInfoDspThinking_CopyRecord20, sp + STK_OVERLAY_RECT, r27 + ((r31 + 4) << 5));
            g_w32(ctx, sp + 0x34, r28);
            if (g_u32(ctx, self + THINK_ANCHORED) == 0) {
                set_fpr(ctx, 1, g_f32(ctx, sp + STK_OVERLAY_RECT));
                set_fpr(ctx, 0, g_f32(ctx, THINK_X_SHIFT));
                set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
                write_f32(ctx, sp + STK_OVERLAY_RECT, ctx->fpr[0]);
            }
            set_fpr(ctx, 1, g_f32(ctx, THINK_F32_NEG_1));
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlay, sp + STK_OVERLAY_RECT, 0, THINK_OVERLAY_MODE);
            set_fpr(ctx, 1, ctx->fpr[28]);
            write_f32(ctx, sp + 0x28, ctx->fpr[28]);
            guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlay, sp + STK_OVERLAY_RECT, 0, THINK_OVERLAY_MODE);
            r31++;
            r29 += THINK_PULSE_PERIOD;
        } while ((s32)r31 < 3);
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, G_NJ_ENV_VALUE /* lis -0x7fac; addi -0x2c90 */, G_GAME_RSTATE_BASE /* lis -0x7fb6; addi 0x660 */);
        g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    }
    for (unsigned i = 25; i <= 31; i++) a91_g5_frest(ctx, i, of[i], op[i]);
    for (unsigned i = 25; i <= 31; i++) ctx->gpr[i] = old[i];
    port_frame_leave(ctx, 0xF0);
}

#define INFODSP_PVM_NAME G_INFODSP_PVM_NAME         /* "InfoDsp.pvm" */
#define INFODSP_TEXLIST G_INFO_DSP_TEXLIST          /* texture list slot the PVM is loaded into */

/** 80228D9C PSO3_Tex_LoadInfoDsp (13 instructions). Loads the info-display PVM into the texture list, then creates the thinking window. */
void port_Tex_LoadInfoDsp(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* load the PVM, then create the thinking window from the texture list */
    const u32 r = guest_call(ctx, PSO3_TexList_LoadPvmInto, INFODSP_PVM_NAME, INFODSP_TEXLIST);
    guest_call(ctx, PSO3_TInfoDspThinking_Create, r);
    port_frame_leave(ctx, 0x10);
}

/* TAeHost: clip player state */
enum { AEHOST_CLIP_STATE = 0x40, AEHOST_FLAGS = 0x58, AEHOST_CLIP_VALUE = 0x60, AEHOST_CLIP_PLAYER = 0x80, AEHOST_CLIP_MODE = 0x84 };
#define AEHOST_FLAG_HAS_CLIP_PLAYER 0x10   /* with it, the clip player object is replaced; without it only the float value is set */
enum { AEPLAYER_VSLOT_DESTROY = 8 };       /* vtable offset of the clip player's destroy method (called with 1 = delete) */

/** 80293E24 PSO3_AeHost_SetClipState5 (13 instructions). Calls SetClipMode2, then sets self->0x40 = 5. */
void port_AeHost_SetClipState5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* switch to clip mode 2, then record state 5 */
    guest_call(ctx, PSO3_AeHost_SetClipMode2, self);
    ctx->gpr[0] = 5;
    g_w32(ctx, self + AEHOST_CLIP_STATE, 5);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80293E58 PSO3_AeHost_SetClipState4 (13 instructions). Calls PSO3_AeHost_SetClipMode1 and then stores clip state 4 at self + AEHOST_CLIP_STATE. */
void port_AeHost_SetClipState4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* switch to clip mode 1, then record state 4 */
    guest_call(ctx, PSO3_AeHost_SetClipMode1, self);
    ctx->gpr[0] = 4;
    g_w32(ctx, self + AEHOST_CLIP_STATE, 4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define AE_HOST_PTR SMALL_DATA(-0x4220)   /* r13-0x4220: the host object (null before it exists) */

/** 802953D8 PSO3_TAeAnimClipPlayer_Create_Thunk (37 instructions). Maps a mode 0..3 to clip args and calls Create with the host object at -0x4220(r13); returns 0 if there is none. */
void port_TAeAnimClipPlayer_Create_Thunk(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 host = g_u32(ctx, AE_HOST_PTR);
    if (host == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* mode 0..3 -> (r4, r5): 0 -> (0, 1), 1 -> (0x2F, 1), 2 -> (0x32, 0x10), 3 -> (0x35, 0x10); others keep (0, 0) */
        u32 r4 = 0, r5 = 0;
        const s32 m = (s32)mode;
        if (m == 2) { r4 = 0x32; r5 = 0x10; }
        else if (m > 2) { if (m < 4) { r4 = 0x35; r5 = 0x10; } }
        else if (m == 0) { r4 = 0; r5 = 1; }
        else if (m > 0) { r4 = 0x2F; r5 = 1; }
        ctx->gpr[0] = host;
        guest_call(ctx, PSO3_TAeAnimClipPlayer_Create, host, r4, r5);
    }
    port_frame_leave(ctx, 0x10);
}

#define AEHOST_F32_1 (GUEST_R2 - 0x3AE0)   /* f32 1.0: the clip value for mode 2 */
#define AEHOST_F32_0 (GUEST_R2 - 0x3AE8)   /* f32 0.0: the clip value for mode 1 */

/** 802966A0 PSO3_AeHost_SetClipMode2 (32 instructions). With flag 0x10 in this+0x58: destroys the old clip (vtable slot 2, arg 1) and creates mode 3; otherwise stores a float constant at this+0x60. Sets this+0x84 = 2. */
void port_AeHost_SetClipMode2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + AEHOST_FLAGS) & AEHOST_FLAG_HAS_CLIP_PLAYER) {
        /* destroy the old clip player, if any, and create a mode 3 one */
        const u32 obj = g_u32(ctx, self + AEHOST_CLIP_PLAYER);
        if (obj) {
            const u32 vt = g_u32(ctx, obj);
            const u32 method = g_u32(ctx, vt + AEPLAYER_VSLOT_DESTROY);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, obj, 1);
            g_w32(ctx, self + AEHOST_CLIP_PLAYER, 0);
        }
        const u32 created = guest_call(ctx, PSO3_TAeAnimClipPlayer_Create_Thunk, 3);
        g_w32(ctx, self + AEHOST_CLIP_PLAYER, created);
    } else {
        /* no clip player: just store the value */
        set_fpr(ctx, 0, g_f32(ctx, AEHOST_F32_1));
        write_f32(ctx, self + AEHOST_CLIP_VALUE, ctx->fpr[0]);
    }
    g_w32(ctx, self + AEHOST_CLIP_MODE, 2);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80296720 PSO3_AeHost_SetClipMode1 (32 instructions). With flag 0x10 in self->0x58: replace the clip player at self->0x80; else set the float at self->0x60. Then self->0x84 = 1. */
void port_AeHost_SetClipMode1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[0] = g_u32(ctx, self + AEHOST_FLAGS);
    if ((ctx->gpr[0] & AEHOST_FLAG_HAS_CLIP_PLAYER) != 0) {
        /* destroy the old clip player, if any, and create a mode 2 one */
        const u32 player = g_u32(ctx, self + AEHOST_CLIP_PLAYER);
        ctx->gpr[3] = player;
        if (player != 0) {
            const u32 vtable = g_u32(ctx, player);
            const u32 method = g_u32(ctx, vtable + AEPLAYER_VSLOT_DESTROY);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, player, 1);
            ctx->gpr[0] = 0;
            g_w32(ctx, self + AEHOST_CLIP_PLAYER, 0);
        }
        const u32 created = guest_call(ctx, PSO3_TAeAnimClipPlayer_Create_Thunk, 2);
        g_w32(ctx, self + AEHOST_CLIP_PLAYER, created);
    } else {
        /* no clip player: just store the value */
        const float v = g_f32(ctx, AEHOST_F32_0);
        set_fpr(ctx, 0, v);
        write_f32(ctx, self + AEHOST_CLIP_VALUE, v);
    }
    ctx->gpr[0] = 1;
    g_w32(ctx, self + AEHOST_CLIP_MODE, 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029CCAC PSO3_TCCRuleSelectMenu_StateInit (9 instructions). Sets the menu sequence state to 1. */
void port_TCCRuleSelectMenu_StateInit(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the menu sequence starts in state 1 */
    guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 1);
    port_frame_leave(ctx, 0x10);
}

/* fctiwz of v, stored as a double at guest address `at`; returns the low word (what the original reloads with lwz) */

enum { STK_RECORD_PARAM = 0xC, STK_RECORD_PARAM2 = 0xE };   /* kind-BB record: first and second halfword parameter */
enum { NETMENU_WAIT = 0x20 };               /* the menu object's wait value, set to NETMENU_WAIT_VALUE after a send */
#define NETMENU_WAIT_VALUE 0x1E

/** 802A4560 PSO3_Net_SendViaDispatch_Thunk17 (18 instructions). Builds a kind-BB record on the stack, sets its half at +4 to 4, sends it, and sets this+0x20 = 0x1E. */
void port_Net_SendViaDispatch_Thunk17_a91(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    /* build the record, set its parameter to 4, send it, then start waiting */
    guest_call(ctx, PSO3_Record_InitKindBB, sp + STK_RECORD);
    g_w16(ctx, sp + STK_RECORD_PARAM, 4);
    guest_call(ctx, PSO3_Net_SendViaDispatch_Thunk2, sp + STK_RECORD);
    g_w32(ctx, self + NETMENU_WAIT, NETMENU_WAIT_VALUE);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802A4694 PSO3_Net_SendViaDispatch_Thunk16 (20 instructions). Builds a kind-BB record on the stack (two halfwords), dispatches it, sets self->0x20 = 0x1E. */
void port_Net_SendViaDispatch_Thunk16_a91(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = arg5;
    /* build the record from the two arguments, send it, then start waiting */
    guest_call(ctx, PSO3_Record_InitKindBB, sp + STK_RECORD);
    g_w16(ctx, sp + STK_RECORD_PARAM, arg4);
    g_w16(ctx, sp + STK_RECORD_PARAM2, arg5);
    guest_call(ctx, PSO3_Net_SendViaDispatch_Thunk2, sp + STK_RECORD);
    ctx->gpr[0] = NETMENU_WAIT_VALUE;
    g_w32(ctx, self + NETMENU_WAIT, NETMENU_WAIT_VALUE);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802A4D28 PSO3_Net_SendViaDispatch_Thunk2 (13 instructions). Sets the local player slot (with swap) in the packet, then sends it via dispatch. */
void port_Net_SendViaDispatch_Thunk2_a91(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = pkt;
    /* stamp the local player slot into the packet, then send it */
    guest_call(ctx, PSO3_Packet_SetLocalPlayerSlotAndSwap, pkt);
    guest_call(ctx, PSO3_Net_SendViaDispatch, pkt);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TPagedInfoScreen fields (self + offset) */
enum {
    PAGED_VTABLE = 0x18,         /* reset to the base vtable by the destructor */
    PAGED_CURSOR_OBJ_A = 0x24,   /* first cursor layer object (moved to the eased position) */
    PAGED_CURSOR_OBJ_B = 0x28,   /* second cursor layer object, owns the arrow layout element 0x10D */
    PAGED_LAYOUT = 0x2C,         /* layout element holding the preview layers */
    PAGED_LAYER_A = 0x38,        /* preview layer objects created when the ease finishes */
    PAGED_LAYER_B = 0x3C,
    PAGED_LAYER_C = 0x40,
    PAGED_ARROW_LAYER = 0x44,    /* arrow layer, kind chosen from the cursor position */
    PAGED_FRAME_COUNTER = 0x58,  /* incremented once per Update */
    PAGED_LIST = 0x5C,           /* file browser list the selection comes from */
    PAGED_PAGE_STATE = 0x60,     /* 1 = intro page, 2 = detail page */
    PAGED_AE_HOST = 0x64,        /* host object passed to TAeLayer_Create */
    PAGED_FIELD_68 = 0x68,
    PAGED_LABEL_ARG = 0x70,      /* argument of the cursor-label draw callback */
    PAGED_PREV_SEL = 0xC0,       /* selection the cursor is easing from */
    PAGED_TARGET_X = 0xC4,       /* ease target (float) */
    PAGED_TARGET_Y = 0xC8,
    PAGED_CUR_X = 0xCC,          /* current eased position (float) */
    PAGED_CUR_Y = 0xD0,
    PAGED_EASE_COUNTER = 0xD4,   /* frames of easing left */
    PAGED_FLAG_B_DONE = 0xD8,    /* layer B already swapped to its second kind */
    PAGED_FLAG_C_DONE = 0xDC,    /* layer C already swapped to its second kind */
};

/* stack slots of UpdateSelectionPreview (the entry position written by CardList_GetEntry88_Thunk3) */
enum {
    PAGED_STK_POS_Y = 0x08,
    PAGED_STK_POS_X = 0x0C,
};

/* scroll-bar state kept in small data (initialised once from the constant pool) */
#define PAGED_BAR_Y_INIT SMALL_DATA(-0x413C)    /* flag byte for the value below */
#define PAGED_BAR_Y SMALL_DATA(-0x4140)         /* f32 160.0: track top */
#define PAGED_BAR_X_INIT SMALL_DATA(-0x4134)
#define PAGED_BAR_X SMALL_DATA(-0x4138)         /* f32 238.5: track left */
#define PAGED_BAR_W_INIT SMALL_DATA(-0x412C)
#define PAGED_BAR_W SMALL_DATA(-0x4130)         /* f32 5.0: track width */
#define PAGED_BAR_H_INIT SMALL_DATA(-0x4124)
#define PAGED_BAR_H SMALL_DATA(-0x4128)         /* f32 89.0: track height */

/* float constants (constant pool, r2-x) */
#define PAGED_F32_0 CONST_POOL_BELOW(0x3818)         /* f32 0.0 */
#define PAGED_F32_1000 CONST_POOL_BELOW(0x3808)      /* f32 1000.0 */
#define PAGED_F32_0_8 CONST_POOL_BELOW(0x380C)       /* f32 0.8 */
#define PAGED_BAR_Y_VALUE CONST_POOL_BELOW(0x3804)   /* f32 160.0 */
#define PAGED_BAR_X_VALUE CONST_POOL_BELOW(0x3800)   /* f32 238.5 */
#define PAGED_F32_5 CONST_POOL_BELOW(0x37FC)         /* f32 5.0 */
#define PAGED_BAR_H_VALUE CONST_POOL_BELOW(0x37F8)   /* f32 89.0 */
#define PAGED_F32_0_25 CONST_POOL_BELOW(0x37F4)      /* f32 0.25: quad depth */
#define PAGED_F32_0_01 CONST_POOL_BELOW(0x37F0)      /* f32 0.01 */
#define PAGED_ARROW_X_REF CONST_POOL_BELOW(0x37C4)   /* f32 352.0 */
#define PAGED_ARROW_Y_REF CONST_POOL_BELOW(0x37C0)   /* f32 187.0 */
#define PAGED_ARROW_X_LOW CONST_POOL_BELOW(0x37BC)   /* f32 150.0 */
#define PAGED_ARROW_Y_HIGH CONST_POOL_BELOW(0x37B8)  /* f32 280.0 */

/* PagedDrawArg fields (named in readability round 3). */
enum {
    PAGEDARG_LIST = 0x90,   /* u32 file browser list object (copy of the ctor list arg) */
    PAGEDARG_SCREEN = 0x8C,   /* u32 the TPagedInfoScreen itself (back pointer) */
    PAGEDARG_ROW_HEIGHT = 0xC,   /* s32 pixel height of one list row (frame is 5 rows) */
};

/* TPagedInfoScreen fields (named in readability round 3). */
enum {
    PIS_LAYER_8 = 0x54,   /* u32 layer object whose embedded element is cleared/flagged for drawing */
};

/** 802B7398 PSO3_TPagedInfoScreen_DrawEntryList (337 instructions). Draws the frame, up to 7 visible entry names and (for more than 5 entries) the scroll-bar track and thumb as two 2D quad strips. */
void port_TPagedInfoScreen_DrawEntryList(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], arg5 = ctx->gpr[5];
    u32 saved[9];
    f64 savedF[4], savedP[4];
    for (unsigned i = 0; i < 9; i++) saved[i] = ctx->gpr[23 + i];
    for (unsigned i = 0; i < 4; i++) { savedF[i] = ctx->fpr[28 + i]; savedP[i] = ctx->ps1[28 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x130);

    ctx->gpr[26] = arg5;
    ctx->gpr[24] = self;
    const u32 r30 = g_u32(ctx, arg5 + PAGEDARG_LIST);
    ctx->gpr[30] = r30;
    ctx->gpr[23] = idx;
    const u32 r29 = g_u32(ctx, arg5 + PAGEDARG_SCREEN);
    ctx->gpr[29] = r29;
    if (guest_call(ctx, PSO3_Object_Check4cIs4, r30) == 0) goto done;

    {
        /* copy a 3-word vector (0x80420B00; lis -0x7fbe; addi 0xb00) to sp+0x1c */
        const u32 v0 = g_u32(ctx, G_PAGED_INFO_ANCHOR_VEC3), v1 = g_u32(ctx, 0x80420B04u), v2 = g_u32(ctx, 0x80420B08u);
        g_w32(ctx, sp + 0x1C, v0);
        g_w32(ctx, sp + 0x20, v1);
        g_w32(ctx, sp + 0x24, v2);
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + 0x1C, sp + 0x10);
    }

    const double bias = read_f64(ctx, G_BIAS_80420BC0); /* lis -0x7fbe; lfd 0xbc0 */
    float f30, f31;
    {
        const u32 m = g_u32(ctx, arg5 + PAGEDARG_ROW_HEIGHT) * 5u;
        g_w32(ctx, sp + 0xA8, 0x43300000u);
        const u32 base = g_u32(ctx, self + 4);
        ctx->fpr[1] = bias;
        g_w32(ctx, sp + 0xAC, m ^ 0x80000000u);
        const u32 ent = base + idx * 0x3Cu;
        f30 = (float)(read_f64(ctx, sp + 0xA8) - bias);
        f31 = g_f32(ctx, ent + 8);
        set_fpr(ctx, 30, f30);
        set_fpr(ctx, 31, f31);
        const u32 frame = guest_call(ctx, PSO3_TutorialWindow_DrawFrame, ent, base);
        ctx->gpr[25] = frame;
        const float x = g_f32(ctx, sp + 0x10), y = g_f32(ctx, sp + 0x14);
        const float f4 = y + f30, f3 = x + f31;
        set_fpr(ctx, 2, y);
        set_fpr(ctx, 1, x);
        set_fpr(ctx, 4, f4);
        set_fpr(ctx, 3, f3);
        guest_call(ctx, PSO3_Obj_SetVec3C, frame);
        set_fpr(ctx, 1, g_f32(ctx, PAGED_F32_0_8));
        set_fpr(ctx, 2, g_f32(ctx, PAGED_F32_1000));
        guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, frame, 1, 0);
    }

    {
        /* copy 2 words (0x80420B0C) to sp+8, then overwrite them with the floats at sp+0x10/0x14 */
        const u32 w0 = g_u32(ctx, G_PAGED_INFO_SCREEN_XY_TEMPLATE), w1 = g_u32(ctx, 0x80420B10u);
        const float x = g_f32(ctx, sp + 0x10), y = g_f32(ctx, sp + 0x14);
        set_fpr(ctx, 1, x);
        set_fpr(ctx, 0, y);
        g_w32(ctx, sp + 8, w0);
        g_w32(ctx, sp + 0xC, w1);
        write_f32(ctx, sp + 8, x);
        write_f32(ctx, sp + 0xC, y);
    }
    ctx->gpr[28] = g_u32(ctx, arg5 + 4);
    const u32 count = guest_call(ctx, PSO3_TFileBrowserList_GetEntryCount, r30);
    ctx->gpr[31] = count;
    const u32 r27 = g_u32(ctx, arg5 + PAGEDARG_ROW_HEIGHT);
    ctx->gpr[27] = r27;
    s32 cur = (s32)ctx->gpr[28] - 1;
    ctx->gpr[28] = (u32)cur;
    {
        g_w32(ctx, sp + 0xB0, 0x43300000u);
        g_w32(ctx, sp + 0xB4, r27 ^ 0x80000000u);
        float f2 = g_f32(ctx, sp + 0xC);
        float f0 = (float)(read_f64(ctx, sp + 0xB0) - bias);
        f2 = f2 - f0;
        write_f32(ctx, sp + 0xC, f2);
        if (g_u32(ctx, arg5 + 0x14) != 0 && g_u32(ctx, arg5 + 0x18) != 0) {
            u32 sign = 1;
            const u32 amount = g_u32(ctx, arg5 + 0x24);
            if (g_u32(ctx, arg5 + 0x1C) != 0) sign = 0xFFFFFFFFu;
            const u32 prod = amount * sign;
            g_w32(ctx, sp + 0xB0, 0x43300000u);
            g_w32(ctx, sp + 0xB4, prod ^ 0x80000000u);
            f0 = (float)(read_f64(ctx, sp + 0xB0) - bias);
            f0 = f2 + f0;
            write_f32(ctx, sp + 0xC, f0);
        }
    }

    guest_call(ctx, PSO3_Object_Clear4Bits678, g_u32(ctx, r29 + PIS_LAYER_8) + LAYOUT_ELEM_OFFSET);
    const u32 r25 = r27 ^ 0x80000000u;
    ctx->gpr[25] = r25;
    ctx->fpr[31] = bias;
    ctx->gpr[27] = 0x43300000u;
    u32 row = 0;
    ctx->gpr[23] = row;
    do {
        if (cur >= 0 && cur < (s32)count) {
            ctx->gpr[28] = (u32)cur;
            const u32 name = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk5, r30, (u32)cur);
            ctx->gpr[24] = name;
            const u32 kind = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk10, r30, (u32)cur);
            if ((s32)kind > 0) guest_call(ctx, PSO3_HasCard_ByKind, kind, 1);
            u32 color;
            if (guest_call(ctx, PSO3_TFileBrowserList_IsEntryDisabled, r30, (u32)cur) != 0) {
                color = 0xFF555555u; /* lis -0xab; addi 0x5555 */
            } else if (guest_call(ctx, PSO3_CardList_GetEntry88_Thunk4, r30, (u32)cur) != 0) {
                color = 0xFF8888FFu; /* lis -0x77; addi -0x7701 */
            } else {
                color = 0xFFFFFFFFu;
            }
            if (name != 0) {
                set_fpr(ctx, 1, g_f32(ctx, PAGED_F32_1000));
                set_fpr(ctx, 2, g_f32(ctx, PAGED_F32_0));
                guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + 8, name, color, 0);
            }
        }
        g_w32(ctx, sp + 0xB4, r25);
        row++;
        ctx->gpr[23] = row;
        const float f1 = g_f32(ctx, sp + 0xC);
        g_w32(ctx, sp + 0xB0, 0x43300000u);
        cur++;
        ctx->gpr[28] = (u32)cur;
        float f0 = (float)(read_f64(ctx, sp + 0xB0) - bias);
        f0 = f1 + f0;
        write_f32(ctx, sp + 0xC, f0);
        set_fpr(ctx, 1, f1);
        set_fpr(ctx, 0, f0);
    } while ((s32)row < 7);

    guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, r29 + PIS_LAYER_8) + LAYOUT_ELEM_OFFSET);
    if ((s32)guest_call(ctx, PSO3_TFileBrowserList_GetEntryCount, r30) <= 5) goto done;

    if (g_s8(ctx, PAGED_BAR_Y_INIT) == 0) {
        const float v = g_f32(ctx, PAGED_BAR_Y_VALUE);
        set_fpr(ctx, 0, v);
        g_w8(ctx, PAGED_BAR_Y_INIT, 1);
        write_f32(ctx, PAGED_BAR_Y, v);
    }
    if (g_s8(ctx, PAGED_BAR_X_INIT) == 0) {
        const float v = g_f32(ctx, PAGED_BAR_X_VALUE);
        set_fpr(ctx, 0, v);
        g_w8(ctx, PAGED_BAR_X_INIT, 1);
        write_f32(ctx, PAGED_BAR_X, v);
    }
    if (g_s8(ctx, PAGED_BAR_W_INIT) == 0) {
        const float v = g_f32(ctx, PAGED_F32_5);
        set_fpr(ctx, 0, v);
        g_w8(ctx, PAGED_BAR_W_INIT, 1);
        write_f32(ctx, PAGED_BAR_W, v);
    }
    if (g_s8(ctx, PAGED_BAR_H_INIT) == 0) {
        const float v = g_f32(ctx, PAGED_BAR_H_VALUE);
        set_fpr(ctx, 0, v);
        g_w8(ctx, PAGED_BAR_H_INIT, 1);
        write_f32(ctx, PAGED_BAR_H, v);
    }

    {
        /* scroll-bar track: 16 words from 0x80420B14 (lis -0x7fbe; addi 0xb14) to sp+0x68, then the quad values */
        float one = g_f32(ctx, PAGED_F32_0_25);
        set_fpr(ctx, 31, one);
        for (unsigned i = 0; i < 16; i++) g_w32(ctx, sp + 0x68 + 4 * i, g_u32(ctx, G_PAGED_INFO_BAR_TRACK_QUAD + 4 * i));
        const float f2 = g_f32(ctx, PAGED_BAR_X);
        const u32 col = 0x66111111u; /* lis 0x6611; addi 0x1111 */
        const float f3 = g_f32(ctx, PAGED_BAR_Y);
        float f0 = g_f32(ctx, PAGED_BAR_H);
        const float f1 = g_f32(ctx, PAGED_F32_0_25);
        const float f4 = f3 + f0;
        f0 = g_f32(ctx, PAGED_BAR_W);
        write_f32(ctx, sp + 0x68, f2);
        f0 = f2 + f0;
        write_f32(ctx, sp + 0x6C, f3);
        write_f32(ctx, sp + 0x70, f1);
        g_w32(ctx, sp + 0x74, col);
        write_f32(ctx, sp + 0x78, f2);
        write_f32(ctx, sp + 0x7C, f4);
        write_f32(ctx, sp + 0x80, f1);
        g_w32(ctx, sp + 0x84, col);
        write_f32(ctx, sp + 0x88, f0);
        write_f32(ctx, sp + 0x8C, f3);
        write_f32(ctx, sp + 0x90, f1);
        g_w32(ctx, sp + 0x94, col);
        write_f32(ctx, sp + 0x98, f0);
        write_f32(ctx, sp + 0x9C, f4);
        write_f32(ctx, sp + 0xA0, f1);
        g_w32(ctx, sp + 0xA4, col);
        set_fpr(ctx, 0, f0); set_fpr(ctx, 1, f1); set_fpr(ctx, 2, f2); set_fpr(ctx, 3, f3); set_fpr(ctx, 4, f4);
        ctx->gpr[0] = col;
        guest_call(ctx, 0x80391F78u, 1);
        guest_call(ctx, 0x80391E34u, sp + 0x68, 4);
        guest_call(ctx, 0x80391E14u);
    }

    {
        /* scroll-bar thumb */
        float f31v = g_f32(ctx, PAGED_F32_0_25);
        f31v = f31v - g_f32(ctx, PAGED_F32_0_01);
        set_fpr(ctx, 31, f31v);
        set_fpr(ctx, 0, g_f32(ctx, PAGED_F32_0_01));
        u32 n = guest_call(ctx, PSO3_TFileBrowserList_GetEntryCount, r30);
        g_w32(ctx, sp + 0xB4, n ^ 0x80000000u);
        const u32 rows = g_u32(ctx, arg5 + 4);
        g_w32(ctx, sp + 0xB0, 0x43300000u);
        const double f3d = read_f64(ctx, G_BIAS_80420BC0);
        double fb = read_f64(ctx, sp + 0xB0);
        float f1 = g_f32(ctx, PAGED_BAR_H);
        float f2 = (float)(fb - f3d);
        g_w32(ctx, sp + 0xAC, rows ^ 0x80000000u);
        float f0 = g_f32(ctx, PAGED_BAR_Y);
        g_w32(ctx, sp + 0xA8, 0x43300000u);
        f2 = (float)(f1 / f2);
        const float f29 = g_f32(ctx, PAGED_BAR_X);
        f1 = (float)(read_f64(ctx, sp + 0xA8) - f3d);
        const float f28 = g_f32(ctx, PAGED_BAR_W);
        set_fpr(ctx, 29, f29);
        set_fpr(ctx, 28, f28);
        set_fpr(ctx, 1, f1);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 0, f0);
        fmadds_to_fpr(ctx, 30, 1, 2, 0);
        f30 = (float)ctx->fpr[30];

        n = guest_call(ctx, PSO3_TFileBrowserList_GetEntryCount, r30);
        g_w32(ctx, sp + 0xBC, n ^ 0x80000000u);
        g_w32(ctx, sp + 0xB8, 0x43300000u);
        f2 = (float)(read_f64(ctx, sp + 0xB8) - bias);
        f1 = g_f32(ctx, PAGED_F32_5);
        f0 = g_f32(ctx, PAGED_BAR_H);
        f1 = (float)(f1 / f2);
        f0 = (float)(f0 * f1);
        for (unsigned i = 0; i < 16; i++) g_w32(ctx, sp + 0x28 + 4 * i, g_u32(ctx, G_PAGED_INFO_BAR_THUMB_QUAD + 4 * i));
        f1 = f30 + f0;
        f0 = f29 + f28;
        const u32 col = 0xFF888888u; /* lis -0x77; addi -0x7778 */
        write_f32(ctx, sp + 0x28, f29);
        write_f32(ctx, sp + 0x2C, f30);
        write_f32(ctx, sp + 0x30, f31v);
        g_w32(ctx, sp + 0x34, col);
        write_f32(ctx, sp + 0x38, f29);
        write_f32(ctx, sp + 0x3C, f1);
        write_f32(ctx, sp + 0x40, f31v);
        g_w32(ctx, sp + 0x44, col);
        write_f32(ctx, sp + 0x48, f0);
        write_f32(ctx, sp + 0x4C, f30);
        write_f32(ctx, sp + 0x50, f31v);
        g_w32(ctx, sp + 0x54, col);
        write_f32(ctx, sp + 0x58, f0);
        write_f32(ctx, sp + 0x5C, f1);
        write_f32(ctx, sp + 0x60, f31v);
        g_w32(ctx, sp + 0x64, col);
        set_fpr(ctx, 30, f30);
        set_fpr(ctx, 0, f0);
        set_fpr(ctx, 1, f1);
        ctx->gpr[0] = col;
        guest_call(ctx, 0x80391F78u, 0);
        guest_call(ctx, 0x80391E34u, sp + 0x28, 4);
        guest_call(ctx, 0x80391E14u);
    }

done:
    for (unsigned i = 0; i < 4; i++) { ctx->fpr[28 + i] = savedF[i]; ctx->ps1[28 + i] = savedP[i]; }
    for (unsigned i = 0; i < 9; i++) ctx->gpr[23 + i] = saved[i];
    port_frame_leave(ctx, 0x130);
}

/** 802B7AE8 PSO3_TPagedInfoScreen_DrawTextAndGrid (17 instructions). Calls DrawWrappedText then DrawMapPreviewGrid with the same three arguments. */
void port_TPagedInfoScreen_DrawTextAndGrid(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a3;
    ctx->gpr[30] = a4;
    ctx->gpr[31] = a5;
    guest_call(ctx, PSO3_TutorialWindow_DrawWrappedText, a3, a4, a5);
    guest_call(ctx, PSO3_TPagedInfoScreen_DrawMapPreviewGrid, a3, a4, a5);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802B823C PSO3_TPagedInfoScreen_UpdateSelectionPreview (462 instructions). Per-frame update of the selection preview: eases the cursor position toward the
 *  selected entry, rebuilds the preview layers when the selection changes, and picks the arrow layer from the cursor position.
 *  Steps: (1) read the entry position of the current selection, (2) on a selection change start a 20 frame ease and clear the old layers,
 *  (3) when the ease ends create the three preview layers, afterwards swap layers B and C to their second kind once they finish,
 *  (4) move the two cursor objects to the eased position, (5) pick the arrow layer kind from where the cursor is on screen. */
void port_TPagedInfoScreen_UpdateSelectionPreview(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    const u32 prev = g_u32(ctx, self + PAGED_PREV_SEL);
    ctx->gpr[30] = prev;
    ctx->gpr[29] = guest_call(ctx, PSO3_Object_Get2c, g_u32(ctx, self + PAGED_LIST));
    const u32 cur = ctx->gpr[29];
    guest_call(ctx, PSO3_CardList_GetEntry88_Thunk3, g_u32(ctx, self + PAGED_LIST), sp + PAGED_STK_POS_X, sp + PAGED_STK_POS_Y, 0xFFFFFFFFu);
    const u32 isFile = guest_call(ctx, PSO3_TFileBrowserList_IsEntryFile, g_u32(ctx, self + PAGED_LIST), 0xFFFFFFFFu);
    ctx->gpr[30] = isFile;

    if (prev != cur) {
        set_fpr(ctx, 1, g_f32(ctx, sp + PAGED_STK_POS_X));
        set_fpr(ctx, 0, g_f32(ctx, PAGED_F32_0));
        /* fcmpo f1, f0; cror eq,gt,eq; bne: continue when f1 >= f0 (not for NaN) */
        if ((ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) && isFile != 0) {
            ctx->gpr[3] = g_u32(ctx, self + PAGED_EASE_COUNTER);
            set_fpr(ctx, 3, g_f32(ctx, EASE_ONE));
            if ((s32)ctx->gpr[3] > 0)
                set_fpr(ctx, 3, a91_g1_ease(ctx, sp, ctx->gpr[3], 0x10, 0x18, 0x20, 0x28));
            set_fpr(ctx, 1, g_f32(ctx, self + PAGED_CUR_X));
            set_fpr(ctx, 0, g_f32(ctx, self + PAGED_TARGET_X));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
            fmadds_to_fpr(ctx, 1, 3, 0, 1);
            write_f32(ctx, sp + PAGED_STK_POS_X, ctx->fpr[1]);
            set_fpr(ctx, 2, g_f32(ctx, self + PAGED_CUR_Y));
            set_fpr(ctx, 0, g_f32(ctx, self + PAGED_TARGET_Y));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[2]));
            fmadds_to_fpr(ctx, 0, 3, 0, 2);
            write_f32(ctx, sp + PAGED_STK_POS_Y, ctx->fpr[0]);
            write_f32(ctx, self + PAGED_CUR_X, ctx->fpr[1]);
            set_fpr(ctx, 0, g_f32(ctx, sp + PAGED_STK_POS_Y));
            write_f32(ctx, self + PAGED_CUR_Y, ctx->fpr[0]);
            guest_call(ctx, PSO3_CardList_GetEntry88_Thunk3, g_u32(ctx, self + PAGED_LIST), sp + PAGED_STK_POS_X, sp + PAGED_STK_POS_Y, 0xFFFFFFFFu);
            set_fpr(ctx, 3, g_f32(ctx, sp + PAGED_STK_POS_X));
            set_fpr(ctx, 2, g_f32(ctx, PAGED_ARROW_X_REF));
            set_fpr(ctx, 1, g_f32(ctx, sp + PAGED_STK_POS_Y));
            set_fpr(ctx, 0, g_f32(ctx, PAGED_ARROW_Y_REF));
            set_fpr(ctx, 2, (float)(ctx->fpr[3] - ctx->fpr[2]));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
            set_fpr(ctx, 2, -ctx->fpr[2]);
            set_fpr(ctx, 1, -ctx->fpr[0]);
            set_fpr(ctx, 0, (float)ctx->fpr[2]);
            write_f32(ctx, sp + PAGED_STK_POS_X, ctx->fpr[2]);
            write_f32(ctx, sp + PAGED_STK_POS_Y, ctx->fpr[1]);
            write_f32(ctx, self + PAGED_TARGET_X, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + PAGED_STK_POS_Y));
            write_f32(ctx, self + PAGED_TARGET_Y, ctx->fpr[0]);
            g_w32(ctx, self + PAGED_PREV_SEL, cur);
            g_w32(ctx, self + PAGED_EASE_COUNTER, 0x14);
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + PAGED_LAYOUT) + LAYOUT_ELEM_OFFSET, 0x23);
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + PAGED_LAYOUT) + LAYOUT_ELEM_OFFSET, 0x25);
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + PAGED_LAYOUT) + LAYOUT_ELEM_OFFSET, 0x4F);
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + PAGED_LAYOUT) + LAYOUT_ELEM_OFFSET, 0x4D);
            a91_g1_drop(ctx, self + PAGED_LAYER_A);
            a91_g1_drop(ctx, self + PAGED_LAYER_B);
            a91_g1_drop(ctx, self + PAGED_LAYER_C);
        }
    }

    ctx->gpr[3] = g_u32(ctx, self + PAGED_EASE_COUNTER);
    if ((s32)ctx->gpr[3] > 0) {
        g_w32(ctx, self + PAGED_EASE_COUNTER, ctx->gpr[3] - 1);
        if (g_u32(ctx, self + PAGED_EASE_COUNTER) == 0 && isFile != 0) {
            a91_g1_drop(ctx, self + PAGED_LAYER_A);
            a91_g1_drop(ctx, self + PAGED_LAYER_B);
            a91_g1_drop(ctx, self + PAGED_LAYER_C);
            g_w32(ctx, self + PAGED_LAYER_A, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PAGED_AE_HOST), 0x146, 1));
            g_w32(ctx, self + PAGED_LAYER_B, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PAGED_AE_HOST), 0x14C, 0x10));
            g_w32(ctx, self + PAGED_LAYER_C, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PAGED_AE_HOST), 0x150, 0x10));
            guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + PAGED_LAYER_A) + LAYOUT_ELEM_OFFSET);
            guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + PAGED_LAYER_B) + LAYOUT_ELEM_OFFSET);
            guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + PAGED_LAYER_C) + LAYOUT_ELEM_OFFSET);
            a91_g1_bind(ctx, self, PAGED_LAYOUT, 0x23, PAGED_LAYER_A);
            a91_g1_bind(ctx, self, PAGED_LAYOUT, 0x25, PAGED_LAYER_B);
            a91_g1_bind(ctx, self, PAGED_LAYOUT, 0x4F, PAGED_LAYER_C);
            guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, g_u32(ctx, self + PAGED_LAYOUT) + LAYOUT_ELEM_OFFSET, 0x4D, PSO3_TPagedInfoScreen_DrawCursorLabel /* lis -0x7fd5; addi 0x7d00 */, self + PAGED_LABEL_ARG);
            g_w32(ctx, self + PAGED_FLAG_B_DONE, 0);
            g_w32(ctx, self + PAGED_FLAG_C_DONE, 0);
        }
    } else {
        if (g_u32(ctx, self + PAGED_FLAG_B_DONE) == 0) {
            const u32 obj = g_u32(ctx, self + PAGED_LAYER_B);
            ctx->gpr[3] = obj;
            if (obj && guest_call(ctx, PSO3_CardObjFlags_Test80, obj + LAYOUT_ELEM_OFFSET) != 0 && isFile != 0) {
                a91_g1_drop(ctx, self + PAGED_LAYER_B);
                g_w32(ctx, self + PAGED_LAYER_B, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PAGED_AE_HOST), 0x14A, 1));
                guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + PAGED_LAYER_B) + LAYOUT_ELEM_OFFSET);
                a91_g1_bind(ctx, self, PAGED_LAYOUT, 0x25, PAGED_LAYER_B);
                g_w32(ctx, self + PAGED_FLAG_B_DONE, 1);
            }
        }
        if (g_u32(ctx, self + PAGED_FLAG_C_DONE) == 0) {
            const u32 obj = g_u32(ctx, self + PAGED_LAYER_C);
            ctx->gpr[3] = obj;
            if (obj && guest_call(ctx, PSO3_CardObjFlags_Test80, obj + LAYOUT_ELEM_OFFSET) != 0) {
                a91_g1_drop(ctx, self + PAGED_LAYER_C);
                g_w32(ctx, self + PAGED_LAYER_C, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PAGED_AE_HOST), 0x14E, 1));
                guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + PAGED_LAYER_C) + LAYOUT_ELEM_OFFSET);
                a91_g1_bind(ctx, self, PAGED_LAYOUT, 0x4F, PAGED_LAYER_C);
                g_w32(ctx, self + PAGED_FLAG_C_DONE, 1);
            }
        }
    }

    /* 86cc: position the two cursor objects */
    ctx->gpr[3] = g_u32(ctx, self + PAGED_EASE_COUNTER);
    set_fpr(ctx, 3, g_f32(ctx, EASE_ONE));
    if ((s32)ctx->gpr[3] > 0)
        set_fpr(ctx, 3, a91_g1_ease(ctx, sp, ctx->gpr[3], 0x28, 0x20, 0x18, 0x10));
    set_fpr(ctx, 1, g_f32(ctx, self + PAGED_CUR_X));
    set_fpr(ctx, 0, g_f32(ctx, self + PAGED_TARGET_X));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    fmadds_to_fpr(ctx, 1, 3, 0, 1);
    write_f32(ctx, sp + PAGED_STK_POS_X, ctx->fpr[1]);
    set_fpr(ctx, 2, g_f32(ctx, self + PAGED_CUR_Y));
    set_fpr(ctx, 0, g_f32(ctx, self + PAGED_TARGET_Y));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[2]));
    fmadds_to_fpr(ctx, 2, 3, 0, 2);
    write_f32(ctx, sp + PAGED_STK_POS_Y, ctx->fpr[2]);
    guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, g_u32(ctx, self + PAGED_CURSOR_OBJ_A) + LAYOUT_ELEM_OFFSET);
    ctx->gpr[3] = g_u32(ctx, self + PAGED_CURSOR_OBJ_B);
    set_fpr(ctx, 1, g_f32(ctx, sp + PAGED_STK_POS_X));
    set_fpr(ctx, 2, g_f32(ctx, sp + PAGED_STK_POS_Y));
    guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, ctx->gpr[3] + 0x1C);

    /* choose the arrow state in r29 (3 = leave as is) */
    set_fpr(ctx, 1, g_f32(ctx, PAGED_ARROW_X_REF));
    u32 state = 3;
    ctx->gpr[29] = state;
    set_fpr(ctx, 0, g_f32(ctx, sp + PAGED_STK_POS_X));
    set_fpr(ctx, 3, g_f32(ctx, PAGED_ARROW_Y_REF));
    set_fpr(ctx, 2, g_f32(ctx, sp + PAGED_STK_POS_Y));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
    set_fpr(ctx, 0, g_f32(ctx, PAGED_ARROW_X_LOW));
    set_fpr(ctx, 2, (float)(ctx->fpr[3] - ctx->fpr[2]));
    bool second = false;
    if (!(ctx->fpr[1] < ctx->fpr[0])) {              /* fcmpo f1,f0; bge -> 8840 */
        second = true;
    } else {
        set_fpr(ctx, 0, g_f32(ctx, PAGED_ARROW_Y_HIGH));
        if (!(ctx->fpr[2] > ctx->fpr[0])) second = true;   /* fcmpo f2,f0; ble -> 8840 */
    }
    if (!second) {
        ctx->gpr[3] = g_u32(ctx, self + PAGED_ARROW_LAYER);
        if (ctx->gpr[3] == 0) {
            state = 0;
        } else {
            if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + PAGED_ARROW_LAYER) + LAYOUT_ELEM_OFFSET) != 0 &&
                guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, g_u32(ctx, self + PAGED_ARROW_LAYER) + LAYOUT_ELEM_OFFSET) == 0xD0) {
                state = 1;
            } else if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + PAGED_ARROW_LAYER) + LAYOUT_ELEM_OFFSET) != 0 &&
                       guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, g_u32(ctx, self + PAGED_ARROW_LAYER) + LAYOUT_ELEM_OFFSET) == 0xBF) {
                state = 0;
            }
        }
    } else {
        ctx->gpr[3] = g_u32(ctx, self + PAGED_ARROW_LAYER);
        if (ctx->gpr[3] != 0) {
            if (guest_call(ctx, PSO3_TCAeFrm_Get8_8024ED20, ctx->gpr[3] + 0x1C) != 0xBF) {
                state = 2;
            } else if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + PAGED_ARROW_LAYER) + LAYOUT_ELEM_OFFSET) != 0) {
                state = 4;
            }
        }
    }
    ctx->gpr[29] = state;

    if (state == 4) {
        a91_g1_drop(ctx, self + PAGED_ARROW_LAYER);
        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + PAGED_CURSOR_OBJ_B) + LAYOUT_ELEM_OFFSET, 0x10D);
    } else if (state != 3) {
        u32 kind = 0xD0, flag = 1;
        if (state == 1) { kind = 0xC1; flag = 1; }
        else if (state == 0) { kind = 0xD0; flag = 0x10; }
        else if (state == 2) { kind = 0xBF; flag = 0x10; }
        ctx->gpr[30] = kind; ctx->gpr[28] = flag;
        a91_g1_drop(ctx, self + PAGED_ARROW_LAYER);
        g_w32(ctx, self + PAGED_ARROW_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PAGED_AE_HOST), kind, flag));
        guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + PAGED_ARROW_LAYER) + LAYOUT_ELEM_OFFSET);
        a91_g1_bind(ctx, self, PAGED_CURSOR_OBJ_B, 0x10D, PAGED_ARROW_LAYER);
    }

    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 802B93BC PSO3_TPagedInfoScreen_Page_Detail_Thunk (9 instructions). Calls Page_Detail(this, 0). */
void port_TPagedInfoScreen_Page_Detail_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = 0;
    guest_call(ctx, PSO3_TPagedInfoScreen_Page_Detail, self, 0);
    port_frame_leave(ctx, 0x10);
}

/** 802B94A8 PSO3_TPagedInfoScreen_Page_Intro_Thunk (9 instructions). Runs Page_Intro with argument 0. */
void port_TPagedInfoScreen_Page_Intro_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TPagedInfoScreen_Page_Intro, self, 0);
    port_frame_leave(ctx, 0x10);
}

/** 802B96CC PSO3_TPagedInfoScreen_Update (29 instructions). Runs the intro page (state 1, back to state 0 when done) or the detail page (state 2), then increments the frame counter at +0x58. */
void port_TPagedInfoScreen_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 state = g_s32(ctx, self + PAGED_PAGE_STATE);
    if (state == 2) {
        guest_call(ctx, PSO3_TPagedInfoScreen_Page_Detail, self, 1);
    } else if (state < 2 && state >= 1) {
        if (guest_call(ctx, PSO3_TPagedInfoScreen_Page_Intro, self, 1) != 0) g_w32(ctx, self + PAGED_PAGE_STATE, 0);
    }
    const u32 counter = g_u32(ctx, self + PAGED_FRAME_COUNTER);
    ctx->gpr[3] = counter;
    ctx->gpr[0] = counter + 1;
    g_w32(ctx, self + PAGED_FRAME_COUNTER, counter + 1);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802B979C PSO3_TPagedInfoScreen_Dtor (37 instructions). Resets the vtable and fields, releases the model, runs the base destructor and frees the object when the delete flag (r4) is positive; returns self. */
void port_TPagedInfoScreen_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + PAGED_VTABLE, G_PAGED_VTABLE_804807C0 /* lis -0x7fb8; addi 0x7c0 */);
        g_w32(ctx, self + PAGED_AE_HOST, 0);
        g_w32(ctx, self + PAGED_FIELD_68, 0);
        for (u32 i = 0; i < 0x0F; i++) g_w32(ctx, self + 0x1C + i * 4, 0);
        g_w32(ctx, self + PAGED_LIST, 0);
        guest_call(ctx, PSO3_TPagedInfoScreen_ReleaseModel, self);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum { LISTOWNER_LIST = 0x88 };   /* embedded list head */

/** 802BB2CC PSO3_List_GetLastAt88 (9 instructions). PSO3_List_GetLast28 on the list head at self+0x88. */
void port_List_GetLastAt88(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_List_GetLast28, self + LISTOWNER_LIST);
    port_frame_leave(ctx, 0x10);
}

enum { WIDGET_VTABLE = 8 };                 /* TUIWidget: vtable pointer */
#define TEXTDRAWBUFFER_VTABLE G_TEXTDRAWBUFFER_VTABLE   /* TTextDrawBuffer's own vtable */

/** 802F5AAC PSO3_TTextDrawBuffer_Dtor (24 instructions). Resets the vtable, frees the buffers, runs the widget base destructor and frees the object when the delete flag (r4) is positive; returns self. */
void port_TTextDrawBuffer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    /* destroy: reset the vtable, free the buffers, run the base destructor, free the object if asked */
    if (self != 0) {
        g_w32(ctx, self + WIDGET_VTABLE, TEXTDRAWBUFFER_VTABLE);
        guest_call(ctx, PSO3_TTextDrawBuffer_FreeBuffers, self);
        guest_call(ctx, PSO3_TUIWidgetBase2_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* ---- helpers for PSO3_TCCAeEffLoading_UpdateParticles ---- */

/* fctiwz fd, value: writes the converted bits into FPR d (like the recompiler) */

enum { MENULAYOUT_CUR_ENTRY = 0x7C };   /* s16 index of the current entry */

/** 802F6F70 PSO3_TWindowMenuStringLayout_GetCurrentEntry (9 instructions). Returns TWindowBase_GetEntry(this, signed half at this+0x7C). */
void port_TWindowMenuStringLayout_GetCurrentEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 idx = (u32)(s32)g_s16(ctx, self + MENULAYOUT_CUR_ENTRY);
    ctx->gpr[4] = idx;
    guest_call(ctx, PSO3_TWindowBase_GetEntry, self, idx);
    port_frame_leave(ctx, 0x10);
}

enum { MENULAYOUT_SCROLL_ARG = 0x6C, MENULAYOUT_FLAGS = 0x74, MENULAYOUT_CHILD = 0x84, MENULAYOUT_SCROLLBAR = 0x88 };
#define MENULAYOUT_FLAG_NO_CURSOR 0x80   /* in MENULAYOUT_FLAGS: skip drawing the cursor */

/** 802F77BC PSO3_TWindowMenuStringLayout_Render (37 instructions). Builds the draw params, dispatches/updates the window parts, draws the cursor (unless flag 0x80 in the half at +0x74), and the optional child objects at +0x84 / +0x88. */
void port_TWindowMenuStringLayout_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 params = guest_call(ctx, PSO3_TWindow_BuildDrawParamsScrolled, self);
    ctx->gpr[31] = params;
    /* dispatch, update the window parts, then the cursor and the optional children */
    guest_call(ctx, PSO3_TWindow_DispatchByFlag80000, self, params);
    guest_call(ctx, PSO3_WinParts_UpdateAll, self, self + PAGED_CURSOR_OBJ_A, params);
    if (!(g_u16(ctx, self + MENULAYOUT_FLAGS) & MENULAYOUT_FLAG_NO_CURSOR))
        guest_call(ctx, PSO3_TWindowMenuStringLayout_DrawCursor, self, params);
    const u32 obj84 = g_u32(ctx, self + MENULAYOUT_CHILD);
    ctx->gpr[3] = obj84;
    if (obj84) guest_call(ctx, PSO3_Thunk_80182978, obj84, params);
    const u32 obj88 = g_u32(ctx, self + MENULAYOUT_SCROLLBAR);
    ctx->gpr[3] = obj88;
    if (obj88) guest_call(ctx, PSO3_TWindowMenu_DrawScrollbarIfNeeded, obj88, params, self + MENULAYOUT_SCROLL_ARG);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { SEAT_OFFSET_X = 0x34, SEAT_OFFSET_Y = 0x36, SEAT_BLEND = 0x44 };   /* battle seat table: s16 offsets; f32 blend factor */
enum { EFFLOAD_CUR_G = 0x30, EFFLOAD_CUR_B = 0x34 };   /* current colour g/b (the red is at PAGED_LAYOUT) */
enum { EFFLOAD_QUADRANT = 0x5A };   /* 90 degrees: the angle picks a table row pair per quadrant */
#define EFFLOAD_ROWS G_EFFLOAD_ROWS              /* 4 rows of 16 bytes: the corner colours */
#define EFFLOAD_MIX G_EFFLOAD_MIX               /* f32[4] colour used when the offset is 0 and as blend weights */
#define EFFLOAD_DEG_PER_UNIT G_EFFLOAD_DEG_PER_UNIT      /* f64 0.0054931640625 = 360 / 65536 */
#define EFFLOAD_F64_0 G_EFFLOAD_F64_0             /* f64 0.0 */
#define EFFLOAD_F64_360 G_EFFLOAD_F64_360           /* f64 360.0 */
#define EFFLOAD_F32_90 (GUEST_R2 - 0x2F84)    /* f32 90.0 */
#define EFFLOAD_F32_1 (GUEST_R2 - 0x2F80)     /* f32 1.0 */
#define EFFLOAD_EASE (GUEST_R2 - 0x2F7C)      /* f32 0.03: easing rate toward the target colour */

/* TCCAeEffLoading fields (named in readability round 3). */
enum {
    EFFLOAD_ROW_B = 0xC,   /* f32 blue of a corner colour row (+4 red, +8 green) */
    EFFLOAD_MIX_B = 0xC,   /* f32 blue of the rest colour / blend weight (+4 r, +8 g) */
};

/** 802FACD8 PSO3_TCCAeEffLoading_UpdateParticles (289 instructions). Turns the 2D offset (two s16 at 0x804A2AFC) into an angle in degrees (atan2, wrapped to a quadrant index and a fraction), blends two 16-byte table rows (0x804865F8) with the colour factors into the target RGBA at self + PAGED_LAYER_B, then eases the current colour at self + PAGED_LAYOUT toward it. */
void port_TCCAeEffLoading_UpdateParticles(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    const u32 table = G_BATTLE_SEAT_TABLE /* lis -0x7fb6; addi 0x2ac8 */;
    /* the 2D offset of the seat table is turned into an angle (degrees) */
    ctx->gpr[29] = self;
    ctx->gpr[31] = (u32)g_s16(ctx, table + SEAT_OFFSET_X);
    ctx->gpr[30] = (u32)g_s16(ctx, table + SEAT_OFFSET_Y);
    const u32 x = ctx->gpr[31], y = ctx->gpr[30];
    if ((s16)x == 0 && (s16)y == 0) {
        guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, self + PAGED_LAYER_A, EFFLOAD_MIX);
    } else {
        const double k2 = read_f64(ctx, EFFLOAD_DEG_PER_UNIT), k3 = read_f64(ctx, EFFLOAD_F64_0), k4 = read_f64(ctx, EFFLOAD_F64_360);
        /* atan2 of the offset, wrapped into 0..360 (the repeated calls mirror the original's recomputation) */
        double conv, d;
        a91_g3_atan(ctx, sp, 0x28, 0x30, x, y);
        conv = a91_g3_post(ctx, sp, 0x40, 0x38);
        double a = k2 * conv;
        if (a < k3) {
            a91_g3_atan(ctx, sp, 0x40, 0x38, x, y);
            conv = a91_g3_post(ctx, sp, 0x28, 0x30);
            d = k4;
            { double v; if (ppc_fma(ctx, k2, conv, k4, false, false, false, &v)) d = v; }
        } else {
            a91_g3_atan(ctx, sp, 0x40, 0x38, x, y);
            conv = a91_g3_post(ctx, sp, 0x28, 0x30);
            a = k2 * conv;
            if (a > k4 || a == k4) {
                a91_g3_atan(ctx, sp, 0x48, 0x50, x, y);
                conv = a91_g3_post(ctx, sp, 0x60, 0x58);
                d = k4;
                { double v; if (ppc_fma(ctx, k2, conv, k4, false, true, false, &v)) d = v; }
            } else {
                a91_g3_atan(ctx, sp, 0x68, 0x70, x, y);
                conv = a91_g3_post(ctx, sp, 0x80, 0x78);
                d = k2 * conv;
            }
        }
        ctx->fpr[0] = d;
        a91_g3_ctiw(ctx, 0, d);
        a91_g3_std(ctx, sp + 0x80, ctx->fpr[0]);
        /* quadrant index q and the next quadrant idx; the remainder is the blend fraction */
        const u32 angle = g_u32(ctx, sp + 0x84);
        const s32 q = port_div((s32)angle, EFFLOAD_QUADRANT);
        s32 idx;
        if ((s32)((u32)q + 1) < 0) idx = q + 5;
        else {
            idx = q + 1;
            if (idx >= 4) idx = q - 3;
        }
        g_w32(ctx, sp + 0x78, 0x43300000u);
        const u32 rem = angle - (u32)q * EFFLOAD_QUADRANT;
        g_w32(ctx, sp + 0x7C, rem ^ 0x80000000u);
        const float f1c = g_f32(ctx, EFFLOAD_F32_90);
        const float f0c = g_f32(ctx, EFFLOAD_F32_1);
        set_fpr(ctx, 11, g_f32(ctx, table + SEAT_BLEND));
        set_fpr(ctx, 2, (float)(read_f64(ctx, sp + 0x78) - read_f64(ctx, G_F64_MAGIC_SIGNED_C850)));
        set_fpr(ctx, 8, (float)(f0c - ctx->fpr[11]));
        set_fpr(ctx, 9, (float)(ctx->fpr[2] / f1c));
        set_fpr(ctx, 10, (float)(f0c - ctx->fpr[9]));
        /* blend two corner rows by the fraction and by the seat blend factor into the target RGBA */
        const u32 rowBase = EFFLOAD_ROWS;
        const u32 r5 = rowBase + ((u32)idx << 4);
        const u32 r6 = rowBase + ((u32)q << 4);
        const u32 mix = EFFLOAD_MIX;
        g_w32(ctx, sp + 0x0C, g_u32(ctx, r5 + 4));
        g_w32(ctx, sp + 0x10, g_u32(ctx, r5 + 8));
        g_w32(ctx, sp + 0x1C, g_u32(ctx, r6 + 4));
        g_w32(ctx, sp + 0x14, g_u32(ctx, r5 + EFFLOAD_ROW_B));
        g_w32(ctx, sp + 0x20, g_u32(ctx, r6 + 8));
        set_fpr(ctx, 1, g_f32(ctx, sp + 0x0C));
        set_fpr(ctx, 0, g_f32(ctx, sp + 0x10));
        g_w32(ctx, sp + 0x24, g_u32(ctx, r6 + EFFLOAD_ROW_B));
        set_fpr(ctx, 2, (float)(ctx->fpr[1] * ctx->fpr[10]));
        set_fpr(ctx, 3, g_f32(ctx, sp + 0x1C));
        set_fpr(ctx, 4, (float)(ctx->fpr[0] * ctx->fpr[10]));
        set_fpr(ctx, 1, g_f32(ctx, mix + 4));
        set_fpr(ctx, 0, g_f32(ctx, sp + 0x14));
        fmadds_to_fpr(ctx, 7, 3, 9, 2);
        set_fpr(ctx, 6, (float)(ctx->fpr[1] * ctx->fpr[8]));
        set_fpr(ctx, 5, g_f32(ctx, sp + 0x20));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[10]));
        set_fpr(ctx, 3, g_f32(ctx, mix + 8));
        set_fpr(ctx, 2, g_f32(ctx, sp + 0x24));
        fmadds_to_fpr(ctx, 6, 7, 11, 6);
        set_fpr(ctx, 0, g_f32(ctx, mix + EFFLOAD_MIX_B));
        fmadds_to_fpr(ctx, 4, 5, 9, 4);
        set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[8]));
        ctx->gpr[3] = g_u32(ctx, r6);
        ctx->gpr[0] = g_u32(ctx, r5);
        fmadds_to_fpr(ctx, 1, 2, 9, 1);
        write_f32(ctx, self + PAGED_LAYER_B, ctx->fpr[6]);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[8]));
        fmadds_to_fpr(ctx, 2, 4, 11, 3);
        g_w32(ctx, sp + 0x18, ctx->gpr[3]);
        fmadds_to_fpr(ctx, 0, 1, 11, 0);
        g_w32(ctx, sp + PAGED_STK_POS_Y, ctx->gpr[0]);
        write_f32(ctx, self + PAGED_LAYER_C, ctx->fpr[2]);
        write_f32(ctx, self + PAGED_ARROW_LAYER, ctx->fpr[0]);
    }
    /* ease the current colour toward the target */
    set_fpr(ctx, 0, g_f32(ctx, self + PAGED_LAYER_B));
    set_fpr(ctx, 1, g_f32(ctx, self + PAGED_LAYOUT));
    set_fpr(ctx, 2, g_f32(ctx, EFFLOAD_EASE));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    fmadds_to_fpr(ctx, 0, 2, 0, 1);
    write_f32(ctx, self + PAGED_LAYOUT, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + PAGED_LAYER_C));
    set_fpr(ctx, 1, g_f32(ctx, self + EFFLOAD_CUR_G));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    fmadds_to_fpr(ctx, 0, 2, 0, 1);
    write_f32(ctx, self + EFFLOAD_CUR_G, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + PAGED_ARROW_LAYER));
    set_fpr(ctx, 1, g_f32(ctx, self + EFFLOAD_CUR_B));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    fmadds_to_fpr(ctx, 0, 2, 0, 1);
    write_f32(ctx, self + EFFLOAD_CUR_B, ctx->fpr[0]);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xA0);
}

enum { EFFLOAD_VSLOT_NEXT = 0x18 };   /* vtable offset of the method called after the particle update */

/** 802FB1D8 PSO3_TCCAeEffLoadingBase_UpdateAndDispatch (16 instructions). Updates the particles, then calls virtual method 0x18 of the object's vtable. */
void port_TCCAeEffLoadingBase_UpdateAndDispatch(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* update the particles, then run the virtual method */
    guest_call(ctx, PSO3_TCCAeEffLoading_UpdateParticles, self);
    const u32 method = g_u32(ctx, g_u32(ctx, self + PAGED_VTABLE) + EFFLOAD_VSLOT_NEXT);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FBCEC PSO3_TAdConnectAgreementGC_Render (11 instructions). Calls virtual method at vtable+0x30 of the object at self+0x18. */
void port_TAdConnectAgreementGC_Render(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    port_frame_enter(ctx, 0x10);
    /* call the panel's vtable slot with all eight argument registers unchanged */
    const u32 obj = g_u32(ctx, a3 + AGREEMENT_PANEL);
    const u32 method = g_u32(ctx, obj + AGREEMENT_VSLOT_RENDER);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, a3, a4, a5, a6, a7, a8, a9, a10);
    port_frame_leave(ctx, 0x10);
}
