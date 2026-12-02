/* Batch55: scene/area plumbing, fog/light objects, warps and doors, stage and set-data loaders, character-creation scene
 * setup - reached in online_warps_teleporters / language_switching / character_Creation (pso_ep3_ports_batch55.md). */
#include "port.h"
#include "scene_buffer.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* r13 small-data globals (SMALL_DATA(name)); names as in the other port files that use the same global. */
enum {
    SD_SLOT_PRESENT = -0x43E0,   /* byte array: slot seen in the lobby */
    SD_ONLINE_FLAG_COPY = -0x4403,
    SD_ONLINE_FLAG = -0x4404,   /* flag byte, copied to SD_ONLINE_FLAG_COPY */
    SD_TABLE_SRC_B = -0x4A48,   /* second global source table (word-select header) */
    SD_TABLE_SRC_A = -0x4A4C,   /* first global source table (word-select header) */
    TEXTTBL_MODE = -0x4A70,   /* the font mode 0..4 */
    LAYER_PARENT_NET = -0x5068,   /* parent of the two network-entry screens */
    TOBJECT_PARENT = -0x506C,   /* parent object handed to TObject constructors */
    DATABUF_521C = -0x521C,   /* buffer, freed with SysFreeIfNotNull */
    DATAHEAP_525C = -0x525C,   /* system heap object */
    AREAEVT_TABLE = -0x52F0,   /* -> table of {-> sub-table, count} (8 bytes each), indexed by area */
    MAPIND_SIZE = -0x5334,   /* map-index file size */
    MAPIND_BUFFER = -0x5338,   /* map-index file buffer */
    SCN_BBIN_SIZE = -0x533C,
    SCN_BBIN_BUFFER = -0x5340,
    TREL_SIZE = -0x5344,   /* t.rel size */
    SCN_TAM_CAPACITY = -0x5348,
    SCN_COLL_CAPACITY = -0x534C,
    NREL_SIZE = -0x5350,   /* .nrel size */
    TREL_BUFFER = -0x5358,   /* t.rel buffer */
    SCN_COLL_BUFFER = -0x5360,
    NREL_BUFFER = -0x5364,   /* .nrel buffer */
    SD_SCENE_NODE_CB = -0x5370,   /* optional per-node end callback */
    SD_SCENE_POSE_CB = -0x5374,   /* optional pose callback */
    NREL_TYPE = -0x5378,   /* type looked up from the file tag (-1 none) */
    SD_SCENE_NODE_MODE = -0x5380,   /* node filter mode */
    STAGE_MAP_INDEX = -0x5398,   /* index into the map file list */
    SD_RADAR_ENABLED = -0x5434,   /* radar switched on */
    RADAR_CORE_INSTANCE = -0x5438,   /* the TRaderMapCore instance */
    SD_RADAR_MODE = -0x543C,   /* view mode: 0 corner, 1 full screen, 2 map only */
    SD_RADAR_ICON_COUNT = -0x5448,   /* map icons queued this frame */
    SD_RADAR_AREA_LIST = -0x5450,   /* revealed-area list: +0 entries, +4 texture list, +8 count */
    SD_CARD_LOBBY_FLAG = -0x55F0,   /* s16: 1 = enter the card lobby */
    LG_MENU_MODE = -0x597C,
    SD_ITEMLOAD_BITS = -0x5B08,   /* bit set cleared at init */
    RECORD_COUNTS = -0x5B28,   /* per slot: record count */
    RECORD_LISTS = -0x5B2C,   /* per slot: 0x24-byte record list */
    SD_FOG_ENTRIES = -0x5BD8,   /* the loaded fog table (read target of the fog file) */
    SCN_COLL_FILE = -0x5D58,
    LOAD_FADE_MODE = -0x5E2C,   /* load mode: 0 or 1 creates the fade object */
    LOAD_CTRL_GLOBAL_B = -0x5E30,   /* cleared by the destructor */
    CURRENT_DIR_PTR = -0x79C0,   /* directory the stage files are read from */
    SD_DOORREC_COUNT = -0x5240,   /* number of door records (SetData_LoadDoorDat) */
    SD_DOORREC_BUFFER = -0x5244,   /* door record buffer (DOORREC_SIZE bytes each) */
    SD_SETENEMY_COUNT = -0x5248,   /* enemy set record count */
    SD_SETENEMY_BUFFER = -0x524C,   /* enemy set records (SETENEMY_SIZE bytes each) */
    SD_SETOBJ_COUNT = -0x5250,   /* object set record count */
    SD_SETOBJ_BUFFER = -0x5254,   /* object set records */
    SD_SET_SCENE = -0x5264,   /* scene index the set data was loaded for */
};

/* TFogCtrl object fields (self = the fog controller; it holds 4 fog entries of FOG_ENTRY_SIZE bytes each). */
enum {
    FOG_VTABLE_PTR = 0x00,        /* first word, set from the small-data class pointer */
    FOG_FIELD_1C = 0x1C,          /* cleared by the ctor */
    FOG_STATE = 0x20,             /* 0 idle, 1 swap, 2 start a blend, 3 blending (cleared by the ctor) */
    FOG_VTABLE = 0x18,            /* VTABLE_TFogCtrl */
    FOG_ENTRY_BASE = 0x24,        /* first of the 4 inline entries (entry k at FOG_ENTRY_BASE + k * FOG_ENTRY_SIZE) */
    FOG_ENTRY_FLAG = 0x40,        /* inside an entry as seen through the active pointer: the value compared by SetEntry */
    FOG_ENTRY_STATE = 0x64 - 0x24,/* inside an entry: cleared by the ctor */
    FOG_ENTRY_PARAM = 0x68 - 0x24,/* inside an entry: f32, set from the constant pool */
    FOG_ENTRIES = 0x174,          /* u32[]: pointers to the fog entries */
    FOG_CURRENT = 0x184,          /* the current entry index */
    FOG_REQ_FROM = 0x19C, FOG_REQ_TO = 0x1A0, FOG_REQ_FINAL = 0x1A4,   /* requested blend (cleared by the ctor) */
    FOG_FIELD_1A8 = 0x1A8,        /* cleared by the ctor */
    FOG_BLEND_FROM = 0x1AC, FOG_BLEND_TO = 0x1B0, FOG_BLEND_FINAL = 0x1B4,
    FOG_BLEND_T = 0x1B8,          /* f32 blend position 0..1 */
    FOG_BLEND_RATE = 0x1BC,       /* f32 blend step per frame */
    FOG_FIELD_1C0 = 0x1C0,        /* cleared by the ctor */
    FOG_INDEX = 0x1C4             /* slot index in the global 4-slot table */
};
#define FOG_ENTRY_SIZE 0x54
#define FOG_SLOT_COUNT 4

/* Common object layout (all TObject-derived objects). */
enum {
    TOBJ_NEXT = 0xC,              /* next sibling, 0 at the end */
    TOBJ_CHILD = 0x14,            /* first child */
    FOBJ_POS = 0x38,              /* f32[3]: world position (field objects) */
    OBJ_VTABLE = 0x18,            /* pointer to the class vtable */
    VT_INIT = 0x1C,               /* vtable slot: virtual init (called from the ctor) */
    VT_CLEANUP = 0x38,            /* vtable slot: virtual cleanup (called from the dtors) */
    VT_SETUP_SPAWN = 0x13C        /* vtable slot of a spawned set object: setup from its set record */
};

/* TObjCardCityDoor_Closed */
enum { CITYDOOR_UI_OBJECT = 0xB0 };   /* UI object, marked for delete by the dtor */
#define CARDCITYDOOR_BASE_VTABLE G_VTABLE_CITYDOOR_BASE   /* vtable the base destructor body sets */

/* TObjLight and the global light parameter block (G_GAME_LIGHT_PARAMS) */
enum {
    LIGHT_COLOR_IN = 0x68,        /* vec3 (+0x68, +0x6C, +0x70) */
    LIGHT_ID = 0x90,              /* s16 from the parameter block +8 */
    LIGHT_FIELD_9C = 0x9C,        /* cleared by the ctor */
    LIGHT_RGBA = 0xBC,            /* RGBA copied from the light parameters */
    LIGHT_VEC = 0xD8,             /* vec3 copied from the light parameters */
    LIGHT_DIR_OUT = 0xE4,         /* vec3 (+0xE4, +0xE8, +0xEC) */
    LIGHT_FIELD_F0 = 0xF0,        /* f32, set to 0.5 by the ctor */
    LIGHT_COLOR_OUT = 0xF4,       /* vec3 (+0xF4, +0xF8, +0xFC) */
    LIGHTPARAM_VEC = 0xC,         /* vec3 inside the global light parameters */
    LIGHTPARAM_RGBA = 0x24        /* RGBA inside the global light parameters */
};
#define LIGHT_ZERO_LENGTH (GUEST_R2 - 0x6EA0)   /* f32 0.0: a direction of this length is not normalised */
#define LIGHT_F32_0_5 (GUEST_R2 - 0x6B28)       /* f32 0.5 */
#define LIGHT_F32_0_0 (GUEST_R2 - 0x6B34)       /* f32 0.0 */

/* TObjWarpBase / TObjAreaWarp */
enum {
    WARP_SOURCE_AREA = 0x84,      /* area id taken from the set data */
    WARP_F_AC = 0xAC,             /* f32, set to 10.0 by the base ctor */
    WARP_FIELD_B0 = 0xB0,         /* cleared by the base ctor */
    WARP_SUBOBJ = 0xB4,           /* sub object (TObjFieldBase_Create) */
    WARP_FIELD_B8 = 0xB8,         /* u16, set to 0xFFFF by the base ctor */
    WARP_AREA_ID = 0xBC,          /* TObjAreaWarp: target area id */
    WARP_WINDOW = 0xC0            /* TObjAreaWarp: draw-line window, closed by the dtor */
};
#define WARP_F32_10_0 (GUEST_R2 - 0x6A30)       /* f32 10.0 */

/* TOptionScene */
enum {
    OPTION_FIELD_1C = 0x1C, OPTION_FIELD_1E = 0x1E, OPTION_FIELD_20 = 0x20,
    OPTION_WINDOW = 0x24,         /* TWindowOptionCtrl */
    OPTION_FIELD_28 = 0x28, OPTION_FIELD_2C = 0x2C
};
#define OPTION_SCENE_VTABLE G_OPTION_SCENE_VTABLE

/* TObjPlayer fields used by SnapToFloorAt / the tec luker */
enum {
    PLAYER_FLOOR_F = 0x3C,        /* f32 copied from the floor data */
    PLAYER_POS = 0x38,            /* position vec3 */
    PLAYER_COLL_BUF = 0x120,      /* collision query buffer */
    PLAYER_FLOOR_INFO = 0x2B0,    /* pointer to the collision info (+0x10 f32 height offset) */
    PLAYER_FLOOR_BITS = 0x360,    /* bit set describing the floor kind */
    PLAYER_FLOOR_VEC = 0x380,     /* vec copied from the floor data */
    PLAYER_FLOOR_VEC2 = 0x410,    /* second vec copied from the floor data */
    PLAYER_SCENE_HALF = 0x830,    /* s16 scene object the player is in */
    PLAYER_F838 = 0x838
};
/* floor record found by csnVectorUnderUseBuffer: +0 flags, +4 -> floor data */
enum {
    FLOOR_FLAGS = 0, FLOOR_DATA = 4,
    FLOOR_FLAG_01 = 0x01, FLOOR_FLAG_02 = 0x02, FLOOR_FLAG_04 = 0x04, FLOOR_FLAG_08 = 0x08, FLOOR_FLAG_10 = 0x10,
    FLOORDATA_F4 = 4, FLOORDATA_VEC_C = 0xC, FLOORDATA_VEC_1C = 0x1C, FLOORDATA_VEC_38 = 0x38, FLOORDATA_VEC_54 = 0x54
};

/* entry-spawn objects (list nodes searched by FindAreaEntrySpawn) */
enum { SPAWN_NODE_NUMBER = 0x68, SPAWN_NODE_DIRECTION = 0x84 };

/* TRaderMapCore */
enum {
    RADAR_MODEL_TABLE = 0x90,     /* model table passed to GetMapModel; also set to 0x3C by the ctor */
    RADAR_ENTRY_X = 0x94, RADAR_ENTRY_Y = 0x98, RADAR_ENTRY_Z = 0x9C, RADAR_ENTRY_A0 = 0xA0,
    RADAR_ENTRY_A4 = 0xA4, RADAR_ENTRY_AA = 0xAA,
    RADAR_F134 = 0x134, RADAR_F140 = 0x140, RADAR_F144 = 0x144, RADAR_F150 = 0x150,
    RADAR_VIEW_W = 0x160, RADAR_VIEW_H = 0x164, RADAR_F168 = 0x168, RADAR_F16C = 0x16C, RADAR_F170 = 0x170,
    RADAR_F174 = 0x174,
    RADAR_MODEL_IDX2 = 0x178, RADAR_MODEL_IDX0 = 0x17C, RADAR_MODEL_IDX1 = 0x180,
    RADAR_F184 = 0x184, RADAR_F188 = 0x188, RADAR_F18C = 0x18C, RADAR_F190 = 0x190, RADAR_FLAGS = 0x194,
    RADAR_F198 = 0x198, RADAR_F19C = 0x19C, RADAR_F1A0 = 0x1A0
};
#define RADAR_RECORD_BASE G_RADAR_RECORD_BASE   /* three 0x28-byte records */
#define RADAR_RECORD_SIZE 0x28
#define RADAR_ENTRY_SIZE 0x28
#define RADAR_FLAGS_DEFAULT 0x00800810u
#define RADAR_F32_M1_0 (GUEST_R2 - 0x66C8)  /* f32 -1.0 */
#define RADAR_F32_0_0 (GUEST_R2 - 0x6708)   /* f32 0.0 */
#define RADAR_F32_22_0 (GUEST_R2 - 0x66D0)  /* f32 22.0 */
#define RADAR_F32_500_0 (GUEST_R2 - 0x669C) /* f32 500.0 */
#define RADAR_F32_640_0 (GUEST_R2 - 0x6704) /* f32 640.0 */
#define RADAR_F32_480_0 (GUEST_R2 - 0x6700) /* f32 480.0 */
#define RADAR_F32_544_0 (GUEST_R2 - 0x668C) /* f32 544.0 */
#define RADAR_F32_140_0 (GUEST_R2 - 0x6688) /* f32 140.0 */
#define RADAR_F32_0_8 (GUEST_R2 - 0x66A4)   /* f32 0.8 */

