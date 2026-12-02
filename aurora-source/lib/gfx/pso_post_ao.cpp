// PSO recomp patch (pso_ep3_modern_lighting_plan.md, phase 1): ambient occlusion and contact shadows on the 3D
// scene, from the depth buffer alone. The game's baked scenery sends no normals, so the surface normal is rebuilt
// from depth. The result only darkens (a factor 0..1 multiplied onto the picture), so hue is untouched. Runs with
// the other scene effects where the screen UI begins, before bloom.
//
// View space from depth: with reversed Z the depth value is d = p22 - p23 / distance for the GX perspective matrix
// (clip z = p22 * z + p23, w = -z), so distance = p23 / (p22 - d); x and y follow from the pixel's place in the 3D
// viewport and p00 / p11. Here z is the distance (positive away from the camera), x right, y up.
//
// Contact shadows: a short march from each pixel toward the scene light. Only what the game drew after its scenery
// casts (characters, creatures, props, board pieces): the scenery's own shadows are already in its baked colours
// or its GX light, and a second copy would darken it twice. "After the scenery" is known from a copy of the depth
// buffer taken at the scenery-end marker (command_processor.cpp, kind 4): a pixel whose final depth is nearer than
// that copy belongs to something drawn later.
#include "pso_post_aa.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include <aurora/gfx.hpp>
#include <webgpu/webgpu_cpp.h>

#include "../webgpu/gpu.hpp"
#include "../gx/pso_probes.hpp"
#include "recording.hpp"

namespace aurora::gfx::pso_post_aa {
namespace {
using webgpu::g_device;

// r = ambient occlusion, g = contact and sun shadows: blurred apart in the composite (the shadows by quality)
constexpr auto AoFormat = wgpu::TextureFormat::RG8Unorm;
constexpr auto DepthCopyFormat = wgpu::TextureFormat::R32Float;

constexpr const char* Common = R"(
struct Uniforms {
    view: vec4f,     // the 3D viewport on the render target (uv x0, y0, x1, y1)
    proj: vec4f,     // p00, p11, p22, p23 of the scene's perspective matrix
    params: vec4f,   // occlusion: strength, radius (game units), fade distance, power
    light: vec4f,    // unit direction to the scene light (x right, y up, z away), w = shadow strength (0 = none)
    shadow: vec4f,   // march length (game units), caster thickness, tan(light half-angle), self-shadow factor
    bounce: vec4f,   // scene bounce light: strength (0 = none), locality 0-1, world amount 0-1, test view number
    cam0: vec4f,     // camera-to-world matrix, three rows (GX view space: x right, y up, z toward the viewer)
    cam1: vec4f,
    cam2: vec4f,
    grid: vec4f,     // world grid: cell size (game units), reach from the camera, light probe amount 0-1; shadow quality 0-3
    sun: vec4f,      // sun shadows: unit direction to the scene light in world space, w = strength (0 = none)
    sun2: vec4f,     // tan of the light's half-angle, ray length (game units), not 0: the scenery receives too, reach from the camera
    caster0: vec4f,  // contact shadows, light-space caster map: world -> x, y (-1..1) and depth (1 = nearest the light)
    caster1: vec4f,
    caster2: vec4f,
    caster3: vec4f,  // not 0: the map is in use; world size of a texel; world units per depth unit; map size (texels)
};

// The world grid (scene bounce light, world-anchored): GX x GY x GZ cells of scenery colour, wrapped around in
// world space, stored as GZ tiles of GX x GY texels in one texture, 8 tiles per row.
const GX: i32 = 64;
const GY: i32 = 16;
const GZ: i32 = 64;
fn wrap_cell(c: vec3i) -> vec3i {
    return vec3i(((c.x % GX) + GX) % GX, ((c.y % GY) + GY) % GY, ((c.z % GZ) + GZ) % GZ);
}
fn cell_texel(c: vec3i) -> vec2i {
    let w = wrap_cell(c);
    return vec2i((w.z % 8) * GX + w.x, (w.z / 8) * GY + w.y);
}
@group(0) @binding(0) var depth: texture_depth_2d;
@group(0) @binding(1) var<uniform> u: Uniforms;

@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}

const FAR: f32 = 1e9;
fn raw_depth(p: vec2i) -> f32 {
    let size = vec2i(textureDimensions(depth));
    return textureLoad(depth, clamp(p, vec2i(0), size - 1), 0);
}
fn dist_of(d: f32) -> f32 {
    if (d <= 1e-7) { return FAR; }   // nothing drawn (cleared depth): sky, borders
    return u.proj.w / (u.proj.z - d);
}
fn dist_at(p: vec2i) -> f32 { return dist_of(raw_depth(p)); }
fn view_pos(p: vec2i, dist: f32) -> vec3f {
    let size = vec2f(textureDimensions(depth));
    let uv = (vec2f(p) + 0.5) / size;
    let n = (uv - u.view.xy) / max(u.view.zw - u.view.xy, vec2f(1e-6)) * 2.0 - 1.0;
    return vec3f(n.x / u.proj.x * dist, -n.y / u.proj.y * dist, dist);
}
fn in_view(p: vec2i) -> bool {
    let size = vec2f(textureDimensions(depth));
    let uv = (vec2f(p) + 0.5) / size;
    return uv.x >= u.view.x && uv.y >= u.view.y && uv.x <= u.view.z && uv.y <= u.view.w;
}
)";

constexpr const char* OcclusionShader = R"(
@group(0) @binding(3) var scenery: texture_2d<f32>;   // depth as it was when the scenery ended

const TAPS: i32 = 16;
const STEPS: i32 = 20;

// Shadow quality (u.grid.w, 0 Low .. 3 Ultra): rays per pixel for contact and sun shadows, 1, 2, 4 or 8. More rays
// leave less noise, so the composite can blur the shadows over fewer pixels: sharper edges.
fn shadow_samples() -> i32 { return 1 << u32(clamp(i32(u.grid.w + 0.5), 0, 3)); }
// The light's apparent size shrinks with quality as well (the penumbra was the main softness: contact shadows use a
// 14 degree light): x1, x0.7, x0.5, x0.35. The extra rays keep the narrower edge smooth instead of grainy.
fn shadow_angle_scale() -> f32 {
    let level = clamp(i32(u.grid.w + 0.5), 0, 3);
    return select(select(0.7, 1.0, level == 0), select(0.35, 0.5, level == 2), level >= 2);
}

// the pixel a view-space point falls on
fn pixel_of(v: vec3f) -> vec2i {
    let size = vec2f(textureDimensions(depth));
    let n = vec2f(v.x * u.proj.x / v.z, -v.y * u.proj.y / v.z);
    let uv = u.view.xy + (n * 0.5 + 0.5) * (u.view.zw - u.view.xy);
    return vec2i(floor(uv * size));
}
// drawn after the scenery: the final depth is nearer than the copy taken when the scenery ended
fn is_later(p: vec2i) -> bool {
    let size = vec2i(textureDimensions(depth));
    let q = clamp(p, vec2i(0), size - 1);
    let d = textureLoad(depth, q, 0);
    let s = textureLoad(scenery, q, 0).r;
    return d > s * 1.0002 + 1e-7;
}

// A surface normal over a wider span (the depth normal above is one triangle's: flat). Used only to decide how much
// a surface faces the light, so that this does not switch from one triangle of a low-poly model to the next.
fn wide_normal(p: vec2i, c: vec3f, dist: f32, flat_n: vec3f) -> vec3f {
    const S: i32 = 4;
    let dl = dist_at(p - vec2i(S, 0)); let dr = dist_at(p + vec2i(S, 0));
    let dt = dist_at(p - vec2i(0, S)); let db = dist_at(p + vec2i(0, S));
    // a neighbour across a silhouette (far off in depth) says nothing about this surface
    let limit = 0.06 * dist + 1.5;
    var ex = vec3f(0.0);
    var nx = 0.0;
    if (abs(dr - dist) < limit) { ex += view_pos(p + vec2i(S, 0), dr) - c; nx += 1.0; }
    if (abs(dl - dist) < limit) { ex += c - view_pos(p - vec2i(S, 0), dl); nx += 1.0; }
    var ey = vec3f(0.0);
    var ny = 0.0;
    if (abs(db - dist) < limit) { ey += view_pos(p + vec2i(0, S), db) - c; ny += 1.0; }
    if (abs(dt - dist) < limit) { ey += c - view_pos(p - vec2i(0, S), dt); ny += 1.0; }
    if (nx < 0.5 || ny < 0.5) { return flat_n; }
    var n = cross(ey / ny, ex / nx);
    let nl = length(n);
    if (nl < 1e-12) { return flat_n; }
    n = n / nl;
    if (dot(n, c) > 0.0) { n = -n; }
    return n;
}

