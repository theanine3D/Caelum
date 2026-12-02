/* host_card.c - a host memory card for the recompiled boot.
 *
 * PSO_HOST_CARD=<dir> serves the Dolphin-SDK CARD API from a host directory for slot A; PSO_HOST_CARD_B=<dir> is slot B,
 * inserted only when that folder holds saves (see HostCard below; otherwise slot B reports "no card").
 * Each card file is ONE .gci file - the format Dolphin's GCI-folder cards use, so a save made in Dolphin works here and
 * the other way round:
 *
 *     <dir>/<maker>-<gamecode>-<card file name>.gci      e.g. 8P-GPSE-PSO3_CHARACTER.gci
 *     0x00..0x3F   the card directory entry (big-endian): game code[4], maker[2], 0xFF, banner format, file name[32],
 *                  modification time (seconds since 2000), icon address, icon format, icon speed, permissions,
 *                  copy counter, first block, block count, 0xFFFF, comment address
 *     0x40..       the file's data, block count * 0x2000 bytes
 *
 * The folder is scanned when the card is first used; every .gci whose game code is the disc's is a file on the card.
 * Saves in the earlier layout of this port (index.txt + <name>.dat + <name>.stat) are converted to .gci once (the
 * launcher does it when it opens; the card does it itself if it meets them) and moved to a legacy_format subfolder.
 *
 * The game's PSO3_MemCard_* wrappers poll CARDGetResultCode rather than relying on completion callbacks, so every
 * async call completes at once and its callback is NOT invoked (none of the game's call sites pass one that matters;
 * the AVE-TCP module's callers are not exercised offline).
 *
 * The card is modelled as a formatted 59-block (4 Mbit) card with 8 KB sectors, like a standard official card. See
 * pso_ep3_recomp_vs_decomp.md 7c-vii. */
#include "host_card.h"
#include "clip.h"
#include "canonical_data.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define card_mkdir(p) _mkdir(p)
#else
#define card_mkdir(p) mkdir(p, 0777)
#endif

#define CARD_SECTOR     0x2000u
#define CARD_USER_BLOCKS 59u
#define CARD_MAX_FILES  127
#define CARD_STAT_SIZE  0x6Cu
#define GCI_HEADER      0x40u
#define GCI_PUBLIC      0x04u           /* CARD_ATTR_PUBLIC */
#define SECONDS_1970_TO_2000 946684800u

enum {
    CARD_RESULT_READY = 0, CARD_RESULT_BUSY = -1, CARD_RESULT_NOCARD = -3,
    CARD_RESULT_NOFILE = -4, CARD_RESULT_EXIST = -7, CARD_RESULT_NOENT = -8,
    CARD_RESULT_INSSPACE = -9, CARD_RESULT_NAMETOOLONG = -12,
};

typedef struct {
    char name[33];          /* card file name ("" = free slot) */
    u32 length;             /* bytes (a multiple of the sector size) */
    u8 hdr[GCI_HEADER];     /* the directory entry as stored in the .gci */
    char path[512];         /* the .gci file */
} CardFile;

/* Slot A is PSO_HOST_CARD. Slot B is PSO_HOST_CARD_B: it is inserted when its folder held saves at start. The first
 * time card A is created (A and B both empty at start), every file the game writes to A that session is copied to B
 * as well, so the next run has a card B (some menus only work with two cards). */
typedef struct {
    const char* dir;
    int present;
    CardFile files[CARD_MAX_FILES];
} HostCard;
static HostCard cards[2];
static HostCard* cur = &cards[0];       /* the card the current call works on */
static int mirror_b;                    /* this session copies card A's writes to card B's folder */
#define card_files (cur->files)
#define card_dir (cur->dir)
static int card_ready = -1;
static s32 card_result[2];
static char disc_code[4] = { 'G', 'P', 'S', 'E' };      /* the disc's game code and maker: PSO_DISC_ID, e.g. GPSE8P */
static char disc_maker[2] = { '8', 'P' };

/* ---- guest memory helpers ---------------------------------------------- */
static u8* gptr(CPUState* ctx, u32 addr, u32 len) {
    if (addr < GC_RAM_BASE || (u64)(addr - GC_RAM_BASE) + len > ctx->ram_size)
        return NULL;
    return ctx->ram + (addr - GC_RAM_BASE);
}
static void gw32(CPUState* ctx, u32 addr, u32 v) {
    u8* p = gptr(ctx, addr, 4);
    if (p) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
}
static void gw16(CPUState* ctx, u32 addr, u16 v) {
    u8* p = gptr(ctx, addr, 2);
    if (p) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
}
static u32 gr32(CPUState* ctx, u32 addr) {
    const u8* p = gptr(ctx, addr, 4);
    return p ? ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3] : 0;
}
static void gname(CPUState* ctx, u32 addr, char out[33]) {
    const u8* p = gptr(ctx, addr, 1);
    int i = 0;
    if (p)
        for (; i < 32 && (u64)(addr - GC_RAM_BASE) + i < ctx->ram_size && p[i]; i++)
            out[i] = (char)p[i];
    out[i] = 0;
}

