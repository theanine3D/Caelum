#pragma once
// PSO recomp patch: the "Snapshot" input (a PNG of the 3D scene without the 2D interface), see pso_snapshot.cpp.
#include <atomic>
#include <functional>
#include <string>
#include <vector>
#include <cstdint>
namespace wgpu { class CommandEncoder; }

namespace aurora::webgpu {
struct TextureWithSampler;
}

namespace aurora::gfx::pso_snapshot {
extern std::atomic<bool> g_debugHide2D; // persistent debug visibility, independent of snapshot lifetime
extern std::atomic<bool> g_hide2D;   // this frame is a snapshot frame: draw_prim skips 2D draws
void frame_begin() noexcept;         // aurora end_frame, before the FIFO drain
void frame_drawn() noexcept;         // after the drain
void count_draw(bool perspective) noexcept;
void count_hidden() noexcept;
// Move the request into the frame packet before it is queued to the GPU worker.
struct Request { std::string path; uint64_t serial = 0; };
Request take_frame_request();
// Shared by GPU completion and the isolated save/feedback integration check.
void save_rgba(Request request, std::vector<uint8_t> rgba, uint32_t width, uint32_t height);
void wait_writes();
// The returned completion owns this frame's readback buffer and dimensions.
// Call only after submitting this encoder; it never reads a newer frame's request.
std::function<void()> encode(const wgpu::CommandEncoder& encoder, const webgpu::TextureWithSampler& source,
                             const Request& request);
} // namespace aurora::gfx::pso_snapshot

extern "C" void aurora_pso_debug_hide_ui(int hidden);
extern "C" void aurora_pso_snapshot_request(const char* path);   // arm: the next frame is saved to path
extern "C" unsigned aurora_pso_last_persp_draws(void);           // 3D draws of the last frame
using PsoSnapshotSaved = void (*)(const char*, const uint8_t*, unsigned, unsigned, uint64_t);
extern "C" void aurora_pso_snapshot_set_saved_callback(PsoSnapshotSaved callback);
