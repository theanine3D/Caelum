/* nj_rndb.c - render: 89 port(s), split out of hand_rndb.c, hand_rndc.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"
/* TPathProjectile fields (named in readability round 3). */
enum {
    PROJ_TABLE_ROW = 0xD8,   /* index of the PROJ_TABLE row in use */
};

/* ProjectileRow fields (named in readability round 3). */
enum {
    PROJROW_LOOKAHEAD = 0xC,   /* f32 how far ahead the second path sample is */
};


#define NJ_STATE_FLAGS G_NJ_RENDER_MODE

/* Render-state words of Ninja (r13 relative): attribute flags and two more words; the BACKUP slots
 * hold copies while a function temporarily changes them. */
#define NJ_RS_ATTR        SD(-0x3194)
#define NJ_RS_WORD_B      SD(-0x319C)
#define NJ_RS_WORD_C      SD(-0x31A0)
#define NJ_RS_BACKUP_ATTR SD(-0x58A8)
#define NJ_RS_BACKUP_B    SD(-0x58A4)
#define NJ_RS_BACKUP_C    SD(-0x58A0)

/* Fog scene block fields (scene = the object FogSetWithAdjTable takes) */
enum {
    FOGSC_FLAGS      = 0x1C,   /* bit 0: fog change requested */
    FOGSC_COLOR      = 0x188,  /* ARGB */
    FOGSC_FAR        = 0x18C,
    FOGSC_NEAR       = 0x190,
    FOGSC_ADJ_WIDTH  = 0x194,  /* fog range adjust width, clamped to 0..640 (0..320 in split screen) */
};

/* Environment-mapped object set (DrawObjectEnvMappedAt) */
enum {
    ENVSET_PART_RECS = 0x20,   /* 0x18-byte part records */
    ENVSET_ANGLES    = 0x24,   /* s32 angles, 0x10 bytes per record */
    ENVSET_EXTRA     = 0x28,   /* {f32 scale, vec3 pos} list */
    ENVSET_POINTS    = 0x2C,   /* 0xC-byte points */
    ENVREC_MODEL     = 0x10,   /* model for a middle segment */
    ENVREC_MODEL_END = 0x14,   /* model for the last segment (count == 1) */
};

/* Scene light parameter block (G_GAME_LIGHT_PARAMS) */
enum {
    LIGHT_DIR     = 0xC,    /* direction vec3 */
    LIGHT_AMBIENT = 0x20,   /* f32, used on all three channels */
    LIGHT_COLOR   = 0x28,   /* diffuse rgb */
    LIGHT_AMBIENT_VEC = 0x38,   /* ambient vec3 */
};

/* A Ninja object node (the tree walked by NjObjectTree_DrawRecursive and the draw functions) */
enum {
    NJNODE_MODEL   = 0x04,      /* model pointer */
    NJNODE_POS     = 0x08,      /* vec3 translation */
    NJNODE_ANGLES  = 0x14,      /* 3 angles */
    NJNODE_SCALE   = 0x20,      /* vec3 scale */
    NJNODE_CHILD   = 0x2C,
    NJNODE_SIBLING = 0x30,
    /* flags word at node + 0: a set bit skips that step */
    NJNODE_NO_POS   = 0x01,
    NJNODE_NO_ROT   = 0x02,
    NJNODE_NO_SCALE = 0x04,
    NJNODE_NO_MODEL = 0x08,
    NJNODE_NO_CHILD = 0x10,
    NJNODE_ROT_ZXY  = 0x20,     /* rotate in zxy order */
    NJNODE_FOG_OFF  = 0x100000,
    /* the model's bounding sphere */
    NJMODEL_CENTER = 0x14,
    NJMODEL_RADIUS = 0x20,
};

/* Per-texture strip list (NjChunkUvList) */
enum {
    UVLIST_VERTS  = 0x00,   /* total vertex count */
    UVLIST_CHUNKS = 0x04,   /* strip chunk count */
    UVLIST_TABLE  = 0x08,   /* chunks * 8 bytes: {stream position, uv pointer} per chunk */
    UVLIST_UVS    = 0x0C,   /* vertices * 4 bytes of (u, v) */
};

/* Ring record of TransformPointWithMotionRotInterp */
enum {
    RINGREC_COUNT = 0x08,   /* s32 number of points */
    RINGREC_START = 0x0C,   /* f32 start angle */
    RINGREC_STEP  = 0x14,   /* f32 angle step */
};

#define NJ_STATE_CLEAR_BIT12 0xFFF7FFFFu    /* rlwinm ...,0,13,11: everything except 0x00080000 */

/* ---- r13 / r2 based addressing and memory access (mem_* also reaches the scratchpad / FIFO) ---- */
static const u32 K_R13 = 0x80581F20u;

/* ---- data addresses ---- */
static const u32 K_LightParams  = G_GAME_LIGHT_PARAMS;

  /* 4 words: TEV swap mode table */
static const u32 K_GXLightObj0  = G_NJ_LIGHTS;

  /* the GX light object 0 */
static const u32 K_AngleScaleA  = G_ANGLE_SCALE_A;

/* ---- game functions called from here ---- */
static const u32 K_Nj_MotionRotAltInterpOn  = PSO3_Nj_MotionRotAltInterpOn_80393FE4;

 /* () */
static const u32 K_Nj_MotionRotAltInterpOff = PSO3_Nj_MotionRotAltInterpOff_80393FF0;

 /* () */
static const u32 K_Nj_PushMatrix  = PSO3_Nj_PushMatrix_803881B4;

           /* () */
static const u32 K_Nj_PopMatrix   = PSO3_Nj_PopMatrix_80388200;

           /* () */
static const u32 K_Nj_UnitMatrix  = PSO3_Nj_UnitMatrix_80387358;

           /* (m) */
static const u32 K_Nj_RotateByAngleF1 = 0x80385FE0u;

       /* (m, f1 angle) */
static const u32 K_Nj_TransformPointByCurrentMatrix = PSO3_Nj_TransformPointByCurrentMatrix;

 /* (rec, pt, 0) */
static const u32 K_Nj_SetMotionCallback = PSO3_Nj_SetMotionCallback_80394100;

     /* (fn) */
static const u32 K_Nj_SetConstantAttr   = PSO3_Nj_SetConstantAttr_8038D51C;

     /* (mask, bits) */
static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

   /* (rgba float4*) */
static const u32 K_NjChunk_CollectStrips = PSO3_NjChunk_CollectStripsForTexture;

static const u32 K_NjChunk_CountStrips   = PSO3_NjChunk_CountStripsForTexture;

static const u32 K_OperatorNew     = PSO3_OperatorNew_800A5494;

static const u32 K_Nj_ReleaseTexture = PSO3_Nj_ReleaseTexture_803887F4;

static const u32 K_Nj_FogSetMode   = PSO3_Nj_FogSetMode_80391270;

static const u32 K_Nj_FogSetColor  = PSO3_Nj_FogSetColor_80391230;

static const u32 K_Nj_FogSetRange  = PSO3_Nj_FogSetRange_80391264;

          /* (f1 near, f2 far) */
static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

static const u32 K_GXInitFogAdjTable = SDK_GXInitFogAdjTable;

static const u32 K_GXSetFogRangeAdj  = SDK_GXSetFogRangeAdj;

static const u32 K_Fog_Enable  = PSO3_Fog_Enable_800FB95C;

static const u32 K_Fog_Disable = PSO3_Fog_Disable_800FB938;

static const u32 K_Nj_SetTexList = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_SetBlendSrcAlpha = PSO3_Nj_SetBlendSrcAlpha_8009F584;

static const u32 K_Nj_Begin2D  = PSO3_Nj_Begin2D_8038D610;

static const u32 K_Nj_End2D    = PSO3_Nj_End2D_8038D650;

static const u32 K_Nj_SetSpriteTexAndColor = PSO3_Nj_SetSpriteTexAndColor_8038D904;

          /* f1 -> r3 */
static const u32 K_Nj_TranslateV = PSO3_Nj_TranslateV_80387300;

            /* (m, vec3*) */
static const u32 K_Vec3_Copy   = PSO3_Vec3_Copy_8000EF4C;

              /* (dst, src) */
static const u32 K_Nj_Vec3_Sub = PSO3_Nj_Vec3_Sub_803879F4;

              /* (a, b): a -= b */
static const u32 K_Nj_Vec3_Length = PSO3_Nj_Vec3_Length_8038725C;

           /* (v) -> f1 */
static const u32 K_Nj_Vec3_LengthSq = PSO3_Nj_Vec3_LengthSq_80387384;

         /* (v) -> f1 */
static const u32 K_Nj_Vec3_Normalize = PSO3_Nj_Vec3_Normalize;

        /* (v) */
static const u32 K_Nj_Vec3_Dot = PSO3_Nj_Vec3_Dot_80387044;

              /* (a, b) -> f1 */
static const u32 K_fabsf  = PSO3_fabsf_80013FE8;

static const u32 K_atan2f = PSO3_atan2f_8001594C;

static const u32 K_Float_Round4 = PSO3_Float_Round4;

static const u32 K_Nj_RotateX = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_RotateY = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateXYZ = PSO3_Nj_RotateXYZ_80388080;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_Nj_DrawMotionEnvMap = PSO3_Nj_DrawMotionEnvMap_80393F14;

static const u32 K_Nj_Scale  = PSO3_Nj_Scale_803871E0;

static const u32 K_Nj_ScaleV = PSO3_Nj_ScaleV_80388228;

static const u32 K_Nj_Translate  = PSO3_Nj_Translate_80388288;

static const u32 K_Nj_Sin = PSO3_Nj_Sin_80384780;

static const u32 K_Nj_Cos = PSO3_Nj_Cos_8038479C;

static const u32 K_Nj_CalcPoint = PSO3_Nj_CalcPoint_80386F90;

static const u32 K_Nj_SinCosA = PSO3_Nj_SinCosA_8002C304;

static const u32 K_Nj_SetLightAmbient = PSO3_Nj_SetLightAmbient_8038DA0C;

static const u32 K_Nj_SetLightVector  = PSO3_Nj_SetLightVector_8038DC78;

static const u32 K_GXInitLightDir     = SDK_GXInitLightDir;

static const u32 K_Nj_SetLightColor   = PSO3_Nj_SetLightColor_8038DBA8;

static const u32 K_Nj_LoadLight       = PSO3_Nj_LoadLight_8038DD3C;

static const u32 K_Global_Or3194 = PSO3_Global_Or3194;

static const u32 K_DCFlushRange = SDK_DCFlushRange;

static const u32 K_Nj_SetTextureInfo = PSO3_Nj_SetTextureInfo;

static const u32 K_Nj_SetTextureName = PSO3_Nj_SetTextureName;

static const u32 K_Table_GetFloatC = PSO3_Table_GetFloatC;

static const u32 K_SysAlloc2 = PSO3_SysAlloc2_8002C6BC;

static const u32 K_Nj_MemCopy = PSO3_Nj_MemCopy_8038CED4;

               /* (dst, src, n) */
static const u32 K_Nj_ProcessObj = PSO3_Nj_ProcessObj;

static const u32 K_Math_ByteSwapInPlace = PSO3_Math_ByteSwapInPlace;

static const u32 K_Nj_Func8038CA54 = 0x8038CA54u;

          /* bswap32 */
static const u32 K_Nj_Func8038611C = 0x8038611Cu;

static const u32 K_Nj_DrawModel = PSO3_Nj_DrawModel_80389BF0;

static const u32 K_Rand_SignedRange = PSO3_Rand_SignedRange;

static const u32 K_Vec3_NormalizeOrZero = PSO3_Vec3_NormalizeOrZero;

static const u32 K_Nj_SetAlphaBlendDefault = PSO3_Nj_SetAlphaBlendDefault_8009F5B8;

static const u32 K_Gx_SetTevSwapModeAndTable = PSO3_Gx_SetTevSwapModeAndTable_8009EB1C;

static const u32 K_Nj_SetTextureNum = PSO3_Nj_SetTextureNum_80388E3C;

static const u32 K_Nj_Func8039214C = 0x8039214Cu;

static const u32 K_Nj_PushMatrixFrom    = PSO3_Nj_PushMatrixFrom_80387E78;

   /* (vec3*) */
static const u32 K_Nj_TranslateM        = PSO3_Nj_TranslateM_80387CA8;

   /* (m, src, dst) */
static const u32 K_Nj_CalcPoints        = PSO3_Nj_CalcPoints_80386FBC;

static const u32 K_Nj_CalcVector        = PSO3_Nj_CalcVector_80387438;

static const u32 K_Nj_GetMatrix         = PSO3_Nj_GetMatrix_80386FE8;

static const u32 K_Nj_SetMatrix         = PSO3_Nj_SetMatrix_803879A8;

static const u32 K_Nj_MultiMatrix       = PSO3_Nj_MultiMatrix_80387DB4;

static const u32 K_Nj_LoadTexNum        = PSO3_Nj_LoadTexNum_80390FF8;

static const u32 K_Render_CullBackOn    = PSO3_Render_CullBackOn_8009EC04;

static const u32 K_Render_CullOff       = PSO3_Render_CullOff_8009EBBC;

static const u32 K_NjStateSave_Ctor     = PSO3_NjStateSave_Ctor_8022199C;

static const u32 K_NjStateSave_Dtor     = PSO3_NjStateSave_Dtor_80221934;

static const u32 K_rand                 = SDK_rand;

static const u32 K_OperatorDelete       = PSO3_OperatorDelete_800A546C;

static const u32 K_GXLoadPosMtxImm      = SDK_GXLoadPosMtxImm;

static const u32 K_GXSetCurrentMtx      = SDK_GXSetCurrentMtx;

static const u32 K_MTXIdentity          = SDK_MTXIdentity;

/* render-state leaf helpers (unnamed in Ghidra) */
static const u32 K_Nj_State_AFAC        = 0x8038AFACu;

static const u32 K_Nj_State_AF98        = 0x8038AF98u;

static const u32 K_Nj_State_AF90        = 0x8038AF90u;

static const u32 K_Nj_State_9A10        = 0x80392A10u;

static const u32 K_Nj_State_9A1C        = 0x80392A1Cu;

/* ===================================================================================== */
/* motion sampling                                                                        */
/* ===================================================================================== */
static const u32 K_NjMotion_SampleClamped = PSO3_NjMotion_SampleClamped;

static const u32 K_Vec3_ToAngles          = PSO3_Vec3_ToAngles_8009F874;

/* ===================================================================================== */
/* model tree draws with distance fade                                                     */
/* ===================================================================================== */
static const u32 K_Nj_DrawModel_A = 0x80393AA4u;

/* ===================================================================================== */
/* particle swarm                                                                          */
/* ===================================================================================== */
static const u32 K_TWO52_BIAS = G_TWO52_BIAS;

static const u32 K_NjChunk_LoadAndRelocate = PSO3_NjChunk_LoadAndRelocate;

static u32 SD(s32 off) { return K_R13 + (u32)off; }

                 /* the small-data address r13 + off */
static u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }

static u32 read_u16(CPUState* c, u32 a) { return mem_read16(c, a); }

static u32 read_u8(CPUState* c, u32 a) { return mem_read8(c, a); }

static void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }

static void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }

static f32 bits_f32(u32 b) { union { u32 u; f32 f; } x = { b }; return x.f; }

static u32 f32_bits(f32 f) { union { f32 f; u32 u; } x = { f }; return x.u; }

static f32 getf(CPUState* c, u32 a) { return bits_f32(mem_read32(c, a)); }

           /* lfs */
static void putf(CPUState* c, u32 a, f32 v) { mem_write32(c, a, f32_bits(v)); }

       /* stfs */
static f32 read_toc_f32(CPUState* c, s32 off) { return bits_f32(mem_read32(c, GUEST_R2 + (u32)off)); }

static f64 g_f64(CPUState* c, u32 a) {                                                /* lfd */
    union { u64 u; f64 d; } x = { ((u64)mem_read32(c, a) << 32) | mem_read32(c, a + 4) };
    return x.d;
}

/* a float argument / result register: the value in both lanes */
static void fset(CPUState* c, int n, f64 v) { c->fpr[n] = v; c->ps1[n] = v; }

/* single precision arithmetic, rounded once like the recompiled instructions */
static f32 fadds(f32 a, f32 b) { return (f32)((f64)a + (f64)b); }

static f32 fsubs(f32 a, f32 b) { return (f32)((f64)a - (f64)b); }

static f32 fmuls(f32 a, f32 b) { return (f32)((f64)a * (f64)b); }

static f32 fdivs(f32 a, f32 b) { return (f32)((f64)a / (f64)b); }

/* fmadds: a * c + b (the recompiler's fused form) */
static f32 fmadds_s(CPUState* c, f32 a, f32 cc, f32 b) {
    f64 r = 0;
    if (!ppc_fma(c, (f64)a, (f64)cc, (f64)b, true, false, false, &r)) r = (f64)(f32)((f64)a * (f64)cc + (f64)b);
    return (f32)r;
}

/* fctiwz: the converted word returned, the double word left at `at` (stfd) */
static u32 fctiwz_at(CPUState* c, f64 x, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, x, true, &r)) port_branch("rndb: float conversion refused");
    mem_write32(c, at, (u32)(r >> 32));
    mem_write32(c, at + 4, (u32)r);
    return (u32)r;
}

/* ======================================================================================
 * Chunk-model strip lists (texture-specific triangle strips of a Ninja chunk model)
 *
 * A chunk model's strip stream is a sequence of s16 words: a chunk header (low byte = type) followed
 * by its body; the stream ends with the word 0x00FF.  Types 0..7 have no body, 8..15 one word whose
 * low 13 bits are a texture id (sets "current texture matches" flag at r13-0x5C40), 16..63 a word
 * count followed by that many words (skipped), and >= 0x40 a strip chunk: u16 body length, then (for
 * type 0x41 when the flag is set) u16 strip count (low 14 bits) and per strip an s16 vertex count
 * (negative = reversed, |n| used) followed by n vertices of 3 s16 (index, u, v).
 * ====================================================================================== */

/* the chunk-stream walk shared by Collect and Count; `collect` selects the body of a strip chunk */
static void strip_walk(CPUState* ctx, u32 out, u32 p, s32 tex, int collect) {
    for (;;) {
        s32 w = (s16)read_u16(ctx, p);
        p += 2;
        if (w == 0xFF) return;
        const u32 type = (u32)w & 0xFF;
        if (type < 8) continue;
        const s32 t = (s16)type;
        if (t < 0x10) {                                  /* texture-id chunk */
            const s32 id = (s16)read_u16(ctx, p) & 0x1FFF;
            p += 2;
            write_u32(ctx, SD(-0x5C40), id == tex ? 1u : 0u);
            continue;
        }
        if (t < 0x40) {                                  /* skip a word list */
            const u32 n = read_u16(ctx, p);
            p += 2;
            p += n * 2;
            continue;
        }
        const u32 flag = read_u32(ctx, SD(-0x5C40));
        const u32 len = read_u16(ctx, p);
        p += 2;
        if (flag == 0 || t != 0x41) { p += len * 2; continue; }
        if (collect) {
            u32 slot = read_u32(ctx, SD(-0x5C48));            /* {p, uv write pointer} per strip chunk */
            write_u32(ctx, slot, p);
            write_u32(ctx, slot + 4, read_u32(ctx, SD(-0x5C44)));
            write_u32(ctx, SD(-0x5C48), read_u32(ctx, SD(-0x5C48)) + 8);
            const u32 nstrips = (u32)((s16)read_u16(ctx, p) & 0x3FFF);
            p += 2;
            for (u32 s = 0; s < nstrips; s++) {
                s32 n = (s16)read_u16(ctx, p);
                p += 2;
                if (n < 0) n = (s16)(-n);
                n = (s16)n;
                for (s32 k = 0; k < n; k++) {
                    u32 d = read_u32(ctx, SD(-0x5C44));
                    write_u32(ctx, SD(-0x5C44), d + 2);
                    write_u16(ctx, d, read_u16(ctx, p + 2));
                    d = read_u32(ctx, SD(-0x5C44));
                    const u32 v = read_u16(ctx, p + 4);
                    p += 6;
                    write_u32(ctx, SD(-0x5C44), d + 2);
                    write_u16(ctx, d, v);
                }
            }
        } else {
            write_u32(ctx, out + 4, read_u32(ctx, out + 4) + 1);    /* one more strip chunk */
            const u32 nstrips = (u32)((s16)read_u16(ctx, p) & 0x3FFF);
            p += 2;
            for (u32 s = 0; s < nstrips; s++) {
                s32 n = (s16)read_u16(ctx, p);
                p += 2;
                if (n < 0) n = (s16)(-n);
                n = (s16)n;
                write_u32(ctx, out, read_u32(ctx, out) + (u32)n);   /* total vertex count */
                p += (u32)(n * 6);
            }
        }
    }
}

/* walk the model tree: for every node with a mesh (node+4 -> {?, strips}) run `fn`, recurse into the
 * child (node+0x2C), continue with the sibling (node+0x30) */
static void chunk_tree(CPUState* ctx, u32 fn, u32 self, u32 node, u32 tex, u32 thunk) {
    do {
        const u32 mesh = read_u32(ctx, node + NJNODE_MODEL);
        if (mesh != 0) {
            const u32 strips = read_u32(ctx, mesh + 4);
            if (strips != 0) guest_call(ctx, fn, self, strips, tex);
        }
        const u32 child = read_u32(ctx, node + NJNODE_CHILD);
        if (child != 0) guest_call(ctx, thunk, self, child, tex);
        node = read_u32(ctx, node + NJNODE_SIBLING);
    } while (node != 0);
}

/* ---- memory / float helpers ---- */
static u32 rd(CPUState* c, u32 a) { return mem_read32(c, a); }

static void wr(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static f64 lfs(CPUState* c, u32 a) { union { u32 u; f32 f; } x; x.u = mem_read32(c, a); return (f64)x.f; }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; mem_write32(c, a, x.u); }

static f64 lfd(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)mem_read32(c, a) << 32) | mem_read32(c, a + 4);
    return x.d;
}

static void setf(CPUState* c, int n, f64 v) { c->fpr[n] = v; c->ps1[n] = v; }

static f64 round_to_single(f64 v) { return (f64)(f32)v; }

                    /* round to single */
/* the double a 0x43300000:lo word pair reads back as (lfd) */
static f64 magic(u32 hi, u32 lo) { union { u64 u; f64 d; } x; x.u = ((u64)hi << 32) | lo; return x.d; }

/* fmadds / fmsubs / fnmadds / fnmsubs: a * c (+|-) b, optionally negated, one rounding to single */
static f64 fma_s(CPUState* c, f64 a, f64 cc, f64 b, bool sub, bool neg) {
    f64 r = 0;
    if (!ppc_fma(c, a, cc, b, true, sub, neg, &r)) {                 /* not reached in practice */
        f64 t = a * cc;
        t = sub ? t - b : t + b;
        r = (f64)(f32)(neg ? -t : t);
    }
    return r;
}

static f64 fmadds(CPUState* c, f64 a, f64 cc, f64 b)  { return fma_s(c, a, cc, b, false, false); }

static f64 fmsubs(CPUState* c, f64 a, f64 cc, f64 b)  { return fma_s(c, a, cc, b, true, false); }

static f64 fnmadds(CPUState* c, f64 a, f64 cc, f64 b) { return fma_s(c, a, cc, b, false, true); }

static f64 fnmsubs(CPUState* c, f64 a, f64 cc, f64 b) { return fma_s(c, a, cc, b, true, true); }

/* fctiwz + stfd to `at`: both words of the converted double are stored (high word as the CPU makes
 * it); returns the low word (the integer) */
static u32 fctiwz_st(CPUState* c, u32 at, f64 v) {
    u64 r = 0;
    ppc_fctiw(c, v, true, &r);
    wr(c, at, (u32)(r >> 32));
    wr(c, at + 4, (u32)r);
    return (u32)r;
}

