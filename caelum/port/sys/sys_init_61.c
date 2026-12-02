/* Batch61 readable ports: load control, particles, text tables, window timers, character-making screens, model queues (temp/audit_1108/b61) (pso_ep3_ports_batch61.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
/* Batch61 group 1 draft. */

/* ---- group 1 helpers ---- */
/* stfd of a whole FPR to guest memory */
static void q61_g1_stfd(CPUState* c, u32 a, unsigned r) {
    union { double d; u64 u; } x = { c->fpr[r] };
    g_w32(c, a, (u32)(x.u >> 32)); g_w32(c, a + 4, (u32)x.u);
}
/* fctiwz fR, fR (in place) */
static void q61_g1_fctiwz(CPUState* c, unsigned r) {
    u64 bits;
    if (ppc_fctiw(c, c->fpr[r], true, &bits)) { union { u64 u; double d; } x = { bits }; c->fpr[r] = x.d; }
}
/* epilogue restore of a saved f29..f31: psq_l (ps1 as single) then lfd (ps0 exact) */
static void q61_g1_fpr_back(CPUState* c, unsigned r, double s0, double s1) {
    c->fpr[r] = s0; c->ps1[r] = (double)(float)s1;
}

/* helper from draft 3 */
static void q61_g3_fish(CPUState* ctx, u32 kind, u32 base, u32 off) {
    g_w32(ctx, G_FISH_KIND, kind);
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    u32 r0 = obj;
    if (obj) r0 = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 1, base + off, 0, 0, 0, 0);
    g_w32(ctx, G_FISH_MODEL, r0);
}

/* Fields every game object (TObject and its descendants) shares. */
enum {
    OBJ_VTABLE = 0x18,      /* -> the vtable */
    OBJ_TEXLIST = 0x24,     /* -> the texture list the model is drawn with */
    OBJ_MODEL = 0x34,       /* -> the model (NJ object) */
    OBJ_POS = 0x38,         /* vec3 position */
    OBJ_YAW = 0x60          /* u32 angle: rotation about Y */
};

/* TLoadCtrl globals (small data). */
#define LOAD_FADE_OBJ G_LOAD_FADE_OBJ    /* -> the TAdFadeGC the load controller owns (0 = none) */
#define LOAD_FADE_MODE G_LOAD_FADE_MODE   /* load mode: 0 or 1 creates the fade object */
#define LOAD_CTRL_GLOBAL_B G_LOAD_CTRL_GLOBAL_B   /* cleared by the destructor (meaning unknown) */
enum { LOADCTRL_MODE = 0x1C, LOADCTRL_FIELD_20 = 0x20, FADE_CTOR_MODE = 2, TADFADEGC_SIZE = 0x38 };

/** 80019F48 PSO3_TLoadCtrl_Dtor (34 instructions). Destructor: resets vtable, clears two globals, calls base dtor, optionally frees; returns self. */
void port_TLoadCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        /* back to the TLoadCtrl vtable, then release the fade object */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLoadCtrl);
        ctx->gpr[3] = g_u32(ctx, LOAD_FADE_OBJ);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, LOAD_FADE_OBJ, 0);
        }
        if (g_u32(ctx, LOAD_CTRL_GLOBAL_B)) g_w32(ctx, LOAD_CTRL_GLOBAL_B, 0);
        /* base destructor, then free the block when the delete flag is positive */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80019FD0 PSO3_TLoadCtrl_Ctor (36 instructions). Base-construct, set vtable/fields, and on mode 0/1 allocate a TAdFadeGC. */
void port_TLoadCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* base object, then the TLoadCtrl vtable and defaults */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLoadCtrl);
    g_w32(ctx, self + LOADCTRL_MODE, 1);
    ctx->gpr[3] = 1;
    g_w32(ctx, LOAD_FADE_OBJ, 0);
    g_w32(ctx, self + LOADCTRL_FIELD_20, 0);
    ctx->gpr[0] = g_u32(ctx, G_VTBL_PTR_TLOADCTRL);
    g_w32(ctx, self, ctx->gpr[0]);
    ctx->gpr[0] = g_u32(ctx, LOAD_FADE_MODE);
    /* modes 0 and 1 get a fade overlay object */
    if (ctx->gpr[0] == 0 || ctx->gpr[0] == 1) {
        const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, TADFADEGC_SIZE);
        ctx->gpr[0] = mem;
        if (mem) {
            const u32 arg4 = g_u32(ctx, G_GAME_OBJ_ROOT_E);
            ctx->gpr[0] = guest_call(ctx, PSO3_TAdFadeGC_Ctor, mem, arg4, FADE_CTOR_MODE);
        }
        g_w32(ctx, LOAD_FADE_OBJ, ctx->gpr[0]);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define ARAM_REQUEST_BUSY G_ARAM_REQUEST_BUSY   /* 1 while the ARQ request runs; the completion callback clears it */
enum { ARAM_BLOCK_MASK = 0x1F, ARAM_STK_REQUEST = 8, ARAM_REQUEST_TYPE = 1, ARAM_REQUEST_PRIORITY = 1 };

/** 8001A314 PSO3_Aram_LoadAndFrame (38 instructions). Invalidates dest, posts an ARQ request, renders frames until the callback clears the flag; returns 1. */
void port_Aram_LoadAndFrame(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], source = ctx->gpr[4], dest = ctx->gpr[5], size = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* round the size up to 32 bytes (the cache line) */
    const u32 len = (size + ARAM_BLOCK_MASK) & ~(u32)ARAM_BLOCK_MASK;
    ctx->gpr[30] = dest;
    ctx->gpr[28] = owner;
    ctx->gpr[31] = len;
    ctx->gpr[29] = source;
    /* mark busy, invalidate the destination, post the request */
    g_w32(ctx, ARAM_REQUEST_BUSY, 1);
    guest_call(ctx, SDK_DCInvalidateRange, dest, len);
    ctx->gpr[10] = PSO3_Global_Clear5e20 /* lis -0x7ffe; addi -0x5860 */;
    guest_call(ctx, SDK_ARQPostRequest, sp + ARAM_STK_REQUEST, owner, ARAM_REQUEST_TYPE, ARAM_REQUEST_PRIORITY, source, dest, len, PSO3_Global_Clear5e20);
    /* keep rendering frames until the callback clears the flag */
    while (g_u32(ctx, ARAM_REQUEST_BUSY) != 0) guest_call(ctx, PSO3_Frame_UpdateAndRender);
    guest_call(ctx, SDK_DCInvalidateRange, dest, len);
    ctx->gpr[3] = 1;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* Battle-param file layout (per selected set): four tables of BP_ENTRY_COUNT entries each, copied one after another into the destination. */
enum {
    BP_ENTRY_COUNT = 0x60,      /* entries per table */
    BP_ATTACK_SIZE = 0xD80,     /* attack table bytes (0x60 * 0x24) */
    BP_ATTACK_STRIDE = 0x24,
    BP_RESIST_SIZE = 0x1200,    /* resist table bytes (0x60 * 0x30) */
    BP_RESIST_STRIDE = 0x30,
    BP_MOVEMENT_SIZE = 0xC00,   /* movement table bytes (0x60 * 0x20) */
    BP_MOVEMENT_STRIDE = 0x20,
    BP_RESIST_OFFSET = 0xD80,   /* destination offset of the resist table */
    BP_MOVEMENT_OFFSET = 0x1F80,
    BP_EXTRA_OFFSET = 0x2B80,   /* fourth table (byte-swapped in place) */
    BP_FILE_RESIST_BASE = 0x3600,   /* source file: resist tables start (plus set * BP_RESIST_SIZE) */
    BP_FILE_MOVEMENT_BASE = 0x7E00, /* source file: movement tables start (plus set * BP_MOVEMENT_SIZE) */
    UIOBJ_CLASS_WORD = 0x0      /* TObject-derived objects: +0x00 class word */
};

/** 8001A9DC PSO3_BattleParam_Load (118 instructions). Pick the battle-param file by scene/mode, read it, copy the four tables for the selected set and byte-swap them. */
void port_BattleParam_Load(CPUState* ctx) {
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    u32 path = G_STR_BATTLE_PARAM_ENTRY_DAT; /* lis -0x7fc2; addi 0x68a8 */
    ctx->gpr[30] = path;
    if (guest_call(ctx, PSO3_TObjCityAreaWarp_IsSceneCity) != 0) { path = G_STR_BATTLE_PARAM_ENTRY_ON_DAT; /* lis -0x7fc2; addi 0x68c0 */ ctx->gpr[30] = path; }
    if ((s32)guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1) { path = G_STR_BATTLE_PARAM_ENTRY_ON_DAT; /* lis -0x7fc2; addi 0x68c0 */ ctx->gpr[30] = path; }
    if ((s32)g_u32(ctx, G_BATTLE_PARAM_LAB_MODE) == 1) {
        path = G_STR_BATTLE_PARAM_ENTRY_LAB_DAT; /* lis -0x7fc2; addi 0x68d8 */
        ctx->gpr[30] = path;
        if (guest_call(ctx, PSO3_TObjCityAreaWarp_IsSceneCity) != 0) { path = G_STR_BATTLE_PARAM_ENTRY_LAB_ON_DAT; /* lis -0x7fc2; addi 0x68f4 */ ctx->gpr[30] = path; }
        if ((s32)guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1) { path = G_STR_BATTLE_PARAM_ENTRY_LAB_ON_DAT; /* lis -0x7fc2; addi 0x68f4 */ ctx->gpr[30] = path; }
    }
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, 0xF600u /* lis 1; addi -0xa00 */);
    ctx->gpr[29] = buf;
    if (buf != 0) {
        guest_call(ctx, PSO3_File_Read_8004D528, path, buf);
        const u32 set = g_u32(ctx, G_TEXT_RECORD_OWNER);
        ctx->gpr[31] = set;
        const u32 dest = g_u32(ctx, G_BATTLE_PARAM_BUFFER);
        ctx->gpr[28] = dest;
        guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, dest, buf + set * BP_ATTACK_SIZE, BP_ATTACK_SIZE);
        u32 p = dest;
        ctx->gpr[30] = p;
        ctx->gpr[27] = 0;
        for (u32 i = 0; (s32)i < BP_ENTRY_COUNT; i++) {
            guest_call(ctx, PSO3_BattleParam_SwapAttack, p);
            ctx->gpr[27] = i + 1;
            p += BP_ATTACK_STRIDE;
            ctx->gpr[30] = p;
        }
        const u32 off1200 = set * BP_RESIST_SIZE;
        ctx->gpr[30] = off1200;
        guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, dest + BP_RESIST_OFFSET, buf + off1200 + BP_FILE_RESIST_BASE, BP_RESIST_SIZE);
        u32 q = dest + BP_RESIST_OFFSET;
        ctx->gpr[27] = q;
        ctx->gpr[26] = 0;
        for (u32 i = 0; (s32)i < BP_ENTRY_COUNT; i++) {
            guest_call(ctx, PSO3_BattleParam_SwapResist, q);
            ctx->gpr[26] = i + 1;
            q += BP_RESIST_STRIDE;
            ctx->gpr[27] = q;
        }
        guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, dest + BP_MOVEMENT_OFFSET, buf + set * BP_MOVEMENT_SIZE + BP_FILE_MOVEMENT_BASE, BP_MOVEMENT_SIZE);
        q = dest + BP_MOVEMENT_OFFSET;
        ctx->gpr[27] = q;
        ctx->gpr[26] = 0;
        for (u32 i = 0; (s32)i < BP_ENTRY_COUNT; i++) {
            guest_call(ctx, PSO3_BattleParam_SwapMovement, q);
            ctx->gpr[26] = i + 1;
            q += BP_MOVEMENT_STRIDE;
            ctx->gpr[27] = q;
        }
        guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, dest + BP_EXTRA_OFFSET, buf + 0x10000u + off1200 - 0x5200u, BP_RESIST_SIZE);
        q = dest + BP_EXTRA_OFFSET;
        ctx->gpr[27] = q;
        for (u32 i = 0; (s32)i < BP_ENTRY_COUNT; i++) {
            ctx->gpr[26] = i;
            u32 off = 0;
            for (u32 j = 0; (s32)j < 6; j++) {
                ctx->gpr[28] = j;
                ctx->gpr[31] = off;
                const u32 field = q + off;
                ctx->gpr[30] = field;
                guest_call(ctx, PSO3_ByteSwap32InPlace, field);
                guest_call(ctx, PSO3_ByteSwap32InPlace, field + 0x18);
                off += 4;
            }
            ctx->gpr[28] = 6;
            ctx->gpr[31] = off;
            q += BP_RESIST_STRIDE;
            ctx->gpr[27] = q;
        }
        ctx->gpr[26] = 0x60;
        guest_call(ctx, PSO3_OperatorDelete_800A546C, buf);
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TextLine fields. */
enum {
    TEXTLINE_BUFFER = 0,        /* -> the UTF-16 text buffer */
    TEXTLINE_LENGTH = 4,        /* characters in the buffer (cleared here) */
    TEXTLINE_WIDTH = 8,         /* the width argument */
    TEXTLINE_HEIGHT = 0xC,      /* line count * TEXTLINE_ROW_HEIGHT */
    TEXTLINE_CURSOR = 0x10,     /* cleared here */
    TEXTLINE_CAPACITY = 0x14    /* characters the buffer holds (without the terminator) */
};
enum { TEXTLINE_ROW_HEIGHT = 0x14, TEXTLINE_CHAR_WIDTH = 6, TEXTLINE_STK_BIAS_A = 8, TEXTLINE_STK_BIAS_B = 0x10 };
#define F64_S32_BIAS_803E7760 G_F64_S32_BIAS_803E7760   /* f64 2^52 + 2^31 (0x4330000080000000): int-to-float conversion bias */

/** 8002F1F4 PSO3_TextLine_Alloc (66 instructions). Free the old text buffer, work out the capacity (direct, negated, or scaled by a float), allocate a UTF-16 buffer and reset the fields. */
void port_TextLine_Alloc(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 width = ctx->gpr[4], lines = ctx->gpr[5];   /* width in pixels (6 per character); line count (negative: width is the capacity) */
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self; ctx->gpr[30] = width; ctx->gpr[31] = lines;
    /* free the old buffer */
    const u32 text = g_u32(ctx, self + TEXTLINE_BUFFER);
    ctx->gpr[3] = text;
    if (text != 0) guest_call(ctx, PSO3_OperatorDelete_800A546C, text);
    /* work out the capacity: negative line count = width is the capacity, 0 = same, else width / 6 * lines (float math) */
    if ((s32)lines < 0) {
        g_w32(ctx, self + TEXTLINE_CAPACITY, width);
        width = 0u - lines;
        lines = 1;
        ctx->gpr[30] = width; ctx->gpr[31] = lines;
    } else if (lines == 0) {
        g_w32(ctx, self + TEXTLINE_CAPACITY, width);
    } else {
        const u32 div = (u32)((s32)width / TEXTLINE_CHAR_WIDTH);
        ctx->gpr[4] = div;
        g_w32(ctx, sp + TEXTLINE_STK_BIAS_A, 0x43300000u);
        set_fpr(ctx, 1, read_f64(ctx, F64_S32_BIAS_803E7760));
        g_w32(ctx, sp + TEXTLINE_STK_BIAS_A + 4, div ^ 0x80000000u);
        ctx->fpr[0] = read_f64(ctx, sp + TEXTLINE_STK_BIAS_A);
        ctx->ps1[0] = ctx->fpr[0];
        set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[1]));
        guest_call(ctx, 0x8038473Cu);
        g_w32(ctx, sp + TEXTLINE_STK_BIAS_B + 4, lines ^ 0x80000000u);
        g_w32(ctx, sp + TEXTLINE_STK_BIAS_B, 0x43300000u);
        set_fpr(ctx, 2, read_f64(ctx, F64_S32_BIAS_803E7760));
        ctx->fpr[0] = read_f64(ctx, sp + TEXTLINE_STK_BIAS_B);
        ctx->ps1[0] = ctx->fpr[0];
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[2]));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[1]));
        g_w32(ctx, self + TEXTLINE_CAPACITY, guest_call(ctx, SDK___cvt_fp2unsigned));
    }
    /* allocate (capacity + 1) UTF-16 units and terminate the empty string */
    const u32 cap = g_u32(ctx, self + TEXTLINE_CAPACITY);
    ctx->gpr[3] = cap;
    if (cap != 0) {
        const u32 mem = guest_call(ctx, PSO3_OperatorNew_800A5494, (cap + 1) << 1);
        g_w32(ctx, self + TEXTLINE_BUFFER, mem);
        ctx->gpr[3] = g_u32(ctx, self + TEXTLINE_BUFFER);
        g_w16(ctx, ctx->gpr[3], 0);
    } else {
        g_w32(ctx, self + TEXTLINE_BUFFER, 0);
    }
    /* reset the cursor state and store the geometry */
    ctx->gpr[3] = 0;
    g_w32(ctx, self + TEXTLINE_LENGTH, 0);
    g_w32(ctx, self + TEXTLINE_CURSOR, 0);
    g_w32(ctx, self + TEXTLINE_WIDTH, width);
    g_w32(ctx, self + TEXTLINE_HEIGHT, lines * TEXTLINE_ROW_HEIGHT);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TParticleCtrl fields. */
enum {
    PARTICLE_VT_OWNER = 0,      /* u32 copied from small data r13-0x7F40 */
    PARTICLE_INTENSITY = 0x1C,  /* f32 (0.0 at start) */
    PARTICLE_FIELD_20 = 0x20,
    PARTICLE_SCALE = 0x24,      /* f32 (1.0 at start) */
    PARTICLE_ARG_28 = 0x28,
    PARTICLE_FLAGS = 0x2C,      /* u16 */
    PARTICLE_ID = 0x2E,         /* u16, 0xFFFF = none */
    PARTICLE_ARG_30 = 0x30, PARTICLE_ARG_34 = 0x34, PARTICLE_ARG_38 = 0x38,
    PARTICLE_FIELD_3C = 0x3C,
    PARTICLE_SCALE_X = 0x40, PARTICLE_SCALE_Y = 0x44,   /* f32, 1.0 at start */
    PARTICLE_STATE_48 = 0x48, PARTICLE_STATE_4C = 0x4C, PARTICLE_STATE_50 = 0x50, PARTICLE_STATE_54 = 0x54,
    PARTICLE_PARENT = 0x58,     /* -> the object it follows (self, the global object root, or the small-data object) */
    PARTICLE_FIELD_6C = 0x6C,
    PARTICLE_POS = 0x70,        /* vec3 copied from the source */
    PARTICLE_VEC_7C = 0x7C      /* vec3 cleared at start */
};
enum { PARTICLE_FLAG_800 = 0x800, PARTICLE_FLAG_4000 = 0x4000 };   /* 0x800: parent comes from a global; with 0x4000 it is the small-data one */
#define F32_ONE_PARTICLE CONST_POOL_BELOW(0x7A74)    /* f32 1.0 */
#define F32_ZERO_PARTICLE CONST_POOL_BELOW(0x7A78)   /* f32 0.0 */
#define PARTICLE_PARENT_ALT G_PARTICLE_PARENT_ALT      /* -> the object a flagged particle follows */
#define PARTICLE_OWNER_WORD G_PARTICLE_OWNER_WORD

