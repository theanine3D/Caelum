/* launcher_boot.c - the player-facing start-up of Caelum.exe (formerly pso_recomp.exe).
 *
 *   1. caelum.ini next to the exe holds the settings (pso_config.h); [general] disc = the player's disc image.
 *   2. No saved disc (first launch), or it is gone: a file dialog asks for one (.iso .gcm .wbfs .rvz .ciso .gcz
 *      .nfs .wia .tgc - everything libnod reads). It is checked in pso_gfx.dll (libnod): the game id must be PSO
 *      Episode III (GPSJ8P / GPSE8P / GPSP8P). Anything else: a message, then the program quits; the path is
 *      not saved.
 *   3. The launcher window (RmlUi, pso_gfx.dll) with Start Game / Options / Controller Setup / Card Library.
 *   4. Start Game: the PSO_* environment the host layer reads is set (disc, renderer DLL, memory card and
 *      quick-save folders next to the exe) and main() boots the game from boot.dol of the disc image.
 * Dev runs (a DOL path argument, or PSO_HOST_DISC set) never get here.
 *
 * Windows and Linux share this file; the operating-system calls are in launcher_os.c (all paths UTF-8). On Linux the
 * renderer is pso_gfx.so and the game executable has no .exe suffix (launcher_os.h LOS_GFX_LIB / LOS_EXE).
 */
#include "launcher_boot.h"
#include "launcher_os.h"
#include "pso_config.h"
#include "host_card.h"
#include "pso_build.h"
#include "pso_disc_identify.h"
#include "pso_mod_api.h"
#include "pso_lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define path_equal(a, b) (_stricmp((a), (b)) == 0)    /* Windows file names ignore case */
#else
#define path_equal(a, b) (strcmp((a), (b)) == 0)
#endif

PsoDiscApi g_pso_disc_api;
PsoModApi g_pso_mod_api;
int (*g_pso_mod_manifest_poll)(void);
static void bind_mods(void* dll) {
    int (*bind)(PsoModApi*, unsigned) = (int (*)(PsoModApi*, unsigned))los_dlsym(dll,"pso_mod_api_v1");
    if(bind)bind(&g_pso_mod_api,sizeof g_pso_mod_api);
    /* the in-game modpack dialog (pso_mod_api.h): this exe waits for the answer, so the DLL may ask in the game */
    void (*async)(int) = (void (*)(int))los_dlsym(dll,"pso_mod_async");
    int (*poll)(void) = (int (*)(void))los_dlsym(dll,"pso_mod_manifest_poll");
    if(bind && async && poll){ g_pso_mod_manifest_poll = poll; async(1); }
}

static char s_exe_dir[1024];
static char s_ini[1100];
static char s_disc[1024];
static char s_dll[1100];
static int (*s_disc_probe)(const char*, char*, int, char*, int, char*, int);
/* Where Caelum writes (pso_ep3_recomplauncher_plan.md): the exe folder, or one data folder given with --data
 * (CAELUM_DATA_DIR) or by RecompLauncher (RECOMPLAUNCHER_DATA). With a data folder, the player's settings are
 * <data>/caelum.ini and the release's own caelum.ini next to the exe only supplies [builder] command. */
static char s_data_dir[1024];
static char s_release_ini[1100];
static int s_data_mode;
static int s_exit_code;

int launcher_exit_code(void) { return s_exit_code; }

/* RecompLauncher started this process (it sets RECOMPLAUNCHER=1 for the game and its setup step) */
static int under_recomplauncher(void) {
    const char* v = getenv("RECOMPLAUNCHER");
    return v && v[0] && strcmp(v, "0") != 0;
}

/* s_exe_dir, s_data_dir, s_ini and s_release_ini */
static void resolve_dirs(void) {
    char* slash;
    const char* data = getenv("CAELUM_DATA_DIR");
    los_exe_path(s_exe_dir, sizeof s_exe_dir);
    slash = strrchr(s_exe_dir, LOS_SEP);
    if (slash) *slash = 0;
    if (!data || !data[0]) data = getenv("RECOMPLAUNCHER_DATA");
    snprintf(s_data_dir, sizeof s_data_dir, "%s", (data && data[0]) ? data : s_exe_dir);
    {   /* no trailing separator */
        size_t n = strlen(s_data_dir);
        while (n > 1 && (s_data_dir[n - 1] == '/' || s_data_dir[n - 1] == '\\')) s_data_dir[--n] = 0;
    }
    s_data_mode = !path_equal(s_data_dir, s_exe_dir);
    snprintf(s_release_ini, sizeof s_release_ini, "%s%ccaelum.ini", s_exe_dir, LOS_SEP);
    snprintf(s_ini, sizeof s_ini, "%s%ccaelum.ini", s_data_dir, LOS_SEP);
    if (s_data_mode) {
        char mods[1200];
        los_make_dir(s_data_dir);
        /* the renderer DLL and CaelumGame read the same folder (pso_gfx.c pso_gfx_data_dir) */
        los_setenv("CAELUM_DATA_DIR", s_data_dir);
        snprintf(mods, sizeof mods, "%s%cmods", s_data_dir, LOS_SEP);
        if (!getenv("PSO_MODS")) los_setenv("PSO_MODS", mods);   /* mods/ is relative to the working folder otherwise */
        /* the builder's Python keeps its compiled-module cache there too, not in the release's builder/ folder (the
         * Linux Python wrote __pycache__ next to the release's scripts) */
        if (!getenv("PYTHONPYCACHEPREFIX")) {
            char pyc[1200];
            snprintf(pyc, sizeof pyc, "%s%ccache%cpycache", s_data_dir, LOS_SEP, LOS_SEP);
            los_setenv("PYTHONPYCACHEPREFIX", pyc);
        }
    } else {   /* the settings file was pso_recomp.ini before 2026-11-29: an existing one becomes caelum.ini (once) */
        char legacy[1100];
        snprintf(legacy, sizeof legacy, "%s%cpso_recomp.ini", s_exe_dir, LOS_SEP);
        if (!los_file_exists(s_ini) && los_file_exists(legacy) && !los_rename(legacy, s_ini))
            snprintf(s_ini, sizeof s_ini, "%s", legacy);   /* cannot rename (read-only folder): keep using the old file */
    }
}

/* The launcher can open Aurora before the game-side hostgfx is initialized. */
static void close_launcher(void* dll) {
    void (*shutdown)(void) = (void (*)(void))los_dlsym(dll, "pso_gfx_shutdown");
    if (shutdown) shutdown();
}

/* pso_gfx (the renderer, launcher UI and libnod bridge): next to the exe or PSO_GFX; binds the disc and mod exports.
 * NULL (after a message box, or a stdout line when quiet) when it cannot be used. */