/* the common body of the three SampleAndComputeAngles functions. The motion object `obj` keeps four
 * result words (zeroed first), two sampled points (the second one a short step ahead, taken from a
 * step table entry +0xC) and the yaw: sample at the start (f1 = r2-0x5238) into frame+0x24 (copied to
 * obj+copy_off), sample at the step into frame+0x18, direction = second - first (frame+0xC),
 * Vec3_ToAngles(dir, obj+ang_off, frame+8), and obj+out_off = (int)(k * atan2(dx, dz)) with k the
 * double at 0x80411EC0. Returns the second sample's "still inside" flag in r3. `kind` selects where
 * the step entry comes from (read after the first sample, as the originals do): 0 = *(r13-0x4D90)
 * itself, 1 = 0x80411E60 + obj[0xD8] * 0x14, 2 = *(r13-0x4DA0) + obj[0xC8] * 0x14. */
static void sample_angles(CPUState* ctx, u32 obj, int kind, u32 zero_off, u32 a_off, u32 b_off,
                          u32 copy_off, u32 ang_off, u32 out_off) {
    const u32 sp = ctx->gpr[1];                                    /* the frame the caller entered */
    setf(ctx, 1, lfs(ctx, G_PROJ_F32_ZERO));
    wr(ctx, obj + zero_off, 0);
    wr(ctx, obj + zero_off + 4, 0);
    wr(ctx, obj + zero_off + 8, 0);
    wr(ctx, obj + zero_off + 12, 0);
    guest_call(ctx, K_NjMotion_SampleClamped, obj, rd(ctx, obj + a_off), rd(ctx, obj + b_off), sp + 0x24);
    guest_call(ctx, K_Vec3_Copy, obj + copy_off, sp + 0x24);
    u32 step;
    if (kind == 0) step = rd(ctx, G_PATH_PROJECTILE_PARAM_REC);
    else if (kind == 1) step = G_PROJ_TABLE + rd(ctx, obj + PROJ_TABLE_ROW) * 0x14u;
    else step = rd(ctx, G_SD_BIRD_TABLE) + rd(ctx, obj + 0xC8) * 0x14u;
    setf(ctx, 1, lfs(ctx, step + PROJROW_LOOKAHEAD));
    const u32 inside = guest_call(ctx, K_NjMotion_SampleClamped, obj, rd(ctx, obj + a_off), rd(ctx, obj + b_off), sp + 0x18);
    guest_call(ctx, K_Vec3_Copy, sp + 0xC, sp + 0x18);
    guest_call(ctx, K_Nj_Vec3_Sub, sp + 0xC, sp + 0x24);
    guest_call(ctx, K_Vec3_ToAngles, sp + 0xC, obj + ang_off, sp + 8);
    const f64 f3 = lfs(ctx, sp + 0x18), f1 = lfs(ctx, sp + 0x24);
    const f64 f2 = lfs(ctx, sp + 0x20), f0 = lfs(ctx, sp + 0x2C);
    setf(ctx, 1, round_to_single(f3 - f1));
    setf(ctx, 2, round_to_single(f2 - f0));
    guest_call(ctx, K_atan2f);
    const f64 prod = lfd(ctx, G_PROJ_ANGLE_SCALE) * ctx->fpr[1];
    wr(ctx, obj + out_off, fctiwz_st(ctx, sp + 0x30, prod));
    ctx->gpr[3] = inside;
}

/* a random value rand() as the double the original builds with the magic words in the frame at
 * lo_at / hi_at (hi first or lo first as the call site did - the callers write both in order) */
static f64 rand_as_single(CPUState* ctx, u32 hi_at, u32 lo_at, f64 bias, bool lo_first) {
    guest_call(ctx, K_rand);
    const u32 r3 = ctx->gpr[3] ^ 0x80000000u;
    if (lo_first) { wr(ctx, lo_at, r3); wr(ctx, hi_at, 0x43300000u); }
    else          { wr(ctx, hi_at, 0x43300000u); wr(ctx, lo_at, r3); }
    return round_to_single(magic(0x43300000u, r3) - bias);
}

/* ======================================================================================
 * Motion / transform helpers
 * ====================================================================================== */

/* PSO3_Nj_TransformPointWithMotionRotInterp(rec, pt, obj, a, b) (original: 0x8003E5BC, 53 ins)
 * rec: { +0 u32, +4 u32, +8 s32 count, +0xC f32 start angle, +0x14 f32 step }.
 * Switches the motion-rotation interpolation on, clears three floats at 0x80497810, remembers two
 * words of rec and the two caller arguments (r13-0x5C98/-0x5C94/-0x5C8C/-0x5C88), then for each of
 * `count` steps: identity matrix, rotate by the running angle (0x80385FE0 with f1 = angle, r3 = obj),
 * and transform the point by the current matrix. The angle advances by rec+0x14 each step (single).
 * The matrix stack is pushed for the duration and popped at the end. Loop bound = rec+8 (re-read each
 * pass); a huge count runs long. */
void port_Nj_TransformPointWithMotionRotInterp(CPUState* ctx) {
    const u32 rec = ctx->gpr[3], pt = ctx->gpr[4], obj = ctx->gpr[5], a = ctx->gpr[6], b = ctx->gpr[7];
    guest_call(ctx, K_Nj_MotionRotAltInterpOn);
    const f32 zero = read_toc_f32(ctx, -0x78FC);
    putf(ctx, G_MOTION_VEC, zero);
    putf(ctx, G_MOTION_VEC_Y, zero);
    putf(ctx, G_MOTION_VEC_Z, zero);
    write_u32(ctx, SD(-0x5C98), read_u32(ctx, rec));
    write_u32(ctx, SD(-0x5C94), read_u32(ctx, rec + 4));
    write_u32(ctx, SD(-0x5C8C), a);
    write_u32(ctx, SD(-0x5C88), b);
    guest_call(ctx, K_Nj_PushMatrix);
    f32 angle = getf(ctx, rec + RINGREC_START);
    for (s32 i = 0; i < (s32)read_u32(ctx, rec + RINGREC_COUNT); i++) {
        write_u32(ctx, SD(-0x5C90), 0);
        guest_call(ctx, K_Nj_UnitMatrix, 0);
        fset(ctx, 1, angle);
        guest_call(ctx, K_Nj_RotateByAngleF1, obj);
        guest_call(ctx, K_Nj_TransformPointByCurrentMatrix, rec, pt, 0);
        angle = fadds(angle, getf(ctx, rec + RINGREC_STEP));
    }
    guest_call(ctx, K_Nj_PopMatrix);
    ctx->gpr[3] = guest_call(ctx, K_Nj_MotionRotAltInterpOff);
}

/* PSO3_Nj_SetMotionCallbackViaThunk() (original: 0x80044000, 9 ins): SetMotionCallback(0) */
void port_Nj_SetMotionCallbackViaThunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetMotionCallback, 0);
}

/* PSO3_Nj_SetMotionCallback_Thunk(p) (original: 0x8004409C, 18 ins): stores 0 and the two words
 * of *p at 0x80497840 / +4 / +8, then SetMotionCallback(0x80044024) */
void port_Nj_SetMotionCallback_Thunk(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    write_u32(ctx, G_MOTION_CB_WORD0, 0);
    write_u32(ctx, G_MOTION_CB_WORD1, read_u32(ctx, p));
    write_u32(ctx, G_MOTION_CB_WORD2, read_u32(ctx, p + 4));
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetMotionCallback, PSO3_Camera_WorldToView_Thunk2);
}

/* PSO3_Nj_SetConstantMaterialAndAttr(f1 r?, f2 g, f3 b, f4 a) (original: 0x800486A8, 47 ins)
 * Saves the three render-state words (r13-0x3194/-0x319C/-0x31A0) into the backup slots
 * (r13-0x58A8/-0x58A4/-0x58A0), sets bit 0x20 in the first, then SetConstantAttr(0xFF00, 0x800) and
 * SetConstantMaterial({f1 + const(r2-0x7738), f2, f3, f4}). */
void port_Nj_SetConstantMaterialAndAttr(CPUState* ctx) {
    const f32 c0 = (f32)ctx->fpr[1], c1 = (f32)ctx->fpr[2], c2 = (f32)ctx->fpr[3], c3 = (f32)ctx->fpr[4];
    const u32 sp = port_frame_enter(ctx, 0x60);
    const u32 s = read_u32(ctx, NJ_RS_ATTR), t = read_u32(ctx, NJ_RS_WORD_B), u = read_u32(ctx, NJ_RS_WORD_C);
    write_u32(ctx, NJ_RS_BACKUP_ATTR, s);
    write_u32(ctx, NJ_RS_BACKUP_B, t);
    write_u32(ctx, NJ_RS_BACKUP_C, u);
    write_u32(ctx, NJ_RS_ATTR, s | 0x20);
    guest_call(ctx, K_Nj_SetConstantAttr, 0xFF00u, 0x800u);
    putf(ctx, sp + 8, fadds(read_toc_f32(ctx, -0x7738), c0));
    putf(ctx, sp + 0xC, c1);
    putf(ctx, sp + 0x10, c2);
    putf(ctx, sp + 0x14, c3);
    guest_call(ctx, K_Nj_SetConstantMaterial, sp + 8);
    port_frame_leave(ctx, 0x60);
}

/* PSO3_NjChunk_CollectStripsForTexture(out, strips, tex) (original: 0x80049494, 77 ins): walk the
 * strip stream copying the (u, v) of every vertex of strips drawn with texture `tex` to the write
 * pointer r13-0x5C44, and record {stream position, uv pointer} per chunk at r13-0x5C48 (advancing it).
 * Loops until the 0x00FF terminator: may run away on garbage. */
void port_NjChunk_CollectStripsForTexture(CPUState* ctx) {
    strip_walk(ctx, ctx->gpr[3], ctx->gpr[4], (s32)ctx->gpr[5], 1);
}

/* PSO3_NjChunk_CountStripsForTexture(counts, strips, tex) (original: 0x80049640, 62 ins): same walk,
 * counting: counts+4 += 1 per strip chunk, counts+0 += |vertex count| per strip. */
void port_NjChunk_CountStripsForTexture(CPUState* ctx) {
    strip_walk(ctx, ctx->gpr[3], ctx->gpr[4], (s32)ctx->gpr[5], 0);
}

/* PSO3_NjChunk_CollectStripsForTexture_Thunk(out, node, tex) (original: 0x8004941C, 30 ins) */
void port_NjChunk_CollectStripsForTexture_Thunk(CPUState* ctx) {
    chunk_tree(ctx, K_NjChunk_CollectStrips, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], PSO3_NjChunk_CollectStripsForTexture_Thunk);
}

/* PSO3_NjChunk_CountStripsForTexture_Thunk(counts, node, tex) (original: 0x800495C8, 30 ins) */
void port_NjChunk_CountStripsForTexture_Thunk(CPUState* ctx) {
    chunk_tree(ctx, K_NjChunk_CountStrips, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], PSO3_NjChunk_CountStripsForTexture_Thunk);
}

/* PSO3_NjChunkUvList_Ctor(self, model, tex) (original: 0x80049868, 36 ins): builds the per-texture
 * strip list of a chunk model: counts the strips (self+0 = vertices, self+4 = chunks), allocates
 * self+8 (chunks * 8 bytes) and self+0xC (vertices * 4 bytes), then collects. Returns self.
 * Allocates two heap blocks (OperatorNew). */
void port_NjChunkUvList_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], model = ctx->gpr[4], tex = ctx->gpr[5];
    write_u32(ctx, self + UVLIST_CHUNKS, 0);
    write_u32(ctx, self, 0);
    write_u32(ctx, SD(-0x5C40), 0);
    guest_call(ctx, PSO3_NjChunk_CountStripsForTexture_Thunk, self, model, tex);
    write_u32(ctx, self + UVLIST_TABLE, guest_call(ctx, K_OperatorNew, read_u32(ctx, self + UVLIST_CHUNKS) << 3));
    write_u32(ctx, self + UVLIST_UVS, guest_call(ctx, K_OperatorNew, read_u32(ctx, self) << 2));
    write_u32(ctx, SD(-0x5C48), read_u32(ctx, self + UVLIST_TABLE));
    write_u32(ctx, SD(-0x5C44), read_u32(ctx, self + UVLIST_UVS));
    write_u32(ctx, SD(-0x5C40), 0);
    guest_call(ctx, PSO3_NjChunk_CollectStripsForTexture_Thunk, self, model, tex);
    ctx->gpr[3] = self;
}

/* PSO3_Nj_ReleaseTexture_Thunk6() (original: 0x8004C324, 15 ins): if the byte r13-0x5C24 is set,
 * releases the texture at 0x8043BB94; clears the byte */
void port_Nj_ReleaseTexture_Thunk6(CPUState* ctx) {
    if (read_u8(ctx, SD(-0x5C24)) != 0) ctx->gpr[3] = guest_call(ctx, K_Nj_ReleaseTexture, G_PTR_PTR_S_ER_MES01);
    write_u8(ctx, SD(-0x5C24), 0);
}

/* ======================================================================================
 * Fog
 * ====================================================================================== */

/* PSO3_Nj_FogSetWithAdjTable(scene) (original: 0x8004E788, 72 ins): sets the fog mode (2), colour
 * (scene+0x188 rotated left by 8 - ARGB to RGBA), range (scene+0x190 near, +0x18C far); clamps the
 * fog adjust width scene+0x194 to its limits (constants r2-0x762C/-0x7630, or r2-0x7628 in
 * split screen), builds the GX fog range adjust table (width converted with fctiwz) and sets it
 * (centre 0x140, or 0xA0 in split screen), then enables the fog. Writes GX state. */
void port_Nj_FogSetWithAdjTable(CPUState* ctx) {
    const u32 sc = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* mode 2, colour ARGB -> RGBA, near/far range */
    guest_call(ctx, K_Nj_FogSetMode, 2);
    const u32 c = read_u32(ctx, sc + FOGSC_COLOR);
    guest_call(ctx, K_Nj_FogSetColor, (c << 8) | (c >> 24));
    fset(ctx, 1, getf(ctx, sc + FOGSC_NEAR));
    fset(ctx, 2, getf(ctx, sc + FOGSC_FAR));
    guest_call(ctx, K_Nj_FogSetRange);
    const bool split = guest_call(ctx, K_SplitScreen_IsActive) != 0;
    const f32 hi = read_toc_f32(ctx, split ? -0x7628 : -0x762C /* f32 640.0 / 320.0 */), lo = read_toc_f32(ctx, -0x7630 /* f32 0.0 */);
    const f32 w = getf(ctx, sc + FOGSC_ADJ_WIDTH);
    if (w >= hi) putf(ctx, sc + FOGSC_ADJ_WIDTH, hi);
    else if (w <= lo) putf(ctx, sc + FOGSC_ADJ_WIDTH, lo);
    const u32 width = fctiwz_at(ctx, (f64)getf(ctx, sc + FOGSC_ADJ_WIDTH), sp + 0x20);
    guest_call(ctx, K_GXInitFogAdjTable, sp + 8, width, G_NJ_2D_VIEW);
    guest_call(ctx, K_GXSetFogRangeAdj, 1, split ? 0xA0u : 0x140u, sp + 8);
    ctx->gpr[3] = guest_call(ctx, K_Fog_Enable);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Nj_FogSetWithAdjTableThunk(scene) (original: 0x8004E720, 26 ins): applies the fog once per
 * request: without split screen, only when scene+0x1C bit 0 is set (clearing it first); in split
 * screen always applies, then clears the bit. */
void port_Nj_FogSetWithAdjTableThunk(CPUState* ctx) {
    const u32 sc = ctx->gpr[3];
    if (guest_call(ctx, K_SplitScreen_IsActive) == 0) {
        const u32 f = read_u32(ctx, sc + FOGSC_FLAGS);
        if (f & 1) {
            write_u32(ctx, sc + FOGSC_FLAGS, f & ~1u);
            guest_call(ctx, PSO3_Nj_FogSetWithAdjTable, sc);
        }
    } else {
        guest_call(ctx, PSO3_Nj_FogSetWithAdjTable, sc);
        write_u32(ctx, sc + FOGSC_FLAGS, read_u32(ctx, sc + FOGSC_FLAGS) & ~1u);
    }
}

/* ======================================================================================
 * Small font
 * ====================================================================================== */

/* PSO3_Nj_SetTexList_Thunk2() (original: 0x80052390, 9 ins): SetTexList(r13-0x5A08) */
void port_Nj_SetTexList_Thunk2(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetTexList, read_u32(ctx, SD(-0x5A08)));
}

/* PSO3_Nj_SetTexListViaThunk2() (original: 0x80052370, 8 ins) */
void port_Nj_SetTexListViaThunk2(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_SetTexList_Thunk2);
}

/* ======================================================================================
 * Environment-mapped object drawing
 * ====================================================================================== */

/* PSO3_Nj_DrawObjectEnvMappedAt(set) (original: 0x8005A9FC, 172 ins)
 * set: +0x1C/+0x20/+0x24/+0x2C must all be non-null; +0x20 -> array of 0x18-byte part records
 * {s8 count at +0 (stop when < 2), +0x10 model, +0x14 model for count == 1}, +0x24 -> s32 angles
 * (0x10 bytes per record), +0x2C -> 0xC-byte points (count + 1 of them per record: the part's
 * points p[i] .. p[i+1] define a segment); +0x28 -> a list of 0x10-byte {f32 scale, vec3 pos}
 * records terminated by an entry with scale < r2-0x74E0.
 * Per segment: push the matrix, translate to the point, aim along the segment (Y then X rotation:
 * the pitch is Float_Round4 of -dy scaled by the angle factor), undo the record's yaw and draw the env
 * mapped model; pop. Then the extra list: the render state words (r13-0x3194/-0x319C/-0x31A0) are
 * backed up (r13-0x58A8/-0x58A4/-0x58A0), attribute 0x10 is added, a fixed material (0x8043D440) set
 * and the model at 0x80435A64 is drawn scaled at every record; the state words are restored.
 * Draws (GX). Loops end on the data's own terminators. */
void port_Nj_DrawObjectEnvMappedAt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x70);
    if (read_u32(ctx, self + 0x1C) != 0 && read_u32(ctx, self + ENVSET_PART_RECS) != 0 && read_u32(ctx, self + ENVSET_ANGLES) != 0 && read_u32(ctx, self + ENVSET_POINTS) != 0) {
        const f32 zero = read_toc_f32(ctx, -0x74E0);
        const f64 kang = g_f64(ctx, K_AngleScaleA);
        u32 rec = read_u32(ctx, self + ENVSET_PART_RECS), ang = read_u32(ctx, self + ENVSET_ANGLES), pt = read_u32(ctx, self + ENVSET_POINTS);
        for (;;) {
            const s32 cnt = (s8)read_u8(ctx, rec);
            if (cnt < 2) break;
            for (s32 k = cnt - 1; k > 0; k--) {
                guest_call(ctx, K_Nj_PushMatrix);
                guest_call(ctx, K_Nj_TranslateV, 0, pt);
                guest_call(ctx, K_Vec3_Copy, sp + 8, pt + 0xC);
                guest_call(ctx, K_Nj_Vec3_Sub, sp + 8, pt);
                guest_call(ctx, K_Nj_Vec3_Length, sp + 8);
                const f64 len = ctx->fpr[1];
                if ((f32)zero == len) {
                    putf(ctx, sp + 8, zero);
                    putf(ctx, sp + 0xC, read_toc_f32(ctx, -0x74DC));
                    putf(ctx, sp + 0x10, zero);
                } else {
                    guest_call(ctx, K_Nj_Vec3_Normalize, sp + 8);
                }
                u32 yaw = 0;
                fset(ctx, 1, getf(ctx, sp + 0x10));
                guest_call(ctx, K_fabsf);
                const f32 az = (f32)ctx->fpr[1];
                fset(ctx, 1, getf(ctx, sp + 8));
                guest_call(ctx, K_fabsf);
                const f32 sum = fadds((f32)ctx->fpr[1], az);
                if (zero != sum) {
                    const f32 x = getf(ctx, sp + 8), z = getf(ctx, sp + 0x10);
                    fset(ctx, 1, -x);
                    fset(ctx, 2, -z);
                    guest_call(ctx, K_atan2f);
                    yaw = fctiwz_at(ctx, kang * ctx->fpr[1], sp + 0x18);
                    guest_call(ctx, K_Nj_RotateY, 0, yaw);
                }
                fset(ctx, 1, -getf(ctx, sp + 0xC));
                guest_call(ctx, K_Float_Round4);
                const u32 pitch = fctiwz_at(ctx, g_f64(ctx, K_AngleScaleA) * ctx->fpr[1], sp + 0x18);
                guest_call(ctx, K_Nj_RotateX, 0, pitch);
                guest_call(ctx, K_Nj_RotateY, 0, read_u32(ctx, ang) - yaw);
                if (k == 1) {
                    const u32 m = read_u32(ctx, rec + ENVREC_MODEL_END);
                    if (m != 0) guest_call(ctx, K_Nj_DrawObjectEnvMap, m);
                } else {
                    const u32 m = read_u32(ctx, rec + ENVREC_MODEL);
                    if (m != 0) guest_call(ctx, K_Nj_DrawObjectEnvMap, m);
                }
                guest_call(ctx, K_Nj_PopMatrix);
                pt += 0xC;
            }
            pt += 0xC;
            rec += 0x18;
            ang += 0x10;
        }
        const u32 extra = read_u32(ctx, self + ENVSET_EXTRA);
        if (extra != 0) {
            const u32 s = read_u32(ctx, NJ_RS_ATTR), t = read_u32(ctx, NJ_RS_WORD_B), u = read_u32(ctx, NJ_RS_WORD_C);
            write_u32(ctx, NJ_RS_BACKUP_ATTR, s);
            write_u32(ctx, NJ_RS_BACKUP_B, t);
            write_u32(ctx, NJ_RS_BACKUP_C, u);
            write_u32(ctx, NJ_RS_ATTR, s | 0x10);
            guest_call(ctx, K_Nj_SetConstantAttr, 0, 0x800u);
            guest_call(ctx, K_Nj_SetConstantMaterial, G_NJ_ENVMAP_CONST_MATERIAL);
            const f32 k = read_toc_f32(ctx, -0x74D8);
            for (u32 e = extra; getf(ctx, e) >= zero; e += 0x10) {
                guest_call(ctx, K_Nj_PushMatrix);
                guest_call(ctx, K_Nj_TranslateV, 0, e + 4);
                const f32 sc = fmuls(k, getf(ctx, e));
                fset(ctx, 1, sc);
                fset(ctx, 2, sc);
                fset(ctx, 3, sc);
                guest_call(ctx, K_Nj_Scale, 0);
                guest_call(ctx, K_Nj_DrawObjectEnvMap, G_NJ_ENVMAP_OBJECT_DESC);
                guest_call(ctx, K_Nj_PopMatrix);
            }
            const u32 a = read_u32(ctx, NJ_RS_BACKUP_B), b = read_u32(ctx, NJ_RS_BACKUP_C), c = read_u32(ctx, NJ_RS_BACKUP_ATTR);
            write_u32(ctx, NJ_RS_WORD_B, a);
            write_u32(ctx, NJ_RS_WORD_C, b);
            write_u32(ctx, NJ_RS_ATTR, c);
        }
    }
    port_frame_leave(ctx, 0x70);
}

/* ---- names shared by the functions below ---- */
enum {
    VEC_Y = 4,                  /* byte offset of the y and z float of a vec3 */
    VEC_Z = 8,
    VEC3_BYTES = 0xC,           /* size of a vec3 */
    MATRIX_BYTES = 0x30,        /* size of a 3x4 float matrix */
    STK_FCTIWZ_TMP = 8,         /* sp + 8: scratch word of a float -> int conversion */
    STK_POINT = 8,              /* sp + 8: a vec3 point (z at +VEC_Z) */
    STK_POINT_Z = 0x10,         /* sp + 0x10: its z */
};


