/* AFS archives and ADX audio, game side: the game's wrappers around the CRI middleware (ADXF for AFS partitions,
 * ADXT for streams) used by the Caelum Modkit's AFS, music and voice formats. Read against the PAL instructions;
 * compared with the original PPC code by tools/check_ports_generic.py. The CRI calls themselves stay original
 * code. See pso_ep3_caelum_modkit_port_scope.md, step 6 (sections 1.9 and 1.13). */
#include "port.h"
#include <string.h>

#define g_u32(c, a) mem_read32((c), (a))
#define g_u16(c, a) ((u32)mem_read16((c), (a)))
#define g_s8(c, a) ((s32)(int8_t)mem_read8((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w8(c, a, v) mem_write8((c), (a), (u8)(v))
static const u32 K_ADXF_ReadNw = SDK_ADXF_ReadNw, K_ADXF_GetStat = SDK_ADXF_GetStat, K_ADXF_Open = SDK_ADXF_Open,
                 K_ADXF_OpenAfs = SDK_ADXF_OpenAfs, K_ADXF_Close = SDK_ADXF_Close, K_ADXF_GetPtStat = SDK_ADXF_GetPtStat,
                 K_adxf_ChkPrmPt = SDK_adxf_ChkPrmPt, K_ADXT_StartFname = SDK_ADXT_StartFname, K_ADXT_GetStat = SDK_ADXT_GetStat,
                 K_ADXT_Pause = SDK_ADXT_Pause, K_ADXT_Destroy = SDK_ADXT_Destroy;
/* game helpers */
static const u32 K_SysFree = PSO3_SysFreeIfNotNull_8002C674, K_SysAlloc2 = PSO3_SysAlloc2_8002C6BC, K_strncpy = SDK_strncpy,
                 K_WaitFrame = PSO3_Frame_UpdateAndRender, K_AramFree = PSO3_SysHeap_Free_8038CFEC, K_AramAlloc = PSO3_SysHeap_Alloc_8038CF94;
/* the ADXT handle table (3 handles: two music slots and a jingle slot) */
static const u32 A_AdxHandles = G_SYSFREE_ARG_BLOCK - 0x7348u;   /* 80458CB8 */

/* Fields of the ADXF partition object (PSO3_ADXF_OpenPartitionWithNew and its thunks). */
enum {
    ADXOBJ_PTINFO = 0x0,        /* partition-info buffer (operator new) */
    ADXOBJ_HANDLE = 0x4,        /* ADXF file handle (cleared on construction) */
    ADXOBJ_PTID = 0x8,          /* partition id */
    ADXOBJ_SECTORS = 0xC,       /* sector count for ADXF_ReadNw (cleared on construction) */
    ADXOBJ_LOADED = 0x10,       /* 1 once the partition table is loaded */
    ADXOBJ_VTABLE = 0x14,       /* vtable pointer */
};
#define ADXOBJ_VTABLE_ADDR (0x80440000u - 0x1474u)   /* 8043EB8C */

/* Pending ADXF read tables (4 slots each) used by PSO3_ADXF_ReadNw_Thunk2: base 80439148. */
#define PENDREAD_BASE (0x80440000u - 0x7020u)
enum {
    PENDREAD_RECORD = 0x168,    /* 80439148: handle record pointers */
    PENDREAD_SECTORS = 0x178,   /* 80439158: sector counts */
    PENDREAD_BUFFER = 0x188,    /* 80439168: destination buffers */
};

/* Fields of the 0x68-byte AFS file record made by PSO3_ADXF_RegisterFile. */
enum {
    AFSREC_STATE = 0x0,         /* 1 = registered */
    AFSREC_NAME = 0x8,          /* file name, 32 bytes */
    AFSREC_BUFFER = 0x28,       /* destination buffer */
    AFSREC_SIZE_BYTES = 0x2C,   /* file size in bytes */
    AFSREC_SIZE_SECTORS = 0x30, /* file size in sectors */
    AFSREC_SIZE_OUT = 0x34,     /* pointer to the caller's size word */
    AFSREC_FIELD_40 = 0x40,     /* cleared */
};
#define AFSREC_BYTES 0x68
#define ADX_ERR_OPEN_FAILED (-2)

/* Small-data (r13-relative) globals of the ADX music/voice system. */
enum {
    SD_ADX_FILE_HANDLE = -0x5B84,   /* ADXF handle of the bank file being loaded */
    SD_ADX_ENTRY_INDEX = -0x5B80,   /* index of the first free 0x30-byte entry record */
    SD_ADX_NO_STREAMING = -0x5B7C,  /* non-zero: streaming is off, nothing is loaded */
    SD_ADX_LOADED = -0x5B78,        /* "loaded" flag */
    SD_ADX_EMPTY_NAME = -0x7E88,    /* pointer to an empty name string */
    SD_ADX_MUSIC_INDEX = -0x50D0,   /* index of the current music handle in the handle table */
    SD_ADX_MUSIC_STATE = -0x50D4,   /* music state (2 = paused) */
    SD_ADX_ARAM_WORK = -0x50DC,     /* ARAM work area */
    SD_ADX_WORK_BUFFER = -0x50CC,   /* main-memory work buffer */
};
#define ADX_HANDLE_JINGLE_OFFSET 8       /* the jingle handle is the third table slot */
#define ADX_ENTRY_TABLE (G_OS_LIS_LEFTOVER + 0x79A0u)   /* 804979A0: 255 records of 0x30 bytes */
#define ADX_ENTRY_NAME (G_TEXT_MARKUP_BUFFER_HI - 0x5660u)    /* 8049A9A0: current file name, 32 bytes */
#define ADX_ENTRY_COUNT 255
#define ADX_ENTRY_SIZE 0x30
#define ADXF_STAT_LOADED 3               /* ADXF_GetStat / ADXT_GetStat: finished reading / playing */
#define ADXT_STAT_STOP 0
#define ADXT_STAT_END 5
#define ADX_LEVEL_MAX 0x7F               /* pan / volume levels are clamped to 0..127 */

static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset, u32* keep) {
    for (u32 r = first; r < 32; r++) keep[r - first] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, keep[r - first]);
    return sp;
}
static void restore(CPUState* ctx, u32 first, const u32* keep) { for (u32 r = first; r < 32; r++) ctx->gpr[r] = keep[r - first]; }

/* ------------------------------------------------------------------ 1.9 AFS archives ---------------------- */

/** 800FC8A0 PSO3_ADXF_OpenPartitionBlocking. r3 partition id, r4 file name, r5 partition-info buffer: starts
 * loading the AFS partition table (adxf_ChkPrmPt with the info buffer and no directory), then until the partition
 * state is 3 (loaded) runs a frame (8004C470, 801BC094, 8004D54C). Returns the start result (negative = error,
 * no wait). */
void port_ADXF_OpenPartitionBlocking(CPUState* ctx) {
    u32 keep[2];
    const u32 ptid = ctx->gpr[3], name = ctx->gpr[4], info = ctx->gpr[5];
    frame(ctx, 0x10, 30, 0x8, keep);
    /* start loading the partition table; a negative result is an error and nothing is waited for */
    const u32 r = guest_call(ctx, K_adxf_ChkPrmPt, ptid, name, 0, info);
    /* run a frame (disc status screen, card load screen, wait) until the partition state is 3 = loaded */
    if ((s32)r >= 0)
        while (guest_call(ctx, K_ADXF_GetPtStat, ptid) != 3) {
            guest_call(ctx, PSO3_Disc_DrawStatusScreen);
            guest_call(ctx, PSO3_CardLoadScreen_Draw_801BC094);
            guest_call(ctx, K_WaitFrame);
        }
    restore(ctx, 30, keep);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/** 8006B388 PSO3_ADXF_OpenPartitionWithNew. r3 object, r4 file name, r5 partition id, r6 file count: vtable
 * 8043EB8C (+0x14), a partition-info buffer of ((count + 1) * 2 + 0x116) & ~3 bytes (800A5494) at +0, the
 * partition id +8, +4 / +0xC cleared, the table loaded blocking (800FC8A0), +0x10 = 1. Returns the object. */
void port_ADXF_OpenPartitionWithNew(CPUState* ctx) {
    u32 keep[3];
    const u32 o = ctx->gpr[3], name = ctx->gpr[4], ptid = ctx->gpr[5], count = ctx->gpr[6];
    frame(ctx, 0x20, 29, 0x14, keep);
    g_w32(ctx, o + ADXOBJ_VTABLE, ADXOBJ_VTABLE_ADDR);
    /* partition-info buffer: ((count + 1) * 2 + 0x116) & ~3 bytes */
    g_w32(ctx, o + ADXOBJ_PTINFO, guest_call(ctx, PSO3_OperatorNew_800A5494, ((((count + 1) << 1) & 0xFFFFFFFEu) + 0x116u) & ~3u));
    g_w32(ctx, o + ADXOBJ_PTID, ptid);
    g_w32(ctx, o + ADXOBJ_HANDLE, 0);
    g_w32(ctx, o + ADXOBJ_SECTORS, 0);
    /* load the partition table, blocking */
    guest_call(ctx, PSO3_ADXF_OpenPartitionBlocking, ptid, name, g_u32(ctx, o + ADXOBJ_PTINFO), 0);
    g_w32(ctx, o + ADXOBJ_LOADED, 1);
    restore(ctx, 29, keep);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = o;
}

/** 8006B254 PSO3_ADXF_ReadNw_Thunk. r3 object (+4 ADXF handle, +0xC sector count), r4 buffer: ADXF_ReadNw. */
void port_ADXF_ReadNw_Thunk(CPUState* ctx) {
    const u32 o = ctx->gpr[3], buf = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, K_ADXF_ReadNw, g_u32(ctx, o + ADXOBJ_HANDLE), g_u32(ctx, o + ADXOBJ_SECTORS), buf);
    port_frame_leave(ctx, 0x10);
}

/** 8006AEC4 PSO3_ADXF_GetStat_Thunk. r3 object (+4 ADXF handle): ADXF_GetStat. */
void port_ADXF_GetStat_Thunk(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = guest_call(ctx, K_ADXF_GetStat, g_u32(ctx, o + ADXOBJ_HANDLE));
    port_frame_leave(ctx, 0x10);
}

/** 8004C138 PSO3_ADXF_ReadNw_Thunk2. Restarts the four pending ADXF reads: for each slot k < 4 of the tables at
 * 80439148 (handle record), 80439158 (sector count), 80439168 (buffer) whose three entries are all set,
 * ADXF_ReadNw(record[0], count, buffer). */
void port_ADXF_ReadNw_Thunk2(CPUState* ctx) {
    u32 keep[5];
    const u32 base = PENDREAD_BASE;
    frame(ctx, 0x20, 27, 0xC, keep);
    /* slot k is restarted only when its record, sector count and buffer are all set */
    for (u32 k = 0; k < 4; k++) {
        const u32 rec = g_u32(ctx, base + PENDREAD_RECORD + k * 4);
        if (!rec) continue;
        const u32 n = g_u32(ctx, base + PENDREAD_SECTORS + k * 4);
        if (!n) continue;
        const u32 buf = g_u32(ctx, base + PENDREAD_BUFFER + k * 4);
        if (!buf) continue;
        guest_call(ctx, K_ADXF_ReadNw, g_u32(ctx, rec), n, buf);
    }
    restore(ctx, 27, keep);
    port_frame_leave(ctx, 0x20);
}

/** 8004DAD4 PSO3_ADXF_RegisterFile. r3 file name, r4 buffer, r5 out size word (cleared), r6 out record (cleared
 * first): opens the file (ADXF_Open; failure returns -2), makes a 0x68-byte file record (8004D6A0 + its
 * constructor 8004DFC0) with the name (32 bytes at +8), state 1 (+0), buffer +0x28, size in bytes +0x2C
 * (8037AEC4), size in sectors +0x30 (8037AF00), the size word pointer +0x34, +0x40 = 0; closes the file.
 * Returns the size in bytes. */
void port_ADXF_RegisterFile(CPUState* ctx) {
    u32 keep[6];
    const u32 name = ctx->gpr[3], buf = ctx->gpr[4], size_out = ctx->gpr[5], rec_out = ctx->gpr[6];
    frame(ctx, 0x20, 26, 0x8, keep);
    u32 result;
    /* clear the out record, then open the file; failure returns -2 */
    if (rec_out) g_w32(ctx, rec_out, 0);
    const u32 h = guest_call(ctx, K_ADXF_Open, name, 0);
    if (!h) result = (u32)ADX_ERR_OPEN_FAILED;
    else {
        /* make the file record (allocate, push onto the list) and fill it in */
        u32 rec = guest_call(ctx, PSO3_Heap_AllocFromViaThunk, AFSREC_BYTES);
        if (rec) rec = guest_call(ctx, PSO3_List_PushFront, rec);
        guest_call(ctx, K_strncpy, rec + AFSREC_NAME, name, 0x20);
        g_w32(ctx, rec + AFSREC_STATE, 1);
        g_w32(ctx, rec + AFSREC_BUFFER, buf);
        g_w32(ctx, rec + AFSREC_SIZE_BYTES, guest_call(ctx, SDK_ADXF_GetFsizeByte, h));
        g_w32(ctx, rec + AFSREC_SIZE_SECTORS, guest_call(ctx, SDK_ADXF_GetFsizeSct, h));
        guest_call(ctx, K_ADXF_Close, h);
        g_w32(ctx, rec + AFSREC_SIZE_OUT, size_out);
        if (size_out) g_w32(ctx, size_out, 0);
        g_w32(ctx, rec + AFSREC_FIELD_40, 0);
        if (rec_out) g_w32(ctx, rec_out, rec);
        result = g_u32(ctx, rec + AFSREC_SIZE_BYTES);
    }
    restore(ctx, 26, keep);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = result;
}