// Soft like a wide sun: each pixel marches toward a point inside the light's disc (u.shadow.z = tan of its
// half-angle), a different point per pixel, and the blur afterwards joins them into a penumbra. How much the
// receiver faces the light fades the shadow in gradually (wide normal) instead of cutting it per triangle. A
// receiver that was itself drawn after the scenery (a character shadowing itself) takes u.shadow.w of the strength:
// on a low-poly model that part shows the polygons most.
fn contact_shadow(p: vec2i, c: vec3f, n: vec3f, dist: f32, noise: f32, pos: vec2f) -> f32 {
    if (u.light.w <= 0.0) { return 1.0; }
    let wn = wide_normal(p, c, dist, n);
    var l = u.light.xyz;
    let self_receiver = is_later(p);
    // Scenery receives unless it clearly faces away. Where the light grazes a floor, its triangles' normals differ
    // by a hair, and a test near zero let some triangles take the shadow and others not: straight-edged wedges
    // (state play_1114_231417.q1). A character's own surface fades the shadow in as it turns to the light.
    let d = dot(wn, l);
    let facing = select(smoothstep(-0.3, -0.1, d), smoothstep(0.0, 0.35, d), self_receiver);
    if (facing <= 0.0) { return 1.0; }   // facing away: the light does not reach it anyway
    // points in the light's disc: one per ray, spread over it (golden angle, stratified radius)
    let n2 = fract(52.9829189 * fract(dot(pos + vec2f(47.0, 17.0), vec2f(0.06711056, 0.00583715))));
    let n3 = fract(52.9829189 * fract(dot(pos + vec2f(113.0, 71.0), vec2f(0.06711056, 0.00583715))));
    let up = select(vec3f(0.0, 1.0, 0.0), vec3f(1.0, 0.0, 0.0), abs(l.y) > 0.9);
    let tx = normalize(cross(up, l));
    let ty = cross(l, tx);
    let len = u.shadow.x;
    let thickness = u.shadow.y;
    let self_factor = select(1.0, u.shadow.w, self_receiver);
    // start clear of the surface itself: farther away one pixel covers more of the world. Along the flat normal:
    // it is the true surface here, the wide one only judges the facing.
    let start = c + n * (0.004 * c.z + 0.15);
    let count = shadow_samples();
    var lit = 0.0;
    for (var k = 0; k < count; k += 1) {
        let fk = f32(k);
        let ang = (n2 + fk * 0.61803399) * 6.2831853;
        let rad = sqrt(fract(n3 + fk / f32(count)));
        let lk = normalize(l + (tx * cos(ang) + ty * sin(ang)) * rad * u.shadow.z * shadow_angle_scale());
        let jitter = fract(noise + fk * 0.7548777);
        var s = 1.0;
        for (var i = 0; i < STEPS; i += 1) {
            let t = (f32(i) + 0.35 + jitter) / f32(STEPS) * len;
            let v = start + lk * t;
            if (v.z <= 1.0) { break; }
            let q = pixel_of(v);
            if (!in_view(q)) { break; }
            if (all(q == p)) { continue; }
            let sd = dist_at(q);
            if (sd >= FAR) { continue; }
            let behind = v.z - sd;   // how far the ray point lies behind what is drawn there
            if (behind > 0.004 * v.z + 0.1 && behind < thickness && is_later(q)) {
                // full near the caster, fading toward the end of the march
                s = 1.0 - u.light.w * facing * self_factor * (1.0 - 0.6 * t / len);
                break;
            }
        }
        lit += s;
    }
    return lit / f32(count);
}

)" R"(
// --- Contact shadows from the light-space caster map (2026-11-20, plan section 21) ---
// What the game draws after its scenery, drawn again along the scene light into a depth map (gx/pso_caster_map.hpp).
// A receiver is looked up by its world position, so what it receives does not depend on the camera view: only the
// casters and the light move the shadow. Soft like the march above: a blocker search over the widest penumbra, then
// a filter whose radius grows with the blocker's distance (u.shadow.z = tan of the light's half-angle).
// Returns (factor, weight): weight 1 inside the map's box, falling to 0 at its border; outside, the march answers.
@group(0) @binding(6) var caster_map: texture_2d<f32>;
fn caster_at(uv: vec2f) -> f32 {
    let size = vec2i(textureDimensions(caster_map));
    return textureLoad(caster_map, clamp(vec2i(floor(uv * vec2f(size))), vec2i(0), size - 1), 0).r;
}
fn disc(k: i32, count: i32, rot: f32) -> vec2f {
    let r = sqrt((f32(k) + 0.5) / f32(count));
    let a = f32(k) * 2.39996323 + rot;
    return vec2f(cos(a), sin(a)) * r;
}
fn map_shadow(p: vec2i, c: vec3f, n: vec3f, dist: f32, pos: vec2f) -> vec2f {
    if (u.caster3.x > 6.5) { return vec2f(max(caster_at(pos / vec2f(textureDimensions(depth))), 0.03), 1.0); }   // test aid 7: the map
    if (u.light.w <= 0.0) { return vec2f(1.0, 1.0); }
    let wn = wide_normal(p, c, dist, n);
    let self_receiver = is_later(p);
    let d = dot(wn, u.light.xyz);
    // Scenery: the wide normal or the flat one. Beside a character's outline the wide normal spans the floor and the
    // character, and the floor behind lost its shadow in a band a few pixels wide, in views along the shadow.
    let facing = select(smoothstep(-0.3, -0.1, max(d, dot(n, u.light.xyz))), smoothstep(0.0, 0.35, d), self_receiver);
    if (facing <= 0.0 && u.caster3.x < 1.5) { return vec2f(1.0, 1.0); }
    let self_factor = select(1.0, u.shadow.w, self_receiver);
    // world position, moved off the surface along its normal so that a surface does not shadow itself
    let texel = u.caster3.y;
    let nv = vec3f(n.x, n.y, -n.z);
    let nw = vec3f(dot(u.cam0.xyz, nv), dot(u.cam1.xyz, nv), dot(u.cam2.xyz, nv));
    let g = vec4f(c.x, c.y, -c.z, 1.0);
    let wp = vec4f(vec3f(dot(u.cam0, g), dot(u.cam1, g), dot(u.cam2, g)) + nw * (1.5 * texel + 0.05), 1.0);
    let lp = vec3f(dot(u.caster0, wp), dot(u.caster1, wp), dot(u.caster2, wp));
    let border = max(abs(lp.x), abs(lp.y));
    if (border > 0.98 || lp.z <= 0.02 || lp.z >= 0.98) { return vec2f(1.0, 0.0); }
    let weight = (1.0 - smoothstep(0.85, 0.98, border)) * smoothstep(0.02, 0.06, lp.z) * (1.0 - smoothstep(0.94, 0.98, lp.z));
    let uv0 = vec2f(lp.x * 0.5 + 0.5, 0.5 - lp.y * 0.5);
    if (u.caster3.x > 5.5) { return vec2f(max(lp.z, 0.03), 1.0); }                    // test aid 6: the receiver's map depth
    if (u.caster3.x > 4.5) { return vec2f(max(caster_at(uv0), 0.03), 1.0); }          // test aid 5: the caster depth there
    if (u.caster3.x > 2.5) {   // test aid 3: depth difference caster - receiver (0.5 = equal, darker = receiver nearer)
        let tc = caster_at(uv0);
        return vec2f(select(1.0, clamp(0.5 + (tc - lp.z) * u.caster3.z / 200.0, 0.0, 1.0), tc > 0.0), 1.0);
    }
    if (u.caster3.x > 1.5) { return vec2f(select(1.0, 0.3, caster_at(uv0) > 0.0), 1.0); }   // test aid 2: where the map has casters
    let range = u.caster3.z;
    // as the march: full near the caster, fading along Length (u.shadow.x); nothing beyond 1.5 times it
    let len = u.shadow.x;
    let reach = len * 1.5;
    let bias = 0.1 + 1.5 * texel;
    let to_uv = 1.0 / (u.caster3.w * texel);  // world units -> map uv
    let tan_a = u.shadow.z * shadow_angle_scale();
    let rot = 6.2831853 * fract(52.9829189 * fract(dot(pos + vec2f(61.0, 29.0), vec2f(0.06711056, 0.00583715))));
    var sum_d = 0.0;
    var nb = 0.0;
    let search = (tan_a * len + 1.5 * texel) * to_uv;
    for (var k = 0; k < 16; k += 1) {
        let t = caster_at(uv0 + disc(k, 16, rot) * search);
        let dd = (t - lp.z) * range;
        if (t > 0.0 && dd > bias && dd < reach) { sum_d += dd; nb += 1.0; }
    }
    if (nb == 0.0) { return vec2f(1.0, weight); }
    let pen = max(tan_a * sum_d / nb, 1.5 * texel) * to_uv;
    let count = 8 + shadow_samples() * 4;   // 12, 16, 24, 40
    var blocked = 0.0;
    for (var k = 0; k < count; k += 1) {
        let t = caster_at(uv0 + disc(k, count, rot + 1.3) * pen);
        let dd = (t - lp.z) * range;
        if (t > 0.0 && dd > bias && dd < reach) {
            blocked += (1.0 - 0.6 * min(dd / len, 1.0)) * (1.0 - smoothstep(len, reach, dd));
        }
    }
    return vec2f(1.0 - u.light.w * facing * self_factor * blocked / f32(count), weight);
}

)" R"(
// --- Sun shadows: the scene light against the scenery's triangles ---
// The scenery mesh's BVH (gx/pso_probes.hpp) in two float textures, 1024 texels wide: a node is two texels
// {lo.xyz, left} {hi.xyz, count} (count 0: children at left and left + 1; else `count` triangles from `left`);
// a triangle is three texels {p0} {edge 1} {edge 2}. World space.
@group(0) @binding(4) var bvh_nodes: texture_2d<f32>;
@group(0) @binding(5) var bvh_tris: texture_2d<f32>;
fn bvh_node(i: i32) -> vec4f { return textureLoad(bvh_nodes, vec2i(i % 1024, i / 1024), 0); }
fn bvh_tri(i: i32) -> vec4f { return textureLoad(bvh_tris, vec2i(i % 1024, i / 1024), 0); }
// does anything of the scenery lie on the ray o + t d, tmin < t < tmax?
fn sun_blocked(o: vec3f, d: vec3f, tmin: f32, tmax: f32) -> bool {
    let inv = 1.0 / select(d, vec3f(1e-9), abs(d) < vec3f(1e-9));
    var stack: array<i32, 32>;
    var sp = 1;
    stack[0] = 0;
    var guard = 0;
    while (sp > 0 && guard < 400) {
        guard += 1;
        sp -= 1;
        let ni = stack[sp];
        let a = bvh_node(ni * 2);
        let b = bvh_node(ni * 2 + 1);
        let ta = (a.xyz - o) * inv;
        let tb = (b.xyz - o) * inv;
        let lo = min(ta, tb);
        let hi = max(ta, tb);
        let enter = max(max(lo.x, lo.y), max(lo.z, 0.0));
        let leave = min(min(hi.x, hi.y), min(hi.z, tmax));
        if (enter > leave) { continue; }
        let count = i32(b.w);
        let first = i32(a.w);
        if (count == 0) {
            if (sp < 30) { stack[sp] = first; stack[sp + 1] = first + 1; sp += 2; }
            continue;
        }
        for (var k = 0; k < count; k += 1) {
            let ti = (first + k) * 3;
            let p0 = bvh_tri(ti).xyz;
            let e1 = bvh_tri(ti + 1).xyz;
            let e2 = bvh_tri(ti + 2).xyz;
            let pv = cross(d, e2);
            let det = dot(e1, pv);
            if (abs(det) < 1e-9) { continue; }
            let idet = 1.0 / det;
            let s = o - p0;
            let uu = dot(s, pv) * idet;
            if (uu < 0.0 || uu > 1.0) { continue; }
            let q = cross(s, e1);
            let vv = dot(d, q) * idet;
            if (vv < 0.0 || uu + vv > 1.0) { continue; }
            let t = dot(e2, q) * idet;
            if (t > tmin && t < tmax) { return true; }
        }
    }
    return false;
}
// One ray per pixel toward a point in the light's disc; the blur makes the soft edge. What was drawn after the
// scenery (characters, creatures, objects) always receives; the scenery itself when sun2.z says so.
fn sun_shadow(p: vec2i, c: vec3f, n: vec3f, dist: f32, pos: vec2f) -> f32 {
    if (u.sun.w <= 0.0 || dist >= u.sun2.w) { return 1.0; }
    let later = is_later(p);
    if (u.sun2.z == 0.0 && !later) { return 1.0; }
    let wn = wide_normal(p, c, dist, n);
    // view space here has z = distance; the camera matrix expects GX view space (z toward the viewer)
    let nv = vec3f(wn.x, wn.y, -wn.z);
    let nw = vec3f(dot(u.cam0.xyz, nv), dot(u.cam1.xyz, nv), dot(u.cam2.xyz, nv));
    var l = u.sun.xyz;
    // A character turned away from the light is left to its own shading, and the shadow fades in with its facing.
    // The scenery takes one strength everywhere: a strength per facet shows the low-polygon mesh, and a facet
    // turned away is in shadow like its neighbours (its ray runs into the scenery behind it).
    var facing = 1.0;
    if (later) {
        facing = smoothstep(0.0, 0.35, dot(nw, l));
        if (facing <= 0.0) { return 1.0; }
    }
    let n2 = fract(52.9829189 * fract(dot(pos + vec2f(191.0, 83.0), vec2f(0.06711056, 0.00583715))));
    let n3 = fract(52.9829189 * fract(dot(pos + vec2f(29.0, 151.0), vec2f(0.06711056, 0.00583715))));
    let up = select(vec3f(0.0, 1.0, 0.0), vec3f(1.0, 0.0, 0.0), abs(l.y) > 0.9);
    let tx = normalize(cross(up, l));
    let ty = cross(l, tx);
    let g = vec4f(c.x, c.y, -c.z, 1.0);
    let wp = vec3f(dot(u.cam0, g), dot(u.cam1, g), dot(u.cam2, g));
    // outside the scenery's own bounds (a sky dome, far backdrops drawn apart from it): nothing to receive
    let lo = bvh_node(0).xyz;
    let hi = bvh_node(1).xyz;
    let pad = (hi - lo) * 0.03 + vec3f(40.0);
    if (any(wp < lo - pad) || any(wp > hi + pad)) { return 1.0; }
    // the scenery ignores what is nearer than 0.8 m along the ray: its own facet and the ones beside it
    let tmin = select(16.0, 0.5, later);
    let count = shadow_samples();
    var blocked = 0.0;
    for (var k = 0; k < count; k += 1) {
        let fk = f32(k);
        let ang = (n2 + fk * 0.61803399) * 6.2831853;
        let rad = sqrt(fract(n3 + fk / f32(count)));
        let lk = normalize(l + (tx * cos(ang) + ty * sin(ang)) * rad * u.sun2.x * shadow_angle_scale());
        if (sun_blocked(wp + nw * 2.0, lk, tmin, u.sun2.y)) { blocked += 1.0; }
    }
    if (blocked == 0.0) { return 1.0; }
    let reach = 1.0 - smoothstep(0.75, 1.0, dist / u.sun2.w);
    return 1.0 - u.sun.w * facing * reach * blocked / f32(count);
}

@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let p = vec2i(pos.xy);
    if (!in_view(p)) { return vec4f(1.0); }
    let dist = dist_at(p);
    let sun_far = select(0.0, u.sun2.w, u.sun.w > 0.0);   // sun shadows reach further than the rest
    if (dist >= max(u.params.z, sun_far)) { return vec4f(1.0); }
    let c = view_pos(p, dist);
    // normal from depth: on each axis the neighbour that is closer in depth (keeps edges clean)
    let dl = dist_at(p - vec2i(1, 0)); let dr = dist_at(p + vec2i(1, 0));
    let dt = dist_at(p - vec2i(0, 1)); let db = dist_at(p + vec2i(0, 1));
    var ex: vec3f;
    if (abs(dr - dist) < abs(dist - dl)) { ex = view_pos(p + vec2i(1, 0), dr) - c; } else { ex = c - view_pos(p - vec2i(1, 0), dl); }
    var ey: vec3f;
    if (abs(db - dist) < abs(dist - dt)) { ey = view_pos(p + vec2i(0, 1), db) - c; } else { ey = c - view_pos(p - vec2i(0, 1), dt); }
    var n = cross(ey, ex);
    let nl = length(n);
    if (nl < 1e-12) { return vec4f(1.0); }
    n = n / nl;
    if (dot(n, c) > 0.0) { n = -n; }   // toward the camera

    let size = vec2f(textureDimensions(depth));
    let noise = fract(52.9829189 * fract(dot(pos.xy, vec2f(0.06711056, 0.00583715))));
    var ao = 1.0;
    let radius = u.params.y;
    // the radius on screen, in pixels
    let rpx = clamp(radius * u.proj.y / dist * 0.5 * (u.view.w - u.view.y) * size.y, 0.0, 96.0);
    if (u.params.x > 0.0 && rpx >= 1.5 && dist < u.params.z) {
        var occ = 0.0;
        for (var i = 0; i < TAPS; i += 1) {
            let r = sqrt((f32(i) + 0.5) / f32(TAPS)) * rpx;
            let a = (f32(i) + noise) * 2.39996;
            let q = p + vec2i(vec2f(cos(a), sin(a)) * r);
            if (!in_view(q)) { continue; }
            let sd = dist_at(q);
            if (sd >= FAR) { continue; }
            let v = view_pos(q, sd) - c;
            let len = length(v);
            if (len < 1e-4) { continue; }
            // how far the sample rises above the surface, fading out at the radius
            occ += max(dot(n, v) / len - 0.12, 0.0) * clamp(1.0 - len * len / (radius * radius), 0.0, 1.0);
        }
        ao = pow(clamp(1.0 - u.params.x * 2.2 * occ / f32(TAPS), 0.0, 1.0), u.params.w);
    }
    var ao_f = 1.0;
    var contact_f = 1.0;
    if (dist < u.params.z) {
        // nothing far away: fog and haze own the distance
        let fade = clamp((dist - u.params.z * 0.6) / (u.params.z * 0.4), 0.0, 1.0);
        ao_f = mix(ao, 1.0, fade);
        var cs = 1.0;
        if (u.caster3.x > 0.5) {   // the casters in a light-space map: the same footprint from any view
            let m = map_shadow(p, c, n, dist, pos.xy);
            cs = m.x;
            if (m.y < 0.999) { cs = mix(contact_shadow(p, c, n, dist, noise, pos.xy), m.x, m.y); }   // outside the map's box
        } else {                   // no map this frame: the screen-space march
            cs = contact_shadow(p, c, n, dist, noise, pos.xy);
        }
        contact_f = mix(cs, 1.0, fade);
    }
    return vec4f(ao_f, contact_f * sun_shadow(p, c, n, dist, pos.xy), 0.0, 1.0);
}
)";