/** 80035948 PSO3_TParticleCtrl_Ctor2 (70 instructions). Constructs particle controller fields from 8 arguments; returns self. */
void port_TParticleCtrl_Ctor2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos_src = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], follow_self = ctx->gpr[9], flags_arg = ctx->gpr[10];
    u32 old[8];
    for (int i = 0; i < 8; i++) old[i] = ctx->gpr[24 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[24] = pos_src; ctx->gpr[31] = self; ctx->gpr[25] = a5; ctx->gpr[26] = a6;
    ctx->gpr[27] = a7; ctx->gpr[28] = a8; ctx->gpr[29] = follow_self; ctx->gpr[30] = flags_arg;
    /* base object, then the particle controller defaults */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
    set_fpr(ctx, 1, g_f32(ctx, F32_ONE_PARTICLE));
    set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_PARTICLE));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TParticleCtrl);
    g_w32(ctx, self, g_u32(ctx, PARTICLE_OWNER_WORD));
    g_w32(ctx, self + PARTICLE_STATE_4C, 0);
    g_w32(ctx, self + PARTICLE_STATE_50, 0);
    g_w32(ctx, self + PARTICLE_STATE_54, 0);
    g_w32(ctx, self + PARTICLE_STATE_48, 0);
    write_f32(ctx, self + PARTICLE_SCALE_X, ctx->fpr[1]);
    write_f32(ctx, self + PARTICLE_SCALE_Y, ctx->fpr[1]);
    write_f32(ctx, self + PARTICLE_INTENSITY, ctx->fpr[0]);
    g_w32(ctx, self + PARTICLE_FIELD_20, 0);
    write_f32(ctx, self + PARTICLE_SCALE, ctx->fpr[1]);
    g_w32(ctx, self + PARTICLE_ARG_28, a5);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + PARTICLE_POS, pos_src);
    g_w16(ctx, self + PARTICLE_FLAGS, (u16)flags_arg);
    g_w16(ctx, self + PARTICLE_ID, 0xFFFF);
    g_w32(ctx, self + PARTICLE_VEC_7C, 0);
    g_w32(ctx, self + PARTICLE_VEC_7C + 4, 0);
    g_w32(ctx, self + PARTICLE_VEC_7C + 8, 0);
    g_w32(ctx, self + PARTICLE_ARG_30, a6);
    g_w32(ctx, self + PARTICLE_ARG_34, a7);
    g_w32(ctx, self + PARTICLE_ARG_38, a8);
    g_w32(ctx, self + PARTICLE_FIELD_3C, 0);
    /* pick the parent: itself, or a global object chosen by the flags */
    if ((s32)follow_self != 0) {
        g_w32(ctx, self + PARTICLE_PARENT, self);
    } else {
        const u32 h = g_u16(ctx, self + PARTICLE_FLAGS);
        if (h & PARTICLE_FLAG_800) {
            if (h & PARTICLE_FLAG_4000) g_w32(ctx, self + PARTICLE_PARENT, g_u32(ctx, PARTICLE_PARENT_ALT));
            else g_w32(ctx, self + PARTICLE_PARENT, g_u32(ctx, G_GAME_OBJ_ROOT_C));
        } else {
            g_w32(ctx, self + PARTICLE_PARENT, g_u32(ctx, G_GAME_OBJ_ROOT_C));
        }
    }
    ctx->gpr[3] = self;
    for (int i = 0; i < 8; i++) ctx->gpr[24 + i] = old[i];
    port_frame_leave(ctx, 0x30);
}

/** 80035A60 PSO3_TParticleCtrl_Ctor3 (71 instructions). Construct the TObject base, then fill the particle controller fields. */
void port_TParticleCtrl_Ctor3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos_src = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 arg8 = ctx->gpr[8], follow_self = ctx->gpr[9];
    u32 old[7];
    for (unsigned i = 0; i < 7; i++) old[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[25] = pos_src; ctx->gpr[31] = self; ctx->gpr[26] = arg5; ctx->gpr[27] = arg6;
    ctx->gpr[28] = arg7; ctx->gpr[29] = arg8; ctx->gpr[30] = follow_self;
    /* base object, then the particle controller defaults */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
    ctx->gpr[3] = VTABLE_TParticleCtrl; /* lis -0x7fbd; addi 0x6220 */
    set_fpr(ctx, 1, g_f32(ctx, F32_ONE_PARTICLE));
    set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_PARTICLE));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TParticleCtrl);
    ctx->gpr[5] = g_u32(ctx, PARTICLE_OWNER_WORD);
    g_w32(ctx, self + UIOBJ_CLASS_WORD, ctx->gpr[5]);
    g_w32(ctx, self + PARTICLE_STATE_4C, 0);
    g_w32(ctx, self + PARTICLE_STATE_50, 0);
    g_w32(ctx, self + PARTICLE_STATE_54, 0);
    g_w32(ctx, self + PARTICLE_STATE_48, 0);
    write_f32(ctx, self + PARTICLE_SCALE_X, ctx->fpr[1]);
    write_f32(ctx, self + PARTICLE_SCALE_Y, ctx->fpr[1]);
    write_f32(ctx, self + PARTICLE_INTENSITY, ctx->fpr[0]);
    g_w32(ctx, self + PARTICLE_FIELD_20, 0);
    write_f32(ctx, self + PARTICLE_SCALE, ctx->fpr[1]);
    g_w32(ctx, self + PARTICLE_ARG_28, arg5);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + PARTICLE_POS, pos_src);
    g_w16(ctx, self + PARTICLE_FLAGS, 0);
    g_w16(ctx, self + PARTICLE_ID, 0xFFFF);
    g_w32(ctx, self + PARTICLE_VEC_7C, 0);
    g_w32(ctx, self + PARTICLE_VEC_7C + 4, 0);
    g_w32(ctx, self + PARTICLE_VEC_7C + 8, 0);
    g_w32(ctx, self + PARTICLE_ARG_30, arg6);
    g_w32(ctx, self + PARTICLE_ARG_34, arg7);
    g_w32(ctx, self + PARTICLE_ARG_38, arg8);
    g_w32(ctx, self + PARTICLE_FIELD_3C, 0);
    /* pick the parent: itself, or a global object chosen by the flags */
    if (follow_self) {
        g_w32(ctx, self + PARTICLE_PARENT, self);
    } else {
        const u32 flags = g_u16(ctx, self + PARTICLE_FLAGS);
        if (flags & PARTICLE_FLAG_800) {          /* rlwinm. 0,0x14,0x14 */
            if (flags & PARTICLE_FLAG_4000) g_w32(ctx, self + PARTICLE_PARENT, g_u32(ctx, PARTICLE_PARENT_ALT));   /* rlwinm. 0,0x11,0x11 */
            else g_w32(ctx, self + PARTICLE_PARENT, g_u32(ctx, G_GAME_OBJ_ROOT_C));
        } else {
            g_w32(ctx, self + PARTICLE_PARENT, g_u32(ctx, G_GAME_OBJ_ROOT_C));
        }
    }
    g_w32(ctx, self + PARTICLE_FIELD_6C, 0);
    ctx->gpr[3] = self;
    for (unsigned i = 0; i < 7; i++) ctx->gpr[25 + i] = old[i];
    port_frame_leave(ctx, 0x30);
}

/** 8004D0C4 PSO3_File_LoadDecryptCached (16 instructions). Load+decrypt a file (size out to the stack) and register it in the file cache. */
void port_File_LoadDecryptCached(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, sp + 0x1C, saved_r31);
    ctx->gpr[31] = self;
    /* load and decrypt the file (its size comes back on the stack), then register it in the cache */
    const u32 data = guest_call(ctx, PSO3_File_LoadDecrypt, self, sp + 8);
    const u32 size = g_u32(ctx, sp + 8);
    guest_call(ctx, PSO3_FileCache_Register, self, data, size);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { FONTHELP_WIDTH = 0x2C, FONTHELP_TEXT = 0x30, FONTHELP_TEXT_MAX = 0x1F, FONTHELP_TEXT_LAST = 0x4F };
#define F32_ZERO_FONTHELP CONST_POOL_BELOW(0x75A8)   /* f32 0.0 */
#define F64_U32_BIAS_803E97C0 G_F64_U32_BIAS_803E97C0            /* f64 2^52 (0x4330000000000000): unsigned int-to-float bias */

/** 800527C8 PSO3_TFontSmallHelp_SetText (32 instructions). Copies up to 31 chars into the text buffer and stores the measured width (float), or clears it for NULL. */
void port_TFontSmallHelp_SetText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], text = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* no text: empty string and zero width */
    if (text == 0) {
        set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_FONTHELP));
        g_w8(ctx, self + FONTHELP_TEXT, 0);
        write_f32(ctx, self + FONTHELP_WIDTH, ctx->fpr[0]);
    } else {
        /* copy at most 31 characters, terminate, and store the measured width as a float */
        guest_call(ctx, SDK_strncpy, self + FONTHELP_TEXT, text, FONTHELP_TEXT_MAX);
        g_w8(ctx, self + FONTHELP_TEXT_LAST, 0);
        const u32 width = guest_call(ctx, PSO3_FontSmall_MeasureTextWidth, self + FONTHELP_TEXT);
        g_w32(ctx, sp + 0xc, width);
        ctx->fpr[1] = read_f64(ctx, F64_U32_BIAS_803E97C0);
        g_w32(ctx, sp + 8, 0x43300000u);
        const double d0 = read_f64(ctx, sp + 8);
        set_fpr(ctx, 0, (float)(d0 - ctx->fpr[1]));
        write_f32(ctx, self + FONTHELP_WIDTH, ctx->fpr[0]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TBin loader globals (small data). */
#define BIN_DUMP_ACTIVE SMALL_DATA(-0x5B7C)    /* non-zero while the model bytes are being captured for a dump */
#define BIN_DUMP_SIZE SMALL_DATA(-0x5B78)      /* bytes captured so far */
#define BIN_ADXF_HANDLE SMALL_DATA(-0x5B84)    /* the open ADXF file */
#define BIN_DUMP_NAME SMALL_DATA(-0x7E88)      /* -> the file name being dumped */
#define BIN_DUMP_STK_NAME 8                    /* stack: the renamed file name */
#define BIN_DUMP_EXT CONST_POOL_BELOW(0x7500)  /* "txt": the extension the dump gets */
#define BIN_DUMP_NAME_TEMPLATE G_BIN_DUMP_NAME_TEMPLATE     /* the name the extension is swapped in (lis -0x7fb6; addi -0x5660) */

/** 8005950C PSO3_BinModel_CloseOrDump (34 instructions). Close the ADXF file, or (dump mode) write the captured buffer out under a renamed extension; then clear the dump state. */
void port_BinModel_CloseOrDump(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    g_w32(ctx, sp + 0x2C, saved_r31);
    /* normal mode: close the file */
    if (g_u32(ctx, BIN_DUMP_ACTIVE) == 0) {
        guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, BIN_ADXF_HANDLE));
        g_w32(ctx, BIN_ADXF_HANDLE, 0);
    } else {
        /* dump mode: write the captured buffer out under the new extension, then reset the dump state */
        const s32 len = (s32)guest_call(ctx, SDK_strlen, g_u32(ctx, BIN_DUMP_NAME));
        ctx->gpr[31] = (u32)len;
        if (len > 0) {
            guest_call(ctx, PSO3_Filename_ReplaceExt, sp + BIN_DUMP_STK_NAME, BIN_DUMP_NAME_TEMPLATE, BIN_DUMP_EXT);
            guest_call(ctx, PSO3_HostFile_WriteToDevice, sp + BIN_DUMP_STK_NAME, G_AFS_ENTRIES /* lis -0x7fb7; addi 0x79a0 */, (u32)len);
        }
        g_w32(ctx, BIN_DUMP_SIZE, 0);
        g_w32(ctx, BIN_DUMP_ACTIVE, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* Glyph record (rec) and font texture cache. */
enum { GLYPH_CODE = 0, GLYPH_WIDTH_CLASS = 2, GLYPH_PAGE = 4, GLYPH_X = 5, GLYPH_Y = 6 };
enum { GLYPH_ROWS = 0x12, GLYPH_BYTES_PER_ROW = 5, GLYPH_ROW_STRIDE = 0x5A / 0x12, GLYPH_BITMAP_SIZE = 0x5A, GLYPH_FIRST_CODE = 0x20, GLYPH_PRIVATE_BASE = 0xE000 };
#define FONT_PAGE_TABLE G_FONT_TABLE_ADDR    /* u32[]: -> the 0x8000-byte texture page of each glyph page */
#define FONT_GLYPH_BITMAPS SMALL_DATA(-0x5830)    /* -> the glyph bitmaps, 0x5A bytes per character */
#define FONT_CACHE_DIRTY SMALL_DATA(-0x5828)      /* bit 0 set when a page changed */
enum { FONT_PAGE_SIZE = 0x8000 };

/** 800A283C PSO3_Text_BuildCharWidthTable (58 instructions). Builds the packed 5x18 nibble glyph-width bitmap for one character into the font texture cache. */
void port_Text_BuildCharWidthTable(CPUState* ctx) {
    const u32 ch = ctx->gpr[3], rec = ctx->gpr[4];   /* character code; the glyph record to fill */
    u32 old[9];
    for (unsigned i = 0; i < 9; i++) old[i] = ctx->gpr[23 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 code = ch;                                    /* r24 */
    g_w16(ctx, rec + GLYPH_CODE, (u16)ch);
    if ((ch & 0xFFFFu) >= GLYPH_PRIVATE_BASE) code = ch + 0xFFFF0000u + 0x20E0u;   /* addis -1; addi 0x20e0 */
    ctx->gpr[23] = rec; ctx->gpr[24] = code;
    g_w8(ctx, rec + GLYPH_WIDTH_CLASS, guest_call(ctx, PSO3_Text_GetCharWidthClass_800A2678, code));
    /* look up the glyph bitmap of this character and the texture page it goes into */
    const u32 idx = (code - GLYPH_FIRST_CODE) & 0xFFFFu;
    const u32 tbl = FONT_PAGE_TABLE;
    const u32 base = g_u32(ctx, FONT_GLYPH_BITMAPS);
    const u32 dst = g_u32(ctx, tbl + (g_u8(ctx, rec + GLYPH_PAGE) << 2));       /* r27 */
    const u32 y0 = g_u8(ctx, rec + GLYPH_Y), x0 = g_u8(ctx, rec + GLYPH_X);        /* r29, r28 */
    u32 src = base + idx * GLYPH_BITMAP_SIZE;                                       /* r24 */
    ctx->gpr[27] = dst; ctx->gpr[28] = x0; ctx->gpr[29] = y0;
    /* copy the 18 rows of 5 packed bytes (2 pixels each) into the page */
    for (u32 row = 0; row < GLYPH_ROWS; row++) {                             /* r25 */
        const u32 y = y0 + row;                                        /* r30 */
        u32 xo = 0;                                                    /* r31 */
        for (u32 col = 0; col < GLYPH_BYTES_PER_ROW; col++) {                            /* r26 */
            const u32 nib = g_u8(ctx, src);                            /* r23 */
            const u32 off = guest_call(ctx, PSO3_Pack_ComputeOffset, x0 + xo, y);
            guest_call(ctx, PSO3_Pack_NibblesIntoBytes, dst + off, nib);
            xo += 4; src++;
        }
    }
    /* flush the page and flag the cache as changed */
    guest_call(ctx, SDK_DCStoreRange, dst, FONT_PAGE_SIZE);
    g_w32(ctx, FONT_CACHE_DIRTY, g_u32(ctx, FONT_CACHE_DIRTY) | 1);
    for (unsigned i = 0; i < 9; i++) ctx->gpr[23 + i] = old[i];
    port_frame_leave(ctx, 0x30);
}

enum { OBJPARTICLE_UI = 0x90 };   /* -> the UI object the particle owns */
enum { RECORD_CLEAR_FLAG_2 = 0xFFFFFFFDu };   /* AND mask: clears record bit 2 */

/** 800BDED4 PSO3_TObjParticle_Dtor (32 instructions). If self is non-null: reset vtable, release the owned UI object, clear a record flag, run the base dtor and free when the delete flag is positive. Returns self. */
void port_TObjParticle_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjParticle);
        /* release the owned UI object */
        const u32 owned = g_u32(ctx, self + OBJPARTICLE_UI);
        ctx->gpr[3] = owned;
        if (owned != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, owned);
            g_w32(ctx, self + OBJPARTICLE_UI, 0);
        }
        /* clear the record flag, run the base destructor, free on a positive delete flag */
        guest_call(ctx, PSO3_Record_AndFlag2, self, RECORD_CLEAR_FLAG_2);
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjPlayer fields and vtable slots. */
enum { PLAYER_MOTION_IFACE = 0x40C, PLAYER_MODEL = 0xE0 };
enum { MOTIFACE_VT = 8, MOTIFACE_VT_GET_KIND = 0x130, MOTIFACE_VT_GET_SET = 0x1C };   /* motion iface: vtable at +8; slots +0x130 and +0x1C */
enum { PLAYER_MODEL_STRIDE = 0xC00 };   /* bytes per class model record */
#define PLAYER_MODEL_TABLE G_CTRL_BLOCKS   /* -> the class model records */

/** 800DAA88 PSO3_TObjPlayer_ReloadMotionSet (35 instructions). Re-fetches weapon motion kind, two player-controller values and two motion-iface virtual results, then calls SetMotionSet. */
void port_TObjPlayer_ReloadMotionSet(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* weapon motion kind, then the iface virtual +0x130 */
    ctx->gpr[29] = guest_call(ctx, PSO3_TObjPlayer_GetWeaponMotionKind, self);
    u32 obj = g_u32(ctx, self + PLAYER_MOTION_IFACE);
    u32 method = g_u32(ctx, g_u32(ctx, obj + MOTIFACE_VT) + MOTIFACE_VT_GET_KIND);
    ctx->gpr[12] = method; ctx->ctr = method;
    ctx->gpr[30] = guest_call(ctx, method, obj);
    ctx->gpr[31] = (u32)(s32)(s16)guest_call(ctx, PSO3_TObjPlayer_Controller_GetValue, self);
    /* the iface virtual +0x1C picks the motion set from the two controller values; apply it */
    const u32 val = guest_call(ctx, PSO3_TObjPlayer_Controller_GetValue_b, self);
    obj = g_u32(ctx, self + PLAYER_MOTION_IFACE);
    method = g_u32(ctx, g_u32(ctx, obj + MOTIFACE_VT) + MOTIFACE_VT_GET_SET);
    ctx->gpr[12] = method; ctx->ctr = method;
    const u32 r4 = guest_call(ctx, method, obj, val, ctx->gpr[31]);
    guest_call(ctx, PSO3_TObjEnemyBase_SetMotionSet, self, r4, ctx->gpr[30], ctx->gpr[29]);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800DABEC PSO3_TObjPlayer_InitModelAndMotionNoReset (27 instructions). Set the player model pointer from the class index, reload voice/controller/motion, then draw the body. */
void port_TObjPlayer_InitModelAndMotionNoReset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + 0x0C, saved_r31);
    ctx->gpr[31] = self;
    /* model record of the player class */
    const u32 cls = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self) & 0xFFFFu;
    g_w32(ctx, self + PLAYER_MODEL, g_u32(ctx, PLAYER_MODEL_TABLE) + cls * PLAYER_MODEL_STRIDE);
    /* voice set, controller value, motion set, then draw the body */
    guest_call(ctx, PSO3_TObjPlayer_SetControllerVoiceSetByClass, self);
    const u32 value = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    guest_call(ctx, PSO3_TObjPlayer_Controller_SetU16, self, value);
    guest_call(ctx, PSO3_TObjPlayer_ReloadMotionSet, self);
    guest_call(ctx, PSO3_TObjPlayer_DrawBodyAtPosDefault, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* 6x52 record (on the stack) and the player's synced animation block. */
enum { SUB6X52_STK = 8, SUB6X52_SLOT = 0xA, SUB6X52_FIELD_C = 0xC, SUB6X52_FIELD_E = 0xE, SUB6X52_FIELD_10 = 0x10 };
enum { PLAYER_ANIM_BLOCK = 0x5F0, PLAYER_ACTION_ANIM_SYNC = 0x10, PLAYER_ACTION_BLOCK_MASK = 0x8000, PLAYER_SUBSCENE_FLAG = 0x04000000 };

/** 800E0FA8 PSO3_Sub6x52_SetAnimState (59 instructions). Parses a 6x52 sub-command record and, if the target player is valid/active and not blocked, stores the animation fields and triggers action 0x10. */
void port_Sub6x52_SetAnimState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* build the record from the packet header and byte-swap it */
    guest_call(ctx, PSO3_Record_SetDefaults52, sp + SUB6X52_STK);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk31, sp + SUB6X52_STK, self);
    guest_call(ctx, PSO3_ByteSwap16And32At2Alt, sp + SUB6X52_STK);
    if (guest_call(ctx, PSO3_SubCmd_ValidateAndGetMotionCountA, sp + SUB6X52_STK) != 0) {
        /* the target player must exist, be active in this map and not be action-blocked */
        const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + SUB6X52_SLOT));
        ctx->gpr[31] = p;
        if (p != 0 && guest_call(ctx, PSO3_TObjPlayer_IsActiveInCurrentMap, p) != 0
            && guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, p, PLAYER_ACTION_BLOCK_MASK) == 0) {
            /* skip when the player is in sub-scene 0F state 2 with the scene flag set */
            int skip = 0;
            if (guest_call(ctx, PSO3_TObjPlayer_IsSubScene0F_800CBFEC, 0) != 0 && guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, p) != 0
                && guest_call(ctx, PSO3_TObj_TestFlags334, p, PLAYER_SUBSCENE_FLAG) != 0) skip = 1;
            /* store the three animation fields and trigger the sync action */
            if (!skip) {
                guest_call(ctx, PSO3_TObjPlayer_SetU16At8, p + PLAYER_ANIM_BLOCK, (u32)(s32)g_s16(ctx, sp + SUB6X52_FIELD_C));
                guest_call(ctx, PSO3_TObjPlayer_SetU32At4, p + PLAYER_ANIM_BLOCK, g_u32(ctx, sp + SUB6X52_FIELD_10));
                guest_call(ctx, PSO3_TObjPlayer_SetU16At0, p + PLAYER_ANIM_BLOCK, (u32)(s32)g_s16(ctx, sp + SUB6X52_FIELD_E));
                guest_call(ctx, PSO3_TObjPlayer_DoAction, p, PLAYER_ACTION_ANIM_SYNC, 0);
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { PLAYER_ACT_PRIORITY = 5, PLAYER_ACT_FLAG_400 = 0x400, PLAYER_ACT_A = 0xE, PLAYER_ACT_B = 0xD, PLAYER_ACT_DOWN = 0xA, PLAYER_ACT_STATUS20 = 0x13 };

/** 800E1268 PSO3_PlayerAct_AnimState_Interrupt (45 instructions). Choose a player action (0xE/0xD/0xA/0x13, priority 5) from status checks. */
void port_PlayerAct_AnimState_Interrupt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* flag set: action 0xE or 0xD by a second flag; else downed: 0xA; else status 0x20 in the field: 0x13 */
    if (guest_call(ctx, PSO3_TObjPlayer_TestFlag30_200, self) != 0) {
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, PLAYER_ACT_FLAG_400) != 0) guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_A, PLAYER_ACT_PRIORITY);
        else guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_B, PLAYER_ACT_PRIORITY);
    } else if (guest_call(ctx, PSO3_TObjPlayer_IsDownAndNotPbCharge, self) != 0) {
        guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_DOWN, PLAYER_ACT_PRIORITY);
    } else if (guest_call(ctx, PSO3_TObjPlayer_HasStatus20InField, self) != 0) {
        guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_STATUS20, PLAYER_ACT_PRIORITY);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Sprite sheet object (obj) and its cell records (0x14 bytes each). */
