/* music_ext.h - new music from a modpack: caelum_music.txt (pso_ep3_caelum_jukebox.md). The lobby data-file system of
 * lobby_ext.h applied to the online lobby jukebox and the game's music choices. Included after city_ext.h.
 *
 * caelum_music.txt, one entry per line ('#' comments; labels are UTF-8, the rest of the line):
 *     price <meseta>                 the jukebox price of a song (0..999999; the game's own price is 100)
 *     music <number> <file.adx> <label>  a new music track, number 10..73 (the game's own ten are 0..9): the story
 *                                    city takes it through quest opcode set_bgm <number>
 *     jukebox <file.adx> [label]     a song after the jukebox's 52 (song 53, 54, ...); without a label the label of
 *                                    the file's music line, else the file name
 *     map <map number> <file.adx>    the music of battles on that battle map (it wins over stage)
 *     stage <stage id> <file.adx>    the music of battles on that battle stage (0..0x13, decimal or 0x..)
 * A file is any .adx stream of an active modpack or the disc, up to 31 characters ([A-Za-z0-9_.-]); a line whose file
 * is not served is skipped.
 *
 * How the game plays them (PAL; port functions and Ghidra names, pso_ep3_music_assignment.md):
 *   - The jukebox (TObjJukeBox_Update 8030E1B4, port_TObjJukeBox_Update) opens PSO3_TObjJukeBox_CreateSongMenu 8030DDD8: a
 *     scroll menu of 0x34 rows, song i (label text group 2 id 0x178+i) listed when PSO3_Flag_TestBit(i) 8030DD48 says
 *     so (songs 0-19 always, 20-51 by the mask at r13-0x3A84), disabled while the Meseta (r13-0x3998,
 *     PSO3_Global_Get3998 80316324) is below 100. The help window (PSO3_TObjJukeBox_CreateHelpWindow 8030DD78) shows
 *     text 2/0x1AD, "Only 100 Meseta per song!". A pick sends PSO3_NetRandSeq_Request(0, 100) 80316180 = BA flag 2,
 *     spend 100 (the server only checks the funds); on success the 6xBF subcommand carries the row's id (a u32) to
 *     every client, and each one runs PSO3_Sub6xBF_PlayBgm 8030DC7C -> PSO3_JukeBox_PlayTrack 8030DCF4, which plays
 *     0x8048A074[id] for id < 0x34 (unlock bit set) and ignores any other id.
 *   - Story city music: quest opcode set_bgm (0xEB) -> TQuestBgmCtrl_Update -> PSO3_DeckID_SetIfBattleMode2 802CB56C
 *     (stores the number in saved game data, deck id 0x28 Hunters / 0x29 Arkz, only 0..9), then
 *     PSO3_Battle_GetStageBgmFile 802CB5D0 plays 0x804811A8[number] (an out-of-range number plays entry 0).
 *   - Battle music: PSO3_TCGame_Update calls PSO3_TCGame_GetStageBgmFile 80229F7C (the leaf port) with the stage id;
 *     the battle's map file sits in the current-map buffer 0x804EBF68 (PSO3_TCardMapData_LoadIntoCurrent 80285D8C,
 *     the file's layout: big-endian map number at +4).
 *   - All of them end in PSO3_BGM_PlayFile 8013125C (a file name; Caelum's file lookup asks the modpacks first).
 *
 * What Caelum does (all five functions are ported, so same-chunk callers reach this through pso_port_entry):
 *   - CreateSongMenu: with a price or jukebox lines, builds the menu itself: the stock rows exactly as the game, then
 *     one row per jukebox line (id 0x34 + k, label from the file), all disabled while the Meseta is below the price;
 *   - CreateHelpWindow: with a price other than 100, the help text's "100" (ASCII or full-width) reads the price;
 *   - NetRandSeq_Request(0, 100): the spend asks for the price (the shop's gacha calls it with a first argument >= 1);
 *   - JukeBox_PlayTrack(id) for 0x34 + k: plays that line's file (6xBF from any client; a stock client ignores the id);
 *   - DeckID_SetIfBattleMode2(10 + k) stores the new number in story mode, and Battle_GetStageBgmFile answers its file;
 *   - TCGame_GetStageBgmFile answers the map's or the stage's file.
 * The file is gameplay data, not cosmetic (pso_mod_cosmetic_file leaves it out, user decision 2026-11-14): online it
 * is read only from a pack the server provides for the session, so the jukebox price is the server's choice. A pack
 * the player installed is switched off online (and reading the file offline forces the clean online restart, as card
 * data does). The client sends the amount and the server only checks the funds.
 * Test aids: PSO_JUKEBOX_TEST_PLAY=<song id> plays that song as a 6xBF would, when the song menu opens;
 * PSO_JUKEBOX_TEST_SPEND=1 makes the spend request (as a pick would) when the song menu opens. */
