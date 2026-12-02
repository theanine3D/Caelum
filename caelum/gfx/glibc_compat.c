/* glibc_compat.c - Linux only: lets pso_gfx.so load on glibc older than 2.38.
 *
 * Aurora's prebuilt Dawn (libwebgpu_dawn.a) was compiled against glibc 2.38+, whose headers turn strtol & co. into
 * the C23 entry points __isoc23_strtol ... (they also accept a "0b" binary prefix). Older glibc (Ubuntu 22.04: 2.35,
 * Debian 12: 2.36) does not have them, and dlopen failed with "undefined symbol: __isoc23_strtoull". These four
 * definitions forward to the classic functions; on a newer glibc the C library's own versions are found first.
 * The only difference, "0b" with base 0 or 2, is handled here so the result is the same as C23's. */
#if defined(__linux__)
#include <stdlib.h>
#include <ctype.h>

/* CAELUM_COMPAT_WEAK: the copy tools/linux_aarch64.cmake links into every arm64 program (static libstdc++ needs these
 * names); weak, so a target that compiles this file itself (pso_gfx.so) keeps its own */
#ifdef CAELUM_COMPAT_WEAK
#define COMPAT_API __attribute__((visibility("default"), weak))
#else
#define COMPAT_API __attribute__((visibility("default")))
#endif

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
    COMPAT_API type name(const char* s, char** end, int base) {     \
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
DEFINE_ISOC23(__isoc23_strtol, long, strtol)
DEFINE_ISOC23(__isoc23_strtoll, long long, strtoll)
DEFINE_ISOC23(__isoc23_strtoul, unsigned long, strtoul)
DEFINE_ISOC23(__isoc23_strtoull, unsigned long long, strtoull)

/* arm64 (pso_ep3_linux_arm64_plan.md Phase B): the Bootlin aarch64 GCC's static libstdc++ was built against glibc
 * 2.39 and calls arc4random (glibc 2.36) for std::random_device. The same random bytes from getrandom (glibc 2.25). */
#include <sys/random.h>
#include <stdint.h>
COMPAT_API uint32_t arc4random(void) {
    uint32_t v = 0;
    unsigned char* p = (unsigned char*)&v;
    size_t got = 0;
    while (got < sizeof v) {
        const ssize_t n = getrandom(p + got, sizeof v - got, 0);
        if (n > 0) got += (size_t)n;
    }
    return v;
}
#endif
