/* Texture lists: how a model's NJS_TEXLIST gets its textures.
 *
 * The game binds textures by position: PSO3_TexList_LoadPvmInto loads a named GVM into a scratch list and copies
 * entry i of it into entry i of the caller's list. Texture names in a model's own list play no part. Which GVM a
 * model gets is chosen by the caller, usually a file named like the model (see Caelum Modkit model_export.py). */
#include "port.h"

#define TEX_SCRATCH_LIST SMALL_DATA(-0x4FF8)              /* u32: the 0x1800-byte scratch NJS_TEXNAME array */
#define TEX_SCRATCH_INFO SMALL_DATA(-0x4FF4)              /* u32: its texture memory list */

/* NJS_TEXLIST {entries, count} and its NJS_TEXNAME entries (12 bytes each). */
enum {
    TEXLIST_ENTRIES = 0,      /* u32: pointer to the NJS_TEXNAME array */
    TEXLIST_COUNT = 4,        /* s32: number of entries */
    TEXENTRY_SIZE = 12,
    TEXENTRY_ADDRESS = 4,     /* u32: texture address */
    TEXENTRY_ATTRIBUTES = 8   /* u32: texture attributes */
};

/* Stack slots of port_TexList_LoadPvmInto and port_Stage_LoadMapGvm. */
enum {
    STK_PVM_INFO = 8,         /* 0x200-byte texture memory list header filled by the 0x8038BD44 setup call */
    STK_MAP_TRIPLE = 8,       /* TableA7d38_GetTriple output (first word = map entry) */
    STK_MAP_INDEX = 0xC,      /* TableA7d38_GetTriple output (second word = index into the map file list) */
    STK_FILE_NAME = 0x14,     /* built GVM file name */
    STK_SAVED_R30 = 0x18,     /* saved r30/r31 pair of LoadPvmInto */
    STK_SAVED_R29 = 0x44      /* saved r29..r31 of LoadMapGvm */
};

/* Stage texture list pointer inside the anim-script manager record (G_GAME_ANIM_SCRIPT_MGR). */
enum { STAGE_TEXLIST = 0x14 };

#define STAGE_MAP_ID G_STAGE_MAP_ID                   /* u32: current map id */
#define STAGE_MAP_INDEX SMALL_DATA(-0x5398)                /* u32: index into the map's file list */
#define CURRENT_DIR_PTR SMALL_DATA(-0x79C0)                /* u32: directory the stage files are read from */
#define EFFECT_FILE_ENTRY G_EFFECT_FILE_ENTRY              /* u32: the FileEntry of EFFECT_NT.REL */
#define EFFECT_TEXLIST_PTRS G_EFFECT_TEXLIST_PTRS                    /* {NJS_TEXLIST* list, name ptr...} of effect_nt.gvm */
#define EFFECT_NT_REL_NAME G_EFFECT_NT_REL_NAME                     /* file name data of EFFECT_NT.REL */
#define EFFECT_TEXMEM_PTR G_EFFECT_TEXMEM_PTR                      /* u32 -> texture memory records (12 bytes each) */
#define SUFFIX_M_GVM G_SUFFIX_M_GVM                           /* "m.gvm" */
#define SUFFIX_DEFAULT_GVM G_SUFFIX_DEFAULT_GVM                     /* default GVM suffix */
#define PVM_SETUP_FN 0x8038BD44u                           /* builds the texture memory list header from scratch buffers */

static void save_pair(CPUState* ctx, u32 at, unsigned first) {
    for (unsigned r = first; r < 32; r++) g_w32(ctx, at + (r - first) * 4, ctx->gpr[r]);
}

/** 8014A09C PSO3_TexList_LoadPvmInto (49 instructions).
 * r3 = GVM file name, r4 = NJS_TEXLIST {entries, count}. Loads the GVM into the scratch list, then copies each
 * entry's +4 and +8 words (texture address and attributes) into the caller's entries in order. Returns 1, or 0
 * when either argument is null or the file fails to load. */
