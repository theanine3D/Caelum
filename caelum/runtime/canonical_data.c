#include "canonical_data.h"
#include "pso_build.h"
#include "../core/pso_prs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { u32 address, offset, size; } CanonicalCopy;
typedef struct { u32 address, value; } CanonicalWord;
typedef struct { u32 address, size; } CanonicalRange;
#include "canonical_usa.inc"
#include "canonical_jpn.inc"

typedef struct {
    int region;
    const CanonicalCopy* copies; size_t copy_count;
    const CanonicalWord* words; size_t word_count;
    const CanonicalRange* diagnostics; size_t diagnostic_count;
    u32 font_offset, font_size, decoded_font_size;
} CanonicalRecipe;
#define COUNT_OF(a) (sizeof(a)/sizeof((a)[0]))
static const CanonicalRecipe recipes[] = {
    {PSO_BUILD_NTSC, usa_copies, COUNT_OF(usa_copies), canonical_words, COUNT_OF(canonical_words),
     pc_diagnostics, COUNT_OF(pc_diagnostics), USA_ERROR_FONT_OFFSET, USA_ERROR_FONT_SIZE, ERROR_FONT_DECODED_SIZE},
    {PSO_BUILD_JPN, jpn_copies, COUNT_OF(jpn_copies), jpn_words, COUNT_OF(jpn_words),
     jpn_diagnostics, COUNT_OF(jpn_diagnostics), JPN_ERROR_FONT_OFFSET, JPN_ERROR_FONT_SIZE, JPN_ERROR_FONT_DECODED_SIZE}
};

static int source_region;
static u8* error_font;
static u32 error_font_size;

extern u32 host_guest_call(CPUState*, u32, int, const u32*);
extern void port_Lang_ResolveFromSave(CPUState*);

static int ram_range(const CPUState* ctx, u32 address, size_t size) {
    return ctx && ctx->ram && address >= GC_RAM_BASE &&
           (u64)(address - GC_RAM_BASE) + size <= ctx->ram_size;
}

/* ggtable has the same source animation data in USA/Japan, in both languages.
 * The extra nodes shift PAL clip and hook IDs. Keep source cells/tracks/images;
 * reorder only the element index ABI and its nested timeline references. */
static unsigned ggtable_source_index(unsigned i) {
    if (i < 0x294) return i;
    if (i < 0x296) return i + 1;
    if (i < 0x29A) return i + 2;
    if (i < 0x385) return i + 3;
    if (i < 0x40B) return i + 10;
    if (i < 0x40D) return i + 13;
    if (i == 0x40D) return 0x415;
    if (i == 0x40E) return 0x417;
    if (i == 0x40F) return 0x41A;
    return i + 15;
}

int pso_canonical_ae_normalize(CPUState* ctx, u32 address) {
    enum { BYTES = 124644, ELEMENTS = 0xD5D8, COUNT = 1150, SOURCE_COUNT = 1165, STRIDE = 0x3C };
    if (!ram_range(ctx, address, 8)) return -1;
    /* Canonical whole-file mods and other PAE packages retain their own layout. */
    if (mem_read32(ctx, address) != 8 || mem_read32(ctx, address + 4) != ELEMENTS) return 0;
    if (!ram_range(ctx, address, BYTES)) return -1;
    u8* base = ctx->ram + (address - GC_RAM_BASE);
    uint64_t hash = UINT64_C(0xCBF29CE484222325);
    for (unsigned i = 0; i < BYTES; i++) hash = (hash ^ base[i]) * UINT64_C(0x100000001B3);
    if (hash == UINT64_C(0xD22D4152344E2167)) return 1; /* Dispatcher + in-chunk entry are idempotent. */
    if (hash != UINT64_C(0x97E3478C48D146B5)) return -1;
    u8* canonical = (u8*)malloc(COUNT * STRIDE);
    if (!canonical) return -1;
    int inverse[SOURCE_COUNT];
    for (unsigned i = 0; i < SOURCE_COUNT; i++) inverse[i] = -1;
    for (unsigned i = 0; i < COUNT; i++) inverse[ggtable_source_index(i)] = (int)i;
    /* Build and validate the entire result before changing guest RAM. */
    for (unsigned i = 0; i < COUNT; i++) {
        const u8* src = base + ELEMENTS + ggtable_source_index(i) * STRIDE;
        u8* dst = canonical + i * STRIDE;
        memcpy(dst, src, STRIDE);
        if (((unsigned)src[0] << 8 | src[1]) == 2) {
            unsigned target = (unsigned)src[2] << 8 | src[3];
            if (target >= SOURCE_COUNT || inverse[target] < 0) { free(canonical); return -1; }
            dst[2] = (u8)((unsigned)inverse[target] >> 8);
            dst[3] = (u8)inverse[target];
        }
    }
    memcpy(base + ELEMENTS, canonical, COUNT * STRIDE);
    free(canonical);
    printf("[canonical] ggtable: source animation indices -> PAL; source cells/tracks/textures preserved\n");
    return 1;
}

