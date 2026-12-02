/* Hot-function batch118 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch118.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* Memory-pool record layout (self = record). */
enum {
    POOL_BLOCK = 0x00,        /* header block returned by the allocator at 0x8038CFC0 */
    POOL_OWNER = 0x04,
    POOL_SIZE = 0x08,         /* requested size rounded up to 32 */
    POOL_BLOCK_COPY = 0x2C    /* copy of POOL_BLOCK, re-read for the first list header */
};

/** 8001A6F8 PSO3_MemPool_InitNode (42 instructions). Initialises a memory-pool record: allocates a 0x10-byte header
 *  block through 0x8038CFC0 and, when that succeeds, fills the record (+0 block, +4 owner, +8 size rounded up to 32,
 *  +0x2C copy of the block) and the block's two 16-byte list headers.
 *  Arguments: r3 = record, r4 = value stored in the second header (+8), r5 = size, r6 = owner / allocator argument.
 *  Returns: the record (r3). */
void port_MemPool_InitNode(CPUState* ctx) {
    const u32 self = ctx->gpr[3], second_value = ctx->gpr[4], size = ctx->gpr[5], owner = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = second_value;
    ctx->gpr[31] = owner;
    ctx->gpr[28] = self;
    ctx->gpr[30] = size;
    g_w32(ctx, self, guest_call(ctx, 0x8038CFC0u, owner, 0x10));
    if (g_u32(ctx, self + POOL_BLOCK) != 0) {
        const u32 rounded = (size + 0x1F) & 0xFFFFFFE0u;          /* rlwinm r4,r0,0,0,0x1a */
        g_w32(ctx, self + POOL_OWNER, owner);
        g_w32(ctx, self + POOL_SIZE, rounded);
        const u32 block = g_u32(ctx, self);
        g_w32(ctx, self + POOL_BLOCK_COPY, block);
        const u32 second = block + 0x10;
        g_w32(ctx, g_u32(ctx, self + POOL_BLOCK_COPY), second);
        g_w32(ctx, g_u32(ctx, self + POOL_BLOCK_COPY) + 4, 0);
        g_w32(ctx, g_u32(ctx, self + POOL_BLOCK_COPY) + 8, 0);
        g_w32(ctx, g_u32(ctx, self + POOL_BLOCK_COPY) + 0xC, 0);
        g_w32(ctx, second, 0);
        g_w32(ctx, second + 4, g_u32(ctx, self));
        g_w32(ctx, second + 8, second_value);
        g_w32(ctx, second + 0xC, rounded);
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8003B92C PSO3_Float_Round3 (9 instructions). Calls the float routine at 0x8034C2D0 with the incoming f1, then rounds
 *  its f1 result to single precision. */
void port_Float_Round3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, 0x8034C2D0u);
    set_fpr(ctx, 1, (float)ctx->fpr[1]);                       /* frsp f1, f1 */
    port_frame_leave(ctx, 0x10);
}

/** 8004CC8C PSO3_SetGlobal5C28_Thunk (8 instructions). Tail-style thunk: forwards its argument to
 * PSO3_SetGlobal5C28_Call59138 (stores r3 into the small-data global -0x5C28(r13), then loads at 0x80059138) and returns
 * that callee's result. */
void port_SetGlobal5C28_Thunk(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_SetGlobal5C28_Call59138, arg);
    port_frame_leave(ctx, 0x10);
}

/* Bits32 table object / shuffle buffer object (Rand_ToFloat, Buffer_ClearBytes, Bits32_*) */
enum {
    BITS32_COUNT = 0x00,      /* s32 number of entries / bytes */
    BITS32_TABLE = 0x04,      /* ptr table of 8-byte entries whose first word is a method pointer */
    BITS32_BUFFER = 0x08,     /* ptr byte buffer: shuffle order / index list (0 = none) */
    BITS32_FLAGS = 0x0C       /* Bits32 flag word (bit 1 = "initialised") */
};

/* Stack temporaries used for int -> double conversions (lfd from a 0x43300000:value pair) */
enum {
    STK_CVT_A_HI = 0x08, STK_CVT_A_LO = 0x0C,
    STK_CVT_B_HI = 0x10, STK_CVT_B_LO = 0x14,
    STK_CVT_C_HI = 0x18, STK_CVT_C_LO = 0x1C,
    STK_CVT_D_HI = 0x20, STK_CVT_D_LO = 0x24,
    STK_CVT_E_HI = 0x28, STK_CVT_E_LO = 0x2C
};
#define INT_TO_DOUBLE_HI 0x43300000u   /* high word of 2^52 as f64: pairs with a biased low word for int -> double */
#define INT_SIGN_FLIP 0x80000000u      /* xoris 0x8000: signed -> biased unsigned for the conversion above */

/* Float constant pool offsets (GUEST_R2 - x) */
enum {
    CP_RAND_SCALE_A = 0x73A8,  /* f32 3.0517578125e-05 = 1/32768: scales rand() to 0..1 */
    CP_RAND_SCALE_B = 0x6C50,  /* f32 3.0517578125e-05 = 1/32768 */
    CP_ONE = 0x6C38,           /* f32 1.0 */
    CP_F500 = 0x6C34,          /* f32 500.0 */
    CP_F0_1 = 0x6C30,          /* f32 0.1 */
    CP_F360 = 0x6C28,          /* f32 360.0 */
    CP_ANGLE_PER_DEG = 0x6C2C, /* f32 182.0444 = 65536 / 360: angle units per degree */
    CP_F30 = 0x6C24            /* f32 30.0 */
};

/* Object header shared by the game's classes */
enum {
    OBJ_VTABLE = 0x18,          /* ptr vtable */
    OBJ_VMETHOD_INIT = 0x1C     /* vtable slot called by the constructors after the vtable is set */
};

/** 8006A098 PSO3_Rand_ToFloat (53 instructions). Shuffles a byte buffer: first resets it to the identity 0,1,2...
 *  (PSO3_Buffer_ClearBytes), then for every position i swaps buf[i] with buf[j], j = (unsigned)(rand * len * K)
 *  where K is a float constant. Object layout: +0 length (s32), +8 buffer pointer. Arg r3 = object. */
void port_Rand_ToFloat(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const double oldf30 = ctx->fpr[30], oldps30 = ctx->ps1[30];
    const double oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[29] = self;
    /* reset the buffer to 0,1,2... */
    guest_call(ctx, PSO3_Buffer_ClearBytes, self);
    if (g_u32(ctx, self + BITS32_BUFFER) != 0) {
        const double scale = g_f32(ctx, GUEST_R2 - CP_RAND_SCALE_A);     /* lfs f31, -0x73a8(r2) */
        const double bias = read_f64(ctx, 0x803F0000u - 0x5BE0u);  /* lis -0x7fc1; lfd f30, -0x5be0 : 2^52 + 2^31 */
        set_fpr(ctx, 31, scale);
        set_fpr(ctx, 30, bias);
        u32 i = 0;
        ctx->gpr[30] = 0;
        ctx->gpr[31] = INT_TO_DOUBLE_HI;
        while (i != g_u32(ctx, self)) {
            /* j = (unsigned)(rand * (1/32768) * len): the int -> float conversions go through the stack pair */
            const u32 r = guest_call(ctx, SDK_rand);
            g_w32(ctx, sp + STK_CVT_A_LO, r ^ INT_SIGN_FLIP);
            const u32 len = g_u32(ctx, self) ^ INT_SIGN_FLIP;
            g_w32(ctx, sp + STK_CVT_A_HI, INT_TO_DOUBLE_HI);
            const double d0 = read_f64(ctx, sp + STK_CVT_A_HI);
            g_w32(ctx, sp + STK_CVT_B_LO, len);
            const float randf = (float)(d0 - bias);             /* fsubs f1 */
            g_w32(ctx, sp + STK_CVT_B_HI, INT_TO_DOUBLE_HI);
            const double d1 = read_f64(ctx, sp + STK_CVT_B_HI);
            const float scaled = (float)((float)scale * randf); /* fmuls f1, f31, f1 */
            const float lenf = (float)(d1 - bias);              /* fsubs f0 */
            const float pos = (float)(lenf * scaled);           /* fmuls f1, f0, f1 */
            set_fpr(ctx, 1, pos);
            ctx->gpr[30] = i;
            const u32 j = guest_call(ctx, SDK___cvt_fp2unsigned);         /* __cvt_fp2unsigned(f1) */
            const u32 buf = g_u32(ctx, self + BITS32_BUFFER);
            /* swap buf[i] and buf[j] */
            const u32 a = g_u8(ctx, buf + i);
            const u32 b = g_u8(ctx, buf + j);
            g_w8(ctx, buf + i, b);
            i++;
            ctx->gpr[30] = i;
            g_w8(ctx, g_u32(ctx, self + BITS32_BUFFER) + j, a);
        }
    }
    set_fpr(ctx, 30, oldf30); ctx->ps1[30] = oldps30;
    set_fpr(ctx, 31, oldf31); ctx->ps1[31] = oldps31;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/** 8006A16C PSO3_Buffer_ClearBytes (12 instructions). Despite its name it fills the object's byte buffer with the
 *  identity ramp buf[i] = i (low byte), for i in 0..len-1. Object: +0 length (s32), +8 buffer pointer (0 = nothing). */
void port_Buffer_ClearBytes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[0] = g_u32(ctx, self + BITS32_BUFFER);
    if (ctx->gpr[0] == 0) return;
    u32 i = 0;
    ctx->gpr[5] = 0;
    while (i != g_u32(ctx, self)) {
        const u32 buf = g_u32(ctx, self + BITS32_BUFFER);
        ctx->gpr[4] = buf;
        g_w8(ctx, buf + i, i);
        i++;
        ctx->gpr[5] = i;
    }
    ctx->gpr[0] = g_u32(ctx, self);
}

/** 8006A244 PSO3_Bits32_SetAndTest (42 instructions). Once-only initialiser of a bit-flag table object: if flag bit 1 of
 *  the flags word at self+0xC is clear, run Rand_ToFloat(self), then call every non-null function pointer of the
 *  table (self+4, entries of 8 bytes, optionally through the byte index list at self+8; count at self+0), and finally
 *  set flag 1. r3 = self. Returns the result of Bits32_Test, or of Bits32_Set when the flag was clear. */
