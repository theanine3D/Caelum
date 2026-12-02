/* Dice-event and status text (TextDice<L>.bin, TextState<L>.bin): the game side of the Caelum Modkit's
 * text editor for these two files. Read against the PAL instructions; compared with the original PPC code by
 * tools/check_ports_generic.py. See pso_ep3_caelum_modkit_text.md ("Dice and status text").
 *
 * TextDice<L>.bin: records of 0x200 bytes. +0 little-endian u32 id (byte-swapped by 800FC90C), +4 title,
 * +0x102 text (TCardPsoTextDice copies the whole record and points at +4 / +0x102). The id list stops at the
 * first 0 id (at most 100 ids, table 804F38B0, terminated by -1).
 * TextState<L>.bin: 0x2000 bytes read whole into r13-0x4068; row(a, b) = buffer + (a * 2 + b) * 0x100
 * (generated leaf 802C9364 PSO3_Global_GetIndexedRow). */
#include "port.h"

#define g_u32(c, a) mem_read32((c), (a))
#define g_s16(c, a) ((s32)(int16_t)mem_read16((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w16(c, a, v) mem_write16((c), (a), (u16)(v))

static const u32 K_SysAlloc2 = PSO3_SysAlloc2_8002C6BC, K_SysFree = PSO3_SysFreeIfNotNull_8002C674, K_memcpy = SDK_memmove, K_Swap32 = PSO3_ByteSwap32InPlace,
                 K_File_GetSize = PSO3_File_GetSize_8004D4B4, K_File_Read = PSO3_File_Read_8004D528, K_File_LoadWhole = PSO3_SetGlobal5C28_Call59138,
                 K_ADXF_Open = SDK_ADXF_Open, K_ADXF_ReadNw = SDK_ADXF_ReadNw, K_ADXF_GetStat = SDK_ADXF_GetStat,
                 K_ADXF_Close = SDK_ADXF_Close, K_DICE_NAMES = 0x80480FB0u, K_STATE_NAMES = 0x80480F6Cu,
                 K_DICE_IDS = 0x804F38B0u;

/* TCardPsoTextDice object fields (offsets from the object pointer) and other named values */
enum {
    DICE_VTABLE_SLOT = 0x18,    /* vtable pointer */
    DICE_ID = 0x1C,             /* dice-text id being looked up */
    DICE_TITLE_PTR = 0x20,      /* points at the title inside the copied record */
    DICE_TEXT_PTR = 0x24,       /* points at the text inside the copied record */
    DICE_RECORD_COPY = 0x28,    /* copy of the whole 0x200-byte record */
    DICE_TITLE_IN_COPY = 0x2C,  /* record + 4: title (object-relative) */
    DICE_TEXT_IN_COPY = 0x12A,  /* record + 0x102: text (object-relative) */
    DICE_FILE_BUFFER = 0x228,   /* buffer holding the TextDice file (whole sectors) */
    DICE_LOAD_STATE = 0x22C,    /* 0 = still loading, 1 = finished */
    DICE_FILE_SIZE = 0x230,     /* file size in bytes */
    DICE_ADXF_HANDLE = 0x234,   /* ADXF file handle */
    DICE_RECORD_SIZE = 0x200,   /* bytes per TextDice record */
    STK_ID_WORD = 8,            /* stack slot: id word to byte-swap */
    ADXF_STAT_READ_DONE = 3     /* ADXF_GetStat value: read finished */
};

static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset, u32* keep) {
    for (u32 r = first; r < 32; r++) keep[r - first] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, keep[r - first]);
    return sp;
}
static void restore(CPUState* ctx, u32 first, const u32* keep) { for (u32 r = first; r < 32; r++) ctx->gpr[r] = keep[r - first]; }
static u32 language_file(CPUState* ctx, u32 table) { return g_u32(ctx, table + (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) << 2)); }
/* sizes rounded the way srawi + addze do it (signed division, toward zero) */
static s32 div_trunc(s32 v, u32 shift) { return v < 0 ? -(s32)((u32)(-v) >> shift) : v >> shift; }