/* sine wobble of a motion time (Nj_Sin_Thunk2): r2-relative float constants for read_toc_f32 */
#define WOBBLE_T_MIN    (-0x74D0)   /* f32 -8.0: before this time there is no wobble */
#define WOBBLE_T_MAX    (-0x74CC)   /* f32 -1.0: after this time there is none either; origin of t */
#define WOBBLE_T_SPAN   (-0x74C8)   /* f32 -7.0: t = (time + 1) / -7 runs 0..1 over the window */
#define WOBBLE_ANGLE_K  (-0x74C0)   /* f32 -16384.0: table angle = k * t */
#define WOBBLE_AMP_K    (-0x74C4)   /* f32 0.25: amplitude = k * t */
enum {
    WOBBLE_OBJ_ANGLE = 0x28,    /* obj: the base table angle */
    WOBBLE_ST_TIME   = 8,       /* st: the time float (st + 0 is the value that wobbles) */
};

/* PSO3_Nj_Sin_Thunk2(obj, st) (original: 0x8005B1B4, 40 ins)
 * st+8 is a time value; outside [lo = r2WOBBLE_T_MIN, hi = r2WOBBLE_T_MAX] returns 0. Otherwise t = (time - hi) /
 * (r2WOBBLE_T_SPAN) is turned into a table angle ((r2WOBBLE_ANGLE_K) * t as int added to obj+0x28), sin of it is
 * scaled by (r2WOBBLE_AMP_K) * t and added to *(f32*)st. Returns 1 when it applied. */
void port_Nj_Sin_Thunk2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], st = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* the wobble only runs inside the time window */
    const f32 time = getf(ctx, st + WOBBLE_ST_TIME);
    if (time < read_toc_f32(ctx, WOBBLE_T_MIN) || time > read_toc_f32(ctx, WOBBLE_T_MAX)) {
        ctx->gpr[3] = 0;
    } else {
        /* t: 0..1 position inside the window; angle and amplitude both grow with it */
        const f32 t = fdivs(fsubs(time, read_toc_f32(ctx, WOBBLE_T_MAX)), read_toc_f32(ctx, WOBBLE_T_SPAN));
        const u32 off = fctiwz_at(ctx, (f64)fmuls(read_toc_f32(ctx, WOBBLE_ANGLE_K), t), sp + STK_FCTIWZ_TMP);
        /* add the sine of (base angle + wobble angle), scaled by the amplitude, to the value at *st */
        guest_call(ctx, K_Nj_Sin, read_u32(ctx, obj + WOBBLE_OBJ_ANGLE) + off);
        const f32 s = (f32)ctx->fpr[1];
        const f32 amp = fmuls(read_toc_f32(ctx, WOBBLE_AMP_K), t);
        putf(ctx, st, fmadds_s(ctx, amp, s, getf(ctx, st)));
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x30);
}

/* ======================================================================================
 * Scene light and particle-control tables
 * (the light parameter block is at 0x8049AAC0: +0xC direction vec3, +0x20 ambient, +0x24 colour
 * (RGBA), +0x28 diffuse rgb, +0x38 ambient vec3; the particle-control slot arrays are 0x2C bytes
 * per entry: +0 pos vec3, +0xC colour, +0x24 flags, +0x28 key)
 * ====================================================================================== */

/* PSO3_Nj_SetLightAmbient_Thunk() (original: 0x8008E100, 13 ins): SetLightAmbient(light+0x38/0x3C/0x40) */
void port_Nj_SetLightAmbient_Thunk(CPUState* ctx) {
    /* f1..f3 = the ambient vec3 of the light block */
    fset(ctx, 1, getf(ctx, K_LightParams + LIGHT_AMBIENT_VEC));
    fset(ctx, 2, getf(ctx, K_LightParams + LIGHT_AMBIENT_VEC + VEC_Y));
    fset(ctx, 3, getf(ctx, K_LightParams + LIGHT_AMBIENT_VEC + VEC_Z));
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetLightAmbient);
}

/* PSO3_Nj_SetupLightFromParams() (original: 0x8008EB8C, 37 ins): ambient = light+0x20 on all three
 * channels; light 0 direction = light+0xC (also GXInitLightDir on the GX light object 0x8053D3D8);
 * colour = light+0x28..0x30; LoadLight(0). Writes GX state. */
void port_Nj_SetupLightFromParams(CPUState* ctx) {
    const u32 light = K_LightParams;
    /* the same ambient on all three channels */
    const f32 ambient = getf(ctx, light + LIGHT_AMBIENT);
    fset(ctx, 1, ambient); fset(ctx, 2, ambient); fset(ctx, 3, ambient);
    guest_call(ctx, K_Nj_SetLightAmbient);
    /* light 0 direction, for the Ninja light and for the GX light object */
    fset(ctx, 1, getf(ctx, light + LIGHT_DIR)); fset(ctx, 2, getf(ctx, light + LIGHT_DIR + VEC_Y)); fset(ctx, 3, getf(ctx, light + LIGHT_DIR + VEC_Z));
    guest_call(ctx, K_Nj_SetLightVector, 0);
    fset(ctx, 1, getf(ctx, light + LIGHT_DIR)); fset(ctx, 2, getf(ctx, light + LIGHT_DIR + VEC_Y)); fset(ctx, 3, getf(ctx, light + LIGHT_DIR + VEC_Z));
    guest_call(ctx, K_GXInitLightDir, K_GXLightObj0);
    /* light 0 colour, then load the light */
    fset(ctx, 1, getf(ctx, light + LIGHT_COLOR)); fset(ctx, 2, getf(ctx, light + LIGHT_COLOR + VEC_Y)); fset(ctx, 3, getf(ctx, light + LIGHT_COLOR + VEC_Z));
    guest_call(ctx, K_Nj_SetLightColor, 0);
    ctx->gpr[3] = guest_call(ctx, K_Nj_LoadLight, 0);
}

/* colour record {a, r, g, b}: where the three colour floats sit */
enum { LCOL_R = 4, LCOL_G = 8, LCOL_B = 0xC };

/* PSO3_Nj_SetupLightVector(dir, col, f1 ambient) (original: 0x8008EC20, 38 ins): light 0 direction =
 * *dir (3 floats, also GXInitLightDir), colour = col+4/+8/+0xC, ambient = f1 on all channels, LoadLight(0).
 * Writes GX state. */
void port_Nj_SetupLightVector(CPUState* ctx) {
    const u32 dir = ctx->gpr[3], col = ctx->gpr[4];
    const f32 ambient = (f32)ctx->fpr[1];
    /* light 0 direction for the Ninja light ... */
    fset(ctx, 1, getf(ctx, dir)); fset(ctx, 2, getf(ctx, dir + VEC_Y)); fset(ctx, 3, getf(ctx, dir + VEC_Z));
    guest_call(ctx, K_Nj_SetLightVector, 0);
    /* ... and for the GX light object */
    fset(ctx, 1, getf(ctx, dir)); fset(ctx, 2, getf(ctx, dir + VEC_Y)); fset(ctx, 3, getf(ctx, dir + VEC_Z));
    guest_call(ctx, K_GXInitLightDir, K_GXLightObj0);
    /* light 0 colour */
    fset(ctx, 1, getf(ctx, col + LCOL_R)); fset(ctx, 2, getf(ctx, col + LCOL_G)); fset(ctx, 3, getf(ctx, col + LCOL_B));
    guest_call(ctx, K_Nj_SetLightColor, 0);
    /* ambient on all channels, then load the light */
    fset(ctx, 1, ambient); fset(ctx, 2, ambient); fset(ctx, 3, ambient);
    guest_call(ctx, K_Nj_SetLightAmbient);
    ctx->gpr[3] = guest_call(ctx, K_Nj_LoadLight, 0);
}

#define NORMALIZE_MIN_LENSQ (-0x6E18)   /* f32 1e-10: below this squared length a vector is left alone */

/* PSO3_Nj_Vec3_LengthAndNormalize(v) (original: 0x8009F384, 19 ins): when |v|^2 >= r2NORMALIZE_MIN_LENSQ
 * normalises v in place and returns 1, otherwise returns 0 (v untouched). */
void port_Nj_Vec3_LengthAndNormalize(CPUState* ctx) {
    const u32 vec = ctx->gpr[3];
    /* normalise only when the vector is long enough */
    guest_call(ctx, K_Nj_Vec3_LengthSq, vec);
    if ((f32)ctx->fpr[1] >= read_toc_f32(ctx, NORMALIZE_MIN_LENSQ)) {
        guest_call(ctx, K_Nj_Vec3_Normalize, vec);
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
}

#define SINCOS_Y_ZERO (-0x6E20)   /* f32 0.0: the y of a point on the circle */

/* PSO3_Nj_SinCos_Thunk2(angle, out, f1 radius) (original: 0x8009F3D0, 25 ins): out = (radius * sin,
 * const r2SINCOS_Y_ZERO, radius * cos) */
void port_Nj_SinCos_Thunk2(CPUState* ctx) {
    const u32 angle = ctx->gpr[3], out = ctx->gpr[4];
    const f32 radius = (f32)ctx->fpr[1];
    /* x = radius * sin */
    guest_call(ctx, K_Nj_Sin, angle);
    putf(ctx, out, fmuls(radius, (f32)ctx->fpr[1]));
    putf(ctx, out + VEC_Y, read_toc_f32(ctx, SINCOS_Y_ZERO));
    /* z = radius * cos */
    guest_call(ctx, K_Nj_Cos, angle);
    putf(ctx, out + VEC_Z, fmuls(radius, (f32)ctx->fpr[1]));
}

/* PSO3_Nj_SinCos_Thunk(angle, base, out, f1 radius) (original: 0x8009F434, 28 ins): out.x = base.x +
 * radius * sin (fused multiply-add), out.y = base.y, out.z = base.z + radius * cos */
void port_Nj_SinCos_Thunk(CPUState* ctx) {
    const u32 angle = ctx->gpr[3], base = ctx->gpr[4], out = ctx->gpr[5];
    const f32 radius = (f32)ctx->fpr[1];
    /* x = base.x + radius * sin */
    guest_call(ctx, K_Nj_Sin, angle);
    putf(ctx, out, fmadds_s(ctx, radius, (f32)ctx->fpr[1], getf(ctx, base)));
    putf(ctx, out + VEC_Y, getf(ctx, base + VEC_Y));
    /* z = base.z + radius * cos */
    guest_call(ctx, K_Nj_Cos, angle);
    putf(ctx, out + VEC_Z, fmadds_s(ctx, radius, (f32)ctx->fpr[1], getf(ctx, base + VEC_Z)));
}

enum {
    NJ_ATTR_SET_BITS = 0x810,   /* bits ORed into the render attribute word before a constant material */
    NJ_CONST_ATTR_BITS = 0x800, /* the constant-attribute bits those draws set */
    STK_MATERIAL = 8,           /* sp + 8: the constant material {a, r, g, b} floats */
};
#define NJ_ATTR_MASK_ALL 0xFFFFFFFFu    /* SetConstantAttr mask: every bit */

/* PSO3_Nj_SetConstantAttrAndMaterial(f1..f4) (original: 0x8009FB44, 18 ins): render attribute word
 * (r13-0x3194) |= 0x810, SetConstantAttr(-1, 0x800), SetConstantMaterial({f1, f2, f3, f4}). */
void port_Nj_SetConstantAttrAndMaterial(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* build the material from f1..f4 on the stack */
    putf(ctx, sp + STK_MATERIAL, (f32)ctx->fpr[1]);
    putf(ctx, sp + STK_MATERIAL + 4, (f32)ctx->fpr[2]);
    putf(ctx, sp + STK_MATERIAL + 8, (f32)ctx->fpr[3]);
    putf(ctx, sp + STK_MATERIAL + 0xC, (f32)ctx->fpr[4]);
    /* attribute word |= 0x810, constant attribute, then the constant material */
    guest_call(ctx, K_Global_Or3194, ctx->gpr[3], NJ_ATTR_SET_BITS);
    guest_call(ctx, K_Nj_SetConstantAttr, NJ_ATTR_MASK_ALL, NJ_CONST_ATTR_BITS);
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetConstantMaterial, sp + STK_MATERIAL);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_SetMaterialNoLight(a, mat) (original: 0x8009FB9C, 17 ins): as above with the material
 * pointer `mat` (r4) */
void port_Nj_SetMaterialNoLight(CPUState* ctx) {
    const u32 mat = ctx->gpr[4];
    /* attribute word |= 0x810, constant attribute, then the caller's material */
    guest_call(ctx, K_Global_Or3194, ctx->gpr[3], NJ_ATTR_SET_BITS);
    guest_call(ctx, K_Nj_SetConstantAttr, NJ_ATTR_MASK_ALL, NJ_CONST_ATTR_BITS);
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetConstantMaterial, mat);
}

/* PSO3_Nj_SetConstantMaterialAndAttrThunk(mat) (original: 0x8009FBE0, 17 ins): same, material = r3 */
void port_Nj_SetConstantMaterialAndAttrThunk(CPUState* ctx) {
    const u32 mat = ctx->gpr[3];
    /* attribute word |= 0x810, constant attribute, then the material in r3 */
    guest_call(ctx, K_Global_Or3194, mat, NJ_ATTR_SET_BITS);
    guest_call(ctx, K_Nj_SetConstantAttr, NJ_ATTR_MASK_ALL, NJ_CONST_ATTR_BITS);
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetConstantMaterial, mat);
}

/* ======================================================================================
 * Motion drawing, framebuffer copy, 2D font set-up
 * ====================================================================================== */

/* object drawn by DrawMotionWithBlendB */
enum {
    MOTOBJ_FLAGS      = 0xB0,
    MOTOBJ_MOTION     = 0x34,
    MOTOBJ_FRAME      = 0xC0,   /* f32 frame */
    MOTOBJ_CALLBACK_WORD = 0xE0,/* word handed to the motion callback through r13-0x588C */
    MOTOBJ_BLEND_ARG  = 0xE4,
    MOTOBJ_ENV_ARG    = 0xF8,
    MOTOBJ_F_BLEND    = 0x04,   /* draw through the blend path ... */
    MOTOBJ_F_NO_BLEND = 0x400,  /* ... unless this is set */
};
#define NJ_MOTION_CB_WORD SD(-0x588C)   /* read by the motion callback 0x800A0558 */
#define NJ_FN_DRAW_MOTION_BLEND_ENVMAP 0x80393EB4u

/* PSO3_Nj_DrawMotionWithBlendB(obj) (original: 0x800A0588, 32 ins): remembers obj+0xE0 (r13-0x588C),
 * installs the motion callback 0x800A0558, draws the motion (obj+0x34 = motion, f1 = obj+0xC0 frame):
 * through 0x80393EB4 with obj+0xE4 when flags (obj+0xB0) has bit 4 and not bit 0x400, else the env-map
 * draw with obj+0xF8; removes the callback, restores the src-alpha blend. Draws (GX). */
void port_Nj_DrawMotionWithBlendB(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    /* hand the object word to the callback and install it */
    write_u32(ctx, NJ_MOTION_CB_WORD, read_u32(ctx, obj + MOTOBJ_CALLBACK_WORD));
    guest_call(ctx, K_Nj_SetMotionCallback, PSO3_Nj_GetMatrix_Thunk_800A0558);
    /* f1 = frame; blend path or plain env-map path depending on the flags */
    const u32 fl = read_u32(ctx, obj + MOTOBJ_FLAGS);
    fset(ctx, 1, getf(ctx, obj + MOTOBJ_FRAME));
    if ((fl & MOTOBJ_F_BLEND) != 0 && (fl & MOTOBJ_F_NO_BLEND) == 0) guest_call(ctx, NJ_FN_DRAW_MOTION_BLEND_ENVMAP, read_u32(ctx, obj + MOTOBJ_MOTION), obj + MOTOBJ_BLEND_ARG);
    else guest_call(ctx, K_Nj_DrawMotionEnvMap, read_u32(ctx, obj + MOTOBJ_MOTION), read_u32(ctx, obj + MOTOBJ_ENV_ARG));
    /* remove the callback and restore the src-alpha blend */
    guest_call(ctx, K_Nj_SetMotionCallback, 0);
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetBlendSrcAlpha);
}

#define TEXLIST_2D_SPRITES G_TEXLIST_2D_SPRITES    /* texture list of the 2D sprites / font */

/* PSO3_Nj_SetTexListViaThunk() (original: 0x800A2B8C, 10 ins): SetTexList(0x80446EE0) */
void port_Nj_SetTexListViaThunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetTexList, TEXLIST_2D_SPRITES);
}

/* PSO3_Nj_End2D_Thunk() (original: 0x800A2BB4, 8 ins): End2D() */
void port_Nj_End2D_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Nj_End2D);
}

/* PSO3_Nj_Begin2DAndSetSprite(a) (original: 0x800A2BD4, 17 ins): Begin2D(1), SetTexList(0x80446EE0),
 * SetSpriteTexAndColor(0, -1) */
void port_Nj_Begin2DAndSetSprite(CPUState* ctx) {
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, PSO3_Nj_SetTexListViaThunk, ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetSpriteTexAndColor, 0, 0xFFFFFFFFu);
}

/* ======================================================================================
 * Misc. object helpers
 * ====================================================================================== */

enum {
    CULLOBJ_POINT = 0x38,       /* the point tested */
    CULLOBJ_TABLE = 0xA4,       /* without this the object is always visible */
};

/* PSO3_Nj_CalcPoint_Thunk(obj, f1 minimum) (original: 0x800B2D50, 39 ins): visibility test of an
 * object's point against the view: without obj+0xA4 returns 1; else the larger of table float C(obj, 0)
 * and f1 is the radius, obj+0x38 is transformed by the current matrix and the result is 1 when the
 * transformed z is <= -radius, otherwise 0. */
void port_Nj_CalcPoint_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const f32 min_radius = (f32)ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x40);
    if (read_u32(ctx, obj + CULLOBJ_TABLE) == 0) {
        ctx->gpr[3] = 1;
    } else {
        /* the radius is the larger of the table value and the minimum */
        guest_call(ctx, K_Table_GetFloatC, obj, 0);
        f32 radius = (f32)ctx->fpr[1];
        if (!(radius >= min_radius)) radius = min_radius;
        /* transform the point by the current matrix; visible when it is not closer than -radius in z */
        guest_call(ctx, K_Nj_CalcPoint, 0, obj + CULLOBJ_POINT, sp + STK_POINT);
        const f32 z = getf(ctx, sp + STK_POINT_Z);
        ctx->gpr[3] = (z <= -radius) ? 1 : 0;
    }
    port_frame_leave(ctx, 0x40);
}

#define NJ_ROTY_COUNTER SD(-0x56B0)     /* calls so far */
#define NJ_ROTY_ANGLE   SD(-0x56AC)     /* the angle applied on the 7th call */
#define ROTY_ON_CALL    6               /* the call number that rotates */

/* PSO3_Nj_RotateY_Thunk() (original: 0x800B461C, 16 ins): a counter at r13-0x56B0 is incremented on
 * every call; when it equals 6 beforehand, RotateY(current, r13-0x56AC) is applied. */
void port_Nj_RotateY_Thunk(CPUState* ctx) {
    /* rotate only when the counter is at the trigger value, then count the call */
    if (read_u32(ctx, NJ_ROTY_COUNTER) == ROTY_ON_CALL) guest_call(ctx, K_Nj_RotateY, 0, read_u32(ctx, NJ_ROTY_ANGLE));
    write_u32(ctx, NJ_ROTY_COUNTER, read_u32(ctx, NJ_ROTY_COUNTER) + 1);
}

#define TEXMEM_RECORD   G_TEXMEM_RECORD     /* the texture record built over the memory buffer */
#define NJ_TEXMEM_BUF   SD(-0x5628)     /* the buffer */
enum {
    TEXREC_LIST  = 0x0C,    /* list head, points back at the record */
    TEXREC_COUNT = 0x10,
    TEXREC_INFO  = 0x14,    /* texture info over the buffer */
};
#define TEXNAME_FLAGS_MEMORY 0x40000000u

/* PSO3_Nj_LoadTextureFromMemory(data, size) (original: 0x800C0878, 39 ins): allocates `size` bytes
 * (r13-0x5628), copies data in and, if the allocation worked, builds a texture on the record at
 * 0x804A2440 (list head at +0xC pointing back at the record, count 1 at +0x10, texture info at +0x14
 * over the buffer), names it with flags 0x40000000 and processes it. Allocates memory, uploads a texture. */
void port_Nj_LoadTextureFromMemory(CPUState* ctx) {
    const u32 data = ctx->gpr[3], size = ctx->gpr[4];
    const u32 rec = TEXMEM_RECORD;
    /* allocate the buffer and copy the data in; stop when out of memory */
    const u32 buf = guest_call(ctx, K_SysAlloc2, size);
    write_u32(ctx, NJ_TEXMEM_BUF, buf);
    if (buf == 0) return;
    guest_call(ctx, K_Nj_MemCopy, buf, data, size);
    /* one-entry list on the record, texture info over the buffer, name it and process it */
    write_u32(ctx, rec + TEXREC_LIST, rec);
    write_u32(ctx, rec + TEXREC_COUNT, 1);
    guest_call(ctx, K_Nj_SetTextureInfo, rec + TEXREC_INFO, read_u32(ctx, NJ_TEXMEM_BUF), 0, 0, 0);
    guest_call(ctx, K_Nj_SetTextureName, rec, rec + TEXREC_INFO, 0, TEXNAME_FLAGS_MEMORY);
    ctx->gpr[3] = guest_call(ctx, K_Nj_ProcessObj, rec + TEXREC_LIST);
}

/* the object whose direction block Vec3_LengthAndCopy fills */
enum {
    DIRB_P0    = 0x390,     /* the two floats taken from the scene table */
    DIRB_P1    = 0x394,
    DIRB_K0    = 0x398,     /* both = 0.1 */
    DIRB_K1    = 0x39C,
    DIRB_VEC   = 0x344,     /* vec3 (0, P1, P0) */
    DIRB_LEN   = 0x3A0,     /* its length */
    DIRB_ANGLE = 0x334,
    DIRB_COPY  = 0x50,      /* vec3 copy of DIRB_VEC with y reset */
    SCENE_PAIR_A = 0x0C,    /* G_SCENE: the float pair used normally (two floats) */
    SCENE_PAIR_B = 0x4C,    /* the pair used when the select byte is 1 */
};
#define SCENE_PAIR_SELECT (G_SOCCER_SHARED_STATE + 0x18)   /* byte: 1 = use pair B */
#define DIRB_CONST_0_1 (-0x6A40)    /* f32 0.1 */
#define DIRB_CONST_0   (-0x6A80)    /* f32 0.0 */

/* PSO3_Nj_Vec3_LengthAndCopy(obj, angle) (original: 0x800C2E14, 48 ins): fills the object's
 * direction block: +0x390/+0x394 from the light table 0x804A2480 (+0xC/+0x10, or +0x4C/+0x50 when the
 * byte at 0x804A24EC is 1), +0x398/+0x39C = r2-0x6A40; the vector (r2-0x6A80, +0x394, +0x390) is stored
 * at +0x344 with its length at +0x3A0, rotated in place by SinCosA(angle); +0x334 = angle;
 * +0x50..+0x58 = vec3 copy of +0x344 with +0x54 reset to r2-0x6A80. */