/* animation script manager (G_GAME_ANIM_SCRIPT_MGR) and its MapInd0 group tables */
enum {
    ANIMMGR_GROUP_COUNT = 8,      /* s16 */
    ANIMMGR_GROUPS = 0x10,        /* first group; groups are MAPGRP_SIZE bytes */
    ANIMMGR_TEXLIST = 0x14,       /* texture list, released by MapGvm_Term */
    MAPGRP_TABLE_A = 0x20, MAPGRP_TABLE_B = 0x24, MAPGRP_COUNT_A = 0x28, MAPGRP_COUNT_B = 0x2C,
    MAPENT_A_FLAGS = 0xC, MAPENT_B_FLAGS = 0x1C,
    MAPIND_EFFECT = 4, MAPIND_ANIM_PTR = 8, MAPIND_REC_ID = 0xC, MAPIND_BYTE_E = 0xE, MAPIND_BYTE_F = 0xF,
    MAPIND_REC_KIND = 2, MAPIND_REC_ARG3 = 3, MAPIND_REC_ARG4 = 4
};
#define MAPGRP_SIZE 0x34
#define MAPENT_A_SIZE 0x10
#define MAPENT_B_SIZE 0x20
#define MAPENT_ACTIVE 0x200u
#define MAPIND_PTR_TABLE G_MAPIND_PTR_TABLE
#define MAPIND_BYTE_TABLE G_MAPIND_BYTE_TABLE

/* per-scene set record array at 0x804A7EE8 (SETREC_SIZE bytes per scene) */
enum {
    SETREC_OBJ_COUNT = 0, SETREC_ENEMY_COUNT = 4, SETREC_OBJ_FLAGS = 8, SETREC_ENEMY_FLAGS = 0xC,
    SETREC_OBJ_IDS = 0x10, SETREC_ENEMY_IDS = 0x14,
    SETOBJ_FLAGS = 2, SETOBJ_ID = 8,
    SETENEMY_FIELD_0 = 0, SETENEMY_FLAGS = 2, SETENEMY_FIELD_4 = 4, SETENEMY_ID = 0xA,
    SETENEMY_FIELD_C = 0xC, SETENEMY_FIELD_E = 0xE, SETENEMY_OBJECT = 0x44,
    SPAWN_FIELD_28 = 0x28, SPAWN_FIELD_2A = 0x2A, SPAWN_FIELD_2C = 0x2C, SPAWN_SETREC = 0x80
};
#define SETREC_BASE G_PRIO_ENTRIES
#define SETREC_SIZE 0x18
#define SETOBJ_SIZE 0x44
#define SETENEMY_SIZE 0x48
#define DOORREC_SIZE 0x44

/* area reference (G_AREA_REF) and the per-area handler table */
enum {
    AREAREF_PREV = 0, AREAREF_CUR = 4, AREAREF_NEXT = 0xC, AREAREF_PARAM = 0x10, AREAREF_NEXT_PARAM = 0x18,
    AREA_HANDLER_ENTER = 4, AREA_HANDLER_LEAVE = 8
};
#define AREA_HANDLER_TABLE G_AREA_HANDLER_TABLE
#define AREA_HANDLER_SIZE 0xC


/** 8001A120 PSO3_Scene_InitCameraAndLoader (78 instructions). Initialises camera and view, picks the scene mode (2 = decide from the area transition direction), calls its stub, stores the mode, plays the jingle and creates the camera and load controllers. */
void port_Scene_InitCameraAndLoader(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* scene mode argument; kept in r31 like the original */
    s32 mode = (s32)ctx->gpr[3];
    ctx->gpr[31] = (u32)mode;
    /* bring up camera and view first */
    guest_call(ctx, PSO3_SysInit_Camera_Init);
    guest_call(ctx, PSO3_SysInit_View_Init);
    if ((u32)mode == 2) {
        const s32 dir = (s32)guest_call(ctx, PSO3_AreaTransition_GetDirection, G_AREA_REF /* lis -0x7fb5; addi -0x60e0 */);
        if (dir == 0) mode = 3;
        else if (dir == 1) mode = 4;
        else mode = 0;
        ctx->gpr[31] = (u32)mode;
    }
    if (mode == 2) { }
    else if (mode < 2) {
        if (mode == 0) guest_call(ctx, PSO3_Stub_Nop_FZ);
        else if (mode > 0) guest_call(ctx, PSO3_Stub_Nop_AY);
    } else if (mode < 5) {
        guest_call(ctx, PSO3_Stub_Nop_AT);
    }
    g_w32(ctx, SMALL_DATA(LOAD_FADE_MODE), (u32)mode);
    if (mode == 2) { }
    else if (mode < 2) {
        if (mode == 0) guest_call(ctx, PSO3_Jingle_PlayAcx, 0);
        else if (mode > 0) guest_call(ctx, PSO3_Jingle_PlayAcx, 3);
    } else if (mode < 5) {
        if (mode == 4) guest_call(ctx, PSO3_Jingle_PlayAcx, 2);
        else guest_call(ctx, PSO3_Jingle_PlayAcx, 1);
    }
    /* create the camera controller and the load controller (its pointer is stored and returned) */
    u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1D4);
    if (p != 0) guest_call(ctx, PSO3_TCameraCtrl_Ctor, p, g_u32(ctx, G_GAME_OBJ_ROOT_B));
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
    if (p != 0) p = guest_call(ctx, PSO3_TLoadCtrl_Ctor, p, g_u32(ctx, G_GAME_OBJ_ROOT_A));
    g_w32(ctx, SMALL_DATA(LOAD_CTRL_GLOBAL_B), p);
    ctx->gpr[3] = p;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80029B68 PSO3_Scene_CreateSceneObjects (118 instructions). Creates the per-scene object set (fog, render lists, scene, windows, radar, NPC player, switch, quest collision, guild/tec controllers). */
void port_Scene_CreateSceneObjects(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p;
    /* fog first, then the render objects (skipped when split screen is active) */
    guest_call(ctx, PSO3_Fog_InitForScene);
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) {
        p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
        if (p != 0) guest_call(ctx, PSO3_Object_CtorThunk9, p, g_u32(ctx, G_GAME_OBJ_ROOT_F), 1);
        guest_call(ctx, PSO3_Eff2DScreenLayer_Create, g_u32(ctx, G_GAME_OBJ_ROOT_F));
        p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
        if (p != 0) guest_call(ctx, PSO3_Object_CtorThunk9, p, g_u32(ctx, G_GAME_OBJ_ROOT_F), 0);
        guest_call(ctx, PSO3_Object_CreateWithCtorBig, g_u32(ctx, G_GAME_OBJ_ROOT_F));
        p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x84);
        if (p != 0) guest_call(ctx, PSO3_TDeferredRenderList_Ctor, p, g_u32(ctx, G_GAME_OBJ_ROOT_F));
        p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
        if (p != 0) guest_call(ctx, PSO3_TModelDrawQueue_Ctor, p, g_u32(ctx, G_GAME_OBJ_ROOT_F));
    }
    /* items, sky, scene, set manager and the window controllers */
    guest_call(ctx, PSO3_TItemLoad_CreateAndSpawnFloorItem);
    guest_call(ctx, PSO3_TSceneSora_Create);
    guest_call(ctx, PSO3_TScene_Create);
    guest_call(ctx, PSO3_TSetManager_Create);
    guest_call(ctx, PSO3_Scene_GetCurrentSceneObj_Thunk5);
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (p != 0) guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, p);
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xEC);
    if (p != 0) guest_call(ctx, PSO3_TWindowCtrl_Ctor, p, g_u32(ctx, G_WINDOWCTRL_OWNER));
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
    if (p != 0) guest_call(ctx, PSO3_Object_CtorThunk23, p, g_u32(ctx, G_GAME_OBJ_ROOT_E));
    guest_call(ctx, PSO3_State_SetMode1, 0);
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x30);
    if (p != 0) guest_call(ctx, PSO3_TCineCtrl_Ctor, p, g_u32(ctx, G_WINDOWCTRL_OWNER));
    /* radar, NPC player, switch and quest collision controller */
    guest_call(ctx, PSO3_TRaderMapCore_CreateIfModeVariant2);
    guest_call(ctx, PSO3_Scene_GetPlayerSceneObj);
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    if (p != 0) guest_call(ctx, PSO3_TNpcPlayer_CreateFromPlayer, p, g_u32(ctx, G_SD_TASK_PARENT_5050));
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x28);
    if (p != 0) guest_call(ctx, PSO3_TSwitch_Ctor, p, g_u32(ctx, G_WINDOWCTRL_OWNER));
    guest_call(ctx, PSO3_TQuestColCtrl_Create);
    if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xF) guest_call(ctx, PSO3_Heap_AllocThunk17);
    if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xF) {
        if ((s32)guest_call(ctx, PSO3_Area_GetVariantIndexForScene) != 0) guest_call(ctx, PSO3_Object_CreateWithClockAndAlloc);
    }
    if ((s32)guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xF) {
        u32 make = 0;
        if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0) make = 1;
        else if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x12) make = 1;
        if (make) {
            p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
            if (p != 0) guest_call(ctx, PSO3_THunterGuildSeqOnlineTask_Ctor, p, g_u32(ctx, SMALL_DATA(TOBJECT_PARENT)));
        }
    }
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
    if (p != 0) guest_call(ctx, PSO3_TTecCtrl_Ctor, p, g_u32(ctx, SMALL_DATA(TOBJECT_PARENT)));
    port_frame_leave(ctx, 0x10);
}