#ifndef PSO_MUSIC_EXT_H
#define PSO_MUSIC_EXT_H
#ifndef _WIN32
#include <iconv.h>
#endif

#define MUSIC_EXT_BASE    (CAELUM_GUEST_RESERVE + 0x3000u)   /* after the city list (0x2000-0x207F) */
#define MUSIC_EXT_FILES   (MUSIC_EXT_BASE + 0x0000u)         /* MUSIC_EXT_MAX_FILES x 32: file names */
#define MUSIC_EXT_LABELS  (MUSIC_EXT_BASE + 0x2000u)         /* MUSIC_EXT_MAX_SONGS x 64: jukebox labels, game text */
#define MUSIC_EXT_HELP    (MUSIC_EXT_BASE + 0x3000u)         /* 0x400: the help text with the price */
#define MUSIC_EXT_MAX_FILES 256
#define MUSIC_EXT_MAX_TRACKS 64
#define MUSIC_EXT_MAX_SONGS 64
#define MUSIC_EXT_MAX_MAPS  64
#define MUSIC_STOCK_SONGS 0x34u
#define MUSIC_STOCK_STORY 10u
#define MUSIC_STOCK_PRICE 100u
enum {
    MUSIC_FN_SONG_MENU = 0x8030DDD8u, MUSIC_FN_HELP_WINDOW = 0x8030DD78u, MUSIC_FN_SPEND = 0x80316180u,
    MUSIC_FN_PLAY_TRACK = 0x8030DCF4u, MUSIC_FN_SET_STORY = 0x802CB56Cu, MUSIC_FN_STORY_FILE = 0x802CB5D0u,
    MUSIC_FN_STAGE_FILE = 0x80229F7Cu,
    MUSIC_FN_PLAY_FILE = 0x8013125Cu, MUSIC_FN_STORY_ACTIVE = 0x802CC034u, MUSIC_FN_DECKID_GET = 0x80296C3Cu,
    MUSIC_FN_DECKID_SET = 0x80296C98u, MUSIC_FN_TEXT2 = 0x80025C28u, MUSIC_FN_WIDGET_POS = 0x80172E40u,
    MUSIC_FN_MENU_SCROLL = 0x8016C874u, MUSIC_FN_SET74 = 0x8015336Cu, MUSIC_FN_MESETA = 0x80316324u,
    MUSIC_FN_FLAG_TEST = 0x8030DD48u, MUSIC_FN_ADD_ITEM = 0x8016C62Cu, MUSIC_FN_ADD_ITEM_OFF = 0x8016C4BCu,
    MUSIC_FN_SCROLL_BOTTOM = 0x8016BF1Cu, MUSIC_FN_LAYOUT = 0x8016BD60u, MUSIC_FN_MESSAGE_NEW = 0x80170234u,
    MUSIC_FN_ADD_LINE = 0x8017017Cu,
    MUSIC_SIDE_WORD = 0x8057DB18u,      /* r13-0x4408: 0 Hunters, else Arkz */
    MUSIC_LANGUAGE_WORD = 0x8057C51Cu,  /* r13-0x5A04: game language, 0 = Japanese */
    MUSIC_CURRENT_MAP = 0x804EBF6Cu     /* map number of the current-map buffer 0x804EBF68 */
};

typedef struct { int file; char label[64]; } MusicExtSong;
typedef struct { int number, file; } MusicExtMap;
static char music_ext_file[MUSIC_EXT_MAX_FILES][32];
static int music_ext_files;
static int music_ext_track[MUSIC_EXT_MAX_TRACKS];          /* music number 10 + k -> file + 1, 0 = none */
static char music_ext_track_label[MUSIC_EXT_MAX_TRACKS][64];
static int music_ext_tracks;                               /* highest music number + 1 - 10, 0 = none */
static MusicExtSong music_ext_song[MUSIC_EXT_MAX_SONGS];   /* jukebox song 0x34 + k */
static int music_ext_songs;
static MusicExtMap music_ext_map[MUSIC_EXT_MAX_MAPS];
static int music_ext_maps;
static int music_ext_stage[0x14];                          /* stage -> file + 1, 0 = stock */
static long music_ext_price = -1;                          /* -1 = the game's 100 */
static u32 music_ext_file_off, music_ext_file_len, music_ext_file_sum;
static int music_ext_count(void) { int n = 0; for (int k = 0; k < music_ext_tracks; k++) n += music_ext_track[k] != 0; return n; }
static int music_ext_written_language = -1;                /* the language the guest strings were written for */

