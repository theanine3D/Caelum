/* story_char.h - custom Story Characters: a modpack gives a Story Character card ONE model for its whole body, and
 * (later phases) adds new Story Character cards (pso_ep3_single_model_story_chars_plan.md). Included in host.c after
 * figure_skin.h, whose BML loader and tree walk it uses.
 *
 * caelum_story_chars.txt in an active modpack, one card per line ('#' comments):
 *     <card id> [base=<stock SC card id>] [model=<file.bml> [model index]] [variant=<0..24>] [unlock=<0|1>]
 *               [strip=<member>] [deck=<member>] [appearance=<file.bin>]
 *   card id  a stock Story Character card (1..8, 0x110..0x11F: decimal or 0x hex), or a new card of the pack.
 *   model=   the single-model BML (an NJCM model with its NJTL, plus its GVM), any disc file or a file of the pack. Its
 *            node tree must be the 64-node body tree of the players (same parent list), otherwise the stock look
 *            stays and the console says why.
 *   base=    for a NEW card id only: the stock Story Character it borrows its appearance record from (class, so the
 *            battle motions and voice; proportions; without model= its parts and story textures). A stock card always
 *            keeps its own record: a local pack must stay cosmetic online (plan section 0, item 1).
 *   variant= for a new card id without model=: the story texture variant (default: the base's).
 *   unlock=1 for a new card id: the player gets one copy of the card when the deck editor's character list is built
 *            and they own none ("Auto-unlock new character" of the Modkit's New Card wizard). A Story Character is
 *            unlocked by owning its card; without this the pack's own quests have to give it.
 *   appearance=<file.bin> for a new card id: its own appearance record, a 0x50-byte file of the pack in the game's
 *            memory layout (big-endian; the Modkit copies a named character's record of npcplayerchar.dat /
 *            gameshowchar.dat). It replaces the base's record: class (so the battle motions and the voice), parts,
 *            colours, proportions. Without variant= the character is then drawn from the record's own parts and
 *            textures (variant 0x18, no story texture set). The file is gameplay data (.bin is not a cosmetic file), so
 *            online it is used only from a pack the server lists; otherwise the base's record stays.
 *   strip=<member> for a new card id: the member of cardtex_full.afs (decimal, the pack's caelum_cardtex_<member>.gvm)
 *            that holds its row strip of the deck editor's character list (default: the base character's strip).
 *   deck=<member> for a new card id: the member of cardtex_full.afs that holds its deck picture, the face shown on the
 *            tile of each of its decks in the deck editor's deck list (default: the base character's; see "deck tile").
 *
 * New cards also get a row in the deck editor's character list (see "deck editor list" below).
 * Read once, like the card skins (Caelum restarts when the active modpacks change). The file and the models are
 * cosmetic files (pso_mod_api.h pso_mod_cosmetic_file), so an enabled local pack keeps them online.
 *
 * How the battle body is drawn (PAL): the card's figure is a TCFigureHumor (vtable 80470CBC). Its owner (+0x14) is the
 * seat's battle TObjPlayer (vtable 8046E058), which loads the recipe of its appearance record (body + head + hair + cap
 * files, shared with every player of the class) into +0x34 (body node tree), +0xCF4 (body texture list: two words) and
 * the attached parts +0x8AC / +0x8B0 / +0x8B4. The figure draws it through its vtable +0xD8, DrawBodyIfOwned 80200DF4:
 * TCFigureHumor_DrawBody 801F4C88 sets the texture list +0xCF4, draws the tree +0x34 with the class motion (one matrix
 * per node captured into the 64-entry array +0xE0) and then TObjPlayer_DrawAttachedParts 800D818C.
 *
 * The hooks (all reached through the vtable, or ported functions with an entry check):
 *   LoadModels 80200104      - after the original says the player is ready, a card with model= loads its BML with the
 *                              game's loader (figure_skin_start: TBinModel_LoadByName mode 1) and the figure waits.
 *   DrawBodyIfOwned 80200DF4 - for a loaded model whose tree equals the stock body's: +0x34 and the two words of
 *                              +0xCF4 are replaced for the length of the original call and put back after it, and the
 *                              attached parts are not drawn inside it (DrawAttachedParts returns at once). Nothing of
 *                              the stock recipe is changed in memory between frames, so every other reader of the
 *                              player (hair simulation, the story texture control, a later recipe reload, saved
 *                              states) sees the stock parts. A card whose model was not loaded at LoadModels (a saved
 *                              state made before) starts its load here.
 *   Dtor 80200E3C            - after the original, the model's TBinModel is released.
 *   GetAppearanceForCard 80200170, CharModel_ResolveVariant 802C9848 - a new card id asks with its base's id.
 *
 * The card's character in the menus (card view, deck editor: TMenuCharModel kind 7, card id at +0x12C) is drawn from a
 * part loader (+0x188: body tree +0x4A4, body texture list +0x490 (two words), head +0x4A0, cap +0x49C, hair +0x498,
 * load flags +0x4A8) by TMenuCharModel_DrawCharacter 802A54A8. The same idea there:
 *   TMenuCharModel_Update 802A5C40        - after the original, once the loader exists, the card's model is loaded.
 *   TMenuCharModel_DrawCharacter 802A54A8 - the loader's body tree and texture list are replaced and its hair and cap
 *                                           pointers cleared for the length of the original call; the head, which the
 *                                           original draws without a check, is skipped in TObjPlayer_DrawEnvMapped
 *                                           800CDBDC. All five words are put back after the call.
 *   TMenuCharModel_Dtor 802A61C4          - after the original, the model is released. A menu model that changes its
 *                                           card releases the old card's model when the new one starts.
 * PSO_STORY_CHAR_TRACE=1 prints every hooked figure call. */
#ifndef PSO_STORY_CHAR_H
#define PSO_STORY_CHAR_H

