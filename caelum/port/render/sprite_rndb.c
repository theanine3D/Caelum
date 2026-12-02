/* sprite_rndb.c - render: 2 port(s), split out of hand_rndb.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

/* ---- r13 / r2 based addressing and memory access (mem_* also reaches the scratchpad / FIFO) ---- */
static const u32 K_R13 = 0x80581F20u;

 /* () */
static const u32 K_Nj_PushMatrix  = PSO3_Nj_PushMatrix_803881B4;

           /* () */
static const u32 K_Nj_PopMatrix   = PSO3_Nj_PopMatrix_80388200;

     /* (mask, bits) */
static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_OperatorNew     = PSO3_OperatorNew_800A5494;

static const u32 K_Fog_Enable  = PSO3_Fog_Enable_800FB95C;

static const u32 K_Fog_Disable = PSO3_Fog_Disable_800FB938;

static const u32 K_Nj_SetTexList = PSO3_Nj_SetTexList_80388E20;

static const u32 K_Nj_RotateX = PSO3_Nj_RotateX_80387D2C;

static const u32 K_Nj_RotateY = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateZ = PSO3_Nj_RotateZ_80387920;

static const u32 K_Nj_ScaleV = PSO3_Nj_ScaleV_80388228;

static const u32 K_Nj_Translate  = PSO3_Nj_Translate_80388288;

static const u32 K_Nj_TranslateM = PSO3_Nj_TranslateM_80387CA8;

static const u32 K_Gvr_LoadFontAndUpload = PSO3_Gvr_LoadFontAndUpload;

static const u32 K_SetGlobal5C28_Call59138 = PSO3_SetGlobal5C28_Call59138;

static const u32 K_Nj_ReleaseTexture_Thunk6 = PSO3_Nj_ReleaseTexture_Thunk6;

static const u32 K_Nj_SetTextureInfo = PSO3_Nj_SetTextureInfo;

static const u32 K_Nj_SetTextureName = PSO3_Nj_SetTextureName;

static const u32 K_Nj_Func80389650 = 0x80389650u;

static const u32 K_Heap_Alloc = PSO3_Heap_Alloc_80134514;

static const u32 K_TNECFont_Ctor = PSO3_TNECFontEORFunction_Ctor;

static const u32 K_Vec3_ToAngles = PSO3_Vec3_ToAngles_8009F874;

static const u32 K_Sprite_DrawUVFlip = PSO3_Sprite_DrawUVFlip_800FBA28;

static u32 SD(s32 off) { return K_R13 + (u32)off; }

                 /* the small-data address r13 + off */
static u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }

static void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static void write_u16(CPUState* c, u32 a, u32 v) { mem_write16(c, a, (u16)v); }

static void write_u8(CPUState* c, u32 a, u32 v) { mem_write8(c, a, (u8)v); }

static f32 bits_f32(u32 b) { union { u32 u; f32 f; } x = { b }; return x.f; }

static u32 f32_bits(f32 f) { union { f32 f; u32 u; } x = { f }; return x.u; }

           /* lfs */
static void putf(CPUState* c, u32 a, f32 v) { mem_write32(c, a, f32_bits(v)); }

       /* stfs */
static f32 read_toc_f32(CPUState* c, s32 off) { return bits_f32(mem_read32(c, GUEST_R2 + (u32)off)); }

