/* launcher_boot.h - the player-facing start-up (first-launch disc dialog, launcher window). */
#ifndef PSO_LAUNCHER_BOOT_H
#define PSO_LAUNCHER_BOOT_H

#include <stddef.h>

/* Disc access through pso_gfx.dll (libnod: ISO / GCM, WBFS, RVZ, CISO, GCZ, NFS, TGC ...). Filled by
 * launcher_boot() once the DLL is loaded; open == NULL otherwise. */
typedef struct {
    void* (*open)(const char* path);
    int (*read)(void* disc, unsigned long long offset, void* buf, unsigned len);   /* 1 = ok */
    unsigned long long (*size)(void* disc);
    void (*close)(void* disc);
} PsoDiscApi;
extern PsoDiscApi g_pso_disc_api;

/* Player mode: the exe was started without a DOL argument and without dev environment settings (PSO_HOST_DISC).
 * Does everything before the game boots: reads caelum.ini next to the exe, asks for the disc image when none
 * is saved, checks it is PSO Episode III, shows the launcher, and sets the PSO_* environment the host layer reads
 * (disc, memory card folder, quick-save folder, renderer DLL). Returns 1 to boot the game, 0 to exit. */
int launcher_boot(void);
/* The launcher exe's exit code after launcher_boot(): 0, except a disc given with --game that cannot be used (2). */
int launcher_exit_code(void);
/* Caelum --prepare (RecompLauncher's setup step, no window): builds CaelumGame from the disc of --game (CAELUM_DISC)
 * and copies it next to the exe; prints "progress <0..1> <text>" lines. Returns the exit code (0 = built or already
 * built; 2 = a disc that cannot be used, after a "wrong-input game <reason>" line; else the builder's code). */
int launcher_prepare(void);
/* Headless image input: binds only libnod exports, probes the source image and
 * sets disc access/identity. No launcher UI, ini writes or save conversion. */
int launcher_open_source(const char* image, const char* disc_dll);

/* Options > Sound, kept in caelum.ini ([audio] sound_mode = stereo|mono). Get: 1 stereo, 0 mono, -1 unset
 * or not in player mode. Save: ignored outside player mode and when unchanged. */
int launcher_sound_mode(void);
void launcher_save_sound_mode(int stereo);

/* The disc path chosen by launcher_boot (UTF-8), or NULL. */
const char* launcher_disc_path(void);

/* PsoV3.dol of the chosen disc image (malloc'd; the caller frees). 1 = ok. */
int launcher_read_dol(unsigned char** out, size_t* size);

#endif
