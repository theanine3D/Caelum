#include "pso_source_profile.h"
#include "pso_build.h"
#include <stddef.h>

static const PsoSourceProfile profiles[] = {
    {PSO_BUILD_PAL,  "GPSP8P", 0x1Fu, 1, 1},
    {PSO_BUILD_NTSC, "GPSE8P", 0x03u, 1, 1},
    {PSO_BUILD_JPN,  "GPSJ8P", 0x01u, 0, 0}
};

const PsoSourceProfile* pso_source_profile_for_region(int region) {
    for (size_t i=0; i<sizeof profiles/sizeof profiles[0]; i++)
        if (profiles[i].region==region) return &profiles[i];
    return NULL;
}

int pso_source_language_allowed(const PsoSourceProfile* profile, int language) {
    return profile && language>=0 && language<5 && (profile->language_mask & (1u<<language))!=0;
}

int pso_source_language_resolve(const PsoSourceProfile* profile, int language) {
    if (!profile) return 1;
    return pso_source_language_allowed(profile,language) ? language : profile->default_language;
}
