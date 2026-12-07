/* game_rules_ext.h - game rules from a modpack: caelum_game_rules.txt (pso_ep3_plus.md). Written by the
 * Caelum Modkit (File > Convert Plus Mod…, game_rules.py) for Episode III Plus; included in host.c after
 * music_ext.h (music_ext_trim, music_ext_encode). The readable ports ask the accessors below (declared in port.h);
 * with ports off the rules do nothing.
 *
 * caelum_game_rules.txt, one setting per line ('#' comments, UTF-8); a line that does not parse is skipped:
 *     pack_cards <10 numbers 1-10, comma-separated>   cards per pack after a win, by rank tier
 *                                                      (port RollRewards; the game's table 0x804216A8: 9 8 8 7 7 6 6 5 5 5)
 *     pack_cards_loss <1-10>                           cards per pack after a loss (RollRewards; the game: 2)
 *     starter_cards <card numbers, comma-separated>    a new save's collection, up to 128 (port CardCount_AddAndDateTime;
 *                                                      the game's s16 list 0x80425260)
 *     deck_check off                                   PSO3_Deck_Validate answers 0: every deck may be used
 *     collection_check off                             PSO3_CardCollection_Validate keeps every card of a collection
 *     catalog <card numbers, comma-separated>          the deck editor's card order (port.h card_catalog_ids; cards it
 *                                                      lacks follow, ascending)
 *     chat_sound <sound id> <label>                    a lobby sound-chat sound after the game's 39 (up to 16): the menu
 *                                                      (port TWindow_BuildScrollMenuWithScrollBottom) lists it with
 *                                                      that label, a pick plays the id (port SE_Play_Thunk8)
 * Gameplay data (not in pso_mod_cosmetic_file): online it is read only from a pack the server provides.
 * Test aid: PSO_GAME_RULES_TEST_FILE=<path> reads that host file instead of the packs' file. */
#ifndef PSO_GAME_RULES_EXT_H
#define PSO_GAME_RULES_EXT_H

#define GAME_RULES_LABELS      0x817E0000u     /* GAME_RULES_MAX_SOUNDS x 32 bytes: the sound labels in the game's
                                                * encoding (the free 64 KB 0x817E0000-0x817EFFFF, between COMDECK_BASE's
                                                * 128 KB and CAELUM_GUEST_RESERVE) */
#define GAME_RULES_MAX_SOUNDS  16
#define GAME_RULES_TIERS       10
#define GAME_RULES_STARTER_MAX 128
#define GAME_RULES_CARD_MAX    0x2EF
#define GAME_RULES_CATALOG_MAX 0x2F0
#define GAME_RULES_LANGUAGE_WORD 0x8057C51Cu  /* r13-0x5A04: game language, 0 = Japanese */

static struct {
    int pack[GAME_RULES_TIERS], have_pack, loss, starter_n, catalog_n, deck_check, collection_check, sounds;
    s16 starter[GAME_RULES_STARTER_MAX];
    s32 catalog[GAME_RULES_CATALOG_MAX];
    u32 sound_id[GAME_RULES_MAX_SOUNDS];
    char label[GAME_RULES_MAX_SOUNDS][64];
} game_rules = { .loss = -1, .starter_n = -1, .catalog_n = -1, .deck_check = 1, .collection_check = 1 };
static u32 game_rules_file_off, game_rules_file_len, game_rules_file_sum;
static unsigned long long game_rules_checked = ~0ull;   /* frame of the last look at the file */
static int game_rules_label_language = -1;              /* the language the labels were written in, -1 = not written */

/* comma-separated numbers low..high into out (1..max of them); 0 = a bad list */
static int game_rules_ids(const char* s, int low, int high, int max, s32* out) {
    int n = 0;
    for (;;) {
        char* end;
        const long v = strtol(s, &end, 10);
        if (end == s || v < low || v > high || n >= max) return 0;
        out[n++] = (s32)v;
        if (!*end) return n;
        if (*end != ',') return 0;
        s = end + 1;
    }
}

