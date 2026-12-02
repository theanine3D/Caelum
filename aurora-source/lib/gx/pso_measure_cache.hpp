#pragma once
// Immutable native measurement records for one interpolation tick. No GPU ranges
// or blended values live here. Keys compare exact bytes, not probabilistic hashes.
#include "gx.hpp"
#include <cstring>
#include <vector>

namespace aurora::gx::pso_measure_cache {
using Key = std::vector<u8>;
template <class T> inline void append(Key& key, const T& value) {
  const auto* p = reinterpret_cast<const u8*>(&value);
  key.insert(key.end(), p, p + sizeof(value));
}

inline bool key_for(Key& key, const GXState& state, const void* ram, size_t ramSize,
                    GXVtxFmt fmt, const u8* data, size_t bytes, u16 count, u32 stride,
                    u32 fifoOffset, u32 dlAddr) {
  key.clear();
  // A four-vertex UI quad is cheaper to remeasure than to serialize/check/store.
  // Keep draw-local reuse for small draws. This experiment only considers large
  // scans; its first-present cost still needs to be justified per workload.
  if (!ram || fmt >= MaxVtxFmt || !data || count < 64 || !bytes || bytes > (1u << 20)) return false;
  // Indexed geometry/UVs may only reference the immutable RAM snapshot supplied
  // by interp_present. Native host arrays can be mutable and always fall back.
  for (auto attr : {GX_VA_POS, GX_VA_TEX0}) {
    const auto desc = state.vtxDesc[attr];
    if (desc != GX_INDEX8 && desc != GX_INDEX16) continue;
    const auto& a = state.arrays[attr];
    const auto base = reinterpret_cast<uintptr_t>(ram), p = reinterpret_cast<uintptr_t>(a.data);
    if (!a.data || p < base || p - base > ramSize || a.size > ramSize - (p - base)) return false;
  }
  struct ArrayInput { const void* data;u32 size;u8 stride;bool le; };
  struct TextureInput { u32 map,image0,image3; };
  struct Inputs {
    const void* ram;size_t ramSize;
    u32 fmt,count,stride,fifoOffset,dlAddr,currentPnMtx;
    decltype(state.vtxDesc) desc;
    VtxFmt format;
    std::array<std::array<float,12>,MaxPnMtx> matrices;
    std::array<float,16> projection;
    GXProjectionType projectionType;
    float left,top,width,height;
    bool depthCompare;GXCompare depthFunc;
    std::array<ArrayInput,2> arrays;
    u32 numTevStages;
    std::array<TextureInput,MaxTevStages> textures;
  } input;
  static_assert(std::is_trivially_copyable_v<Inputs>);
  // Explicitly initialize padding too: exact byte comparisons must be stable.
  std::memset(&input,0,sizeof(input));
  input.ram=ram;input.ramSize=ramSize;input.fmt=fmt;input.count=count;input.stride=stride;
  input.fifoOffset=fifoOffset;input.dlAddr=dlAddr;input.currentPnMtx=state.currentPnMtx;
  input.desc=state.vtxDesc;input.format=state.vtxFmts[fmt];
  for (unsigned i=0;i<MaxPnMtx;++i) std::memcpy(input.matrices[i].data(),&state.pnMtx[i].pos,48);
  std::memcpy(input.projection.data(),&state.proj,64);input.projectionType=state.projType;
  const auto& vp = state.logicalViewport;
  input.left=vp.left;input.top=vp.top;input.width=vp.width;input.height=vp.height;
  input.depthCompare=state.depthCompare;input.depthFunc=state.depthFunc;
  unsigned index=0;
  for (auto attr : {GX_VA_POS, GX_VA_TEX0}) {
    const auto& a = state.arrays[attr];
    auto& dest=input.arrays[index++];dest.data=a.data;dest.size=a.size;dest.stride=a.stride;dest.le=a.le;
  }
  input.numTevStages=state.numTevStages;
  for (u32 i=0; i<state.numTevStages && i<MaxTevStages; ++i) {
    const auto map = state.tevStages[i].texMapId;
    auto& dest=input.textures[i];dest.map=map;
    if (map < MaxTextures) {
      dest.image0=state.loadedTextures[map].image0;dest.image3=state.loadedTextures[map].image3;
    }
  }
  append(key,input);
  key.insert(key.end(), data, data + bytes);
  return true;
}

template <class Result> class TickRecords {
  struct Entry { size_t offset=0, size=0; Result result{}; };
  std::vector<Entry> entries;
  Key inputs;
  bool active=false, building=false;
  size_t cursor=0, used=0;
public:
  static constexpr size_t MaxBytes=16u<<20, MaxEntries=16384;
  uint64_t hits=0, misses=0;
  void disable() { active=false; }
  void begin(bool newTick) {
    active=true;building=newTick;cursor=0;
    if (newTick) { entries.clear();inputs.clear();used=0; }
  }
  bool enabled() const { return active; }
  size_t next() { return cursor++; }
  const Result* find(size_t slot, const Key& key) {
    if (active && !building && slot<entries.size() && entries[slot].size==key.size() &&
        !key.empty() && std::memcmp(inputs.data()+entries[slot].offset,key.data(),key.size())==0) {
      ++hits;return &entries[slot].result;
    }
    ++misses;return nullptr;
  }
  void store(size_t slot, const Key& key, const Result& result) {
    if (!active || !building || slot>=MaxEntries) return;
    if (slot<entries.size() && entries[slot].size) return;
    const size_t growth=slot<entries.size()?0:(slot+1-entries.size())*sizeof(Entry);
    if (key.size()+growth>MaxBytes-used) return;
    if (entries.size()<=slot) entries.resize(slot+1);
    entries[slot]={inputs.size(),key.size(),result};
    inputs.insert(inputs.end(),key.begin(),key.end());used+=growth+key.size();
  }
  size_t bytes() const { return used; }
  size_t capacity_bytes() const { return entries.capacity()*sizeof(Entry)+inputs.capacity(); }
};
} // namespace aurora::gx::pso_measure_cache