enum { SPRITE_ORIGIN_X = 0, SPRITE_ORIGIN_Y = 4, SPRITE_SCALE_X = 0xC, SPRITE_SCALE_Y = 0x10, SPRITE_ANGLE = 0x14, SPRITE_TEXLIST = 0x18, SPRITE_CELLS = 0x1C };
enum { SPRITE_CELL_SIZE = 0x14, CELL_X0 = 0, CELL_X1 = 2, CELL_Y0 = 4, CELL_Y1 = 6, CELL_UV = 8, CELL_TEXTURE = 0x10 };
enum { SPRITE_FLIP_ROTATE = 1, SPRITE_FLAG_TINT = 2, SPRITE_FLAG_UV_A = 4, SPRITE_FLAG_UV_B = 8, SPRITE_FLAG_ALT_BEGIN = 0x20 };
#define F64_S32_BIAS_803F1120 G_F64_S32_BIAS_803F1120   /* f64 2^52 + 2^31: int-to-float conversion bias */
#define F32_UV_SCALE CONST_POOL_BELOW(0x6538)     /* f32 1/256: texture units to UV */
#define F32_UV_MAX CONST_POOL_BELOW(0x6534)       /* f32 1.0: UVs are clamped to this */
#define F32_HALF_SPRITE CONST_POOL_BELOW(0x6530)  /* f32 0.5: centre of the quad */
#define F32_ZERO_SPRITE CONST_POOL_BELOW(0x652C)  /* f32 0.0: the rotation vector's Z */
#define F32_COLOR_SCALE CONST_POOL_BELOW(0x6528)  /* f32 255.0: float colour to byte */
#define F32_NEG_ONE_SPRITE CONST_POOL_BELOW(0x6524)   /* f32 -1.0: numerator of the depth */
enum { SPRITE_STK_COLOR = 8, SPRITE_STK_CENTRE_VEC = 0xC, SPRITE_STK_CORNERS = 0x18, SPRITE_STK_UVS = 0x28 };

/** 80132020 PSO3_Ui_DrawRotatedSprite (235 instructions). Builds the 4 corner points + 4 UVs of a sprite cell (optionally rotated about its centre, flipped, tinted) and draws it as a 2D sprite quad. */
void port_Ui_DrawRotatedSprite(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], index = ctx->gpr[4], flags = ctx->gpr[5];
    const double arg1 = ctx->fpr[1];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    const double s31_0 = ctx->fpr[31], s31_1 = ctx->ps1[31], s30_0 = ctx->fpr[30], s30_1 = ctx->ps1[30];
    const double s29_0 = ctx->fpr[29], s29_1 = ctx->ps1[29];
    port_save_fpr(ctx, sp + 0x90, 31);
    port_save_fpr(ctx, sp + 0x80, 30);
    port_save_fpr(ctx, sp + 0x70, 29);
    ctx->gpr[29] = obj; ctx->fpr[31] = arg1; ctx->gpr[31] = index; ctx->gpr[30] = flags;
    if (obj != 0 && g_u32(ctx, obj + SPRITE_TEXLIST) != 0) {
        /* select the sheet texture and fetch the cell record */
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, obj + SPRITE_TEXLIST));
        const u32 rec = g_u32(ctx, obj + SPRITE_CELLS) + index * SPRITE_CELL_SIZE;         /* r31 */
        ctx->gpr[31] = rec;
        const double K = read_f64(ctx, F64_S32_BIAS_803F1120);
        g_w32(ctx, sp + 0x38, 0x43300000u);
        const u32 n4 = (u32)(-(s32)g_s16(ctx, rec + CELL_Y0)) ^ 0x80000000u;
        const u32 x0 = (u32)(s32)g_s16(ctx, rec + CELL_X0) ^ 0x80000000u;
        g_w32(ctx, sp + 0x3C, n4);
        const u32 n6 = (u32)(-(s32)g_s16(ctx, rec + CELL_Y1)) ^ 0x80000000u;
        const u32 x2 = (u32)(s32)g_s16(ctx, rec + CELL_X1) ^ 0x80000000u;
        g_w32(ctx, sp + 0x4C, x0);
        g_w32(ctx, sp + 0x48, 0x43300000u);
        float f3 = (float)(read_f64(ctx, sp + 0x38) - K);                  /* -rec4 */
        float f0 = (float)(read_f64(ctx, sp + 0x48) - K);                  /* rec0 */
        g_w32(ctx, sp + 0x44, n6);
        const float sx = g_f32(ctx, obj + SPRITE_SCALE_X);
        g_w32(ctx, sp + 0x40, 0x43300000u);
        const float ox = g_f32(ctx, obj + SPRITE_ORIGIN_X);
        float f8 = (float)(f3 + f0);
        f0 = (float)(read_f64(ctx, sp + 0x40) - K);                        /* -rec6 */
        f3 = (float)(f3 * sx);
        g_w32(ctx, sp + 0x54, x2);
        float f7 = f0;
        const float sy = g_f32(ctx, obj + SPRITE_SCALE_Y);
        g_w32(ctx, sp + 0x50, 0x43300000u);
        f0 = (float)(ox + f3);
        f8 = (float)(f8 * sx);
        const float c1 = g_f32(ctx, F32_UV_SCALE);
        f3 = (float)(read_f64(ctx, sp + 0x50) - K);                        /* rec2 */
        write_f32(ctx, sp + SPRITE_STK_CORNERS, f0);
        const float c0 = g_f32(ctx, F32_UV_MAX);
        const float oy = g_f32(ctx, obj + SPRITE_ORIGIN_Y);
        float f2 = (float)(ox + f8);
        g_w32(ctx, sp + 0x58, 0x43300000u);
        f8 = (float)(f7 + f3);
        f7 = (float)(f7 * sy);
        write_f32(ctx, sp + 0x20, f2);
        f8 = (float)(f8 * sy);
        f3 = (float)(oy + f7);
        f2 = (float)(oy + f8);
        write_f32(ctx, sp + 0x1C, f3);
        write_f32(ctx, sp + 0x24, f2);
        /* the quad corners (x0,y0,x1,y1) are the cell rect scaled by the sheet scale and moved to its origin */
        /* four clamped UV values: rec[8], rec[0xA], rec[0xC], rec[0xE] -> sp+0x28.. */
        for (unsigned k = 0; k < 4; k++) {
            const u32 v = (u32)(s32)g_s16(ctx, rec + CELL_UV + 2 * k) ^ 0x80000000u;
            if (k != 0) g_w32(ctx, sp + 0x58, 0x43300000u);
            g_w32(ctx, sp + 0x5C, v);
            const float u = (float)((float)(read_f64(ctx, sp + 0x58) - K) * c1);
            write_f32(ctx, sp + SPRITE_STK_UVS + 4 * k, u);
            if (c0 < u) write_f32(ctx, sp + SPRITE_STK_UVS + 4 * k, c0);
        }
        g_w32(ctx, sp + 8, 0xFFFFFFFFu);
        /* flag 1: rotate the corners about the quad centre by the sheet angle */
        if (flags & SPRITE_FLIP_ROTATE) {
            ctx->fpr[1] = g_f32(ctx, sp + 0x20); ctx->fpr[4] = g_f32(ctx, sp + SPRITE_STK_CORNERS);
            ctx->fpr[0] = g_f32(ctx, sp + 0x24); ctx->fpr[5] = g_f32(ctx, sp + 0x1C);
            const float a3 = (float)(ctx->fpr[1] + ctx->fpr[4]);
            const float half = g_f32(ctx, F32_HALF_SPRITE);
            const float a1 = (float)(ctx->fpr[0] + ctx->fpr[5]);
            const float zc = g_f32(ctx, F32_ZERO_SPRITE);
            set_fpr(ctx, 30, (float)(a3 * half));
            write_f32(ctx, sp + 0x14, zc);
            set_fpr(ctx, 29, (float)(a1 * half));
            write_f32(ctx, sp + SPRITE_STK_CENTRE_VEC, (float)(ctx->fpr[4] - ctx->fpr[30]));
            write_f32(ctx, sp + 0x10, (float)(ctx->fpr[5] - ctx->fpr[29]));
            guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX /* lis -0x7fac; addi -0x2cc0 */);
            guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, g_u32(ctx, obj + SPRITE_ANGLE));
            guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + SPRITE_STK_CENTRE_VEC, sp + SPRITE_STK_CENTRE_VEC);
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            const float vx = g_f32(ctx, sp + SPRITE_STK_CENTRE_VEC), vy = g_f32(ctx, sp + 0x10);
            write_f32(ctx, sp + SPRITE_STK_CORNERS, (float)(ctx->fpr[30] + vx));
            write_f32(ctx, sp + 0x1C, (float)(ctx->fpr[29] + vy));
            write_f32(ctx, sp + 0x20, (float)(ctx->fpr[30] - vx));
            write_f32(ctx, sp + 0x24, (float)(ctx->fpr[29] - vy));
        }
        /* flag 2: tint colour from the global environment colour (float 0..1 to bytes) */
        if (flags & SPRITE_FLAG_TINT) {
            const u32 col = G_NJ_ENV_VALUE /* lis -0x7fac; addi -0x2c90 */;
            const float m = g_f32(ctx, F32_COLOR_SCALE);
            set_fpr(ctx, 3, (float)(m * g_f32(ctx, col + 0xC)));
            set_fpr(ctx, 2, (float)(m * g_f32(ctx, col + 8)));
            set_fpr(ctx, 1, (float)(m * g_f32(ctx, col + 4)));
            set_fpr(ctx, 0, (float)(m * g_f32(ctx, col + 0)));
            q61_g1_fctiwz(ctx, 3); q61_g1_fctiwz(ctx, 2); q61_g1_fctiwz(ctx, 1); q61_g1_fctiwz(ctx, 0);
            q61_g1_stfd(ctx, sp + 0x58, 3);
            q61_g1_stfd(ctx, sp + 0x50, 2);
            const u32 b3 = g_u32(ctx, sp + 0x5C);
            q61_g1_stfd(ctx, sp + 0x48, 1);
            const u32 b2 = g_u32(ctx, sp + 0x54);
            q61_g1_stfd(ctx, sp + 0x40, 0);
            const u32 b1 = g_u32(ctx, sp + 0x4C);
            const u32 b0 = g_u32(ctx, sp + 0x44);
            g_w8(ctx, sp + 0xB, b3); g_w8(ctx, sp + 0xA, b2); g_w8(ctx, sp + 9, b1); g_w8(ctx, sp + 8, b0);
        }
        if (flags & SPRITE_FLAG_UV_A) {
            const float v = g_f32(ctx, sp + SPRITE_STK_UVS);
            write_f32(ctx, sp + 0x30, v); write_f32(ctx, sp + SPRITE_STK_UVS, v);
        }
        if (flags & SPRITE_FLAG_UV_B) {
            const float v = g_f32(ctx, sp + 0x2C);
            write_f32(ctx, sp + 0x34, v); write_f32(ctx, sp + SPRITE_STK_UVS, v);
        }
        /* draw the sprite quad as a 2D sprite */
        set_fpr(ctx, 31, (float)(g_f32(ctx, F32_NEG_ONE_SPRITE) / ctx->fpr[31]));
        guest_call(ctx, PSO3_Nj_Begin2D_8038D610, (flags & SPRITE_FLAG_ALT_BEGIN) ? 1u : 0u);
        guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor_8038D904, (u32)(s32)g_s16(ctx, rec + CELL_TEXTURE), g_u32(ctx, sp + SPRITE_STK_COLOR));
        ctx->fpr[1] = ctx->fpr[31];
        guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + SPRITE_STK_CORNERS);
        guest_call(ctx, PSO3_Nj_End2D_8038D650);
    } else {
        ctx->gpr[3] = 0;
    }
    q61_g1_fpr_back(ctx, 31, s31_0, s31_1);
    q61_g1_fpr_back(ctx, 30, s30_0, s30_1);
    q61_g1_fpr_back(ctx, 29, s29_0, s29_1);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xA0);
}

/* TWindow fields: the rect is animated from the current (CUR) toward the target (DST) values. */
enum {
    WINDOW_FLAGS = 0x30,
    WINDOW_DST_X = 0x34, WINDOW_DST_Y = 0x38, WINDOW_DST_H = 0x3C,
    WINDOW_CUR_Y = 0x40, WINDOW_CUR_X = 0x44, WINDOW_CUR_Z = 0x48, WINDOW_CUR_H = 0x4C,
    WINDOW_STEP = 0x50,          /* f32 accumulated step */
    WINDOW_FRAMES_LEFT = 0x54,   /* s32 frames until the target is reached */
    WINDOW_ALPHA = 0x58,         /* f32 */
    WINDOW_COUNT = 0x60,         /* s32 */
    WINDOW_SHIFT = 0x70          /* f32 */
};
#define F64_U32_BIAS_803F2820 G_F64_U32_BIAS_803F2820   /* f64 2^52: unsigned int-to-float bias */
#define F32_HALF_WINDOW CONST_POOL_BELOW(0x6290)   /* f32 0.5 */