static int music_ext_name_ok(const char* s) {
    const size_t n = strlen(s);
    if (n < 5 || n > 31) return 0;
    for (size_t i = 0; i < n; i++)
        if (!(isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '.' || s[i] == '-')) return 0;
    return !strcmp(s + n - 4, ".adx") || !strcmp(s + n - 4, ".ADX");
}

static int music_ext_file_index(const char* name) {
    for (int i = 0; i < music_ext_files; i++) if (!strcmp(music_ext_file[i], name)) return i;
    if (music_ext_files >= MUSIC_EXT_MAX_FILES) return -1;
    snprintf(music_ext_file[music_ext_files], 32, "%s", name);
    return music_ext_files++;
}

static void music_ext_trim(char* s) {
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}

/* a UTF-8 label in the game's text encoding: Shift-JIS for Japanese, Latin-1 for the others (card_text.encoding) */
static void music_ext_encode(const char* utf8, int japanese, char* out, size_t room) {
    out[0] = 0;
    if (!room) return;
#ifdef _WIN32
    wchar_t wide[128];
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, 128);
    if (n <= 0) { snprintf(out, room, "%s", utf8); return; }
    const int m = WideCharToMultiByte(japanese ? 932 : 28591, 0, wide, -1, out, (int)room, "?", NULL);
    if (m <= 0) snprintf(out, room, "%s", utf8);
    out[room - 1] = 0;
#else
    iconv_t cd = iconv_open(japanese ? "SHIFT_JIS//TRANSLIT" : "ISO-8859-1//TRANSLIT", "UTF-8");
    if (cd == (iconv_t)-1) { snprintf(out, room, "%s", utf8); return; }
    char* in = (char*)utf8; size_t inleft = strlen(utf8);
    char* o = out; size_t oleft = room - 1;
    while (inleft && iconv(cd, &in, &inleft, &o, &oleft) == (size_t)-1) {
        if (!oleft) break;
        *o++ = '?'; oleft--; in++; inleft--;            /* not in the game's font: '?' */
        while (inleft && ((unsigned char)*in & 0xC0) == 0x80) { in++; inleft--; }
    }
    *o = 0;
    iconv_close(cd);
#endif
}

/* (re)reads caelum_music.txt when the file the lookup finds changes; `full` also compares its content (the menu and
 * a battle start, where packs may have changed since: online mode, server packs) */