void pso_canonical_reset(void) {
    source_region = PSO_BUILD_NONE;
    free(error_font);
    error_font = NULL;
    error_font_size = 0;
}

int pso_canonical_active(void) { return source_region != PSO_BUILD_NONE; }
const PsoSourceProfile* pso_canonical_profile(void) {
    return pso_source_profile_for_region(source_region ? source_region : PSO_BUILD_PAL);
}
const char* pso_canonical_guest_game_code(void) { return source_region ? "GPSP" : NULL; }
const char* pso_canonical_asset_alias(const char* name) {
    if (!source_region || !name) return NULL;
    if (_stricmp(name, "title_ae_e.pae") == 0 || _stricmp(name, "title_ae_j.pae") == 0)
        return "title_ae.pae";
    /* Japan ships the card editor only under its language-neutral filename.
     * Exact disc/mod paths win before this fallback is consulted. */
    if (source_region == PSO_BUILD_JPN && _stricmp(name, "deck_edit_sub_select_card_j.pae") == 0)
        return "deck_edit_sub_select_card.pae";
    if (source_region == PSO_BUILD_JPN && _stricmp(name, "ae_icon_deckinfo_sub_j.pae") == 0)
        return "ae_icon_deckinfo_sub.pae";
    return NULL;
}

/* Japan's language-neutral card-selection package is an earlier layout of PAL's _e/_j ones:
 * group 16 lacks its final text box and the eight trailing text groups (44-51) are absent, so
 * every element after group 16 sits one slot early for PAL's layer, clip and hook IDs (the
 * card grid gains a row; the background tiles and footer stop drawing). Rebuild it in PAL's
 * element layout: the source cells, tracks and textures are kept, the missing elements become
 * empty text boxes of PAL's sizes, and sub-clip references past the insert move up one slot.
 * Returns a malloc'd uncompressed package, or NULL when `name`/`file` is not that package. */
static u32 be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void wbe32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

#include "canonical_pae_relayout.h"

/* Element relayout (2026-11-29, play_1129_163913.q1: Japan's results screens - black backgrounds, the SELECT PACK
 * phrase down to one character, rows mixed up). A .pae holds three sections: animation (cells and position records,
 * then the element table: 0x3C-byte slots, a zero-type slot ends each group, two end the table), names, textures.
 * Each element carries its own position record (+0x24) and track pointers (+0x28, +0x30), so slots can move; a
 * reference element (type 2) names a group by its first slot. The output table follows the recipe; references are
 * renumbered to their group's new first slot; new elements get position records after the table; the animation
 * section grows and the later sections move with it (header +0x10 / +0x14 / +0x1C). */
int pso_canonical_relayout_wanted(const char* name) {
    /* any non-PAL source (Japan 2026-11-29, USA 2026-11-30): each recipe is pinned to its disc by the exact source bytes */
    if (!source_region || source_region == PSO_BUILD_PAL || !name) return 0;
    for (size_t i = 0; i < sizeof kPaeRelayouts / sizeof kPaeRelayouts[0]; i++)
        if (_stricmp(name, kPaeRelayouts[i].name) == 0) return 1;
    return 0;
}