/* ------------------------------------------------------------------ 1.13 audio ---------------------------- */

/** 80059594 PSO3_Adx_LoadFileBlocking. r3 file name (copied, 32 bytes, to 8049A9A0). When streaming is off
 * (SMALL_DATA-0x5B7C set): entry 0, the "loaded" flag (SMALL_DATA-0x5B78) and an empty name. Otherwise opens the file (ADXF_Open,
 * handle SMALL_DATA-0x5B84; none = return), runs 8005943C, reads 6 sectors into 804979A0 (ADXF_ReadNw, registered with
 * 8004C274), waits frames until ADXF_GetStat is 3, runs 8004C1B4, then the entry index (SMALL_DATA-0x5B80) is the first
 * of 255 0x30-byte records at 804979A0 whose first byte is 0. */
void port_Adx_LoadFileBlocking(CPUState* ctx) {
    u32 keep[1];
    const u32 name = ctx->gpr[3], table = ADX_ENTRY_TABLE;
    frame(ctx, 0x10, 31, 0xC, keep);
    /* remember the file name */
    guest_call(ctx, K_strncpy, ADX_ENTRY_NAME, name, 0x20);
    u32 r3;
    /* streaming off: entry 0, flag loaded, empty name */
    if (g_u32(ctx, SMALL_DATA(SD_ADX_NO_STREAMING)) != 0) {
        g_w32(ctx, SMALL_DATA(SD_ADX_ENTRY_INDEX), 0);
        r3 = g_u32(ctx, SMALL_DATA(SD_ADX_EMPTY_NAME));
        g_w32(ctx, SMALL_DATA(SD_ADX_LOADED), 1);
        g_w8(ctx, r3, 0);
    } else {
        r3 = guest_call(ctx, K_ADXF_Open, name, 0);
        g_w32(ctx, SMALL_DATA(SD_ADX_FILE_HANDLE), r3);
        if (r3) {
            /* read the 6-sector entry table and wait (running frames) until the read is done */
            guest_call(ctx, PSO3_Object_ResetGlobal);
            guest_call(ctx, K_ADXF_ReadNw, g_u32(ctx, SMALL_DATA(SD_ADX_FILE_HANDLE)), 6, table);
            guest_call(ctx, PSO3_Global_StoreTripleB, SMALL_DATA(SD_ADX_FILE_HANDLE), 6, table);
            while (guest_call(ctx, K_ADXF_GetStat, g_u32(ctx, SMALL_DATA(SD_ADX_FILE_HANDLE))) != ADXF_STAT_LOADED) guest_call(ctx, K_WaitFrame);
            guest_call(ctx, PSO3_Globals5C20_Clear);
            g_w32(ctx, SMALL_DATA(SD_ADX_ENTRY_INDEX), 0);
            /* the entry index is the first record whose first byte is 0 */
            r3 = table;
            for (u32 i = 0; i < ADX_ENTRY_COUNT; i++, r3 += ADX_ENTRY_SIZE)
                if (g_s8(ctx, r3) == 0) { g_w32(ctx, SMALL_DATA(SD_ADX_ENTRY_INDEX), i); break; }
        }
    }
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r3;
}

/** 80130FC0 PSO3_Adx_StartFile. r3 file name: ADXT_StartFname on the jingle handle (table +8), when it exists. */
void port_Adx_StartFile(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const u32 h = g_u32(ctx, A_AdxHandles + ADX_HANDLE_JINGLE_OFFSET);
    ctx->gpr[3] = h ? guest_call(ctx, K_ADXT_StartFname, h, name) : 0;
    port_frame_leave(ctx, 0x10);
}

/** 80130FF8 PSO3_Adx_GetStat_Thunk. 1 when the current music handle (index SMALL_DATA-0x50D0) is missing, stopped
 * (ADXT_GetStat 0) or ended (5); else 0. */
void port_Adx_GetStat_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 h = g_u32(ctx, A_AdxHandles + g_u32(ctx, SMALL_DATA(SD_ADX_MUSIC_INDEX)) * 4);
    u32 r = 1;
    if (h) {
        const u32 s = guest_call(ctx, K_ADXT_GetStat, h);
        r = (s == ADXT_STAT_STOP || s == ADXT_STAT_END) ? 1 : 0;
    }
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/** 801310E0 PSO3_Adx_Pause_Thunk. Pauses the current music handle and the jingle handle (ADXT_Pause 1); the
 * music state (SMALL_DATA-0x50D4) becomes 2. */
void port_Adx_Pause_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* pause the current music handle and the jingle handle */
    guest_call(ctx, K_ADXT_Pause, g_u32(ctx, A_AdxHandles + g_u32(ctx, SMALL_DATA(SD_ADX_MUSIC_INDEX)) * 4), 1);
    guest_call(ctx, K_ADXT_Pause, g_u32(ctx, A_AdxHandles + ADX_HANDLE_JINGLE_OFFSET), 1);
    g_w32(ctx, SMALL_DATA(SD_ADX_MUSIC_STATE), 2);
    port_frame_leave(ctx, 0x10);
}

/** 80131134 PSO3_Adx_StopAllAndStop: 801311E0 then 80130F8C. */
void port_Adx_StopAllAndStop(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Adx_StopAll);
    guest_call(ctx, PSO3_Adx_Stop_Thunk);
    port_frame_leave(ctx, 0x10);
}

/** 80131538 PSO3_Adx_DestroyAndFree. Destroys the three ADXT handles (ADXT_Destroy), frees the ARAM work area
 * (SMALL_DATA-0x50DC, then cleared), ends ADX (80373160) and frees the work buffer (SMALL_DATA-0x50CC). */
void port_Adx_DestroyAndFree(CPUState* ctx) {
    u32 keep[3];
    frame(ctx, 0x20, 29, 0x14, keep);
    /* destroy the three ADXT handles */
    for (u32 i = 0; i < 3; i++) guest_call(ctx, K_ADXT_Destroy, g_u32(ctx, A_AdxHandles + i * 4));
    /* free the ARAM work area, end ADX, free the work buffer */
    const u32 aram = g_u32(ctx, SMALL_DATA(SD_ADX_ARAM_WORK));
    if (aram) { guest_call(ctx, K_AramFree, aram); g_w32(ctx, SMALL_DATA(SD_ADX_ARAM_WORK), 0); }
    guest_call(ctx, 0x80373160u);
    const u32 work = g_u32(ctx, SMALL_DATA(SD_ADX_WORK_BUFFER));
    ctx->gpr[3] = work ? guest_call(ctx, K_SysFree, work) : 0;
    restore(ctx, 29, keep);
    port_frame_leave(ctx, 0x20);
}

enum {
    SNDCTL_OUTPUT_MODE = 0x2A0,      /* sound controller object (SND_SOUND_OBJECT): output mode, 2 = the third level counts */
    LAYERREC_COUNT = 0x8,            /* layer record in a MusyX pool: entry count */
    LAYERREC_ENTRIES = 0xC,          /* layer record: the entries */
};

/** 8014B1F8 PSO3_AdxTrack_SetPanVolume. r3 sound object, r4 ADXT handle, r5 / r6 / r7 / r8 the four levels, each
 * clamped to 0..127; the third is 0 unless the object's mode (+0x2A0) is 2. Applied (8035656C on the handle's
 * stream, 80379F5C) only while the handle plays (ADXT_GetStat 3). */