void port_Bits32_SetAndTest(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    ctx->gpr[4] = 1;
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + BITS32_FLAGS, 1) == 0) {  /* Bits32_Test(self + 0xC, 1) */
        /* first time only: shuffle the order buffer, then call every method of the table */
        guest_call(ctx, PSO3_Rand_ToFloat, self);                   /* Rand_ToFloat(self) */
        u32 index = 0;                                        /* r30 */
        u32 offset = 0;                                       /* r31 = 8 * index */
        ctx->gpr[30] = 0;
        ctx->gpr[31] = 0;
        while (index != g_u32(ctx, self)) {                   /* cmpw: signed equality */
            u32 table, method;
            const u32 order = g_u32(ctx, self + BITS32_BUFFER);
            if (order != 0) {
                const u32 slot = g_u8(ctx, order + index);    /* lbzx: byte index list */
                table = g_u32(ctx, self + BITS32_TABLE);
                method = g_u32(ctx, table + (slot << 3));
            } else {
                table = g_u32(ctx, self + BITS32_TABLE);
                method = g_u32(ctx, table + offset);
            }
            ctx->gpr[3] = table;
            ctx->gpr[12] = method;
            if (method != 0) {
                ctx->ctr = method;
                guest_call(ctx, method, table);               /* bctrl: r3 = the table pointer */
            }
            index++;
            offset += 8;
            ctx->gpr[30] = index;
            ctx->gpr[31] = offset;
        }
        guest_call(ctx, PSO3_Bits32_Set, self + BITS32_FLAGS, 1);         /* Bits32_Set(self + 0xC, 1) */
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8006A33C PSO3_Bits32_CreateAndSet (22 instructions). Constructs the bit-flag object: Bits32_Ctor(self + 0xC),
 *  self[4] = arg2 (table), self[0] = arg3 (count), self[8] = OperatorNew(count), then SetAndTest(self). Returns self. */
void port_Bits32_CreateAndSet(CPUState* ctx) {
    const u32 self = ctx->gpr[3], table = ctx->gpr[4], count = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    ctx->gpr[30] = table;
    ctx->gpr[31] = count;
    guest_call(ctx, PSO3_Bits32_Ctor, self + BITS32_FLAGS);                /* Bits32_Ctor */
    g_w32(ctx, self + BITS32_TABLE, table);
    g_w32(ctx, self + BITS32_COUNT, count);
    g_w32(ctx, self + BITS32_BUFFER, guest_call(ctx, PSO3_OperatorNew_800A5494, count)); /* OperatorNew(count) */
    guest_call(ctx, PSO3_Bits32_SetAndTest, self);                       /* Bits32_SetAndTest */
    ctx->gpr[3] = self;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8006A394 PSO3_PtrPairTable_NewIterator (39 instructions). Scans the table of (u32, u32) pairs at arg1 for the first
 *  empty pair (both words 0; the scan only stops when the found index is non-zero, so an empty pair at index 0 does not
 *  end it), allocates 0x10 bytes and builds a Bits32 object over the table with that index as the count. Returns the
 *  new object, or 0 (arg1 null or allocation failed). */
void port_PtrPairTable_NewIterator(CPUState* ctx) {
    const u32 table = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = table;
    if (table == 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 found = 0;                                        /* r31 */
        u32 index = 0;                                        /* r5 */
        u32 offset = 0;                                       /* r3 */
        ctx->gpr[31] = 0;
        while (found == 0) {
            const u32 first = g_u32(ctx, table + offset);
            const u32 second = g_u32(ctx, table + offset + 4);
            if (first == 0 && second == 0) found = index;
            index++;
            offset += 8;
        }
        ctx->gpr[31] = found;
        u32 result = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x10);      /* SysAlloc(0x10) */
        if (result != 0)
            result = guest_call(ctx, PSO3_Bits32_CreateAndSet, result, table, found); /* Bits32_CreateAndSet */
        ctx->gpr[3] = result;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* File handle / one-shot latch object (Flags_AndNotViaThunk, Flags_AndNotAndBits32Set) */
enum {
    ADXFH_DONE = 0x18,        /* s32 latch: 0 until the first call */
    ADXFH_FLAGS = 0x1C,       /* Bits32 flag word (bit 1 cleared / set by the handlers) */
    ADXFH_ARG = 0x20          /* value stored by the first call */
};

/** 8006ADA4 PSO3_Flags_AndNotViaThunk (22 instructions). One-shot latch: when the "done" word (+0x18) is 0, stores r4
 *  at +0x20, clears bit 1 (value 2) of the flags word at +0x1C through PSO3_Flags_AndNot, sets +0x18 = 1 and returns 1;
 *  otherwise returns 0.
 *  Arguments: r3 = object, r4 = value stored at +0x20. */
void port_Flags_AndNotViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_s32(ctx, self + ADXFH_DONE) == 0) {
        g_w32(ctx, self + ADXFH_ARG, arg4);
        guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + ADXFH_FLAGS, 2);
        g_w32(ctx, self + ADXFH_DONE, 1);
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8006AE64 PSO3_Flags_AndNotAndBits32Set (24 instructions). Reads the file handle status (ADXF stat): 2 = nothing
 *  more to do; 3 = clear flag bit 1 in the word at +0x1c; otherwise set bit 1 there; then closes the handle. */
void port_Flags_AndNotAndBits32Set(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 stat = (s32)guest_call(ctx, PSO3_ADXF_GetStat_Thunk, self);
    if (stat != 2) {
        if (stat == 3) guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + ADXFH_FLAGS, 1);
        else guest_call(ctx, PSO3_Bits32_Set, self + ADXFH_FLAGS, 1);
        guest_call(ctx, PSO3_TAdxFileHandle_CloseAndTestBit, self);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8009323C PSO3_ByteSwap16And32_Alt13 (8 instructions). Thunk: calls PSO3_ByteSwap16And32_Alt10 (0x8009325C) with the
 *  arguments it received and returns its result. */
void port_ByteSwap16And32_Alt13(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_ByteSwap16And32_Alt10, a3, a4, a5, a6, a7, a8, a9, a10);
    port_frame_leave(ctx, 0x10);
}

/** 800B48E8 PSO3_TODragonflyMachine01_Ctor (91 instructions). Constructs a dragonfly machine object: runs the base
 * constructor, sets the vtable (0x8044D978) and calls its method at +0x1C, then derives the hover speed / period fields
 * (0xB8, 0xC0, 0xAC, 0xF4, 0xF8, 0xFC, 0xEC, 0xF0, 0x100..0x104) from the object's size fields and a random number.
 * Arguments: r3 = self, r4 = constructor argument. Returns self. */
/* TODragonflyMachine01 fields */
enum {
    DRAGON_SIZE_A = 0x84,     /* s32 size field (int) */
    DRAGON_SIZE_B = 0x88,     /* s32 size field (int) */
    DFLY_STATE = 0xAC,        /* state number (cleared by the constructor) */
    DFLY_BOB_AMPLITUDE = 0xEC, /* f32 */
    DFLY_BOB_OFFSET = 0xF0,   /* f32: amplitude * sin(phase) */
    DFLY_FLAP_PERIOD = 0xF4,  /* f32 */
    DFLY_PHASE_STEP = 0xF8,   /* phase increment per frame (angle units) */
    DFLY_PHASE = 0xFC,        /* sine phase (angle units) */
    FLYER_CULL_DIST = 0xC0,   /* f32 cull distance */
    SWING_STATE = 0x100,      /* s16 */
    SWING_COUNT = 0x102,      /* s16 */
    SWING_ANGLE = 0x104       /* s32 */
};

static void h118_g4_fctiwz(CPUState* ctx, u32 fr, u32 addr) {
    union { u64 u; double d; } x;
    u64 bits, converted;
    x.d = ctx->fpr[fr];
    bits = x.u;
    if (ppc_fctiw(ctx, ctx->fpr[fr], true, &converted)) {
        bits = converted;
        x.u = converted;
        ctx->fpr[fr] = x.d;
    }
    g_w32(ctx, addr, (u32)(bits >> 32));
    g_w32(ctx, addr + 4, (u32)bits);
}

void port_TODragonflyMachine01_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 bias = G_BIAS_SWING; /* lis -0x7fc1; lfd -0x4158 : the 0x4330000080000000 int-to-float bias */
    ctx->gpr[31] = self;
    ctx->gpr[30] = arg4;
    /* base constructor, then this class's vtable and its init method */
    guest_call(ctx, PSO3_TODragonfly_Ctor, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TODragonflyMachine01); /* lis -0x7fbb; addi -0x2688 */
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TODRAGONFLYMACHINE01));
    {
        const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vt + OBJ_VMETHOD_INIT);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self, arg4);
    }
    /* hover parameters derived from the size fields (float math kept in the original register order) */
    set_fpr(ctx, 6, g_f32(ctx, GUEST_R2 - CP_ONE));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_F500));
    write_f32(ctx, self + 0xB8, ctx->fpr[6]);
    set_fpr(ctx, 4, read_f64(ctx, bias));
    write_f32(ctx, self + FLYER_CULL_DIST, ctx->fpr[0]);
    set_fpr(ctx, 5, g_f32(ctx, GUEST_R2 - CP_F0_1));
    g_w32(ctx, self + DFLY_STATE, 0);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_F30));
    {
        const u32 v = g_u32(ctx, self + DRAGON_SIZE_A);
        g_w32(ctx, sp + STK_CVT_A_HI, INT_TO_DOUBLE_HI);
        g_w32(ctx, sp + STK_CVT_A_LO, v ^ INT_SIGN_FLIP);
    }
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - CP_F360));
    set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - CP_ANGLE_PER_DEG));
    ctx->fpr[0] = read_f64(ctx, sp + STK_CVT_A_HI);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[4]));
    fmadds_to_fpr(ctx, 0, 5, 0, 6);
    write_f32(ctx, self + DFLY_FLAP_PERIOD, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, self + DFLY_FLAP_PERIOD));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] / ctx->fpr[0]));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] / ctx->fpr[0]));
    set_fpr(ctx, 0, (float)(ctx->fpr[3] * ctx->fpr[0]));
    h118_g4_fctiwz(ctx, 0, sp + STK_CVT_B_HI);
    g_w32(ctx, self + DFLY_PHASE_STEP, g_u32(ctx, sp + STK_CVT_B_LO));

    {
        /* random phase: rand() scaled by 1/32768, then converted to an angle */
        const u32 r = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + STK_CVT_C_LO, r ^ INT_SIGN_FLIP);
        set_fpr(ctx, 5, read_f64(ctx, bias));
        g_w32(ctx, sp + STK_CVT_C_HI, INT_TO_DOUBLE_HI);
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_RAND_SCALE_B));
        ctx->fpr[1] = read_f64(ctx, sp + STK_CVT_C_HI);
        set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - CP_F360));
        set_fpr(ctx, 4, (float)(ctx->fpr[1] - ctx->fpr[5]));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - CP_ANGLE_PER_DEG));
        g_w32(ctx, sp + STK_CVT_E_HI, INT_TO_DOUBLE_HI);
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - CP_F0_1));
        set_fpr(ctx, 4, (float)(ctx->fpr[0] * ctx->fpr[4]));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - CP_ONE));
        set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[3]));
        h118_g4_fctiwz(ctx, 1, sp + STK_CVT_D_HI);
        g_w32(ctx, self + DFLY_PHASE, g_u32(ctx, sp + STK_CVT_D_LO));
    }
    g_w32(ctx, sp + STK_CVT_E_LO, g_u32(ctx, self + DRAGON_SIZE_B) ^ INT_SIGN_FLIP);
    ctx->fpr[1] = read_f64(ctx, sp + STK_CVT_E_HI);
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[5]));
    fmadds_to_fpr(ctx, 0, 2, 1, 0);
    write_f32(ctx, self + DFLY_BOB_AMPLITUDE, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + DFLY_PHASE)); /* Nj_Sin -> f1 */
    set_fpr(ctx, 0, g_f32(ctx, self + DFLY_BOB_AMPLITUDE));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    write_f32(ctx, self + DFLY_BOB_OFFSET, ctx->fpr[0]);
    /* clear the animation state */
    g_w16(ctx, self + SWING_STATE, 0);
    g_w16(ctx, self + SWING_COUNT, 0);
    g_w32(ctx, self + SWING_ANGLE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

#define SKILL_CAP_MAX 0x14   /* highest skill value; out-of-range results become this */

/** 800DC5B0 PSO3_TForceOperate_ComputeClassSkillCap (116 instructions). Skill cap from level (r3), class (r4, signed
 * byte) and type (r5): (level + 1) / divisor + 2 as a signed byte, 0 for unlisted combinations, and a result that is
 * negative or above 20 becomes 20. */
void port_TForceOperate_ComputeClassSkillCap(CPUState* ctx) {
    const s32 klass = (s8)ctx->gpr[4];
    const s32 type = (s32)ctx->gpr[5];
    const s32 level1 = (s32)(ctx->gpr[3] + 1);
    s32 div = 0;
    s32 result = 0;
    if (klass == 5) {
        if (type == 0) div = 7; else if (type == 1) div = 11; else if (type == 3) div = 9;
    } else if (klass == 2) {
        if (type == 0) div = 11; else if (type == 1 || type == 3) div = 7;
    } else if (klass == 4) {
        if (type == 0) div = 7; else if (type == 1) div = 9; else if (type == 3) div = 11;
    } else if (klass == 9) {
        if (type == 0) div = 9; else if (type == 1 || type == 3) div = 10;
    }
    if (div) result = (s8)(port_div(level1, div) + 2);
    ctx->gpr[3] = (result < 0 || result > SKILL_CAP_MAX) ? (u32)SKILL_CAP_MAX : (u32)result;
}

#define THUNK7_FLAGS 0x40         /* flag word of the object */
#define THUNK7_CLEAR_MASK 0x3E    /* bits 1..5 */

/** 800E1FA0 PSO3_Flags_AndNot_Thunk7 (10 instructions). Clears flag bits 0x3E in the flag word at self + 0x40
 * (PSO3_Flags_AndNot(self + 0x40, 0x3E)); returns that callee's result. */
void port_Flags_AndNot_Thunk7(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + THUNK7_FLAGS, THUNK7_CLEAR_MASK);
    port_frame_leave(ctx, 0x10);
}