#define STORY_CHAR_SLOTS 16
#define STORY_CHAR_NODES 64            /* the player's node-matrix array (+0xE0) has exactly 64 entries */
#define STORY_CHAR_PLAYER_VTABLE 0x8046E058u
#define STORY_CHAR_HUMOR_VTABLE 0x80470CBCu

#define STORY_CHAR_APPEARANCE 0x50
typedef struct {
    FigureSkinRule skin;                              /* skin.bml[0] == 0: no model */
    int base, variant, used, unlock, strip, deck;     /* strip, deck -1: the base's */
    char app[48];                                     /* appearance= file name, "" when none */
    unsigned char app_record[STORY_CHAR_APPEARANCE];  /* its bytes, once read (app_ok) */
    int app_ok;
    unsigned app_block;                               /* guest copy {magic, card, record}, 0 until asked for */
} StoryCharRule;
#define STORY_CHAR_CARDTEX_MEMBERS 0x137A   /* cardtex_full.afs (host.c CARDTEX_MEMBERS) */

static int story_char_stock(int id) { return (id >= 1 && id <= 8) || (id >= 0x110 && id <= 0x11F); }

/* the next word of *p (cut at any of sep, which is skipped before it), NULL at the end; strtok_r is not in every C
 * library this builds with */
static char* story_char_tok(char** p, const char* sep) {
    char* s = *p;
    if (!s) return NULL;
    s += strspn(s, sep);
    if (!*s) { *p = NULL; return NULL; }
    char* e = s + strcspn(s, sep);
    if (*e) { *e = 0; *p = e + 1; } else *p = NULL;
    return s;
}

/* one line of caelum_story_chars.txt into rule r; 0 when it is not valid (why: the reason) */
static int story_char_parse(char* line, int* id_out, StoryCharRule* r, const char** why) {
    char* save = line;
    char* tok = story_char_tok(&save, " \t");
    char* end = NULL;
    const long id = tok ? strtol(tok, &end, 0) : 0;
    memset(r, 0, sizeof *r);
    r->variant = -1;
    r->strip = -1;
    r->deck = -1;
    if (!tok || !end || *end || id <= 0 || id >= 1000) { *why = "card id"; return 0; }
    int after_model = 0;
    while ((tok = story_char_tok(&save, " \t")) != NULL) {
        if (!strncmp(tok, "model=", 6)) {
            if (!figure_skin_name_ok(tok + 6)) { *why = "model file name"; return 0; }
            snprintf(r->skin.bml, sizeof r->skin.bml, "%s", tok + 6);
            after_model = 1;
            continue;
        }
        if (after_model && isdigit((unsigned char)tok[0])) {   /* the model index */
            const long k = strtol(tok, &end, 10);
            if (*end || k < 0 || k > 31) { *why = "model index"; return 0; }
            r->skin.model = (int)k;
            after_model = 0;
            continue;
        }
        after_model = 0;
        if (!strncmp(tok, "base=", 5)) {
            const long b = strtol(tok + 5, &end, 0);
            if (*end || !story_char_stock((int)b)) { *why = "base is not a stock Story Character card"; return 0; }
            r->base = (int)b;
        } else if (!strncmp(tok, "variant=", 8)) {
            const long v = strtol(tok + 8, &end, 0);
            if (*end || v < 0 || v > 0x18) { *why = "variant"; return 0; }
            r->variant = (int)v;
        } else if (!strncmp(tok, "unlock=", 7)) {
            if (strcmp(tok + 7, "0") && strcmp(tok + 7, "1")) { *why = "unlock is 0 or 1"; return 0; }
            r->unlock = tok[7] == '1';
        } else if (!strncmp(tok, "strip=", 6)) {
            const long m = isdigit((unsigned char)tok[6]) ? strtol(tok + 6, &end, 10) : -1;
            if (m < 0 || *end || m >= STORY_CHAR_CARDTEX_MEMBERS) { *why = "strip member"; return 0; }
            r->strip = (int)m;
        } else if (!strncmp(tok, "deck=", 5)) {
            const long m = isdigit((unsigned char)tok[5]) ? strtol(tok + 5, &end, 10) : -1;
            if (m < 0 || *end || m >= STORY_CHAR_CARDTEX_MEMBERS) { *why = "deck member"; return 0; }
            r->deck = (int)m;
        } else if (!strncmp(tok, "appearance=", 11)) {
            const size_t n = strlen(tok + 11);
            if (!figure_skin_file_ok(tok + 11) || (strcmp(tok + 11 + n - 4, ".bin") && strcmp(tok + 11 + n - 4, ".BIN"))) {
                *why = "appearance file name";
                return 0;
            }
            snprintf(r->app, sizeof r->app, "%s", tok + 11);
        } else { *why = "unknown word"; return 0; }
    }
    if (story_char_stock((int)id)) {
        /* a stock card keeps its own record and story variant: only its model changes (cosmetic) */
        if (!r->skin.bml[0]) { *why = "a stock Story Character line needs model="; return 0; }
        r->base = (int)id;
        r->variant = -1;
        r->unlock = 0;
        r->strip = -1;                                           /* a stock strip is a texture of the layout package */
        r->deck = -1;                                            /* and its deck picture a member of the game's table */
        r->app[0] = 0;                                           /* and its own appearance record */
    } else if (!r->base) { *why = "a new card needs base="; return 0; }
    *id_out = (int)id;
    return 1;
}

/* tools/story_char_check.c (the parser's test, Windows and Linux) stops here: the rest needs the game's memory */
#ifndef STORY_CHAR_PARSE_ONLY
/* s.state: 1 loading, 2 loaded (not checked), 3 failed / refused, 4 checked: drawn */
typedef struct { FigureSkinSlot s; u32 table, node, tex; } StoryCharSlot;
static StoryCharRule* story_char_rules;   /* [1000], NULL until read */
static int story_char_count = -1;
static StoryCharSlot story_char_slots[STORY_CHAR_SLOTS];
static u32 story_char_drawing;            /* the player whose single model is being drawn */
static u32 story_char_menu_head;          /* the menu character's head model while its single model is being drawn */

