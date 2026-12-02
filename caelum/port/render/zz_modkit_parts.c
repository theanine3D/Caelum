/* Character part loading (load requests, part arena, texture requests, appearance validation): the game side of
 * the Caelum Modkit's character parts. Read against the PAL instructions; compared with the original PPC code by
 * tools/check_ports_generic.py. See pso_ep3_caelum_modkit_port_scope.md, step 4 (section 1.7). */
#include "port.h"
#include <string.h>

#define g_u32(c, a) mem_read32((c), (a))
#define g_s8(c, a) ((s32)(int8_t)mem_read8((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w8(c, a, v) mem_write8((c), (a), (u8)(v))
static const u32 K_Heap_Alloc = PSO3_Heap_Alloc_80134514, K_Reader_BaseCtor = PSO3_TObject_Ctor_80134A60, K_SysFree = PSO3_SysFreeIfNotNull_8002C674,
                 K_SysAlloc = PSO3_SysAlloc_8002C654, K_Motion_Release = PSO3_TBinModel_Release, K_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74,
                 K_TBinModel_Ctor = PSO3_TBinModel_CtorLoadLists;
static const u32 REQ_VTABLE = VTABLE_TChCrLoadReq, AFS_REQ_VTABLE = VTABLE_TChCrLoadAfsTextureReq;
static const u32 ARENA_TOPS = 0x804ACAF0u, ARENA_TOPS_B = G_CHCR_BUFFER_TABLE, ARENA_SLOT = 0xA000u;

/* Field offsets of the loader objects and records below (bytes from the object / record start). */
enum {
    REQ_VTABLE_SLOT = 24,           /* vtable pointer of every request object */
    REQ_RETRY = 100,                /* retry timer (set to 5370 / 5400 on reset) */
    /* TChCrLoadAfsTextureReq */
    ATEX_LIST = 48, ATEX_OUT = 52, ATEX_COUNT = 88, ATEX_USER = 112,
    /* TChCrLoadGmNjReq (part-model load) */
    GMNJ_RESULT = 28, GMNJ_BIT = 32, GMNJ_KIND = 36, GMNJ_MASK = 40, GMNJ_NAME_A = 96, GMNJ_NAME_B = 100,
    GMNJ_MODEL = 104, GMNJ_STEPS = 116,
    /* TChCrLoadReq (character load) */
    LREQ_APPEARANCE = 56, LREQ_FLAGS_PTR = 60, LREQ_SLOT_KIND = 64, LREQ_PART_LIST = 68, LREQ_PART_LIST2 = 72,
    LREQ_MORPH_A = 76, LREQ_MORPH_B = 80, LREQ_MORPH_C = 84, LREQ_PARTS_LIST_PTR = 88, LREQ_CLASS_ENTRY = 92,
    LREQ_PARTS = 116,
    /* character config */
    CHRCFG_PART_LIST = 52, CHRCFG_APPEARANCE = 2140, CHRCFG_MORPH_C_COUNT = 2232, CHRCFG_PART_LIST2 = 2220,
    CHRCFG_MORPH_C = 2588, CHRCFG_MORPH_B_COUNT = 2596, CHRCFG_MORPH_B = 2952, CHRCFG_MORPH_A_COUNT = 2960,
    CHRCFG_MORPH_A = 3316, CHRCFG_FLAGS = 3324, CHRCFG_SCALE = 3400,
    /* appearance record (80 bytes) */
    APPEAR_COLOR24 = 24, APPEAR_SECTION = 48, APPEAR_CLASS = 49, APPEAR_FIXBITS = 50, APPEAR_CLASS_WORD = 52,
    APPEAR_PARTS = 56, APPEAR_COLORS = 72,
    /* part record (1132 bytes): parts 4.., class byte 14, three texture sets of 372 bytes from +16 */
    PREC_PARTS = 4, PREC_CLASS = 14, PSET_FIRST = 16, PSET_STRIDE = 372, PSET_USED = 4, PSET_LIST = 360, PSET_REQ = 368,
    /* character object */
    CHROBJ_MODEL0 = 52, CHROBJ_REL_IMAGE = 252, CHROBJ_REL_SIZE = 256, CHROBJ_MORPH_REQUEST = 260,
};

/* the frame and the callee-saved registers an stw / stmw at `offset` writes; restore() puts them back */
static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset, u32* keep) {
    for (u32 r = first; r < 32; r++) keep[r - first] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, keep[r - first]);
    return sp;
}
static void restore(CPUState* ctx, u32 first, const u32* keep) { for (u32 r = first; r < 32; r++) ctx->gpr[r] = keep[r - first]; }

/* `new T(args)`: Heap_Alloc(size), then the constructor on the new block with the caller's arguments */
static u32 create(CPUState* ctx, u32 size, u32 ctor, int n, u32 a, u32 b, u32 c, u32 d) {
    u32 p = guest_call(ctx, K_Heap_Alloc, size);
    if (!p) return 0;
    switch (n) {
    case 1: return guest_call(ctx, ctor, p, a);
    case 2: return guest_call(ctx, ctor, p, a, b);
    case 3: return guest_call(ctx, ctor, p, a, b, c);
    default: return guest_call(ctx, ctor, p, a, b, c, d);
    }
}

/** 80184438 PSO3_TChCrLoadAfs_Create: new 56-byte AFS loader (801843C8) with r3..r5. */
void port_TChCrLoadAfs_Create(CPUState* ctx) {
    u32 keep[3];
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    frame(ctx, 0x20, 29, 0x14, keep);
    const u32 r = create(ctx, 56, PSO3_TChCrLoadAfs_Ctor, 3, a, b, c, 0);
    restore(ctx, 29, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/** 80184B14 PSO3_TChCrLoadAfsTextureReq_Reset: the texture count (word 1 of the list at +48) to +88; for 1..8
 * textures the eight slots (+56) and the state words clear, retry timer +100 = 5370. */
void port_TChCrLoadAfsTextureReq_Reset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w32(ctx, self + ATEX_COUNT, g_u32(ctx, g_u32(ctx, self + ATEX_LIST) + 4));
    const s32 n = (s32)g_u32(ctx, self + ATEX_COUNT);
    if (n <= 0 || n > 8) return;
    for (u32 k = 0; k < 8; k++) g_w32(ctx, self + 56 + k * 4, 0);
    g_w32(ctx, self + 28, 0); g_w32(ctx, self + 44, 0); g_w32(ctx, self + 92, 0); g_w32(ctx, self + 40, 0);
    g_w32(ctx, self + REQ_RETRY, 5370); g_w32(ctx, self + 104, 0);
}

/** 80184B7C PSO3_TChCrLoadAfsTextureReq_Ctor. r3 object, r4 owner (base reader), r5 texture list, r6 result
 * slot (cleared), r7 user word (+112). */
void port_TChCrLoadAfsTextureReq_Ctor(CPUState* ctx) {
    u32 keep[4];
    const u32 self = ctx->gpr[3], a = ctx->gpr[4], list = ctx->gpr[5], out = ctx->gpr[6], user = ctx->gpr[7];
    frame(ctx, 0x20, 28, 0x10, keep);
    guest_call(ctx, K_Reader_BaseCtor, self, a, list, out, user);
    g_w32(ctx, self + REQ_VTABLE_SLOT, AFS_REQ_VTABLE);
    g_w32(ctx, self, g_u32(ctx, G_TCHCRLOADAFSTEXTUREREQ_CLASS_NAME_PTR));
    g_w32(ctx, self + ATEX_LIST, list);
    g_w32(ctx, self + ATEX_OUT, out);
    g_w32(ctx, g_u32(ctx, self + ATEX_OUT), 0);
    g_w32(ctx, self + 108, 0);
    g_w32(ctx, self + ATEX_USER, user);
    guest_call(ctx, PSO3_TChCrLoadAfsTextureReq_Reset, self);
    restore(ctx, 28, keep);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x20);
}

