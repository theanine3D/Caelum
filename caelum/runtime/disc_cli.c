/* disc_cli.c - --identify <image> / --extract-dol <image> <out.dol> (builder steps 1 and 2c), moved out of main.c so
 * the launcher exe, which has no game code, offers them too (the builder's first stage runs them).
 * Paths are taken as UTF-8 from the wide command line and environment: main()'s argv and getenv() are in the ANSI code
 * page, which cannot hold every folder name (a non-ASCII install folder broke the builder's first stage, 2026-11-23). */
#include "disc_cli.h"
#include "pso_disc_identify.h"
#include "pso_build.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif

#ifdef _WIN32
static void to_utf8(const wchar_t* w, char* out, int cap) {
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL)) out[0] = 0;
}

/* the libnod bridge: PSO_DISC_DLL, else the pso_gfx.dll next to this exe (UTF-8) */
static void bridge_path(char* dll, int cap) {
    wchar_t w[2048];
    const DWORD n = GetEnvironmentVariableW(L"PSO_DISC_DLL", w, 2048);
    if (n && n < 2048) { to_utf8(w, dll, cap); return; }
    if (GetModuleFileNameW(NULL, w, 2048)) {
        wchar_t* slash = wcsrchr(w, L'\\');
        if (slash) { wcscpy(slash + 1, L"pso_gfx.dll"); to_utf8(w, dll, cap); return; }
    }
    snprintf(dll, (size_t)cap, "pso_gfx.dll");
}
#else
/* the libnod bridge: PSO_DISC_DLL, else the pso_gfx.so next to this executable (Linux paths are already UTF-8) */
static void bridge_path(char* dll, int cap) {
    const char* env = getenv("PSO_DISC_DLL");
    char self[2048];
    if (env && env[0]) { snprintf(dll, (size_t)cap, "%s", env); return; }
    const ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n > 0) {
        self[n] = 0;
        char* slash = strrchr(self, '/');
        if (slash) { slash[1] = 0; snprintf(dll, (size_t)cap, "%spso_gfx.so", self); return; }
    }
    snprintf(dll, (size_t)cap, "./pso_gfx.so");
}
#endif

int disc_cli(int argc, char** argv) {
    const int extract = argc == 4 && strcmp(argv[1], "--extract-dol") == 0;
    const int identify = argc == 3 && strcmp(argv[1], "--identify") == 0;
    char image[2048], out[2048], dll[2048], text[512];
    PsoDiscApi api;
    PsoDiscInfo info;
    if (!extract && !identify) return -1;
#ifndef _WIN32
    snprintf(image, sizeof image, "%s", argv[2]);
    if (extract) snprintf(out, sizeof out, "%s", argv[3]);
#else
    {   /* the arguments again, from the wide command line */
        int wc = 0;
        wchar_t** wv = CommandLineToArgvW(GetCommandLineW(), &wc);
        if (wv && wc == argc) {
            to_utf8(wv[2], image, sizeof image);
            if (extract) to_utf8(wv[3], out, sizeof out);
        } else {
            snprintf(image, sizeof image, "%s", argv[2]);
            if (extract) snprintf(out, sizeof out, "%s", argv[3]);
        }
        if (wv) LocalFree(wv);
    }
#endif
    bridge_path(dll, sizeof dll);
    if (!pso_disc_api_load(dll, &api)) {
        fprintf(stderr, "%s: cannot load the libnod bridge %s\n", extract ? "extract-dol" : "identify", dll);
        return 100;
    }
    if (extract) {
        /* --extract-dol <image> <out.dol>: the same check, then PsoV3.dol of a supported disc written to out.dol (the
         * builder pipeline, tools/caelum_builder.py). Exit code as --identify; 101 when out.dol cannot be written. */
        unsigned char* dol = NULL;
        size_t dol_size = 0;
        pso_disc_identify(&api, image, &info, &dol, &dol_size);
        printf("extract-dol: %s\n", pso_disc_describe(&info, text, sizeof text));
        if (info.reason == PSO_DISC_OK && dol) {
#ifdef _WIN32
            wchar_t wout[2048];
            FILE* f = MultiByteToWideChar(CP_UTF8, 0, out, -1, wout, 2048) ? _wfopen(wout, L"wb") : NULL;
#else
            FILE* f = fopen(out, "wb");
#endif
            const int ok = f && fwrite(dol, 1, dol_size, f) == dol_size;
            if (f) fclose(f);
            free(dol);
            if (!ok) { fprintf(stderr, "extract-dol: cannot write %s\n", out); return 101; }
            printf("extract-dol: wrote %s (%u bytes, build %s)\n", out, (unsigned)dol_size, pso_build_name(info.build));
        } else free(dol);
        return info.reason;
    }
    /* --identify <image>: which disc is this, and can it be used (builder plan priority 3, step 1)? Prints the result
     * and exits with the PSO_DISC_* reason (0 = a supported disc). */
    pso_disc_identify(&api, image, &info, NULL, NULL);
    printf("identify: %s\n", pso_disc_describe(&info, text, sizeof text));
    printf("identify: reason=%d id=%s revision=%u title=\"%s\" header_build=%s dol_size=%u dol_hash=%016llX build=%s\n",
           info.reason, info.id, info.revision, info.title, pso_build_name(info.header_build), info.dol_size,
           info.dol_hash, pso_build_name(info.build));
    return info.reason;
}