static int story_char_trace(void) {
    static int trace = -1;
    if (trace < 0) trace = getenv("PSO_STORY_CHAR_TRACE") != NULL;
    return trace;
}

static int story_char_active(void) {
    if (story_char_count >= 0) return story_char_count > 0;
    story_char_count = 0;
    u32 off = 0, len = 0;
    if (!host_fst_find_exact("caelum_story_chars.txt", &off, &len) || !len || len > 65536) return 0;
    char* text = (char*)malloc(len + 1);
    story_char_rules = (StoryCharRule*)calloc(1000, sizeof(StoryCharRule));
    if (text && story_char_rules && host_disc_read(off, text, len)) {
        text[len] = 0;
        char* save = text;
        for (char* line = story_char_tok(&save, "\r\n"); line; line = story_char_tok(&save, "\r\n")) {
            while (*line == ' ' || *line == '\t') line++;
            if (!*line || *line == '#') continue;
            char shown[64];
            snprintf(shown, sizeof shown, "%.60s", line);
            StoryCharRule r;
            int id = 0;
            const char* why = "";
            if (!story_char_parse(line, &id, &r, &why)) {
                printf("  [mods] caelum_story_chars.txt: skipped \"%s\" (%s)\n", shown, why);
                continue;
            }
            r.used = 1;
            if (r.app[0]) {                                                 /* its own appearance record: exactly 0x50 bytes */
                u32 aoff = 0, alen = 0;
                if (host_fst_find_exact(r.app, &aoff, &alen) && alen == STORY_CHAR_APPEARANCE &&
                    host_disc_read(aoff, r.app_record, STORY_CHAR_APPEARANCE)) r.app_ok = 1;
                else printf("  [mods] caelum_story_chars.txt: card %d: %s is not a 0x50-byte file of an active modpack; "
                            "the base character's appearance is used\n", id, r.app);
            }
            if (!story_char_rules[id].used) story_char_count++;             /* a card listed twice: the last line counts */
            story_char_rules[id] = r;
        }
        printf("  [mods] caelum_story_chars.txt: %d Story Character(s)\n", story_char_count);
        fflush(stdout);
    }
    free(text);
    return story_char_count > 0;
}

static const StoryCharRule* story_char_rule(int card) {
    if (!story_char_active() || card <= 0 || card >= 1000 || !story_char_rules[card].used) return NULL;
    return &story_char_rules[card];
}

/* The stock Story Character a NEW card of caelum_story_chars.txt stands for (its base=), or 0. host_card_alias asks
 * it, so the port of PSO3_TableC34_LookupPair 801E9A58 answers a new card as its base: the figure class lookup
 * PSO3_ModuleTable_FindById 8021259C then finds the base's TCFigureHumor row of the figure table 0x80473130, and the
 * equip visuals take the base's weapon (caelum_sc_weapons.txt lines come first). Without it the card was not in the
 * table and FindById returned the table's first row, the Booma (card 0x56): a new Story Character fought as a Booma
 * (play_1121_073720.q4, 2026-11-21). The Modkit writes no caelum_card_alias.txt line for a Story Character. */
int story_char_base_of(int card) {
    if (card <= 0 || card >= 1000 || story_char_stock(card)) return 0;
    const StoryCharRule* r = story_char_rule(card);
    return r ? r->base : 0;
}

/* ---- deck editor list: rows for the pack's new Story Character cards ----
 * The deck editor's character select screen (TCDeckEdit_SubMenu_SelectChara, vtable 8047EFA8) lists the 24 stock
 * characters by list index 0..23: card id from the s16 table 0x804245F0, the large portrait's four cardtex members
 * from 0x8041DDB8, the row strip's sprite from 0x8041DFB8. BuildCharaList 802882A0 asks Deck_ValidateCharacter
 * 8030B248 for each (other side: left out; not owned: a locked row; else an open row) and stores the rows at
 * self + 0x28 (24 words; the count at + 0x88) with their states at 0x804F1980.
 * The pack's new cards are list indices 24, 25, ... in card id order. The ported readers of those tables call the
 * sc_* helpers below (port.h), which answer the stock values for 0..23. After the original BuildCharaList the hook
 * adds the new cards' rows the same way; rows past the 24th live in a guest buffer {magic, self, rows, states} that
 * is freed with the submenu (Dtor 802897F4). A new card's large portrait is its own big-art slot, cardtex members
 * 4 * (card + 24) + 0..3 (the pack's caelum_cardtex_<member>.gvm); its strip is its own cardtex member (strip=, sc_list_strip) or
 * its base character's. */
#define SC_LIST_STOCK 24u
#define SC_LIST_EXTRA 32u
#define SC_ROWS_MAGIC 0x53435257u   /* "SCRW" */
static int sc_new_cards[SC_LIST_EXTRA];
static int sc_new_count = -1;
static u32 sc_rows_buffer;          /* guest block of the open list's rows 24+, 0 when none */

static void debug_give_card(CPUState* ctx, u32 card, u32 copies);   /* host.c */

static int sc_new_load(void) {
    if (sc_new_count >= 0) return sc_new_count;
    sc_new_count = 0;
    if (story_char_active())
        for (int id = 1; id < 1000 && sc_new_count < (int)SC_LIST_EXTRA; id++)
            if (story_char_rules[id].used && !story_char_stock(id)) sc_new_cards[sc_new_count++] = id;
    return sc_new_count;
}

u32 sc_list_count(CPUState* ctx) { (void)ctx; return SC_LIST_STOCK + (u32)sc_new_load(); }

u32 sc_list_card(CPUState* ctx, u32 index) {
    if (index >= SC_LIST_STOCK && index - SC_LIST_STOCK < (u32)sc_new_load()) return (u32)sc_new_cards[index - SC_LIST_STOCK];
    const u32 at = 0x804245F0u + (index << 1);                              /* as the original: a signed halfword */
    return (u32)(s32)(s16)(gc_read_u32(ctx, at & ~3u) >> ((at & 2u) ? 0 : 16));
}