/* ---- big-endian fields of a buffer ---------------------------------------- */
static u32 be32(const u8* p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static u16 be16(const u8* p) { return (u16)(((u32)p[0] << 8) | p[1]); }
static void put32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void put16(u8* p, u32 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }

static u32 card_now(void) {
    const time_t t = time(NULL);
    u32 value=t > (time_t)SECONDS_1970_TO_2000 ? (u32)(t - SECONDS_1970_TO_2000) : 0;
    hostgfx_tape_extra('U',&value,sizeof value);
    return value;
}

/* ---- the disc id (game code + maker) ------------------------------------- */
static int id_ok(const char* id) {
    for (int i = 0; i < 6; i++)
        if (!id[i] || id[i] < 0x20 || id[i] > 0x7E) return 0;
    return 1;
}

static void use_disc_id(const char* id) {
    memcpy(disc_code, id, 4);
    memcpy(disc_maker, id + 4, 2);
}

/* An imported source has already passed disc/DOL identity validation. Its identity
 * wins over inherited environment hints; guest PAL metadata must never select
 * another region's physical files. Native builds retain the launcher/GCM path. */
static void find_disc_id(void) {
    if (pso_canonical_active()) {
        use_disc_id(pso_canonical_profile()->disc_id);
        return;
    }
    const char* e = getenv("PSO_DISC_ID");
    if (e && strlen(e) >= 6 && id_ok(e)) { use_disc_id(e); return; }
    e = getenv("PSO_HOST_DISC");
    if (e && e[0]) {
        FILE* f = fopen(e, "rb");
        if (f) {
            unsigned char h[0x20];
            const size_t n = fread(h, 1, sizeof h, f);
            fclose(f);
            if (n == sizeof h && be32(h + 0x1C) == 0xC2339F3Du && id_ok((const char*)h)) use_disc_id((const char*)h);
        }
    }
}

/* ---- the .gci files -------------------------------------------------------- */
static void safe_name(const char* name, char* out) {
    size_t i = 0;
    for (; name[i] && i < 32; i++) {
        const char c = name[i];
        out[i] = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
                  c == '.') ? c : '_';
    }
    out[i] = 0;
}

static void gci_path(const char* dir, const char* name, char* out, size_t n) {
    char safe[40];
    safe_name(name, safe);
    snprintf(out, n, "%s/%c%c-%c%c%c%c-%s.gci", dir, disc_maker[0], disc_maker[1], disc_code[0], disc_code[1],
             disc_code[2], disc_code[3], safe);
}

static void make_header(u8* h, const char* name, u32 length, u32 time, int slot) {
    memset(h, 0, GCI_HEADER);
    memcpy(h + 0x00, disc_code, 4);
    memcpy(h + 0x04, disc_maker, 2);
    h[0x06] = 0xFF;
    memcpy(h + 0x08, name, strlen(name) > 32 ? 32 : strlen(name));
    put32(h + 0x28, time);
    h[0x34] = GCI_PUBLIC;
    put16(h + 0x36, (u32)(5 + slot));
    put16(h + 0x38, length / CARD_SECTOR);
    put16(h + 0x3A, 0xFFFF);
}

static int find_file(const char* name) {
    for (int i = 0; i < CARD_MAX_FILES; i++)
        if (card_files[i].name[0] && strcmp(card_files[i].name, name) == 0)
            return i;
    return -1;
}

static bool write_header(const CardFile* cf) {
    FILE* f = fopen(cf->path, "r+b");
    if (!f) return false;
    fwrite(cf->hdr, 1, GCI_HEADER, f);
    fclose(f);
    return true;
}

static bool ends_with_gci(const char* n) {
    const size_t l = strlen(n);
    return l > 4 && _stricmp(n + l - 4, ".gci") == 0;
}

static int cmp_names(const void* a, const void* b) { return _stricmp(*(const char* const*)a, *(const char* const*)b); }

/* every .gci of the folder whose game code is the disc's becomes a card file (sorted by file name, so the slot numbers
 * are stable) */