/** 80184C60 PSO3_TChCrLoadAfsTextureReq_CreateWithAlloc: new 404-byte texture request with r3..r6. */
void port_TChCrLoadAfsTextureReq_CreateWithAlloc(CPUState* ctx) {
    u32 keep[4];
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6];
    frame(ctx, 0x20, 28, 0x10, keep);
    const u32 r = create(ctx, 404, PSO3_TChCrLoadAfsTextureReq_Ctor, 4, a, b, c, d);
    restore(ctx, 28, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/** 80184D10 PSO3_TChCrLoadGmNjReq_UpdateLoad: one step of a part-model load. Counter +116 counts down; when it
 * runs out the old model (+104) is released and a new TBinModel (kind 6, names +96 / +100, part arena buffer of
 * kind +36) is started with 300 more steps. Otherwise, once the model is done, its first model goes to the result
 * slot (+28), its size is taken from the arena, the model is released, the request finishes (80185088), its bit
 * (+32) is cleared in the owner's mask (+40) and the request deletes itself. */
void port_TChCrLoadGmNjReq_UpdateLoad(CPUState* ctx) {
    u32 keep[2];
    const u32 self = ctx->gpr[3];
    frame(ctx, 0x10, 30, 0x8, keep);
    const s32 left = (s32)g_u32(ctx, self + GMNJ_STEPS) - 1;
    g_w32(ctx, self + GMNJ_STEPS, (u32)left);
    if (left < 0) {
        if (g_u32(ctx, self + GMNJ_MODEL)) {
            guest_call(ctx, K_Motion_Release, g_u32(ctx, self + GMNJ_MODEL), 1);
            u32 model = guest_call(ctx, K_SysAlloc, 1092);
            if (model) {
                const u32 buffer = guest_call(ctx, PSO3_ChrPartArena_Alloc_Thunk, g_u32(ctx, self + GMNJ_KIND));
                model = guest_call(ctx, K_TBinModel_Ctor, model, 6, self + GMNJ_NAME_A, self + GMNJ_NAME_B, 0, 0, buffer);
            }
            g_w32(ctx, self + GMNJ_MODEL, model);
            if (model) g_w32(ctx, self + GMNJ_STEPS, 300);
        }
    } else if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, self + GMNJ_MODEL))) {
        const u32 first = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, self + GMNJ_MODEL), 0);
        g_w32(ctx, g_u32(ctx, self + GMNJ_RESULT), first);
        if (first) {
            const u32 size = guest_call(ctx, PSO3_Object_Get428, g_u32(ctx, self + GMNJ_MODEL));
            guest_call(ctx, PSO3_ChrPartArena_Alloc, g_u32(ctx, self + GMNJ_KIND), size);
            guest_call(ctx, K_Motion_Release, g_u32(ctx, self + GMNJ_MODEL), 1);
            g_w32(ctx, self + GMNJ_MODEL, 0);
            guest_call(ctx, PSO3_TChCrLoadGmNjReq_ReleaseLoadSlot, self);
            const u32 mask = g_u32(ctx, self + GMNJ_MASK);
            g_w32(ctx, mask, g_u32(ctx, mask) & ~g_u32(ctx, self + GMNJ_BIT));
            guest_call(ctx, K_MarkForDelete, self);
        }
    }
    restore(ctx, 30, keep);
    port_frame_leave(ctx, 0x10);
}