static u8* pso_canonical_pae_relayout(const char* name, const u8* file, u32 size, u32* out_size) {
    enum { STRIDE = 0x3C, RECORD = 0x18, MAX_GROUPS = 512 };
    const PaeRelayout* r = NULL;
    if (!source_region || source_region == PSO_BUILD_PAL || !name || !file) return NULL;
    for (size_t i = 0; i < sizeof kPaeRelayouts / sizeof kPaeRelayouts[0]; i++)
        if (_stricmp(name, kPaeRelayouts[i].name) == 0) r = &kPaeRelayouts[i];
    if (!r || size != r->file_size || (be32(file) & 1u) == 0 || be32(file + 4) != r->decoded ||
        be32(file + 0xC) != 0 || be32(file + 0x10) != r->sec1 || be32(file + 0x14) != r->sec1) return NULL;
    u8* src = (u8*)malloc(r->decoded);
    u32 consumed = 0;
    if (!src) return NULL;
    uint64_t hash = UINT64_C(0xCBF29CE484222325);
    if (pso_prs_decompress(file + 0x20, size - 0x20, src, r->decoded, &consumed) == r->decoded)
        for (u32 i = 0; i < r->decoded; i++) hash = (hash ^ src[i]) * UINT64_C(0x100000001B3);
    if (hash != r->hash || be32(src + 4) != r->table) { free(src); return NULL; }
    /* Japan's groups: first slot -> group index */
    const u32 jslots = (r->sec1 - r->table) / STRIDE;
    static s16 jgroup_of[4096];
    u32 out_first[MAX_GROUPS], groups = 0;
    if (jslots > 4096) { free(src); return NULL; }
    memset(jgroup_of, 0xFF, sizeof jgroup_of);
    {
        u32 g = 0, first = 0;
        for (u32 i = 0; i < jslots; i++) {
            if (src[r->table + i * STRIDE] == 0 && src[r->table + i * STRIDE + 1] == 0) {
                if (i == first) break;   /* the table end */
                jgroup_of[first] = (s16)g++; first = i + 1;
            }
        }
    }
    /* the output groups' first slots */
    {
        u32 slot = 0, first = 0;
        for (u32 k = 0; k < r->slot_count; k++, slot++)
            if (r->slots[k] == -1) { if (groups < MAX_GROUPS) out_first[groups++] = first; first = slot + 1; }
    }
    const u32 table_bytes = (r->slot_count + 1) * STRIDE, records = r->new_count * RECORD;
    const u32 sec1 = r->table + table_bytes + records, grow = sec1 - r->sec1;
    const u32 total = 0x20 + r->decoded + grow;
    u8* out = (u8*)calloc(1, total);
    if (!out) { free(src); return NULL; }
    u8* a = out + 0x20;
    memcpy(a, src, r->table);
    for (u32 k = 0; k < r->slot_count; k++) {
        u8* e = a + r->table + k * STRIDE;
        const s16 c = r->slots[k];
        if (c == -1) continue;   /* group end: an all-zero slot */
        if (c >= 0) {
            if ((u32)c >= jslots) { free(src); free(out); return NULL; }
            memcpy(e, src + r->table + (u32)c * STRIDE, STRIDE);
            if ((e[0] << 8 | e[1]) == 2) {   /* reference: its group's first slot in the new table */
                const u32 target = (u32)(e[2] << 8 | e[3]);
                const s16 g = target < 4096 ? jgroup_of[target] : -1;
                if (g < 0 || (u32)g >= groups) { free(src); free(out); return NULL; }
                e[2] = (u8)(out_first[g] >> 8); e[3] = (u8)out_first[g];
            }
        } else {
            const u32 n = (u32)(-2 - c), rec = r->table + table_bytes + n * RECORD;
            if (n >= r->new_count) { free(src); free(out); return NULL; }
            memcpy(e, r->news[n], STRIDE);
            wbe32(e + 0x24, rec);
            if ((e[0] << 8 | e[1]) == 2 && (e[2] & 0x80)) {   /* a reference to an added group: output group index */
                const u32 g = (u32)((e[2] & 0x7F) << 8 | e[3]);
                if (g >= groups) { free(src); free(out); return NULL; }
                e[2] = (u8)(out_first[g] >> 8); e[3] = (u8)out_first[g];
            }
            u32 fx, fy;
            memcpy(&fx, &r->news_pos[n][0], 4); memcpy(&fy, &r->news_pos[n][1], 4);
            wbe32(a + rec + 4, fx); wbe32(a + rec + 8, fy); wbe32(a + rec + 0xC, 0xBF800000u);   /* -1.0, as the source's */
        }
    }
    memcpy(a + sec1, src + r->sec1, r->decoded - r->sec1);
    memcpy(out, file, 0x20);
    wbe32(out, be32(file) & ~1u);   /* uncompressed */
    wbe32(out + 4, r->decoded + grow);
    wbe32(out + 0x10, sec1);
    wbe32(out + 0x14, sec1);
    wbe32(out + 0x1C, be32(file + 0x1C) + grow);
    free(src);
    *out_size = total;
    {   /* PSO_CANONICAL_PAE_DUMP=<file> (test aid): the rebuilt package's decoded data */
        const char* dump = getenv("PSO_CANONICAL_PAE_DUMP");
        FILE* f = dump ? fopen(dump, "wb") : NULL;
        if (f) { fwrite(out + 0x20, 1, total - 0x20, f); fclose(f); }
    }
    return out;
}