/** 802C9484 PSO3_AllocAndReadFile (TextState loader): allocates the 0x2000-byte status-text buffer once
 * (r13-0x4068), reads TextState<language>.bin into it whole and creates the card text object (802C92AC). */
void port_AllocAndReadFile(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_STATE_NAMES_BUFFER) == 0) g_w32(ctx, G_STATE_NAMES_BUFFER, guest_call(ctx, K_SysAlloc2, 0x2000));
    guest_call(ctx, K_File_Read, language_file(ctx, K_STATE_NAMES), g_u32(ctx, G_STATE_NAMES_BUFFER));
    guest_call(ctx, PSO3_TCardPsoText2_Create);
    port_frame_leave(ctx, 0x10);
}

/** 802C94E8 PSO3_Table_ContainsId100 (leaf): 1 when r3 is one of the dice-text ids in 804F38B0 (signed
 * halfwords, at most 100, a value <= 0 ends the list), else 0. */
void port_Table_ContainsId100(CPUState* ctx) {
    const s32 id = (s32)ctx->gpr[3];
    u32 result = 0, at = 0, left = 100;
    s32 v = 0;
    while (left) {
        v = g_s16(ctx, K_DICE_IDS + at);
        if (v <= 0) break;
        if (id == v) { result = 1; break; }
        at += 2;
        left--;
    }
    /* volatile registers as the original leaves them: r4 offset, r5 table, r6 / r0 last value, ctr left */
    ctx->gpr[4] = at;ctx->gpr[5] = K_DICE_IDS;ctx->gpr[6] = (u32)v;ctx->gpr[0] = (u32)v;
    ctx->ctr = left;
    ctx->gpr[3] = result;
}

/** 802C9528 PSO3_TCardPsoTextDice_Update. r3 dice-text object: while loading (+0x22C == 0) and the read is
 * done (ADXF_GetStat of +0x234 == 3): looks up the record whose byte-swapped id equals +0x1C among the
 * (+0x230 / 0x200) records of the buffer (+0x228); a hit is copied whole to +0x28 and the title / text
 * pointers set (+0x20 = +0x2C, +0x24 = +0x12A). Then the file is closed, the buffer freed, +0x22C = 1 and
 * 80018210 run. */
void port_TCardPsoTextDice_Update(CPUState* ctx) {
    u32 keep[4];
    const u32 o = ctx->gpr[3];
    const u32 sp = frame(ctx, 0x20, 28, 0x10, keep);
    const s32 state = (s32)g_u32(ctx, o + DICE_LOAD_STATE);
    if (state == 0 && guest_call(ctx, K_ADXF_GetStat, g_u32(ctx, o + DICE_ADXF_HANDLE)) == ADXF_STAT_READ_DONE) {
        const s32 count = div_trunc((s32)g_u32(ctx, o + DICE_FILE_SIZE), 9);
        u32 rec = g_u32(ctx, o + DICE_FILE_BUFFER);
        s32 i = 0;
        for (; i < count; i++, rec += DICE_RECORD_SIZE) {
            g_w32(ctx, sp + STK_ID_WORD, g_u32(ctx, rec));
            guest_call(ctx, K_Swap32, sp + STK_ID_WORD);
            if (g_u32(ctx, sp + STK_ID_WORD) == g_u32(ctx, o + DICE_ID)) break;
        }
        if (i < count) {
            guest_call(ctx, K_memcpy, o + DICE_RECORD_COPY, rec, DICE_RECORD_SIZE);
            g_w32(ctx, o + DICE_TITLE_PTR, o + DICE_TITLE_IN_COPY);
            g_w32(ctx, o + DICE_TEXT_PTR, o + DICE_TEXT_IN_COPY);
        }
        guest_call(ctx, K_ADXF_Close, g_u32(ctx, o + DICE_ADXF_HANDLE));
        g_w32(ctx, o + DICE_ADXF_HANDLE, 0);
        guest_call(ctx, K_SysFree, g_u32(ctx, o + DICE_FILE_BUFFER));
        g_w32(ctx, o + DICE_FILE_BUFFER, 0);
        g_w32(ctx, o + DICE_LOAD_STATE, 1);
        guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4, o);
    }
    restore(ctx, 28, keep);
    port_frame_leave(ctx, 0x20);
}

