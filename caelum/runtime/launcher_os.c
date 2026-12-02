/* launcher_os.c - launcher_os.h for Windows (wide-character Win32) and Linux (POSIX). */
#include "launcher_os.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>

static int wide(const char* s, wchar_t* w, int cap) { return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, cap) != 0; }
static void narrow(const wchar_t* w, char* out, size_t cap) {
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL)) out[0] = 0;
}

void los_exe_path(char* out, size_t cap) {
    wchar_t w[1024];
    w[0] = 0;
    GetModuleFileNameW(NULL, w, 1024);
    narrow(w, out, cap);
}

void los_msg(const char* text) {
    wchar_t w[2048];
    if (!wide(text, w, 2048)) wcscpy(w, L"(message not representable)");
    MessageBoxW(NULL, w, L"Phantasy Star Online Episode III", MB_ICONERROR | MB_OK | MB_SETFOREGROUND);
}

int los_ask_disc(char* out, size_t cap) {
    wchar_t file[1024] = L"";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.lpstrFilter = L"GameCube disc images (*.iso;*.gcm;*.wbfs;*.rvz;*.wia;*.ciso;*.gcz;*.nfs;*.tgc)\0"
                      L"*.iso;*.gcm;*.wbfs;*.rvz;*.wia;*.ciso;*.gcz;*.nfs;*.tgc\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = 1024;
    ofn.lpstrTitle = L"Select your Phantasy Star Online Episode III disc image";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return 0;
    narrow(file, out, cap);
    return out[0] != 0;
}

int los_file_exists(const char* path) {
    wchar_t w[1100];
    return wide(path, w, 1100) && GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
}
void los_make_dir(const char* path) {
    wchar_t w[1100];
    if (wide(path, w, 1100)) CreateDirectoryW(w, NULL);
}
int los_copy_file(const char* from, const char* to) {
    wchar_t a[1400], b[1400];
    return wide(from, a, 1400) && wide(to, b, 1400) && CopyFileW(a, b, FALSE);
}
int los_rename(const char* from, const char* to) {
    wchar_t a[1400], b[1400];
    return wide(from, a, 1400) && wide(to, b, 1400) && MoveFileW(a, b);
}
int los_delete_file(const char* path) {
    wchar_t w[1400];
    return wide(path, w, 1400) && DeleteFileW(w);
}
FILE* los_fopen(const char* path, const char* mode) {
    wchar_t w[1400], m[16];
    return wide(path, w, 1400) && wide(mode, m, 16) ? _wfopen(w, m) : NULL;
}
void los_list_dir(const char* dir, void (*fn)(const char*, int, void*), void* ctx) {
    wchar_t pattern[1200];
    char name[1100];
    WIN32_FIND_DATAW f;
    HANDLE h;
    if (!wide(dir, pattern, 1190)) return;
    wcscat(pattern, L"\\*");
    if ((h = FindFirstFileW(pattern, &f)) == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        narrow(f.cFileName, name, sizeof name);
        if (name[0]) fn(name, (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, ctx);
    } while (FindNextFileW(h, &f));
    FindClose(h);
}
int los_redirect_log(const char* path) {
    wchar_t w[1200];
    FILE* t = NULL;
    if (!wide(path, w, 1200) || (t = _wfopen(w, L"w")) == NULL) return 0;
    fclose(t);
    if (!_wfreopen(w, L"a", stdout)) return 0;
    setvbuf(stdout, NULL, _IOLBF, 4096);
    if (_wfreopen(w, L"a", stderr)) setvbuf(stderr, NULL, _IONBF, 0);
    return 1;
}
void los_hide_console(void) { FreeConsole(); }
void* los_dlopen(const char* path, char* err, size_t cap) {
    wchar_t w[1100];
    HMODULE m;
    if (!wide(path, w, 1100)) { snprintf(err, cap, "path not representable"); return NULL; }
    for (wchar_t* q = w; *q; ++q) if (*q == L'/') *q = L'\\';   /* the search path flag needs '\\' */
    m = LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) snprintf(err, cap, "Windows error %lu (2 = file not found, 126 = one of its libraries - nod.dll, "
                     "SDL3.dll, webgpu_dawn.dll - is missing from that folder)", (unsigned long)GetLastError());
    return m;
}
void* los_dlsym(void* lib, const char* name) { return (void*)GetProcAddress((HMODULE)lib, name); }
void los_dlclose(void* lib) { FreeLibrary((HMODULE)lib); }
int los_run_wait(const char* exe, const char* dir, unsigned long* code) {
    wchar_t wexe[1200], wdir[1100], cmd[1300];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD c = 0;
    if (!wide(exe, wexe, 1200) || !wide(dir, wdir, 1100)) return 0;
    swprintf(cmd, 1300, L"\"%ls\"", wexe);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(wexe, cmd, NULL, NULL, FALSE, 0, NULL, wdir, &si, &pi)) return 0;
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &c);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (code) *code = c;
    return 1;
}
int los_spawn_detached(const char* cmdline, const char* dir) {
    wchar_t wcmd[4096], wdir[1100];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    if (!wide(cmdline, wcmd, 4096) || !wide(dir, wdir, 1100)) return 0;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    /* its own process, outside any job this launcher may be in (it must outlive us) */
    if (!CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB, NULL, wdir, &si, &pi) &&
        !CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, wdir, &si, &pi))
        return 0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}
