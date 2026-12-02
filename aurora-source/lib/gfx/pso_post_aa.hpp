#pragma once

// PSO recomp patch: post-process anti-aliasing of the 3D scene. It runs between the frame's last 3D draw and its first
// 2D draw, so the UI drawn later stays sharp.

#include <webgpu/webgpu_cpp.h>

#include "../webgpu/gpu.hpp"

namespace aurora::gfx::pso_post_aa {

// The game's 3D scene leaves the top rows black (its scissor starts at row 1, play_1126_110038.q3): told by
// gx::map_logical_scissor (logical top row, logical height), kept off by the bloom composite (pso_post_bloom.cpp)
void note_scene_border(int logicalTop, int logicalHeight) noexcept;

inline constexpr int TonemapOff = 0;
inline constexpr int TonemapFilmic = 1;
inline constexpr int TonemapAgx = 2;
// HDR Rendering is active (a float scene target): bloom and the tonemap are made for it and need it
inline bool hdr_scene() noexcept { return webgpu::g_graphicsConfig.sceneFormat == wgpu::TextureFormat::RGBA16Float; }
bool tonemap_enabled() noexcept;
// "3D Only": the scene is mapped inside the frame where the UI begins (run_tonemap_in_frame, from the post-AA task), so
// the UI drawn afterwards keeps its colours, and presentation does not map again (tonemap_at_present).
bool tonemap_3d_only() noexcept;
bool tonemap_at_present() noexcept;
void run_tonemap_in_frame(const wgpu::CommandEncoder& cmd);
// On the render worker: one mapped picture shared by presentation and snapshot readback.
const webgpu::TextureWithSampler& run_tonemap(const wgpu::CommandEncoder& cmd, const webgpu::TextureWithSampler& source);
void shutdown_tonemap() noexcept;

inline constexpr int ModeOff = 0;
inline constexpr int ModeFxaa = 1;
inline constexpr int ModeSmaa = 2;

void set_mode(int mode) noexcept;
// Launcher brightness: 0 is off, 0.5 is intensity 1. Keeps the other parameters.
void set_bloom(float strength) noexcept;
bool enabled() noexcept;
void frame_begin() noexcept;
// Each draw, before it is recorded, from inside the FIFO. Only confirmed screen UI ends the scene;
// flat world sprites do not. Filter once if enough 3D came first.
void note_draw(bool flat2D, bool overlayUI) noexcept;
void note_depth_reset() noexcept;   // a whole-screen quad that writes depth inside the scene (not the UI start)
// A 3D draw's on-screen area (viewport within scissor, render target uv): depth of field stays inside their union.
void note_scene_rect(float x0, float y0, float x1, float y1) noexcept;
// A world draw's perspective projection (p00 with the widescreen factor, p11, p22, p23) and its viewport on the
// render target (uv): ambient occlusion rebuilds view space from depth with them (pso_post_ao.cpp).
void note_world_proj(float p00, float p11, float p22, float p23, float x0, float y0, float x1, float y1) noexcept;
bool ao_on() noexcept;   // ambient occlusion or contact shadows
// Contact shadows (pso_post_ao.cpp). shadows_on: the option is on, so the exe is asked for its scenery markers.
// note_world_light: GX light 0's position (view space) from a lit world draw; note_scenery_end: the scenery-end
// marker arrived (inside the FIFO), so the depth buffer is copied there.
bool shadows_on() noexcept;
bool hide_game_shadow() noexcept;   // contact shadows on and set to replace the game's own shadow
// the unit direction to the scene light, view space (first call in a frame wins)
void note_world_light(float x, float y, float z) noexcept;
// an opaque scenery scope that wrote depth ended: a game world is on screen, so the scene effects run this frame
// even below their draw-count threshold (a custom map of a few large meshes)
void note_scenery_drawn() noexcept;
// cam: the game's camera-to-world matrix (three rows of four floats); mapKey: changes when another map is shown
// true: this frame's scenery snapshot was taken here (what is drawn from now on counts as drawn after the scenery)
bool note_scenery_end(const float cam[12], uint32_t mapKey) noexcept;
// A stage drawn as a stage component after the characters and the sky (Unguis Lapis; host.c markers 7 / 8). Begin:
// the depth is copied. End: the scenery snapshot keeps only the pixels the stage itself wrote, and ordinary scenery
// snapshots are skipped in frames that have such a stage (plan section 18).
void note_stage_prop_begin() noexcept;
void note_stage_prop_end(const float cam[12], uint32_t mapKey) noexcept;
// The game copied the picture so far into a texture. With the depth cleared, what it drew was a pass of its own
// (Mortis Fons draws the scene once for the water's reflection, then again for the screen): a scenery end after it
// belongs to another pass, and the depth snapshot is taken again there.
void note_efb_copy(bool clearDepth) noexcept;
// false inside such an earlier pass (as far as the last frame showed): its scenery is not captured for the mesh
bool main_scene_pass() noexcept;
// Per-Pixel Lighting is on (aurora_pso_set_per_pixel_light): lit world draws evaluate the GX lights per pixel
bool per_pixel_light() noexcept;
// shadow quality of the contact and sun shadows, 0 Low .. 3 Ultra (aurora_pso_set_light_shadow_quality)
int light_shadow_quality() noexcept;
// Contact shadows' light-space caster map (pso_post_ao.cpp, gx/pso_caster_map.hpp): the texture the caster pass's
// depth is copied into, and, right after that copy, the map's world -> light rows for this frame's shadows
wgpu::TextureView caster_target(uint32_t size);
void note_caster_map(const float w2l[12], float texel, float range, uint32_t size);
// the unit direction to the scene light, world space (sun shadows)
void note_world_sun(const float dir[3]) noexcept;
// A depth-writing world draw, inside the scenery scope or not: the bounce light fades out on a stage whose scenery
// is mostly objects drawn outside the scope (it would recolour that scenery).
void note_depth_draw(bool inScenery, unsigned vertices) noexcept;
// After the FIFO drain: a frame without UI is filtered here.
void frame_drawn() noexcept;
void shutdown() noexcept;

} // namespace aurora::gfx::pso_post_aa