void port_AdxTrack_SetPanVolume(CPUState* ctx) {
    u32 keep[5];
    const u32 o = ctx->gpr[3], h = ctx->gpr[4];
    s32 a = (s32)ctx->gpr[5], b = (s32)ctx->gpr[6], c = (s32)ctx->gpr[7], d = (s32)ctx->gpr[8];
    frame(ctx, 0x20, 27, 0xC, keep);
    /* clamp all four levels to 0..127 */
#define CLAMP127(v) ((v) = (v) < 0 ? 0 : (v) > ADX_LEVEL_MAX ? ADX_LEVEL_MAX : (v))
    CLAMP127(c); CLAMP127(a); CLAMP127(b); CLAMP127(d);
#undef CLAMP127
    /* the third level only counts in mode 2 */
    if ((s32)g_u32(ctx, o + SNDCTL_OUTPUT_MODE) != 2) c = 0;
    /* apply only while the handle plays */
    u32 r = guest_call(ctx, K_ADXT_GetStat, h);
    if (r == ADXF_STAT_LOADED) {
        const u32 s = guest_call(ctx, 0x80379F5Cu, h, 0);
        r = guest_call(ctx, 0x8035656Cu, s, (u32)a & 0xFF, (u32)b & 0xFF, (u32)c & 0xFF, (u32)d & 0xFF);
    }
    restore(ctx, 27, keep);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* ---- names for the sound-bank / ADXF / ADX header code below (names only, values are the game's) ---- */
#define AFS_SECTOR_SIZE 0x800            /* an AFS sector (CD sector) is 0x800 bytes */
#define AFS_SECTOR_SHIFT 11              /* log2(AFS_SECTOR_SIZE) */
#define AFS_SECTOR_WORDS 0x200           /* u32 words in one sector */
#define SND_ENTRY_SIZES (G_SYSFREE_ARG_BLOCK - 0x6138u)   /* 80459EC8: u32 byte size per AFS entry id */
#define SND_BANK_ENTRY_IDS (G_SYSFREE_ARG_BLOCK - 0x5C28u)  /* 8045A3D8: 4 u16 AFS entry ids per bank (8 bytes) */
#define SND_SDIR_ADDRS (0x804B0000u - 0x3F3Cu)    /* 804AC0C4: sample directory address per entry id / 4 */
#define SND_SOUND_OBJECT (0x804B0000u - 0x6D1Cu)  /* 804A92E4: the sound object */
#define VOICE_NAME_TABLE (G_SYSFREE_ARG_BLOCK + 0x239Cu)  /* 8046239C: voice bank file name per voice id */
#define VOICE_BANK_BUF_SIZE 0x44000      /* buffer allocated for a voice bank */
#define VOICE_BANK_SIZE_RESULT 0x40000u  /* the size the original leaves in r3 */
#define ADXF_SECTOR_BUF_BASE (0x80530000u + 0x908u) /* 80530908: partition-table sector buffer (aligned up to 0x20) */
#define ADXF_PARTITION_MAX 0x100         /* partition ids are 0..255 */
#define ADXF_NAME_LEN 0x100              /* AFS file name buffer */
#define ADXF_MAX_FILES 0x10000           /* an AFS holds at most this many files */
#define ADXF_HANDLE_SIZE 0x38            /* one ADXF handle in the pool at G_ADXF_POOL */
#define ADXF_HANDLE_COUNT 16
#define ADX_MAGIC 0x8000                 /* first u16 of an ADX header */
#define ADX_VERSION_4 4                  /* header version with history words and a 0x20 loop block */
#define ADX_ENCODING_LAST_ADX 4          /* encodings above this are AHX */
#define ADX_FLAGS_KEY_STORED 8           /* header flags >= 8: stored decryption key */
#define ADX_FLAGS_KEY_STRING 0x10        /* header flags >= 0x10: key derived from a string */
#define ADX_LEVEL_HALF 0x40              /* centre pan / half volume */
#define AHX_BLOCK_BYTES_PER_CHANNEL 0xC0u
#define AHX_SAMPLES_PER_BLOCK 0x60
#define ADX_PRIME_FIRST 0x4000           /* the key table starts at the first prime above this */
#define ADX_PRIME_LAST 0x7FFF
#define ADX_PRIME_COUNT 0x400            /* 1024 primes */
#define CRC16_POLY 0x1021u               /* CRC-16/CCITT */
#define CRC16_CARRY 0x10000u
#define SDIR_TABLE (0x80510000u + 0x28F0u) /* 805128F0: known sample directories (12 bytes each) */
#define SDIR_MAX 0x80
#define MUSYX_GROUP_TABLE (0x80520000u - 0x6BA8u) /* 80519458: pushed groups (12 bytes each) */
#define MUSYX_GROUP_MAX 0x80
#define KEYMAP_ID_FLAG 0x4000u           /* keymap ids carry this bit in the pool */
#define LAYER_ID_FLAG 0x8000u            /* layer ids carry this bit in the pool */
enum {
    /* sound manager object (0x2B0.. queue state, 0xC14.. AFS handles) and per-bank records (0x24 bytes each) */
    SNDMGR_STATE = 0x298,            /* 1 = queue finished, 2 = loading */
    SNDMGR_FIELD_288 = 0x288,        /* receives SNDMGR_FIELD_29C when the queue ends */
    SNDMGR_FIELD_29C = 0x29C,
    SNDMGR_QUEUE_POS = 0x2B0,        /* index into the queue, -1 = start */
    SNDMGR_QUEUE = 0x2B4,            /* pointer to the s16 bank ids, ends negative */
    SNDMGR_LOADED_COUNT = 0x2B8,
    SNDMGR_LOADED_IDS = 0x2C0,       /* u32 bank id per loaded bank */
    SNDMGR_HANDLE = 0xC14,           /* 4 ADXF handles, one per bank entry */
    SNDMGR_SIZE = 0xC24,             /* 4 entry sizes rounded up to a sector */
    SNDBANK_REC_SIZE = 0x24,
    SNDBANK_ENTRY_COUNT = 4,         /* project, pool, sample directory, samples */
    SNDBANK_ARAM = 0x310,            /* 4 ARAM buffers: project, pool, sdir, samples */
    SNDBANK_ARAM_PROJ = 0x310,
    SNDBANK_ARAM_POOL = 0x314,
    SNDBANK_ARAM_SDIR = 0x318,
    SNDBANK_ARAM_SAMP = 0x31C,
    SNDBANK_ID = 0x320,              /* 4 AFS entry ids */
    SNDBANK_ID_SDIR = 0x328,         /* the sample directory's entry id */
    SNDBANK_FAIL_OPEN = 2,
    SNDBANK_FAIL_NO_ARAM = 3,
    SNDT_CRC = 0x2A8,                /* in SND_ENTRY_SIZES: u16 CRC per entry id */
    SNDT_GROUP_ID = 0x640,           /* u16 MusyX group id per bank */
    /* streamed-texture loader (PSO3_Adx_CloseTextureStream) */
    TEXSTREAM_DONE = 0x1C,
    TEXSTREAM_RETRIES = 0x20,
    TEXSTREAM_WAIT_FRAMES = 0x24,
    TEXSTREAM_NEXT = 0x2C,           /* set to 1: step to the next file */
    TEXSTREAM_TEXLIST = 0x30,
    TEXSTREAM_BUFFERS = 0x38,        /* one buffer per file */
    TEXSTREAM_FILE_COUNT = 0x58,
    TEXSTREAM_INDEX = 0x5C,
    TEXSTREAM_HANDLE = 0x60,
    TEXSTREAM_TEXINFO = 0x74,        /* texture infos, TEXINFO_SIZE bytes each */
    TEXINFO_SIZE = 0x24,
    TEXLIST_ENTRY_SIZE = 0xC,
    TEXSTREAM_READ_TIMEOUT = 150,    /* frames to wait for a read */
    TEXSTREAM_RETRY_LIMIT = 3,
    /* voice bank (PSO3_TCMCharacter_LoadVoiceBank) */
    TCMCHAR_VOICE_BUF = 0xFC,
    TCMCHAR_VOICE_RESULT = 0x100,
    TCMCHAR_VOICE_SIZE = 0x104,
    SD_CHAR_APPEARANCE = -0x4EE8,    /* r13 global: the player appearance */
    /* ADXF partition loading state (r13 globals) */
    SD_ADXF_LOADING_PTID = -0x3344,  /* partition being loaded, -1 = none */
    SD_ADXF_FILE = -0x3340,          /* its ADXF handle */
    SD_ADXF_SIZE_POS = -0x333C,      /* number of file sizes read so far */
    SD_ADXF_SECTOR_BUF_BASE = -0x3328,
    SD_ADXF_SECTOR_BUF = -0x332C,    /* the sector being parsed */
    /* ADXF_PTINFO (see the partition-info description above ADXF_ChkPrmPt) */
    PTINFO_NEXT = 0x0,
    PTINFO_SIZE = 0x4,
    PTINFO_FILE_COUNT = 0x8,
    PTINFO_COUNT16 = 0xC,
    PTINFO_FLAG = 0xE,
    PTINFO_NAME = 0x10,
    PTINFO_DIR = 0x110,
    PTINFO_FIRST_SECTOR = 0x114,
    PTINFO_SECTORS = 0x116,          /* u16 per file */
    PTINFO_HEADER_SIZE = 0x118,
    PTCHAIN_SECTORS = 2,             /* chained entry: u16 id, u16 sectors, u32 sector */
    PTCHAIN_SECTOR = 4,
    ADXF_STAT_PREP = 1,
    ADXF_STAT_READING = 2,
    ADXF_STAT_ERROR = 4,
    /* ADXF handle (0x38 bytes) */
    ADXFH_STAT = 1,
    ADXFH_STREAM = 4,
    ADXFH_SECTORS = 0xC,
    ADXFH_BYTES = 0x10,
    ADXFH_SECTOR_SIZE = 0x2C,
    ADXFH_FIRST_SECTOR = 0x30,
    /* stack slots of ADXF_OpenAfs (outputs of ADXF_CheckPtidFlid) */
    OPENAFS_STK_NAME = 0x14,
    OPENAFS_STK_DIR = 0x10,
    OPENAFS_STK_SECTOR = 0xC,
    OPENAFS_STK_COUNT = 0x8,
    /* ADX header fields */
    ADXHDR_DATA_OFFSET = 2,
    ADXHDR_ENCODING = 4,
    ADXHDR_BLOCK_SIZE = 5,
    ADXHDR_BITS = 6,
    ADXHDR_CHANNELS = 7,
    ADXHDR_RATE = 8,
    ADXHDR_SAMPLES = 12,
    ADXHDR_CUTOFF = 0x10,
    ADXHDR_VERSION = 0x12,
    ADXHDR_FLAGS = 0x13,
    ADXHDR_LOOP_V3 = 0x14,
    ADXHDR_HIST0 = 0x18,
    ADXHDR_HIST1 = 0x1A,
    ADXHDR_HIST2 = 0x1C,
    ADXHDR_HIST3 = 0x1E,
    ADXHDR_LOOP_V4 = 0x20,
    /* loop block fields */
    ADXLOOP_ALIGN = 0,
    ADXLOOP_COUNT = 2,
    ADXLOOP_TYPE = 6,
    ADXLOOP_START_SAMPLE = 8,
    ADXLOOP_START_BYTE = 0xC,
    ADXLOOP_END_SAMPLE = 0x10,
    ADXLOOP_END_BYTE = 0x14,
    /* stack arguments of ADX_DecodeInfo and ADX_DecodeInfoExLoop (caller's frame) */
    ADXI_STK_TOTAL_SAMPLES = 8,
    ADXI_STK_SAMPLES_PER_BLOCK = 0xC,
    ADXLOOP_STK_END_BYTE = 8,
    ADXLOOP_STK_SAVED_R31 = 0xC,
    /* ADX decoder object (ADXB_DecodeHeaderAdx) */
    ADXDEC_FIELD_02 = 2,
    ADXDEC_KEY_STATE = 8,
    ADXDEC_ENCODING = 0xC,
    ADXDEC_BITS = 0xD,
    ADXDEC_CHANNELS = 0xE,
    ADXDEC_BLOCK_SIZE = 0xF,
    ADXDEC_SAMPLES_PER_BLOCK = 0x10,
    ADXDEC_RATE = 0x14,
    ADXDEC_SAMPLES = 0x18,
    ADXDEC_CUTOFF = 0x1C,
    ADXDEC_LOOP_ALIGN = 0x20,
    ADXDEC_LOOP_COUNT = 0x24,
    ADXDEC_LOOP_TYPE = 0x26,
    ADXDEC_LOOP_START_SAMPLE = 0x28,
    ADXDEC_LOOP_START_BYTE = 0x2C,
    ADXDEC_LOOP_END_SAMPLE = 0x30,
    ADXDEC_LOOP_END_BYTE = 0x34,
    ADXDEC_OUT_CHANNELS = 0x50,
    ADXDEC_OUT_BLOCK_SIZE = 0x54,
    ADXDEC_OUT_SAMPLES_PER_BLOCK = 0x58,
    ADXDEC_KIND = 0x98,              /* u16: 0 ADX, 10 AHX */
    ADXDEC_KEY = 0x9C,               /* 3 u16 key words */
    ADXDEC_AHX = 0xAC,               /* the AHX decoder, 0 = none */
    ADXKIND_ADX = 0,
    ADXKIND_AHX = 10,
    SD_ADX_PRIMES_BUILT = -0x3430,   /* r13 global: prime table built */
    SD_ADX_KEY_DEFAULT = -0x342C,    /* r13 global: 3 default key words */
    /* stack slots of ADXB_DecodeHeaderAdx */
    HDRADX_STK_ARG_SAMPLES = 8,
    HDRADX_STK_ARG_PER_BLOCK = 0xC,
    HDRADX_STK_FLAGS = 0x10,
    HDRADX_STK_VERSION = 0x11,
    HDRADX_STK_DATA_OFFSET = 0x12,
    HDRADX_STK_HIST_B = 0x14,
    HDRADX_STK_HIST_A = 0x18,
    HDRADX_STK_KEY_TEXT = 0x1C,
    HDRADX_STK_SAVED_REGS = 0x38,
    /* sample directory table (SDIR_TABLE, 12 bytes per record) */
    SDIRTAB_DIR = 0,
    SDIRTAB_BASE = 4,
    SDIRTAB_COUNT = 8,
    SDIRTAB_ENTRY_SIZE = 12,
    SDIR_ENTRY_SIZE = 0x20,
    SDIR_SHARED = 2,                 /* u16 in each entry: 0xFFFF = id also in another directory */
    SD_SDIR_COUNT = -0x3536,         /* r13 global: records in SDIR_TABLE */
    /* object kinds of PSO3_dataInsertObject / sndPushGroup */
    OBJKIND_MACRO = 0,
    OBJKIND_SAMPLE = 1,
    OBJKIND_KEYMAP = 2,
    OBJKIND_LAYER = 3,
    OBJKIND_CURVE = 4,
    POOL_MACROS = 0,                 /* pool header: offset of each section */
    POOL_CURVES = 4,
    POOL_KEYMAPS = 8,
    POOL_LAYERS = 0xC,
    /* MusyX project group (sndPushGroup) */
    PGROUP_ID = 4,
    PGROUP_TYPE = 6,
    PGROUP_MACROS = 8,
    PGROUP_SAMPLES = 0xC,
    PGROUP_CURVES = 0x10,
    PGROUP_KEYMAPS = 0x14,
    PGROUP_LAYERS = 0x18,
    PGROUP_FX = 0x1C,
    GROUPREC_GROUP = 0,
    GROUPREC_SDIR = 4,
    GROUPREC_PROJECT = 8,
    GROUPREC_SIZE = 12,
    SD_MUSYX_UP = -0x35C8,           /* r13 global: MusyX initialised */
    SD_GROUP_COUNT = -0x34F8,        /* r13 global: pushed groups */
};

/** 80131850 PSO3_AdxTrack_SetPanVolume_Thunk. r3 handle: 8014B1F8 on the sound object 804A92E4 with levels
 * (80131A68(handle) + 0x55, 0x40, 0x40, 0). */
void port_AdxTrack_SetPanVolume_Thunk(CPUState* ctx) {
    u32 keep[1];
    const u32 h = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    /* the voice-dependent pan offset for this handle */
    const u32 v = guest_call(ctx, PSO3_Audio_InitB, h);
    /* set pan / volume on the sound object: centred, half volume, third level 0 */
    ctx->gpr[3] = guest_call(ctx, PSO3_AdxTrack_SetPanVolume, SND_SOUND_OBJECT, h, v + 0x55, ADX_LEVEL_HALF, ADX_LEVEL_HALF, 0);
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
}

/** 8014BB50 PSO3_Adx_LoadAfsEntry. r3 sound bank object, r4 bank k: frees the bank's four ARAM buffers
 * (+k*0x24 +0x310..+0x31C), then for i < 4 takes entry id = u16 at 8045A3D8 + k*8 + 2i, its size (word table
 * 80459EC8), rounded up to 0x800 (+0xC24 + 4i), allocates the ARAM buffer (8038CF94; none = fail 3), keeps the id
 * (+0x320 + 4i) and opens the AFS entry (ADXF_OpenAfs partition 0; none = fail 2, handle +0xC14 + 4i). Then reads
 * each one (ADXF_ReadNw, size / 0x800 sectors) and registers the read (8004C24C). Returns 0, or the failure after
 * freeing the buffers again. */
void port_Adx_LoadAfsEntry(CPUState* ctx) {
    u32 keep[12];
    const u32 o = ctx->gpr[3], k = ctx->gpr[4], p = o + k * SNDBANK_REC_SIZE;
    const u32 ids = SND_BANK_ENTRY_IDS + k * 8, sizes = SND_ENTRY_SIZES;
    frame(ctx, 0x40, 20, 0x10, keep);
    /* free the four ARAM buffers of this bank from an earlier load */
    static const u32 bufs[4] = {SNDBANK_ARAM_SAMP, SNDBANK_ARAM_SDIR, SNDBANK_ARAM_POOL, SNDBANK_ARAM_PROJ};
    for (u32 j = 0; j < SNDBANK_ENTRY_COUNT; j++) {
        const u32 b = g_u32(ctx, p + bufs[j]);
        if (b) { guest_call(ctx, K_AramFree, b); g_w32(ctx, p + bufs[j], 0); }
    }
    /* per entry: size rounded up to a sector, ARAM buffer, entry id, AFS handle */
    u32 result = 0;
    for (u32 i = 0; i < SNDBANK_ENTRY_COUNT && !result; i++) {
        g_w32(ctx, o + SNDMGR_SIZE + 4 * i, g_u32(ctx, sizes + g_u16(ctx, ids + 2 * i) * 4));
        g_w32(ctx, o + SNDMGR_SIZE + 4 * i, (g_u32(ctx, o + SNDMGR_SIZE + 4 * i) + 0x7FF) & 0xFFFFF800u);
        g_w32(ctx, p + 4 * i + SNDBANK_ARAM, guest_call(ctx, K_AramAlloc, g_u32(ctx, o + SNDMGR_SIZE + 4 * i)));
        if (!g_u32(ctx, p + 4 * i + SNDBANK_ARAM)) { result = SNDBANK_FAIL_NO_ARAM; break; }
        g_w32(ctx, p + 4 * i + SNDBANK_ID, g_u16(ctx, ids + 2 * i));
        g_w32(ctx, o + SNDMGR_HANDLE + 4 * i, guest_call(ctx, K_ADXF_OpenAfs, 0, g_u16(ctx, ids + 2 * i)));
        if (!g_u32(ctx, o + SNDMGR_HANDLE + 4 * i)) { result = SNDBANK_FAIL_OPEN; break; }
    }
    /* all four opened: start reading each one and register the read; else give the buffers back */
    if (!result) {
        for (u32 i = 0; i < SNDBANK_ENTRY_COUNT; i++) {
            const u32 q = o + 4 * i;
            guest_call(ctx, K_ADXF_ReadNw, g_u32(ctx, q + SNDMGR_HANDLE), (u32)((s32)g_u32(ctx, q + SNDMGR_SIZE) / AFS_SECTOR_SIZE),
                       g_u32(ctx, p + 4 * i + SNDBANK_ARAM));
            guest_call(ctx, PSO3_Table_SetTripleIndexed, q + SNDMGR_HANDLE, i, (u32)((s32)g_u32(ctx, q + SNDMGR_SIZE) / AFS_SECTOR_SIZE),
                       g_u32(ctx, p + 4 * i + SNDBANK_ARAM));
        }
    } else {
        for (u32 j = 0; j < SNDBANK_ENTRY_COUNT; j++) {
            const u32 b = g_u32(ctx, p + bufs[j]);
            if (b) { guest_call(ctx, K_AramFree, b); g_w32(ctx, p + bufs[j], 0); }
        }
    }
    restore(ctx, 20, keep);
    port_frame_leave(ctx, 0x40);
    ctx->gpr[3] = result;
}

/** 80184604 PSO3_Adx_CloseTextureStream. r3 streamed-texture loader: polls its ADXF handle (+0x60). Error state
 * (1) retried 3 times (+0x20), reading (2) waited 150 frames (+0x24); then the handle is closed and the current
 * buffer (+0x38 + 4 * index +0x5C) freed and cleared, +0x2C = 1. A finished read (3) closes the handle and moves
 * to the next file; after the last (+0x58), each buffer i is set up as a texture (8038888C into +0x74 + i*0x24,
 * 803888A0 into the texture list +0x30 entry i), the list is registered (8038C3AC) and, unless that fails (-1),
 * the loader is done (+0x1C = 1, 80017B74). */
void port_Adx_CloseTextureStream(CPUState* ctx) {
    u32 keep[6];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x20, 26, 0x8, keep);
    /* poll the state of the current file read */
    u32 r3 = guest_call(ctx, K_ADXF_GetStat, g_u32(ctx, o + TEXSTREAM_HANDLE));
    const s32 s = (s32)r3;
    int go = 0, failed = 0;
    if (s == 2) {
        r3 = g_u32(ctx, o + TEXSTREAM_WAIT_FRAMES); const s32 n = (s32)r3 + 1; g_w32(ctx, o + TEXSTREAM_WAIT_FRAMES, n);
        if (n >= TEXSTREAM_READ_TIMEOUT) go = failed = 1;
    } else if (s == 1) {
        r3 = g_u32(ctx, o + TEXSTREAM_RETRIES); const s32 n = (s32)r3 + 1; g_w32(ctx, o + TEXSTREAM_RETRIES, n);
        if (n < TEXSTREAM_RETRY_LIMIT) go = failed = 1;
    } else if (s == ADXF_STAT_LOADED) go = 1;
    /* timed out or out of retries: close the file and free its buffer */
    if (go && failed) {
        guest_call(ctx, K_ADXF_Close, g_u32(ctx, o + TEXSTREAM_HANDLE));
        g_w32(ctx, o + TEXSTREAM_HANDLE, 0);
        guest_call(ctx, K_SysFree, g_u32(ctx, o + g_u32(ctx, o + TEXSTREAM_INDEX) * 4 + TEXSTREAM_BUFFERS));
        r3 = o + g_u32(ctx, o + TEXSTREAM_INDEX) * 4;
        g_w32(ctx, r3 + TEXSTREAM_BUFFERS, 0);
        g_w32(ctx, o + TEXSTREAM_NEXT, 1);
    } else if (go) {
        guest_call(ctx, K_ADXF_Close, g_u32(ctx, o + TEXSTREAM_HANDLE));
        g_w32(ctx, o + TEXSTREAM_HANDLE, 0);
        /* file finished: step to the next one */
        r3 = g_u32(ctx, o + TEXSTREAM_INDEX) + 1;
        g_w32(ctx, o + TEXSTREAM_INDEX, r3);
        if (r3 != g_u32(ctx, o + TEXSTREAM_FILE_COUNT)) g_w32(ctx, o + TEXSTREAM_NEXT, 1);
        else {
            /* all files read: set up each buffer as a texture and name it in the list */
            for (s32 i = 0; i < (s32)g_u32(ctx, o + TEXSTREAM_FILE_COUNT); i++) {
                const u32 tex = o + TEXSTREAM_TEXINFO + (u32)i * TEXINFO_SIZE;
                guest_call(ctx, PSO3_Nj_SetTextureInfo, tex, g_u32(ctx, o + TEXSTREAM_BUFFERS + (u32)i * 4), 0, 0, 0);
                guest_call(ctx, PSO3_Nj_SetTextureName, g_u32(ctx, g_u32(ctx, o + TEXSTREAM_TEXLIST)) + (u32)i * TEXLIST_ENTRY_SIZE, tex, 0, 0x40000000u);
            }
            /* register the texture list; unless that fails the loader is done */
            r3 = guest_call(ctx, 0x8038C3ACu, g_u32(ctx, o + TEXSTREAM_TEXLIST));
            if ((s32)r3 != -1) {
                g_w32(ctx, o + TEXSTREAM_DONE, 1);
                r3 = guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, o);
            }
        }
    }
    restore(ctx, 26, keep);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r3;
}

