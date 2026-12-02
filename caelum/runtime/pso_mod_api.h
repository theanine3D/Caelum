#ifndef PSO_MOD_API_H
#define PSO_MOD_API_H
#include <string.h>
/* Versioned optional DLL interface, independent of the renderer ABI. IDs stay valid until process exit. */
typedef struct {
    void (*init)(const char* region);
    int (*lookup)(const char* name, unsigned* id, unsigned* size);
    int (*read)(unsigned id, unsigned offset, void* dst, unsigned size);
    void (*online)(int online);
    /* 1 = packs ready (send F2 flag 2), 0 = refused (flag 3), 2 = server modpacks need keys: send key_request's
       bytes as F2 flag 4, pass the server's F2 flag 5 payload to server_keys (1 ready / 0 refused). */
    int (*manifest)(const void* data, unsigned size);
    int (*restart)(int online);
    unsigned (*key_request)(void* out, unsigned capacity);
    int (*server_keys)(const void* data, unsigned size);
} PsoModApi;
extern PsoModApi g_pso_mod_api;
/* The in-game modpack dialog (user 2026-11-17), separate exports so older DLL / exe pairs keep working: when the DLL
 * has them, the exe announces it can wait (pso_mod_async(1)); manifest then may return 3 = the player is asked in the
 * game's own menu box, and this poll (each frame) returns 3 until the answer is 1 / 0 / 2 as manifest's. Null: absent. */
extern int (*g_pso_mod_manifest_poll)(void);

/* Online play keeps a locally installed (offline-enabled) pack's files only when they change looks or sound, never
 * gameplay: texture replacements (texturepack/), scenes (Scene/), models, motions, texture banks and archives, 2D
 * packages, audio streams/banks and the particle effect tables (particleentry*.dat: sizes, colours, speeds of the
 * effects, read only by the particle elements), and caelum_lobbies.txt (extra lobby scenes and their menu names;
 * the server still decides who joins them, lobby_ext.h), and caelum_story_chars.txt (a Story Character card's single
 * model, story_char.h: for a stock card only its look changes; user decision 2026-11-20), and caelum_lobby_lights.bin (a lobby's own light and fog). Card data, caelum_music.txt (the jukebox price and songs:
 * the server's choice, music_ext.h), battle maps and rules, AI, story scripts, text and anything else stay
 * off online (the packs the server lists for the session are served as before). Reading a cosmetic file offline does
 * not force the clean online restart. Shared by host.c and pso_gfx.dll (pso_mods.cpp). */
static int pso_mod_cosmetic_file(const char* path) {
    static const char* const ext[] = {".gvm", ".gvr", ".pvm", ".bml", ".nj", ".gj", ".njm", ".pae", ".tam", ".adx",
                                      ".acx", ".samp", ".sdir", ".proj", ".pool", ".sfd", ".afs", ".png", ".bmp"};
    char low[512];
    size_t n = 0, base = 0, dot = 0;
    if (!path) return 0;
    for (; path[n] && n + 1 < sizeof low; ++n) {
        char c = path[n];
        if (c == '\\') c = '/';
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        low[n] = c;
        if (c == '/') base = n + 1;
        if (c == '.') dot = n;
    }
    low[n] = 0;
    if (!strncmp(low, "texturepack/", 12) || !strncmp(low, "scene/", 6)) return 1;
    /* The Modkit emits native scene overrides by basename as well as Scene/. */
    if ((!strncmp(low + base, "map_", 4) || !strncmp(low + base, "n_map_", 6) ||
         !strncmp(low + base, "r_map_", 6) || !strncmp(low + base, "mapman", 6)) && n - base > 5 &&
        (!strcmp(low + n - 5, "n.rel") || !strcmp(low + n - 5, "c.rel") || !strcmp(low + n - 5, "t.rel"))) return 1;
    if (!strcmp(low + base, "plymotiondata.rlc") || !strcmp(low + base, "plymotionnpctown.cpt")) return 1;   /* motions */
    if (!strcmp(low + base, "caelum_lobbies.txt")) return 1;   /* lobby scenes + menu names; the server decides who joins them */
    if (!strcmp(low + base, "caelum_story_chars.txt")) return 1;   /* Story Character single models (looks only) */
    if (!strcmp(low + base, "caelum_lobby_lights.bin")) return 1;   /* a lobby's own light and fog (looks only, lobby_light.h) */
    if (!strncmp(low + base, "npc_", 4) && n - base > 13 && !strcmp(low + n - 9, "_data.rel")) return 1;    /* NPC models */
    if (!strncmp(low + base, "particleentry", 13) && n - base >= 17 && !strcmp(low + n - 4, ".dat")) return 1;   /* effects */
    if (dot > base)
        for (size_t i = 0; i < sizeof ext / sizeof ext[0]; ++i)
            if (!strcmp(low + dot, ext[i])) return 1;
    return 0;
}
#endif