static void music_ext_read(int full) {
    u32 off = 0, len = 0;
    const int found = host_fst_find_exact("caelum_music.txt", &off, &len) && len && len <= 65536;
    if (!found) off = len = 0;
    if (!full && off == music_ext_file_off && len == music_ext_file_len) return;
    char* text = NULL;
    u32 sum = 0;
    if (found) {
        text = (char*)malloc(len + 1);
        if (!text || !host_disc_read(off, text, len)) { free(text); text = NULL; off = len = 0; }
        else { text[len] = 0; for (u32 i = 0; i < len; i++) sum = sum * 31u + (u8)text[i]; }
    }
    if (off == music_ext_file_off && len == music_ext_file_len && sum == music_ext_file_sum) { free(text); return; }
    music_ext_file_off = off; music_ext_file_len = len; music_ext_file_sum = sum;
    music_ext_files = music_ext_tracks = music_ext_songs = music_ext_maps = 0;
    memset(music_ext_track, 0, sizeof music_ext_track);
    memset(music_ext_stage, 0, sizeof music_ext_stage);
    music_ext_price = -1;
    music_ext_written_language = -1;
    if (!text) return;
    for (char* line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') continue;
        char key[16] = "", a[64] = "", b[64] = "";
        int used = 0;
        if (sscanf(line, "%15s %63s %n", key, a, &used) < 2) { printf("  [mods] caelum_music.txt: skipped \"%.60s\"\n", line); continue; }
        char* rest = used ? line + used : line + strlen(line);
        music_ext_trim(rest);
        if (!strcmp(key, "price")) {
            char* end;
            const long p = strtol(a, &end, 10);
            if (*end || p < 0 || p > 999999) { printf("  [mods] caelum_music.txt: bad price \"%s\"\n", a); continue; }
            music_ext_price = p;
            continue;
        }
        if (!strcmp(key, "map") || !strcmp(key, "stage")) {
            char* end;
            const long n = strtol(a, &end, 0);
            if (sscanf(rest, "%63s", b) != 1 || *end || n < 0 || (!strcmp(key, "stage") ? n >= 0x14 : n > 0xFFFF) ||
                !music_ext_name_ok(b)) {
                printf("  [mods] caelum_music.txt: skipped \"%.60s\"\n", line);
                continue;
            }
            u32 foff = 0, flen = 0;
            if (!host_fst_find_exact(b, &foff, &flen) || !flen) { printf("  [mods] caelum_music.txt: %s is not served\n", b); continue; }
            const int f = music_ext_file_index(b);
            if (f < 0) continue;
            if (!strcmp(key, "stage")) music_ext_stage[n] = f + 1;
            else if (music_ext_maps < MUSIC_EXT_MAX_MAPS) { music_ext_map[music_ext_maps].number = (int)n; music_ext_map[music_ext_maps++].file = f; }
            continue;
        }
        if (strcmp(key, "music") && strcmp(key, "jukebox")) { printf("  [mods] caelum_music.txt: skipped \"%.60s\"\n", line); continue; }
        int number = 0;
        if (!strcmp(key, "music")) {   /* music <number> <file> <label>: the file comes next */
            char* end;
            number = (int)strtol(a, &end, 10);
            int used2 = 0;
            if (*end || number < (int)MUSIC_STOCK_STORY || number >= (int)MUSIC_STOCK_STORY + MUSIC_EXT_MAX_TRACKS ||
                sscanf(rest, "%63s %n", a, &used2) < 1) {
                printf("  [mods] caelum_music.txt: skipped \"%.60s\"\n", line);
                continue;
            }
            rest = used2 ? rest + used2 : rest + strlen(rest);
        }
        if (!music_ext_name_ok(a)) { printf("  [mods] caelum_music.txt: bad file name \"%.40s\"\n", a); continue; }
        u32 foff = 0, flen = 0;
        if (!host_fst_find_exact(a, &foff, &flen) || !flen) { printf("  [mods] caelum_music.txt: %s is not served\n", a); continue; }
        const int f = music_ext_file_index(a);
        if (f < 0) continue;
        if (rest[0] == '"' && strlen(rest) >= 2 && rest[strlen(rest) - 1] == '"') { rest[strlen(rest) - 1] = 0; rest++; }
        if (!strcmp(key, "music")) {
            const int k = number - (int)MUSIC_STOCK_STORY;
            music_ext_track[k] = f + 1;
            snprintf(music_ext_track_label[k], 64, "%s", *rest ? rest : a);
            if (k + 1 > music_ext_tracks) music_ext_tracks = k + 1;
        } else {
            if (music_ext_songs >= MUSIC_EXT_MAX_SONGS) continue;
            MusicExtSong* s = &music_ext_song[music_ext_songs++];
            s->file = f;
            snprintf(s->label, sizeof s->label, "%s", rest);
        }
    }
    free(text);
    for (int k = 0; k < music_ext_songs; k++)   /* songs without a label: the music line's label, else the file name */
        if (!music_ext_song[k].label[0]) {
            const char* name = music_ext_file[music_ext_song[k].file];
            for (int t = 0; t < music_ext_tracks; t++)
                if (music_ext_track[t] == music_ext_song[k].file + 1) { name = music_ext_track_label[t]; break; }
            snprintf(music_ext_song[k].label, sizeof music_ext_song[k].label, "%s", name);
        }
    printf("  [mods] caelum_music.txt: price %ld, %d music track(s), %d jukebox song(s), %d map(s)\n",
           music_ext_price < 0 ? (long)MUSIC_STOCK_PRICE : music_ext_price, music_ext_count(), music_ext_songs, music_ext_maps);
    fflush(stdout);
}

static u32 music_ext_price_now(void) { return music_ext_price < 0 ? MUSIC_STOCK_PRICE : (u32)music_ext_price; }