static void load_card(void) {
    char* names[CARD_MAX_FILES * 2];
    int nn = 0;
    DIR* d = opendir(card_dir);
    struct dirent* de;
    if (!d) return;
    while ((de = readdir(d)) != NULL && nn < CARD_MAX_FILES * 2)
        if (ends_with_gci(de->d_name)) names[nn++] = _strdup(de->d_name);
    closedir(d);
    qsort(names, (size_t)nn, sizeof names[0], cmp_names);
    for (int i = 0, slot = 0; i < nn; i++) {
        char path[512];
        u8 h[GCI_HEADER];
        long size;
        snprintf(path, sizeof path, "%s/%s", card_dir, names[i]);
        free(names[i]);
        FILE* f = fopen(path, "rb");
        if (!f) continue;
        const size_t got = fread(h, 1, sizeof h, f);
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fclose(f);
        if (got != sizeof h || memcmp(h, disc_code, 4) != 0 ||
            memcmp(h + 4, disc_maker, 2) != 0 || slot >= CARD_MAX_FILES) continue;
        const u32 blocks = be16(h + 0x38);
        if (!blocks || (long)(GCI_HEADER + blocks * CARD_SECTOR) > size) {
            printf("  [card] %s: not a usable .gci (blocks %u, size %ld) - ignored\n", path, blocks, size);
            continue;
        }
        CardFile* cf = &card_files[slot++];
        memset(cf, 0, sizeof *cf);
        memcpy(cf->name, h + 0x08, 32);
        cf->name[32] = 0;
        cf->length = blocks * CARD_SECTOR;
        memcpy(cf->hdr, h, GCI_HEADER);
        snprintf(cf->path, sizeof cf->path, "%s", path);
    }
}

/* ---- the earlier layout: index.txt + <name>.dat + <name>.stat -> .gci -------------------------------------------- */
static bool read_all(const char* path, u8** out, size_t* size) {
    FILE* f = fopen(path, "rb");
    long n;
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    *out = (u8*)malloc(n > 0 ? (size_t)n : 1);
    if (!*out || (n > 0 && fread(*out, 1, (size_t)n, f) != (size_t)n)) { fclose(f); free(*out); return false; }
    fclose(f);
    *size = (size_t)n;
    return true;
}

static void legacy_path(const char* dir, const char* name, const char* ext, char* out, size_t n) {
    char safe[40];
    safe_name(name, safe);
    snprintf(out, n, "%s/%s.%s", dir, safe, ext);
}

int host_card_convert_legacy(const char* dir, const char* disc_id) {
    char path[512], line[160], moved[512];
    int converted = 0, listed = 0;
    if (disc_id && strlen(disc_id) >= 6 && id_ok(disc_id)) use_disc_id(disc_id);
    else find_disc_id();
    snprintf(path, sizeof path, "%s/index.txt", dir);
    FILE* ix = fopen(path, "r");
    if (!ix) return 0;
    snprintf(moved, sizeof moved, "%s/legacy_format", dir);
    card_mkdir(moved);
    while (fgets(line, sizeof line, ix)) {
        int slot;
        unsigned len;
        char name[64];
        u8* data = NULL;
        size_t dsize = 0;
        if (sscanf(line, "%d %u %32[^\n]", &slot, &len, name) != 3) continue;
        listed++;
        char dat[512], stat_path[512], gci[512];
        legacy_path(dir, name, "dat", dat, sizeof dat);
        legacy_path(dir, name, "stat", stat_path, sizeof stat_path);
        gci_path(dir, name, gci, sizeof gci);
        if (!read_all(dat, &data, &dsize)) { printf("  [card] legacy file %s is missing - skipped\n", dat); continue; }
        /* a size that is not a whole number of blocks is padded; the stat's length wins when it is larger */
        if (len < dsize) len = (unsigned)dsize;
        const u32 padded = (len + CARD_SECTOR - 1) / CARD_SECTOR * CARD_SECTOR;
        u32 mtime = 0;
        {
            struct stat sb;
            if (stat(dat, &sb) == 0 && sb.st_mtime > (time_t)SECONDS_1970_TO_2000) mtime = (u32)(sb.st_mtime - SECONDS_1970_TO_2000);
        }
        u8 hdr[GCI_HEADER];
        make_header(hdr, name, padded, mtime ? mtime : card_now(), slot);
        u8* st = NULL;
        size_t ssize = 0;
        if (read_all(stat_path, &st, &ssize) && ssize >= CARD_STAT_SIZE) {      /* CARDStat -> directory entry */
            if (st[0x28] || st[0x29] || st[0x2A] || st[0x2B]) memcpy(hdr + 0x00, st + 0x28, 4);
            if (st[0x2C] || st[0x2D]) memcpy(hdr + 0x04, st + 0x2C, 2);
            hdr[0x07] = st[0x2E];
            put32(hdr + 0x2C, be32(st + 0x30));
            put16(hdr + 0x30, be16(st + 0x34));
            put16(hdr + 0x32, be16(st + 0x36));
            put32(hdr + 0x3C, be32(st + 0x38));
        }
        free(st);
        FILE* f = fopen(gci, "wb");
        if (!f) { free(data); continue; }
        fwrite(hdr, 1, GCI_HEADER, f);
        fwrite(data, 1, dsize, f);
        for (size_t left = padded - dsize; left;) {
            static const u8 zero[CARD_SECTOR];
            const size_t n = left < sizeof zero ? left : sizeof zero;
            fwrite(zero, 1, n, f);
            left -= n;
        }
        fclose(f);
        free(data);
        /* the old files are kept, in legacy_format */
        char to[512];
        snprintf(to, sizeof to, "%s/%s", moved, strrchr(dat, '/') + 1);
        remove(to); rename(dat, to);
        snprintf(to, sizeof to, "%s/%s", moved, strrchr(stat_path, '/') + 1);
        remove(to); rename(stat_path, to);
        converted++;
        printf("  [card] converted %s -> %s\n", name, gci);
    }
    fclose(ix);
    snprintf(path, sizeof path, "%s/index.txt", dir);
    snprintf(line, sizeof line, "%s/index.txt", moved);
    remove(line);
    if (rename(path, line) != 0) remove(path);
    return converted;
}