// 4x4 box over the noise pattern, keeping to samples at a similar distance; multiplied onto the picture.
//
// Scene bounce light: what the game drew after its scenery (characters, creatures, objects) takes on the colour and
// brightness of the scenery around it. The scenery's picture was kept when the scenery ended, as a blurred mip chain
// with coverage in alpha (premultiplied, so only real scenery counts, not the empty sky). A wide mip gives the local
// scenery colour, the last mip the whole picture's. The local colour's hue tints the object and its brightness
// against the whole picture's makes the object a little darker or brighter. Scenery pixels are never touched.
// factor_at gives the whole factor; the two entry points below put it on the picture.
constexpr const char* CompositeShader = R"(
@group(0) @binding(2) var occlusion: texture_2d<f32>;
@group(0) @binding(3) var scenery: texture_2d<f32>;
@group(0) @binding(4) var bounce: texture_2d<f32>;          // local scenery colour, smoothed over time
@group(0) @binding(5) var bounce_smp: sampler;
@group(0) @binding(6) var bounce_whole: texture_2d<f32>;    // the whole picture's scenery colour (1x1), smoothed
@group(0) @binding(7) var world_grid: texture_2d<f32>;      // scenery colour per world cell, alpha = confidence
@group(0) @binding(8) var world_whole: texture_2d<f32>;     // the whole grid's colour (1x1), alpha = how much is known
@group(0) @binding(9) var probe_grid: texture_2d<f32>;      // light probes per world cell, alpha = confidence

fn lum(c: vec3f) -> f32 { return dot(c, vec3f(0.299, 0.587, 0.114)); }

// world position of a pixel (view space from depth, then the camera's place in the world)
fn world_pos(p: vec2i, dist: f32) -> vec3f {
    let v = view_pos(p, dist);
    let g = vec4f(v.x, v.y, -v.z, 1.0);
    return vec3f(dot(u.cam0, g), dot(u.cam1, g), dot(u.cam2, g));
}
// scenery colour around a world position: the eight cells around it, weighted by distance and by how sure each
// cell is. rgb premultiplied by the weight, a = the weight found (0 = nothing known there).
fn cells_colour(t: texture_2d<f32>, w: vec3f) -> vec4f {
    let gp = w / u.grid.x - 0.5;
    let base = vec3i(floor(gp));
    let f = gp - floor(gp);
    var sum = vec4f(0.0);
    for (var i = 0; i < 8; i += 1) {
        let o = vec3i(i & 1, (i >> 1) & 1, (i >> 2) & 1);
        let wt = mix(1.0 - f.x, f.x, f32(o.x)) * mix(1.0 - f.y, f.y, f32(o.y)) * mix(1.0 - f.z, f.z, f32(o.z));
        let h = textureLoad(t, cell_texel(base + o), 0);
        sum += vec4f(h.rgb * (h.a * wt), h.a * wt);
    }
    return sum;
}
fn grid_colour(w: vec3f) -> vec4f { return cells_colour(world_grid, w); }
// the light probes' cells (pso_probes.hpp): the same layout, filled by tracing from the walkable floor
fn probe_colour(w: vec3f) -> vec4f { return cells_colour(probe_grid, w); }

fn factor_at(pos: vec4f) -> vec3f {
    let p = vec2i(pos.xy);
    if (!in_view(p)) { return vec3f(1.0); }
    let d = raw_depth(p);
    let dist = dist_of(d);
    if (dist >= FAR) { return vec3f(1.0); }
    let size = vec2i(textureDimensions(occlusion));
    var sum = 0.0;
    var total = 0.0;
    var ssum = 0.0;
    var stotal = 0.0;
    // Occlusion over 6x6. The shadows by quality (rays per pixel x pixels blurred stays about 32-36): Low 6x6 with
    // one ray, Medium 4x4 with two, High 3x3 with four, Ultra 2x2 with eight.
    let level = clamp(i32(u.grid.w + 0.5), 0, 3);
    let slo = select(select(-2, -3, level == 0), -1, level >= 2);
    let shi = select(select(2, 3, level == 0), select(2, 1, level == 3), level >= 2);
    for (var y = -3; y < 3; y += 1) {
        for (var x = -3; x < 3; x += 1) {
            let q = clamp(p + vec2i(x, y), vec2i(0), size - 1);
            let w = max(1.0 - abs(dist_at(q) - dist) / (0.04 * dist + 0.5), 0.0) + 1e-3;
            let o = textureLoad(occlusion, q, 0);
            sum += o.r * w;
            total += w;
            if (x >= slo && x < shi && y >= slo && y < shi) {
                ssum += o.g * w;
                stotal += w;
            }
        }
    }
    var factor = vec3f(sum / total * ssum / stotal);
    if (u.bounce.x > 0.0) {
        let view_mode = u.bounce.w;
        // test views 3 and 4, on every pixel: 3 = a checker of the world cells (it must stay put on the scenery when
        // the camera turns: the camera matrix is right), 4 = the colour the world grid holds there
        if (view_mode > 2.5) {
            let wp = world_pos(p, dist);
            if (view_mode < 3.5) {
                let c = vec3i(floor(wp / u.grid.x));
                return vec3f(select(0.55, 1.0, ((c.x + c.y + c.z) & 1) == 0));
            }
            if (view_mode < 4.5) {
                let gcol = grid_colour(wp);
                return select(vec3f(0.15), gcol.rgb / max(gcol.a, 1e-4), gcol.a > 0.02);
            }
            // 5 = the light probes' colour there (dark where no probe reaches)
            let pcol = probe_colour(wp);
            return select(vec3f(0.15), pcol.rgb / max(pcol.a, 1e-4), pcol.a > 0.02);
        }
        let s = textureLoad(scenery, clamp(p, vec2i(0), size - 1), 0).r;
        if (d > s * 1.0002 + 1e-7) {   // drawn after the scenery
            if (view_mode > 0.5 && view_mode < 1.5) { return vec3f(0.25); }   // test view 1: what counts as drawn later
            let uv = (vec2f(p) + 0.5) / vec2f(size);
            var l = textureSampleLevel(bounce, bounce_smp, uv, 0.0);
            var g = textureSampleLevel(bounce_whole, bounce_smp, vec2f(0.5), 0.0);
            // world anchoring for the whole-picture colour too: the colour of everything the grid remembers, which
            // does not change with the view, takes over from the picture's average as far as the grid has content
            if (u.bounce.z > 0.0) {
                let ww = textureLoad(world_whole, vec2i(0), 0);
                let known_whole = ww.a * u.bounce.z;
                if (known_whole > 0.0) {
                    let sg = select(ww.rgb, g.rgb / max(g.a, 1e-4), g.a > 0.02);
                    g = vec4f(mix(sg, ww.rgb, known_whole), 1.0) * max(g.a, known_whole);
                }
            }
            if (view_mode > 1.5) { return vec3f(l.a, g.a, 0.5 * lum(l.rgb)); }   // test view 2: coverage and colour read
                                                                             // (red local, green whole picture)
            // World anchoring (u.bounce.z): the scenery colour remembered around the object's place in the world
            // takes over from the colour near it on screen, as far as the grid knows that place. It does not
            // change when the camera turns.
            if (u.bounce.z > 0.0 && dist < u.grid.y) {
                let wp = world_pos(p, dist);
                let gcol = grid_colour(wp);
                let known = clamp(gcol.a * 2.0, 0.0, 1.0) * u.bounce.z;
                if (known > 0.0) {
                    let wc = gcol.rgb / max(gcol.a, 1e-4);
                    let sc = select(wc, l.rgb / max(l.a, 1e-4), l.a > 0.05);
                    l = vec4f(mix(sc, wc, known), 1.0);
                }
                // Light probes (u.grid.z): where a probe reaches, its colour - the light arriving there from all
                // around, known before the camera looked - takes over from the remembered and on-screen colours.
                if (u.grid.z > 0.0) {
                    let pcol = probe_colour(wp);
                    let reach = clamp(pcol.a * 2.0, 0.0, 1.0) * u.grid.z;
                    if (reach > 0.0) {
                        let pc = pcol.rgb / max(pcol.a, 1e-4);
                        let before = select(pc, l.rgb / max(l.a, 1e-4), l.a > 0.05);
                        l = vec4f(mix(before, pc, reach), 1.0);
                    }
                }
            }
            if (l.a > 0.05 && g.a > 0.02) {
                let gc = g.rgb / g.a;
                // locality (u.bounce.y): 1 = the scenery near the object, 0 = the whole picture's colour only
                let lc = mix(gc, l.rgb / l.a, u.bounce.y);
                let ll = max(lum(lc), 0.04);
                let gl = max(lum(gc), 0.04);
                let tint = clamp(lc / ll, vec3f(0.6), vec3f(1.6));
                let bright = clamp(sqrt(ll / gl), 0.75, 1.3);
                // little scenery on screen (a stage built from objects): little effect
                let w = u.bounce.x * smoothstep(0.1, 0.4, g.a);
                factor *= mix(vec3f(1.0), tint * bright, w);
            }
        }
    }
    return factor;
}
)";
// The factor can exceed 1 with the bounce light, and an 8-bit target cannot hold that. So it goes on in two exact
// steps: picture *= min(factor, 1), then picture += picture * max(factor - 1, 0). Where the factor is 1 (all the
// scenery when only the bounce light is on) neither step changes a single bit.
constexpr const char* CompositeDarken = R"(
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    return vec4f(min(factor_at(pos), vec3f(1.0)), 1.0);
}
)";
// test aid (PSO_CASTER_DEBUG=1, drawn without blending): world position (x and z, period 128 units) and the raw shadow
// factor per pixel, within 60 units of the camera
constexpr const char* CompositeWorldDebug = R"(
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let p = vec2i(pos.xy);
    let dist = dist_at(p);
    if (!in_view(p) || dist >= 60.0) { return vec4f(0.0, 0.0, 0.0, 1.0); }   // near the camera only: no two places share a colour
    let w = world_pos(p, dist);
    let size = vec2i(textureDimensions(depth));
    let later = raw_depth(p) > textureLoad(scenery, clamp(p, vec2i(0), size - 1), 0).r * 1.0002 + 1e-7;
    return vec4f(fract(w.x / 128.0), fract(w.z / 128.0), select(max(textureLoad(occlusion, p, 0).g, 0.02), 0.0, later), 1.0);
}
)";
constexpr const char* CompositeBrighten = R"(
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    return vec4f(max(factor_at(pos) - vec3f(1.0), vec3f(0.0)), 1.0);
}
)";