static int (*s_run)(const char*, const char*, const char*);
static void* load_renderer(int quiet) {
    const char* env_dll = getenv("PSO_GFX");
    int (*probe)(const char*, char*, int, char*, int, char*, int);
    void* dll;
    snprintf(s_dll, sizeof s_dll, "%s", (env_dll && env_dll[0]) ? env_dll : "");
    if (!s_dll[0]) {
        /* next to the exe (the staged player folder), else where the build trees keep it: this exe may be the one in
         * caelum\build_o1s, with the renderer built in caelum\build_aurora\extra */
#define S LOS_SEP_STR
        static const char* const where[] = {"%s" S LOS_GFX_LIB, "%s" S ".." S "build_aurora" S "extra" S LOS_GFX_LIB,
                                            "%s" S ".." S ".." S "build_aurora" S "extra" S LOS_GFX_LIB,
                                            "%s" S ".." S "caelum" S "build_aurora" S "extra" S LOS_GFX_LIB};
#undef S
        size_t i;
        for (i = 0; i < sizeof where / sizeof where[0]; i++) {
            snprintf(s_dll, sizeof s_dll, where[i], s_exe_dir);
            if (los_file_exists(s_dll)) break;
            s_dll[0] = 0;
        }
        if (!s_dll[0]) snprintf(s_dll, sizeof s_dll, "%s%c" LOS_GFX_LIB, s_exe_dir, LOS_SEP);
    }

    {
        char why[600];
        dll = los_dlopen(s_dll, why, sizeof why);
        if (!dll) {
            char text[2000];
            snprintf(text, sizeof text,
                     LOS_GFX_LIB " (the renderer and launcher) could not be loaded.\n\nTried: %s\n%s\n\n"
                     "Keep the Caelum program together with the other files of its folder.", s_dll, why);
            if (quiet) printf("%s\n", text); else los_msg(text);
            return NULL;
        }
    }
    probe = (int (*)(const char*, char*, int, char*, int, char*, int))los_dlsym(dll, "pso_disc_probe");
    s_disc_probe = probe;
    bind_mods(dll);
    s_run = (int (*)(const char*, const char*, const char*))los_dlsym(dll, "pso_launcher_run");
    g_pso_disc_api.open = (void* (*)(const char*))los_dlsym(dll, "pso_disc_open");
    g_pso_disc_api.read = (int (*)(void*, unsigned long long, void*, unsigned))los_dlsym(dll, "pso_disc_read");
    g_pso_disc_api.size = (unsigned long long (*)(void*))los_dlsym(dll, "pso_disc_size");
    g_pso_disc_api.close = (void (*)(void*))los_dlsym(dll, "pso_disc_close");
    if (!probe || !s_run || !g_pso_disc_api.open || !g_pso_disc_api.read) {
        if (quiet) printf(LOS_GFX_LIB " is from an older build (no launcher / disc functions).\n");
        else los_msg(LOS_GFX_LIB " is from an older build (no launcher / disc functions).");
        return NULL;
    }
    return dll;

}

/* Mod Testing mode (ini [mods] testing=1, launcher Mods > Testing...): the game gets a throwaway copy of a memory card
 * folder, <exe>\saves\mod_testing\<slot>, made again at every start. It saves into the copy and reads its saves back
 * while it runs; closing the game leaves the real folder as it was. Only the plain files directly inside the copy are
 * removed before copying (never a folder, never anything outside it); the real folder is only read. Returns 1 when
 * the copy is ready (out = its path). */
typedef struct { const char* src; const char* dst; int copied; } CardCopy;
static void card_copy_clear(const char* name, int is_dir, void* ctx) {
    char to[1400];
    if (is_dir) return;
    snprintf(to, sizeof to, "%s%c%s", ((CardCopy*)ctx)->dst, LOS_SEP, name);
    los_delete_file(to);
}
static void card_copy_file(const char* name, int is_dir, void* ctx) {
    CardCopy* c = (CardCopy*)ctx;
    char from[1400], to[1400];
    if (is_dir) return;
    snprintf(from, sizeof from, "%s%c%s", c->src, LOS_SEP, name);
    snprintf(to, sizeof to, "%s%c%s", c->dst, LOS_SEP, name);
    if (los_copy_file(from, to)) c->copied++;
}
static int testing_card_copy(const char* real, const char* slot, char* out, size_t n) {
    static const char marker[] = LOS_SEP_STR "saves" LOS_SEP_STR "mod_testing" LOS_SEP_STR;
    CardCopy c;
    snprintf(out, n, "%s%csaves%cmod_testing", s_data_dir, LOS_SEP, LOS_SEP);
    los_make_dir(out);
    snprintf(out, n, "%s%csaves%cmod_testing%c%s", s_data_dir, LOS_SEP, LOS_SEP, LOS_SEP, slot);
    los_make_dir(out);
    if (!strlen(out) || !strstr(out, marker)) return 0;   /* the copy folder and nothing else */
    if (path_equal(real, out)) return 1;                   /* already the copy: keep it */
    c.src = real; c.dst = out; c.copied = 0;
    los_list_dir(out, card_copy_clear, &c);
    los_list_dir(real, card_copy_file, &c);
    printf("pso_recomp: Mod Testing mode: memory card %s -> throwaway copy %s (%d files)\n", real, out, c.copied);
    return 1;
}

/* "PSO Episode III": game id GPS?8P with ? = J (Japan), E (USA) or P (Europe) */
static int is_pso_ep3(const char* id) {
    return id[0] == 'G' && id[1] == 'P' && id[2] == 'S' && (id[3] == 'J' || id[3] == 'E' || id[3] == 'P') &&
           id[4] == '8' && id[5] == 'P';
}

/* The renderer asks the host to use the same validated picker as first launch.
 * Return NULL on cancel/error so both the live label and saved selection stay put. */
static const char* change_disc_image(void) {
    char picked[1024], id[8], title[96], err[256];
    if (!los_ask_disc(picked, sizeof picked)) return NULL;
    if (!s_disc_probe || !s_disc_probe(picked, id, sizeof id, title, sizeof title, err, sizeof err) ||
        !is_pso_ep3(id)) {
        los_msg("Please select a disc image of Phantasy Star Online Episode III.\n\n"
                "The current disc image has not been changed.");
        return NULL;
    }
    /* Options uses another copy of this module-local INI state in the DLL. */
    pso_cfg_load(s_ini);
    pso_cfg_set("general.disc", picked);
    if (!pso_cfg_save()) {
        pso_cfg_set("general.disc", s_disc);
        los_msg("The disc image selection could not be saved.\n\n"
                "Check that the launcher folder is writable.");
        return NULL;
    }
    snprintf(s_disc, sizeof s_disc, "%s", picked);
    return s_disc;
}

static void setenv_default(const char* k, const char* v) {
    if (!getenv(k)) los_setenv(k, v);
}

/* The player executable always runs PAL code. Source identity controls imported
 * data, assets, language policy and physical saves, never an executable handover. */
static void select_disc_source(const char* id) {
    los_setenv("PSO_CANONICAL_DATA", pso_build_from_disc_id(id) == PSO_BUILD_PAL ? "0" : "1");
    los_setenv("PSO_DISC_ID", id);
}