/* the stock list index (0..23) a list index draws its strip with: itself, or a new card's base character */
static u32 sc_list_stock_index(CPUState* ctx, u32 index) {
    if (index < SC_LIST_STOCK || index - SC_LIST_STOCK >= (u32)sc_new_load()) return index;
    const int base = story_char_rules[sc_new_cards[index - SC_LIST_STOCK]].base;
    for (u32 i = 0; i < SC_LIST_STOCK; i++)
        if ((int)(s16)sc_list_card(ctx, i) == base) return i;
    return 0;
}

/* Whether a cardtex member is a tile of a large portrait (the deck editor's character select screen): the 24 stock
 * characters' tiles 0..95 (table 0x8041DDB8), or a new Story Character's big-art slot 4 * (card + 24) + 0..3. The
 * port of PSO3_TCardModTex_DrawCardSprite 80226418 draws those without its UV inset: the original shrinks the UVs of
 * every sprite kind outside 4..9 by 1/256 on each side (r2-0x41D8), so each 256x256 tile lost its edge texels and the
 * 2x2 picture lost two texel columns / rows at its seams (measured 2 texels on a stock portrait, Break, and on a new
 * one, play_1121_073720.q1, 2026-11-21). The big art of the card view (kind 5, also four tiles) never had the inset. */
int sc_portrait_tile(u32 member) {
    if (member < 4u * SC_LIST_STOCK) return 1;
    const u32 card = member / 4u - SC_LIST_STOCK;
    return member >= 4u * SC_LIST_STOCK && card < 1000u && story_char_active() && story_char_rules[card].used &&
           !story_char_stock((int)card);
}

u32 sc_list_tile(CPUState* ctx, u32 index, u32 k) {
    if (index >= SC_LIST_STOCK && index - SC_LIST_STOCK < (u32)sc_new_load())
        return 4u * ((u32)sc_new_cards[index - SC_LIST_STOCK] + 24u) + k;   /* the new card's big-art slot */
    return gc_read_u32(ctx, 0x8041DDB8u + (index << 4) + (k << 2));
}

u32 sc_list_sprite(CPUState* ctx, u32 index) {
    return gc_read_u32(ctx, 0x8041DFB8u + (sc_list_stock_index(ctx, index) << 2));
}

/* A new card's own strip (strip= of its line): the cardtex member + 1, or 0 for "use sc_list_sprite". The row's layout
 * element then draws that card texture instead of a sprite of the package: PSO3_LayoutElem_SetPackedDrawCallback
 * 80224E6C (element, kind 3 = a member of cardtex_full.afs, member + 1), the call the large portrait's four tiles use
 * (SelectChara ui39.c). PSO3_CardDraw_DrawCardAtCalculatedPoint 802251F8 stretches the texture to the element's size
 * and takes the element's colour, so the strip dims with its row. A later SetTextByIndex on the element (the row
 * scrolled to a stock character) makes it a sprite again (PSO3_LayoutElem_SetText 8024F038 sets the element's kind). */
u32 sc_list_strip(CPUState* ctx, u32 index) {
    (void)ctx;
    if (index < SC_LIST_STOCK || index - SC_LIST_STOCK >= (u32)sc_new_load()) return 0;
    const int member = story_char_rules[sc_new_cards[index - SC_LIST_STOCK]].strip;
    return member >= 0 ? (u32)member + 1u : 0;
}

static int sc_rows_valid(CPUState* ctx, u32 self) {
    return sc_rows_buffer && figure_skin_ram(ctx, sc_rows_buffer) && gc_read_u32(ctx, sc_rows_buffer) == SC_ROWS_MAGIC &&
           gc_read_u32(ctx, sc_rows_buffer + 4u) == self;
}

u32 sc_row_addr(CPUState* ctx, u32 self, u32 row) {
    if (row < SC_LIST_STOCK) return self + 0x28u + (row << 2);
    if (row - SC_LIST_STOCK < SC_LIST_EXTRA && sc_rows_valid(ctx, self)) return sc_rows_buffer + 8u + ((row - SC_LIST_STOCK) << 2);
    return self + 0x28u + ((row % SC_LIST_STOCK) << 2);                     /* (no buffer: a saved state from elsewhere) */
}

u32 sc_state_addr(CPUState* ctx, u32 self, u32 row) {
    if (row < SC_LIST_STOCK) return 0x804F1980u + (row << 2);
    if (row - SC_LIST_STOCK < SC_LIST_EXTRA && sc_rows_valid(ctx, self))
        return sc_rows_buffer + 8u + 4u * SC_LIST_EXTRA + ((row - SC_LIST_STOCK) << 2);
    return 0x804F1980u + ((row % SC_LIST_STOCK) << 2);
}

static void sc_rows_free(CPUState* ctx) {
    if (sc_rows_buffer && figure_skin_ram(ctx, sc_rows_buffer) && gc_read_u32(ctx, sc_rows_buffer) == SC_ROWS_MAGIC) {
        gc_write_u32(ctx, sc_rows_buffer, 0);
        const u32 a[1] = { sc_rows_buffer };
        host_guest_call(ctx, 0x8002C634u, 1, a);                            /* PSO3_SysFree */
    }
    sc_rows_buffer = 0;
}