void port_TexList_LoadPvmInto(CPUState* ctx) {
    const u32 name = ctx->gpr[3], list = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    save_pair(ctx, sp + STK_SAVED_R30, 30);
    ctx->gpr[30] = name;
    ctx->gpr[31] = list;
    u32 result = 0;
    /* Only with both arguments: clear the scratch list, load the GVM into it, then copy entry by entry. */
    if (name && list) {
        guest_call(ctx, SDK_memset, g_u32(ctx, TEX_SCRATCH_LIST), 0, 0x1800);
        guest_call(ctx, PVM_SETUP_FN, sp + STK_PVM_INFO, g_u32(ctx, TEX_SCRATCH_LIST), g_u32(ctx, TEX_SCRATCH_INFO), 0x200);
        if ((s32)guest_call(ctx, PSO3_psoLoadTexturePvmFile, name, sp + STK_PVM_INFO) != -1) {                   /* psoLoadTexturePvmFile */
            /* Bind by position: entry i of the scratch list becomes entry i of the caller's list. */
            const s32 count = g_s32(ctx, list + TEXLIST_COUNT);
            const u32 entries = g_u32(ctx, list + TEXLIST_ENTRIES);
            for (s32 i = 0; i < count; i++) {
                const u32 entry = entries + (u32)i * TEXENTRY_SIZE;
                g_w32(ctx, entry + TEXENTRY_ATTRIBUTES, g_u32(ctx, g_u32(ctx, TEX_SCRATCH_LIST) + (u32)i * TEXENTRY_SIZE + TEXENTRY_ATTRIBUTES));
                g_w32(ctx, entry + TEXENTRY_ADDRESS, g_u32(ctx, g_u32(ctx, TEX_SCRATCH_LIST) + (u32)i * TEXENTRY_SIZE + TEXENTRY_ADDRESS));
            }
            result = 1;
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = result;
}

/** 80030E48 PSO3_TexList_LoadPvmFromEntry (32 instructions).
 * Loads EFFECT_NT.REL, binds effect_nt.gvm into its list (pointers at 0x803E7838), then caches the first word of
 * each of the 54 texture memory records of the list at [0x80436138] into the table at 0x80497438. */
void port_TexList_LoadPvmFromEntry(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* Create the EFFECT_NT.REL file entry and bind effect_nt.gvm into its texture list. */
    g_w32(ctx, EFFECT_FILE_ENTRY, guest_call(ctx, PSO3_FileEntry_Create, EFFECT_NT_REL_NAME));             /* FileEntry_Create */
    guest_call(ctx, PSO3_TexList_LoadPvmInto, g_u32(ctx, EFFECT_TEXLIST_PTRS + 4), g_u32(ctx, EFFECT_TEXLIST_PTRS));
    /* Cache the first word of the 54 texture memory records for the particle effects. */
    const u32 entries = g_u32(ctx, EFFECT_TEXMEM_PTR);
    for (u32 i = 0; i < 0x36; i++)
        g_w32(ctx, G_PARTICLE_TEX_IDS + i * 4, g_u32(ctx, g_u32(ctx, g_u32(ctx, entries + i * TEXENTRY_SIZE + TEXENTRY_ATTRIBUTES) + 0xC)));
    port_frame_leave(ctx, 0x10);
}

/** 8011EED8 PSO3_Stage_LoadMapGvm (88 instructions).
 * Loads the current map's stage: frees the stage texture list's old textures, looks the map up through
 * TableA7d38_GetTriple and PSO3_Area_GetMapFileList (entries of {asset base name, rel base name}), loads its n.rel
 * and collision, then binds "<base>m.gvm" (only in the stubbed mode, and only when that file exists) or the default
 * "<base><suffix at 803F0454>" into the stage texture list at [[r13-0x5394]+0x14]. Then t.rel and the .tam file.
 * When the lookup fails r30/r31 keep the caller's values, exactly as in the original.
 * Registered in render/zzzzzz_modkit_scene.rows (position 11099), proven by tools/check_ports_generic.py;
 * no recording reaches it yet (battle stages load their GVM elsewhere). */
void port_Stage_LoadMapGvm(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    save_pair(ctx, sp + STK_SAVED_R29, 29);
    /* Free the old stage textures. */
    u32 stage = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
    if (stage && g_u32(ctx, stage + STAGE_TEXLIST)) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, g_u32(ctx, stage + STAGE_TEXLIST));                          /* njReleaseTexture */
        g_w32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + STAGE_TEXLIST, 0);
    }
    /* Look up the map and its file list; on failure r30/r31 keep the caller values. */
    if (guest_call(ctx, PSO3_TableA7d38_GetTriple, g_u32(ctx, STAGE_MAP_ID), sp + STK_MAP_TRIPLE) == 1) {     /* TableA7d38_GetTriple */
        ctx->gpr[31] = guest_call(ctx, PSO3_Area_GetMapFileList, g_u32(ctx, sp + STK_MAP_TRIPLE));               /* Area_GetMapFileList */
        const u32 index = g_u32(ctx, sp + STK_MAP_INDEX);
        g_w32(ctx, STAGE_MAP_INDEX, index);
        ctx->gpr[30] = g_u32(ctx, ctx->gpr[31] + index * 8 + 4);
    }
    /* Load n.rel and the collision of the map. */
    guest_call(ctx, PSO3_File_SetCurrentDir, g_u32(ctx, CURRENT_DIR_PTR));                         /* File_SetCurrentDir */
    guest_call(ctx, PSO3_Stage_LoadNRel, ctx->gpr[30]);                                          /* Stage_LoadNRel */
    guest_call(ctx, PSO3_TScene_LoadCollision, ctx->gpr[30]);                                          /* TScene_LoadCollision */
    /* Bind the stage GVM: "<base>m.gvm" when it exists (stubbed mode), else the default name. */
    stage = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
    if (stage && g_u32(ctx, stage + STAGE_TEXLIST)) {
        ctx->gpr[29] = 0;
        if (guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1) {                                         /* Mode_StubbedModeFlag */
            guest_call(ctx, PSO3_BuildAssetFileName, sp + STK_FILE_NAME,                                      /* BuildAssetFileName */
                       g_u32(ctx, ctx->gpr[31] + g_u32(ctx, STAGE_MAP_INDEX) * 8), SUFFIX_M_GVM);
            ctx->gpr[29] = guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + STK_FILE_NAME);                      /* File_GetSize */
        }
        if ((s32)ctx->gpr[29] <= 0)
            guest_call(ctx, PSO3_BuildAssetFileName, sp + STK_FILE_NAME, g_u32(ctx, ctx->gpr[31] + g_u32(ctx, STAGE_MAP_INDEX) * 8), SUFFIX_DEFAULT_GVM);
        guest_call(ctx, PSO3_TexList_LoadPvmInto, sp + STK_FILE_NAME, g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + STAGE_TEXLIST));
    }
    /* Load t.rel and the .tam file, run the two stub hooks, restore the current directory. */
    guest_call(ctx, PSO3_Stage_LoadTRel, ctx->gpr[30]);                                          /* Stage_LoadTRel */
    guest_call(ctx, PSO3_Asset_LoadTamFile, ctx->gpr[30]);                                          /* Asset_LoadTamFile */
    guest_call(ctx, PSO3_Stub_Nop_BW, ctx->gpr[30]);                                          /* Stub_Nop_BW */
    guest_call(ctx, PSO3_Stub_Nop_BX, ctx->gpr[30]);                                          /* Stub_Nop_BX */
    guest_call(ctx, PSO3_File_SetCurrentDir, ctx->gpr[2] - 0x6624);                                  /* File_SetCurrentDir */
    const float scale = g_f32(ctx, ctx->gpr[2] - 0x6650);
    ctx->fpr[0] = scale;
    ctx->ps1[0] = scale;
    g_w32(ctx, G_SD_SCENE_NODE_MODE, 0);
    g_w8(ctx, G_SCENE_DRAW_ENABLED, 1);
    g_w32(ctx, G_SD_SCENE_POSE_CB, 0);
    g_w32(ctx, G_SD_SCENE_NODE_CB, 0);
    g_w32(ctx, G_SCENE_PRE_DRAW_HOOK, 0);
    g_w32(ctx, G_SCENE_FAR_MARGIN, g_u32(ctx, ctx->gpr[2] - 0x6650));
    ctx->gpr[0] = 0;
    ctx->gpr[3] = 1;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}