/** 80029D40 PSO3_SceneSys_TermAll (30 instructions). Runs the two init tables in reverse (the first only for scene subs other than 0, 0xF, 0x12) and releases the title textures when the sub is 0xF. */
void port_SceneSys_TermAll(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the first table is skipped for scene subs 0, 0xF and 0x12 */
    u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    if (sub != 0 && guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) != 0xF && guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) != 0x12)
        guest_call(ctx, PSO3_InitTable_RunReverse, G_INIT_TABLE_INGAME /* lis -0x7fbd; addi 0x5120 */, 0x18);
    guest_call(ctx, PSO3_InitTable_RunReverse, G_INIT_TABLE_COMMON /* lis -0x7fbd; addi 0x5030 */, 0xF0);
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xF) {
        guest_call(ctx, PSO3_SysInit_AdTitleTexGC_Term);
        guest_call(ctx, PSO3_TBinModel_Release_Thunk);
        guest_call(ctx, PSO3_Texture_ReleaseAndFree4);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80029E4C PSO3_SceneSys_InitAllAndSetResume (38 instructions). Sets the resume callback, runs InitAll and the load checks; returns 1 when the scene init was aborted, else 0. */
void port_SceneSys_InitAllAndSetResume(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result;
    guest_call(ctx, PSO3_Disc_SetResumeCallbackForScene);
    if (guest_call(ctx, PSO3_SceneSys_InitAll) == 0) {
        guest_call(ctx, PSO3_Scene_ResetAndClearAbort);
        result = 1;
    } else {
        guest_call(ctx, PSO3_Stub_Nop_FG);
        if (guest_call(ctx, PSO3_Scene_GetCurrentSub_Thunk11) == 0) {
            guest_call(ctx, PSO3_BinModel_CloseOrDump);
            guest_call(ctx, PSO3_Scene_ResetAndClearAbort);
            result = 1;
        } else if (guest_call(ctx, PSO3_Scene_CurrentSub_Call4ae38) == 0) {
            guest_call(ctx, PSO3_BinModel_CloseOrDump);
            guest_call(ctx, PSO3_Scene_ResetAndClearAbort);
            result = 1;
        } else {
            guest_call(ctx, PSO3_BinModel_CloseOrDump);
            if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) {
                guest_call(ctx, PSO3_Scene_ResetAndClearAbort);
                result = 1;
            } else {
                guest_call(ctx, PSO3_Scene_Reset4c0d8AndCall8fec);
                result = 0;
            }
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/** 8004AE38 PSO3_SceneInit_IsAborted_Thunk3 (31 instructions). Runs a table's callback list until one is aborted. */
void port_SceneInit_IsAborted_Thunk3(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 table = G_DESTROY_CHAIN_ALT_TABLES /* lis -0x7fbc; addi -0x7170 */;
    u32 entry = g_u32(ctx, table + index * 4);
    ctx->gpr[31] = entry;
    if (entry == 0) {
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 1;
        for (;;) {
            const u32 fn = g_u32(ctx, entry);
            ctx->gpr[30] = fn;
            if (fn == 0) { ctx->gpr[3] = 1; break; }
            if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) { ctx->gpr[3] = 0; break; }
            ctx->gpr[12] = fn; ctx->ctr = fn;
            guest_call(ctx, fn, 0);
            entry += 8;
            ctx->gpr[31] = entry;
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8004E18C PSO3_Fog_ApplyToAll (26 instructions). Calls TFogCtrl_SetEntry(entry, self, arg4) for each non-null of the 4 table entries; returns 1. */
void port_Fog_ApplyToAll(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* apply to every registered fog controller */
    ctx->gpr[27] = self; ctx->gpr[28] = arg4;
    ctx->gpr[30] = G_FOG_SLOTS;                                 /* lis -0x7fb7; addi 0x7930 */
    for (u32 i = 0; i != FOG_SLOT_COUNT; i++) {
        ctx->gpr[29] = i; ctx->gpr[31] = i * 4;
        const u32 entry = g_u32(ctx, G_FOG_SLOTS + i * 4);
        ctx->gpr[3] = entry;
        if (entry) guest_call(ctx, PSO3_TFogCtrl_SetEntry, entry, self, arg4);
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x20);
}

/** 8004EA40 PSO3_TFogCtrl_SetEntry (35 instructions). Switches the fog entry unless the object is busy or already set. */
void port_TFogCtrl_SetEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], value = ctx->gpr[4], state = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = value; ctx->gpr[31] = state;
    if (guest_call(ctx, PSO3_Object_Get1c0, self) != 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 entry = g_u32(ctx, self + g_u32(ctx, self + FOG_CURRENT) * 4 + FOG_ENTRIES);
        ctx->gpr[3] = entry;
        if ((s32)g_u32(ctx, entry + FOG_ENTRY_FLAG) == (s32)value) {
            ctx->gpr[3] = 1;
        } else {
            guest_call(ctx, PSO3_FogEntry_Copy_Thunk, self, 2, value);
            guest_call(ctx, PSO3_Object_SetActionState, self, 0, state);
            ctx->gpr[3] = 1;
        }
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8004F3EC PSO3_TFogCtrl_Ctor (74 instructions). Constructs the fog controller: vtable, registers it in the 4-slot table by index, builds four fog entries (0x54 bytes each) from a template, clears the state fields and applies entry 0. */
void port_TFogCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    ctx->gpr[31] = self;
    ctx->gpr[26] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + FOG_VTABLE, VTABLE_TFogCtrl);
    g_w32(ctx, self + FOG_VTABLE_PTR, g_u32(ctx, G_VTBL_PTR_TFOGCTRL));
    g_w32(ctx, self + FOG_INDEX, arg5);
    const s32 index = g_s32(ctx, self + FOG_INDEX);
    if (index >= 0 && index < FOG_SLOT_COUNT)
        g_w32(ctx, G_FOG_SLOTS /* lis -0x7fb7; addi 0x7930 */ + ((u32)index << 2), self);
    g_w32(ctx, self + FOG_STATE, 0);
    set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - 0x7630));
    for (u32 k = 0; k < FOG_SLOT_COUNT; k++) {
        const u32 off = k * FOG_ENTRY_SIZE, slot = k * 4;
        ctx->gpr[26] = k;
        g_w32(ctx, self + off + FOG_ENTRY_BASE + FOG_ENTRY_STATE, 0);
        guest_call(ctx, PSO3_FogEntry_Copy, self + off + FOG_ENTRY_BASE, G_FOG_DEFAULT_ENTRY /* lis -0x7fb7; addi 0x7940 */);
        write_f32(ctx, self + off + FOG_ENTRY_BASE + FOG_ENTRY_PARAM, ctx->fpr[31]);
        g_w32(ctx, self + FOG_ENTRIES + slot, self + off + FOG_ENTRY_BASE);
    }
    ctx->gpr[26] = 4;
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7630));
    g_w32(ctx, self + FOG_CURRENT, 0);
    g_w32(ctx, self + FOG_REQ_FROM, 0);
    g_w32(ctx, self + FOG_REQ_TO, 0);
    g_w32(ctx, self + FOG_REQ_FINAL, 0);
    g_w32(ctx, self + FOG_FIELD_1A8, 0);
    g_w32(ctx, self + FOG_BLEND_FROM, 0);
    g_w32(ctx, self + FOG_BLEND_TO, 0);
    g_w32(ctx, self + FOG_BLEND_FINAL, 0);
    write_f32(ctx, self + FOG_BLEND_T, ctx->fpr[0]);
    write_f32(ctx, self + FOG_BLEND_RATE, ctx->fpr[0]);
    g_w32(ctx, self + FOG_FIELD_1C0, 0);
    g_w32(ctx, self + FOG_FIELD_1C, 0);
    guest_call(ctx, PSO3_TFogCtrl_ApplyAnimatedEntry_8004EB88, self, 0);
    ctx->gpr[3] = self;
    ctx->fpr[31] = s0; ctx->ps1[31] = (f64)(f32)s1;
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8004F570 PSO3_Fog_LoadTable (62 instructions). Loads the fog table file for the battle/alt-asset variant (toggling bit 1 of the flag at -0x5BD4(r13)), then calls the per-entry init for the 4 table slots and enables fog. */
void port_Fog_LoadTable(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* pick the fog table file: battle stage, alt-asset variant, or the default; flag bit 1 remembers the alt table is loaded */
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) {
        guest_call(ctx, PSO3_File_Read_8004D528, G_STR_FOGENTRY_CARD_DAT /* lis -0x7fc1; addi -0x69f8 */, g_u32(ctx, SMALL_DATA(SD_FOG_ENTRIES)));
        const u32 flags = g_u32(ctx, G_FOG_FLAGS);
        ctx->gpr[3] = flags;
        if (flags & 2) g_w32(ctx, G_FOG_FLAGS, flags | 2);
        else g_w32(ctx, G_FOG_FLAGS, flags & ~2u);
    } else if ((s32)guest_call(ctx, PSO3_Mode_UseAltAssetSet) != 0) {
        if (!(g_u32(ctx, G_FOG_FLAGS) & 2)) {
            guest_call(ctx, PSO3_File_Read_8004D528, G_STR_FOGENTRY_A_DAT /* lis -0x7fc1; addi -0x6a38 */, g_u32(ctx, SMALL_DATA(SD_FOG_ENTRIES)));
            g_w32(ctx, G_FOG_FLAGS, g_u32(ctx, G_FOG_FLAGS) | 2);
        }
    } else if (g_u32(ctx, G_FOG_FLAGS) & 2) {
        guest_call(ctx, PSO3_File_Read_8004D528, G_FOG_FILE_NAME /* lis -0x7fc1; addi -0x6a48 */, g_u32(ctx, SMALL_DATA(SD_FOG_ENTRIES)));
        g_w32(ctx, G_FOG_FLAGS, g_u32(ctx, G_FOG_FLAGS) & ~2u);
    }
    const u32 table = G_FOG_SLOTS; /* lis -0x7fb7; addi 0x7930 */
    /* per-entry init for each of the 4 fog slots, then enable fog */
    ctx->gpr[30] = table;
    for (u32 i = 0; i != FOG_SLOT_COUNT; i++) {
        ctx->gpr[29] = i;
        ctx->gpr[31] = i * 4;
        const u32 entry = g_u32(ctx, table + i * 4);
        ctx->gpr[3] = entry;
        if (entry != 0) guest_call(ctx, PSO3_Fog_NopB, entry);
    }
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8005F394 PSO3_FloorItem_SpawnFromPacketWithItem (35 instructions). Spawns every packet item of floor `index` that has no item object yet. */
void port_FloorItem_SpawnFromPacketWithItem(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    if ((s32)index < 0x12 && g_u32(ctx, g_u32(ctx, SMALL_DATA(RECORD_LISTS)) + index * 4) != 0) {
        const u32 off = index << 2;
        ctx->gpr[30] = off;
        for (s32 i = 0, bytes = 0; i != g_s32(ctx, g_u32(ctx, SMALL_DATA(RECORD_COUNTS)) + off); i++, bytes += 0x24) {
            ctx->gpr[29] = (u32)i; ctx->gpr[31] = (u32)bytes;
            const u32 item = g_u32(ctx, g_u32(ctx, SMALL_DATA(RECORD_LISTS)) + off) + (u32)bytes;
            ctx->gpr[28] = item;
            if (guest_call(ctx, PSO3_TItem_FindById, g_u32(ctx, item + 0x1C)) == 0)
                guest_call(ctx, PSO3_FloorItem_SpawnFromPacket, item, 1);
        }
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80060168 PSO3_TItemLoad_CreateAndSpawnFloorItem (51 instructions). Creates the item loader, spawns the floor item and the disconnect controller. */
void port_TItemLoad_CreateAndSpawnFloorItem(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_Stub_Nop_FA);
    guest_call(ctx, PSO3_TItemLoad_Create);
    guest_call(ctx, PSO3_Heap_AllocThunk25, g_u32(ctx, G_GAME_OBJ_ROOT_F));
    guest_call(ctx, PSO3_Heap_AllocThunk26, g_u32(ctx, G_ADLINE_DRAW_TREE));
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8);
    ctx->gpr[30] = scene;
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    ctx->gpr[31] = sub;
    const u32 obj = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
    ctx->gpr[29] = obj;
    g_w32(ctx, G_TITEMLOAD_SPAWN_DONE, 0);
    guest_call(ctx, PSO3_Global_Clear5b20, obj);
    guest_call(ctx, PSO3_FloorItem_SpawnFromPacketWithItem, obj);
    if (sub == 0 || sub == 0x12) {
        guest_call(ctx, PSO3_Bits32_Set, SMALL_DATA(SD_ITEMLOAD_BITS), 1);
        if (scene != 0xE && scene == 0xF)
            guest_call(ctx, PSO3_TItemDisconnectCtrl_LoadAndGetFlags);
    }
    if (guest_call(ctx, PSO3_Mode_GetVariantKind) == 1)
        guest_call(ctx, PSO3_TItemDisconnectCtrl_LoadAndGetFlags);
    if (scene == 0xF) {
        const u32 block = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
        if (block != 0) guest_call(ctx, PSO3_TItemDisconnectCtrl_Ctor, block);
    }
    g_w32(ctx, G_TITEMLOAD_SPAWN_DONE, 1);
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8008E4C4 PSO3_TLightEditor_ApplyLightParams (67 instructions). Normalizes the direction at [r3], copies the light parameter block to 0x8049AAC0, then creates the directional/ambient light objects. */
void port_TLightEditor_ApplyLightParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* copy the light direction to the stack, normalise it unless its length is 0 */
    write_f32(ctx, sp + 8, g_f32(ctx, self + 0));
    write_f32(ctx, sp + 0xC, g_f32(ctx, self + 4));
    write_f32(ctx, sp + 0x10, g_f32(ctx, self + 8));
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + 8);
    const double zero = g_f32(ctx, LIGHT_ZERO_LENGTH);
    if (!(zero == ctx->fpr[1])) guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + 8);   /* fcmpu + beq: NaN also normalizes */
    const u32 dst = G_GAME_LIGHT_PARAMS; /* lis -0x7fb6; stfsu -0x5540 */
    set_fpr(ctx, 2, g_f32(ctx, sp + 8));
    set_fpr(ctx, 1, g_f32(ctx, sp + 0xC));
    set_fpr(ctx, 0, g_f32(ctx, sp + 0x10));
    ctx->gpr[3] = dst;
    write_f32(ctx, dst + 0, ctx->fpr[2]);
    write_f32(ctx, dst + 4, ctx->fpr[1]);
    write_f32(ctx, dst + 8, ctx->fpr[0]);
    /* copy the colour/intensity floats (direction itself was stored above) to the global light parameters */
    static const u16 offs[] = { 0x18, 0x1C, 0x20, 0x28, 0x2C, 0x30, 0x38, 0x3C, 0x40 };
    for (unsigned i = 0; i < sizeof(offs) / sizeof(offs[0]); i++) {
        set_fpr(ctx, 0, g_f32(ctx, self + offs[i]));
        write_f32(ctx, dst + offs[i], ctx->fpr[0]);
    }
    /* then create the directional light, a second light object and the ambient light */
    guest_call(ctx, PSO3_StaticInit_8045ab1c);
    u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x4C);
    if (p != 0) guest_call(ctx, PSO3_TLightObject_SetupDirectionalLight, p, g_u32(ctx, SMALL_DATA(LAYER_PARENT_NET)));
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (p != 0) guest_call(ctx, PSO3_Object_CtorThunk16, p, g_u32(ctx, SMALL_DATA(LAYER_PARENT_NET)));
    p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (p != 0) guest_call(ctx, PSO3_Object_CtorWithAmbientLight, p, g_u32(ctx, SMALL_DATA(LAYER_PARENT_NET)));
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8009E118 PSO3_Scene_RunTermTableReverse (38 instructions). Stops movie/audio, terminates the scene systems and deletes the four player objects. */
void port_Scene_RunTermTableReverse(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* stop movie and audio */
    guest_call(ctx, PSO3_Movie_StopAndEndFrame);
    guest_call(ctx, PSO3_Adx_StopAll);
    guest_call(ctx, PSO3_Stub_Nop_BO);
    /* terminate the scene systems (init table run backwards) */
    guest_call(ctx, PSO3_InitTable_RunReverse, G_PTR_CARD_MODULE_WEAPON_RANDOM_START /* lis -0x7fbc; addi 0x6d90 */, 0x48);
    guest_call(ctx, PSO3_Scene_CurrentSub_Call4adbc);
    guest_call(ctx, PSO3_Scene_GetCurrentSub_Thunk12);
    guest_call(ctx, PSO3_SceneSys_TermAll);
    /* delete the player object of each of the 4 slots (vtable slot 8 = dtor) and clear its flag byte */
    u32 slot = 0, flag = SMALL_DATA(SD_SLOT_PRESENT);
    ctx->gpr[31] = flag; ctx->gpr[29] = slot; ctx->gpr[30] = 0;
    do {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
        if (player != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, player + OBJ_VTABLE) + 8);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, player, 1);
        }
        slot++;
        g_w8(ctx, flag, 0);
        flag++;
        ctx->gpr[29] = slot; ctx->gpr[31] = flag;
    } while ((s32)slot < 4);
    /* release the card module textures */
    guest_call(ctx, PSO3_CardModule_ModTex_End);
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8009E4D4 PSO3_Scene_RunInitTableForward (38 instructions). Plays the blocking movie, resets battle data, runs the init table and scene setup; returns 1 on success, 0 on failure. */
void port_Scene_RunInitTableForward(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* play the blocking movie and reset story/battle state */
    guest_call(ctx, PSO3_Movie_PlayBlocking, 0xFFFFFFFFu);
    g_w32(ctx, G_STORY_MODE_WORD_EZ, 3);
    g_w8(ctx, SMALL_DATA(SD_ONLINE_FLAG), 0);
    g_w8(ctx, SMALL_DATA(SD_ONLINE_FLAG_COPY), 0);
    guest_call(ctx, PSO3_Battle_ResetPlayerData);
    /* run the init table; fail (0) if it or the scene init is aborted */
    if (guest_call(ctx, PSO3_InitTable_RunForward, G_SCENESYS_INIT_TABLE /* lis -0x7fbc; addi 0x6dd8 */, 0x20) == 0) {
        ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return;
    }
    if (guest_call(ctx, PSO3_SceneSys_InitAllAndSetResume) != 0) {
        ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return;
    }
    /* set up light, quest download, PK defaults and the scene objects */
    guest_call(ctx, PSO3_Light_ApplySceneEntry);
    guest_call(ctx, PSO3_SysInit_QuestDownload_Init);
    guest_call(ctx, PSO3_TPlyPK_SetDefaults, G_PLY_PK_INSTANCE /* lis -0x7fb6; addi 0x2da8 */);
    guest_call(ctx, PSO3_Scene_CreateSceneObjects);
    guest_call(ctx, PSO3_TObjBgmColCtrl_CreateAll);
    guest_call(ctx, PSO3_Stub_Nop_EL, 0);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x10);
}