/** 80185038 PSO3_TChCrLoadGmNjReq_New: new 120-byte part-model request (80184F9C) with r3, r4. */
void port_TChCrLoadGmNjReq_New(CPUState* ctx) {
    u32 keep[2];
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    frame(ctx, 0x10, 30, 0x8, keep);
    const u32 r = create(ctx, 120, PSO3_TChCrLoadGmNjReq_Ctor, 2, a, b, 0, 0);
    restore(ctx, 30, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/** 80185118 PSO3_List_CheckSixAt74: are all six part entries (+116) ready (80185178)? */
void port_List_CheckSixAt74(CPUState* ctx) {
    u32 keep[3];
    const u32 self = ctx->gpr[3];
    frame(ctx, 0x20, 29, 0x14, keep);
    u32 r = 1;
    for (u32 i = 0; i < 6; i++)
        if (!guest_call(ctx, PSO3_Object_Check2cIs2, g_u32(ctx, self + LREQ_PARTS + i * 4))) { r = 0; break; }
    restore(ctx, 29, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/** 801851A4 PSO3_ChrCreate_LoadAndBlendModel. For each of the six part entries (+116): its file (80185360,
 * 800FC31C) must start with an NJTL chunk; that copy is freed and the file is read again, now expecting NJCM
 * whose model tree must be in a free range (80185D10). Any failure frees the six buffers (a missing one too:
 * the original frees whatever the stack slot holds) and stops. Then a block {config +56, [+88], [+68], the
 * three morph words +104.., the six models} goes to the blend (80188BCC), the config's +72 list is updated
 * (80187B8C) and the six buffers are freed. */
void port_ChrCreate_LoadAndBlendModel(CPUState* ctx) {
    u32 keep[5];
    const u32 self = ctx->gpr[3];
    const u32 sp = frame(ctx, 0x70, 27, 0x5C, keep);
    const u32 models = sp + 16, block = sp + 40;
    int ok = 1;
    for (u32 i = 0; i < 6 && ok; i++) {
        g_w32(ctx, sp + 12, 0);
        u32 name = guest_call(ctx, PSO3_Object_GetField28, g_u32(ctx, self + LREQ_PARTS + i * 4));
        u32 file = guest_call(ctx, PSO3_NjChunk_LoadAndRelocate, name, sp + 12, sp + 8, 0, 0);
        if (!file || g_u32(ctx, sp + 8) != 0x4E4A544Cu) { ok = 0; break; }      /* "NJTL" */
        guest_call(ctx, K_SysFree, file);
        name = guest_call(ctx, PSO3_Object_GetField28, g_u32(ctx, self + LREQ_PARTS + i * 4));
        file = guest_call(ctx, PSO3_NjChunk_LoadAndRelocate, name, sp + 12, sp + 8, 0, 0);
        g_w32(ctx, models + i * 4, file);
        if (!g_u32(ctx, models + i * 4) || g_u32(ctx, sp + 8) != 0x4E4A434Du ||   /* "NJCM" */
            !guest_call(ctx, PSO3_ChrCreate_IsRangeFree, g_u32(ctx, models + i * 4))) {
            for (u32 k = 0; k < 6; k++) guest_call(ctx, K_SysFree, g_u32(ctx, models + k * 4));
            ok = 0;
            break;
        }
    }
    if (ok) {
        g_w32(ctx, block, g_u32(ctx, self + LREQ_APPEARANCE));
        g_w32(ctx, block + 4, g_u32(ctx, g_u32(ctx, self + LREQ_PARTS_LIST_PTR)));
        g_w32(ctx, block + 8, g_u32(ctx, g_u32(ctx, self + LREQ_PART_LIST)));
        for (u32 k = 0; k < 3; k++) {
            g_w32(ctx, block + 12 + k * 4, g_u32(ctx, self + 104 + k * 4));
            g_w32(ctx, block + 24 + k * 4, g_u32(ctx, models + k * 4));
            g_w32(ctx, block + 36 + k * 4, g_u32(ctx, models + 12 + k * 4));
        }
        guest_call(ctx, PSO3_NetConfig_BuildSettingsFlagsAlt_Thunk, block);
        guest_call(ctx, PSO3_ChrCreate_BlendProportionMorph, g_u32(ctx, self + LREQ_APPEARANCE) + 72);
        for (u32 k = 0; k < 6; k++) guest_call(ctx, K_SysFree, g_u32(ctx, models + k * 4));
    }
    restore(ctx, 27, keep);
    port_frame_leave(ctx, 0x70);
}

/** 80185834 PSO3_ChrCreate_LoadAndBlendModelAlt: once all six parts are ready, load and blend, clear the
 * loading bit 0x80 in the flags at [+60], release the load slot and delete the request. */
void port_ChrCreate_LoadAndBlendModelAlt(CPUState* ctx) {
    u32 keep[1];
    const u32 self = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    if (guest_call(ctx, PSO3_List_CheckSixAt74, self)) {
        guest_call(ctx, PSO3_ChrCreate_LoadAndBlendModel, self);
        const u32 flags = g_u32(ctx, self + LREQ_FLAGS_PTR);
        g_w32(ctx, flags, g_u32(ctx, flags) & 0xFFFFFF7Fu);
        guest_call(ctx, PSO3_TChCrLoadReq_ReleaseLoadSlot, self);
        guest_call(ctx, K_MarkForDelete, self);
    }
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
}

/** 80185A60 PSO3_TChCrLoadReq_Reset: +88 = [+72] + 8, +92 = the class entry 80462950 + 44 * class
 * (80186CDC of the appearance +56), the slot buffer of kind +64 rewound (80185F64), result words cleared,
 * six part entries cleared, retry timer +100 = 5400. */
void port_TChCrLoadReq_Reset(CPUState* ctx) {
    u32 keep[1];
    const u32 self = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    g_w32(ctx, self + LREQ_PARTS_LIST_PTR, g_u32(ctx, self + LREQ_PART_LIST2) + 8);
    const u32 cls = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, g_u32(ctx, self + LREQ_APPEARANCE));
    g_w32(ctx, self + LREQ_CLASS_ENTRY, G_CHR_TABLE + cls * 44);
    guest_call(ctx, PSO3_TChCrLoadReq_GetSlotBuffer, g_u32(ctx, self + LREQ_SLOT_KIND));
    g_w32(ctx, g_u32(ctx, self + LREQ_PART_LIST), 0);
    g_w32(ctx, g_u32(ctx, self + LREQ_PART_LIST2) + 4, 0);
    g_w32(ctx, g_u32(ctx, self + LREQ_PART_LIST2), 0);
    g_w32(ctx, g_u32(ctx, self + LREQ_PART_LIST2) + 8, 0);
    for (u32 i = 0; i < 6; i++) g_w32(ctx, self + LREQ_PARTS + i * 4, 0);
    g_w32(ctx, self + 140, 0);
    g_w32(ctx, self + REQ_RETRY, 5400);
    g_w32(ctx, self + 96, 0);
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
}

/** 80185B0C PSO3_TChCrLoadReq_Ctor. r3 object, r5 source record: base reader, vtable 8045D350, the record
 * copied into +56 (80185B68), then reset. Returns the object. */
void port_TChCrLoadReq_Ctor(CPUState* ctx) {
    u32 keep[2];
    const u32 self = ctx->gpr[3], b = ctx->gpr[4], src = ctx->gpr[5];
    frame(ctx, 0x10, 30, 0x8, keep);
    guest_call(ctx, K_Reader_BaseCtor, self, b, src);
    g_w32(ctx, self + REQ_VTABLE_SLOT, REQ_VTABLE);
    g_w32(ctx, self, g_u32(ctx, G_TCHCRLOADREQ_CLASS_NAME_PTR));
    guest_call(ctx, PSO3_TChCrLoadReq_CopyRecord20, self + LREQ_APPEARANCE, src);
    guest_call(ctx, PSO3_TChCrLoadReq_Reset, self);
    restore(ctx, 30, keep);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/** 80185BAC PSO3_TChCrLoadReq_Create. r3 object, r4 character config: the request points into the config
 * (appearance +2140, flags +3324, part lists +52 / +2220, the three morph records +3316 / +2952 / +2588 when
 * their counts at +2960 / +2596 / +2232 are set); slot kind = 8000F0E0(config) & 0xFFFF. */
void port_TChCrLoadReq_Create(CPUState* ctx) {
    u32 keep[2];
    const u32 self = ctx->gpr[3], cfg = ctx->gpr[4], c = ctx->gpr[5];
    frame(ctx, 0x10, 30, 0x8, keep);
    guest_call(ctx, K_Reader_BaseCtor, self, cfg, c);
    g_w32(ctx, self + REQ_VTABLE_SLOT, REQ_VTABLE);
    const u32 owner = g_u32(ctx, G_TCHCRLOADREQ_CLASS_NAME_PTR);
    g_w32(ctx, self, owner);
    g_w32(ctx, self + LREQ_APPEARANCE, cfg + CHRCFG_APPEARANCE);
    g_w32(ctx, self + LREQ_FLAGS_PTR, cfg + CHRCFG_FLAGS);
    const u32 kind = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, cfg, cfg + CHRCFG_APPEARANCE, owner);
    g_w32(ctx, self + LREQ_SLOT_KIND, kind & 0xFFFF);
    g_w32(ctx, self + LREQ_PART_LIST, cfg + CHRCFG_PART_LIST);
    g_w32(ctx, self + LREQ_PART_LIST2, cfg + CHRCFG_PART_LIST2);
    g_w32(ctx, self + LREQ_MORPH_A, 0); g_w32(ctx, self + LREQ_MORPH_B, 0); g_w32(ctx, self + LREQ_MORPH_C, 0);
    if (g_u32(ctx, cfg + CHRCFG_MORPH_A_COUNT)) g_w32(ctx, self + LREQ_MORPH_A, cfg + CHRCFG_MORPH_A);
    if (g_u32(ctx, cfg + CHRCFG_MORPH_B_COUNT)) g_w32(ctx, self + LREQ_MORPH_B, cfg + CHRCFG_MORPH_B);
    if (g_u32(ctx, cfg + CHRCFG_MORPH_C_COUNT)) g_w32(ctx, self + LREQ_MORPH_C, cfg + CHRCFG_MORPH_C);
    guest_call(ctx, PSO3_TChCrLoadReq_Reset, self);
    restore(ctx, 30, keep);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/** 80185C78 PSO3_TChCrLoadReq_CreateWithAlloc: new 144-byte request (80185B0C) with r3, r4. */
void port_TChCrLoadReq_CreateWithAlloc(CPUState* ctx) {
    u32 keep[2];
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    frame(ctx, 0x10, 30, 0x8, keep);
    const u32 r = create(ctx, 144, PSO3_TChCrLoadReq_Ctor, 2, a, b, 0, 0);
    restore(ctx, 30, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/** 80185CC8 PSO3_TChCrLoadReq_CreateWithAllocAlt: new 144-byte request (80185BAC) for the config r3. */
void port_TChCrLoadReq_CreateWithAllocAlt(CPUState* ctx) {
    u32 keep[1];
    const u32 a = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    const u32 r = create(ctx, 144, PSO3_TChCrLoadReq_Create, 1, a, 0, 0, 0);
    restore(ctx, 31, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/* the two address windows a part model must stay out of (set on first use) */
static void init_window(CPUState* ctx, s32 flag, s32 word, u32 value) {
    if (g_s8(ctx, SMALL_DATA(flag)) == 0) { g_w32(ctx, SMALL_DATA(word), value); g_w8(ctx, SMALL_DATA(flag), 1); }
}

/** 80185D10 PSO3_ChrCreate_IsRangeFree. r3 Ninja object: 1 when no flag above bit 12 is set, its model (+4) and
 * its child / sibling (+44 / +48) are outside the windows (0, 0x200000) and the whole tree passes too. */
static u32 range_free(CPUState* ctx, u32 obj) {
    u32 keep[1];
    frame(ctx, 0x10, 31, 0xC, keep);
    ctx->gpr[31] = obj;
    u32 r = 0;
    if (g_u32(ctx, obj) & 0xFFFFE000u) goto out;
    init_window(ctx, -0x4F14, -0x4F18, 0);
    init_window(ctx, -0x4F0C, -0x4F10, 0x200000);
    init_window(ctx, -0x4F04, -0x4F08, 0);
    init_window(ctx, -0x4EFC, -0x4F00, 0x200000);
    {
        const u32 child = g_u32(ctx, obj + 44), lo = g_u32(ctx, G_RANGE_FREE_CHILD_LO);
        if (child > lo && child < g_u32(ctx, G_RANGE_FREE_CHILD_HI)) goto out;
        const u32 sib = g_u32(ctx, obj + 48);
        if (sib > lo && sib < g_u32(ctx, G_RANGE_FREE_CHILD_HI)) goto out;
        const u32 model = g_u32(ctx, obj + 4);
        if (model > g_u32(ctx, G_RANGE_FREE_MODEL_LO) && model < g_u32(ctx, G_RANGE_FREE_MODEL_HI)) goto out;
        if (child && !range_free(ctx, child)) goto out;
        if (g_u32(ctx, obj + 48) && !range_free(ctx, g_u32(ctx, obj + 48))) goto out;
        r = 1;
    }
out:
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
    return r;
}
void port_ChrCreate_IsRangeFree(CPUState* ctx) { ctx->gpr[3] = range_free(ctx, ctx->gpr[3]); }

/** 80185E54 PSO3_ChrPartArena_Alloc. r3 kind, r4 size: takes the size (rounded up to 32) from the kind's
 * 0xA000-byte slot of the arena (kinds 0-3 at r13-0x4EF0, tops 804ACAF0; kinds 4.. at r13-0x4EEC, tops
 * 804ACB00); returns the new top, or 0 when there's no arena, the size is outside 0..0xA000 or the slot is full. */
void port_ChrPartArena_Alloc(CPUState* ctx) {
    u32 keep[2];
    const s32 kind = (s32)ctx->gpr[3];
    s32 size = (s32)ctx->gpr[4];
    frame(ctx, 0x10, 30, 0x8, keep);
    u32 r = 0;
    if (g_u32(ctx, G_CHCR_INIT_FLAG_8057D030)) {
        guest_call(ctx, PSO3_Object_CheckIndexBound, (u32)kind, (u32)size);
        if (size >= 0 && size <= (s32)ARENA_SLOT) {
            const u32 rounded = (u32)(size + 31) & ~31u;
            const s32 k = kind < 4 ? kind : kind - 4;
            const u32 tops = kind < 4 ? ARENA_TOPS : ARENA_TOPS_B, base = g_u32(ctx, SMALL_DATA(kind < 4 ? -0x4EF0 : -0x4EEC));
            const u32 top = g_u32(ctx, tops + (u32)k * 4) + rounded;
            if (top < base + (u32)(k + 1) * ARENA_SLOT) { g_w32(ctx, tops + (u32)k * 4, top); r = top; }
        }
    }
    restore(ctx, 30, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/** 80185F40 PSO3_ChrPartArena_Alloc_Thunk: the current top of kind r3 (an allocation of 0 bytes). */
void port_ChrPartArena_Alloc_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ChrPartArena_Alloc, ctx->gpr[3], 0);
    port_frame_leave(ctx, 0x10);
}

/** 80185F64 PSO3_TChCrLoadReq_GetSlotBuffer. r3 kind: rewinds the kind's arena slot to its start and returns it
 * (0 without an arena). */
void port_TChCrLoadReq_GetSlotBuffer(CPUState* ctx) {
    u32 keep[1];
    const s32 kind = (s32)ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    u32 r = 0;
    if (g_u32(ctx, G_CHCR_INIT_FLAG_8057D030)) {
        guest_call(ctx, PSO3_Object_CheckIndexBound, (u32)kind);
        const s32 k = kind < 4 ? kind : kind - 4;
        const u32 tops = kind < 4 ? ARENA_TOPS : ARENA_TOPS_B, base = g_u32(ctx, SMALL_DATA(kind < 4 ? -0x4EF0 : -0x4EEC));
        r = base + (u32)k * ARENA_SLOT;
        g_w32(ctx, tops + (u32)k * 4, r);
    }
    restore(ctx, 31, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/** 801864A4 PSO3_Player_GetScaleOrMinus1: PlayerVisual_GetEntry of the table at r13-0x4EE4, -1 without one. */
void port_Player_GetScaleOrMinus1(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 table = g_u32(ctx, G_CHARAMAKE_MAIN_MENU);
    ctx->gpr[3] = table ? guest_call(ctx, PSO3_PlayerVisual_GetEntry, table) : (u32)-1;
    port_frame_leave(ctx, 0x10);
}

/** 801866D8 PSO3_ChrModel_DrawEnvMapTinted_Thunk: 801865A0(r3, r4, 0) with f1 = r2-0x57AC. */
void port_ChrModel_DrawEnvMapTinted_Thunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    u32 bits = g_u32(ctx, ctx->gpr[2] - 0x57ACu);
    float f; memcpy(&f, &bits, 4);
    ctx->fpr[1] = ctx->ps1[1] = (f64)f;
    guest_call(ctx, PSO3_ChrModel_DrawEnvMapTinted_801865A0, a, b, 0);
    port_frame_leave(ctx, 0x10);
}

/** 801867C8 PSO3_ChrCreate_ValidateAppearanceAndParts. r3 character config: fixes the appearance (+2140,
 * 80186820), stores its scale (80186554) at +3400, rebuilds the three part lists (80186B40) and starts a load
 * request (80185CC8). */
void port_ChrCreate_ValidateAppearanceAndParts(CPUState* ctx) {
    u32 keep[1];
    const u32 cfg = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    guest_call(ctx, PSO3_CharAppearance_ValidateAndFix, cfg + CHRCFG_APPEARANCE);
    guest_call(ctx, PSO3_Player_GetScaleFactor, cfg + CHRCFG_APPEARANCE);
    const float scale = (float)ctx->fpr[1];
    u32 bits; memcpy(&bits, &scale, 4);
    g_w32(ctx, cfg + CHRCFG_SCALE, bits);
    guest_call(ctx, PSO3_ChrCreate_GetPartTextureSets, cfg + CHRCFG_MORPH_C_COUNT, cfg + CHRCFG_MORPH_B_COUNT, cfg + CHRCFG_MORPH_A_COUNT, cfg + CHRCFG_APPEARANCE);
    guest_call(ctx, PSO3_TChCrLoadReq_CreateWithAllocAlt, cfg);
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
}

/* ---- batch B: appearance validation, part texture sets, part model lists ---- */

/* An original loop that never ends on impossible data spins forever here too. tools/check_ports_generic.py
 * sets the hook so a generated input that reaches such a trap is skipped instead of hanging the check. */
void (*port_trap_hook)(CPUState*) = 0;
static void trap(CPUState* ctx) { if (port_trap_hook) port_trap_hook(ctx); for (;;) {} }

#define g_s16(c, a) ((s32)(int16_t)mem_read16((c), (a)))
#define g_u8(c, a) ((u32)mem_read8((c), (a)))
#define g_w16(c, a, v) mem_write16((c), (a), (u16)(v))
static const u32 CLASS_LIMITS = G_CHR_TABLE, PART_RECORDS = G_CM_PART_TABLE, PART_RECORD_SIZE = 1132;
static const u32 PART_RECORDS_END = G_CM_PART_TABLE + 0x23600u;

/** 80186820 PSO3_CharAppearance_ValidateAndFix. r3 appearance record. Returns 1 when it was valid, else fixes it
 * and returns 0:
 * - name (+0): empty, no terminator in 13 bytes, a byte outside 32..126, or only spaces -> "---";
 * - +24: a top byte other than 0xFF -> FFDFF56E;
 * - +48 section: -1 -> 0, outside 0..9 -> value % 10 (fix bit 1);
 * - +49 class: outside 0..11 -> 0 (fix bit 2); +52 must equal the class's word at 8045D48C (fix bit 4);
 * - +56 the first five part numbers: negative, or not below the class limit (80462950 + 44 * class; a limit of 0
 *   allows only 0) -> 0; the other three: outside 0..255 -> 0;
 * - the colours at +72 (80186C48) must pass. Fix bits are or-ed into +50. */
void port_CharAppearance_ValidateAndFix(CPUState* ctx) {
    u32 keep[3];
    const u32 a = ctx->gpr[3];
    frame(ctx, 0x20, 29, 0x14, keep);
    u32 ok = 1, fixes = 0;
    int bad = g_s8(ctx, a) == 0;
    if (!bad) {
        int terminated = 0;
        for (u32 i = 0; i < 13; i++) if (g_s8(ctx, a + i) == 0) { terminated = 1; break; }
        if (!terminated) bad = 1;
    }
    if (!bad)
        for (u32 p = a; g_s8(ctx, p) != 0; p++) { const s32 ch = g_s8(ctx, p); if (ch < 32 || ch >= 127) { bad = 1; break; } }
    if (!bad) {
        u32 p = a;
        while (g_u8(ctx, p) == 32) p++;
        if (g_s8(ctx, p) == 0) bad = 1;
    }
    if (bad) { g_w8(ctx, a + 2, 45); ok = 0; g_w8(ctx, a + 1, 45); g_w8(ctx, a, 45); g_w8(ctx, a + 3, 0); }
    if (((g_u32(ctx, a + APPEAR_COLOR24) & 0xFF000000u) + 0x01000000u) != 0) g_w32(ctx, a + APPEAR_COLOR24, 0xFFDFF56Eu);
    if (g_s8(ctx, a + APPEAR_SECTION) == -1) g_w8(ctx, a + APPEAR_SECTION, 0);
    {
        const s32 v = g_s8(ctx, a + APPEAR_SECTION);
        if (v < 0 || v >= 10) { fixes |= 1; ok = 0; g_w8(ctx, a + APPEAR_SECTION, (u32)(v % 10)); }
    }
    {
        const s32 v = g_s8(ctx, a + APPEAR_CLASS);
        if (v < 0 || v >= 12) { g_w8(ctx, a + APPEAR_CLASS, 0); fixes |= 2; ok = 0; }
    }
    {
        const u32 want = g_u32(ctx, G_CHAR_APPEARANCE_CLASS_TABLE + (u32)g_s8(ctx, a + APPEAR_CLASS) * 4);
        if (g_u32(ctx, a + APPEAR_CLASS_WORD) != want) { g_w32(ctx, a + APPEAR_CLASS_WORD, want); fixes |= 4; ok = 0; }
    }
    const u32 limits = CLASS_LIMITS + (u32)g_s8(ctx, a + APPEAR_CLASS) * 44;
    for (u32 i = 0; i < 5; i++) {
        const s32 lim = g_s16(ctx, limits + i * 2), v = g_s16(ctx, a + APPEAR_PARTS + i * 2);
        if (v < 0 || (lim == 0 && v != 0) || (lim > 0 && v >= lim)) { g_w16(ctx, a + APPEAR_PARTS + i * 2, 0); ok = 0; }
    }
    for (u32 i = 5; i < 8; i++) {
        const s32 v = g_s16(ctx, a + APPEAR_PARTS + i * 2);
        if (v < 0 || v > 255) { g_w16(ctx, a + APPEAR_PARTS + i * 2, 0); ok = 0; }
    }
    if (guest_call(ctx, PSO3_Vec2_ClampCheck, a + APPEAR_COLORS)) ok = 0;
    if (fixes) g_w8(ctx, a + APPEAR_FIXBITS, g_u8(ctx, a + APPEAR_FIXBITS) | fixes);
    restore(ctx, 29, keep);
    ctx->gpr[3] = ok;
    port_frame_leave(ctx, 0x20);
}

/** 80186C9C PSO3_GetGlobal54A8ForScene: 1 in scene 0xF (8000E9C8) or when 8001FAA0 says so. */
void port_GetGlobal54A8ForScene(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 15 || guest_call(ctx, PSO3_GetGlobal54A8_8001FAA0) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 80187514 PSO3_PlayerVisual_Compare: does the part record r3 (class byte +14, five parts +4) match the
 * appearance r4 (+48, +56)? */
void port_PlayerVisual_Compare(CPUState* ctx) {
    const u32 rec = ctx->gpr[3], app = ctx->gpr[4];
    u32 r = g_s8(ctx, rec + PREC_CLASS) == g_s8(ctx, app + APPEAR_SECTION);
    for (u32 i = 0; i < 5 && r; i++) if (g_s16(ctx, rec + PREC_PARTS + i * 2) != g_s16(ctx, app + APPEAR_PARTS + i * 2)) r = 0;
    ctx->gpr[3] = r;
}

/** 80187570 PSO3_PlayerVisual_CountMismatch: how many of the five parts and the class byte differ. */
void port_PlayerVisual_CountMismatch(CPUState* ctx) {
    const u32 rec = ctx->gpr[3], app = ctx->gpr[4];
    u32 n = 0;
    for (u32 i = 0; i < 5; i++) if (g_s16(ctx, rec + PREC_PARTS + i * 2) != g_s16(ctx, app + APPEAR_PARTS + i * 2)) n++;
    if (g_s8(ctx, rec + PREC_CLASS) != g_s8(ctx, app + APPEAR_SECTION)) n++;
    ctx->gpr[3] = n;
}

/** 801875C8 PSO3_PlayerVisual_CopyFromConfig: the five parts and the class byte of the appearance r4 into r3. */
void port_PlayerVisual_CopyFromConfig(CPUState* ctx) {
    const u32 rec = ctx->gpr[3], app = ctx->gpr[4];
    for (u32 i = 0; i < 5; i++) g_w16(ctx, rec + PREC_PARTS + i * 2, (u32)g_s16(ctx, app + APPEAR_PARTS + i * 2));
    g_w8(ctx, rec + PREC_CLASS, g_u8(ctx, app + APPEAR_SECTION));
}

/* the 80-byte appearance at `from` into the frame at sp+8 (the original's word-pair copy) */
static void copy80(CPUState* ctx, u32 to, u32 from) { for (u32 k = 0; k < 80; k += 4) g_w32(ctx, to + k, g_u32(ctx, from + k)); }

/** 801875F8 PSO3_TCMCharacter_RequestPartLoad. r3 part slot. When slots are ready (80187AF0 > 0), the current
 * appearance (r13-0x4EE8) is copied; slot 0..4 tries the next free costume (801876C4), other slots only check
 * that nothing for it is loading. Then a free part record (80187A30; if none, one is released with 80187840)
 * gets the appearance's texture sets (80187940). */
void port_TCMCharacter_RequestPartLoad(CPUState* ctx) {
    u32 keep[1];
    const s32 slot = (s32)ctx->gpr[3];
    const u32 sp = frame(ctx, 0x60, 31, 0x5C, keep);
    if ((s32)guest_call(ctx, PSO3_Battle_CountReadySlots) > 0) {
        copy80(ctx, sp + 8, g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038));
        int go;
        if (slot < 0 || slot >= 5) go = !guest_call(ctx, PSO3_ChrPartCache_IsAnyLoading, sp + 8);
        else go = !guest_call(ctx, PSO3_ChrPartCache_IsAnyLoading, sp + 8) || guest_call(ctx, PSO3_CharVisual_SyncCostumeIfLoaded, sp + 8, (u32)slot);
        if (go) {
            u32 rec = guest_call(ctx, PSO3_Battle_FindFirstActive);
            if (!rec) {
                if (!guest_call(ctx, PSO3_TCMCharacter_ReleaseTexturesThunk, 1)) go = 0;
                else rec = guest_call(ctx, PSO3_Battle_FindFirstActive);
            }
            if (go) guest_call(ctx, PSO3_ChrCreate_ApplyPartTextureSets, rec, sp + 8);
        }
    }
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x60);
}

/** 801876C4 PSO3_CharVisual_SyncCostumeIfLoaded. r3 appearance, r4 part slot. The original walks the slot's part
 * number forward and then backward through the class's range back to where it started (the store and check
 * in between are never reached) and returns 0. Part numbers whose walk can't come back loop forever there. */
void port_CharVisual_SyncCostumeIfLoaded(CPUState* ctx) {
    u32 keep[5];
    const u32 src = ctx->gpr[3];
    const u32 slot = ctx->gpr[4];
    const u32 sp = frame(ctx, 0x70, 27, 0x5C, keep);
    copy80(ctx, sp + 8, src);
    const u32 cls = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, sp + 8);
    const s32 start = g_s16(ctx, sp + 64 + slot * 2), count = g_s16(ctx, CLASS_LIMITS + cls * 44 + slot * 2);
    /* forward: start+1 .. wraps to 0 at count; comes back only from 0, or from 0 < start < count */
    if (!(start == 0 || (start > 0 && start < count))) trap(ctx);
    /* backward: start-1 .. wraps to count-1 below 0; comes back only for 0 <= start < count, or start == count-1 */
    if (!((start >= 0 && start < count) || start == count - 1)) trap(ctx);
    restore(ctx, 27, keep);
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x70);
}

/** 801877B8 PSO3_TCMCharacter_ReleasePartTextures: releases each of the three texture lists (+376, +748,
 * +1120) whose set is used (+20 / +392 / +764) and loaded (+16 / +388 / +760). */
void port_TCMCharacter_ReleasePartTextures(CPUState* ctx) {
    u32 keep[1];
    const u32 rec = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    for (u32 k = 0; k < 3; k++) {
        const u32 b = rec + PSET_FIRST + k * PSET_STRIDE;
        if (g_u32(ctx, b + PSET_USED) && g_u32(ctx, b)) guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, b + PSET_LIST);
    }
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
}

static int sets_settled(CPUState* ctx, u32 rec) {
    for (u32 k = 0; k < 3; k++) { const u32 b = rec + PSET_FIRST + k * PSET_STRIDE; if (g_u32(ctx, b + PSET_USED) && !g_u32(ctx, b)) return 0; }
    return 1;
}

/** 80187840 PSO3_TCMCharacter_ReleaseTexturesThunk. r3 how many: frees up to that many part records (from the
 * last, skipping the current one at r13-0x4EC0 and records still loading), preferring those that differ most
 * from the current appearance (4 differences down to 1). Returns how many were freed. */
void port_TCMCharacter_ReleaseTexturesThunk(CPUState* ctx) {
    u32 keep[6];
    const s32 want = (s32)ctx->gpr[3];
    frame(ctx, 0x20, 26, 0x8, keep);
    guest_call(ctx, PSO3_Player_GetScaleOrMinus1, (u32)want);
    s32 freed = 0;
    const u32 last = PART_RECORDS + 0x20000u + 12692u;
    for (s32 need = 4; need >= 1; need--) {
        for (u32 rec = last; rec >= PART_RECORDS; rec -= PART_RECORD_SIZE) {
            if (rec == g_u32(ctx, G_CMCHAR_CUR_PART_REC) || !g_u32(ctx, rec) || !sets_settled(ctx, rec)) continue;
            if ((s32)guest_call(ctx, PSO3_PlayerVisual_CountMismatch, rec, g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038)) < need) continue;
            g_w32(ctx, rec, 0);
            guest_call(ctx, PSO3_TCMCharacter_ReleasePartTextures, rec);
            if (++freed == want) goto done;
        }
    }
done:
    restore(ctx, 26, keep);
    ctx->gpr[3] = (u32)freed;
    port_frame_leave(ctx, 0x20);
}

/** 80187940 PSO3_ChrCreate_ApplyPartTextureSets. r3 part record, r4 appearance: picks the three texture sets
 * (80186B40), starts an AFS texture request (80184C60 on the loader at r13-0x4EC4) for each set in use, marks the
 * record busy (+0) and stores the appearance's parts in it (801875C8). */
void port_ChrCreate_ApplyPartTextureSets(CPUState* ctx) {
    u32 keep[4];
    const u32 rec = ctx->gpr[3], app = ctx->gpr[4];
    frame(ctx, 0x20, 28, 0x10, keep);
    guest_call(ctx, PSO3_ChrCreate_GetPartTextureSets, rec + PSET_FIRST + PSET_USED, rec + PSET_FIRST + PSET_STRIDE + PSET_USED, rec + PSET_FIRST + 2 * PSET_STRIDE + PSET_USED, app);
    const u32 cls = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, app);
    g_w32(ctx, rec, 0);
    for (u32 k = 0; k < 3; k++) {
        const u32 b = rec + PSET_FIRST + k * PSET_STRIDE;
        if (g_u32(ctx, b + PSET_USED)) {
            g_w32(ctx, b + PSET_REQ, guest_call(ctx, PSO3_TChCrLoadAfsTextureReq_CreateWithAlloc, g_u32(ctx, G_CM_SELF), b + PSET_LIST, b, cls));
            g_w32(ctx, rec, 1);
        }
    }
    guest_call(ctx, PSO3_PlayerVisual_CopyFromConfig, rec, app);
    restore(ctx, 28, keep);
    port_frame_leave(ctx, 0x20);
}

/** 80187A30 PSO3_Battle_FindFirstActive: the first free part record (word 0 clear), else 0. */
void port_Battle_FindFirstActive(CPUState* ctx) {
    u32 r = 0;
    const u32 n = (0x20000u + 14955u) / PART_RECORD_SIZE;
    for (u32 i = 0, p = PART_RECORDS; i < n; i++, p += PART_RECORD_SIZE) if (!g_u32(ctx, p)) { r = p; break; }
    ctx->gpr[3] = r;
}

/** 80187A78 PSO3_ChrPartCache_IsAnyLoading: is a used part record already for the appearance r3 (80187514)? */
void port_ChrPartCache_IsAnyLoading(CPUState* ctx) {
    u32 keep[3];
    const u32 app = ctx->gpr[3];
    frame(ctx, 0x20, 29, 0x14, keep);
    u32 r = 0;
    for (u32 p = PART_RECORDS; p < PART_RECORDS_END; p += PART_RECORD_SIZE)
        if (g_u32(ctx, p) && guest_call(ctx, PSO3_PlayerVisual_Compare, p, app)) { r = 1; break; }
    restore(ctx, 29, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/** 80187AF0 PSO3_Battle_CountReadySlots: 2 minus the texture sets still loading in used part records. */
void port_Battle_CountReadySlots(CPUState* ctx) {
    s32 n = 2;
    const u32 count = (0x20000u + 14955u) / PART_RECORD_SIZE;
    for (u32 i = 0, p = PART_RECORDS; i < count; i++, p += PART_RECORD_SIZE) {
        if (!g_u32(ctx, p)) continue;
        for (u32 k = 0; k < 3; k++) { const u32 b = p + PSET_FIRST + k * PSET_STRIDE; if (g_u32(ctx, b + PSET_USED) && !g_u32(ctx, b)) n--; }
    }
    ctx->gpr[3] = (u32)n;
}

/** 80188988 PSO3_ChrCreate_MorphIfBit10. r3 character: once the model archive (r13-0x4EAC) is loaded and the
 * character asks for it (+260): builds the part models (80189198), picks the morph targets of the appearance's
 * section / class from the tables 804D4B28 / 804D4B78 / 804D4BC8, relocates the morph REL (8018944C of +252,
 * +256), applies the slot tables (80188CEC, 80188C64), updates the part list (80187B8C) and flags the morph. */
void port_ChrCreate_MorphIfBit10(CPUState* ctx) {
    u32 keep[2];
    const u32 chr = ctx->gpr[3];
    frame(ctx, 0x10, 30, 0x8, keep);
    if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, G_CM_MODEL)) && g_u32(ctx, chr + CHROBJ_MORPH_REQUEST)) {
        guest_call(ctx, PSO3_CharVisual_BuildPartModelsIfLoaded_Thunk, chr);
        const u32 app = g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038);
        u32 i = (u32)g_s16(ctx, app + 64) * 8;
        if (g_u32(ctx, G_CMCHAR_TINT_TABLE + i) == 1) g_w32(ctx, G_CM_MORPH_A, g_u32(ctx, G_CMCHAR_TINT_TABLE + i + 4));
        if (g_u32(ctx, G_CMCHAR_PART_TABLE + i) == 1) g_w32(ctx, G_CM_MORPH_B, g_u32(ctx, G_CMCHAR_PART_TABLE + i + 4));
        i = (u32)g_s16(ctx, app + 62) * 8;
        if (g_u32(ctx, G_CMCHAR_MODEL_TABLE + i) == 1) g_w32(ctx, G_CM_MORPH_C, g_u32(ctx, G_CMCHAR_MODEL_TABLE + i + 4));
        g_w32(ctx, G_CHCR_MORPH_REL, guest_call(ctx, PSO3_TFileEntry_ReleaseAndDtor, g_u32(ctx, chr + CHROBJ_REL_IMAGE), g_u32(ctx, chr + CHROBJ_REL_SIZE)));
        guest_call(ctx, PSO3_NetConfig_BuildSettingsFlagsAlt2, app, g_u32(ctx, chr + CHROBJ_MODEL0));
        guest_call(ctx, PSO3_NetConfig_BuildSettingsFlagsAlt_Thunk2, app, g_u32(ctx, G_CM_MORPH_C));
        guest_call(ctx, PSO3_ChrCreate_BlendProportionMorph, g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038) + 72);
        g_w32(ctx, G_QVM_G_WRITING, 0);
        g_w32(ctx, G_SD_TCMCHAR_STATE, 1);
    }
    restore(ctx, 30, keep);
    port_frame_leave(ctx, 0x10);
}