/** 80188B50 PSO3_TCMCharacter_LoadVoiceBank. r3 character: a 0x44000-byte buffer (+0xFC), the voice bank file
 * of the character's voice (80186CDC on the appearance SMALL_DATA-0x4EE8; name table 8046239C) registered into it
 * (8004DAD4, size word +0x104); the result is kept (+0x100). Returns it when negative, else 0x40000. */
void port_TCMCharacter_LoadVoiceBank(CPUState* ctx) {
    u32 keep[1];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x10, 31, 0xC, keep);
    /* allocate the voice bank buffer */
    g_w32(ctx, o + TCMCHAR_VOICE_BUF, guest_call(ctx, K_SysAlloc2, VOICE_BANK_BUF_SIZE));
    /* find the voice of the character's current costume */
    const u32 voice = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, g_u32(ctx, SMALL_DATA(SD_CHAR_APPEARANCE)));
    /* register the bank file for that voice into the buffer */
    const u32 r = guest_call(ctx, PSO3_ADXF_RegisterFile_8004DAD4, g_u32(ctx, VOICE_NAME_TABLE + voice * 4), g_u32(ctx, o + TCMCHAR_VOICE_BUF),
                             o + TCMCHAR_VOICE_SIZE, 0);
    g_w32(ctx, o + TCMCHAR_VOICE_RESULT, r);
    restore(ctx, 31, keep);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = (s32)r < 0 ? r : VOICE_BANK_SIZE_RESULT;   /* the original's trailing size check leaves 0x40000 in r3 */
}

/* ------------------------------------------------------------------ CRI ADXF: the AFS reader -------------- */
/* An AFS partition info (ADXF_PTINFO, 0x118 bytes + 2 bytes per file): +0 next (a chain of override lists),
 * +4 its size, +8 file count, +0xC count (u16; in a chained list: its entry count), +0xE flag, +0x10 the AFS file
 * name (256), +0x110 its directory, +0x114 the first file's sector, +0x116 each file's size in sectors (u16). A
 * chained list's entries (+0x114, 8 bytes each): u16 file id, u16 sectors, u32 the file's sector. The partition
 * table words are little-endian: "AFS\0", u32 file count (at most 0x10000), then (offset, size) pairs. */
static const u32 A_PtInfo = 0x80530000u + 0x188u;          /* ADXF_PTINFO* per partition id (256) */
static const u32 A_CriErr = 0x80430000u - 0x440u;          /* 8042FBC0: the ADXF error strings */
static const u32 K_CriReportError = PSO3_Cri_ReportError, K_AdxfLoadDone = 0x8037C3E0u, K_ADXF_ReadNw32 = SDK_ADXF_ReadNw32;
static u32 le32(CPUState* ctx, u32 a) {
    return (u32)mem_read8(ctx, a) | (u32)mem_read8(ctx, a + 1) << 8 | (u32)mem_read8(ctx, a + 2) << 16
         | (u32)mem_read8(ctx, a + 3) << 24;
}

/** 8037C41C adxf_ChkPrmPt. r3 partition id (0..255), r4 AFS file name, r5 directory, r6 partition info: refuses
 * (-3) a bad id or no info, and (-1) while another partition loads (SMALL_DATA-0x3344 >= 0) or when the file doesn't open
 * (ADXF_Open, handle SMALL_DATA-0x3340). Then the loading partition is r3, the size-table position (SMALL_DATA-0x333C) 0, the
 * info cleared and registered (80530188 + 4 * id) with the name and directory, and the first sector is read into
 * the 32-byte-aligned buffer after 80530908 (SMALL_DATA-0x3328 / SMALL_DATA-0x332C; ADXF_ReadNw32 1 sector). A failed read closes
 * the file and returns its error; else the info's file count is 0 and the result 0. */