static bool card_enabled(void) {
    if (card_ready < 0) {
        const char* e = getenv("PSO_HOST_CARD");
        card_ready = (e && e[0]) ? 1 : 0;
        if (card_ready) {
            cur = &cards[0];
            cards[0].dir = e;
            cards[0].present = 1;
            find_disc_id();
            host_card_convert_legacy(card_dir, NULL);        /* saves of the earlier layout, if any are here */
            load_card();
            int n = 0;
            for (int i = 0; i < CARD_MAX_FILES; i++) n += card_files[i].name[0] != 0;
            printf("  [card] host memory card in %s (%d files, game %.4s%.2s)\n", card_dir, n, disc_code, disc_maker);
            const char* b = getenv("PSO_HOST_CARD_B");
            if (b && b[0] && _stricmp(b, e) != 0) {
                int nb = 0;
                card_mkdir(b);
                cur = &cards[1];
                cards[1].dir = b;
                host_card_convert_legacy(b, NULL);
                load_card();
                for (int i = 0; i < CARD_MAX_FILES; i++) nb += card_files[i].name[0] != 0;
                cards[1].present = nb > 0;
                mirror_b = n == 0 && nb == 0;
                printf("  [card] memory card B in %s (%d files): %s\n", b, nb,
                       nb ? "inserted" : mirror_b ? "not inserted; card A's first saves are copied to it" : "not inserted");
                cur = &cards[0];
            }
        }
    }
    return card_ready == 1;
}

static bool copy_file(const char* from, const char* to) {
    FILE* a = fopen(from, "rb");
    if (!a) return false;
    FILE* b = fopen(to, "wb");
    if (!b) { fclose(a); return false; }
    char buf[8192];
    size_t n;
    bool ok=true;
    while ((n=fread(buf,1,sizeof buf,a))>0) if(fwrite(buf,1,n,b)!=n) { ok=false;break; }
    if(ferror(a)) ok=false;
    if(fclose(a)) ok=false;if(fclose(b)) ok=false;
    return ok;
}

/* first creation of card A: the .gci of card A's file `slot` is copied to card B's folder (remove = deleted there) */
static void mirror_to_b(int slot, int remove_it) {
    char to[600];
    if (!mirror_b || cur != &cards[0] || slot < 0 || slot >= CARD_MAX_FILES) return;
    const char* leaf = strrchr(cards[0].files[slot].path, '/');
    if (!leaf) return;
    snprintf(to, sizeof to, "%s%s", cards[1].dir, leaf);
    if (remove_it) remove(to);
    else copy_file(cards[0].files[slot].path, to);
}

bool host_card_snapshot_copy(const char* dst) {
    if (!card_enabled()) return false;
    cur = &cards[0];
    card_mkdir(dst);
    char to[512];
    int n = 0;
    for (int i = 0; i < CARD_MAX_FILES; i++) {
        if (!card_files[i].name[0]) continue;
        const char* leaf = strrchr(card_files[i].path, '/');
        snprintf(to, sizeof(to), "%s%s", dst, leaf ? leaf : "/");
        n += copy_file(card_files[i].path, to);
    }
    printf("pso_recomp: memory card copied to %s (%d files)\n", dst, n);
    return true;
}

static u32 used_blocks(void) {
    u32 b = 0;
    for (int i = 0; i < CARD_MAX_FILES; i++)
        if (card_files[i].name[0]) b += (card_files[i].length + CARD_SECTOR - 1) / CARD_SECTOR;
    return b;
}

static void fill_fileinfo(CPUState* ctx, u32 fi, s32 chan, int slot) {
    gw32(ctx, fi + 0x00, (u32)chan);
    gw32(ctx, fi + 0x04, (u32)slot);
    gw32(ctx, fi + 0x08, 0);                 /* offset */
    gw32(ctx, fi + 0x0C, card_files[slot].length);
    gw16(ctx, fi + 0x10, (u16)(5 + slot));   /* iBlock: any stable non-zero */
}