/* Convert legacy card folders only after Start commits the selected source. Game build only: the launcher does not
 * link host_card.c (an -O0 launcher kept the unused static and failed to link). */
#ifndef CAELUM_LAUNCHER
typedef struct { const char* root; const char* disc_id; int total; } SaveConvert;
static void convert_save_dir(const char* name, int is_dir, void* ctx) {
    SaveConvert* c = (SaveConvert*)ctx;
    char dir[1300];
    if (!is_dir || name[0] == '.' || strcmp(name, "states") == 0 || strcmp(name, "legacy_format") == 0) return;
    snprintf(dir, sizeof dir, "%s%c%s", c->root, LOS_SEP, name);
    c->total += host_card_convert_legacy(dir, c->disc_id);
}
static void convert_old_saves(const char* disc_id) {
    char root[1200];
    SaveConvert c;
    snprintf(root, sizeof root, "%s%csaves", s_data_dir, LOS_SEP);
    c.root = root; c.disc_id = disc_id; c.total = host_card_convert_legacy(root, disc_id);
    los_list_dir(root, convert_save_dir, &c);
    if (c.total) printf("pso_recomp: %d memory card file(s) converted to .gci\n", c.total);
}
#endif

#ifdef CAELUM_LAUNCHER
/* the builder's work folder: <exe>/build, or <data>/cache/build with a data folder (RecompLauncher's backups leave
 * cache/ out) */
static void build_work_dir(char* out, size_t cap) {
    if (s_data_mode) {
        snprintf(out, cap, "%s%ccache", s_data_dir, LOS_SEP);
        los_make_dir(out);
        snprintf(out, cap, "%s%ccache%cbuild", s_data_dir, LOS_SEP, LOS_SEP);
    } else {
        snprintf(out, cap, "%s%cbuild", s_exe_dir, LOS_SEP);
    }
}

/* The launcher exe (no game code; pso_ep3_launcher_builder_plan.md): the launcher window until Quit; Play checks the
 * disc, hides the window, starts CaelumGame.exe next to this exe with PSO_FROM_LAUNCHER=1 (it skips the launcher UI
 * and reads the same caelum.ini), waits for it and shows the launcher again. */
/* [builder] command from caelum.ini with {disc}, {work} and {dir} replaced (the release's embedded Python and
 * scripts; development: the repository's tools). 0 when it is not set. */
static int builder_command(char* out, size_t cap, const char* work) {
    char tmpl[4096];
    const char* t;
    size_t n = 0;
    /* with a data folder the command comes from the release's own caelum.ini next to the exe (an update replaces that
     * file; the player's settings are in <data>/caelum.ini); the player's settings are loaded again afterwards */
    if (s_data_mode) pso_cfg_load(s_release_ini);
    snprintf(tmpl, sizeof tmpl, "%s", pso_cfg_get("builder.command", ""));
    if (s_data_mode) pso_cfg_load(s_ini);
    t = tmpl;
    if (!t[0]) return 0;
    while (*t && n + 1 < cap) {
        const char* rep = NULL;
        size_t skip = 0;
        if (!strncmp(t, "{disc}", 6)) { rep = s_disc; skip = 6; }
        else if (!strncmp(t, "{work}", 6)) { rep = work; skip = 6; }
        else if (!strncmp(t, "{dir}", 5)) { rep = s_exe_dir; skip = 5; }
        if (rep) {
            size_t k = strlen(rep);
            if (n + k + 1 >= cap) return 0;
            memcpy(out + n, rep, k);
            n += k;
            t += skip;
        } else {
            out[n++] = *t++;
        }
    }
    out[n] = 0;
    return *t == 0;
}

/* "key": "value" from a small JSON file (the release / build stamps); 1 when found */
static int json_string(const char* path, const char* key, char* out, size_t cap) {
    char buf[8192], pat[64];
    FILE* f = los_fopen(path, "rb");
    size_t n;
    const char *p, *q;
    if (!f) return 0;
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    snprintf(pat, sizeof pat, "\"%s\"", key);
    if (!(p = strstr(buf, pat)) || !(p = strchr(p + strlen(pat), ':')) || !(p = strchr(p, '"'))) return 0;
    if (!(q = strchr(++p, '"')) || (size_t)(q - p) >= cap) return 0;
    memcpy(out, p, (size_t)(q - p));
    out[q - p] = 0;
    return 1;
}

/* the private Python of a release folder (<base>\python\python.exe; Linux <base>/python/bin/python3) */
static void python_path(char* out, size_t cap, const char* base) {
#ifdef _WIN32
    snprintf(out, cap, "%s\\python\\python.exe", base);
#else
    snprintf(out, cap, "%s/python/bin/python3", base);
#endif
}

/* the self-updater's command line (pso_ep3_updater_plan.md): the release's private Python running
 * builder\tools\caelum_update.py <verb> for this folder; [update] api in caelum.ini replaces the GitHub address
 * (tests). 0 when this folder has no builder (a development folder). */
static int update_command(char* out, size_t cap, const char* verb) {
    char base[1100], py[1200], script[1200];
    const char* api;
    /* RecompLauncher installs and updates Caelum itself: no update check, download or self-replacement under it */
    if (under_recomplauncher()) return 0;
    snprintf(base, sizeof base, "%s%cbuilder", s_exe_dir, LOS_SEP);
    python_path(py, sizeof py, base);
    snprintf(script, sizeof script, "%s%ctools%ccaelum_update.py", base, LOS_SEP, LOS_SEP);
    if (!los_file_exists(py) || !los_file_exists(script)) return 0;
    pso_cfg_load(s_ini);
    api = pso_cfg_get("update.api", NULL);
    snprintf(out, cap, "\"%s\" \"%s\" %s --dir \"%s\"%s%s%s", py, script, verb, s_exe_dir,
             api && api[0] ? " --api \"" : "", api && api[0] ? api : "", api && api[0] ? "\"" : "");
    return 1;
}

/* Update pressed on the launcher's banner: the update page downloads and unpacks the new release
 * (caelum_update.py download), then a copy of the updater (update\runner) is started on its own - it waits for this
 * process to exit, moves the new files in and starts the launcher again. 1 = quit now, 0 = back to the launcher. */
static int launcher_update_flow(void* dll, const char* ldir) {
    int (*upd)(const char*, const char*, const char*, const char*) =
        (int (*)(const char*, const char*, const char*, const char*))los_dlsym(dll, "pso_launcher_update");
    char cmd8[4096], apply8[4096], runner[1100], py[1200];
    int r;
    if (!upd || !update_command(cmd8, sizeof cmd8, "download")) return 0;
    printf("launcher: update: %s\n", cmd8);
    fflush(stdout);
    r = upd(ldir, s_ini, cmd8, s_exe_dir);
    if (r == -1) return 1;
    if (r != 1) return 0;
    snprintf(runner, sizeof runner, "%s%cupdate%crunner", s_exe_dir, LOS_SEP, LOS_SEP);
    python_path(py, sizeof py, runner);
    snprintf(apply8, sizeof apply8, "\"%s\" \"%s%ccaelum_update.py\" apply --dir \"%s\" --wait-pid %lu --relaunch",
             py, runner, LOS_SEP, s_exe_dir, los_pid());
    printf("launcher: update: handing over to %s\n", apply8);
    fflush(stdout);
    if (!los_spawn_detached(apply8, s_exe_dir)) {
        printf("launcher: update: the updater cannot start (error %lu)\n", los_last_error());
        los_msg("The update was downloaded, but the updater could not be started. Your current version is unchanged.");
        return 0;
    }
    return 1;
}