/** 8014E5EC PSO3_TWindow_AnimateRect (75 instructions). Step the window rect (0x44..0x4C) toward its target (0x34..0x3C) over the remaining frame count at 0x54; f31 is the 0x50 step, which also feeds 0x70. */
void port_TWindow_AnimateRect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + 0x30, 31);
    g_w32(ctx, sp + 0x2C, saved_r31);
    ctx->gpr[31] = self;
    u32 count = g_u32(ctx, self + WINDOW_FRAMES_LEFT);
    double f31;
    ctx->gpr[4] = count;
    /* no frames left: snap to the target */
    if (count == 0) {
        set_fpr(ctx, 1, g_f32(ctx, self + WINDOW_DST_H));
        set_fpr(ctx, 0, g_f32(ctx, self + WINDOW_CUR_H));
        f31 = (float)(ctx->fpr[1] - ctx->fpr[0]);
        set_fpr(ctx, 31, f31);
        guest_call(ctx, PSO3_TWindow_SyncRectFromTarget_8014E8F0, self, count);
    } else {
        /* move each value by (target - current) / frames left, and accumulate the step */
        const double bias = read_f64(ctx, F64_U32_BIAS_803F2820);
        g_w32(ctx, sp + 0x14, count);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        const double f2 = g_f32(ctx, self + WINDOW_CUR_X);
        double f1 = g_f32(ctx, self + WINDOW_DST_X);
        double f0 = read_f64(ctx, sp + 0x10);
        f1 = (float)(f1 - f2);
        const double f5 = g_f32(ctx, self + WINDOW_CUR_Y);
        f0 = (float)(f0 - bias);
        double f4 = g_f32(ctx, self + WINDOW_STEP);
        g_w32(ctx, sp + 0x0C, count);
        f4 = (float)(f5 - f4);
        f0 = (float)(f1 / f0);
        g_w32(ctx, sp + 0x08, 0x43300000u);
        f1 = read_f64(ctx, sp + 0x08);
        g_w32(ctx, sp + 0x18, 0x43300000u);
        g_w32(ctx, sp + 0x20, 0x43300000u);
        f0 = (float)(f2 + f0);
        f1 = (float)(f1 - bias);
        write_f32(ctx, self + WINDOW_CUR_X, f0);
        f31 = (float)(f4 / f1);
        set_fpr(ctx, 31, f31);

        u32 r0 = g_u32(ctx, self + WINDOW_FRAMES_LEFT);
        double g2 = g_f32(ctx, self + WINDOW_CUR_Z);
        g_w32(ctx, sp + 0x1C, r0);
        double g1 = g_f32(ctx, self + WINDOW_DST_Y);
        double g0 = read_f64(ctx, sp + 0x18);
        g1 = (float)(g1 - g2);
        g0 = (float)(g0 - bias);
        g0 = (float)(g1 / g0);
        g0 = (float)(g2 + g0);
        write_f32(ctx, self + WINDOW_CUR_Z, g0);

        r0 = g_u32(ctx, self + WINDOW_FRAMES_LEFT);
        double h2 = g_f32(ctx, self + WINDOW_CUR_H);
        g_w32(ctx, sp + 0x24, r0);
        double h1 = g_f32(ctx, self + WINDOW_DST_H);
        double h0 = read_f64(ctx, sp + 0x20);
        h1 = (float)(h1 - h2);
        h0 = (float)(h0 - bias);
        h0 = (float)(h1 / h0);
        h0 = (float)(h2 + h0);
        write_f32(ctx, self + WINDOW_CUR_H, h0);

        double k0 = g_f32(ctx, self + WINDOW_STEP);
        k0 = (float)(k0 + f31);
        write_f32(ctx, self + WINDOW_STEP, k0);
        const u32 left = g_u32(ctx, self + WINDOW_FRAMES_LEFT);
        ctx->gpr[3] = left;
        g_w32(ctx, self + WINDOW_FRAMES_LEFT, left - 1);
    }
    /* shift -= 0.5 * step */
    set_fpr(ctx, 1, g_f32(ctx, F32_HALF_WINDOW));
    set_fpr(ctx, 0, g_f32(ctx, self + WINDOW_SHIFT));
    {
        double value;
        /* fnmsubs f0 = -(f1 * f31 - f0) */
        if (ppc_fma(ctx, ctx->fpr[1], ctx->fpr[31], ctx->fpr[0], true, true, true, &value)) set_fpr(ctx, 0, value);
    }
    write_f32(ctx, self + WINDOW_SHIFT, ctx->fpr[0]);
    ctx->gpr[31] = saved_r31;
    ctx->fpr[31] = oldf31;
    ctx->ps1[31] = oldps31;
    port_frame_leave(ctx, 0x40);
}

enum { WINDOW_FLAG_ADJUST_A = 0x40, WINDOW_FLAG_ADJUST_B = 0x80, WINDOW_FLAG_ADJUST_C = 0x20000, WINDOW_FLAG_FULLSCREEN = 0x8, WINDOW_FLAG_KEEP_COUNT = 0x2000 };
enum { WINDOW_LAYOUT = 0x22 };   /* s16 */
#define F32_ZERO_WINDOW CONST_POOL_BELOW(0x6274)    /* f32 0.0 */
#define F32_SCREEN_W CONST_POOL_BELOW(0x6270)       /* f32 640.0 */
#define F32_SCREEN_H CONST_POOL_BELOW(0x626C)       /* f32 480.0 */
#define F32_COUNT_BIAS CONST_POOL_BELOW(0x6278)     /* f32 7.5 */
#define F64_S32_BIAS_803F2850 G_F64_I2D_BIAS            /* f64 2^52 + 2^31: int-to-float bias */

/** 8014EC50 PSO3_TWindow_BuildDrawParams (63 instructions). Builds a draw-param object from a window (flag-driven float adjustments, optional count from the +0x60 int-to-float round trip) and returns it. */
void port_TWindow_BuildDrawParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    set_fpr(ctx, 1, g_f32(ctx, self + WINDOW_ALPHA));
    const u32 obj = guest_call(ctx, PSO3_UiLayout_TestFlag1_Thunk, self + WINDOW_CUR_X, self + WINDOW_CUR_H, arg4, g_u32(ctx, self + WINDOW_FLAGS));
    ctx->gpr[30] = obj;
    /* the flags select float adjustments of the draw-param object */
    if (g_u32(ctx, self + WINDOW_FLAGS) & WINDOW_FLAG_ADJUST_A) guest_call(ctx, PSO3_Object_AdjustFloats, obj);
    if (g_u32(ctx, self + WINDOW_FLAGS) & WINDOW_FLAG_ADJUST_B) guest_call(ctx, PSO3_Object_AdjustFloatsB, obj);
    if (g_u32(ctx, self + WINDOW_FLAGS) & WINDOW_FLAG_ADJUST_C) guest_call(ctx, PSO3_Object_AdjustFloatsC, obj);
    if (g_u32(ctx, self + WINDOW_FLAGS) & WINDOW_FLAG_FULLSCREEN) {
        set_fpr(ctx, 1, g_f32(ctx, F32_ZERO_WINDOW));
        set_fpr(ctx, 3, g_f32(ctx, F32_SCREEN_W));
        ctx->fpr[2] = ctx->fpr[1];
        set_fpr(ctx, 4, g_f32(ctx, F32_SCREEN_H));
        guest_call(ctx, PSO3_Obj_SetVec3C, obj);
    }
    /* unless flag 0x2000: the count goes through float (count - 7.5, converted back to an int) */
    u32 r4 = g_u32(ctx, self + WINDOW_COUNT);
    if (!(g_u32(ctx, self + WINDOW_FLAGS) & WINDOW_FLAG_KEEP_COUNT)) {
        g_w32(ctx, sp + 0x0C, r4 ^ 0x80000000u);
        g_w32(ctx, sp + 8, 0x43300000u);
        ctx->fpr[2] = read_f64(ctx, F64_S32_BIAS_803F2850);
        set_fpr(ctx, 0, g_f32(ctx, F32_COUNT_BIAS));
        const double f0b = ctx->fpr[0];
        set_fpr(ctx, 1, (float)(read_f64(ctx, sp + 8) - ctx->fpr[2]));
        const double d = (float)(ctx->fpr[1] - f0b);
        u64 bits = 0;
        if (ppc_fctiw(ctx, d, true, &bits)) {
            union { u64 u; double d; } x = { bits };
            ctx->fpr[0] = x.d;
        }
        g_w32(ctx, sp + 0x10, (u32)(bits >> 32));
        g_w32(ctx, sp + 0x14, (u32)bits);
        r4 = (u32)bits;
    }
    /* apply the count and the layout scale, return the object */
    guest_call(ctx, PSO3_Float_ToUint_Thunk, obj, r4);
    guest_call(ctx, PSO3_Object_ScaleFloatsByCount, obj, (u32)(s32)g_s16(ctx, self + WINDOW_LAYOUT));
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define WINDOW_TIME_TEMPLATE G_WINDOW_TIME_TEMPLATE     /* "000:000": the widest time text */
#define F64_U32_BIAS_803F3848 G_F64_U32_BIAS_803F3848    /* f64 2^52: unsigned int-to-float bias */
#define F32_TIME_WIDTH_SCALE CONST_POOL_BELOW(0x57F4)   /* f32 0.5 */
#define F32_TIME_WIDTH_BASE CONST_POOL_BELOW(0x57F8)    /* f32 48.0 */
enum { WINDOW_FLAG_1 = 1, WINDOW_TIMER_FLAGS = 0x64, WENTRY_X = 0xC };

/** 80182A94 PSO3_TWindow_MeasureTimeText (34 instructions). Set window flag 1, measure the time text width and store a width-scaled float into window entry 0 at +0xC. */
void port_TWindow_MeasureTimeText(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    /* set flag 1, then measure "000:000" */
    g_w32(ctx, self + WINDOW_TIMER_FLAGS, g_u32(ctx, self + WINDOW_TIMER_FLAGS) | WINDOW_FLAG_1);
    const u32 width = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, WINDOW_TIME_TEMPLATE);
    g_w32(ctx, sp + 0xC, width);
    g_w32(ctx, sp + 8, 0x43300000u);
    set_fpr(ctx, 1, read_f64(ctx, F64_U32_BIAS_803F3848));
    ctx->fpr[0] = read_f64(ctx, sp + 8);
    ctx->ps1[0] = ctx->fpr[0];
    set_fpr(ctx, 31, (float)(ctx->fpr[0] - ctx->fpr[1]));
    /* entry 0 x = 48 - width / 2 (fnmsubs) */
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 0);
    set_fpr(ctx, 1, g_f32(ctx, F32_TIME_WIDTH_SCALE));
    set_fpr(ctx, 0, g_f32(ctx, F32_TIME_WIDTH_BASE));
    double value;
    if (ppc_fma(ctx, ctx->fpr[1], ctx->fpr[31], ctx->fpr[0], true, true, true, &value)) set_fpr(ctx, 0, value);
    write_f32(ctx, entry + WENTRY_X, ctx->fpr[0]);
    ctx->gpr[3] = entry;
    ctx->gpr[31] = saved_r31;
    ctx->fpr[31] = oldf31; ctx->ps1[31] = oldps31;
    port_frame_leave(ctx, 0x30);
}

#define TIMER_TEXT_PREFIX CONST_POOL_BELOW(0x57EC)   /* string that starts the text (a colour code) */
#define TIMER_TEXT_SEPARATOR G_TIMER_TEXT_SEPARATOR            /* the separator between the two numbers */
enum { TIMER_DIGITS = 3, WENTRY_TEXT_LIMIT = 0x20 };

/** 80182C58 PSO3_TWindowTimer_SetTimeText (33 instructions). Formats "<prefix><a:3 digits><sep><b:3 digits>" into the string buffer and sets it as the window entry's text. */
void port_TWindowTimer_SetTimeText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a; ctx->gpr[30] = b;
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 0);
    ctx->gpr[31] = entry;
    /* build the string: prefix, a, separator, b (3 digits each) */
    guest_call(ctx, PSO3_StrBuf_Reset, entry);
    guest_call(ctx, PSO3_StrBuf_Append, TIMER_TEXT_PREFIX);
    guest_call(ctx, PSO3_StrBuf_WriteIntPadded, a, TIMER_DIGITS);
    guest_call(ctx, PSO3_StrBuf_Append, TIMER_TEXT_SEPARATOR);
    const u32 prev = guest_call(ctx, PSO3_StrBuf_WriteIntPadded, b, TIMER_DIGITS);
    /* set it as the entry text and reset its animation */
    const u32 base = guest_call(ctx, PSO3_StrBuf_GetBase, prev);
    guest_call(ctx, PSO3_WEntry_SetText, entry, base, WENTRY_TEXT_LIMIT);
    guest_call(ctx, PSO3_TWindow_ResetF20, entry);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { WINDOW_PARTS = 0x24 };   /* the window parts, updated after the frame is drawn */

/** 80182E54 PSO3_TWindowTimer_Render (20 instructions). Builds the window draw params, draws the timer frame, then updates all window parts. */
void port_TWindowTimer_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 params = guest_call(ctx, PSO3_TWindow_BuildDrawParams_Thunk, self);
    ctx->gpr[31] = params;
    guest_call(ctx, PSO3_TWindowTimer_DrawFrame, self, params);
    guest_call(ctx, PSO3_WinParts_UpdateAll, self, self + WINDOW_PARTS, params);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TChCrLoadAfsTextureReq fields. */
enum {
    AFSREQ_KIND = 0x1C,         /* s32: 0 = streamed through ADXF, 1 = loaded into shared slots */
    AFSREQ_SHARED = 0x34,       /* -> the word the shared load updates */
    AFSREQ_SLOTS = 0x38,        /* u32[AFSREQ_SLOT_COUNT]: the allocated texture blocks */
    AFSREQ_SLOT_COUNT = 0x58,   /* s32 */
    AFSREQ_ADXF = 0x60,         /* the open ADXF file */
    AFSREQ_MASK = 0x6C          /* u32 bit mask cleared in the shared word */
};
enum { ADXF_STAT_READING = 2, AFSREQ_SIZE = 0x194 };

/** 801849F4 PSO3_TChCrLoadAfsTextureReq_Dtor (72 instructions). Resets vtable, closes the ADXF stream, frees the texture slots, clears the load flag, then base dtor and optional heap free; returns self. */
void port_TChCrLoadAfsTextureReq_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self; ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TChCrLoadAfsTextureReq);
        /* streamed load: stop and close the ADXF file */
        if (g_s32(ctx, self + AFSREQ_KIND) == 0 && g_u32(ctx, self + AFSREQ_SLOTS) != 0) {
            if (guest_call(ctx, SDK_ADXF_GetStat, g_u32(ctx, self + AFSREQ_ADXF)) == ADXF_STAT_READING)
                guest_call(ctx, SDK_ADXF_Stop, g_u32(ctx, self + AFSREQ_ADXF));
            guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, self + AFSREQ_ADXF));
            g_w32(ctx, self + AFSREQ_ADXF, 0);
        }
        /* free every allocated texture slot */
        guest_call(ctx, PSO3_TChCrLoadAfsTextureReq_ReleaseLoadSlot, self);
        ctx->gpr[29] = 0; ctx->gpr[26] = 0; ctx->gpr[28] = 0;
        while ((s32)ctx->gpr[26] < g_s32(ctx, self + AFSREQ_SLOT_COUNT)) {
            ctx->gpr[27] = ctx->gpr[29] + AFSREQ_SLOTS;
            const u32 p = g_u32(ctx, self + ctx->gpr[27]);
            if (p != 0) {
                guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);
                g_w32(ctx, self + ctx->gpr[27], ctx->gpr[28]);
            }
            ctx->gpr[26]++;
            ctx->gpr[29] += 4;
        }
        /* shared load: clear our mask bits in the shared word, or set it to 1 when there is no mask */
        if (g_s32(ctx, self + AFSREQ_KIND) == 1) {
            const u32 mask = g_u32(ctx, self + AFSREQ_MASK);
            if (mask != 0) {
                const u32 q = g_u32(ctx, self + AFSREQ_SHARED);
                g_w32(ctx, q, g_u32(ctx, q) & ~mask);
            } else {
                const u32 q = g_u32(ctx, self + AFSREQ_SHARED);
                if (q != 0) g_w32(ctx, q, 1);
            }
        }
        /* base destructor, then free on a positive delete flag */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80184CC0 PSO3_TChCrLoadAfsTextureReq_CreateWithAllocAlt (20 instructions). Allocates 0x194 bytes from the heap and, if that worked, runs Create(obj, a, b) on it; returns the object or 0. */
void port_TChCrLoadAfsTextureReq_CreateWithAllocAlt(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = a; ctx->gpr[31] = b;
    u32 r = guest_call(ctx, PSO3_Heap_Alloc_80134514, AFSREQ_SIZE);
    if (r != 0) r = guest_call(ctx, PSO3_TChCrLoadAfsTextureReq_Create, r, a, b);
    ctx->gpr[3] = r;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define CM_DRAW_ENABLED G_SD_TCMCHAR_STATE   /* non-zero: the character is drawn (the TCMCharacter state) */

/** 80188804 PSO3_TCMCharacter_Render (11 instructions). Draws the character if the global flag is set. */
void port_TCMCharacter_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if ((s32)g_u32(ctx, CM_DRAW_ENABLED) != 0) guest_call(ctx, PSO3_TCMCharacter_DrawCharacter, self);
    port_frame_leave(ctx, 0x10);
}

/** helper for 80191AE0: allocate a 0x444 model object and load it by name. */

#define CM_CONFIG G_CHCR_OBJECT_STATE_8057D038      /* -> the character-creation config (+0x3E / +0x40 selections, +0x48 proportion morph) */
#define CM_MORPH_A G_CM_MORPH_A     /* settings copied from the table for scale 4 */
#define CM_MORPH_B G_CM_MORPH_B
#define CM_MORPH_C G_CM_MORPH_C     /* settings for scale 3 (applied once it is non-zero) */
#define CM_TABLE_A G_CMCHAR_TINT_TABLE             /* 8 bytes per selection, value at +4 (lis -0x7fb3; addi 0x4b28) */
#define CM_TABLE_B G_CMCHAR_PART_TABLE
#define CM_TABLE_C G_CMCHAR_MODEL_TABLE
enum { CM_CFG_SEL_C = 0x3E, CM_CFG_SEL_AB = 0x40, CM_CFG_PROPORTION = 0x48, CM_SCALE_A = 4, CM_SCALE_C = 3, CM_TABLE_ROW_SHIFT = 3 };

