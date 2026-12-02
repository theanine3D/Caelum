/* com_deck_ext.h - COM decks from a modpack: caelum_com_decks.txt (pso_ep3_caelum_com_decks_plan.md). The decks a
 * player picks for a COM seat in Free Battle and at online battle tables, changed, hidden and added beyond the game's
 * limits. Included in host.c after story_char.h (sc_list_count / sc_list_card) and music_ext.h (music_ext_encode,
 * music_ext_float).
 *
 * caelum_com_decks.txt, written by the Caelum Modkit (Battles tab, Edit COM Decks…; com_decks.py), '#' comments:
 *     deck <number> sc=<card> ai=<personality> unlock=<always|flag> cards=<30 card ids, comma-separated> [name=<text>]
 *     hide <number>
 *   number 0..179 replaces that stock deck (all fields; without name= its own name stays), 180..511 adds a deck;
 *   unlock=always lists the deck from the start, a flag 0..179 when that flag is set; the name is UTF-8 (shown in
 *   Latin-1, or Shift-JIS on a Japanese game), up to 24 bytes in the game's encoding (the deck packet copies 0x19).
 *
 * How the game lists them (PAL, traced 2026-11-20):
 *   - The table: 180 records of 0x70 at 0x80425360 (count word r2-0x3268 = 0x805840D8): +0x00 u32 name (text group
 *     0x34 id, PSO3_Text_GetGroup34Safe 802E27E8 answers ids 0..0xB6), +0x04 Story Character + 30 cards (u16), +0x68
 *     AI personality (byte), +0x6A u16 level, +0x6C u32 unlock flag.
 *   - PSO3_CardWheel_ResetAndRank 8028C640 (called through a vtable) clears the menu's 24 folders (+0x16C, 24 x 0x64)
 *     and, for each record, asks PSO3_Deck_Validate (thunk 8028FBBC: save +0xD4, online 1, cards rec+4, 31) and the
 *     unlock flag (thunk 802CB3EC); an unlocked deck whose result lacks 0x100000 (character not owned) goes into the
 *     folder PSO3_CardWheel_FindRank 802878C8 (sc, 0x18) gives it, through PSO3_List_AppendTriple 8028FB10 (folder =
 *     {u16 sc, s16 count, 12 x {u32 deck, u32 result}}; a 13th deck is dropped). Menu flags +0xAD4 & 3 list everything.
 *     Non-empty folders are counted per page: +0xA0 folders 0..11 (Hunters), +0xA4 12..23 (Arkz), +0x9C both.
 *   - PSO3_TCardEntryMenu_StateSelectSource 8028EC98: row 4 / 5 = the Hunters / Arkz COM page (+0xD8 = 1 / 2, window
 *     capacity +0xDC = +0xA0 / +0xA4). PSO3_TWindow_RuleMenu_OpenAlt 8028D3C0 lists the page's non-empty folders (item
 *     id = folder index, kept in +0xC0 by StateSelectCharaFolder 8028EB50) with the character card's name.
 *   - PSO3_TWindow_RuleText_Open 8028CDA4: one row per deck of folder +0xC0 (any count, it scrolls), named through
 *     Text_GetGroup34Safe, greyed out when the result is not 0 / 0x80000. PSO3_Stage_SetRecordField 8028B8FC = the
 *     entry's result; PSO3_Stage_GetRecordPtr 8028B948 = the record (folder < 24).
 *   - PSO3_TCardEntryMenu_SendDeckSelection 8028BAF8 kind 1 sends the record's name, cards, AI and level: other
 *     players and the server never look a COM deck up, so they need no pack (Teaserv checks the cards with verify_deck).
 *
 * What Caelum does with the file (otherwise nothing changes):
 *   - a merged table (the stock records copied, the file's fields written, new records after the 180) and the names
 *     in guest memory above the game's arena (COMDECK_BASE, 128 KB of the 1 MB lobby_ext.h shows unused);
 *   - ResetAndRank: the same checks over the merged table, hidden decks left out, unlock=always counted as unlocked,
 *     folders of 64 decks for every list index of sc_list_count (the 24 Story Characters, then the pack's new ones,
 *     caelum_story_chars.txt) in guest memory; the 24 stock folders in the menu are filled as before (12 each) and the
 *     page counts include the new characters' folders (their side from the card's type);
 *   - RuleMenu_OpenAlt / RuleText_Open / SetRecordField / GetRecordPtr read those folders; Text_GetGroup34Safe answers
 *     the file's names (ids 0x1000 + deck number).
 * Gameplay data (not in pso_mod_cosmetic_file): online it is read only from a pack the server provides.
 * Test aids: PSO_COMDECK_LOG=1 prints every folder the build makes; PSO_COMDECK_TEST_FILE=<path> reads that host file
 * instead of the packs' caelum_com_decks.txt (an online recording, whose packs would be switched off). */