/** 800AFADC PSO3_TObjFogCollision_Manager_Create (31 instructions). Creates one fog-collision manager (or four, one per split-screen slot when split screen is active). */
void port_TObjFogCollision_Manager_Create(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* one manager normally, one per slot with split screen */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) {
        const u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x30);
        if (p != 0) guest_call(ctx, PSO3_TObjFogCollision_Manager_Ctor, p, g_u32(ctx, G_WEIGHT_OWNER_PTR), g_u32(ctx, G_GAME_HUD_SEAT));
    } else {
        for (u32 i = 0; i != 4; i++) {
            ctx->gpr[31] = i;
            const u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x30);
            if (p != 0) guest_call(ctx, PSO3_TObjFogCollision_Manager_Ctor, p, g_u32(ctx, G_WEIGHT_OWNER_PTR), i);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800B8CE0 PSO3_TObjCardCityDoor_Closed_Dtor (32 instructions). Destructor: resets the vtable, unregisters, frees buffers, marks the UI object at +0xB0 for deletion, runs the base dtor and frees the object when the delete flag is positive. */
void port_TObjCardCityDoor_Closed_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCardCityDoor_Closed);
        /* unregister and free buffers */
    guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        const u32 ui = g_u32(ctx, self + CITYDOOR_UI_OBJECT);
        if (ui != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ui);
            g_w32(ctx, self + CITYDOOR_UI_OBJECT, 0);
        }
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800B957C PSO3_TObjCardCityDoor_DestroyBase (26 instructions). Destructor body: resets the vtable, unregisters, frees buffers, runs the base dtor, frees the object when the delete flag is positive. */
void port_TObjCardCityDoor_DestroyBase(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, CARDCITYDOOR_BASE_VTABLE);
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self, 0x80450000u);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800B9DB0 PSO3_TObjCityAreaWarp_Dtor (22 instructions). Sets the vtable, runs the base destructor and frees the object when flag > 0; returns self. */
void port_TObjCityAreaWarp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCityAreaWarp);                   /* lis -0x7fbb; addi -0x1e24 */
        guest_call(ctx, PSO3_TObjAreaWarp_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BD80C PSO3_TObjLight_Ctor (58 instructions). Builds a light object: vtable, id, colour, position and direction fields. */
void port_TObjLight_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], params = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = params;
    guest_call(ctx, PSO3_TObjRootBase_Ctor, self, arg4, params);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjLight);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJLIGHT));
    const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self, params);
    const u32 base = G_GAME_LIGHT_PARAMS /* lis -0x7fb6; addi -0x5540 */;
    g_w32(ctx, self + LIGHT_ID, (u32)(s32)g_s16(ctx, params + 8));
    set_fpr(ctx, 1, g_f32(ctx, LIGHT_F32_0_5));
    set_fpr(ctx, 0, g_f32(ctx, LIGHT_F32_0_0));
    write_f32(ctx, self + LIGHT_FIELD_F0, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + LIGHT_COLOR_IN)); write_f32(ctx, self + LIGHT_COLOR_OUT, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + LIGHT_COLOR_IN + 4)); write_f32(ctx, self + LIGHT_COLOR_OUT + 4, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + LIGHT_COLOR_IN + 8)); write_f32(ctx, self + LIGHT_COLOR_OUT + 8, ctx->fpr[1]);
    write_f32(ctx, self + LIGHT_DIR_OUT, ctx->fpr[0]);
    write_f32(ctx, self + LIGHT_DIR_OUT + 4, ctx->fpr[0]);
    write_f32(ctx, self + LIGHT_DIR_OUT + 8, ctx->fpr[0]);
    g_w32(ctx, self + LIGHT_FIELD_9C, 0);
    /* copy the global light colour and vector into the object */
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, self + LIGHT_RGBA, base + LIGHTPARAM_RGBA);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + LIGHT_VEC, base + LIGHTPARAM_VEC);
    set_fpr(ctx, 1, g_f32(ctx, LIGHT_F32_0_5));
    set_fpr(ctx, 0, g_f32(ctx, LIGHT_F32_0_0));
    write_f32(ctx, self + LIGHT_FIELD_F0, ctx->fpr[1]);
    write_f32(ctx, self + LIGHT_COLOR_OUT, ctx->fpr[0]);
    write_f32(ctx, self + LIGHT_COLOR_OUT + 4, ctx->fpr[0]);
    write_f32(ctx, self + LIGHT_COLOR_OUT + 8, ctx->fpr[0]);
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BD8F4 PSO3_TObjLight_Create (24 instructions). Returns 0 in split-screen mode, otherwise allocates 0x100 bytes and constructs a light object (parent from r13-0x5054, arg = r3). */
void port_TObjLight_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x100);
        if (p != 0) p = guest_call(ctx, PSO3_TObjLight_Ctor, p, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[3] = p;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C3BE4 PSO3_TObjAreaWarp_Dtor (35 instructions). Destructor: closes the draw-line window, calls vtable slot 0x38, runs the warp base dtor, frees the object when the delete flag is positive. */
void port_TObjAreaWarp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        u32 r4 = arg4;
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjAreaWarp);
        /* close the draw-line window if there is one */
    const u32 win = g_u32(ctx, self + WARP_WINDOW);
        if (win) {
            guest_call(ctx, PSO3_Window_CloseAndClearDrawLine, win, 1);
            r4 = 1;
            g_w32(ctx, self + WARP_WINDOW, 0);
        }
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_CLEANUP);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, r4);
        guest_call(ctx, PSO3_TObjWarpBase_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C3C70 PSO3_TObjAreaWarp_Ctor (27 instructions). Constructor: warp base ctor, vtable, copies the id from small data, sets the area id (+0xBC) from +0x84 or from the current scene object + 1, clears +0xC0. */
void port_TObjAreaWarp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjWarpBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjAreaWarp);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJAREAWARP));
    g_w32(ctx, self + WARP_AREA_ID, g_u32(ctx, self + WARP_SOURCE_AREA));
    if (g_s32(ctx, SMALL_DATA(-0x5618)) != 0) {
        const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
        g_w32(ctx, self + WARP_AREA_ID, scene + 1);
    }
    g_w32(ctx, self + WARP_WINDOW, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C4698 PSO3_TObjWarpBase_Dtor (27 instructions). Destructor: resets the vtable, runs the virtual cleanup, the base dtor, and frees if asked. */
void port_TObjWarpBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjWarpBase);
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_CLEANUP);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C4704 PSO3_TObjWarpBase_Ctor (41 instructions). Constructs the warp base object: field-base ctor, vtable, virtual init (vtable+0x1C), clears +0xAC/+0xB0, creates the sub object at +0xB4 and sets +0xB8 to 0xFFFF. */
void port_TObjWarpBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjWarpBase);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJWARPBASE));
    const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self, arg5);
    set_fpr(ctx, 0, g_f32(ctx, WARP_F32_10_0));
    write_f32(ctx, self + WARP_F_AC, ctx->fpr[0]);
    g_w32(ctx, self + WARP_FIELD_B0, 0);
    /* create the sub object */
    u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xB4);
    if (p != 0) p = guest_call(ctx, PSO3_TObjFieldBase_Create, p, self + FOBJ_POS, self, 1);
    g_w32(ctx, self + WARP_SUBOBJ, p);
    g_w16(ctx, self + WARP_FIELD_B8, 0xFFFF);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800C75B4 PSO3_Scene_EnterCardLobbyBlocking (87 instructions). Tears down the current scene and sets up the card lobby (area 0xF). */
void port_Scene_EnterCardLobbyBlocking(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 layers = G_GAME_SPECIALCAM_OBJ /* lis -0x7fb5; addi -0x5d6c */;
    const u32 area = G_AREA_REF /* lis -0x7fb5; addi -0x60e0 */;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, sp + 8, 0);
    /* tell the lobby/net layer we are leaving the current area */
    guest_call(ctx, PSO3_Global_ClearTwoFields);
    guest_call(ctx, PSO3_TLobby_BeginPendingAction, 0);
    guest_call(ctx, PSO3_TObjPlayer_SendSub22_Local);
    guest_call(ctx, PSO3_Adx_StopAll);
    guest_call(ctx, PSO3_Frame_RunForeverAndFlagTasks);
    guest_call(ctx, PSO3_PadState_ResetAll);
    guest_call(ctx, PSO3_SendCharInfoPacket);
    guest_call(ctx, PSO3_Frame_End_800FC81C);
    guest_call(ctx, PSO3_Frame_End_800FC81C);
    guest_call(ctx, PSO3_FieldObj_GetPosById, G_FIELD_POS_P3 /* lis -0x7fb7; addi 0x7980 */, g_u32(ctx, G_HUD_SEAT_OTHER));
    /* tear down the old scene: item/NPC systems, object layers, area, set data */
    guest_call(ctx, PSO3_Scene_TermItemAndNpcSystems);
    guest_call(ctx, PSO3_ObjLayers_DeleteAllChildren, layers);
    guest_call(ctx, PSO3_ObjLayers_UpdateAll, layers);
    guest_call(ctx, PSO3_AreaRef_LeaveArea, area);
    guest_call(ctx, PSO3_Area_ResetToDefault_ThunkB);
    guest_call(ctx, PSO3_SysInit_Table7e10_Term);
    guest_call(ctx, PSO3_SetData_ResetAll);
    guest_call(ctx, PSO3_NullStub_e8d4);
    /* set up the new scene: map collision, camera, area state, then enter area 0xF */
    guest_call(ctx, PSO3_TMapCsnCtrl_Create);
    guest_call(ctx, PSO3_QuadSprites_Init);
    guest_call(ctx, PSO3_Scene_InitCameraAndLoader, 2);
    guest_call(ctx, PSO3_AreaState_SetField0, 0xF, 0xF);
    guest_call(ctx, PSO3_Area_ApplyStateEntry, 0xF);
    guest_call(ctx, PSO3_RingBuffer_Init, area, 0xF, g_u32(ctx, SMALL_DATA(LG_MENU_MODE)));
    guest_call(ctx, PSO3_Object_SetCF, area, 0);
    guest_call(ctx, PSO3_Scene_SetCurrent, 0xF);
    guest_call(ctx, PSO3_Global_Set5398, g_u32(ctx, SMALL_DATA(LG_MENU_MODE)));
    guest_call(ctx, PSO3_AreaRef_EnterArea, area);
    /* run one update/present pass, restore the card collection and refresh the lobby */
    guest_call(ctx, PSO3_BattleParam_Load);
    guest_call(ctx, PSO3_Field_Teardown);
    guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, layers);
    guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, layers);
    guest_call(ctx, PSO3_ObjList_Present_80133440, layers);
    guest_call(ctx, PSO3_CardColl_SaveFromGD, 0);
    guest_call(ctx, PSO3_Stub_Nop_DW);
    guest_call(ctx, PSO3_TLobby_ResolvePendingAction);
    guest_call(ctx, PSO3_NetSession_InstallHandlers);
    guest_call(ctx, PSO3_TObjPlayer_SendSub23_Local);
    guest_call(ctx, PSO3_Lobby_RefreshAndChange, g_u32(ctx, SMALL_DATA(LG_MENU_MODE)));
    g_w16(ctx, SMALL_DATA(SD_CARD_LOBBY_FLAG), 0);
    guest_call(ctx, PSO3_TObject_Dtor, sp + 8, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x30);
}

/** 800C7938 PSO3_Scene_TermItemAndNpcSystems (24 instructions). Terminates item/NPC systems and clears the related globals. */
void port_Scene_TermItemAndNpcSystems(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* free item/NPC data */
    guest_call(ctx, PSO3_Heap_FreeTo_Thunk3);
    guest_call(ctx, PSO3_SysInit_Table4aa048_Term);
    guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk15);
    guest_call(ctx, PSO3_TItemPmtManager_ResetDropTables);
    guest_call(ctx, PSO3_Npc_DeleteAllQuestNpcs);
    /* delete the UI object held in the small-data slot */
    const u32 obj = g_u32(ctx, G_QUEST_FILE_MODE_RUN);
    ctx->gpr[3] = obj;
    if (obj != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
    /* reset the related globals */
    guest_call(ctx, PSO3_Global_Clear5678);
    guest_call(ctx, PSO3_SysInit_Table81d0_Init);
    guest_call(ctx, PSO3_Global_Clear54a8);
    guest_call(ctx, PSO3_Global_Clear56b8);
    guest_call(ctx, PSO3_Global_Clear5648);
    guest_call(ctx, PSO3_Global_Set7ac0One);
    guest_call(ctx, PSO3_Global_Clear5618);
    guest_call(ctx, PSO3_Global_Clear5384);
    port_frame_leave(ctx, 0x10);
}