#define CARD_BIT_ARRAY G_CARD_COLL_BUFFER   /* global card-bit array */

/** 8010C178 PSO3_GlobalFlag_Clear (11 instructions). Clears bit r3 of the global card-bit array at 0x804A6A10. */
void port_GlobalFlag_Clear(CPUState* ctx) {
    const u32 bit = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_CardBit_Clear, CARD_BIT_ARRAY /* lis -0x7fb6; addi 0x6a10 */, bit);
    port_frame_leave(ctx, 0x10);
}

enum {
    HANDLER_REC_SIZE = 0x44,      /* bytes per handler record (first field: s16 id, -1 = unused) */
    STK_HANDLER_LOCAL = 0x08      /* local passed to Handler_FindById */
};

/** 801253E0 PSO3_Handler_FindById_Thunk (29 instructions). Walks `count` (r5) 0x44-byte records starting at `rec` (r4):
 * for every record whose s16 id (offset 0) is not -1 it asks PSO3_Handler_FindById(rec, &local) (local at sp + 8); a
 * result >= 0 is stored back as the new s16 id, a negative result stores -1. The r3 at exit is whatever the last
 * callee returned (or the entry r3 when no call happened). */
void port_Handler_FindById_Thunk(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    s32 index = 0;                                   /* r29 */
    u32 rec = ctx->gpr[4];                           /* r30 */
    const s32 count = (s32)ctx->gpr[5];              /* r28 */
    ctx->gpr[28] = ctx->gpr[5];
    ctx->gpr[30] = rec;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0xFFFFFFFFu;
    /* re-resolve the id of every record that still has one */
    while (index < count) {
        if (g_s16(ctx, rec) != -1) {
            const s32 found = (s32)guest_call(ctx, PSO3_Handler_FindById, rec, sp + STK_HANDLER_LOCAL);
            if (found >= 0) g_w16(ctx, rec, (u32)found);
            else g_w16(ctx, rec, 0xFFFFu);
        }
        index++;
        rec += HANDLER_REC_SIZE;
        ctx->gpr[29] = (u32)index;
        ctx->gpr[30] = rec;
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

#define DATABUF_BASE G_DATABUF_BASE        /* data-buffer globals: 18 pairs, then memset blocks */
enum {
    DATABUF_PAIRS = 0x12,           /* pairs of words cleared at DATABUF_BASE */
    DATABUF_TABLE_A_COUNT = 0xBA0,  /* entries of the first index table (4 bytes each) */
    DATABUF_TABLE_B_COUNT = 0xB50,  /* entries of the second index table (12 bytes each) */
    DATABUF_FIRST_ID = 0x100        /* first running number written into the tables */
};

/** 801261EC PSO3_SysInit_SetDataBuffers_Init (101 instructions). Resets the data-buffer globals: allocates and
 *  initialises a 0x30-byte MemPool node, clears an 18-entry pair table at 0x804A7E58, creates a sub heap (0x14 bytes, size
 *  0xA000, align 0x20), clears four blocks of that table area, allocates two index tables (0xBA0 * 4 and 0xB50 * 12 bytes)
 *  and fills them with the running numbers 0x100.., then clears seven more globals. Returns the end offset of the second
 *  table fill (0xB50 * 12). */
void port_SysInit_SetDataBuffers_Init(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 base = DATABUF_BASE;                             /* lis -0x7fb6; addi 0x7e58 */
    ctx->gpr[31] = base;
    g_w16(ctx, G_LEVEL_LOAD_DONE_8057CCF4, 0);
    g_w32(ctx, G_SETDATA_TABLE_A, 0);
    g_w32(ctx, G_SETDATA_TABLE_B, 0);
    g_w32(ctx, G_PRIO_POOL, 0);
    g_w32(ctx, G_PRIO_HEAP, 0);
    ctx->gpr[0] = 0;
    u32 node = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x30);            /* SysAlloc(0x30) */
    if (node != 0)
        node = guest_call(ctx, PSO3_MemPool_InitNode, node, g_u32(ctx, G_PRIO_POOL_BUFFER), g_u32(ctx, G_PRIO_POOL_SIZE), 0x40); /* MemPool_InitNode */
    g_w32(ctx, G_PRIO_POOL, node);
    for (u32 i = 0; i < DATABUF_PAIRS; i++) {                          /* clear 18 pairs of words */
        g_w32(ctx, base + 8 * i, 0);
        g_w32(ctx, base + 8 * i + 4, 0);
    }
    /* sub heap for the buffers */
    u32 heap = guest_call(ctx, PSO3_SubHeap_NewThunk, 0x14);            /* SubHeap_NewThunk(0x14) */
    if (heap != 0)
        heap = guest_call(ctx, PSO3_SubHeap_Ctor, heap, 0xA000, 0x20); /* SubHeap_Ctor: lis 1; addi -0x6000 = 0xA000 */
    g_w32(ctx, G_PRIO_HEAP, heap);
    guest_call(ctx, SDK_memset, base + 0x090, 0, 0x1B0);
    guest_call(ctx, SDK_memset, base + 0x240, 0, 0x48);
    guest_call(ctx, SDK_memset, base + 0x288, 0, 0x48);
    guest_call(ctx, SDK_memset, base + 0x2D0, 0, 0x24);
    /* the two index tables */
    g_w32(ctx, G_SETDATA_TABLE_C, guest_call(ctx, PSO3_Global_InvokeSlot2_Thunk, 0xBA0, 4));   /* Global_InvokeSlot2_Thunk */
    g_w32(ctx, G_SETDATA_TABLE_D, guest_call(ctx, PSO3_Global_InvokeSlot2_Thunk, 0xB50, 0xC));
    /* fill both tables with running numbers */
    u32 number = 0;                                           /* r6: running number, continues into the second loop */
    for (u32 i = 0; i < DATABUF_TABLE_A_COUNT; i++) {
        const u32 table = g_u32(ctx, G_SETDATA_TABLE_C);
        g_w16(ctx, table + 4 * i + 2, number + DATABUF_FIRST_ID);
        number++;
    }
    u32 offset = 0;                                           /* r3 */
    for (u32 i = 0; i < DATABUF_TABLE_B_COUNT; i++) {
        const u32 table = g_u32(ctx, G_SETDATA_TABLE_D);
        g_w16(ctx, table + offset + 4, number + DATABUF_FIRST_ID);
        number++;
        offset += 0xC;
    }
    ctx->gpr[3] = offset;
    ctx->gpr[6] = number;
    /* clear the remaining globals */
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_B, 0);
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_A, 0);
    g_w32(ctx, G_SD_DOORREC_BUFFER, 0);
    g_w32(ctx, G_SD_SETDAT_BUFFER_B, 0);
    g_w32(ctx, G_SD_DOORREC_COUNT, 0);
    g_w32(ctx, G_SD_SETDAT_COUNT_B, 0);
    g_w32(ctx, SMALL_DATA(-0x5260), 0);
    ctx->gpr[0] = 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

