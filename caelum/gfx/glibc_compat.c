/* glibc_compat.c - Linux only: keeps Caelum's Linux binaries at the glibc 2.35 baseline (Ubuntu 22.04, Debian 12).
 *
 * Two problems, one file:
 *  - Built on glibc 2.35 (the WSL release builds): Aurora's prebuilt Dawn (libwebgpu_dawn.a) was compiled against
 *    glibc 2.38+, whose headers turn strtol & co. into the C23 entry points __isoc23_strtol ... (they also accept a
 *    "0b" binary prefix). Older glibc does not have them, and dlopen failed with "undefined symbol:
 *    __isoc23_strtoull". The Bootlin aarch64 GCC's static libstdc++ (glibc 2.39) calls arc4random (glibc 2.36).
 *  - Built on a newer distribution (2026-12-15: native builds on CachyOS, glibc 2.44): every reference - our code, the
 *    static libstdc++, prebuilt Dawn / Tint and libnod - binds to glibc's newest symbol versions (__isoc23_* 2.38,
 *    fmod/fmodf 2.38, acosf/asinf/atan2f/coshf/sinhf/sqrtf... 2.43, cosh/sinh 2.44, arc4random 2.36, pidfd_spawnp
 *    2.39) and the binary would not start on an older system.
 * The definitions here are linked into the binary (pso_gfx.so via CMakeLists.txt, Teaserv and the Modkit helpers via
 * their release tools), so those references bind to them instead:
 *   - __isoc23_strto*: the classic function (the original GLIBC_2.2.5 / 2.17 symbol), plus C23's "0b" prefix rule,
 *     so the result is the same as C23's; __isoc23_*scanf: the classic scanf functions
 *   - the re-versioned math functions: forwarded to their original versions (glibc keeps both; the new ones changed
 *     error handling / rounding wrappers only)
 *   - arc4random*: getrandom (glibc 2.25)
 *   - strlcpy/strlcat/wcslcpy/wcslcat (2.38): own copies; __isoc23_wcstol, log10f (2.43): the old versions
 *   - pidfd_spawnp / pidfd_getpid (Rust std weak references in libnod): ENOSYS, as on an older glibc; Rust then uses its
 *     classic spawn path (nod never spawns processes)
 * Hidden: nothing is exported from pso_gfx.so. CAELUM_COMPAT_WEAK: the copy tools/linux_aarch64.cmake links into every
 * arm64 program (static libstdc++ needs __isoc23_strto* / arc4random) - weak, default visibility, and only those names,
 * so a target that compiles this file itself (pso_gfx.so) keeps its own. Compile as C with -fno-builtin. */
#include <features.h>   /* defines __GLIBC__ */
#if defined(__linux__) && defined(__GLIBC__) && (defined(__x86_64__) || defined(__aarch64__))
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <wchar.h>
#include <errno.h>
#include <ctype.h>
#include <sys/types.h>
#include <sys/random.h>

#ifdef CAELUM_COMPAT_WEAK
#define COMPAT_API __attribute__((visibility("default"), weak))
#else
#define COMPAT_API __attribute__((visibility("hidden")))
#endif
#if defined(__x86_64__)
#  define OLD "GLIBC_2.2.5"
#else
#  define OLD "GLIBC_2.17"
#endif
/* old_<name> is bound to <name>@<OLD>: the original function, never the C23 or re-versioned one (GCC 15+ defaults to
 * C23, where <stdlib.h> itself would redirect strtol to __isoc23_strtol - which is defined below) */
#define BIND_OLD(name) __asm__(".symver old_" #name "," #name "@" OLD);

/* ---- __isoc23_strto* ---- */
BIND_OLD(strtol) long old_strtol(const char*, char**, int);
BIND_OLD(strtoll) long long old_strtoll(const char*, char**, int);
BIND_OLD(strtoul) unsigned long old_strtoul(const char*, char**, int);
BIND_OLD(strtoull) unsigned long long old_strtoull(const char*, char**, int);
/* C23: with base 0 or 2, "0b"/"0B" followed by a binary digit is a prefix */
static const char* skip_binary_prefix(const char* s, int* base) {
    const char* p = s;
    while (isspace((unsigned char)*p)) p++;
    const char* q = p;
    if (*q == '+' || *q == '-') q++;
    if ((*base == 0 || *base == 2) && q[0] == '0' && (q[1] == 'b' || q[1] == 'B') && (q[2] == '0' || q[2] == '1')) {
        *base = 2;
        return NULL;   /* caller parses the sign + digits itself */
    }
    return s;
}
#define DEFINE_ISOC23(name, type, classic)                                                      \
    COMPAT_API type name(const char* s, char** end, int base) {                                 \
        if (!skip_binary_prefix(s, &base)) {                                                    \
            const char* p = s;                                                                  \
            int neg = 0;                                                                        \
            while (isspace((unsigned char)*p)) p++;                                             \
            if (*p == '+' || *p == '-') neg = *p++ == '-';                                     \
            type v = (type)classic(p + 2, end, 2);                                              \
            return neg ? (type)(0 - v) : v;                                                     \
        }                                                                                       \
        return classic(s, end, base);                                                           \
    }
DEFINE_ISOC23(__isoc23_strtol, long, old_strtol)
DEFINE_ISOC23(__isoc23_strtoll, long long, old_strtoll)
DEFINE_ISOC23(__isoc23_strtoul, unsigned long, old_strtoul)
DEFINE_ISOC23(__isoc23_strtoull, unsigned long long, old_strtoull)