/* BuildCharaList 802882A0 (self) and the submenu's Dtor 802897F4 (self, flags) */
static bool sc_list_call(CPUState* ctx, u32 address) {
    const u32 self = ctx->gpr[3], ret = ctx->lr & ~3u;
    if (!figure_skin_ram(ctx, self) || (self & 3u)) return false;
    if (address == 0x802897F4u) {                                           /* Dtor: the rows buffer goes with the list */
        if (!sc_rows_valid(ctx, self)) return false;
        const u32 a[2] = { self, ctx->gpr[4] };
        const u32 result = host_guest_call_original(ctx, 0x802897F4u, 2, a);
        sc_rows_free(ctx);
        ctx->gpr[3] = result;
        ctx->pc = ret;
        return true;
    }
    if (!sc_new_load()) return false;
    const u32 a[1] = { self };
    host_guest_call_original(ctx, 0x802882A0u, 1, a);                       /* the 24 stock characters */
    sc_rows_free(ctx);                                                      /* (a list built again) */
    const u32 player = gc_read_u32(ctx, self + 0x1Cu);
    for (int n = 0; n < sc_new_count; n++) {
        const u32 card = (u32)sc_new_cards[n];
        if (story_char_rules[card].unlock) {                                /* Auto-unlock: the card is the unlock */
            const u32 own[2] = { player, card };
            if (!host_guest_call(ctx, 0x802A2318u, 2, own)) {
                debug_give_card(ctx, card, 1);
                if (host_guest_call(ctx, 0x802A2318u, 2, own))              /* refused when the card is not defined */
                    printf("  [mods] story character: card %u unlocked (one copy given)\n", card);
            }
        }
        const u32 v[4] = { card, player, 0, 1 };
        const u32 flags = host_guest_call(ctx, 0x8030B248u, 4, v);          /* PSO3_Deck_ValidateCharacter */
        if (story_char_trace()) { printf("  [story char] list: card %u flags %X\n", card, flags); fflush(stdout); }
        if (flags & 0x3202u) continue;                                      /* the other side's, or not a character card */
        u32 count = gc_read_u32(ctx, self + 0x88u);
        if (count >= SC_LIST_STOCK + SC_LIST_EXTRA) break;
        if (count >= SC_LIST_STOCK && !sc_rows_valid(ctx, self)) {
            const u32 sz[1] = { 8u + 8u * SC_LIST_EXTRA };
            const u32 block = host_guest_call(ctx, 0x8002C654u, 1, sz);     /* PSO3_SysAlloc */
            if (!block) break;
            for (u32 i = 0; i < 8u + 8u * SC_LIST_EXTRA; i += 4) gc_write_u32(ctx, block + i, 0);
            gc_write_u32(ctx, block, SC_ROWS_MAGIC);
            gc_write_u32(ctx, block + 4u, self);
            sc_rows_buffer = block;
        }
        const int locked = (flags & 0x400u) != 0;                           /* not owned: a "?" row, as the stock ones */
        gc_write_u32(ctx, sc_row_addr(ctx, self, count), locked ? 0xFFFFFFFFu : SC_LIST_STOCK + (u32)n);
        gc_write_u32(ctx, sc_state_addr(ctx, self, count), locked ? 4u : 1u);
        gc_write_u32(ctx, self + 0x88u, count + 1u);
    }
    fflush(stdout);
    ctx->pc = ret;
    return true;
}

static StoryCharSlot* story_char_slot(u32 fig) {
    for (int i = 0; i < STORY_CHAR_SLOTS; i++)
        if (story_char_slots[i].s.state && story_char_slots[i].s.fig == fig) return &story_char_slots[i];
    return NULL;
}

/* End a slot. Its TBinModel is released only when it still is the loaded model: after a saved state was loaded the
 * slot may describe memory that now holds something else. */
static void story_char_drop(CPUState* ctx, StoryCharSlot* s) {
    const u32 obj = figure_skin_ram(ctx, s->s.obj);
    const int loaded = obj && (gc_read_u32(ctx, obj) & 0x400u) && figure_skin_ram(ctx, gc_read_u32(ctx, obj + 0x430u)) &&
                       (s->s.state != 4 || gc_read_u32(ctx, obj + 0x430u) == s->table);
    if (loaded) figure_skin_release(ctx, &s->s);
    memset(s, 0, sizeof *s);
}

/* the figure's slot for this card, started when new; NULL when no slot is free */
static StoryCharSlot* story_char_begin(CPUState* ctx, u32 fig, int card, const StoryCharRule* rule) {
    StoryCharSlot* s = story_char_slot(fig);
    if (s && s->s.card != card) { story_char_drop(ctx, s); s = NULL; }   /* another card at this address */
    if (s) return s;
    for (int i = 0; i < STORY_CHAR_SLOTS && !s; i++)
        if (!story_char_slots[i].s.state) s = &story_char_slots[i];
    if (!s) return NULL;
    memset(s, 0, sizeof *s);
    s->s.fig = fig; s->s.card = card; s->s.model = rule->skin.model; s->s.state = 3;
    if (figure_skin_start(ctx, &s->s, &rule->skin)) s->s.state = 1;
    return s;
}

/* 1 when the load is over (ready or failed), 0 while the figure must wait */
static int story_char_poll(CPUState* ctx, StoryCharSlot* s, const StoryCharRule* rule) {
    if (s->s.state != 1) return 1;
    if (gc_read_u32(ctx, s->s.obj) & 0x400u) { s->s.state = 2; return 1; }
    if (++s->s.waits > FIGURE_SKIN_WAIT) {
        printf("  [mods] story character: card %d: %s did not load, stock look kept\n", s->s.card, rule->skin.bml);
        fflush(stdout);
        s->s.state = 3;
        return 1;
    }
    return 0;
}