#define ZERO_BLOCK_I G_ZERO_BLOCK_I   /* 16-byte global block cleared by Mem_ZeroThunkI */
#define ZERO_BLOCK_H G_ZERO_BLOCK_H   /* 16-byte global block cleared by Mem_ZeroThunkH */

/** 801263C0 PSO3_Mem_ZeroThunkI (12 instructions). memset(0x804A8170, 0, 0x10). */
void port_Mem_ZeroThunkI(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, SDK_memset, ZERO_BLOCK_I /* lis -0x7fb5; addi -0x7e90 */, 0, 0x10);
    port_frame_leave(ctx, 0x10);
}

/** 8012F360 PSO3_Mem_ZeroThunkH (12 instructions). memset(0x804A82A8, 0, 0x10): clears a 16-byte global block. */
void port_Mem_ZeroThunkH(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, SDK_memset, ZERO_BLOCK_H /* lis -0x7fb5; addi -0x7d58 */, 0, 0x10);
    port_frame_leave(ctx, 0x10);
}

enum {
    SLOT_OBJ_ARRAY = 0x88,    /* 4 object pointers inside the object at small-data -0x4FC8 */
    SLOT_OBJ_COUNT = 4
};

/** 80155E28 PSO3_TObject_IsAliveChain_Thunk (42 instructions). Returns 0 when one of the four objects stored at
 * (-0x4FC8(r13))+0x88..0x94 is alive (IsAliveChain), has the same low 16 bits of GetHalf7c as the argument and has no
 * window entry (TWindow_GetEntry == 0); otherwise 1 (also 1 when the base pointer is 0). */