u8* pso_canonical_asset_rewrite(const char* name, const u8* file, u32 size, u32* out_size) {
    {
        u8* relaid = getenv("PSO_NO_CANONICAL_PAE") ? NULL : pso_canonical_pae_relayout(name, file, size, out_size);
        if (relaid) return relaid;
    }
    enum { FILE_SIZE = 216302, DECODED = 0x8E3D0, ANIM = 0x5DD4, TABLE = 0x1E50, STRIDE = 0x3C,
           INSERT = 72, TRAILING = 8 };
    static const u32 trailing_w[TRAILING] = {0x42C80000u, 0x43160000u, 0x42C80000u, 0x43160000u,
                                             0x42C80000u, 0x42C80000u, 0x43200000u, 0x42C80000u};
    if (getenv("PSO_NO_CANONICAL_PAE")) return NULL;   /* test aid: serve Japan's package as it is (A/B) */
    if (source_region != PSO_BUILD_JPN || !name || !file ||
        _stricmp(name, "deck_edit_sub_select_card_j.pae") != 0 || size != FILE_SIZE ||
        be32(file) != 0x00010001u || be32(file + 4) != DECODED || be32(file + 0xC) != 0 ||
        be32(file + 0x10) != ANIM || be32(file + 0x14) != ANIM) return NULL;
    u8* src = (u8*)malloc(DECODED);
    u32 consumed = 0;
    if (!src) return NULL;
    uint64_t hash = UINT64_C(0xCBF29CE484222325);
    if (pso_prs_decompress(file + 0x20, size - 0x20, src, DECODED, &consumed) == DECODED)
        for (unsigned i = 0; i < DECODED; i++) hash = (hash ^ src[i]) * UINT64_C(0x100000001B3);
    if (hash != UINT64_C(0x2BAC4040D4B76406) || be32(src + 4) != TABLE) { free(src); return NULL; }
    const u32 slots = (ANIM - TABLE) / STRIDE, added = 1 + TRAILING * 2, grow = added * STRIDE;
    const u32 total = 0x20 + DECODED + grow;
    u8* out = (u8*)calloc(1, total);
    if (!out) { free(src); return NULL; }
    u8* a = out + 0x20;
    memcpy(a, src, TABLE);
    u8* e = a + TABLE;
    for (u32 i = 0; i < slots - 1; i++) {   /* the final terminator is written after the extra groups */
        if (i == INSERT) {   /* group 16's seventh box, 280 x 18 */
            wbe32(e, 0x00030000u); wbe32(e + 4, 0x00080000u); wbe32(e + 8, 0x438C0000u);
            wbe32(e + 0xC, 0x41900000u); wbe32(e + 0x10, 0x3F800000u); wbe32(e + 0x1C, 0x40000000u);
            e += STRIDE;
        }
        memcpy(e, src + TABLE + i * STRIDE, STRIDE);
        if ((e[0] << 8 | e[1]) == 2 && (e[2] << 8 | e[3]) >= INSERT) {
            const unsigned t = (e[2] << 8 | e[3]) + 1;
            e[2] = (u8)(t >> 8); e[3] = (u8)t;
        }
        e += STRIDE;
    }
    for (u32 g = 0; g < TRAILING; g++) {   /* groups 44-51: one text box each, then the group end */
        wbe32(e, 0x00030000u); wbe32(e + 4, 0x00080000u); wbe32(e + 8, trailing_w[g]);
        wbe32(e + 0xC, 0x41900000u); wbe32(e + 0x10, 0x3F800000u); wbe32(e + 0x1C, g < 4 ? 0x41A00000u : 0x41200000u);
        e += STRIDE * 2;
    }
    e += STRIDE;   /* table end */
    {
        /* Footer labels (2026-11-29, play_1129_161303.q2: the View/Browse Card footer showed only its A label). PAL code
         * writes the footer labels into the text boxes of groups 44-51 (slots 0x10F-0x11D) and PAL's footer groups draw
         * them through sub-clip references; Japan's footers hold plain text boxes there instead, which nothing writes.
         * Here those boxes become PAL's references (type 2 + slot), at Japan's own label positions (each element keeps
         * the position record its label had: +0x24), and the View Card footer (group 25) gets PAL's order, its X
         * button first. Slot numbers are the rebuilt table's (= PAL's): Japan's slot + 1 from 72 on. Only the
         * references take PAL's widths; Japan's other text boxes keep theirs (PAL's wider boxes moved the right-aligned
         * card count past the screen edge). Sprites keep Japan's cells and sizes. */
        u8* const t = a + TABLE;
#define SLOT(i) (t + (u32)(i) * STRIDE)
        /* a text box -> reference to label slot `id`, width w; `rec` = the position record (element +0x24) it takes */
        #define TO_REF(slot, id, w, rec) do { u8* r_ = SLOT(slot); wbe32(r_, 0x00020000u | (id)); wbe32(r_ + 4, 0); \
            wbe32(r_ + 8, (w)); wbe32(r_ + 0x24, (rec)); } while (0)
        /* card selection footers (groups 23 / 24): Japan's two boxes sit at x 190 / 46, PAL's labels at 46 / 185 */
        for (unsigned f = 0; f < 2; f++) {
            const unsigned s7 = f ? 177 : 167, id = f ? 0x113u : 0x10Fu;
            const u32 rec7 = be32(SLOT(s7) + 0x24), rec8 = be32(SLOT(s7 + 1) + 0x24);
            TO_REF(s7, id, 0x42C80000u, rec8);           /* first label (x 46) */
            TO_REF(s7 + 1, id + 2, 0x43160000u, rec7);   /* second label (x 190) */
        }
        /* View Card footer (group 25, slots 186-190): Japan A / B / R labels, X button, X label */
        {
            u8 xbutton[STRIDE];
            const u32 ra = be32(SLOT(186) + 0x24), rb = be32(SLOT(187) + 0x24), rr = be32(SLOT(188) + 0x24),
                      rx = be32(SLOT(190) + 0x24);
            memcpy(xbutton, SLOT(189), STRIDE);
            memcpy(SLOT(186), xbutton, STRIDE);                  /* X button first, with its own position */
            memcpy(SLOT(187), SLOT(190), STRIDE);                /* a text box to turn into the references */
            memcpy(SLOT(188), SLOT(190), STRIDE);
            memcpy(SLOT(189), SLOT(190), STRIDE);
            TO_REF(187, 0x117u, 0x42C80000u, ra);
            TO_REF(188, 0x119u, 0x42C80000u, rb);
            TO_REF(189, 0x11Bu, 0x43200000u, rr);
            TO_REF(190, 0x11Du, 0x42C80000u, rx);
        }
        #undef TO_REF
#undef SLOT
    }
    memcpy(e, src + ANIM, DECODED - ANIM);
    memcpy(out, file, 0x20);
    wbe32(out, 0x00010000u);   /* uncompressed */
    wbe32(out + 4, DECODED + grow);
    wbe32(out + 0x10, ANIM + grow);
    wbe32(out + 0x14, ANIM + grow);
    wbe32(out + 0x1C, be32(file + 0x1C) + grow);
    free(src);
    *out_size = total;
    {   /* PSO_CANONICAL_PAE_DUMP=<file> (test aid): the rebuilt package's decoded data, for offline checks */
        const char* dump = getenv("PSO_CANONICAL_PAE_DUMP");
        FILE* f = dump ? fopen(dump, "wb") : NULL;
        if (f) { fwrite(out + 0x20, 1, total - 0x20, f); fclose(f); }
    }
    return out;
}

