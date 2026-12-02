#pragma once
// Owned UI motion/opacity. AE layers, native window parts and string characters
// provide identities; global draw order and nearest-glyph guesses are never used.
// Full incoming-frame metadata rejects ambiguous duplicates
// BEFORE any draw is blended; identical repeated vertex commands can share a match. All history stores original bytes, never interpolated bytes.
#include <array>
#include <algorithm>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <cstdio>
namespace aurora::gx::pso_ui_interp {
constexpr unsigned Words=9;
struct Tag { uint32_t offset; std::array<uint32_t,6> id; uint64_t geometry; };
constexpr uint32_t Text=0x54455854u, Part=0x50415254u;
struct Record { std::array<uint8_t,96> bytes{}; std::array<float,4> box; uint64_t context;
  unsigned size=0,stride=20,color=~0u;
  std::array<float,4> clip{};bool hasClip=false;
  std::array<float,4> material{}; bool hasMaterial=false; };
inline std::vector<Tag> tags;
inline std::unordered_map<uint64_t,unsigned> counts;
inline std::unordered_map<uint64_t,uint64_t> geometry;
inline std::unordered_map<uint64_t,Record> previous,current;
inline std::unordered_map<uint64_t,unsigned> partCounts;
inline std::unordered_map<uint64_t,std::vector<Record>> fallbackPrevious,fallbackCurrent;
inline std::unordered_map<uint64_t,unsigned> fallbackSeen; // copies of a picture so far in this present
inline std::unordered_map<uint64_t,std::vector<uint8_t>> fallbackUsed; // previous-tick copies taken in this present
inline size_t cursor=0;
inline uint32_t base=0;
inline float alpha=1;
inline bool record=false,blend=false;
inline bool probe=false; // Inspect: blend at alpha 1 (pso_interp::g_probe)
inline uint64_t accepted=0,moving=0,rejected=0;
inline uint64_t fading=0;
inline uint64_t textAccepted=0,textMoving=0,partAccepted=0,partMoving=0;
// Per-draw upload override, never written to GX state or fed back to history.
inline bool opacityValid=false;
inline float opacity=1;
inline bool clipValid=false;inline std::array<float,4> blendedClip{};
inline void reset_draw(){opacityValid=false;clipValid=false;}
inline float material_alpha(unsigned channel,float native){return opacityValid&&(channel==0||channel==2)?opacity:native;}
inline uint64_t hash(const Tag& t) { uint64_t h=1469598103934665603ull;for(auto v:t.id)h=(h^v)*1099511628211ull;return h; }
inline uint64_t part_key(Tag t){t.id[5]=0;return hash(t);}
inline bool enabled() { static const bool on=!(std::getenv("PSO_INTERP_UI")&&std::getenv("PSO_INTERP_UI")[0]=='0');return on; }   // with frame interpolation; PSO_INTERP_UI=0: off
inline void set_tags(const uint32_t* words,unsigned count) {
  tags.clear();counts.clear();geometry.clear();partCounts.clear();
  for(unsigned i=0;i<count;i++) { Tag t; t.offset=words[i*Words];std::memcpy(t.id.data(),words+i*Words+1,24);t.geometry=(uint64_t(words[i*Words+7])<<32)|words[i*Words+8];
    // Readable entry dispatch can observe the same guest entry twice without
    // emitting FIFO bytes. That is one sprite, unlike repeated draws at distinct offsets.
    if(!tags.empty()&&tags.back().offset==t.offset&&tags.back().id==t.id&&tags.back().geometry==t.geometry)continue;
    tags.push_back(t);if(t.id[0]==Part)partCounts[part_key(t)]=std::max(partCounts[part_key(t)],t.id[5]+1);
    if(t.id[0]){
      const auto key=hash(t);auto it=geometry.find(key);
      if(it==geometry.end()){geometry[key]=t.geometry;counts[key]=t.geometry?1:0;}
      else if(it->second!=t.geometry||!t.geometry)counts[key]=0;
    } }
  if(std::getenv("PSO_INTERP_STATS")){
    static unsigned frame=0;
    if(++frame==60){unsigned eligible=0,text=0,parts=0;for(auto [k,n]:counts)eligible+=n==1;
      for(const auto& t:tags){text+=t.id[0]==Text;parts+=t.id[0]==Part;}
      std::fprintf(stdout,"  [ui-tags] total=%zu identities=%zu eligible=%u text=%u parts=%u\n",tags.size(),counts.size(),eligible,text,parts);}
  }
}
inline void begin(float a,bool newTick,bool on) {
  if(newTick){previous.swap(current);current.clear();fallbackPrevious.swap(fallbackCurrent);fallbackCurrent.clear();}
  fallbackSeen.clear();fallbackUsed.clear();
  alpha=std::fmax(0.f,std::fmin(1.f,a));record=on&&newTick;blend=on&&(alpha<1||probe);cursor=0;reset_draw();
}
inline void fifo_base(uint32_t b){base=b;cursor=0;}
// Consume once on the first draw after a sprite tag. Even an unsupported draw
// consumes its tag, so a later font/solid draw cannot inherit a sprite identity.
// the tag next() returned was emitted since the previous draw asked (for this draw: GX writes pending state at
// GXBegin, so a tag's offset can lie a few bytes before its draw command), not one an earlier draw already took
inline bool lastExact=false;
inline const Tag* next(uint32_t offset) {
  const Tag* found=nullptr;
  const size_t before=cursor;
  while(cursor<tags.size()&&uint64_t(tags[cursor].offset)+base<=offset)found=&tags[cursor++];
  lastExact=found&&cursor>before;
  return found;
}
inline float read_float(const uint8_t* p) { uint32_t v=uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];float f;std::memcpy(&f,&v,4);return f; }
inline void write_float(uint8_t* p,float f){uint32_t v;std::memcpy(&v,&f,4);p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
// the matched pair's positions / alpha / opacity / clip at this present's alpha; false = they must not be blended
template<size_t N>
inline bool blend_pair(const Record& prev,const Record& cur,uint32_t kind,const uint8_t* data,size_t size,
                       const std::array<float,4>& box,std::array<uint8_t,N>& out,unsigned stride,unsigned color) {
  if(prev.size!=size||prev.stride!=stride||prev.color!=color)return false;
  // Atlas swaps/topology changes must not morph into an unrelated image.
  for(unsigned i=0;i<4;i++)for(unsigned c=12;c<stride;c++)
    if(!(color!=~0u&&c==color+3)&&data[i*stride+c]!=prev.bytes[i*stride+c]){rejected++;return false;}
  const float w=box[2]-box[0],h=box[3]-box[1],pw=prev.box[2]-prev.box[0],ph=prev.box[3]-prev.box[1];
  if(w<1||h<1||pw<1||ph<1||w>2*pw||pw>2*w||h>2*ph||ph>2*h||
     std::fabs(box[0]-prev.box[0])>96||std::fabs(box[1]-prev.box[1])>96){rejected++;return false;}
  std::memcpy(out.data(),cur.bytes.data(),size);
  for(unsigned i=0;i<4;i++) {
    // Screen depth is part of projection/occlusion, not an animation channel.
    if(std::memcmp(data+i*stride+8,prev.bytes.data()+i*stride+8,4)!=0){rejected++;return false;}
    for(unsigned c=0;c<2;c++){const size_t at=i*stride+c*4;const float a=read_float(prev.bytes.data()+at),b=read_float(data+at);
      write_float(out.data()+at,a+(b-a)*alpha);}
    if(color!=~0u){const size_t at=i*stride+color+3;
      // a jump of over three quarters of the range is a piece switched on or off, not a fade: blending would dip it out of sight
      if(std::abs(int(data[at])-int(prev.bytes[at]))<=191)out[at]=uint8_t(std::lround(prev.bytes[at]+(int(data[at])-int(prev.bytes[at]))*alpha));
      if(data[at]!=prev.bytes[at])fading++;}
  }
  // Only the AE material's alpha channel is animated here. A recolor snaps;
  // changed blend/lighting/TEV state is excluded by the caller's context key.
  if(cur.hasMaterial&&prev.hasMaterial&&cur.material[0]==prev.material[0]&&
     cur.material[1]==prev.material[1]&&cur.material[2]==prev.material[2]&&std::fabs(cur.material[3]-prev.material[3])<=.75f){
    opacity=prev.material[3]+(cur.material[3]-prev.material[3])*alpha;opacityValid=true;
    if(cur.material[3]!=prev.material[3])fading++;
  }
  if(cur.hasClip&&prev.hasClip){
    for(unsigned i=0;i<4;++i)blendedClip[i]=prev.clip[i]+(cur.clip[i]-prev.clip[i])*alpha;
    clipValid=true;
  }
  bool moved=false;for(unsigned i=0;i<4;i++)moved|=std::memcmp(data+i*stride,prev.bytes.data()+i*stride,8)!=0;
  if(moved)moving++;
  if(kind==Text){textAccepted++;if(moved)textMoving++;}
  if(kind==Part){partAccepted++;if(moved)partMoving++;}
  accepted++;return true;
}

template<size_t N> inline bool interpolate(const Tag* tag,uint64_t context,const uint8_t* data,size_t size,
                         const std::array<float,4>& box,std::array<uint8_t,N>& out,
                         const std::array<float,4>* material=nullptr,unsigned stride=20,unsigned color=~0u,
                         const std::array<float,4>* clip=nullptr) {
  reset_draw();
  if(!tag||!tag->id[0]||size!=4*stride||size>N||size>96||stride<12||
     (color!=~0u&&(color<12||color+4>stride)))return false;
  if(tag->id[0]==Part)context^=uint64_t(partCounts[part_key(*tag)])*0x9e3779b97f4a7c15ull;
  const auto key=hash(*tag);
  if(counts[key]!=1){rejected++;return false;}
  Record cur;std::memcpy(cur.bytes.data(),data,size);cur.box=box;cur.context=context;cur.size=size;cur.stride=stride;cur.color=color;
  if(clip){for(float v:*clip)if(!std::isfinite(v))return false;
    if((*clip)[2]<=(*clip)[0]||(*clip)[3]<=(*clip)[1])return false;
    cur.clip=*clip;cur.hasClip=true;}
  if(material){
    for(float v:*material)if(!std::isfinite(v)||v<0||v>1)return false;
    cur.material=*material;cur.hasMaterial=true;
  }
  for(float v:box)if(!std::isfinite(v))return false;
  for(unsigned i=0;i<4;i++)for(unsigned c=0;c<3;c++)if(!std::isfinite(read_float(data+i*stride+c*4)))return false;
  if(record)current.insert_or_assign(key,cur);
  auto it=previous.find(key);
  if(!blend||it==previous.end()||it->second.context!=context)return false;
  return blend_pair(it->second,cur,tag->id[0],data,size,box,out,stride,color);
}

// UI with no owner identity (or none that matched): the same picture (context, texcoords, colours) in the previous
// tick, nearest on screen. Identical neighbours keep their own place, and a piece can only ever join a nearby copy
// of itself. Not for dense tile lists.
constexpr unsigned FallbackMax=64;
inline uint64_t fallbackAccepted=0;
template<size_t N>
inline bool fallback(uint64_t context,const uint8_t* data,size_t size,const std::array<float,4>& box,std::array<uint8_t,N>& out,
                     const std::array<float,4>* material,unsigned stride,unsigned color) {
  reset_draw();
  if(size!=4*stride||size>N||size>96||stride<12)return false;
  for(float v:box)if(!std::isfinite(v))return false;
  for(unsigned i=0;i<4;i++)for(unsigned k=0;k<3;k++)if(!std::isfinite(read_float(data+i*stride+k*4)))return false;
  uint64_t sig=context;
  for(unsigned i=0;i<4;i++)for(unsigned k=12;k<stride;k++)if(!(color!=~0u&&k==color+3))sig=(sig^data[i*stride+k])*1099511628211ull;
  Record cur;std::memcpy(cur.bytes.data(),data,size);cur.box=box;cur.context=context;cur.size=size;cur.stride=stride;cur.color=color;
  if(material){for(float v:*material)if(!std::isfinite(v)||v<0||v>1)return false;cur.material=*material;cur.hasMaterial=true;}
  if(record){auto& list=fallbackCurrent[sig];if(list.size()<=FallbackMax)list.push_back(cur);}
  if(!blend)return false;
  const auto it=fallbackPrevious.find(sig);
  if(it==fallbackPrevious.end()||it->second.size()>FallbackMax)return false;
  const auto now=fallbackCurrent.find(sig);
  if(now!=fallbackCurrent.end()&&now->second.size()>FallbackMax)return false;
  // Copies of a picture (a picture revealed in clipped bands, rings scaling about one centre) pair one to one, nearest
  // in position and size, ties in draw order; a copy left with no partner is new and snaps. The clip is not blended here:
  // nearest-matched copies can have unrelated clips, and a wrong one hides the piece for that present.
  auto& used=fallbackUsed[sig];used.resize(it->second.size(),0);
  const unsigned ordinal=fallbackSeen[sig]++;
  const Record* best=nullptr;float bestDist=1e30f;size_t bestIndex=0;
  const float cx=box[0]+box[2],cy=box[1]+box[3],cw=box[2]-box[0],ch=box[3]-box[1];
  for(size_t index=0;index<it->second.size();index++){
    if(used[index])continue;
    const auto& r=it->second[index];
    const float dx=r.box[0]+r.box[2]-cx,dy=r.box[1]+r.box[3]-cy,dw=r.box[2]-r.box[0]-cw,dh=r.box[3]-r.box[1]-ch;
    const float d=dx*dx+dy*dy+dw*dw+dh*dh;
    if(d<bestDist||(d==bestDist&&index==ordinal)){bestDist=d;best=&r;bestIndex=index;}
  }
  // A copy further than most of its own size away is another copy, not this one moved: the same glyph in another menu
  // row (play_1030_141931.q1) must not fly there. It snaps.
  if(best){
    const float dx=(best->box[0]+best->box[2]-cx)/2,dy=(best->box[1]+best->box[3]-cy)/2;
    if(std::fabs(dx)>.75f*cw||std::fabs(dy)>.75f*ch)best=nullptr;
  }
  if(best)used[bestIndex]=1;
  if(!best||!blend_pair(*best,cur,0u,data,size,box,out,stride,color))return false;
  fallbackAccepted++;return true;
}
} // namespace aurora::gx::pso_ui_interp