/* ---- names for this file's magic numbers (names only; values are the original constants) ---- */
/* r13 small-data slots (SD(off)) */
enum {
    SD_FONT_RES_NAME     = -0x5830,  /* resource name returned by SetGlobal5C28_Call59138 */
    SD_PALETTE_TABLE     = -0x582C,  /* 0x100-byte palette table */
    SD_FONT_MODE         = -0x5828,  /* set to 3 */
    SD_QUAD_TABLE        = -0x5824,  /* 0xB40-byte quad table */
    SD_FONT_FLAG         = -0x5820,  /* byte, cleared */
    SD_FONT_OBJECT       = -0x581C,  /* Shift-JIS font object (TNECFont) */
    SD_SPRITE_TEXTURE    = -0x5C50   /* billboard sprite texture; nothing is drawn while 0 */
};
/* constant pool (r2 + off) floats */
enum {
    TOC_F32_0_0  = -0x6A80,  /* f32 0.0 */
    TOC_F32_0_3  = -0x6A7C,  /* f32 0.3: translate height */
    TOC_F32_M5_0 = -0x6A78,  /* f32 -5.0 */
    TOC_F32_1_0  = -0x6A74   /* f32 1.0 */
};
/* font table at FONT_TABLE_ADDR: two buffer pointers, then two texture infos and two texture names */
#define FONT_TABLE_ADDR          G_FONT_TABLE_ADDR
enum { FONT_TEXINFO_0 = 8, FONT_TEXINFO_SIZE = 0x24, FONT_TEXNAME_0 = 0x50, FONT_TEXNAME_SIZE = 0xC };
#define FONT_RESOURCE_NAME_ADDR  G_FONT_RESOURCE_NAME_ADDR  /* resource name string passed to SetGlobal5C28_Call59138 */
#define FONT_TEXLIST_ADDR        G_TEXLIST_2D_SPRITES  /* texture list of the 2 font textures */
#define FONT_FUNC_8038C3AC       0x8038C3ACu  /* unnamed texture-list loader, takes the list */
#define SPRITE_UV_COLORS_ADDR    G_SPRITE_UV_COLORS_ADDR  /* data table stored into the sprite descriptor (u32 0x00050005, 0, 0, 0x00FF00FF) */
#define ANGLE_MINUS_90_DEG       0xFFFFC000u  /* -0x4000 angle units (65536 = 360 deg) */
/* stack slots of port_Sprite_DrawBillboardedFogged (sp + ...) */
enum {
    STK_MAT_ALPHA = 8,   /* constant material {alpha, r, g, b} */
    STK_MAT_R = 0xC, STK_MAT_G = 0x10, STK_MAT_B = 0x14,
    STK_ANGLE_X = 0x18,  /* Vec3_ToAngles outputs */
    STK_ANGLE_Z = 0x20,
    STK_UV_U = 0x24,     /* UV corner passed to Sprite_DrawUVFlip */
    STK_UV_V = 0x28,
    STK_UV_2C = 0x2C, STK_UV_30 = 0x30, STK_UV_34 = 0x34, STK_UV_38 = 0x38,
    STK_UV_TEXTURE = 0x3C,  /* sprite texture */
    STK_UV_COLORS = 0x40
};

/* a float argument / result register: the value in both lanes */
static void fset(CPUState* c, int n, f64 v) { c->fpr[n] = v; c->ps1[n] = v; }

/* TexListEntry fields (named in readability round 3). */
enum {
    TEX_GX_HEADER = 0xC,   /* u32 pointer to the GX texture header */
    GXHDR_IMAGE = 0x20,   /* u32 pointer to the image data in the GX header */
};

/* PSO3_Sprite2D_InitFont() (original: 0x800A2FEC, 137 ins)
 * Sets up the 2D font/sprite system: loads the font texture (Gvr_LoadFontAndUpload), registers the
 * resource name (r13-0x5830), releases the previous texture; builds two 256x256 texture infos+names
 * at 0x804A07E8 / 0x804A0830 (0x24 bytes apart) and clears the two 32 KB texture buffers (pointers
 * stored at 0x804A07E0 / +4); allocates the 0x100-byte palette table (r13-0x582C: 64 words cleared,
 * first four halves 0xEEE, 0x3EEE, 0x5EEE, 0x7EEE) and sets the tex list 0x80446EE0; allocates the 0xB40
 * byte quad table (r13-0x5824, 2 x 12 x 12 entries of 10 bytes {u16 0x2EF, u8 9, u8 0xF0, u8 plane,
 * u8 x * 0x14, u8 y * 0x14}); sets r13-0x5820 = 0, r13-0x5828 = 3 and creates the Shift-JIS font object
 * (heap 0x1C bytes + TNECFontEORFunction_Ctor) at r13-0x581C. Allocates memory, uploads textures. */