static int launcher_play_loop(void* dll, int (*run)(const char*, const char*, const char*), const char* ldir) {
    void (*hide)(void) = (void (*)(void))los_dlsym(dll, "pso_launcher_hide");
    void (*show)(void) = (void (*)(void))los_dlsym(dll, "pso_launcher_show");
    void (*set_update)(const char*, const char*) =
        (void (*)(const char*, const char*))los_dlsym(dll, "pso_launcher_set_update");
    char id[8], title[96], err[256];
    /* Under RecompLauncher, Play goes straight into the game and Caelum ends with it (its own launcher window only with
     * --launcher, CAELUM_SHOW_LAUNCHER=1); the build page still shows if the game has to be built first */
    const char* show_launcher = getenv("CAELUM_SHOW_LAUNCHER");
    const int direct = under_recomplauncher() && !(show_launcher && show_launcher[0] == '1');
    {
        char check8[4096];
        if (set_update && update_command(check8, sizeof check8, "check")) set_update(check8, s_exe_dir);
    }
    for (int round = 0;; round++) {
        if (direct && round > 0) break;                /* the game was played: back to RecompLauncher */
        int choice = direct ? 1 : run(ldir, s_ini, s_disc);
        if (choice == 3) {                             /* Update on the banner */
            if (launcher_update_flow(dll, ldir)) break;
            continue;
        }
        if (!choice) break;
        char game[1200];
        if (!s_disc_probe(s_disc, id, sizeof id, title, sizeof title, err, sizeof err) || !is_pso_ep3(id)) {
            los_msg("The selected disc image can no longer be opened as Phantasy Star Online Episode III.");
            continue;
        }
        snprintf(game, sizeof game, "%s%cCaelumGame" LOS_EXE, s_exe_dir, LOS_SEP);
        /* Build when the game exe is missing, when it was built from another release (its stamp's release_id differs
         * from builder\release.json - an update brought new code or data; the builder then redoes only what changed,
         * usually a relink of seconds), or when Options > Misc > "Rebuild the game at the next start" is ticked (every
         * stage again, from the disc). */
        int missing = !los_file_exists(game), stale = 0, rebuild = 0;
        pso_cfg_load(s_ini);                           /* the launcher page may have just changed the option */
        rebuild = pso_cfg_get_int("builder.rebuild", 0) != 0;
        if (!missing) {
            char rj[1300], sj[1300];
            char want[96], have[96];
            snprintf(rj, sizeof rj, "%s%cbuilder%crelease.json", s_exe_dir, LOS_SEP, LOS_SEP);
            snprintf(sj, sizeof sj, "%s%cCaelumGame.build.json", s_exe_dir, LOS_SEP);
            if (json_string(rj, "release_id", want, sizeof want) &&
                (!json_string(sj, "release_id", have, sizeof have) || strcmp(want, have) != 0)) {
                stale = 1;
                printf("launcher: the game was built from another release - rebuilding (release %s)\n", want);
            }
        }
        if (missing || stale || rebuild) {
            /* the build page runs the builder ([builder] command in caelum.ini; {disc}, {work} and {dir} are
             * filled in), then the built exe and its stamp are copied next to this exe */
            int (*build)(const char*, const char*, const char*, const char*) =
                (int (*)(const char*, const char*, const char*, const char*))los_dlsym(dll, "pso_launcher_build");
            char cmd8[4096], work8[1200];
            int r = 0;
            build_work_dir(work8, sizeof work8);
            if (!build || !builder_command(cmd8, sizeof cmd8, work8)) {
                if (missing) {
                    los_msg("The game has not been built from your disc yet, and the builder is not set up in this folder "
                            "([builder] command in caelum.ini).");
                    continue;
                }
                goto start_game;                       /* no builder here: the existing game exe still runs */
            }
            los_make_dir(work8);
            if (rebuild && strlen(cmd8) + 9 < sizeof cmd8) {  /* every stage again: the builder drops its records */
                strcat(cmd8, " --fresh");
                printf("launcher: rebuilding the game from the disc (Options > Rebuild)\n");
            }
            do {
                printf("launcher: build: %s\n", cmd8);
                fflush(stdout);
                r = build(ldir, s_ini, cmd8, work8);
            } while (r == 2);                           /* Retry */
            if (r == -1) break;                         /* the window was closed: quit */
            if (r != 1) continue;                       /* cancelled / failed: back to the launcher */
            {
                char from[1300], to[1300];
                snprintf(from, sizeof from, "%s%cCaelumGame" LOS_EXE, work8, LOS_SEP);
                if (!los_copy_file(from, game)) {
                    printf("launcher: cannot copy the built game exe (error %lu)\n", los_last_error());
                    los_msg("The game was built, but CaelumGame could not be copied next to the Caelum launcher.");
                    continue;
                }
                snprintf(from, sizeof from, "%s%cCaelumGame.build.json", work8, LOS_SEP);
                snprintf(to, sizeof to, "%s%cCaelumGame.build.json", s_exe_dir, LOS_SEP);
                los_copy_file(from, to);
            }
            if (rebuild) {                             /* done: the option goes back off */
                pso_cfg_load(s_ini);
                pso_cfg_set("builder.rebuild", "0");
                pso_cfg_save();
            }
        }
    start_game:
        los_setenv("PSO_FROM_LAUNCHER", "1");
        if (hide) hide();
        printf("launcher: starting %s\n", game);
        fflush(stdout);
        {
            unsigned long code = 0;
            if (los_run_wait(game, s_exe_dir, &code)) {
                printf("launcher: the game exited (code %lu)\n", code);
                fflush(stdout);
            } else {
                printf("launcher: CaelumGame could not be started (error %lu)\n", los_last_error());
                los_msg("CaelumGame could not be started.");
            }
        }
        los_setenv("PSO_FROM_LAUNCHER", "");
        if (direct) continue;                          /* straight back to RecompLauncher */
        if (show) show();
        printf("launcher: shown again\n");
        fflush(stdout);
    }
    close_launcher(dll);
    return 0;
}

/* One line for RecompLauncher's setup screen: no line breaks */
static void print_one_line(const char* prefix, const char* text) {
    printf("%s", prefix);
    for (const char* c = text; *c; c++) putchar(*c == '\n' || *c == '\r' ? ' ' : *c);
    putchar('\n');
    fflush(stdout);
}