u32 pso_canonical_load(CPUState* ctx, const u8* file, size_t size) {
    static const CanonicalRange data_ranges[] = {
        {0x8000E5C0u, 0x60u}, {0x8000E620u, 0x60u},
        {0x803E63A0u, 0x140u}, {0x803E64E0u, 0x20u},
        {0x803E6500u, 0x4DF00u}, {0x80434400u, 0x62020u},
        {0x80579F20u, 0x2120u}, {0x8057F340u, 0x6320u}
    };
    u8* font;
    u32 consumed = 0;
    int region = file ? pso_build_from_dol(file, size) : PSO_BUILD_NONE;
    const CanonicalRecipe* recipe = NULL;
    for (size_t i=0; i<COUNT_OF(recipes); i++)
        if (recipes[i].region==region) recipe=&recipes[i];
    if (!recipe ||
        !ram_range(ctx, 0x8000C000u, 0x805856A4u - 0x8000C000u)) return 0;
    /* All validation, including asset decoding, precedes any guest RAM mutation. */
    for (size_t i = 0; i < recipe->copy_count; i++) {
        const CanonicalCopy* c = &recipe->copies[i];
        if ((u64)c->offset + c->size > size || !ram_range(ctx, c->address, c->size)) return 0;
    }
    for (size_t i = 0; i < recipe->word_count; i++)
        if (!ram_range(ctx, recipe->words[i].address, 4)) return 0;
    for (size_t i = 0; i < recipe->diagnostic_count; i++)
        if (!ram_range(ctx, recipe->diagnostics[i].address, recipe->diagnostics[i].size)) return 0;
    if ((u64)recipe->font_offset + recipe->font_size > size) return 0;
    font = (u8*)malloc(recipe->decoded_font_size);
    if (!font) return 0;
    if (pso_prs_decompress(file + recipe->font_offset, recipe->font_size, font,
                           recipe->decoded_font_size, &consumed) != recipe->decoded_font_size ||
        consumed != recipe->font_size) { free(font); return 0; }

    pso_canonical_reset();
    /* The DOL BSS envelope crosses initialized small-data sections. Zero before
     * importing them, matching a real loader rather than erasing them afterwards. */
    memset(ctx->ram + 0x00496420u, 0, 0xEF284u);
    for (size_t i = 0; i < sizeof data_ranges / sizeof data_ranges[0]; i++)
        memset(ctx->ram + (data_ranges[i].address - GC_RAM_BASE), 0, data_ranges[i].size);
    for (size_t i = 0; i < recipe->copy_count; i++) {
        const CanonicalCopy* c = &recipe->copies[i];
        memcpy(ctx->ram + (c->address - GC_RAM_BASE), file + c->offset, c->size);
    }
    for (size_t i = 0; i < recipe->word_count; i++) {
        const CanonicalWord* w = &recipe->words[i];
        mem_write32(ctx, w->address, w->value);
    }
    /* Source retail console-only diagnostics missing in this release become
     * PC-owned text. They are explicitly classified, not guessed byte patches. */
    for (size_t i = 0; i < recipe->diagnostic_count; i++) {
        const CanonicalRange* r = &recipe->diagnostics[i];
        char* dst = (char*)ctx->ram + (r->address - GC_RAM_BASE);
        const char* message = "Game data error.";
        memset(dst, 0, r->size);
        snprintf(dst, r->size, "%s", r->size > strlen(message) ? message : "Error");
    }
    error_font = font;
    error_font_size = recipe->decoded_font_size;
    source_region = region;
    fprintf(stderr, "[canonical] source %s rev0 -> PAL execution ABI; %u copies, %u structural initializers; source error-font asset %u bytes\n",
            pso_canonical_profile()->disc_id, (unsigned)recipe->copy_count,
            (unsigned)recipe->word_count, error_font_size);
    return 0x8000C054u;
}