static void io(CPUState* ctx, bool write, int slot, u32 buf, u32 len, u32 off) {
    u8* p = gptr(ctx, buf, len);
    if (!p || slot < 0 || slot >= CARD_MAX_FILES || !card_files[slot].name[0]) return;
    CardFile* cf = &card_files[slot];
    FILE* f = fopen(cf->path, write ? "r+b" : "rb");
    if (!f) return;
    fseek(f, (long)(GCI_HEADER + off), SEEK_SET);
    if (write) {
        fwrite(p, 1, len, f);
        put32(cf->hdr + 0x28, card_now());      /* the file was modified */
        fseek(f, 0, SEEK_SET);
        fwrite(cf->hdr, 1, GCI_HEADER, f);
    } else {
        size_t got = fread(p, 1, len, f);
        memset(p + got, 0, len - got);
    }
    fclose(f);
}

static void ret(CPUState* ctx, s32 v) {
    ctx->gpr[3] = (u32)v;
    ctx->pc = ctx->lr & ~3u;
}

/* CARDStat of a file, built from its directory entry (the offsets the SDK computes are left 0, as before) */
static void build_stat(const CardFile* cf, u8* st) {
    memset(st, 0, CARD_STAT_SIZE);
    memcpy(st, cf->name, strlen(cf->name));
    put32(st + 0x20, cf->length);
    put32(st + 0x24, be32(cf->hdr + 0x28));
    const char* guest_code = pso_canonical_guest_game_code();
    memcpy(st + 0x28, guest_code ? (const void*)guest_code : (const void*)cf->hdr, 4);
    memcpy(st + 0x2C, cf->hdr + 0x04, 2);
    st[0x2E] = cf->hdr[0x07];
    put32(st + 0x30, be32(cf->hdr + 0x2C));
    put16(st + 0x34, be16(cf->hdr + 0x30));
    put16(st + 0x36, be16(cf->hdr + 0x32));
    put32(st + 0x38, be32(cf->hdr + 0x3C));
}

/* The card serial. The game stores it in its system file (PSO3_SYSTEM, the struct at file offset 0x2048: serial at
 * +0x110, PSO3_SystemFile_InitDefaults) and refuses the card when it differs (PSO3_Card0_VerifyAndRead). A save that came
 * from another card - from Dolphin - carries the serial of ITS card, so the serial reported is the one stored in the
 * system file when there is one; a fresh card reports "PSO3HOST" and the game writes that into its new system file. */
#define SYSTEM_SERIAL_OFFSET 0x2158u
static void card_serial(u8 out[8]) {
    memcpy(out, "PSO3HOST", 8);
    const int slot = find_file("PSO3_SYSTEM");
    if (slot < 0 || card_files[slot].length < SYSTEM_SERIAL_OFFSET + 8) return;
    FILE* f = fopen(card_files[slot].path, "rb");
    if (!f) return;
    u8 got[8];
    fseek(f, (long)(GCI_HEADER + SYSTEM_SERIAL_OFFSET), SEEK_SET);
    if (fread(got, 1, 8, f) == 8) {
        int any = 0;
        for (int i = 0; i < 8; i++) any |= got[i];
        if (any) memcpy(out, got, 8);
    }
    fclose(f);
}

/* PSO_CARD_FAULT=<kind>[,b:<kind>] (test aid, off by default; tools/card_test): a memory-card fault for slot A (and/or
 * slot B with the b: prefix) so the game's card-error paths can be reached - the host otherwise always has a working card.
 *   nocard    the slot is empty (CARDProbe false, every call CARD_RESULT_NOCARD)
 *   broken    mount / check return CARD_RESULT_BROKEN (-6, an unformatted or damaged card) until the game formats it
 *   encoding  mount / check return CARD_RESULT_ENCODING (-13, a card formatted for another region) until formatted
 *   ioerror   mount / check return CARD_RESULT_IOERROR (-5)
 *   full      no free blocks or file entries; CARDCreate returns CARD_RESULT_INSSPACE
 * A format (CARDFormatAsync) clears broken / encoding. Format deletes the slot's files: use a private card copy. */
enum { FAULT_NONE, FAULT_NOCARD, FAULT_BROKEN, FAULT_ENCODING, FAULT_IOERROR, FAULT_FULL };
static int card_fault[2] = {-1, -1};
static int fault_kind(const char* s) {
    if (!strncmp(s, "nocard", 6)) return FAULT_NOCARD;
    if (!strncmp(s, "broken", 6)) return FAULT_BROKEN;
    if (!strncmp(s, "encoding", 8)) return FAULT_ENCODING;
    if (!strncmp(s, "ioerror", 7)) return FAULT_IOERROR;
    if (!strncmp(s, "full", 4)) return FAULT_FULL;
    return FAULT_NONE;
}
static int card_fault_of(s32 chan) {
    if (card_fault[0] < 0) {
        card_fault[0] = card_fault[1] = FAULT_NONE;
        const char* e = getenv("PSO_CARD_FAULT");
        for (const char* s = e; s && *s; ) {
            if (!strncmp(s, "b:", 2)) card_fault[1] = fault_kind(s + 2);
            else card_fault[0] = fault_kind(s);
            s = strchr(s, ',');
            if (s) s++;
        }
        if (card_fault[0] || card_fault[1])
            printf("pso_recomp: PSO_CARD_FAULT: slot A fault %d, slot B fault %d (test aid)\n", card_fault[0], card_fault[1]);
    }
    return (chan == 0 || chan == 1) ? card_fault[chan] : FAULT_NONE;
}