/* ---- arc4random (glibc 2.36+): the same random bytes from getrandom (glibc 2.25) ---- */
COMPAT_API void arc4random_buf(void* buf, size_t n) {
    unsigned char* p = (unsigned char*)buf;
    while (n) {
        const ssize_t got = getrandom(p, n, 0);
        if (got > 0) { p += got; n -= (size_t)got; }
        else if (got < 0 && errno != EINTR) __builtin_trap();   /* no kernel randomness: nothing safe to return */
    }
}
COMPAT_API uint32_t arc4random(void) {
    uint32_t v;
    arc4random_buf(&v, sizeof v);
    return v;
}
COMPAT_API uint32_t arc4random_uniform(uint32_t bound) {
    if (bound < 2) return 0;
    const uint32_t min = -bound % bound;   /* reject the low values that would bias the modulo */
    uint32_t r;
    do r = arc4random(); while (r < min);
    return r % bound;
}

#ifndef CAELUM_COMPAT_WEAK   /* the native-build additions: not in the arm64 programs' weak copy */
/* ---- __isoc23_*scanf (glibc 2.38) ---- */
struct _IO_FILE;
BIND_OLD(vsscanf) int old_vsscanf(const char*, const char*, va_list);
BIND_OLD(vfscanf) int old_vfscanf(struct _IO_FILE*, const char*, va_list);
BIND_OLD(vscanf) int old_vscanf(const char*, va_list);
COMPAT_API int __isoc23_vsscanf(const char* s, const char* f, va_list a) { return old_vsscanf(s, f, a); }
COMPAT_API int __isoc23_vfscanf(struct _IO_FILE* s, const char* f, va_list a) { return old_vfscanf(s, f, a); }
COMPAT_API int __isoc23_vscanf(const char* f, va_list a) { return old_vscanf(f, a); }
COMPAT_API int __isoc23_sscanf(const char* s, const char* f, ...)
{ va_list a; va_start(a, f); const int r = old_vsscanf(s, f, a); va_end(a); return r; }
COMPAT_API int __isoc23_fscanf(struct _IO_FILE* s, const char* f, ...)
{ va_list a; va_start(a, f); const int r = old_vfscanf(s, f, a); va_end(a); return r; }
COMPAT_API int __isoc23_scanf(const char* f, ...)
{ va_list a; va_start(a, f); const int r = old_vscanf(f, a); va_end(a); return r; }

/* ---- math functions glibc re-versioned (2.38: fmod, fmodf; 2.43: the float ones; 2.44: cosh, sinh) ---- */
/* (these reference libm: every program this file is linked into links it - g++ always does, the C helpers pass -lm) */
#define MATH1(T, name) BIND_OLD(name) T old_##name(T); COMPAT_API T name(T x) { return old_##name(x); }
#define MATH2(T, name) BIND_OLD(name) T old_##name(T, T); COMPAT_API T name(T x, T y) { return old_##name(x, y); }
MATH2(double, fmod)
MATH2(float, fmodf)
MATH2(float, atan2f)
MATH1(float, acosf)
MATH1(float, acoshf)
MATH1(float, asinf)
MATH1(float, atanhf)
MATH1(float, coshf)
MATH1(float, sinhf)
MATH1(float, sqrtf)
MATH1(float, log10f)
MATH1(double, cosh)
MATH1(double, sinh)

/* ---- __isoc23_wcstol (glibc 2.38): the classic wcstol (the C23 "0b" prefix is not handled: nothing here parses
 * binary numbers from wide strings) ---- */
BIND_OLD(wcstol) long old_wcstol(const wchar_t*, wchar_t**, int);
COMPAT_API long __isoc23_wcstol(const wchar_t* s, wchar_t** end, int base) { return old_wcstol(s, end, base); }

/* ---- strlcpy / strlcat / wcslcpy / wcslcat (glibc 2.38; the BSD functions: copy at most size-1, always terminate,
 * return the length they tried to create) ---- */
#define DEFINE_LCPY(name, T)                                                                    \
    COMPAT_API size_t name(T* dst, const T* src, size_t size) {                                 \
        size_t n = 0;                                                                           \
        while (src[n]) n++;                                                                     \
        if (size) { const size_t c = n < size - 1 ? n : size - 1;                               \
                    for (size_t i = 0; i < c; i++) dst[i] = src[i];                             \
                    dst[c] = 0; }                                                               \
        return n;                                                                               \
    }
#define DEFINE_LCAT(name, T)                                                                    \
    COMPAT_API size_t name(T* dst, const T* src, size_t size) {                                 \
        size_t d = 0, n = 0;                                                                    \
        while (d < size && dst[d]) d++;                                                         \
        while (src[n]) n++;                                                                     \
        if (d == size) return size + n;                                                         \
        const size_t room = size - d - 1, c = n < room ? n : room;                              \
        for (size_t i = 0; i < c; i++) dst[d + i] = src[i];                                     \
        dst[d + c] = 0;                                                                         \
        return d + n;                                                                           \
    }
DEFINE_LCPY(strlcpy, char)
DEFINE_LCAT(strlcat, char)
DEFINE_LCPY(wcslcpy, wchar_t)
DEFINE_LCAT(wcslcat, wchar_t)

/* ---- pidfd_spawnp / pidfd_getpid (glibc 2.39) ---- */
COMPAT_API int pidfd_spawnp(int* pidfd, const char* file, const void* fa, const void* at, char* const argv[],
                            char* const envp[])
{ (void)pidfd; (void)file; (void)fa; (void)at; (void)argv; (void)envp; return ENOSYS; }
COMPAT_API pid_t pidfd_getpid(int fd) { (void)fd; errno = ENOSYS; return -1; }
#endif
#endif
