/* Narrow compatibility repair for states saved with the PC TLUT-address bug.
 * Native palette names/slots: 801511D8 and 8008D798. GVPL: 80389688.
 * Recover only empty, recognized UI palettes with impossible cached sources;
 * valid expanded sources and custom/unknown palettes remain untouched. */
#ifndef CAELUM_UI_PALETTE_COMPAT_H
#define CAELUM_UI_PALETTE_COMPAT_H
#include "core/asset_memory.h"
#include <string.h>
typedef unsigned (*PsoPaletteRead)(const char*, void*, unsigned);
typedef int (*PsoPaletteWrite)(unsigned, const void*, unsigned);

static unsigned pso_ui_palette_recover(CPUState* c, PsoPaletteRead read_file, PsoPaletteWrite write_empty) {
    if (!asset_memory_available(c)) return 0;
    static const unsigned slots[] = {64,65,66,1,67,68,69,2,3};
    u32 names[] = {0x803F2860u,0x803F2874u,0x803F2888u,0x803F289Cu,0x803F28B0u,
                   0x803EAB5Cu,0x803EACC0u,0x803EABE8u,0x803EACDCu};
    switch (mem_read32(c, 0x8057C51Cu)) {
    case 0: names[6]=0x803EAB70u; names[7]=0x803EAB8Cu; names[8]=0x803EAB9Cu; break;
    case 2: names[6]=0x803EABCCu; names[8]=0x803EABF8u; break;
    case 3: names[6]=0x803EAC28u; names[8]=0x803EAC44u; break;
    case 4: names[6]=0x803EAC74u; names[8]=0x803EAC90u; break;
    }
    const u32 used = asset_memory_copy_size(c->ram, c->ram_size);
    unsigned restored = 0;
    for (unsigned i=0; i<sizeof(slots)/sizeof(slots[0]); ++i) {
        const u32 record = 0x8053CCF0u + slots[i]*16;
        const u32 source_word = mem_read32(c, record+8);
        const u32 source = (source_word & 0x00FFFFFFu) << 5;
        /* Garbage upper bits, beyond live RAM; the original 26-bit source
         * still points into live RAM. Never fold a legitimate PC address. */
        if ((source_word >> 24) != 0x64 || source < used || !(source & 0x1C000000u) ||
            (source & 0x03FFFFFFu) >= used) continue;
        const u32 region = mem_read32(c, record);
        const unsigned dest = (region & 0x3FFu)*512;
        const unsigned capacity = ((region >> 10) & 0x7FFu)*32;
        const unsigned count = mem_read16(c, record+12);
        const unsigned format = (mem_read32(c, record+4) >> 10) & 3;
        if ((region >> 24) != 0x65 || !count || count > 256 || count*2 > capacity || format > 2) continue;
        char name[96]; unsigned j;
        for (j=0; j<sizeof(name)-1; ++j) { name[j]=(char)mem_read8(c,names[i]+j); if (!name[j]) break; }
        if (!j || j == sizeof(name)-1) continue;
        unsigned char file[16+512];
        const unsigned bytes = read_file(name,file,sizeof(file));
        if (bytes < 16 || memcmp(file,"GVPL",4) || read_be16(file+8) != format ||
            read_be16(file+14) != count) continue;
        const u32 chunk = (u32)file[4] | (u32)file[5]<<8 | (u32)file[6]<<16 | (u32)file[7]<<24;
        if (chunk < 8+count*2 || chunk > bytes-8 || bytes < 16+count*2) continue;
        restored += write_empty(dest,file+16,count*2) != 0;
    }
    return restored;
}
#endif