void port_Nj_Vec3_LengthAndCopy(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], ang = ctx->gpr[4];
    const u32 scene = G_SCENE;
    /* the two floats from the scene table (normal pair, or the other one when selected) */
    putf(ctx, obj + DIRB_P0, getf(ctx, scene + SCENE_PAIR_A));
    putf(ctx, obj + DIRB_P1, getf(ctx, scene + SCENE_PAIR_A + 4));
    if (read_u8(ctx, SCENE_PAIR_SELECT) == 1) {
        /* the two floats from the scene table (normal pair, or the other one when selected) */
    putf(ctx, obj + DIRB_P0, getf(ctx, scene + SCENE_PAIR_B));
        putf(ctx, obj + DIRB_P1, getf(ctx, scene + SCENE_PAIR_B + 4));
    }
    /* constants, then the vector (0, P1, P0) and its length */
    const f32 k_tenth = read_toc_f32(ctx, DIRB_CONST_0_1), k_zero = read_toc_f32(ctx, DIRB_CONST_0);
    putf(ctx, obj + DIRB_K0, k_tenth);
    putf(ctx, obj + DIRB_K1, k_tenth);
    putf(ctx, obj + DIRB_VEC, k_zero);
    putf(ctx, obj + DIRB_VEC + VEC_Y, getf(ctx, obj + DIRB_P1));
    putf(ctx, obj + DIRB_VEC + VEC_Z, getf(ctx, obj + DIRB_P0));
    guest_call(ctx, K_Nj_Vec3_Length, obj + DIRB_VEC);
    putf(ctx, obj + DIRB_LEN, (f32)ctx->fpr[1]);
    /* rotate it by the angle and remember the angle */
    guest_call(ctx, K_Nj_SinCosA, obj + DIRB_VEC, obj + DIRB_VEC, ang);
    write_u32(ctx, obj + DIRB_ANGLE, ang);
    /* copy to +0x50 with y reset */
    guest_call(ctx, K_Vec3_Copy, obj + DIRB_COPY, obj + DIRB_VEC);
    putf(ctx, obj + DIRB_COPY + VEC_Y, k_zero);
}

#define ATAN2_TO_ANGLE_ADDR G_ATAN2_TO_ANGLE_ADDR    /* f64 10430.38: radians -> table angle (65536 / 2pi) */
#define ATAN2_Y_ZERO (-0x69B8)             /* f32 0.0: the y of the result */

/* PSO3_Nj_SinCosFromAtan2(vec, out, f1 radius) (original: 0x800D4BB8, 34 ins): angle = atan2(vec.x,
 * vec.z) in table units (const 0x803ED4C0 * result, fctiwz); out = (radius * sin, r2ATAN2_Y_ZERO, radius * cos) */
void port_Nj_SinCosFromAtan2(CPUState* ctx) {
    const u32 vec = ctx->gpr[3], out = ctx->gpr[4];
    const f32 radius = (f32)ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* angle = atan2(x, z) of the vector, converted to table units */
    fset(ctx, 1, getf(ctx, vec));
    fset(ctx, 2, getf(ctx, vec + VEC_Z));
    guest_call(ctx, K_atan2f);
    const u32 ang = fctiwz_at(ctx, g_f64(ctx, ATAN2_TO_ANGLE_ADDR) * ctx->fpr[1], sp + STK_FCTIWZ_TMP);
    /* out = (radius * sin, 0, radius * cos) */
    guest_call(ctx, K_Nj_Sin, ang);
    putf(ctx, out, fmuls(radius, (f32)ctx->fpr[1]));
    putf(ctx, out + VEC_Y, read_toc_f32(ctx, ATAN2_Y_ZERO));
    guest_call(ctx, K_Nj_Cos, ang);
    putf(ctx, out + VEC_Z, fmuls(radius, (f32)ctx->fpr[1]));
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Nj_Vec3_Length_Thunk(v, out, a) (original: 0x800D4B7C, 15 ins): Vec3_Length(v) (its result
 * stays in f1 as the radius), then SinCosFromAtan2(out, a) - note the thunk passes its r4, r5 on as the
 * vector and the output */
void port_Nj_Vec3_Length_Thunk(CPUState* ctx) {
    const u32 v = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    /* f1 = |v|, kept as the radius for the next call */
    guest_call(ctx, K_Nj_Vec3_Length, v);
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_SinCosFromAtan2, a, b);
}

/* PSO3_Nj_Vec3_Dot_Thunk(a, b, out) (original: 0x800D4C40, 26 ins): out = a - b * dot(a, b)
 * (fused multiply-add per component) */
void port_Nj_Vec3_Dot_Thunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], out = ctx->gpr[5];
    /* f1 = a . b; out = a - b * dot, per component */
    guest_call(ctx, K_Nj_Vec3_Dot, a, b);
    const f64 nd = -ctx->fpr[1];
    for (u32 i = 0; i < VEC3_BYTES; i += 4)
        putf(ctx, out + i, fmadds_s(ctx, (f32)nd, getf(ctx, b + i), getf(ctx, a + i)));
}

#define SINCOSC_RADIUS (-0x68F0)    /* f32 8.0 */
enum { SINCOSC_BASE_X = 0x38, SINCOSC_BASE_Z = 0x40 };

/* PSO3_Nj_SinCosC(base, angle, outX, outZ) (original: 0x800E85E8, 25 ins): *outX = base.x(+0x38) +
 * r2SINCOSC_RADIUS * sin, *outZ = base.z(+0x40) + r2SINCOSC_RADIUS * cos (fused multiply-add) */
void port_Nj_SinCosC(CPUState* ctx) {
    const u32 base = ctx->gpr[3], angle = ctx->gpr[4], ox = ctx->gpr[5], oz = ctx->gpr[6];
    /* x = base.x + 8 * sin(angle) */
    guest_call(ctx, K_Nj_Sin, angle);
    putf(ctx, ox, fmadds_s(ctx, read_toc_f32(ctx, SINCOSC_RADIUS), (f32)ctx->fpr[1], getf(ctx, base + SINCOSC_BASE_X)));
    /* z = base.z + 8 * cos(angle) */
    guest_call(ctx, K_Nj_Cos, angle);
    putf(ctx, oz, fmadds_s(ctx, read_toc_f32(ctx, SINCOSC_RADIUS), (f32)ctx->fpr[1], getf(ctx, base + SINCOSC_BASE_Z)));
}

/* ======================================================================================
 * Ninja chunk file loader
 * ====================================================================================== */

/* four-character chunk tags (big-endian ASCII) */
#define TAG_NJCA 0x4E4A4341u
#define TAG_GJTL 0x474A544Cu
#define TAG_NJTL 0x4E4A544Cu
#define TAG_GJBM 0x474A424Du
#define TAG_NJBM 0x4E4A424Du
#define TAG_GCAM 0x4743414Du
#define TAG_NCAM 0x4E43414Du
#define TAG_GJCM 0x474A434Du
#define TAG_NJCM 0x4E4A434Du
#define TAG_GMDM 0x474D444Du
#define TAG_NMDM 0x4E4D444Du
#define TAG_GLIM 0x474C494Du
#define TAG_NLIM 0x4E4C494Du
#define TAG_GSSM 0x4753534Du
#define TAG_NSSM 0x4E53534Du
#define TAG_NJIN 0x4E4A494Eu
#define TAG_NJLI 0x4E4A4C49u
#define TAG_POF0 0x504F4630u            /* the pointer-relocation block */
#define TAG_UNKNOWN 0x2A2A2A2Au         /* "****" stored for a tag that is not recognised */
enum {
    STK_CHUNK_SIZE = 0x0C,      /* sp + 0xC: payload size word */
    STK_CHUNK_TAG  = 0x10,      /* sp + 0x10: tag word */
    STK_RELOC_B0 = 0x0B,        /* sp + 0xB..8: the bytes of one relocation entry, most significant first */
    STK_RELOC_B1 = 0x0A,
    STK_RELOC_B2 = 0x09,
    STK_RELOC_B3 = 0x08,
    POF_SIZE_MASK = 0xC0,       /* top two bits of the first entry byte: how wide the entry is */
    POF_SIZE_6  = 0x40,
    POF_SIZE_14 = 0x80,
    POF_SIZE_30 = 0xC0,
    POF_6BIT_VALUE = 0x3F,
};

/* PSO3_NjChunk_LoadAndRelocate(base, cursor, tagOut, dest, sizeOut) (original: 0x800FC31C, 276 ins)
 * Loads one section of a Ninja binary file: `cursor` (u32*) is the file offset (from `base`). Reads
 * the big-endian 4-byte tag and 4-byte size (cursor += 8), normalises the tag (GJxx/NJxx -> NJxx;
 * recognised: NJCA, NJTL, NJBM, NCAM, NJCM, NMDM, NLIM, NSSM, NJIN, NJLI) into *tagOut, or stores
 * 0x2A2A2A2A and returns 0 for an unknown tag. The payload (size bytes) is copied to `dest` (or a new
 * SysAlloc2 block), the data cache is flushed and the cursor advances; if a "POF0" relocation block
 * follows, its entries (6/14/22/30-bit encoded word offsets, first byte's top two bits = width) are
 * walked and every non-zero pointer word at the accumulated offset gets `dest` added. Returns the
 * destination buffer (0 on allocation failure or unknown tag). Allocates memory; the relocation loop
 * runs until the POF0 byte count is exhausted. */
void port_NjChunk_LoadAndRelocate(CPUState* ctx) {
    const u32 base = ctx->gpr[3], cur = ctx->gpr[4], tagOut = ctx->gpr[5], sizeOut = ctx->gpr[7];
    u32 dest = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 tag_slot = sp + STK_CHUNK_TAG, size_slot = sp + STK_CHUNK_SIZE;
    /* step 1: read the 8-byte header (tag, size) at the cursor and advance past it */
    u32 fp = base + read_u32(ctx, cur);
    u32 acc = 0;
    guest_call(ctx, K_Nj_MemCopy, tag_slot, fp, 4);
    guest_call(ctx, K_Math_ByteSwapInPlace, tag_slot);
    guest_call(ctx, K_Nj_MemCopy, size_slot, fp + 4, 4);
    guest_call(ctx, K_Math_ByteSwapInPlace, size_slot);
    write_u32(ctx, cur, read_u32(ctx, cur) + 8);
    fp += 8;
    /* step 2: normalise the tag (G.. -> N..); an unknown tag ends the load */
    u32 tag = guest_call(ctx, K_Nj_Func8038CA54, read_u32(ctx, tag_slot));
    write_u32(ctx, tag_slot, tag);
    u32 norm;
    switch (tag) {
    case TAG_NJCA: norm = TAG_NJCA; break;                       /* NJCA */
    case TAG_GJTL: case TAG_NJTL: norm = TAG_NJTL; break;     /* GJTL, NJTL -> NJTL */
    case TAG_GJBM: norm = TAG_NJBM; break;                       /* GJBM -> NJBM */
    case TAG_GCAM: norm = TAG_NCAM; break;                       /* GCAM -> NCAM */
    case TAG_GJCM: case TAG_NJCM: norm = TAG_NJCM; break;     /* GJCM, NJCM -> NJCM */
    case TAG_GMDM: case TAG_NMDM: norm = TAG_NMDM; break;     /* GMDM, NMDM -> NMDM */
    case TAG_GLIM: norm = TAG_NLIM; break;                       /* GLIM -> NLIM */
    case TAG_GSSM: case TAG_NSSM: norm = TAG_NSSM; break;     /* GSSM, NSSM -> NSSM */
    case TAG_NJIN: norm = TAG_NJIN; break;                       /* NJIN */
    case TAG_NJLI: norm = TAG_NJLI; break;                       /* NJLI */
    default:
        write_u32(ctx, tagOut, TAG_UNKNOWN);
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x30);
        return;
    }
    /* step 3: allocate the destination when none was given and copy the payload */
    write_u32(ctx, tagOut, norm);
    if (dest == 0) dest = guest_call(ctx, K_SysAlloc2, read_u32(ctx, size_slot));
    if (dest == 0) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x30);
        return;
    }
    if (sizeOut != 0) write_u32(ctx, sizeOut, read_u32(ctx, size_slot));
    guest_call(ctx, K_Nj_MemCopy, dest, fp, read_u32(ctx, size_slot));
    guest_call(ctx, K_DCFlushRange, dest, read_u32(ctx, size_slot));
    const u32 sz = read_u32(ctx, size_slot);
    fp += sz;
    write_u32(ctx, cur, read_u32(ctx, cur) + sz);
    /* step 4: the relocation block (POF0) that follows the payload */
    guest_call(ctx, K_Nj_MemCopy, tag_slot, fp, 4);
    guest_call(ctx, K_Math_ByteSwapInPlace, tag_slot);
    write_u32(ctx, cur, read_u32(ctx, cur) + 4);
    tag = guest_call(ctx, K_Nj_Func8038CA54, read_u32(ctx, tag_slot));
    write_u32(ctx, tag_slot, tag);
    if (tag == TAG_POF0) {                                           /* "POF0" */
        guest_call(ctx, K_Nj_MemCopy, size_slot, fp + 4, 4);
        guest_call(ctx, K_Math_ByteSwapInPlace, size_slot);
        write_u32(ctx, cur, read_u32(ctx, cur) + 4);
        fp += 8;
        while (read_u32(ctx, size_slot) != 0) {
            guest_call(ctx, K_Nj_MemCopy, sp + STK_RELOC_B0, fp, 1);
            write_u32(ctx, cur, read_u32(ctx, cur) + 1);
            fp += 1;
            const u32 b0 = read_u8(ctx, sp + STK_RELOC_B0);
            write_u32(ctx, size_slot, read_u32(ctx, size_slot) - 1);
            u32 off;
            switch (b0 & POF_SIZE_MASK) {
            case POF_SIZE_14:                                                  /* 14-bit */
                guest_call(ctx, K_Nj_MemCopy, sp + STK_RELOC_B1, fp, 1);
                fp += 1;
                write_u32(ctx, size_slot, read_u32(ctx, size_slot) - 1);
                write_u32(ctx, cur, read_u32(ctx, cur) + 1);
                off = (read_u8(ctx, sp + STK_RELOC_B1) & ~0x3F00u) | ((read_u8(ctx, sp + STK_RELOC_B0) << 8) & 0x3F00u);
                break;
            case POF_SIZE_6:                                                  /* 6-bit */
                off = b0 & POF_6BIT_VALUE;
                break;
            case POF_SIZE_30:                                                  /* 30-bit */
                guest_call(ctx, K_Nj_MemCopy, sp + STK_RELOC_B1, fp, 1);
                write_u32(ctx, size_slot, read_u32(ctx, size_slot) - 1);
                guest_call(ctx, K_Nj_MemCopy, sp + STK_RELOC_B2, fp + 1, 1);
                write_u32(ctx, size_slot, read_u32(ctx, size_slot) - 1);
                guest_call(ctx, K_Nj_MemCopy, sp + STK_RELOC_B3, fp + 2, 1);
                write_u32(ctx, size_slot, read_u32(ctx, size_slot) - 1);
                fp += 3;
                write_u32(ctx, cur, read_u32(ctx, cur) + 3);
                off = read_u8(ctx, sp + STK_RELOC_B1) << 16;
                off = (off & ~0x3F000000u) | ((read_u8(ctx, sp + STK_RELOC_B0) << 24) & 0x3F000000u);
                off = (off & ~0xFF00u) | ((read_u8(ctx, sp + STK_RELOC_B2) << 8) & 0xFF00u);
                off = read_u8(ctx, sp + STK_RELOC_B3) | off;
                break;
            default:
                continue;                                               /* 0: no entry */
            }
            acc += off << 2;
            const u32 word = read_u32(ctx, dest + acc);
            if (word != 0) write_u32(ctx, dest + acc, word + dest);
        }
    }
    ctx->gpr[3] = dest;
    port_frame_leave(ctx, 0x30);
}

/* ======================================================================================
 * Object tree drawing, misc. thunks
 * ====================================================================================== */

#define NJ_NODE_HOOK SD(-0x3110)    /* optional hook function called with each node */

/* PSO3_Nj_PushAndPopMatrix(node) (original: 0x800FC7B0, 27 ins): for node and its siblings (+0x30):
 * push the matrix, apply the node's transform (0x8038611C(node)), call the hook function at r13-0x3110
 * (when set) with the node, recurse into the child (+0x2C), pop. Indirect call; recursion depth =
 * tree depth (a cyclic tree never ends). */
void port_Nj_PushAndPopMatrix(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    do {
        /* this node: own matrix, the node transform, then the hook */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Func8038611C, node);
        const u32 hook = read_u32(ctx, NJ_NODE_HOOK);
        if (hook != 0) guest_call(ctx, hook, node);
        /* children first (with this node's matrix), then on to the sibling */
        const u32 child = read_u32(ctx, node + NJNODE_CHILD);
        if (child != 0) guest_call(ctx, PSO3_Nj_PushAndPopMatrix, child);
        guest_call(ctx, K_Nj_PopMatrix);
        node = read_u32(ctx, node + NJNODE_SIBLING);
    } while (node != 0);
}

/* PSO3_Nj_PushAndPopMatrix_Thunk(node, a) (original: 0x800FC778, 14 ins): 0x80385FE0(a) (rotate by f1,
 * f1 untouched from the caller), then PushAndPopMatrix(node) */
void port_Nj_PushAndPopMatrix_Thunk(CPUState* ctx) {
    const u32 node = ctx->gpr[3], a = ctx->gpr[4];
    /* rotate by the angle in f1, then walk the tree */
    guest_call(ctx, K_Nj_RotateByAngleF1, a);
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_PushAndPopMatrix, node);
}

#define NJ_COPY_CURSOR SD(-0x5528)      /* read cursor of a sequential copy */

/* PSO3_Nj_MemCopyViaThunk(dst, n) (original: 0x800FD5A0, 16 ins): MemCopy(dst, cursor, n) with the read
 * cursor at r13-0x5528, then cursor += n */
void port_Nj_MemCopyViaThunk(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], n = ctx->gpr[4];
    guest_call(ctx, K_Nj_MemCopy, dst, read_u32(ctx, NJ_COPY_CURSOR), n);
    write_u32(ctx, NJ_COPY_CURSOR, read_u32(ctx, NJ_COPY_CURSOR) + n);
}

#define NJ_TEXLIST_A SD(-0x542C)

/* PSO3_Nj_SetTexList_Thunk() (original: 0x80113430, 14 ins): when r13-0x542C is set, SetTexList(it)
 * and return 1, else -1 */
void port_Nj_SetTexList_Thunk(CPUState* ctx) {
    const u32 tl = read_u32(ctx, NJ_TEXLIST_A);
    if (tl != 0) {
        guest_call(ctx, K_Nj_SetTexList, tl);
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0xFFFFFFFFu;
    }
}

/* PSO3_NjObjectTree_DrawRecursive(node) (original: 0x8011357C, 44 ins): draws a Ninja object tree:
 * per node (and its siblings, +0x30) with flags word *node: push matrix; unless flag 1 translate by
 * node+8, unless 2 rotate (XYZ at +0x14, zxy order flag 0x20), unless 4 scale (+0x20); fog enable (or
 * disable when flag 0x100000); unless 8 draw model *(node+4); unless 0x10 recurse into the child
 * (+0x2C) when non-null; pop. Draws (GX). */
void port_NjObjectTree_DrawRecursive(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    do {
        const u32 fl = read_u32(ctx, node);
        /* own matrix: translate, rotate, scale unless the flags skip them */
        guest_call(ctx, K_Nj_PushMatrix);
        if ((fl & NJNODE_NO_POS) == 0) guest_call(ctx, K_Nj_Translate, node + NJNODE_POS);
        if ((fl & NJNODE_NO_ROT) == 0) guest_call(ctx, K_Nj_RotateXYZ, node + NJNODE_ANGLES, fl & NJNODE_ROT_ZXY);
        if ((fl & NJNODE_NO_SCALE) == 0) guest_call(ctx, K_Nj_ScaleV, node + NJNODE_SCALE);
        if ((fl & NJNODE_FOG_OFF) == 0) guest_call(ctx, K_Fog_Enable);
        else guest_call(ctx, K_Fog_Disable);
        /* fog and model */
        if ((fl & NJNODE_NO_MODEL) == 0) guest_call(ctx, K_Nj_DrawModel, read_u32(ctx, node + NJNODE_MODEL));
        if ((fl & NJNODE_NO_CHILD) == 0) {
            const u32 child = read_u32(ctx, node + NJNODE_CHILD);
            if (child != 0) guest_call(ctx, PSO3_NjObjectTree_DrawRecursive, child);
        }
        guest_call(ctx, K_Nj_PopMatrix);
        node = read_u32(ctx, node + NJNODE_SIBLING);
    } while (node != 0);
}

#define CULL_Z_FAR (-0x6650)    /* f32 0.0: the transformed z must not exceed this */

/* PSO3_Nj_CalcPoint_Thunk3(a, src, f1 radius) (original: 0x8011C7CC, 27 ins): transforms `src` (r4)
 * by the current matrix into a local; returns 0 when the z is beyond r2CULL_Z_FAR, else 1 unless
 * z < -radius. */
void port_Nj_CalcPoint_Thunk3(CPUState* ctx) {
    const u32 src = ctx->gpr[4];
    const f32 radius = (f32)ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* transform the point; reject it when beyond the far limit or closer than -radius */
    guest_call(ctx, K_Nj_CalcPoint, 0, src, sp + STK_POINT);
    const f32 z = getf(ctx, sp + STK_POINT_Z);
    if (z > read_toc_f32(ctx, CULL_Z_FAR)) ctx->gpr[3] = 0;
    else ctx->gpr[3] = (z < -radius) ? 0 : 1;
    port_frame_leave(ctx, 0x30);
}

#define NJ_BYTE_BUF   SD(-0x529C)   /* destination buffer of the byte appender (or 0) */
#define NJ_BYTE_INDEX SD(-0x5298)   /* bytes appended so far */

/* PSO3_Nj_MemCopy_Thunk(src) (original: 0x80121D8C, 18 ins): appends the byte at *src to the buffer at
 * r13-0x529C (if set) at index r13-0x5298 and increments the index */
void port_Nj_MemCopy_Thunk(CPUState* ctx) {
    const u32 byte = ctx->gpr[3];
    const u32 buf = read_u32(ctx, NJ_BYTE_BUF);
    if (buf == 0) return;
    guest_call(ctx, K_Nj_MemCopy, buf + read_u32(ctx, NJ_BYTE_INDEX), byte, 1);
    write_u32(ctx, NJ_BYTE_INDEX, read_u32(ctx, NJ_BYTE_INDEX) + 1);
}

#define RANDV_ONE   (-0x630C)   /* f32 1.0 */
#define RANDV_SCALE (-0x6300)   /* f32 10.0: scale of a random number */
enum {
    RANDV_W_X = 0x28,           /* the params' weight vector */
    RANDV_W_Y = 0x2C,
    RANDV_W_Z = 0x30,
};

/* PSO3_Nj_RandUnitVectorSigned(params, mode, out) (original: 0x80148E34, 94 ins)
 * A random unit vector in the plane perpendicular to axis `mode` (0 = X, 1 = Y, 2 = Z, other = nothing):
 * two signed random numbers (Rand_SignedRange, scaled by r2RANDV_SCALE) fill the two other components, the
 * axis component is a combination of both weighted by the params' vector (+0x28/+0x2C/+0x30) divided
 * by the axis' own component, then the vector is normalised (NormalizeOrZero). Calls rand twice. */
