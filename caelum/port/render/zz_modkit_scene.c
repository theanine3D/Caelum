/* Stage (scene) file loaders: the readers behind the Caelum Modkit's scene step. Read against the PAL
 * instructions; compared with the original PPC code by tools/check_ports_generic.py --unregistered.
 * See pso_ep3_caelum_modkit_port_scope.md, step 3. Stage_LoadMapGvm itself is port_Stage_LoadMapGvm. */
#include "port.h"
#include "scene_buffer.h"
#include <stdio.h>
#include <stdlib.h>

#define g_u32(c, a) mem_read32((c), (a))
#define g_s8(c, a) ((s32)(int8_t)mem_read8((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w8(c, a, v) mem_write8((c), (a), (u8)(v))

static const u32
    K_BuildAssetFileName = PSO3_BuildAssetFileName, K_File_GetSize = PSO3_File_GetSize_8004D4B4, K_File_LoadCached = PSO3_File_LoadCached,
    K_File_LoadTo = PSO3_File_Read_8004D528, K_strncmp = SDK_strncmp, K_GetCollisionOwner = PSO3_GetGlobal58B8,
    K_Array_InsertStride18 = PSO3_Array_InsertStride18, K_Report = PSO3_Nop, K_Mode_StubbedModeFlag = PSO3_Mode_StubbedModeFlag,
    K_Scene_GetId = PSO3_Scene_GetCurrentSub_8011BAB0, K_SysAlloc2 = PSO3_SysAlloc2_8002C6BC, K_SysFree = PSO3_SysFreeIfNotNull_8002C674,
    K_File_SetCurrentDir = PSO3_File_SetCurrentDir, K_Motion_Release = PSO3_TBinModel_Release, K_Scene_Current = PSO3_Scene_GetCurrentSceneObj,
    K_Area_GetDoorDatInfo = PSO3_Area_GetDoorDatInfo, K_Area_GetMapFileList = PSO3_Area_GetMapFileList, K_ADXF_Open = SDK_ADXF_Open,
    K_ADXF_Close = SDK_ADXF_Close, K_SysAlloc = PSO3_SysAlloc_8002C654, K_TBinModel_Ctor = PSO3_TBinModel_CtorLoadLists;

/* file-name suffix strings in the game data */
#define SUFFIX_T_REL G_SUFFIX_T_REL  /* "t.rel" */
#define SUFFIX_TAM G_SUFFIX_TAM  /* ".tam" */
#define SUFFIX_N_REL G_SUFFIX_N_REL  /* "n.rel" */
#define SUFFIX_C_REL G_SUFFIX_C_REL  /* "c.rel" */
#define SUFFIX_B_BIN_STUBBED G_SUFFIX_B_BIN_STUBBED  /* stubbed-mode b.bin suffix */
#define SUFFIX_B_BIN G_SUFFIX_B_BIN  /* "b.bin" */
#define SUFFIX_TAM_STUBBED G_SUFFIX_TAM_STUBBED  /* stubbed-mode tam suffix */
#define SUFFIX_MOTION G_SUFFIX_MOTION  /* scene motion file suffix */
#define SUFFIX_MOTION_TEX_STUBBED G_SUFFIX_MOTION_TEX_STUBBED  /* stubbed-mode texture file suffix */
#define SUFFIX_MOTION_TEX G_SUFFIX_MOTION_TEX  /* texture file suffix */