// the scenery's picture, quarter size, premultiplied by coverage (depth written = scenery there)
constexpr const char* BounceFirstShader = R"(
@group(0) @binding(0) var depth: texture_depth_2d;
@group(0) @binding(1) var color: texture_2d<f32>;
@group(0) @binding(2) var smp: sampler;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let target_size = vec2f(max(vec2u(1u), textureDimensions(color) / 4u));
    let uv = pos.xy / target_size;
    let c = textureSampleLevel(color, smp, uv, 0.0).rgb;
    let dsize = vec2i(textureDimensions(depth));
    let d = textureLoad(depth, clamp(vec2i(uv * vec2f(dsize)), vec2i(0), dsize - 1), 0);
    let cov = select(0.0, 1.0, d > 1e-7);
    return vec4f(c * cov, cov);
}
)";
// each further mip: half the one before
constexpr const char* BounceDownShader = R"(
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let target_size = vec2f(max(vec2u(1u), textureDimensions(src) / 2u));
    return textureSampleLevel(src, smp, pos.xy / target_size, 0.0);
}
)";

// the depth buffer copied into a plain float texture (no view-space maths, so no uniforms)
// A stage drawn after the characters (Unguis Lapis): scenery depth only where the stage itself wrote depth (nearer
// than the copy taken when it began); elsewhere "nothing" (0, reversed Z), so what was drawn before it counts as later
constexpr const char* DepthCopyStageShader = R"(
@group(0) @binding(0) var depth: texture_depth_2d;
@group(0) @binding(1) var before: texture_2d<f32>;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let d = textureLoad(depth, vec2i(pos.xy), 0);
    let b = textureLoad(before, vec2i(pos.xy), 0).r;
    return vec4f(select(0.0, d, d > b * 1.0002 + 1e-7), 0.0, 0.0, 1.0);
}
)";
// the same for the scenery picture: only the stage's own pixels count
constexpr const char* BounceFirstStageShader = R"(
@group(0) @binding(0) var depth: texture_depth_2d;
@group(0) @binding(1) var color: texture_2d<f32>;
@group(0) @binding(2) var smp: sampler;
@group(0) @binding(3) var before: texture_2d<f32>;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let target_size = vec2f(max(vec2u(1u), textureDimensions(color) / 4u));
    let uv = pos.xy / target_size;
    let c = textureSampleLevel(color, smp, uv, 0.0).rgb;
    let dsize = vec2i(textureDimensions(depth));
    let q = clamp(vec2i(uv * vec2f(dsize)), vec2i(0), dsize - 1);
    let d = textureLoad(depth, q, 0);
    let b = textureLoad(before, q, 0).r;
    let cov = select(0.0, 1.0, d > 1e-7 && d > b * 1.0002 + 1e-7);
    return vec4f(c * cov, cov);
}
)";
constexpr const char* DepthCopyShader = R"(
@group(0) @binding(0) var depth: texture_depth_2d;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    return vec4f(textureLoad(depth, vec2i(pos.xy), 0), 0.0, 0.0, 1.0);
}
)";

// picture = picture * occlusion; destination alpha stays what the game wrote
const wgpu::BlendState MultiplyBlend{
    .color = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::Zero, .dstFactor = wgpu::BlendFactor::Src},
    .alpha = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::Zero, .dstFactor = wgpu::BlendFactor::One},
};

// The two colours the bounce light reads, kept across frames and moved toward this frame's values by a blend
// constant (history = new * k + history * (1 - k)): without it the tint follows every change of what is on screen,
// and turning the camera makes a character's colour flicker (recording bouncelight_flickering).
constexpr const char* BounceHistLocalShader = R"(
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    return textureSampleLevel(src, smp, pos.xy / vec2f(textureDimensions(src)), 0.0);
}
)";
constexpr const char* BounceHistWholeShader = R"(
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main() -> @location(0) vec4f {
    return textureSampleLevel(src, smp, vec2f(0.5), 0.0);
}
)";
// --- The world grid (scene bounce light, world-anchored) ---
// Each frame, at the scenery end, the scenery's picture (a small mip: colour and coverage) is dropped into the grid:
// one point per texel, placed by the vertex shader at the texel of the world cell that scenery pixel lies in, added
// up in a frame texture. A merge pass then moves each cell seen this frame toward its new colour and lets the
// confidence of cells not seen fade slowly, from the previous grid texture into the next (two textures, swapped).
// Cells keep what was seen there, so the colour around a place does not depend on where the camera looks now.
constexpr const char* GridCommon = R"(
struct Grid {
    cam0: vec4f,
    cam1: vec4f,
    cam2: vec4f,
    view: vec4f,     // the 3D viewport (uv)
    proj: vec4f,     // p00, p11, p22, p23
    grid: vec4f,     // cell size, reach from the camera, blend toward a seen cell's new colour (0-1), confidence kept (0-1)
};
const GX: i32 = 64;
const GY: i32 = 16;
const GZ: i32 = 64;
)";
constexpr const char* GridSplatShader = R"(
@group(0) @binding(0) var scenery: texture_2d<f32>;   // depth at the scenery end (full size)
@group(0) @binding(1) var picture: texture_2d<f32>;   // the scenery's picture, small: colour x coverage, coverage
@group(0) @binding(2) var<uniform> g: Grid;
struct VOut {
    @builtin(position) pos: vec4f,
    @location(0) c: vec4f,
};
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> VOut {
    var out: VOut;
    out.pos = vec4f(2.0, 2.0, 2.0, 1.0);   // off the target: nothing drawn
    out.c = vec4f(0.0);
    let dim = textureDimensions(picture);
    let px = vec2i(i32(vi % dim.x), i32(vi / dim.x));
    let c = textureLoad(picture, px, 0);
    if (c.a < 0.5) { return out; }
    let uv = (vec2f(px) + 0.5) / vec2f(dim);
    let dsize = vec2i(textureDimensions(scenery));
    let d = textureLoad(scenery, clamp(vec2i(uv * vec2f(dsize)), vec2i(0), dsize - 1), 0).r;
    if (d <= 1e-7) { return out; }
    let dist = g.proj.w / (g.proj.z - d);
    if (dist > g.grid.y) { return out; }
    let n = (uv - g.view.xy) / max(g.view.zw - g.view.xy, vec2f(1e-6)) * 2.0 - 1.0;
    let v = vec4f(n.x / g.proj.x * dist, -n.y / g.proj.y * dist, -dist, 1.0);
    let w = vec3f(dot(g.cam0, v), dot(g.cam1, v), dot(g.cam2, v));
    let cell = vec3i(floor(w / g.grid.x));
    let wc = vec3i(((cell.x % GX) + GX) % GX, ((cell.y % GY) + GY) % GY, ((cell.z % GZ) + GZ) % GZ);
    let texel = vec2f(f32((wc.z % 8) * GX + wc.x) + 0.5, f32((wc.z / 8) * GY + wc.y) + 0.5);
    let size = vec2f(f32(GX * 8), f32(GY * (GZ / 8)));
    out.pos = vec4f(texel.x / size.x * 2.0 - 1.0, 1.0 - texel.y / size.y * 2.0, 0.0, 1.0);
    out.c = vec4f(c.rgb / c.a, 1.0) * (1.0 / 64.0);   // many points can land in one cell: keep the sum small
    return out;
}
@fragment fn fs_main(in: VOut) -> @location(0) vec4f {
    return in.c;
}
)";
constexpr const char* GridMergeShader = R"(
@group(0) @binding(0) var frame: texture_2d<f32>;   // this frame's sums per cell
@group(0) @binding(1) var prev: texture_2d<f32>;    // the grid so far: colour, confidence
@group(0) @binding(2) var<uniform> g: Grid;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let p = vec2i(pos.xy);
    let f = textureLoad(frame, p, 0);
    let h = textureLoad(prev, p, 0);
    let kept = h.a * g.grid.w;
    if (f.a <= 0.0) { return vec4f(h.rgb, kept); }
    let col = f.rgb / f.a;
    // a cell with nothing worth keeping takes the new colour at once
    let k = select(g.grid.z, 1.0, kept < 0.05);
    return vec4f(mix(h.rgb, col, k), 1.0);
}
)";
// The whole grid's colour in one texel (confidence-weighted, premultiplied; alpha = share of cells known): the
// world-anchored stand-in for the whole picture's colour.
constexpr const char* GridWholeShader = R"(
@group(0) @binding(0) var grid_tex: texture_2d<f32>;
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
@fragment fn fs_main() -> @location(0) vec4f {
    let size = vec2i(textureDimensions(grid_tex));
    var sum = vec4f(0.0);
    for (var y = 0; y < size.y; y += 1) {
        for (var x = 0; x < size.x; x += 1) {
            let h = textureLoad(grid_tex, vec2i(x, y), 0);
            sum += vec4f(h.rgb * h.a, h.a);
        }
    }
    // alpha: the share of cells known, scaled so that a few hundred known cells already count as "known"
    let n = f32(size.x * size.y);
    return vec4f(sum.rgb / max(sum.a, 1e-4), clamp(sum.a / n * 200.0, 0.0, 1.0));
}
)";
const wgpu::BlendState AddBlend{
    .color = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::One, .dstFactor = wgpu::BlendFactor::One},
    .alpha = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::One, .dstFactor = wgpu::BlendFactor::One},
};