/** 800C8848 PSO3_TOptionScene_Ctor (47 instructions). Constructs the option scene object: base ctor, vtable, save-result child, return scene 1, option window control; returns self. */
void port_TOptionScene_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_WINDOWCTRL_OWNER));
    g_w32(ctx, self + OBJ_VTABLE, OPTION_SCENE_VTABLE);
    u32 child = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x34);
    if (child != 0) child = guest_call(ctx, PSO3_CardTrade_SaveResult, child, self, 0, 5);
    if (child != 0) guest_call(ctx, PSO3_Object_Set30Bit0, child);
    guest_call(ctx, PSO3_Scene_SetReturnScene, 1);
    g_w32(ctx, self + OPTION_FIELD_20, 4);
    g_w8(ctx, self + OPTION_FIELD_1C, 0);
    g_w16(ctx, self + OPTION_FIELD_1E, 0);
    /* create the option window control */
    u32 win = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x50);
    if (win != 0) win = guest_call(ctx, PSO3_TWindowOptionCtrl_Ctor, win, self);
    g_w32(ctx, self + OPTION_WINDOW, win);
    g_w32(ctx, self + OPTION_FIELD_28, 0);
    g_w32(ctx, self + OPTION_FIELD_2C, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800CBEE4 PSO3_TObjPlayer_UpdateWeaponVisibilityForArea (40 instructions). Hides the weapon in challenge/battle rules, growth x5 mode, listed subs and subs 0/0xF/0x12, otherwise shows it; returns 1 when shown. */
void port_TObjPlayer_UpdateWeaponVisibilityForArea(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* hide the weapon under challenge/battle rules, growth x5, listed subs */
    bool hide = guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules) != 0;
    if (!hide) hide = guest_call(ctx, PSO3_TObjPlayer_IsGrowthX5Mode) != 0;
    if (!hide) hide = guest_call(ctx, PSO3_Scene_IsSubInList803f02e4) != 0;
    if (!hide) {
        const s32 sub = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
        hide = (sub == 0xF || sub == 0 || sub == 0x12);
    }
    if (hide) {
        guest_call(ctx, PSO3_TObjPlayer_HideWeapon, self);
        ctx->gpr[3] = 0;
    } else {
        guest_call(ctx, PSO3_TObjPlayer_ShowWeapon, self);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TObjPlayer level stats fields (named in readability round 3). */
enum {
    LEVELSTATS_BODY_HEIGHT = 0x10,   /* f32 kept across rebuild; floor probe y offset, HUD scale 0.5x */
};

/** 800D4CA8 PSO3_TObjPlayer_SnapToFloorAt (76 instructions). Looks up the floor under a point and copies its flag-dependent data into the player; returns the floor record or 0. */
void port_TObjPlayer_SnapToFloorAt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
    /* build the query point: pos with y raised by the height offset */
    set_fpr(ctx, 0, g_f32(ctx, pos));
    g_w32(ctx, sp + 8, g_u32(ctx, pos));
    const u32 info = g_u32(ctx, self + PLAYER_FLOOR_INFO);
    set_fpr(ctx, 1, g_f32(ctx, pos + 4));
    set_fpr(ctx, 0, g_f32(ctx, info + LEVELSTATS_BODY_HEIGHT));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, sp + 0xC, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, pos + 8));
    write_f32(ctx, sp + 0x10, ctx->fpr[0]);
    /* find the floor under the point */
    const u32 found = guest_call(ctx, PSO3_csnVectorUnderUseBuffer, sp + 8, self + PLAYER_COLL_BUF, 0x5F, info);
    ctx->gpr[30] = found;
    if (found == 0) {
        ctx->gpr[3] = 0;
        ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
        port_frame_leave(ctx, 0x30); return;
    }
    /* translate the floor flags into the player floor bit set and copy the floor vectors */
    guest_call(ctx, PSO3_TObjPlayer_ClearBits_Thunk, self + PLAYER_FLOOR_BITS);
    const u32 flags = g_u32(ctx, found);
    ctx->gpr[31] = flags;
    if (flags & FLOOR_FLAG_10) {
        guest_call(ctx, PSO3_TObjPlayer_SetBit2, self + PLAYER_FLOOR_BITS);
        guest_call(ctx, PSO3_TObjPlayer_CopyVecAt18, self + PLAYER_FLOOR_VEC, g_u32(ctx, found + FLOOR_DATA) + FLOORDATA_VEC_1C);
    }
    if (flags & FLOOR_FLAG_04) {
        if (guest_call(ctx, PSO3_Scene_GetCurrentSubAlt2) != 0) {
            guest_call(ctx, PSO3_TObjPlayer_SetBit4, self + PLAYER_FLOOR_BITS);
            guest_call(ctx, PSO3_TObjPlayer_CopyVecAt24, self + PLAYER_FLOOR_VEC, g_u32(ctx, found + FLOOR_DATA) + FLOORDATA_VEC_38);
        }
    }
    if (flags & FLOOR_FLAG_02) {
        if (guest_call(ctx, PSO3_Scene_GetCurrentSubAlt2) != 0) {
            guest_call(ctx, PSO3_TObjPlayer_SetBit8, self + PLAYER_FLOOR_BITS);
            guest_call(ctx, PSO3_TObjPlayer_CopyVecAt24, self + PLAYER_FLOOR_VEC, g_u32(ctx, found + FLOOR_DATA) + FLOORDATA_VEC_54);
        }
    }
    if (flags & FLOOR_FLAG_08) guest_call(ctx, PSO3_TObjPlayer_SetBit10, self + PLAYER_FLOOR_BITS);
    if ((flags & FLOOR_FLAG_01) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 rec = g_u32(ctx, found + FLOOR_DATA);
        set_fpr(ctx, 0, g_f32(ctx, rec + FLOORDATA_F4));
        write_f32(ctx, self + PLAYER_FLOOR_F, ctx->fpr[0]);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + PLAYER_FLOOR_VEC2, g_u32(ctx, found + FLOOR_DATA) + FLOORDATA_VEC_C);
        ctx->gpr[3] = found;
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 800DBC00 PSO3_TObjPlayer_FindAreaEntrySpawn (57 instructions). Walks the object list for the entry object matching the area id, the given number and the transition direction; returns it or 0. */
void port_TObjPlayer_FindAreaEntrySpawn(CPUState* ctx) {
    const u32 self = ctx->gpr[3], number = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self; ctx->gpr[29] = number;
    /* wanted direction: the stored target, or derived from the area transition direction */
    u32 wanted = guest_call(ctx, PSO3_Object_Get3c4, self);
    ctx->gpr[30] = wanted;
    if ((s32)wanted != -1) {
        guest_call(ctx, PSO3_TObjPlayer_ClearTarget3C4, self);
    } else {
        const s32 direction = (s32)guest_call(ctx, PSO3_AreaTransition_GetDirection, G_AREA_REF /* lis -0x7fb5; addi -0x60e0 */);
        wanted = (direction == 1 || direction == 2) ? 0 : 1;
        ctx->gpr[30] = wanted;
    }
    /* walk the object list for the matching entry object */
    u32 node = g_u32(ctx, g_u32(ctx, G_SD_TASK_PARENT_5050) + TOBJ_CHILD);
    ctx->gpr[31] = node;
    while (node != 0) {
        ctx->gpr[31] = node;
        if (guest_call(ctx, PSO3_Field0_Equals, node, g_u32(ctx, G_PTR_CLASSNAME_TOBJPLAYERSET)) != 0) {
            set_fpr(ctx, 0, g_f32(ctx, node + SPAWN_NODE_NUMBER));
            u64 converted;
            if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
                union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
            }
            union {double d; u64 u;} bits = {ctx->fpr[0]};
            g_w32(ctx, sp + 8, (u32)(bits.u >> 32)); g_w32(ctx, sp + 12, (u32)bits.u);
            if ((s32)number == g_s32(ctx, sp + 0xC) && g_s32(ctx, node + SPAWN_NODE_DIRECTION) == (s32)ctx->gpr[30]) {
                ctx->gpr[3] = node;
                ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
                port_frame_leave(ctx, 0x20); return;
            }
        }
        node = g_u32(ctx, node + TOBJ_NEXT);
    }
    ctx->gpr[3] = 0;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80113028 PSO3_TRaderMapCore_Ctor (134 instructions). Constructor of the radar map core: root base ctor, vtable, map model pointers, three 0x28-byte records at 0x804A7B20, float/int defaults, four 0x28-byte entries from +0x94, mode-dependent flags, marks itself for delete when the global at -0x5450 is zero. */
void port_TRaderMapCore_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved[6];
    for (u32 i = 0; i < 6; i++) saved[i] = ctx->gpr[26 + i];
    const f64 s30 = ctx->fpr[30], t30 = ctx->ps1[30], s31 = ctx->fpr[31], t31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + 0x30, 31);
    port_save_fpr(ctx, sp + 0x20, 30);
    for (u32 i = 0; i < 6; i++) g_w32(ctx, sp + 8 + 4 * i, saved[i]);   /* stmw r26 */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjRootBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TRaderMapCore);
    g_w32(ctx, self, g_u32(ctx, G_TRADERMAPCORE_CLASS_PTR));
    g_w32(ctx, self + RADAR_MODEL_IDX2, guest_call(ctx, PSO3_TRaderMapCore_GetMapModel, self + RADAR_MODEL_TABLE, 2));
    g_w32(ctx, self + RADAR_MODEL_IDX0, guest_call(ctx, PSO3_TRaderMapCore_GetMapModel, self + RADAR_MODEL_TABLE, 0));
    g_w32(ctx, self + RADAR_MODEL_IDX1, guest_call(ctx, PSO3_TRaderMapCore_GetMapModel, self + RADAR_MODEL_TABLE, 1));
    /* initialise the three radar records (flag -1.0 / 0.0 floats, 0x8000 value) */
    const u32 base = RADAR_RECORD_BASE;                       /* lis -0x7fb6; addi 0x7b20 */
    ctx->gpr[28] = base;
    ctx->gpr[29] = 0x8000;                              /* lis 1; addi -0x8000 */
    set_fpr(ctx, 30, g_f32(ctx, RADAR_F32_M1_0));
    set_fpr(ctx, 31, g_f32(ctx, RADAR_F32_0_0));
    ctx->gpr[26] = 0;
    ctx->gpr[30] = 0;
    do {
        const u32 rec = base + ctx->gpr[30];
        ctx->gpr[27] = rec;
        guest_call(ctx, 0x803847B8u, rec);
        set_fpr(ctx, 0, g_f32(ctx, SMALL_DATA(-0x79E0)));
        ctx->gpr[26]++;
        ctx->gpr[30] += RADAR_RECORD_SIZE;
        write_f32(ctx, rec + 4, ctx->fpr[0]);
        write_f32(ctx, rec + 0x10, ctx->fpr[30]);
        write_f32(ctx, rec + 0x14, ctx->fpr[31]);
        g_w32(ctx, rec + 0x18, 0x8000);
    } while ((s32)ctx->gpr[26] < 3);
    /* view size and layout constants */
    write_f32(ctx, self + RADAR_F150, g_f32(ctx, RADAR_F32_500_0));
    write_f32(ctx, self + RADAR_VIEW_W, g_f32(ctx, RADAR_F32_640_0));
    write_f32(ctx, self + RADAR_VIEW_H, g_f32(ctx, RADAR_F32_480_0));
    write_f32(ctx, self + RADAR_F140, g_f32(ctx, RADAR_F32_544_0));
    write_f32(ctx, self + RADAR_F144, g_f32(ctx, RADAR_F32_140_0));
    set_fpr(ctx, 1, g_f32(ctx, RADAR_F32_0_0));
    set_fpr(ctx, 0, g_f32(ctx, RADAR_F32_22_0));
    /* reset the four map entries starting at +0x94 */
    for (u32 i = 0; i < 4; i++) {
        const u32 off = i * RADAR_ENTRY_SIZE;
        write_f32(ctx, self + off + RADAR_ENTRY_Z, ctx->fpr[1]);
        write_f32(ctx, self + off + RADAR_ENTRY_Y, ctx->fpr[1]);
        write_f32(ctx, self + off + RADAR_ENTRY_X, ctx->fpr[1]);
        g_w32(ctx, self + off + RADAR_ENTRY_A0, 0);
        write_f32(ctx, self + off + RADAR_ENTRY_A4, ctx->fpr[0]);
        g_w16(ctx, self + off + RADAR_ENTRY_AA, 0xFFFF);
    }
    g_w32(ctx, self + RADAR_F134, 0);
    set_fpr(ctx, 0, g_f32(ctx, RADAR_F32_0_0));
    g_w32(ctx, self + RADAR_F168, 2);
    g_w32(ctx, self + RADAR_F16C, 0);
    set_fpr(ctx, 1, g_f32(ctx, G_TRADERMAPCORE_CTOR_FLOAT_80));
    write_f32(ctx, self + RADAR_F170, ctx->fpr[1]);
    g_w32(ctx, SMALL_DATA(SD_RADAR_MODE), 0);
    g_w32(ctx, self + RADAR_F174, 0);
    g_w32(ctx, SMALL_DATA(RADAR_CORE_INSTANCE), self);
    g_w32(ctx, self + RADAR_MODEL_TABLE, 0x3C);
    g_w32(ctx, self + RADAR_F198, 0);
    write_f32(ctx, self + RADAR_F19C, ctx->fpr[0]);
    g_w32(ctx, self + RADAR_F184, 0);
    write_f32(ctx, self + RADAR_F188, ctx->fpr[0]);
    write_f32(ctx, self + RADAR_F18C, ctx->fpr[0]);
    write_f32(ctx, self + RADAR_F190, ctx->fpr[0]);
    /* mode-dependent radar flags */
    if (guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1) {
        g_w32(ctx, self + RADAR_FLAGS, RADAR_FLAGS_DEFAULT);         /* lis 0x80 (= 0x00800000); addi 0x810 */
        g_w32(ctx, SMALL_DATA(SD_RADAR_MODE), 2);
    } else {
        g_w32(ctx, self + RADAR_FLAGS, RADAR_FLAGS_DEFAULT);         /* lis 0x80; addi 0x810 (r0) */
    }
    guest_call(ctx, PSO3_Mode_StubbedModeFlag);
    set_fpr(ctx, 0, g_f32(ctx, RADAR_F32_0_8));
    write_f32(ctx, self + RADAR_F1A0, ctx->fpr[0]);
    /* no map file loaded: the radar deletes itself */
    if (g_u32(ctx, SMALL_DATA(SD_RADAR_AREA_LIST)) == 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[3] = self;
    ctx->fpr[31] = s31; ctx->ps1[31] = (f64)(f32)t31;
    ctx->fpr[30] = s30; ctx->ps1[30] = (f64)(f32)t30;
    for (u32 i = 0; i < 6; i++) ctx->gpr[26 + i] = saved[i];
    port_frame_leave(ctx, 0x40);
}

/** 80113264 PSO3_TRaderMapCore_CreateIfModeVariant2 (29 instructions). Creates the radar map core object unless the stubbed mode flag and variant-2 are both active. */
void port_TRaderMapCore_CreateIfModeVariant2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* skip creation when both mode checks hold; otherwise the radar uses one of two parent slots by mode */
    if (!((s32)guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1 && (s32)guest_call(ctx, PSO3_Mode_IsVariant2Active) == 1)) {
        if ((s32)guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1) {
            const u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1A4);
            if (p != 0) guest_call(ctx, PSO3_TRaderMapCore_Ctor, p, g_u32(ctx, G_PARTICLE_PARENT_ALT));
        } else {
            const u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1A4);
            if (p != 0) guest_call(ctx, PSO3_TRaderMapCore_Ctor, p, g_u32(ctx, G_OBJ_LAYER_INFO_RADAR));
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 80113354 PSO3_SysInit_SceneRel_Init (55 instructions). Loads the scene's map file and PVM textures, clears the radar state and allocates the scene object. */
void port_SysInit_SceneRel_Init(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* find the map file entry for the current scene and variant */
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    ctx->gpr[30] = scene;
    const u32 variant = guest_call(ctx, PSO3_Area_GetVariantIndex);
    ctx->gpr[31] = variant;
    const u32 list = guest_call(ctx, PSO3_Area_GetMapFileList, scene);
    u32 entry = list + (variant << 3);
    ctx->gpr[31] = entry;
    guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, g_u32(ctx, entry + 4), G_STR_R_REL /* lis -0x7fc1; addi 0x248 */);
    /* load the file entry and its PVM texture list */
    const u32 file = guest_call(ctx, PSO3_FileEntry_Create, sp + 8);
    g_w32(ctx, SMALL_DATA(SD_RADAR_AREA_LIST), file);
    if (file != 0 && g_u32(ctx, file + 4) != 0) {
        guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, g_u32(ctx, entry + 4), GUEST_R2 - 0x6684);
        guest_call(ctx, PSO3_TexList_LoadPvmInto, sp + 8, g_u32(ctx, g_u32(ctx, SMALL_DATA(SD_RADAR_AREA_LIST)) + 4));
    }
    guest_call(ctx, PSO3_File_SetCurrentDir, GUEST_R2 - 0x6680);
    g_w32(ctx, G_QVM_G_WRITING, 0);
    guest_call(ctx, PSO3_RadarMap_LoadAssets);
    /* hand the loaded file to the scene object, then clear the radar state */
    const u32 held = g_u32(ctx, SMALL_DATA(SD_RADAR_AREA_LIST));
    ctx->gpr[31] = held;
    if (held != 0) {
        const u32 obj = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
        guest_call(ctx, PSO3_AllocFromAndZero_Thunk, obj, held);
    }
    ctx->gpr[3] = 0;
    g_w32(ctx, SMALL_DATA(SD_RADAR_ICON_COUNT), 0);
    g_w8(ctx, SMALL_DATA(-0x5444), 0);
    g_w32(ctx, SMALL_DATA(-0x5440), 0);
    g_w32(ctx, SMALL_DATA(SD_RADAR_ENABLED), 1);
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/* shared body of the two MapInd0_Apply loops: bind (or clear) the effect of one table entry */
static void w55_mapind_bind(CPUState* ctx, u32 self, u32 e) {
    const u32 mapind = guest_call(ctx, PSO3_MapInd0_Find, self, g_u16(ctx, e + MAPIND_REC_ID));
    ctx->gpr[25] = mapind;
    if (mapind != 0) {
        u32 value = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
        if (value != 0) value = guest_call(ctx, PSO3_TTecRaFoieEff_Ctor, value, g_u8(ctx, mapind + MAPIND_REC_ARG4), self);
        g_w32(ctx, e + MAPIND_EFFECT, value);
        g_w32(ctx, e + MAPIND_ANIM_PTR, g_u32(ctx, MAPIND_PTR_TABLE + (g_u8(ctx, mapind + MAPIND_REC_KIND) << 2)));
        g_w8(ctx, e + MAPIND_BYTE_E, g_u8(ctx, MAPIND_BYTE_TABLE + g_u8(ctx, mapind + MAPIND_REC_ARG3)));
        g_w8(ctx, e + MAPIND_BYTE_F, g_u8(ctx, mapind + MAPIND_REC_ARG4));
    } else {
        g_w32(ctx, e + MAPIND_EFFECT, 0);
        g_w32(ctx, e + MAPIND_ANIM_PTR, 0);
        g_w8(ctx, e + MAPIND_BYTE_E, 0);
        g_w8(ctx, e + MAPIND_BYTE_F, 0);
    }
}