/* Caelum --prepare --game=<image> (pso_ep3_recomplauncher_plan.md): RecompLauncher's setup step. No window, no
 * question: builds CaelumGame from the disc with the release's builder command, exactly as Start Game does, and copies
 * it next to the exe. A build that is current prints "progress 1 Already built" without needing the disc. */
int launcher_prepare(void) {
    char game[1200], rj[1300], sj[1300], want[96], have[96], work8[1200], cmd8[4096];
    int (*build_cli)(const char*, const char*);
    const char* given = getenv("CAELUM_DISC");
    void* dll;
    int rebuild, r;
    resolve_dirs();                                    /* stdout stays the setup step's output: no log file */
    printf("progress 0 Checking the game files\n");
    fflush(stdout);
    dll = load_renderer(1);
    if (!dll) return 1;
    build_cli = (int (*)(const char*, const char*))los_dlsym(dll, "pso_launcher_build_cli");
    if (!build_cli) {
        printf(LOS_GFX_LIB " is from an older build (no pso_launcher_build_cli).\n");
        return 1;
    }
    pso_cfg_load(s_ini);
    rebuild = pso_cfg_get_int("builder.rebuild", 0) != 0;
    snprintf(game, sizeof game, "%s%cCaelumGame" LOS_EXE, s_exe_dir, LOS_SEP);
    snprintf(rj, sizeof rj, "%s%cbuilder%crelease.json", s_exe_dir, LOS_SEP, LOS_SEP);
    snprintf(sj, sizeof sj, "%s%cCaelumGame.build.json", s_exe_dir, LOS_SEP);
    if (!rebuild && los_file_exists(game) && json_string(rj, "release_id", want, sizeof want) &&
        json_string(sj, "release_id", have, sizeof have) && strcmp(want, have) == 0) {
        printf("progress 1 Already built\n");
        fflush(stdout);
        return 0;
    }
    if (!given || !given[0]) {
        printf("wrong-input game Choose your disc image of Phantasy Star Online Episode III.\n");
        fflush(stdout);
        return 2;
    }
    {   /* the same checks as the disc dialog, with the reason in the player's words */
        PsoDiscInfo info;
        char reason[512];
        if (pso_disc_identify(&g_pso_disc_api, given, &info, NULL, NULL) != PSO_DISC_OK) {
            pso_disc_describe(&info, reason, sizeof reason);
            print_one_line("wrong-input game ",
                           reason[0] ? reason : "This is not a disc image of Phantasy Star Online Episode III.");
            return 2;
        }
    }
    snprintf(s_disc, sizeof s_disc, "%s", given);
    build_work_dir(work8, sizeof work8);
    if (!builder_command(cmd8, sizeof cmd8, work8)) {
        printf("The builder is not set up in this folder ([builder] command in %s).\n", s_release_ini);
        return 1;
    }
    los_make_dir(work8);
    {   /* no self-check here (user decision 2026-12-03): it plays the new game in a window for 600 frames, and the setup
         * step must not open one. Start Game in Caelum's own launcher still runs it. */
        char* c = strstr(cmd8, " --check");
        while (c && c[8] != 0 && c[8] != ' ') c = strstr(c + 8, " --check");
        if (c) memmove(c, c + 8, strlen(c + 8) + 1);
    }
    if (rebuild && strlen(cmd8) + 9 < sizeof cmd8) strcat(cmd8, " --fresh");
    los_delete_file(sj);                               /* a build cut short never looks finished */
    printf("launcher: build: %s\n", cmd8);
    fflush(stdout);
    r = build_cli(cmd8, work8);
    if (r != 0) return r;
    {
        char from[1300];
        printf("progress 0.999 Installing the game\n");
        fflush(stdout);
        snprintf(from, sizeof from, "%s%cCaelumGame" LOS_EXE, work8, LOS_SEP);
        if (!los_copy_file(from, game)) {
            printf("The game was built, but CaelumGame could not be copied next to Caelum (error %lu).\n",
                   los_last_error());
            return 1;
        }
        snprintf(from, sizeof from, "%s%cCaelumGame.build.json", work8, LOS_SEP);
        if (!los_copy_file(from, sj)) {                /* the stamp last: written only once the game is in place */
            printf("The game was built, but its build stamp could not be written (error %lu).\n", los_last_error());
            return 1;
        }
    }
    if (rebuild) {
        pso_cfg_load(s_ini);
        pso_cfg_set("builder.rebuild", "0");
        pso_cfg_save();
    }
    printf("progress 1 Built\n");
    fflush(stdout);
    return 0;
}
#endif