extern "C" void aurora_pso_set_post_aa(int mode);
extern "C" void aurora_pso_set_bloom(float strength);
// 0 off, 1 Filmic, 2 AgX; exposure in linear-light stops before the view, gamma after it.
// Neutral exposure 0, gamma 1. Contrast 0 Very Low..4 Very High (2 Base).
// Takes effect at the next present.
extern "C" void aurora_pso_set_tonemap(int mode, float exposure, float gamma, int contrast);
extern "C" void aurora_pso_get_tonemap(int* mode, float* exposure, float* gamma, int* contrast);
// Same meaning as Unity's bloom. Read each frame, so all of them change live. Intensity 0 is off.
// Defaults for an HDR scene (2026-11-15, plan section 17.1): only what goes above white glows. Bloom and the tonemap
// run only on an HDR scene (hdr_scene()).
struct AuroraPsoBloom {
  float intensity = 0.f;
  float threshold = 1.f;    // brightest channel where the glow starts (1 = white; HDR values go above it)
  float softKnee = 0.2f;    // 0 = hard cut at the threshold, 1 = a wide fade around it
  float clamp = 16.f;       // upper limit of what glows (stops single sparkles from flaring)
  float diffusion = 7.f;    // 1-10: how far the glow spreads
};
// Read each frame, so all of them change live. Strength 0 is off.
struct AuroraPsoDof {
  float strength = 0.f;
  float focusRange = 0.37f;   // how far from the focus distance stays sharp (in |1 - focus distance / distance|)
  float maxBlur = 0.0084f;    // widest blur, as a share of the picture's height
};
// Ambient occlusion (modern lighting, pso_post_ao.cpp). Read each frame. Strength 0 is off.
struct AuroraPsoAo {
  float strength = 0.f;
  float radius = 14.f;          // game units (20 = 1 m)
  float fadeDistance = 1800.f;  // no occlusion beyond it; fades over the last 40%
  float power = 1.f;            // contrast of the result
};
extern "C" void aurora_pso_get_ao(AuroraPsoAo* out);
extern "C" void aurora_pso_put_ao(const AuroraPsoAo* in);
// Contact shadows from characters and other non-scenery draws toward the scene light. Strength 0 is off.
struct AuroraPsoContactShadow {
  float strength = 0.f;    // 0-1: how dark the shadow is
  float length = 36.f;     // march length in game units (20 = 1 m)
  float thickness = 14.f;  // how thick a caster is assumed to be behind its visible surface
  float hideGameShadow = 1.f;  // not 0: the game's own projected character shadow is not drawn while this is on
  float lightAngle = 14.f;     // degrees: the light's apparent size (like a sun lamp's Angle); larger = softer
  float selfShadow = 0.5f;     // 0-1: share of the strength where a character or object shadows itself
};
extern "C" void aurora_pso_get_contact_shadow(AuroraPsoContactShadow* out);
extern "C" void aurora_pso_put_contact_shadow(const AuroraPsoContactShadow* in);
extern "C" int aurora_pso_contact_shadows_on(void);
// Scene bounce light: what is drawn after the scenery takes on the colour and brightness of the scenery around it
// (pso_post_ao.cpp). Strength 0 is off.
struct AuroraPsoBounce {
  float strength = 0.f;   // 0-1
  float showMask = 0.f;   // test view: 1 darkens every pixel that counts as drawn after the scenery
  float responseTime = 1.0f;   // seconds the tint takes to follow a change of the scenery on screen (0 = at once)
  float locality = 0.6f;       // 1 = colour of the scenery near the object on screen, 0 = the whole picture's colour
  float world = 1.f;           // 0-1: how far the remembered colour around the object's place in the world replaces
                               // the colour near it on screen (world-anchored: no change when the camera turns)
  float probes = 1.f;          // 0-1: how far light probes (traced from the walkable floor of the collision mesh,
                               // gx/pso_probes.hpp) replace both, where a probe reaches. 0 also stops the tracing.
};
// tris in the scenery mesh, probes placed, traces run, cells filled, milliseconds of the last trace
extern "C" void aurora_pso_probe_stats(unsigned out[5]);
// Sun shadows: per pixel, a ray from what is drawn after the scenery (characters, creatures, objects) toward the
// scene light, traced against the scenery's triangles (a BVH built by gx/pso_probes.hpp, uploaded as textures).
// Only in scenes that are open toward their light: in an interior the "sun" is a fill light the scenery was never
// meant to block, and everything would be in shadow. Strength 0 is off.
struct AuroraPsoSunShadow {
  float strength = 0.f;   // 0-1: how dark the shadow is
  float angle = 4.f;      // degrees: the light's apparent size (soft edge)
  float showAll = 0.f;    // test, not 0: the open-scene and moving-scenery rules are skipped
  float scenery = 0.f;    // test, not 0: the scenery receives too (0: only what is drawn after it)
  float distance = 6000.f;   // game units from the camera; shadows fade out over the last quarter
};
extern "C" void aurora_pso_get_sun_shadow(AuroraPsoSunShadow* out);
extern "C" void aurora_pso_put_sun_shadow(const AuroraPsoSunShadow* in);
// GPU time of all lighting passes in a frame, milliseconds, smoothed (-1: not measured or no timestamp queries on
// this device). measure != 0 keeps the measuring on; 0 stops it.
extern "C" float aurora_pso_light_gpu_ms(int measure);
// Contact and sun shadows: 0 Low (one ray per pixel, wide blur) .. 3 Ultra (eight rays, narrow blur). Default 1.
extern "C" void aurora_pso_set_light_shadow_quality(int level);
// Per-Pixel Lighting: the game's own lights (direction, colour, ambient) on lit draws, per pixel. 0 off (default).
extern "C" void aurora_pso_set_per_pixel_light(int on);
extern "C" int aurora_pso_get_per_pixel_light(void);
extern "C" int aurora_pso_get_light_shadow_quality(void);
// how open the current scene is toward its light, 0-1 (the measure that switches the shadows on)
extern "C" float aurora_pso_sun_open(void);
// 1 where a large share of the scenery moves (a travelling platform): no sun shadows there
extern "C" int aurora_pso_sun_moving(void);
extern "C" void aurora_pso_get_bounce(AuroraPsoBounce* out);
extern "C" void aurora_pso_put_bounce(const AuroraPsoBounce* in);
// 1 while an option needs the exe's scenery markers in the FIFO (contact shadows or the bounce light)
extern "C" int aurora_pso_scenery_markers_wanted(void);
extern "C" void aurora_pso_dof_camera(float distance);
extern "C" void aurora_pso_get_dof(AuroraPsoDof* out);
extern "C" void aurora_pso_put_dof(const AuroraPsoDof* in);
extern "C" void aurora_pso_get_bloom(AuroraPsoBloom* out);
extern "C" void aurora_pso_put_bloom(const AuroraPsoBloom* in);