/** 8011E1A8 PSO3_MapInd0_Apply (118 instructions). For every flagged entry of both tables of every group, looks up the MapInd0 record and creates its effect object. */
void port_MapInd0_Apply(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old25 = ctx->gpr[25], old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->gpr[26] = self;
    if (g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) != 0) {
        u32 group = g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + ANIMMGR_GROUPS);
        s32 g = 0;
        for (;;) {
            ctx->gpr[3] = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
            if (!(g < g_s16(ctx, ctx->gpr[3] + ANIMMGR_GROUP_COUNT))) break;
            ctx->gpr[31] = group; ctx->gpr[30] = (u32)g;
            /* first table: entries flagged active without an effect yet get one bound */
    u32 p = g_u32(ctx, group + MAPGRP_TABLE_A);
            for (s32 i = 0; i < g_s32(ctx, group + MAPGRP_COUNT_A); i++, p += MAPENT_A_SIZE) {
                ctx->gpr[29] = p; ctx->gpr[28] = (u32)i;
                if ((g_u32(ctx, p + MAPENT_A_FLAGS) & MAPENT_ACTIVE) == 0) continue;
                const u32 e = g_u32(ctx, p);
                ctx->gpr[27] = e;
                if (g_u32(ctx, e + MAPIND_EFFECT) != 0) continue;
                w55_mapind_bind(ctx, self, e);
            }
            /* second table: same, entry pointer is the first word of each record */
    u32 q = g_u32(ctx, group + MAPGRP_TABLE_B);
            for (s32 i = 0; i < g_s32(ctx, group + MAPGRP_COUNT_B); i++, q += MAPENT_B_SIZE) {
                ctx->gpr[27] = q; ctx->gpr[28] = (u32)i;
                if ((g_u32(ctx, q + MAPENT_B_FLAGS) & MAPENT_ACTIVE) == 0) continue;
                const u32 e = g_u32(ctx, q);
                ctx->gpr[29] = e;
                if (g_u32(ctx, e + MAPIND_EFFECT) != 0) continue;
                w55_mapind_bind(ctx, self, e);
            }
            g++;
            group += MAPGRP_SIZE;
        }
    }
    ctx->gpr[25] = old25; ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8011F040 PSO3_SysInit_MapGvm_Term (65 instructions). Frees the map/GVM buffers and releases the texture, then resets the current dir if needed. */
void port_SysInit_MapGvm_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* free the four map/GVM buffers */
    static const s32 bufs_a[4] = { MAPIND_BUFFER, SCN_BBIN_BUFFER, -0x535C, TREL_BUFFER };
    for (int i = 0; i < 4; i++) {
        ctx->gpr[3] = g_u32(ctx, SMALL_DATA(bufs_a[i]));
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
            g_w32(ctx, SMALL_DATA(bufs_a[i]), 0);
        }
    }
    /* release the texture list of the animation script manager */
    ctx->gpr[3] = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
    if (ctx->gpr[3] != 0) {
        ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + ANIMMGR_TEXLIST);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, ctx->gpr[3]);
            ctx->gpr[3] = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
            g_w32(ctx, ctx->gpr[3] + ANIMMGR_TEXLIST, 0);
        }
    }
    /* free the remaining buffers and clear the manager */
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(SCN_COLL_BUFFER));
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
        g_w32(ctx, SMALL_DATA(SCN_COLL_BUFFER), 0);
    }
    guest_call(ctx, PSO3_OperatorDelete_Thunk7);
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(NREL_BUFFER));
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
        g_w32(ctx, SMALL_DATA(NREL_BUFFER), 0);
    }
    g_w32(ctx, SMALL_DATA(SCN_COLL_FILE), 0);
    g_w32(ctx, G_GAME_ANIM_SCRIPT_MGR, 0);
    /* reset the current directory when it still names the stage directory */
    const u32 str = guest_call(ctx, PSO3_Global_GetAddr4678d8);
    if (guest_call(ctx, SDK_strncmp, str, g_u32(ctx, SMALL_DATA(CURRENT_DIR_PTR)), 0x10) == 0)
        guest_call(ctx, PSO3_File_SetCurrentDir, GUEST_R2 - 0x6624);
    port_frame_leave(ctx, 0x10);
}

/** 8011F5DC PSO3_TScene_LoadCollision2 (70 instructions). Builds the asset file name from the argument, sizes it, allocates a buffer (capped at 0x10000 in sub 0xF), loads the file and registers it with the global array, or calls the debug nop when nothing loaded. */
void port_TScene_LoadCollision2(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = name;
    guest_call(ctx, PSO3_OperatorNewViaThunk3, name);
    g_w32(ctx, SMALL_DATA(SCN_COLL_FILE), 0);
    g_w32(ctx, SMALL_DATA(SCN_COLL_BUFFER), 0);
    g_w32(ctx, SMALL_DATA(SCN_COLL_CAPACITY), 0);
    /* build the asset file name and size the file */
    guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, name, G_SUFFIX_C_REL /* lis -0x7fc1; addi 0x420 */);
    const u32 size = guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 8);
    ctx->gpr[31] = size;
    const u32 minimum = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xF ? 0x10000u : 0;
    /* allocate a buffer (at least 0x10000 in sub 0xF) and load the file into it */
    const u32 want = scene_buffer_want(ctx, (s32)size, minimum);
    if (want) {
        const u32 buf = scene_buffer_alloc(ctx, want);
        g_w32(ctx, SMALL_DATA(SCN_COLL_BUFFER), buf);
        if (buf) {
            const u32 loaded = guest_call(ctx, PSO3_File_LoadCached, sp + 8, buf);
            g_w32(ctx, SMALL_DATA(SCN_COLL_FILE), loaded);
            g_w32(ctx, SMALL_DATA(SCN_COLL_CAPACITY), want);
        }
    }
    /* register the loaded collision, or report nothing loaded */
    if (g_u32(ctx, SMALL_DATA(SCN_COLL_FILE)) != 0 && guest_call(ctx, PSO3_GetGlobal58B8) != 0) {
        const u32 global = guest_call(ctx, PSO3_GetGlobal58B8);
        guest_call(ctx, PSO3_Array_InsertStride18, global, g_u32(ctx, g_u32(ctx, SMALL_DATA(SCN_COLL_FILE))));
    } else {
        guest_call(ctx, PSO3_Nop, G_STR_TSCENE_CANNOT_LOAD_COLLISION_DATA /* lis -0x7fc1; addi 0x428 */);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8011F6F4 PSO3_StageSub_LoadMapGvm (95 instructions). Resets the stage globals, looks up the map file list, then loads the NRel/PVM texture list, collision, TRel, TAM, BBin and MapInd0 files. */
void port_StageSub_LoadMapGvm(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    u32 r29 = old29, r30 = old30, r31 = old31;   /* r30/r31 are read uninitialised when the table lookup fails */
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* reset the stage globals */
    g_w32(ctx, SMALL_DATA(-0x5368), 0);
    const u32 key = g_u32(ctx, G_STAGE_MAP_ID);
    g_w32(ctx, SMALL_DATA(NREL_BUFFER), 0);
    g_w32(ctx, SMALL_DATA(SCN_COLL_BUFFER), 0);
    g_w32(ctx, SMALL_DATA(TREL_BUFFER), 0);
    g_w32(ctx, G_GAME_ANIM_SCRIPT_MGR_ON, 0);
    g_w32(ctx, SMALL_DATA(SCN_BBIN_BUFFER), 0);
    g_w32(ctx, SMALL_DATA(MAPIND_BUFFER), 0);
    g_w32(ctx, SMALL_DATA(-0x5354), 0);
    g_w32(ctx, SMALL_DATA(NREL_SIZE), 0);
    g_w32(ctx, SMALL_DATA(SCN_COLL_CAPACITY), 0);
    g_w32(ctx, SMALL_DATA(TREL_SIZE), 0);
    g_w32(ctx, SMALL_DATA(SCN_TAM_CAPACITY), 0);
    g_w32(ctx, SMALL_DATA(SCN_BBIN_SIZE), 0);
    g_w32(ctx, SMALL_DATA(MAPIND_SIZE), 0);
    g_w32(ctx, SMALL_DATA(NREL_TYPE), 0xFFFFFFFFu);
    ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31;
    /* look up the map file list for the stage key */
    if ((s32)guest_call(ctx, PSO3_TableA7d38_GetTriple, key, sp + 8) == 1) {
        r31 = guest_call(ctx, PSO3_Area_GetMapFileList, g_u32(ctx, sp + 8));
        const u32 idx = g_u32(ctx, sp + 0xC);
        ctx->gpr[31] = r31;
        g_w32(ctx, SMALL_DATA(STAGE_MAP_INDEX), idx);
        r30 = g_u32(ctx, r31 + (idx << 3) + 4);
        ctx->gpr[30] = r30;
    }
    guest_call(ctx, PSO3_File_SetCurrentDir, g_u32(ctx, SMALL_DATA(CURRENT_DIR_PTR)));
    /* load NRel, then the PVM texture list (battle variant file first) */
    guest_call(ctx, PSO3_StageSub_LoadNRel, r30);
    const u32 tex = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
    if (tex != 0 && g_u32(ctx, tex + ANIMMGR_TEXLIST) != 0) {
        r29 = 0;
        ctx->gpr[29] = r29;
        if ((s32)guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1) {
            const u32 i1 = g_u32(ctx, SMALL_DATA(STAGE_MAP_INDEX));
            guest_call(ctx, PSO3_BuildAssetFileName, sp + 0x14, g_u32(ctx, r31 + (i1 << 3)), G_SUFFIX_M_GVM /* lis -0x7fc1; addi 0x44c */);
            r29 = guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 0x14);
            ctx->gpr[29] = r29;
        }
        if ((s32)r29 <= 0) {
            const u32 i2 = g_u32(ctx, SMALL_DATA(STAGE_MAP_INDEX));
            guest_call(ctx, PSO3_BuildAssetFileName, sp + 0x14, g_u32(ctx, r31 + (i2 << 3)), G_SUFFIX_DEFAULT_GVM /* lis -0x7fc1; addi 0x454 */);
        }
        const u32 list = g_u32(ctx, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) + ANIMMGR_TEXLIST);
        guest_call(ctx, PSO3_TexList_LoadPvmInto, sp + 0x14, list);
    }
    /* load collision, TRel, TAM, BBin and MapInd0 */
    guest_call(ctx, PSO3_TScene_LoadCollision2, r30);
    guest_call(ctx, PSO3_StageSub_LoadTRel, r30);
    guest_call(ctx, PSO3_Stage_LoadTam, r30);
    guest_call(ctx, PSO3_Stage_LoadBBin, r30);
    guest_call(ctx, PSO3_MapInd0_Load, r30);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x6650));
    g_w32(ctx, SMALL_DATA(SD_SCENE_NODE_MODE), 0);
    g_w8(ctx, G_SCENE_DRAW_ENABLED, 1);
    g_w32(ctx, SMALL_DATA(SD_SCENE_POSE_CB), 0);
    g_w32(ctx, SMALL_DATA(SD_SCENE_NODE_CB), 0);
    g_w32(ctx, G_SCENE_PRE_DRAW_HOOK, 0);
    write_f32(ctx, G_SCENE_FAR_MARGIN, ctx->fpr[0]);
    ctx->gpr[3] = 1;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/** 80120280 PSO3_SceneInit_IsAborted_Thunk2 (31 instructions). Runs the init callbacks of list `index` in order; returns 0 if SceneInit_IsAborted trips before one, else 1. */
void port_SceneInit_IsAborted_Thunk2(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* list of init callbacks for this index (8 bytes per entry) */
    u32 list = g_u32(ctx, G_DESTROY_CHAIN_TABLES /* lis -0x7fbb; addi -0x318 */ + (index << 2));
    ctx->gpr[31] = list;
    if (list == 0) { ctx->gpr[3] = 1; ctx->gpr[30] = old30; ctx->gpr[31] = old31; port_frame_leave(ctx, 0x10); return; }
    for (;;) {
        const u32 fn = g_u32(ctx, list);
        ctx->gpr[30] = fn;
        if (fn == 0) { ctx->gpr[3] = 1; break; }
        if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) { ctx->gpr[3] = 0; break; }
        ctx->gpr[12] = fn; ctx->ctr = fn; guest_call(ctx, fn, 0);
        list += 8;
        ctx->gpr[31] = list;
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80120C04 PSO3_Scene_GetCurrentSceneObj_Thunk5 (40 instructions). For the current scene's record list, calls the per-kind handler (table at 0x80455FA0) on every entry flagged 4 and not 2, then sets flags |= 6. */
void port_Scene_GetCurrentSceneObj_Thunk5(CPUState* ctx) {
    u32 saved[4];
    for (u32 i = 0; i < 4; i++) saved[i] = ctx->gpr[28 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + 0x10 + 4 * i, saved[i]);   /* stmw r28 */
    /* record list of the current scene object */
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
    const u32 table = G_FREE_TABLE_B;                      /* lis -0x7fb6; addi 0x7e10 */
    const u32 list = g_u32(ctx, table + (scene << 2));
    ctx->gpr[3] = table;
    ctx->gpr[4] = list;
    if (list != 0) {
        ctx->gpr[30] = g_u32(ctx, list + 8);
        ctx->gpr[29] = list + 0x10;
        ctx->gpr[28] = 0;
        ctx->gpr[31] = G_PTR_TSET_EVENT_SINGLETON_NOP_SLOT0;                     /* lis -0x7fbb; addi 0x5fa0 */
        /* for each 0x14-byte record flagged 4 but not 2: call its kind handler, then mark it 6 */
    while ((s32)ctx->gpr[28] < (s32)ctx->gpr[30]) {
            const u32 rec = ctx->gpr[29];
            ctx->gpr[3] = (u32)g_s16(ctx, rec + 4);
            if (!(ctx->gpr[3] & 2) && (ctx->gpr[3] & 4)) {
                const u32 method = g_u32(ctx, ctx->gpr[31] + ((u32)g_s16(ctx, rec + 6) << 2));
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, rec);
                g_w16(ctx, rec + 4, (u32)g_s16(ctx, rec + 4) | 6);
            }
            ctx->gpr[28]++;
            ctx->gpr[29] += 0x14;
        }
    }
    for (u32 i = 0; i < 4; i++) ctx->gpr[28 + i] = saved[i];
    port_frame_leave(ctx, 0x20);
}

