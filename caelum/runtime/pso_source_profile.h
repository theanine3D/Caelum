#ifndef PSO_SOURCE_PROFILE_H
#define PSO_SOURCE_PROFILE_H

/* Source-disc capabilities, independent of the single PAL execution ABI. */
typedef struct PsoSourceProfile {
    int region;
    const char* disc_id;
    unsigned language_mask;  /* canonical IDs: JP=0 EN=1 DE=2 FR=3 ES=4 */
    int default_language;
    int language_menu;
} PsoSourceProfile;

const PsoSourceProfile* pso_source_profile_for_region(int region);
int pso_source_language_allowed(const PsoSourceProfile* profile, int language);
int pso_source_language_resolve(const PsoSourceProfile* profile, int language);

#endif