void port_TObject_IsAliveChain_Thunk(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    if (g_u32(ctx, G_WINCTRL_INSTANCE) == 0) {
        ctx->gpr[3] = 1;
    } else {
        const u32 wanted = ctx->gpr[3] & 0xFFFFu;    /* r30 */
        ctx->gpr[30] = wanted;
        u32 result = 1;
        for (u32 i = 0; i < SLOT_OBJ_COUNT; i++) {
            const u32 table = g_u32(ctx, G_WINCTRL_INSTANCE);
            const u32 obj = g_u32(ctx, table + SLOT_OBJ_ARRAY + i * 4);
            ctx->gpr[29] = i;
            ctx->gpr[31] = i * 4;
            ctx->gpr[28] = obj;
            if (obj == 0) continue;
            if (guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, obj) == 0) continue;
            if ((guest_call(ctx, PSO3_Object_GetHalf7c, obj) & 0xFFFFu) != wanted) continue;
            if (guest_call(ctx, PSO3_TWindow_GetEntry_Thunk3, obj) != 0) continue;
            result = 0;
            break;
        }
        ctx->gpr[3] = result;
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum {
    FILL14_BYTES = 0x408,     /* start of the byte array */
    FILL14_COUNT = 0x14
};

/** 801935B0 PSO3_Object_Fill14 (17 instructions). Fills the 0x14 bytes at +0x408 of the object with the byte that
 *  PSO3_Global_ReturnFF (0x800D1CE8) returns, calling it once per byte.
 *  Argument: r3 = object. r3 is left as the last call's result. */
void port_Object_Fill14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    u32 i = 0;
    ctx->gpr[31] = 0;
    do {
        const u32 value = guest_call(ctx, PSO3_Global_ReturnFF);
        g_w8(ctx, self + FILL14_BYTES + i, value);
        i++;
        ctx->gpr[31] = i;
    } while ((s32)i < FILL14_COUNT);
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B0A18 PSO3_Bits32_ClearViaThunk4Alt2 (20 instructions). Runs Bits32_ClearViaThunk4(self, i) for i = 0 .. n-1,
 * n = the value of Global_Return4C. */
void port_Bits32_ClearViaThunk4Alt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    const u32 n = guest_call(ctx, PSO3_Global_Return4C, self);
    ctx->gpr[31] = n;
    for (s32 i = 0; i < (s32)n; i++) {
        ctx->gpr[30] = (u32)i;
        guest_call(ctx, PSO3_Bits32_ClearViaThunk4, self, (u32)i);
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801D7338 PSO3_Array30_Init32xMinus1Self (12 instructions). Constructor-style wrapper: runs
 *  PSO3_Array30_Init32xMinus1 (0x801D7310) on the object and returns the object.
 *  Argument: r3 = object. */
void port_Array30_Init32xMinus1Self(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Array30_Init32xMinus1, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80216738 PSO3_SysFree_Thunk22 (15 instructions). If r3 is non-null and (s16)r4 > 0, calls SysFree(r3, r4).
 * Returns r3 unchanged. */
void port_SysFree_Thunk22(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022AA88 PSO3_ByteSwap16At2And16Alt45 (13 instructions). Runs PSO3_ByteSwap16At2And16Alt10 (0x8022DDAC) on the
 *  object, then the tail PSO3_CardRef_ToDeckCardIdAndCopy_Thunk (0x80305BFC) on it; returns that call's result.
 *  Argument: r3 = object. */
void port_ByteSwap16At2And16Alt45(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt10, self);
    guest_call(ctx, PSO3_CardRef_ToDeckCardIdAndCopy_Thunk, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022DC8C PSO3_ByteSwap16At2_Thunk32 (13 instructions). Byte-swaps the 16-bit field at self + 2, then calls the empty
 * stub PSO3_Stub_Nop_AB(self + 8). r3 at exit = self + 8. */
void port_ByteSwap16At2_Thunk32(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_Stub_Nop_AB, self + 8);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022E310 PSO3_ByteSwap16At2_Thunk41 (8 instructions). Byte-swaps the 16-bit value at self+2 (tail work in 0x8000FEBC). */
void port_ByteSwap16At2_Thunk41(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                       /* ByteSwap16AtPlus2 */
    port_frame_leave(ctx, 0x10);
}

/** 8022E370 PSO3_ByteSwap16At2And16Thunk3 (13 instructions). Byte-swaps the 16-bit value at self+2, then the 16-bit
 *  value(s) at self+0xC via 0x8022F63C. Returns that call's r3. */
void port_ByteSwap16At2And16Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                       /* ByteSwap16AtPlus2 */
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk3, self + 0x0C);                /* ByteSwap16InPlace_Thunk3 */
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022E5D0 PSO3_ByteSwap16At2And16Alt19_Send (13 instructions). Byte-swaps the packet's fields, then sends it.
 *  Host effect: network packet send. */
void port_ByteSwap16At2And16Alt19_Send(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt19, self);
    guest_call(ctx, PSO3_Packet_Send, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8022EB34 PSO3_ByteSwap16At2And16Alt56 (13 instructions). Byte-swaps the 16-bit value at self+2, then the one at
 *  self+0x10 via 0x800FC900. Returns that call's r3. */
void port_ByteSwap16At2And16Alt56(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                       /* ByteSwap16AtPlus2 */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x10);                /* ByteSwap16InPlace */
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8023134C PSO3_ByteSwap16At2_Thunk9 (15 instructions). Byte-swaps the record at self: the 16-bit field at +2, then the
 * sub-records at +0x10 (ByteSwap32And16Alt6) and +0x148 (ByteSwap32And16InPlace2). r3 at exit = last callee's result. */
void port_ByteSwap16At2_Thunk9(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32And16Alt6, self + 0x10);
    guest_call(ctx, PSO3_ByteSwap32And16InPlace2, self + 0x148);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Player (turn player) field offsets used by PSO3_Player_RollTurnDice */
enum {
    H118G2_PL_PLAYER_NO = 0x40,       /* s16 player id */
    H118G2_PL_SLOT = 0x48,            /* u32 index into the battle's per-slot dice bonus table */
    H118G2_PL_DIE1 = 0x4C,            /* s16 first die (final value) */
    H118G2_PL_DIE2 = 0x4E,            /* s16 second die (final value) */
    H118G2_PL_MIN_CAP = 0x50,         /* s16 min(die1, field 0x52) */
    H118G2_PL_CAP = 0x52,             /* s16 limit for the cap above */
    H118G2_PL_DIE1_ASSIST = 0x54,     /* s16 die1 change caused by assist modifiers and bonus */
    H118G2_PL_DIE2_ASSIST = 0x56,     /* s16 die2 change */
    H118G2_PL_ROLL1 = 0x58,           /* s8 raw die 1 / modified die 1 */
    H118G2_PL_ROLL2 = 0x59,           /* s8 raw die 2 / modified die 2 */
    H118G2_PL_FLAGS = 0x248,          /* u32 flags, bit 1 = dice swapped */
    H118G2_PL_BATTLE = 0x1ED4,        /* ptr battle object */
    H118G2_PL_CARDDATA = 0x1ED8,      /* ptr player's deck data (dice min +0x147, max +0x148, mode +0x14F) */
    H118G2_DK_DICE_MIN = 0x147,       /* s8 deck data: lowest die (0 = default 1) */
    H118G2_DK_DICE_MAX = 0x148,       /* s8 deck data: highest die (0 = default 6) */
    H118G2_DK_DICE_MODE = 0x14F,      /* s8 deck data: dice swap mode */
    H118G2_BT_ASSIST_LIST = 0xDE0,    /* battle: assist list passed to Player_HasDicePlusOneEffect */
    H118G2_BT_SLOT_BONUS = 0x1B70     /* battle: u32 dice bonus per slot */
};

/** 802353EC PSO3_Mem_ZeroViaThunkN (12 instructions). Calls the zeroing thunk 0x802353C4 on self and returns self. */
void port_Mem_ZeroViaThunkN(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Mem_ZeroThunkN, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    BS2_HEAD_WORDS = 0x100,   /* 5 words */
    BS2_WORDS = 0x114,        /* 16 words */
    BS2_HALVES = 0x154        /* 16 halfwords */
};

/** 8023569C PSO3_ByteSwap32And16InPlace2 (33 instructions). Byte-swaps 5 words at +0x100, then 16 words at +0x114 and
 * 16 halfwords at +0x154 (interleaved, element by element) of the structure r3. */
void port_ByteSwap32And16InPlace2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* the 5 head words */
    for (u32 i = 0; i < 5; i++) {
        ctx->gpr[29] = i;
        ctx->gpr[30] = i * 4;
        guest_call(ctx, PSO3_ByteSwap32InPlace, self + BS2_HEAD_WORDS + i * 4);
    }
    /* then the 16 words and 16 halfwords, interleaved */
    ctx->gpr[29] = 5;
    ctx->gpr[30] = 20;
    for (u32 i = 0; i < 0x10; i++) {
        ctx->gpr[29] = i;
        ctx->gpr[30] = i * 4;
        ctx->gpr[31] = i * 2;
        guest_call(ctx, PSO3_ByteSwap32InPlace, self + BS2_WORDS + i * 4);
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + BS2_HALVES + i * 2);
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023B874 PSO3_Player_RollTurnDice (169 instructions). Rolls the two turn dice of the player at self (r3): range from
 * the deck data (min/max, defaults 1 and 6, swapped if reversed), two RandBelow draws, optional swap by the mode
 * byte, +1 effect, assist modifiers, slot bonus, clamp to 1..9, then publishes the player state. Returns
 * PSO3_Player_PublishState's result. Host effects: random number draws, state publish. */
void port_Player_RollTurnDice(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 self = ctx->gpr[3];
    ctx->gpr[29] = self;
    /* dice range from the deck data (defaults 1..6, swapped if reversed) and the two draws */
    u32 deck = g_u32(ctx, self + H118G2_PL_CARDDATA);
    s32 lo = (s8)g_u8(ctx, deck + H118G2_DK_DICE_MIN);            /* r31 */
    s32 hi = (s8)g_u8(ctx, deck + H118G2_DK_DICE_MAX);            /* r0 */
    if (lo == 0) lo = 1;
    if (hi == 0) hi = 6;
    if (hi < lo) { const s32 t = hi; hi = lo; lo = t; }
    ctx->gpr[31] = (u32)lo;
    const s32 span = hi - lo + 1;
    if (span > 1) {
        ctx->gpr[30] = (u32)span;
        u32 r = guest_call(ctx, PSO3_RandBelow_80240B18, g_u32(ctx, self + H118G2_PL_BATTLE), (u32)span);
        u32 v = (u32)lo + r;
        g_w16(ctx, self + H118G2_PL_DIE1, v);
        g_w8(ctx, self + H118G2_PL_ROLL1, v);
        r = guest_call(ctx, PSO3_RandBelow_80240B18, g_u32(ctx, self + H118G2_PL_BATTLE), (u32)span);
        v = (u32)lo + r;
        g_w16(ctx, self + H118G2_PL_DIE2, v);
        g_w8(ctx, self + H118G2_PL_ROLL2, v);
    } else {
        g_w16(ctx, self + H118G2_PL_DIE1, (u32)lo);
        g_w8(ctx, self + H118G2_PL_ROLL1, (u32)lo);
        g_w16(ctx, self + H118G2_PL_DIE2, (u32)lo);
        g_w8(ctx, self + H118G2_PL_ROLL2, (u32)lo);
    }

    /* decide whether the two dice are exchanged, by the mode byte of the deck data */
    deck = g_u32(ctx, self + H118G2_PL_CARDDATA);
    const s32 mode = (s8)g_u8(ctx, deck + H118G2_DK_DICE_MODE);
    u32 swap = 0;
    if (mode == 1) {
        const s32 a = (s8)g_u8(ctx, self + H118G2_PL_ROLL1);          /* r4 */
        const s32 b = (s8)g_u8(ctx, self + H118G2_PL_ROLL2);
        const s32 x = a ^ b;
        swap = (u32)(((x >> 1) - (x & a))) >> 31;
    } else if (mode == 0) {
        const s32 a = (s8)g_u8(ctx, self + H118G2_PL_ROLL1);
        const s32 b = (s8)g_u8(ctx, self + H118G2_PL_ROLL2);          /* r4 */
        const s32 x = b ^ a;
        swap = (u32)(((x >> 1) - (x & b))) >> 31;
    }
    if (swap != 0) {
        g_w16(ctx, self + H118G2_PL_DIE1, (u32)(s32)(s8)g_u8(ctx, self + H118G2_PL_ROLL2));
        g_w16(ctx, self + H118G2_PL_DIE2, (u32)(s32)(s8)g_u8(ctx, self + H118G2_PL_ROLL1));
        g_w32(ctx, self + H118G2_PL_FLAGS, g_u32(ctx, self + H118G2_PL_FLAGS) | 2);
    } else {
        g_w16(ctx, self + H118G2_PL_DIE1, (u32)(s32)(s8)g_u8(ctx, self + H118G2_PL_ROLL1));
        g_w16(ctx, self + H118G2_PL_DIE2, (u32)(s32)(s8)g_u8(ctx, self + H118G2_PL_ROLL2));
        g_w32(ctx, self + H118G2_PL_FLAGS, g_u32(ctx, self + H118G2_PL_FLAGS) & ~2u);
    }

    /* "+1 to dice" effect, then the assist-list modifiers on each die */
    const u32 battle = g_u32(ctx, self + H118G2_PL_BATTLE);
    const u32 plus = guest_call(ctx, PSO3_Player_HasDicePlusOneEffect, g_u32(ctx, battle + H118G2_BT_ASSIST_LIST), (u32)g_s16(ctx, self + H118G2_PL_PLAYER_NO));
    g_w16(ctx, self + H118G2_PL_DIE1, (u32)g_s16(ctx, self + H118G2_PL_DIE1) + plus);
    const s32 before1 = g_s16(ctx, self + H118G2_PL_DIE1);            /* r31 */
    ctx->gpr[31] = (u32)before1;
    guest_call(ctx, PSO3_Dice_ApplyAssistModifiers, self, self + H118G2_PL_DIE1);
    g_w8(ctx, self + H118G2_PL_ROLL1, (u32)g_s16(ctx, self + H118G2_PL_DIE1));
    const s32 before2 = g_s16(ctx, self + H118G2_PL_DIE2);            /* r30 */
    ctx->gpr[30] = (u32)before2;
    guest_call(ctx, PSO3_Dice_ApplyAssistModifiers, self, self + H118G2_PL_DIE2);
    g_w8(ctx, self + H118G2_PL_ROLL2, (u32)g_s16(ctx, self + H118G2_PL_DIE2));

    /* per-slot bonus, then clamp to 1..9 */
    {
        const u32 slot = g_u32(ctx, self + H118G2_PL_SLOT);
        const u32 b = g_u32(ctx, g_u32(ctx, self + H118G2_PL_BATTLE) + slot * 4 + H118G2_BT_SLOT_BONUS);
        g_w16(ctx, self + H118G2_PL_DIE1, (u32)g_s16(ctx, self + H118G2_PL_DIE1) + b);
    }
    {
        const u32 slot = g_u32(ctx, self + H118G2_PL_SLOT);
        const u32 b = g_u32(ctx, g_u32(ctx, self + H118G2_PL_BATTLE) + slot * 4 + H118G2_BT_SLOT_BONUS);
        g_w16(ctx, self + H118G2_PL_DIE2, (u32)g_s16(ctx, self + H118G2_PL_DIE2) + b);
    }
    for (int d = 0; d < 2; d++) {
        const u32 off = d ? H118G2_PL_DIE2 : H118G2_PL_DIE1;
        const s32 v = g_s16(ctx, self + off);
        g_w16(ctx, self + off, v < 1 ? 1u : (v > 9 ? 9u : (u32)v));
    }
    g_w16(ctx, self + H118G2_PL_DIE1_ASSIST, (u32)(g_s16(ctx, self + H118G2_PL_DIE1) - before1));
    g_w16(ctx, self + H118G2_PL_DIE2_ASSIST, (u32)(g_s16(ctx, self + H118G2_PL_DIE2) - before2));
    {
        s32 cap = g_s16(ctx, self + H118G2_PL_DIE1);
        const s32 limit = g_s16(ctx, self + H118G2_PL_CAP);
        if (limit < cap) cap = limit;
        g_w16(ctx, self + H118G2_PL_MIN_CAP, (u32)cap);
    }
    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023D344 PSO3_GetGlobalByte6CCC_Thunk (24 instructions). Constructor-like init of r3: calls GetGlobalByte6CCC(self),
 * then sets byte +4 = 0x4A, byte +1 = 7 and the eight halfwords at +0xC..+0x1A to 0xFFFF. Returns self. */
void port_GetGlobalByte6CCC_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    g_w8(ctx, self + 4, 0x4A);
    g_w8(ctx, self + 1, 7);
    for (u32 i = 0; i < 8; i++) g_w16(ctx, self + 0xC + i * 2, 0xFFFF);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* Battle object fields */
enum {
    BATTLE_PHASE = 0x2C,          /* phase number */
    BATTLE_TEAM_SRC = 0x34,       /* copied into BATTLE_TURN_TEAM at turn end */
    BATTLE_TURN_BYTE = 0x40,      /* byte cleared at turn end */
    BATTLE_TURN_TEAM = 0x44,      /* team whose turn it is */
    BATTLE_CLEARED_CC8 = 0xCC8,   /* word cleared at turn end */
    BATTLE_SEAT_CLEARED = 0xCCC,  /* 4 words (per seat), cleared at turn end */
    BATTLE_SEAT_OBJ = 0xE00,      /* 4 pointers (per seat) to the player objects */
    BATTLE_CLEARED_E20 = 0xE20,   /* word cleared at turn end */
    BATTLE_CLEARED_1B24 = 0x1B24, /* word cleared at turn end */
    BATTLE_ASSIST_LIST = 0x1B3C   /* ptr assist list */
};

/** 8024110C PSO3_Battle_AdvancePlayerTurnAndPublish (42 instructions). Ends a turn on the battle object (r3): each of
 *  the 4 players with an object at +0xE00+4i gets OnTurnStart and has its +0xCCC+4i word cleared; then the story card
 *  is destroyed/published, destroyed cards removed and sent, the match-over test run, all players published, and the
 *  turn state reset (+0x40 byte, +0x44 = +0x34, +0xCC8, +0xE20, +0x1B24 cleared) before the rules broadcast.
 *  Host effects: card packets sent by the callees. */
void port_Battle_AdvancePlayerTurnAndPublish(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[5];
    for (int k = 0; k < 5; k++) old[k] = ctx->gpr[27 + k];
    (void)port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    /* every seat: turn-start hook, clear its word */
    for (u32 i = 0; i < 4; i++) {
        const u32 slot = self + i * 4;
        ctx->gpr[28] = i; ctx->gpr[29] = slot; ctx->gpr[30] = 0; ctx->gpr[31] = i * 4;
        const u32 player = g_u32(ctx, slot + BATTLE_SEAT_OBJ);
        if (player != 0) guest_call(ctx, PSO3_Player_OnTurnStart, player);
        g_w32(ctx, slot + BATTLE_SEAT_CLEARED, 0);
    }
    /* story card, destroyed cards, match-over test, publish everyone */
    ctx->gpr[28] = 4; ctx->gpr[31] = 16;
    guest_call(ctx, PSO3_Battle_DestroyStoryCardAndPublish, self);
    guest_call(ctx, PSO3_CardSet_RemoveDestroyedAndSend, self);
    guest_call(ctx, PSO3_Battle_CheckMatchOver, self);
    guest_call(ctx, PSO3_Battle_PublishAllPlayers, self, 0);
    /* reset the turn state, then broadcast the rules */
    g_w8(ctx, self + BATTLE_TURN_BYTE, 0);
    g_w32(ctx, self + BATTLE_TURN_TEAM, g_u32(ctx, self + BATTLE_TEAM_SRC));
    g_w32(ctx, self + BATTLE_CLEARED_CC8, 0);
    g_w32(ctx, self + BATTLE_CLEARED_E20, 0);
    g_w32(ctx, self + BATTLE_CLEARED_1B24, 0);
    guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
    for (int k = 0; k < 5; k++) ctx->gpr[27 + k] = old[k];
    port_frame_leave(ctx, 0x20);
}

/* PSO3_AiPlan_EnumerateActionCombos: fields of the search state (r10) */
enum {
    H118G1_S_COST_PREV = 0x30,   /* summed card stat of the chosen actions */
    H118G1_S_DEPTH = 0x34,       /* number of chosen actions (S[0..depth-1] = action records, S[0x18+4i] = per-action stat) */
    H118G1_S_COST = 0x38,        /* total action cost so far */
    H118G1_S_FLAGS = 0x3C,       /* OR of the chosen records' +0x28 words */
    H118G1_S_SPECIAL = 0x40,     /* CondKindIsSpecial result of the last action */
    H118G1_S_NOT22 = 0x44,       /* last action's card record kind != 0x22 */
    H118G1_S_SEEN5 = 0x48        /* a chosen card id is in the PSO3_List_ContainsShort5 list */
};

/** 8024268C PSO3_Battle_EnterPhase2_Charity (107 instructions). Battle object self: for each of the 4 seats that has an
 *  object (self[0xE00 + 4 * seat]), rebuild the assist list (self[0x1B3C], seat) and walk its effects. Effect code 0x24
 *  (Charity-style +1) and 0x4B (-1) change the attack gauge: for every seat object that belongs to team self[0x44], for
 *  each of 2 slots whose value (Object_GetSignedAt58) is >= 5, AddAtkGauge(self, team of the effect's seat, +1 or -1);
 *  then BroadcastRulesIfChanged(self, 0). Finally self[0x2C] = 2. r3 is mirrored on every path (the verifier compares it). */
void port_Battle_EnterPhase2_Charity(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = self;
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    /* every seat that has an object: walk its assist effects */
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 seatSlot = BATTLE_SEAT_OBJ + 4 * seat;                /* r27 */
        if (g_u32(ctx, self + seatSlot) == 0) continue;
        const s32 count = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, self + BATTLE_ASSIST_LIST), (u32)(s32)(s16)seat); /* AssistList_Rebuild */
        for (s32 effect = 0; effect < count; effect++) {
            const s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, self + BATTLE_ASSIST_LIST), (u32)effect); /* GetEffectCodeAt */
            if (code != 0x24 && code != 0x4B) continue;
            const s32 delta = code == 0x24 ? 1 : -1;
            for (u32 other = 0; other < 4; other++) {
                const u32 obj = g_u32(ctx, self + BATTLE_SEAT_OBJ + 4 * other);
                ctx->gpr[3] = obj;
                if (obj == 0) continue;
                const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, obj);   /* Session_GetTeamIndex */
                if ((s32)g_u32(ctx, self + BATTLE_TURN_TEAM) != (s32)team) continue;
                for (u32 slot = 0; slot < 2; slot++) {
                    const s32 value = (s32)guest_call(ctx, PSO3_Object_GetSignedAt58, g_u32(ctx, self + BATTLE_SEAT_OBJ + 4 * other), slot); /* Object_GetSignedAt58 */
                    if (value >= 5) {
                        const u32 seatTeam = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, g_u32(ctx, self + seatSlot));
                        guest_call(ctx, PSO3_Battle_AddAtkGauge_8023E400, self, seatTeam, (u32)delta); /* Battle_AddAtkGauge */
                    }
                }
            }
            guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);            /* TCardServer_BroadcastRulesIfChanged */
        }
    }
    g_w32(ctx, self + BATTLE_PHASE, 2);
    port_frame_leave(ctx, 0x30);
}