static const u32 K_ApplySlot = PSO3_NetConfig_BuildSettingsFlagsAlt, K_ProcessEntry = PSO3_Table_ProcessEntry;

/** 80188C64 PSO3_NetConfig_BuildSettingsFlagsAlt_Thunk2. r3 appearance, r4 model: clears the five / 7x5 slot
 * tables (80188DF0), applies table 804B0388 and, for the appearance's +62 entry of the morph REL (r13-0x4EB0),
 * its seven lists to 804B03B0 + 40 * k (800A03A8). */
void port_NetConfig_BuildSettingsFlagsAlt_Thunk2(CPUState* ctx) {
    u32 keep[5];
    const u32 app = ctx->gpr[3], model = ctx->gpr[4];
    frame(ctx, 0x20, 27, 0xC, keep);
    guest_call(ctx, PSO3_Table_ApplySlots35, app, model);
    guest_call(ctx, K_ApplySlot, model, G_CHAR_PART_SLOT_TABLE_A);
    const u32 idx = (u32)(g_s16(ctx, app + 62) + 1) * 4;
    for (u32 k = 0; k < 7; k++) {
        const u32 list = g_u32(ctx, g_u32(ctx, idx + g_u32(ctx, G_CHCR_MORPH_REL)) + k * 4);
        guest_call(ctx, K_ApplySlot, list, G_SMALL_SOURCES + k * 40);
    }
    restore(ctx, 27, keep);
    port_frame_leave(ctx, 0x20);
}