const wgpu::BlendState HistoryBlend{
    .color = {.operation = wgpu::BlendOperation::Add,
              .srcFactor = wgpu::BlendFactor::Constant,
              .dstFactor = wgpu::BlendFactor::OneMinusConstant},
    .alpha = {.operation = wgpu::BlendOperation::Add,
              .srcFactor = wgpu::BlendFactor::Constant,
              .dstFactor = wgpu::BlendFactor::OneMinusConstant},
};
// 16-bit float: with a small blend constant an 8-bit history stops short of its target
constexpr auto HistoryFormat = wgpu::TextureFormat::RGBA16Float;

// picture = picture + picture * amount: the part of the bounce light's factor above 1
const wgpu::BlendState Multiply2xBlend{
    .color = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::Dst, .dstFactor = wgpu::BlendFactor::One},
    .alpha = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::Zero, .dstFactor = wgpu::BlendFactor::One},
};
constexpr auto BounceFormat = wgpu::TextureFormat::RGBA8Unorm;

wgpu::RenderPipeline g_occlusion;
wgpu::RenderPipeline g_composite;
wgpu::RenderPipeline g_composite2x;
wgpu::RenderPipeline g_depthCopy;
wgpu::RenderPipeline g_bounceFirst;
wgpu::RenderPipeline g_depthCopyStage, g_bounceFirstStage;   // stage drawn after the characters (Unguis Lapis)
wgpu::TextureView g_preStageView;                          // the depth when that stage began
uint32_t g_stageSamples = 0;
wgpu::RenderPipeline g_bounceDown;
wgpu::Sampler g_linear;
wgpu::Texture g_bounceTex;
wgpu::TextureView g_bounceView;
std::vector<wgpu::TextureView> g_bounceMips;
wgpu::Extent3D g_bounceSize{};
uint32_t g_bounceSamples = 0;
uint32_t g_bounceLocalMip = 0, g_bounceWholeMip = 0;
wgpu::RenderPipeline g_histLocal;
wgpu::RenderPipeline g_histWhole;
wgpu::TextureView g_histLocalView;   // the local mip's size
wgpu::TextureView g_histWholeView;   // 1x1
bool g_histValid = false;
std::chrono::steady_clock::time_point g_histTime;
// the world grid: this frame's sums, and the grid itself in two textures (read one, write the other)
constexpr uint32_t GridW = 64 * 8, GridH = 16 * 8;
constexpr float GridCell = 40.f;     // game units (2 m)
constexpr float GridReach = 1100.f;  // scenery farther from the camera is not stored or looked up (the grid wraps
                                     // every 64 cells = 2560 units)
constexpr double GridMemory = 20.0;  // seconds a cell not seen keeps most of its confidence
// a camera cut, between two scenery snapshots: the eye moved more than CutMove game units (6 m), or the view axis turned
// more than ~35 degrees. Ordinary play (C-stick turns, the follow camera) stays well below both in one frame.
constexpr float CutMove = 120.f;
constexpr float CutTurnCos = 0.82f;
wgpu::RenderPipeline g_gridSplat;
wgpu::RenderPipeline g_gridMerge;
wgpu::RenderPipeline g_gridWhole;
wgpu::TextureView g_gridWholeView;   // 1x1: the whole grid's colour (not premultiplied), alpha = how much is known
wgpu::Texture g_probeTex;            // the light probes' cells, same layout as the grid (uploaded from pso_probes)
wgpu::TextureView g_probeView;
uint64_t g_probeGeneration = ~0ull;
// sun shadows: the scenery BVH as float textures (uploaded from pso_probes when a new build is ready)
constexpr uint32_t BvhTexH = 512;
wgpu::Texture g_bvhNodesTex, g_bvhTrisTex;
wgpu::TextureView g_bvhNodesView, g_bvhTrisView;
uint64_t g_bvhGeneration = ~0ull;
uint32_t g_bvhNodes = 0, g_bvhTris = 0;
wgpu::Buffer g_gridUniforms;
wgpu::TextureView g_gridFrameView;
wgpu::TextureView g_gridView[2];
int g_gridCurrent = 0;
bool g_gridValid = false;
uint32_t g_gridKey = 0;
std::chrono::steady_clock::time_point g_gridTime;