#define GRID_REGION_WORDS 0x10   /* a grid region is 16 words */

/** 8025964C PSO3_GridRegion_UnionOnto (10 instructions). dst(r3)[i] = a(r4)[i] | b(r5)[i] for 16 words. */
void port_GridRegion_UnionOnto(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    for (u32 i = 0; i < GRID_REGION_WORDS; i++) g_w32(ctx, dst + i * 4, g_u32(ctx, a + i * 4) | g_u32(ctx, b + i * 4));
}

/* AiPlan_EnumerateActionCombos: local action context, action records, stack slots */
enum {
    AI_STATE_SIZE = 0x4C,        /* bytes of the search state (copied to out[]) */
    AI_S_STATS = 0x18,           /* per-action stat words of the state (4 bytes each) */
    AI_ACT_PLAYER = 0x00,        /* u16 player index of the actor */
    AI_ACT_HANDLE = 0x04,        /* s16 actor card handle */
    AI_ACT_ACTIONS = 0x50,       /* s16[] card handles of the chosen actions */
    AI_REC_CARD_ID = 0x06,       /* action record: s16 card id */
    AI_REC_HANDLE = 0x08,        /* action record: s16 card handle */
    AI_REC_FLAGS = 0x28,         /* action record: flag word */
    AI_ACTOR_HANDLE = 0x08,      /* actor: s16 card handle */
    AI_CARDREC_KIND = 0x96,      /* card record: s16 kind */
    STK_AI_ARG_OUT = 0x08,       /* outgoing stack args of the recursive call: out array, count pointer, max entries */
    STK_AI_ARG_COUNT = 0x0C,
    STK_AI_ARG_MAX = 0x10,
    STK_AI_COST_OUT = 0x18,      /* out value of Plan_ComputeActionCost */
    STK_AI_SAVED_NOT22 = 0x80,   /* saved state fields restored by the pop */
    STK_AI_SAVED_SPECIAL = 0x84,
    STK_AI_SAVED_FLAGS = 0x88,
    STK_AI_SAVED_COST_PREV = 0x8C,
    STK_AI_SAVED_COST = 0x90,
    STK_AI_CARDREC = 0x94,       /* card record of the candidate */
    STK_AI_SEEN5 = 0x98,         /* List_ContainsShort5 result */
    STK_AI_SPECIAL = 0x9C        /* CondKindIsSpecial result */
};

/** 80269934 PSO3_AiPlan_EnumerateActionCombos (191 instructions). Recursive search: from the candidate action
 *  records r5[0..r6-1] (bit k of the mask r9 = already used) it appends each one that fits (cost <= r7, card
 *  compatibility test) to the state r10, recurses, and un-appends. Whenever a state with depth > 0 and S[0x44] != 0
 *  is reached it is copied (0x4C bytes) to out[*count++]. Stack arguments: out array r23 (caller +8), count pointer
 *  r24 (+0xC), max entries r25 (+0x10). r3 = AI context, r4 = actor card handle, r5 = candidate array, r6 = count,
 *  r7 = max cost, r8 = max depth, r9 = used mask, r10 = state. */
void port_AiPlan_EnumerateActionCombos(CPUState* ctx) {
    u32 old[18];                                                 /* entry r14..r31 */
    for (int k = 0; k < 18; k++) old[k] = ctx->gpr[14 + k];
    const u32 aictx = ctx->gpr[3], actor = ctx->gpr[4], cands = ctx->gpr[5], ncand = ctx->gpr[6];
    const u32 maxcost = ctx->gpr[7], maxdepth = ctx->gpr[8], mask = ctx->gpr[9], S = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, 0xF0);
    const u32 out = g_u32(ctx, sp + 0xF8), countp = g_u32(ctx, sp + 0xFC), maxout = g_u32(ctx, sp + 0x100);
    const u32 act = sp + 0x1C;                                   /* local action context */
    u32 r3;
    u32 r14 = old[0], r26 = old[12], r27 = old[13], r28 = old[14], r29 = old[15], r30 = old[16], r31 = old[17];
