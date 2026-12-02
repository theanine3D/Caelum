/* glibc_pin.h - Linux builder compiles only (tools/caelum_compile.py force-includes it into every generated chunk).
 *
 * The release's portable GCC (Bootlin x86-64 glibc stable 2024.05) has a glibc 2.39 sysroot. glibc 2.38 gave fmod a
 * new symbol version, so the generated chunks referenced fmod@GLIBC_2.38 and CaelumGame would not start on Ubuntu
 * 22.04 / Debian 12 (glibc 2.35 / 2.36). Binding fmod to its original version keeps the game at the release baseline
 * (glibc 2.35, set by libcaelum_core.a); caelum_compile.py checks the linked exe against that baseline. The two
 * versions compute the same result (2.38 only changed the error handling wrapper). */
#if defined(__linux__) && defined(__x86_64__)
__asm__(".symver fmod,fmod@GLIBC_2.2.5");
#elif defined(__linux__) && defined(__aarch64__)   /* arm64 (Bootlin aarch64 sysroot, glibc 2.39): the original is 2.17 */
__asm__(".symver fmod,fmod@GLIBC_2.17");
#endif
