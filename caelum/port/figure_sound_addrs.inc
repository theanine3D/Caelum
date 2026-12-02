/* figure_sound_addrs.inc - game functions hooked for caelum_card_sound.txt (runtime/figure_skin.h, figure_sound_call).
 * tools/gen_fast_dispatch.py reads these literals (port/*.inc), so the dispatcher asks the host hook. */
    0x80130608u,   /* PSO3_SE_Play(sound id, position, r5, flags): the creature classes' OnActionFlags / MotionTick sounds */