#define H118G1_SYNC() do { ctx->gpr[14] = r14; ctx->gpr[15] = aictx; ctx->gpr[16] = actor; ctx->gpr[17] = cands; \
        ctx->gpr[18] = ncand; ctx->gpr[19] = maxcost; ctx->gpr[20] = maxdepth; ctx->gpr[21] = mask; ctx->gpr[22] = S; \
        ctx->gpr[23] = out; ctx->gpr[24] = countp; ctx->gpr[25] = maxout; ctx->gpr[26] = r26; ctx->gpr[27] = r27; \
        ctx->gpr[28] = r28; ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31; } while (0)
#define H118G1_RETURN() do { for (int k_ = 0; k_ < 18; k_++) ctx->gpr[14 + k_] = old[k_]; ctx->gpr[3] = r3; \
        port_frame_leave(ctx, 0xF0); return; } while (0)
    r3 = ctx->gpr[3];
    H118G1_SYNC();
    if (g_u32(ctx, S + H118G1_S_NOT22) != 0 && (s32)g_u32(ctx, S + H118G1_S_DEPTH) > 0) {
        guest_call(ctx, PSO3_Struct4c_Copy, out + g_u32(ctx, countp) * AI_STATE_SIZE, S);
        g_w32(ctx, countp, g_u32(ctx, countp) + 1);
    }
    r3 = g_u32(ctx, S + H118G1_S_DEPTH);
    if ((s32)r3 >= (s32)maxdepth) H118G1_RETURN();
    if ((s32)g_u32(ctx, countp) >= (s32)maxout) H118G1_RETURN();
    if ((s32)g_u32(ctx, S + H118G1_S_COST) >= (s32)maxcost) H118G1_RETURN();
    if ((s32)r3 > 0) {
        r3 = S + r3 * 4;
        r29 = g_u32(ctx, r3 - 4);                                /* the previous chosen record */
    } else {
        r29 = actor;
    }
    r26 = 1; r28 = 0; r31 = 0;
    for (; (s32)r28 < (s32)ncand; r26 <<= 1, r28++, r31 += 4) {
        if (mask & r26) continue;
        r27 = g_u32(ctx, cands + r31);                           /* candidate action record */
        r14 = (u32)g_s16(ctx, r27 + AI_REC_CARD_ID);                          /* its card id */
        H118G1_SYNC();
        const u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, r14);
        g_w32(ctx, sp + STK_AI_CARDREC, rec);
        const u32 seen5 = guest_call(ctx, PSO3_List_ContainsShort5, r14);
        g_w32(ctx, sp + STK_AI_SEEN5, seen5);
        guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, act);
        const u32 pidx = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, (u32)g_s16(ctx, actor + AI_ACTOR_HANDLE));
        g_w16(ctx, act + AI_ACT_PLAYER, pidx);
        g_w16(ctx, act + AI_ACT_HANDLE, g_s16(ctx, actor + AI_ACTOR_HANDLE));
        u32 n = 0;
        while ((s32)n < (s32)g_u32(ctx, S + H118G1_S_DEPTH)) {
            const u32 prev = g_u32(ctx, S + n * 4);
            g_w16(ctx, act + AI_ACT_ACTIONS + n * 2, g_s16(ctx, prev + AI_REC_HANDLE));
            n++;
        }
        g_w16(ctx, act + AI_ACT_ACTIONS + n * 2, g_s16(ctx, r27 + AI_REC_HANDLE));
        r3 = guest_call(ctx, PSO3_Plan_ComputeActionCost, aictx, act, 1, sp + STK_AI_COST_OUT);
        r30 = r3;
        if ((s32)r30 > (s32)maxcost) continue;
        H118G1_SYNC();
        r3 = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk2, r29, r27);
        if (r3 == 0) continue;
        r3 = guest_call(ctx, PSO3_AbilityCtx_CondKindIsSpecial, aictx, act);
        g_w32(ctx, sp + STK_AI_SPECIAL, r3);
        r3 = guest_call(ctx, PSO3_Action_SumCardStat, aictx, act);
        const u32 stat = r3;
        /* push: save the state fields the push changes */
        r14 = g_u32(ctx, S + H118G1_S_SEEN5);
        g_w32(ctx, sp + STK_AI_SAVED_COST, g_u32(ctx, S + H118G1_S_COST));
        g_w32(ctx, sp + STK_AI_SAVED_COST_PREV, g_u32(ctx, S + H118G1_S_COST_PREV));
        g_w32(ctx, sp + STK_AI_SAVED_FLAGS, g_u32(ctx, S + H118G1_S_FLAGS));
        g_w32(ctx, sp + STK_AI_SAVED_SPECIAL, g_u32(ctx, S + H118G1_S_SPECIAL));
        const u32 savedNot22 = g_u32(ctx, S + H118G1_S_NOT22);
        g_w32(ctx, S + H118G1_S_COST, r30);
        g_w32(ctx, S + H118G1_S_COST_PREV, stat);
        g_w32(ctx, sp + STK_AI_SAVED_NOT22, savedNot22);
        g_w32(ctx, S + H118G1_S_FLAGS, g_u32(ctx, S + H118G1_S_FLAGS) | g_u32(ctx, r27 + AI_REC_FLAGS));
        g_w32(ctx, S + H118G1_S_SPECIAL, g_u32(ctx, sp + STK_AI_SPECIAL));
        g_w32(ctx, S + H118G1_S_NOT22, (0x22 - (u32)g_s16(ctx, g_u32(ctx, sp + STK_AI_CARDREC) + AI_CARDREC_KIND)) != 0 ? 1 : 0);
        if (g_u32(ctx, S + H118G1_S_SEEN5) == 0 && g_u32(ctx, sp + STK_AI_SEEN5) != 0) g_w32(ctx, S + H118G1_S_SEEN5, 1);
        g_w32(ctx, S + g_u32(ctx, S + H118G1_S_DEPTH) * 4, r27);
        g_w32(ctx, S + g_u32(ctx, S + H118G1_S_DEPTH) * 4 + AI_S_STATS, stat);
        g_w32(ctx, S + H118G1_S_DEPTH, g_u32(ctx, S + H118G1_S_DEPTH) + 1);
        g_w32(ctx, sp + STK_AI_ARG_OUT, out);
        g_w32(ctx, sp + STK_AI_ARG_COUNT, countp);
        g_w32(ctx, sp + STK_AI_ARG_MAX, maxout);
        H118G1_SYNC();
        guest_call(ctx, PSO3_AiPlan_EnumerateActionCombos, aictx, actor, cands, ncand, maxcost, maxdepth, mask | r26, S);
        /* pop */
        g_w32(ctx, S + H118G1_S_COST, g_u32(ctx, sp + STK_AI_SAVED_COST));
        g_w32(ctx, S + H118G1_S_COST_PREV, g_u32(ctx, sp + STK_AI_SAVED_COST_PREV));
        g_w32(ctx, S + H118G1_S_FLAGS, g_u32(ctx, sp + STK_AI_SAVED_FLAGS));
        g_w32(ctx, S + H118G1_S_SPECIAL, g_u32(ctx, sp + STK_AI_SAVED_SPECIAL));
        g_w32(ctx, S + H118G1_S_NOT22, g_u32(ctx, sp + STK_AI_SAVED_NOT22));
        g_w32(ctx, S + H118G1_S_SEEN5, r14);
        const u32 d = g_u32(ctx, S + H118G1_S_DEPTH);
        r3 = d - 1;
        g_w32(ctx, S + H118G1_S_DEPTH, r3);
        g_w32(ctx, S + d * 4, 0);                                /* CHECK: clears slot d (= old depth + 1), as the original does */
        if ((s32)g_u32(ctx, countp) >= (s32)maxout) H118G1_RETURN();
    }
    H118G1_RETURN();
#undef H118G1_SYNC
#undef H118G1_RETURN
}

#define ZEROZ_SIZE 0x240    /* bytes cleared; the word at this offset is cleared too */

/** 8026D55C PSO3_Mem_ZeroThunkZ (12 instructions). Zeroes the word at +0x240 of the object, then memsets the
 *  first 0x240 bytes to 0 (r3 = object; returns memset's result). */
void port_Mem_ZeroThunkZ(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    (void)port_frame_enter(ctx, 0x10);
    g_w32(ctx, self + ZEROZ_SIZE, 0);
    ctx->gpr[0] = 0;
    guest_call(ctx, SDK_memset, self, 0, ZEROZ_SIZE);
    port_frame_leave(ctx, 0x10);
}

enum {
    STK_PATH_OBJ = 0x08,          /* local path object */
    STK_PATH_COPY = 0x10,         /* 4-byte copy of r6 */
    STK_PATH_BUF = 0x48,          /* scratch passed to Pathfind_ReachAndCost */
    PATH_UNREACHABLE_STEPS = 0x63 /* step count reported when the target is unreachable */
};

/** 80279040 PSO3_Pathfind_ReachAndCostCopy (59 instructions). Args: r3,r4,r5 (passed on), r6 = 4-byte value copied to
 * the local at sp+0x10, r7 = optional out pointer (receives the step count, 0x63 when unreachable), r8 (passed on).
 * Builds a local object (sp+8) with PSO3_Object_ProcessA, runs PSO3_Pathfind_ReachAndCost(r3,r4,r5,sp+0x48,sp+8,r8);
 * returns 0 if that fails, otherwise 1 when the object has a non-negative first field and Get0Plus1 >= 2, else 0. */
void port_Pathfind_ReachAndCostCopy(CPUState* ctx) {
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x160);
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8];
    ctx->gpr[26] = a3; ctx->gpr[27] = a4; ctx->gpr[28] = a5;
    ctx->gpr[29] = a6; ctx->gpr[30] = a7; ctx->gpr[31] = a8;
    guest_call(ctx, PSO3_Object_ProcessA, sp + STK_PATH_OBJ);
    guest_call(ctx, PSO3_Copy4Bytes_8022F170, sp + STK_PATH_COPY, a6);
    if (guest_call(ctx, PSO3_Pathfind_ReachAndCost, a3, a4, a5, sp + STK_PATH_BUF, sp + STK_PATH_OBJ, a8) == 0) {
        ctx->gpr[3] = 0;
    } else {
        if (a7 != 0) {
            if (guest_call(ctx, PSO3_Object_Check0NonNeg, sp + STK_PATH_OBJ) != 0 &&
                (s32)guest_call(ctx, PSO3_Object_Get0Plus1, sp + STK_PATH_OBJ) >= 2) {
                const u32 steps = guest_call(ctx, PSO3_Object_Get0Plus1, sp + STK_PATH_OBJ);
                g_w32(ctx, a7, steps - 1);
            } else {
                g_w32(ctx, a7, PATH_UNREACHABLE_STEPS);
            }
        }
        u32 reached = 0;                                             /* r31 */
        const u32 ok = guest_call(ctx, PSO3_Object_Check0NonNeg, sp + STK_PATH_OBJ);
        ctx->gpr[31] = 0;
        if (ok != 0 && (s32)guest_call(ctx, PSO3_Object_Get0Plus1, sp + STK_PATH_OBJ) >= 2) reached = 1;
        ctx->gpr[31] = reached;
        ctx->gpr[3] = reached & 0xFF;
    }
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x160);
}