/** 801888C0 PSO3_CharCreate_UpdateMorphAndLoadParts (50 instructions). Requests the part load, refreshes the small-data morph settings by scale (3 or 4), blends the proportion morph and advances the motion. */
void port_CharCreate_UpdateMorphAndLoadParts(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 scale = guest_call(ctx, PSO3_Player_GetScaleOrMinus1, self);
    ctx->gpr[30] = scale;
    /* ask for the part load for the current scale */
    guest_call(ctx, PSO3_TCMCharacter_RequestPartLoad, scale);
    /* scale 4: refresh both morph settings from their tables; scale 3: refresh the third (once set) */
    if ((s32)scale == CM_SCALE_A) {
        const u32 cfg = g_u32(ctx, CM_CONFIG);
        const u32 idx = (u32)(s32)g_s16(ctx, cfg + CM_CFG_SEL_AB) << CM_TABLE_ROW_SHIFT;
        const u32 v1 = g_u32(ctx, CM_TABLE_A + idx + 4);
        const u32 v2 = g_u32(ctx, CM_TABLE_B + idx + 4);
        g_w32(ctx, CM_MORPH_A, v1);
        g_w32(ctx, CM_MORPH_B, v2);
    } else if ((s32)scale == CM_SCALE_C) {
        if (g_u32(ctx, CM_MORPH_C) != 0) {
            const u32 cfg = g_u32(ctx, CM_CONFIG);
            const u32 idx = (u32)(s32)g_s16(ctx, cfg + CM_CFG_SEL_C) << CM_TABLE_ROW_SHIFT;
            const u32 v = g_u32(ctx, CM_TABLE_C + idx + 4);
            g_w32(ctx, CM_MORPH_C, v);
            guest_call(ctx, PSO3_NetConfig_BuildSettingsFlagsAlt_Thunk2, cfg, v);
        }
    }
    /* blend the proportion morph and advance the motion */
    guest_call(ctx, PSO3_ChrCreate_BlendProportionMorph, g_u32(ctx, CM_CONFIG) + CM_CFG_PROPORTION);
    guest_call(ctx, PSO3_TObjMotion_AdvanceMotion_800A0BAC, self);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define CM_ICON_SCALE SMALL_DATA(-0x74B8)    /* f32, reset to 1.0 */
#define CM_ICON_SET SMALL_DATA(-0x4E94)      /* icon set index 0..4 (1 when out of range) */
#define CM_ICON_OBJ SMALL_DATA(-0x4E98)      /* -> the icon object */
#define CM_ICON_PVM_TABLE G_CM_ICON_PVM_TABLE        /* u32[5]: the PVM file name of each icon set (lis -0x7fba; addi 0x4ff0) */
#define CM_ICON_PVM_TEXLIST G_CM_ICON_PVM_TEXLIST      /* the texture list the PVM is loaded into (lis -0x7fba; addi 0x3198) */
#define F32_ONE_CM CONST_POOL_BELOW(0x5774)  /* f32 1.0 */
enum { CM_ICON_SET_COUNT = 5, CM_ICON_SET_DEFAULT = 1 };

/** 80189980 PSO3_TObjCMIcon_CreateWithPvm (29 instructions). Resets the icon scale, clamps the icon set index to 0..4 (else 1), creates the icon object and loads the matching PVM texture file. */
void port_TObjCMIcon_CreateWithPvm(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const float f0 = g_f32(ctx, F32_ONE_CM);
    set_fpr(ctx, 0, f0);
    const u32 sel = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    /* reset the scale and take the icon set from the font mode (0..4, else 1) */
    write_f32(ctx, CM_ICON_SCALE, f0);
    g_w32(ctx, CM_ICON_SET, sel);
    if ((s32)sel < 0 || (s32)sel >= CM_ICON_SET_COUNT) g_w32(ctx, CM_ICON_SET, CM_ICON_SET_DEFAULT);
    guest_call(ctx, PSO3_Table_ApplySeven);
    /* create the icon object and load the PVM of the chosen set */
    const u32 icon = guest_call(ctx, PSO3_TObjCMIcon_Create, g_u32(ctx, G_SD_TASK_PARENT_5050));
    g_w32(ctx, CM_ICON_OBJ, icon);
    const u32 slot = g_u32(ctx, CM_ICON_SET) << 2;
    const u32 pvm = g_u32(ctx, CM_ICON_PVM_TABLE + slot);
    guest_call(ctx, PSO3_psoLoadTexturePvmFile, pvm, CM_ICON_PVM_TEXLIST);
    port_frame_leave(ctx, 0x10);
}

/* Character-making proportion preview: three coloured strips. */
enum { CMPROP_SCALE = 0x28, CMPROP_OBJ = 0x1C, CMPROP_OBJ_X0 = 0x48, CMPROP_OBJ_X1 = 0x4C };
enum { CMPROP_STK_ALPHA_A = 8, CMPROP_STK_ALPHA_B = 0x10, CMPROP_STRIP_VERTS = 4 };
#define CMPROP_COLOR_BUF G_CMPROP_COLOR_BUF    /* the strip colour/vertex buffer (lis -0x7fb3; addi 0x4bf8) */
#define CMPROP_STRIP_A G_CMPROP_STRIP_A      /* the first strip's description (lis -0x7fba; addi 0x5678) */
#define CMPROP_STRIP_B G_CMPROP_STRIP_B      /* the second and third strips' description (lis -0x7fba; addi 0x5688) */
enum { CMPROP_STRIP_COLOR_ARG = 5, CMPROP_STRIP_LINES_ARG = 6 };
#define F32_32_0 CONST_POOL_BELOW(0x5694)        /* f32 32.0 */
#define F32_NEG_2_0 CONST_POOL_BELOW(0x5690)     /* f32 -2.0 */
#define F32_64_0 CONST_POOL_BELOW(0x568C)        /* f32 64.0 */
#define F32_0_5_CMPROP CONST_POOL_BELOW(0x567C)  /* f32 0.5 */
#define F32_2_0_CMPROP CONST_POOL_BELOW(0x5680)  /* f32 2.0 */
#define F32_75_0 CONST_POOL_BELOW(0x5684)        /* f32 75.0 */
#define F32_320_0 CONST_POOL_BELOW(0x5688)       /* f32 320.0 */
#define F32_150_0 CONST_POOL_BELOW(0x5674)       /* f32 150.0 */
#define F32_240_0 CONST_POOL_BELOW(0x5678)       /* f32 240.0 */
#define F32_330_0 CONST_POOL_BELOW(0x5670)       /* f32 330.0 */
#define F32_230_0 CONST_POOL_BELOW(0x566C)       /* f32 230.0 */
#define F32_410_0 CONST_POOL_BELOW(0x5668)       /* f32 410.0 */

/** 8018B3E0 PSO3_TObjCMProportion_Render (104 instructions). Draw three coloured strips (alpha from scale^2) with computed rect corners, then the lines/tri-strip overlay. */
void port_TObjCMProportion_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + 0x30, 31);
    ctx->gpr[31] = self;
    /* strip 1: alpha = 32 * scale^2 converted to an int, the same colour (alpha, 0xFF, 0xFFFF) in all four vertices */
    set_fpr(ctx, 1, g_f32(ctx, self + CMPROP_SCALE));
    const u32 buf = CMPROP_COLOR_BUF;
    ctx->gpr[30] = buf;
    set_fpr(ctx, 0, g_f32(ctx, F32_32_0));
    set_fpr(ctx, 31, (float)(ctx->fpr[1] * ctx->fpr[1]));
    set_fpr(ctx, 1, g_f32(ctx, F32_NEG_2_0));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
    u64 bits = 0;
    ppc_fctiw(ctx, ctx->fpr[0], true, &bits);
    g_w32(ctx, sp + 8, (u32)(bits >> 32));
    g_w32(ctx, sp + 12, (u32)bits);
    u32 color = (g_u32(ctx, sp + 0xC) << 24) | 0x00FF0000u | 0xFFFFu;
    g_w32(ctx, buf + 0xC, color);
    g_w32(ctx, buf + 8, color);
    g_w32(ctx, buf + 4, color);
    g_w32(ctx, buf + 0, color);
    ctx->gpr[0] = color;
    guest_call(ctx, PSO3_Gfx_DrawColoredStripRGBA, CMPROP_STRIP_A, 4, 5, buf);

    /* strip 2: its colour alpha from the same scale, corners placed from the two object values (+0x48 / +0x4C) */

    set_fpr(ctx, 0, g_f32(ctx, F32_64_0));
    set_fpr(ctx, 7, g_f32(ctx, F32_0_5_CMPROP));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
    set_fpr(ctx, 8, g_f32(ctx, F32_2_0_CMPROP));
    set_fpr(ctx, 9, g_f32(ctx, F32_75_0));
    const u32 p29 = buf + 0x10;
    ctx->gpr[29] = p29;
    set_fpr(ctx, 5, g_f32(ctx, F32_320_0));
    bits = 0;
    ppc_fctiw(ctx, ctx->fpr[0], true, &bits);
    set_fpr(ctx, 2, g_f32(ctx, F32_150_0));
    set_fpr(ctx, 3, g_f32(ctx, F32_240_0));
    set_fpr(ctx, 1, g_f32(ctx, F32_NEG_2_0));
    g_w32(ctx, sp + 0x10, (u32)(bits >> 32));
    g_w32(ctx, sp + 0x14, (u32)bits);
    set_fpr(ctx, 0, g_f32(ctx, F32_330_0));
    color = (g_u32(ctx, sp + 0x14) << 24) | 0x00FF0000u | 0xFFFFu;
    g_w32(ctx, buf + 0x3C, color);
    g_w32(ctx, buf + 0x38, color);
    g_w32(ctx, buf + 0x34, color);
    g_w32(ctx, buf + 0x30, color);
    ctx->gpr[0] = color;
    const u32 obj = g_u32(ctx, self + CMPROP_OBJ);
    ctx->gpr[6] = obj;
    set_fpr(ctx, 6, g_f32(ctx, obj + CMPROP_OBJ_X0));
    set_fpr(ctx, 4, g_f32(ctx, obj + CMPROP_OBJ_X1));
    set_fpr(ctx, 6, (float)(ctx->fpr[6] - ctx->fpr[7]));
    set_fpr(ctx, 4, (float)(ctx->fpr[4] - ctx->fpr[7]));
    write_f32(ctx, p29 + 0xC, ctx->fpr[2]);
    write_f32(ctx, p29 + 4, ctx->fpr[2]);
    set_fpr(ctx, 6, (float)(ctx->fpr[8] * ctx->fpr[6]));
    set_fpr(ctx, 2, (float)(ctx->fpr[8] * ctx->fpr[4]));
    write_f32(ctx, p29 + 0x1C, ctx->fpr[0]);
    fmadds_to_fpr(ctx, 4, 9, 6, 5);
    fmadds_to_fpr(ctx, 31, 9, 2, 3);
    write_f32(ctx, p29 + 0x14, ctx->fpr[0]);
    set_fpr(ctx, 0, (float)(ctx->fpr[4] - ctx->fpr[8]));
    set_fpr(ctx, 2, (float)(ctx->fpr[8] + ctx->fpr[4]));
    write_f32(ctx, buf + 0x10, ctx->fpr[0]);
    write_f32(ctx, p29 + 8, ctx->fpr[2]);
    write_f32(ctx, p29 + 0x10, ctx->fpr[2]);
    write_f32(ctx, p29 + 0x18, ctx->fpr[0]);
    guest_call(ctx, PSO3_Gfx_DrawColoredStripRGBA, CMPROP_STRIP_B, 4, 6, obj);

    set_fpr(ctx, 1, g_f32(ctx, F32_2_0_CMPROP));
    set_fpr(ctx, 2, g_f32(ctx, F32_230_0));
    set_fpr(ctx, 3, (float)(ctx->fpr[31] - ctx->fpr[1]));
    set_fpr(ctx, 0, g_f32(ctx, F32_410_0));
    set_fpr(ctx, 4, (float)(ctx->fpr[1] + ctx->fpr[31]));
    write_f32(ctx, p29 + 8, ctx->fpr[2]);
    set_fpr(ctx, 1, g_f32(ctx, F32_NEG_2_0));
    write_f32(ctx, p29 + 4, ctx->fpr[3]);
    write_f32(ctx, p29 + 0xC, ctx->fpr[4]);
    write_f32(ctx, buf + 0x10, ctx->fpr[2]);
    write_f32(ctx, p29 + 0x14, ctx->fpr[4]);
    write_f32(ctx, p29 + 0x1C, ctx->fpr[3]);
    write_f32(ctx, p29 + 0x18, ctx->fpr[0]);
    write_f32(ctx, p29 + 0x10, ctx->fpr[0]);
    /* strip 3 (the same description, new corners), then the lines and triangle strip overlay at the scale */
    const u32 r3 = guest_call(ctx, PSO3_Gfx_DrawColoredStripRGBA, CMPROP_STRIP_B, 4, 6, obj);
    set_fpr(ctx, 1, g_f32(ctx, self + CMPROP_SCALE));
    guest_call(ctx, PSO3_Gfx_DrawLinesAndTriStrip, r3);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->fpr[31] = oldf31;
    ctx->ps1[31] = oldps31;
    port_frame_leave(ctx, 0x40);
}

/* Assign menu (character-making): pages of overlay rows. */
enum { ASSIGN_TOTAL_ROWS = 0x30, ASSIGN_SCALE = 0x40, ASSIGN_ROWS_PER_PAGE = 0x44, ASSIGN_PAGE_COUNT = 0x4C, ASSIGN_PAGE_OFFSET = 0x58 };
enum { ASSIGN_STK_POINT = 8, ASSIGN_STK_BIAS = 0x10, ASSIGN_OVERLAY_ROW = 0x1F, ASSIGN_OVERLAY_PAGE_BASE = 0x14 };
#define ASSIGN_OVERLAY_MATERIAL_ROW G_ASSIGN_OVERLAY_MATERIAL_ROW     /* the row material (lis -0x7fc0; addi 0x7d20) */
#define ASSIGN_OVERLAY_MATERIAL_END G_ASSIGN_OVERLAY_MATERIAL_END     /* the closing segment material (lis -0x7fc0; addi 0x7d28) */
#define F64_S32_BIAS_80407E10 G_AUTOMK_I2D_MAGIC           /* f64 2^52 + 2^31: int-to-float bias */
#define F32_ASSIGN_K1 CONST_POOL_BELOW(0x55F4)      /* f32 0.4 */
#define F32_ASSIGN_EPS CONST_POOL_BELOW(0x55F0)     /* f32 1e-5: below this the rows are skipped */
#define F32_ASSIGN_ZERO CONST_POOL_BELOW(0x56B4)    /* f32 0.0 */
#define F32_ASSIGN_ONE CONST_POOL_BELOW(0x56D4)     /* f32 1.0 */
#define F32_ASSIGN_22 CONST_POOL_BELOW(0x55E8)      /* f32 22.0 */
#define F32_ASSIGN_84 CONST_POOL_BELOW(0x55EC)      /* f32 84.0 */
#define F32_ASSIGN_NEG_20 CONST_POOL_BELOW(0x55E0)  /* f32 -20.0 */
#define F32_ASSIGN_168 CONST_POOL_BELOW(0x55E4)     /* f32 168.0 */
#define F32_ASSIGN_NEG_22 CONST_POOL_BELOW(0x55DC)  /* f32 -22.0 */
#define F32_ASSIGN_124 CONST_POOL_BELOW(0x56CC)     /* f32 124.0 */
#define F32_ASSIGN_20 CONST_POOL_BELOW(0x55D8)      /* f32 20.0 */
#define F32_ASSIGN_148 CONST_POOL_BELOW(0x56AC)     /* f32 148.0 */
#define F32_ASSIGN_ROW_STEP CONST_POOL_BELOW(0x5624)    /* f32 17.0: y distance between rows */
#define F32_ASSIGN_NEG_3_0625 CONST_POOL_BELOW(0x55D4)  /* f32 -3.0625 */
#define F32_ASSIGN_10 CONST_POOL_BELOW(0x55D0)      /* f32 10.0 */
#define F32_ASSIGN_5 CONST_POOL_BELOW(0x55CC)       /* f32 5.0 */

/** 8018CDC0 PSO3_TObjCMAssignMenu_DrawPageRows (121 instructions). Draw the overlay rows of each menu page (a gap-spaced run of row segments plus a closing segment) while the menu scale is positive. */
void port_TObjCMAssignMenu_DrawPageRows(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double of28 = ctx->fpr[28], op28 = ctx->ps1[28], of29 = ctx->fpr[29], op29 = ctx->ps1[29];
    const double of30 = ctx->fpr[30], op30 = ctx->ps1[30], of31 = ctx->fpr[31], op31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[31] = self;
    /* only when the menu has more than one page: scale the squared menu scale times 0.4 must exceed a small epsilon */
    if ((s32)g_u32(ctx, self + ASSIGN_PAGE_COUNT) != 1) {
        set_fpr(ctx, 2, g_f32(ctx, self + ASSIGN_SCALE));
        set_fpr(ctx, 1, g_f32(ctx, F32_ASSIGN_K1));
        set_fpr(ctx, 0, g_f32(ctx, F32_ASSIGN_EPS));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
        set_fpr(ctx, 29, (float)(ctx->fpr[2] * ctx->fpr[1]));
        if (!(ctx->fpr[29] <= ctx->fpr[0])) { /* fcmpo f29,f0; cror eq,lt,eq; beq exit */
            ctx->gpr[3] = G_INITIAL_STACK; /* lis -0x7fc0 */
            set_fpr(ctx, 31, g_f32(ctx, F32_ASSIGN_ZERO));
            ctx->fpr[30] = ctx->ps1[30] = read_f64(ctx, F64_S32_BIAS_80407E10);
            u32 page = 0;
            ctx->gpr[28] = 0;
            ctx->gpr[29] = 0x43300000u;
            for (;;) {
                /* one pass per page; the last page only holds the remaining rows */
                const s32 count = (s32)g_u32(ctx, self + ASSIGN_PAGE_COUNT);
                if (!((s32)page < count)) break;
                ctx->gpr[3] = page ^ 0x80000000u;
                g_w32(ctx, sp + 0x14, page ^ 0x80000000u);
                const u32 perPage = g_u32(ctx, self + ASSIGN_ROWS_PER_PAGE);
                g_w32(ctx, sp + 0x10, 0x43300000u);
                set_fpr(ctx, 0, g_f32(ctx, self + ASSIGN_PAGE_OFFSET));
                u32 rows = perPage;
                ctx->gpr[27] = rows;
                ctx->fpr[1] = ctx->ps1[1] = read_f64(ctx, sp + 0x10);
                set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[30]));
                set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
                if ((s32)page == count - 1) {
                    ctx->gpr[3] = page * perPage;
                    rows = g_u32(ctx, self + ASSIGN_TOTAL_ROWS) - page * perPage;
                    ctx->gpr[27] = rows;
                }
                /* draw only if the page offset differs from the neutral value; the start point depends on which side it lies */
                if (ctx->fpr[31] != ctx->fpr[1]) { /* fcmpu f31,f1; beq skip */
                    if (ctx->fpr[1] < ctx->fpr[31]) {
                        set_fpr(ctx, 0, g_f32(ctx, F32_ASSIGN_ONE));
                        set_fpr(ctx, 3, g_f32(ctx, F32_ASSIGN_22));
                        set_fpr(ctx, 4, (float)(ctx->fpr[0] - ctx->fpr[1]));
                        set_fpr(ctx, 2, g_f32(ctx, F32_ASSIGN_84));
                        set_fpr(ctx, 1, g_f32(ctx, F32_ASSIGN_NEG_20));
                        set_fpr(ctx, 0, g_f32(ctx, F32_ASSIGN_168));
                        fmadds_to_fpr(ctx, 2, 3, 4, 2);
                        fmadds_to_fpr(ctx, 0, 1, 4, 0);
                        write_f32(ctx, sp + 8, ctx->fpr[2]);
                        write_f32(ctx, sp + 0xC, ctx->fpr[0]);
                    } else if (ctx->fpr[1] > ctx->fpr[31]) {
                        set_fpr(ctx, 0, g_f32(ctx, F32_ASSIGN_ONE));
                        set_fpr(ctx, 3, g_f32(ctx, F32_ASSIGN_NEG_22));
                        set_fpr(ctx, 4, (float)(ctx->fpr[0] + ctx->fpr[1]));
                        set_fpr(ctx, 2, g_f32(ctx, F32_ASSIGN_124));
                        set_fpr(ctx, 1, g_f32(ctx, F32_ASSIGN_20));
                        set_fpr(ctx, 0, g_f32(ctx, F32_ASSIGN_148));
                        fmadds_to_fpr(ctx, 2, 3, 4, 2);
                        fmadds_to_fpr(ctx, 0, 1, 4, 0);
                        write_f32(ctx, sp + 8, ctx->fpr[2]);
                        write_f32(ctx, sp + 0xC, ctx->fpr[0]);
                    }
                    /* one overlay segment per row, stepping the y of the start point by 17 */
                    ctx->gpr[3] = G_INITIAL_STACK; /* lis -0x7fc0 */
                    set_fpr(ctx, 28, g_f32(ctx, F32_ASSIGN_ROW_STEP));
                    ctx->gpr[30] = ASSIGN_OVERLAY_MATERIAL_ROW;
                    ctx->gpr[26] = 0;
                    for (u32 k = 0; (s32)k < (s32)rows; k++) {
                        set_fpr(ctx, 2, ctx->fpr[29]);
                        set_fpr(ctx, 1, g_f32(ctx, F32_ASSIGN_NEG_3_0625));
                        guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterial_Thunk2, ASSIGN_OVERLAY_ROW, sp + ASSIGN_STK_POINT, ASSIGN_OVERLAY_MATERIAL_ROW);
                        set_fpr(ctx, 0, g_f32(ctx, sp + 8));
                        ctx->gpr[26] = k + 1;
                        set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[28]));
                        write_f32(ctx, sp + 8, ctx->fpr[0]);
                    }
                    /* the closing segment of the page, then the next page */
                    set_fpr(ctx, 4, g_f32(ctx, sp + 8));
                    ctx->gpr[3] = G_INITIAL_STACK; /* lis -0x7fc0 */
                    set_fpr(ctx, 1, g_f32(ctx, F32_ASSIGN_10));
                    set_fpr(ctx, 3, g_f32(ctx, sp + 0xC));
                    set_fpr(ctx, 2, ctx->fpr[29]);
                    set_fpr(ctx, 4, (float)(ctx->fpr[4] + ctx->fpr[1]));
                    set_fpr(ctx, 0, g_f32(ctx, F32_ASSIGN_5));
                    set_fpr(ctx, 1, g_f32(ctx, F32_ASSIGN_NEG_3_0625));
                    set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
                    write_f32(ctx, sp + 8, ctx->fpr[4]);
                    write_f32(ctx, sp + 0xC, ctx->fpr[0]);
                    guest_call(ctx, PSO3_Gfx_DrawFullScreenOverlayWithMaterial_Thunk2, page + ASSIGN_OVERLAY_PAGE_BASE, sp + ASSIGN_STK_POINT, ASSIGN_OVERLAY_MATERIAL_END);
                }
                page++;
                ctx->gpr[28] = page;
            }
        }
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->fpr[28] = of28; ctx->ps1[28] = op28; ctx->fpr[29] = of29; ctx->ps1[29] = op29;
    ctx->fpr[30] = of30; ctx->ps1[30] = op30; ctx->fpr[31] = of31; ctx->ps1[31] = op31;
    port_frame_leave(ctx, 0x70);
}