/** 80122C90 PSO3_Area_ApplyStateEntry (37 instructions). Looks up the area's table (r13-0x52F0, 8 bytes per area) and its state entry; if both exist and the state has a valid count, loads the object and enemy dat from the entry. */
void port_Area_ApplyStateEntry(CPUState* ctx) {
    const u32 area = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = area;
    /* find the area table entry and the area state */
    const u32 lookup = guest_call(ctx, PSO3_Area_Lookup, area);
    ctx->gpr[31] = lookup;
    const u32 state = guest_call(ctx, PSO3_AreaState_Get0, area);
    const u32 table = g_u32(ctx, SMALL_DATA(AREAEVT_TABLE));
    const u32 off = lookup << 3;
    const u32 list = g_u32(ctx, table + off);
    if (list != 0 && (s32)(g_u32(ctx, table + off + 4) - 1) >= (s32)state) {
        const u32 off2 = state << 3;
        const u32 entry = g_u32(ctx, list + off2);
        if (entry != 0) {
            const u32 cnt = g_u32(ctx, list + off2 + 4);
            ctx->gpr[3] = cnt;
            if ((s32)(cnt - 1) >= 0)
                guest_call(ctx, PSO3_SetData_LoadObjectAndEnemyDat, area, g_u32(ctx, entry));
        }
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80124EC4 PSO3_Scene_LinkSubToRecordList (61 instructions). For each 0x48-byte record (r3 = array, r4 = count) that is not flagged 8 or 2, has id != -1 and is flagged 1 or has +0xE == 0, fetches a sub object, links it both ways, copies the ids and calls its vtable slot 0x13C; clears flag 1 afterwards. */
void port_Scene_LinkSubToRecordList(CPUState* ctx) {
    const u32 list = ctx->gpr[3], count = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = count;
    ctx->gpr[31] = list;
    ctx->gpr[30] = 0;
    while ((s32)ctx->gpr[30] < (s32)ctx->gpr[29]) {
        const u32 p = ctx->gpr[31];
        ctx->gpr[3] = (u32)g_s16(ctx, p + SETENEMY_FLAGS);
        bool skip = false;
        if (ctx->gpr[3] & 8) skip = true;
        else if (ctx->gpr[3] & 2) skip = true;
        else if (g_s16(ctx, p + SETENEMY_FIELD_0) == -1) skip = true;
        else if (!(ctx->gpr[3] & 1) && g_s16(ctx, p + SETENEMY_FIELD_E) != 0) skip = true;
        if (!skip) {
            /* fetch a sub object for the record, link both ways and run its setup */
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSubAlt4, p);
            if (sub != 0) {
                g_w32(ctx, p + SETENEMY_OBJECT, sub);
                g_w16(ctx, p + SETENEMY_FLAGS, (u32)g_s16(ctx, p + SETENEMY_FLAGS) | 2);
                g_w16(ctx, sub + SPAWN_FIELD_28, (u32)g_s16(ctx, p + SETENEMY_FIELD_C));
                g_w16(ctx, sub + SPAWN_FIELD_2A, (u32)g_s16(ctx, p + SETENEMY_FIELD_E));
                g_w16(ctx, sub + SPAWN_FIELD_2C, (u32)g_s16(ctx, p + SETENEMY_FIELD_4));
                g_w32(ctx, sub + SPAWN_SETREC, p);
                const s32 id = g_s16(ctx, sub + SPAWN_FIELD_2C);
                if (id != -1) {
                    const u32 table = g_u32(ctx, SMALL_DATA(DATABUF_521C));
                    const u32 method = g_u32(ctx, g_u32(ctx, sub + OBJ_VTABLE) + VT_SETUP_SPAWN);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, sub, table + (u32)id * 0xCu);
                }
            } else {
                ctx->gpr[3] = 0;
                g_w32(ctx, p + SETENEMY_OBJECT, 0);
            }
            g_w16(ctx, p + SETENEMY_FLAGS, (u32)g_s16(ctx, p + SETENEMY_FLAGS) & ~1u);
        }
        ctx->gpr[30]++;
        ctx->gpr[31] += SETENEMY_SIZE;
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80125638 PSO3_Scene_GetCurrentObjAndTransforms (57 instructions). Stores the current scene object, applies the pending transform and link steps for its 0x18-byte record (flags at +8 / +0xC), handles the extra entry at r13-0x5244/-0x5240 and sets self+0x1C = 1. */
void port_Scene_GetCurrentObjAndTransforms(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
    g_w32(ctx, SMALL_DATA(SD_SET_SCENE), scene);
    /* record of the current scene: apply pending object / enemy set steps */
    const u32 rec = SETREC_BASE + scene * SETREC_SIZE;
    ctx->gpr[30] = rec;
    if (!(g_u32(ctx, rec + SETREC_OBJ_FLAGS) & 2)) {
        guest_call(ctx, PSO3_SetTransform_ApplyToPointAndAngle_Thunk, g_u32(ctx, SMALL_DATA(SD_SETOBJ_BUFFER)), g_u32(ctx, rec));
        g_w32(ctx, rec + SETREC_OBJ_FLAGS, g_u32(ctx, rec + SETREC_OBJ_FLAGS) | 2);
    }
    if (!(g_u32(ctx, rec + SETREC_ENEMY_FLAGS) & 4)) {
        guest_call(ctx, PSO3_SetTransform_ApplyToPointAndAngle_Thunk2, g_u32(ctx, SMALL_DATA(SD_SETENEMY_BUFFER)), g_u32(ctx, rec + SETREC_ENEMY_COUNT));
        g_w32(ctx, rec + SETREC_ENEMY_FLAGS, g_u32(ctx, rec + SETREC_ENEMY_FLAGS) | 4);
    }
    if (g_u32(ctx, rec + SETREC_OBJ_FLAGS) & 2)
        guest_call(ctx, PSO3_Handler_DispatchById_Thunk, g_u32(ctx, SMALL_DATA(SD_SETOBJ_BUFFER)), g_u32(ctx, rec));
    if (g_u32(ctx, rec + SETREC_ENEMY_FLAGS) & 4)
        guest_call(ctx, PSO3_Scene_LinkSubToRecordList, g_u32(ctx, SMALL_DATA(SD_SETENEMY_BUFFER)), g_u32(ctx, rec + SETREC_ENEMY_COUNT));
    /* door records loaded by Set_LoadDoorDat */
    const s32 extra = g_s32(ctx, SMALL_DATA(SD_DOORREC_COUNT));
    if (extra > 0) {
        guest_call(ctx, PSO3_SetTransform_ApplyToPointAndAngle_Thunk, g_u32(ctx, SMALL_DATA(SD_DOORREC_BUFFER)), (u32)extra);
        guest_call(ctx, PSO3_Handler_FindById_Thunk, self, g_u32(ctx, SMALL_DATA(SD_DOORREC_BUFFER)), g_u32(ctx, SMALL_DATA(SD_DOORREC_COUNT)));
    }
    g_w32(ctx, self + 0x1C, 1);
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801258E8 PSO3_Set_LoadDoorDat (90 instructions). Loads the door .dat of set (a, b, c) into a new buffer and byte-swaps/initialises each 0x44-byte record; returns 1, or 0 on failure. */
void port_Set_LoadDoorDat(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 result = 0;
    const u32 table = g_u32(ctx, SMALL_DATA(AREAEVT_TABLE)), off = a << 3;
    const u32 sub = g_u32(ctx, table + off);
    if (sub != 0 && (s32)(g_u32(ctx, table + off + 4) - 1) >= (s32)b) {
        const u32 rec = g_u32(ctx, sub + (b << 3));
        ctx->gpr[28] = rec;
        if (rec != 0 && (s32)(g_u32(ctx, sub + (b << 3) + 4) - 1) >= (s32)c) {
            if (guest_call(ctx, PSO3_Mode_UseAltAssetSet) != 0)
                guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, g_u32(ctx, rec + 8), G_STR_AD_DAT /* lis -0x7fc1; addi 0xb94 */);
            else
                guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, g_u32(ctx, rec + 8), G_STR_D_DAT /* lis -0x7fc1; addi 0xb9c */);
            /* size the door file, allocate, read it and initialise every record */
    const u32 size = guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 8);
            if ((s32)size >= 0) {
                const u32 count = size / DOORREC_SIZE;
                g_w32(ctx, SMALL_DATA(SD_DOORREC_COUNT), count);
                const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, count * DOORREC_SIZE);
                g_w32(ctx, SMALL_DATA(SD_DOORREC_BUFFER), buf);
                if (buf != 0) {
                    guest_call(ctx, PSO3_File_Read_8004D528, sp + 8, buf);
                    u32 bytes = 0;
                    ctx->gpr[28] = 0; ctx->gpr[29] = 0xFFFF; ctx->gpr[30] = 0xFFFFFFFFu;
                    for (s32 i = 0; i < g_s32(ctx, SMALL_DATA(SD_DOORREC_COUNT)); i++, bytes += DOORREC_SIZE) {
                        ctx->gpr[27] = (u32)i; ctx->gpr[31] = bytes;
                        guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk7, g_u32(ctx, SMALL_DATA(SD_DOORREC_BUFFER)) + bytes);
                        g_w16(ctx, g_u32(ctx, SMALL_DATA(SD_DOORREC_BUFFER)) + bytes + 2, 0);
                        g_w16(ctx, g_u32(ctx, SMALL_DATA(SD_DOORREC_BUFFER)) + bytes + 8, 0xFFFF);
                        g_w16(ctx, g_u32(ctx, SMALL_DATA(SD_DOORREC_BUFFER)) + bytes + 4, 0xFFFF);
                    }
                    result = 1;
                }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 80125FD4 PSO3_SetData_LoadAreaSets (134 instructions). Frees the previous area sets (sub 0, scene 0 only), then loads the object and enemy set tables of the current scene into freshly allocated 32-byte aligned buffers via ARAM and patches their ids from the record lists. */
void port_SetData_LoadAreaSets(CPUState* ctx) {
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 recs = SETREC_BASE;   /* lis -0x7fb6; addi 0x7ee8 */
    const u32 tbl = G_DATABUF_BASE;    /* lis -0x7fb6; addi 0x7e58 */
    /* first scene of sub 0: drop the old sets and load the object and enemy set tables */
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0 && guest_call(ctx, PSO3_Scene_GetCurrentSceneObj) == 0) {
        g_w32(ctx, recs, 0);
        g_w32(ctx, recs + SETREC_OBJ_FLAGS, 0);
        g_w32(ctx, recs + SETREC_ENEMY_COUNT, 0);
        g_w32(ctx, recs + SETREC_ENEMY_FLAGS, 0);
        ctx->gpr[31] = tbl;
        for (u32 i = 0; i < 2; i++) {
            const u32 item = g_u32(ctx, tbl + i * 4);
            if (item != 0) {
                guest_call(ctx, PSO3_PrioList_InsertSorted, g_u32(ctx, SMALL_DATA(DATAHEAP_525C)), item);
                g_w32(ctx, tbl + i * 4, 0);
            }
        }
        guest_call(ctx, PSO3_Table_ResetTwoArraysAlt);
        guest_call(ctx, PSO3_Table_ResetTwoArrays);
        guest_call(ctx, PSO3_SetData_LoadObjectSetsForScene);
        guest_call(ctx, PSO3_SetData_LoadEnemySetsForScene);
    }
    g_w32(ctx, SMALL_DATA(SD_SETOBJ_BUFFER), 0);
    g_w32(ctx, SMALL_DATA(SD_SETENEMY_BUFFER), 0);
    g_w32(ctx, SMALL_DATA(SD_SETOBJ_COUNT), 0);
    g_w32(ctx, SMALL_DATA(SD_SETENEMY_COUNT), 0);
    /* object sets: allocate a 32-byte aligned buffer, read it from ARAM and patch ids from the record list */
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
    ctx->gpr[31] = scene;
    const u32 rec = recs + scene * SETREC_SIZE;
    ctx->gpr[30] = rec;
    u32 size1 = g_u32(ctx, rec) * SETOBJ_SIZE;
    ctx->gpr[28] = size1;
    if ((s32)size1 > 0) {
        size1 = (size1 + 0x1F) & 0xFFFFFFE0u;
        ctx->gpr[28] = size1;
        g_w32(ctx, SMALL_DATA(SD_SETOBJ_BUFFER), guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size1));
    }
    if (g_u32(ctx, SMALL_DATA(SD_SETOBJ_BUFFER)) != 0) {
        guest_call(ctx, PSO3_Aram_WriteSync_Thunk, g_u32(ctx, SMALL_DATA(DATAHEAP_525C)), g_u32(ctx, tbl + scene * 8), g_u32(ctx, SMALL_DATA(SD_SETOBJ_BUFFER)), size1, 1);
        u32 p = g_u32(ctx, SMALL_DATA(SD_SETOBJ_BUFFER)), q = g_u32(ctx, rec + SETREC_OBJ_IDS);
        for (s32 i = 0; i < g_s32(ctx, rec); i++) {
            ctx->gpr[3] = g_u16(ctx, p + SETOBJ_ID);
            if (g_u16(ctx, p + SETOBJ_ID) == g_u16(ctx, q)) g_w16(ctx, p + SETOBJ_FLAGS, (u32)g_s16(ctx, q + 2));
            p += 0x44; q += 8;
        }
        g_w32(ctx, rec + 8, g_u32(ctx, rec + SETREC_OBJ_FLAGS) & ~2u);
        g_w32(ctx, SMALL_DATA(SD_SETOBJ_COUNT), g_u32(ctx, rec));
    }
    /* enemy sets: same */
    u32 size2 = g_u32(ctx, rec + SETREC_ENEMY_COUNT) * SETENEMY_SIZE;
    ctx->gpr[29] = size2;
    if ((s32)size2 > 0) {
        size2 = (size2 + 0x1F) & 0xFFFFFFE0u;
        ctx->gpr[29] = size2;
        g_w32(ctx, SMALL_DATA(SD_SETENEMY_BUFFER), guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size2));
    }
    if (g_u32(ctx, SMALL_DATA(SD_SETENEMY_BUFFER)) != 0) {
        guest_call(ctx, PSO3_Aram_WriteSync_Thunk, g_u32(ctx, SMALL_DATA(DATAHEAP_525C)), g_u32(ctx, tbl + scene * 8 + 4), g_u32(ctx, SMALL_DATA(SD_SETENEMY_BUFFER)), size2, 1);
        u32 p = g_u32(ctx, SMALL_DATA(SD_SETENEMY_BUFFER)), q = g_u32(ctx, rec + SETREC_ENEMY_IDS);
        for (s32 i = 0; i < g_s32(ctx, rec + 4); i++) {
            ctx->gpr[3] = g_u16(ctx, p + SETENEMY_ID);
            if (g_u16(ctx, p + SETENEMY_ID) == g_u16(ctx, q)) g_w16(ctx, p + SETENEMY_FLAGS, (u32)g_s16(ctx, q + 2));
            p += 0x48; q += 8;
        }
        g_w32(ctx, rec + SETREC_ENEMY_FLAGS, g_u32(ctx, rec + SETREC_ENEMY_FLAGS) & ~4u);
        g_w32(ctx, SMALL_DATA(SD_SETENEMY_COUNT), g_u32(ctx, rec + 4));
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80132590 PSO3_AreaRef_EnterArea (36 instructions). Sets the current scene and global from the area record, then calls the handler (record stride 0xC at 0x80458D28, slot +4) for the door-dat index if one exists, else for the area id. */
void port_AreaRef_EnterArea(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Scene_SetCurrent, g_u32(ctx, self + AREAREF_CUR));
    guest_call(ctx, PSO3_Global_Set5398, g_u32(ctx, self + AREAREF_PARAM));
    /* index = the door-dat area if there is one, else the current area; call its enter handler */
    u32 index;
    if (guest_call(ctx, PSO3_Area_GetDoorDatInfo, g_u32(ctx, self + AREAREF_CUR), sp + 8) != 0) index = g_u32(ctx, sp + 8);
    else index = g_u32(ctx, self + AREAREF_CUR);
    const u32 rec = AREA_HANDLER_TABLE + index * AREA_HANDLER_SIZE;
    ctx->gpr[0] = index * AREA_HANDLER_SIZE;
    const u32 method = g_u32(ctx, rec + AREA_HANDLER_ENTER);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, rec);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80132620 PSO3_AreaRef_LeaveArea (39 instructions). Calls the leave handler (vtable-like table at 0x80458D28, 0xC bytes per entry, method at +8) for the door info area if there is one, else for the current area, then shifts current/next area fields and calls the SetCurrent thunk. */