/* Scene-loader globals, as offsets from r13 (small data area) */
enum {
    SCN_TREL_FILE = -0x5390, SCN_TREL_BUFFER = -0x5358, SCN_TREL_CAPACITY = -0x5344,   /* "<name>t.rel" */
    SCN_TAM_BUFFER = -0x535C, SCN_TAM_CAPACITY = -0x5348,                               /* "<name>.tam" */
    SCN_NREL_BUFFER = -0x5364, SCN_NREL_CAPACITY = -0x5350, SCN_NREL_VALUE = -0x5378,   /* "<name>n.rel" */
    SCN_COLL_FILE = -0x5D58, SCN_COLL_BUFFER = -0x5360, SCN_COLL_CAPACITY = -0x534C,    /* "<name>c.rel" */
    SCN_BBIN_BUFFER = -0x5340, SCN_BBIN_SIZE = -0x533C,                                 /* "<name>b.bin" */
    SCN_MOTION_MODEL = -0x530C, SCN_MOTION_UNUSED_FLAG = -0x5310, SCN_MOTION_HAS_FILE = -0x5308,
    SCN_MOTION_LOADED = -0x79B0, SCN_MOTION_DIR_SET = -0x5300, SCN_MOTION_DIR = -0x5304,
    SCN_CAMREL_BUFFER = -0x4350, SCN_CAMREL_FILE = -0x434C
};

/* Card-wheel table (same names as sys/sys_init_123.c): 0x18 rank lists of 0x64 bytes from +0x16C, halfword count at +2 of each */
enum {
    CARDWHEEL_RANK_TABLE = 0x16C, CARDWHEEL_RANK_COUNT = 0x16E, CARDWHEEL_RANK_STRIDE = 0x64, CARDWHEEL_ENTRY_STRIDE = 0x70,
    GAME_STATE_MAP_NUMBER = 0xA   /* s8 map number of the battle */
};

/* Stack slots of Stage_LoadSceneMotion */
enum {
    STK_MOTION_NAME_PTR = 0x8, STK_ZERO_0C = 0xC, STK_TEX_NAME_PTR = 0x10, STK_ZERO_14 = 0x14,
    STK_DOOR_AREA = 0x18, STK_DOOR_INDEX = 0x1C, STK_MOTION_NAME = 0x24, STK_TEX_NAME = 0x44
};

/* the frame and the callee-saved registers an stw / stmw at `offset` writes */
static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset) {
    const u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, ctx->gpr[r]);
    return sp;
}

/* Reload paths share the scene's owned pointer/capacity pairs (capacity - 0x14
 * is its pointer). Larger mod files grow the allocation before any file write. */
static int fits(CPUState* ctx, u32 sp, u32 name, u32 suffix, s32 limit) {
    guest_call(ctx, K_BuildAssetFileName, sp + 8, name, suffix);
    const s32 size = (s32)guest_call(ctx, K_File_GetSize, sp + 8);
    if (getenv("PSO_SCENE_BUFFER_LOG")) fprintf(stderr,"[scene buffer] reload %X size %d capacity %u\n",(unsigned)limit,size,g_u32(ctx,SMALL_DATA(limit)));
    if (size <= 0) return 0;
    if (size <= (s32)g_u32(ctx, SMALL_DATA(limit))) return 1;
    const u32 want = scene_buffer_want(ctx, size, 0);
    if (!want) return 0;
    /* A lobby switch reuses these buffers. Grow before writing, and retain the
     * old allocation on failure. The caller replaces its loaded-file alias. */
    const u32 old = g_u32(ctx, SMALL_DATA(limit - 0x14));
    const u32 buffer = scene_buffer_alloc(ctx, want);
    if (getenv("PSO_SCENE_BUFFER_LOG")) fprintf(stderr,"[scene buffer] grow %X %u -> %08X\n",(unsigned)limit,want,buffer);
    if (!buffer) return 0;
    if (old) guest_call(ctx, K_SysFree, old);
    g_w32(ctx, SMALL_DATA(limit - 0x14), buffer);
    g_w32(ctx, SMALL_DATA(limit), want);
    return 1;
}

/** 8011ECAC PSO3_Stage_LoadTRel. r3 base name: "<name>t.rel" (803F0408) into the buffer at r13-0x5358 when
 * it fits the limit at r13-0x5344; the loaded file at r13-0x5390 (0 when there is no buffer). */