void port_adxf_ChkPrmPt(CPUState* ctx) {
    u32 keep[5];
    const u32 ptid = ctx->gpr[3], name = ctx->gpr[4], dir = ctx->gpr[5], info = ctx->gpr[6];
    frame(ctx, 0x20, 27, 0xC, keep);
    u32 r;
    /* refuse a bad id, a missing info buffer, or while another partition is loading */
    if ((s32)ptid < 0 || (s32)ptid >= ADXF_PARTITION_MAX) { guest_call(ctx, K_CriReportError, A_CriErr + 0x43C); r = (u32)-3; }
    else if (!info) { guest_call(ctx, K_CriReportError, A_CriErr + 0x474); r = (u32)-3; }
    else if ((s32)g_u32(ctx, SMALL_DATA(SD_ADXF_LOADING_PTID)) >= 0) { guest_call(ctx, K_CriReportError, A_CriErr + 0x5C0); r = (u32)-1; }
    else {
        /* open the AFS file */
        const u32 h = guest_call(ctx, K_ADXF_Open, name, dir);
        g_w32(ctx, SMALL_DATA(SD_ADXF_FILE), h);
        if (!h) { guest_call(ctx, K_CriReportError, A_CriErr + 0x5F8); r = (u32)-1; }
        else {
            /* this partition is now the loading one; clear and register its info */
            g_w32(ctx, SMALL_DATA(SD_ADXF_LOADING_PTID), ptid);
            g_w32(ctx, SMALL_DATA(SD_ADXF_SIZE_POS), 0);
            guest_call(ctx, SDK_memset, info, 0, PTINFO_HEADER_SIZE);
            g_w32(ctx, A_PtInfo + ptid * 4, info);
            g_w32(ctx, info + PTINFO_NEXT, 0);
            guest_call(ctx, K_strncpy, info + PTINFO_NAME, name, ADXF_NAME_LEN);
            g_w32(ctx, info + PTINFO_DIR, dir);
            g_w8(ctx, info + PTINFO_FLAG, 0);
            /* sector buffer: 0x20-aligned, after the pool at 80530908 */
            const u32 buf = (ADXF_SECTOR_BUF_BASE + 0x20u) & 0xFFFFFFE0u;
            g_w32(ctx, SMALL_DATA(SD_ADXF_SECTOR_BUF_BASE), buf);
            g_w32(ctx, SMALL_DATA(SD_ADXF_SECTOR_BUF), buf);
            /* read the first sector; on failure close the file */
            r = guest_call(ctx, K_ADXF_ReadNw32, g_u32(ctx, SMALL_DATA(SD_ADXF_FILE)), 1, buf);
            if ((s32)r < 0) guest_call(ctx, K_ADXF_Close, g_u32(ctx, SMALL_DATA(SD_ADXF_FILE)));
            else { g_w32(ctx, info + PTINFO_FILE_COUNT, 0); r = 0; }
        }
    }
    restore(ctx, 27, keep);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/** 8037C1A0 ADXF_GetPtStat. r3 partition id: the AFS partition table reader, one sector per call. -3 for a
 * partition that isn't the loading one or no file handle; else the handle's state, and while it is 3 (the read
 * finished) the sector is parsed. The first sector must start "AFS" (memcmp with r2-0x21D0; else 4) and hold at
 * most 0x10000 files (else 4): count (+0xC u16, +8), info size ((count + 1) * 2 + 0x116) & ~3 (+4), the first
 * file's sector (offset / 0x800, +0x114). Each following size word (the second word of each 8-byte pair, from
 * pair 1 of the first sector, pair 0 of the next ones) becomes its sector count ((size + 0x7FF) / 0x800) at
 * +0x116 + 2 * n (n = SMALL_DATA-0x333C). When all files are read the partition is done (8037C3E0, state 3); at the end of
 * a sector the next one is read (ADXF_ReadNw32; a failure is 4) and the handle's state returned. */
void port_ADXF_GetPtStat(CPUState* ctx) {
    u32 keep[4];
    const u32 ptid = ctx->gpr[3];
    frame(ctx, 0x20, 28, 0x10, keep);
    s32 st;
    /* only the partition being loaded can be polled */
    if (ptid != g_u32(ctx, SMALL_DATA(SD_ADXF_LOADING_PTID))) { guest_call(ctx, K_CriReportError, A_CriErr + 0x524); st = -3; goto out; }
    {
        const u32 h = g_u32(ctx, SMALL_DATA(SD_ADXF_FILE));
        if (!h) { guest_call(ctx, K_CriReportError, A_CriErr + 0x74); st = -3; }
        else st = (s32)(int8_t)mem_read8(ctx, h + ADXFH_STAT);
    }
    /* the sector read has finished: parse it */
    if (st != ADXF_STAT_LOADED) goto out;
    {
        const u32 info = g_u32(ctx, A_PtInfo + ptid * 4);
        s32 pos;
        /* first sector: check the "AFS" magic and file count, take the first file's sector */
        if (g_u32(ctx, info + PTINFO_FILE_COUNT) == 0) {
            if (guest_call(ctx, SDK_memcmp, g_u32(ctx, SMALL_DATA(SD_ADXF_SECTOR_BUF)), ctx->gpr[2] - 0x21D0u, 3) != 0) {
                guest_call(ctx, K_CriReportError, A_CriErr + 0x558); guest_call(ctx, K_AdxfLoadDone); st = ADXF_STAT_ERROR; goto out;
            }
            const u32 n = le32(ctx, g_u32(ctx, SMALL_DATA(SD_ADXF_SECTOR_BUF)) + 4);
            if ((s32)n > ADXF_MAX_FILES) {
                guest_call(ctx, K_CriReportError, A_CriErr + 0x58C); guest_call(ctx, K_AdxfLoadDone); st = ADXF_STAT_ERROR; goto out;
            }
            mem_write16(ctx, info + PTINFO_COUNT16, (u16)n);
            g_w32(ctx, info + PTINFO_FILE_COUNT, n & 0xFFFF);
            g_w32(ctx, info + PTINFO_SIZE, ((((g_u32(ctx, info + PTINFO_FILE_COUNT) + 1) << 1) & 0xFFFFFFFEu) + 0x116u) & ~3u);
            mem_write16(ctx, info + PTINFO_FIRST_SECTOR, (u16)((s32)le32(ctx, g_u32(ctx, SMALL_DATA(SD_ADXF_SECTOR_BUF)) + 8) / AFS_SECTOR_SIZE));
            pos = 3;
        } else pos = 1;
        /* each (offset, size) pair gives one file's size in sectors; done when all files are in */
        for (; pos < AFS_SECTOR_WORDS; pos += 2) {
            const u32 k = g_u32(ctx, SMALL_DATA(SD_ADXF_SIZE_POS));
            const u32 v = le32(ctx, g_u32(ctx, SMALL_DATA(SD_ADXF_SECTOR_BUF)) + (u32)pos * 4);
            g_w32(ctx, SMALL_DATA(SD_ADXF_SIZE_POS), k + 1);
            mem_write16(ctx, info + PTINFO_SECTORS + k * 2, (u16)((s32)(v + 0x7FF) / AFS_SECTOR_SIZE));
            if ((s32)g_u32(ctx, SMALL_DATA(SD_ADXF_SIZE_POS)) >= (s32)g_u32(ctx, info + PTINFO_FILE_COUNT)) { st = ADXF_STAT_LOADED; guest_call(ctx, K_AdxfLoadDone); break; }
        }
        /* sector used up: read the next one */
        if (pos >= AFS_SECTOR_WORDS) {
            if ((s32)guest_call(ctx, K_ADXF_ReadNw32, g_u32(ctx, SMALL_DATA(SD_ADXF_FILE)), 1, g_u32(ctx, SMALL_DATA(SD_ADXF_SECTOR_BUF))) < 0) {
                st = ADXF_STAT_ERROR; guest_call(ctx, K_AdxfLoadDone);
            } else st = (s32)(int8_t)mem_read8(ctx, g_u32(ctx, SMALL_DATA(SD_ADXF_FILE)) + ADXFH_STAT);
        }
    }
out:
    restore(ctx, 28, keep);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = (u32)st;
}

/** 8037AC58 ADXF_CheckPtidFlid. r3 partition id, r4 file id, r5 name out (256), r6 directory out, r7 sector out,
 * r8 sector count out: -3 (outs 0 / -1 / -1) for a bad partition id, an unloaded partition or a file id outside
 * its count. A chained override list (info +0, each with its own entries) is searched first; its entry gives the
 * sector and count. Else the sector is the first file's sector plus the sizes of all files before it, the count its
 * own size; the name and directory are the partition's AFS file. Returns 0. */
void port_ADXF_CheckPtidFlid(CPUState* ctx) {
    u32 keep[9];
    const u32 ptid = ctx->gpr[3], flid = ctx->gpr[4], name = ctx->gpr[5], dir = ctx->gpr[6], sct = ctx->gpr[7],
              cnt = ctx->gpr[8];
    frame(ctx, 0x30, 23, 0xC, keep);
    u32 r = 0, info = 0;
    /* validate the partition id and file id */
    if ((s32)ptid < 0 || (s32)ptid >= ADXF_PARTITION_MAX) { guest_call(ctx, K_CriReportError, 0x80430000u - 0x414u); r = (u32)-3; }
    else if (!(info = g_u32(ctx, A_PtInfo + ptid * 4))) { guest_call(ctx, K_CriReportError, 0x80430000u - 0x414u); r = (u32)-3; }
    else if ((s32)flid < 0 || (s32)flid >= (s32)g_u32(ctx, info + PTINFO_FILE_COUNT)) {
        guest_call(ctx, K_CriReportError, 0x80430000u - 0x3F0u); r = (u32)-3;
    }
    if ((s32)r < 0) { g_w32(ctx, dir, 0); g_w32(ctx, sct, (u32)-1); g_w32(ctx, cnt, (u32)-1); goto out; }
    {
        /* search the chained override lists first */
        u32 node = info, next;
        while ((next = g_u32(ctx, node)) != 0) {
            const u32 n = (u32)mem_read16(ctx, node + PTINFO_COUNT16);
            for (u32 i = 0, e = node + PTINFO_FIRST_SECTOR; i < n; i++, e += 8)
                if ((u32)mem_read16(ctx, e) == flid) {
                    guest_call(ctx, K_strncpy, name, node + PTINFO_NAME, ADXF_NAME_LEN);
                    g_w32(ctx, dir, g_u32(ctx, node + PTINFO_DIR));
                    g_w32(ctx, sct, g_u32(ctx, e + PTCHAIN_SECTOR));
                    g_w32(ctx, cnt, (u32)mem_read16(ctx, e + PTCHAIN_SECTORS));
                    goto out;
                }
            node = next;
        }
        /* not overridden: first file's sector plus the sizes of all files before this one */
        u32 sum = (u32)mem_read16(ctx, node + PTINFO_FIRST_SECTOR);
        for (s32 i = 0; i < (s32)flid; i++) sum += (u32)mem_read16(ctx, node + PTINFO_SECTORS + (u32)i * 2);
        guest_call(ctx, K_strncpy, name, node + PTINFO_NAME, ADXF_NAME_LEN);
        g_w32(ctx, dir, g_u32(ctx, node + PTINFO_DIR));
        g_w32(ctx, sct, sum);
        g_w32(ctx, cnt, (u32)mem_read16(ctx, node + PTINFO_SECTORS + flid * 2));
    }
out:
    restore(ctx, 23, keep);
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = r;
}

/* the ADXF call log: 16 records of 16 bytes at 80530088 (index SMALL_DATA-0x3338, call counter u16 at 8053006C) */
static void adxf_log(CPUState* ctx, u32 kind, u32 phase, int count, u32 a, u32 b) {
    const u32 x = g_u32(ctx, G_ADXF_LOG_INDEX);
    const u32 sign = x >> 31;
    u32 t = ((x << 28) & 0xF0000000u) - sign;   /* the compiler's x % 16 */
    t = (t << 4) | (t >> 28);
    const u32 idx = t + sign, e = 0x80530000u + 0x88u + (idx << 4);
    const u32 c = (u32)mem_read16(ctx, 0x80530068u + 4) + (count ? 1 : 0);
    g_w32(ctx, G_ADXF_LOG_INDEX, idx);
    mem_write8(ctx, e, (u8)kind);
    mem_write8(ctx, e + 1, (u8)phase);
    mem_write16(ctx, e + 2, (u16)c);
    g_w32(ctx, e + 4, a);
    g_w32(ctx, e + 8, b);
    if (count) mem_write16(ctx, 0x80530068u + 4, (u16)c);
    g_w32(ctx, e + 0xC, (u32)-1);
    g_w32(ctx, G_ADXF_LOG_INDEX, idx + 1);
}

/** 8037BD40 ADXF_OpenAfs. r3 partition id, r4 file id: logs the call, takes the first free of the 16 ADXF handles
 * (0x38 bytes at 80530588; none = 0) and sets it up (in use, state 1, sector size 0x200 (+0x2C)); finds the file
 * (ADXF_CheckPtidFlid; failure -3) and opens its sector range as a stream (ADXSTM_OpenFnameRang with the AFS name,
 * directory, sector, count; failure -1): first sector +0x30, count +0xC, size in bytes count * 0x800 (+0x10). A
 * failure closes the handle (ADXF_Close) and returns 0. Locked by 803723C4 / 80372394. */
void port_ADXF_OpenAfs(CPUState* ctx) {
    u32 keep[4];
    const u32 ptid = ctx->gpr[3], flid = ctx->gpr[4];
    const u32 sp = frame(ctx, 0x130, 28, 0x120, keep);
    /* log the call, then lock the ADXF tables */
    adxf_log(ctx, 2, 0, 1, ptid, flid);
    guest_call(ctx, 0x803723C4u);
    /* take the first free handle of the pool */
    u32 h = 0;
    for (u32 i = 0; i < ADXF_HANDLE_COUNT; i++)
        if (mem_read8(ctx, G_ADXF_POOL + i * ADXF_HANDLE_SIZE) != 0) continue;
        else { h = G_ADXF_POOL + i * ADXF_HANDLE_SIZE; break; }
    if (h) {
        /* set the handle up: in use, state 1, 0x200 sector size */
        mem_write8(ctx, h + ADXFH_STAT, 1);
        g_w32(ctx, h + ADXFH_STREAM, 0); g_w32(ctx, h + 0x18, 0); g_w32(ctx, h + 0x1C, 0); g_w32(ctx, h + 0x20, 0);
        g_w32(ctx, h + ADXFH_SECTOR_SIZE, 0x200);
        mem_write8(ctx, h + 2, 0);
        g_w32(ctx, h + 8, 0);
        mem_write8(ctx, h + 3, 0);
        mem_write8(ctx, h, 1);
        /* find the file in its partition, then open its sector range as a stream */
        s32 r;
        if ((s32)guest_call(ctx, SDK_ADXF_CheckPtidFlid, ptid, flid, sp + OPENAFS_STK_NAME, sp + OPENAFS_STK_DIR, sp + OPENAFS_STK_SECTOR, sp + OPENAFS_STK_COUNT) < 0) r = -3;
        else {
            g_w32(ctx, h + ADXFH_FIRST_SECTOR, g_u32(ctx, sp + OPENAFS_STK_SECTOR));
            const u32 s = guest_call(ctx, SDK_ADXSTM_OpenFnameRang, sp + OPENAFS_STK_NAME, g_u32(ctx, sp + OPENAFS_STK_DIR), g_u32(ctx, sp + OPENAFS_STK_SECTOR),
                                     g_u32(ctx, sp + OPENAFS_STK_COUNT), 0);
            g_w32(ctx, h + ADXFH_STREAM, s);
            if (!s) { guest_call(ctx, K_CriReportError, 0x80430000u - 0x88u); r = -1; }
            else {
                g_w32(ctx, h + ADXFH_SECTORS, g_u32(ctx, sp + OPENAFS_STK_COUNT));
                g_w32(ctx, h + ADXFH_BYTES, g_u32(ctx, sp + OPENAFS_STK_COUNT) << AFS_SECTOR_SHIFT);
                r = 0;
            }
        }
        /* on failure the handle is closed and 0 returned */
        if (r < 0) { guest_call(ctx, K_ADXF_Close, h); h = 0; }
    }
    guest_call(ctx, 0x80372394u);
    adxf_log(ctx, 2, 1, 0, ptid, flid);
    restore(ctx, 28, keep);
    port_frame_leave(ctx, 0x130);
    ctx->gpr[3] = h;
}

/* ------------------------------------------------------------------ CRI ADX: the header reader ------------ */
/* An ADX header (big-endian): u16 0x8000, u16 data offset - 4 (the copyright string "(c)CRI" ends there), u8
 * encoding (3 = ADX, 4 = exponential scale; > 4 handled by the AHX path), u8 block size, u8 bits per sample, u8
 * channels, u32 sample rate, u32 total samples, u16 high-pass cutoff (+0x10), u8 version (+0x12: 3, 4), u8 flags
 * (+0x13: >= 8 has a stored key, >= 0x10 a key from a string). Version 4 inserts 0xC bytes (+0x14..+0x1F: history
 * words +0x18..+0x1E) before the loop info: u16 alignment samples, u16 loop count (must be 1), u16 (unused) and u16
 * loop type, u32 loop start sample, u32 start byte, u32 end sample, u32 end byte - at +0x14 (version 3) or +0x20. */

/** 80372758 ADX_DecodeInfo. r3 header, r4 its size (at least 0x10, else -1; magic 0x8000 else -2), r5 data offset
 * out (u16, offset field + 4), r6 encoding, r8 block size, r7 bits, r9 channels (bytes), r10 sample rate, stack +8
 * total samples, stack +0xC samples per block ((block size - 2) * 8 / bits; 0 when bits is 0). Returns 0. */
void port_ADX_DecodeInfo(CPUState* ctx) {
    const u32 b = ctx->gpr[3], size = ctx->gpr[4];
    const u32 samples = g_u32(ctx, ctx->gpr[1] + ADXI_STK_TOTAL_SAMPLES), per_block = g_u32(ctx, ctx->gpr[1] + ADXI_STK_SAMPLES_PER_BLOCK);
    /* too short: -1 */
    if ((s32)size < 0x10) { ctx->gpr[3] = (u32)-1; return; }
    /* wrong magic: -2 */
    if (((u32)mem_read8(ctx, b) << 8 | mem_read8(ctx, b + 1)) != ADX_MAGIC) { ctx->gpr[3] = (u32)-2; return; }
    /* copy the header fields out (big-endian) */
    mem_write16(ctx, ctx->gpr[5], (u16)(((u32)mem_read8(ctx, b + ADXHDR_DATA_OFFSET) << 8 | mem_read8(ctx, b + ADXHDR_DATA_OFFSET + 1)) + 4));
    g_w8(ctx, ctx->gpr[6], mem_read8(ctx, b + ADXHDR_ENCODING));
    g_w8(ctx, ctx->gpr[8], mem_read8(ctx, b + ADXHDR_BLOCK_SIZE));
    g_w8(ctx, ctx->gpr[7], mem_read8(ctx, b + ADXHDR_BITS));
    g_w8(ctx, ctx->gpr[9], mem_read8(ctx, b + ADXHDR_CHANNELS));
    g_w32(ctx, ctx->gpr[10], (u32)mem_read8(ctx, b + ADXHDR_RATE) << 24 | (u32)mem_read8(ctx, b + ADXHDR_RATE + 1) << 16
                             | (u32)mem_read8(ctx, b + ADXHDR_RATE + 2) << 8 | mem_read8(ctx, b + ADXHDR_RATE + 3));
    g_w32(ctx, samples, (u32)mem_read8(ctx, b + ADXHDR_SAMPLES) << 24 | (u32)mem_read8(ctx, b + ADXHDR_SAMPLES + 1) << 16
                        | (u32)mem_read8(ctx, b + ADXHDR_SAMPLES + 2) << 8 | mem_read8(ctx, b + ADXHDR_SAMPLES + 3));
    /* samples per block = (block size - 2) * 8 / bits */
    const s32 bits = g_s8(ctx, ctx->gpr[7]);
    g_w32(ctx, per_block, bits == 0 ? 0 : (u32)port_div((s32)(((u32)(g_s8(ctx, ctx->gpr[8]) - 2) << 3)), bits));
    ctx->gpr[3] = 0;
}

/* the checks every field reader repeats: size at least `need`, magic 0x8000, offset field at least `field` */
static s32 adx_check(CPUState* ctx, u32 b, u32 size, s32 need, s32 field) {
    if ((s32)size < need) return -1;
    if ((u32)mem_read16(ctx, b) != 0x8000) return -2;
    if ((s32)(int16_t)mem_read16(ctx, b + 2) < field) return -1;
    return 0;
}

/** 803726C0 ADX_DecodeInfoExVer. r3 header, r4 size: the version (+0x12) to [r5] and the flags (+0x13) to [r6]. */
void port_ADX_DecodeInfoExVer(CPUState* ctx) {
    const u32 b = ctx->gpr[3];
    const s32 e = adx_check(ctx, b, ctx->gpr[4], 0x14, 0x10);
    if (!e) { g_w8(ctx, ctx->gpr[5], mem_read8(ctx, b + ADXHDR_VERSION)); g_w8(ctx, ctx->gpr[6], mem_read8(ctx, b + ADXHDR_FLAGS)); }
    ctx->gpr[3] = (u32)e;
}

/** 80372710 ADX_DecodeInfoExADPCM2. r3 header, r4 size: the high-pass cutoff (+0x10) to [r5] (u16). */
void port_ADX_DecodeInfoExADPCM2(CPUState* ctx) {
    const u32 b = ctx->gpr[3];
    const s32 e = adx_check(ctx, b, ctx->gpr[4], 0x12, 0xE);
    if (!e) mem_write16(ctx, ctx->gpr[5], mem_read16(ctx, b + ADXHDR_CUTOFF));
    ctx->gpr[3] = (u32)e;
}

/** 803725F0 ADX_DecodeInfoExIdly. r3 header, r4 size: the per-channel history words of a version 4 header
 * (+0x18 / +0x1C to [r5], [r5 + 2]; +0x1A / +0x1E to [r6], [r6 + 2]); 0 for older versions. Any error is -1,
 * except a version 4 header too short (-1) or without the magic (-2). */
void port_ADX_DecodeInfoExIdly(CPUState* ctx) {
    const u32 b = ctx->gpr[3], size = ctx->gpr[4], o5 = ctx->gpr[5], o6 = ctx->gpr[6];
    if (adx_check(ctx, b, size, 0x14, 0x10)) { ctx->gpr[3] = (u32)-1; return; }
    /* versions before 4 have no history words: all zero */
    if (mem_read8(ctx, b + ADXHDR_VERSION) < ADX_VERSION_4) {
        mem_write16(ctx, o6 + 2, 0); mem_write16(ctx, o5 + 2, 0); mem_write16(ctx, o6, 0); mem_write16(ctx, o5, 0);
        ctx->gpr[3] = 0;
        return;
    }
    /* version 4: copy the four history words */
    const s32 e = adx_check(ctx, b, size, 0x20, 0x1C);
    if (!e) {
        mem_write16(ctx, o5, mem_read16(ctx, b + ADXHDR_HIST0));
        mem_write16(ctx, o6, mem_read16(ctx, b + ADXHDR_HIST1));
        mem_write16(ctx, o5 + 2, mem_read16(ctx, b + ADXHDR_HIST2));
        mem_write16(ctx, o6 + 2, mem_read16(ctx, b + ADXHDR_HIST3));
    }
    ctx->gpr[3] = (u32)e;
}

/** 803724D4 ADX_DecodeInfoExLoop. r3 header, r4 size, r5 alignment samples out (s32), r6 loop count out (s16,
 * cleared first; must be 1, else -2), r7 loop type (s16), r8 start sample, r9 start byte, r10 end sample, stack +8
 * end byte. The loop info sits at +0x14 (version 3; header at least 0x30) or +0x20 (version 4; at least 0x3C). */
void port_ADX_DecodeInfoExLoop(CPUState* ctx) {
    const u32 b = ctx->gpr[3], size = ctx->gpr[4], end_byte = g_u32(ctx, ctx->gpr[1] + ADXLOOP_STK_END_BYTE);
    const u32 sp = ctx->gpr[1] - 0x10;
    g_w32(ctx, sp, ctx->gpr[1]);   /* stwu: no saved LR (a leaf) */
    g_w32(ctx, sp + ADXLOOP_STK_SAVED_R31, ctx->gpr[31]);
    mem_write16(ctx, ctx->gpr[6], 0);
    s32 e = adx_check(ctx, b, size, 0x14, 0x10);
    if (!e) {
        /* the loop block is at +0x14 (version 3) or +0x20 (version 4) */
        const u32 ver = mem_read8(ctx, b + ADXHDR_VERSION);
        const s32 need = ver == ADX_VERSION_4 ? 0x3C : 0x30;
        e = adx_check(ctx, b, size, need, need - 4);
        if (!e) {
            const u32 at = b + (ver == ADX_VERSION_4 ? ADXHDR_LOOP_V4 : ADXHDR_LOOP_V3);
            /* copy alignment, loop count and, for a single loop, its type and positions */
            g_w32(ctx, ctx->gpr[5], (u32)(s32)(int16_t)mem_read16(ctx, at));
            mem_write16(ctx, ctx->gpr[6], mem_read16(ctx, at + ADXLOOP_COUNT));
            if ((int16_t)mem_read16(ctx, ctx->gpr[6]) != 1) e = -2;
            else {
                mem_write16(ctx, ctx->gpr[7], mem_read16(ctx, at + ADXLOOP_TYPE));
                g_w32(ctx, ctx->gpr[8], g_u32(ctx, at + ADXLOOP_START_SAMPLE));
                g_w32(ctx, ctx->gpr[9], g_u32(ctx, at + ADXLOOP_START_BYTE));
                g_w32(ctx, ctx->gpr[10], g_u32(ctx, at + ADXLOOP_END_SAMPLE));
                g_w32(ctx, end_byte, g_u32(ctx, at + ADXLOOP_END_BYTE));
            }
        }
    }
    ctx->gpr[3] = (u32)e;
}

/* the key table: the first 1024 primes from 0x4000 (s16 at 805256A0, built on first use) */
static const u32 A_AdxPrimes = 0x80520000u + 0x56A0u;
static u32 adx_key_step(CPUState* ctx, u32 k, u32 c) {
    const s32 x = (s32)(k * c);
    return (u32)(s32)(int16_t)mem_read16(ctx, A_AdxPrimes + (u32)(x % 1024) * 2);
}

/** 803712C0 ADXB_DecodeHeaderAdx. r3 ADX decoder, r4 header, r5 its size: reads the header (ADX_DecodeInfo into
 * the decoder: encoding +0xC, bits +0xD, channels +0xE, block size +0xF, samples per block +0x10, rate +0x14,
 * samples +0x18; failure 0). Encoding > 4 is AHX: needs the AHX decoder (+0xAC; else an error, 0) and is set to 8
 * bits, block size channels * 0xC0, 0x60 samples per block, kind 10. Else: version and flags (failure 0); the
 * decryption key (80379634 on the decoder +8) is 0 for version < 4 or no key, the decoder's stored key (+0x9C,
 * defaulting to SMALL_DATA-0x342C..) for flags 8..0xF, and for flags >= 0x10 three values from the prime table folded with
 * the 8 characters of the sample count printed with r2-0x2288; then the high-pass cutoff (+0x1C; 8037968C), the
 * history words (80379668), the loop info (+0x20 ..+0x34), kind 0. Copies channels, block size, samples per block,
 * the loop start / end into +0x50..+0x64, +0x8C = 0, and returns the data offset. */
void port_ADXB_DecodeHeaderAdx(CPUState* ctx) {
    u32 keep[6];
    const u32 d = ctx->gpr[3], hdr = ctx->gpr[4], size = ctx->gpr[5];
    const u32 sp = frame(ctx, 0x50, 26, 0x38, keep);
    u32 r3 = 0;
    /* read the generic header fields into the decoder; failure returns 0 */
    mem_write16(ctx, d + ADXDEC_FIELD_02, 1);
    g_w32(ctx, sp + HDRADX_STK_ARG_SAMPLES, d + ADXDEC_SAMPLES);
    g_w32(ctx, sp + HDRADX_STK_ARG_PER_BLOCK, d + ADXDEC_SAMPLES_PER_BLOCK);
    if ((s32)guest_call(ctx, 0x80372758u, hdr, size, sp + HDRADX_STK_DATA_OFFSET, d + ADXDEC_ENCODING, d + ADXDEC_BITS, d + ADXDEC_BLOCK_SIZE, d + ADXDEC_CHANNELS, d + ADXDEC_RATE) < 0)
        goto out;
    /* AHX (encoding above 4): needs the AHX decoder, fixed block layout */
    if (g_s8(ctx, d + ADXDEC_ENCODING) > ADX_ENCODING_LAST_ADX) {
        if (!g_u32(ctx, d + ADXDEC_AHX)) {
            guest_call(ctx, 0x80372F64u, 0x80430000u - 0xAF0u, 0x80430000u - 0xAD0u);
            goto out;
        }
        g_w8(ctx, d + ADXDEC_BITS, 8);
        g_w8(ctx, d + ADXDEC_BLOCK_SIZE, mem_read8(ctx, d + ADXDEC_CHANNELS) * AHX_BLOCK_BYTES_PER_CHANNEL);
        g_w32(ctx, d + ADXDEC_SAMPLES_PER_BLOCK, AHX_SAMPLES_PER_BLOCK);
        mem_write16(ctx, d + ADXDEC_KIND, ADXKIND_AHX);
    } else {
        /* plain ADX: read version and flags, then work out the decryption key */
        if ((s32)guest_call(ctx, 0x803726C0u, hdr, size, sp + HDRADX_STK_VERSION, sp + HDRADX_STK_FLAGS) < 0) goto out;
        const u32 ver = mem_read8(ctx, sp + HDRADX_STK_VERSION), flags = mem_read8(ctx, sp + HDRADX_STK_FLAGS);
        /* key words: none (version < 4 or no key), stored in the decoder, or derived from the sample count text */
        u32 k1 = 0, k2 = 0, k3 = 0;
        if (ver < ADX_VERSION_4) {
        } else if (flags >= ADX_FLAGS_KEY_STRING) {
            ctx->cr &= ~(0x80000000u >> 6);   /* crxor 6,6,6: no float arguments */
            guest_call(ctx, SDK_sprintf, sp + HDRADX_STK_KEY_TEXT, ctx->gpr[2] - 0x2288u, g_u32(ctx, d + ADXDEC_SAMPLES));
            if (g_u32(ctx, SMALL_DATA(SD_ADX_PRIMES_BUILT)) == 0) {
                g_w32(ctx, SMALL_DATA(SD_ADX_PRIMES_BUILT), 1);
                s32 n = 0;
                for (s32 v = ADX_PRIME_FIRST; v < ADX_PRIME_LAST; v++) {
                    const s32 half = v / 2;
                    s32 p = 2;
                    if (half > 2) while (p < half && v % p != 0) p++;
                    if (p == half) {
                        mem_write16(ctx, A_AdxPrimes + (u32)n * 2, (u16)v);
                        if (++n >= ADX_PRIME_COUNT) break;
                    }
                }
            }
            u32 c[8];
            for (u32 i = 0; i < 8; i++)
                c[i] = (u32)(s32)(int16_t)mem_read16(ctx, A_AdxPrimes + 0x100 + (u32)(s32)g_s8(ctx, sp + HDRADX_STK_KEY_TEXT + i) * 2);
            k1 = (u32)(s32)(int16_t)mem_read16(ctx, A_AdxPrimes + 0x200);
            k2 = (u32)(s32)(int16_t)mem_read16(ctx, A_AdxPrimes + 0x400);
            k3 = (u32)(s32)(int16_t)mem_read16(ctx, A_AdxPrimes + 0x600);
            for (u32 i = 0; i < 8; i++) {
                k1 = adx_key_step(ctx, k1, c[i]);
                k2 = adx_key_step(ctx, k2, c[i]);
                k3 = adx_key_step(ctx, k3, c[i]);
            }
        } else if (flags >= ADX_FLAGS_KEY_STORED) {
            if (!mem_read16(ctx, d + ADXDEC_KEY) && !mem_read16(ctx, d + ADXDEC_KEY + 2) && !mem_read16(ctx, d + ADXDEC_KEY + 4)) {
                mem_write16(ctx, d + ADXDEC_KEY, mem_read16(ctx, SMALL_DATA(SD_ADX_KEY_DEFAULT)));
                mem_write16(ctx, d + ADXDEC_KEY + 2, mem_read16(ctx, SMALL_DATA(SD_ADX_KEY_DEFAULT + 2)));
                mem_write16(ctx, d + ADXDEC_KEY + 4, mem_read16(ctx, SMALL_DATA(SD_ADX_KEY_DEFAULT + 4)));
            }
            k1 = (u32)(s32)(int16_t)mem_read16(ctx, d + ADXDEC_KEY);
            k2 = (u32)(s32)(int16_t)mem_read16(ctx, d + ADXDEC_KEY + 2);
            k3 = (u32)(s32)(int16_t)mem_read16(ctx, d + ADXDEC_KEY + 4);
        }
        /* give the key to the decoder, then cutoff, history words and loop info */
        guest_call(ctx, 0x80379634u, g_u32(ctx, d + ADXDEC_KEY_STATE), k1, k2, k3);
        if ((s32)guest_call(ctx, 0x80372710u, hdr, size, d + ADXDEC_CUTOFF) < 0) goto out;
        if ((s32)guest_call(ctx, 0x803725F0u, hdr, size, sp + HDRADX_STK_HIST_A, sp + HDRADX_STK_HIST_B) < 0) goto out;
        guest_call(ctx, 0x8037968Cu, g_u32(ctx, d + ADXDEC_KEY_STATE), g_u32(ctx, d + ADXDEC_RATE), (u32)(s32)(int16_t)mem_read16(ctx, d + ADXDEC_CUTOFF));
        guest_call(ctx, 0x80379668u, g_u32(ctx, d + ADXDEC_KEY_STATE), sp + HDRADX_STK_HIST_A, sp + HDRADX_STK_HIST_B);
        g_w32(ctx, sp + HDRADX_STK_ARG_SAMPLES, d + ADXDEC_LOOP_END_BYTE);
        guest_call(ctx, 0x803724D4u, hdr, size, d + ADXDEC_LOOP_ALIGN, d + ADXDEC_LOOP_COUNT, d + ADXDEC_LOOP_TYPE, d + ADXDEC_LOOP_START_SAMPLE, d + ADXDEC_LOOP_START_BYTE, d + ADXDEC_LOOP_END_SAMPLE);
        mem_write16(ctx, d + ADXDEC_KIND, ADXKIND_ADX);
    }
    /* copy the layout to the output fields and return the data offset */
    g_w32(ctx, d + ADXDEC_OUT_CHANNELS, (u32)g_s8(ctx, d + ADXDEC_CHANNELS));
    g_w32(ctx, d + ADXDEC_OUT_BLOCK_SIZE, (u32)g_s8(ctx, d + ADXDEC_BLOCK_SIZE));
    g_w32(ctx, d + ADXDEC_OUT_SAMPLES_PER_BLOCK, g_u32(ctx, d + ADXDEC_SAMPLES_PER_BLOCK));
    g_w32(ctx, d + 0x5C, g_u32(ctx, d + 0x3C));
    g_w32(ctx, d + 0x60, g_u32(ctx, d + 0x40));
    g_w32(ctx, d + 0x64, g_u32(ctx, d + 0x44));
    g_w32(ctx, d + 0x8C, 0);
    r3 = (u32)(s32)(int16_t)mem_read16(ctx, sp + HDRADX_STK_DATA_OFFSET);
out:
    (void)keep;   /* lmw reloads the saved words: a sample count printed past sp+0x1C's 8 characters overwrites them */
    for (u32 r = 26; r < 32; r++) ctx->gpr[r] = g_u32(ctx, sp + HDRADX_STK_SAVED_REGS + (r - 26) * 4);
    port_frame_leave(ctx, 0x50);
    ctx->gpr[3] = r3;
}

/** 803711B4 ADXB_DecodeHeader. r3 decoder, r4 header, r5 size: picks the format - ADX (u16 0x8000, 803712C0),
 * AHX (80371C6C / 80371F74), WAV (Riff_ParseHeader / 8036ECCC), AIFF (Aiff_ParseHeader / 8036F7AC), the CRI sound
 * probe (80370868 / 803706F0), 8037A928 / 8037A960 - and returns that reader's data offset; 0 for none. */
void port_ADXB_DecodeHeader(CPUState* ctx) {
    u32 keep[3];
    const u32 d = ctx->gpr[3], hdr = ctx->gpr[4], size = ctx->gpr[5];
    frame(ctx, 0x20, 29, 0x14, keep);
    static const u32 probes[][2] = {{SDK_AHX_CheckFormat, 0x80371F74u}, {SDK_Riff_ParseHeader, 0x8036ECCCu}, {SDK_Aiff_ParseHeader, 0x8036F7ACu},
                                    {SDK_Cri_SndProbe, 0x803706F0u}, {0x8037A928u, 0x8037A960u}};
    /* ADX magic: ADX reader; otherwise the first format whose probe accepts the header */
    u32 r = 0;
    if (mem_read16(ctx, hdr) == ADX_MAGIC) r = guest_call(ctx, SDK_AHX_StartPlay, d, hdr, size);
    else
        for (u32 i = 0; i < 5; i++)
            if (guest_call(ctx, probes[i][0], hdr)) { r = guest_call(ctx, probes[i][1], d, hdr, size); break; }
    restore(ctx, 29, keep);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* ------------------------------------------------------------------ sound banks and MusyX ------------------ */
/* A sound bank is four AFS entries (ids: u16 x 4 at 8045A3D8 + bank * 8; sizes: words at 80459EC8 by entry id):
 * the MusyX project (.proj), pool (.pool), sample directory (.sdir) and samples (.samp). Each loaded entry must
 * match its CRC-16 (u16 at 8045A170 by entry id) or the bank is never handed to MusyX. */

/** 8014C4A4 Crc16_Step. r3 CRC, r4 byte: CRC-16/CCITT (polynomial 0x1021, MSB first, no reflection), one byte. */
void port_Crc16_Step(CPUState* ctx) {
    u32 c = (ctx->gpr[3] & 0xFFFF) ^ ((ctx->gpr[4] << 8) & 0xFF00);
    /* shift the byte through the register one bit at a time */
    for (u32 i = 0; i < 8; i++) {
        c <<= 1;
        if (c & CRC16_CARRY) c ^= CRC16_POLY;
    }
    ctx->gpr[3] = c & 0xFFFF;
}

/** 8014C458 PSO3_Buffer_ForEachByte (the bank CRC). r3 buffer, r4 length: CRC-16 from 0 over the bytes (8014C4A4
 * per byte). */
void port_Buffer_ForEachByte(CPUState* ctx) {
    u32 keep[2];
    u32 p = ctx->gpr[3];
    s32 n = (s32)ctx->gpr[4];
    frame(ctx, 0x10, 30, 0x8, keep);
    u32 c = 0;
    /* feed every byte through the CRC step */
    while (n-- > 0) c = guest_call(ctx, PSO3_Crc_Update16, c, mem_read8(ctx, p++));
    restore(ctx, 30, keep);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = c;
}

/** 8014B858 SoundBank_PollLoad (named PSO3_Adx_CloseAndFree). r3 sound manager: steps the bank-load queue (+0x2B4
 * list of s16 bank ids ending negative, +0x2B0 position, -1 = start: loads the first bank, 8014BB50). While the
 * four AFS reads of the current bank run, a failed one is restarted (8004C138); when all four are done the handles
 * are closed, 8004C1C8(-1), and each entry's CRC (8014C458 over its size) must equal its table value - else the
 * bank waits forever. Then MusyX gets the group (sndPushGroup: project +0x310, group id u16 at 8045A508 + bank * 2,
 * samples +0x31C, the sample directory from 804AC0C4 by the third entry's id / 4, pool +0x314), the bank id is
 * recorded (+0x2C0 + 4 * +0x2B8), the sample buffer freed, and the next bank loaded, or the queue ends (+0x288 =
 * +0x29C, state +0x298 = 1). */
void port_SoundBank_PollLoad(CPUState* ctx) {
    u32 keep[10];
    const u32 o = ctx->gpr[3], T = SND_ENTRY_SIZES;
    frame(ctx, 0x30, 22, 0x8, keep);
    /* nothing queued: nothing to do */
    if (!g_u32(ctx, o + SNDMGR_QUEUE)) goto out;
    g_w32(ctx, o + SNDMGR_STATE, 2);
    {
        /* queue start (-1): load the first bank; queue end: stop; otherwise check the four reads */
        const s32 idx = (s32)g_u32(ctx, o + SNDMGR_QUEUE_POS);
        if (idx >= 0 && (int16_t)mem_read16(ctx, g_u32(ctx, o + SNDMGR_QUEUE) + (u32)idx * 2) == -1) goto out;
        if (idx == -1) {
            g_w32(ctx, o + SNDMGR_QUEUE_POS, 0);
            guest_call(ctx, PSO3_Adx_LoadAfsEntry, o, (u32)(s32)(int16_t)mem_read16(ctx, g_u32(ctx, o + SNDMGR_QUEUE) + g_u32(ctx, o + SNDMGR_QUEUE_POS) * 2));
            goto out;
        }
        /* a failed read is restarted; wait until every open read has finished */
        u32 failed = 0, done = 0, open = 0;
        if (idx >= 0)
            for (u32 i = 0; i < SNDBANK_ENTRY_COUNT; i++) {
                const u32 h = g_u32(ctx, o + SNDMGR_HANDLE + 4 * i);
                if (!h) continue;
                open++;
                const s32 s = (s32)guest_call(ctx, K_ADXF_GetStat, h);
                if (s == ADXF_STAT_LOADED) done++;
                else if (s > 3 || s < 1) { guest_call(ctx, PSO3_ADXF_ReadNw_Thunk2); failed++; }
            }
        if (failed || !open || open != done) goto out;
    }
    /* all four loaded: close the handles */
    for (u32 i = 0; i < SNDBANK_ENTRY_COUNT; i++) {
        const u32 h = g_u32(ctx, o + SNDMGR_HANDLE + 4 * i);
        if (h) { guest_call(ctx, K_ADXF_Close, h); g_w32(ctx, o + SNDMGR_HANDLE + 4 * i, 0); }
    }
    guest_call(ctx, PSO3_Table_ClearIndexOrAll, (u32)-1);
    {
        /* every entry must match its CRC-16, else the bank waits forever */
        const s32 bank = (int16_t)mem_read16(ctx, g_u32(ctx, o + SNDMGR_QUEUE) + g_u32(ctx, o + SNDMGR_QUEUE_POS) * 2);
        const u32 b = o + (u32)bank * SNDBANK_REC_SIZE;
        for (u32 i = 0; i < SNDBANK_ENTRY_COUNT; i++) {
            const u32 id = g_u32(ctx, b + 4 * i + SNDBANK_ID);
            const u32 crc = guest_call(ctx, PSO3_Buffer_ForEachByte, g_u32(ctx, b + 4 * i + SNDBANK_ARAM), g_u32(ctx, T + id * 4));
            if ((crc & 0xFFFF) != (u32)mem_read16(ctx, T + SNDT_CRC + id * 2)) goto out;
        }
        /* hand the bank to MusyX (project, group id, samples, sample directory, pool) */
        const s32 third = (s32)g_u32(ctx, b + SNDBANK_ID_SDIR);
        guest_call(ctx, 0x80362234u, g_u32(ctx, b + SNDBANK_ARAM_PROJ), (u32)mem_read16(ctx, T + SNDT_GROUP_ID + (u32)bank * 2),
                   g_u32(ctx, b + SNDBANK_ARAM_SAMP), g_u32(ctx, SND_SDIR_ADDRS + (u32)(third / 4) * 4), g_u32(ctx, b + SNDBANK_ARAM_POOL));
        /* record the loaded bank, free the sample buffer, load the next bank or end the queue */
        g_w32(ctx, o + g_u32(ctx, o + SNDMGR_LOADED_COUNT) * 4 + SNDMGR_LOADED_IDS, (u32)bank);
        g_w32(ctx, o + SNDMGR_LOADED_COUNT, g_u32(ctx, o + SNDMGR_LOADED_COUNT) + 1);
        if (g_u32(ctx, b + SNDBANK_ARAM_SAMP)) { guest_call(ctx, K_AramFree, g_u32(ctx, b + SNDBANK_ARAM_SAMP)); g_w32(ctx, b + SNDBANK_ARAM_SAMP, 0); }
        g_w32(ctx, o + SNDMGR_QUEUE_POS, g_u32(ctx, o + SNDMGR_QUEUE_POS) + 1);
        const s32 next = (int16_t)mem_read16(ctx, g_u32(ctx, o + SNDMGR_QUEUE) + g_u32(ctx, o + SNDMGR_QUEUE_POS) * 2);
        if (next >= 0) guest_call(ctx, PSO3_Adx_LoadAfsEntry, o, (u32)next);
        else {
            g_w32(ctx, o + SNDMGR_FIELD_288, g_u32(ctx, o + SNDMGR_FIELD_29C));
            g_w32(ctx, o + SNDMGR_QUEUE, 0);
            g_w32(ctx, o + SNDMGR_QUEUE_POS, (u32)-1);
            g_w32(ctx, o + SNDMGR_STATE, 1);
        }
    }
out:
    restore(ctx, 22, keep);
    port_frame_leave(ctx, 0x30);
}

/* MusyX keeps its sample directories in a table of 0x80 records (12 bytes at 805128F0: directory, sample base,
 * u16 entry count; count u16 SMALL_DATA-0x3536). A directory (.sdir) is a list of 0x20-byte entries ending with u16
 * 0xFFFF: u16 sample id, u16 "shared" mark (+2), ... */

/** 80359574 dataInsertSDir. r3 sample directory, r4 sample base: 1 when it is already known; 0 when the table is
 * full; else (under MusyX_Lock) each entry's +2 becomes 0xFFFF when another known directory holds the same sample
 * id, else 0, and the directory is added (count +1). Returns 1. */
void port_dataInsertSDir(CPUState* ctx) {
    u32 keep[4];
    const u32 sdir = ctx->gpr[3], base = ctx->gpr[4], T = SDIR_TABLE;
    frame(ctx, 0x20, 28, 0x10, keep);
    u32 r = 1;
    const u32 n = mem_read16(ctx, SMALL_DATA(SD_SDIR_COUNT));
    u32 i = 0;
    /* already known? */
    while ((s32)i < (s32)n && g_u32(ctx, T + i * SDIRTAB_ENTRY_SIZE) != sdir) i++;
    if (i == n) {
        /* table full: 0 */
        if (n >= SDIR_MAX) r = 0;
        else {
            /* count the entries of the directory */
            u32 count = 0;
            for (u32 p = sdir; mem_read16(ctx, p) != 0xFFFF; p += SDIR_ENTRY_SIZE) count++;
            guest_call(ctx, SDK_MusyX_Lock);
            /* mark each entry whose sample id is also in a known directory */
            for (u32 j = 0; (j & 0xFFFF) < (count & 0xFFFF); j++) {
                const u32 n2 = mem_read16(ctx, SMALL_DATA(SD_SDIR_COUNT)), e = sdir + ((j << 5) & 0x001FFFE0u);
                u32 k = 0;
                for (; (s32)k < (s32)n2; k++) {
                    const u32 m_n = mem_read16(ctx, T + k * SDIRTAB_ENTRY_SIZE + SDIRTAB_COUNT), other = g_u32(ctx, T + k * SDIRTAB_ENTRY_SIZE);
                    u32 m = 0;
                    while ((m & 0xFFFF) < m_n && mem_read16(ctx, e) != mem_read16(ctx, other + ((m << 5) & 0x001FFFE0u))) m++;
                    if ((m & 0xFFFF) < m_n) break;
                }
                mem_write16(ctx, e + SDIR_SHARED, k == n2 ? 0 : 0xFFFF);
            }
            /* add the directory to the table */
            const u32 at = mem_read16(ctx, SMALL_DATA(SD_SDIR_COUNT));
            mem_write16(ctx, SMALL_DATA(SD_SDIR_COUNT), (u16)(at + 1));
            g_w32(ctx, T + at * SDIRTAB_ENTRY_SIZE, sdir);
            mem_write16(ctx, T + at * SDIRTAB_ENTRY_SIZE + SDIRTAB_COUNT, (u16)count);
            g_w32(ctx, T + at * SDIRTAB_ENTRY_SIZE + SDIRTAB_BASE, base);
            guest_call(ctx, SDK_MusyX_Unlock);
        }
    }
    restore(ctx, 28, keep);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = r;
}

/* a pool section: a chain of records, each u32 size (the next record is this one + size; 0xFFFFFFFF ends), u16 id,
 * u16 pad, then the object */
static u32 pool_find(CPUState* ctx, u32 p, u32 id) {
    for (u32 v; (v = g_u32(ctx, p)) != 0xFFFFFFFFu; p += v)
        if (mem_read16(ctx, p + 4) == id) return p;
    return 0;
}

/** 80361FB8 dataInsertObject (the .pool reader). r3 object id, r4 pool (or the sample directory for samples),
 * r5 kind, r6 "remove": kind 0 macros (pool +0 section, id; 80359DAC with the object at +8), 1 samples (803599C4),
 * 2 keymaps (+8 section, id | 0x4000; 80358A7C), 3 layers (+0xC section, id | 0x8000; 80358DE8 with the count at
 * +8 and the entries at +0xC), 4 curves (+4 section, id; 803591F4). An object missing from the pool is inserted as
 * none. With r6 set each kind's remove function is called instead (8035A0B0, 80359A9C, 80358C6C, 80359030,
 * 803593F8). */
void port_dataInsertObject(CPUState* ctx) {
    const u32 id = ctx->gpr[3], pool = ctx->gpr[4], kind = ctx->gpr[5], rm = ctx->gpr[6], k = kind & 0xFF;
    port_frame_enter(ctx, 0x10);
    /* samples take the directory itself; the other kinds are looked up in their pool section */
    u32 r = id;
    if (k == OBJKIND_SAMPLE) r = guest_call(ctx, rm ? 0x80359A9Cu : 0x803599C4u, id, pool, kind, rm);
    /* macros, keymaps and curves: remove, add without a pool, or add the pool record */
    else if (k == OBJKIND_MACRO || k == OBJKIND_KEYMAP || k == OBJKIND_CURVE) {
        static const u32 add[5] = {0x80359DACu, 0, 0x80358A7Cu, 0, 0x803591F4u}, del[5] = {0x8035A0B0u, 0, 0x80358C6Cu, 0, 0x803593F8u};
        const u32 at = k == OBJKIND_MACRO ? POOL_MACROS : k == OBJKIND_KEYMAP ? POOL_KEYMAPS : POOL_CURVES, key_id = k == OBJKIND_KEYMAP ? id | KEYMAP_ID_FLAG : id;
        if (rm) r = guest_call(ctx, del[k], key_id, pool, kind, rm);
        else if (!pool) r = guest_call(ctx, add[k], key_id, 0, kind, 0);
        else {
            const u32 key = key_id & 0xFFFF, p = pool_find(ctx, pool + g_u32(ctx, pool + at), key);
            r = guest_call(ctx, add[k], key_id, p ? p + 8 : 0, key, p);
        }
    } else if (k == OBJKIND_LAYER) {
        /* layers: record at +8 holds the count, entries start at +0xC */
        if (rm) r = guest_call(ctx, 0x80359030u, id | LAYER_ID_FLAG, pool, kind, rm);
        else {
            const u32 p = pool ? pool_find(ctx, pool + g_u32(ctx, pool + POOL_LAYERS), (id | LAYER_ID_FLAG) & 0xFFFF) : 0;
            r = p ? guest_call(ctx, 0x80358DE8u, id | LAYER_ID_FLAG, p + LAYERREC_ENTRIES, g_u32(ctx, p + LAYERREC_COUNT) & 0xFFFF, p)
                  : guest_call(ctx, 0x80358DE8u, id | LAYER_ID_FLAG, 0, 0, 0);
        }
    }
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* an id list in a project group: u16 ids, or a range (u16 first | 0x8000, u16 last), ending with u16 0xFFFF */
static u32 push_ids(CPUState* ctx, u32 p, u32 where, u32 kind) {
    for (u32 v; (v = mem_read16(ctx, p)) != 0xFFFF;) {
        if (v & 0x8000) {
            for (u32 i = v & 0x3FFF; (i & 0xFFFF) <= mem_read16(ctx, p + 2); i++) guest_call(ctx, 0x80361FB8u, i, where, kind, 0);
            p += 4;
        } else {
            p += 2;
            guest_call(ctx, 0x80361FB8u, v, where, kind, 0);
        }
    }
    return p;
}

/** 80362234 sndPushGroup (the .proj reader). r3 project, r4 group id, r5 samples, r6 sample directory, r7 pool:
 * 0 unless MusyX is up (SMALL_DATA-0x35C8) and fewer than 0x80 groups are pushed (SMALL_DATA-0x34F8). The project is a chain of
 * groups (u32 offset of the next from the project start, 0xFFFFFFFF ends; u16 id +4, u16 type +6, offsets of the
 * id lists: samples +0xC, macros +8, curves +0x10, keymaps +0x14, layers +0x18, the FX table +0x1C). The group with
 * the id is recorded (12 bytes at 80519458 + 12 * n: group, sample directory, project), its sample directory
 * inserted (80359574 with the sample base from 8036AAE0; failure skips the samples), every listed object inserted
 * (80361FB8), a type-1 group's FX table (u16 count, then entries at +4) inserted (80359B34), the sample memory
 * synced (8036AC7C); returns 1. 0 when the group isn't there. */
void port_sndPushGroup(CPUState* ctx) {
    u32 keep[7];
    const u32 proj = ctx->gpr[3], gid = ctx->gpr[4], samp = ctx->gpr[5], sdir = ctx->gpr[6], pool = ctx->gpr[7];
    frame(ctx, 0x30, 25, 0x14, keep);
    u32 r = 0;
    /* MusyX must be up */
    if (mem_read8(ctx, SMALL_DATA(SD_MUSYX_UP)) != 0) {
        const s32 n = (int16_t)mem_read16(ctx, SMALL_DATA(SD_GROUP_COUNT));
        if (n < MUSYX_GROUP_MAX) {
            /* walk the project's groups for the one with this id */
            for (u32 g = proj; g_u32(ctx, g) != 0xFFFFFFFFu; g = proj + g_u32(ctx, g)) {
                if (mem_read16(ctx, g + PGROUP_ID) != (gid & 0xFFFF)) continue;
                /* record the group (group, sample directory, project) */
                const u32 e = MUSYX_GROUP_TABLE + (u32)n * GROUPREC_SIZE;
                g_w32(ctx, e + GROUPREC_GROUP, g);
                g_w32(ctx, e + GROUPREC_PROJECT, proj);
                g_w32(ctx, e + GROUPREC_SDIR, sdir);
                const u32 samples = proj + g_u32(ctx, g + PGROUP_SAMPLES);
                /* insert the sample directory; if that fails the samples are skipped */
                const u32 b = guest_call(ctx, 0x8036AAE0u, samp);
                if (guest_call(ctx, 0x80359574u, sdir, b)) push_ids(ctx, samples, sdir, OBJKIND_SAMPLE);
                /* insert the macros, curves, keymaps and layers of the group */
                push_ids(ctx, proj + g_u32(ctx, g + PGROUP_MACROS), pool, OBJKIND_MACRO);
                push_ids(ctx, proj + g_u32(ctx, g + PGROUP_CURVES), pool, OBJKIND_CURVE);
                push_ids(ctx, proj + g_u32(ctx, g + PGROUP_KEYMAPS), pool, OBJKIND_KEYMAP);
                push_ids(ctx, proj + g_u32(ctx, g + PGROUP_LAYERS), pool, OBJKIND_LAYER);
                /* a type-1 group also has an FX table */
                if (mem_read16(ctx, g + PGROUP_TYPE) == 1) {
                    const u32 fx = proj + g_u32(ctx, g + PGROUP_FX);
                    guest_call(ctx, 0x80359B34u, gid, fx + 4, mem_read16(ctx, fx));
                }
                /* sync the sample memory and count the group */
                guest_call(ctx, 0x8036AC7Cu);
                mem_write16(ctx, SMALL_DATA(SD_GROUP_COUNT), (u16)(mem_read16(ctx, SMALL_DATA(SD_GROUP_COUNT)) + 1));
                r = 1;
                break;
            }
        }
    }
    restore(ctx, 25, keep);
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = r;
}
