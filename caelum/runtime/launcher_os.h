/* launcher_os.h - the operating-system services of the player start-up (launcher_boot.c), for Windows and Linux.
 *
 * Every path is UTF-8. On Windows each call converts to UTF-16 and uses the wide API, so an install folder with
 * non-ASCII letters works (the ANSI code page cannot hold every name; found 2026-11-23). On Linux paths are bytes
 * and already UTF-8. Message boxes: Windows MessageBox; Linux zenity or kdialog when present, always also stderr. */
#ifndef PSO_LAUNCHER_OS_H
#define PSO_LAUNCHER_OS_H

#include <stddef.h>
#include <stdio.h>

#ifdef _WIN32
#define LOS_SEP '\\'
#define LOS_SEP_STR "\\"
#define LOS_EXE ".exe"
#define LOS_GFX_LIB "pso_gfx.dll"
#else
#define LOS_SEP '/'
#define LOS_SEP_STR "/"
#define LOS_EXE ""
#define LOS_GFX_LIB "pso_gfx.so"
#endif

/* full path of the running executable */
void los_exe_path(char* out, size_t cap);
/* an error / information message to the player (title "Phantasy Star Online Episode III") */
void los_msg(const char* text);
/* the open-file dialog for a disc image; 1 = a file was chosen */
int los_ask_disc(char* out, size_t cap);
int los_file_exists(const char* path);
void los_make_dir(const char* path);
int los_copy_file(const char* from, const char* to);   /* overwrites; 1 = ok */
int los_delete_file(const char* path);
int los_rename(const char* from, const char* to);       /* 1 = ok; fails when to exists */
FILE* los_fopen(const char* path, const char* mode);
/* calls fn for each entry of dir (not "." / ".."); is_dir = 1 for folders */
void los_list_dir(const char* dir, void (*fn)(const char* name, int is_dir, void* ctx), void* ctx);
/* stdout and stderr appended to path (truncated once first); 1 = ok */
int los_redirect_log(const char* path);
void los_hide_console(void);
/* shared library: the renderer / libnod bridge. err gets the system's reason on failure. */
void* los_dlopen(const char* path, char* err, size_t cap);
void* los_dlsym(void* lib, const char* name);
void los_dlclose(void* lib);
/* start exe (no arguments) in dir and wait; 1 = started, *code = its exit code */
int los_run_wait(const char* exe, const char* dir, unsigned long* code);
/* start a command line on its own, not waited for and outliving this process; 1 = started */
int los_spawn_detached(const char* cmdline, const char* dir);
unsigned long los_pid(void);
void los_local_time(int* year, int* month, int* day, int* hour, int* minute, int* second);
int los_setenv(const char* name, const char* value);
/* last OS error number (Windows GetLastError, else errno) */
unsigned long los_last_error(void);

#endif