/** 802C96A8 PSO3_TCardPsoTextDice_Ctor. r3 object, r4 dice-text id: TObject base (80134A60 with r13-0x5054),
 * vtable 80480FC4 at +0x18 and r13-0x69A0 at +0, id at +0x1C, +0x228 / +0x20 / +0x24 cleared. The file size of
 * TextDice<language>.bin goes to +0x230; a buffer of whole 0x800 sectors (+0x228) is allocated and the file
 * opened (+0x234). With both, a non-blocking read of all sectors starts (+0x22C = 0); otherwise +0x22C = 1 and
 * the object is marked for deletion (80017B74). Returns the object. */
void port_TCardPsoTextDice_Ctor(CPUState* ctx) {
    u32 keep[2];
    const u32 o = ctx->gpr[3], id = ctx->gpr[4];
    frame(ctx, 0x10, 30, 0x8, keep);
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, o, g_u32(ctx, G_WEIGHT_OWNER_PTR));
    g_w32(ctx, o + DICE_VTABLE_SLOT, VTABLE_TCardPsoTextDice);
    g_w32(ctx, o + 0x00, g_u32(ctx, G_TCARDPSOTEXTDICE_CLASS_PTR));
    g_w32(ctx, o + DICE_ID, id);
    g_w32(ctx, o + DICE_FILE_BUFFER, 0);
    g_w32(ctx, o + DICE_TITLE_PTR, 0);
    g_w32(ctx, o + DICE_TEXT_PTR, 0);
    g_w32(ctx, o + DICE_FILE_SIZE, guest_call(ctx, K_File_GetSize, language_file(ctx, K_DICE_NAMES)));
    const s32 sectors = div_trunc((s32)(g_u32(ctx, o + DICE_FILE_SIZE) + 0x7FF), 11);
    g_w32(ctx, o + DICE_FILE_BUFFER, guest_call(ctx, K_SysAlloc2, (u32)sectors << 11));
    g_w32(ctx, o + DICE_ADXF_HANDLE, guest_call(ctx, K_ADXF_Open, language_file(ctx, K_DICE_NAMES), 0));
    const u32 handle = g_u32(ctx, o + DICE_ADXF_HANDLE);
    const u32 buffer = handle ? g_u32(ctx, o + DICE_FILE_BUFFER) : 0;
    if (handle && buffer) {
        guest_call(ctx, K_ADXF_ReadNw, handle, (u32)sectors, buffer);
        g_w32(ctx, o + DICE_LOAD_STATE, 0);
    } else {
        g_w32(ctx, o + DICE_LOAD_STATE, 1);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, o);
    }
    restore(ctx, 30, keep);
    ctx->gpr[3] = o;
    port_frame_leave(ctx, 0x10);
}

/** 802C979C PSO3_SysInit_TextDice_Init: loads TextDice<language>.bin whole (8004D46C) and copies the record ids
 * (byte-swapped, low halfword) into 804F38B0 until an id of 0 or 100 ids, then ends the list with -1 and frees
 * the file. */
void port_SysInit_TextDice_Init(CPUState* ctx) {
    u32 keep[6];
    const u32 sp = frame(ctx, 0x30, 26, 0x18, keep);
    const u32 file = guest_call(ctx, K_File_LoadWhole, language_file(ctx, K_DICE_NAMES));
    u32 count = 0, rec = file;
    while (1) {
        g_w32(ctx, sp + STK_ID_WORD, g_u32(ctx, rec));
        guest_call(ctx, K_Swap32, sp + STK_ID_WORD);
        const u32 id = g_u32(ctx, sp + STK_ID_WORD);
        if (id == 0) break;
        g_w16(ctx, K_DICE_IDS + count * 2, id);
        count++;
        rec += DICE_RECORD_SIZE;
        if ((s32)count >= 100) break;
    }
    g_w16(ctx, K_DICE_IDS + count * 2, 0xFFFF);
    guest_call(ctx, K_SysFree, file);
    restore(ctx, 26, keep);
    port_frame_leave(ctx, 0x30);
}