#define CM_MENU_STATE G_CMM_MODE_GLOBAL   /* menu state; 0 and 1 allow the stick to rotate the model */
#define F32_STICK_DEADZONE CONST_POOL_BELOW(0x5558)   /* f32 0.05: the stick delta must exceed this */
#define F32_STICK_TO_ANGLE CONST_POOL_BELOW(0x5554)   /* f32 1092.0: angle units per stick unit */
enum { CMMENU_STK_ANGLE = 8, CMMENU_MAX_STATE = 2 };

/** 8018E7D0 PSO3_TObjCMMainMenu_UpdateModelRotateByStick (35 instructions). While the menu state is 0 or 1 and the stick delta (X - Y) exceeds a threshold, rotates the menu model by delta * scale. */
void port_TObjCMMainMenu_UpdateModelRotateByStick(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const double s31_0 = ctx->fpr[31], s31_1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + 0x10, 31);
    if (guest_call(ctx, PSO3_Global_Check4ed0Is1) != 0) {
        const s32 state = g_s32(ctx, CM_MENU_STATE);
        if (state >= 0 && state < CMMENU_MAX_STATE) {
            /* stick delta = X - Y */
            guest_call(ctx, PSO3_TObjCMMainMenu_GetStickY);
            ctx->fpr[31] = ctx->fpr[1];
            guest_call(ctx, PSO3_TObjCMMainMenu_GetStickX);
            set_fpr(ctx, 31, (float)(ctx->fpr[1] - ctx->fpr[31]));
            ctx->fpr[1] = ctx->fpr[31];
            guest_call(ctx, PSO3_fabsf_80013FE8);
            set_fpr(ctx, 0, g_f32(ctx, F32_STICK_DEADZONE));
            /* beyond the dead zone: rotate the model by delta * 1092 (converted to an int angle) */
            if (ctx->fpr[1] > ctx->fpr[0]) {
                set_fpr(ctx, 0, g_f32(ctx, F32_STICK_TO_ANGLE));
                set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
                q61_g1_fctiwz(ctx, 0);
                q61_g1_stfd(ctx, sp + CMMENU_STK_ANGLE, 0);
                guest_call(ctx, PSO3_TObjCMMainMenu_AddModelRotation, g_u32(ctx, sp + CMMENU_STK_ANGLE + 4));
            }
        }
    }
    q61_g1_fpr_back(ctx, 31, s31_0, s31_1);
    port_frame_leave(ctx, 0x20);
}

#define FISH_MODEL_TABLE G_FISH_MODEL_TABLE    /* the model file names, 0x30 bytes each (lis -0x7fba; addi 0x5b78) */
enum { FISH_SCENE_FIRST = 0xF, FISH_SCENE_RANGE = 0x13 };

/** 80191AE0 PSO3_SysInit_FishModel_Init (100 instructions). Picks a fish model by current scene sub-id (jump table) and loads it into the global. */
void port_SysInit_FishModel_Init(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 base = FISH_MODEL_TABLE;
    ctx->gpr[31] = base;
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    const u32 idx = sub - FISH_SCENE_FIRST;
    u32 kind = 0, off = 0x20;
    /* the scene sub-id picks the fish kind and the file in the table (default: kind 0, entry +0x20) */
    if (idx <= FISH_SCENE_RANGE) {
        switch (sub) {  /* jump table at 0x80465C9C */
        case 24: kind = 1; off = 0x50; break;
        case 27: case 34: kind = 2; off = 0x80; break;
        case 28: kind = 3; off = 0xB0; break;
        case 29: kind = 4; off = 0xE0; break;
        default: break;
        }
    }
    /* allocate the model object and load it into the global */
    q61_g3_fish(ctx, kind, base, off);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { MOTIONSET_VTABLE = 8 };
#define VTABLE_TPlyMotionSetIface_BASE G_VTABLE_TPLY_MOTION_SET_IFACE_BASE   /* the base vtable the object ends on (lis -0x7fba; addi 0x63c0) */
#define SYSFREE_ARG_BLOCK G_SYSFREE_ARG_BLOCK                /* lis -0x7fba */

/** 801959C0 PSO3_TPlyMotionSetIface_Dtor (22 instructions). Resets vtable, frees via the SysFree thunk, optionally returns the block to the game heap; returns self. */
void port_TPlyMotionSetIface_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + MOTIONSET_VTABLE, VTABLE_TPlyMotionSetIface_BASE);
        /* free through the SysFree thunk, then return the block to the game heap on a positive delete flag */
        guest_call(ctx, PSO3_SysFree_Thunk32, self, 0xFFFFFFFFu, SYSFREE_ARG_BLOCK);
        if ((s16)flag > 0) guest_call(ctx, PSO3_TPlyOnCountOver_FreeToGameHeap, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define INDIRECT_SLOTS G_INDIRECT_ASSET_PTRS      /* u32[8]: the eight slot buffers (lis -0x7fb3; addi 0x4ca8) */
#define INDIRECT_FILE SMALL_DATA(-0x7408)   /* the file read into the slots */
enum { INDIRECT_SLOT_COUNT = 8, INDIRECT_SLOT_SIZE = 0x1020, INDIRECT_FILE_SIZE = 0x8100 };   /* 8 * 0x1020 = 0x8100 */

/** 801973EC PSO3_Indirect_LoadAssets (81 instructions). Allocate eight 0x1020-byte slots (freeing all if any fails), read the 0x8100-byte file, split it into the slots and run the follow-up loaders. */
void port_Indirect_LoadAssets(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 table = INDIRECT_SLOTS;
    for (u32 i = 0; i < INDIRECT_SLOT_COUNT; i++) g_w32(ctx, table + i * 4, 0);
    /* allocate the eight slot buffers; if any allocation fails, free them all */
    u32 failed = 0;
    ctx->gpr[29] = table;
    for (u32 i = 0; (s32)i < INDIRECT_SLOT_COUNT; i++) {
        const u32 mem = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, INDIRECT_SLOT_SIZE);
        g_w32(ctx, table + i * 4, mem);
        if (g_u32(ctx, table + i * 4) == 0) failed = 1;
    }
    ctx->gpr[28] = failed;
    if (failed != 0) {
        for (u32 i = 0; (s32)i < INDIRECT_SLOT_COUNT; i++) {
            ctx->gpr[3] = g_u32(ctx, table + i * 4);
            if (ctx->gpr[3] != 0) {
                guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, ctx->gpr[3]);
                g_w32(ctx, table + i * 4, 0);
            }
        }
        ctx->gpr[28] = INDIRECT_SLOT_COUNT;
    }
    /* read the whole file into one buffer, split it across the slots, free the buffer, then run the follow-up loaders */
    u32 buf = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, INDIRECT_FILE_SIZE);
    ctx->gpr[29] = buf;
    if (buf != 0) {
        const u32 base = buf;
        ctx->gpr[28] = base;
        const u32 got = guest_call(ctx, PSO3_File_Read_8004D528, g_u32(ctx, INDIRECT_FILE), buf);
        if (got == INDIRECT_FILE_SIZE) {
            ctx->gpr[30] = table;
            for (u32 i = 0; (s32)i < INDIRECT_SLOT_COUNT; i++) {
                ctx->gpr[31] = i * 4;
                guest_call(ctx, SDK_memmove, g_u32(ctx, table + i * 4), buf, INDIRECT_SLOT_SIZE);
                ctx->gpr[27] = i + 1;
                buf += INDIRECT_SLOT_SIZE;
                ctx->gpr[29] = buf;
            }
            if (base != 0) guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, base);
            guest_call(ctx, PSO3_IndirectInfo_Load);
            guest_call(ctx, PSO3_StaticInit_Clear6);
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { PATHOBJ_POS_A = 0x90, PATHOBJ_POS_B = 0x94, PATHOBJ_VT_CHECK = 0x28, PATHOBJ_VT_DRAW = 0x38 };

/** 8019C664 PSO3_TObjPathObj_Render (27 instructions). Unless the draw-line controller is 1, call virtual +0x28 with (f1,f2)=(+0x90,+0x94); when it returns non-zero call virtual +0x38. */
void port_TObjPathObj_Render_q61(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance, self) != 1) {
        /* virtual +0x28 (with the two floats) says whether to draw; if so call virtual +0x38 */
        set_fpr(ctx, 1, g_f32(ctx, self + PATHOBJ_POS_A));
        set_fpr(ctx, 2, g_f32(ctx, self + PATHOBJ_POS_B));
        ctx->gpr[12] = g_u32(ctx, self + OBJ_VTABLE);
        u32 method = g_u32(ctx, ctx->gpr[12] + PATHOBJ_VT_CHECK);
        ctx->gpr[12] = method; ctx->ctr = method;
        if (guest_call(ctx, method, self) != 0) {
            ctx->gpr[12] = g_u32(ctx, self + OBJ_VTABLE);
            method = g_u32(ctx, ctx->gpr[12] + PATHOBJ_VT_DRAW);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, self);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TAdFadeGC fields and draw parameters. */
enum { FADE_MODE = 0x28, FADE_X = 0x20, FADE_COLOR = 0x30 };   /* s32 mode (0 stripes, 1 and 2 one quad); f32; u32 RGBA */
enum { FADE_STK_VERTS = 0x28, FADE_STK_COLORS = 8, FADE_STK_VERT_PTR = 0x18, FADE_STK_COLOR_PTR = 0x1C, FADE_STK_STRIPE_BIAS = 0x48 };
enum { FADE_STRIPES = 0x78, FADE_STRIPE_COLOR_A = 0x0FFFFFFF, FADE_BLEND_SRC = 0, FADE_BLEND_DST = 1 };
#define FADE_STRIPE_STATE SMALL_DATA(-0x4D54)   /* u8: the first-draw constant below is set */
#define FADE_STRIPE_SIZE SMALL_DATA(-0x4D58)    /* f32 -1.0, set on the first draw */
#define F64_U32_BIAS_80412298 G_F64_U32_BIAS_80412298       /* f64 2^52: unsigned int-to-float bias */
#define F32_FADE_ZERO CONST_POOL_BELOW(0x5180)  /* f32 0.0 */
#define F32_FADE_STRIPE_STEP CONST_POOL_BELOW(0x517C)   /* f32 8.0: y distance between the stripes */
#define F32_FADE_SCREEN_W CONST_POOL_BELOW(0x5178)      /* f32 640.0 */
#define F32_FADE_STRIPE_H CONST_POOL_BELOW(0x5174)      /* f32 4.0: stripe height */
#define F32_FADE_NEG_ONE CONST_POOL_BELOW(0x5170)       /* f32 -1.0 */
#define F32_FADE_SCREEN_H CONST_POOL_BELOW(0x516C)      /* f32 480.0 */

/** 801A01CC PSO3_TAdFadeGC_Draw (159 instructions). Fade overlay: mode 0 draws 0x78 2D line strips with a sliding offset, modes 1 and 2 draw one coloured quad strip from the colour at +0x30. */
void port_TAdFadeGC_Draw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    double sf[5], sp1[5];
    for (int i = 0; i < 5; i++) { sf[i] = ctx->fpr[27 + i]; sp1[i] = ctx->ps1[27 + i]; }
    const u32 sp = port_frame_enter(ctx, 0xB0);
    g_w32(ctx, sp + FADE_STK_VERT_PTR, sp + 0x28);
    g_w32(ctx, sp + FADE_STK_COLOR_PTR, sp + 8);
    g_w32(ctx, sp + 0x20, 0);
    g_w32(ctx, sp + 0x24, 4);
    ctx->gpr[28] = self;
    const s32 mode = g_s32(ctx, self + FADE_MODE);
    /* mode 0: 120 horizontal stripes, each a 4-point line strip with a sliding offset (additive blending) */
    if (mode == 0) {
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 0xB);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 4);
        set_fpr(ctx, 27, g_f32(ctx, F32_FADE_ZERO));
        ctx->gpr[31] = FADE_STRIPE_COLOR_A;   /* lis 0x1000; addi -1 */
        set_fpr(ctx, 28, g_f32(ctx, F32_FADE_STRIPE_STEP));
        ctx->gpr[29] = 0;
        ctx->fpr[29] = read_f64(ctx, F64_U32_BIAS_80412298);
        ctx->gpr[30] = 0x43300000u;
        set_fpr(ctx, 30, g_f32(ctx, F32_FADE_SCREEN_W));
        set_fpr(ctx, 31, g_f32(ctx, F32_FADE_STRIPE_H));
        do {
            g_w32(ctx, sp + 0x4C, ctx->gpr[29]);
            g_w32(ctx, sp + 0x48, ctx->gpr[30]);
            u32 pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
            set_fpr(ctx, 0, read_f64(ctx, sp + 0x48));
            write_f32(ctx, pos + 0, ctx->fpr[27]);
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[29]));
            pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
            set_fpr(ctx, 1, (float)(ctx->fpr[28] * ctx->fpr[0]));
            write_f32(ctx, pos + 4, ctx->fpr[1]);
            set_fpr(ctx, 2, (float)(ctx->fpr[31] + ctx->fpr[1]));
            u32 col = g_u32(ctx, sp + FADE_STK_COLOR_PTR);
            g_w32(ctx, col + 0, ctx->gpr[31]);
            set_fpr(ctx, 0, g_f32(ctx, self + FADE_X));
            pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
            write_f32(ctx, pos + 8, ctx->fpr[0]);
            pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
            write_f32(ctx, pos + 0xC, ctx->fpr[1]);
            col = g_u32(ctx, sp + FADE_STK_COLOR_PTR);
            g_w32(ctx, col + 4, 0xFFFFFFFFu);
            pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
            write_f32(ctx, pos + 0x10, ctx->fpr[30]);
            pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
            write_f32(ctx, pos + 0x14, ctx->fpr[2]);
            col = g_u32(ctx, sp + FADE_STK_COLOR_PTR);
            g_w32(ctx, col + 8, 0xFFFFFFFFu);
            set_fpr(ctx, 0, g_f32(ctx, self + FADE_X));
            pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
            set_fpr(ctx, 0, (float)(ctx->fpr[30] - ctx->fpr[0]));
            write_f32(ctx, pos + 0x18, ctx->fpr[0]);
            pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
            write_f32(ctx, pos + 0x1C, ctx->fpr[2]);
            col = g_u32(ctx, sp + FADE_STK_COLOR_PTR);
            g_w32(ctx, col + 0xC, 0xFFFFFFFFu);
            if ((s8)g_u8(ctx, FADE_STRIPE_STATE) == 0) {
                set_fpr(ctx, 0, g_f32(ctx, F32_FADE_NEG_ONE));
                g_w8(ctx, FADE_STRIPE_STATE, 1);
                write_f32(ctx, FADE_STRIPE_SIZE, ctx->fpr[0]);
            }
            set_fpr(ctx, 1, g_f32(ctx, FADE_STRIPE_SIZE));
            guest_call(ctx, PSO3_Gfx_DrawLineStrip2D_800FBD6C, sp + FADE_STK_VERT_PTR, 4, 7);
            ctx->gpr[29]++;
        } while (ctx->gpr[29] < FADE_STRIPES);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 6);
    /* modes 1 and 2: one full-screen quad in the fade colour at +0x30 */
    } else if (mode > 0 && mode < 3) {
        set_fpr(ctx, 3, g_f32(ctx, F32_FADE_ZERO));
        set_fpr(ctx, 2, g_f32(ctx, F32_FADE_SCREEN_H));
        write_f32(ctx, sp + 0x28, ctx->fpr[3]);
        set_fpr(ctx, 0, g_f32(ctx, F32_FADE_SCREEN_W));
        write_f32(ctx, sp + 0x2C, ctx->fpr[3]);
        set_fpr(ctx, 1, g_f32(ctx, F32_FADE_NEG_ONE));
        u32 col = g_u32(ctx, sp + FADE_STK_COLOR_PTR);
        u32 c = g_u32(ctx, self + FADE_COLOR);
        g_w32(ctx, col + 0, (c << 8) | (c >> 24));
        u32 pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
        write_f32(ctx, pos + 8, ctx->fpr[3]);
        pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
        write_f32(ctx, pos + 0xC, ctx->fpr[2]);
        c = g_u32(ctx, self + FADE_COLOR);
        col = g_u32(ctx, sp + FADE_STK_COLOR_PTR);
        g_w32(ctx, col + 4, (c << 8) | (c >> 24));
        pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
        write_f32(ctx, pos + 0x10, ctx->fpr[0]);
        pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
        write_f32(ctx, pos + 0x14, ctx->fpr[2]);
        c = g_u32(ctx, self + FADE_COLOR);
        col = g_u32(ctx, sp + FADE_STK_COLOR_PTR);
        g_w32(ctx, col + 8, (c << 8) | (c >> 24));
        pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
        write_f32(ctx, pos + 0x18, ctx->fpr[0]);
        pos = g_u32(ctx, sp + FADE_STK_VERT_PTR);
        write_f32(ctx, pos + 0x1C, ctx->fpr[3]);
        c = g_u32(ctx, self + FADE_COLOR);
        col = g_u32(ctx, sp + FADE_STK_COLOR_PTR);
        g_w32(ctx, col + 0xC, (c << 8) | (c >> 24));
        guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D_800FC024, sp + FADE_STK_VERT_PTR, 4, 7);
    }
    /* psq_l (both lanes as singles) then lfd restores the scalar double */
    for (int i = 0; i < 5; i++) { ctx->fpr[27 + i] = sf[i]; ctx->ps1[27 + i] = (double)(float)sp1[i]; /* CHECK: psq_st/psq_l roundtrip of ps1 as single */ }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xB0);
}