/* slot A always; slot B when it is inserted */
static bool chan_ok(s32 chan) {
    if (card_fault_of(chan) == FAULT_NOCARD) return false;
    return chan == 0 || (chan == 1 && cards[1].present);
}

bool host_card_call(CPUState* ctx, u32 address) {
    if (address < 0x8032B600u || address > 0x803315DCu || !card_enabled())
        return false;
    s32 chan = (s32)ctx->gpr[3];
    char name[33];
    cur = &cards[chan == 1 ? 1 : 0];
    switch (address) {
    case 0x8032B600u: /* CARDInit */
        ctx->pc = ctx->lr & ~3u;
        return true;
    case 0x8032E784u: /* CARDProbe(chan) -> BOOL */
        ret(ctx, chan_ok(chan));
        return true;
    case 0x8032E7BCu: /* CARDProbeEx(chan, s32* memSize, s32* sectorSize) */
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        if (ctx->gpr[4]) gw32(ctx, ctx->gpr[4], 4);          /* 4 Mbit */
        if (ctx->gpr[5]) gw32(ctx, ctx->gpr[5], CARD_SECTOR);
        ret(ctx, CARD_RESULT_READY);
        return true;
    case 0x8032EE80u: /* CARDMountAsync(chan, work, detachCb, attachCb) */
    case 0x8032E050u: /* CARDCheckExAsync */
    case 0x8032E5E0u: /* CARDCheckAsync(chan, cb) */
    case 0x8032E608u: /* CARDCheckEx(chan, xferBytes*) */
    case 0x8032E664u: /* CARDCheck(chan) */
    case 0x8032F0BCu: /* CARDUnmount(chan) */
        if (chan < 0 || chan > 1) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        card_result[chan] = chan_ok(chan) ? CARD_RESULT_READY : CARD_RESULT_NOCARD;
        if (card_result[chan] == CARD_RESULT_READY && address != 0x8032F0BCu) {   /* PSO_CARD_FAULT (not on unmount) */
            const int fk = card_fault_of(chan);
            if (fk == FAULT_BROKEN) card_result[chan] = -6;           /* CARD_RESULT_BROKEN */
            else if (fk == FAULT_ENCODING) card_result[chan] = -13;   /* CARD_RESULT_ENCODING */
            else if (fk == FAULT_IOERROR) card_result[chan] = -5;     /* CARD_RESULT_IOERROR */
        }
        ret(ctx, card_result[chan]);
        return true;
    case 0x8032B898u: /* CARDGetResultCode(chan) */
        ret(ctx, (chan == 0 || chan == 1) ? card_result[chan] : CARD_RESULT_NOCARD);
        return true;
    case 0x8032B8C8u: { /* CARDFreeBlocks(chan, s32* bytesNotUsed, s32* filesNotUsed) */
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        int nfiles = 0;
        for (int i = 0; i < CARD_MAX_FILES; i++) nfiles += card_files[i].name[0] != 0;
        if (ctx->gpr[4]) gw32(ctx, ctx->gpr[4], (CARD_USER_BLOCKS - used_blocks()) * CARD_SECTOR);
        if (ctx->gpr[5]) gw32(ctx, ctx->gpr[5], (u32)(CARD_MAX_FILES - nfiles));
        if (card_fault_of(chan) == FAULT_FULL) {                         /* PSO_CARD_FAULT=full */
            if (ctx->gpr[4]) gw32(ctx, ctx->gpr[4], 0);
            if (ctx->gpr[5]) gw32(ctx, ctx->gpr[5], 0);
        }
        if (getenv("PSO_LOG_CARD"))
            printf("  [card] CARDFreeBlocks(%c) -> %u bytes, %d files free (lr=0x%08X)\n", 'A' + chan,
                   (CARD_USER_BLOCKS - used_blocks()) * CARD_SECTOR, CARD_MAX_FILES - nfiles, ctx->lr);
        ret(ctx, CARD_RESULT_READY);
        return true;
    }
    case 0x8032BA18u: /* CARDGetSectorSize(chan, u32* size) */
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        if (ctx->gpr[4]) gw32(ctx, ctx->gpr[4], CARD_SECTOR);
        ret(ctx, CARD_RESULT_READY);
        return true;
    case 0x80331484u: /* CARDGetSerialNo(chan, u64* serial) */
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        if (ctx->gpr[4]) {
            u8 serial[8];
            card_serial(serial);
            gw32(ctx, ctx->gpr[4], be32(serial));
            gw32(ctx, ctx->gpr[4] + 4, be32(serial + 4));
        }
        ret(ctx, CARD_RESULT_READY);
        return true;
    case 0x8032FBCCu: { /* CARDOpen(chan, name, CARDFileInfo*) */
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        gname(ctx, ctx->gpr[4], name);
        int slot = find_file(name);
        printf("  [card] CARDOpen(%c, \"%s\") -> %s\n", 'A' + chan, name, slot < 0 ? "NOFILE" : "ok");
        if (slot < 0) { ret(ctx, CARD_RESULT_NOFILE); return true; }
        fill_fileinfo(ctx, ctx->gpr[5], chan, slot);
        card_result[chan] = CARD_RESULT_READY;
        ret(ctx, CARD_RESULT_READY);
        return true;
    }
    case 0x803300F0u:   /* CARDCreate(chan, name, size, CARDFileInfo*) */
    case 0x8032FED0u: { /* CARDCreateAsync(chan, name, size, CARDFileInfo*, cb) */
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        gname(ctx, ctx->gpr[4], name);
        u32 size = ctx->gpr[5];
        s32 r = CARD_RESULT_READY;
        int slot = -1;
        if (strlen(name) > 32) r = CARD_RESULT_NAMETOOLONG;
        else if (find_file(name) >= 0) r = CARD_RESULT_EXIST;
        else if (card_fault_of(chan) == FAULT_FULL) r = CARD_RESULT_INSSPACE;   /* PSO_CARD_FAULT=full */
        else if ((size + CARD_SECTOR - 1) / CARD_SECTOR > CARD_USER_BLOCKS - used_blocks()) r = CARD_RESULT_INSSPACE;
        else {
            for (int i = 0; i < CARD_MAX_FILES && slot < 0; i++)
                if (!card_files[i].name[0]) slot = i;
            if (slot < 0) r = CARD_RESULT_NOENT;
        }
        if (r == CARD_RESULT_READY) {
            const u32 padded = (size + CARD_SECTOR - 1) / CARD_SECTOR * CARD_SECTOR;
            CardFile* cf = &card_files[slot];
            memset(cf, 0, sizeof *cf);
            strcpy(cf->name, name);
            cf->length = padded;
            make_header(cf->hdr, name, padded, card_now(), slot);
            gci_path(card_dir, name, cf->path, sizeof cf->path);
            FILE* f = fopen(cf->path, "wb");
            if (f) {
                static const u8 zero[CARD_SECTOR];
                fwrite(cf->hdr, 1, GCI_HEADER, f);
                for (u32 left = padded; left; ) { u32 n = left < CARD_SECTOR ? left : CARD_SECTOR; fwrite(zero, 1, n, f); left -= n; }
                fclose(f);
            }
            fill_fileinfo(ctx, ctx->gpr[6], chan, slot);
            mirror_to_b(slot, 0);
        }
        printf("  [card] CARDCreate(%c, \"%s\", 0x%X) -> %d\n", 'A' + chan, name, size, (int)r);
        card_result[chan] = r;
        ret(ctx, r);
        return true;
    }
    case 0x8032FD44u: /* CARDClose(CARDFileInfo*) */
        ret(ctx, CARD_RESULT_READY);
        return true;
    case 0x80330420u:   /* CARDReadAsync(fi, buf, len, offset, cb) */
    case 0x80330788u: { /* CARDWriteAsync(fi, buf, len, offset, cb) */
        u32 fi = ctx->gpr[3];
        chan = (s32)gr32(ctx, fi + 0) == 1 ? 1 : 0;      /* CARDFileInfo.chan, as CARDOpen / CARDCreate filled it */
        cur = &cards[chan];
        int slot = (int)gr32(ctx, fi + 4);
        if (getenv("PSO_LOG_CARD"))
            printf("  [card] %s(%c, \"%s\", buf=0x%08X, len=0x%X, off=0x%X)\n",
                   address == 0x80330788u ? "CARDWriteAsync" : "CARDReadAsync", 'A' + chan,
                   (slot >= 0 && slot < CARD_MAX_FILES) ? card_files[slot].name : "?",
                   ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
        io(ctx, address == 0x80330788u, slot, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
        if (address == 0x80330788u) mirror_to_b(slot, 0);
        card_result[chan] = CARD_RESULT_READY;
        ret(ctx, CARD_RESULT_READY);
        return true;
    }
    case 0x80330A50u:   /* CARDDelete(chan, name) */
    case 0x80330940u: { /* CARDDeleteAsync(chan, name, cb) */
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        gname(ctx, ctx->gpr[4], name);
        int slot = find_file(name);
        if (slot < 0) { card_result[chan] = CARD_RESULT_NOFILE; ret(ctx, CARD_RESULT_NOFILE); return true; }
        mirror_to_b(slot, 1);
        remove(card_files[slot].path);
        card_files[slot].name[0] = 0;
        card_result[chan] = CARD_RESULT_READY;
        ret(ctx, CARD_RESULT_READY);
        return true;
    }
    case 0x80330C90u: { /* CARDGetStatus(chan, fileNo, CARDStat*) */
        s32 slot = (s32)ctx->gpr[4];
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        if (slot < 0 || slot >= CARD_MAX_FILES || !card_files[slot].name[0]) { ret(ctx, CARD_RESULT_NOFILE); return true; }
        u8* st = gptr(ctx, ctx->gpr[5], CARD_STAT_SIZE);
        if (st) build_stat(&card_files[slot], st);
        ret(ctx, CARD_RESULT_READY);
        return true;
    }
    case 0x80330F30u:   /* CARDSetStatus(chan, fileNo, CARDStat*) */
    case 0x80330DBCu: { /* CARDSetStatusAsync */
        s32 slot = (s32)ctx->gpr[4];
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        if (slot < 0 || slot >= CARD_MAX_FILES || !card_files[slot].name[0]) { ret(ctx, CARD_RESULT_NOFILE); return true; }
        u8* st = gptr(ctx, ctx->gpr[5], CARD_STAT_SIZE);
        if (st) {
            u8* h = card_files[slot].hdr;
            /* the game leaves the game code / maker of the stat empty (the SDK takes them from the disc): keep ours */
            if (pso_canonical_guest_game_code()) memcpy(h + 0x00, disc_code, 4);
            else if (st[0x28] || st[0x29] || st[0x2A] || st[0x2B]) memcpy(h + 0x00, st + 0x28, 4);
            if (st[0x2C] || st[0x2D]) memcpy(h + 0x04, st + 0x2C, 2);
            h[0x07] = st[0x2E];
            put32(h + 0x2C, be32(st + 0x30));
            put16(h + 0x30, be16(st + 0x34));
            put16(h + 0x32, be16(st + 0x36));
            put32(h + 0x3C, be32(st + 0x38));
            if (be32(st + 0x24)) put32(h + 0x28, be32(st + 0x24));
            write_header(&card_files[slot]);
            mirror_to_b(slot, 0);
        }
        card_result[chan] = CARD_RESULT_READY;
        ret(ctx, CARD_RESULT_READY);
        return true;
    }
    case 0x8032F904u: /* CARDFormatAsync(chan, cb) */
        if (!chan_ok(chan)) { ret(ctx, CARD_RESULT_NOCARD); return true; }
        if (card_fault_of(chan) == FAULT_BROKEN || card_fault_of(chan) == FAULT_ENCODING) {
            printf("pso_recomp: PSO_CARD_FAULT: slot %c formatted - fault cleared\n", chan ? 'B' : 'A');
            card_fault[chan] = FAULT_NONE;
        }
        for (int i = 0; i < CARD_MAX_FILES; i++) {
            if (!card_files[i].name[0]) continue;
            remove(card_files[i].path);
            card_files[i].name[0] = 0;
        }
        card_result[chan] = CARD_RESULT_READY;
        ret(ctx, CARD_RESULT_READY);
        return true;
    default:
        return false;
    }
}

#include "clip_io.h"
int host_card_clip_state(FILE* f,int reading,const char* dir) {
    if(!card_enabled() || !clip_section(f,reading,"CCL1",sizeof(cards[0].files))) return 0;
    int current=cur==&cards[1];CLIP_IO(current);
    if(current<0 || current>1) return 0;
    CLIP_IO(card_result); CLIP_IO(mirror_b);
    for(int ch=0;ch<2;ch++) {
        int present=cards[ch].present;CLIP_IO(present);
        char target[1024];snprintf(target,sizeof target,"%s/card%s_start",dir,ch ? "_b" : "");
        if(!reading) card_mkdir(target);
        for(int i=0;i<CARD_MAX_FILES;i++) {
            CardFile cf=cards[ch].files[i]; char leaf[512]={0};
            if(!reading && cf.name[0]) {
                const char* p=strrchr(cf.path,'/');const char* q=strrchr(cf.path,'\\');
                if(q && (!p || q>p)) p=q;
                snprintf(leaf,sizeof leaf,"%s",p ? p+1 : cf.path);
                char dst[1600];snprintf(dst,sizeof dst,"%s/%s",target,leaf);
                if(!copy_file(cf.path,dst)) return 0;
            }
            memset(cf.path,0,sizeof cf.path); CLIP_IO(cf); CLIP_IO(leaf);
            if(reading) {
                if(!memchr(leaf,0,sizeof leaf) || strchr(leaf,'/') || strchr(leaf,'\\') || strstr(leaf,"..")) return 0;
                cards[ch].files[i]=cf;
                if(cf.name[0]) {
                    const char* d=getenv(ch ? "PSO_HOST_CARD_B" : "PSO_HOST_CARD");
                    if(!d || snprintf(cards[ch].files[i].path,sizeof cf.path,"%s/%s",d,leaf)>=(int)sizeof cf.path) return 0;
                }
            }
        }
        if(reading) cards[ch].present=present;
    }
    cur=&cards[current];return 1;
}