/* the model's node tree and texture list, compared with the player's loaded body; 1 when it may be drawn */
static int story_char_check(CPUState* ctx, StoryCharSlot* s, const StoryCharRule* rule, u32 stock_root) {
    const u32 table = gc_read_u32(ctx, s->s.obj + 0x430u);
    if (!figure_skin_ram(ctx, table)) { s->s.state = 3; return 0; }
    const u32 node = gc_read_u32(ctx, table + 0x10u * (u32)s->s.model + 8u);
    const u32 tex = gc_read_u32(ctx, table + 0x10u * (u32)s->s.model + 0xCu);
    static s16 a[512], b[512];
    const int na = figure_skin_tree(ctx, stock_root, a, 512);
    const int nb = figure_skin_tree(ctx, node, b, 512);
    if (na != STORY_CHAR_NODES || nb != na || memcmp(a, b, sizeof(s16) * (size_t)na)) {
        printf("  [mods] story character: card %d: %s model %d has %d nodes, the body %d; the node trees differ, stock look kept\n",
               s->s.card, rule->skin.bml, s->s.model, nb, na);
        fflush(stdout);
        s->s.state = 3;
        return 0;
    }
    if (!figure_skin_ram(ctx, tex)) {
        printf("  [mods] story character: card %d: %s model %d has no texture list, stock look kept\n", s->s.card,
               rule->skin.bml, s->s.model);
        fflush(stdout);
        s->s.state = 3;
        return 0;
    }
    s->table = table; s->node = node; s->tex = tex;
    s->s.state = 4;
    printf("  [mods] story character: card %d wears %s model %d (%d nodes)\n", s->s.card, rule->skin.bml, s->s.model, na);
    fflush(stdout);
    return 1;
}

/* a checked slot still describes a loaded model (a saved state loaded since may have replaced the memory) */
static int story_char_valid(CPUState* ctx, const StoryCharSlot* s) {
    return figure_skin_ram(ctx, s->s.obj) && (gc_read_u32(ctx, s->s.obj) & 0x400u) &&
           gc_read_u32(ctx, s->s.obj + 0x430u) == s->table &&
           gc_read_u32(ctx, s->table + 0x10u * (u32)s->s.model + 8u) == s->node &&
           gc_read_u32(ctx, s->table + 0x10u * (u32)s->s.model + 0xCu) == s->tex;
}

/* The card of a menu character model (TMenuCharModel kind 7) that has a single model, else NULL. Reads memory only. */
static const StoryCharRule* story_char_menu_rule(CPUState* ctx, u32 self, int* card) {
    if (!figure_skin_ram(ctx, self) || (self & 3u) || gc_read_u32(ctx, self + 0x104u) != 7u) return NULL;
    *card = (int)(s16)(gc_read_u32(ctx, self + 0x12Cu) & 0xFFFFu);
    const StoryCharRule* rule = story_char_rule(*card);
    return rule && rule->skin.bml[0] ? rule : NULL;
}

/* TMenuCharModel_Update / DrawCharacter / Dtor (see the top of the file) */
static bool story_char_menu_call(CPUState* ctx, u32 address) {
    const u32 self = ctx->gpr[3], ret = ctx->lr & ~3u;
    if (address == 0x802A61C4u) {                                           /* Dtor(self, flags) */
        StoryCharSlot* s = figure_skin_ram(ctx, self) ? story_char_slot(self) : NULL;
        if (!s) return false;
        if (story_char_trace()) { printf("  [story char] menu Dtor %08X card %d\n", self, s->s.card); fflush(stdout); }
        const u32 a[2] = { self, ctx->gpr[4] };
        const u32 result = host_guest_call_original(ctx, 0x802A61C4u, 2, a);
        if ((s = story_char_slot(self)) != NULL) story_char_drop(ctx, s);
        ctx->gpr[3] = result;
        ctx->pc = ret;
        return true;
    }
    int card = 0;
    const StoryCharRule* rule = story_char_menu_rule(ctx, self, &card);
    if (address == 0x802A5C40u) {                                           /* Update(self) */
        StoryCharSlot* s = figure_skin_ram(ctx, self) ? story_char_slot(self) : NULL;
        if (!rule && !s) return false;
        const u32 a[1] = { self };
        const u32 result = host_guest_call_original(ctx, 0x802A5C40u, 1, a);
        rule = story_char_menu_rule(ctx, self, &card);                      /* the update may have changed its card */
        s = story_char_slot(self);
        if (s && (!rule || s->s.card != card || !gc_read_u32(ctx, self + 0x188u))) { story_char_drop(ctx, s); s = NULL; }
        if (rule && gc_read_u32(ctx, self + 0x188u) && gc_read_u32(ctx, self + 0xFCu) >= 2u) {
            if (!s && story_char_trace()) { printf("  [story char] menu model %08X card %d\n", self, card); fflush(stdout); }
            s = story_char_begin(ctx, self, card, rule);
            if (s) story_char_poll(ctx, s, rule);
        }
        ctx->gpr[3] = result;
        ctx->pc = ret;
        return true;
    }
    /* DrawCharacter(self, scale, texture flag) */
    if (!rule) return false;
    StoryCharSlot* s = story_char_slot(self);
    if (!s || s->s.card != card) return false;
    const u32 loader = figure_skin_ram(ctx, gc_read_u32(ctx, self + 0x188u));
    if (!loader || gc_read_u32(ctx, loader + 0x4A8u) != 0 || !gc_read_u32(ctx, loader + 0x4A4u)) return false;
    if (s->s.state == 4 && !story_char_valid(ctx, s)) { memset(s, 0, sizeof *s); return false; }   /* a loaded saved state */
    if (s->s.state == 2) story_char_check(ctx, s, rule, gc_read_u32(ctx, loader + 0x4A4u));   /* (no guest code) */
    if (s->s.state != 4) return false;
    const u32 body = gc_read_u32(ctx, loader + 0x4A4u), t0 = gc_read_u32(ctx, loader + 0x490u), t1 = gc_read_u32(ctx, loader + 0x494u);
    const u32 hair = gc_read_u32(ctx, loader + 0x498u), cap = gc_read_u32(ctx, loader + 0x49Cu), saved = story_char_menu_head;
    gc_write_u32(ctx, loader + 0x4A4u, s->node);
    gc_write_u32(ctx, loader + 0x490u, gc_read_u32(ctx, s->tex));
    gc_write_u32(ctx, loader + 0x494u, gc_read_u32(ctx, s->tex + 4u));
    gc_write_u32(ctx, loader + 0x498u, 0);
    gc_write_u32(ctx, loader + 0x49Cu, 0);
    story_char_menu_head = gc_read_u32(ctx, loader + 0x4A0u);
    const u32 a[3] = { self, ctx->gpr[4], ctx->gpr[5] };
    host_guest_call_original(ctx, 0x802A54A8u, 3, a);
    story_char_menu_head = saved;
    gc_write_u32(ctx, loader + 0x4A4u, body);
    gc_write_u32(ctx, loader + 0x490u, t0);
    gc_write_u32(ctx, loader + 0x494u, t1);
    gc_write_u32(ctx, loader + 0x498u, hair);
    gc_write_u32(ctx, loader + 0x49Cu, cap);
    ctx->pc = ret;
    return true;
}