/** 801A0448 PSO3_TAdFadeGC_Render (15 instructions). Draw the fade only while the object chain is alive. */
void port_TAdFadeGC_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* draw only while the object chain is alive */
    if (guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, self) != 0) guest_call(ctx, PSO3_TAdFadeGC_Draw, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { FOLLOWPART_SUB = 0xA4, FOLLOWPART_SUB_FLAGS = 0x18, FOLLOWPART_ID = 0xAC, FOLLOWPART_ID2 = 0xAE, FOLLOWPART_SRC_POS = 0x74 };
#define FOLLOWPART_SHARED_VOLUME G_FOLLOWPART_SHARED_VOLUME   /* the shared volume (lis -0x7fb9; addi -0x7a60) */

/** 801AC6A8 PSO3_TPlyFollowParticleCtrl_Ctor (38 instructions). Constructs follow-particle object from a source object; returns self. */
void port_TPlyFollowParticleCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = src;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, g_u32(ctx, G_SD_TASK_PARENT_5050));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyFollowParticleCtrl);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TPLYFOLLOWPARTICLECTRL));
    /* register in the field with a shared volume, clear bit 0 of the sub-object flags, copy the id and position from the source */
    guest_call(ctx, PSO3_TObjFieldBase_UseSharedVolume, self, FOLLOWPART_SHARED_VOLUME);
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);
    const u32 sub = g_u32(ctx, self + FOLLOWPART_SUB);
    g_w32(ctx, sub + FOLLOWPART_SUB_FLAGS, g_u32(ctx, sub + FOLLOWPART_SUB_FLAGS) & 0xFFFFFFFEu);
    const u32 v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, src);
    g_w16(ctx, self + FOLLOWPART_ID, (u16)v);
    g_w16(ctx, self + FOLLOWPART_ID2, 0xFFFF);
    guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, self, src + FOLLOWPART_SRC_POS);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { MOTIONCTRL_VT_APPLY_MODE = 0x134 };

/** 801B5050 PSO3_TPlayerMotionCtrlA_ApplyModeViaSlot77 (17 instructions). Fetches the controller value and passes it to virtual method +0x134 of self. */
void port_TPlayerMotionCtrlA_ApplyModeViaSlot77(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* pass the controller value to virtual +0x134 (slot 77) */
    const u32 value = guest_call(ctx, PSO3_TObjPlayer_Controller_Call19513c, self);
    const u32 method = g_u32(ctx, g_u32(ctx, self + MOTIFACE_VT) + MOTIONCTRL_VT_APPLY_MODE);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self, value);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Input menu (text lines centred at row positions). */
enum { INPUTMENU_LINE_HEADER = 0x40, INPUTMENU_TEXT = 0x4C, INPUTMENU_LINE_STRIDE = 0x40, INPUTMENU_STATE = 0x2F4, INPUTMENU_X = 0x2FC, INPUTMENU_Y = 0x300 };
enum { INPUTMENU_MIN_STATE = 2, INPUTMENU_STK_POINT = 8, INPUTMENU_STK_BIAS_A = 0x10, INPUTMENU_STK_BIAS_B = 0x18 };
#define INPUTMENU_ROW_POS G_INPUTMENU_ROW_POS         /* row position template (lis -0x7fbf; addi 0x34c8) */
#define F64_S32_BIAS_80413510 G_COUNTERS_I2F_BIAS     /* f64 2^52 + 2^31: int-to-float bias */
#define F32_INPUTMENU_ZERO CONST_POOL_BELOW(0x4EE8)   /* f32 0.0 */
#define F32_INPUTMENU_W CONST_POOL_BELOW(0x4EE0)      /* f32 640.0 */
#define F32_INPUTMENU_H CONST_POOL_BELOW(0x4EDC)      /* f32 480.0 */
#define F32_INPUTMENU_Y0 CONST_POOL_BELOW(0x4ED8)     /* f32 2.0 */
#define F32_INPUTMENU_PITCH CONST_POOL_BELOW(0x4ED4)  /* f32 22.0: y distance between lines */
#define F32_INPUTMENU_SCALE CONST_POOL_BELOW(0x4ED0)  /* f32 0.8 */
#define F32_INPUTMENU_DEPTH CONST_POOL_BELOW(0x4ECC)  /* f32 1000.0 */

/** 801BA340 PSO3_TInputMenu_Render (90 instructions). When the menu state is >= 2, draws each of the input-menu text lines centred at its row position. */
void port_TInputMenu_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[8];
    for (unsigned i = 0; i < 8; i++) old[i] = ctx->gpr[24 + i];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const double s31_0 = ctx->fpr[31], s31_1 = ctx->ps1[31], s30_0 = ctx->fpr[30], s30_1 = ctx->ps1[30];
    const double s29_0 = ctx->fpr[29], s29_1 = ctx->ps1[29];
    port_save_fpr(ctx, sp + 0x60, 31);
    port_save_fpr(ctx, sp + 0x50, 30);
    port_save_fpr(ctx, sp + 0x40, 29);
    ctx->gpr[31] = self;
    if ((s32)g_u32(ctx, self + INPUTMENU_STATE) >= INPUTMENU_MIN_STATE) {
        const s32 count = (s32)guest_call(ctx, PSO3_Object_GetSignedHalf4, self + INPUTMENU_LINE_HEADER);   /* r27 */
        /* full-screen view, tutorial window frame, then one centred text line per row */
        guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8);
        const u32 win = guest_call(ctx, PSO3_TutorialWindow_DrawFrame);                         /* r25 */
        set_fpr(ctx, 1, g_f32(ctx, F32_INPUTMENU_ZERO));
        set_fpr(ctx, 3, g_f32(ctx, F32_INPUTMENU_W));
        ctx->fpr[2] = ctx->fpr[1];
        set_fpr(ctx, 4, g_f32(ctx, F32_INPUTMENU_H));
        guest_call(ctx, PSO3_Obj_SetVec3C, win);
        const u32 pos = INPUTMENU_ROW_POS;          /* r28 */
        ctx->fpr[29] = read_f64(ctx, F64_S32_BIAS_80413510);
        set_fpr(ctx, 30, g_f32(ctx, F32_INPUTMENU_Y0));
        set_fpr(ctx, 31, g_f32(ctx, F32_INPUTMENU_PITCH));
        u32 off = 0;                                                           /* r30 */
        for (s32 i = 0; i < count; i++, off += INPUTMENU_LINE_STRIDE) {                         /* r26 */
            const u32 text = self + (off + INPUTMENU_TEXT);                              /* r24 */
            /* x = menu x - half the text width; y = menu y + row * 22 + 2 */
            const s32 width = (s32)guest_call(ctx, PSO3_Text_MeasureWidth, text);
            const s32 half = width / 2;                                        /* srawi 1; addze */
            const u32 x0 = g_u32(ctx, pos), x1 = g_u32(ctx, pos + 4);
            g_w32(ctx, sp + 0x14, (u32)half ^ 0x80000000u);
            set_fpr(ctx, 1, g_f32(ctx, F32_INPUTMENU_SCALE));
            g_w32(ctx, sp + 0x10, 0x43300000u);
            set_fpr(ctx, 2, g_f32(ctx, F32_INPUTMENU_DEPTH));
            set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 0x10) - ctx->fpr[29]));
            g_w32(ctx, sp + 8, x0);
            g_w32(ctx, sp + 0xC, x1);
            set_fpr(ctx, 3, g_f32(ctx, self + INPUTMENU_X));
            g_w32(ctx, sp + 0x1C, (u32)i ^ 0x80000000u);
            set_fpr(ctx, 3, (float)(ctx->fpr[3] - ctx->fpr[0]));
            g_w32(ctx, sp + 0x18, 0x43300000u);
            ctx->fpr[0] = read_f64(ctx, sp + 0x18);
            write_f32(ctx, sp + 8, ctx->fpr[3]);
            set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[29]));
            set_fpr(ctx, 0, g_f32(ctx, self + INPUTMENU_Y));
            fmadds_to_fpr(ctx, 0, 31, 3, 0);
            set_fpr(ctx, 0, (float)(ctx->fpr[30] + ctx->fpr[0]));
            write_f32(ctx, sp + 0xC, ctx->fpr[0]);
            guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, win, 1, 0);
            set_fpr(ctx, 1, g_f32(ctx, F32_INPUTMENU_DEPTH));
            set_fpr(ctx, 2, g_f32(ctx, F32_INPUTMENU_ZERO));
            guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + 8, text, 0xFFFFFFFFu, 0);
        }
    }
    q61_g1_fpr_back(ctx, 31, s31_0, s31_1);
    q61_g1_fpr_back(ctx, 30, s30_0, s30_1);
    q61_g1_fpr_back(ctx, 29, s29_0, s29_1);
    for (unsigned i = 0; i < 8; i++) ctx->gpr[24 + i] = old[i];
    port_frame_leave(ctx, 0x70);
}

enum { DRAWQUEUE_ENTRIES = 0x1C, DRAWQUEUE_FIELD_20 = 0x20, DRAWQUEUE_ENTRY_COUNT = 0x10, DRAWQUEUE_ENTRY_SIZE = 0x24, DRAWQUEUE_BUFFER_SIZE = 0x240 };
#define VTABLE_TModelDrawQueue_ADDR G_VTABLE_TMODEL_DRAW_QUEUE_ADDR   /* lis -0x7fb9; addi -0x5b58 */
#define DRAWQUEUE_INSTANCE SMALL_DATA(-0x4AD8)    /* -> the one queue (0 = none) */

/** 801C0690 PSO3_TModelDrawQueue_Dtor (29 instructions). Destructor: reset vtable, free the queue buffer, clear the global, run the TObject dtor and free self when the delete flag is positive. */
void port_TModelDrawQueue_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TModelDrawQueue_ADDR);
        /* free the entry buffer, unregister the queue, run the base destructor, free on a positive delete flag */
        const u32 buffer = g_u32(ctx, self + DRAWQUEUE_ENTRIES);
        if (buffer) guest_call(ctx, PSO3_OperatorDelete_800A546C, buffer);
        g_w32(ctx, DRAWQUEUE_INSTANCE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801C0704 PSO3_TModelDrawQueue_Ctor (33 instructions). Base-constructs, sets the vtable, allocates 16 draw entries (0x24 bytes each) and clears them, registers self in the global. */
void port_TModelDrawQueue_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* base object, vtable, then 16 draw entries cleared one by one */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TModelDrawQueue_ADDR);
    g_w32(ctx, self + DRAWQUEUE_FIELD_20, 0);
    g_w32(ctx, self + DRAWQUEUE_ENTRIES, guest_call(ctx, PSO3_OperatorNew_800A5494, DRAWQUEUE_BUFFER_SIZE));
    if (g_u32(ctx, self + DRAWQUEUE_ENTRIES) != 0) {
        u32 off = 0;
        for (s32 i = 0; i < DRAWQUEUE_ENTRY_COUNT; i++, off += DRAWQUEUE_ENTRY_SIZE)
            guest_call(ctx, PSO3_ModelDrawEntry_Clear, g_u32(ctx, self + DRAWQUEUE_ENTRIES) + off);
    }
    /* this is the one queue */
    g_w32(ctx, DRAWQUEUE_INSTANCE, self);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Text tables (word-select / menu text) in small data. */
#define TEXTTBL_MODE G_TEXTTBL_MODE      /* the font mode 0..4 (0 when out of range) */
#define TEXTTBL_BUF_A G_TEXTTBL_BUF_A     /* -> 0x80-byte buffer */
#define TEXTTBL_BUF_B G_TEXTTBL_BUF_B     /* -> 0x80-byte buffer */
#define TEXTTBL_BLOCK SMALL_DATA(-0x4A64)     /* -> 0x120-byte block: 12 records of 0x18 bytes */
#define TEXTTBL_RECORD_PTRS SMALL_DATA(-0x4A60)   /* -> 12 pointers into TEXTTBL_BLOCK */
#define TEXTTBL_BUF_100 SMALL_DATA(-0x4A58)       /* -> 0x100-byte buffer shared by the six entries */
#define TEXTTBL_ENTRIES G_TEXTTBL_ENTRIES       /* -> 6 entries of 8 bytes: { -> buffer, 0 } */
#define TEXTTBL_LAST_ID G_TEXTTBL_LAST_ID       /* u16, 0xFFFF at start */
#define TEXTTBL_MATRICES G_TEXTTBL_MATRICES              /* 6 matrices of 0x40 bytes, then 4 rects (lis -0x7fb3; addi 0x5940) */
#define TEXTTBL_MATRIX_SRC G_TEXTTBL_MATRIX_SRC            /* 6 x { f32, f32 } (lis -0x7fbf; addi 0x37c8) */
#define TEXTTBL_MATRIX_EXT G_TEXTTBL_MATRIX_EXT            /* 6 x f32 (lis -0x7fbf; addi 0x3800) */
enum { TEXTTBL_MODE_COUNT = 5, TEXTTBL_BUF_SIZE = 0x80, TEXTTBL_BLOCK_SIZE = 0x120, TEXTTBL_RECORD_SIZE = 0x18, TEXTTBL_RECORD_COUNT = 12,
       TEXTTBL_PTRS_SIZE = 0x30, TEXTTBL_BIG_BUF_SIZE = 0x100, TEXTTBL_ENTRY_COUNT = 6, TEXTTBL_ENTRY_SIZE = 8, TEXTTBL_MATRIX_SIZE = 0x40, TEXTTBL_RECTS_OFFSET = 0x180 };
#define F32_TEXTTBL_18 CONST_POOL_BELOW(0x4DDC)      /* f32 18.0 */
#define F32_TEXTTBL_INV256 CONST_POOL_BELOW(0x4DE8)  /* f32 1/256 */
#define F32_TEXTTBL_16 CONST_POOL_BELOW(0x4DD8)      /* f32 16.0 */

/** 801C3984 PSO3_SysInit_TextTable_InitTerm (9 instructions). Terminates then re-initialises the text tables. */
void port_SysInit_TextTable_InitTerm(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SysInit_TextTable_Term);
    guest_call(ctx, PSO3_SysInit_TextTable_Init);
    port_frame_leave(ctx, 0x10);
}

/** 801C558C PSO3_SysInit_TextTable_Term (74 instructions). Unlinks list, deletes six heap blocks and releases five cached files, zeroing each global. */
void port_SysInit_TextTable_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the six heap blocks: entry table, 0x100 buffer, record pointers, record block, buffers B and A */
    static const s32 del_off[6] = { -0x4a5c, -0x4a58, -0x4a60, -0x4a64, -0x4a68, -0x4a6c };
    /* the five cached files released by owner */
    static const s32 rel_off[5] = { -0x4a18, -0x4a1c, -0x4a20, -0x4a24, -0x4a28 };
    /* unlink the list, free the six blocks, release the five files; each global is zeroed */
    guest_call(ctx, PSO3_List_UnlinkAll);
    for (int i = 0; i < 6; i++) {
        ctx->gpr[3] = g_u32(ctx, SMALL_DATA(del_off[i]));
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3]);
            g_w32(ctx, SMALL_DATA(del_off[i]), 0);
        }
    }
    for (int i = 0; i < 5; i++) {
        ctx->gpr[3] = g_u32(ctx, SMALL_DATA(rel_off[i]));
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_FileCache_ReleaseByOwner, ctx->gpr[3]);
            g_w32(ctx, SMALL_DATA(rel_off[i]), 0);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 801C56B4 PSO3_SysInit_TextTable_Init (146 instructions). Allocates and builds the text-table structures and matrices. */
void port_SysInit_TextTable_Init(CPUState* ctx) {
    u32 old[7];
    for (int i = 0; i < 7; i++) old[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, TEXTTBL_PTRS_SIZE);
    static const s32 zero_off[13] = { -0x4a50, -0x4a4c, -0x4a48, -0x4a44, -0x4a38, -0x4a34, -0x4a30,
                                      -0x4a2c, -0x4a28, -0x4a24, -0x4a20, -0x4a1c, -0x4a18 };
    const u32 mode = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    for (int i = 0; i < 13; i++) g_w32(ctx, SMALL_DATA(zero_off[i]), 0);
    g_w32(ctx, TEXTTBL_MODE, mode);
    if ((s32)mode < 0 || (s32)mode >= TEXTTBL_MODE_COUNT) g_w32(ctx, TEXTTBL_MODE, 0);
    /* load the scene file, then allocate the buffers and tables */
    guest_call(ctx, PSO3_WordSelect_LoadSceneFile);
    g_w32(ctx, TEXTTBL_BUF_A, guest_call(ctx, PSO3_OperatorNew_800A5494, TEXTTBL_BUF_SIZE));
    g_w32(ctx, TEXTTBL_BUF_B, guest_call(ctx, PSO3_OperatorNew_800A5494, TEXTTBL_BUF_SIZE));
    guest_call(ctx, SDK_memset, g_u32(ctx, TEXTTBL_BUF_A), 0, TEXTTBL_BUF_SIZE);
    guest_call(ctx, SDK_memset, g_u32(ctx, TEXTTBL_BUF_B), 0, TEXTTBL_BUF_SIZE);
    {
        const u32 blk = guest_call(ctx, PSO3_OperatorNew_800A5494, TEXTTBL_BLOCK_SIZE);
        g_w32(ctx, TEXTTBL_BLOCK, blk);
        guest_call(ctx, SDK_memset, blk, 0, TEXTTBL_BLOCK_SIZE);
    }
    g_w32(ctx, TEXTTBL_RECORD_PTRS, guest_call(ctx, PSO3_OperatorNew_800A5494, TEXTTBL_PTRS_SIZE));
    /* 12 records, each pointed to by the pointer table, first byte cleared */
    for (u32 i = 0; i < TEXTTBL_RECORD_COUNT; i++) {
        const u32 p = g_u32(ctx, TEXTTBL_BLOCK) + i * TEXTTBL_RECORD_SIZE;
        g_w32(ctx, g_u32(ctx, TEXTTBL_RECORD_PTRS) + i * 4, p);
        const u32 entry = g_u32(ctx, g_u32(ctx, TEXTTBL_RECORD_PTRS) + i * 4);
        g_w8(ctx, entry, 0);
    }
    g_w32(ctx, TEXTTBL_BUF_100, guest_call(ctx, PSO3_OperatorNew_800A5494, TEXTTBL_BIG_BUF_SIZE));
    g_w32(ctx, TEXTTBL_ENTRIES, guest_call(ctx, PSO3_OperatorNew_800A5494, TEXTTBL_PTRS_SIZE));
    {
        u32 cur = g_u32(ctx, TEXTTBL_BUF_100);
        for (s32 i = 0; i < 6; i++) {
            const u32 e = g_u32(ctx, TEXTTBL_ENTRIES) + (u32)i * TEXTTBL_ENTRY_SIZE;
            g_w32(ctx, e, cur);
            g_w32(ctx, e + 4, 0);
            if (i >= 2) cur += 0x20;
            else cur += 0x40;
        }
    }
    /* build the six matrices from the float tables */
    g_w16(ctx, TEXTTBL_LAST_ID, 0xFFFF);
    const u32 src = TEXTTBL_MATRIX_SRC;
    const u32 dst = TEXTTBL_MATRICES;
    const u32 ext = TEXTTBL_MATRIX_EXT;
    ctx->gpr[26] = src; ctx->gpr[27] = dst; ctx->gpr[28] = ext;
    for (u32 i = 0; i < 6; i++) {
        ctx->gpr[25] = i; ctx->gpr[31] = i * 4; ctx->gpr[30] = i * 0x40; ctx->gpr[29] = i * 8;
        set_fpr(ctx, 3, g_f32(ctx, ext + i * 4));
        set_fpr(ctx, 1, g_f32(ctx, src + i * 8));
        set_fpr(ctx, 2, g_f32(ctx, src + i * 8 + 4));
        guest_call(ctx, PSO3_Matrix_BuildFromFloats, dst + i * TEXTTBL_MATRIX_SIZE);
    }
    set_fpr(ctx, 0, g_f32(ctx, F32_TEXTTBL_18));
    set_fpr(ctx, 3, g_f32(ctx, src + TEXTTBL_PTRS_SIZE));
    set_fpr(ctx, 4, g_f32(ctx, src + 0x34));
    set_fpr(ctx, 1, (float)(ctx->fpr[3] + ctx->fpr[0]));
    set_fpr(ctx, 2, g_f32(ctx, F32_TEXTTBL_INV256));
    set_fpr(ctx, 0, g_f32(ctx, F32_TEXTTBL_16));
    set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[2]));
    set_fpr(ctx, 4, (float)(ctx->fpr[4] * ctx->fpr[2]));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[2]));
    {
        u32 p = dst + TEXTTBL_RECTS_OFFSET;
        for (int i = 0; i < 4; i++) {
            write_f32(ctx, p, ctx->fpr[3]);
            write_f32(ctx, p + 4, ctx->fpr[4]);
            write_f32(ctx, p + 8, ctx->fpr[1]);
            write_f32(ctx, p + 0xc, ctx->fpr[4]);
            set_fpr(ctx, 4, (float)(ctx->fpr[4] + ctx->fpr[0]));
            p += 0x10;
        }
    }
    /* finally fill the remaining table from the globals */
    guest_call(ctx, PSO3_Table_InitFromGlobals);
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = old[i];
    port_frame_leave(ctx, TEXTTBL_PTRS_SIZE);
}

