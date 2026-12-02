/* pso_disc_identify.h - which disc image is this, and can the builder use it? (builder plan priority 3, step 1)
 *
 * Reads the image through the libnod bridge (PsoDiscApi, pso_gfx.dll: ISO / GCM, RVZ, WIA, CISO, GCZ, WBFS ...):
 * the disc header (game id, revision, title, GameCube magic), the file system table, and the game's executable
 * PsoV3.dol, which is identified by size + FNV-1a 64 against the three known releases (pso_build.c). Only the PAL
 * GPSP8P, USA GPSE8P and Japan GPSJ8P discs of Phantasy Star Online Episode III, revision 0, with their original
 * PsoV3.dol are accepted; anything else gets a reason the player can act on.
 */
#ifndef PSO_DISC_IDENTIFY_H
#define PSO_DISC_IDENTIFY_H

#include <stddef.h>
#include "launcher_boot.h"

enum {
    PSO_DISC_OK = 0,
    PSO_DISC_CANNOT_OPEN,       /* the file is missing or not a disc image libnod can read */
    PSO_DISC_NOT_GAMECUBE,      /* libnod opened it, but no GameCube disc magic in the header (a Wii disc; libnod
                                   itself refuses images with neither magic - those are CANNOT_OPEN) */
    PSO_DISC_OTHER_GAME,        /* a GameCube disc, but not PSO Episode III (game id not GPS?8P) */
    PSO_DISC_REVISION,          /* PSO Episode III, but a disc revision other than 0 */
    PSO_DISC_NO_DOL,            /* the file system has no PsoV3.dol (damaged or modified image) */
    PSO_DISC_UNKNOWN_DOL,       /* PsoV3.dol is not one of the three known releases (modified or patched) */
    PSO_DISC_ID_MISMATCH        /* PsoV3.dol is a known release, but of another region than the disc header says */
};

typedef struct {
    int reason;                 /* PSO_DISC_* */
    int build;                  /* PSO_BUILD_PAL / _NTSC / _JPN when reason == OK (the DOL's build); else NONE */
    int header_build;           /* the build the disc header's game id names (PSO_BUILD_NONE when unknown) */
    char id[7];                 /* game id from the header, e.g. "GPSP8P" ("" when unreadable) */
    unsigned revision;          /* header byte 7 */
    int wii;                    /* header 0x18 has the Wii disc magic */
    char title[64];             /* the header's game name (0x20), trimmed */
    unsigned dol_size;          /* bytes of PsoV3.dol (0 when not found) */
    unsigned long long dol_hash;/* FNV-1a 64 of PsoV3.dol */
} PsoDiscInfo;

/* Identify `image`. If dol_out is not NULL and the result is OK (or UNKNOWN_DOL / ID_MISMATCH), *dol_out gets a
 * malloc'd copy of PsoV3.dol and *dol_size its size (the caller frees). Returns info->reason. */
int pso_disc_identify(const PsoDiscApi* api, const char* image, PsoDiscInfo* info, unsigned char** dol_out,
                      size_t* dol_size);

/* One plain-language sentence (or two) for the player: which disc it is, or why it cannot be used. */
const char* pso_disc_describe(const PsoDiscInfo* info, char* buf, size_t n);

/* Bind the libnod bridge exports of a pso_gfx.dll (Windows; returns 0 elsewhere). 1 = ok. The DLL stays loaded. */
int pso_disc_api_load(const char* dll_path, PsoDiscApi* api);

#endif