/* The guest copy of a new card's own appearance record. Both callers of GetAppearanceForCard copy the 0x50 bytes at
 * once (TCFigureHumor_Ctor to figure +0x8C4, TMenuCharModel kind 7 to +0x138), but the address must be guest memory:
 * a small block {magic, card, record}. A saved state or a heap reset can take the block away, so it is checked word
 * by word before each use and made again when anything differs; an old block is never written to. */
#define SC_APP_MAGIC 0x53434150u   /* "SCAP" */
static u32 story_char_appearance(CPUState* ctx, int card, StoryCharRule* rule) {
    u32 words[STORY_CHAR_APPEARANCE / 4];
    for (u32 i = 0; i < STORY_CHAR_APPEARANCE / 4; i++)
        words[i] = ((u32)rule->app_record[4 * i] << 24) | ((u32)rule->app_record[4 * i + 1] << 16) |
                   ((u32)rule->app_record[4 * i + 2] << 8) | rule->app_record[4 * i + 3];
    u32 block = rule->app_block;
    int ok = block && !(block & 3u) && figure_skin_ram(ctx, block) == block &&
             (u64)(block - GC_RAM_BASE) + 8u + STORY_CHAR_APPEARANCE <= ctx->ram_size &&
             gc_read_u32(ctx, block) == SC_APP_MAGIC && gc_read_u32(ctx, block + 4u) == (u32)card;
    for (u32 i = 0; ok && i < STORY_CHAR_APPEARANCE / 4; i++) ok = gc_read_u32(ctx, block + 8u + 4u * i) == words[i];
    if (!ok) {
        const u32 sz[1] = { 8u + STORY_CHAR_APPEARANCE };
        block = host_guest_call(ctx, 0x8002C654u, 1, sz);                   /* PSO3_SysAlloc */
        if (!block) return 0;
        gc_write_u32(ctx, block, SC_APP_MAGIC);
        gc_write_u32(ctx, block + 4u, (u32)card);
        for (u32 i = 0; i < STORY_CHAR_APPEARANCE / 4; i++) gc_write_u32(ctx, block + 8u + 4u * i, words[i]);
        rule->app_block = block;
    }
    return block + 8u;
}

/* ---- deck tile: the face on a deck's tile in the deck editor's deck list ----
 * TCCAeObjDeckCharaImage_Render 802EAA00 (the tile's "ae_deck_chara" package, card id at +0x24) asks
 * PSO3_Table26_GetValue 802EAD90 (ported port_Table26_GetValue) for the card's picture: 26 pairs {s16 card, u32 number}
 * at 0x8042B278 (the 24 Story Characters and cards 702, 703), numbers 3216..3265; -1 for any other card, and the tile
 * then draws nothing (a new Story Character's decks had blank tiles, 2026-11-21). The number is a kind-4 card sprite
 * (PSO3_LayoutElem_SetPackedDrawCallback(elem, 2, 4, number + 1)): member `number` of cardtex_full.afs (group base 0),
 * a 256x256 texture of which the top-left 131x93 is shown (sprite record 0x80477580: u1 130, v1 92 of 255). A new
 * card answers its deck= member (the pack's caelum_cardtex_<member>.gvm), or else its base character's number. */
#define SC_DECK_TABLE 0x8042B278u
#define SC_DECK_PAIRS 26u
static u32 sc_deck_number(CPUState* ctx, int card) {
    for (u32 i = 0; i < SC_DECK_PAIRS; i++)
        if ((int)(s16)(gc_read_u32(ctx, SC_DECK_TABLE + 8u * i) >> 16) == card) return gc_read_u32(ctx, SC_DECK_TABLE + 8u * i + 4u);
    return 0xFFFFFFFFu;
}

