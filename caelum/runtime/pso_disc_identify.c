/* pso_disc_identify.c - disc image identification (see pso_disc_identify.h). */
#include "pso_disc_identify.h"
#include "pso_build.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#define GC_MAGIC 0xC2339F3Du     /* header 0x1C: every GameCube disc */
#define WII_MAGIC 0x5D1C9EA3u    /* header 0x18: a Wii disc (libnod opens those too) */

static unsigned be32(const unsigned char* p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

static int name_is(const char* a, const char* b) {      /* ASCII case-insensitive */
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return *a == *b;
}

/* PsoV3.dol from the file system table (header 0x424 offset / 0x428 size), any directory. 1 = found and read. */
static int read_dol(const PsoDiscApi* api, void* disc, unsigned long long image_size, unsigned char** out,
                    unsigned* out_size) {
    unsigned char h[8];
    unsigned char* fst = NULL;
    unsigned fo, fs, n, i, doff = 0, dlen = 0;
    int ok = 0;
    if (!api->read(disc, 0x424, h, 8)) return 0;
    fo = be32(h);
    fs = be32(h + 4);
    if (fs < 12 || fs > 0x1000000u || (unsigned long long)fo + fs > image_size) return 0;
    fst = (unsigned char*)malloc(fs);
    if (!fst || !api->read(disc, fo, fst, fs)) goto done;
    n = be32(fst + 8);
    if (!n || fst[0] != 1 || (unsigned long long)n * 12 >= fs) goto done;
    {
        const char* names = (const char*)fst + n * 12;
        const unsigned names_len = fs - n * 12;
        for (i = 1; i < n; i++) {
            const unsigned char* e = fst + i * 12;
            const unsigned no = be32(e) & 0xFFFFFFu;
            if (e[0] == 0 && no < names_len && memchr(names + no, 0, names_len - no) && name_is(names + no, "PsoV3.dol")) {
                doff = be32(e + 4);
                dlen = be32(e + 8);
                break;
            }
        }
    }
    if (!doff || dlen < 0x100 || dlen > 0x2000000u || (unsigned long long)doff + dlen > image_size) goto done;
    *out = (unsigned char*)malloc(dlen);
    if (!*out) goto done;
    if (!api->read(disc, doff, *out, dlen)) { free(*out); *out = NULL; goto done; }
    *out_size = dlen;
    ok = 1;
done:
    free(fst);
    return ok;
}

int pso_disc_identify(const PsoDiscApi* api, const char* image, PsoDiscInfo* info, unsigned char** dol_out,
                      size_t* dol_size) {
    unsigned char hdr[0x60];
    unsigned char* dol = NULL;
    unsigned dlen = 0;
    void* disc;
    unsigned long long image_size;
    memset(info, 0, sizeof *info);
    info->build = info->header_build = PSO_BUILD_NONE;
    if (dol_out) *dol_out = NULL;
    if (dol_size) *dol_size = 0;
    info->reason = PSO_DISC_CANNOT_OPEN;
    if (!api || !api->open || !api->read || !api->size || !api->close || !image || !image[0]) return info->reason;
    disc = api->open(image);
    if (!disc) return info->reason;
    image_size = api->size(disc);
    if (image_size < 0x440 || !api->read(disc, 0, hdr, sizeof hdr)) goto out;
    memcpy(info->id, hdr, 6);
    for (int k = 0; k < 6; k++) if (!isprint((unsigned char)info->id[k])) info->id[k] = '?';
    info->revision = hdr[7];
    {
        size_t t = 0;
        for (; t < sizeof info->title - 1 && hdr[0x20 + t] && 0x20 + t < sizeof hdr; t++)
            info->title[t] = isprint((unsigned char)hdr[0x20 + t]) ? (char)hdr[0x20 + t] : '?';
        while (t && info->title[t - 1] == ' ') t--;
        info->title[t] = 0;
    }
    info->wii = be32(hdr + 0x18) == WII_MAGIC;
    if (be32(hdr + 0x1C) != GC_MAGIC) { info->reason = PSO_DISC_NOT_GAMECUBE; goto out; }
    info->header_build = pso_build_from_disc_id(info->id);
    if (info->header_build == PSO_BUILD_NONE) { info->reason = PSO_DISC_OTHER_GAME; goto out; }
    if (info->revision != 0) { info->reason = PSO_DISC_REVISION; goto out; }
    if (!read_dol(api, disc, image_size, &dol, &dlen)) { info->reason = PSO_DISC_NO_DOL; goto out; }
    info->dol_size = dlen;
    info->dol_hash = pso_build_dol_hash(dol, dlen);
    {
        const int b = pso_build_from_dol(dol, dlen);
        if (b == PSO_BUILD_NONE) info->reason = PSO_DISC_UNKNOWN_DOL;
        else if (b != info->header_build) info->reason = PSO_DISC_ID_MISMATCH;
        else { info->reason = PSO_DISC_OK; info->build = b; }
    }
    if (dol_out) { *dol_out = dol; if (dol_size) *dol_size = dlen; dol = NULL; }
out:
    free(dol);
    api->close(disc);
    return info->reason;
}

const char* pso_disc_describe(const PsoDiscInfo* info, char* buf, size_t n) {
    switch (info->reason) {
    case PSO_DISC_OK:
        snprintf(buf, n, "Phantasy Star Online Episode III, %s release (%s, revision %u) - supported.",
                 pso_build_name(info->build), info->id, info->revision);
        break;
    case PSO_DISC_CANNOT_OPEN:
        snprintf(buf, n, "The file could not be opened as a disc image (missing, unreadable, or not a format libnod "
                 "reads: ISO / GCM, RVZ, WIA, CISO, GCZ, WBFS, NFS, TGC).");
        break;
    case PSO_DISC_NOT_GAMECUBE:
        snprintf(buf, n, "%s", info->wii ? "This is a Wii disc image, not a GameCube disc."
                                          : "This is not a GameCube disc image (no GameCube disc header).");
        break;
    case PSO_DISC_OTHER_GAME:
        snprintf(buf, n, "This is a GameCube disc, but not Phantasy Star Online Episode III (game id %s, \"%s\"). "
                 "Expected GPSP8P (Europe), GPSE8P (USA) or GPSJ8P (Japan).", info->id, info->title);
        break;
    case PSO_DISC_REVISION:
        snprintf(buf, n, "This is Phantasy Star Online Episode III (%s), but disc revision %u; only revision 0 is "
                 "supported.", info->id, info->revision);
        break;
    case PSO_DISC_NO_DOL:
        snprintf(buf, n, "This is Phantasy Star Online Episode III (%s), but the game executable PsoV3.dol is missing "
                 "from its file system - the image is damaged or modified.", info->id);
        break;
    case PSO_DISC_UNKNOWN_DOL:
        snprintf(buf, n, "This is Phantasy Star Online Episode III (%s), but its game executable PsoV3.dol (%u bytes, "
                 "hash %016llX) is not one of the original releases - the image is modified or patched.",
                 info->id, info->dol_size, info->dol_hash);
        break;
    case PSO_DISC_ID_MISMATCH:
        snprintf(buf, n, "The disc header says %s (%s), but its game executable PsoV3.dol belongs to another region's "
                 "release - the image is modified.", info->id, pso_build_name(info->header_build));
        break;
    default:
        snprintf(buf, n, "Unknown disc check result %d.", info->reason);
    }
    return buf;
}

int pso_disc_api_load(const char* dll_path, PsoDiscApi* api) {
#ifdef _WIN32
    wchar_t wide[2048];
    HMODULE m;
    memset(api, 0, sizeof *api);
    if (!dll_path || !dll_path[0] || !MultiByteToWideChar(CP_UTF8, 0, dll_path, -1, wide, 2048)) return 0;
    /* LOAD_WITH_ALTERED_SEARCH_PATH needs backslashes: a '/' path fails to load */
    for (wchar_t* q = wide; *q; ++q) if (*q == L'/') *q = L'\\';
    m = LoadLibraryExW(wide, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) return 0;
    api->open = (void* (*)(const char*))GetProcAddress(m, "pso_disc_open");
    api->read = (int (*)(void*, unsigned long long, void*, unsigned))GetProcAddress(m, "pso_disc_read");
    api->size = (unsigned long long (*)(void*))GetProcAddress(m, "pso_disc_size");
    api->close = (void (*)(void*))GetProcAddress(m, "pso_disc_close");
    if (!api->open || !api->read || !api->size || !api->close) { FreeLibrary(m); memset(api, 0, sizeof *api); return 0; }
    return 1;
#else
    /* Linux: dlopen of pso_gfx.so (or PSO_DISC_DLL); its own dependencies resolve through its RPATH */
    void* m;
    memset(api, 0, sizeof *api);
    if (!dll_path || !dll_path[0]) return 0;
    m = dlopen(dll_path, RTLD_NOW | RTLD_LOCAL);
    if (!m) { fprintf(stderr, "libnod bridge: %s\n", dlerror()); return 0; }
    api->open = (void* (*)(const char*))dlsym(m, "pso_disc_open");
    api->read = (int (*)(void*, unsigned long long, void*, unsigned))dlsym(m, "pso_disc_read");
    api->size = (unsigned long long (*)(void*))dlsym(m, "pso_disc_size");
    api->close = (void (*)(void*))dlsym(m, "pso_disc_close");
    if (!api->open || !api->read || !api->size || !api->close) { dlclose(m); memset(api, 0, sizeof *api); return 0; }
    return 1;
#endif
}