void port_Nj_RandUnitVectorSigned(CPUState* ctx) {
    const u32 prm = ctx->gpr[3], out = ctx->gpr[5];
    const s32 mode = (s32)ctx->gpr[4];
    if (mode < 0 || mode >= 3) return;
    const f32 one = read_toc_f32(ctx, RANDV_ONE), k = read_toc_f32(ctx, RANDV_SCALE);
    /* X axis: random y and z, x from the weights so the vector is perpendicular to the params */
    if (mode == 0) {
        const f32 w0 = getf(ctx, prm + RANDV_W_X), wb = getf(ctx, prm + RANDV_W_Y), wc = getf(ctx, prm + RANDV_W_Z);
        const f32 inv = fdivs(one, w0);
        guest_call(ctx, K_Rand_SignedRange, prm);
        const f32 a = fmuls(k, (f32)ctx->fpr[1]);
        guest_call(ctx, K_Rand_SignedRange);
        putf(ctx, out + VEC_Y, a);
        const f32 b = fmuls(k, (f32)ctx->fpr[1]);
        const f32 t = fmuls(b, wc);
        putf(ctx, out + VEC_Z, b);
        putf(ctx, out + 0, fmuls(inv, fmadds_s(ctx, a, wb, t)));
    } else if (mode == 1) {
        /* Y axis: random z and x */
        const f32 w0 = getf(ctx, prm + RANDV_W_Y), wb = getf(ctx, prm + RANDV_W_Z), wc = getf(ctx, prm + RANDV_W_X);
        const f32 inv = fdivs(one, w0);
        guest_call(ctx, K_Rand_SignedRange, prm);
        const f32 a = fmuls(k, (f32)ctx->fpr[1]);
        guest_call(ctx, K_Rand_SignedRange);
        putf(ctx, out + VEC_Z, a);
        const f32 b = fmuls(k, (f32)ctx->fpr[1]);
        const f32 t = fmuls(b, wc);
        putf(ctx, out + 0, b);
        putf(ctx, out + VEC_Y, fmuls(inv, fmadds_s(ctx, a, wb, t)));
    } else {
        /* Z axis: random x and y */
        const f32 w0 = getf(ctx, prm + RANDV_W_Z), wb = getf(ctx, prm + RANDV_W_X), wc = getf(ctx, prm + RANDV_W_Y);
        const f32 inv = fdivs(one, w0);
        guest_call(ctx, K_Rand_SignedRange, prm);
        const f32 a = fmuls(k, (f32)ctx->fpr[1]);
        guest_call(ctx, K_Rand_SignedRange);
        putf(ctx, out + 0, a);
        const f32 b = fmuls(k, (f32)ctx->fpr[1]);
        putf(ctx, out + VEC_Y, b);
        const f32 t = fmuls(b, wc);
        putf(ctx, out + VEC_Z, fmuls(inv, fmadds_s(ctx, a, wb, t)));
    }
    /* unit length (or zero) */
    ctx->gpr[3] = guest_call(ctx, K_Vec3_NormalizeOrZero, out);
}

/* PSO3_Nj_ReleaseTexture_Thunk2(tex) (original: 0x8014A164, 13 ins): 0 for null, else
 * ReleaseTexture(tex) and 1 */
void port_Nj_ReleaseTexture_Thunk2(CPUState* ctx) {
    const u32 tex = ctx->gpr[3];
    if (tex == 0) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, K_Nj_ReleaseTexture, tex);
    ctx->gpr[3] = 1;
}

#define NJ_FN_TEX_LOAD_LIST 0x8038C3ACu     /* Nj_Tex_LoadList: processes a texture record */

/* PSO3_Nj_ProcessObj(obj) (original: 0x8014A198, 13 ins): 0 for null, else 0x8038C3AC(obj) and 1 */
void port_Nj_ProcessObj(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    if (rec == 0) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, NJ_FN_TEX_LOAD_LIST, rec);
    ctx->gpr[3] = 1;
}

#define NJ_TEX_MODE_U16 SD(-0x4FCC)   /* u16: the effect only runs from 2 on */
#define NJ_TEXLIST_B    SD(-0x4FD0)

/* PSO3_Nj_SetupBlendTevAndTexture(n) (original: 0x8014F57C, 29 ins): when the u16 at r13-0x4FCC is >= 2:
 * default alpha blend, TEV swap table 3,3,3,3, tex list r13-0x4FD0, texture number n, then
 * 0x8039214C(1). Writes GX state. */
void port_Nj_SetupBlendTevAndTexture(CPUState* ctx) {
    const u32 n = ctx->gpr[3];
    if (read_u16(ctx, NJ_TEX_MODE_U16) >= 2) {
        /* default blend, TEV swap table 3,3,3,3, the texture list and number, then the 2D textured begin */
        guest_call(ctx, K_Nj_SetAlphaBlendDefault);
        guest_call(ctx, K_Gx_SetTevSwapModeAndTable, 3, 3, 3, 3);
        guest_call(ctx, K_Nj_SetTexList, read_u32(ctx, NJ_TEXLIST_B));
        guest_call(ctx, K_Nj_SetTextureNum, n);
        ctx->gpr[3] = guest_call(ctx, K_Nj_Func8039214C, 1);
    }
}

/* PSO3_Nj_ReleaseTexture_Thunk() (original: 0x801511A4, 13 ins): releases the texture list at
 * r13-0x4FD0 (if set) and clears the pointer */
void port_Nj_ReleaseTexture_Thunk(CPUState* ctx) {
    const u32 t = read_u32(ctx, NJ_TEXLIST_B);
    if (t != 0) {
        ctx->gpr[3] = guest_call(ctx, K_Nj_ReleaseTexture, t);
        write_u32(ctx, NJ_TEXLIST_B, 0);
    }
}

/* the object whose three texture slots are released */
enum {
    TEXOBJ_SLOT0 = 0x8B8, TEXOBJ_TEX0 = 0xA1C,
    TEXOBJ_SLOT1 = 0xA24, TEXOBJ_TEX1 = 0xB88,
    TEXOBJ_SLOT2 = 0xB90, TEXOBJ_TEX2 = 0xCF4,
    TEXOBJ_FLAGS = 0xCFC,       /* bit 1/2/4: the texture of slot 0/1/2 is not released */
};

/* PSO3_Nj_ReleaseTexture_Thunk5(obj) (original: 0x80186728, 40 ins): for the three texture slots
 * (obj+0x8B8 -> tex at +0xA1C if flag 1 of obj+0xCFC is clear, obj+0xA24 -> +0xB88 flag 2,
 * obj+0xB90 -> +0xCF4 flag 4): when the slot is set release the texture (unless its flag is set) and
 * clear the slot. */
void port_Nj_ReleaseTexture_Thunk5(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    if (read_u32(ctx, obj + TEXOBJ_SLOT0) != 0) {
        if ((read_u32(ctx, obj + TEXOBJ_FLAGS) & 1) == 0) guest_call(ctx, K_Nj_ReleaseTexture, obj + TEXOBJ_TEX0);
        write_u32(ctx, obj + TEXOBJ_SLOT0, 0);
    }
    if (read_u32(ctx, obj + TEXOBJ_SLOT1) != 0) {
        if ((read_u32(ctx, obj + TEXOBJ_FLAGS) & 2) == 0) guest_call(ctx, K_Nj_ReleaseTexture, obj + TEXOBJ_TEX1);
        write_u32(ctx, obj + TEXOBJ_SLOT1, 0);
    }
    if (read_u32(ctx, obj + TEXOBJ_SLOT2) != 0) {
        if ((read_u32(ctx, obj + TEXOBJ_FLAGS) & 4) == 0) guest_call(ctx, K_Nj_ReleaseTexture, obj + TEXOBJ_TEX2);
        write_u32(ctx, obj + TEXOBJ_SLOT2, 0);
    }
}

/* fade countdown (Nj_Cos_Thunk2) */
enum {
    FADE_START = 0x80,          /* start value (f32) */
    FADE_COUNT = 0x84,          /* frames left */
    FADE_VALUE = 0x6C,          /* current value (f32) */
    FADE_FRAMES = 0x78,         /* the countdown is spread over this many frames */
    FADE_CONST_ONE = 0x5760,    /* f32 1.0 (r2 offset below) */
    FADE_CONST_HALF = 0x576C,   /* f32 0.5 */
    FADE_CONST_TARGET = 0x5740, /* f32 25.0: the value the fade moves towards */
};
#define NJ_FADE_STATE G_NJ_FADE_STATE  /* set to 3 when the countdown ends */

/* PSO3_Nj_Cos_Thunk2(obj) (original: 0x80189E5C, 33 ins): a fade countdown. obj+0x84 is decremented;
 * when it is not > 0 it is set to 0 and the global r13-0x4E90 = 3. Else obj+0x6C (float) =
 * obj+0x80 + k1 * (cos(counter * 0x8000 / 0x78) + c0) * (c1 - obj+0x80) (fused), constants from r2. */
void port_Nj_Cos_Thunk2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    /* count one frame down; at zero the fade is over */
    const s32 n = (s32)rd(ctx, obj + FADE_COUNT) - 1;
    wr(ctx, obj + FADE_COUNT, (u32)n);
    if (n <= 0) {
        wr(ctx, obj + FADE_COUNT, 0);
        wr(ctx, NJ_FADE_STATE, 3);
        return;
    }
    /* value = start + 0.5 * (cos(angle) + 1) * (25 - start), angle sweeping a half turn */
    const s32 angle = port_div((s32)((u32)n << 15), FADE_FRAMES);
    guest_call(ctx, K_Nj_Cos, (u32)angle);
    f64 f1 = ctx->fpr[1];
    const f64 f0 = lfs(ctx, CONST_POOL_BELOW(FADE_CONST_ONE));
    const f64 f2 = lfs(ctx, CONST_POOL_BELOW(FADE_CONST_HALF));
    f1 = round_to_single(f0 + f1);
    const f64 f3 = lfs(ctx, obj + FADE_START);
    const f64 f0b = lfs(ctx, CONST_POOL_BELOW(FADE_CONST_TARGET));
    f1 = round_to_single(f2 * f1);
    const f64 f0c = round_to_single(f0b - f3);
    stfs(ctx, obj + FADE_VALUE, fmadds(ctx, f1, f0c, f3));
}

/* ===================================================================================== */
/* texture list / GX state wrappers                                                       */
/* ===================================================================================== */

#define NJ_TEXLIST_C G_NJ_TEXLIST_C

/* PSO3_Nj_SetTexListAndLoadTexNum2() (original: 0x801923B8, 14 ins): Nj_SetTexList(the list at
 * r13-0x4E48); Nj_LoadTexNum(0, 0, 0, 2). */
void port_Nj_SetTexListAndLoadTexNum2(CPUState* ctx) {
    guest_call(ctx, K_Nj_SetTexList, rd(ctx, NJ_TEXLIST_C));
    ctx->gpr[3] = guest_call(ctx, K_Nj_LoadTexNum, 0, 0, 0, 2);
}

#define RESET_STATE_FLAG 0x80u      /* argument bit that asks for the reset */

/* PSO3_Nj_ResetStateIfBit18(flags) (original: 0x801923F0, 18 ins): when flags & 0x80 the three Nj
 * state helpers are called with 0 and bit 0x80000 of the render-state flags (r13-0x3194) is cleared. */
void port_Nj_ResetStateIfBit18(CPUState* ctx) {
    if (!(ctx->gpr[3] & RESET_STATE_FLAG)) return;
    /* reset the three state helpers and clear the render-state bit */
    guest_call(ctx, K_Nj_State_AFAC, 0);
    guest_call(ctx, K_Nj_State_AF98, 0);
    ctx->gpr[3] = guest_call(ctx, K_Nj_State_AF90, 0);
    wr(ctx, NJ_STATE_FLAGS, rd(ctx, NJ_STATE_FLAGS) & NJ_STATE_CLEAR_BIT12);
}

/* a record that holds a texture (Nj_ReleaseTexture_Thunk8 / SetTextureInfoAndName) */
enum {
    TEXHOLDER_STORAGE = 0x10,   /* the texture record itself */
    TEXHOLDER_TEX     = 0x1C,   /* points at the record */
    TEXHOLDER_LOADED  = 0x20,   /* 1 once set up */
    TEXHOLDER_RESULT  = 0x24,   /* result of processing it, 0 = none */
    STK_TEXINFO       = 8,      /* sp + 8: the texture info built on the stack */
};

/* PSO3_Nj_ReleaseTexture_Thunk8(obj) (original: 0x80192C98, 11 ins): obj+0x24 = 0, then
 * Nj_ReleaseTexture(obj + TEXHOLDER_TEX). */
void port_Nj_ReleaseTexture_Thunk8(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    wr(ctx, obj + TEXHOLDER_RESULT, 0);
    ctx->gpr[3] = guest_call(ctx, K_Nj_ReleaseTexture, obj + TEXHOLDER_TEX);
}

/* PSO3_Nj_SetTextureInfoAndName(obj) (original: 0x80192CC4, 28 ins): obj+0x1C = obj+0x10, obj+0x20 = 1;
 * a texture info {4, 640, 480} built in frame+8 (Nj_SetTextureInfo(frame+8, 0, 4, 0x280, 0x1E0)) is
 * named with Nj_SetTextureName(obj+0x1C's pointer, frame+8, 0x901, 0x08800000); obj+0x24 = the result
 * of the unnamed 0x8038C3AC(obj + TEXHOLDER_TEX). */
void port_Nj_SetTextureInfoAndName(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    wr(ctx, obj + TEXHOLDER_TEX, obj + TEXHOLDER_STORAGE);
    wr(ctx, obj + TEXHOLDER_LOADED, 1);
    /* a 640x480 texture info, named and processed */
    guest_call(ctx, K_Nj_SetTextureInfo, sp + STK_TEXINFO, 0, 4, 0x280, 0x1E0);
    guest_call(ctx, K_Nj_SetTextureName, rd(ctx, obj + TEXHOLDER_TEX), sp + STK_TEXINFO, 0x901, 0x08800000u);
    const u32 r = guest_call(ctx, NJ_FN_TEX_LOAD_LIST, obj + TEXHOLDER_TEX);
    wr(ctx, obj + TEXHOLDER_RESULT, r);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x40);
}

enum { TEXLISTOBJ_LIST = 0x2C };    /* the object's texture list */

/* PSO3_Nj_SetTexListAndLoadTexNum(obj, n, k) (original: 0x801962EC, 18 ins): Nj_SetTexList(obj+0x2C);
 * Nj_LoadTexNum(0, n, n, k & 0xFF). */
void port_Nj_SetTexListAndLoadTexNum(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], n = ctx->gpr[4], k = ctx->gpr[5];
    guest_call(ctx, K_Nj_SetTexList, rd(ctx, obj + TEXLISTOBJ_LIST));
    ctx->gpr[3] = guest_call(ctx, K_Nj_LoadTexNum, 0, n, n, k & 0xFFu);
}

/* Object offsets handed to sample_angles by the three variants (zero block, the two motion words,
 * the point copy, the angles, the yaw) */
enum {
    ANGC_ZERO = 0xB0, ANGC_MOTION_A = 0x98, ANGC_MOTION_B = 0x9C, ANGC_POINT = 0xA4, ANGC_ANGLES = 0xB4, ANGC_YAW = 0xB0,
    ANGA_ZERO = 0xC8, ANGA_MOTION_A = 0xA8, ANGA_MOTION_B = 0xB0, ANGA_POINT = 0xBC, ANGA_ANGLES = 0xCC, ANGA_YAW = 0xC8,
    ANGB_ZERO = 0xB8, ANGB_MOTION_A = 0x98, ANGB_MOTION_B = 0xA0, ANGB_POINT = 0xAC, ANGB_ANGLES = 0xBC, ANGB_YAW = 0xB8,
};

/* PSO3_NjMotion_SampleAndComputeAnglesC(obj) (original: 0x8019AEBC, 57 ins): zeroes obj+0xB0..0xBC;
 * samples with (obj+0x98, obj+0x9C), the later point's step entry is *(r13-0x4D90) + 0xC; results
 * to obj+0xA4 (point), obj+0xB4 (angles) and obj+0xB0 (yaw int). Returns the "inside" flag. */
void port_NjMotion_SampleAndComputeAnglesC(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x40);
    sample_angles(ctx, obj, 0, ANGC_ZERO, ANGC_MOTION_A, ANGC_MOTION_B, ANGC_POINT, ANGC_ANGLES, ANGC_YAW);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_NjMotion_SampleAndComputeAnglesA(obj) (original: 0x8019B5F4, 61 ins): the same with the zero
 * block obj+0xC8..0xD4, motion (obj+0xA8, obj+0xB0), point to obj+0xBC, angles to obj+0xCC, yaw to
 * obj+0xC8; the step entry is the 0x14-byte table at 0x80411E60 indexed by obj+0xD8. */
void port_NjMotion_SampleAndComputeAnglesA(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x40);
    sample_angles(ctx, obj, 1, ANGA_ZERO, ANGA_MOTION_A, ANGA_MOTION_B, ANGA_POINT, ANGA_ANGLES, ANGA_YAW);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_NjMotion_SampleAndComputeAnglesB(obj) (original: 0x8019C028, 60 ins): zero block obj+0xB8..
 * 0xC4, motion (obj+0x98, obj+0xA0), point to obj+0xAC, angles to obj+0xBC, yaw to obj+0xB8; the step
 * entry is *(r13-0x4DA0) + obj+0xC8 * 0x14. */
void port_NjMotion_SampleAndComputeAnglesB(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x40);
    sample_angles(ctx, obj, 2, ANGB_ZERO, ANGB_MOTION_A, ANGB_MOTION_B, ANGB_POINT, ANGB_ANGLES, ANGB_YAW);
    port_frame_leave(ctx, 0x40);
}

#define SAMPLE_BIAS_ADDR G_SAMPLE_BIAS_ADDR        /* f64 2^52: the int -> float conversion bias */
#define F64_2POW52_HI    0x43300000u        /* high word of the 2^52 magic double */
enum {
    STK_MAGIC_HI = 0x30,        /* sp + 0x30 / 0x34: the magic double built from the frame count */
    STK_MAGIC_LO = 0x34,
    STK_SAMPLE_ANGLES = 0x24,   /* the three outputs of Nj_Motion_NodeTransform */
    STK_SAMPLE_SCALE  = 0x18,
    STK_SAMPLE_QUAT   = 0x08,
    MOTION_FRAMES = 4,          /* motion + 4: number of frames */
};
#define NJ_FN_MOTION_SETUP 0x80385FE0u
#define NJ_FN_MOTION_NODE_TRANSFORM 0x803861A8u

/* PSO3_NjMotion_SampleClamped(r3, r4, motion r5, out r6, f1 t) (original: 0x8019C5D0, 37 ins):
 * clamps t to the last frame (motion+4 - 1, as a single): if t > that, t = it and the result is 0
 * (clamped), else 1. Then 0x80385FE0(motion, f1 = t) and 0x803861A8(r4, out, frame+0x24, frame+0x18,
 * frame+8) (the three sampled vectors land in the frame). Returns 1 / 0. */
void port_NjMotion_SampleClamped(CPUState* ctx) {
    const u32 node = ctx->gpr[4], motion = ctx->gpr[5], out = ctx->gpr[6];
    const f64 bias = lfd(ctx, SAMPLE_BIAS_ADDR);
    const u32 sp = port_frame_enter(ctx, 0x50);
    u32 result = 1;
    /* last frame as a single, via the 2^52 trick */
    const u32 last = rd(ctx, motion + MOTION_FRAMES) - 1;
    wr(ctx, sp + STK_MAGIC_HI, F64_2POW52_HI);
    wr(ctx, sp + STK_MAGIC_LO, last);
    const f64 lastf = round_to_single(magic(F64_2POW52_HI, last) - bias);
    /* clamp the time in f1 to the last frame; the result tells whether it was clamped */
    if (ctx->fpr[1] > lastf) {                                      /* fcmpo f1, f0; ble skips */
        wr(ctx, sp + STK_MAGIC_LO, last);
        result = 0;
        wr(ctx, sp + STK_MAGIC_HI, F64_2POW52_HI);
        setf(ctx, 1, round_to_single(magic(F64_2POW52_HI, last) - bias));
    }
    /* sample the motion at f1 */
    guest_call(ctx, NJ_FN_MOTION_SETUP, motion);
    guest_call(ctx, NJ_FN_MOTION_NODE_TRANSFORM, node, out, sp + STK_SAMPLE_ANGLES, sp + STK_SAMPLE_SCALE, sp + STK_SAMPLE_QUAT);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x50);
}

/* the owner object and its table of 0x2C-byte entries (Nj_Vec3_Normalize_Thunk) */
enum {
    REFOBJ_OWNER = 0,           /* word 0: the owner */
    REFOBJ_INDEX = 4,           /* word 1: the entry index */
    OWNER_ENTRIES = 0xA4,       /* owner: the entry table */
    ENTRY_BYTES = 0x2C,
    ENTRY_LENGTH = 0x0C,        /* f32 */
    ENTRY_ORIGIN = 0x1C,        /* vec3 */
    STK_NORMAL = 8,             /* sp + 8: the normalised copy of the input vector */
};

/* PSO3_Nj_Vec3_Normalize_Thunk(r3 = {+0 table, +4 index}, out r4, in r5) (original: 0x801A3D08, 37
 * ins): copies the vector *r5 to frame+8, normalises it in place (Nj_Vec3_Normalize), then
 * out[i] = e[i] - n[i] * e.f at the entry e = (*(*r3 + 0xA4)) + (r3[1] * 0x2C): e+0x1C/0x20/0x24 are
 * the origin, e+0xC the length (each a fused fnmsubs). */
void port_Nj_Vec3_Normalize_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], out = ctx->gpr[4], vec = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* copy and normalise the input vector */
    const u32 w0 = rd(ctx, vec), w1 = rd(ctx, vec + VEC_Y), w2 = rd(ctx, vec + VEC_Z);
    wr(ctx, sp + STK_NORMAL, w0);
    wr(ctx, sp + STK_NORMAL + VEC_Y, w1);
    wr(ctx, sp + STK_NORMAL + VEC_Z, w2);
    guest_call(ctx, K_Nj_Vec3_Normalize, sp + STK_NORMAL);
    /* the entry for the index; out = origin - normal * length */
    const u32 off = rd(ctx, obj + REFOBJ_INDEX) * ENTRY_BYTES;
    u32 e = rd(ctx, rd(ctx, obj) + OWNER_ENTRIES);
    e += off;
    const f64 len = lfs(ctx, e + ENTRY_LENGTH);
    stfs(ctx, out, fnmsubs(ctx, lfs(ctx, sp + STK_NORMAL), len, lfs(ctx, e + ENTRY_ORIGIN)));
    stfs(ctx, out + VEC_Y, fnmsubs(ctx, lfs(ctx, sp + STK_NORMAL + VEC_Y), len, lfs(ctx, e + ENTRY_ORIGIN + VEC_Y)));
    stfs(ctx, out + VEC_Z, fnmsubs(ctx, lfs(ctx, sp + STK_NORMAL + VEC_Z), len, lfs(ctx, e + ENTRY_ORIGIN + VEC_Z)));
    ctx->gpr[3] = e;
    port_frame_leave(ctx, 0x20);
}

/* ===================================================================================== */
/* Nj helpers                                                                             */
/* ===================================================================================== */

enum {
    ROTSC_FLAGS = 0xE4,         /* bit 8: apply the object's own rotation and scale */
    ROTSC_ANGLES = 0x114,
    ROTSC_SCALE = 0x120,
};
#define NJ_ROTSC_COUNTER SMALL_DATA_BELOW(0x4D14)   /* draw counter: only the first one applies */
#define NJ_ROTSC_OBJECT  SMALL_DATA_BELOW(0x4D18)

/* PSO3_Nj_RotateAndScaleXYZ(obj) (original: 0x801A8678, 21 ins): when obj+0xE4 has bit 8 and the
 * counter at r13-0x4D14 is exactly 1: Nj_RotateXYZ(obj + ROTSC_ANGLES, 1) then Nj_ScaleV(obj + ROTSC_SCALE). */
