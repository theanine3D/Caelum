#ifndef PSO_STORY_DEBUG_H
#define PSO_STORY_DEBUG_H

/* Display selections are zero-based. The hidden Hunters finale reuses the
 * chapter22 city with the retail second-story flags, not a snr_hero_23 folder. */
static inline unsigned pso_story_chapter_count(unsigned side) {
    return side == 0 ? 23u : side == 1 ? 22u : 0u;
}
static inline int pso_story_true_final(unsigned side, unsigned selection) {
    return side == 0 && selection == 22;
}
static inline unsigned pso_story_retail_chapter(unsigned side, unsigned selection) {
    return pso_story_true_final(side, selection) ? 21u : selection;
}
#endif