#ifndef PSO_COM_DECK_EXT_H
#define PSO_COM_DECK_EXT_H

#define COMDECK_BASE          0x817C0000u                    /* 128 KB: 0x817C0000-0x817DFFFF */
#define COMDECK_RECORDS       (COMDECK_BASE + 0x00000u)      /* COMDECK_MAX x 0x70 */
#define COMDECK_NAMES         (COMDECK_BASE + 0x0E000u)      /* COMDECK_MAX x 32 */
#define COMDECK_FOLDERS       (COMDECK_BASE + 0x12000u)      /* COMDECK_FOLDER_MAX x COMDECK_FOLDER_STRIDE */
#define COMDECK_SCRATCH       (COMDECK_BASE + 0x1F000u)      /* 0x100: a folder row's text */
#define COMDECK_MAX           512
#define COMDECK_STOCK         180
#define COMDECK_FOLDER_MAX    64
#define COMDECK_FOLDER_CAP    64
#define COMDECK_FOLDER_STRIDE (4u + 8u * COMDECK_FOLDER_CAP)
#define COMDECK_NAME_ID       0x1000u
enum {
    COMDECK_TABLE = 0x80425360u, COMDECK_COUNT_WORD = 0x805840D8u,
    COMDECK_FN_RESET = 0x8028C640u, COMDECK_FN_FOLDER_MENU = 0x8028D3C0u, COMDECK_FN_DECK_LIST = 0x8028CDA4u,
    COMDECK_FN_RESULT = 0x8028B8FCu, COMDECK_FN_RECORD = 0x8028B948u, COMDECK_FN_TEXT34 = 0x802E27E8u,
    COMDECK_FN_VALIDATE = 0x8028FBBCu, COMDECK_FN_FLAG = 0x802CB3ECu, COMDECK_FN_FIND_RANK = 0x802878C8u,
    COMDECK_FN_APPEND = 0x8028FB10u, COMDECK_FN_CARD = 0x8023D5C8u, COMDECK_FN_MEMSET = 0x8000E3E4u,
    COMDECK_FN_MENU_NEW = 0x8016C7E0u, COMDECK_FN_MENU_SCROLL = 0x8016C874u, COMDECK_FN_ADD = 0x8016C62Cu,
    COMDECK_FN_ADD_OFF = 0x8016C4BCu, COMDECK_FN_CURSOR = 0x8016BD40u, COMDECK_FN_SCROLL_BOTTOM = 0x8016BF1Cu,
    COMDECK_FN_LAYOUT = 0x8016BD60u, COMDECK_FN_SET200 = 0x800B9E64u, COMDECK_FN_SET1000 = 0x8028FB58u,
    COMDECK_FN_TEXT = 0x8029D204u,
    COMDECK_LANGUAGE_WORD = 0x8057C51Cu   /* r13-0x5A04: game language, 0 = Japanese */
};

typedef struct { int used, sc, ai, always; u32 flag; int cards[30]; char name[64]; } ComDeckLine;
static ComDeckLine comdeck_line[COMDECK_MAX];
static u8 comdeck_hidden[COMDECK_STOCK];
static int comdeck_top;                      /* highest deck number in the file + 1 (at least the stock 180), 0 = no file */
static u32 comdeck_file_off, comdeck_file_len, comdeck_file_sum;
static u32 comdeck_menu;                     /* the menu the extended folders were built for, 0 = none */
static int comdeck_folders, comdeck_count;   /* folders and merged records of that build */
static int comdeck_written_language = -1;