int launcher_boot(void) {
    int (*probe)(const char*, char*, int, char*, int, char*, int);
    int (*run)(const char*, const char*, const char*);
    void* dll;
    char id[8], title[96], err[256];

    /* a player does not want a console behind the launcher (PSO_CONSOLE=1 keeps it for bug reports) */
    if (!getenv("PSO_CONSOLE")) los_hide_console();
    resolve_dirs();
    if (!getenv("PSO_CONSOLE")) {
        /* no console: keep the run's messages (and any crash trace) in caelum.log next to the exe */
        char logp[1200];
        const char* cd = getenv("PSO_CARD_DIR");
        if (cd && cd[0]) {      /* a second instance (--card-dir) keeps its own log: caelum_<folder>.log */
            char tag[64];
            size_t n = 0;
            for (const char* q = cd; *q && n + 1 < sizeof tag; q++)
                tag[n++] = (*q == '\\' || *q == '/' || *q == ':') ? '_' : *q;
            tag[n] = 0;
            snprintf(logp, sizeof logp, "%s%ccaelum_%s.log", s_data_dir, LOS_SEP, tag);
        } else {
#ifdef CAELUM_LAUNCHER
            snprintf(logp, sizeof logp, "%s%ccaelum_launcher.log", s_data_dir, LOS_SEP);
#else
            snprintf(logp, sizeof logp, "%s%ccaelum.log", s_data_dir, LOS_SEP);
#endif
        }
        /* truncate once, then append-only for both streams: each write lands at the current end of the file, so
         * stdout, stderr and the renderer DLL (its own CRT handles on the same file) cannot overwrite each other
         * (a "w" stdout left a ~95 KB hole of zero bytes at the start of the log, losing the startup lines) */
        /* wide paths on Windows: an install folder with non-ASCII letters is not representable in the ANSI code page,
         * and a failed freopen closes stdout - every later printf then crashed the program (found 2026-11-23) */
        los_redirect_log(logp);
    }
    dll = load_renderer(0);
    if (!dll) return 0;
    probe = s_disc_probe;
    run = s_run;

    pso_cfg_load(s_ini);
    snprintf(s_disc, sizeof s_disc, "%s", pso_cfg_get("general.disc", ""));

    {   /* --game=<image> (CAELUM_DISC; RecompLauncher passes the player's disc): this run only, no dialog, not saved.
         * The game exe started from here inherits the variable and so reads the same image. */
        const char* given = getenv("CAELUM_DISC");
        if (given && given[0]) {
            snprintf(s_disc, sizeof s_disc, "%s", given);
            if (!probe(s_disc, id, sizeof id, title, sizeof title, err, sizeof err) || !is_pso_ep3(id)) {
                PsoDiscInfo why;
                char reason[512];
                pso_disc_identify(&g_pso_disc_api, s_disc, &why, NULL, NULL);
                pso_disc_describe(&why, reason, sizeof reason);
                fprintf(stderr, "launcher: --game %s: %s\n", s_disc, reason);
                los_msg(reason[0] ? reason : "The disc image given with --game is not Phantasy Star Online Episode III.");
                s_exit_code = 2;
                return 0;
            }
        }
    }

    /* a saved disc that is gone or no longer opens is treated like a first launch */
    if (!s_disc[0] || !los_file_exists(s_disc) || !probe(s_disc, id, sizeof id, title, sizeof title, err, sizeof err)) {
        char picked[1024];
        if (!los_ask_disc(picked, sizeof picked)) return 0;
        if (!probe(picked, id, sizeof id, title, sizeof title, err, sizeof err)) {
            los_msg("That file is not a GameCube disc image this program can read, so it cannot be a disc image of "
                    "Phantasy Star Online Episode III.\n\nThe program will now close.");
            return 0;
        }
        if (!is_pso_ep3(id)) {
            los_msg("This is not a valid disc image of Phantasy Star Online Episode III.\n\n"
                    "(Expected game id GPSJ8P, GPSE8P or GPSP8P.)\n\nThe program will now close.");
            return 0;
        }
        snprintf(s_disc, sizeof s_disc, "%s", picked);
        pso_cfg_set("general.disc", s_disc);
        pso_cfg_save();
    } else if (!is_pso_ep3(id)) {
        /* the ini was edited by hand to another game */
        los_msg("The disc image named in caelum.ini is not Phantasy Star Online Episode III.\n\n"
                "The program will now close.");
        return 0;
    }
    {
        char ldir[1100];
        char probe_rml[1200];
        void (*set_picker)(const char* (*)(void)) =
            (void (*)(const char* (*)(void)))los_dlsym(dll, "pso_launcher_set_disc_picker");
        if (set_picker) set_picker(change_disc_image);
        snprintf(ldir, sizeof ldir, "%s%c%s", s_exe_dir, LOS_SEP, "launcher");
        snprintf(probe_rml, sizeof probe_rml, "%s%clauncher.rml", ldir, LOS_SEP);
        if (!los_file_exists(probe_rml)) {
            /* running from a build tree: the graphics live in caelum\launcher, one level up */
            snprintf(ldir, sizeof ldir, "%s%c..%clauncher", s_exe_dir, LOS_SEP, LOS_SEP);
        }
        los_setenv("PSO_INI_PATH", s_ini);          /* the overlay's in-game Options (pso_launcher.cpp) */
#ifdef CAELUM_LAUNCHER
        return launcher_play_loop(dll, run, ldir);   /* the launcher exe: Play starts CaelumGame.exe */
#endif
        /* overlay Reset relaunched this exe, or the launcher exe started it: straight into the game */
        if (getenv("PSO_RESET_BOOT") || (getenv("PSO_FROM_LAUNCHER") && getenv("PSO_FROM_LAUNCHER")[0] == '1')) {
            void (*prefs)(const char*) = (void (*)(const char*))los_dlsym(dll, "pso_launcher_window_prefs");
            los_setenv("PSO_RESET_BOOT", "");
            if (prefs) prefs(s_ini);               /* window size / fullscreen / backend, as the launcher sets them */
        } else if (!run(ldir, s_ini, s_disc)) { close_launcher(dll); return 0; }
    }    /* launcher window closed or Quit */

#ifndef CAELUM_LAUNCHER
    /* The picker can change regions while the launcher is open. Check the final
     * selection before importing source data or touching that region's saves. */
    if (!probe(s_disc, id, sizeof id, title, sizeof title, err, sizeof err) || !is_pso_ep3(id)) {
        close_launcher(dll);
        los_msg("The selected disc image can no longer be opened as Phantasy Star Online Episode III.");
        return 0;
    }
    if (PSO_THIS_BUILD != PSO_BUILD_PAL) {
        close_launcher(dll);
        los_msg("Please use Caelum, the shared player executable for PAL, USA and Japan disc images.");
        return 0;
    }
    select_disc_source(id);
    printf("pso_recomp: disc %s (%s, %s) build %s\n", s_disc, id, title, pso_build_name(PSO_THIS_BUILD));
    convert_old_saves(id);

    /* the launcher saved its settings: reload them, hand the private-server address to the network code */
    pso_cfg_load(s_ini);
    {
        const char* dns = pso_cfg_get("network.dns", "");
        const char* srv = pso_cfg_get("network.server", "");
        if (pso_cfg_get_int("network.log", 0)) los_setenv("PSO_NET_LOG", "1");   /* ini: [network] log=1 */
        if (!pso_cfg_get_int("online.auto_prompts", 1)) los_setenv("PSO_AUTO_PROMPTS", "0");   /* ini: [online] auto_prompts=0 */
        {   /* ini: [general] language (the launcher writes it, from the OS language on first run) forces the
             * game's own language (canonical_data.c). No key (old recordings' ini): the save's choice stays. */
            const char* lang = pso_lang_normalize(pso_cfg_get("general.language", ""));
            if (lang && !getenv("PSO_LANGUAGE")) los_setenv("PSO_LANGUAGE", lang);
        }
        los_setenv("PSO_SHOW_STATS", pso_cfg_get_int("video.show_stats", 0) ? "1" : "0");   /* ini: [video] show_stats */
        los_setenv("PSO_CARD_ART_HIGHRES", pso_cfg_get_int("video.hd_card_art", 1) ? "1" : "0");   /* ini: [video] hd_card_art (card_art.h) */
        if (!getenv("PSO_FASTER_COM"))                    /* ini: [gameplay] faster_com (host.c fast_com_call) */
            los_setenv("PSO_FASTER_COM", pso_cfg_get_int("gameplay.faster_com", 0) ? "1" : "0");
        if (!getenv("PSO_DRESSING_ROOM"))
            los_setenv("PSO_DRESSING_ROOM", pso_cfg_get_int("gameplay.dressing_room", 0) ? "1" : "0");
        if (!getenv("PSO_BATTLE_CHARACTER"))
            los_setenv("PSO_BATTLE_CHARACTER", pso_cfg_get_int("gameplay.battle_character", 0) ? "1" : "0");
        if (!getenv("PSO_DISABLE_CENSOR"))
            los_setenv("PSO_DISABLE_CENSOR", pso_cfg_get_int("gameplay.disable_censor", 0) ? "1" : "0");
        if (!getenv("PSO_SKIP_INTRO"))                    /* ini: [gameplay] skip_intro (host.c skip_intro_call) */
            los_setenv("PSO_SKIP_INTRO", pso_cfg_get_int("gameplay.skip_intro", 0) ? "1" : "0");
        los_setenv("PSO_CSTICK_CAMERA", pso_cfg_get_int("input.cstick_camera", 1) ? "1" : "0");   /* ini: [input] cstick_camera (host.c) */
        if (!getenv("PSO_RUMBLE"))                        /* ini: [input] rumble (host_gfx.c hostgfx_rumble) */
            los_setenv("PSO_RUMBLE", pso_cfg_get_int("input.rumble", 1) ? "1" : "0");
        {   /* ini: [video] unlock_fps = 0 off, 1 unlimited (default, user 2026-11-25), 2/3/4 = capped at 60/120/144 presents per second */
            const int unlock = pso_cfg_get_int("video.unlock_fps", 1);
            if (!getenv("PSO_FRAME_INTERP")) los_setenv("PSO_FRAME_INTERP", unlock ? "1" : "0");
            static const char* const caps[] = {"0", "0", "60", "120", "144"};
            if (!getenv("PSO_INTERP_MAX_FPS") && unlock >= 2 && unlock <= 4) los_setenv("PSO_INTERP_MAX_FPS", caps[unlock]);
        }
        if (!getenv("PSO_WIDESCREEN"))                    /* ini: [video] widescreen = 1 (default, user 2026-11-25): fill a wider window (Hor+) */
            los_setenv("PSO_WIDESCREEN", pso_cfg_get_int("video.widescreen", 1) ? "1" : "0");
        {   /* ini: [audio] master_volume = 0..100 (percent) -> the mixer's master gain */
            char vol[16];
            snprintf(vol, sizeof vol, "%d", pso_cfg_get_int("audio.master_volume", 100));
            los_setenv("PSO_AUDIO_VOL", vol);
        }
        if (pso_cfg_get_int("audio.mute_in_background", 0)) los_setenv("PSO_AUDIO_MUTE_BG", "1");
        /* ini: [general] readable_ports = 1 (default) runs the readable ports instead of the generated code;
         * 0 falls back to the generated originals. An explicit PSO_PORT in the environment wins.
         * Debug builds only: without PSO_ENABLE_DEBUG the ports always run (port_on). */
#ifdef PSO_DEBUG_BUILD
        if (!getenv("PSO_PORT")) los_setenv("PSO_PORT", pso_cfg_get_int("general.readable_ports", 1) ? "1" : "0");
#endif
        if (dns[0]) los_setenv("PSO_NET_DNS", dns);
        if (srv[0]) los_setenv("PSO_NET_SERVER", srv);
    }

    /* the environment of the host layer */
    {
        /* Read once after launcher completion; overlay changes apply next boot only.
         * Explicit private replay folders remain logical-slot overrides. */
        const int swap = pso_cfg_get_int("misc.swap_memory_cards", 0) != 0;
        char p[1200];
        snprintf(p, sizeof p, "%s%csaves", s_data_dir, LOS_SEP);
        los_make_dir(p);
        const char* cd = getenv("PSO_CARD_DIR");        /* --card-dir <folder> (main.c) */
        if (swap && cd && (!strcmp(cd, "card_a") || !strcmp(cd, "card_b"))) cd = NULL;
        if (cd && cd[0]) {
            const int absolute = cd[1] == ':' || cd[0] == '\\' || cd[0] == '/';
            if (absolute) snprintf(p, sizeof p, "%s", cd);
            else snprintf(p, sizeof p, "%s%csaves%c%s", s_data_dir, LOS_SEP, LOS_SEP, cd);
        } else {
            snprintf(p, sizeof p, "%s%csaves%c%s", s_data_dir, LOS_SEP, LOS_SEP, swap ? "card_b" : "card_a");
        }
        los_make_dir(p);
        const int testing = pso_cfg_get_int("mods.testing", 0) != 0;   /* Mod Testing mode (testing_card_copy) */
        if (testing) {
            char copy[1200];
            los_setenv("PSO_MOD_TESTING", "1");   /* host.c: no network, every card in the offline story city */
            if (testing_card_copy(p, swap ? "card_b" : "card_a", copy, sizeof copy)) snprintf(p, sizeof p, "%s", copy);
        }
        los_setenv("PSO_HOST_CARD", p);
        printf("pso_recomp: memory card folder: %s\n", p);
        {   /* Slot B uses the opposite folder; host_card.c rejects duplicate slot mappings. */
            char b[1200];
            const char* replay_b=getenv("PSO_CARD_B_DIR");
            if(replay_b && replay_b[0]) snprintf(b,sizeof b,"%s",replay_b);
            else snprintf(b, sizeof b, "%s%csaves%c%s", s_data_dir, LOS_SEP, LOS_SEP, swap ? "card_a" : "card_b");
            los_make_dir(b);
            if (testing) {
                char copy[1200];
                if (testing_card_copy(b, swap ? "card_a" : "card_b", copy, sizeof copy)) snprintf(b, sizeof b, "%s", copy);
            }
            los_setenv("PSO_HOST_CARD_B", b);
            printf("pso_recomp: memory card B folder: %s (swap %s)\n", b, swap ? "on" : "off");
        }
#ifdef PSO_SAVESTATES
        {   /* development builds: <PSO_SAVESTATE_DIR>\play_MMDD_HHMMSS.q<n>, the pso_states naming */
            int yy, mo, dd, hh, mi, ss;
            los_local_time(&yy, &mo, &dd, &hh, &mi, &ss);
            const char* dir = getenv("PSO_STATE_DIR");
            if (!dir || !dir[0]) dir = PSO_SAVESTATE_DIR;
            los_make_dir(dir);
            snprintf(p, sizeof p, "%s%cplay_%02d%02d_%02d%02d%02d", dir, LOS_SEP, mo, dd, hh, mi, ss);
            setenv_default("PSO_SNAPSHOT", p);
        }
#endif
    }
    /* PSO_NO_DRAW=1 (replays): no renderer, no window - the GX stream is still parsed and PSO_GXLOG still
     * digests it, so a replay checks the same thing, faster and in far less RAM */
    if (getenv("PSO_NO_DRAW") && getenv("PSO_NO_DRAW")[0] == '1') los_setenv("PSO_GFX", "");
    else los_setenv("PSO_GFX", s_dll);
    los_setenv("PSO_HOST_DISC", s_disc);
    los_setenv("PSO_DISC_NOD", "1");
    setenv_default("PSO_DVD_READY", "1");
    setenv_default("PSO_AUDIO_STUB", "1");
    setenv_default("PSO_NO_STALL", "1");
    setenv_default("PSO_SKIP_MOVIE_REL", "1");
    setenv_default("PSO_MAX_BLOCKS", "1000000000000");
    return 1;
#endif
}