/* the file names and labels into guest memory (labels in the language the game shows now) */
static void music_ext_put(CPUState* ctx) {
    const int language = (int)gc_read_u32(ctx, MUSIC_LANGUAGE_WORD);
    for (int i = 0; i < music_ext_files; i++) lobby_ext_put(ctx, MUSIC_EXT_FILES + 32u * (u32)i, music_ext_file[i], 32);
    for (int k = 0; k < music_ext_songs; k++) {
        char text[64];
        music_ext_encode(music_ext_song[k].label, language == 0, text, sizeof text);
        memset(ctx->ram + (MUSIC_EXT_LABELS + 64u * (u32)k - GC_RAM_BASE), 0, 64);
        memcpy(ctx->ram + (MUSIC_EXT_LABELS + 64u * (u32)k - GC_RAM_BASE), text, strlen(text));
    }
    music_ext_written_language = language;
}

static u32 music_ext_file_addr(CPUState* ctx, int file) {   /* written each time: a loaded save state may lack it */
    lobby_ext_put(ctx, MUSIC_EXT_FILES + 32u * (u32)file, music_ext_file[file], 32);
    return MUSIC_EXT_FILES + 32u * (u32)file;
}

static void music_ext_float(CPUState* ctx, int r, u32 addr) {
    const u32 bits = gc_read_u32(ctx, addr);
    float f;
    memcpy(&f, &bits, 4);
    ctx->fpr[r] = f; ctx->ps1[r] = f;
}

/* PSO3_TObjJukeBox_CreateSongMenu 8030DDD8 with the pack's price and songs (same calls as the original for the stock
 * rows, then the pack's rows) */
static u32 music_ext_song_menu(CPUState* ctx) {
    music_ext_put(ctx);
    const u32 title = guest_call(ctx, MUSIC_FN_TEXT2, 0x4C);
    const u32 pos = guest_call(ctx, MUSIC_FN_WIDGET_POS, 0xE1);
    const u32 win = guest_call(ctx, MUSIC_FN_MENU_SCROLL, pos, MUSIC_STOCK_SONGS + (u32)music_ext_songs, title);
    guest_call(ctx, MUSIC_FN_SET74, win);
    const u32 meseta = guest_call(ctx, MUSIC_FN_MESETA);
    const int poor = meseta < music_ext_price_now();
    for (u32 i = 0; i < MUSIC_STOCK_SONGS; i++)
        if (guest_call(ctx, MUSIC_FN_FLAG_TEST, i))
            guest_call(ctx, poor ? MUSIC_FN_ADD_ITEM_OFF : MUSIC_FN_ADD_ITEM, win, guest_call(ctx, MUSIC_FN_TEXT2, i + 0x178), 6, i);
    for (int k = 0; k < music_ext_songs; k++)
        guest_call(ctx, poor ? MUSIC_FN_ADD_ITEM_OFF : MUSIC_FN_ADD_ITEM, win, MUSIC_EXT_LABELS + 64u * (u32)k, 6,
                   MUSIC_STOCK_SONGS + (u32)k);
    music_ext_float(ctx, 1, 0x80587340u - 0x2C30u);
    music_ext_float(ctx, 2, 0x80587340u - 0x2C2Cu);
    guest_call(ctx, MUSIC_FN_SCROLL_BOTTOM, win);
    guest_call(ctx, MUSIC_FN_LAYOUT, win);
    printf("  [mods] jukebox: %d pack song(s) after the game's 52, price %u Meseta (Meseta %u: songs %s)\n", music_ext_songs,
           music_ext_price_now(), meseta, poor ? "disabled" : "enabled");
    fflush(stdout);
    return win;
}