void port_Stage_LoadTRel(CPUState* ctx) {
    const u32 name = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30);
    if (fits(ctx, sp, name, SUFFIX_T_REL, SCN_TREL_CAPACITY)) {
        const u32 buffer = g_u32(ctx, SMALL_DATA(SCN_TREL_BUFFER));
        g_w32(ctx, SMALL_DATA(SCN_TREL_FILE), buffer ? guest_call(ctx, K_File_LoadCached, sp + 8, buffer) : 0);
    }
    port_frame_leave(ctx, 0x30);
}

/** 8011ED14 PSO3_Asset_LoadTamFile. r3 base name: "<name>.tam" (803F0410) into the buffer at r13-0x535C when it
 * fits the limit at r13-0x5348; with no buffer the pointer is cleared. */
void port_Asset_LoadTamFile(CPUState* ctx) {
    const u32 name = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30);
    if (fits(ctx, sp, name, SUFFIX_TAM, SCN_TAM_CAPACITY)) {
        const u32 buffer = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR_ON);
        if (buffer) guest_call(ctx, K_File_LoadTo, sp + 8, buffer);
        else g_w32(ctx, G_GAME_ANIM_SCRIPT_MGR_ON, 0);
    }
    port_frame_leave(ctx, 0x30);
}

/** 8011ED78 PSO3_Stage_LoadNRel. r3 base name: "<name>n.rel" (803F0418), the render REL, into the buffer at
 * r13-0x5364 when it fits (limit r13-0x5350); the file at r13-0x5394. Its first four bytes pick a value from
 * the {name, value} table at 80455540 (r13-0x5378, -1 when none matches). */