int launcher_open_source(const char* image, const char* disc_dll) {
    unsigned char header[0x20];
    char id[7], why[600];
    void* disc;
    if (!image || !image[0] || strlen(image)>=sizeof s_disc || !disc_dll || !disc_dll[0]) return 0;
    void* module=los_dlopen(disc_dll,why,sizeof why);
    if (!module) { fprintf(stderr,"disc source: cannot load libnod bridge (%s)\n",why); return 0; }
    PsoDiscApi api={0};
    api.open=(void* (*)(const char*))los_dlsym(module,"pso_disc_open");
    api.read=(int (*)(void*,unsigned long long,void*,unsigned))los_dlsym(module,"pso_disc_read");
    api.size=(unsigned long long (*)(void*))los_dlsym(module,"pso_disc_size");
    api.close=(void (*)(void*))los_dlsym(module,"pso_disc_close");
    if (!api.open || !api.read || !api.size || !api.close) { los_dlclose(module); return 0; }
    disc=api.open(image);
    if (!disc) { los_dlclose(module); return 0; }
    int ok=api.read(disc,0,header,sizeof header);
    api.close(disc);
    if (!ok) { los_dlclose(module); return 0; }
    memcpy(id,header,6);id[6]=0;
    if (!is_pso_ep3(id)) { los_dlclose(module); return 0; }
    bind_mods(module);
    g_pso_disc_api=api; /* module stays loaded while host disc/audio handles use it */
    snprintf(s_disc,sizeof s_disc,"%s",image);
    los_setenv("PSO_HOST_DISC",image);los_setenv("PSO_DISC_NOD","1");los_setenv("PSO_DISC_ID",id);
    fprintf(stderr,"[source] %s rev%u image %s (libnod, no extracted-DOL input)\n",id,header[7],image);
    return 1;
}

