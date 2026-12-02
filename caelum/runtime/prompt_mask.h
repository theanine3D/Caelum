/* Presentation policy for the two automatically accepted online prompts.
 * All supported source discs execute this same PAL session ABI. No host latch:
 * restored states, cancellation and returning to the title cannot leave it black. */
#ifndef PSO_PROMPT_MASK_H
#define PSO_PROMPT_MASK_H
#include <stddef.h>
#include <stdint.h>

static inline uint32_t pso_prompt_word(const unsigned char* ram, size_t size, uint32_t address) {
    if (!ram || address < 0x80000000u || (uint64_t)(address-0x80000000u)+4>size) return 0;
    const unsigned char* p=ram+(address-0x80000000u);
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}
static inline int pso_prompt_mode(uint32_t mode) { return mode==20 || mode==6; }

static inline int pso_prompt_frame_black(const void* memory, size_t size, int auto_prompts) {
    const unsigned char* ram=memory;
    if (!auto_prompts || !ram || size<0x57CF38u) return 0;
    uint32_t scene=pso_prompt_word(ram,size,0x80496520u);
    if (scene!=10 && scene!=22) return 0;
    if (pso_prompt_mode(pso_prompt_word(ram,size,0x8057A740u))) return 1;
    /* OnAccept changes the requested mode BEFORE this object's last frame is
     * presented. Include that live object and the two-tick delete/create gap. */
    uint32_t object=pso_prompt_word(ram,size,0x8057CF34u);
    if (object>=0x80000000u && (uint64_t)object+0x1Cu<=UINT32_MAX) {
        uint32_t vtable=pso_prompt_word(ram,size,object+0x18u);
        if (vtable==0x804697A8u || vtable==0x804866F8u) return 1;
    }
    uint32_t transition=pso_prompt_word(ram,size,0x8057CF30u);
    return (transition==1 || transition==2) &&
           pso_prompt_mode(pso_prompt_word(ram,size,0x8057A744u));
}
#endif