void port_Sprite2D_InitFont(CPUState* ctx) {
    const u32 tab = FONT_TABLE_ADDR;
    /* load the font texture and register its resource name, dropping the previous texture */
    guest_call(ctx, K_Gvr_LoadFontAndUpload);
    write_u32(ctx, SD(SD_FONT_RES_NAME), guest_call(ctx, K_SetGlobal5C28_Call59138, FONT_RESOURCE_NAME_ADDR));
    guest_call(ctx, K_Nj_ReleaseTexture_Thunk6);
    /* two 256x256 texture infos + names */
    for (u32 i = 0; i < 2; i++) {
        const u32 info = tab + FONT_TEXINFO_0 + i * FONT_TEXINFO_SIZE;
        guest_call(ctx, K_Nj_SetTextureInfo, info, 0, 0x208, 0x100, 0x100);
        guest_call(ctx, K_Nj_SetTextureName, tab + FONT_TEXNAME_0 + i * FONT_TEXNAME_SIZE, info, 0xE0000u + i - 0x30D8u, 0x08800000u);
    }
    /* clear both 32 KB texture buffers */
    guest_call(ctx, FONT_FUNC_8038C3AC, FONT_TEXLIST_ADDR);
    for (u32 i = 0; i < 2; i++) {
        const u32 l0 = read_u32(ctx, FONT_TEXLIST_ADDR);
        const u32 l1 = read_u32(ctx, l0 + 8 + 0xC * i);
        const u32 buf = read_u32(ctx, read_u32(ctx, l1 + TEX_GX_HEADER) + GXHDR_IMAGE);
        write_u32(ctx, tab + 4 * i, buf);
        u32 q = read_u32(ctx, tab + 4 * i);
        for (u32 k = 0; k < 0x2000; k++, q += 4) write_u32(ctx, q, 0);
    }
    /* palette table: 64 words cleared, first four halves set */
    u32 pal = guest_call(ctx, K_OperatorNew, 0x100);
    write_u32(ctx, SD(SD_PALETTE_TABLE), pal);
    for (u32 k = 0; k < 0x40; k++, pal += 4) write_u32(ctx, pal, 0);
    write_u16(ctx, read_u32(ctx, SD(SD_PALETTE_TABLE)), 0xEEE);
    write_u16(ctx, read_u32(ctx, SD(SD_PALETTE_TABLE)) + 2, 0x3EEE);
    write_u16(ctx, read_u32(ctx, SD(SD_PALETTE_TABLE)) + 4, 0x5EEE);
    write_u16(ctx, read_u32(ctx, SD(SD_PALETTE_TABLE)) + 6, 0x7EEE);
    guest_call(ctx, K_Nj_SetTexList, FONT_TEXLIST_ADDR);
    for (u32 i = 0; i < 2; i++) guest_call(ctx, K_Nj_Func80389650, i, 0);
    /* quad table: 2 planes x 12 x 12 entries of 10 bytes */
    u32 q = guest_call(ctx, K_OperatorNew, 0xB40);
    write_u32(ctx, SD(SD_QUAD_TABLE), q);
    for (u32 plane = 0; plane < 2; plane++) {
        for (u32 row = 0; row < 12; row++) {
            for (u32 col = 0; col < 12; col++, q += 10) {
                write_u16(ctx, q, 0x2EF);
                write_u8(ctx, q + 2, 9);
                write_u8(ctx, q + 3, 0xF0);
                write_u8(ctx, q + 4, plane);
                write_u8(ctx, q + 5, col * 0x14);
                write_u8(ctx, q + 6, row * 0x14);
            }
        }
    }
    /* font state and the Shift-JIS font object */
    write_u8(ctx, SD(SD_FONT_FLAG), 0);
    write_u32(ctx, SD(SD_FONT_MODE), 3);
    u32 font = guest_call(ctx, K_Heap_Alloc, 0x1C);
    if (font != 0) font = guest_call(ctx, K_TNECFont_Ctor, font);
    write_u32(ctx, SD(SD_FONT_OBJECT), font);
}

/* PSO3_Sprite_DrawBillboardedFogged(a, pos, dir, angleY, scale, f1 alpha) (original: 0x800C1E68, 102 ins)
 * When the sprite texture (r13-0x5C50) exists: converts dir to two angles, pushes a matrix at pos,
 * rotates (Z, X, Y = angleY), optionally scales by the vec at `scale`, tilts -0x4000, sets the constant
 * material {alpha, r2-0x6A74 x3} and draws four UV-flipped sprites (flip values 0x22, 0x26, 0x2A,
 * 0x2E; the 2-float UV corner passed is {k78, k80}, {k80, k80}, {k78, k78}, {k80, k78} with
 * k80 = r2-0x6A80 = 0.0, k78 = r2-0x6A78 = -5.0; r2-0x6A74 = 1.0) with fog disabled, then re-enables fog, restores the default
 * material (0x80446E10) and pops. Draws (GX). */