/* PAL moved these six lobby labels into text collection 2. Earlier discs keep
 * them in executable data, leaving the collection six entries shorter. Extend
 * only the pointer ABI before normal PR3 relocation. The record owns the new
 * allocation, so language reload, teardown and snapshots need no host state. */
static int canonical_text_archive(CPUState* ctx) {
    const u32 name=ctx->gpr[3], data=ctx->gpr[4], reloc=ctx->gpr[6];
    if (!ram_range(ctx,name,16)) return 0;
    const char* text=(const char*)ctx->ram+(name-GC_RAM_BASE);
    if (strncmp(text,"TextEnglish",16) && strncmp(text,"TextJapanese",16)) return 0;
    if (!ram_range(ctx,reloc,0x20)) return -1;
    const u32 root=mem_read32(ctx,reloc+0x10);
    if (root<8 || root>1024*1024 || !ram_range(ctx,data,root+8)) return -1;
    const u32 groups=mem_read32(ctx,data+root+4);
    if (groups>root || root-groups!=53*4) return -1;
    const u32 start=mem_read32(ctx,data+groups+2*4);
    const u32 stop=mem_read32(ctx,data+groups+3*4);
    // Canonical whole-file mods and an already extended archive stay untouched.
    if (start>stop || stop-start!=485*4) return 0;
    if (stop>groups) return -1;
    for (unsigned i=0;i<485;i++)
        if (mem_read32(ctx,data+start+i*4)>=start) return -1;
    static const char* labels[]={"WIN","/LOSE","CLvONLINE","CLvOFFLINE","W:"," D:"};
    u32 size=root+8+491*4;
    for (unsigned i=0;i<6;i++) size+=(u32)strlen(labels[i])+1;
    const u32 args[]={size};
    const u32 expanded=host_guest_call(ctx,0x8002C6BCu,1,args);
    if (!expanded || !ram_range(ctx,expanded,size)) return -1;
    memcpy(ctx->ram+(expanded-GC_RAM_BASE),ctx->ram+(data-GC_RAM_BASE),root+8);
    const u32 table=expanded+root+8;
    // Appended pointers are absolute: the original PR3 list does not visit them.
    for (unsigned i=0;i<485;i++)
        mem_write32(ctx,table+i*4,expanded+mem_read32(ctx,data+start+i*4));
    u32 cursor=table+491*4;
    for (unsigned i=0;i<6;i++) {
        const size_t length=strlen(labels[i])+1;
        mem_write32(ctx,table+(485+i)*4,cursor);
        memcpy(ctx->ram+(cursor-GC_RAM_BASE),labels[i],length);
        cursor+=(u32)length;
    }
    // This existing directory pointer IS visited by the original relocation list.
    mem_write32(ctx,expanded+groups+2*4,root+8);
    const u32 release[]={data};host_guest_call(ctx,0x8002C674u,1,release);
    ctx->gpr[4]=expanded;
    printf("[canonical] %s: added six PAL lobby label slots; source text preserved\n",text);
    return 1;
}