unsigned long los_pid(void) { return (unsigned long)GetCurrentProcessId(); }
void los_local_time(int* year, int* month, int* day, int* hour, int* minute, int* second) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    *year = t.wYear; *month = t.wMonth; *day = t.wDay; *hour = t.wHour; *minute = t.wMinute; *second = t.wSecond;
}
int los_setenv(const char* name, const char* value) { return _putenv_s(name, value ? value : ""); }
unsigned long los_last_error(void) { return (unsigned long)GetLastError(); }

#else   /* Linux / POSIX */
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;

void los_exe_path(char* out, size_t cap) {
    const ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    out[n > 0 ? n : 0] = 0;
}

/* a command's first output line (zenity / kdialog); 1 = it ran and printed something */
static int run_capture(char* const argv[], char* out, size_t cap) {
    int fd[2];
    pid_t pid;
    posix_spawn_file_actions_t fa;
    size_t n = 0;
    int status = 0;
    if (pipe(fd) != 0) return 0;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    const int ok = posix_spawnp(&pid, argv[0], &fa, NULL, argv, environ) == 0;
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (ok) {
        ssize_t r;
        while (n + 1 < cap && (r = read(fd[0], out + n, cap - 1 - n)) > 0) n += (size_t)r;
    }
    close(fd[0]);
    if (!ok) return 0;
    waitpid(pid, &status, 0);
    out[n] = 0;
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = 0;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 && n > 0;
}

static int have_program(const char* name) {
    const char* path = getenv("PATH");
    char buf[1200];
    if (!path) path = "/usr/bin:/bin";
    while (*path) {
        const char* end = strchr(path, ':');
        const size_t len = end ? (size_t)(end - path) : strlen(path);
        snprintf(buf, sizeof buf, "%.*s/%s", (int)len, path, name);
        if (access(buf, X_OK) == 0) return 1;
        if (!end) break;
        path = end + 1;
    }
    return 0;
}

void los_msg(const char* text) {
    fprintf(stderr, "Phantasy Star Online Episode III: %s\n", text);
    char out[16];
    if (getenv("PSO_NO_DIALOGS")) return;   /* scripted test runs: a dialog would wait for a click on a virtual screen */
    if (have_program("zenity")) {
        char* argv[] = {(char*)"zenity", (char*)"--error", (char*)"--no-markup",
                        (char*)"--title=Phantasy Star Online Episode III", (char*)"--text", (char*)text, NULL};
        run_capture(argv, out, sizeof out);
    } else if (have_program("kdialog")) {
        char* argv[] = {(char*)"kdialog", (char*)"--title", (char*)"Phantasy Star Online Episode III",
                        (char*)"--error", (char*)text, NULL};
        run_capture(argv, out, sizeof out);
    }
}

int los_ask_disc(char* out, size_t cap) {
    out[0] = 0;
    if (have_program("zenity")) {
        char* argv[] = {(char*)"zenity", (char*)"--file-selection",
                        (char*)"--title=Select your Phantasy Star Online Episode III disc image",
                        (char*)"--file-filter=GameCube disc images | *.iso *.gcm *.wbfs *.rvz *.wia *.ciso *.gcz *.nfs *.tgc "
                               "*.ISO *.GCM *.WBFS *.RVZ *.WIA *.CISO *.GCZ *.NFS *.TGC",
                        (char*)"--file-filter=All files | *", NULL};
        return run_capture(argv, out, cap);
    }
    if (have_program("kdialog")) {
        char* argv[] = {(char*)"kdialog", (char*)"--title", (char*)"Select your Phantasy Star Online Episode III disc image",
                        (char*)"--getopenfilename", (char*)".",
                        (char*)"GameCube disc images (*.iso *.gcm *.wbfs *.rvz *.wia *.ciso *.gcz *.nfs *.tgc)", NULL};
        return run_capture(argv, out, cap);
    }
    fprintf(stderr, "No file dialog program (zenity or kdialog) was found. Put the disc image path in caelum.ini:\n"
                    "  [general]\n  disc=/path/to/your/disc.iso\n");
    los_msg("No file dialog program (zenity or kdialog) is installed. Write the path of your disc image into "
            "caelum.ini next to Caelum, as  disc=/path/to/disc.iso  under [general].");
    return 0;
}