enum { KABOCHA_X = 0xC0, KABOCHA_Y = 0xC4, KABOCHA_MODE = 0xC8, KABOCHA_SCALE = 0xCC, KABOCHA_VT_VISIBLE = 0x28 };
#define KABOCHA_ENABLED G_KABOCHA_ENABLED   /* non-zero: pumpkin lobby decorations are drawn */
#define F32_KABOCHA_ONE CONST_POOL_BELOW(0x4AC8)   /* f32 1.0 */
enum { KABOCHA_MODE_NO_SCALE = 3 };

/** 801D1B5C PSO3_TObjKabochaLobby_Render (45 instructions). When active and the vtable +0x28 visibility check passes, draw the model with fog off: translate, rotate Y, scale (unless mode 3). */
void port_TObjKabochaLobby_Render_q61(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + 0x0C, saved_r31);
    ctx->gpr[31] = self;
    const u32 mode = g_u32(ctx, KABOCHA_MODE + self);
    if (mode != 0 && g_u32(ctx, KABOCHA_ENABLED) != 0) {
        /* the virtual visibility check (given the two floats) decides whether to draw */
        const u32 vtable = g_u32(ctx, self + OBJ_VTABLE);
        set_fpr(ctx, 1, g_f32(ctx, self + KABOCHA_X));
        const u32 method = g_u32(ctx, vtable + KABOCHA_VT_VISIBLE);
        set_fpr(ctx, 2, g_f32(ctx, self + KABOCHA_Y));
        ctx->gpr[12] = method;
        ctx->ctr = method;
        const u32 visible = guest_call(ctx, method, self);
        if (visible != 0) {
            /* fog off; model at its position and yaw, scaled unless mode 3; then fog on again */
            guest_call(ctx, PSO3_Fog_Disable_800FB938);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + OBJ_TEXLIST));
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            guest_call(ctx, PSO3_Nj_Translate_80388288, self + OBJ_POS);
            guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + OBJ_YAW));
            if (g_u32(ctx, self + KABOCHA_MODE) != KABOCHA_MODE_NO_SCALE) {
                set_fpr(ctx, 1, g_f32(ctx, self + KABOCHA_SCALE));
                set_fpr(ctx, 2, g_f32(ctx, F32_KABOCHA_ONE));
                set_fpr(ctx, 3, ctx->fpr[1]);
                guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
            }
            guest_call(ctx, PSO3_Nj_DrawObject_80389B50, g_u32(ctx, self + OBJ_MODEL));
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            guest_call(ctx, PSO3_Fog_Enable_800FB95C);
        } else {
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define PHOTONCHAIR_MODEL SMALL_DATA(-0x4978)   /* -> the loaded TBin model */
#define PHOTONCHAIR_FILE_NAME G_PHOTONCHAIR_FILE_NAME       /* the model file name (lis -0x7fb9; addi -0x4198) */
enum { TBINMODEL_SIZE = 0x444, TBINMODEL_KIND_PHOTON_CHAIR = 5 };

/** 801D4EC4 PSO3_TPlyPhotonChair_LoadModel (31 instructions). Loads the photon chair TBin model once into small data; returns 1 if it is loaded, 0 if already loaded or the load failed. */
void port_TPlyPhotonChair_LoadModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, PHOTONCHAIR_MODEL) != 0) {
        ctx->gpr[3] = 0;
    } else {
        /* allocate the model object and load it by name */
        u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, TBINMODEL_SIZE);
        if (obj != 0)
            obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, TBINMODEL_KIND_PHOTON_CHAIR, PHOTONCHAIR_FILE_NAME, 0, 0, 0, 0);
        g_w32(ctx, PHOTONCHAIR_MODEL, obj);
        ctx->gpr[3] = obj != 0 ? 1 : 0;
    }
    port_frame_leave(ctx, 0x10);
}

/* TMenuCharModel fields (self) and the character resource object at +0x188. */
enum { MENUCHAR_RES = 0x188, MENUCHAR_ALPHA = 0x118, MENUCHAR_MATERIAL = 0x138 };
enum { MENUCHAR_ENTRY_BODY_PART = 0x3A, MENUCHAR_ENTRY_ATTACH = 0x3B, MENUCHAR_TEXNUM_FLAG = 0x1F };
#define F32_MENUCHAR_ONE CONST_POOL_BELOW(0x39E4)   /* f32 1.0 */

/** 802A54A8 PSO3_TMenuCharModel_DrawCharacter (92 instructions). Draws the menu character: fog off, matrix push/translate/rotateY/scale, body model, then env-mapped parts (two optional attachments), pops and fog on. */
void port_TMenuCharModel_DrawCharacter(CPUState* ctx) {
    const u32 self = ctx->gpr[3], scale = ctx->gpr[4], texFlag = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = scale; ctx->gpr[31] = texFlag;
    /* fog off; push a matrix at the character position, yaw and scale (a given scale vector, else 1.0) */
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
    guest_call(ctx, PSO3_Nj_Translate_80388288, self + OBJ_POS);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + OBJ_YAW));
    if (scale != 0) {
        guest_call(ctx, PSO3_Nj_ScaleV_80388228, scale);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, F32_MENUCHAR_ONE));
        ctx->fpr[2] = ctx->fpr[1];
        ctx->fpr[3] = ctx->fpr[1];
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
    }
    /* body model with its texture list */
    u32 r3 = guest_call(ctx, PSO3_Object_GetAt490_801A5A74, g_u32(ctx, self + MENUCHAR_RES));
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, r3);
    r3 = guest_call(ctx, PSO3_Object_Get4a4, g_u32(ctx, self + MENUCHAR_RES));
    guest_call(ctx, PSO3_TCardObj_SetMotionFlagAndDraw, self, r3);
    /* part on joint 0x3A, env-mapped */
    r3 = guest_call(ctx, PSO3_TObjPlayer_GetEntry30_8005A6E8, self, MENUCHAR_ENTRY_BODY_PART);
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, r3);
    r3 = guest_call(ctx, PSO3_Object_GetAt324_801A5A64, g_u32(ctx, self + MENUCHAR_RES));
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, r3);
    r3 = guest_call(ctx, PSO3_Object_Get4a0, g_u32(ctx, self + MENUCHAR_RES));
    guest_call(ctx, PSO3_TObjPlayer_DrawEnvMapped_800CDBDC, r3);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    /* first optional attachment on joint 0x3B, fixed texture number */
    r3 = guest_call(ctx, PSO3_Object_Get49c, g_u32(ctx, self + MENUCHAR_RES));
    if (r3 != 0) {
        r3 = guest_call(ctx, PSO3_TObjPlayer_GetEntry30_8005A6E8, self, MENUCHAR_ENTRY_ATTACH);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, r3);
        r3 = guest_call(ctx, PSO3_Object_GetAt1b8_801A5A4C, g_u32(ctx, self + MENUCHAR_RES));
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, r3);
        guest_call(ctx, PSO3_Nj_SetTexNumAndFlag_80186B14, MENUCHAR_TEXNUM_FLAG);
        r3 = guest_call(ctx, PSO3_Object_Get49c, g_u32(ctx, self + MENUCHAR_RES));
        guest_call(ctx, PSO3_TObjPlayer_DrawEnvMapped_800CDBDC, r3);
        guest_call(ctx, PSO3_Nj_ResetTexNumAndFlag_80186AE8);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    /* second optional attachment on joint 0x3B, texture number from the caller, with the material and alpha */
    r3 = guest_call(ctx, PSO3_Object_Get498, g_u32(ctx, self + MENUCHAR_RES));
    if (r3 != 0) {
        r3 = guest_call(ctx, PSO3_TObjPlayer_GetEntry30_8005A6E8, self, MENUCHAR_ENTRY_ATTACH);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, r3);
        r3 = guest_call(ctx, PSO3_Object_GetAt1b8_801A5A4C, g_u32(ctx, self + MENUCHAR_RES));
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, r3);
        guest_call(ctx, PSO3_Nj_SetTexNumAndFlag_80186B14, texFlag);
        r3 = guest_call(ctx, PSO3_Object_Get498, g_u32(ctx, self + MENUCHAR_RES));
        set_fpr(ctx, 1, g_f32(ctx, self + MENUCHAR_ALPHA));
        guest_call(ctx, PSO3_TObjPlayer_DrawEnvMappedWithMaterial, self, r3, self + MENUCHAR_MATERIAL);
        guest_call(ctx, PSO3_Nj_ResetTexNumAndFlag_80186AE8);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define MENUCHAR_SLOT_TABLE G_STATUS_PANEL_TABLE     /* u32[]: the menu character objects by slot, then the draw data (lis -0x7fb8; addi -0x140) */
#define MENUCHAR_INIT_DONE SMALL_DATA(-0x41CB)   /* u8: the two floats below were set up */
#define MENUCHAR_INIT_F1 G_MENUCHAR_INIT_F1
#define MENUCHAR_INIT_F2 G_MENUCHAR_INIT_F2
#define MENUCHAR_DRAW_FLAG G_MENUCHAR_DRAW_FLAG   /* u8: the texture-number argument */
enum { MENUCHAR_POS_COPY = 0x84, MENUCHAR_SCALE_VEC = 0x10 };   /* offsets in the slot table */

/** 802A59B0 PSO3_TMenuCharModel_DrawAtCopiedPosAlt (36 instructions). One-time init of two floats in the table at 0x8047FF44, then, if slot [index] is an object passing the FcIs3 check, copy its position and draw the character. */
void port_TMenuCharModel_DrawAtCopiedPosAlt(CPUState* ctx) {
    const u32 index = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 table = MENUCHAR_SLOT_TABLE;
    ctx->gpr[30] = table;
    /* first call: set up the Y and Z of the position copy */
    if ((s8)g_u8(ctx, MENUCHAR_INIT_DONE) == 0) {
        set_fpr(ctx, 1, g_f32(ctx, MENUCHAR_INIT_F1));
        set_fpr(ctx, 0, g_f32(ctx, MENUCHAR_INIT_F2));
        ctx->gpr[3] = table + MENUCHAR_POS_COPY;
        ctx->gpr[0] = 1;
        write_f32(ctx, table + MENUCHAR_POS_COPY + 4, ctx->fpr[1]);
        write_f32(ctx, table + MENUCHAR_POS_COPY + 8, ctx->fpr[0]);
        g_w8(ctx, MENUCHAR_INIT_DONE, 1);
    }
    /* slot [index] must be an object passing the check; copy its position, then draw it */
    const u32 offset = index << 2;
    ctx->gpr[31] = offset;
    ctx->gpr[29] = table;
    u32 obj = g_u32(ctx, table + offset);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        if (guest_call(ctx, PSO3_Object_CheckFcIs3, obj) != 0) {
            obj = g_u32(ctx, table + offset);
            guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, obj, table + MENUCHAR_POS_COPY);
            obj = g_u32(ctx, table + offset);
            guest_call(ctx, PSO3_TMenuCharModel_DrawCharacter, obj, table + MENUCHAR_SCALE_VEC, g_u8(ctx, MENUCHAR_DRAW_FLAG));
        } else {
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { CHARASEL_FIELD_68 = 0x68, CHARASEL_ALPHA = 0x6C, CHARASEL_MODE = 0x80 };

/** 802FC408 PSO3_TCCAeCharaSelect_Render (139 instructions). Full-screen view; when +0x68 == 0 and +0x80 is 0 or 1,
 * draws the 4-vertex 2D strip from the template at 0x8042CA08 in opaque black; then always draws the strip from the
 * template at 0x8042CA48 with two colours made from the floats at 0x8042C964 / 0x8042C974 times the r2 scale (alpha
 * also times +0x6C), each component fctiwz'd and packed RGBA. (Written in the main session: the draft missed it.) */
static u32 q61_m_fctiw(CPUState* ctx, double v, u32 sp, u32 at, double* out) {
    u64 bits = 0;
    ppc_fctiw(ctx, v, true, &bits);
    g_w32(ctx, sp + at, (u32)(bits >> 32)); g_w32(ctx, sp + at + 4, (u32)bits);
    union { u64 u; double d; } x = { bits }; *out = x.d;
    return (u32)bits;
}
static void q61_m_copy16(CPUState* ctx, u32 src, u32 dst) {
    for (u32 i = 0; i < 16; i++) g_w32(ctx, dst + 4 * i, g_u32(ctx, src + 4 * i));
}
static void q61_m_strip(CPUState* ctx, u32 sp, u32 verts) {
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, 0);            /* Nj_PushMatrixFrom(0) */
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);            /* Nj_UnitMatrix(0) */
    guest_call(ctx, PSO3_Nj_Draw2DSprites, sp + verts, 4, 1);   /* Nj_Draw2DSprites(verts, 4, 1) */
    guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);            /* Nj_PopMatrixN(1) */
}
void port_TCCAeCharaSelect_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xD0);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8, self);         /* Gx_ResetFullScreenView */
    /* black strip first, when the +0x68 flag is 0 and the mode is 0 or 1 */
    const s32 mode = g_s32(ctx, self + CHARASEL_MODE);
    if (g_s32(ctx, self + CHARASEL_FIELD_68) == 0 && (mode == 0 || mode == 1)) {
        q61_m_copy16(ctx, G_CHARASELECT_BLACK_STRIP_VTX_TEMPLATE /* lis -0x7fbd; addi -0x35f8 */, sp + 0x48);
        const double f0 = g_f32(ctx, GUEST_R2 - 0x2F5C);
        const u32 black = 0xFF000000u;          /* lis r0, -0x100 */
        g_w32(ctx, sp + 0x54, black); write_f32(ctx, sp + 0x50, f0); write_f32(ctx, sp + 0x60, f0); g_w32(ctx, sp + 0x64, black);
        write_f32(ctx, sp + 0x70, f0); g_w32(ctx, sp + 0x74, black); write_f32(ctx, sp + 0x80, f0); g_w32(ctx, sp + 0x84, black);
        set_fpr(ctx, 0, f0);
        q61_m_strip(ctx, sp, 0x48);
    }
    /* then the colour strip: both colours are float templates times 255 (alpha also times +0x6C), packed RGBA */
    const u32 a = 0x8042C964u /* lis -0x7fbd; addi -0x369c */, b = G_CHARASELECT_STRIP_COLOUR_B /* lis -0x7fbd; addi -0x368c */;
    const double k = g_f32(ctx, GUEST_R2 - 0x2F58), w = g_f32(ctx, self + CHARASEL_ALPHA);
    #define MS(x, y) ((double)(float)((x) * (y)))
    double r;
    const u32 a0 = q61_m_fctiw(ctx, MS(MS(k, g_f32(ctx, a)), w), sp, 0xA0, &r);
    const u32 a1 = q61_m_fctiw(ctx, MS(k, g_f32(ctx, a + 4)), sp, 0x98, &r);
    const u32 b0 = q61_m_fctiw(ctx, MS(MS(k, g_f32(ctx, b)), w), sp, 0xC0, &r);
    const u32 b1 = q61_m_fctiw(ctx, MS(k, g_f32(ctx, b + 4)), sp, 0xB8, &r);
    const u32 b2 = q61_m_fctiw(ctx, MS(k, g_f32(ctx, b + 8)), sp, 0xB0, &r); ctx->fpr[2] = r;
    double f5, f4, f1;
    const u32 a2 = q61_m_fctiw(ctx, MS(k, g_f32(ctx, a + 8)), sp, 0x90, &f5);
    const u32 a3 = q61_m_fctiw(ctx, MS(k, g_f32(ctx, a + 12)), sp, 0x88, &f4);
    const u32 b3 = q61_m_fctiw(ctx, MS(k, g_f32(ctx, b + 12)), sp, 0xA8, &f1);
    #undef MS
    const u32 colour_a = (a0 << 24) | (a1 << 16) | (a2 << 8) | a3;
    const u32 colour_b = (b0 << 24) | (b1 << 16) | (b2 << 8) | b3;
    q61_m_copy16(ctx, G_CHARASELECT_COLOUR_STRIP_VTX_TEMPLATE /* lis -0x7fbd; addi -0x35b8 */, sp + 8);
    const double f0 = g_f32(ctx, GUEST_R2 - 0x2F54);
    g_w32(ctx, sp + 0x14, colour_a); write_f32(ctx, sp + 0x10, f0); write_f32(ctx, sp + 0x20, f0); g_w32(ctx, sp + 0x24, colour_a);
    write_f32(ctx, sp + 0x30, f0); g_w32(ctx, sp + 0x34, colour_b); write_f32(ctx, sp + 0x40, f0); g_w32(ctx, sp + 0x44, colour_b);
    set_fpr(ctx, 0, f0); ctx->fpr[1] = f1; ctx->fpr[4] = f4; ctx->fpr[5] = f5;
    set_fpr(ctx, 8, k); set_fpr(ctx, 9, w);
    q61_m_strip(ctx, sp, 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xD0);
}

#define F32_JUKEBOX_X CONST_POOL_BELOW(0x2C24)   /* f32 400.0 */
#define F32_JUKEBOX_Y CONST_POOL_BELOW(0x2C20)   /* f32 20.0 */
enum { JUKEBOX_VT_VISIBLE = 0x28 };

/** 8030E140 PSO3_TObjJukeBox_Render (29 instructions). If virtual slot 0x28 says visible, draws the jukebox model with Y rotation. */
void port_TObjJukeBox_Render_q61(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, F32_JUKEBOX_X));
    set_fpr(ctx, 2, g_f32(ctx, F32_JUKEBOX_Y));
    ctx->gpr[31] = self;
    const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
    const u32 method = g_u32(ctx, vt + JUKEBOX_VT_VISIBLE);
    ctx->gpr[12] = method; ctx->ctr = method;
    /* the virtual visibility check (given 400.0 and 20.0) decides whether to draw the model at its position and yaw */
    if (guest_call(ctx, method, self) != 0) {
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + OBJ_TEXLIST));
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_Translate_80388288, self + OBJ_POS);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + OBJ_YAW));
        guest_call(ctx, PSO3_Nj_DrawObject_80389B50, g_u32(ctx, self + OBJ_MODEL));
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