void port_Nj_RotateAndScaleXYZ(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    if ((rd(ctx, obj + ROTSC_FLAGS) & 8u) && (s32)rd(ctx, NJ_ROTSC_COUNTER) == 1) {
        guest_call(ctx, K_Nj_RotateXYZ, obj + ROTSC_ANGLES, 1);
        ctx->gpr[3] = guest_call(ctx, K_Nj_ScaleV, obj + ROTSC_SCALE);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_RotateAndScaleXYZ_Thunk(r3) (original: 0x801A86CC, 13 ins): RotateAndScaleXYZ(the object at
 * r13-0x4D18, r3); then the counter r13-0x4D14 += 1. */
void port_Nj_RotateAndScaleXYZ_Thunk(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    guest_call(ctx, PSO3_Nj_RotateAndScaleXYZ, rd(ctx, NJ_ROTSC_OBJECT), arg);
    const u32 n = rd(ctx, NJ_ROTSC_COUNTER);
    wr(ctx, NJ_ROTSC_COUNTER, n + 1);
}

#define NJ_VIEWXF_COUNTER G_NJ_VIEWXF_COUNTER   /* call counter, selects the case */
#define NJ_VIEWXF_CURSOR  SMALL_DATA_BELOW(0x485C)   /* output cursor, advances by one vec3 per case */
#define VIEWXF_LAST_CASE  0xE

/* PSO3_Nj_TransformPointAndVectorToView() (original: 0x801F716C, 42 ins): a switch on the call
 * counter at r13-0x4860 (0..14, jump table at 0x8046EDE4: {2,3} = case A, {6,11,14} = case B, the
 * rest nothing) then the counter += 1. Case A: push a matrix, load the view matrix of the local
 * player (0x8001E898), the cursor C = r13-0x485C advances by 0xC, CalcPoint(0, 0x804D66E0, old C) and
 * again CalcVector(0, C', C'), pop. Case B: C advances by 0xC and Camera_WorldToView(0x804D66E0, old
 * C). A table entry that is none of the three known targets runs the original. */
void port_Nj_TransformPointAndVectorToView(CPUState* ctx) {
    static const u32 K_CaseA = 0x801F719Cu, K_CaseB = 0x801F71E0u, K_Done = 0x801F71F8u;
    static const u32 K_Table = 0x8046EDE4u, K_Pool = 0x804D66E0u;
    const u32 idx = rd(ctx, NJ_VIEWXF_COUNTER);
    port_frame_enter(ctx, 0x10);
    /* the jump table of the original decides the case; the counter then advances */
    if (idx <= VIEWXF_LAST_CASE) {
        const u32 target = rd(ctx, K_Table + idx * 4);
        if (target == K_CaseA) {
            guest_call(ctx, K_Nj_PushMatrix);
            guest_call(ctx, PSO3_Camera_GetViewMatrixForLocalPlayer_8001E898);                          /* Camera_GetViewMatrixForLocalPlayer */
            const u32 c = rd(ctx, NJ_VIEWXF_CURSOR);
            wr(ctx, NJ_VIEWXF_CURSOR, c + VEC3_BYTES);
            guest_call(ctx, K_Nj_CalcPoint, 0, K_Pool, c);
            const u32 c2 = rd(ctx, NJ_VIEWXF_CURSOR);
            wr(ctx, NJ_VIEWXF_CURSOR, c2 + VEC3_BYTES);
            guest_call(ctx, K_Nj_CalcVector, 0, c2, c2);
            guest_call(ctx, K_Nj_PopMatrix);
        } else if (target == K_CaseB) {
            const u32 c = rd(ctx, NJ_VIEWXF_CURSOR);
            wr(ctx, NJ_VIEWXF_CURSOR, c + VEC3_BYTES);
            guest_call(ctx, PSO3_Camera_WorldToView, K_Pool, c);               /* Camera_WorldToView */
        } else if (target != K_Done) {
            port_branch("Nj: view-transform jump table entry unknown, original ran");
            port_frame_leave(ctx, 0x10);
            guest_call_original(ctx, PSO3_Nj_TransformPointAndVectorToView);
            return;
        }
    }
    wr(ctx, NJ_VIEWXF_COUNTER, rd(ctx, NJ_VIEWXF_COUNTER) + 1);
    port_frame_leave(ctx, 0x10);
}

#define NJ_MATRIX_CURSOR SMALL_DATA_BELOW(0x4798)   /* the next matrix of the array being applied */

/* PSO3_Nj_MultiMatrixWithPushPop_Thunk(r3 node, r4 matrix pointer) (original: 0x801FAFD0, 9 ins):
 * the matrix cursor r13-0x4798 = r4, then MultiMatrixWithPushPop(r3). */
void port_Nj_MultiMatrixWithPushPop_Thunk(CPUState* ctx) {
    wr(ctx, NJ_MATRIX_CURSOR, ctx->gpr[4]);
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_MultiMatrixWithPushPop, ctx->gpr[3]);
}

/* PSO3_Nj_MultiMatrixWithPushPop(node) (original: 0x801FB0CC, 29 ins, loops 1): walks a node tree
 * (siblings +0x30, children +0x2C, flags +0): for each node push a matrix, multiply the current by the
 * matrix at the cursor r13-0x4798 (the cursor advances by 0x30), draw the model with the unnamed
 * 0x80393AA4(node+4) unless flag 8, pop, recurse into the children unless flag 0x10. Host effect:
 * draws. Terminates only if the sibling chain does. */
void port_Nj_MultiMatrixWithPushPop(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    do {
        /* apply the next matrix of the array to this node and draw its model */
        guest_call(ctx, K_Nj_PushMatrix);
        const u32 cursor = rd(ctx, NJ_MATRIX_CURSOR);
        wr(ctx, NJ_MATRIX_CURSOR, cursor + MATRIX_BYTES);
        guest_call(ctx, K_Nj_MultiMatrix, 0, cursor);
        const u32 flags = rd(ctx, node);
        if (!(flags & NJNODE_NO_MODEL)) guest_call(ctx, K_Nj_DrawModel_A, rd(ctx, node + NJNODE_MODEL));
        guest_call(ctx, K_Nj_PopMatrix);
        /* then the children, then the next sibling */
        if (!(flags & NJNODE_NO_CHILD)) guest_call(ctx, PSO3_Nj_MultiMatrixWithPushPop, rd(ctx, node + NJNODE_CHILD));
        node = rd(ctx, node + NJNODE_SIBLING);
    } while (node != 0);
    port_frame_leave(ctx, 0x10);
}

#define NJ_COMPOSE_FIRST  SMALL_DATA_BELOW(0x47A0)   /* first node index whose matrix is recorded */
#define NJ_COMPOSE_LAST   SMALL_DATA_BELOW(0x479C)   /* last such index */
#define NJ_COMPOSE_VEC    SMALL_DATA_BELOW(0x4794)   /* vec3 moved at the first index */
enum {
    COMPOSE_ZERO     = 0x46A0,  /* r2 below: f32 0.0 */
    COMPOSE_NUDGE_Y  = 0x466C,  /* f32 -4.0 */
    COMPOSE_NUDGE_Z  = 0x4680,  /* f32 20.0 */
    STK_MATRIX = 8,             /* sp + 8: the saved current matrix */
};

/* PSO3_Nj_ComposeAndMultiplyMatrix(node r3, index r4) (original: 0x801FB140, 84 ins, loops 1): walks a
 * node tree like the one above with a running index. For each node: push a matrix, apply the node
 * transform (unnamed 0x8038611C); when the index equals r13-0x47A0 the vector at r13-0x4794 is
 * zeroed, transformed by the current matrix, nudged (+ r2-0x466C on y, + r2-0x4680 on z), the
 * current matrix is saved to the frame and re-composed as translate(-v) * saved, then stored back;
 * for an index within [r13-0x47A0, r13-0x479C] the current matrix is copied to the cursor r13-0x4798
 * (advanced by 0x30). The index increments per node and is threaded through the children (unless flag
 * 0x10). Returns the index. */
void port_Nj_ComposeAndMultiplyMatrix(CPUState* ctx) {
    u32 node = ctx->gpr[3];
    s32 idx = (s32)ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x50);
    do {
        /* this node: own matrix plus the node transform */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Func8038611C, node);
        const s32 start = (s32)rd(ctx, NJ_COMPOSE_FIRST);
        const u32 flags = rd(ctx, node);
        /* the start node: zero the vector, move it by the current matrix, nudge it, and rebuild the matrix as translate(-v) * saved */
        if (idx == start) {
            const f64 f0 = lfs(ctx, CONST_POOL_BELOW(COMPOSE_ZERO));
            u32 v = rd(ctx, NJ_COMPOSE_VEC);
            stfs(ctx, v, f0);
            v = rd(ctx, NJ_COMPOSE_VEC);
            stfs(ctx, v + VEC_Y, f0);
            v = rd(ctx, NJ_COMPOSE_VEC);
            stfs(ctx, v + VEC_Z, f0);
            v = rd(ctx, NJ_COMPOSE_VEC);
            guest_call(ctx, K_Nj_CalcPoint, 0, v, v);
            v = rd(ctx, NJ_COMPOSE_VEC);
            f64 f1 = lfs(ctx, CONST_POOL_BELOW(COMPOSE_NUDGE_Y));
            f64 f2 = lfs(ctx, v + VEC_Y);
            f64 f0b = lfs(ctx, CONST_POOL_BELOW(COMPOSE_NUDGE_Z));
            f1 = round_to_single(f2 + f1);
            stfs(ctx, v + VEC_Y, f1);
            v = rd(ctx, NJ_COMPOSE_VEC);
            f1 = lfs(ctx, v + VEC_Z);
            f0b = round_to_single(f1 + f0b);
            stfs(ctx, v + VEC_Z, f0b);
            guest_call(ctx, K_Nj_GetMatrix, sp + STK_MATRIX);
            guest_call(ctx, K_Nj_PushMatrixFrom, G_NJ_ENVMAP_MATRIX);
            v = rd(ctx, NJ_COMPOSE_VEC);
            const f64 x = lfs(ctx, v), y = lfs(ctx, v + VEC_Y), z = lfs(ctx, v + VEC_Z);
            setf(ctx, 1, x);
            setf(ctx, 2, y);
            setf(ctx, 3, z);
            ctx->fpr[1] = -x;                                      /* fneg: ps0 only */
            ctx->fpr[2] = -y;
            ctx->fpr[3] = -z;
            guest_call(ctx, K_Nj_TranslateM, 0);
            guest_call(ctx, K_Nj_MultiMatrix, 0, sp + STK_MATRIX);
            guest_call(ctx, K_Nj_GetMatrix, sp + STK_MATRIX);
            guest_call(ctx, K_Nj_PopMatrix);
            guest_call(ctx, K_Nj_SetMatrix, 0, sp + STK_MATRIX);
        }
        /* nodes inside the range record their matrix at the cursor */
        if (idx >= (s32)rd(ctx, NJ_COMPOSE_FIRST) && idx <= (s32)rd(ctx, NJ_COMPOSE_LAST)) {
            const u32 cursor = rd(ctx, NJ_MATRIX_CURSOR);
            wr(ctx, NJ_MATRIX_CURSOR, cursor + MATRIX_BYTES);
            guest_call(ctx, K_Nj_GetMatrix, cursor);
        }
        /* the index counts through the children as well */
        idx += 1;
        if (!(flags & NJNODE_NO_CHILD)) {
            idx = (s32)guest_call(ctx, PSO3_Nj_ComposeAndMultiplyMatrix, rd(ctx, node + NJNODE_CHILD), (u32)idx);
        }
        guest_call(ctx, K_Nj_PopMatrix);
        node = rd(ctx, node + NJNODE_SIBLING);
    } while (node != 0);
    ctx->gpr[3] = (u32)idx;
    port_frame_leave(ctx, 0x50);
}

      /* unnamed model draw (material list) */

/* the attribute / material setup both fade draws share between NjStateSave_Ctor and _Dtor */

/* constants of the two fade draws */
enum {
    FADE_ATTR_SET   = 0x8820,       /* bits set in the render attribute word */
    FADE_ATTR_BLEND = 0x20,         /* the only bit set when there is no second tree */
    FADE_CONST_MASK = 0xFF00,       /* SetConstantAttr mask / bits 0x800 */
    STK_FADE_MATERIAL = 8,          /* sp + 8: the constant material {alpha, 0, 0, 0} */
    STK_FADE_CENTER = 0x18,         /* sp + 0x18: the model centre in view space (z at +VEC_Z) */
    STK_FADE_STATE  = 0x24,         /* sp + 0x24: the saved Nj state (NjStateSave) */
};
#define FADE_ATTR_CLEAR 0xFFFFFDEFu  /* mask applied when a second tree is drawn (clears 0x210) */
#define FADE_NEAR_LIMIT_ADDR G_FADE_NEAR_LIMIT_ADDR    /* f64 0.0001: a radius must exceed this */
enum {
    TREEFADE_ZERO   = 0x48B0,       /* r2 below: f32 0.0 */
    TREEFADE_K_R    = 0x48AC,       /* f32 10.0: -(k * radius) + limit must be above z */
    TREEFADE_MIN_RATIO = 0x48A8,    /* f32 0.9: lower end of length / radius */
    TREEFADE_RATIO_OFS = 0x48A0,    /* f32 1.0: subtracted from the ratio */
    TREEFADE_ALPHA_K   = 0x48A4,    /* f32 5.0: alpha = k * (ratio - 1) */
};

/* PSO3_Nj_DrawTreeFade(r3, node r4, tree2 r5, tree3 r6, f1 limit) (original: 0x801DD31C, 140 ins,
 * loops 1): walks a node tree (siblings +0x30, children +0x2C; node: pos +8, rot +0x14, scale +0x20,
 * model +4) with two parallel trees (r5 / r6, advanced in lock-step when non-null). Per node: push a
 * matrix, translate / rotate / scale; the model's centre (model+0x14) is transformed to a point in
 * frame+0x18; when the model has a radius (model+0x20 = R) and the point's z is < R and -(k*R) +
 * limit > z (fused), and its length is < R and R > 0.0001...: fade = k2 * (max(length / R, c) - c3)
 * is the constant alpha: NjStateSave_Ctor(frame+0x24), the attribute word (r13-0x3194) gets 0x8820
 * and loses 0x210 (when tree3 given) or gets 0x20, the constant material {alpha, 0, 0, 0}
 * (Nj_SetConstantMaterial), the tree3 model (unnamed 0x80393AA4) and tree2 model (Nj_DrawModel) drawn,
 * NjStateSave_Dtor(frame+0x24, -1); otherwise the model is drawn plain (Nj_DrawModel) when the
 * radius test passed but the fade one did not. Children are recursed with the same limit. Host
 * effect: draws. */
void port_Nj_DrawTreeFade(CPUState* ctx) {
    const u32 arg0 = ctx->gpr[3];
    u32 node = ctx->gpr[4], tree2 = ctx->gpr[5], tree3 = ctx->gpr[6];
    const f64 limit = ctx->fpr[1];                                  /* f29 */
    const f64 zero = lfs(ctx, CONST_POOL_BELOW(TREEFADE_ZERO));                         /* f31 */
    const u32 sp = port_frame_enter(ctx, 0x90);
    while (node != 0) {
        /* this node: own matrix from its translate / rotate / scale */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, node + NJNODE_POS);
        guest_call(ctx, K_Nj_RotateXYZ, node + NJNODE_ANGLES, 0);
        guest_call(ctx, K_Nj_ScaleV, node + NJNODE_SCALE);
        /* the model centre in view space (zero when there is no model) */
        stfs(ctx, sp + STK_FADE_CENTER + VEC_Z, zero);
        stfs(ctx, sp + STK_FADE_CENTER + VEC_Y, zero);
        stfs(ctx, sp + STK_FADE_CENTER, zero);
        u32 model = rd(ctx, node + NJNODE_MODEL);
        if (model != 0) guest_call(ctx, K_Nj_CalcPoint, 0, model + NJMODEL_CENTER, sp + STK_FADE_CENTER);
        model = rd(ctx, node + NJNODE_MODEL);
        bool plain_draw = false;                                    /* L_4b4: Nj_DrawModel(model) */
        /* fade only models whose sphere reaches into the limit range; others draw plainly or not at all */
        if (model != 0) {
            const f64 z = lfs(ctx, sp + STK_FADE_CENTER + VEC_Z);
            const f64 radius = lfs(ctx, model + NJMODEL_RADIUS);
            if (z < radius) {                                       /* bge skips on !(f2 < f1) */
                const f64 f0 = fnmadds(ctx, lfs(ctx, CONST_POOL_BELOW(TREEFADE_K_R)), radius, limit);
                if (f0 < z) {
                    guest_call(ctx, K_Nj_Vec3_Length, sp + STK_FADE_CENTER);
                    const f64 len = ctx->fpr[1];
                    model = rd(ctx, node + NJNODE_MODEL);
                    const f64 r2 = lfs(ctx, model + NJMODEL_RADIUS);
                    if (!(len < r2)) {
                        plain_draw = true;
                    } else if (!(r2 > lfd(ctx, FADE_NEAR_LIMIT_ADDR))) {
                        plain_draw = true;
                    } else {
                        f64 ratio = round_to_single(len / r2);
                        const f64 floor_v = lfs(ctx, CONST_POOL_BELOW(TREEFADE_MIN_RATIO));
                        if (ratio < floor_v) ratio = floor_v;
                        const f64 f0b = lfs(ctx, CONST_POOL_BELOW(TREEFADE_RATIO_OFS));
                        const f64 f1b = lfs(ctx, CONST_POOL_BELOW(TREEFADE_ALPHA_K));
                        const f64 alpha = round_to_single(f1b * round_to_single(ratio - f0b));
                        /* alpha grows with the distance to the centre; save the state and draw with it */
                        guest_call(ctx, K_NjStateSave_Ctor, sp + STK_FADE_STATE);
                        if (tree3 != 0) {
                            u32 r5 = rd(ctx, NJ_STATE_FLAGS);
                            r5 |= FADE_ATTR_SET;
                            wr(ctx, NJ_STATE_FLAGS, r5);
                            wr(ctx, NJ_STATE_FLAGS, r5 & FADE_ATTR_CLEAR);
                            guest_call(ctx, K_Nj_SetConstantAttr, FADE_CONST_MASK, NJ_CONST_ATTR_BITS);
                        } else {
                            wr(ctx, NJ_STATE_FLAGS, rd(ctx, NJ_STATE_FLAGS) | FADE_ATTR_BLEND);
                        }
                        const f64 z0 = lfs(ctx, CONST_POOL_BELOW(TREEFADE_ZERO));
                        stfs(ctx, sp + STK_FADE_MATERIAL, alpha);
                        stfs(ctx, sp + STK_FADE_MATERIAL + 4, z0);
                        stfs(ctx, sp + STK_FADE_MATERIAL + 8, z0);
                        stfs(ctx, sp + STK_FADE_MATERIAL + 0xC, z0);
                        guest_call(ctx, K_Nj_SetConstantMaterial, sp + STK_FADE_MATERIAL);
                        if (tree3 != 0) guest_call(ctx, K_Nj_DrawModel_A, rd(ctx, tree3 + NJNODE_MODEL));
                        if (tree2 != 0) guest_call(ctx, K_Nj_DrawModel, rd(ctx, tree2 + NJNODE_MODEL));
                        guest_call(ctx, K_NjStateSave_Dtor, sp + STK_FADE_STATE, 0xFFFFFFFFu);
                    }
                }
            }
        }
        if (plain_draw) guest_call(ctx, K_Nj_DrawModel, model);
        /* children with the same limit, the parallel trees stepping down alongside */
        const u32 child = rd(ctx, node + NJNODE_CHILD);
        if (child != 0) {
            const u32 c3 = tree3 != 0 ? rd(ctx, tree3 + NJNODE_CHILD) : 0;
            const u32 c2 = tree2 != 0 ? rd(ctx, tree2 + NJNODE_CHILD) : 0;
            ctx->fpr[1] = limit;                                    /* fmr f1, f29 */
            guest_call(ctx, PSO3_Nj_DrawTreeFade, arg0, child, c2, c3);
        }
        guest_call(ctx, K_Nj_PopMatrix);
        node = rd(ctx, node + NJNODE_SIBLING);
        if (tree2 != 0) tree2 = rd(ctx, tree2 + NJNODE_SIBLING);
        if (tree3 != 0) tree3 = rd(ctx, tree3 + NJNODE_SIBLING);
    }
    port_frame_leave(ctx, 0x90);
}

enum {
    MODELFADE_ZERO   = 0x2AC8,      /* r2 below: f32 0.0 */
    MODELFADE_K_R    = 0x2AC4,      /* f32 10.0 */
    MODELFADE_MIN_RATIO = 0x2AC0,   /* f32 0.9 */
    MODELFADE_RATIO_OFS = 0x2AB8,   /* f32 1.0 */
    MODELFADE_ALPHA_K   = 0x2ABC,   /* f32 5.0 */
    MODELFADE_F_CULL_BACK = 1,      /* flags: cull back faces during the fade draw */
    MODELFADE_F_SKIP_DRAW = 2,      /* flags: skip the fade draw's own model draws */
    MODELFADE_EXTRA_CMD = 0x2500,   /* argument of the env-map command used without a second tree */
};
#define MODELFADE_NEAR_LIMIT_ADDR G_MODELFADE_NEAR_LIMIT_ADDR   /* f64 0.0001 */
#define NJ_FN_ENVMAP_CMD_A 0x80392B74u

/* PSO3_Nj_DrawModelAtTransform(r3, node r4, tree2 r5, flags r6, tree3 r7, f1 scale, f2 limit)
 * (original: 0x80316D9C, 153 ins, loops 1): DrawTreeFade's relative with a scale and flags: flag 1 =
 * cull back faces while the fade draw runs, flag 2 = skip the fade draw's own model draws. Per node:
 * R = model radius * f1 (0 without a model); centre transformed to frame+0x18; when z < R and
 * -(k*R) + limit < z: len = Nj_Vec3_Length; len < R and R > c: alpha = k2 * (max(len / R, c1) - c2);
 * NjStateSave_Ctor(frame+0x24); with tree3 the attribute word gets 0x8820 and loses 0x210, else it gets
 * 0x20 and Nj_SetConstantAttr(0xFF00, 0x800) + the unnamed 0x80392B74(0x2500); the constant material
 * {alpha, 0, 0, 0}; unless flag 2: CullBackOn (flag 1), SetConstantMaterial, tree3 model (0x80393AA4),
 * tree2 model (Nj_DrawModel), CullOff (flag 1); NjStateSave_Dtor(frame+0x24, -1). Else the model is
 * drawn plain. Children recurse with the same scale / limit / flags. Host effect: draws. */
