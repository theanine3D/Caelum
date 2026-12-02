/* pso_config.h - the player's settings file (caelum.ini).
 *
 * One plain INI file next to the executable: "[section]" lines and "key=value" lines, ';' or '#' starts a
 * comment, values are UTF-8 and run to the end of the line (no quotes). Keys are addressed as "section.key",
 * e.g. "general.disc". Header-only, plain C89-style code so the gcc-built exe and the MSVC-built pso_gfx.dll can
 * both include it (each translation unit that includes it has its OWN copy of the state: use it from one file
 * per module). Unknown keys are kept and written back, so newer builds can add settings without older ones
 * dropping them.
 *
 *   [general]
 *   disc=G:\Games\PSO_EP3.gcm        the player's own disc image (set by the first-launch dialog)
 *   [network]                        (reserved: private server address)
 *   [video]                          (reserved: resolution, windowed / fullscreen)
 *   [input]
 *   key.A=27                         keyboard scancode (SDL) for a GameCube button
 *   pad.A=0                          gamepad (SDL gamepad button) for a GameCube button
 */
#ifndef PSO_CONFIG_H
#define PSO_CONFIG_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#  include <windows.h>
#endif

#define PSO_CFG_MAX_ENTRIES 1024   /* was 256; the four saved input profiles ([profile1]..[profile4]) add 48 keys */
#define PSO_CFG_KEY 64
#define PSO_CFG_VAL 1024

typedef struct {
    char key[PSO_CFG_KEY];     /* "section.key" */
    char val[PSO_CFG_VAL];
} PsoCfgEntry;

static PsoCfgEntry g_pso_cfg[PSO_CFG_MAX_ENTRIES];
static int g_pso_cfg_n;
static char g_pso_cfg_path[1024];

static FILE* pso_cfg_fopen(const char* path, const char* mode) {
#ifdef _WIN32
    wchar_t wp[1024], wm[8];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, 1024) && MultiByteToWideChar(CP_UTF8, 0, mode, -1, wm, 8))
        return _wfopen(wp, wm);
    return NULL;
#else
    return fopen(path, mode);
#endif
}

static const char* pso_cfg_get(const char* key, const char* def) {
    int i;
    for (i = 0; i < g_pso_cfg_n; i++)
        if (strcmp(g_pso_cfg[i].key, key) == 0) return g_pso_cfg[i].val;
    return def;
}

static int pso_cfg_get_int(const char* key, int def) {
    const char* v = pso_cfg_get(key, NULL);
    return (v && v[0]) ? atoi(v) : def;
}

static void pso_cfg_set(const char* key, const char* val) {
    int i;
    for (i = 0; i < g_pso_cfg_n; i++)
        if (strcmp(g_pso_cfg[i].key, key) == 0) {
            snprintf(g_pso_cfg[i].val, PSO_CFG_VAL, "%s", val);
            return;
        }
    if (g_pso_cfg_n >= PSO_CFG_MAX_ENTRIES) return;
    snprintf(g_pso_cfg[g_pso_cfg_n].key, PSO_CFG_KEY, "%s", key);
    snprintf(g_pso_cfg[g_pso_cfg_n].val, PSO_CFG_VAL, "%s", val);
    g_pso_cfg_n++;
}

static void pso_cfg_set_int(const char* key, int val) {
    char b[32];
    snprintf(b, sizeof b, "%d", val);
    pso_cfg_set(key, b);
}

/* Removes every key that starts with prefix (e.g. "profile1." drops the whole [profile1] section); the other keys keep
 * their order. */
static void pso_cfg_remove_prefix(const char* prefix) {
    int i, j = 0;
    size_t n = strlen(prefix);
    for (i = 0; i < g_pso_cfg_n; i++)
        if (strncmp(g_pso_cfg[i].key, prefix, n) != 0) {
            if (j != i) g_pso_cfg[j] = g_pso_cfg[i];
            j++;
        }
    g_pso_cfg_n = j;
}

/* Reads the file (a missing file is not an error: the settings stay empty). Remembers the path for pso_cfg_save. */
static int pso_cfg_load(const char* path) {
    char line[PSO_CFG_VAL + PSO_CFG_KEY + 8], section[PSO_CFG_KEY] = "";
    FILE* f;
    snprintf(g_pso_cfg_path, sizeof g_pso_cfg_path, "%s", path);
    g_pso_cfg_n = 0;
    f = pso_cfg_fopen(path, "rb");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        char* p = line;
        char* e;
        while (*p == ' ' || *p == '\t' || (unsigned char)*p == 0xEF || (unsigned char)*p == 0xBB || (unsigned char)*p == 0xBF) p++;
        if (*p == ';' || *p == '#' || *p == '\r' || *p == '\n' || !*p) continue;
        e = p + strlen(p);
        while (e > p && (e[-1] == '\r' || e[-1] == '\n' || e[-1] == ' ' || e[-1] == '\t')) e--;
        *e = 0;
        if (*p == '[') {
            char* c = strchr(p, ']');
            if (c) { *c = 0; snprintf(section, sizeof section, "%s", p + 1); }
            continue;
        }
        {
            char* eq = strchr(p, '=');
            char key[PSO_CFG_KEY], full[PSO_CFG_KEY];
            char* k = p;
            if (!eq) continue;
            *eq = 0;
            e = eq;
            while (e > k && (e[-1] == ' ' || e[-1] == '\t')) e--;
            *e = 0;
            snprintf(key, sizeof key, "%s", k);
            if (section[0]) snprintf(full, sizeof full, "%s.%s", section, key);
            else snprintf(full, sizeof full, "%s", key);
            pso_cfg_set(full, eq + 1);
        }
    }
    fclose(f);
    return 1;
}

/* Writes the file grouped by section, in the order the keys were first seen. Returns 1 on success. */
static int pso_cfg_save(void) {
    FILE* f;
    int i, j;
    char done[PSO_CFG_MAX_ENTRIES];
    if (!g_pso_cfg_path[0]) return 0;
    f = pso_cfg_fopen(g_pso_cfg_path, "wb");
    if (!f) return 0;
    fputs("; PSO Episode III recomp settings. Plain INI: edit while the game is closed.\r\n", f);
    memset(done, 0, sizeof done);
    for (i = 0; i < g_pso_cfg_n; i++) {
        char sec[PSO_CFG_KEY];
        char* dot;
        if (done[i]) continue;
        snprintf(sec, sizeof sec, "%s", g_pso_cfg[i].key);
        dot = strchr(sec, '.');
        if (dot) *dot = 0; else sec[0] = 0;
        if (sec[0]) fprintf(f, "\r\n[%s]\r\n", sec);
        for (j = i; j < g_pso_cfg_n; j++) {
            char sj[PSO_CFG_KEY];
            char* d2;
            if (done[j]) continue;
            snprintf(sj, sizeof sj, "%s", g_pso_cfg[j].key);
            d2 = strchr(sj, '.');
            if (d2) *d2 = 0; else sj[0] = 0;
            if (strcmp(sj, sec) != 0) continue;
            fprintf(f, "%s=%s\r\n", d2 ? g_pso_cfg[j].key + (d2 - sj) + 1 : g_pso_cfg[j].key, g_pso_cfg[j].val);
            done[j] = 1;
        }
    }
    fclose(f);
    return 1;
}

#endif