/* PSO3_Lang_ResolveFromSave: the game's own language setting is the s8 at system state +7 (the
 * memory-card system file, written by Options > Language through PSO3_TWindowOptionCtrl_ApplyLanguage)
 * and the active language word r13-0x5A04 (0x8057C51C). IDs: JP=0 EN=1 DE=2 FR=3 ES=4.
 * PSO_LANGUAGE (the launcher's [general] language, set by launcher_boot.c) forces it when the source
 * disc has that language; otherwise the save's own choice stays. Runs for every region. */
static int forced_language(void) {
    static const char* codes[5] = {"ja", "en", "de", "fr", "es"};
    const char* v = getenv("PSO_LANGUAGE");
    if (!v || !v[0]) return -1;
    for (int i = 0; i < 5; i++)
        if ((v[0] | 32) == codes[i][0] && (v[1] | 32) == codes[i][1]) return i;
    return -1;
}

/* The launcher's language holds until the player picks one in the game's own Options > Language
 * (PSO3_TWindowOptionCtrl_*, 0x80171000-0x80172400): every resolve, and every other Lang_Switch -
 * notably the one that applies the system file once the memory card is read - gets the forced ID. */
static int user_chose, forced_logged;

static int force_now(const PsoSourceProfile* profile) {
    const int forced = user_chose ? -1 : forced_language();
    return forced >= 0 && pso_source_language_allowed(profile, forced) ? forced : -1;
}

static bool language_resolve_hook(CPUState* ctx) {
    const PsoSourceProfile* profile = pso_canonical_profile();
    port_Lang_ResolveFromSave(ctx);
    u32 value = mem_read32(ctx, 0x8057C51Cu);
    int resolved = pso_source_language_resolve(profile, (int)value);
    const int force = force_now(profile);
    if (force >= 0) resolved = force;
    if (value != (u32)resolved) {
        u32 state = host_guest_call(ctx, 0x8001B4B4u, 0, NULL);
        mem_write32(ctx, 0x8057C51Cu, (u32)resolved);
        if (state && ram_range(ctx, state + 7, 1)) mem_write8(ctx, state + 7, (u8)resolved);
    }
    if (!forced_logged && forced_language() >= 0) {
        forced_logged = 1;
        printf("[language] %s: save %d -> game %d (launcher %s%s)\n", profile ? profile->disc_id : "?", (int)(s32)value,
               resolved, getenv("PSO_LANGUAGE"), force >= 0 ? ", forced" : ", not on this disc: ignored");
    }
    ctx->pc = ctx->lr & ~3u;
    return true;
}

static int options_language_switch;
void pso_canonical_note_options_language_switch(void) { options_language_switch = 1; }

bool pso_canonical_language_entry_hidden(int language) {
    return source_region && !pso_source_language_allowed(pso_canonical_profile(), language);
}

bool pso_canonical_options_item_hidden(u32 id) {
    if (!source_region || id != 3) return false;
    const PsoSourceProfile* profile = pso_canonical_profile();
    return !profile->language_menu;
}