/** 80188CEC PSO3_NetConfig_BuildSettingsFlagsAlt2. r4 model: clears the 65 / 7x65 slot tables (80188D64),
 * applies table 804B04C8 and the morph REL's first entry's seven lists to 804B06D0 + 520 * k. */
void port_NetConfig_BuildSettingsFlagsAlt2(CPUState* ctx) {
    u32 keep[4];
    const u32 app = ctx->gpr[3], model = ctx->gpr[4];
    frame(ctx, 0x20, 28, 0x10, keep);
    guest_call(ctx, PSO3_Table_ApplySlots287, app, model);
    guest_call(ctx, K_ApplySlot, model, G_CHAR_PART_SLOT_TABLE_B);
    for (u32 k = 0; k < 7; k++) {
        const u32 list = g_u32(ctx, g_u32(ctx, g_u32(ctx, G_CHCR_MORPH_REL)) + k * 4);
        guest_call(ctx, K_ApplySlot, list, G_CHAR_BODY_SLOT_TABLES + k * 520);
    }
    restore(ctx, 28, keep);
    port_frame_leave(ctx, 0x20);
}

/** 80188D64 PSO3_Table_ApplySlots287: resets (80188E7C) the 65 entries at 804B04C8 and 7 x 65 at 804B06D0. */
void port_Table_ApplySlots287(CPUState* ctx) {
    u32 keep[5];
    frame(ctx, 0x20, 27, 0xC, keep);
    for (u32 i = 0; i < 65; i++) guest_call(ctx, K_ProcessEntry, G_CHAR_PART_SLOT_TABLE_B + i * 8);
    for (u32 k = 0; k < 7; k++) for (u32 i = 0; i < 65; i++) guest_call(ctx, K_ProcessEntry, G_CHAR_BODY_SLOT_TABLES + k * 520 + i * 8);
    restore(ctx, 27, keep);
    port_frame_leave(ctx, 0x20);
}