#define STATIC_CLEAR_BASE (0x804F0000u + 0x2510u)   /* 4 words cleared by StaticInit_Clear4B */
#define STATIC_SET2_BASE (0x804F0000u + 0x2538u)    /* 4 words set to 2 by StaticInit_Set4x2 */

/** 80290614 PSO3_StaticInit_Clear4B (10 instructions). Clears the four words at 0x804F2510 (lis -0x7fb1; addi 0x2510).
 *  Leaf: leaves r3 = 0x10. */
void port_StaticInit_Clear4B(CPUState* ctx) {
    const u32 base = STATIC_CLEAR_BASE;                              /* lis -0x7fb1; addi 0x2510 */
    for (u32 offset = 0; offset < 0x10; offset += 4) g_w32(ctx, base + offset, 0);
    ctx->gpr[0] = 4;
    ctx->gpr[4] = base;
    ctx->gpr[5] = 0;
    ctx->ctr = 0;
    ctx->gpr[3] = 0x10;
}

/** 80299934 PSO3_StaticInit_Set4x2 (10 instructions). Sets the 4 words at 0x804F2538 to 2. */
void port_StaticInit_Set4x2(CPUState* ctx) {
    const u32 table = STATIC_SET2_BASE;                    /* lis -0x7fb1; addi 0x2538 */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, table + i * 4, 2);
    ctx->gpr[0] = 4;
    ctx->gpr[3] = 16;
    ctx->gpr[4] = table;
    ctx->gpr[5] = 2;
    ctx->ctr = 0;
}

#define FS_ELEM_TABLE (0x80420000u - 0x9B0u)   /* layout element names, 32 bytes per screen state */
enum { FS_SUBELEM = 0x1C };       /* layout / aux object: embedded element list */

/** 802B1890 PSO3_TCCAdAeMultiPlyFileSelect_MoveCursorTo (56 instructions). Moves the file-select cursor to column
 *  r4 (0..1) and row r5 (0..3) when the screen state (+0x34) is 1 or 2: clears the layout element of the old cell
 *  (+0x258 column, +0x25C row) and sets the one of the new cell (kind 4), then stores the new cell. The element table
 *  (0x8041F650, lis -0x7fbe; addi -0x9b0) has 32 bytes per state, 8 bytes per row, 4 per column.
 *  Arguments: r3 = screen object, r4 = column, r5 = row. Returns r3 = object when nothing is done, else the last
 *  callee's result. */
void port_TCCAdAeMultiPlyFileSelect_MoveCursorTo(CPUState* ctx) {
    enum { FS_STATE = 0x34, FS_LAYOUT = 0x6C, FS_AUX = 0x74, FILESEL_CURSOR_COL = 0x258, FILESEL_CURSOR_ROW = 0x25C };
    const u32 self = ctx->gpr[3], col = ctx->gpr[4], row = ctx->gpr[5];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = col;
    ctx->gpr[29] = self;
    ctx->gpr[31] = row;
    if ((s32)col >= 0 && (s32)col < 2 && (s32)row >= 0 && (s32)row < 4) {
        const u32 state = g_u32(ctx, self + FS_STATE);
        if (state == 1 || state == 2) {
            const u32 stateOff = (state != 1) ? 32u : 0u;
            const u32 table = FS_ELEM_TABLE + stateOff;           /* lis -0x7fbe; addi -0x9b0 */
            ctx->gpr[28] = table;
            const u32 oldCell = (g_u32(ctx, self + FILESEL_CURSOR_ROW) << 3) + (g_u32(ctx, self + FILESEL_CURSOR_COL) << 2);
            const u32 layout = g_u32(ctx, self + FS_LAYOUT);
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, layout + FS_SUBELEM, g_u32(ctx, table + oldCell), stateOff, layout);   /* LayoutElem_Clear */
            u32 aux = g_u32(ctx, self + FS_AUX);
            if (aux != 0) aux += FS_SUBELEM;
            const u32 newCell = (row << 3) + (col << 2);
            ctx->gpr[3] = guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + FS_LAYOUT) + FS_SUBELEM, g_u32(ctx, table + newCell), aux, 0);  /* LayoutElem_SetKind4 */
            g_w32(ctx, self + FILESEL_CURSOR_COL, col);
            g_w32(ctx, self + FILESEL_CURSOR_ROW, row);
        }
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

#define LE_NAME_TABLE G_LE_NAME_TABLE   /* element names, 16 bytes per mode */
enum {
    LE_MODE = 0x34,
    LE_LAYOUT = 0x6C,
    LE_AUX = 0x74,
    LE_CURRENT = 0x18C,       /* index of the selected sub-element */
    LE_SUBELEM = 0x1C         /* embedded element list inside the layout / aux objects */
};

/** 802DC4F4 PSO3_LayoutElem_ClearAndSetKind4 (44 instructions). For a layout element r3 of mode (+0x34) 1 or 2 and a new
 * index r4 in 0..3: clears the sub-element of the current index (+0x18C) and sets the kind of the new one (names come
 * from a 16-byte-per-mode table at 0x80423A98), then stores the new index. Otherwise does nothing. */
void port_LayoutElem_ClearAndSetKind4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 index = (s32)ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = (u32)index;
    if (index >= 0 && index < 4) {
        const u32 mode = g_u32(ctx, self + LE_MODE);
        if (mode == 1 || mode == 2) {
            const u32 table = LE_NAME_TABLE /* lis -0x7fbe; addi 0x3a98 */ + (mode == 2 ? 0x10u : 0u);
            ctx->gpr[31] = table;
            const u32 cur = g_u32(ctx, self + LE_CURRENT);
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + LE_LAYOUT) + LE_SUBELEM, g_u32(ctx, table + (cur << 2)));
            u32 other = g_u32(ctx, self + LE_AUX);
            if (other) other += LE_SUBELEM;
            guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + LE_LAYOUT) + LE_SUBELEM, g_u32(ctx, table + ((u32)index << 2)), other, 0);
            g_w32(ctx, self + LE_CURRENT, (u32)index);
        }
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

#define FLYMEKA_SIZE 0x108   /* bytes of a TOFlyMekaHero */

/** 802E0824 PSO3_TOFlyMekaHero_Create (21 instructions). Allocates a 0x108-byte TOFlyMekaHero, constructs it with the
 * argument (when the allocation succeeded), initialises its frame fields with the small-data global -0x3D70(r13) and
 * returns the object (or 0). */
void port_TOFlyMekaHero_Create(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 arg = ctx->gpr[3];
    ctx->gpr[30] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, FLYMEKA_SIZE);
    ctx->gpr[31] = obj;
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_TOFlyMekaHero_Ctor, obj, arg);
        ctx->gpr[31] = obj;
    }
    guest_call(ctx, PSO3_Model_InitFrameFields, obj, g_u32(ctx, G_FLYMEKA_HERO_MODEL));
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802E0968 PSO3_TOFlyMekaHero_Ctor (17 instructions). Runs the TODragonflyMachine01 constructor, then sets self[0x18] to
 *  0x80483A24 (lis -0x7fb8; addi 0x3a24) and self[0] to the word at small-data -0x67C0. Returns self. */
void port_TOFlyMekaHero_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TODragonflyMachine01_Ctor, self);
    ctx->gpr[3] = self;
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TOFlyMekaHero);
    g_w32(ctx, self + 0, g_u32(ctx, G_TOFLY_MEKA_HERO_VTABLE_PTR));
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    MOJI_MODEL_INDEX = 0x84,   /* s32 model to select */
    MOJI_CLEARED_AC = 0xAC,    /* word cleared by the constructor */
    MOJI_SIZE = 0xB0           /* bytes of a TObjCityMoji */
};

/** 8030EA78 PSO3_TObjCityMoji_Ctor (29 instructions). Constructs a city "moji" field object: runs the field-object
 *  base constructor, installs vtable 0x8048A1F4 (lis -0x7fb7; addi -0x5e0c) and the global at r13-0x6514, calls
 *  virtual method +0x1C with the argument, selects the model from +0x84 and clears +0xAC.
 *  Arguments: r3 = object, r4 / r5 passed to the base constructor, r5 also given to virtual method +0x1C.
 *  Returns the object (r3). */
void port_TObjCityMoji_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, G_OS_LIS_LEFTOVER - 0x5E0Cu);                      /* lis -0x7fb7; addi -0x5e0c */
    g_w32(ctx, self, g_u32(ctx, 0x80581F20u + (u32)(s32)(-0x6514)));
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + OBJ_VMETHOD_INIT);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, arg5);
    }
    guest_call(ctx, PSO3_TObjCityMoji_SelectModel, self, g_u32(ctx, self + MOJI_MODEL_INDEX));
    g_w32(ctx, self + MOJI_CLEARED_AC, 0);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8030EAEC PSO3_TObjCityMoji_Create (19 instructions). Allocates a 0xB0-byte TObjCityMoji and constructs it with
 *  the small-data parent word (-0x5054(r13)) and r3; returns the object, or 0 if the allocation failed. */
void port_TObjCityMoji_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, MOJI_SIZE);
    ctx->gpr[0] = obj;
    if (obj != 0) {
        const u32 parent = g_u32(ctx, G_WEIGHT_OWNER_PTR);
        obj = guest_call(ctx, PSO3_TObjCityMoji_Ctor, obj, parent, arg);
        ctx->gpr[0] = obj;
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