wgpu::TextureView make_target(const char* label, wgpu::TextureFormat format, wgpu::Extent3D size);
// Contact shadows, light-space caster map (gx/pso_caster_map.hpp): the depth of the caster pass (what the game drew
// after its scenery, drawn again along the scene light; command_processor.cpp pso_caster_flush), copied when that pass
// ends. Render side: the map's matrix arrives through an encoder task pushed right after that copy, so it always
// belongs to the map in the texture.
wgpu::Texture g_casterTex;
wgpu::TextureView g_casterView;
wgpu::TextureView g_casterDummy;   // bound while there is no map
uint32_t g_casterSize = 0;
float g_casterW2L[12] = {};
float g_casterTexel = 0.f, g_casterRange = 0.f;
bool g_casterFresh = false;
EncoderTaskId g_casterTask = InvalidEncoderTask;
struct CasterPayload { float w2l[12]; float texel; float range; uint32_t size; };
void run_caster_task(const EncoderTaskContext&, const wgpu::CommandEncoder&, const void* payload, size_t payloadSize, void*) {
  CasterPayload c{};
  if (!payload || payloadSize != sizeof c) return;
  std::memcpy(&c, payload, sizeof c);
  std::memcpy(g_casterW2L, c.w2l, sizeof g_casterW2L);
  g_casterTexel = c.texel;
  g_casterRange = c.range;
  g_casterFresh = c.size == g_casterSize && g_casterView;
}
void ensure_grid() {
  if (g_gridView[0]) return;
  const wgpu::Extent3D size{GridW, GridH, 1};
  g_gridFrameView = make_target("World grid, frame", HistoryFormat, size);
  g_gridView[0] = make_target("World grid A", HistoryFormat, size);
  g_gridView[1] = make_target("World grid B", HistoryFormat, size);
  g_gridWholeView = make_target("World grid, whole", HistoryFormat, {1, 1, 1});
  const wgpu::TextureDescriptor probeDescriptor{
      .label = "Light probe cells",
      .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
      .dimension = wgpu::TextureDimension::e2D,
      .size = size,
      .format = wgpu::TextureFormat::RGBA8Unorm,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  g_probeTex = g_device.CreateTexture(&probeDescriptor);
  g_probeView = g_probeTex.CreateView();
  g_probeGeneration = ~0ull;   // the first result, even an empty one, is uploaded
  const wgpu::TextureDescriptor bvhDescriptor{
      .label = "Scenery BVH",
      .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
      .dimension = wgpu::TextureDimension::e2D,
      .size = {gx::pso_probes::BvhTexW, BvhTexH, 1},
      .format = wgpu::TextureFormat::RGBA32Float,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  g_bvhNodesTex = g_device.CreateTexture(&bvhDescriptor);
  g_bvhTrisTex = g_device.CreateTexture(&bvhDescriptor);
  g_bvhNodesView = g_bvhNodesTex.CreateView();
  g_bvhTrisView = g_bvhTrisTex.CreateView();
  g_bvhGeneration = ~0ull;
  g_bvhNodes = g_bvhTris = 0;
  const wgpu::BufferDescriptor bufferDescriptor{
      .label = "World grid uniforms",
      .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
      .size = 96,
  };
  g_gridUniforms = g_device.CreateBuffer(&bufferDescriptor);
  g_gridValid = false;
}
wgpu::Buffer g_uniforms;
wgpu::TextureView g_aoView;
wgpu::TextureView g_sceneryView;
wgpu::Extent3D g_size{};
wgpu::Extent3D g_scenerySize{};
uint32_t g_samples = 0;
uint32_t g_copySamples = 0;

wgpu::RenderPipeline make_pipeline(const char* label, const std::string& source, wgpu::TextureFormat format,
                                   const wgpu::BlendState* blend, uint32_t targetSamples, uint32_t depthSamples,
                                   wgpu::PrimitiveTopology topology = wgpu::PrimitiveTopology::TriangleList) {
  std::string code = source;
  if (depthSamples > 1) {
    constexpr std::string_view depthType = "texture_depth_2d";
    code.replace(code.find(depthType), depthType.size(), "texture_depth_multisampled_2d");
  }
  const wgpu::ShaderSourceWGSL wgsl{wgpu::ShaderSourceWGSL::Init{.code = code.c_str()}};
  const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &wgsl, .label = label};
  const auto module = g_device.CreateShaderModule(&moduleDescriptor);
  const wgpu::ColorTargetState target{
      .format = format,
      .blend = blend,
      // onto the picture: its alpha stays what the game wrote. The colour history keeps coverage in alpha.
      .writeMask = blend && blend != &HistoryBlend && blend != &AddBlend
                       ? wgpu::ColorWriteMask::Red | wgpu::ColorWriteMask::Green | wgpu::ColorWriteMask::Blue
                       : wgpu::ColorWriteMask::All,
  };
  const wgpu::FragmentState fragmentState{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
  const wgpu::RenderPipelineDescriptor descriptor{
      .label = label,
      .vertex = {.module = module, .entryPoint = "vs_main"},
      .primitive = {.topology = topology},
      .multisample = {.count = targetSamples},
      .fragment = &fragmentState,
  };
  return g_device.CreateRenderPipeline(&descriptor);
}

wgpu::TextureView make_target(const char* label, wgpu::TextureFormat format, wgpu::Extent3D size) {
  const wgpu::TextureDescriptor descriptor{
      .label = label,
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
      .dimension = wgpu::TextureDimension::e2D,
      .size = {size.width, size.height, 1},
      .format = format,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  return g_device.CreateTexture(&descriptor).CreateView();
}

// --- GPU time of the lighting passes (a measuring aid: PSO_LIGHT_GPU_TIME=1, or the Render tab) ---
// Wall-clock comparisons could not show it (the test runs are CPU-bound). Every pass drawn by draw() writes a begin
// and an end timestamp; at the end of run_ao they are resolved and copied to a readback buffer, read a frame or two
// later. The sum of the passes' own times is the cost. Needs the device's timestamp-query feature.
constexpr uint32_t TimedPasses = 40;
std::atomic<bool> g_timeWanted{false};
std::atomic<float> g_timeMs{-1.f};   // smoothed over about 20 frames; -1 = nothing measured
wgpu::QuerySet g_timeSet;
wgpu::Buffer g_timeResolve;
struct TimeSlot {
  wgpu::Buffer buffer;
  uint32_t passes = 0;
  std::atomic<int> state{0};   // 0 free, 1 copy recorded (its frame is submitted by the next one), 2 mapping, 3 mapped, 4 failed
};
std::array<TimeSlot, 4> g_timeSlots;
uint32_t g_timePass = 0;   // passes timed so far in this frame
wgpu::PassTimestampWrites g_timeWrites;

bool time_on() {
  static const bool env = std::getenv("PSO_LIGHT_GPU_TIME") != nullptr;
  if (!env && !g_timeWanted.load(std::memory_order_relaxed)) return false;
  if (g_timeSet) return true;
  static int supported = -1;
  if (supported < 0) supported = g_device.HasFeature(wgpu::FeatureName::TimestampQuery) ? 1 : 0;
  if (!supported) return false;
  const wgpu::QuerySetDescriptor setDescriptor{.label = "Lighting pass times", .type = wgpu::QueryType::Timestamp, .count = TimedPasses * 2};
  g_timeSet = g_device.CreateQuerySet(&setDescriptor);
  const wgpu::BufferDescriptor resolveDescriptor{
      .label = "Lighting pass times, resolved",
      .usage = wgpu::BufferUsage::QueryResolve | wgpu::BufferUsage::CopySrc,
      .size = TimedPasses * 16,
  };
  g_timeResolve = g_device.CreateBuffer(&resolveDescriptor);
  for (auto& slot : g_timeSlots) {
    const wgpu::BufferDescriptor readDescriptor{
        .label = "Lighting pass times, readback",
        .usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst,
        .size = TimedPasses * 16,
    };
    slot.buffer = g_device.CreateBuffer(&readDescriptor);
    slot.state = 0;
  }
  return true;
}

// once a frame, after the last lighting pass
void time_frame(const wgpu::CommandEncoder& cmd) {
  if (!g_timeSet) return;
  static double sumMs = 0.0;
  static uint32_t frames = 0, passes = 0;
  for (auto& slot : g_timeSlots) {
    const int state = slot.state.load();
    if (state == 1) {
      slot.state = 2;
      slot.buffer.MapAsync(wgpu::MapMode::Read, 0, slot.passes * 16, wgpu::CallbackMode::AllowSpontaneous,
                           [&slot](wgpu::MapAsyncStatus status, wgpu::StringView) {
                             slot.state = status == wgpu::MapAsyncStatus::Success ? 3 : 4;
                           });
    } else if (state == 3) {
      double ns = 0.0;
      if (const auto* ts = static_cast<const uint64_t*>(slot.buffer.GetConstMappedRange(0, slot.passes * 16))) {
        for (uint32_t i = 0; i < slot.passes; ++i)
          if (ts[i * 2 + 1] > ts[i * 2] && ts[i * 2 + 1] - ts[i * 2] < 1'000'000'000ull) ns += double(ts[i * 2 + 1] - ts[i * 2]);
      }
      slot.buffer.Unmap();
      slot.state = 0;
      const float ms = float(ns / 1e6);
      const float old = g_timeMs.load();
      g_timeMs = old < 0.f ? ms : old * 0.95f + ms * 0.05f;
      sumMs += ms;
      passes = slot.passes;
      if (++frames == 120) {
        if (std::getenv("PSO_LIGHT_GPU_TIME")) {
          std::fprintf(stdout, "  [light-gpu] %.3f ms per frame over 120 frames (%u passes)\n", sumMs / 120.0, passes);
          std::fflush(stdout);
        }
        sumMs = 0.0;
        frames = 0;
      }
    } else if (state == 4) {
      slot.state = 0;
    }
  }
  if (g_timePass == 0) return;
  for (auto& slot : g_timeSlots) {
    if (slot.state.load() != 0) continue;
    cmd.ResolveQuerySet(g_timeSet, 0, g_timePass * 2, g_timeResolve, 0);
    cmd.CopyBufferToBuffer(g_timeResolve, 0, slot.buffer, 0, g_timePass * 16);
    slot.passes = g_timePass;
    slot.state = 1;
    break;
  }
  g_timePass = 0;
}

void draw(const wgpu::CommandEncoder& cmd, const wgpu::RenderPipeline& pipeline, const std::vector<wgpu::BindGroupEntry>& entries,
          const wgpu::TextureView& target, const wgpu::TextureView& resolve, wgpu::LoadOp load, double constant = 1.0,
          uint32_t vertices = 3, double clear = 1.0) {
  const wgpu::BindGroupDescriptor bindGroupDescriptor{
      .layout = pipeline.GetBindGroupLayout(0),
      .entryCount = entries.size(),
      .entries = entries.data(),
  };
  const auto bindGroup = g_device.CreateBindGroup(&bindGroupDescriptor);
  const wgpu::RenderPassColorAttachment attachment{
      .view = target,
      .resolveTarget = resolve,
      .loadOp = load,
      .storeOp = wgpu::StoreOp::Store,
      .clearValue = {clear, clear, clear, clear},
  };
  const wgpu::PassTimestampWrites* times = nullptr;
  if (time_on() && g_timePass < TimedPasses) {
    g_timeWrites = {.querySet = g_timeSet, .beginningOfPassWriteIndex = g_timePass * 2, .endOfPassWriteIndex = g_timePass * 2 + 1};
    times = &g_timeWrites;
    ++g_timePass;
  }
  const wgpu::RenderPassDescriptor passDescriptor{
      .label = "AO Pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
      .timestampWrites = times,
  };
  const auto pass = cmd.BeginRenderPass(&passDescriptor);
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, bindGroup);
  const wgpu::Color blend{constant, constant, constant, constant};
  pass.SetBlendConstant(&blend);
  pass.Draw(vertices);
  pass.End();
}

void ensure_scenery_target() {
  const auto& frameBuffer = webgpu::g_frameBuffer;
  if (!g_sceneryView || g_scenerySize.width != frameBuffer.size.width || g_scenerySize.height != frameBuffer.size.height) {
    g_sceneryView = make_target("Scenery depth", DepthCopyFormat, frameBuffer.size);
    g_scenerySize = frameBuffer.size;
  }
}
void ensure_sampler() {
  if (g_linear) return;
  const wgpu::SamplerDescriptor samplerDescriptor{
      .label = "Bounce sampler",
      .addressModeU = wgpu::AddressMode::ClampToEdge,
      .addressModeV = wgpu::AddressMode::ClampToEdge,
      .magFilter = wgpu::FilterMode::Linear,
      .minFilter = wgpu::FilterMode::Linear,
      .mipmapFilter = wgpu::MipmapFilterMode::Linear,
  };
  g_linear = g_device.CreateSampler(&samplerDescriptor);
}
// the mip chain for the scenery's picture: quarter size down to a few pixels
void ensure_bounce_target() {
  const auto& frameBuffer = webgpu::g_frameBuffer;
  if (g_bounceTex && g_bounceSize.width == frameBuffer.size.width && g_bounceSize.height == frameBuffer.size.height) return;
  const uint32_t w = std::max(frameBuffer.size.width / 4, 1u), h = std::max(frameBuffer.size.height / 4, 1u);
  uint32_t mips = 1;
  while ((std::max(w, h) >> mips) >= 2) ++mips;
  const wgpu::TextureDescriptor descriptor{
      .label = "Scenery picture",
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
      .dimension = wgpu::TextureDimension::e2D,
      .size = {w, h, 1},
      .format = BounceFormat,
      .mipLevelCount = mips,
      .sampleCount = 1,
  };
  g_bounceTex = g_device.CreateTexture(&descriptor);
  g_bounceView = g_bounceTex.CreateView();
  g_bounceMips.clear();
  for (uint32_t i = 0; i < mips; ++i) {
    const wgpu::TextureViewDescriptor view{.baseMipLevel = i, .mipLevelCount = 1};
    g_bounceMips.push_back(g_bounceTex.CreateView(&view));
  }
  g_bounceSize = frameBuffer.size;
  // local: a mip about 6 texels wide (each texel a sixth of the picture; it was a twelfth, which followed single
  // coloured objects passing behind a character as the camera turned); whole picture: the last mip
  uint32_t local = 0;
  while ((w >> (local + 1)) >= 6) ++local;
  g_bounceLocalMip = std::min(local, mips - 1);
  g_bounceWholeMip = mips - 1;
  // the histories the composite reads: the local mip's size, and one texel for the whole picture
  const auto history = [](const char* label, uint32_t hw, uint32_t hh) {
    const wgpu::TextureDescriptor d{
        .label = label,
        .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
        .dimension = wgpu::TextureDimension::e2D,
        .size = {hw, hh, 1},
        .format = HistoryFormat,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    return g_device.CreateTexture(&d).CreateView();
  };
  g_histLocalView = history("Scenery colour, local", std::max(w >> g_bounceLocalMip, 1u), std::max(h >> g_bounceLocalMip, 1u));
  g_histWholeView = history("Scenery colour, whole", 1, 1);
  g_histValid = false;
}
} // namespace

// the texture the caster pass's depth is copied into (recording thread, command_processor.cpp pso_caster_flush)
wgpu::TextureView caster_target(uint32_t size) {
  if (!g_casterView || g_casterSize != size) {
    const wgpu::TextureDescriptor descriptor{
        .label = "Contact shadow caster map",
        .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
        .dimension = wgpu::TextureDimension::e2D,
        .size = {size, size, 1},
        .format = DepthCopyFormat,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    g_casterTex = g_device.CreateTexture(&descriptor);
    g_casterView = g_casterTex.CreateView();
    g_casterSize = size;
  }
  return g_casterView;
}
// after the copy: the map's world -> light matrix, for the contact shadows of this frame
void note_caster_map(const float w2l[12], float texel, float range, uint32_t size) {
  if (g_casterTask == InvalidEncoderTask)
    g_casterTask = register_encoder_task_type({.label = "Contact shadow caster map", .callback = run_caster_task});
  CasterPayload c{};
  std::memcpy(c.w2l, w2l, sizeof c.w2l);
  c.texel = texel;
  c.range = range;
  c.size = size;
  detail::push_encoder_task_in_fifo(g_casterTask, &c, sizeof c);
}

// The scenery has just ended (encoder task pushed from the scenery-end marker): keep its depth, and for the bounce
// light its picture as a blurred mip chain.
// cam: the camera-to-world matrix (three rows of four); view, proj: the scene's viewport and projection as for
// run_ao; key: changes when the game shows another map (the world grid starts over)
// the depth as it is when a stage-component scope begins (note_stage_prop_begin)
void pre_stage_depth(const wgpu::CommandEncoder& cmd) {
  const auto samples = webgpu::g_graphicsConfig.msaaSamples;
  if (!g_depthCopy || g_copySamples != samples) {
    g_depthCopy = make_pipeline("Scenery depth copy", DepthCopyShader, DepthCopyFormat, nullptr, 1, samples);
    g_copySamples = samples;
  }
  const auto& frameBuffer = webgpu::g_frameBuffer;
  ensure_scenery_target();   // keeps g_scenerySize current; the pre-stage copy has the same size
  static wgpu::Extent3D size{};
  if (!g_preStageView || size.width != frameBuffer.size.width || size.height != frameBuffer.size.height) {
    g_preStageView = make_target("Depth before the stage", DepthCopyFormat, frameBuffer.size);
    size = frameBuffer.size;
  }
  draw(cmd, g_depthCopy, {wgpu::BindGroupEntry{.binding = 0, .textureView = webgpu::g_depthBuffer.view}}, g_preStageView, {},
       wgpu::LoadOp::Clear);
}

void snapshot_scenery(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, bool picture, float responseTime,
                      const float cam[12], const float view[4], const float proj[4], uint32_t key, bool stageMask) {
  g_casterFresh = false;   // a caster map belongs to the scenery snapshot it follows; an older one is not reused
  const auto samples = webgpu::g_graphicsConfig.msaaSamples;
  if (!g_depthCopy || g_copySamples != samples) {
    g_depthCopy = make_pipeline("Scenery depth copy", DepthCopyShader, DepthCopyFormat, nullptr, 1, samples);
    g_copySamples = samples;
  }
  stageMask = stageMask && g_preStageView;
  if (stageMask && (!g_depthCopyStage || g_stageSamples != samples)) {
    g_depthCopyStage = make_pipeline("Scenery depth copy, stage", DepthCopyStageShader, DepthCopyFormat, nullptr, 1, samples);
    g_bounceFirstStage = make_pipeline("Scenery picture, stage", BounceFirstStageShader, BounceFormat, nullptr, 1, samples);
    g_stageSamples = samples;
  }
  ensure_scenery_target();
  if (stageMask) {
    draw(cmd, g_depthCopyStage,
         {wgpu::BindGroupEntry{.binding = 0, .textureView = webgpu::g_depthBuffer.view},
          wgpu::BindGroupEntry{.binding = 1, .textureView = g_preStageView}},
         g_sceneryView, {}, wgpu::LoadOp::Clear);
  } else {
    draw(cmd, g_depthCopy, {wgpu::BindGroupEntry{.binding = 0, .textureView = webgpu::g_depthBuffer.view}}, g_sceneryView, {},
         wgpu::LoadOp::Clear);
  }
  if (!picture) return;
  if (!g_bounceFirst || g_bounceSamples != samples) {
    g_bounceFirst = make_pipeline("Scenery picture", BounceFirstShader, BounceFormat, nullptr, 1, samples);
    g_bounceDown = make_pipeline("Scenery picture mip", BounceDownShader, BounceFormat, nullptr, 1, 1);
    g_bounceSamples = samples;
  }
  ensure_sampler();
  ensure_bounce_target();
  if (stageMask) {
    draw(cmd, g_bounceFirstStage,
         {wgpu::BindGroupEntry{.binding = 0, .textureView = webgpu::g_depthBuffer.view},
          wgpu::BindGroupEntry{.binding = 1, .textureView = webgpu::present_source().view},
          wgpu::BindGroupEntry{.binding = 2, .sampler = g_linear},
          wgpu::BindGroupEntry{.binding = 3, .textureView = g_preStageView}},
         g_bounceMips[0], {}, wgpu::LoadOp::Clear);
  } else {
    draw(cmd, g_bounceFirst,
         {wgpu::BindGroupEntry{.binding = 0, .textureView = webgpu::g_depthBuffer.view},
          wgpu::BindGroupEntry{.binding = 1, .textureView = webgpu::present_source().view},
          wgpu::BindGroupEntry{.binding = 2, .sampler = g_linear}},
         g_bounceMips[0], {}, wgpu::LoadOp::Clear);
  }
  for (size_t i = 1; i < g_bounceMips.size(); ++i) {
    draw(cmd, g_bounceDown,
         {wgpu::BindGroupEntry{.binding = 0, .textureView = g_bounceMips[i - 1]}, wgpu::BindGroupEntry{.binding = 1, .sampler = g_linear}},
         g_bounceMips[i], {}, wgpu::LoadOp::Clear);
  }
  // Move the two histories toward this frame's colours. By real time, not frames, so it is the same at any
  // framerate; a first frame, a new size or a pause (a scene change, a loading screen) takes the new colours at once.
  if (!g_histLocal) {
    g_histLocal = make_pipeline("Scenery colour history", BounceHistLocalShader, HistoryFormat, &HistoryBlend, 1, 1);
    g_histWhole = make_pipeline("Scenery colour history, whole", BounceHistWholeShader, HistoryFormat, &HistoryBlend, 1, 1);
  }
  const auto now = std::chrono::steady_clock::now();
  const double seconds = std::chrono::duration<double>(now - g_histTime).count();
  g_histTime = now;
  // A camera cut (a cutscene switching shots: the eye jumps or the view turns far in one frame) shows another place:
  // the old colours say nothing about it, and easing over from them made the tint (and its darkening) arrive 2-3 s
  // after each cut of a battle's opening cutscene (play_1124_070810.q1). Ordinary camera moves stay smoothed.
  bool cut = false;
  {
    static float last[12];
    static bool haveLast = false;
    bool finite = true;
    for (int i = 0; i < 12; ++i) finite = finite && std::isfinite(cam[i]);
    if (finite) {
      const float dx = cam[3] - last[3], dy = cam[7] - last[7], dz = cam[11] - last[11];
      const float turn = cam[2] * last[2] + cam[6] * last[6] + cam[10] * last[10];   // view axes (third column)
      cut = haveLast && (dx * dx + dy * dy + dz * dz > CutMove * CutMove || turn < CutTurnCos);
      static const bool trace = std::getenv("PSO_FRAME_TRACE") != nullptr;   // test aid
      if (trace) {
        std::fprintf(stdout, "  [bounce] camera moved %.1f, view turn cos %.3f%s\n", std::sqrt(dx * dx + dy * dy + dz * dz), turn,
                     cut ? " - CUT" : "");
        std::fflush(stdout);
      }
      std::copy(cam, cam + 12, last);
      haveLast = true;
    }
  }
  const bool jump = !g_histValid || seconds > 0.5 || responseTime <= 0.01f || cut;
  const double k = jump ? 1.0 : 1.0 - std::exp(-seconds / responseTime);
  g_histValid = true;
  draw(cmd, g_histLocal,
       {wgpu::BindGroupEntry{.binding = 0, .textureView = g_bounceMips[g_bounceLocalMip]},
        wgpu::BindGroupEntry{.binding = 1, .sampler = g_linear}},
       g_histLocalView, {}, wgpu::LoadOp::Load, k);
  draw(cmd, g_histWhole,
       {wgpu::BindGroupEntry{.binding = 0, .textureView = g_bounceMips[g_bounceWholeMip]},
        wgpu::BindGroupEntry{.binding = 1, .sampler = g_linear}},
       g_histWholeView, {}, wgpu::LoadOp::Load, k);

  // The world grid: needs a perspective scene and a camera matrix (a rotation with the eye in the last column; all
  // zero or not finite before a camera exists).
  ensure_grid();
  bool camOk = proj[0] != 0.f && proj[1] != 0.f && proj[3] != 0.f && view[0] < view[2] && view[1] < view[3];
  float axes = 0.f;
  for (int i = 0; i < 12; ++i) {
    camOk = camOk && std::isfinite(cam[i]);
    if (i % 4 != 3) axes += cam[i] * cam[i];
  }
  camOk = camOk && axes > 2.5f && axes < 3.5f;   // three unit axes
  if (!camOk) return;
  if (!g_gridSplat) {
    g_gridSplat = make_pipeline("World grid splat", std::string{GridCommon} + GridSplatShader, HistoryFormat, &AddBlend, 1, 1,
                                wgpu::PrimitiveTopology::PointList);
    g_gridMerge = make_pipeline("World grid merge", std::string{GridCommon} + GridMergeShader, HistoryFormat, nullptr, 1, 1);
    g_gridWhole = make_pipeline("World grid whole", GridWholeShader, HistoryFormat, nullptr, 1, 1);
  }
  const double gridSeconds = std::chrono::duration<double>(now - g_gridTime).count();
  g_gridTime = now;
  const bool restart = !g_gridValid || key != g_gridKey;   // first use or another map: forget everything
  g_gridValid = true;
  g_gridKey = key;
  const double dt = std::min(gridSeconds, 0.5);
  // on a camera cut the cells in view take this frame's colour at once (the rest keep what they remember)
  const float blend = responseTime <= 0.01f || cut ? 1.f : static_cast<float>(1.0 - std::exp(-dt / responseTime));
  const float keep = restart ? 0.f : static_cast<float>(std::exp(-dt / GridMemory));
  const std::array<float, 24> grid{cam[0], cam[1], cam[2], cam[3], cam[4], cam[5], cam[6], cam[7], cam[8], cam[9], cam[10], cam[11],
                                   view[0], view[1], view[2], view[3], proj[0], proj[1], proj[2], proj[3],
                                   GridCell, GridReach, blend, keep};
  queue.WriteBuffer(g_gridUniforms, 0, grid.data(), sizeof(grid));
  // the scenery's picture at about 160 texels wide: one point each
  uint32_t level = 0;
  const uint32_t baseW = std::max(g_bounceSize.width / 4, 1u), baseH = std::max(g_bounceSize.height / 4, 1u);
  while (level + 1 < g_bounceMips.size() && (baseW >> level) > 192) ++level;
  const uint32_t points = std::max(baseW >> level, 1u) * std::max(baseH >> level, 1u);
  draw(cmd, g_gridSplat,
       {wgpu::BindGroupEntry{.binding = 0, .textureView = g_sceneryView},
        wgpu::BindGroupEntry{.binding = 1, .textureView = g_bounceMips[level]},
        wgpu::BindGroupEntry{.binding = 2, .buffer = g_gridUniforms}},
       g_gridFrameView, {}, wgpu::LoadOp::Clear, 1.0, points, 0.0);
  draw(cmd, g_gridMerge,
       {wgpu::BindGroupEntry{.binding = 0, .textureView = g_gridFrameView},
        wgpu::BindGroupEntry{.binding = 1, .textureView = g_gridView[g_gridCurrent]},
        wgpu::BindGroupEntry{.binding = 2, .buffer = g_gridUniforms}},
       g_gridView[1 - g_gridCurrent], {}, wgpu::LoadOp::Clear, 1.0, 3, 0.0);
  g_gridCurrent = 1 - g_gridCurrent;
  draw(cmd, g_gridWhole, {wgpu::BindGroupEntry{.binding = 0, .textureView = g_gridView[g_gridCurrent]}}, g_gridWholeView, {},
       wgpu::LoadOp::Clear, 1.0, 3, 0.0);
}

// view: the 3D viewport (render-target uv); proj: p00, p11, p22, p23 of the frame's world projection; light: unit
// direction to the scene light in GX view space, light[3] != 0 when one was seen; sceneryDepth: the copy above was
// taken this frame
void run_ao(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, const AuroraPsoAo& params,
            const AuroraPsoContactShadow& shadow, const AuroraPsoBounce& bounce, const float view[4], const float proj[4],
            const float light[4], bool sceneryDepth, bool sceneryPicture, const float cam[12], const AuroraPsoSunShadow& sun,
            const float sunDir[4]) {
  // a perspective projection only: p00, p11 and p23 are never 0 there
  if (proj[0] == 0.f || proj[1] == 0.f || proj[3] == 0.f || view[0] >= view[2] || view[1] >= view[3]) return;
  const bool shadows = shadow.strength > 0.f && sceneryDepth && light[3] != 0.f;
  const bool bouncing = bounce.strength > 0.f && sceneryDepth && sceneryPicture && g_bounceTex;
  const bool sunWanted = sun.strength > 0.f && sceneryDepth && sunDir[3] != 0.f;
  if (params.strength <= 0.f && !shadows && !bouncing && !sunWanted) return;
  const auto samples = webgpu::g_graphicsConfig.msaaSamples;
  const auto& frameBuffer = webgpu::g_frameBuffer;
  if (!g_occlusion || g_samples != samples) {
    g_occlusion = make_pipeline("AO occlusion", std::string{Common} + OcclusionShader, AoFormat, nullptr, 1, samples);
    g_composite = make_pipeline("AO composite", std::string{Common} + CompositeShader + CompositeDarken, frameBuffer.format,
                                &MultiplyBlend, samples, samples);
    g_composite2x = make_pipeline("AO composite brighten", std::string{Common} + CompositeShader + CompositeBrighten,
                                  frameBuffer.format, &Multiply2xBlend, samples, samples);
    g_samples = samples;
    if (!g_uniforms) {
      const wgpu::BufferDescriptor bufferDescriptor{
          .label = "AO uniforms",
          .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
          .size = 256,
      };
      g_uniforms = g_device.CreateBuffer(&bufferDescriptor);
    }
  }
  ensure_sampler();
  ensure_bounce_target();   // bound even when unused this frame (bounce strength 0 then)
  ensure_grid();
  // the light probes' cells, when the tracing thread has a newer result (pso_probes.hpp)
  {
    static std::vector<uint8_t> cells;
    if (gx::pso_probes::take_result(g_probeGeneration, cells) && cells.size() == size_t(GridW) * GridH * 4) {
      const wgpu::TexelCopyTextureInfo dst{.texture = g_probeTex};
      const wgpu::TexelCopyBufferLayout layout{.bytesPerRow = GridW * 4, .rowsPerImage = GridH};
      const wgpu::Extent3D extent{GridW, GridH, 1};
      queue.WriteTexture(&dst, cells.data(), cells.size(), &layout, &extent);
    }
  }
  // the scenery BVH for the sun shadows, when the build thread has a newer one
  {
    static std::vector<float> nodes, tris;
    uint32_t nodeCount = 0, triCount = 0;
    if (gx::pso_probes::take_bvh(g_bvhGeneration, nodes, tris, nodeCount, triCount)) {
      const auto upload = [&](const wgpu::Texture& texture, std::vector<float>& data, uint32_t texels) {
        if (texels == 0) return;
        const uint32_t rows = (texels + gx::pso_probes::BvhTexW - 1) / gx::pso_probes::BvhTexW;
        data.resize(size_t(rows) * gx::pso_probes::BvhTexW * 4, 0.f);
        const wgpu::TexelCopyTextureInfo dst{.texture = texture};
        const wgpu::TexelCopyBufferLayout layout{.bytesPerRow = gx::pso_probes::BvhTexW * 16, .rowsPerImage = rows};
        const wgpu::Extent3D extent{gx::pso_probes::BvhTexW, rows, 1};
        queue.WriteTexture(&dst, data.data(), data.size() * sizeof(float), &layout, &extent);
      };
      const bool fits = nodeCount * 2 <= gx::pso_probes::BvhTexW * BvhTexH && triCount * 3 <= gx::pso_probes::BvhTexW * BvhTexH;
      if (fits) {
        upload(g_bvhNodesTex, nodes, nodeCount * 2);
        upload(g_bvhTrisTex, tris, triCount * 3);
      }
      g_bvhNodes = fits ? nodeCount : 0;
      g_bvhTris = fits ? triCount : 0;
    }
  }
  // the camera matrix must be usable for anything in world space (three unit axes, finite)
  bool camOk = true;
  float camAxes = 0.f;
  for (int i = 0; i < 12; ++i) {
    camOk = camOk && std::isfinite(cam[i]);
    if (i % 4 != 3) camAxes += cam[i] * cam[i];
  }
  camOk = camOk && camAxes > 2.5f && camAxes < 3.5f;
  const bool worldOk = bouncing && g_gridValid && camOk;
  // Sun shadows only where the scene is open toward its light: full from 65% of test rays getting through, none
  // below 35% (an interior: the light there is a fill the scenery was never meant to block).
  const float open = std::clamp((gx::pso_probes::g_sunOpen.load() - 0.35f) / 0.3f, 0.f, 1.f);
  const float sunGate = sun.showAll != 0.f ? 1.f : gx::pso_probes::scenery_moves() ? 0.f : open * open * (3.f - 2.f * open);
  const float sunStrength = sunWanted && camOk && g_bvhNodes > 0 ? std::min(sun.strength, 1.f) * sunGate : 0.f;
  if (!g_aoView || g_size.width != frameBuffer.size.width || g_size.height != frameBuffer.size.height) {
    g_aoView = make_target("AO occlusion", AoFormat, frameBuffer.size);
    g_size = frameBuffer.size;
  }
  ensure_scenery_target();   // bound even when unused this frame (shadow strength 0 then)
  // GX view space looks down -z; the pass's z is the distance
  // the caster map, when this frame drew one (else the screen-space march)
  const bool casterMap = shadows && g_casterFresh && camOk && g_casterView;
  {   // PSO_CASTER_TRACE=1 (a test aid): which contact-shadow method each frame used
    static const bool trace = std::getenv("PSO_CASTER_TRACE") != nullptr;
    static unsigned shown = 0;
    if (trace && shown++ < 400) {
      std::fprintf(stdout, "  [caster-map] used %d fresh %d shadows %d cam %d size %u texel %.3f\n", int(casterMap), int(g_casterFresh),
                   int(shadows), int(camOk), g_casterSize, g_casterTexel);
      std::fflush(stdout);
    }
  }
  g_casterFresh = false;
  // PSO_CASTER_DEBUG=2..7 (test aids): map_shadow's views; 1 or "<n>w": the world-position view below
  static const float casterView = [] { const char* e = std::getenv("PSO_CASTER_DEBUG"); return e && e[0] >= '2' && e[0] <= '7' ? float(e[0] - '0') : 1.f; }();
  if (!g_casterDummy) g_casterDummy = make_target("Contact shadow caster map (none)", DepthCopyFormat, {1, 1, 1});
  const std::array<float, 64> uniforms{view[0], view[1], view[2], view[3], proj[0], proj[1], proj[2], proj[3],
                                       std::max(params.strength, 0.f), std::max(params.radius, 0.1f),
                                       std::max(params.fadeDistance, 1.f), std::max(params.power, 0.1f),
                                       light[0], light[1], -light[2], shadows ? std::min(shadow.strength, 1.f) : 0.f,
                                       std::max(shadow.length, 1.f), std::max(shadow.thickness, 0.5f),
                                       std::tan(std::clamp(shadow.lightAngle, 0.f, 60.f) * 0.5f * 0.01745329f),
                                       std::clamp(shadow.selfShadow, 0.f, 1.f),
                                       bouncing ? std::min(bounce.strength, 1.f) : 0.f, std::clamp(bounce.locality, 0.f, 1.f),
                                       worldOk ? std::clamp(bounce.world, 0.f, 1.f) : 0.f, bounce.showMask,
                                       cam[0], cam[1], cam[2], cam[3], cam[4], cam[5], cam[6], cam[7], cam[8], cam[9], cam[10],
                                       cam[11], GridCell, GridReach, worldOk ? std::clamp(bounce.probes, 0.f, 1.f) : 0.f, float(light_shadow_quality()),
                                       sunDir[0], sunDir[1], sunDir[2], sunStrength,
                                       std::tan(std::clamp(sun.angle, 0.f, 30.f) * 0.5f * 0.01745329f), 6000.f, sun.scenery, std::clamp(sun.distance, 200.f, 40000.f),
                                       g_casterW2L[0], g_casterW2L[1], g_casterW2L[2], g_casterW2L[3],
                                       g_casterW2L[4], g_casterW2L[5], g_casterW2L[6], g_casterW2L[7],
                                       g_casterW2L[8], g_casterW2L[9], g_casterW2L[10], g_casterW2L[11],
                                       casterMap ? casterView : 0.f, g_casterTexel, g_casterRange, float(g_casterSize)};
  queue.WriteBuffer(g_uniforms, 0, uniforms.data(), sizeof(uniforms));

  const auto& depthView = webgpu::g_depthBuffer.view;
  draw(cmd, g_occlusion,
       {wgpu::BindGroupEntry{.binding = 0, .textureView = depthView}, wgpu::BindGroupEntry{.binding = 1, .buffer = g_uniforms},
        wgpu::BindGroupEntry{.binding = 3, .textureView = g_sceneryView},
        wgpu::BindGroupEntry{.binding = 4, .textureView = g_bvhNodesView},
        wgpu::BindGroupEntry{.binding = 5, .textureView = g_bvhTrisView},
        wgpu::BindGroupEntry{.binding = 6, .textureView = casterMap ? g_casterView : g_casterDummy}},
       g_aoView, {}, wgpu::LoadOp::Clear);
  const std::vector<wgpu::BindGroupEntry> entries{
      wgpu::BindGroupEntry{.binding = 0, .textureView = depthView}, wgpu::BindGroupEntry{.binding = 1, .buffer = g_uniforms},
      wgpu::BindGroupEntry{.binding = 2, .textureView = g_aoView}, wgpu::BindGroupEntry{.binding = 3, .textureView = g_sceneryView},
      wgpu::BindGroupEntry{.binding = 4, .textureView = g_histLocalView}, wgpu::BindGroupEntry{.binding = 5, .sampler = g_linear},
      wgpu::BindGroupEntry{.binding = 6, .textureView = g_histWholeView},
      wgpu::BindGroupEntry{.binding = 7, .textureView = g_gridView[g_gridCurrent]},
      wgpu::BindGroupEntry{.binding = 8, .textureView = g_gridWholeView},
      wgpu::BindGroupEntry{.binding = 9, .textureView = g_probeView}};
  const auto resolve = samples > 1 ? webgpu::g_frameBufferResolved.view : wgpu::TextureView{};
  static const bool worldDebug = std::getenv("PSO_CASTER_DEBUG") && (std::getenv("PSO_CASTER_DEBUG")[0] == '1' || std::getenv("PSO_CASTER_DEBUG")[1] == 'w');
  static wgpu::RenderPipeline debugPipeline;
  static uint32_t debugSamples = 0;
  if (worldDebug && (!debugPipeline || debugSamples != samples)) {
    debugPipeline = make_pipeline("AO world debug", std::string{Common} + CompositeShader + CompositeWorldDebug, frameBuffer.format,
                                  nullptr, samples, samples);
    debugSamples = samples;
  }
  if (worldDebug) draw(cmd, debugPipeline, {entries[0], entries[1], entries[2], entries[3]}, frameBuffer.view, resolve, wgpu::LoadOp::Load);
  else draw(cmd, g_composite, entries, frameBuffer.view, resolve, wgpu::LoadOp::Load);
  if (bouncing) draw(cmd, g_composite2x, entries, frameBuffer.view, resolve, wgpu::LoadOp::Load);
  time_frame(cmd);
}

void shutdown_ao() noexcept {
  g_timeSet = {};
  g_timeResolve = {};
  for (auto& slot : g_timeSlots) { slot.buffer = {}; slot.state = 0; }
  g_timePass = 0;
  g_occlusion = {};
  g_casterTex = {};
  g_casterView = {};
  g_casterDummy = {};
  g_casterSize = 0;
  g_casterFresh = false;
  g_composite = {};
  g_composite2x = {};
  g_bounceFirst = {};
  g_bounceFirstStage = {};
  g_depthCopyStage = {};
  g_preStageView = {};
  g_stageSamples = 0;
  g_bounceDown = {};
  g_linear = {};
  g_bounceMips.clear();
  g_gridSplat = {};
  g_gridMerge = {};
  g_gridWhole = {};
  g_gridWholeView = {};
  g_probeView = {};
  g_probeTex = {};
  g_bvhNodesView = {};
  g_bvhTrisView = {};
  g_bvhNodesTex = {};
  g_bvhTrisTex = {};
  g_bvhNodes = g_bvhTris = 0;
  g_gridUniforms = {};
  g_gridFrameView = {};
  g_gridView[0] = {};
  g_gridView[1] = {};
  g_gridValid = false;
  g_histLocal = {};
  g_histWhole = {};
  g_histLocalView = {};
  g_histWholeView = {};
  g_histValid = false;
  g_bounceView = {};
  g_bounceTex = {};
  g_bounceSize = {};
  g_bounceSamples = 0;
  g_depthCopy = {};
  g_uniforms = {};
  g_aoView = {};
  g_sceneryView = {};
  g_size = {};
  g_scenerySize = {};
  g_samples = 0;
  g_copySamples = 0;
}

} // namespace aurora::gfx::pso_post_aa

extern "C" float aurora_pso_light_gpu_ms(int measure) {
  aurora::gfx::pso_post_aa::g_timeWanted.store(measure != 0, std::memory_order_relaxed);
  return aurora::gfx::pso_post_aa::g_timeMs.load();
}
