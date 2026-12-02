#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>
#include <unordered_map>
#include <algorithm>

namespace aurora::gx {
struct PsoTextureAlias { uint32_t scene, address, resource, offset=0; };
inline void pso_texture_alias_add(std::vector<uint32_t>& out, uint32_t value) {
  if (value && std::find(out.begin(), out.end(), value) == out.end()) out.push_back(value);
}
// Read the live Ninja image table, not allocation addresses or mutable texels.
// 80388A10/80389150: 0x28-byte records, +0 global resource, +4 format,
// +10/+14 dimensions, +18 buffer size, +20 image pointer, +24 users.
class PsoTextureResources {
  std::unordered_map<uint32_t, std::vector<uint32_t>> byImage;
public:
  static uint32_t word(const uint8_t* ram, size_t size, size_t off) noexcept {
    if (!ram || off > size || size-off < 4) return 0;
    return uint32_t(ram[off])<<24 | uint32_t(ram[off+1])<<16 |
           uint32_t(ram[off+2])<<8 | ram[off+3];
  }
  void rebuild(const uint8_t* ram, size_t size, const PsoTextureAlias* aliases, size_t count) {
    byImage.clear();
    if (!ram || size < 0x57ED64) return;
    uint32_t scene=word(ram,size,0x496520);
    // Same canonical title/menu scene as the overlay (pso_overlay.cpp rule_scene); 23: the Japanese disc's File Select
    // in play_1130_073905.q1 (2026-11-30); 22: the title after a failed online connection (2026-12-02)
    if (scene==2 || scene==7 || scene==9 || scene==25 || scene==23 || scene==22) scene=10;
    const uint32_t n=word(ram,size,0x57ED5C), pool=word(ram,size,0x57ED60);
    const size_t at=pool&0x1FFFFFFF;
    if ((pool&0xE0000000)!=0x80000000 || n>8192 || at>size || n>(size-at)/40) return;
    std::unordered_map<uint32_t,std::vector<const PsoTextureAlias*>> ids;
    for (size_t i=0;i<count;++i) {
      const auto& a=aliases[i];
      if (a.scene==scene || ((scene==14 || scene==15) && (a.scene==14 || a.scene==15)))
        ids[a.resource].push_back(&a);
    }
    for (uint32_t i=0;i<n;++i) {
      const size_t entry=at+i*40;
      const uint32_t id=word(ram,size,entry), image=word(ram,size,entry+32);
      const uint32_t bytes=word(ram,size,entry+24), users=word(ram,size,entry+36);
      const size_t phys=image&0x1FFFFFFF;
      const auto found=ids.find(id);
      if (!users || id==~0u || !bytes || (image&31) ||
          ((image&0xE0000000)!=0x80000000 && (image&0xE0000000)!=0xC0000000) || phys>size || bytes>size-phys) continue;
      auto& dest=byImage[uint32_t(phys)|0x80000000u];
      if (found!=ids.end()) for (const auto* a:found->second) {
        // Some old picks refer to an aligned view inside a native image,
        // rather than the allocation's first byte. Preserve that byte offset.
        if (a->offset<bytes && !(a->offset&31))
          pso_texture_alias_add(byImage[uint32_t(phys+a->offset)|0x80000000u],a->address);
      }
      // New Inspect picks use this stable resource token rather than an arena
      // address. Native global IDs are 26 bits in the game texture-table ABI.
      if (id<=0x03FFFFFFu) pso_texture_alias_add(dest,0xE0000000u|id);
    }
  }
  const std::vector<uint32_t>& aliases(uint32_t image) const {
    static const std::vector<uint32_t> empty;
    const auto it=byImage.find((image&0x1FFFFFFF)|0x80000000u);
    return it==byImage.end()?empty:it->second;
  }
};
// PSO3_Text_BuildCharWidthTable (800A283C) writes glyphs through these
// two native font-page pointers. Pixel fingerprints cannot identify a cache
// whose contents change whenever another string is drawn.
inline uint32_t pso_font_texture_identity(const uint8_t* ram, size_t size,
                                         uint32_t address, unsigned w,
                                         unsigned h, unsigned format) noexcept {
  constexpr size_t pages = 0x004A07E0;
  constexpr uint32_t canonical[] = {0x807BE300, 0x807C6320};
  if (!ram || size < pages + 8 || w != 256 || h != 256 || format != 8) return address;
  for (unsigned i = 0; i < 2; ++i) {
    const auto* p = ram + pages + i * 4;
    const uint32_t page = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 |
                          uint32_t(p[2]) << 8 | uint32_t(p[3]);
    const size_t physical = page & 0x1FFFFFFFu;
    if ((page & 0xC0000000u) != 0x80000000u || (page & 31) ||
        physical > size || size - physical < 32768) continue;
    if (address == page) return canonical[i];
  }
  return address;
}
}
