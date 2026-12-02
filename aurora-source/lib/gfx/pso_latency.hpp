#pragma once
#include <SDL3/SDL_timer.h>
#include <array>
#include <cstdio>
#include <cstdlib>

namespace aurora::gfx::pso_latency {
inline double now() { return double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency()); }
struct Sample {
  std::array<double, 10> v{};
  double clockOffset = 0;
  double recorded = 0;
  bool valid = false;
};
// Written/consumed only on the FIFO frontend. Each worker callback captures its
// own copy; later presents cannot overwrite timestamps of queued frames.
inline Sample pending;
inline void set(const double* values) {
  for (unsigned i = 0; i < pending.v.size(); ++i) pending.v[i] = values[i];
  pending.clockOffset = now() - values[9]; // Host QPC clock has a process-local epoch.
  pending.valid = true;
}
inline Sample take() {
  Sample result = pending; pending.valid = false;
  if (result.valid) result.recorded = now() - result.clockOffset;
  return result;
}
inline void presented(const Sample& sample) {
  if (!sample.valid) return;
  static FILE* log = [] {
    const char* path = std::getenv("PSO_INTERP_LATENCY_LOG");
    FILE* out = path && path[0] ? std::fopen(path, "w") : nullptr;
    if (out) std::fprintf(out, "input,ready,published,adopted,start,period,alpha,lead,new_tick,recorded,present\n");
    return out;
  }();
  if (!log) return;
  for (unsigned i = 0; i < 9; ++i) std::fprintf(log, "%.9f,", sample.v[i]);
  std::fprintf(log, "%.9f,%.9f\n", sample.recorded, now() - sample.clockOffset);
  std::fflush(log);
}
} // namespace aurora::gfx::pso_latency