bool pso_canonical_call(CPUState* ctx, u32 address) {
    if (address == 0x8008DB80u && (source_region || force_now(pso_canonical_profile()) >= 0))
        return language_resolve_hook(ctx);
    if (address == 0x8008DA90u) {
        const int options = options_language_switch || (ctx->lr >= 0x80171000u && ctx->lr < 0x80172400u);
        options_language_switch = 0;
        const int force = options ? -1 : force_now(pso_canonical_profile());
        if (options) user_chose = 1;
        if (force >= 0 && (s32)ctx->gpr[3] != force) {
            printf("[language] Lang_Switch(%d) from %08X -> forced %d\n", (int)(s32)ctx->gpr[3], ctx->lr, force);
            ctx->gpr[3] = (u32)force;
        } else if ((s32)ctx->gpr[3] != (s32)mem_read32(ctx, 0x8057C51Cu))
            printf("[language] game switches language %d -> %d (lr %08X)\n", (int)(s32)mem_read32(ctx, 0x8057C51Cu),
                   (int)(s32)ctx->gpr[3], ctx->lr);
    }
    if (!source_region) return false;
    if (address==0x8004D104u) {
        const u32 name=ctx->gpr[3], size=ctx->gpr[5], reloc=ctx->gpr[6];
        const int result=canonical_text_archive(ctx);
        ctx->gpr[3]=name;ctx->gpr[5]=size;ctx->gpr[6]=reloc;
        if (result<0) {
            fprintf(stderr,"[canonical] invalid regional text archive\n");
            ctx->exception|=PPC_EXC_PROGRAM;return true;
        }
        return false;
    }
    if (address == 0x8024F890u && source_region == PSO_BUILD_JPN) {
        /* Old snapshots may have queried a missing localized filename: the
         * retail loader rounds size -1 to zero and waits with a zero-byte
         * allocation. Retry before registering any read into that buffer.
         * Fresh loads already have the correct size through the alias. */
        const u32 object = ctx->gpr[3];
        if (ram_range(ctx, object, 0x5C) && mem_read32(ctx, object + 0x2C) == 1 &&
            mem_read32(ctx, object + 0x30) == 0 && mem_read32(ctx, object + 0x34) == 0) {
            const char* name = (const char*)ctx->ram + object + 0x38 - GC_RAM_BASE;
            const u32 buffer = mem_read32(ctx, object + 0x58);
            if (memchr(name, 0, 0x20) && pso_canonical_asset_alias(name) &&
                buffer >= GC_RAM_BASE + 0x20 && ram_range(ctx, buffer - 0x20, 0x20) &&
                mem_read32(ctx, buffer - 0x18) == 0x20) {
                const u32 args[] = {buffer};
                host_guest_call(ctx, 0x8002C674u, 1, args);
                mem_write32(ctx, object + 0x58, 0);
                mem_write32(ctx, object + 0x2C, 0);
                ctx->gpr[3] = object;
                printf("[canonical] retrying unresolved Japan animation %s\n", name);
            }
        }
        return false;
    }
    if (address == 0x8024FE0Cu) {
        if (pso_canonical_ae_normalize(ctx, ctx->gpr[3]) < 0) {
            fprintf(stderr, "[canonical] unrecognized or invalid ggtable animation data\n");
            ctx->exception |= PPC_EXC_PROGRAM;
            return true;
        }
        return false; /* Continue through the same PAL relocation function in either execution mode. */
    }
    const PsoSourceProfile* profile = pso_canonical_profile();
    if (address == 0x80153508u && ctx->lr >= 0x80171DC4u && ctx->lr < 0x80171EA4u &&
        pso_canonical_language_entry_hidden((int)ctx->gpr[5])) {
        /* The PAL language-window builder passes canonical language IDs to this
         * entry constructor. Skip unavailable entries without renumbering IDs. */
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    if (address == 0x8016C62Cu && ctx->lr >= 0x80171EA4u && ctx->lr < 0x80171FD8u &&
        pso_canonical_options_item_hidden(ctx->gpr[6])) {
        /* AddItem IDs are controller states, not label indices: state3 opens
         * CreateLanguageWindow; state7 opens the sound output-mode window. */
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    if (address == 0x8008DA90u) {
        /* Retail direct calls (Options and system settings) are in other chunks.
         * Clamp before the shared body releases/reloads any language resources. */
        ctx->gpr[3] = (u32)pso_source_language_resolve(profile, (s8)ctx->gpr[3]);
        return false;
    }
    if (address == 0x8004B1CCu && ctx->gpr[3] == 0x804391E0u) {
        /* Source PRS data may be larger than the old PAL slot. Preserve the resource's
         * canonical identity, and deliver its source-owned image at decode time. */
        if (!error_font || !ram_range(ctx, ctx->gpr[4], error_font_size)) {
            fprintf(stderr, "[canonical] invalid error-font destination\n");
            ctx->exception |= PPC_EXC_PROGRAM;
            return true;
        }
        memcpy(ctx->ram + (ctx->gpr[4] - GC_RAM_BASE), error_font, error_font_size);
        ctx->gpr[3] = error_font_size;
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    return false;
}