void port_Nj_DrawModelAtTransform(CPUState* ctx) {
    const u32 arg0 = ctx->gpr[3];
    u32 node = ctx->gpr[4], tree2 = ctx->gpr[5];
    const u32 flags = ctx->gpr[6];
    u32 tree3 = ctx->gpr[7];
    const f64 scale = ctx->fpr[1], limit = ctx->fpr[2];            /* f28, f29 */
    const u32 skip_draw = flags & MODELFADE_F_SKIP_DRAW, cull_back = flags & MODELFADE_F_CULL_BACK;              /* r31, r30 */
    const f64 zero = lfs(ctx, CONST_POOL_BELOW(MODELFADE_ZERO));                        /* f31 */
    const u32 sp = port_frame_enter(ctx, 0xB0);
    while (node != 0) {
        /* this node: own matrix from its translate / rotate / scale */
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, node + NJNODE_POS);
        guest_call(ctx, K_Nj_RotateXYZ, node + NJNODE_ANGLES, 0);
        guest_call(ctx, K_Nj_ScaleV, node + NJNODE_SCALE);
        /* the scaled radius of the model (0 without one) */
        u32 model = rd(ctx, node + NJNODE_MODEL);
        f64 radius;
        if (model == 0) radius = lfs(ctx, CONST_POOL_BELOW(MODELFADE_ZERO));
        else radius = round_to_single(lfs(ctx, model + NJMODEL_RADIUS) * scale);
        /* the model centre in view space */
        stfs(ctx, sp + STK_FADE_CENTER + VEC_Z, zero);
        stfs(ctx, sp + STK_FADE_CENTER + VEC_Y, zero);
        stfs(ctx, sp + STK_FADE_CENTER, zero);
        model = rd(ctx, node + NJNODE_MODEL);
        if (model != 0) guest_call(ctx, K_Nj_CalcPoint, 0, model + NJMODEL_CENTER, sp + STK_FADE_CENTER);
        bool plain_draw = false;
        if (rd(ctx, node + NJNODE_MODEL) != 0) {
            const f64 z = lfs(ctx, sp + STK_FADE_CENTER + VEC_Z);
            if (z < radius) {
                const f64 g = fnmadds(ctx, lfs(ctx, CONST_POOL_BELOW(MODELFADE_K_R)), radius, limit);
                if (g < z) {
                    guest_call(ctx, K_Nj_Vec3_Length, sp + STK_FADE_CENTER);
                    const f64 len = ctx->fpr[1];
                    if (!(len < radius)) {
                        plain_draw = true;
                    } else if (!(radius > lfd(ctx, MODELFADE_NEAR_LIMIT_ADDR))) {
                        plain_draw = true;
                    } else {
                        f64 ratio = round_to_single(len / radius);
                        const f64 floor_v = lfs(ctx, CONST_POOL_BELOW(MODELFADE_MIN_RATIO));
                        if (ratio < floor_v) ratio = floor_v;
                        const f64 f0 = lfs(ctx, CONST_POOL_BELOW(MODELFADE_RATIO_OFS));
                        const f64 f1 = lfs(ctx, CONST_POOL_BELOW(MODELFADE_ALPHA_K));
                        const f64 alpha = round_to_single(f1 * round_to_single(ratio - f0));
                        /* alpha grows with the distance to the centre; save the state and draw with it */
                        guest_call(ctx, K_NjStateSave_Ctor, sp + STK_FADE_STATE);
                        if (tree3 != 0) {
                            u32 r3 = rd(ctx, NJ_STATE_FLAGS);
                            r3 |= FADE_ATTR_SET;
                            wr(ctx, NJ_STATE_FLAGS, r3);
                            wr(ctx, NJ_STATE_FLAGS, r3 & FADE_ATTR_CLEAR);
                        } else {
                            u32 r0 = rd(ctx, NJ_STATE_FLAGS);
                            r0 |= FADE_ATTR_BLEND;
                            wr(ctx, NJ_STATE_FLAGS, r0);
                            guest_call(ctx, K_Nj_SetConstantAttr, FADE_CONST_MASK, NJ_CONST_ATTR_BITS);
                            guest_call(ctx, NJ_FN_ENVMAP_CMD_A, MODELFADE_EXTRA_CMD);
                        }
                        const f64 z0 = lfs(ctx, CONST_POOL_BELOW(MODELFADE_ZERO));
                        stfs(ctx, sp + STK_FADE_MATERIAL, alpha);
                        stfs(ctx, sp + STK_FADE_MATERIAL + 4, z0);
                        stfs(ctx, sp + STK_FADE_MATERIAL + 8, z0);
                        stfs(ctx, sp + STK_FADE_MATERIAL + 0xC, z0);
                        if (skip_draw == 0) {
                            if (cull_back != 0) guest_call(ctx, K_Render_CullBackOn);
                            guest_call(ctx, K_Nj_SetConstantMaterial, sp + STK_FADE_MATERIAL);
                            if (tree3 != 0) guest_call(ctx, K_Nj_DrawModel_A, rd(ctx, tree3 + NJNODE_MODEL));
                            if (tree2 != 0) guest_call(ctx, K_Nj_DrawModel, rd(ctx, tree2 + NJNODE_MODEL));
                            if (cull_back != 0) guest_call(ctx, K_Render_CullOff);
                        }
                        guest_call(ctx, K_NjStateSave_Dtor, sp + STK_FADE_STATE, 0xFFFFFFFFu);
                    }
                }
            }
        }
        if (plain_draw) guest_call(ctx, K_Nj_DrawModel, rd(ctx, node + NJNODE_MODEL));
        /* children with the same scale, limit and flags, the parallel trees stepping down alongside */
        const u32 child = rd(ctx, node + NJNODE_CHILD);
        if (child != 0) {
            const u32 c2 = tree2 != 0 ? rd(ctx, tree2 + NJNODE_CHILD) : 0;
            const u32 c3 = tree3 != 0 ? rd(ctx, tree3 + NJNODE_CHILD) : 0;
            ctx->fpr[1] = scale;                                    /* fmr f1, f28 */
            ctx->fpr[2] = limit;                                    /* fmr f2, f29 */
            guest_call(ctx, PSO3_Nj_DrawModelAtTransform, arg0, child, c2, flags, c3);
        }
        guest_call(ctx, K_Nj_PopMatrix);
        node = rd(ctx, node + NJNODE_SIBLING);
        if (tree2 != 0) tree2 = rd(ctx, tree2 + NJNODE_SIBLING);
        if (tree3 != 0) tree3 = rd(ctx, tree3 + NJNODE_SIBLING);
    }
    port_frame_leave(ctx, 0xB0);
}

#define NJ_FN_2D_END 0x803914B0u    /* an empty function */
#define NJ_FN_2D_LOAD_TEXTURE 0x803914B4u

/* PSO3_Nj_Process() (original: 0x801E12A4, 8 ins): a call to the empty (blr) function 0x803914B0. */
void port_Nj_Process(CPUState* ctx) {
    guest_call(ctx, NJ_FN_2D_END);
}

/* PSO3_Nj_Begin2DWithIdentityMtx(blend r3) (original: 0x801E12C4, 28 ins): 0x803914B4() (loads the
 * 2D texture object), Nj_LoadTexNum(0,0,0,0), an identity matrix in frame+8 loaded with
 * GXLoadPosMtxImm(m, 0), GXSetCurrentMtx(0), then Nj_Begin2DBlend (blend != 0) or Nj_Begin2DOpaque.
 * Host effect: GX state. */
void port_Nj_Begin2DWithIdentityMtx(CPUState* ctx) {
    const u32 blend = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* load the 2D texture, then an identity position matrix, then the blended or opaque 2D set-up */
    guest_call(ctx, NJ_FN_2D_LOAD_TEXTURE);
    guest_call(ctx, K_Nj_LoadTexNum, 0, 0, 0, 0);
    guest_call(ctx, K_MTXIdentity, sp + STK_MATRIX);
    guest_call(ctx, K_GXLoadPosMtxImm, sp + STK_MATRIX, 0);
    guest_call(ctx, K_GXSetCurrentMtx, 0);
    if ((s32)blend != 0) ctx->gpr[3] = guest_call(ctx, PSO3_Nj_Begin2DBlend_8039148C);   /* Nj_Begin2DBlend */
    else ctx->gpr[3] = guest_call(ctx, PSO3_Nj_Begin2DOpaque_80391468);                   /* Nj_Begin2DOpaque */
    port_frame_leave(ctx, 0x40);
}

/* the particle updated by Nj_RandUnitVector (+0 is its position vec3) */
enum {
    PMOT_VEL      = 0x0C,   /* velocity vec3 */
    PMOT_PROBE    = 0x18,   /* result vec3 of the objects' virtual call */
    PMOT_RESULT_B = 0x24,
    PMOT_RESULT_A = 0x28,
    PMOT_SWIRL_A  = 0x2C,
    PMOT_SWIRL_B  = 0x30,
    PMOT_MODE     = 0x34,
    STK_PUSHVEC   = 8,      /* sp + 8: vec3 returned by the virtual call */
    OBJ_VCALL_SLOT = 0x10,  /* vtable offset of the called method */
    PMOT_RAND_SCALE = 0x4864,   /* r2 below: f32 3.05e-5 = 1/32768 */
    PMOT_HALF       = 0x4858,   /* f32 0.5 */
    PMOT_TWO        = 0x4854,   /* f32 2.0 */
    PMOT_MAX_RADIUS = 0x484C,   /* f32 80.0 */
};
#define PMOT_KICK_CHANCE   SMALL_DATA_BELOW(0x70CC)   /* f32 0.05 */
#define PMOT_KICK_STRENGTH SMALL_DATA_BELOW(0x70C8)   /* f32 0.3 */
#define PMOT_PUSH_SCALE    SMALL_DATA_BELOW(0x70C4)   /* f32 0.5 */
#define PMOT_DOUBLE_FLAG   G_PMOT_DOUBLE_FLAG   /* when set the push is doubled */
#define PMOT_SWIRL_MODE1_A SMALL_DATA_BELOW(0x70BC)   /* f32 0.86 */
#define PMOT_SWIRL_MODE1_B SMALL_DATA_BELOW(0x70B4)   /* f32 0.017 */
#define PMOT_SWIRL_A_ADD   SMALL_DATA_BELOW(0x70C0)   /* f32 0.83 */
#define PMOT_SWIRL_B_ADD   SMALL_DATA_BELOW(0x70B8)   /* f32 0.04 */

/* PSO3_Nj_RandUnitVector(p r3, objs r4, count r5) (original: 0x801E13DC, 173 ins, loops 1, indirect
 * calls 1): a particle's motion update. p: +0 pos, +0xC velocity, +0x18 / +0x24 / +0x28 results,
 * +0x2C/+0x30 two floats, +0x34 mode. (1) when rand * k < r13-0x70CC the velocity gets a random
 * kick on each axis ((k2 * rand - c) * r13-0x70C8, fused); (2) for each of the `count` objects its
 * virtual method (vtable slot +0x10) is called (obj, p + 0x18, frame+8) and its vector scaled by
 * (r13-0x70C4, times r2-0x4854 when the flag r13-0x48F8 is set) is added to the velocity (fused); (3) a
 * mode-dependent swirl term (mode 1 uses r13-0x70BC / 0x70B4, else 0x70C0 / 0x70B8): v' = v * a -
 * pos * b per axis; (4) pos += v; the length of pos, when > r2-0x484C, scales pos by c / length;
 * (5) DistAndAngle(p, p+0x28, p+0x24). Host effect: rand(). The loop runs count (signed) times. */
void port_Nj_RandUnitVector(CPUState* ctx) {
    const u32 p = ctx->gpr[3], objs = ctx->gpr[4];
    const s32 count = (s32)ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* (1) occasionally give the velocity a random kick on each axis */
    const f64 bias = lfd(ctx, K_TWO52_BIAS);
    {
        guest_call(ctx, K_rand);
        const u32 r3 = ctx->gpr[3] ^ 0x80000000u;
        wr(ctx, sp + 0x1C, r3);
        wr(ctx, sp + 0x18, F64_2POW52_HI);
        const f64 f1 = lfs(ctx, CONST_POOL_BELOW(PMOT_RAND_SCALE));
        f64 f2 = magic(F64_2POW52_HI, r3);
        const f64 f0 = lfs(ctx, PMOT_KICK_CHANCE);
        f2 = round_to_single(f2 - bias);
        const f64 t = round_to_single(f1 * f2);
        if (t < f0) {
            static const u32 hi_at[3] = { 0x18, 0x20, 0x28 };
            static const u32 lo_at[3] = { 0x1C, 0x24, 0x2C };
            for (u32 k = 0; k < 3; k++) {
                const f64 f4 = rand_as_single(ctx, sp + hi_at[k], sp + lo_at[k], lfd(ctx, K_TWO52_BIAS), true);
                const f64 f3 = lfs(ctx, CONST_POOL_BELOW(PMOT_RAND_SCALE));
                const f64 f2b = lfs(ctx, CONST_POOL_BELOW(PMOT_HALF));
                const f64 g1 = lfs(ctx, PMOT_KICK_STRENGTH);
                f64 g0 = lfs(ctx, p + PMOT_VEL + 4 * k);
                const f64 r = fmsubs(ctx, f3, f4, f2b);
                g0 = fmadds(ctx, g1, r, g0);
                stfs(ctx, p + PMOT_VEL + 4 * k, g0);
            }
        }
    }
    /* (2) each object pushes the velocity through its virtual method */
    for (s32 i = 0; i < count; i++) {
        const u32 o = rd(ctx, objs + 4u * (u32)i);
        const u32 vfn = rd(ctx, rd(ctx, o) + OBJ_VCALL_SLOT);
        ctx->gpr[12] = vfn;
        guest_call(ctx, vfn, o, p + PMOT_PROBE, sp + STK_PUSHVEC);
        f64 f2;
        if ((s32)rd(ctx, PMOT_DOUBLE_FLAG) != 0) {
            const f64 f1 = lfs(ctx, CONST_POOL_BELOW(PMOT_TWO));
            const f64 f0 = lfs(ctx, PMOT_PUSH_SCALE);
            f2 = round_to_single(f1 * f0);
        } else {
            f2 = lfs(ctx, PMOT_PUSH_SCALE);
        }
        f64 f1 = lfs(ctx, sp + STK_PUSHVEC);
        f64 f0 = lfs(ctx, p + PMOT_VEL);
        f0 = fmadds(ctx, f1, f2, f0);
        stfs(ctx, p + PMOT_VEL, f0);
        f1 = lfs(ctx, sp + STK_PUSHVEC + VEC_Y);
        f0 = lfs(ctx, p + PMOT_VEL + VEC_Y);
        f0 = fmadds(ctx, f1, f2, f0);
        stfs(ctx, p + PMOT_VEL + VEC_Y, f0);
        f1 = lfs(ctx, sp + STK_PUSHVEC + VEC_Z);
        f0 = lfs(ctx, p + PMOT_VEL + VEC_Z);
        f0 = fmadds(ctx, f1, f2, f0);
        stfs(ctx, p + PMOT_VEL + VEC_Z, f0);
    }
    /* (3) the swirl term: the factors depend on the mode */
    f64 a, b;                                                       /* f2, f3 of the swirl */
    if ((s32)rd(ctx, p + PMOT_MODE) == 1) {
        const f64 f3 = lfs(ctx, p + PMOT_SWIRL_B), f2 = lfs(ctx, PMOT_SWIRL_MODE1_A);
        const f64 f1 = lfs(ctx, p + PMOT_SWIRL_A), f0 = lfs(ctx, PMOT_SWIRL_MODE1_B);
        a = round_to_single(f3 + f2);
        b = round_to_single(f1 + f0);
    } else {
        const f64 f3 = lfs(ctx, p + PMOT_SWIRL_B), f2 = lfs(ctx, PMOT_SWIRL_A_ADD);
        const f64 f1 = lfs(ctx, p + PMOT_SWIRL_A), f0 = lfs(ctx, PMOT_SWIRL_B_ADD);
        a = round_to_single(f3 + f2);
        b = round_to_single(f1 + f0);
    }
    /* v = v * a - pos * b */
    for (u32 k = 0; k < 3; k++) {
        f64 f1 = lfs(ctx, p + 4 * k);
        f64 f0 = lfs(ctx, p + PMOT_VEL + 4 * k);
        f1 = -f1;
        f0 = round_to_single(f0 * a);
        f0 = fmadds(ctx, f1, b, f0);
        stfs(ctx, p + PMOT_VEL + 4 * k, f0);
    }
    /* (4) pos += v, then pull pos back inside the maximum radius */
    for (u32 k = 0; k < 3; k++) {
        const f64 f1 = lfs(ctx, p + 4 * k);
        const f64 f0 = lfs(ctx, p + PMOT_VEL + 4 * k);
        stfs(ctx, p + 4 * k, round_to_single(f1 + f0));
    }
    guest_call(ctx, K_Nj_Vec3_Length, p);
    const f64 limit = lfs(ctx, CONST_POOL_BELOW(PMOT_MAX_RADIUS));
    if (ctx->fpr[1] > limit) {
        const f64 s = round_to_single(limit / ctx->fpr[1]);
        for (u32 k = 0; k < 3; k++) {
            f64 f0 = lfs(ctx, p + 4 * k);
            f0 = round_to_single(f0 * s);
            stfs(ctx, p + 4 * k, f0);
        }
    }
    /* (5) distance and angle of the position */
    ctx->gpr[3] = guest_call(ctx, PSO3_DistAndAngle, p, p + PMOT_RESULT_A, p + PMOT_RESULT_B);
    port_frame_leave(ctx, 0x50);
}

enum { OBJBOUND_ZERO = 0x441C };    /* r2 below: f32 0.0, the starting bound */

/* PSO3_Nj_DrawObjectAtTransformB(node r3, reset r4) (original: 0x8020C93C, 57 ins, loops 1): pushes a
 * matrix (reset != 0: the unit matrix), applies the node's translate (+8) and rotate (+0x14) when the
 * node exists, transforms the model's centre (model+0x14) into frame+8 and tracks the largest
 * (|centre| + model+0x20 radius) in f31 (start r2-0x441C), recursing into the children (+0x2C chain
 * over +0x30, reset 0) for their values; pops. Returns the largest bound in f1. */
void port_Nj_DrawObjectAtTransformB(CPUState* ctx) {
    const u32 node = ctx->gpr[3], reset = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    f64 best = lfs(ctx, CONST_POOL_BELOW(OBJBOUND_ZERO));                               /* f31 */
    /* own matrix (the unit matrix when asked to reset), then the node's translate and rotate */
    guest_call(ctx, K_Nj_PushMatrix);
    if ((s32)reset != 0) guest_call(ctx, K_Nj_UnitMatrix, 0);
    if (node != 0) {
        guest_call(ctx, K_Nj_Translate, node + NJNODE_POS);
        guest_call(ctx, K_Nj_RotateXYZ, node + NJNODE_ANGLES, 0);
        /* the model: |centre| + radius is a bound on how far it reaches */
        u32 model = rd(ctx, node + NJNODE_MODEL);
        if (model != 0) {
            guest_call(ctx, K_Nj_CalcPoint, 0, model + NJMODEL_CENTER, sp + STK_POINT);
            guest_call(ctx, K_Nj_Vec3_Length, sp + STK_POINT);
            model = rd(ctx, node + NJNODE_MODEL);
            const f64 f0 = lfs(ctx, CONST_POOL_BELOW(OBJBOUND_ZERO));
            const f64 f2 = lfs(ctx, model + NJMODEL_RADIUS);
            const f64 f1 = round_to_single(f2 + ctx->fpr[1]);
            if (f1 > f0) best = f1;
        }
        /* the largest bound of the children */
        u32 c = rd(ctx, node + NJNODE_CHILD);
        while (c != 0) {
            guest_call(ctx, PSO3_Nj_DrawObjectAtTransformB, c, 0);
            if (ctx->fpr[1] > best) best = ctx->fpr[1];
            c = rd(ctx, c + NJNODE_SIBLING);
        }
    }
    guest_call(ctx, K_Nj_PopMatrix);
    ctx->fpr[1] = best;                                            /* fmr f1, f31 */
    port_frame_leave(ctx, 0x30);
}

enum { FREEOBJ_ACTIVE = 0x20 };     /* nonzero while the object's constant material is set up */

/* PSO3_Nj_SetupConstantMaterialAndFree(obj r3, flag r4) (original: 0x802218CC, 23 ins): when obj !=
 * 0: if obj+0x20 != 0 it is set to 1 and 0x802217F0(obj, r4) (Nj_SetupConstantMaterialWith3) runs;
 * then when (s16)r4 > 0 the object is freed (SysFree). Returns obj. */
void port_Nj_SetupConstantMaterialAndFree(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    if (obj != 0) {
        if (rd(ctx, obj + FREEOBJ_ACTIVE) != 0) {
            wr(ctx, obj + FREEOBJ_ACTIVE, 1);
            guest_call(ctx, PSO3_Nj_SetupConstantMaterialWith3D_802217F0, obj, flag);
        }
        if ((s16)(flag & 0xFFFFu) > 0) guest_call(ctx, PSO3_SysFree_8002C634, obj);
    }
    ctx->gpr[3] = obj;
    port_frame_leave(ctx, 0x10);
}

/* saved Nj state (NjStateSave): +0 render mode, then */
enum {
    NJSAVE_ATTR_A = 0x04,
    NJSAVE_ATTR_B = 0x08,
    NJSAVE_COLOR  = 0x0C,       /* RGBA copy of the env colour */
    NJSAVE_DRAW_MODE = 0x1C,
};

/* PSO3_NjStateSave_Ctor(obj r3) (original: 0x8022199C, 23 ins): saves the Nj state words r13-0x3194,
 * -0x319C, -0x31A0 to obj +0 / +4 / +8, the colour at 0x8053D370 (TParticleCtrl_CopyRgba(obj + 0xC,
 * it)) and the word r13-0x3214 to obj+0x1C. Returns obj. */
void port_NjStateSave_Ctor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* save the render-state words, the env colour and the draw mode */
    wr(ctx, obj, rd(ctx, G_NJ_RENDER_MODE));
    wr(ctx, obj + NJSAVE_ATTR_A, rd(ctx, G_NJ_CONST_ATTR_A));
    wr(ctx, obj + NJSAVE_ATTR_B, rd(ctx, G_NJ_CONST_ATTR_B));
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, obj + NJSAVE_COLOR, G_NJ_ENV_VALUE);
    wr(ctx, obj + NJSAVE_DRAW_MODE, rd(ctx, G_NJ_DRAW_MODE));
    ctx->gpr[3] = obj;
    port_frame_leave(ctx, 0x10);
}

/* the tables released by Nj_ReleaseTexture_Thunk4 */
enum {
    RELTAB_COUNT = 4,           /* entry: word 1 = number of 12-byte elements, word 0 = their address */
    RELTAB_ELEM_BYTES = 0xC,
    RELTAB_ELEM_A = 4,          /* the two words cleared in each element */
    RELTAB_ELEM_B = 8,
    RELTAB_LIST_BYTES = 8,      /* the texture list: 8-byte entries, word 1 = the texture */
    RELTAB_LIST_TEX = 4,
};

/* PSO3_Nj_ReleaseTexture_Thunk4(list r3, tables r4) (original: 0x80225E18, 40 ins, loops 4): for
 * every non-null entry of the pointer array r4: walks its 0-terminated array of {ptr, count} pairs
 * and zeroes words +4 / +8 of each 12-byte element (count of them, when count > 0); then walks the
 * 8-byte entries of `list` (up to the first with a null word at +4) and releases each texture
 * (Nj_ReleaseTexture(entry+4)) whose word +0 is non-null. May not terminate (or runs far) on garbage
 * input: the walks are bounded only by the null terminators / counts in memory. */
void port_Nj_ReleaseTexture_Thunk4(CPUState* ctx) {
    u32 list = ctx->gpr[3], tab = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    /* clear the two words of every element of every table */
    while (rd(ctx, tab) != 0) {
        u32 arr = rd(ctx, tab);
        tab += 4;
        u32 entry;
        while ((entry = rd(ctx, arr)) != 0) {
            const s32 cnt = (s32)rd(ctx, entry + RELTAB_COUNT);
            u32 elem = rd(ctx, entry);
            if (cnt > 0) {
                for (u32 k = 0; k < (u32)cnt; k++) {
                    wr(ctx, elem + RELTAB_ELEM_A, 0);
                    wr(ctx, elem + RELTAB_ELEM_B, 0);
                    elem += RELTAB_ELEM_BYTES;
                }
            }
            arr += 4;
        }
    }
    /* release the textures of the list */
    u32 tex;
    while ((tex = rd(ctx, list + RELTAB_LIST_TEX)) != 0) {
        if (rd(ctx, list) != 0) guest_call(ctx, K_Nj_ReleaseTexture, tex);
        list += RELTAB_LIST_BYTES;
    }
    port_frame_leave(ctx, 0x10);
}

enum { QUAD_ZERO = 0x3FF8, STK_QUAD = 8 };      /* r2 below: f32 0.0; sp + 8: the 4 vertices */

/* PSO3_Nj_CalcPoints_Thunk(obj r3, dst r4) (original: 0x8024EE38, 29 ins): builds the 4-vertex quad
 * {(a,a) (a,w) (h,w) (h,a)...} - 12 floats in frame+8 from the pool constant k = r2-0x3FF8 and the
 * object's floats obj+0xC (w), model+0xC / model+8 (model = obj+4) - and Nj_CalcPoints(0, quad, dst,
 * 4). */