/** 80188DF0 PSO3_Table_ApplySlots35: resets the 5 entries at 804B0388 and 7 x 5 at 804B03B0. */
void port_Table_ApplySlots35(CPUState* ctx) {
    u32 keep[5];
    frame(ctx, 0x20, 27, 0xC, keep);
    for (u32 i = 0; i < 5; i++) guest_call(ctx, K_ProcessEntry, G_CHAR_PART_SLOT_TABLE_A + i * 8);
    for (u32 k = 0; k < 7; k++) for (u32 i = 0; i < 5; i++) guest_call(ctx, K_ProcessEntry, G_SMALL_SOURCES + k * 40 + i * 8);
    restore(ctx, 27, keep);
    port_frame_leave(ctx, 0x20);
}

/** 80188E7C PSO3_Table_ProcessEntry: 80188EA4(r3, 8045DAA4). */
void port_Table_ProcessEntry(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Struct_Copy2WordsG, ctx->gpr[3], 0x8045DAA4u);
    port_frame_leave(ctx, 0x10);
}

/** 80188F34 PSO3_ChrCreate_BuildPartModelList. r4 result slot (cleared), r5 list of model flags (none: returns
 * r8), r6 output pairs, r7 part kind, r8 next model index. For the class's count of that part (at least 1):
 * a used entry gets {1, model r8++ of the archive at r13-0x4EAC}, an unused one {0, 0}. The appearance's chosen
 * entry (+56 + 2 * kind) is then read past the end of the written pairs into r13-0x4EB4 (as the original
 * does). Returns the next model index. */