static bool story_char_call(CPUState* ctx, u32 address) {
    switch (address) {
    case 0x802EAD90u: {                                                     /* PSO3_Table26_GetValue(card): deck tile */
        const int card = (int)(s16)ctx->gpr[3];
        if (!story_char_active() || card <= 0 || card >= 1000 || story_char_stock(card) || !story_char_rules[card].used)
            return false;
        const StoryCharRule* r = &story_char_rules[card];
        ctx->gpr[3] = r->deck >= 0 ? (u32)r->deck : sc_deck_number(ctx, r->base);
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    case 0x80200170u:                                                       /* GetAppearanceForCard(card, seat) */
    case 0x802C9848u: {                                                     /* CharModel_ResolveVariant(card) */
        if (!story_char_active()) return false;
        const int card = (int)(s16)(ctx->gpr[3] & 0xFFFFu);
        const StoryCharRule* rule = story_char_rule(card);
        if (!rule || story_char_stock(card)) return false;
        if (address == 0x802C9848u && (rule->variant >= 0 || rule->skin.bml[0] || rule->app_ok)) {
            /* a single model needs no story textures; its own appearance record is drawn from that record's parts */
            ctx->gpr[3] = rule->variant >= 0 ? (u32)rule->variant : 0x18u;
            ctx->pc = ctx->lr & ~3u;
            return true;
        }
        if (address == 0x80200170u && rule->app_ok) {                       /* its own appearance record */
            const u32 ret = ctx->lr & ~3u, saved_lr = ctx->lr;
            const u32 record = story_char_appearance(ctx, card, (StoryCharRule*)rule);
            ctx->lr = saved_lr;
            if (record) {
                if (story_char_trace()) { printf("  [story char] card %d: own appearance record at %08X\n", card, record); fflush(stdout); }
                ctx->gpr[3] = record;
                ctx->pc = ret;
                return true;
            }
            ctx->gpr[3] = (u32)(u16)card;                                   /* no memory: the base's (below) */
        }
        ctx->gpr[3] = (u32)rule->base;                                      /* the original answers for the base card */
        return false;
    }
    case 0x800D818Cu:                                                       /* TObjPlayer_DrawAttachedParts(player) */
        if (!story_char_drawing || ctx->gpr[3] != story_char_drawing) return false;
        ctx->pc = ctx->lr & ~3u;                                            /* the head, hair and cap are in the model */
        return true;
    case 0x800CDBDCu:                                                       /* TObjPlayer_DrawEnvMapped(model) */
        if (!story_char_menu_head || ctx->gpr[3] != story_char_menu_head) return false;
        ctx->pc = ctx->lr & ~3u;                                            /* the menu character's stock head */
        return true;
    case 0x802882A0u: case 0x802897F4u:                                     /* deck editor character list */
        return story_char_active() ? sc_list_call(ctx, address) : false;
    case 0x802A5C40u: case 0x802A54A8u: case 0x802A61C4u:
        return story_char_active() ? story_char_menu_call(ctx, address) : false;
    case 0x80200104u:                                                       /* TCFigureHumor_LoadModels(fig) */
    case 0x80200DF4u:                                                       /* TCFigureHumor_DrawBodyIfOwned(fig) */
    case 0x80200E3Cu:                                                       /* TCFigureHumor_Dtor(fig, flags) */
        break;
    default:
        return false;
    }
    if (!story_char_active()) return false;
    const u32 fig = ctx->gpr[3], ret = ctx->lr & ~3u;
    if (!figure_skin_ram(ctx, fig) || (fig & 3u)) return false;
    if (address == 0x80200E3Cu) {                                           /* Dtor: original, then release */
        StoryCharSlot* s = story_char_slot(fig);
        if (!s) return false;
        if (story_char_trace()) { printf("  [story char] Dtor fig %08X card %d\n", fig, s->s.card); fflush(stdout); }
        const u32 a[2] = { fig, ctx->gpr[4] };
        const u32 result = host_guest_call_original(ctx, 0x80200E3Cu, 2, a);
        if ((s = story_char_slot(fig)) != NULL) story_char_drop(ctx, s);
        ctx->gpr[3] = result;
        ctx->pc = ret;
        return true;
    }
    if (gc_read_u32(ctx, fig + 0x18u) != STORY_CHAR_HUMOR_VTABLE) return false;
    const int card = figure_skin_card(ctx, fig);
    const StoryCharRule* rule = story_char_rule(card);
    if (!rule || !rule->skin.bml[0]) return false;
    const u32 a[1] = { fig };
    if (address == 0x80200104u) {                                           /* LoadModels */
        u32 result = host_guest_call_original(ctx, 0x80200104u, 1, a);
        if (result != 0) {
            StoryCharSlot* s = story_char_begin(ctx, fig, card, rule);
            if (s && !story_char_poll(ctx, s, rule)) result = 0;            /* the figure waits for the model too */
        }
        if (story_char_trace()) { printf("  [story char] LoadModels fig %08X card %d -> %u\n", fig, card, result); fflush(stdout); }
        ctx->gpr[3] = result;
        ctx->pc = ret;
        return true;
    }
    /* DrawBodyIfOwned */
    StoryCharSlot* s = story_char_slot(fig);
    if (s && s->s.card != card) { memset(s, 0, sizeof *s); s = NULL; }
    if (s && s->s.state == 4 && !story_char_valid(ctx, s)) { memset(s, 0, sizeof *s); s = NULL; }   /* a loaded saved state */
    const u32 player = gc_read_u32(ctx, fig + 0x14u);
    const int body = figure_skin_ram(ctx, player) && gc_read_u32(ctx, player + 0x18u) == STORY_CHAR_PLAYER_VTABLE &&
                     gc_read_u32(ctx, player + 0xCFCu) == 0 && gc_read_u32(ctx, player + 0x34u) != 0;
    if (!body) return false;                                                /* still loading, or not this figure's player */
    /* From here the call is always answered: the load below runs guest code, which changes the registers the
     * original would start from (the item-skin lesson, figure_skin.h). */
    if (!s) s = story_char_begin(ctx, fig, card, rule);                     /* not loaded at LoadModels: start now */
    if (s) {
        story_char_poll(ctx, s, rule);
        if (s->s.state == 2) story_char_check(ctx, s, rule, gc_read_u32(ctx, player + 0x34u));
    }
    if (!s || s->s.state != 4) {                                            /* the stock look */
        host_guest_call_original(ctx, 0x80200DF4u, 1, a);
        ctx->pc = ret;
        return true;
    }
    const u32 w34 = gc_read_u32(ctx, player + 0x34u), wcf4 = gc_read_u32(ctx, player + 0xCF4u), wcf8 = gc_read_u32(ctx, player + 0xCF8u);
    const u32 saved = story_char_drawing;
    gc_write_u32(ctx, player + 0x34u, s->node);
    gc_write_u32(ctx, player + 0xCF4u, gc_read_u32(ctx, s->tex));
    gc_write_u32(ctx, player + 0xCF8u, gc_read_u32(ctx, s->tex + 4u));
    story_char_drawing = player;
    host_guest_call_original(ctx, 0x80200DF4u, 1, a);
    story_char_drawing = saved;
    gc_write_u32(ctx, player + 0x34u, w34);
    gc_write_u32(ctx, player + 0xCF4u, wcf4);
    gc_write_u32(ctx, player + 0xCF8u, wcf8);
    ctx->pc = ret;
    return true;
}
#endif   /* STORY_CHAR_PARSE_ONLY */
#endif