void port_Nj_CalcPoints_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], dst = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* the quad corners from the object and its model */
    const f64 f3 = lfs(ctx, CONST_POOL_BELOW(QUAD_ZERO));
    const u32 model = rd(ctx, obj + 4);
    stfs(ctx, sp + STK_QUAD, f3);
    stfs(ctx, sp + 0xC, f3);
    const f64 f2 = lfs(ctx, obj + 0xC);
    stfs(ctx, sp + 0x10, f2);
    stfs(ctx, sp + 0x14, f3);
    const f64 f1 = lfs(ctx, model + 0xC);
    stfs(ctx, sp + 0x18, f1);
    stfs(ctx, sp + 0x1C, f2);
    const f64 f0 = lfs(ctx, model + 8);
    stfs(ctx, sp + 0x20, f0);
    stfs(ctx, sp + 0x24, f3);
    stfs(ctx, sp + 0x28, f2);
    stfs(ctx, sp + 0x2C, f0);
    stfs(ctx, sp + 0x30, f1);
    stfs(ctx, sp + 0x34, f2);
    /* transform the four vertices */
    ctx->gpr[3] = guest_call(ctx, K_Nj_CalcPoints, 0, sp + STK_QUAD, dst, 4);
    port_frame_leave(ctx, 0x40);
}

enum {
    COSFADE_ONE = 0x3F90,           /* r2 below: f32 1.0 */
    COSFADE_HALF_TURN = 0x3F84,     /* f32 180.0: the fraction a/b maps to 0..180 degrees */
    ANGLE_UNITS_PER_DEG = 0x3F88,   /* f32 182.0444 = 65536 / 360: table angle units per degree */
    COSFADE_HALF = 0x3F8C,          /* f32 0.5 */
};
#define INT_BIAS_ADDR G_INT_BIAS_ADDR   /* f64 2^52 + 2^31: signed int -> float conversion bias */

/* PSO3_Nj_Cos_Thunk(a r3, b r4) (original: 0x80251FE0, 37 ins): returns f1 = r2-0x3F90 (zero) when b <=
 * 0; else x = (a / b) as single (each int through the magic double 0x4330...80000000), the angle =
 * (int)(k2 * (k1 * a / b)) (fctiwz) and f1 = k3 * (r2-0x3F90 - Nj_Cos(angle)). */
void port_Nj_Cos_Thunk(CPUState* ctx) {
    const s32 a = (s32)ctx->gpr[3], b = (s32)ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* nothing to fade for a non-positive total: returns 1.0 */
    if (b <= 0) {
        setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(COSFADE_ONE)));
        port_frame_leave(ctx, 0x20);
        return;
    }
    /* both ints become singles through the magic double */
    const f64 bias = lfd(ctx, INT_BIAS_ADDR);
    wr(ctx, sp + 0xC, (u32)a ^ 0x80000000u);
    const f64 f3 = lfs(ctx, CONST_POOL_BELOW(COSFADE_HALF_TURN));
    wr(ctx, sp + 8, F64_2POW52_HI);
    f64 f1 = round_to_single(magic(F64_2POW52_HI, (u32)a ^ 0x80000000u) - bias);
    wr(ctx, sp + 0x14, (u32)b ^ 0x80000000u);
    const f64 f4 = lfs(ctx, CONST_POOL_BELOW(ANGLE_UNITS_PER_DEG));
    wr(ctx, sp + 0x10, F64_2POW52_HI);
    f64 f0 = round_to_single(magic(F64_2POW52_HI, (u32)b ^ 0x80000000u) - bias);
    f1 = round_to_single(f3 * f1);
    f0 = round_to_single(f1 / f0);
    f0 = round_to_single(f4 * f0);
    /* the fraction of a half turn as a table angle, then (1 - cos) / 2 */
    const u32 angle = fctiwz_st(ctx, sp + 0x18, f0);
    guest_call(ctx, K_Nj_Cos, angle);
    const f64 f2 = lfs(ctx, CONST_POOL_BELOW(COSFADE_ONE));
    const f64 k = lfs(ctx, CONST_POOL_BELOW(COSFADE_HALF));
    f1 = round_to_single(f2 - ctx->fpr[1]);
    setf(ctx, 1, round_to_single(k * f1));
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_SinCos_Thunk3(out r3, base r4, f1 r, f2 y, f3 angle) (original: 0x80252074, 37 ins):
 * a = (int)(r2-0x3F88 * f3); out[0] = base[0] - r * Nj_Sin(a); out[1] = y; out[2] = base[2] - r *
 * Nj_Cos(a) (each a fused fnmsubs). */
void port_Nj_SinCos_Thunk3(CPUState* ctx) {
    const u32 out = ctx->gpr[3], base = ctx->gpr[4];
    const f64 r = ctx->fpr[1], y = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* the angle in degrees (f3) as table units */
    f64 f0 = lfs(ctx, CONST_POOL_BELOW(ANGLE_UNITS_PER_DEG));
    f0 = round_to_single(f0 * ctx->fpr[3]);
    const u32 a = fctiwz_st(ctx, sp + STK_FCTIWZ_TMP, f0);
    /* x = base.x - r * sin */
    guest_call(ctx, K_Nj_Sin, a);
    stfs(ctx, out, fnmsubs(ctx, r, ctx->fpr[1], lfs(ctx, base)));
    stfs(ctx, out + VEC_Y, y);
    /* z = base.z - r * cos */
    guest_call(ctx, K_Nj_Cos, a);
    stfs(ctx, out + VEC_Z, fnmsubs(ctx, r, ctx->fpr[1], lfs(ctx, base + 8)));
    port_frame_leave(ctx, 0x40);
}

/* ===================================================================================== */
/* misc Nj / GX                                                                           */
/* ===================================================================================== */

enum {
    SPIN_F24_0     = 0x3884,    /* r2 below: f32 24.0 */
    SPIN_F12_0     = 0x3880,    /* f32 12.0 */
    SPIN_F0_09375  = 0x3874,
    SPIN_F0_5      = 0x3890,
    SPIN_F0_0      = 0x38D4,
    SPIN_F0_90625  = 0x387C,
    SPIN_F0_1953   = 0x3878,
    SPIN_ANGLE_STEP = 0x300,    /* table angle added per tick of the figure counter */
    STK_SPIN_XFORM = 8,         /* sp + 8: the transform handed to the quad draw */
};
#define NJ_FN_DRAW_SPRITE_QUAD 0x8038D7B0u

/* PSO3_Nj_SinCos(f1 scale, r5 vec2*) (original: 0x802B3B20, 60 ins): a = -(word r13-0x5BB4) * 0x300;
 * s = k * Nj_Sin(a), c = k * Nj_Cos(a) (k = r2-0x3884); builds a 2x3 transform in frame+8 {c-s style
 * rotation scaled by f1 with the translation (vec2 + r2-0x3880) and constants} and hands it to the
 * unnamed 0x8038D7B0(frame+8). Host effect: whatever 0x8038D7B0 does (a GX/Nj state load). */
void port_Nj_SinCos(CPUState* ctx) {
    const f64 f31 = ctx->fpr[1];
    const u32 vec = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x70);
    /* the spin angle from the figure counter; sin and cos scaled by 24 */
    const s32 r0 = -(s32)rd(ctx, G_GAME_FIGURE_TICK);
    const u32 a = (u32)r0 * SPIN_ANGLE_STEP;
    guest_call(ctx, K_Nj_Sin, a);
    const f64 k = lfs(ctx, CONST_POOL_BELOW(SPIN_F24_0));
    const f64 f30 = round_to_single(k * ctx->fpr[1]);
    guest_call(ctx, K_Nj_Cos, a);
    const f64 k2 = lfs(ctx, CONST_POOL_BELOW(SPIN_F24_0));
    const f64 f4 = -f30;
    const f64 f3a = lfs(ctx, CONST_POOL_BELOW(SPIN_F12_0));
    const f64 f9 = round_to_single(k2 * ctx->fpr[1]);
    const f64 f2a = lfs(ctx, vec + VEC_Y);
    /* the 2x3 transform: rotation scaled by f1 plus the translation */
    const f64 f0a = lfs(ctx, vec);
    const f64 f1 = lfs(ctx, CONST_POOL_BELOW(SPIN_F0_09375));
    const f64 f8 = round_to_single(f3a + f2a);
    f64 f6 = round_to_single(f30 - f9);
    const f64 f5a = round_to_single(f3a + f0a);
    const f64 f7 = lfs(ctx, CONST_POOL_BELOW(SPIN_F0_5));
    const f64 f2b = round_to_single(f30 + f9);
    const f64 f0 = lfs(ctx, CONST_POOL_BELOW(SPIN_F0_0));
    const f64 f3 = lfs(ctx, CONST_POOL_BELOW(SPIN_F0_90625));
    f6 = fmadds(ctx, f7, f6, f5a);
    const f64 f5 = fnmsubs(ctx, f7, f2b, f8);
    const f64 f2 = lfs(ctx, CONST_POOL_BELOW(SPIN_F0_1953));
    /* write the transform and hand it to the quad draw */
    stfs(ctx, sp + 0x10, f31);
    stfs(ctx, sp + STK_SPIN_XFORM, f6);
    stfs(ctx, sp + 0xC, f5);
    stfs(ctx, sp + 0x14, f9);
    stfs(ctx, sp + 0x18, f30);
    stfs(ctx, sp + 0x1C, f4);
    stfs(ctx, sp + 0x20, f9);
    stfs(ctx, sp + 0x28, f3);
    stfs(ctx, sp + 0x2C, f2);
    stfs(ctx, sp + 0x30, f1);
    stfs(ctx, sp + 0x34, f0);
    stfs(ctx, sp + 0x38, f0);
    stfs(ctx, sp + 0x3C, f1);
    ctx->gpr[3] = guest_call(ctx, NJ_FN_DRAW_SPRITE_QUAD, sp + STK_SPIN_XFORM);
    port_frame_leave(ctx, 0x70);
}

#define NJ_LIGHT_TABLE G_NJ_LIGHT_TABLE  /* light settings: ambient, colour and direction records */
enum { NJLT_AMBIENT = 0xD8, NJLT_COLOR = 0xE8, NJLT_DIR = 0xF8 };

/* PSO3_Nj_SetupLight() (original: 0x802BE28C, 37 ins): the light table at 0x80480A88: ambient
 * (+0xD8: floats at +4/+8/+0xC) -> Nj_SetLightAmbient; direction (+0xF8: floats +0/+4/+8) ->
 * Nj_SetLightVector(0, ..) and GXInitLightDir(0x8053D3D8, ..); colour (+0xE8: floats +4/+8/+0xC) ->
 * Nj_SetLightColor(0, ..); Nj_LoadLight(0). Host effect: light state / GX. */
void port_Nj_SetupLight(CPUState* ctx) {
    const u32 table = NJ_LIGHT_TABLE;
    port_frame_enter(ctx, 0x20);
    const u32 amb = table + NJLT_AMBIENT;
    /* ambient light */
    setf(ctx, 1, lfs(ctx, amb + LCOL_R));
    setf(ctx, 2, lfs(ctx, amb + LCOL_G));
    setf(ctx, 3, lfs(ctx, amb + LCOL_B));
    guest_call(ctx, PSO3_Nj_SetLightAmbient_8038DA0C, amb);                              /* Nj_SetLightAmbient */
    /* light 0 direction: Ninja light, then the GX light object */
    const u32 dir = table + NJLT_DIR;
    setf(ctx, 1, lfs(ctx, table + NJLT_DIR));
    setf(ctx, 2, lfs(ctx, dir + VEC_Y));
    setf(ctx, 3, lfs(ctx, dir + VEC_Z));
    guest_call(ctx, PSO3_Nj_SetLightVector_8038DC78, 0);                                /* Nj_SetLightVector */
    setf(ctx, 1, lfs(ctx, table + NJLT_DIR));
    setf(ctx, 2, lfs(ctx, dir + VEC_Y));
    setf(ctx, 3, lfs(ctx, dir + VEC_Z));
    guest_call(ctx, K_GXInitLightDir, G_NJ_LIGHTS);
    /* light 0 colour, then load the light */
    const u32 col = table + NJLT_COLOR;
    setf(ctx, 1, lfs(ctx, col + LCOL_R));
    setf(ctx, 2, lfs(ctx, col + LCOL_G));
    setf(ctx, 3, lfs(ctx, col + LCOL_B));
    guest_call(ctx, PSO3_Nj_SetLightColor_8038DBA8, 0, col);                           /* Nj_SetLightColor */
    ctx->gpr[3] = guest_call(ctx, PSO3_Nj_LoadLight_8038DD3C, 0);                  /* Nj_LoadLight */
    port_frame_leave(ctx, 0x20);
}

/* matrix recorder object */
enum {
    MATREC_ARRAY = 0x1C,        /* array of 64-byte slots */
    MATREC_COUNT = 0x20,        /* slots used */
    MATREC_MAX   = 0x10,
    MATREC_SLOT_V = 0x30,       /* slot: extra float / a / b after the 12 matrix floats */
    MATREC_SLOT_A = 0x34,
    MATREC_SLOT_B = 0x38,
};

/* PSO3_Nj_GetMatrix_Thunk2(obj r3, a r4, b r5, f1 v) (original: 0x802CFA8C, 40 ins): a matrix
 * recorder: with n = obj+0x20 < 16 (signed): the current matrix is copied (Nj_GetMatrix) into the
 * 64-byte slot n of the array obj+0x1C, then slot+0x30 = v (single), slot+0x34 = a, slot+0x38 = b
 * and obj+0x20 = n + 1. */
void port_Nj_GetMatrix_Thunk2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const f64 v = ctx->fpr[1];
    port_frame_enter(ctx, 0x20);
    s32 n = (s32)rd(ctx, obj + MATREC_COUNT);
    /* while there is room: store the current matrix and the three extras in the next slot */
    if (n < MATREC_MAX) {
        u32 base = rd(ctx, obj + MATREC_ARRAY);
        guest_call(ctx, K_Nj_GetMatrix, base + ((u32)n << 6));
        n = (s32)rd(ctx, obj + MATREC_COUNT);
        base = rd(ctx, obj + MATREC_ARRAY);
        stfs(ctx, base + ((u32)n << 6) + MATREC_SLOT_V, v);
        n = (s32)rd(ctx, obj + MATREC_COUNT);
        base = rd(ctx, obj + MATREC_ARRAY);
        wr(ctx, base + ((u32)n << 6) + MATREC_SLOT_A, a);
        n = (s32)rd(ctx, obj + MATREC_COUNT);
        base = rd(ctx, obj + MATREC_ARRAY);
        wr(ctx, base + ((u32)n << 6) + MATREC_SLOT_B, b);
        const u32 n2 = rd(ctx, obj + MATREC_COUNT);
        wr(ctx, obj + MATREC_COUNT, n2 + 1);
    }
    port_frame_leave(ctx, 0x20);
}

#define NJ_RESET_REQUEST SMALL_DATA_BELOW(0x3C18)   /* nonzero asks for the state reset */

/* PSO3_Nj_ResetStateIfFlag() (original: 0x802E7160, 21 ins): when the word r13-0x3C18 is nonzero:
 * the unnamed 0x80392A10(0), 0x80392A1C(0), Nj_State_AFAC(0), Nj_State_AF98(0) and the render-state
 * flag 0x80000 cleared. */
void port_Nj_ResetStateIfFlag(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (rd(ctx, NJ_RESET_REQUEST) != 0) {
        /* reset the state helpers and clear the render-state bit */
        guest_call(ctx, K_Nj_State_9A10, 0);
        guest_call(ctx, K_Nj_State_9A1C, 0);
        guest_call(ctx, K_Nj_State_AFAC, 0);
        ctx->gpr[3] = guest_call(ctx, K_Nj_State_AF98, 0);
        wr(ctx, NJ_STATE_FLAGS, rd(ctx, NJ_STATE_FLAGS) & NJ_STATE_CLEAR_BIT12);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_SetMotionCallbackViaThunk2() (original: 0x80303BB0, 9 ins): Nj_SetMotionCallback(0). */
void port_Nj_SetMotionCallbackViaThunk2(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Nj_SetMotionCallback, 0);
}

enum {
    CHUNK_EXTRA_BYTES = 0x20,   /* allocated beyond the source size */
    STK_CREATE_TAG    = 8,      /* sp + 8: the tag the loader returns */
    STK_CREATE_OFFSET = 0xC,    /* sp + 0xC: the source offset the loader advances */
};

/* PSO3_NjChunk_Create(src r3, size r4) (original: 0x803094E0, 44 ins, loops 1): allocates size + 0x20
 * bytes (OperatorNew); failure or src == 0: delete, 0. Else repeatedly NjChunk_LoadAndRelocate(src,
 * &offset, &tag, buf, 0) until the chunk tag is 'NMDM' (0x4E4D444D): returns buf; a 0 result of the
 * loader deletes the buffer and returns 0. May loop forever if the loader keeps returning nonzero
 * without finding the tag (the source is walked by the loader through the offset word). */
void port_NjChunk_Create(CPUState* ctx) {
    const u32 src = ctx->gpr[3], size = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 buf = guest_call(ctx, K_OperatorNew, size + CHUNK_EXTRA_BYTES);
    if (buf == 0 || src == 0) {
        if (buf != 0) guest_call(ctx, K_OperatorDelete, buf);
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x20);
        return;
    }
    /* load chunks one after another until the model chunk (NMDM) has been loaded */
    wr(ctx, sp + STK_CREATE_OFFSET, 0);
    for (;;) {
        const u32 ok = guest_call(ctx, K_NjChunk_LoadAndRelocate, src, sp + STK_CREATE_OFFSET, sp + STK_CREATE_TAG, buf, 0);
        if (ok == 0) {
            guest_call(ctx, K_OperatorDelete, buf);
            ctx->gpr[3] = 0;
            break;
        }
        if (rd(ctx, sp + STK_CREATE_TAG) == TAG_NMDM) {
            ctx->gpr[3] = buf;
            break;
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_NjChunk_CreateAlt(src r3, size r4) (original: 0x80309590, 48 ins, loops 1): the same looking
 * for the tag 'NJCM' (0x4E4A434D) (a tag >= 'NJTL' 0x4E4A544C does not stop the search). */
void port_NjChunk_CreateAlt(CPUState* ctx) {
    const u32 src = ctx->gpr[3], size = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 buf = guest_call(ctx, K_OperatorNew, size + CHUNK_EXTRA_BYTES);
    if (buf == 0 || src == 0) {
        if (buf != 0) guest_call(ctx, K_OperatorDelete, buf);
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x20);
        return;
    }
    /* load chunks one after another until the NJCM chunk has been loaded */
    wr(ctx, sp + STK_CREATE_OFFSET, 0);
    for (;;) {
        const u32 ok = guest_call(ctx, K_NjChunk_LoadAndRelocate, src, sp + STK_CREATE_OFFSET, sp + STK_CREATE_TAG, buf, 0);
        if (ok == 0) {
            guest_call(ctx, K_OperatorDelete, buf);
            ctx->gpr[3] = 0;
            break;
        }
        /* original: tag == 'NJTL' or tag >= 'NJTL' keeps looking; tag == 'NJCM' ends the search */
        const s32 tag = (s32)rd(ctx, sp + STK_CREATE_TAG);
        if (tag != (s32)TAG_NJTL && !(tag >= (s32)TAG_NJTL) && tag == (s32)TAG_NJCM) {
            ctx->gpr[3] = buf;
            break;
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* pending-release state of the media tables (Nj_ReleaseTexture_Thunk3) */
#define NJ_MEDIA_ACTIVE     G_NJ_MEDIA_ACTIVE    /* nonzero while anything may be pending */
#define NJ_MEDIA_TEX_MASK   G_NJ_MEDIA_TEX_MASK    /* bit i: texture i is loaded */
#define NJ_MEDIA_OBJ_MASK_A G_NJ_MEDIA_OBJ_MASK_A    /* bit i: object i of the first array exists */
#define NJ_MEDIA_OBJ_MASK_B G_NJ_MEDIA_OBJ_MASK_B    /* bit i: object i of the second array exists */
enum {
    MEDIA_SLOTS = 8,
    MEDIA_TEX_ENTRIES = 0x60,   /* tables: 8-byte texture entries */
    MEDIA_OBJ_A = 0xA0,         /* 4-byte object pointers */
    MEDIA_OBJ_B = 0xC0,
};

/* PSO3_Nj_ReleaseTexture_Thunk3(r3) (original: 0x80309780, 59 ins, loops 1): Object_ProcessTime2(r3);
 * when r3 != 0 and the word r13-0x3AC0 is nonzero: for each bit i of 8: if bit i of r13-0x3ABC is set
 * Nj_ReleaseTexture_Thunk2(0x804F6ED8 + 0x60 + i*8) and the bit is cleared; if bit i of r13-0x3AB8 is
 * set OperatorDeleteViaThunk3(word at 0x804F6ED8 + 0xA0 + i*4) and cleared; bit i of r13-0x3AB4 ->
 * OperatorDeleteViaThunk2(word at +0xC0 + i*4), cleared; finally r13-0x3AAC / -0x3AA8 / -0x3AA4 = 0.
 * Host effect: frees objects / releases textures. */
void port_Nj_ReleaseTexture_Thunk3(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 tab = G_MEDIA_TABLES;
    port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_Object_ProcessTime2, arg);                              /* Object_ProcessTime2 */
    if (arg != 0 && rd(ctx, NJ_MEDIA_ACTIVE) != 0) {
        for (u32 i = 0; i < MEDIA_SLOTS; i++) {
            /* release whatever is flagged for this slot and clear the flag */
            const u32 bit = 1u << i;
            if (rd(ctx, NJ_MEDIA_TEX_MASK) & bit) {
                guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk2, tab + MEDIA_TEX_ENTRIES + i * 8);
                wr(ctx, NJ_MEDIA_TEX_MASK, rd(ctx, NJ_MEDIA_TEX_MASK) & ~bit);
            }
            if (rd(ctx, NJ_MEDIA_OBJ_MASK_A) & bit) {
                guest_call(ctx, PSO3_OperatorDeleteViaThunk3, rd(ctx, tab + MEDIA_OBJ_A + i * 4));
                wr(ctx, NJ_MEDIA_OBJ_MASK_A, rd(ctx, NJ_MEDIA_OBJ_MASK_A) & ~bit);
            }
            if (rd(ctx, NJ_MEDIA_OBJ_MASK_B) & bit) {
                guest_call(ctx, PSO3_OperatorDeleteViaThunk2, rd(ctx, tab + MEDIA_OBJ_B + i * 4));
                wr(ctx, NJ_MEDIA_OBJ_MASK_B, rd(ctx, NJ_MEDIA_OBJ_MASK_B) & ~bit);
            }
        }
        wr(ctx, G_SINTEX_PLAYER_TEX_MASK, 0);
        wr(ctx, G_SINTEX_PLAYER_MODEL_MASK, 0);
        wr(ctx, G_SINTEX_PLAYER_MOTION_MASK, 0);
    }
    port_frame_leave(ctx, 0x20);
}

#define NJ_TEXLIST_D G_NJ_TEXLIST_D
enum { UIOBJ_CLASS = 0x0C, UIOBJ_ARG = 0x10, CLASS_VCALL_SLOT = 0x28 };

/* PSO3_Nj_SetTexListAndDisableIndirect(obj r3) (original: 0x80315A6C, 18 ins, indirect calls 1): the
 * virtual method at (*(obj+0xC)) + 0x28 is called (obj, obj+0x10); when it returns nonzero:
 * Gx_DisableIndirect(0) and Nj_SetTexList(the list word r13-0x39A0). Host effect: GX state. */
void port_Nj_SetTexListAndDisableIndirect(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* call the class method (obj, arg); on success switch off indirect and set the texture list */
    const u32 vfn = rd(ctx, rd(ctx, obj + UIOBJ_CLASS) + CLASS_VCALL_SLOT);
    const u32 r4 = rd(ctx, obj + UIOBJ_ARG);
    ctx->gpr[12] = vfn;
    const u32 r = guest_call(ctx, vfn, obj, r4);
    ctx->gpr[3] = r;
    if (r != 0) {
        guest_call(ctx, PSO3_Gx_DisableIndirect_801B3D00, 0);                            /* Gx_DisableIndirect */
        ctx->gpr[3] = guest_call(ctx, K_Nj_SetTexList, rd(ctx, NJ_TEXLIST_D));
    }
    port_frame_leave(ctx, 0x10);
}