void port_AreaRef_LeaveArea(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 handlers = AREA_HANDLER_TABLE;   /* lis -0x7fba; addi -0x72d8 */
    ctx->gpr[31] = self;
    u32 entry;
    if (guest_call(ctx, PSO3_Area_GetDoorDatInfo, g_u32(ctx, self + AREAREF_CUR), sp + 8) != 0)
        entry = handlers + g_u32(ctx, sp + 8) * AREA_HANDLER_SIZE;
    else
        entry = handlers + g_u32(ctx, self + AREAREF_CUR) * AREA_HANDLER_SIZE;
    const u32 method = g_u32(ctx, entry + AREA_HANDLER_LEAVE);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, entry);
    /* shift current -> previous, next -> current */
    g_w32(ctx, self, g_u32(ctx, self + AREAREF_CUR));
    g_w32(ctx, self + AREAREF_CUR, g_u32(ctx, self + AREAREF_NEXT));
    g_w32(ctx, self + AREAREF_PARAM, g_u32(ctx, self + AREAREF_NEXT_PARAM));
    guest_call(ctx, PSO3_Area_SetCurrent_Thunk, ctx->gpr[3]);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8013F47C PSO3_Scene_GetPlayerSceneObj (36 instructions). Outside scenes 0, 0xF and 0x12, for each of the 4 player slots whose scene object matches the current one, creates the tec luker (arg 10). */
void port_Scene_GetPlayerSceneObj(CPUState* ctx) {
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* only outside scenes 0, 0xF, 0x12: tec luker for each player in the current scene object */
    const s32 sub = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    if (sub != 0xF && sub != 0 && sub != 0x12) {
        for (u32 slot = 0; (s32)slot < 4; slot++) {
            ctx->gpr[30] = slot;
            const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
            ctx->gpr[29] = player;
            if (player == 0) continue;
            const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
            ctx->gpr[31] = scene;
            const u32 cur = guest_call(ctx, PSO3_Object_GetSignedHalf2C, player + PLAYER_SCENE_HALF);
            if ((s32)cur == (s32)scene)
                guest_call(ctx, PSO3_TTecLuker_Create, player, player + PLAYER_POS, player + PLAYER_F838, 0xA);
        }
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80187380 PSO3_CharaCreate_SceneSetup (79 instructions). Scene setup of the character creation screen: area light, camera/view init, camera controller, window system, creation model, icon/back effects, BGM, then either the character select or the character making object. */
void port_CharaCreate_SceneSetup(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Light_SetAreaLight, G_LOGO_AREA_LIGHT /* lis -0x7fbc; addi 0x68e8 */, 4);
    /* camera, view and camera controller */
    guest_call(ctx, PSO3_SysInit_Camera_Init);
    guest_call(ctx, PSO3_SysInit_View_Init);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1D4);
    if (obj) guest_call(ctx, PSO3_TCameraCtrl_Ctor, obj, g_u32(ctx, G_GAME_OBJ_ROOT_B));
    guest_call(ctx, PSO3_TCameraCtrl_SetModeSnap, 8);
    guest_call(ctx, PSO3_CharCreate_SetCameraZoom_Thunk);
    /* textures, text, font, window system */
    guest_call(ctx, PSO3_SysInit_AdPicTex_Init);
    guest_call(ctx, PSO3_SysInit_BackTextTex_Init);
    guest_call(ctx, PSO3_SysInit_LangText_Init);
    guest_call(ctx, PSO3_SysInit_FontTable_Init);
    guest_call(ctx, PSO3_SysInit_Nop5_Init);
    guest_call(ctx, PSO3_WindowSys_Reset, 1);
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (obj) guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, obj);
    /* load the character creation model; stored in small data */
    u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    ctx->gpr[0] = model;
    if (model) {
        model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 1, G_MOTION_MODEL_NAME /* lis -0x7fba; addi -0x2bd0 */, 0, 0, 0, 0);
        ctx->gpr[0] = model;
    }
    g_w32(ctx, G_CHARAMAKE_MOTION_MODEL, ctx->gpr[0]);
    if (ctx->gpr[0] != 0) {
        guest_call(ctx, PSO3_TObjCMIcon_CreateWithPvm);
        guest_call(ctx, PSO3_TCCAeCharaMakeBack_CreateWithEffTag);
        guest_call(ctx, PSO3_Movie_PlayBlocking, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_BGM_PlayFile_8013125C, G_STR_CHARA_ADX /* lis -0x7fc1; addi 0x3f98 */);
        /* existing identity: character select, else the character making object */
    if (guest_call(ctx, PSO3_GetCurrentIdentity_Thunk2) != 0) {
            guest_call(ctx, PSO3_Global_Clear4edc);
            guest_call(ctx, PSO3_Global_Clear31c);
            guest_call(ctx, PSO3_Global_SetMinus1At31);
            guest_call(ctx, PSO3_TChCrCharSelect_Create_Thunk, g_u32(ctx, G_ADLINE_TREE_A));
        } else {
            guest_call(ctx, PSO3_Global_Set4edcOne);
            guest_call(ctx, PSO3_Str_CopyNameFromIdentity);
            guest_call(ctx, PSO3_Global_SetMinus1At31);
            const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0xFFFFu);
            guest_call(ctx, PSO3_TCharaMaking_Create, g_u32(ctx, G_ADLINE_TREE_A), ident + 0x370);
            guest_call(ctx, PSO3_TChCrEffFade_CreateAlt, 0xF, 1);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 801895B4 PSO3_Scene05_CharacterLoad_Enter (24 instructions). Sets the clear colour and return scene, then returns to the saved scene or starts character creation. */
void port_Scene05_CharacterLoad_Enter(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Gx_SetCopyClearRGBA, 0, 0, 0xFF);
    guest_call(ctx, PSO3_PadState_ResetAll);
    guest_call(ctx, PSO3_Scene_SetReturnScene, 1);
    guest_call(ctx, PSO3_ExitReason_Set, 6);
    /* return to the saved scene when flagged, otherwise start character creation */
    if (g_u8(ctx, G_SCENE_RETURN_TO_SAVED_FLAG) != 0) {
        guest_call(ctx, PSO3_Global_Clear4ea0);
        guest_call(ctx, PSO3_Scene_ReturnToSaved);
    } else {
        guest_call(ctx, PSO3_CharaCreate_SceneSetup);
        guest_call(ctx, PSO3_Frame_End_800FC81C);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801C8158 PSO3_WordSelect_LoadSceneFile (132 instructions). Loads the word-select data file for the current mode and copies its header fields to globals. */
void port_WordSelect_LoadSceneFile(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 index = g_u32(ctx, SMALL_DATA(TEXTTBL_MODE));
    ctx->gpr[31] = index;
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xF && (s32)g_u32(ctx, SMALL_DATA(LG_MENU_MODE)) < 0xF) {
        index += 5;
        ctx->gpr[31] = index;
    }
    /* pick the file name for the mode, load it and copy the header words to globals (layout depends on mode) */
    const s32 mode = (s32)g_u32(ctx, SMALL_DATA(TEXTTBL_MODE));
    const u32 name = g_u32(ctx, G_PTR_STR_WS_DATA_JP_BIN /* lis -0x7fb9; addi -0x5840 */ + index * 4);
    u32 f;
    if (mode == 0) {
        f = guest_call(ctx, PSO3_File_LoadDecryptCached, name);
        g_w32(ctx, G_WORDSEL_FILE_MODE0, f);
        g_w32(ctx, G_WORDSEL_STRING_TABLE, g_u32(ctx, f));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_A), g_u32(ctx, f + 4));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_B), g_u32(ctx, f + 8));
        ctx->gpr[3] = g_u32(ctx, f + 0xC);
        g_w32(ctx, G_WORDSEL_ID_KEY_MAP, ctx->gpr[3]);
        g_w32(ctx, G_WORDSEL_TEXT_ENTRY_COUNT, 0x11A);
        g_w32(ctx, G_WORDSEL_RECORD_COUNT, 0x12);
    } else if (mode == 2) {
        f = guest_call(ctx, PSO3_File_LoadDecryptCached, name);
        g_w32(ctx, G_WORDSEL_FILE_MODE2, f);
        g_w32(ctx, G_WORDSEL_STRING_TABLE, g_u32(ctx, f));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_A), g_u32(ctx, f + 4));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_B), g_u32(ctx, f + 8));
        g_w32(ctx, G_WORDSEL_ID_KEY_MAP, g_u32(ctx, f + 0xC));
        g_w32(ctx, G_WORDSEL_INDIRECT_MAP_PTR, g_u32(ctx, f + 0x10));
        g_w32(ctx, G_WORDSEL_GRAMMAR_RULES, g_u32(ctx, f + 0x14));
        ctx->gpr[3] = g_u32(ctx, f + 0x18);
        g_w32(ctx, G_WORDSEL_WORD_TYPE_TABLE, ctx->gpr[3]);
        g_w32(ctx, G_WORDSEL_TEXT_ENTRY_COUNT, 0x126);
        g_w32(ctx, G_WORDSEL_RECORD_COUNT, 0x13);
    } else if (mode == 4) {
        f = guest_call(ctx, PSO3_File_LoadDecryptCached, name);
        g_w32(ctx, G_WORDSEL_FILE_MODE4, f);
        g_w32(ctx, G_WORDSEL_STRING_TABLE, g_u32(ctx, f));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_A), g_u32(ctx, f + 4));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_B), g_u32(ctx, f + 8));
        g_w32(ctx, G_WORDSEL_ID_KEY_MAP, g_u32(ctx, f + 0xC));
        g_w32(ctx, G_WORDSEL_INDIRECT_MAP_PTR, g_u32(ctx, f + 0x10));
        g_w32(ctx, G_WORDSEL_WORD_TYPE_TABLE, g_u32(ctx, f + 0x18));
        g_w32(ctx, G_WORDSEL_GRAMMAR_RULES, g_u32(ctx, f + 0x14));
        ctx->gpr[3] = g_u32(ctx, f + 0x20);
        g_w32(ctx, SMALL_DATA(-0x4A2C), ctx->gpr[3]);
        g_w32(ctx, G_WORDSEL_TEXT_ENTRY_COUNT, 0x126);
        g_w32(ctx, G_WORDSEL_RECORD_COUNT, 0x13);
    } else if (mode == 3) {
        f = guest_call(ctx, PSO3_File_LoadDecryptCached, name);
        g_w32(ctx, G_WORDSEL_FILE_MODE3, f);
        g_w32(ctx, G_WORDSEL_STRING_TABLE, g_u32(ctx, f));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_A), g_u32(ctx, f + 4));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_B), g_u32(ctx, f + 8));
        g_w32(ctx, G_WORDSEL_ID_KEY_MAP, g_u32(ctx, f + 0xC));
        g_w32(ctx, G_WORDSEL_INDIRECT_MAP_PTR, g_u32(ctx, f + 0x10));
        g_w32(ctx, G_WORDSEL_WORD_TYPE_TABLE, g_u32(ctx, f + 0x18));
        ctx->gpr[3] = g_u32(ctx, f + 0x14);
        g_w32(ctx, G_WORDSEL_GRAMMAR_RULES, ctx->gpr[3]);
        g_w32(ctx, G_WORDSEL_TEXT_ENTRY_COUNT, 0x127);
        g_w32(ctx, G_WORDSEL_RECORD_COUNT, 0x13);
    } else {
        f = guest_call(ctx, PSO3_File_LoadDecryptCached, name);
        g_w32(ctx, G_WORDSEL_FILE_MODE1, f);
        g_w32(ctx, G_WORDSEL_STRING_TABLE, g_u32(ctx, f));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_A), g_u32(ctx, f + 4));
        g_w32(ctx, SMALL_DATA(SD_TABLE_SRC_B), g_u32(ctx, f + 8));
        g_w32(ctx, G_WORDSEL_ID_KEY_MAP, g_u32(ctx, f + 0xC));
        g_w32(ctx, G_WORDSEL_INDIRECT_MAP_PTR, g_u32(ctx, f + 0x10));
        g_w32(ctx, G_WORDSEL_WORD_TYPE_TABLE, g_u32(ctx, f + 0x14));
        ctx->gpr[3] = g_u32(ctx, f + 0x18);
        g_w32(ctx, G_WORDSEL_GRAMMAR_RULES, ctx->gpr[3]);
        g_w32(ctx, G_WORDSEL_TEXT_ENTRY_COUNT, 0x126);
        g_w32(ctx, G_WORDSEL_RECORD_COUNT, 0x13);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