int los_file_exists(const char* path) { return access(path, F_OK) == 0; }
void los_make_dir(const char* path) { mkdir(path, 0777); }
int los_copy_file(const char* from, const char* to) {
    char buf[65536];
    struct stat st;
    int ok = 1;
    const int in = open(from, O_RDONLY);
    if (in < 0) return 0;
    if (fstat(in, &st) != 0) st.st_mode = 0644;
    const int out = open(to, O_WRONLY | O_CREAT | O_TRUNC, st.st_mode & 0777);
    if (out < 0) { close(in); return 0; }
    for (;;) {
        const ssize_t r = read(in, buf, sizeof buf);
        if (r == 0) break;
        if (r < 0 || write(out, buf, (size_t)r) != r) { ok = 0; break; }
    }
    close(in);
    if (close(out) != 0) ok = 0;
    return ok;
}
int los_delete_file(const char* path) { return unlink(path) == 0; }
int los_rename(const char* from, const char* to) { return access(to, F_OK) != 0 && rename(from, to) == 0; }
FILE* los_fopen(const char* path, const char* mode) { return fopen(path, mode); }
void los_list_dir(const char* dir, void (*fn)(const char*, int, void*), void* ctx) {
    DIR* d = opendir(dir);
    struct dirent* e;
    char full[1400];
    struct stat st;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
        fn(e->d_name, stat(full, &st) == 0 && S_ISDIR(st.st_mode), ctx);
    }
    closedir(d);
}
int los_redirect_log(const char* path) {
    FILE* t = fopen(path, "w");
    if (!t) return 0;
    fclose(t);
    if (!freopen(path, "a", stdout)) return 0;
    setvbuf(stdout, NULL, _IOLBF, 4096);
    if (freopen(path, "a", stderr)) setvbuf(stderr, NULL, _IONBF, 0);
    return 1;
}
void los_hide_console(void) {}   /* a Linux program started from the desktop has no console window */
void* los_dlopen(const char* path, char* err, size_t cap) {
    void* h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) snprintf(err, cap, "%s", dlerror());
    return h;
}
void* los_dlsym(void* lib, const char* name) { return dlsym(lib, name); }
void los_dlclose(void* lib) { dlclose(lib); }
int los_run_wait(const char* exe, const char* dir, unsigned long* code) {
    char* argv[] = {(char*)exe, NULL};
    pid_t pid = fork();
    int status = 0;
    if (pid < 0) return 0;
    if (pid == 0) {
        if (chdir(dir) != 0) _exit(126);
        execv(exe, argv);
        _exit(127);
    }
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127) return 0;   /* exec failed */
    if (code) *code = WIFEXITED(status) ? (unsigned long)WEXITSTATUS(status) : 128ul + (unsigned long)WTERMSIG(status);
    return 1;
}
int los_spawn_detached(const char* cmdline, const char* dir) {
    /* double fork: the command is re-parented to init, in its own session, so it outlives this process */
    pid_t pid = fork();
    int status = 0;
    if (pid < 0) return 0;
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0);
        if (chdir(dir) != 0) _exit(126);
        execl("/bin/sh", "sh", "-c", cmdline, (char*)NULL);
        _exit(127);
    }
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
unsigned long los_pid(void) { return (unsigned long)getpid(); }
void los_local_time(int* year, int* month, int* day, int* hour, int* minute, int* second) {
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    *year = t.tm_year + 1900; *month = t.tm_mon + 1; *day = t.tm_mday; *hour = t.tm_hour; *minute = t.tm_min; *second = t.tm_sec;
}
int los_setenv(const char* name, const char* value) {
    return value && value[0] ? setenv(name, value, 1) : unsetenv(name);   /* same as Windows _putenv_s */
}
unsigned long los_last_error(void) { return (unsigned long)errno; }
#endif