const char* launcher_disc_path(void) { return s_disc[0] ? s_disc : NULL; }

/* [audio] sound_mode = stereo | mono: the GameCube kept this in the console's SRAM, which the port does not
 * model, so the choice made in Options > Sound lives here. -1 = not set (or not in player mode). */
int launcher_sound_mode(void) {
    const char* v;
    if (!s_ini[0]) return -1;
    v = pso_cfg_get("audio.sound_mode", "");
    if (!_stricmp(v, "mono") || !_stricmp(v, "monaural")) return 0;
    if (!_stricmp(v, "stereo")) return 1;
    return -1;
}

void launcher_save_sound_mode(int stereo) {
    if (!s_ini[0] || launcher_sound_mode() == (stereo ? 1 : 0)) return;
    pso_cfg_load(s_ini);                       /* keep edits the launcher or the user made meanwhile */
    pso_cfg_set("audio.sound_mode", stereo ? "stereo" : "mono");
    printf("  [sound] saved audio.sound_mode=%s -> %s\n", stereo ? "stereo" : "mono", pso_cfg_save() ? "ok" : "FAILED");
    fflush(stdout);
}

static unsigned be32(const unsigned char* p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

/* The game's executable. The disc's boot.dol (header 0x420) is only the small Nintendo-style loader; the game
 * itself is the file PsoV3.dol in the file system (the one Ghidra / DolRecomp worked from). Found by name in the
 * FST (header 0x424 / 0x428), any directory. */
int launcher_read_dol(unsigned char** out, size_t* size) {
    unsigned char h[8], identity[8];
    unsigned char* fst = NULL;
    unsigned fo, fs, n, i, doff = 0, dlen = 0;
    const char* names;
    void* disc;
    unsigned long long image_size;
    char disc_id[7];
    *out = NULL;
    *size = 0;
    if (!g_pso_disc_api.open || !g_pso_disc_api.read || !g_pso_disc_api.close ||
        !g_pso_disc_api.size || !s_disc[0]) return 0;
    disc = g_pso_disc_api.open(s_disc);
    if (!disc) return 0;
    image_size = g_pso_disc_api.size(disc);
    if (image_size < 0x42C || !g_pso_disc_api.read(disc, 0, identity, 8)) goto fail;
    memcpy(disc_id, identity, 6); disc_id[6] = 0;
    if (!g_pso_disc_api.read(disc, 0x424, h, 8)) goto fail;
    fo = be32(h);
    fs = be32(h + 4);
    if (fs < 12 || fs > 0x1000000u || (unsigned long long)fo + fs > image_size) goto fail;
    fst = (unsigned char*)malloc(fs);
    if (!fst || !g_pso_disc_api.read(disc, fo, fst, fs)) goto fail;
    n = be32(fst + 8);
    if (!n || fst[0] != 1 || (unsigned long long)n * 12 >= fs) goto fail;
    names = (const char*)fst + n * 12;
    for (i = 1; i < n; i++) {
        const unsigned char* e = fst + i * 12;
        unsigned no = be32(e) & 0xFFFFFFu;
        if (e[0] == 0 && no < fs - n * 12 && memchr(names+no,0,fs-n*12-no) &&
            _stricmp(names + no, "PsoV3.dol") == 0) {
            doff = be32(e + 4);
            dlen = be32(e + 8);
            break;
        }
    }
    if (!doff || dlen < 0x100 || dlen > 0x2000000u ||
        (unsigned long long)doff + dlen > image_size) goto fail;
    *out = (unsigned char*)malloc(dlen);
    if (!*out || !g_pso_disc_api.read(disc, doff, *out, dlen)) {
        free(*out);
        *out = NULL;
        goto fail;
    }
    free(fst);
    g_pso_disc_api.close(disc);
    *size = dlen;
    int source_build=pso_build_from_dol(*out,dlen);
    if (!getenv("PSO_ALLOW_ANY_DOL") &&
        (source_build == PSO_BUILD_NONE || source_build != pso_build_from_disc_id(disc_id) || identity[7] != 0)) {
        /* say why (pso_disc_identify.c): revision, modified executable, or a header / executable region mismatch */
        PsoDiscInfo why;
        char reason[512];
        pso_disc_identify(&g_pso_disc_api, s_disc, &why, NULL, NULL);
        pso_disc_describe(&why, reason, sizeof reason);
        if (getenv("PSO_NO_LAUNCHER")) fprintf(stderr,"disc source: %s\n", reason);
        else los_msg(reason[0] ? reason : "The disc header and PsoV3.dol do not identify the same supported game release.");
        free(*out); *out = NULL; *size = 0;
        return 0;
    }
    const char* canonical=getenv("PSO_CANONICAL_DATA");
    int importable=PSO_THIS_BUILD==PSO_BUILD_PAL && canonical && strcmp(canonical,"1")==0 &&
        (source_build==PSO_BUILD_NTSC || source_build==PSO_BUILD_JPN);
    if (!getenv("PSO_ALLOW_ANY_DOL") && source_build != PSO_THIS_BUILD && !importable) {
        /* the disc id said this build but the game executable is not the one the exe was generated from */
        char text[600];
        snprintf(text, sizeof text, "The game executable (PsoV3.dol) on this disc image is not the %s version this program was "
                 "generated from (a modified or different release of the disc).\n\nThe program will now close.",
                 pso_build_name(PSO_THIS_BUILD));
        if (getenv("PSO_NO_LAUNCHER")) fprintf(stderr,"disc source: unsupported PsoV3.dol revision\n");
        else los_msg(text);
        free(*out);
        *out = NULL;
        *size = 0;
        return 0;
    }
    return 1;
fail:
    free(fst);
    g_pso_disc_api.close(disc);
    return 0;
}