static void comdeck_w16(CPUState* ctx, u32 a, u32 v) { u8* p = ctx->ram + (a - GC_RAM_BASE); p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static u32 comdeck_r16(CPUState* ctx, u32 a) { const u8* p = ctx->ram + (a - GC_RAM_BASE); return (u32)p[0] << 8 | p[1]; }

/* one "deck" line: number, then key=value fields, then optional name= (the rest of the line) */
static int comdeck_parse_deck(char* line, int* number, ComDeckLine* out) {
    memset(out, 0, sizeof *out);
    char* name = strstr(line, " name=");
    if (name) { *name = 0; snprintf(out->name, sizeof out->name, "%s", name + 6); music_ext_trim(out->name); }
    char* p = line + 4;                          /* after "deck" */
    char* end;
    *number = (int)strtol(p, &end, 10);
    if (end == p || *number < 0 || *number >= COMDECK_MAX) return 0;
    int have = 0;
    for (p = end; *p;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        char* tok = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = 0;
        char* eq = strchr(tok, '=');
        if (!eq) return 0;
        *eq = 0;
        const char* v = eq + 1;
        if (!strcmp(tok, "sc")) { out->sc = (int)strtol(v, &end, 10); if (*end || out->sc <= 0 || out->sc > 0xFFFF) return 0; have |= 1; }
        else if (!strcmp(tok, "ai")) { out->ai = (int)strtol(v, &end, 10); if (*end || out->ai < 0 || out->ai > 127) return 0; have |= 2; }
        else if (!strcmp(tok, "unlock")) {
            if (!strcmp(v, "always")) out->always = 1;
            else { const long f = strtol(v, &end, 10); if (*end || f < 0 || f >= COMDECK_STOCK) return 0; out->flag = (u32)f; }
            have |= 4;
        } else if (!strcmp(tok, "cards")) {
            int n = 0;
            for (const char* c = v; *c && n < 31;) {
                const long id = strtol(c, &end, 10);
                if (end == c || id <= 0 || id > 0xFFFF) return 0;
                if (n < 30) out->cards[n] = (int)id;
                n++;
                c = *end == ',' ? end + 1 : end;
                if (*end && *end != ',') return 0;
            }
            if (n != 30) return 0;
            have |= 8;
        } else return 0;
    }
    if (have != 15 || (*number >= COMDECK_STOCK && !out->name[0])) return 0;
    out->used = 1;
    return 1;
}

/* (re)reads caelum_com_decks.txt when the file the lookup finds changes (the menu build: packs may have changed) */
static void comdeck_read(void) {
    u32 off = 0, len = 0;
    char* text = NULL;
    u32 sum = 0;
    const char* test = getenv("PSO_COMDECK_TEST_FILE");   /* test aid: a host file, whatever the packs and online mode */
    if (test && *test) {
        FILE* f = fopen(test, "rb");
        if (f) {
            text = (char*)malloc(256u * 1024u + 1);
            len = text ? (u32)fread(text, 1, 256u * 1024u, f) : 0;
            fclose(f);
            if (text) { text[len] = 0; off = 1; for (u32 i = 0; i < len; i++) sum = sum * 31u + (u8)text[i]; }
        }
    } else {
        const int found = host_fst_find_exact("caelum_com_decks.txt", &off, &len) && len && len <= 256u * 1024u;
        if (!found) off = len = 0;
        if (found) {
            text = (char*)malloc(len + 1);
            if (!text || !host_disc_read(off, text, len)) { free(text); text = NULL; off = len = 0; }
            else { text[len] = 0; for (u32 i = 0; i < len; i++) sum = sum * 31u + (u8)text[i]; }
        }
    }
    if (off == comdeck_file_off && len == comdeck_file_len && sum == comdeck_file_sum) { free(text); return; }
    comdeck_file_off = off; comdeck_file_len = len; comdeck_file_sum = sum;
    memset(comdeck_line, 0, sizeof comdeck_line);
    memset(comdeck_hidden, 0, sizeof comdeck_hidden);
    comdeck_top = 0;
    comdeck_written_language = -1;
    if (!text) return;
    int decks = 0, hidden = 0;
    for (char* line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') continue;
        music_ext_trim(line);
        if (!strncmp(line, "hide ", 5)) {
            char* end;
            const long n = strtol(line + 5, &end, 10);
            if (*end || n < 0 || n >= COMDECK_STOCK) { printf("  [mods] caelum_com_decks.txt: skipped \"%.60s\"\n", line); continue; }
            comdeck_hidden[n] = 1; hidden++;
            continue;
        }
        int number = -1;
        ComDeckLine deck;
        if (strncmp(line, "deck ", 5) || !comdeck_parse_deck(line, &number, &deck) || comdeck_line[number].used) {
            printf("  [mods] caelum_com_decks.txt: skipped \"%.60s\"\n", line);
            continue;
        }
        comdeck_line[number] = deck;
        decks++;
        if (number + 1 > comdeck_top) comdeck_top = number + 1;
    }
    free(text);
    if (decks || hidden) {
        if (comdeck_top < COMDECK_STOCK) comdeck_top = COMDECK_STOCK;
    }
    printf("  [mods] caelum_com_decks.txt: %d deck line(s), %d hidden stock deck(s), %d records\n", decks, hidden, comdeck_top);
    fflush(stdout);
}

/* the merged table and the names into guest memory (names in the language the game shows now) */
static void comdeck_write(CPUState* ctx) {
    const int stock = (int)gc_read_u32(ctx, COMDECK_COUNT_WORD) == COMDECK_STOCK ? COMDECK_STOCK : 0;
    const int language = (int)gc_read_u32(ctx, COMDECK_LANGUAGE_WORD);
    memset(ctx->ram + (COMDECK_RECORDS - GC_RAM_BASE), 0, (size_t)comdeck_top * 0x70u);
    if (stock) memcpy(ctx->ram + (COMDECK_RECORDS - GC_RAM_BASE), ctx->ram + (COMDECK_TABLE - GC_RAM_BASE), COMDECK_STOCK * 0x70u);
    for (int n = 0; n < comdeck_top; n++) {
        const ComDeckLine* d = &comdeck_line[n];
        if (!d->used) continue;
        const u32 rec = COMDECK_RECORDS + 0x70u * (u32)n;
        comdeck_w16(ctx, rec + 4, (u32)d->sc);
        for (int k = 0; k < 30; k++) comdeck_w16(ctx, rec + 6 + 2u * (u32)k, (u32)d->cards[k]);
        comdeck_w16(ctx, rec + 0x42, 0xFFFFu);   /* stock records end their card list with 0xFFFF */
        ctx->ram[rec + 0x68 - GC_RAM_BASE] = (u8)d->ai;
        if (n >= COMDECK_STOCK || !stock) comdeck_w16(ctx, rec + 0x6A, 1);
        gc_write_u32(ctx, rec + 0x6C, d->always ? 0xFFFFFFFFu : d->flag);
        if (d->name[0]) {
            char text[64];
            music_ext_encode(d->name, language == 0, text, 25);   /* 24 bytes + the terminator, as the deck packet copies */
            const u32 slot = COMDECK_NAMES + 32u * (u32)n;
            memset(ctx->ram + (slot - GC_RAM_BASE), 0, 32);
            memcpy(ctx->ram + (slot - GC_RAM_BASE), text, strlen(text));
            gc_write_u32(ctx, rec, COMDECK_NAME_ID + (u32)n);
        }
    }
    comdeck_written_language = language;
}

static u32 comdeck_folder(int f) { return COMDECK_FOLDERS + COMDECK_FOLDER_STRIDE * (u32)f; }
static int comdeck_folder_count(CPUState* ctx, int f) {
    return f < 0 || f >= comdeck_folders ? 0 : (int)(s16)comdeck_r16(ctx, comdeck_folder(f) + 2);
}
static int comdeck_folder_side(CPUState* ctx, int f) {
    if (f < 24) return f < 12 ? 0 : 1;
    const u32 card = guest_call(ctx, COMDECK_FN_CARD, (u32)(s16)comdeck_r16(ctx, comdeck_folder(f)));
    return card && g_u8(ctx, card + 0x44) == 1 ? 1 : 0;
}

/* PSO3_CardWheel_ResetAndRank 8028C640 over the merged table, into the extended folders (and the menu's 24) */
static void comdeck_build(CPUState* ctx, u32 menu) {
    comdeck_write(ctx);
    gc_write_u32(ctx, menu + 0xA0, 0); gc_write_u32(ctx, menu + 0xA4, 0); gc_write_u32(ctx, menu + 0x9C, 0);
    guest_call(ctx, COMDECK_FN_MEMSET, menu + 0x16C, 0, 0x960);
    int folders = (int)sc_list_count(ctx);
    if (folders > COMDECK_FOLDER_MAX) folders = COMDECK_FOLDER_MAX;
    memset(ctx->ram + (COMDECK_FOLDERS - GC_RAM_BASE), 0, (size_t)COMDECK_FOLDER_STRIDE * COMDECK_FOLDER_MAX);
    const u32 debug = gc_read_u32(ctx, menu + 0xAD4) & 3u;
    int listed = 0, dropped = 0;
    for (int i = 0; i < comdeck_top; i++) {
        if (i < COMDECK_STOCK && comdeck_hidden[i]) continue;
        const u32 rec = COMDECK_RECORDS + 0x70u * (u32)i;
        const s32 sc = (s16)comdeck_r16(ctx, rec + 4);
        if (sc <= 0) continue;                                     /* a gap between new deck numbers */
        u32 result = guest_call(ctx, COMDECK_FN_VALIDATE, gc_read_u32(ctx, menu + 0xD4), 1, rec + 4, 0x1F, 0, 0);
        const u32 flag = gc_read_u32(ctx, rec + 0x6C);
        const u32 unlocked = flag == 0xFFFFFFFFu ? 1u : guest_call(ctx, COMDECK_FN_FLAG, flag);
        if (!((unlocked && !(result & 0x100000u)) || debug)) continue;
        const s32 f = (s32)guest_call(ctx, COMDECK_FN_FIND_RANK, (u32)sc, (u32)folders);
        if (f < 0) continue;
        if (debug & 2u) result = 0;
        const u32 folder = comdeck_folder(f);
        const int n = (int)(s16)comdeck_r16(ctx, folder + 2);
        comdeck_w16(ctx, folder, (u32)sc);
        if (n < COMDECK_FOLDER_CAP) {
            gc_write_u32(ctx, folder + 4 + 8u * (u32)n, (u32)i);
            gc_write_u32(ctx, folder + 8 + 8u * (u32)n, result);
            comdeck_w16(ctx, folder + 2, (u32)(n + 1));
            listed++;
        } else dropped++;
        if (f < 24) guest_call(ctx, COMDECK_FN_APPEND, menu + 0x16C + 0x64u * (u32)f, (u32)sc, (u32)i, result);
    }
    comdeck_menu = menu; comdeck_folders = folders; comdeck_count = comdeck_top;
    static int log = -1;
    if (log < 0) log = getenv("PSO_COMDECK_LOG") != NULL;
    int pages[2] = { 0, 0 };
    for (int f = 0; f < folders; f++) {
        const int n = comdeck_folder_count(ctx, f);
        if (n <= 0) continue;
        const int side = comdeck_folder_side(ctx, f);
        pages[side]++;
        gc_write_u32(ctx, menu + (side ? 0xA4u : 0xA0u), gc_read_u32(ctx, menu + (side ? 0xA4u : 0xA0u)) + 1);
        gc_write_u32(ctx, menu + 0x9C, gc_read_u32(ctx, menu + 0x9C) + 1);
        if (log) printf("  [comdeck] folder %d (card %d, %s): %d deck(s)\n", f, (s16)comdeck_r16(ctx, comdeck_folder(f)),
                        side ? "Arkz" : "Hunters", n);
    }
    printf("  [mods] COM decks: %d listed in %d Hunters + %d Arkz folder(s) of %d records (caelum_com_decks.txt)%s (frame %llu)\n",
           listed, pages[0], pages[1], comdeck_top, dropped ? ", some folders full" : "", frame);   /* host.c: PADRead count */
    fflush(stdout);
}

static bool comdeck_ext_call(CPUState* ctx, u32 address) {
    if (address != COMDECK_FN_RESET && address != COMDECK_FN_FOLDER_MENU && address != COMDECK_FN_DECK_LIST &&
        address != COMDECK_FN_RESULT && address != COMDECK_FN_RECORD && address != COMDECK_FN_TEXT34)
        return false;
    const u32 ret = ctx->lr & ~3u, menu = ctx->gpr[3];
    if (address == COMDECK_FN_TEXT34) {
        const u32 id = ctx->gpr[3];
        if (!comdeck_top || id < COMDECK_NAME_ID || id >= COMDECK_NAME_ID + (u32)comdeck_top ||
            !comdeck_line[id - COMDECK_NAME_ID].used || !comdeck_line[id - COMDECK_NAME_ID].name[0])
            return false;
        if (comdeck_written_language != (int)gc_read_u32(ctx, COMDECK_LANGUAGE_WORD) ||
            !ctx->ram[COMDECK_NAMES + 32u * (id - COMDECK_NAME_ID) - GC_RAM_BASE])
            comdeck_write(ctx);                                    /* a language change or a loaded save state */
        ctx->gpr[3] = COMDECK_NAMES + 32u * (id - COMDECK_NAME_ID);
        ctx->pc = ret;
        return true;
    }
    if (address == COMDECK_FN_RESET) {
        comdeck_read();
        if (!comdeck_top) { comdeck_menu = 0; return false; }      /* no file: the game's own build */
        u32 saved[32];
        memcpy(saved, ctx->gpr, sizeof saved);
        comdeck_build(ctx, menu);
        memcpy(ctx->gpr, saved, sizeof saved);
        ctx->pc = ret;
        return true;
    }
    if (!comdeck_top || menu != comdeck_menu) return false;
    if (address == COMDECK_FN_RECORD || address == COMDECK_FN_RESULT) {
        const s32 f = (s32)ctx->gpr[5], entry = (s32)ctx->gpr[6];
        const int ok = f >= 0 && f < comdeck_folders && entry >= 0 && entry < comdeck_folder_count(ctx, f);
        const u32 folder = comdeck_folder(ok ? f : 0);
        if (address == COMDECK_FN_RECORD)
            ctx->gpr[3] = ok ? COMDECK_RECORDS + 0x70u * gc_read_u32(ctx, folder + 4 + 8u * (u32)entry) : 0;
        else
            ctx->gpr[3] = ok ? gc_read_u32(ctx, folder + 8 + 8u * (u32)entry) : 1;
        ctx->pc = ret;
        return true;
    }
    u32 saved[32];
    memcpy(saved, ctx->gpr, sizeof saved);
    if (address == COMDECK_FN_FOLDER_MENU) {
        if (gc_read_u32(ctx, menu + 0x70)) return false;           /* reopening: the original touches no folder */
        const s32 count = (s32)gc_read_u32(ctx, menu + 0xDC);
        u32 result = 0;
        if (count > 0) {
            const u32 win = guest_call(ctx, COMDECK_FN_MENU_NEW, 0x8041E240u, (u32)count);
            gc_write_u32(ctx, menu + 0x70, win);
            if (win) {
                const u32 mode = gc_read_u32(ctx, menu + 0xD8);
                if (mode) {
                    const int side = mode == 1 ? 0 : 1;
                    for (int f = 0; f < comdeck_folders; f++) {
                        if ((f < 24 && (f < 12 ? 0 : 1) != side) || comdeck_folder_count(ctx, f) <= 0) continue;
                        if (f >= 24 && comdeck_folder_side(ctx, f) != side) continue;
                        const u32 card = guest_call(ctx, COMDECK_FN_CARD, (u32)(s16)comdeck_r16(ctx, comdeck_folder(f)));
                        if (!card) continue;
                        const u32 src = card + (gc_read_u32(ctx, COMDECK_LANGUAGE_WORD) == 0 ? 4u : 0xA0u);
                        u32 k = 0;
                        for (; k < 0x48 && g_u8(ctx, src + k); k++) ctx->ram[COMDECK_SCRATCH + k - GC_RAM_BASE] = g_u8(ctx, src + k);
                        ctx->ram[COMDECK_SCRATCH + k - GC_RAM_BASE] = 0;
                        guest_call(ctx, COMDECK_FN_ADD, win, COMDECK_SCRATCH, 5, (u32)f);
                    }
                }
                guest_call(ctx, COMDECK_FN_CURSOR, win, 0);
                music_ext_float(ctx, 1, 0x8041E1F8u);
                music_ext_float(ctx, 2, 0x8041E1FCu);
                guest_call(ctx, COMDECK_FN_SCROLL_BOTTOM, win, 0x8041E1F8u);
                guest_call(ctx, COMDECK_FN_SET200, win);
                guest_call(ctx, COMDECK_FN_SET1000, win);
                result = 1;
            }
        }
        printf("  [comdeck] folder menu, page %u: %d row(s) (frame %llu)\n", gc_read_u32(ctx, menu + 0xD8), count, frame);
        fflush(stdout);
        memcpy(ctx->gpr, saved, sizeof saved);
        ctx->gpr[3] = result;
        ctx->pc = ret;
        return true;
    }
    /* COMDECK_FN_DECK_LIST: PSO3_TWindow_RuleText_Open with the extended folder +0xC0 */
    if (gc_read_u32(ctx, menu + 0x74)) return false;               /* reopening: the original touches no folder */
    gc_write_u32(ctx, menu + 0xAD0, gc_read_u32(ctx, menu + 0xAD0) & ~1u);
    const s32 f = (s32)gc_read_u32(ctx, menu + 0xC0);
    const int decks = comdeck_folder_count(ctx, f);
    const u32 title = guest_call(ctx, COMDECK_FN_TEXT, 0x15);
    u32 result = 1;
    if (decks <= 0) {
        gc_write_u32(ctx, menu + 0x74, guest_call(ctx, COMDECK_FN_MENU_SCROLL, 0x8041E248u, 1, title));
        guest_call(ctx, COMDECK_FN_ADD_OFF, gc_read_u32(ctx, menu + 0x74), guest_call(ctx, COMDECK_FN_TEXT, 0x8D), 4, 0);
    } else {
        gc_write_u32(ctx, menu + 0x74, guest_call(ctx, COMDECK_FN_MENU_SCROLL, 0x8041E248u, (u32)decks, title));
        if (!gc_read_u32(ctx, menu + 0x74)) result = 0;
        for (int i = 0; result && i < decks; i++) {
            const u32 folder = comdeck_folder(f);
            const u32 rule = gc_read_u32(ctx, folder + 8 + 8u * (u32)i);
            const u32 rec = COMDECK_RECORDS + 0x70u * gc_read_u32(ctx, folder + 4 + 8u * (u32)i);
            const u32 name = guest_call(ctx, COMDECK_FN_TEXT34, gc_read_u32(ctx, rec));
            guest_call(ctx, (rule == 0 || rule == 0x80000u) ? COMDECK_FN_ADD : COMDECK_FN_ADD_OFF, gc_read_u32(ctx, menu + 0x74), name, 4, (u32)i);
        }
    }
    if (result) {   /* rule_list_finish106 */
        const u32 win = gc_read_u32(ctx, menu + 0x74);
        guest_call(ctx, COMDECK_FN_CURSOR, win, 0);
        music_ext_float(ctx, 1, 0x8041E200u);
        music_ext_float(ctx, 2, 0x8041E204u);
        guest_call(ctx, COMDECK_FN_SCROLL_BOTTOM, win, 0x8041E200u);
        guest_call(ctx, COMDECK_FN_LAYOUT, win);
        guest_call(ctx, COMDECK_FN_SET200, win);
        guest_call(ctx, COMDECK_FN_SET1000, win);
        gc_write_u32(ctx, menu + 0xB0, 0);
        if (decks <= 0) gc_write_u32(ctx, menu + 0xAD0, gc_read_u32(ctx, menu + 0xAD0) | 1u);
    }
    printf("  [comdeck] deck list of folder %d: %d deck(s) (frame %llu)\n", f, decks, frame);
    fflush(stdout);
    memcpy(ctx->gpr, saved, sizeof saved);
    ctx->gpr[3] = result;
    ctx->pc = ret;
    return true;
}
#endif
