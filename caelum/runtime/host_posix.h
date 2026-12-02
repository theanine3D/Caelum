/* host_posix.h - the handful of Windows C runtime / Win32 names the runtime uses, for Linux and other POSIX systems.
 *
 * Force-included into every runtime and port file on non-Windows builds (caelum/CMakeLists.txt), so shared code
 * such as the mod overlay (host.c) and the frame pacing compiles unchanged on both systems instead of being stubbed
 * out. Only names with an exact POSIX meaning are here: case-insensitive compares, 64-bit seeks, a millisecond
 * clock and sleep, a recursive lock with Windows CRITICAL_SECTION semantics, and full-barrier atomics. Anything with
 * no faithful equivalent (wide-character paths, window/dialog calls) stays behind #ifdef _WIN32 in its own file. */
#ifndef HOST_POSIX_H
#define HOST_POSIX_H
#ifndef _WIN32

#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1          /* fseeko/ftello, PTHREAD_MUTEX_RECURSIVE, strcasecmp with the full prototype */
#endif
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <time.h>

#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>

#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define _strdup strdup
#define _fseeki64(f, off, whence) fseeko((f), (off_t)(off), (whence))
#define _ftelli64(f) ((long long)ftello(f))
#define _mkdir(path) mkdir((path), 0777)

/* Win32 GetTickCount64 / Sleep: monotonic milliseconds, sleep in milliseconds */
static inline unsigned long long GetTickCount64(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}
static inline void Sleep(unsigned ms) {
    struct timespec ts = { (time_t)(ms / 1000u), (long)(ms % 1000u) * 1000000L };
    while (nanosleep(&ts, &ts) != 0) {}
}

/* CRITICAL_SECTION: a recursive mutex (the same thread may enter again, as on Windows) */
typedef pthread_mutex_t CRITICAL_SECTION;
static inline void InitializeCriticalSection(CRITICAL_SECTION* cs) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(cs, &a);
    pthread_mutexattr_destroy(&a);
}
static inline void EnterCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_lock(cs); }
static inline void LeaveCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_unlock(cs); }
static inline void DeleteCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_destroy(cs); }

/* SRWLOCK (exclusive use only in this code base): a plain mutex */
typedef pthread_mutex_t SRWLOCK;
#define SRWLOCK_INIT PTHREAD_MUTEX_INITIALIZER
static inline void AcquireSRWLockExclusive(SRWLOCK* l) { pthread_mutex_lock(l); }
static inline void ReleaseSRWLockExclusive(SRWLOCK* l) { pthread_mutex_unlock(l); }

/* MSVC CRT _heapchk (PSO_HEAPCHK debugging aid): glibc has no heap walker; report "ok" (use valgrind/ASan there) */
#define _HEAPOK (-2)
#define _HEAPEMPTY (-1)
#define _heapchk() _HEAPOK

/* Interlocked*: full-barrier atomics on a 32-bit LONG (Windows LONG is 32 bits on every target) */
typedef int32_t LONG;
#define InterlockedIncrement(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedDecrement(p) __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedOr(p, v) __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
/* returns the value before the call, like Windows */
#define InterlockedCompareExchange(p, xchg, cmp) __extension__({ \
    __typeof__(*(p)) host_posix_expected_ = (cmp); \
    __atomic_compare_exchange_n((p), &host_posix_expected_, (xchg), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); \
    host_posix_expected_; })

/* plain Win32 integer types */
typedef uint32_t DWORD;
typedef unsigned long long ULONGLONG;
typedef int BOOL;
#ifndef MAX_PATH
#define MAX_PATH 4096
#endif
static inline DWORD GetTickCount(void) { return (DWORD)GetTickCount64(); }

/* QueryPerformanceCounter: a nanosecond monotonic clock */
typedef union { struct { uint32_t LowPart; int32_t HighPart; } u; long long QuadPart; } LARGE_INTEGER;
static inline BOOL QueryPerformanceFrequency(LARGE_INTEGER* f) { f->QuadPart = 1000000000ll; return 1; }
static inline BOOL QueryPerformanceCounter(LARGE_INTEGER* t) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    t->QuadPart = (long long)ts.tv_sec * 1000000000ll + ts.tv_nsec;
    return 1;
}
#define timeBeginPeriod(ms) ((void)(ms))    /* nanosleep is already fine-grained */
#define timeEndPeriod(ms) ((void)(ms))

/* environment */
#include <stdlib.h>
/* Windows _putenv_s with an empty value REMOVES the variable (getenv then returns NULL); code relies on that */
static inline int _putenv_s(const char* name, const char* value) {
    return value && value[0] ? setenv(name, value, 1) : unsetenv(name);
}

/* shared libraries (pso_gfx.so): dlopen/dlsym. The library's own dependencies resolve through its RPATH ($ORIGIN),
 * so SetDllDirectory has nothing to do here. */
#include <dlfcn.h>
#include <errno.h>
typedef void* HMODULE;
static inline HMODULE LoadLibraryA(const char* path) {
    HMODULE h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) fprintf(stderr, "dlopen %s: %s\n", path, dlerror());
    return h;
}
#define GetProcAddress(h, name) dlsym((h), (name))
#define FreeLibrary(h) dlclose(h)
#define SetDllDirectoryA(dir) ((void)(dir), 1)
static inline DWORD GetLastError(void) { return (DWORD)errno; }

#endif
#endif