void port_ChrCreate_BuildPartModelList(CPUState* ctx) {
    u32 keep[9];
    u32 list = ctx->gpr[5], dst = ctx->gpr[6];
    const u32 out = ctx->gpr[4], kind = ctx->gpr[7];
    u32 next = ctx->gpr[8];
    frame(ctx, 0x30, 23, 0xC, keep);
    g_w32(ctx, out, 0);
    if (list) {
        const u32 app = g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038);
        const u32 cls = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, app);
        s32 n = g_s16(ctx, CLASS_LIMITS + cls * 44 + kind * 2);
        if (n == 0) n = 1;
        for (s32 i = 0; i < n; i++, list += 4, dst += 8) {
            if (!g_u32(ctx, list)) { g_w32(ctx, dst, 0); g_w32(ctx, dst + 4, 0); }
            else {
                g_w32(ctx, dst, 1);
                const u32 at = next++;
                g_w32(ctx, dst + 4, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_CM_MODEL), at));
            }
        }
        const s32 chosen = g_s16(ctx, app + kind * 2 + APPEAR_PARTS);
        g_w32(ctx, G_CM_MORPH_C, g_u32(ctx, dst + (u32)chosen * 8 + 4));
    }
    restore(ctx, 23, keep);
    ctx->gpr[3] = next;
    port_frame_leave(ctx, 0x30);
}

