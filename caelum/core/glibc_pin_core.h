/* glibc_pin_core.h - force-included into caelum_core and caelum_launcher on Linux (caelum/CMakeLists.txt).
 *
 * glibc 2.38 headers redirect strtol, sscanf and their relatives to new __isoc23_* functions (versioned
 * GLIBC_2.38: they also accept C23's 0b binary prefix) whenever _GNU_SOURCE is defined. The WSL release builds compiled
 * against Ubuntu 22.04's glibc 2.35 headers and so called the original functions. Built on a newer distribution
 * (2026-12-15: native Linux, glibc 2.42) libcaelum_core.a referenced __isoc23_strtol@GLIBC_2.38 and the player's game
 * link failed the builder's glibc 2.35 baseline check (tools/caelum_compile.py). Binding each __isoc23_* name to the
 * original function's first version restores exactly the old behaviour and baseline. No effect with older headers.
 * Not shipped to the builder: the game's own chunks use runtime/glibc_pin.h. */
#include <features.h>
#if defined(__linux__) && defined(__GLIBC__) && defined(__GLIBC_PREREQ)
#if __GLIBC_PREREQ(2, 38)
#if defined(__x86_64__)
#define CAELUM_PIN_ISOC23(f) __asm__(".symver __isoc23_" #f "," #f "@GLIBC_2.2.5");
#elif defined(__aarch64__)
#define CAELUM_PIN_ISOC23(f) __asm__(".symver __isoc23_" #f "," #f "@GLIBC_2.17");
#endif
#ifdef CAELUM_PIN_ISOC23
CAELUM_PIN_ISOC23(strtol) CAELUM_PIN_ISOC23(strtoll) CAELUM_PIN_ISOC23(strtoul) CAELUM_PIN_ISOC23(strtoull)
CAELUM_PIN_ISOC23(strtoimax) CAELUM_PIN_ISOC23(strtoumax)
CAELUM_PIN_ISOC23(sscanf) CAELUM_PIN_ISOC23(scanf) CAELUM_PIN_ISOC23(fscanf)
CAELUM_PIN_ISOC23(vsscanf) CAELUM_PIN_ISOC23(vscanf) CAELUM_PIN_ISOC23(vfscanf)
CAELUM_PIN_ISOC23(wcstol) CAELUM_PIN_ISOC23(wcstoll) CAELUM_PIN_ISOC23(wcstoul) CAELUM_PIN_ISOC23(wcstoull)
#undef CAELUM_PIN_ISOC23
#endif
#endif
#endif