/* the help text (text 2/0x1AD) with the first "100" (ASCII, or full-width in Shift-JIS) replaced by the price */
static u32 music_ext_help_text(CPUState* ctx, u32 text) {
    u8 src[0x3F0], out[0x400];
    size_t n = 0;
    while (n + 1 < sizeof src && text >= GC_RAM_BASE && text + n < GC_RAM_BASE + ctx->ram_size && (src[n] = g_u8(ctx, text + (u32)n))) n++;
    src[n] = 0;
    static const u8 wide100[6] = { 0x82, 0x50, 0x82, 0x4F, 0x82, 0x4F };
    char digits[16];
    snprintf(digits, sizeof digits, "%u", music_ext_price_now());
    size_t o = 0, i = 0;
    int done = 0;
    while (i < n && o + 16 < sizeof out) {
        if (!done && i + 3 <= n && !memcmp(src + i, "100", 3) && (i == 0 || !isdigit(src[i - 1])) && (i + 3 >= n || !isdigit(src[i + 3]))) {
            memcpy(out + o, digits, strlen(digits)); o += strlen(digits); i += 3; done = 1; continue;
        }
        if (!done && i + 6 <= n && !memcmp(src + i, wide100, 6)) {
            for (const char* d = digits; *d; d++) { out[o++] = 0x82; out[o++] = (u8)(0x4F + (*d - '0')); }
            i += 6; done = 1; continue;
        }
        if (src[i] >= 0x81 && i + 1 < n && ((src[i] <= 0x9F) || (src[i] >= 0xE0 && src[i] <= 0xFC)) &&
            gc_read_u32(ctx, MUSIC_LANGUAGE_WORD) == 0) { out[o++] = src[i++]; }   /* a Shift-JIS lead byte */
        out[o++] = src[i++];
    }
    out[o] = 0;
    memcpy(ctx->ram + (MUSIC_EXT_HELP - GC_RAM_BASE), out, o + 1);
    return done ? MUSIC_EXT_HELP : text;
}

static void music_ext_test_aids(CPUState* ctx) {
    static int play = -2, spend = -1;
    if (play == -2) { const char* e = getenv("PSO_JUKEBOX_TEST_PLAY"); play = e && *e ? atoi(e) : -1; }
    if (spend < 0) spend = getenv("PSO_JUKEBOX_TEST_SPEND") != NULL;
    if (play >= 0) {
        printf("  [jukebox] test: song %d as a 6xBF would play it\n", play);
        guest_call(ctx, MUSIC_FN_PLAY_TRACK, (u32)play);
        play = -1;
    }
    if (spend > 0) {
        printf("  [jukebox] test: the spend request of a pick\n");
        const u32 handle = guest_call(ctx, MUSIC_FN_SPEND, 0, MUSIC_STOCK_PRICE);
        printf("  [jukebox] test: spend request handle %u, amount word r13-0x398C = %u\n", handle,
               gc_read_u32(ctx, 0x80581F20u - 0x398Cu));
        spend = 0;
    }
    fflush(stdout);
}