void port_Stage_LoadNRel(CPUState* ctx) {
    const u32 name = ctx->gpr[3], old31 = ctx->gpr[31], sp = frame(ctx, 0x30, 31, 0x2C);
    g_w32(ctx, G_GAME_ANIM_SCRIPT_MGR, 0);
    g_w32(ctx, SMALL_DATA(SCN_NREL_VALUE), (u32)-1);
    if (fits(ctx, sp, name, SUFFIX_N_REL, SCN_NREL_CAPACITY)) {
        const u32 buffer = g_u32(ctx, SMALL_DATA(SCN_NREL_BUFFER));
        if (buffer) g_w32(ctx, G_GAME_ANIM_SCRIPT_MGR, guest_call(ctx, K_File_LoadCached, sp + 8, buffer));
    }
    if (g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR)) {
        for (u32 e = G_RENDER_TABLE; g_u32(ctx, e); e += 8) {
            ctx->gpr[31] = e;
            if (guest_call(ctx, K_strncmp, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR), g_u32(ctx, e), 4) == 0) {
                g_w32(ctx, SMALL_DATA(SCN_NREL_VALUE), g_u32(ctx, e + 4));
                break;
            }
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8011EE38 PSO3_TScene_LoadCollision. r3 base name: "<name>c.rel" (803F0420) into the buffer at r13-0x5360
 * when it fits (limit r13-0x534C); the file at r13-0x5D58. Its first word goes to the collision owner's
 * table (Array_InsertStride18); a failed load or missing owner is reported (803F0428). */
void port_TScene_LoadCollision(CPUState* ctx) {
    const u32 name = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30);
    if (fits(ctx, sp, name, SUFFIX_C_REL, SCN_COLL_CAPACITY)) {
        const u32 buffer = g_u32(ctx, SMALL_DATA(SCN_COLL_BUFFER));
        if (!buffer) {
            g_w32(ctx, SMALL_DATA(SCN_COLL_FILE), 0);
        } else {
            const u32 file = guest_call(ctx, K_File_LoadCached, sp + 8, buffer);
            g_w32(ctx, SMALL_DATA(SCN_COLL_FILE), file);
            if (file && guest_call(ctx, K_GetCollisionOwner)) {
                const u32 owner = guest_call(ctx, K_GetCollisionOwner);
                guest_call(ctx, K_Array_InsertStride18, owner, g_u32(ctx, g_u32(ctx, SMALL_DATA(SCN_COLL_FILE))));
            } else {
                ctx->cr &= ~(0x80000000u >> 6);
                guest_call(ctx, K_Report, G_STR_TSCENE_CANNOT_LOAD_COLLISION_DATA);
            }
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* Stage_LoadBBin / Stage_LoadTam: retain the original lobby minimum for stock
 * files, with actual-size allocation for larger files. Term owns the same pair. */
static void load_owned(CPUState* ctx, u32 sp, s32 size, u32 scene, s32 ptr, s32 len) {
    const u32 want = scene_buffer_want(ctx, size, scene == 0xF ? 0x100u : 0);
    if (!want) return;
    const u32 p = scene_buffer_alloc(ctx, want);
    g_w32(ctx, SMALL_DATA(ptr), p);
    if (!p) return;
    guest_call(ctx, K_File_LoadTo, sp + 8, p);
    g_w32(ctx, SMALL_DATA(len), want);
}

/** 8011F208 PSO3_Stage_LoadBBin. r3 base name: "<name>b.bin" (803F0464 in the stubbed mode, else 803F046C)
 * into a new buffer (r13-0x5340, size r13-0x533C). */
void port_Stage_LoadBBin(CPUState* ctx) {
    const u32 name = ctx->gpr[3], old31 = ctx->gpr[31], sp = frame(ctx, 0x30, 31, 0x2C);
    ctx->gpr[31] = name;
    g_w32(ctx, SMALL_DATA(SCN_BBIN_BUFFER), 0);
    g_w32(ctx, SMALL_DATA(SCN_BBIN_SIZE), 0);
    const u32 suffix = guest_call(ctx, K_Mode_StubbedModeFlag) == 1 ? SUFFIX_B_BIN_STUBBED : SUFFIX_B_BIN;
    guest_call(ctx, K_BuildAssetFileName, sp + 8, name, suffix);
    const s32 size = (s32)guest_call(ctx, K_File_GetSize, sp + 8);
    ctx->gpr[31] = (u32)size;
    load_owned(ctx, sp, size, guest_call(ctx, K_Scene_GetId), SCN_BBIN_BUFFER, SCN_BBIN_SIZE);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8011F2F4 PSO3_Stage_LoadTam. r3 base name: "<name><803F0474>" in the stubbed mode when it exists, else
 * "<name>.tam" (803F0410), into a new buffer (r13-0x535C, size r13-0x5348). */
void port_Stage_LoadTam(CPUState* ctx) {
    const u32 name = ctx->gpr[3], old[3] = {ctx->gpr[29], ctx->gpr[30], ctx->gpr[31]};
    const u32 sp = frame(ctx, 0x40, 29, 0x34);
    ctx->gpr[29] = name;
    const u32 scene = guest_call(ctx, K_Scene_GetId);
    ctx->gpr[31] = scene;
    g_w32(ctx, G_GAME_ANIM_SCRIPT_MGR_ON, 0);
    g_w32(ctx, SMALL_DATA(SCN_TAM_CAPACITY), 0);
    s32 size = 0;
    ctx->gpr[30] = 0;
    if (guest_call(ctx, K_Mode_StubbedModeFlag) == 1) {
        guest_call(ctx, K_BuildAssetFileName, sp + 8, name, SUFFIX_TAM_STUBBED);
        size = (s32)guest_call(ctx, K_File_GetSize, sp + 8);
        ctx->gpr[30] = (u32)size;
    }
    if (size <= 0) {
        guest_call(ctx, K_BuildAssetFileName, sp + 8, name, SUFFIX_TAM);
        size = (s32)guest_call(ctx, K_File_GetSize, sp + 8);
        ctx->gpr[30] = (u32)size;
    }
    load_owned(ctx, sp, size, scene, SCN_TAM_BUFFER, SCN_TAM_CAPACITY);
    ctx->gpr[29] = old[0]; ctx->gpr[30] = old[1]; ctx->gpr[31] = old[2];
    port_frame_leave(ctx, 0x40);
}

/** 8011FB84 PSO3_Stage_LoadSceneMotion. Releases the previous scene motion model (r13-0x530C), then for the
 * current area's map (Area_GetDoorDatInfo, Area_GetMapFileList) builds "<rel name><803F04A8>" (the motion
 * file) and the texture file "<rel name><803F04B0>" (stubbed mode, when it exists) or "<803F04B8>". Nothing
 * more when the texture file does not open; otherwise a TBinModel (0x444 bytes) is built from both names
 * (the motion name only when that file opens, then r13-0x5308 = 1) and stored at r13-0x530C. */
void port_Stage_LoadSceneMotion(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = frame(ctx, 0x70, 30, 0x68);
    if (g_u32(ctx, SMALL_DATA(SCN_MOTION_MODEL))) guest_call(ctx, K_Motion_Release, g_u32(ctx, SMALL_DATA(SCN_MOTION_MODEL)), 1);
    g_w32(ctx, SMALL_DATA(SCN_MOTION_UNUSED_FLAG), 0);
    g_w32(ctx, SMALL_DATA(SCN_MOTION_MODEL), 0);
    g_w32(ctx, SMALL_DATA(SCN_MOTION_HAS_FILE), 0);
    const u32 scene = guest_call(ctx, K_Scene_Current);
    if (guest_call(ctx, K_Area_GetDoorDatInfo, scene, sp + 0x18)) {
        ctx->gpr[30] = 0;
        const u32 list = guest_call(ctx, K_Area_GetMapFileList, g_u32(ctx, sp + 0x18));
        ctx->gpr[31] = list;
        guest_call(ctx, K_BuildAssetFileName, sp + 0x24, g_u32(ctx, list + g_u32(ctx, sp + 0x1C) * 8 + 4), SUFFIX_MOTION);
        if (guest_call(ctx, K_Mode_StubbedModeFlag) == 1) {
            guest_call(ctx, K_BuildAssetFileName, sp + 0x44, g_u32(ctx, list + g_u32(ctx, sp + 0x1C) * 8 + 4), SUFFIX_MOTION_TEX_STUBBED);
            ctx->gpr[30] = guest_call(ctx, K_File_GetSize, sp + 0x44);
        }
        if ((s32)ctx->gpr[30] <= 0)
            guest_call(ctx, K_BuildAssetFileName, sp + 0x44, g_u32(ctx, list + g_u32(ctx, sp + 0x1C) * 8 + 4), SUFFIX_MOTION_TEX);
        const u32 tex = guest_call(ctx, K_ADXF_Open, sp + 0x44, 0);
        if (tex) {
            g_w32(ctx, sp + 0x10, sp + 0x44);
            guest_call(ctx, K_ADXF_Close, tex);
            const u32 motion = guest_call(ctx, K_ADXF_Open, sp + 0x24, 0);
            if (motion) {
                g_w32(ctx, sp + 8, sp + 0x24);
                g_w32(ctx, SMALL_DATA(SCN_MOTION_HAS_FILE), 1);
                guest_call(ctx, K_ADXF_Close, motion);
            } else {
                g_w32(ctx, sp + 8, 0);
            }
            g_w32(ctx, sp + 0x14, 0);
            g_w32(ctx, sp + 0xC, 0);
            u32 model = guest_call(ctx, K_SysAlloc, 0x444);
            if (model) model = guest_call(ctx, K_TBinModel_Ctor, model, 1, sp + 0x10, sp + 8, 0, 0, 0);
            g_w32(ctx, SMALL_DATA(SCN_MOTION_MODEL), model);
            g_w32(ctx, SMALL_DATA(SCN_MOTION_LOADED), 1);
        }
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x70);
}

/** 8011FAEC PSO3_Stage_LoadSceneMotion_Thunk: Stage_LoadSceneMotion in the directory at r13-0x5304
 * (803F04A0, set on first use), then back to the default directory (r2-0x6618). */
void port_Stage_LoadSceneMotion_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (g_s8(ctx, SMALL_DATA(SCN_MOTION_DIR_SET)) == 0) {
        g_w8(ctx, SMALL_DATA(SCN_MOTION_DIR_SET), 1);
        g_w32(ctx, SMALL_DATA(SCN_MOTION_DIR), G_STR_SCENE);
    }
    guest_call(ctx, K_File_SetCurrentDir, g_u32(ctx, SMALL_DATA(SCN_MOTION_DIR)));
    guest_call(ctx, PSO3_Stage_LoadSceneMotion);
    guest_call(ctx, K_File_SetCurrentDir, ctx->gpr[2] - 0x6618u);
    port_frame_leave(ctx, 0x10);
}

/** 80251DE0 PSO3_Stage_LoadCameraRel. The camera REL named by the battle's map number (signed byte at
 * 804EBF68+0xA, through the switch table at 8047D368; out of range gives the default name 8041ABE0) is
 * loaded into a new buffer (r13-0x4350, the previous one freed); the file at r13-0x434C. */
void port_Stage_LoadCameraRel(CPUState* ctx) {
    static const s32 names[17] = {-0x5420, -0x5410, -0x5400, -0x53EC, -0x53D8, -0x53C4, -0x53B0, -0x53A0, -0x5390,
                                  -0x537C, -0x536C, -0x535C, -0x534C, -0x533C, -0x532C, -0x531C, -0x530C};
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    frame(ctx, 0x10, 30, 0x8);
    const s32 map = g_s8(ctx, G_GAME_STATE + GAME_STATE_MAP_NUMBER);
    u32 path = 0x80420000u + (u32)names[0];
    if ((u32)map <= 0x12) {
        const u32 target = g_u32(ctx, G_SWITCHDATA_D_D368 + (u32)map * 4);
        path = 0x80420000u + (u32)names[(target - 0x80251E20u) / 16];
    }
    ctx->gpr[31] = path;
    const s32 size = (s32)guest_call(ctx, K_File_GetSize, path);
    ctx->gpr[30] = (u32)size;
    if (size > 0) {
        if (g_u32(ctx, SMALL_DATA(SCN_CAMREL_BUFFER))) {
            guest_call(ctx, K_SysFree, g_u32(ctx, SMALL_DATA(SCN_CAMREL_BUFFER)));
            g_w32(ctx, SMALL_DATA(SCN_CAMREL_BUFFER), 0);
        }
        const u32 buffer = guest_call(ctx, K_SysAlloc2, (u32)size);
        g_w32(ctx, SMALL_DATA(SCN_CAMREL_BUFFER), buffer);
        g_w32(ctx, SMALL_DATA(SCN_CAMREL_FILE), guest_call(ctx, K_File_LoadCached, path, buffer));
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* ---- file plumbing and stage tables (section 1.6, P2) ---- */

/** 8004BF2C PSO3_Mem_ZeroThunkK: clears the 16-byte current-directory name at 804978D8. */
void port_Mem_ZeroThunkK(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, SDK_memset, G_FILE_CURRENT_DIR_NAME, 0, 0x10);
    port_frame_leave(ctx, 0x10);
}

/** 8004BECC PSO3_File_SetCurrentDir. r3 directory: copied (16 bytes) to 804978D8; when it equals the name
 * at r2-0x7664 the copy is cleared again; then the disc directory changes to it. */
void port_File_SetCurrentDir(CPUState* ctx) {
    const u32 dir = ctx->gpr[3], old31 = ctx->gpr[31];
    frame(ctx, 0x10, 31, 0xC);
    ctx->gpr[31] = dir;
    guest_call(ctx, SDK_strncpy, G_FILE_CURRENT_DIR_NAME, dir, 0x10);
    if (guest_call(ctx, K_strncmp, dir, ctx->gpr[2] - 0x7664u, 0x10) == 0)
        guest_call(ctx, PSO3_Mem_ZeroThunkK);
    guest_call(ctx, PSO3_Dvd_ChangeDirWrapper, dir);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8038D5EC PSO3_Dvd_ChangeDirWrapper: DVDChangeDir(r3), returns 0. */
void port_Dvd_ChangeDirWrapper(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, SDK_DVDChangeDir, ctx->gpr[3]);
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 8004CBEC PSO3_File_LoadCached. r3 name, r4 buffer: loads the file into the buffer through a stack file
 * entry (8004D3D8); a REL is relocated (8004D334, whose result is returned); 0 when nothing loaded. */
void port_File_LoadCached(CPUState* ctx) {
    const u32 name = ctx->gpr[3], buffer = ctx->gpr[4], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = frame(ctx, 0x50, 30, 0x48);
    ctx->gpr[30] = name; ctx->gpr[31] = buffer;
    guest_call(ctx, PSO3_Object_CtorThunk26, sp + 8);                                 /* FileEntry_Ctor */
    const s32 size = (s32)guest_call(ctx, K_File_LoadTo, name, buffer);
    u32 result = 0;
    if (size > 0) {
        g_w32(ctx, sp + 0x28, (u32)size);
        g_w32(ctx, sp + 0x24, buffer);
        result = guest_call(ctx, PSO3_RelFile_ApplyRelocations, sp + 8);                    /* RelFile_ApplyRelocations */
        ctx->gpr[31] = result;
    }
    guest_call(ctx, PSO3_TFileEntry_Dtor, sp + 8, (u32)-1);                        /* FileEntry_Dtor */
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/** 8028B948 PSO3_Stage_GetRecordPtr. r3 table, r5 group (0..0x17), r6 entry: the 0x70-byte record
 * 80425360 + 0x70 * lookup(group's list at +0x16C + 0x64 * group, r6), or 0 when out of range (r6 must
 * be below the group's count, a signed half at +0x16E). */
void port_Stage_GetRecordPtr(CPUState* ctx) {
    const u32 table = ctx->gpr[3];
    const s32 group = (s32)ctx->gpr[5], entry = (s32)ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    u32 result = 0;
    ctx->gpr[7] = table;
    if (group >= 0 && group < 0x18) {
        const u32 off = (u32)group * CARDWHEEL_RANK_STRIDE;
        if (entry < (s32)(int16_t)mem_read16(ctx, table + off + CARDWHEEL_RANK_COUNT))
            result = G_COMDECK_TABLE + guest_call(ctx, PSO3_Record_GetField4, table + off + CARDWHEEL_RANK_TABLE, (u32)entry) * CARDWHEEL_ENTRY_STRIDE;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/** 801200C8 PSO3_Area_GetDoorDatInfo: TableA7d38_GetTriple(r3, r4). */
void port_Area_GetDoorDatInfo(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TableA7d38_GetTriple, ctx->gpr[3], ctx->gpr[4]);
    port_frame_leave(ctx, 0x10);
}

/* Array fields (named in readability round 3). */
enum {
    ARRAY_RECORD_PTRS = 0x1C,   /* first of the record address slots, 0-terminated */
};

/** 8009E694 PSO3_Array_InsertStride18. r3 owner, r4 list of 0x18-byte records ending at a 0 word: their
 * addresses go to owner+0x1C onward, then a 0 terminator. */
void port_Array_InsertStride18(CPUState* ctx) {
    u32 to = ctx->gpr[3] + ARRAY_RECORD_PTRS, at = ctx->gpr[4];
    while (g_u32(ctx, at)) { g_w32(ctx, to, at); to += 4; at += 0x18; }
    g_w32(ctx, to, 0);
    ctx->gpr[3] = to; ctx->gpr[4] = at; ctx->gpr[0] = 0;
}