static void game_rules_parse(char* text) {
    int lines = 0;
    for (char* line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') continue;
        music_ext_trim(line);
        char* rest = line;
        while (*rest && *rest != ' ' && *rest != '\t') rest++;
        if (*rest) *rest++ = 0;
        while (*rest == ' ' || *rest == '\t') rest++;
        s32 ids[GAME_RULES_CATALOG_MAX];
        int ok = 0, n;
        if (!strcmp(line, "pack_cards")) {
            if ((ok = game_rules_ids(rest, 1, 10, GAME_RULES_TIERS, ids) == GAME_RULES_TIERS)) {
                for (int i = 0; i < GAME_RULES_TIERS; i++) game_rules.pack[i] = ids[i];
                game_rules.have_pack = 1;
            }
        } else if (!strcmp(line, "pack_cards_loss")) {
            if ((ok = game_rules_ids(rest, 1, 10, 1, ids) == 1)) game_rules.loss = ids[0];
        } else if (!strcmp(line, "starter_cards")) {
            if ((ok = (n = game_rules_ids(rest, 1, GAME_RULES_CARD_MAX, GAME_RULES_STARTER_MAX, ids)) > 0)) {
                for (int i = 0; i < n; i++) game_rules.starter[i] = (s16)ids[i];
                game_rules.starter_n = n;
            }
        } else if (!strcmp(line, "deck_check") || !strcmp(line, "collection_check")) {
            if ((ok = !strcmp(rest, "off"))) *(line[0] == 'd' ? &game_rules.deck_check : &game_rules.collection_check) = 0;
        } else if (!strcmp(line, "catalog")) {
            if ((ok = (n = game_rules_ids(rest, 1, GAME_RULES_CARD_MAX, GAME_RULES_CATALOG_MAX, ids)) > 0)) {
                memcpy(game_rules.catalog, ids, (size_t)n * sizeof ids[0]);
                game_rules.catalog_n = n;
            }
        } else if (!strcmp(line, "chat_sound")) {
            char* end;
            const unsigned long id = strtoul(rest, &end, 0);
            while (*end == ' ' || *end == '\t') end++;
            if ((ok = end != rest && id <= 0xFFFFu && *end && game_rules.sounds < GAME_RULES_MAX_SOUNDS)) {
                game_rules.sound_id[game_rules.sounds] = (u32)id;
                snprintf(game_rules.label[game_rules.sounds++], 64, "%s", end);
            }
        }
        if (ok) lines++;
        else printf("  [mods] caelum_game_rules.txt: skipped \"%.60s\"\n", line);
    }
    printf("  [mods] caelum_game_rules.txt: %d setting(s)%s%s, %d extra chat sound(s)\n", lines,
           game_rules.deck_check ? "" : ", deck check off", game_rules.collection_check ? "" : ", collection check off",
           game_rules.sounds);
    fflush(stdout);
}

/* (re)reads caelum_game_rules.txt when the file the lookup finds changes; looks at most once a second of frames */
static void game_rules_read(void) {
    if (game_rules_checked != ~0ull && frame - game_rules_checked < 60) return;
    game_rules_checked = frame;
    u32 off = 0, len = 0, sum = 0;
    char* text = NULL;
    const char* test = getenv("PSO_GAME_RULES_TEST_FILE");
    if (test && *test) {
        FILE* f = fopen(test, "rb");
        if (f) {
            text = (char*)malloc(64u * 1024u + 1);
            len = text ? (u32)fread(text, 1, 64u * 1024u, f) : 0;
            fclose(f);
            if (text) { text[len] = 0; off = 1; }
        }
    } else if (host_fst_find_exact("caelum_game_rules.txt", &off, &len) && len && len <= 64u * 1024u) {
        text = (char*)malloc(len + 1);
        if (!text || !host_disc_read(off, text, len)) { free(text); text = NULL; off = len = 0; }
        else text[len] = 0;
    } else off = len = 0;
    for (u32 i = 0; text && i < len; i++) sum = sum * 31u + (u8)text[i];
    if (off == game_rules_file_off && len == game_rules_file_len && sum == game_rules_file_sum) { free(text); return; }
    game_rules_file_off = off; game_rules_file_len = len; game_rules_file_sum = sum;
    memset(&game_rules, 0, sizeof game_rules);
    game_rules.loss = game_rules.starter_n = game_rules.catalog_n = -1;
    game_rules.deck_check = game_rules.collection_check = 1;
    game_rules_label_language = -1;
    if (text) game_rules_parse(text);
    free(text);
}

/* ---- the accessors the ports use (port.h) ---- */
int game_rules_pack_cards(int tier) {
    game_rules_read();
    return game_rules.have_pack && tier >= 0 && tier < GAME_RULES_TIERS ? game_rules.pack[tier] : -1;
}
int game_rules_pack_loss(void) { game_rules_read(); return game_rules.loss; }
int game_rules_starter(int i) {
    game_rules_read();
    if (game_rules.starter_n < 0) return -1;
    return i >= 0 && i < game_rules.starter_n ? game_rules.starter[i] : 0;
}
int game_rules_deck_check(void) { game_rules_read(); return game_rules.deck_check; }
int game_rules_collection_check(void) { game_rules_read(); return game_rules.collection_check; }
int game_rules_catalog(s32* out, int max) {
    game_rules_read();
    if (game_rules.catalog_n < 0) return -1;
    const int n = game_rules.catalog_n < max ? game_rules.catalog_n : max;
    memcpy(out, game_rules.catalog, (size_t)n * sizeof *out);
    return n;
}
int game_rules_sound_count(void) { game_rules_read(); return game_rules.sounds; }
u32 game_rules_sound_id(int i) { return i >= 0 && i < game_rules.sounds ? game_rules.sound_id[i] : 0; }
u32 game_rules_sound_label(CPUState* ctx, int i) {
    if (i < 0 || i >= game_rules.sounds) return 0;
    const int language = (int)gc_read_u32(ctx, GAME_RULES_LANGUAGE_WORD);
    const u32 slot = GAME_RULES_LABELS + 32u * (u32)i;
    if (language != game_rules_label_language || !ctx->ram[slot - GC_RAM_BASE]) {   /* a language change, a save state */
        for (int k = 0; k < game_rules.sounds; k++) {
            char text[64];
            music_ext_encode(game_rules.label[k], language == 0, text, 25);
            u8* p = ctx->ram + (GAME_RULES_LABELS + 32u * (u32)k - GC_RAM_BASE);
            memset(p, 0, 32);
            memcpy(p, text, strlen(text));
        }
        game_rules_label_language = language;
    }
    return slot;
}
#endif