static bool music_ext_call(CPUState* ctx, u32 address) {
    if (address != MUSIC_FN_SONG_MENU && address != MUSIC_FN_HELP_WINDOW && address != MUSIC_FN_SPEND &&
        address != MUSIC_FN_PLAY_TRACK && address != MUSIC_FN_SET_STORY && address != MUSIC_FN_STORY_FILE &&
        address != MUSIC_FN_STAGE_FILE)
        return false;
    const u32 ret = ctx->lr & ~3u;
    if (address == MUSIC_FN_SONG_MENU) {
        music_ext_read(1);
        if (music_ext_price < 0 && !music_ext_songs) { music_ext_test_aids(ctx); return false; }
        const u32 sp = ctx->gpr[1], r29 = ctx->gpr[29], r30 = ctx->gpr[30], r31 = ctx->gpr[31];
        const u32 win = music_ext_song_menu(ctx);
        music_ext_test_aids(ctx);
        ctx->gpr[1] = sp; ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31;
        ctx->gpr[3] = win;
        ctx->pc = ret;
        return true;
    }
    if (address == MUSIC_FN_HELP_WINDOW) {
        music_ext_read(0);
        if (music_ext_price_now() == MUSIC_STOCK_PRICE) return false;
        const u32 r31 = ctx->gpr[31];
        const u32 pos = guest_call(ctx, MUSIC_FN_WIDGET_POS, 0xE3);
        const u32 win = guest_call(ctx, MUSIC_FN_MESSAGE_NEW, pos, 0x8042D640u, 1);
        const u32 text = music_ext_help_text(ctx, guest_call(ctx, MUSIC_FN_TEXT2, 0x1AD));
        guest_call(ctx, MUSIC_FN_ADD_LINE, win, text, 0x80);
        ctx->gpr[31] = r31;
        ctx->gpr[3] = win;
        ctx->pc = ret;
        return true;
    }
    if (address == MUSIC_FN_SPEND) {   /* only the jukebox asks with (0, 100): the gacha's first argument is >= 1 */
        if (ctx->gpr[3] != 0 || ctx->gpr[4] != MUSIC_STOCK_PRICE) return false;
        music_ext_read(0);
        if (music_ext_price_now() != MUSIC_STOCK_PRICE) {
            ctx->gpr[4] = music_ext_price_now();
            printf("  [mods] jukebox: spend %u Meseta (caelum_music.txt; the game's price is 100)\n", ctx->gpr[4]);
            fflush(stdout);
        }
        return false;
    }
    if (address == MUSIC_FN_PLAY_TRACK) {
        const u32 song = ctx->gpr[3];
        if (song < MUSIC_STOCK_SONGS) return false;
        music_ext_read(0);
        if (song < MUSIC_STOCK_SONGS + (u32)music_ext_songs) {
            const MusicExtSong* s = &music_ext_song[song - MUSIC_STOCK_SONGS];
            printf("  [mods] jukebox: song %u plays %s (%s)\n", song + 1, music_ext_file[s->file], s->label);
            fflush(stdout);
            const u32 r31 = ctx->gpr[31];
            guest_call(ctx, MUSIC_FN_PLAY_FILE, music_ext_file_addr(ctx, s->file));
            ctx->gpr[31] = r31;
        } else {
            printf("  [mods] jukebox: song %u is not in this client's list, not played\n", song + 1);
            fflush(stdout);
        }
        ctx->pc = ret;
        return true;
    }
    if (address == MUSIC_FN_SET_STORY) {
        const u32 number = ctx->gpr[3];
        if (number < MUSIC_STOCK_STORY) return false;
        music_ext_read(0);
        if (number >= MUSIC_STOCK_STORY + (u32)music_ext_tracks || !music_ext_track[number - MUSIC_STOCK_STORY])
            return false;   /* the game ignores it */
        const u32 r31 = ctx->gpr[31];
        if (guest_call(ctx, MUSIC_FN_STORY_ACTIVE)) {
            const u32 kind = gc_read_u32(ctx, MUSIC_SIDE_WORD) != 0 ? 0x29u : 0x28u;
            guest_call(ctx, MUSIC_FN_DECKID_SET, kind, number);
            printf("  [mods] story music %u: %s (caelum_music.txt)\n", number, music_ext_file[music_ext_track[number - MUSIC_STOCK_STORY] - 1]);
            fflush(stdout);
        }
        ctx->gpr[31] = r31;
        ctx->pc = ret;
        return true;
    }
    if (address == MUSIC_FN_STORY_FILE) {
        music_ext_read(0);
        if (!music_ext_tracks) return false;
        u32 gpr[32], lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, pc = ctx->pc, fpscr = ctx->fpscr;
        f64 fpr[32], ps1[32];
        memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
        u32 number = 0;
        const int story = guest_call(ctx, MUSIC_FN_STORY_ACTIVE) != 0;
        if (story) number = guest_call(ctx, MUSIC_FN_DECKID_GET, gc_read_u32(ctx, MUSIC_SIDE_WORD) != 0 ? 0x29u : 0x28u);
        memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
        ctx->fpscr = fpscr; ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->pc = pc;
        if (!story || number < MUSIC_STOCK_STORY || number >= MUSIC_STOCK_STORY + (u32)music_ext_tracks ||
            !music_ext_track[number - MUSIC_STOCK_STORY])
            return false;
        ctx->gpr[3] = music_ext_file_addr(ctx, music_ext_track[number - MUSIC_STOCK_STORY] - 1);
        ctx->pc = ret;
        return true;
    }
    /* MUSIC_FN_STAGE_FILE (r3 = stage id): the map's music, else the stage's */
    music_ext_read(0);
    const u32 map = gc_read_u32(ctx, MUSIC_CURRENT_MAP), stage = ctx->gpr[3];
    int file = -1;
    for (int i = 0; i < music_ext_maps && file < 0; i++) if ((u32)music_ext_map[i].number == map) file = music_ext_map[i].file;
    if (file < 0 && stage < 0x14 && music_ext_stage[stage]) file = music_ext_stage[stage] - 1;
    if (file < 0) return false;
    printf("  [mods] battle music: map %u stage %u plays %s (caelum_music.txt)\n", map, stage, music_ext_file[file]);
    fflush(stdout);
    ctx->gpr[3] = music_ext_file_addr(ctx, file);
    ctx->pc = ret;
    return true;
}
#endif