/** 8018901C PSO3_CharVisual_BuildPartModelsIfLoaded. r3 character: model 0 of the archive goes to +52, then the
 * class's three part lists (+20, +16, +24 of the class entry) are built (80188F34) into the tables at 804D4B78 /
 * 804D4B28 / 804D4BC8, their results to r13-0x4EB8 / -0x4EBC / -0x4EB4. */
void port_CharVisual_BuildPartModelsIfLoaded(CPUState* ctx) {
    u32 keep[4];
    const u32 chr = ctx->gpr[3];
    frame(ctx, 0x20, 28, 0x10, keep);
    const u32 tables = G_CHAR_PART_SLOT_TABLE_A + 0x20000u;
    const u32 app = g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038);
    const u32 cls = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, app);
    const u32 entry = CLASS_LIMITS + cls * 44;
    g_w32(ctx, tables + 18536, 1);
    g_w32(ctx, chr + CHROBJ_MODEL0, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_CM_MODEL), 0));
    u32 next = guest_call(ctx, PSO3_ChrCreate_BuildPartModelList, chr, G_CM_MORPH_B, g_u32(ctx, entry + 20), tables + 18416, 4, 1);
    next = guest_call(ctx, PSO3_ChrCreate_BuildPartModelList, chr, G_CM_MORPH_A, g_u32(ctx, entry + 16), tables + 18336, 4, next);
    guest_call(ctx, PSO3_ChrCreate_BuildPartModelList, chr, G_CM_MORPH_C, g_u32(ctx, entry + 24), tables + 18496, 3, next);
    guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, app);
    restore(ctx, 28, keep);
    port_frame_leave(ctx, 0x20);
}

/** 801890E4 PSO3_Table_Apply15: 80189184 on the 10 + 10 + 5 morph-target entries with 803F49D8. */
void port_Table_Apply15(CPUState* ctx) {
    u32 keep[5];
    frame(ctx, 0x20, 27, 0xC, keep);
    for (u32 k = 0; k < 10; k++) {
        guest_call(ctx, PSO3_Struct_Copy2WordsF, G_CMCHAR_TINT_TABLE + k * 8, G_CMCHAR_ZERO_ENTRY);
        guest_call(ctx, PSO3_Struct_Copy2WordsF, G_CMCHAR_PART_TABLE + k * 8, G_CMCHAR_ZERO_ENTRY);
    }
    for (u32 k = 0; k < 5; k++) guest_call(ctx, PSO3_Struct_Copy2WordsF, G_CMCHAR_MODEL_TABLE + k * 8, G_CMCHAR_ZERO_ENTRY);
    restore(ctx, 27, keep);
    port_frame_leave(ctx, 0x20);
}

/** 80189198 PSO3_CharVisual_BuildPartModelsIfLoaded_Thunk: 801890E4, then 8018901C(r3). */
void port_CharVisual_BuildPartModelsIfLoaded_Thunk(CPUState* ctx) {
    u32 keep[1];
    const u32 chr = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    guest_call(ctx, PSO3_Table_Apply15, chr);
    guest_call(ctx, PSO3_CharVisual_BuildPartModelsIfLoaded, chr);
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
}

/** 8018944C PSO3_TFileEntry_ReleaseAndDtor. r3 REL image, r4 its size: applies the REL's relocations (trailer
 * at the end - 32: list offset, count; each u16 step * 4 moves to the next word, which gets the image address
 * added) and returns the root (trailer +16, relocated), with a stack file entry around it. */
void port_TFileEntry_ReleaseAndDtor(CPUState* ctx) {
    u32 keep[2];
    const u32 base = ctx->gpr[3], size = ctx->gpr[4];
    const u32 sp = frame(ctx, 0x50, 30, 0x48, keep);
    guest_call(ctx, PSO3_Object_CtorThunk26, sp + 8);
    const u32 trailer = base + size - 32;
    g_w32(ctx, sp + 36, base);
    g_w32(ctx, sp + 40, size);
    u32 step = g_u32(ctx, trailer) + base, word = base;
    for (u32 n = g_u32(ctx, trailer + 4); n; n--) {
        const u32 h = mem_read16(ctx, step);
        step += 2;
        word += (h << 2) & 0x3FFFCu;
        g_w32(ctx, word, g_u32(ctx, word) + g_u32(ctx, sp + 36));
    }
    const u32 root = g_u32(ctx, trailer + 16) + g_u32(ctx, sp + 36);
    g_w32(ctx, sp + 44, root);
    guest_call(ctx, PSO3_TFileEntry_Dtor, sp + 8, (u32)-1);
    restore(ctx, 30, keep);
    ctx->gpr[3] = root;
    port_frame_leave(ctx, 0x50);
}

/** 8002516C PSO3_CharVisual_Copy: the appearance record r4 into r3 (the 15-byte name at +29 through 803402AC). */
void port_CharVisual_Copy(CPUState* ctx) {
    u32 keep[2];
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    frame(ctx, 0x10, 30, 0x8, keep);
    for (u32 k = 0; k < 28; k += 4) g_w32(ctx, dst + k, g_u32(ctx, src + k));
    g_w8(ctx, dst + 28, g_u8(ctx, src + 28));
    guest_call(ctx, SDK___copy, dst + 29, src + 29, 15);
    g_w32(ctx, dst + 44, g_u32(ctx, src + 44));
    for (u32 k = 48; k < 52; k++) g_w8(ctx, dst + k, g_u8(ctx, src + k));
    for (u32 k = 52; k < 80; k += 4) g_w32(ctx, dst + k, g_u32(ctx, src + k));
    restore(ctx, 30, keep);
    ctx->gpr[3] = dst;
    port_frame_leave(ctx, 0x10);
}
