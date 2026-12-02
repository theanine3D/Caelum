#pragma once
// Opt-in CPU measurements. Nested categories are inclusive; do not add them.
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
namespace aurora::gx::pso_interp_profile {
enum Stage { Decode, Uniform, Inspect, Arrays, Match, Upload, Vertices, Registers, Textures, Matrices, Count };
inline bool enabled(){static const bool on=std::getenv("PSO_INTERP_PROFILE")!=nullptr;return on;}
using Clock=std::chrono::steady_clock;
inline std::array<std::atomic<uint64_t>,Count> nanos{},calls{};
inline Clock::time_point started;
inline bool first=false,active=false;
struct Scope {
  Stage stage;bool on;Clock::time_point start;
  explicit Scope(Stage s):stage(s),on(enabled()){if(on)start=Clock::now();}
  ~Scope(){if(on){nanos[stage].fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count(),std::memory_order_relaxed);calls[stage].fetch_add(1,std::memory_order_relaxed);}}
};
inline void begin(bool newTick){if(!enabled())return;for(auto& v:nanos)v=0;for(auto& v:calls)v=0;first=newTick;active=true;started=Clock::now();}
inline void end(){
  if(!enabled()||!active)return;active=false;
  struct Total {unsigned frames=0;double wall=0;std::array<uint64_t,Count> ns{},n{};};
  static std::array<Total,2> totals;auto& t=totals[first?0:1];t.frames++;
  t.wall+=std::chrono::duration<double,std::milli>(Clock::now()-started).count();
  for(unsigned i=0;i<Count;i++){t.ns[i]+=nanos[i].load();t.n[i]+=calls[i].load();}
  if(t.frames==120){
    const char* names[]={"decode","uniform","inspect","arrays","match","upload","vertices","registers","textures","matrices"};
    std::fprintf(stdout,"  [interp-profile] %s frames=%u wall_ms=%.4f",first?"first":"repeat",t.frames,t.wall/t.frames);
    for(unsigned i=0;i<Count;i++)std::fprintf(stdout," %s_ms=%.4f %s_calls=%.1f",names[i],t.ns[i]/1e6/t.frames,names[i],double(t.n[i])/t.frames);
    std::fprintf(stdout,"\n");std::fflush(stdout);t={};
  }
}
}
