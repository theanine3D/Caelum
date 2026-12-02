#ifndef PSO_ENHANCE_AR_H
#define PSO_ENHANCE_AR_H
#include "../port/port.h"
#include "host_gfx.h"

/* Native PAL adaptations of the USA Action Replay codes created by FuzziqerSoftware.
 * Keep the built-in and optional policies here shared by readable callers and always-on host hooks.
 * No executable RAM patches, save flags, or USA heap addresses are used. */
static inline int enhance_ar_span(CPUState* ctx,u32 address,u32 length) {
    return address>=0x80000000u && (uint64_t)address-0x80000000u+length<=ctx->ram_size;
}
/* Always enabled: the AR payload changes every '$' to the game's tab/control introducer (0x09).
 * Apply only to the copied, bounded outgoing Info Board field, never the saved source. */
static inline void enhance_ar_info_text(CPUState* ctx,u32 text,u32 capacity) {
    if(!enhance_ar_span(ctx,text,capacity))return;
    for(u32 i=0;i<capacity;i++){
        const u32 c=g_u8(ctx,text+i);if(!c)break;
        if(c=='$')g_w8(ctx,text+i,9);
    }
}
/* USA scene word 80494160 -> PAL 80496520; r13-5BB8 is the local HUD/player seat
 * in both DOLs. -1 leaves stock offline behavior intact; 0/1 selects an online seat. */
static inline int enhance_ar_character_seat(CPUState* ctx,u32 seat) {
    if(!hostgfx_battle_character()||!enhance_ar_span(ctx,0x8057C368u,4)||g_u32(ctx,0x80496520u)!=15)return -1;
    return seat<4&&seat==g_u32(ctx,0x8057C368u);
}
/* The uncensor AR trampoline is strlen + memmove(length+1), including the terminator.
 * Validate both guest spans and preserve overlapping-copy semantics. */
static inline int enhance_ar_copy_chat(CPUState* ctx,u32 source,u32 dest) {
    u32 size=0;
    do {if(!enhance_ar_span(ctx,source,size+1))return 0;} while(g_u8(ctx,source+size++));
    if(!enhance_ar_span(ctx,dest,size))return 0;
    if(dest>source&&dest-source<size){for(u32 i=size;i>0;i--)g_w8(ctx,dest+i-1,g_u8(ctx,source+i-1));}
    else for(u32 i=0;i<size;i++)g_w8(ctx,dest+i,g_u8(ctx,source+i));
    return 1;
}
#endif