void port_Sprite_DrawBillboardedFogged(CPUState* ctx) {
    const f32 alpha = (f32)ctx->fpr[1];
    const u32 pos = ctx->gpr[4], dir = ctx->gpr[5], angY = ctx->gpr[6], scale = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0x70);
    if (read_u32(ctx, SD(SD_SPRITE_TEXTURE)) != 0) {
        /* orient: angles from dir, matrix at pos, rotate/scale/tilt */
        guest_call(ctx, K_Vec3_ToAngles, dir, sp + STK_ANGLE_X, sp + STK_ANGLE_Z);
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, pos);
        fset(ctx, 1, read_toc_f32(ctx, TOC_F32_0_0));
        fset(ctx, 2, read_toc_f32(ctx, TOC_F32_0_3));
        fset(ctx, 3, read_toc_f32(ctx, TOC_F32_0_0));
        guest_call(ctx, K_Nj_TranslateM, 0);
        guest_call(ctx, K_Nj_RotateZ, 0, read_u32(ctx, sp + STK_ANGLE_Z));
        guest_call(ctx, K_Nj_RotateX, 0, read_u32(ctx, sp + STK_ANGLE_X));
        guest_call(ctx, K_Nj_RotateY, 0, angY);
        if (scale != 0) guest_call(ctx, K_Nj_ScaleV, scale);
        guest_call(ctx, K_Nj_RotateX, 0, ANGLE_MINUS_90_DEG);
        /* UV descriptor and constant material {alpha, 1, 1, 1} */
        const f32 k74 = read_toc_f32(ctx, TOC_F32_1_0), k80 = read_toc_f32(ctx, TOC_F32_0_0), k78 = read_toc_f32(ctx, TOC_F32_M5_0);
        putf(ctx, sp + STK_UV_U, k78);
        putf(ctx, sp + STK_UV_V, k80);
        putf(ctx, sp + STK_UV_2C, k80);
        putf(ctx, sp + STK_UV_30, k74);
        putf(ctx, sp + STK_UV_34, k74);
        write_u32(ctx, sp + STK_UV_38, 0);
        write_u32(ctx, sp + STK_UV_TEXTURE, read_u32(ctx, SD(SD_SPRITE_TEXTURE)));
        write_u32(ctx, sp + STK_UV_COLORS, SPRITE_UV_COLORS_ADDR);
        putf(ctx, sp + STK_MAT_ALPHA, alpha);
        putf(ctx, sp + STK_MAT_R, k74);
        putf(ctx, sp + STK_MAT_G, k74);
        putf(ctx, sp + STK_MAT_B, k74);
        guest_call(ctx, K_Nj_SetConstantMaterial, sp + STK_MAT_ALPHA);
        /* four UV-flipped sprites with fog off */
        guest_call(ctx, K_Fog_Disable);
        guest_call(ctx, K_Sprite_DrawUVFlip, sp + STK_UV_U, 0, 0x22);
        putf(ctx, sp + STK_UV_U, read_toc_f32(ctx, TOC_F32_0_0));
        putf(ctx, sp + STK_UV_V, read_toc_f32(ctx, TOC_F32_0_0));
        guest_call(ctx, K_Sprite_DrawUVFlip, sp + STK_UV_U, 0, 0x26);
        putf(ctx, sp + STK_UV_U, read_toc_f32(ctx, TOC_F32_M5_0));
        putf(ctx, sp + STK_UV_V, read_toc_f32(ctx, TOC_F32_M5_0));
        guest_call(ctx, K_Sprite_DrawUVFlip, sp + STK_UV_U, 0, 0x2A);
        putf(ctx, sp + STK_UV_U, read_toc_f32(ctx, TOC_F32_0_0));
        putf(ctx, sp + STK_UV_V, read_toc_f32(ctx, TOC_F32_M5_0));
        guest_call(ctx, K_Sprite_DrawUVFlip, sp + STK_UV_U, 0, 0x2E);
        /* restore fog, default material, pop matrix */
        guest_call(ctx, K_Fog_Enable);
        guest_call(ctx, K_Nj_SetConstantMaterial, G_GAME_FIGURE_BASE_MATERIAL);
        ctx->gpr[3] = guest_call(ctx, K_Nj_PopMatrix);
    }
    port_frame_leave(ctx, 0x70);
}
