/* pso_overlay.cpp - the in-game pause overlay and the debug menu of pso_gfx.dll.
 *
 * Esc (not while typing mode is on) or the gamepad Guide/Home button opens the overlay (launcher/overlay.rml, RmlUi)
 * over the RUNNING game - it never pauses (see pso_overlay_frame_begin). Items: Return to Game, Quit Game.
 * The debug window is separate: Shift+Esc toggles it in PSO_ENABLE_DEBUG builds (PSO_DEBUG_BUILD). An ImGui developer
 * tool (pso_ep3_overlay_debug.md) with Inspect; while Inspect is on, game input is held back like the overlay's.
 *
 * Input in the overlay: mouse; Up/Down + Return; gamepad D-pad + A; Esc / Guide / gamepad B close a page.
 * The overlay only returns to the game once those keys and buttons are released, so the game never sees them. */
#define PSO_GFX_BUILD
extern "C" {
#include "pso_gfx.h"
}

#include <aurora/aurora.h>
#include <aurora/event.h>
#include <aurora/rmlui.hpp>
#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>
#include <SDL3/SDL.h>
#include <RmlUi/Core.h>
#include <imgui.h>
#include <aurora/imgui.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <spawn.h>
#include <time.h>
#include <unistd.h>
extern char** environ;
static inline unsigned long long GetTickCount64() {   /* Win32 name: monotonic milliseconds */
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <mutex>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "pso_override_history.hpp"
#include "pso_i18n.h"
#include "voice_panel.h"
#include "pso_mods.hpp"   /* caelum::mods::dialog_hooks: the in-game dialog for server modpacks */
#include "voice/voice_engine.h"   /* pso_voice_server_supported: the Voice Chat button's state */
#include "pso_snapshot_feedback.h"
extern "C" float pso_launcher_snapshot_gain(void);
#include "../runtime/story_debug.h"

extern "C" int pso_gfx_typing_on(void);
extern "C" int pso_launcher_menu_scancode(void);   /* the "In-game Menu" input (Controller Setup): default Esc */
extern "C" int pso_launcher_menu_button(void);     /* its gamepad button: default Guide, -2 none */
extern "C" unsigned pso_gfx_guest_u32(unsigned addr);
extern "C" const unsigned char* pso_gfx_guest_ptr(unsigned addr, unsigned len);

#ifdef PSO_DEBUG_BUILD
/* Load State (Misc tab), defined below pso_overlay_frame_begin's helpers */
extern std::mutex g_loadStateLock;
extern std::string g_loadStatePick, g_loadStateStatus;
extern bool g_loadStateQuit;
void load_state_open_dialog();
bool load_state(const std::string& pick);
#endif
namespace {

enum Ev { EV_NONE, EV_OPEN, EV_BACK, EV_UP, EV_DOWN, EV_OK, EV_PAD_BACK, EV_GUIDE };

bool g_installed;
std::atomic<int> g_recordRequest{0};
int g_recordState;
std::string g_recordStatus="Ready";
char g_recordName[81]={0},g_requestedRecordName[81]={0};
volatile int g_debug_toggle;     /* Shift+Esc pressed (handled on the next frame) */
bool g_debug_open;               /* the debug window is shown (independent of the overlay menu) */
volatile int g_open_request;     /* set by the event watch during gameplay */
std::vector<int> g_events;       /* menu input while the overlay is open (main thread only) */
bool g_open;
int g_held;                      /* gamepad buttons pressed while the overlay was open and not yet released */

#ifdef PSO_DEBUG_BUILD
constexpr bool debug_enabled() { return true; }
#else
constexpr bool debug_enabled() { return false; }
#endif

/* The overlay opens with the "In-game Menu" input of Controller Setup (default Esc and the gamepad Guide button;
 * remappable since 2026-12-15 - under the Steam overlay Guide opens Steam's own overlay). While the menu is open its
 * navigation keeps fixed keys: Esc / B back, Enter / A choose, the arrows / D-pad move; the In-game Menu input
 * (when it is not one of those) closes it again, as Guide always did (EV_GUIDE). Shift+Esc stays the debug window. */
bool watch(void*, SDL_Event* e) {
  int ev = EV_NONE;
  if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat) {
    const int sc = e->key.scancode;
    if (sc == SDL_SCANCODE_ESCAPE && (e->key.mod & SDL_KMOD_SHIFT)) {   /* the debug window, separate from the overlay */
      if (debug_enabled()) g_debug_toggle = 1;
    } else if (g_open) {
      switch (sc) {
      case SDL_SCANCODE_ESCAPE: ev = EV_BACK; break;
      case SDL_SCANCODE_UP: ev = EV_UP; break;
      case SDL_SCANCODE_DOWN: ev = EV_DOWN; break;
      case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER:   /* Alt+Enter is the fullscreen toggle (pso_gfx.c) */
        ev = !(e->key.mod & SDL_KMOD_ALT) ? EV_OK : EV_NONE; break;
      default:
        if (sc == pso_launcher_menu_scancode()) ev = EV_GUIDE;
        break;
      }
    } else if (sc == pso_launcher_menu_scancode() && !pso_gfx_typing_on()) {
      ev = EV_OPEN;
    }
  } else if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
    if (g_open) g_held++;
    const int b = e->gbutton.button;
    if (g_open) {
      switch (b) {
      case SDL_GAMEPAD_BUTTON_EAST: ev = EV_PAD_BACK; break;
      case SDL_GAMEPAD_BUTTON_SOUTH: ev = EV_OK; break;
      case SDL_GAMEPAD_BUTTON_DPAD_UP: ev = EV_UP; break;
      case SDL_GAMEPAD_BUTTON_DPAD_DOWN: ev = EV_DOWN; break;
      default:
        if (b == pso_launcher_menu_button()) ev = EV_GUIDE;
        break;
      }
    } else if (b == pso_launcher_menu_button()) {
      ev = EV_OPEN;
    }
  } else if (e->type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
    if (g_held > 0) g_held--;
  }
  if (ev == EV_OPEN) g_open_request = 1;
  else if (ev != EV_NONE) g_events.push_back(ev);
  return true;
}

std::string find_ui_dir() {
  std::vector<std::string> cand;
  if (const char* d = std::getenv("PSO_LAUNCHER_DIR")) cand.push_back(d);
  if (const char* base = SDL_GetBasePath()) cand.push_back(std::string(base) + "launcher");
  cand.push_back("caelum/launcher");
  cand.push_back("launcher");
  for (const auto& c : cand) {
    if (FILE* f = std::fopen((c + "/overlay.rml").c_str(), "rb")) {
      std::fclose(f);
      return c;
    }
  }
  return "";
}

void load_fonts(const std::string& dir) {
  static bool done;
  if (done) return;
  done = true;
  /* one family name for every UI font, "Caelum" (launcher.rcss / overlay.rml; see load_font in pso_launcher.cpp) */
  const auto load = [](const std::string& p) {
    return Rml::LoadFontFace(p, "Caelum", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Auto, true);
  };
  if (!dir.empty() && load(dir + "/font.ttf")) return;
  for (const char* p : {"C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf", "C:/Windows/Fonts/tahoma.ttf",
                        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf",
                        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"})
    if (load(p)) return;
}

struct Click : Rml::EventListener {
  std::string last;
  void ProcessEvent(Rml::Event& ev) override { last = ev.GetCurrentElement()->GetId(); }
} g_click;
/* the Voice Chat panel's buttons are rebuilt while it is open: one listener on its container finds the "vc-" button */
struct VoiceClick : Rml::EventListener {
  void ProcessEvent(Rml::Event& ev) override {
    for (Rml::Element* e = ev.GetTargetElement(); e; e = e->GetParentNode())
      if (e->GetId().rfind("vc-", 0) == 0) { g_click.last = e->GetId(); return; }
  }
} g_voice_click;

bool key_held(SDL_Scancode sc) {
  int n = 0;
  const bool* st = SDL_GetKeyboardState(&n);
  return st && sc < n && st[sc];
}

/* ---- debug menu (ImGui) and Inspect ------------------------------------------------------------------------
 * Inspect: each frame Aurora records every draw's screen rectangle and textures (aurora_pso_inspect_*, a
 * command_processor patch) and the exe tags the FIFO with the guest call chain at GXBegin / GXCallDisplayList
 * (host_gfx.c). Hovering outlines the topmost draw under the mouse; a click keeps the list of all draws under
 * that point, newest first, with their details. "Copy" puts the selected entry on the clipboard. */
struct InspectDraw {        /* must match PsoInspectDraw in aurora-source/lib/gx/command_processor.cpp */
  unsigned fifoOffset, dlAddr;
  float x0, y0, x1, y1;
  unsigned tex[8];
  unsigned short texW[8], texH[8];
  unsigned char texFmt[8];
  unsigned short vtxCount;
  unsigned char ortho, numTex, anchor;
  unsigned palOffset[8];
  unsigned char palFmt[8];
  float scale;
  unsigned char pivot, noclip, hidden;
  float offset;
  float u0, v0, u1, v1;   /* texcoord 0 box: which part of an atlas texture the draw shows */
  unsigned char hasUv, interp, uvPad[2];   /* interp: 0 unknown, 1 blended, 2 camera only, 3 not blended */
  const char* interpWhy;
  unsigned sourceTex[8], resourceTex[8];
};

/* ---- GameCube texture decoding for the Inspect thumbnails (guest RAM, big-endian, tiled) ---- */
unsigned rgb565(unsigned v) {
  const unsigned r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
  return 0xFF000000u | ((b * 255 / 31) << 16) | ((g * 255 / 63) << 8) | (r * 255 / 31);
}
unsigned rgb5a3(unsigned v) {
  unsigned r, g, b, a;
  if (v & 0x8000) { r = ((v >> 10) & 31) * 255 / 31; g = ((v >> 5) & 31) * 255 / 31; b = (v & 31) * 255 / 31; a = 255; }
  else { a = ((v >> 12) & 7) * 255 / 7; r = ((v >> 8) & 15) * 17; g = ((v >> 4) & 15) * 17; b = (v & 15) * 17; }
  return (a << 24) | (b << 16) | (g << 8) | r;
}
unsigned ia(unsigned i, unsigned a) { return (a << 24) | (i << 16) | (i << 8) | i; }
unsigned pal_color(const unsigned char* pal, unsigned fmt, unsigned idx) {
  if (!pal) return ia(idx * 255 / 255, 255);
  const unsigned v = (pal[idx * 2] << 8) | pal[idx * 2 + 1];
  return fmt == 1 ? rgb565(v) : fmt == 2 ? rgb5a3(v) : ia(v & 0xFF, v >> 8);
}

/* RGBA8 (r in the low byte) of a w x h texture; false for formats it does not handle */
bool decode_texture(unsigned addr, unsigned w, unsigned h, unsigned fmt, const unsigned char* pal, unsigned palFmt,
                    std::vector<unsigned>& out) {
  static const unsigned bw[] = {8, 8, 8, 4, 4, 4, 4, 0, 8, 8, 4, 0, 0, 0, 8, 0};
  static const unsigned bh[] = {8, 4, 4, 4, 4, 4, 4, 0, 8, 4, 4, 0, 0, 0, 8, 0};
  static const unsigned bpp[] = {4, 8, 8, 16, 16, 16, 32, 0, 4, 8, 16, 0, 0, 0, 4, 0};
  if (fmt > 15 || !bw[fmt] || !w || !h || w > 1024 || h > 1024) return false;
  const unsigned tw = (w + bw[fmt] - 1) / bw[fmt], th = (h + bh[fmt] - 1) / bh[fmt];
  const unsigned bytes = tw * th * bw[fmt] * bh[fmt] * bpp[fmt] / 8;
  const unsigned char* src = pso_gfx_guest_ptr(addr, bytes);
  if (!src) return false;
  out.assign(static_cast<size_t>(w) * h, 0);
  auto put = [&](unsigned x, unsigned y, unsigned c) { if (x < w && y < h) out[static_cast<size_t>(y) * w + x] = c; };
  const unsigned char* p = src;
  for (unsigned ty = 0; ty < th; ty++)
    for (unsigned tx = 0; tx < tw; tx++) {
      const unsigned x0 = tx * bw[fmt], y0 = ty * bh[fmt];
      switch (fmt) {
      case 0: case 8:   /* I4, C4 */
        for (unsigned y = 0; y < 8; y++)
          for (unsigned x = 0; x < 8; x += 2, p++) {
            const unsigned a = *p >> 4, b = *p & 15;
            put(x0 + x, y0 + y, fmt == 0 ? ia(a * 17, 255) : pal_color(pal, palFmt, a));
            put(x0 + x + 1, y0 + y, fmt == 0 ? ia(b * 17, 255) : pal_color(pal, palFmt, b));
          }
        break;
      case 1: case 9:   /* I8, C8 */
        for (unsigned y = 0; y < 4; y++)
          for (unsigned x = 0; x < 8; x++, p++) put(x0 + x, y0 + y, fmt == 1 ? ia(*p, 255) : pal_color(pal, palFmt, *p));
        break;
      case 2:           /* IA4 */
        for (unsigned y = 0; y < 4; y++)
          for (unsigned x = 0; x < 8; x++, p++) put(x0 + x, y0 + y, ia((*p & 15) * 17, (*p >> 4) * 17));
        break;
      case 3:           /* IA8 */
        for (unsigned y = 0; y < 4; y++)
          for (unsigned x = 0; x < 4; x++, p += 2) put(x0 + x, y0 + y, ia(p[1], p[0]));
        break;
      case 4: case 5:   /* RGB565, RGB5A3 */
        for (unsigned y = 0; y < 4; y++)
          for (unsigned x = 0; x < 4; x++, p += 2) {
            const unsigned v = (p[0] << 8) | p[1];
            put(x0 + x, y0 + y, fmt == 4 ? rgb565(v) : rgb5a3(v));
          }
        break;
      case 6:           /* RGBA8: AR plane, then GB plane */
        for (unsigned i = 0; i < 16; i++) {
          const unsigned a = p[i * 2], r = p[i * 2 + 1], g = p[32 + i * 2], b = p[32 + i * 2 + 1];
          put(x0 + i % 4, y0 + i / 4, (a << 24) | (b << 16) | (g << 8) | r);
        }
        p += 64;
        break;
      case 14:          /* CMPR: 2x2 DXT1 sub-blocks */
        for (unsigned sb = 0; sb < 4; sb++, p += 8) {
          const unsigned c0 = (p[0] << 8) | p[1], c1 = (p[2] << 8) | p[3];
          unsigned c[4] = {rgb565(c0), rgb565(c1), 0, 0};
          auto mix = [](unsigned a, unsigned b, unsigned wa, unsigned wb, unsigned d) {
            unsigned r = 0xFF000000u;
            for (int sh = 0; sh < 24; sh += 8) r |= ((((a >> sh) & 255) * wa + ((b >> sh) & 255) * wb) / d) << sh;
            return r;
          };
          if (c0 > c1) { c[2] = mix(c[0], c[1], 2, 1, 3); c[3] = mix(c[0], c[1], 1, 2, 3); }
          else { c[2] = mix(c[0], c[1], 1, 1, 2); c[3] = 0; }
          for (unsigned y = 0; y < 4; y++)
            for (unsigned x = 0; x < 4; x++)
              put(x0 + (sb & 1) * 4 + x, y0 + (sb >> 1) * 4 + y, c[(p[4 + y] >> (6 - x * 2)) & 3]);
        }
        break;
      default:
        return false;
      }
    }
  return true;
}
constexpr int kTagWords = 11;   /* fifo offset, entry, r3, chain[8] (host_gfx.c TAG_WORDS) */

bool g_inspect;
bool g_showInterp, g_showInterp3d;   /* debug window, Misc tab */
bool g_only2d = true;
bool g_paused;      /* debug window Pause: pso_gfx.c holds the game thread, redrawing the frame */
bool g_blockGame = true;   /* debug window: the game gets idle pads / no keys or mouse while set (only while the
                            * window is open; on by default) */
std::vector<InspectDraw> g_draws;
std::vector<unsigned> g_tags;
std::vector<InspectDraw> g_picked;
std::vector<std::vector<unsigned>> g_pickedTags;
std::vector<unsigned char> g_pal;                       /* this frame's palette copies (see InspectDraw.palOffset) */
struct Thumb { ImTextureID id; unsigned w, h; const char* why; };
std::vector<std::vector<Thumb>> g_pickedThumbs;         /* decoded at click time, per picked draw and texture */

std::vector<Thumb> make_thumbs(const InspectDraw& d) {
  std::vector<Thumb> r;
  std::vector<unsigned> rgba;
  for (unsigned i = 0; i < d.numTex; i++) {
    const unsigned char* pal = d.palOffset[i] != ~0u && d.palOffset[i] + 512 <= g_pal.size() ? &g_pal[d.palOffset[i]] : nullptr;
    Thumb t{};
    t.why = "format not decoded / outside guest RAM";
    if ((d.texFmt[i] == 8 || d.texFmt[i] == 9) && !pal) t.why = "palette missing";
    if (decode_texture(d.sourceTex[i]?d.sourceTex[i]:d.tex[i], d.texW[i], d.texH[i], d.texFmt[i], pal, d.palFmt[i], rgba)) {
      t.id = aurora_imgui_add_texture(d.texW[i], d.texH[i], rgba.data());
      t.w = d.texW[i];
      t.h = d.texH[i];
      t.why = t.id ? "ok" : "texture upload failed";
    }
    r.push_back(t);
  }
  return r;
}
int g_sel = 0;
float g_pickX, g_pickY;
unsigned g_pickGen;  /* bumped on every new pick (click or box) */
bool g_pickBox;      /* the last pick was a box select */
const char* (*g_sym)(unsigned) = nullptr;

const char* sym(unsigned a) {
  static char buf[32];
  if (g_sym && a) return g_sym(a);
  std::snprintf(buf, sizeof buf, "%08X", a);
  return buf;
}

std::vector<unsigned> tag_for(unsigned fifoOffset) {
  const unsigned n = (unsigned)(g_tags.size() / kTagWords);
  int best = -1;
  for (unsigned i = 0; i < n; i++)
    if (g_tags[i * kTagWords] <= fifoOffset) best = (int)i; else break;
  if (best < 0) return {};
  return std::vector<unsigned>(g_tags.begin() + best * kTagWords, g_tags.begin() + (best + 1) * kTagWords);
}

/* window pixels <-> the game's 640x480 picture (Aurora fits 4:3 into the window, centred) */
/* the picture fills Aurora's present rectangle (the whole window when the game renders at the window's size) */
extern "C" void aurora_pso_present_rect(float out[4]);   /* aurora-source aurora.cpp patch */
extern "C" float aurora_pso_wide_factor(void);            /* widescreen: the game's 640 spans this share, centred */
extern "C" void aurora_pso_set_widescreen(int on);
void game_mapping(float& sx, float& sy, float& ox, float& oy, int anchor = 0) {
  const ImVec2 ds = ImGui::GetIO().DisplaySize;
  float r[4];
  aurora_pso_present_rect(r);
  const float f = aurora_pso_wide_factor();
  ox = (r[0] + r[2] * (1.f - f) * 0.5f) * ds.x;
  oy = r[1] * ds.y;
  sx = r[2] * f * ds.x / 640.f;
  sy = r[3] * ds.y / 480.f;
  if (anchor == 1) { ox = r[0] * ds.x; sx = r[2] * ds.x / 640.f; }   /* stretch */
  else if (anchor == 2) ox = r[0] * ds.x;                            /* left */
  else if (anchor == 3) ox = (r[0] + r[2] * (1.f - f)) * ds.x;      /* right */
}

/* ---- widescreen anchor rules (pso_ep3_widescreen_plan.md step 4) ----
 * compiled in (kBuiltinRules below), region in 640x480 units (all 0 = anywhere), anchor center|stretch|left|right;
 * texture 0 = any texture in the region. Session rules from the Inspect buttons come first, then built-ins. */
/* marker: a texture only the tagged screen draws; the rule applies only while it is on screen (0 = always). Scenes
 * such as 0A (title + file select) reuse textures, so scene + texture + region alone can hit the other screen. */
/* scale: size multiplier (0 / 1 = none) around the screen centre (pivot 0, global) or the element's centre (1, local) */
/* noclip: drawn without its viewport / scissor clipping (enlarged backgrounds reaching past their box) */
/* hidden: not drawn at all (to find out which draw is which) */
struct WsRule { unsigned tex; float x0, y0, x1, y1; int anchor; unsigned marker; float scale; int pivot; int noclip; int hidden; float offset; int exact; int uv; float u0, v0, u1, v1; int markerUv; float mu0, mv0, mu1, mv1; };   /* = PsoWsRule in command_processor.cpp; offset: % of the window width; exact: the draw rect must match (2 px); uv: the draw's texcoord box must match (atlas part) */
unsigned g_marker;   /* Inspect: the screen marker new anchor rules get (0 = none) */
bool g_markerUv;     /* the marker is one part of that texture (its texcoord box below), not the whole texture */
float g_mu0, g_mv0, g_mu1, g_mv1;
float g_scale = 1.f; /* Inspect: the size multiplier new anchor rules get */
int g_pivot = 1;     /* Inspect: 1 = local (element centre), 0 = global (screen centre) */
bool g_noclip;       /* Inspect: new anchor rules are not clipped */
bool g_hidden;       /* Inspect: new anchor rules hide the draw */
float g_offset;      /* Inspect: position offset, % of the window width (+ = right), applied last */
extern "C" void aurora_pso_ws_set_rules(const void* rules, int count);
extern "C" void aurora_pso_ws_automatic(int enabled);
const char* kAnchorNames[] = {"center", "stretch", "left", "right"};
/* every rule is scoped to the game scene it was made in (scene word 0x80496520, shown in the debug window;
 * FFFFFFFF = every scene): HUD atlases and the font are shared between screens, so texture + position alone
 * also hit other screens. Only the current scene's rules are handed to Aurora. */
/* side: story side the rule is limited to (0 = any, 1 = Hunters, 2 = Arkz). Story mode runs the city, battles and
 * the deck editor in one scene (0x0E) for both sides, whose screens differ slightly; the side word tells them
 * apart (see cur_side). */
/* sub: sub-scene the rule is limited to, stored +1 (0 = any): the word at r13-0x539C (0x8057CB84), read by
 * Scene_IsInBattleStage (0x8022CDD4: scene 0x0E / 0x0F with sub-scene 1 = on a battle map). */
struct OvRule { WsRule r; unsigned scene; int side; int sub; };
const OvRule kImportedRules[] = {
    /* anchor_changes.txt 2026-11-27 (scene 0A, marker E001E666 = the whole marker texture): three atlas parts Center */
    {{0xE001E1A4u, 0.f, 0.f, 0.f, 0.f, 0, 0xE001E666u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0555f, 0.2676f, 0.4844f, 0.3711f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E1A4u, 0.f, 0.f, 0.f, 0.f, 0, 0xE001E666u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4980f, 0.7109f, 0.6602f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E848u, 0.f, 0.f, 0.f, 0.f, 0, 0xE001E666u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.7109f, 0.1680f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, uv, marker part */
    /* anchor_changes.txt 2026-11-22 (scene 0A, Free Battle File Select with the 1231xx bank: marker E001E0EB = resource 123115, one row marker E001E65F), 255 rows imported with tools/bake10.py */
    {{0xE001E0E0u, 382.f, 259.f, 647.f, 489.f, 1, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1270f, 1.0000f, 1.0000f, 1, 0.5645f, 0.7246f, 1.0000f, 0.8320f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0xE001E667u, 382.f, 259.f, 647.f, 489.f, 1, 0xE001E65Fu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1270f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0059f, 0.9570f, 0.1680f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0xE001E0E0u, 382.f, 259.f, 647.f, 489.f, 1, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1270f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0xE001E0E3u, 384.f, 0.f, 644.f, 260.f, 1, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0xE001E0DDu, 382.f, 0.f, 647.f, 263.f, 1, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x00000000u, 429.f, 96.f, 618.f, 350.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, marker part */
    {{0xE001E0E2u, -5.f, 0.f, 125.f, 263.f, 1, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.4805f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0xE001E0EAu, 429.f, 96.f, 618.f, 350.f, 1, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9316f, 0.9316f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0xE001E0EAu, 31.f, 95.f, 221.f, 352.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7637f, 0.9316f, 0.8320f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E1u, 121.f, 340.f, 386.f, 489.f, 1, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4434f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0xE001E0EBu, 178.f, 402.f, 216.f, 440.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7285f, 0.1543f, 0.8555f, 0.2812f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0EBu, 24.f, 402.f, 60.f, 440.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8691f, 0.1543f, 0.9961f, 0.2812f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E9u, 32.f, 154.f, 218.f, 200.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1348f, 0.6309f, 0.2031f, 0.6992f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E9u, 32.f, 200.f, 218.f, 246.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1348f, 0.6309f, 0.2031f, 0.6992f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E9u, 32.f, 246.f, 218.f, 292.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1348f, 0.6309f, 0.2031f, 0.6992f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E9u, 431.f, 294.f, 616.f, 341.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1348f, 0.6309f, 0.2031f, 0.6992f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E9u, 431.f, 246.f, 616.f, 293.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1348f, 0.6309f, 0.2031f, 0.6992f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E9u, 431.f, 200.f, 616.f, 246.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1348f, 0.6309f, 0.2031f, 0.6992f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E9u, 431.f, 154.f, 616.f, 200.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1348f, 0.6309f, 0.2031f, 0.6992f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0E9u, 221.f, 240.f, 427.f, 323.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1348f, 0.6309f, 0.2031f, 0.6992f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 33.f, 155.f, 49.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.4688f, 0.5156f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 45.f, 155.f, 62.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.4688f, 0.5977f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 67.f, 155.f, 83.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.3906f, 0.6719f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 79.f, 155.f, 96.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 92.f, 155.f, 109.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 105.f, 155.f, 122.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 33.f, 201.f, 49.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.4688f, 0.5156f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 45.f, 201.f, 62.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.4688f, 0.5977f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 67.f, 201.f, 83.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.3906f, 0.6719f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 79.f, 201.f, 96.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 92.f, 201.f, 109.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 105.f, 201.f, 122.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 33.f, 247.f, 49.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.4688f, 0.5156f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 45.f, 247.f, 62.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.4688f, 0.5977f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 67.f, 247.f, 83.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.3906f, 0.6719f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 79.f, 247.f, 96.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 92.f, 247.f, 109.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 105.f, 247.f, 122.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 431.f, 155.f, 447.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.4688f, 0.5156f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 443.f, 155.f, 460.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.4688f, 0.5977f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 465.f, 155.f, 481.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.3906f, 0.6719f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 477.f, 155.f, 494.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 490.f, 155.f, 507.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 503.f, 155.f, 520.f, 177.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 430.f, 201.f, 446.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.4688f, 0.5156f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 442.f, 201.f, 459.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.4688f, 0.5977f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 464.f, 201.f, 480.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.3906f, 0.6719f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 476.f, 201.f, 493.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 489.f, 201.f, 506.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 502.f, 201.f, 519.f, 223.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 431.f, 247.f, 447.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.4688f, 0.5156f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 443.f, 247.f, 460.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.4688f, 0.5977f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 465.f, 247.f, 481.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.3906f, 0.6719f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 477.f, 247.f, 494.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 490.f, 247.f, 507.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 503.f, 247.f, 520.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 430.f, 295.f, 446.f, 317.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.4688f, 0.5156f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 442.f, 295.f, 459.f, 317.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.4688f, 0.5977f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 464.f, 295.f, 480.f, 317.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.3906f, 0.6719f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 476.f, 295.f, 493.f, 317.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 489.f, 295.f, 506.f, 317.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 502.f, 295.f, 519.f, 317.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.3906f, 0.4414f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 58.f, 411.f, 74.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.3906f, 0.5977f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 70.f, 411.f, 86.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.7031f, 0.2812f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 82.f, 411.f, 97.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1562f, 0.7031f, 0.1992f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 93.f, 411.f, 108.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.6250f, 0.5078f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 104.f, 411.f, 114.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 110.f, 411.f, 122.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 118.f, 411.f, 136.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.7031f, 0.1328f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 212.f, 411.f, 229.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.3906f, 0.5977f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 225.f, 411.f, 241.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 237.f, 411.f, 252.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1562f, 0.7031f, 0.1992f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 248.f, 411.f, 264.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.6250f, 0.2812f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 260.f, 411.f, 276.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 272.f, 411.f, 282.f, 433.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.7031f, 0.0234f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 149.f, 353.f, 164.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.4688f, 0.6680f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 160.f, 353.f, 170.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.7031f, 0.0234f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 166.f, 353.f, 182.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 178.f, 353.f, 194.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 190.f, 353.f, 205.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.7031f, 0.5898f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 201.f, 353.f, 217.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 222.f, 353.f, 237.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.7031f, 0.5898f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 233.f, 353.f, 249.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 245.f, 353.f, 255.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.7031f, 0.0234f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 251.f, 353.f, 267.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 263.f, 353.f, 279.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.6250f, 0.2812f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 275.f, 353.f, 289.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 294.f, 353.f, 309.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.4688f, 0.6680f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 305.f, 353.f, 315.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.7031f, 0.0234f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 311.f, 353.f, 327.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 323.f, 353.f, 338.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.7812f, 0.1211f, 0.8516f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 334.f, 353.f, 350.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 346.f, 353.f, 359.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 364.f, 353.f, 380.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.3125f, 0.1250f, 0.3828f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 376.f, 353.f, 387.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.2344f, 0.2617f, 0.3047f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 383.f, 353.f, 398.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.7031f, 0.5898f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 403.f, 353.f, 419.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.6250f, 0.2812f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 415.f, 353.f, 430.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.6250f, 0.6680f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 426.f, 353.f, 442.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 438.f, 353.f, 451.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 447.f, 353.f, 463.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 459.f, 353.f, 475.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.6250f, 0.2812f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 471.f, 353.f, 485.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 481.f, 353.f, 497.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 493.f, 353.f, 506.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 502.f, 353.f, 513.f, 375.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7812f, 0.2344f, 0.8086f, 0.3047f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 282.f, 272.f, 293.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7812f, 0.3125f, 0.8086f, 0.3828f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 282.f, 296.f, 293.f, 318.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7812f, 0.3125f, 0.8086f, 0.3828f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 242.f, 271.f, 254.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.4688f, 0.1094f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 250.f, 271.f, 266.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.3906f, 0.6719f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 229.f, 297.f, 246.f, 319.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 242.f, 297.f, 252.f, 319.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 248.f, 297.f, 267.f, 319.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.7031f, 0.1328f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 263.f, 297.f, 278.f, 319.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0EBu, 30.f, 128.f, 212.f, 156.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1895f, 0.6914f, 0.2852f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0EBu, 436.f, 105.f, 552.f, 137.f, 3, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* right, uv, marker part */
    {{0xE001E0EBu, 434.f, 130.f, 616.f, 158.f, 3, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0293f, 0.3262f, 0.7188f, 0.4219f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* right, uv, marker part */
    {{0xE001E0EBu, 42.f, 105.f, 158.f, 137.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5645f, 0.7246f, 1.0000f, 0.8320f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0DEu, 213.f, 107.f, 326.f, 227.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5762f, 0.5488f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0DEu, 322.f, 107.f, 435.f, 227.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5762f, 0.5488f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0DEu, 213.f, 223.f, 326.f, 343.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5762f, 0.5488f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E0DEu, 322.f, 223.f, 435.f, 343.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5762f, 0.5488f, 1.0000f, 1.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 282.f, 247.f, 293.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7812f, 0.3125f, 0.8086f, 0.3828f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 232.f, 247.f, 248.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.4688f, 0.2812f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 244.f, 247.f, 254.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 250.f, 247.f, 265.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1562f, 0.7031f, 0.1992f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 261.f, 247.f, 276.f, 269.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3125f, 0.6250f, 0.3555f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E1A4u, 32.f, 154.f, 218.f, 200.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4980f, 0.7109f, 0.6602f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E1A4u, 164.f, 155.f, 207.f, 199.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7207f, 0.3887f, 0.9961f, 0.6758f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E1A4u, 148.f, 154.f, 218.f, 200.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7207f, 0.4527f, 0.9767f, 0.6156f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E1A4u, 32.f, 169.f, 146.f, 200.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0555f, 0.2676f, 0.4844f, 0.3711f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E1A4u, 170.f, 161.f, 202.f, 193.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6465f, 0.2676f, 0.7539f, 0.3750f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE001E1A4u, 430.f, 154.f, 616.f, 200.f, 3, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4980f, 0.7109f, 0.6602f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* right, uv, marker part */
    {{0xE00C024Cu, 431.f, 182.f, 467.f, 218.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.0000f, 0.1250f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 589.f, 182.f, 625.f, 218.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.0000f, 0.3750f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 463.f, 182.f, 499.f, 218.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.2500f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 495.f, 182.f, 531.f, 218.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.2500f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 527.f, 182.f, 563.f, 218.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.2500f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 559.f, 182.f, 593.f, 218.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.2422f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 431.f, 310.f, 467.f, 346.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.2500f, 0.1250f, 0.3750f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 589.f, 310.f, 625.f, 346.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.2500f, 0.3750f, 0.3750f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 463.f, 310.f, 499.f, 346.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.2500f, 0.3750f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 495.f, 310.f, 531.f, 346.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.2500f, 0.3750f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 527.f, 310.f, 563.f, 346.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.2500f, 0.3750f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 559.f, 310.f, 593.f, 346.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.2422f, 0.3750f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 431.f, 214.f, 467.f, 250.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.1250f, 0.1250f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 589.f, 214.f, 625.f, 250.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.1250f, 0.3750f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 463.f, 214.f, 499.f, 250.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 495.f, 214.f, 531.f, 250.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 527.f, 214.f, 563.f, 250.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 559.f, 214.f, 593.f, 250.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2422f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 431.f, 246.f, 467.f, 282.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.1250f, 0.1250f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 589.f, 246.f, 625.f, 282.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.1250f, 0.3750f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 463.f, 246.f, 499.f, 282.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 495.f, 246.f, 531.f, 282.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 527.f, 246.f, 563.f, 282.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 559.f, 246.f, 593.f, 282.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2422f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 431.f, 278.f, 467.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.1250f, 0.1250f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 589.f, 278.f, 625.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.1250f, 0.3750f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 463.f, 278.f, 499.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 495.f, 278.f, 531.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 527.f, 278.f, 563.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 559.f, 278.f, 593.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2422f, 0.2500f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 431.f, 310.f, 467.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.1250f, 0.1250f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 589.f, 310.f, 625.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.1250f, 0.3750f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 463.f, 310.f, 499.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 495.f, 310.f, 531.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 527.f, 310.f, 563.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00C024Cu, 559.f, 310.f, 593.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2422f, 0.1250f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 435.f, 192.f, 451.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.4688f, 0.5156f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 447.f, 192.f, 463.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.7031f, 0.2812f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 468.f, 192.f, 487.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.4688f, 0.4492f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 483.f, 192.f, 499.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 495.f, 192.f, 513.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.7031f, 0.1328f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 509.f, 192.f, 525.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.7031f, 0.2812f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 521.f, 192.f, 534.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 530.f, 192.f, 545.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.7812f, 0.1211f, 0.8516f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 550.f, 192.f, 567.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.3906f, 0.5977f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 563.f, 192.f, 579.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 575.f, 192.f, 588.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 584.f, 192.f, 599.f, 214.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3125f, 0.6250f, 0.3555f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 435.f, 212.f, 450.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3125f, 0.6250f, 0.3555f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 446.f, 212.f, 462.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 458.f, 212.f, 472.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 468.f, 212.f, 484.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 480.f, 212.f, 496.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.6250f, 0.2812f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 492.f, 212.f, 506.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 502.f, 212.f, 518.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 514.f, 212.f, 529.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3125f, 0.6250f, 0.3555f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 525.f, 212.f, 536.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7812f, 0.2344f, 0.8086f, 0.3047f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 541.f, 212.f, 556.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.4688f, 0.6680f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 552.f, 212.f, 562.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.7031f, 0.0234f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 558.f, 212.f, 574.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 570.f, 212.f, 586.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 582.f, 212.f, 597.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.7031f, 0.5898f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 593.f, 212.f, 609.f, 234.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 435.f, 232.f, 445.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 441.f, 232.f, 456.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1562f, 0.7031f, 0.1992f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 452.f, 232.f, 467.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.7031f, 0.5898f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 463.f, 232.f, 479.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 475.f, 232.f, 488.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 484.f, 232.f, 498.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 503.f, 232.f, 519.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 524.f, 232.f, 543.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.4688f, 0.4492f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 539.f, 232.f, 555.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 551.f, 232.f, 569.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.7031f, 0.1328f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 565.f, 232.f, 581.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.7031f, 0.2812f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 577.f, 232.f, 590.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 586.f, 232.f, 601.f, 254.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.7812f, 0.1211f, 0.8516f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 435.f, 252.f, 452.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.3906f, 0.5977f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 448.f, 252.f, 464.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 460.f, 252.f, 473.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 469.f, 252.f, 484.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3125f, 0.6250f, 0.3555f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 489.f, 252.f, 508.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8594f, 0.7031f, 0.9180f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 504.f, 252.f, 514.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 510.f, 252.f, 524.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 520.f, 252.f, 535.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.6250f, 0.6680f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 540.f, 252.f, 556.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 561.f, 252.f, 576.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.4688f, 0.6680f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 572.f, 252.f, 587.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8594f, 0.4688f, 0.9023f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 583.f, 252.f, 600.f, 274.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.4688f, 0.5977f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 435.f, 272.f, 450.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.3906f, 0.7461f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 446.f, 272.f, 461.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3125f, 0.7031f, 0.3555f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 457.f, 272.f, 467.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 463.f, 272.f, 478.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.7031f, 0.5898f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 474.f, 272.f, 490.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.7031f, 0.2812f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 486.f, 272.f, 501.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3125f, 0.6250f, 0.3555f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 497.f, 272.f, 513.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 518.f, 272.f, 530.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.4688f, 0.1094f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 526.f, 272.f, 538.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.4688f, 0.1094f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 534.f, 272.f, 546.f, 294.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.4688f, 0.1094f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 435.f, 292.f, 452.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5469f, 0.3906f, 0.5977f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 448.f, 292.f, 463.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.6250f, 0.6680f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 459.f, 292.f, 475.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 471.f, 292.f, 484.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 480.f, 292.f, 496.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.6250f, 0.1250f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 492.f, 292.f, 508.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.6250f, 0.2812f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 504.f, 292.f, 518.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 514.f, 292.f, 530.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 526.f, 292.f, 539.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.7031f, 0.5039f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 544.f, 292.f, 559.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7812f, 0.3906f, 0.8242f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 555.f, 292.f, 565.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 561.f, 292.f, 571.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.7031f, 0.0234f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 567.f, 292.f, 583.f, 314.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 435.f, 312.f, 445.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 441.f, 312.f, 456.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1562f, 0.7031f, 0.1992f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 452.f, 312.f, 466.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 462.f, 312.f, 478.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.7031f, 0.2812f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 483.f, 312.f, 498.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8594f, 0.4688f, 0.9023f, 0.5391f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 494.f, 312.f, 504.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.7031f, 0.0234f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 500.f, 312.f, 516.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2344f, 0.7031f, 0.2812f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 512.f, 312.f, 526.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6250f, 0.7031f, 0.6641f, 0.7734f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 531.f, 312.f, 547.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4688f, 0.3906f, 0.5156f, 0.4609f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0xE00DCF28u, 543.f, 312.f, 554.f, 334.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7812f, 0.2344f, 0.8086f, 0.3047f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x00000000u, 31.f, 95.f, 221.f, 352.f, 0, 0xE001E0EBu, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f}, 0x0000000Au},   /* center, marker part */
    /* anchor_changes.txt 2026-11-16 (scene 0A, Hunters side, marker E001ED0E part): every draw in this box Stretches */
    {{0x00000000u, 31.f, 118.f, 617.f, 198.f, 1, 0xE001ED0Eu, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.3848f, 1.0000f, 0.7734f}, 0x0000000Au, 1, 0},   /* stretch, marker part, hunters */
    /* anchor_changes.txt 2026-11-04 (scene 0A, marker 80B4BAA0 part): Stretch boxes */
    {{0x00000000u, 24.f, 90.f, 653.f, 366.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.1582f, 0.7812f, 0.3125f}, 0x0000000Au},   /* stretch, marker part */
    {{0x00000000u, -5.f, 307.f, 653.f, 367.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.1582f, 0.7812f, 0.3125f}, 0x0000000Au},   /* stretch, marker part */
    /* tagged with Inspect (anchor_changes.txt): First match wins, so the order matters ("center" rows shield
     * draws from later rows); a marker limits a row to the screen drawing it */
    /* play_1029_145712.q1: city menu transition sprite (35x33 atlas part), every city scene (0E offline, 0F online) */
    {{0x80CC2880u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.1914f, 0.1797f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* center, uv */
    {{0x80CC2880u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.1914f, 0.1797f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* center, uv */
    /* recordings/mapscreen_issue_online: map select markers snap to Center once the big circle of their texture appears;
     * the sliding panels (not the Stretch column at the left) settle on Right. Both hold their settled anchor from the start. */
    {{0x80C927C0u, 100.0000f, 340.0000f, 540.0000f, 440.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* map select markers */
    {{0x80C927C0u, 100.0000f, 340.0000f, 540.0000f, 440.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* map select markers */
    {{0x80CAA820u, 200.0000f, -300.0000f, 900.0000f, 700.0000f, 3, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* map select sliding panels */
    {{0x80CAA820u, 200.0000f, -300.0000f, 900.0000f, 700.0000f, 3, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* map select sliding panels */
    /* play_1029_174730 / play_1029_233108 battle results (2026-10-29/30), offline 0E and online 0F. Screen markers are
     * atlas parts: q10 RESULTS half 80A756E0 (.002,.193)-(.609,.797); q11 stats row separator 80A85720 (.002,.838)-(.527,1);
     * q12 portrait strip 80A756E0 (.002,.752)-(.25,1); q14 card reward texture 80AB7800. Font 807BE300 rows by region. */
    {{0x80A6D6C0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 2, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.1934f, 0.6094f, 0.7969f}, 0x0000000Eu, 0, 0},   /* q10 RESULTS left half, while it animates */
    {{0x80A6D6C0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 2, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.1934f, 0.6094f, 0.7969f}, 0x0000000Fu, 0, 0},   /* q10 RESULTS left half, while it animates */
    {{0x80A756E0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 2, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1934f, 0.6094f, 0.7969f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* q10 RESULTS right half */
    {{0x80A756E0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 2, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1934f, 0.6094f, 0.7969f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* q10 RESULTS right half */
    {{0x80A7D700u, -300.0000f, 255.0000f, 940.0000f, 310.0000f, 3, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.1934f, 0.6094f, 0.7969f}, 0x0000000Eu, 0, 0},   /* q10 small RESULTS letters at the right, while they fly in (003916) */
    {{0x80A7D700u, -300.0000f, 255.0000f, 940.0000f, 310.0000f, 3, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.1934f, 0.6094f, 0.7969f}, 0x0000000Fu, 0, 0},   /* q10 small RESULTS letters at the right, while they fly in (003916) */
    {{0x80A15560u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0293f, 0.1895f, 0.7891f, 0.3242f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* q11 LEVEL UP! */
    {{0x80A15560u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0293f, 0.1895f, 0.7891f, 0.3242f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* q11 LEVEL UP! */
    {{0x80A85720u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* q11 stats row separators: background, Stretch */
    {{0x80A85720u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* q11 stats row separators: background, Stretch */
    {{0x80A15560u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q11 labels drawn on the separators stay Center (Stretching the separators regrouped them) */
    {{0x80A15560u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q11 labels drawn on the separators stay Center (Stretching the separators regrouped them) */
    {{0x807BE300u, -3000.0000f, 80.0000f, 3640.0000f, 110.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q11 scrolling text row in its Stretch box */
    {{0x807C6320u, -3000.0000f, 80.0000f, 3640.0000f, 110.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q11 scrolling text row in its Stretch box (Japanese font texture) */
    {{0x807BE300u, -3000.0000f, 80.0000f, 3640.0000f, 110.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q11 scrolling text row in its Stretch box */
    {{0x807C6320u, -3000.0000f, 80.0000f, 3640.0000f, 110.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q11 scrolling text row in its Stretch box (Japanese font texture) */
    {{0x807BE300u, 100.0000f, 110.0000f, 235.0000f, 140.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q11 Bat. Time label (any language) with its time */
    {{0x807BE300u, 100.0000f, 110.0000f, 235.0000f, 140.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q11 Bat. Time label (any language) with its time */
    {{0x807BE300u, 320.0000f, 140.0000f, 470.0000f, 400.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q11 right chart labels */
    {{0x807BE300u, 320.0000f, 140.0000f, 470.0000f, 400.0000f, 0, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q11 right chart labels */
    {{0x807BE300u, 470.0000f, 140.0000f, 660.0000f, 400.0000f, 3, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q11 right chart values, any digit count */
    {{0x807BE300u, 470.0000f, 140.0000f, 660.0000f, 400.0000f, 3, 0x80A85720u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.8379f, 0.5273f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q11 right chart values, any digit count */
    {{0x80A756E0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* q12 portrait strip box */
    {{0x80A756E0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* q12 portrait strip box */
    {{0x00000000u, 0.0000f, 80.0000f, 660.0000f, 150.0000f, 1, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.4297f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q12 character portraits, 2 or 4 players */
    {{0x00000000u, 0.0000f, 80.0000f, 660.0000f, 150.0000f, 1, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.4297f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q12 character portraits, 2 or 4 players */
    {{0x80A656A0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q12 background tile stays with the 3x2 background */
    {{0x80A656A0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q12 background tile stays with the 3x2 background */
    {{0x80A756E0u, 0.0000f, 400.0000f, 90.0000f, 445.0000f, 0, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q12 (233108.q6) footer A icon (not the help bar / row bars of the same texture) */
    {{0x80A756E0u, 0.0000f, 400.0000f, 90.0000f, 445.0000f, 0, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q12 (233108.q6) footer A icon (not the help bar / row bars of the same texture) */
    {{0x80A756E0u, 130.0000f, 400.0000f, 230.0000f, 445.0000f, 0, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q12 (233108.q6) footer B icon */
    {{0x80A756E0u, 130.0000f, 400.0000f, 230.0000f, 445.0000f, 0, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q12 (233108.q6) footer B icon */
    {{0x807BE300u, 0.0000f, 400.0000f, 640.0000f, 445.0000f, 0, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q12 (233108.q6) footer Next / Back labels */
    {{0x807C6320u, 0.0000f, 400.0000f, 640.0000f, 445.0000f, 0, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Eu, 0, 0},   /* q12 (233108.q6) footer Next / Back labels (Japanese font texture) */
    {{0x807BE300u, 0.0000f, 400.0000f, 640.0000f, 445.0000f, 0, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q12 (233108.q6) footer Next / Back labels */
    {{0x807C6320u, 0.0000f, 400.0000f, 640.0000f, 445.0000f, 0, 0x80A756E0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7520f, 0.2500f, 1.0000f}, 0x0000000Fu, 0, 0},   /* q12 (233108.q6) footer Next / Back labels (Japanese font texture) */
    {{0x80A2D5C0u, 390.0000f, 50.0000f, 445.0000f, 95.0000f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* q14 1P-4P icon with the player name */
    {{0x80A2D5C0u, 390.0000f, 50.0000f, 445.0000f, 95.0000f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* q14 1P-4P icon with the player name */
    {{0x80A2D5C0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6348f, 0.0020f, 1.0000f, 0.5000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* q15 reward cards flying left */
    {{0x80A2D5C0u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6348f, 0.0020f, 1.0000f, 0.5000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* q15 reward cards flying left */
    {{0x8095A160u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* play_1030_001606.q1 GAME OVER letters (whole texture), also while they fly */
    {{0x8095A160u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* play_1030_001606.q1 GAME OVER letters (whole texture), also while they fly */
    {{0x80BCF600u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Eu, 0, 0},   /* play_1030_011355.q1 Z menu: 32x32 dimming tiles over the whole screen, background (whole texture) */
    {{0x80BCF600u, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f}, 0x0000000Fu, 0, 0},   /* play_1030_011355.q1 Z menu: 32x32 dimming tiles over the whole screen, background (whole texture) */
    /* 2026-11-30 (recording battleresultsnew, USA disc online): the online results run in scene 0F; the card-pack
     * screen's rules below were made offline (0E) only, so each now has a 0F twin after it */
    {{0x80A255A0u, 22.f, 136.f, 158.f, 324.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80A255A0u, 22.f, 136.f, 158.f, 324.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80A2D5C0u, 22.f, 136.f, 158.f, 324.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80A2D5C0u, 22.f, 136.f, 158.f, 324.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80A355E0u, 22.f, 136.f, 158.f, 324.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80A355E0u, 22.f, 136.f, 158.f, 324.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80A1D580u, 478.f, 112.f, 557.f, 354.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* right, uv, marker part */
    {{0x80A1D580u, 478.f, 112.f, 557.f, 354.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* right, uv, marker part */
    {{0x80A355E0u, 485.f, 131.f, 621.f, 320.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* right, uv, marker part */
    {{0x80A355E0u, 485.f, 131.f, 621.f, 320.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* right, uv, marker part */
    {{0x80A95760u, 477.f, 123.f, 629.f, 323.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.4902f, 0.0020f, 0.9961f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* right, uv, marker part */
    {{0x80A95760u, 477.f, 123.f, 629.f, 323.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.4902f, 0.0020f, 0.9961f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* right, uv, marker part */
    {{0x80AAF7E0u, 479.f, 126.f, 623.f, 308.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.0020f, 0.0020f, 0.5469f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* right, uv, marker part */
    {{0x80AAF7E0u, 479.f, 126.f, 623.f, 308.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.0020f, 0.0020f, 0.5469f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* right, uv, marker part */
    {{0x80A1D580u, 553.f, 112.f, 632.f, 354.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* right, uv, marker part */
    {{0x80A1D580u, 553.f, 112.f, 632.f, 354.f, 3, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* right, uv, marker part */
    {{0x80A95760u, 14.f, 122.f, 166.f, 322.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.4902f, 0.0020f, 0.9961f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80A95760u, 14.f, 122.f, 166.f, 322.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.4902f, 0.0020f, 0.9961f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80AAF7E0u, 16.f, 125.f, 160.f, 307.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5469f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80AAF7E0u, 16.f, 125.f, 160.f, 307.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5469f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80AAF7E0u, 20.f, 127.f, 111.f, 318.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.8105f, 0.5859f, 0.9648f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80AAF7E0u, 20.f, 127.f, 111.f, 318.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.8105f, 0.5859f, 0.9648f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80A1D580u, 13.f, 112.f, 92.f, 354.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80A1D580u, 13.f, 112.f, 92.f, 354.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80A1D580u, 22.f, 130.f, 158.f, 318.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80A1D580u, 22.f, 130.f, 158.f, 318.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80A1D580u, 88.f, 112.f, 167.f, 354.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80A1D580u, 88.f, 112.f, 167.f, 354.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80A1D580u, 323.f, 112.f, 402.f, 354.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80A1D580u, 323.f, 112.f, 402.f, 354.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80A2D5C0u, 331.f, 131.f, 467.f, 320.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80A2D5C0u, 331.f, 131.f, 467.f, 320.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80A95760u, 323.f, 123.f, 475.f, 323.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.4902f, 0.0020f, 0.9961f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80A95760u, 323.f, 123.f, 475.f, 323.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.4902f, 0.0020f, 0.9961f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80AAF7E0u, 325.f, 126.f, 469.f, 308.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5469f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80AAF7E0u, 325.f, 126.f, 469.f, 308.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.0020f, 0.0020f, 0.5469f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80A1D580u, 398.f, 112.f, 477.f, 354.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80A1D580u, 398.f, 112.f, 477.f, 354.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, 3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80A1D580u, 168.f, 112.f, 247.f, 354.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 9.5f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* left, uv, marker part */
    {{0x80A1D580u, 168.f, 112.f, 247.f, 354.f, 2, 0x80AB7800u, 1.000f, 1, 0, 0, 9.5f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* left, uv, marker part */
    {{0x80A255A0u, 178.f, 131.f, 314.f, 320.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80A255A0u, 178.f, 131.f, 314.f, 320.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.0020f, 0.0020f, 0.5156f, 0.7227f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80A95760u, 170.f, 123.f, 322.f, 323.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.4902f, 0.0020f, 0.9961f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80A95760u, 170.f, 123.f, 322.f, 323.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.4902f, 0.0020f, 0.9961f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80AAF7E0u, 172.f, 126.f, 316.f, 308.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.0020f, 0.0020f, 0.5469f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80AAF7E0u, 172.f, 126.f, 316.f, 308.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.0020f, 0.0020f, 0.5469f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80A1D580u, 243.f, 112.f, 322.f, 354.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Eu},   /* center, uv, marker part */
    {{0x80A1D580u, 243.f, 112.f, 322.f, 354.f, 0, 0x80AB7800u, 1.000f, 1, 0, 0, -3.0f, 0, 1, 0.7090f, 0.0020f, 1.0000f, 0.9297f, 1, 0.0020f, 0.0020f, 1.0000f, 0.1680f}, 0x0000000Fu},   /* center, uv, marker part */
    {{0x80B23A00u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7285f, 0.1543f, 0.8555f, 0.2812f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B23A00u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8691f, 0.1543f, 0.9961f, 0.2812f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B3B0A0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5008f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B39080u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5009f, 0.0020f, 1.0000f, 0.9610f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B26FC0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0059f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B3D0C0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5007f, 0.0098f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B3F0E0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0059f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BB3DA0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.4297f, 0.7656f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B22F80u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9609f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B24FA0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9610f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B14F00u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0059f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B02E40u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0059f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BE3EC0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0331f, 0.0020f, 1.0000f, 0.9610f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BE1EA0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9609f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BD3E20u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0059f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BF3F60u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9606f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BF5F80u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9607f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BF7FA0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BFBFE0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4462f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BE5EE0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0057f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BF9FC0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80C22180u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9521f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80C1E140u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9525f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80C20160u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9523f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BB3DA0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4551f, 0.7832f, 1.0000f, 0.9723f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80C1A100u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80C120E0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80C00020u, 264.f, -19.f, 617.f, 333.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0059f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80C0E0A0u, 462.f, 305.f, 594.f, 432.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9609f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80C100C0u, 334.f, 305.f, 466.f, 432.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9610f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B39080u, 286.f, 305.f, 354.f, 432.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5009f, 0.0020f, 1.0000f, 0.9610f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B3D0C0u, 286.f, 50.f, 354.f, 182.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5007f, 0.0098f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B3B0A0u, 286.f, 178.f, 354.f, 309.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5008f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B6B280u, 548.f, 50.f, 680.f, 181.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0098f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B6D2A0u, 548.f, 177.f, 680.f, 309.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.9999f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B6F2C0u, 548.f, 305.f, 680.f, 432.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.9998f, 0.9609f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B712E0u, 420.f, 305.f, 552.f, 432.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9609f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B73300u, 292.f, 305.f, 424.f, 432.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.9610f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B6D2A0u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.9999f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B63260u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0059f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80B75320u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0059f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7285f, 0.4922f, 0.7969f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8809f, 0.4922f, 0.9492f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7988f, 0.4922f, 0.8672f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1777f, 0.4922f, 0.2461f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.2559f, 0.4922f, 0.3242f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8848f, 0.7051f, 1.0000f, 0.8203f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.6504f, 0.4922f, 0.7188f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9629f, 0.7949f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5723f, 0.4922f, 0.6406f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4902f, 0.4922f, 0.5586f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4121f, 0.4922f, 0.4805f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.3379f, 0.4922f, 0.4062f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0137f, 0.4922f, 0.0820f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BC3DE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0059f, 0.0957f, 0.4961f, 0.1641f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BF7FA0u, 202.f, 250.f, 335.f, 382.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BC3DE0u, 1.f, -1.f, 656.f, 484.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8848f, 0.7051f, 1.0000f, 0.8203f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80BFE000u, 75.f, 51.f, 206.f, 182.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0097f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BFBFE0u, 202.f, 51.f, 335.f, 126.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4462f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BF9FC0u, 204.f, 122.f, 335.f, 254.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BB3DA0u, 218.f, 86.f, 332.f, 286.f, 3, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.4297f, 0.7656f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* right, uv, marker part */
    {{0x80BBBDC0u, 450.f, 397.f, 484.f, 436.f, 0, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2402f, 0.7090f, 0.3555f, 0.8438f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80AE2DC0u, 120.f, 418.f, 526.f, 444.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AE2DC0u, 521.f, 320.f, 645.f, 444.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5332f, 0.0020f, 1.0000f, 0.4688f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AE2DC0u, 0.f, 320.f, 124.f, 444.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5332f, 0.0020f, 1.0000f, 0.4688f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AE2DC0u, 120.f, 418.f, 224.f, 444.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AEADE0u, 0.f, 439.f, 669.f, 484.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4980f, 0.8418f, 0.6328f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AEADE0u, 632.f, 267.f, 646.f, 324.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9629f, 0.7949f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AEADE0u, 632.f, 214.f, 646.f, 271.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9629f, 0.7949f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AEADE0u, 632.f, 161.f, 646.f, 218.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9629f, 0.7949f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AEADE0u, 0.f, 267.f, 14.f, 324.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9629f, 0.7949f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AEADE0u, 0.f, 214.f, 14.f, 271.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9629f, 0.7949f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AEADE0u, 0.f, 161.f, 14.f, 218.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9629f, 0.7949f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80AD2D80u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80ACAD60u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* stretch, uv, marker part */
    {{0x80ADADA0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1738f, 0.3555f, 0.3281f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80ADADA0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0332f, 0.0215f, 1.0000f, 0.1758f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80ADADA0u, 248.f, 39.f, 344.f, 83.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1738f, 0.3555f, 0.3281f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BBBDC0u, 271.f, 42.f, 325.f, 88.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.6895f, 0.1953f, 0.8516f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x80BBBDC0u, 15.f, 40.f, 275.f, 86.f, 2, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5098f, 1.0000f, 0.6719f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* left, uv, marker part */
    {{0x807BE300u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* center, marker part */
    {{0x807C6320u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AD2D80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000005u},   /* center, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BCBE00u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8457f, 0.1660f, 1.0039f, 0.3125f, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BCBE00u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1699f, 0.1602f, 0.3164f, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BCBE00u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1582f, 0.1660f, 0.3398f, 0.3125f, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BCBE00u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6934f, 0.1699f, 0.8359f, 0.3164f, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BCBE00u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5098f, 0.1699f, 0.6836f, 0.3164f, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 298.f, 197.f, 348.f, 271.f, 0, 0x80BCBE00u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5098f, 0.1699f, 0.6836f, 0.3164f, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BCBE00u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3418f, 0.1660f, 0.5078f, 0.3125f, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BCBE00u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0059f, 0.0020f, 0.1406f, 0.1523f, 1, 0.0020f, 0.0020f, 0.3906f, 0.0820f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BC3DE0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0098f, 0.3340f, 0.1680f, 0.4766f, 1, 0.7285f, 0.8770f, 0.8242f, 0.9727f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80BBBDC0u, 170.f, 213.f, 215.f, 254.f, 0, 0x80BC3DE0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0098f, 0.3340f, 0.1680f, 0.4766f, 1, 0.7285f, 0.8770f, 0.8242f, 0.9727f}, 0x00000005u},   /* center, uv, marker part */
    {{0x80B33A40u, 220.f, 103.f, 410.f, 380.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7637f, 0.9316f, 0.8320f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B33A40u, 31.f, 104.f, 222.f, 352.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9316f, 0.9316f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80BCBCA0u, 224.f, -243.f, 714.f, 246.f, 3, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0176f, 0.3965f, 0.1328f, 0.5117f}, 0x0000000Au},   /* right, uv, marker part */
    {{0x80B73B40u, -9.f, -4.f, 681.f, 494.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7715f, 0.8301f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B23A00u, 0.f, 0.f, 260.f, 228.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1270f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B3BA60u, -6.f, -6.f, 649.f, 486.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8262f, 0.1758f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B73B40u, -3.f, -4.f, 657.f, 491.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7715f, 0.8301f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, -283.f, -395.f, 333.f, 178.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1270f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B53AC0u, 189.f, -254.f, 823.f, 380.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, -178.f, 31.f, 269.f, 534.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1270f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B53AC0u, 148.f, 66.f, 612.f, 628.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B73B40u, -192.f, -196.f, 843.f, 679.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7715f, 0.8301f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B7BB60u, -75.f, -347.f, 434.f, 515.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B7BB60u, -81.f, -345.f, 440.f, 513.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B7BB60u, 216.f, -432.f, 613.f, 464.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B7BB60u, 172.f, -169.f, 721.f, 681.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B73B40u, -183.f, -189.f, 829.f, 680.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7715f, 0.8301f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80C23E00u, -176.f, 102.f, 248.f, 527.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80C13DC0u, -82.f, -183.f, 330.f, 200.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.8750f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BA3C00u, -301.f, -250.f, 314.f, 282.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BA3C00u, -714.f, -611.f, 727.f, 643.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BA3C00u, -418.f, -357.f, 552.f, 424.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BB3C40u, -588.f, -124.f, 245.f, 633.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BABC20u, 47.f, -149.f, 832.f, 344.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BABC20u, -160.f, -291.f, 611.f, 193.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BABC20u, -280.f, -50.f, 580.f, 759.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B3BA60u, -184.f, -193.f, 828.f, 672.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8262f, 0.1758f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B73B40u, -16.f, -31.f, 662.f, 495.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7715f, 0.8301f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B4BAA0u, -424.f, 34.f, 210.f, 668.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80C1BDE0u, 150.f, 196.f, 575.f, 620.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B1B9E0u, 256.f, 224.f, 516.f, 484.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B7BB60u, 254.f, -221.f, 521.f, 481.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B7BB60u, 293.f, -566.f, 744.f, 597.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80C0BDA0u, 244.f, -89.f, 657.f, 294.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.8750f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BABC20u, 323.f, -111.f, 999.f, 481.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BABC20u, 90.f, 226.f, 837.f, 701.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BBBC60u, 244.f, 114.f, 974.f, 844.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B5BAE0u, 66.f, 235.f, 682.f, 808.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.8750f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B63B00u, 475.f, 160.f, 775.f, 675.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BBBC60u, 398.f, 231.f, 924.f, 757.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.5059f, 1.0000f, 0.6211f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80AD38C0u, 0.f, 0.f, 260.f, 260.f, 1, 0x80AD38C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x807D0360u, 537.f, 350.f, 595.f, 390.f, 0, 0x80AD38C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0098f, 0.7129f, 0.4297f, 0.9922f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B2BA20u, 256.f, 0.f, 516.f, 228.f, 1, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1270f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B23A00u, 0.f, 0.f, 260.f, 228.f, 1, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1270f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B8BBA0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5020f, 1.0000f, 0.5859f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B2BA20u, 40.f, 126.f, 61.f, 147.f, 2, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0137f, 0.0957f, 0.0781f, 0.1602f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* left, uv, marker part */
    {{0x80B2BA20u, 38.f, 108.f, 254.f, 128.f, 2, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0098f, 0.0059f, 0.8359f, 0.0703f}, 0x0000000Au},   /* left, uv */
    {{0x80B2BA20u, -56.f, -14.f, 670.f, 522.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3535f, 0.6348f, 0.5234f, 0.8047f}, 0x0000000Au},   /* stretch, uv */
    {{0x80B2BA20u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u}, 0x0000000Au},   /* center */
    {{0x80B2BA20u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6309f, 0.4863f, 0.6914f, 0.5273f}, 0x0000000Au},   /* center, uv */
    {{0x80B2BA20u, 421.f, 302.f, 573.f, 316.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0059f, 0.4238f, 0.5820f, 0.4609f}, 0x0000000Au},   /* center, uv */
    {{0x80B2BA20u, 569.f, 302.f, 589.f, 317.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4512f, 0.4863f, 0.5117f, 0.5273f}, 0x0000000Au},   /* center, uv */
    {{0x80B2BA20u, 584.f, 303.f, 604.f, 318.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3574f, 0.4863f, 0.4180f, 0.5273f}, 0x0000000Au},   /* center, uv */
    {{0x80B2BA20u, 583.f, 302.f, 603.f, 317.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4512f, 0.4863f, 0.5117f, 0.5273f}, 0x0000000Au},   /* center, uv */
    {{0x80B2BA20u, 584.f, 302.f, 604.f, 317.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5410f, 0.4863f, 0.6016f, 0.5273f}, 0x0000000Au},   /* center, uv */
    {{0x80B2BA20u, 584.f, 302.f, 604.f, 317.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.6309f, 0.4863f, 0.6914f, 0.5273f}, 0x0000000Au},   /* center, uv */
    {{0x807BE300u, 421.f, 297.f, 438.f, 319.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.5469f, 0.0508f, 0.6172f}, 0x0000000Au},   /* center, uv */
    {{0x807BE300u, 434.f, 297.f, 444.f, 319.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7031f, 0.6250f, 0.7266f, 0.6953f}, 0x0000000Au},   /* center, uv */
    {{0x807BE300u, 440.f, 297.f, 458.f, 319.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0781f, 0.7031f, 0.1328f, 0.7734f}, 0x0000000Au},   /* center, uv */
    {{0x807BE300u, 454.f, 297.f, 470.f, 319.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3906f, 0.6250f, 0.4375f, 0.6953f}, 0x0000000Au},   /* center, uv */
    {{0x807BE300u, 474.f, 297.f, 485.f, 319.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7812f, 0.3125f, 0.8086f, 0.3828f}, 0x0000000Au},   /* center, uv */
    {{0x80B2BA20u, 32.f, 286.f, 72.f, 306.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0098f, 0.1777f, 0.1484f, 0.2383f}, 0x0000000Au},   /* center, uv */
    {{0x80B2BA20u, 68.f, 286.f, 306.f, 312.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0059f, 0.2559f, 0.9180f, 0.3438f}, 0x0000000Au},   /* center, uv */
    {{0x80BF3D40u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, marker part */
    {{0x80BF3D40u, 152.f, 256.f, 492.f, 264.f, 0, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.9668f, 1.0000f, 0.9844f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B3BA60u, -27.f, 99.f, 381.f, 114.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5918f, 1.0000f, 0.7188f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B3BA60u, 377.f, 99.f, 647.f, 243.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.5820f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80AD38C0u, 382.f, 0.f, 647.f, 263.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80ACB8A0u, 552.f, 74.f, 781.f, 90.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0566f, 0.9629f, 0.9336f, 1.0039f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80ACB8A0u, 392.f, 74.f, 621.f, 90.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0566f, 0.9629f, 0.9336f, 1.0039f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B2BA20u, -56.f, -14.f, 670.f, 522.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3535f, 0.6348f, 0.5234f, 0.8047f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B3BA60u, -6.f, -6.f, 649.f, 486.f, 1, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8262f, 0.1758f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B73B40u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B33A40u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B3BA60u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B5BAE0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B6BB20u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B53AC0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B63B00u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B7BB60u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80C2BE20u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80BA3C00u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80BABC20u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80BBBC60u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B93BC0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80C0BDA0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.500f, 0, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B43A80u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80C23E00u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B83B80u, 1.500f, 0, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, marker part */
    {{0x80BB3C40u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, marker part */
    {{0x80B23A00u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B4BAA0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80C13DC0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B83B80u, 1.500f, 0, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, marker part */
    {{0x80B53AC0u, 119.f, 57.f, 629.f, 655.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B73B40u, -227.f, -239.f, 878.f, 722.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7715f, 0.8301f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B7BB60u, -83.f, -388.f, 456.f, 522.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B7BB60u, -92.f, -386.f, 464.f, 520.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B7BB60u, 156.f, -184.f, 744.f, 715.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5859f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B73B40u, -218.f, -231.f, 864.f, 722.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7715f, 0.8301f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80C23E00u, -210.f, 66.f, 249.f, 525.f, 0, 0x80B83B80u, 1.500f, 0, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80C13DC0u, -88.f, -224.f, 356.f, 193.f, 0, 0x80B83B80u, 1.500f, 0, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.8750f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80BA3C00u, -364.f, -326.f, 293.f, 257.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80BA3C00u, -807.f, -721.f, 735.f, 653.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80BA3C00u, -519.f, -453.f, 512.f, 409.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80BB3C40u, -694.f, -215.f, 200.f, 610.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80BABC20u, 66.f, -170.f, 889.f, 389.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B73B40u, -16.f, -31.f, 662.f, 495.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7715f, 0.8301f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B3BA60u, -219.f, -235.f, 863.f, 713.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8262f, 0.1758f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BABC20u, -367.f, -108.f, 559.f, 771.f, 0, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B3BA60u, -70.f, -64.f, 714.f, 543.f, 1, 0x80B83B80u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8262f, 0.1758f, 1.0000f, 1, 0.0020f, 0.7871f, 1.0000f, 0.9023f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B3BA60u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, marker part */
    {{0x80B93BC0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B93BC0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4941f, 0.0020f, 1.0000f, 0.6250f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x00000000u, 31.f, 230.f, 617.f, 309.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.1582f, 0.7812f, 0.3125f}, 0x0000000Au},   /* stretch, marker part */
    {{0x00000000u, -36.f, 110.f, 666.f, 228.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.1582f, 0.7812f, 0.3125f}, 0x0000000Au},   /* stretch, marker part */
    {{0x809F9700u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0078f, 0.8555f, 0.0625f, 0.9258f, 1, 0.0020f, 0.0098f, 0.9570f, 0.1641f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809F9700u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0625f, 0.8555f, 0.1250f, 0.9258f, 1, 0.0020f, 0.0098f, 0.9570f, 0.1641f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809F9700u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.8555f, 0.1797f, 0.9258f, 1, 0.0020f, 0.0098f, 0.9570f, 0.1641f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x00000000u, 3.f, 226.f, 627.f, 344.f, 1, 0x80B63B00u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.3848f, 1.0000f, 0.7734f}, 0x0000000Au},   /* stretch, marker part */
    {{0x00000000u, 4.f, 114.f, 667.f, 221.f, 1, 0x80B63B00u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.3848f, 1.0000f, 0.7734f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B4BAA0u, 23.f, 64.f, 97.f, 108.f, 2, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0098f, 0.2734f, 0.1641f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* left, uv, marker part */
    {{0x80B4BAA0u, 87.f, 63.f, 291.f, 107.f, 2, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1582f, 0.7812f, 0.3125f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* left, uv, marker part */
    {{0x80AFB960u, 384.f, 0.f, 644.f, 260.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B2BA20u, -142.f, -14.f, 690.f, 544.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3535f, 0.6348f, 0.5234f, 0.8047f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B43A80u, 178.f, 402.f, 216.f, 440.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7285f, 0.1543f, 0.8555f, 0.2812f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B43A80u, 24.f, 402.f, 60.f, 440.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8691f, 0.1543f, 0.9961f, 0.2812f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80AF3940u, 384.f, 0.f, 644.f, 260.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 434.f, 130.f, 616.f, 158.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0293f, 0.3262f, 0.7188f, 0.4219f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B43A80u, 436.f, 105.f, 552.f, 137.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5645f, 0.6074f, 1.0000f, 0.7148f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B43A80u, 30.f, 128.f, 212.f, 156.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.1895f, 0.6914f, 0.2852f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B43A80u, 42.f, 105.f, 158.f, 137.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5645f, 0.7246f, 1.0000f, 0.8320f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80AEB920u, -5.f, 0.f, 125.f, 263.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.4805f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80AEB920u, 404.f, 99.f, 649.f, 337.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, -3.4f, 0, 1, 0.0449f, 0.0879f, 0.9805f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B63B00u, 32.f, 154.f, 218.f, 200.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.4980f, 0.7109f, 0.6602f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    /* 2026-11-30 (play_1130_073905.q1, Japanese File Select): the player-number badges (this atlas's other parts) drawn
     * over the main-character rows stay with those rows (Center); left to the automatic layout they slid over the names */
    {{0x80B63B00u, 32.f, 154.f, 218.f, 340.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, marker part */
    {{0x80B139C0u, -104.f, 0.f, 156.f, 260.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B03980u, 128.f, 0.f, 388.f, 260.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 24.f, 90.f, 653.f, 366.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9434f, 0.0020f, 1.0000f, 0.0586f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B4BAA0u, 42.f, 111.f, 596.f, 131.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3926f, 0.3457f, 0.7812f, 0.4062f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80ACB8A0u, -5.f, 80.f, 653.f, 141.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.6816f, 1.0000f, 0.8945f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80ACB8A0u, -78.f, 105.f, 694.f, 122.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.9473f, 1.0000f, 0.9961f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B4BAA0u, 22.f, 109.f, 73.f, 203.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7402f, 0.3379f, 0.9219f, 0.6875f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 255.f, 129.f, 341.f, 168.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0293f, 0.2324f, 0.3516f, 0.4062f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B43A80u, 31.f, 129.f, 257.f, 168.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0076f, 0.0098f, 0.8828f, 0.1836f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80AE3900u, 121.f, 0.f, 386.f, 111.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B33A40u, 512.f, 0.f, 644.f, 260.f, 1, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B33A40u, 512.f, 256.f, 644.f, 484.f, 1, 0x80B139C0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 0.5000f, 0.8750f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B1B9E0u, -104.f, 0.f, 156.f, 260.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au, 1},   /* stretch, hunters, uv, marker part */
    {{0x80B63B00u, 0.f, 0.f, 0.f, 0.f, 2, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.3848f, 1.0000f, 0.7734f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* left, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.1662f, 0.1250f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.1662f, 0.3750f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.2066f, 0.3750f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2066f, 0.1875f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.2066f, 0.1250f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.1515f, 0.1875f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.1515f, 0.3750f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.1515f, 0.1250f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B33A40u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4043f, 0.6895f, 1.0000f, 0.8555f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B3BA60u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5957f, 1.0000f, 0.7109f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B33A40u, 27.f, 193.f, 184.f, 240.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 2.5f, 0, 1, 0.4043f, 0.6895f, 1.0000f, 0.8555f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B33A40u, 27.f, 146.f, 184.f, 194.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 2.5f, 0, 1, 0.4043f, 0.6895f, 1.0000f, 0.8555f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B3BA60u, 20.f, 147.f, 331.f, 194.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5957f, 1.0000f, 0.7109f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B4BAA0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7715f, 0.8789f, 0.8125f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B4BAA0u, 209.f, 74.f, 438.f, 90.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7715f, 0.8789f, 0.8125f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 0.f, 0.f, 0.f, 0.f, 3, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8965f, 0.6270f, 0.9922f, 0.7539f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* right, uv, marker part */
    {{0x80B43A80u, 580.f, 249.f, 609.f, 286.f, 3, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8965f, 0.6270f, 0.9922f, 0.7539f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* right, uv, marker part */
    {{0x80B43A80u, 580.f, 171.f, 609.f, 208.f, 3, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8965f, 0.4395f, 0.9922f, 0.5664f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* right, uv, marker part */
    {{0x807C6320u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, marker part */
    {{0x80B43A80u, 407.f, 166.f, 655.f, 222.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7637f, 0.7988f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 181.f, 166.f, 441.f, 222.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7988f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 309.f, 230.f, 617.f, 309.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3753f, 0.3085f, 1.0000f, 0.3791f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 203.f, 280.f, 463.f, 336.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7988f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 429.f, 280.f, 845.f, 336.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7988f, 0.4023f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, -201.f, 166.f, 215.f, 222.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.7988f, 0.4023f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B0B9A0u, 128.f, 256.f, 388.f, 516.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 31.f, 118.f, 617.f, 198.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9445f, 0.0038f, 0.9992f, 0.0500f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 252.f, 118.f, 617.f, 198.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9434f, 0.0097f, 0.9896f, 0.0440f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B43A80u, 31.f, 230.f, 617.f, 309.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9445f, 0.0038f, 0.9992f, 0.0500f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B53AC0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B33A40u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 2.5f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B43A80u, 31.f, 119.f, 311.f, 198.f, 2, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.3714f, 0.2090f, 1.0000f, 0.2813f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* left, uv, marker part */
    {{0x80B43A80u, 34.f, 170.f, 200.f, 192.f, 2, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0254f, 0.6387f, 0.6523f, 0.7031f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* left, uv, marker part */
    {{0x80B43A80u, -11.f, 280.f, 237.f, 336.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7637f, 0.7988f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B4BAA0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.6348f, 0.1289f, 0.7617f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B4BAA0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1465f, 0.6348f, 0.2617f, 0.7500f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80B43A80u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.9434f, 0.0020f, 1.0000f, 0.0586f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B4BAA0u, -6.f, 109.f, 45.f, 203.f, 0, 0x80AE3900u, 1.000f, 1, 0, 1, 0.0f, 0, 1, 0.7402f, 0.3379f, 0.9219f, 0.6875f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80ACB8A0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.6816f, 1.0000f, 0.8945f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x809F9700u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.7812f, 0.1797f, 0.8516f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809F9700u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0078f, 0.7812f, 0.0625f, 0.8516f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809F9700u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0625f, 0.7812f, 0.1250f, 0.8516f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.1367f, 0.3750f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.2500f, 0.1250f, 0.3750f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.2500f, 0.2500f, 0.3750f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.2500f, 0.3750f, 0.3750f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.1367f, 0.1875f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.1367f, 0.1250f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.1250f, 0.3750f, 0.1875f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.1250f, 0.2500f, 0.1875f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.1250f, 0.1250f, 0.1875f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.2500f, 0.0000f, 0.3750f, 0.1250f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0000f, 0.0000f, 0.1250f, 0.1250f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.2500f, 0.1250f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x809E96E0u, 460.f, 132.f, 496.f, 168.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.1250f, 0.0000f, 0.2500f, 0.1250f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x807BE300u, 0.f, 0.f, 0.f, 0.f, 0, 0x80AE3900u}, 0x0000000Au},   /* center */
    {{0x80AEB920u, 402.f, 99.f, 646.f, 337.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, -3.3f, 0, 1, 0.0371f, 0.0879f, 0.9727f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B2BA20u, 38.f, 103.f, 254.f, 124.f, 2, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0098f, 0.0059f, 0.8359f, 0.0703f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* left, uv, marker part */
    {{0x80ACB8A0u, 177.f, 68.f, 652.f, 91.f, 1, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.1406f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4141f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80C03D80u, 226.f, 271.f, 486.f, 299.f, 0, 0x80AE3900u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.9082f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, uv, marker part */
    {{0x80AFB960u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u}, 0x0000000Au},   /* stretch */
    {{0x80AF3940u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u}, 0x0000000Au},   /* stretch */
    {{0x80AEB920u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u}, 0x0000000Au},   /* stretch */
    {{0x80AE3900u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u}, 0x0000000Au},   /* stretch */
    {{0x80ADB8E0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u}, 0x0000000Au},   /* stretch */
    {{0x80C3BE60u, 0.f, 0.f, 0.f, 0.f, 1, 0x80AE3900u}, 0x0000000Au},   /* stretch */
    {{0x80C3BE60u, 0.f, 0.f, 0.f, 0.f, 1, 0x80C3BE60u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0410f, 0.1699f, 0.7461f, 0.1953f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80C3BE60u, 0.f, 0.f, 0.f, 0.f, 1, 0x80C3BE60u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0449f, 0.1113f, 0.6680f, 0.1367f, 1, 0.0410f, 0.1699f, 0.7461f, 0.1953f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80C3BE60u, 0.f, 0.f, 0.f, 0.f, 1, 0x80C3BE60u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0410f, 0.1699f, 0.7461f, 0.1953f, 1, 0.0410f, 0.1699f, 0.7461f, 0.1953f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BF3D40u, 0.f, 0.f, 0.f, 0.f, 1, 0x80BEBD20u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.9668f, 1.0000f, 0.9844f, 1, 0.0020f, 0.4316f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BF3D40u, 152.f, 319.f, 492.f, 328.f, 1, 0x80BEBD20u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.9668f, 1.0000f, 0.9844f, 1, 0.0020f, 0.4316f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BF3D40u, 152.f, 337.f, 492.f, 345.f, 1, 0x80BEBD20u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.9668f, 1.0000f, 0.9844f, 1, 0.0020f, 0.4316f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BF3D40u, 152.f, 330.f, 492.f, 338.f, 1, 0x80BEBD20u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.9668f, 1.0000f, 0.9844f, 1, 0.0020f, 0.4316f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80BF3D40u, 152.f, 304.f, 492.f, 312.f, 1, 0x80BEBD20u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.9668f, 1.0000f, 0.9844f, 1, 0.0020f, 0.4316f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80ACB8A0u, 320.f, 74.f, 549.f, 90.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0566f, 0.9629f, 0.9336f, 1.0039f, 1, 0.0020f, 0.0098f, 0.9570f, 0.1641f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80ACB8A0u, 177.f, 68.f, 652.f, 91.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.1406f, 1, 0.0020f, 0.0098f, 0.9570f, 0.1641f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80AD38C0u, 382.f, 0.f, 647.f, 263.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.0020f, 0.0098f, 0.9570f, 0.1641f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B3BA60u, -27.f, 99.f, 381.f, 114.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5918f, 1.0000f, 0.7188f}, 0x0000000Au},   /* stretch, uv */
    {{0x80B3BA60u, 377.f, 99.f, 647.f, 243.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 0.5820f}, 0x0000000Au},   /* stretch, uv */
    {{0x80AEB920u, 402.f, 99.f, 646.f, 337.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, -3.3f, 0, 1, 0.0371f, 0.0879f, 0.9727f, 1.0000f}, 0x0000000Au},   /* stretch, uv */
    {{0x80AD38C0u, 382.f, 0.f, 647.f, 263.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv */
    {{0x00000000u, 411.f, 240.f, 671.f, 323.f, 0, 0x80B4BAA0u}, 0x0000000Au},   /* center */
    {{0x80B3BA60u, 411.f, 240.f, 671.f, 323.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5957f, 1.0000f, 0.7109f}, 0x0000000Au},   /* center, uv */
    {{0x80B4BAA0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.7285f, 0.1543f, 0.8555f, 0.2812f}, 0x0000000Au},   /* center, uv */
    {{0x80B4BAA0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.8691f, 0.1543f, 0.9961f, 0.2812f}, 0x0000000Au},   /* center, uv */
    {{0x80B4BAA0u, 222.f, 122.f, 338.f, 150.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.5645f, 0.7324f, 0.9961f, 0.8242f}, 0x0000000Au},   /* center, uv */
    {{0x80B0B9A0u, 128.f, 0.f, 388.f, 260.f, 1, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, uv */
    {{0x80B0B9A0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x0000000Au},   /* center, uv */
    {{0x80B4BAA0u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0293f, 0.3262f, 0.7188f, 0.4180f}, 0x0000000Au},   /* center, uv */
    {{0x80B33A40u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.4043f, 0.6895f, 1.0000f, 0.8555f}, 0x0000000Au},   /* center, uv */
    {{0x80B3BA60u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.5957f, 1.0000f, 0.7109f}, 0x0000000Au},   /* center, uv */
    {{0x80B33A40u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u, 1.000f, 1, 0, 0, 2.5f}, 0x0000000Au},   /* center */
    {{0x807BE300u, 0.f, 0.f, 0.f, 0.f, 0, 0x80B4BAA0u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 242.f, 411.f, 257.f, 433.f, 0, 0x80B4BAA0u}, 0x0000000Au},   /* center */
    {{0x80B4BAA0u, 29.f, 122.f, 210.f, 150.f, 2, 0x80B4BAA0u, 1.000f, 1, 0, 0, 2.5f, 0, 1, 0.0293f, 0.3262f, 0.7188f, 0.4180f}, 0x0000000Au},   /* left, uv */
    {{0x807C6320u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BEBD20u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4297f}, 0x0000000Au},   /* center, marker part */
    {{0x807BE300u, 0.f, 0.f, 0.f, 0.f, 0, 0x80BEBD20u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.0020f, 1.0000f, 0.4297f}, 0x0000000Au},   /* center, marker part */
    /* Tutorial (scene 24, play_1111_204917.q1): the 3x3 backdrop of 256x256 tiles at (256i, 256j), texcoords
     * (1/512,1/512)-(1,1), behind every tutorial page. Any texture (no heap address), exact rectangle + uv; exact rows
     * also outrank the illust_demo Center policy the tutorial runs under (command_processor.cpp). */
    {{0x00000000u, -2.f, -2.f, 258.f, 258.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
    {{0x00000000u, 254.f, -2.f, 514.f, 258.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
    {{0x00000000u, 510.f, -2.f, 770.f, 258.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
    {{0x00000000u, -2.f, 254.f, 258.f, 514.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
    {{0x00000000u, 254.f, 254.f, 514.f, 514.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
    {{0x00000000u, 510.f, 254.f, 770.f, 514.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
    {{0x00000000u, -2.f, 510.f, 258.f, 770.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
    {{0x00000000u, 254.f, 510.f, 514.f, 770.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
    {{0x00000000u, 510.f, 510.f, 770.f, 770.f, 1, 0x00000000u, 1.000f, 1, 0, 0, 0.0f, 1, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f}, 0x00000018u},   /* stretch, exact, uv */
};
const OvRule kBuiltinRules[] = {
    // Legacy title-only exceptions selected from the title recording.
    {{0x80BBBC60u, 285.f, 161.f, 1113.f, 989.f, 1, 0x80BCBCA0u, 1.500f, 0, 0, 0, 0.0f, 0, 1, 0.0020f, 0.0020f, 1.0000f, 1.0000f, 1, 0.8105f, 0.0020f, 0.8906f, 0.7109f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B93BC0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80BEBD20u, 1.000f, 1, 0, 0, 0.0f, 0, 0, 0.0000f, 0.0000f, 0.0000f, 0.0000f, 1, 0.0020f, 0.4316f, 1.0000f, 1.0000f}, 0x0000000Au},   /* stretch, marker part */
    {{0x80B3BA60u, -64.f, -57.f, 707.f, 536.f, 1, 0x80BCBCA0u, 1.000f, 1, 0, 0, 0.0f, 0, 1, 0.0020f, 0.8262f, 0.1758f, 1.0000f, 1, 0.7051f, 0.0020f, 0.7852f, 0.7305f}, 0x0000000Au},   /* stretch, uv, marker part */
    {{0x80B3BA60u, -6.f, -6.f, 649.f, 486.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80B3BA60u, 26.f, 238.f, 337.f, 285.f, 0, 0x80B4BAA0u}, 0x0000000Au},   /* center */
    {{0x80BE3D00u, 344.f, 418.f, 554.f, 444.f, 0, 0x80B139C0u, 1.000f, 1, 0, 0, -8.7f}, 0x0000000Au},   /* center */
    {{0x80BE3D00u, 148.f, 419.f, 356.f, 445.f, 0, 0x80B139C0u, 1.000f, 1, 0, 0, -8.7f}, 0x0000000Au},   /* center */
    {{0x80BE3D00u, 520.f, 417.f, 632.f, 444.f, 0, 0x80B139C0u, 1.000f, 1, 0, 0, -8.7f}, 0x0000000Au},   /* center */
    {{0x80B2BA20u, 256.f, 0.f, 516.f, 228.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80C43E80u, 64.f, 53.f, 394.f, 213.f, 0, 0x80B139C0u}, 0x0000000Au},   /* center */
    {{0x80C43E80u, 390.f, 53.f, 720.f, 213.f, 0, 0x80B139C0u}, 0x0000000Au},   /* center */
    {{0x80BEBD20u, 319.f, 63.f, 579.f, 213.f, 0, 0x80B139C0u}, 0x0000000Au},   /* center */
    {{0x80BEBD20u, 63.f, 86.f, 323.f, 200.f, 0, 0x80B139C0u}, 0x0000000Au},   /* center */
    {{0x80BF3D40u, 152.f, 223.f, 492.f, 231.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 251.f, 492.f, 259.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 375.f, 492.f, 383.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 403.f, 492.f, 411.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 385.f, 492.f, 394.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 235.f, 492.f, 243.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 391.f, 492.f, 399.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 218.f, 492.f, 226.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 408.f, 492.f, 416.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 370.f, 492.f, 378.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BF3D40u, 152.f, 256.f, 492.f, 264.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80B33A40u, 512.f, 0.f, 644.f, 260.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80B73B40u, -9.f, -4.f, 681.f, 494.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80B93BC0u, 359.f, -39.f, 1027.f, 577.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80B73B40u, -26.f, -9.f, 686.f, 523.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80B53AC0u, 240.f, -58.f, 563.f, 264.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B63B00u, 559.f, -58.f, 722.f, 264.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C0BDA0u, 245.f, -73.f, 625.f, 275.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C2BE20u, 553.f, -6.f, 783.f, 348.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C13DC0u, -71.f, -141.f, 308.f, 207.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B43A80u, -78.f, -58.f, 244.f, 224.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C2BE20u, 553.f, -6.f, 783.f, 348.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C13DC0u, -88.f, -232.f, 360.f, 191.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80BA3C00u, -537.f, -471.f, 505.f, 405.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80BABC20u, -284.f, -399.f, 531.f, 162.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80BABC20u, -382.f, -119.f, 555.f, 772.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B43A80u, -293.f, -467.f, 378.f, 165.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B4BAA0u, -484.f, -30.f, 211.f, 665.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B53AC0u, 183.f, -276.f, 878.f, 419.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B43A80u, -219.f, -13.f, 277.f, 532.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B53AC0u, 114.f, 55.f, 632.f, 660.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C0BDA0u, 245.f, -104.f, 693.f, 319.f, 0, 0x80BC3C80u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C23E00u, -213.f, 82.f, 245.f, 539.f, 0, 0x80BC3C80u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B23A00u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B63B00u}, 0x0000000Au},   /* stretch */
    {{0x80B33A40u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B63B00u}, 0x0000000Au},   /* stretch */
    {{0x80B43A80u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B63B00u}, 0x0000000Au},   /* stretch */
    {{0x80B53AC0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B63B00u}, 0x0000000Au},   /* stretch */
    {{0x80B0B9A0u, 128.f, 0.f, 388.f, 260.f, 1, 0x80B4BAA0u}, 0x0000000Au},   /* stretch */
    {{0x80B8BBA0u, 0.f, 0.f, 0.f, 0.f, 1, 0x80B3BA60u}, 0x0000000Au},   /* stretch */
    {{0x807CE340u, 0.f, 0.f, 0.f, 0.f, 3}, 0x0000000Au},   /* right */
    {{0x80C33E40u, 47.f, 30.f, 337.f, 284.f, 0}, 0x0000000Au},   /* center */
    {{0x80C33E40u, 270.f, 215.f, 521.f, 411.f, 0}, 0x0000000Au},   /* center */
    {{0x80C33E40u, 253.f, 184.f, 454.f, 608.f, 0}, 0x0000000Au},   /* center */
    {{0x80B33A40u, 512.f, 256.f, 644.f, 484.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BD3CC0u, -8.f, -7.f, 646.f, 495.f, 1, 0x80BFBD60u}, 0x0000000Au},   /* stretch */
    {{0x80B6BB20u, 648.f, -209.f, 1025.f, 295.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80BABC20u, 628.f, 80.f, 1133.f, 585.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B6BB20u, 498.f, 430.f, 938.f, 980.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B63B00u, 683.f, -72.f, 1151.f, 540.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C2BE20u, 539.f, 166.f, 998.f, 635.f, 1, 0x80B139C0u, 1.500f, 0}, 0x0000000Au},   /* stretch */
    {{0x80B1B9E0u, 256.f, 224.f, 516.f, 484.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80B23A00u, 0.f, 0.f, 260.f, 228.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80B139C0u, 0.f, 224.f, 260.f, 484.f, 1, 0x80B139C0u}, 0x0000000Au},   /* stretch */
    {{0x80BABC20u, 300.f, -86.f, 825.f, 340.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B5BAE0u, 306.f, -369.f, 833.f, 203.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B4BAA0u, -57.f, -520.f, 497.f, 111.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80BB3C40u, -794.f, -315.f, 157.f, 575.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C0BDA0u, 246.f, -112.f, 717.f, 336.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B73B40u, -259.f, -279.f, 910.f, 764.f, 1, 0x80BCBCA0u}, 0x0000000Au},   /* stretch */
    {{0x80B7BB60u, -93.f, -421.f, 480.f, 522.f, 0, 0x80BCBCA0u}, 0x0000000Au},   /* center */
    {{0x80B7BB60u, -104.f, -420.f, 491.f, 521.f, 0, 0x80BCBCA0u}, 0x0000000Au},   /* center */
    {{0x80C23E00u, -241.f, 30.f, 250.f, 521.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B5BAE0u, -18.f, 215.f, 687.f, 886.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B7BB60u, 139.f, -192.f, 768.f, 744.f, 0, 0x80BCBCA0u}, 0x0000000Au},   /* center */
    {{0x80C1BDE0u, 94.f, 181.f, 585.f, 672.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B6BB20u, 600.f, 263.f, 791.f, 594.f, 0, 0x80BC3C80u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C2BE20u, 571.f, 25.f, 894.f, 448.f, 0, 0x80BC3C80u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B6BB20u, 538.f, 258.f, 687.f, 516.f, 0, 0x80BC3C80u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80BC3C80u, 81.f, 32.f, 570.f, 522.f, 3, 0x80BC3C80u}, 0x0000000Au},   /* right */
    {{0x80C2BE20u, 530.f, 289.f, 732.f, 599.f, 0, 0x80BC3C80u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80BE3D00u, 87.f, 3.f, 563.f, 473.f, 0, 0x80BC3C80u}, 0x0000000Au},   /* center */
    {{0x80B9BBE0u, -7.f, -11.f, 663.f, 493.f, 1, 0x80BC3C80u}, 0x0000000Au},   /* stretch */
    {{0x80B63B00u, 608.f, -120.f, 804.f, 268.f, 0, 0x80BC3C80u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C2BE20u, 409.f, 397.f, 744.f, 793.f, 1, 0x80BC3C80u, 1.500f, 0}, 0x0000000Au},   /* stretch */
    {{0x80BCBCA0u, 470.f, -115.f, 924.f, 339.f, 3, 0x80BC3C80u}, 0x0000000Au},   /* right */
    {{0x80C2BE20u, 580.f, 38.f, 949.f, 496.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C2BE20u, 440.f, 380.f, 759.f, 774.f, 0, 0x80BFBD60u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B6BB20u, 604.f, 264.f, 797.f, 599.f, 0, 0x80BFBD60u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B73B40u, -16.f, -31.f, 662.f, 495.f, 1, 0x80BFBD60u}, 0x0000000Au},   /* stretch */
    {{0x80C2BE20u, 577.f, 24.f, 916.f, 462.f, 0, 0x80BFBD60u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C13DC0u, -124.f, -353.f, 421.f, 171.f, 0, 0x80BFBD60u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C23E00u, -97.f, 165.f, 252.f, 514.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B4BAA0u, -55.f, 221.f, 249.f, 525.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B5BAE0u, 245.f, 259.f, 549.f, 525.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C1BDE0u, 203.f, 210.f, 552.f, 559.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B6BB20u, 545.f, 259.f, 699.f, 525.f, 0, 0x80C33E40u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B63B00u, 545.f, -41.f, 699.f, 263.f, 0, 0x80BFBD60u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C0BDA0u, 248.f, -52.f, 591.f, 259.f, 0, 0x80BFBD60u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C1BDE0u, 217.f, 214.f, 543.f, 540.f, 0, 0x80BFBD60u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80C23E00u, -73.f, 181.f, 254.f, 508.f, 0, 0x80BFBD60u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B73B40u, -9.f, -4.f, 681.f, 494.f, 1}, 0x0000000Au},   /* stretch */
    {{0x80B6BB20u, 599.f, 263.f, 790.f, 593.f, 0}, 0x0000000Au},   /* center */
    {{0x80BD3CC0u, -8.f, -7.f, 646.f, 495.f, 1, 0x00000000u, 1.500f, 0}, 0x0000000Au},   /* stretch */
    {{0x80C2BE20u, 575.f, 19.f, 903.f, 450.f, 0, 0x00000000u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80BE3D00u, 81.f, -2.f, 569.f, 478.f, 0, 0x80BFBD60u}, 0x0000000Au},   /* center */
    {{0x80B43A80u, -160.f, -120.f, 228.f, 220.f, 0, 0x80BFBD60u}, 0x0000000Au},   /* center */
    {{0x80BBBC60u, 173.f, 108.f, 710.f, 645.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x80B63B00u, 517.f, 292.f, 689.f, 721.f, 0, 0x80BCBCA0u, 1.500f, 0}, 0x0000000Au},   /* center */
    {{0x807BE300u, 261.f, 262.f, 278.f, 284.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 274.f, 262.f, 289.f, 284.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 291.f, 262.f, 301.f, 284.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 297.f, 262.f, 312.f, 284.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 329.f, 262.f, 346.f, 284.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 342.f, 262.f, 358.f, 284.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 354.f, 262.f, 372.f, 284.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 368.f, 262.f, 384.f, 284.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 256.f, 284.f, 273.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 269.f, 284.f, 283.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 279.f, 284.f, 293.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 301.f, 284.f, 316.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 312.f, 284.f, 328.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 333.f, 284.f, 350.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 346.f, 284.f, 362.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 358.f, 284.f, 376.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 372.f, 284.f, 388.f, 306.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 281.f, 306.f, 298.f, 328.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 294.f, 306.f, 309.f, 328.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 305.f, 306.f, 319.f, 328.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 315.f, 306.f, 331.f, 328.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 327.f, 306.f, 340.f, 328.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 336.f, 306.f, 346.f, 328.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 342.f, 306.f, 358.f, 328.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 354.f, 306.f, 364.f, 328.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 283.f, 328.f, 300.f, 350.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 296.f, 328.f, 311.f, 350.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 307.f, 328.f, 321.f, 350.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 317.f, 328.f, 327.f, 350.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 323.f, 328.f, 339.f, 350.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 335.f, 328.f, 350.f, 350.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 346.f, 328.f, 361.f, 350.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 240.f, 350.f, 257.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 253.f, 350.f, 267.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 263.f, 350.f, 277.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 273.f, 350.f, 283.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 297.f, 350.f, 313.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 309.f, 350.f, 319.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 324.f, 350.f, 343.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 339.f, 350.f, 355.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 351.f, 350.f, 366.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 362.f, 350.f, 377.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 379.f, 350.f, 393.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 389.f, 350.f, 405.f, 372.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x80BFBD60u, 192.f, 341.f, 452.f, 365.f, 0, 0x80BEBD20u}, 0x0000000Au},   /* center */
    {{0x807BE300u, 0.f, 0.f, 0.f, 0.f, 3, 0x80BEBD20u}, 0x0000000Au},   /* right */
    {{0x80BDBCE0u, 0.f, 0.f, 0.f, 0.f, 2, 0x80BEBD20u}, 0x0000000Au},   /* left */
    {{0x00000000u, 192.f, 260.f, 452.f, 374.f, 3, 0x80BEBD20u}, 0x0000000Au},   /* right */
};
std::vector<OvRule> g_userRules;
std::vector<OvRule> g_startRules;   /* empty: Revert drops every session rule */
struct Change { OvRule o; std::string line; };
std::vector<Change> g_changes;   /* anchor buttons pressed this session, for "Copy with Changes" */
PsoOverrideHistory<OvRule,Change> g_ruleHistory;
/* the same element tagged again: same scene / side / sub / texture / marker and a rect within 3 px (a re-pick
 * gives a slightly different box) - the newer rule replaces the older one (bake10.py folds the table the same way) */
bool same_element(const OvRule& a, const OvRule& b) {
  if (a.scene != b.scene || a.side != b.side || a.sub != b.sub || a.r.tex != b.r.tex || a.r.marker != b.r.marker)
    return false;
  if (a.r.uv != b.r.uv || (a.r.uv && (std::fabs(a.r.u0 - b.r.u0) > 0.002f || std::fabs(a.r.v0 - b.r.v0) > 0.002f ||
                                      std::fabs(a.r.u1 - b.r.u1) > 0.002f || std::fabs(a.r.v1 - b.r.v1) > 0.002f)))
    return false;
  if (a.r.markerUv != b.r.markerUv ||
      (a.r.markerUv && (std::fabs(a.r.mu0 - b.r.mu0) > 0.002f || std::fabs(a.r.mv0 - b.r.mv0) > 0.002f ||
                        std::fabs(a.r.mu1 - b.r.mu1) > 0.002f || std::fabs(a.r.mv1 - b.r.mv1) > 0.002f)))
    return false;
  const bool anyA = a.r.x0 == 0.f && a.r.y0 == 0.f && a.r.x1 == 0.f && a.r.y1 == 0.f;
  const bool anyB = b.r.x0 == 0.f && b.r.y0 == 0.f && b.r.x1 == 0.f && b.r.y1 == 0.f;
  if (anyA || anyB) return anyA == anyB;
  return std::fabs(a.r.x0 - b.r.x0) <= 3.f && std::fabs(a.r.y0 - b.r.y0) <= 3.f && std::fabs(a.r.x1 - b.r.x1) <= 3.f &&
         std::fabs(a.r.y1 - b.r.y1) <= 3.f;
}
unsigned g_ruleScene = 0xFFFFFFFFu;   /* scene the pushed table was built for */
unsigned g_ruleMode = 0xFFFFFFFFu;
unsigned cur_session_mode() { return pso_gfx_guest_u32(0x8057A740u); }

/* the scene the widescreen rules use: scenes that show the same screen share one number. The title is scene 10
 * (0x0A) after boot and scene 9 (0x09) after leaving online play (seen in the debug window, 2026-10-19); both use
 * the 0x0A rules, and rules tagged in either are written as 0x0A. */
/* Title aliases: 0x02 after Tutorial, 0x09 after online, 0x07 after Free Battle, decimal25 (0x19) after character creation,
 * decimal23 (0x17: the Japanese disc's title in play_1130_073905.q1, 2026-11-30) and decimal22 (0x16: the title after a
 * failed online connection, 2026-12-02). Aurora's texture identities keep the same list (pso_ui_texture_identity.hpp). */
unsigned rule_scene(unsigned scene) { return (scene == 0x02u || scene == 0x09u || scene == 0x07u || scene == 25u || scene == 23u || scene == 22u) ? 0x0Au : scene; }
unsigned cur_scene() { return rule_scene(pso_gfx_guest_u32(0x80496520u)); }
/* the story side, as a rule side (1 Hunters, 2 Arkz): the word at r13-0x4408 (0x8057DB18) is set by the side
 * select (TCCTitleSelPlayerSide_State2_HandleInput 0x802C77DC: 0 or 1) and cleared by Title_Setup; read by
 * Story_GetUnlockVariant. 0 = Hunters (confirmed in game 2026-10-20; also 0 on the title screen). */
const char* const kSideNames[] = {"any", "hunters", "arkz"};
int cur_side() { return pso_gfx_guest_u32(0x8057DB18u) ? 2 : 1; }
int g_ruleSide = -1;    /* side the pushed table was built for */
bool g_sideOnly = true; /* Inspect: new rules are limited to the current story side */
bool side_ok(const OvRule& o, int side) { return o.side == 0 || o.side == side; }
unsigned cur_sub() { return pso_gfx_guest_u32(0x8057CB84u); }
unsigned g_ruleSub = 0xFFFFFFFFu;   /* sub-scene the pushed table was built for */
bool g_subOnly;      /* Inspect: new rules are limited to the current sub-scene */
bool g_exact;        /* Inspect: new rules match the draw's exact rectangle, not just its centre */
bool g_uvOnly = true; /* Inspect: new rules match only draws showing the same part of the texture (atlas) */
bool sub_ok(const OvRule& o, unsigned sub) { return o.sub == 0 || (unsigned)(o.sub - 1) == sub; }
/* Historical screen-wide manual priorities are in the migration backup. */
/* "Record fingerprints" (Inspect): every 2D texture drawn while it is ticked goes to tex_fingerprints_<date>.txt
 * beside the exe (the PSO_TEX_LOG format); python tools/texfp.py <file> adds the ones rules use, then rebuild */
extern "C" void aurora_pso_tex_log(const char* path);
extern "C" unsigned aurora_pso_tex_log_count(void);
bool g_fpOn = false;
std::string g_fpFile;
void fingerprint_set(bool on) {
  g_fpOn = on;
  if (on) {
    const time_t t = time(nullptr);
    char name[64];
    strftime(name, sizeof name, "tex_fingerprints_%Y%m%d_%H%M%S.txt", localtime(&t));
    const char* base = pso_gfx_data_dir();
    g_fpFile = std::string(base ? base : "") + name;
    aurora_pso_tex_log(g_fpFile.c_str());
  } else {
    aurora_pso_tex_log(nullptr);
  }
}
void fingerprint_ui() {
  bool& on = g_fpOn;
  const std::string& file = g_fpFile;
  if (ImGui::Checkbox("Record fingerprints", &on)) fingerprint_set(on);
  if (!file.empty()) {
    ImGui::SameLine();
    ImGui::Text(on ? "%u textures -> %s" : "(stopped: %u textures in %s)", aurora_pso_tex_log_count(),
                file.substr(file.find_last_of("\\/") + 1).c_str());
  }
}

/* texture fingerprints (tools/texfp.py; aurora-source command_processor.cpp pso_tex_canon) */
struct TexFp { unsigned long long fp; unsigned addr; unsigned scene; };
const TexFp kTexFingerprints[] = {
#include "pso_texfp.inc"
    {0, 0, 0xFFFFFFFEu},
};
extern "C" void aurora_pso_set_tex_fingerprints(const unsigned long long* fp, const unsigned* addr, unsigned n);
void push_rules() {
  g_ruleScene = cur_scene();
  g_ruleSide = cur_side();
  g_ruleSub = cur_sub();
  g_ruleMode = cur_session_mode();
  std::vector<WsRule> all;
  auto add = [&](const OvRule& o) {
    if ((o.scene == 0xFFFFFFFFu || o.scene == g_ruleScene) && side_ok(o, g_ruleSide) &&
        sub_ok(o, g_ruleSub)) all.push_back(o.r); };
  // Historical non-title priorities are archived, not active.
  // Session mode0 constructs PSO3_Title; mode3 constructs Options and other
  // modes construct character/deck menus in the same scene family.
  const bool title = g_ruleScene == 0x0Au && g_ruleMode == 0;
  aurora_pso_ws_automatic(!title);
  for (const auto& o : g_userRules) add(o);
  for (const auto& o : kImportedRules) add(o);
  if(title)for (const auto& o : kBuiltinRules) add(o);
  aurora_pso_ws_set_rules(all.data(), (int)all.size());
  /* and this scene's texture fingerprints: a rule's texture loaded at another address still gets its rules */
  std::vector<unsigned long long> fps;
  std::vector<unsigned> addrs;
  /* offline 0E and online 0F share screens and load the same textures elsewhere: each uses the other's fingerprints */
  const bool cityScene = g_ruleScene == 0x0Eu || g_ruleScene == 0x0Fu;
  for (const auto& t : kTexFingerprints)
    if ((t.scene == g_ruleScene || (cityScene && (t.scene == 0x0Eu || t.scene == 0x0Fu))) && std::any_of(all.begin(), all.end(), [&](const WsRule& r) { return r.tex == t.addr || r.marker == t.addr; })) { fps.push_back(t.fp); addrs.push_back(t.addr); }
  aurora_pso_set_tex_fingerprints(fps.data(), addrs.data(), (unsigned)fps.size());
  if (getenv("PSO_TEX_LOG") || getenv("PSO_RULE_AUDIT"))
    fprintf(stdout, "  [ws] rules for scene %02X side %d sub %u mode %u automatic %d: %u rules, %u fingerprints\n", g_ruleScene, g_ruleSide,
               g_ruleSub, g_ruleMode, !title, (unsigned)all.size(), (unsigned)fps.size());
}
/* the rules live only in kBuiltinRules (compiled in). The Inspect anchor buttons add session-only rules on top
 * (not saved anywhere): "Copy with Changes" carries them over to the source, Revert drops them. */
void load_rules() {
  g_userRules.clear();
  g_startRules.clear();
  g_changes.clear();
  g_ruleHistory.clear();
  push_rules();
}
void save_rules() { push_rules(); }
/* a rule for the picked draw in the current scene: its texture, its rectangle (+2 margin) or anywhere */
/* add (or replace: same scene + texture + region + marker) a session rule and its "Copy with Changes" line */
void commit_rule(const OvRule& o, const char* mode) {
  g_ruleHistory.remember(o,g_userRules,g_changes);
  const WsRule& r = o.r;
  const int anchor = r.anchor;
  g_userRules.erase(std::remove_if(g_userRules.begin(), g_userRules.end(),
                                   [&](const OvRule& p) { return same_element(p, o); }), g_userRules.end());
  g_userRules.insert(g_userRules.begin(), o);
  save_rules();
  char line[360], mk[64] = "";
  if (r.marker) std::snprintf(mk, sizeof mk, " marker=%08X", r.marker);
  if (o.side) { std::strcat(mk, " side="); std::strcat(mk, kSideNames[o.side]); }
  if (o.sub) std::snprintf(mk + std::strlen(mk), sizeof mk - std::strlen(mk), " sub=%d", o.sub - 1);
  char sz[192] = "";
  if (r.scale != 1.f) std::snprintf(sz, sizeof sz, " scale=%.3f pivot=%s", r.scale, r.pivot ? "local" : "global");
  if (r.noclip) std::strcat(sz, " noclip");
  if (r.hidden) std::strcat(sz, " hidden");
  if (r.offset != 0.f) std::snprintf(sz + std::strlen(sz), sizeof sz - std::strlen(sz), " offset=%.2f", r.offset);
  if (r.exact) std::strcat(sz, " exact");
  if (r.uv) std::snprintf(sz + std::strlen(sz), sizeof sz - std::strlen(sz), " uv=%.4f,%.4f,%.4f,%.4f", r.u0, r.v0, r.u1,
                          r.v1);
  if (r.markerUv)
    std::snprintf(sz + std::strlen(sz), sizeof sz - std::strlen(sz), " mpart=%.4f,%.4f,%.4f,%.4f", r.mu0, r.mv0, r.mu1,
                  r.mv1);
  std::snprintf(line, sizeof line, "%08X %08X %.0f %.0f %.0f %.0f %s%s%s   (%s)", o.scene, r.tex, r.x0, r.y0, r.x1, r.y1,
                kAnchorNames[anchor], mk, sz, mode);
  /* one line per element: a newer press (or a re-pick a few px off) replaces the older line */
  g_changes.erase(std::remove_if(g_changes.begin(), g_changes.end(),
                                 [&](const Change& c) { return same_element(c.o, o); }), g_changes.end());
  g_changes.push_back({o, line});
}

/* the anchor the element has now: this session's rule for it (same key as add_rule makes), else what it was
 * drawn with when picked */
/* this session's rule that applies to the draw now (first match, as Aurora matches), or nullptr */
const OvRule* session_rule_for(const InspectDraw& d) {
  if (!d.numTex) return nullptr;
  const unsigned scene = cur_scene();
  const float cx = (d.x0 + d.x1) * 0.5f, cy = (d.y0 + d.y1) * 0.5f;
  auto drawn = [](unsigned tex) {
    for (const auto& o : g_draws)
      for (unsigned i = 0; i < o.numTex && i < 8; i++) if (o.tex[i] == tex || o.resourceTex[i] == tex) return true;
    return false;
  };
  auto partDrawn = [](const WsRule& r) {   /* a texture-part marker: that texture drawn with that texcoord box */
    for (const auto& o : g_draws)
      if (o.numTex && (o.tex[0] == r.marker || o.resourceTex[0] == r.marker) && o.hasUv && std::fabs(o.u0 - r.mu0) <= 1.f / 512 &&
          std::fabs(o.v0 - r.mv0) <= 1.f / 512 && std::fabs(o.u1 - r.mu1) <= 1.f / 512 && std::fabs(o.v1 - r.mv1) <= 1.f / 512)
        return true;
    return false;
  };
  const OvRule* whole = nullptr;
  for (const auto& o : g_userRules) {
    if (o.scene != scene && o.scene != 0xFFFFFFFFu) continue;
    if (!side_ok(o, cur_side()) || !sub_ok(o, cur_sub())) continue;
    if (o.r.tex != 0 && o.r.tex != d.tex[0] && o.r.tex != d.resourceTex[0]) continue;
    if (o.r.marker != 0 && !(o.r.markerUv ? partDrawn(o.r) : drawn(o.r.marker))) continue;
    if (o.r.uv && (!d.hasUv || std::fabs(d.u0 - o.r.u0) > 1.f / 512 || std::fabs(d.v0 - o.r.v0) > 1.f / 512 ||
                   std::fabs(d.u1 - o.r.u1) > 1.f / 512 || std::fabs(d.v1 - o.r.v1) > 1.f / 512))
      continue;
    const bool any = o.r.x0 == 0.f && o.r.y0 == 0.f && o.r.x1 == 0.f && o.r.y1 == 0.f;
    if (!(any || (cx >= o.r.x0 && cx <= o.r.x1 && cy >= o.r.y0 && cy <= o.r.y1))) continue;
    /* as Aurora matches: a whole-texture rule without a marker yields to a later marker rule for the texture */
    if (whole) { if (o.r.marker != 0 && o.r.tex != 0) return &o; continue; }
    if (any && o.r.tex != 0 && o.r.marker == 0) { whole = &o; continue; }
    return &o;
  }
  return whole;
}

bool undo_rule(){
  if(!g_ruleHistory.undo(g_userRules,g_changes))return false;
  save_rules();g_pickGen++;return true;
}

bool revert_selected_rule(const InspectDraw& d){
  bool changed=false;
  // Remove all active layers of manual override for this draw, so a broad
  // fallback cannot keep an older override active after reverting it.
  while(const OvRule* active=session_rule_for(d)){
    const OvRule key=*active;
    auto matches=[&](const OvRule& r){return same_element(r,key);};
    const size_t before=g_userRules.size();
    g_userRules.erase(std::remove_if(g_userRules.begin(),g_userRules.end(),matches),g_userRules.end());
    if(g_userRules.size()==before)break; // malformed/nonfinite pasted bounds cannot trap the UI
    g_changes.erase(std::remove_if(g_changes.begin(),g_changes.end(),[&](const Change& c){return matches(c.o);}),g_changes.end());
    g_ruleHistory.discard_matching(matches);changed=true;
  }
  if(changed){save_rules();g_pickGen++;}
  return changed;
}

void revert_rules(){
  g_userRules=g_startRules;g_changes.clear();g_ruleHistory.clear();
  save_rules();g_pickGen++;
}

// Optional test aid, run before the first game draw. Exercises the same helpers
// as the Inspect buttons and restores the entire original session afterward.
void override_history_selftest(){
  const char* path=std::getenv("PSO_OVERRIDE_TEST");if(!path)return;
  auto savedRules=std::move(g_userRules);auto savedStart=std::move(g_startRules);
  auto savedChanges=std::move(g_changes);auto savedHistory=std::move(g_ruleHistory);
  const unsigned savedPickGen=g_pickGen;
  g_userRules.clear();g_startRules.clear();g_changes.clear();g_ruleHistory.clear();
  bool ok=true;
  OvRule a{};a.scene=cur_scene();a.r.tex=0x81230000;a.r.anchor=2;a.r.scale=1;a.r.pivot=1;
  OvRule b=a;b.r.tex=0x81240000;
  InspectDraw selected{};selected.numTex=1;selected.tex[0]=a.r.tex;selected.ortho=2;
  commit_rule(a,"test A");const std::string firstLine=g_changes.front().line;
  a.r.anchor=3;commit_rule(a,"test A replacement");
  ok&=g_userRules.size()==1&&g_changes.size()==1&&g_userRules.front().r.anchor==3;
  ok&=undo_rule();
  ok&=g_userRules.size()==1&&g_changes.size()==1&&g_userRules.front().r.anchor==2&&g_changes.front().line==firstLine;
  commit_rule(b,"test B");ok&=revert_selected_rule(selected);
  ok&=g_userRules.size()==1&&g_changes.size()==1&&g_userRules.front().r.tex==b.r.tex&&g_changes.front().o.r.tex==b.r.tex;
  ok&=undo_rule(); // selected A must not be resurrected by undoing unrelated B
  ok&=g_userRules.empty()&&g_changes.empty()&&!undo_rule();
  commit_rule(a,"test A");commit_rule(b,"test B");revert_rules();
  ok&=g_userRules.empty()&&g_changes.empty()&&g_ruleHistory.empty();
  // A relocated native image is selected by its stable resource ID. Export,
  // selective revert and undo must behave exactly like the old address picks.
  a.r.tex=0xE0000309u;selected.tex[0]=selected.sourceTex[0]=0x82104000u;
  selected.resourceTex[0]=a.r.tex;
  commit_rule(a,"stable resource test");
  ok&=session_rule_for(selected)!=nullptr&&g_changes.front().line.find("E0000309")!=std::string::npos;
  ok&=revert_selected_rule(selected)&&g_userRules.empty()&&g_changes.empty();
  g_userRules=std::move(savedRules);g_startRules=std::move(savedStart);
  g_changes=std::move(savedChanges);g_ruleHistory=std::move(savedHistory);g_pickGen=savedPickGen;save_rules();
  if(FILE* f=std::fopen(path,"w")){std::fprintf(f,"%s: retag undo, export lines, selective revert, unrelated undo, full revert\n",ok?"PASS":"FAIL");std::fclose(f);}
}

/* the size / pivot / no clip / hidden controls show the selected draw's own settings: its session rule, else what
 * Aurora drew it with (built-in rules included) */
void load_settings(const InspectDraw& d) {
  if (const OvRule* o = session_rule_for(d)) {
    g_scale = o->r.scale > 0.f ? o->r.scale : 1.f;
    g_pivot = o->r.pivot;
    g_noclip = o->r.noclip != 0;
    g_hidden = o->r.hidden != 0;
    g_offset = o->r.offset;
    g_exact = o->r.exact != 0;
  } else {
    g_scale = d.scale > 0.f ? d.scale : 1.f;
    g_pivot = d.scale > 0.f && d.scale != 1.f ? d.pivot : 1;
    g_noclip = d.noclip != 0;
    g_hidden = d.hidden != 0;
    g_offset = d.offset;
  }
}

int current_anchor(const InspectDraw& d, bool whole, bool anyTex) {
  const unsigned tex = anyTex ? 0u : (d.resourceTex[0]?d.resourceTex[0]:d.tex[0]), scene = cur_scene();
  const float x0 = whole ? 0.f : d.x0 - 2, y0 = whole ? 0.f : d.y0 - 2, x1 = whole ? 0.f : d.x1 + 2, y1 = whole ? 0.f : d.y1 + 2;
  for (const auto& o : g_userRules)
    if (o.scene == scene && o.side == (g_sideOnly ? cur_side() : 0) &&
        o.sub == (g_subOnly ? (int)cur_sub() + 1 : 0) && o.r.tex == tex && o.r.x0 == x0 &&
        o.r.y0 == y0 && o.r.x1 == x1 && o.r.y1 == y1 && o.r.marker == g_marker)
      return o.r.anchor;
  return d.anchor & 3;
}

void add_rule(const InspectDraw& d, int anchor, bool whole, bool anyTex) {
  OvRule o{{anyTex ? 0u : (d.resourceTex[0]?d.resourceTex[0]:d.tex[0]), 0, 0, 0, 0, anchor, g_marker, g_scale, g_pivot, g_noclip ? 1 : 0, g_hidden ? 1 : 0, g_offset,
            g_exact && !whole && !anyTex ? 1 : 0}, cur_scene(), g_sideOnly ? cur_side() : 0,
           g_subOnly ? (int)cur_sub() + 1 : 0};
  WsRule& r = o.r;
  if (!whole) { r.x0 = d.x0 - 2; r.y0 = d.y0 - 2; r.x1 = d.x1 + 2; r.y1 = d.y1 + 2; }
  if (g_uvOnly && d.hasUv && !anyTex) { r.uv = 1; r.u0 = d.u0; r.v0 = d.v0; r.u1 = d.u1; r.v1 = d.v1; }
  if (g_marker && g_markerUv) { r.markerUv = 1; r.mu0 = g_mu0; r.mv0 = g_mv0; r.mu1 = g_mu1; r.mv1 = g_mv1; }
  commit_rule(o, anyTex ? "all in this box" : whole ? "whole texture" : "this texture in this rect");
}

/* "Paste Changes": the text "Copy with Changes" makes - a header line, then one rule per line:
 *   <scene> <tex> <x0> <y0> <x1> <y1> <anchor>[ marker=XXXXXXXX][ side=hunters|arkz][ scale=K pivot=local|global]
 *   [ noclip][ hidden][ offset=P][ exact]   (<mode>)   ([ sub=N] follows side)
 * Every line is checked first; nothing is applied unless the header and all rule lines parse. Returns the count
 * applied, -1 = wrong format. */
const char* const kChangesHeader = "anchor changes this session (";
int paste_changes(const char* text) {
  if (!text) return -1;
  std::vector<std::pair<OvRule, std::string>> rules;
  bool header = false;
  const char* p = text;
  while (*p) {
    const char* e = std::strchr(p, '\n');
    std::string line(p, e ? e - p : std::strlen(p));
    p = e ? e + 1 : p + line.size();
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    size_t s = line.find_first_not_of(" \t");
    if (s == std::string::npos) continue;
    line = line.substr(s);
    if (!header) {
      if (line.rfind(kChangesHeader, 0) != 0) return -1;
      header = true;
      continue;
    }
    if (line == "(none)") continue;
    OvRule o{};
    char name[16];
    int n = 0;
    if (std::sscanf(line.c_str(), "%8x %8x %f %f %f %f %15s%n", &o.scene, &o.r.tex, &o.r.x0, &o.r.y0, &o.r.x1, &o.r.y1,
                    name, &n) != 7)
      return -1;
    o.r.anchor = -1;
    for (int i = 0; i < 4; i++) if (!std::strcmp(name, kAnchorNames[i])) o.r.anchor = i;
    if (o.r.anchor < 0) return -1;
    o.r.scale = 1.f;
    o.r.pivot = 1;
    std::string rest = line.substr(n);
    if (size_t m = rest.find(" marker="); m != std::string::npos && m < rest.find("(")) {
      if (std::sscanf(rest.c_str() + m + 8, "%8x", &o.r.marker) != 1) return -1;
    }
    if (size_t sd = rest.find(" side="); sd != std::string::npos && sd < rest.find("(")) {
      char nm[16] = "";
      if (std::sscanf(rest.c_str() + sd + 6, "%15[a-z]", nm) != 1) return -1;
      o.side = -1;
      for (int i = 0; i < 3; i++) if (!std::strcmp(nm, kSideNames[i])) o.side = i;
      if (o.side < 0) return -1;
    }
    if (size_t sb = rest.find(" sub="); sb != std::string::npos && sb < rest.find("(")) {
      unsigned v;
      if (std::sscanf(rest.c_str() + sb + 5, "%u", &v) != 1 || v > 1000) return -1;
      o.sub = (int)v + 1;
    }
    if (size_t x = rest.find(" exact"); x != std::string::npos && x < rest.find("(")) o.r.exact = 1;
    if (size_t u = rest.find(" uv="); u != std::string::npos && u < rest.find("(")) {
      if (std::sscanf(rest.c_str() + u + 4, "%f,%f,%f,%f", &o.r.u0, &o.r.v0, &o.r.u1, &o.r.v1) != 4) return -1;
      o.r.uv = 1;
    }
    if (size_t mp = rest.find(" mpart="); mp != std::string::npos && mp < rest.find("(")) {
      if (std::sscanf(rest.c_str() + mp + 7, "%f,%f,%f,%f", &o.r.mu0, &o.r.mv0, &o.r.mu1, &o.r.mv1) != 4 || !o.r.marker)
        return -1;
      o.r.markerUv = 1;
    }
    if (size_t k = rest.find(" scale="); k != std::string::npos && k < rest.find("(")) {
      char piv[16] = "";
      if (std::sscanf(rest.c_str() + k + 7, "%f pivot=%15s", &o.r.scale, piv) != 2) return -1;
      if (!std::strcmp(piv, "local")) o.r.pivot = 1;
      else if (!std::strcmp(piv, "global")) o.r.pivot = 0;
      else return -1;
      if (!(o.r.scale > 0.f && o.r.scale < 100.f)) return -1;
    }
    if (size_t c = rest.find(" noclip"); c != std::string::npos && c < rest.find("(")) o.r.noclip = 1;
    if (size_t h = rest.find(" hidden"); h != std::string::npos && h < rest.find("(")) o.r.hidden = 1;
    if (size_t f = rest.find(" offset="); f != std::string::npos && f < rest.find("(")) {
      if (std::sscanf(rest.c_str() + f + 8, "%f", &o.r.offset) != 1 || !(o.r.offset > -1000.f && o.r.offset < 1000.f))
        return -1;
    }
    std::string mode = "pasted";
    if (size_t a = rest.find('('), b = rest.rfind(')'); a != std::string::npos && b != std::string::npos && b > a)
      mode = rest.substr(a + 1, b - a - 1);
    rules.emplace_back(o, mode);
  }
  if (!header) return -1;
  for (const auto& [o, mode] : rules) commit_rule(o, mode.c_str());   /* in order: the last line ends up newest */
  return (int)rules.size();
}

const char* texfmt(unsigned f) {
  static const char* n[] = {"I4", "I8", "IA4", "IA8", "RGB565", "RGB5A3", "RGBA8", "?7", "C4", "C8", "C14X2",
                            "?11", "?12", "?13", "CMPR", "?15"};
  return n[f & 15];
}

std::string describe(const InspectDraw& d, const std::vector<unsigned>& t) {
  std::string s;
  char line[256];
  if (d.anchor) {
    std::snprintf(line, sizeof line, "widescreen anchor: %s\n", kAnchorNames[d.anchor & 3]);
    s += line;
  }
  std::snprintf(line, sizeof line, "%s draw, %u vertices, rect (%.0f,%.0f)-(%.0f,%.0f) [640x480 units], size %.0fx%.0f\n",
                d.ortho == 1 ? "2D (ortho)" : d.ortho == 2 ? "2D (flat)" : "3D", d.vtxCount, d.x0, d.y0, d.x1, d.y1, d.x1 - d.x0, d.y1 - d.y0);
  s += line;
  {
    static const char* const kInterp[] = {"unknown (needs an unlocked framerate)", "YES", "camera only", "NO"};
    std::snprintf(line, sizeof line, "frame interpolation: %s%s%s\n", kInterp[d.interp & 3], d.interpWhy ? " - " : "",
                  d.interpWhy ? d.interpWhy : "");
    s += line;
  }
  if (d.dlAddr) { std::snprintf(line, sizeof line, "display list %08X\n", d.dlAddr); s += line; }
  if (d.hasUv) {
    std::snprintf(line, sizeof line, "texcoords (%.4f,%.4f)-(%.4f,%.4f)\n", d.u0, d.v0, d.u1, d.v1);
    s += line;
  }
  if (!d.numTex) s += "textures: none sampled\n";
  for (unsigned i = 0; i < d.numTex; i++) {
    std::snprintf(line, sizeof line, "texture %u: %08X %ux%u %s\n", i, d.tex[i], d.texW[i], d.texH[i], texfmt(d.texFmt[i]));
    s += line;
  }
  if (t.empty()) {
    s += "no guest call chain (drawn outside GXBegin / GXCallDisplayList)\n";
  } else {
    std::snprintf(line, sizeof line, "via %s, r3=%08X\ncall chain:\n", t[1] == 0x803348F4u ? "GXBegin" : "GXCallDisplayList", t[2]);
    s += line;
    for (int i = 3; i < kTagWords && t[i]; i++) {
      std::snprintf(line, sizeof line, "  %08X %s\n", t[i], sym(t[i]));
      s += line;
    }
  }
  return s;
}

void outline(const InspectDraw& d, ImU32 col, float thick) {
  float sx, sy, ox, oy;
  game_mapping(sx, sy, ox, oy, d.anchor);
  ImGui::GetForegroundDrawList()->AddRect(ImVec2(ox + d.x0 * sx, oy + d.y0 * sy), ImVec2(ox + d.x1 * sx, oy + d.y1 * sy),
                                          col, 0.f, 0, thick);
}

/* draws under window pixel (wx, wy), each mapped with its own anchor */
std::vector<int> draws_at(float wx, float wy) {
  std::vector<int> r;
  for (int i = (int)g_draws.size() - 1; i >= 0; i--) {
    const auto& d = g_draws[i];
    if (g_only2d && !d.ortho) continue;
    float sx, sy, ox, oy;
    game_mapping(sx, sy, ox, oy, d.anchor);
    const float gx = (wx - ox) / sx, gy = (wy - oy) / sy;
    if (gx >= d.x0 && gx <= d.x1 && gy >= d.y0 && gy <= d.y1) r.push_back(i);
  }
  return r;
}

/* read by the exported pso_overlay_* functions below; only the debug window changes them */
float g_cullStrength = 1.f;
std::atomic<int> g_storyReq{0};
std::atomic<int> g_forceSlowLoading{0};
std::atomic<int> g_hidePlayer{0}, g_hideUi{0};
std::atomic<int> g_storyEasy{0};   /* "Easy battle wins" checkbox (read by the exe every frame) */
std::atomic<int> g_storyAllowed{0}, g_storySide{0}, g_storyChH{-1}, g_storyChA{-1};
std::atomic<unsigned long long> g_storyTabSeen{0};   /* GetTickCount64 of the last frame the tab was drawn */
/* Battle tab / Misc teleport: status from the exe (host.c debug_status: [0] offline battle, [1] scene, [2] area,
 * [3] card mode, [4] stage override + 1, [5] story city, [8 + 6*seat + slot] hand card id, -1 no seat, -2 empty) */
std::mutex g_battleMutex;
int g_battleStatus[32];
std::vector<std::pair<int, std::string>> g_cardNames;   /* hand-card ids and names (types 2..5) */
std::atomic<int> g_battleSeen{0};
std::atomic<int> g_flyNoclip{0};   /* Misc tab: fly through walls (exe: host.c noclip_*) */

#ifdef PSO_DEBUG_BUILD
void inspect_ui() {
  ImGuiIO& io = ImGui::GetIO();
  float sx, sy, ox, oy;
  game_mapping(sx, sy, ox, oy);
  const float gx = (io.MousePos.x - ox) / sx, gy = (io.MousePos.y - oy) / sy;
  const bool over_game = !io.WantCaptureMouse;
  ImGui::Text("%zu draws, %zu tags this frame", g_draws.size(), g_tags.size() / kTagWords);
  ImGui::Text("mouse (%.0f, %.0f) in 640x480 units%s, %zu draws under it", gx, gy,
              io.WantCaptureMouse ? " [over this window]" : "", over_game ? draws_at(io.MousePos.x, io.MousePos.y).size() : (size_t)0);
  /* click = every draw under the point; drag = box select: every draw lying wholly inside the box (newest first) */
  static bool dragging = false;
  static ImVec2 drag0;
  if (over_game && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { dragging = true; drag0 = io.MousePos; }
  if (dragging) {
    const ImVec2 a(std::min(drag0.x, io.MousePos.x), std::min(drag0.y, io.MousePos.y));
    const ImVec2 b(std::max(drag0.x, io.MousePos.x), std::max(drag0.y, io.MousePos.y));
    const bool box = b.x - a.x > 5.f || b.y - a.y > 5.f;
    if (box) {
      ImGui::GetForegroundDrawList()->AddRectFilled(a, b, IM_COL32(80, 160, 255, 40));
      ImGui::GetForegroundDrawList()->AddRect(a, b, IM_COL32(80, 160, 255, 255), 0.f, 0, 1.5f);
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
      dragging = false;
      std::vector<int> hits;
      if (box) {
        for (int i = (int)g_draws.size() - 1; i >= 0; i--) {
          const auto& d = g_draws[i];
          if (g_only2d && !d.ortho) continue;
          float dsx, dsy, dox, doy;
          game_mapping(dsx, dsy, dox, doy, d.anchor);
          const float x0 = dox + d.x0 * dsx, x1 = dox + d.x1 * dsx, y0 = doy + d.y0 * dsy, y1 = doy + d.y1 * dsy;
          if (x0 >= a.x && x1 <= b.x && y0 >= a.y && y1 <= b.y) hits.push_back(i);
        }
      } else {
        hits = draws_at(io.MousePos.x, io.MousePos.y);
      }
      g_picked.clear();
      g_pickedTags.clear();
      g_pickedThumbs.clear();
      for (int i : hits) {
        g_picked.push_back(g_draws[i]);
        g_pickedTags.push_back(tag_for(g_draws[i].fifoOffset));
        g_pickedThumbs.push_back(make_thumbs(g_draws[i]));
      }
      g_sel = 0;
      g_pickX = gx;
      g_pickY = gy;
      g_pickBox = box;
      g_pickGen++;
    }
  } else if (over_game) {
    const auto hits = draws_at(io.MousePos.x, io.MousePos.y);
    if (!hits.empty()) outline(g_draws[hits[0]], IM_COL32(255, 230, 0, 255), 2.f);
  }
  ImGui::BeginDisabled(g_ruleHistory.empty());
  if(ImGui::Button("Undo"))undo_rule();
  ImGui::EndDisabled();
  if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("Undo the latest rule edit, including its Copy with Changes line.");
  ImGui::SameLine();
  ImGui::BeginDisabled(g_picked.empty()||!session_rule_for(g_picked[g_sel]));
  if(ImGui::Button("Revert Selected"))revert_selected_rule(g_picked[g_sel]);
  ImGui::EndDisabled();
  if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))ImGui::SetTooltip("Remove matching session rules for this draw. Broad texture/box rules affect every draw they match.");
  ImGui::Separator();
  if (g_picked.empty()) {
    ImGui::TextWrapped("Click an element on the game screen, or drag a box to pick every element wholly inside it. Yellow = topmost draw under the mouse.");
    return;
  }
  if (g_pickBox) ImGui::Text("Box select: %zu draws wholly inside the box", g_picked.size());
  else ImGui::Text("Picked at (%.0f, %.0f): %zu draws under the point", g_pickX, g_pickY, g_picked.size());
  if (ImGui::Button("< Prev") && g_sel > 0) g_sel--;
  ImGui::SameLine();
  if (ImGui::Button("Next >") && g_sel + 1 < (int)g_picked.size()) g_sel++;
  ImGui::SameLine();
  ImGui::Text("%d / %zu", g_sel + 1, g_picked.size());
  ImGui::SameLine();
  const std::string text = describe(g_picked[g_sel], g_pickedTags[g_sel]);
  if (ImGui::Button("Copy")) ImGui::SetClipboardText(text.c_str());
  ImGui::SameLine();
  if (ImGui::Button("Copy with Changes")) {   /* only the anchor rules added this session ("Copy" has the element) */
    std::string c = "anchor changes this session (scene tex x0 y0 x1 y1 anchor):\n";
    if (g_changes.empty()) c += "  (none)\n";
    for (const auto& l : g_changes) c += "  " + l.line + "\n";
    ImGui::SetClipboardText(c.c_str());
  }
  ImGui::SameLine();
  static std::string pasteMsg;
  if (ImGui::Button("Paste Changes")) {   /* apply a "Copy with Changes" text from the clipboard (all or nothing) */
    const int n = paste_changes(ImGui::GetClipboardText());
    pasteMsg = n < 0 ? "Paste Changes: the clipboard is not a \"Copy with Changes\" list - nothing applied"
                     : "Paste Changes: " + std::to_string(n) + " rules applied";
  }
  ImGui::SameLine();
  if (ImGui::Button("Clear")) { g_picked.clear(); g_pickedTags.clear(); g_pickedThumbs.clear(); return; }
  ImGui::SameLine();
  if (ImGui::Button("Revert")) {   /* undo every anchor change made this session (rules back to the ini as loaded) */
    revert_rules();
    pasteMsg.clear();
  }
  if (!pasteMsg.empty()) ImGui::TextUnformatted(pasteMsg.c_str());
  {   /* another draw selected (Prev / Next / new pick): the controls show its own settings */
    static int lastSel = -1;
    static unsigned lastGen = ~0u;
    if (g_sel != lastSel || g_pickGen != lastGen) {
      lastSel = g_sel;
      lastGen = g_pickGen;
      load_settings(g_picked[g_sel]);
    }
  }
  outline(g_picked[g_sel], IM_COL32(0, 255, 120, 255), 3.f);
  /* screen marker: pick an element only this screen draws, "Set as screen marker"; anchor rules made after that
   * apply only while that texture is on screen */
  if (!g_marker) ImGui::TextUnformatted("Screen marker: none");
  else if (g_markerUv) ImGui::Text("Screen marker: %08X part (%.3f,%.3f)-(%.3f,%.3f)", g_marker, g_mu0, g_mv0, g_mu1, g_mv1);
  else ImGui::Text("Screen marker: %08X", g_marker);
  ImGui::SameLine();
  if (g_picked[g_sel].numTex && ImGui::Button("Set as screen marker")) {
    /* with "this texture part (UV)" on, the marker is the picked element's part of its texture (atlas) */
    const InspectDraw& pd = g_picked[g_sel];
    g_marker = pd.resourceTex[0]?pd.resourceTex[0]:pd.tex[0];
    g_markerUv = g_uvOnly && pd.hasUv;
    g_mu0 = pd.u0; g_mv0 = pd.v0; g_mu1 = pd.u1; g_mv1 = pd.v1;
  }
  ImGui::SameLine();
  if (ImGui::Button("Clear marker")) { g_marker = 0; g_markerUv = false; }
  if (g_picked[g_sel].numTex && g_picked[g_sel].ortho) {   /* widescreen anchor buttons: write a rule, apply live */
    static bool whole = false, anyTex = false, affectAll = false;
    /* size / pivot / no clip / hidden apply at once to the picked element (all picked ones with "affect all"),
     * keeping each one's current anchor; the anchor buttons also use them */
    bool live = false;
    ImGui::SetNextItemWidth(170);
    if (ImGui::InputFloat("Size multiplier", &g_scale, 0.005f, 0.05f, "%.3f")) {   /* type, or -/+ (Ctrl = x10) */
      g_scale = std::clamp(g_scale, 0.1f, 5.f);
      live = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset size")) { g_scale = 1.f; live = true; }
    live |= ImGui::RadioButton("Local (element centre)", &g_pivot, 1);
    ImGui::SameLine();
    live |= ImGui::RadioButton("Global (screen centre)", &g_pivot, 0);
    ImGui::SameLine();
    live |= ImGui::Checkbox("no clip", &g_noclip);
    ImGui::SameLine();
    live |= ImGui::Checkbox("hidden", &g_hidden);
    ImGui::SetNextItemWidth(170);
    if (ImGui::InputFloat("Offset X (% of width)", &g_offset, 0.1f, 1.f, "%.2f")) {   /* - left, + right */
      g_offset = std::clamp(g_offset, -100.f, 100.f);
      live = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset offset")) { g_offset = 0.f; live = true; }
    if (live) {
      if (affectAll) {
        for (const auto& d : g_picked)
          if (d.numTex && d.ortho) add_rule(d, current_anchor(d, whole && !anyTex, anyTex), whole && !anyTex, anyTex);
      } else {
        const auto& d = g_picked[g_sel];
        add_rule(d, current_anchor(d, whole && !anyTex, anyTex), whole && !anyTex, anyTex);
      }
    }   /* the next anchor press hides the draw(s); press again unticked to show */   /* not cut off at its viewport / scissor edge (use sparingly) */
    ImGui::TextUnformatted("Anchor:");
    for (int a : {2, 0, 3, 1}) {
      ImGui::SameLine();
      if (ImGui::Button(a == 2 ? "Left" : a == 0 ? "Center" : a == 3 ? "Right" : "Stretch")) {
        if (affectAll) {   /* every picked draw (box select) that can take a rule; each gets the screen marker too */
          for (const auto& d : g_picked)
            if (d.numTex && d.ortho) add_rule(d, a, whole && !anyTex, anyTex);
        } else {
          add_rule(g_picked[g_sel], a, whole && !anyTex, anyTex);
        }
      }
    }
    ImGui::SameLine();
    ImGui::Checkbox("affect all", &affectAll);
    ImGui::SameLine();
    ImGui::Checkbox("whole texture", &whole);
    ImGui::SameLine();
    ImGui::Checkbox("all in this box", &anyTex);   /* any texture whose centre is in this rect: panel + its text */
    char sideLabel[48];
    std::snprintf(sideLabel, sizeof sideLabel, "this story side only (%s)", kSideNames[cur_side()]);
    ImGui::Checkbox(sideLabel, &g_sideOnly);   /* new rules get side=hunters / side=arkz */
    ImGui::SameLine();
    char subLabel[48];
    std::snprintf(subLabel, sizeof subLabel, "this sub-scene only (%u)", cur_sub());
    ImGui::Checkbox(subLabel, &g_subOnly);     /* new rules get sub=N (1 = battle map) */
    ImGui::SameLine();
    ImGui::Checkbox("exact rect", &g_exact);   /* the draw's own rect must match (2 px), not only its centre */
    ImGui::SameLine();
    ImGui::Checkbox("this texture part (UV)", &g_uvOnly);   /* atlas: only draws showing the same part of the texture */
  }
  ImGui::BeginChild("details", ImVec2(0, 0), ImGuiChildFlags_Borders);
  for (const auto& t : g_pickedThumbs[g_sel]) {
    if (!t.id) { ImGui::Text("(no preview: %s)", t.why); continue; }
    const float k = std::min(1.f, 256.f / static_cast<float>(std::max(t.w, t.h)));
    ImGui::Image(t.id, ImVec2(t.w * k * 1.f, t.h * k * 1.f));
    ImGui::SameLine();
  }
  ImGui::NewLine();
  ImGui::TextUnformatted(text.c_str());
  ImGui::EndChild();
}

/* Culling tab: the on-screen tests' projected X is squeezed toward 320 by (widescreen factor x strength) before
 * the 0..640 check (host.c widescreen_cull_*). 1 = cull exactly at the window edges, lower = keep objects longer,
 * 0 = never cull by the screen edges. Session only; live. */

struct AuroraPsoBloom {
  float intensity, threshold, softKnee, clamp, diffusion;
};
extern "C" void aurora_pso_get_bloom(AuroraPsoBloom* out);
extern "C" int aurora_pso_get_ui_isolation(void);
extern "C" void aurora_pso_set_ui_isolation(int mode);
extern "C" void aurora_pso_put_bloom(const AuroraPsoBloom* in);
struct AuroraPsoDof {
  float strength, focusRange, maxBlur;
};
extern "C" void aurora_pso_get_dof(AuroraPsoDof* out);
extern "C" void aurora_pso_put_dof(const AuroraPsoDof* in);

/* --- Render tab, lighting tools (pso_ep3_modern_lighting_plan.md phase 0) ---
 * Debug view: replaces the picture of world draws (aurora gx/pso_light_debug.hpp). Dump Lighting State: one JSON
 * file with the game's light / fog / camera state from guest memory and a survey of one frame's draws. Camera
 * bookmarks: map + free-camera pose, kept in caelum_bookmarks.txt beside the exe. */
struct AuroraPsoAo {
  float strength, radius, fadeDistance, power;
};
extern "C" void aurora_pso_get_ao(AuroraPsoAo* out);
extern "C" void aurora_pso_put_ao(const AuroraPsoAo* in);
struct AuroraPsoContactShadow {
  float strength, length, thickness, hideGameShadow, lightAngle, selfShadow;
};
extern "C" void aurora_pso_get_contact_shadow(AuroraPsoContactShadow* out);
extern "C" void aurora_pso_put_contact_shadow(const AuroraPsoContactShadow* in);
struct AuroraPsoBounce {
  float strength, showMask, responseTime, locality, world, probes;
};
extern "C" void aurora_pso_probe_stats(unsigned out[5]);
extern "C" void aurora_pso_get_bounce(AuroraPsoBounce* out);
extern "C" void aurora_pso_put_bounce(const AuroraPsoBounce* in);
struct AuroraPsoSunShadow {
  float strength, angle, showAll, scenery, distance;
};
extern "C" void aurora_pso_get_sun_shadow(AuroraPsoSunShadow* out);
extern "C" void aurora_pso_put_sun_shadow(const AuroraPsoSunShadow* in);
extern "C" float aurora_pso_sun_open(void);
extern "C" int aurora_pso_sun_moving(void);
extern "C" float aurora_pso_light_gpu_ms(int measure);
extern "C" int aurora_pso_float_scene_active(void);
extern "C" void aurora_pso_set_light_shadow_quality(int level);
extern "C" void aurora_pso_set_per_pixel_light(int on);
extern "C" int aurora_pso_get_per_pixel_light(void);
extern "C" int aurora_pso_get_light_shadow_quality(void);
extern "C" void aurora_pso_debug_view(int view);
extern "C" int aurora_pso_light_survey(int request);
extern "C" int aurora_pso_light_survey_take(char* out, int cap);

int g_debugView;
std::string g_lightDumpStatus;
bool g_lightDumpPending;
/* presented frames to wait before the survey starts: the exe writes its draw-scope markers only while asked
 * (pso_overlay_scope_markers), and the game runs a few frames ahead of the picture */
int g_lightDumpDelay;
/* a camera pose for the exe's free camera (host.c noclip_frame): eye x y z, yaw, pitch */
std::mutex g_camPoseMutex;
float g_camPose[5];
bool g_camPoseSet;

float guest_f32(unsigned addr) {
  const unsigned v = pso_gfx_guest_u32(addr);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
/* the folder of the running executable (Windows GetModuleFileNameW, Linux /proc/self/exe); "." when unknown */
std::filesystem::path exe_folder() {
#ifdef _WIN32
  wchar_t exe[MAX_PATH];
  if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return std::filesystem::path(".");
  return std::filesystem::path(exe).parent_path();
#else
  std::error_code ec;
  const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  return ec ? std::filesystem::path(".") : exe.parent_path();
#endif
}
FILE* fopen_path(const std::filesystem::path& path, const char* mode) {
#ifdef _WIN32
  wchar_t m[8] = {};
  for (int i = 0; i < 7 && mode[i]; i++) m[i] = (wchar_t)mode[i];
  return _wfopen(path.c_str(), m);
#else
  return std::fopen(path.c_str(), mode);
#endif
}
struct LocalTime { unsigned wYear, wMonth, wDay, wHour, wMinute, wSecond; };
LocalTime local_time_now() {
#ifdef _WIN32
  SYSTEMTIME t;
  GetLocalTime(&t);
  return {t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond};
#else
  const time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  return {(unsigned)t.tm_year + 1900u, (unsigned)t.tm_mon + 1u, (unsigned)t.tm_mday, (unsigned)t.tm_hour,
          (unsigned)t.tm_min, (unsigned)t.tm_sec};
#endif
}
std::filesystem::path light_tool_dir() {
  if (const char* e = std::getenv("PSO_LIGHT_DUMP_DIR"); e && e[0]) return std::filesystem::path(e);
  if (const char* d = std::getenv("CAELUM_DATA_DIR"); d && d[0]) return std::filesystem::u8path(d);
  return exe_folder();
}
/* the area on screen is the sub-scene word (0 city, 1 battle stage, 15 lobbies); 0x8057CC28 stayed 0 through debug
 * teleports (sweep of 2026-11-14) */
unsigned cur_area() { return pso_gfx_guest_u32(0x8057CB84u); }
unsigned cur_variant(unsigned area) { return area < 36 ? pso_gfx_guest_u32(0x804A7D38u + 12u * area + 4u) : 0; }
const char* map_name(unsigned area, unsigned variant);

void json_floats(std::string& s, const char* name, unsigned addr, int n) {
  char t[48];
  s += "  \""; s += name; s += "\": [";
  for (int i = 0; i < n; i++) {
    const float v = guest_f32(addr + 4u * i);
    if (std::isfinite(v)) std::snprintf(t, sizeof t, "%s%.9g", i ? ", " : "", v);
    else std::snprintf(t, sizeof t, "%snull", i ? ", " : "");   /* not a float (JSON has no NaN) */
    s += t;
  }
  s += "],\n";
}
void json_words(std::string& s, const char* name, unsigned addr, int n) {
  char t[24];
  s += "  \""; s += name; s += "\": [";
  for (int i = 0; i < n; i++) { std::snprintf(t, sizeof t, "%s\"%08X\"", i ? ", " : "", pso_gfx_guest_u32(addr + 4u * i)); s += t; }
  s += "],\n";
}
/* area light tables (TObjEnemyBase_ApplyObjectLighting 0x8008EDA0): 0x2C-byte entries, a free entry is all zero
 * with area 0xFFFF at +0x28 (seen in the first dump); only used entries are written, as raw words (decode offline:
 * +0 direction, +0x10 colour, +0x20 ambient, +0x24 flags, +0x28 area) */
void json_area_lights(std::string& s, const char* name, unsigned addr, int count) {
  char t[96];
  s += "  \""; s += name; s += "\": [";
  bool first = true;
  for (int i = 0; i < count; i++) {
    const unsigned a = addr + 0x2Cu * i;
    bool any = false;
    for (int w = 0; w < 10; w++) any |= pso_gfx_guest_u32(a + 4u * w) != 0;
    if (!any) continue;
    std::snprintf(t, sizeof t, "%s\n    {\"index\": %d, \"words\": [", first ? "" : ",", i);
    s += t;
    for (int w = 0; w < 11; w++) { std::snprintf(t, sizeof t, "%s\"%08X\"", w ? ", " : "", pso_gfx_guest_u32(a + 4u * w)); s += t; }
    s += "]}";
    first = false;
  }
  s += first ? "],\n" : "\n  ],\n";
}
/* lightentry.bin records (0x44 bytes, little-endian, loaded raw at [0x8057C544]) whose colour and ambient equal the
 * live light: the candidates for the record in use */
void json_lightentry_matches(std::string& s) {
  const unsigned buf = pso_gfx_guest_u32(0x8057C544u), size = pso_gfx_guest_u32(0x8057C548u);
  char t[32];
  std::snprintf(t, sizeof t, "  \"lightentry_size\": %u,\n", size);
  s += t;
  s += "  \"lightentry_matches\": [";
  const unsigned count = size / 0x44u;
  const unsigned char* p = buf >= 0x80000000u && count && count <= 4096 ? pso_gfx_guest_ptr(buf, count * 0x44u) : nullptr;
  int found = 0;
  for (unsigned i = 0; p && i < count && found < 16; i++) {
    bool same = true;
    for (int k = 0; k < 6 && same; k++) {
      float rec;
      std::memcpy(&rec, p + i * 0x44u + (k < 3 ? 0x28u + 4u * k : 0x38u + 4u * (k - 3)), 4);   /* host is little-endian */
      const float live = guest_f32(0x8049AAC0u + (k < 3 ? 0x28u + 4u * k : 0x38u + 4u * (k - 3)));
      same = std::fabs(rec - live) <= 1e-4f;
    }
    if (!same) continue;
    std::snprintf(t, sizeof t, "%s%u", found ? ", " : "", i);
    s += t;
    found++;
  }
  s += "],\n";
}
bool light_dump_write(const std::string& survey) {
  const unsigned scene = pso_gfx_guest_u32(0x80496520u), area = cur_area(), variant = cur_variant(area);
  const LocalTime now = local_time_now();
  char t[256];
  std::string s = "{\n";
  std::snprintf(t, sizeof t, "  \"time\": \"%04u-%02u-%02u %02u:%02u:%02u\",\n", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
  s += t;
  std::snprintf(t, sizeof t, "  \"scene\": %u,\n  \"sub_scene\": %u,\n  \"session_mode\": %u,\n  \"story_side\": %u,\n", scene, cur_sub(),
                pso_gfx_guest_u32(0x8057A740u), pso_gfx_guest_u32(0x8057DB18u));
  s += t;
  const unsigned char* mode = pso_gfx_guest_ptr(0x8057DB39u, 1);
  std::snprintf(t, sizeof t, "  \"area\": %u,\n  \"variant\": %u,\n  \"card_mode\": %d,\n  \"map\": \"%s\",\n", area, variant,
                mode ? (int)(signed char)mode[0] : -1, map_name(area, variant));
  s += t;
  json_floats(s, "light_params_8049AAC0", 0x8049AAC0u, 17);   /* +0 dir, +0xC dir used, +0x20 ambient scalar, +0x28 colour, +0x38 ambient */
  json_lightentry_matches(s);
  json_words(s, "nj_light0_obj_8053D3D8", 0x8053D3D8u, 16);
  json_words(s, "second_light_table_80480A88", 0x80480A88u, 32);
  std::snprintf(t, sizeof t, "  \"nj_light_mask\": %u,\n  \"nj_diffuse_fn\": %u,\n  \"nj_attn_fn\": %u,\n", pso_gfx_guest_u32(0x8057ED94u),
                pso_gfx_guest_u32(0x8057BCD4u), pso_gfx_guest_u32(0x8057BCD0u));
  s += t;
  std::snprintf(t, sizeof t, "  \"nj_fog\": {\"on\": %u, \"mode\": %u, \"flags\": %u, \"start\": %.6g, \"end\": %.6g, \"colour\": \"%08X\"},\n",
                pso_gfx_guest_u32(0x8057EDC8u), pso_gfx_guest_u32(0x8057EDB8u), pso_gfx_guest_u32(0x8057ED88u), guest_f32(0x8057EDC0u),
                guest_f32(0x8057EDBCu), pso_gfx_guest_u32(0x8057EDC4u));
  s += t;
  json_area_lights(s, "area_lights_8049B09C", 0x8049B09Cu, 8);      /* 8 entries, then other data */
  json_area_lights(s, "area_lights_b_8049AB1C", 0x8049AB1Cu, 32);
  json_floats(s, "camera_eye", 0x80496568u, 3);
  json_floats(s, "camera_look", 0x80496574u, 3);
  json_floats(s, "view_matrix_80496650", 0x80496650u, 12);
  s += "  ";
  s += survey;
  s += "\n}\n";
  std::error_code ec;
  const auto dir = light_tool_dir() / "dump" / "lighting";
  std::filesystem::create_directories(dir, ec);
  std::snprintf(t, sizeof t, "scene%02u_area%02u_var%02u_sub%02u_%02u%02u%02u.json", scene, area, variant, cur_sub(), now.wHour, now.wMinute, now.wSecond);
  const auto path = dir / t;
  FILE* f = fopen_path(path, "wb");
  if (!f) { g_lightDumpStatus = "Cannot write " + path.string(); return false; }
  std::fwrite(s.data(), 1, s.size(), f);
  std::fclose(f);
  g_lightDumpStatus = "Wrote " + path.string();
  std::fprintf(stdout, "  [overlay] lighting dump: %s\n", path.string().c_str());
  std::fflush(stdout);
  return true;
}
/* every frame, window open or not: finish a pending dump; test aids PSO_DEBUG_VIEW=<n> and
 * PSO_LIGHT_DUMP_AT=<presented frame>[,<frame>...] or every:<N> */
void light_debug_service() {
  static unsigned frame;
  static bool init;
  static std::vector<unsigned> at;
  static unsigned every;
  if (!init) {
    init = true;
    if (const char* e = std::getenv("PSO_DEBUG_VIEW")) { g_debugView = std::atoi(e); aurora_pso_debug_view(g_debugView); }
    if (const char* e = std::getenv("PSO_AO")) {   /* test aid: "strength[,radius[,fade[,power]]]" */
      AuroraPsoAo a{1.f, 14.f, 1800.f, 1.f};
      std::sscanf(e, "%f,%f,%f,%f", &a.strength, &a.radius, &a.fadeDistance, &a.power);
      aurora_pso_put_ao(&a);
    }
    if (const char* e = std::getenv("PSO_SCENE_BOUNCE")) {   /* test aid: "strength[,mask view 0/1]" */
      AuroraPsoBounce b{0.5f, 0.f, 1.0f, 0.6f, 1.f, 1.f};
      std::sscanf(e, "%f,%f,%f,%f,%f,%f", &b.strength, &b.showMask, &b.responseTime, &b.locality, &b.world, &b.probes);
      aurora_pso_put_bounce(&b);
    }
    if (const char* e = std::getenv("PSO_LIGHT_SHADOW_QUALITY")) aurora_pso_set_light_shadow_quality(std::atoi(e));   /* test aid: 0-3 */
    if (const char* e = std::getenv("PSO_PER_PIXEL_LIGHT")) aurora_pso_set_per_pixel_light(std::atoi(e));   /* test aid: 0/1 */
    if (const char* e = std::getenv("PSO_SUN_SHADOW")) {   /* test aid: "strength[,angle[,skip rules[,scenery[,distance]]]]" */
      AuroraPsoSunShadow s{0.5f, 4.f, 0.f, 0.f, 6000.f};
      std::sscanf(e, "%f,%f,%f,%f,%f", &s.strength, &s.angle, &s.showAll, &s.scenery, &s.distance);
      aurora_pso_put_sun_shadow(&s);
    }
    if (const char* e = std::getenv("PSO_CONTACT_SHADOW")) {   /* test aid: "strength[,length[,thickness]]" */
      AuroraPsoContactShadow s{0.45f, 36.f, 14.f, 1.f, 14.f, 0.5f};
      std::sscanf(e, "%f,%f,%f,%f,%f,%f", &s.strength, &s.length, &s.thickness, &s.hideGameShadow, &s.lightAngle, &s.selfShadow);
      aurora_pso_put_contact_shadow(&s);
    }
    const char* e = std::getenv("PSO_LIGHT_DUMP_AT");
    if (e && !std::strncmp(e, "every:", 6)) { every = (unsigned)std::strtoul(e + 6, nullptr, 10); e = nullptr; }
    while (e && *e) {
      at.push_back((unsigned)std::strtoul(e, nullptr, 10));
      e = std::strchr(e, ',');
      if (e) e++;
    }
  }
  frame++;   /* presented frames: fewer than game frames in an unpaced run, hence "every:N" */
  if (every && frame % every == 0 && !g_lightDumpPending) { g_lightDumpDelay = 12; g_lightDumpPending = true; }
  for (unsigned f : at) if (f == frame && !g_lightDumpPending) { g_lightDumpDelay = 12; g_lightDumpPending = true; }
  if (g_lightDumpDelay > 0 && --g_lightDumpDelay == 0) aurora_pso_light_survey(1);
  if (g_lightDumpPending && aurora_pso_light_survey(0) == 2) {
    std::vector<char> text(1 << 20);
    const int n = aurora_pso_light_survey_take(text.data(), (int)text.size());
    g_lightDumpPending = false;
    if (n >= (int)text.size()) g_lightDumpStatus = "Draw survey too large";
    else light_dump_write(std::string(text.data()));
  }
}

struct CamBookmark { unsigned area, variant; float pose[5]; std::string name; };
std::vector<CamBookmark> g_bookmarks;
bool g_bookmarksLoaded;
void bookmarks_load() {
  g_bookmarksLoaded = true;
  g_bookmarks.clear();
  FILE* f = fopen_path(light_tool_dir() / "caelum_bookmarks.txt", "rb");
  if (!f) return;
  char line[256];
  while (std::fgets(line, sizeof line, f)) {
    CamBookmark b{};
    int used = 0;
    if (std::sscanf(line, "%u %u %f %f %f %f %f %n", &b.area, &b.variant, &b.pose[0], &b.pose[1], &b.pose[2], &b.pose[3], &b.pose[4], &used) < 7) continue;
    b.name = line + used;
    while (!b.name.empty() && (b.name.back() == '\n' || b.name.back() == '\r')) b.name.pop_back();
    g_bookmarks.push_back(b);
  }
  std::fclose(f);
}
void bookmarks_save() {
  FILE* f = fopen_path(light_tool_dir() / "caelum_bookmarks.txt", "wb");
  if (!f) return;
  for (const auto& b : g_bookmarks)
    std::fprintf(f, "%u %u %.3f %.3f %.3f %.5f %.5f %s\n", b.area, b.variant, b.pose[0], b.pose[1], b.pose[2], b.pose[3], b.pose[4], b.name.c_str());
  std::fclose(f);
}
void lighting_tools_ui() {
  g_storyTabSeen = GetTickCount64();   /* teleport requests need the exe's service running */
  ImGui::SeparatorText("Debug view (3D draws)");
  static const char* const kViews[] = {"Off (normal picture)", "Lighting only (vertex colour / GX light, no textures)",
                                       "Textures only (no vertex colour or lighting)", "Normals (view space)", "Depth",
                                       "Draw class (red lit, green baked vertex colour, blue flat colour)",
                                       "Scene marker (green scenery, blue sky, red everything else)"};
  ImGui::SetNextItemWidth(420);
  if (ImGui::Combo("##debugview", &g_debugView, kViews, (int)(sizeof kViews / sizeof kViews[0]))) aurora_pso_debug_view(g_debugView);
  ImGui::TextDisabled("This session only. Screen UI and flat sprites keep their normal look.");

  {   /* modern lighting, phase 1: ambient occlusion (aurora gfx/pso_post_ao.cpp). The launcher's Ambient Occlusion
         toggle sets Strength; the other values last for this session. */
    AuroraPsoAo a{};
    aurora_pso_get_ao(&a);
    static float lastStrength = 1.0f;
    if (a.strength > 0.f) lastStrength = a.strength;
    bool on = a.strength > 0.f, changed = false;
    ImGui::SeparatorText("Ambient occlusion (modern lighting)");
    if (ImGui::Checkbox("Enable##ao", &on)) { a.strength = on ? lastStrength : 0.f; changed = true; }
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Strength##ao", &a.strength, 0.f, 3.f, "%.2f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Radius (20 = 1 m)##ao", &a.radius, 1.f, 80.f, "%.1f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Fade distance##ao", &a.fadeDistance, 100.f, 6000.f, "%.0f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Power##ao", &a.power, 0.3f, 3.f, "%.2f");
    if (ImGui::Button("Reset##ao")) { a = {on ? 1.0f : 0.f, 14.f, 1800.f, 1.f}; changed = true; }
    ImGui::SameLine();
    char aoText[120];
    std::snprintf(aoText, sizeof aoText, "Strength %.2f, Radius %.1f, Fade %.0f, Power %.2f", a.strength, a.radius, a.fadeDistance, a.power);
    if (ImGui::Button("Copy values##ao")) ImGui::SetClipboardText(aoText);
    if (changed) aurora_pso_put_ao(&a);
  }
  {   /* contact shadows (same pass): the launcher's Contact Shadows toggle sets Strength */
    AuroraPsoContactShadow s{};
    aurora_pso_get_contact_shadow(&s);
    static float lastStrength = 0.45f;
    if (s.strength > 0.f) lastStrength = s.strength;
    bool on = s.strength > 0.f, changed = false;
    ImGui::SeparatorText("Contact shadows (modern lighting)");
    if (ImGui::Checkbox("Enable##cs", &on)) { s.strength = on ? lastStrength : 0.f; changed = true; }
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Strength##cs", &s.strength, 0.f, 1.f, "%.2f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Length (20 = 1 m)##cs", &s.length, 4.f, 200.f, "%.0f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Caster thickness##cs", &s.thickness, 1.f, 60.f, "%.0f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Light angle (softness, degrees)##cs", &s.lightAngle, 0.f, 45.f, "%.0f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Self-shadow (characters on themselves)##cs", &s.selfShadow, 0.f, 1.f, "%.2f");
    bool hide = s.hideGameShadow != 0.f;
    if (ImGui::Checkbox("Hide the game's own character shadow##cs", &hide)) { s.hideGameShadow = hide ? 1.f : 0.f; changed = true; }
    if (ImGui::Button("Reset##cs")) { s = {on ? 0.45f : 0.f, 36.f, 14.f, 1.f, 14.f, 0.5f}; changed = true; }
    ImGui::SameLine();
    char csText[100];
    std::snprintf(csText, sizeof csText, "Strength %.2f, Length %.0f, Thickness %.0f, Angle %.0f, Self %.2f", s.strength, s.length,
                  s.thickness, s.lightAngle, s.selfShadow);
    if (ImGui::Button("Copy values##cs")) ImGui::SetClipboardText(csText);
    ImGui::TextDisabled("Cast by what is drawn after the scenery, away from the scene light. Needs readable ports on.");
    if (changed) aurora_pso_put_contact_shadow(&s);
  }
  {   /* scene bounce light (same pass): the launcher's Scene Bounce Light toggle sets Strength */
    AuroraPsoBounce b{};
    aurora_pso_get_bounce(&b);
    static float lastStrength = 0.5f;
    if (b.strength > 0.f) lastStrength = b.strength;
    bool on = b.strength > 0.f, changed = false;
    ImGui::SeparatorText("Scene bounce light (modern lighting)");
    if (ImGui::Checkbox("Enable##sb", &on)) { b.strength = on ? lastStrength : 0.f; changed = true; }
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Strength##sb", &b.strength, 0.f, 1.f, "%.2f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Response time (seconds; 0 = instant)##sb", &b.responseTime, 0.f, 3.f, "%.2f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Locality (0 = whole picture, 1 = nearby scenery)##sb", &b.locality, 0.f, 1.f, "%.2f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("World anchoring (0 = screen only)##sb", &b.world, 0.f, 1.f, "%.2f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Light probes (0 = off)##sb", &b.probes, 0.f, 1.f, "%.2f");
    {
      unsigned ps[5] = {};
      aurora_pso_probe_stats(ps);
      ImGui::Text("Probes: %u on the walkable floor, scenery mesh %u triangles, %u traces (last %u ms), %u cells lit", ps[1], ps[0],
                  ps[2], ps[4], ps[3]);
      if (ps[1] == 0) ImGui::TextDisabled("No probes here: no walkable collision floor (battle stages) - the world grid serves.");
    }
    static const char* const kBounceViews[] = {"Off", "What counts as drawn after the scenery (darkened)",
                                               "Coverage read (red local, green whole picture)",
                                               "World cells (checker; must stay put when the camera turns)",
                                               "World grid colour", "Light probe colour"};
    int view = static_cast<int>(b.showMask + 0.5f);
    ImGui::SetNextItemWidth(420);
    if (ImGui::Combo("Test view##sb", &view, kBounceViews, 6)) { b.showMask = static_cast<float>(view); changed = true; }
    ImGui::TextDisabled("Characters and objects take the colour and brightness of the scenery around them.");
    if (changed) aurora_pso_put_bounce(&b);
  }
  {   /* sun shadows (same pass): the launcher's Sun Shadows toggle sets Strength */
    AuroraPsoSunShadow s{};
    aurora_pso_get_sun_shadow(&s);
    static float lastStrength = 0.5f;
    if (s.strength > 0.f) lastStrength = s.strength;
    bool on = s.strength > 0.f, changed = false;
    ImGui::SeparatorText("Sun shadows (modern lighting)");
    if (ImGui::Checkbox("Enable##ss", &on)) { s.strength = on ? lastStrength : 0.f; changed = true; }
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Strength##ss", &s.strength, 0.f, 1.f, "%.2f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Light angle (degrees; larger = softer)##ss", &s.angle, 0.f, 20.f, "%.1f");
    ImGui::SetNextItemWidth(240);
    changed |= ImGui::SliderFloat("Distance (game units; 20 = 1 m)##ss", &s.distance, 500.f, 20000.f, "%.0f");
    bool scenery = s.scenery != 0.f;
    if (ImGui::Checkbox("Test: the scenery receives shadows too##ss", &scenery)) { s.scenery = scenery ? 1.f : 0.f; changed = true; }
    bool all = s.showAll != 0.f;
    if (ImGui::Checkbox("Test: also in enclosed scenes and on moving stages##ss", &all)) { s.showAll = all ? 1.f : 0.f; changed = true; }
    const float open = aurora_pso_sun_open();
    ImGui::Text("Scene open toward its light: %.0f%% (shadows fade in from 35%% to 65%%)", open * 100.f);
    if (on && open < 0.35f) ImGui::TextDisabled("Enclosed scene: no sun shadows here.");
    if (on && aurora_pso_sun_moving()) ImGui::TextDisabled("The scenery moves here: no sun shadows.");
    ImGui::TextDisabled("The scenery casts full-length shadows. Needs readable ports on.");
    if (changed) aurora_pso_put_sun_shadow(&s);
  }

  ImGui::Text("Scene colour target: %s", aurora_pso_float_scene_active() ? "RGBA16Float (HDR Rendering)" : "8-bit (window format)");
  {   /* Per-Pixel Lighting (the launcher's Lighting > Per-Pixel Lighting) */
    bool on = aurora_pso_get_per_pixel_light() != 0;
    ImGui::SeparatorText("Per-pixel lighting (modern lighting)");
    if (ImGui::Checkbox("Light lit draws per pixel", &on)) aurora_pso_set_per_pixel_light(on ? 1 : 0);
    ImGui::TextDisabled("The game's own lights, per pixel instead of per vertex. Baked scenery is not lit.");
  }
  {   /* shadow quality of the contact and sun shadows (the launcher's Lighting > Shadow Quality) */
    static const char* const kLevels[] = {"Low (1 ray, 6x6 blur)", "Medium (2 rays, 4x4)", "High (4 rays, 3x3)", "Ultra (8 rays, 2x2)"};
    int level = aurora_pso_get_light_shadow_quality();
    ImGui::SetNextItemWidth(240);
    if (ImGui::Combo("Contact and sun shadow quality", &level, kLevels, 4)) aurora_pso_set_light_shadow_quality(level);
  }
  {   /* GPU time of the modern lighting passes (timestamp queries) */
    static bool measure = false;
    ImGui::Checkbox("Measure the lighting's GPU time", &measure);
    const float ms = aurora_pso_light_gpu_ms(measure ? 1 : 0);
    if (measure) {
      ImGui::SameLine();
      if (ms >= 0.f) ImGui::Text("%.2f ms per frame", ms);
      else ImGui::TextDisabled("no value (all lighting off, or no timestamp queries on this device)");
    }
  }

  ImGui::SeparatorText("Lighting state");
  ImGui::BeginDisabled(g_lightDumpPending);
  if (ImGui::Button("Dump Lighting State")) { g_lightDumpDelay = 12; g_lightDumpPending = true; g_lightDumpStatus = "Collecting one frame..."; }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::TextDisabled("JSON in dump\\lighting beside the game");
  if (!g_lightDumpStatus.empty()) ImGui::TextWrapped("%s", g_lightDumpStatus.c_str());

  ImGui::SeparatorText("Camera bookmarks");
  if (!g_bookmarksLoaded) bookmarks_load();
  const unsigned area = cur_area(), variant = cur_variant(area);
  const float dx = guest_f32(0x80496574u), dy = guest_f32(0x80496578u), dz = guest_f32(0x8049657Cu);
  ImGui::Text("Here: %s  eye %.0f %.0f %.0f", map_name(area, variant), guest_f32(0x80496568u), guest_f32(0x8049656Cu), guest_f32(0x80496570u));
  static char name[64];
  ImGui::SetNextItemWidth(240);
  ImGui::InputText("Name##bookmark", name, sizeof name);
  ImGui::SameLine();
  ImGui::BeginDisabled(dx * dx + dy * dy + dz * dz < 1e-6f);
  if (ImGui::Button("Save Bookmark")) {
    CamBookmark b{area, variant, {guest_f32(0x80496568u), guest_f32(0x8049656Cu), guest_f32(0x80496570u), std::atan2(dx, dz),
                                  std::atan2(dy, std::sqrt(dx * dx + dz * dz))}, name[0] ? name : "view"};
    g_bookmarks.push_back(b);
    bookmarks_save();
    name[0] = 0;
  }
  ImGui::EndDisabled();
  int erase = -1;
  for (int i = 0; i < (int)g_bookmarks.size(); i++) {
    const auto& b = g_bookmarks[i];
    ImGui::PushID(i);
    ImGui::BeginDisabled(g_storyReq.load() != 0);
    if (ImGui::SmallButton("Go")) {
      if (b.area != area || b.variant != variant) g_storyReq = 0x05000000 | (int)(b.area << 16) | (int)b.variant;
      {
        std::lock_guard<std::mutex> lock(g_camPoseMutex);
        std::memcpy(g_camPose, b.pose, sizeof g_camPose);
        g_camPoseSet = true;
      }
      g_flyNoclip = 1;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::SmallButton("Delete")) erase = i;
    ImGui::SameLine();
    ImGui::Text("%s - %s", b.name.c_str(), map_name(b.area, b.variant));
    ImGui::PopID();
  }
  if (erase >= 0) { g_bookmarks.erase(g_bookmarks.begin() + erase); bookmarks_save(); }
  ImGui::TextWrapped("Go loads the bookmark's map if needed and puts the free camera at the saved view (Noclip is ticked; "
                     "untick it in Misc to get the game camera back). Offline play only.");
}

/* Render tab: bloom parameters, live. They last for this session; the launcher's Bloom rows keep working and
 * set Intensity only (brightness 50% = 1.0). */
void render_ui() {
  // Hide 2D UI (2026-11-20, moved here from Misc): the same switch as before, g_hideUi -> aurora_pso_debug_hide_ui
  // -> pso_snapshot::g_debugHide2D, so draw_prim drops exactly the draws a Snapshot leaves out. 3D is untouched.
  bool hideUi = g_hideUi.load() != 0;
  if (ImGui::Checkbox("Hide 2D UI", &hideUi)) g_hideUi.store(hideUi);
  ImGui::TextDisabled("Hides menus, HUD and text, like a Snapshot; the 3D scene still draws. Resets when the game closes.");
  {   // widescreen layout: subsystem isolation (2026-11-26, pso_ep3_widescreen_plan.md "Battle owners")
    ImGui::SeparatorText("Widescreen layout");
    static const char* const modes[] = {"Off", "Battles only", "Everywhere"};
    int mode = aurora_pso_get_ui_isolation();
    ImGui::SetNextItemWidth(240);
    if (ImGui::Combo("Subsystem isolation", &mode, modes, 3)) aurora_pso_set_ui_isolation(mode);
    ImGui::TextDisabled("UI drawn by different game objects (HUD, Start menu, chat bubbles...) is laid out separately,");
    ImGui::TextDisabled("so it never pulls on each other's anchors. Default: Everywhere. Applies live, for this session.");
  }
  lighting_tools_ui();
  AuroraPsoBloom b{};
  aurora_pso_get_bloom(&b);
  static float lastIntensity = 1.f;
  if (b.intensity > 0.f) lastIntensity = b.intensity;
  bool on = b.intensity > 0.f, changed = false;
  ImGui::SeparatorText("Bloom");
  if (ImGui::Checkbox("Enable", &on)) { b.intensity = on ? lastIntensity : 0.f; changed = true; }
  ImGui::SetNextItemWidth(240);
  changed |= ImGui::SliderFloat("Intensity", &b.intensity, 0.f, 5.f, "%.2f");
  ImGui::SetNextItemWidth(240);
  changed |= ImGui::SliderFloat("Threshold", &b.threshold, 0.f, 4.f, "%.3f");
  ImGui::SetNextItemWidth(240);
  changed |= ImGui::SliderFloat("Soft Knee", &b.softKnee, 0.f, 1.f, "%.2f");
  ImGui::SetNextItemWidth(240);
  changed |= ImGui::SliderFloat("Clamp", &b.clamp, 0.5f, 100.f, "%.2f", ImGuiSliderFlags_Logarithmic);
  ImGui::SetNextItemWidth(240);
  changed |= ImGui::SliderFloat("Diffusion", &b.diffusion, 1.f, 10.f, "%.2f");
  if (ImGui::Button("Reset")) { b = {on ? 1.f : 0.f, 1.f, 0.2f, 16.f, 7.f}; changed = true; }
  ImGui::SameLine();
  char text[160];
  std::snprintf(text, sizeof text, "Intensity %.2f, Threshold %.3f, Soft Knee %.2f, Clamp %.2f, Diffusion %.2f", b.intensity,
                b.threshold, b.softKnee, b.clamp, b.diffusion);
  if (ImGui::Button("Copy values")) ImGui::SetClipboardText(text);
  ImGui::TextDisabled("Applies live, for this session. Only big 3D scenes get bloom (1000+ draws).");
  if (!aurora_pso_float_scene_active()) ImGui::TextDisabled("Bloom and tonemapping need HDR Rendering: this session's scene is 8-bit.");
  if (changed) aurora_pso_put_bloom(&b);

  AuroraPsoDof d{};
  aurora_pso_get_dof(&d);
  static float lastStrength = 1.85f;
  if (d.strength > 0.f) lastStrength = d.strength;
  bool dofOn = d.strength > 0.f, dofChanged = false;
  ImGui::SeparatorText("Depth of field");
  if (ImGui::Checkbox("Enable##dof", &dofOn)) { d.strength = dofOn ? lastStrength : 0.f; dofChanged = true; }
  ImGui::SetNextItemWidth(240);
  dofChanged |= ImGui::SliderFloat("Strength", &d.strength, 0.f, 5.f, "%.2f");
  ImGui::SetNextItemWidth(240);
  dofChanged |= ImGui::SliderFloat("Focus Range", &d.focusRange, 0.f, 2.f, "%.2f");
  ImGui::SetNextItemWidth(240);
  dofChanged |= ImGui::SliderFloat("Max Blur", &d.maxBlur, 0.f, 0.05f, "%.4f");
  if (ImGui::Button("Reset##dof")) { d = {dofOn ? 1.85f : 0.f, 0.37f, 0.0084f}; dofChanged = true; }
  ImGui::SameLine();
  char dofText[120];
  std::snprintf(dofText, sizeof dofText, "Strength %.2f, Focus Range %.2f, Max Blur %.4f", d.strength, d.focusRange, d.maxBlur);
  if (ImGui::Button("Copy values##dof")) ImGui::SetClipboardText(dofText);
  if (dofChanged) aurora_pso_put_dof(&d);
}

void culling_ui() {
  ImGui::TextWrapped("Culling strength: how early objects (doors, NPCs, items) vanish at the sides. "
                     "1.00 = at the window edge, lower = later, 0 = never. Applies live.");
  if (ImGui::Button(" - ")) g_cullStrength -= 0.05f;
  ImGui::SameLine();
  ImGui::SetNextItemWidth(240);
  ImGui::SliderFloat("##cull", &g_cullStrength, 0.f, 2.f, "%.2f");
  ImGui::SameLine();
  if (ImGui::Button(" + ")) g_cullStrength += 0.05f;
  ImGui::SameLine();
  if (ImGui::Button("Reset")) g_cullStrength = 1.f;
  g_cullStrength = std::round(std::clamp(g_cullStrength, 0.f, 2.f) * 1000.f) / 1000.f;
  const float f = aurora_pso_wide_factor() * g_cullStrength;
  ImGui::Text("Squeeze factor sent to the tests: %.3f%s", f, f >= 1.f ? " (>= 1: original 4:3 culling)" : "");
}

/* Story tab (pso_ep3_story_tab_plan.md): chapter jump and the retail debug battle launcher. The exe runs the
 * requests on the game thread (host.c story_service) and reports the status a few times a second. */

/* Battle tab: the cards in each seat's hand during an offline battle; click a slot and pick a card to put in its place
 * (exe: host.c debug_hand_override, request 0x04). A cheat for testing card mods. */
static const char* card_name_of(int id) {
  for (const auto& c : g_cardNames)
    if (c.first == id) return c.second.c_str();
  return nullptr;
}
void battle_ui() {
  g_storyTabSeen = GetTickCount64();   /* the exe sends the status while a tab that needs it is on screen */
  int st[32];
  std::vector<std::pair<int, std::string>> names;
  {
    std::lock_guard<std::mutex> lock(g_battleMutex);
    std::memcpy(st, g_battleStatus, sizeof st);
    names = g_cardNames;
  }
  if (!g_battleSeen.load()) { ImGui::TextUnformatted("Waiting for the game..."); return; }
  /* Give card (exe: host.c debug_give_card, request 0x07): add copies of any card to your collection, e.g. a new
   * card from a modpack, so it can go into a deck. Offline play only. */
  if (ImGui::CollapsingHeader("Give card")) {
    static char giveFilter[64];
    static int copies = 1;
    ImGui::TextWrapped("Adds copies of a card to your collection (offline play only), so you can put it in a deck. "
                       "The copies stop at the card's normal limit. Save the game to keep them.");
    ImGui::SetNextItemWidth(120);
    ImGui::SliderInt("copies##give", &copies, 1, 9);
    ImGui::SetNextItemWidth(300);
    ImGui::InputTextWithHint("##givefilter", "type to filter (name or number)", giveFilter, sizeof giveFilter);
    if (ImGui::BeginListBox("##givecards", ImVec2(300, 180))) {
      std::string f = giveFilter;
      std::transform(f.begin(), f.end(), f.begin(), ::tolower);
      for (const auto& c : names) {
        std::string n = c.second;
        std::transform(n.begin(), n.end(), n.begin(), ::tolower);
        if (!f.empty() && n.find(f) == std::string::npos && std::to_string(c.first).find(f) != 0) continue;
        char row[64];
        std::snprintf(row, sizeof row, "#%03d %s##give", c.first, c.second.c_str());
        if (ImGui::Selectable(row) && !g_storyReq.load())
          g_storyReq = 0x07000000 | ((copies & 0xFF) << 16) | (c.first & 0xFFFF);
      }
      ImGui::EndListBox();
    }
    if (names.empty()) ImGui::TextDisabled("Card names arrive once the card table is loaded.");
    if (st[5] != 1) ImGui::TextDisabled("Available in offline play outside battles (e.g. in the city).");
    ImGui::Separator();
  }
  if (st[0] != 1) {
    ImGui::TextWrapped("Not in an offline battle. During an offline battle this tab shows the cards in each hand; click "
                       "a slot to replace that card with any other card, at once (a cheat for testing card mods).");
    return;
  }
  static int seat = 0;
  int seats = 0;
  for (int s = 0; s < 4; s++) if (st[8 + s * 6] != -1) seats |= 1 << s;
  ImGui::TextUnformatted("Seat:");
  for (int s = 0; s < 4; s++) {
    if (!(seats & (1 << s))) continue;
    ImGui::SameLine();
    char label[32];
    std::snprintf(label, sizeof label, s == 0 ? "1P (seat %d)" : "Seat %d", s + 1);
    ImGui::RadioButton(label, &seat, s);
  }
  if (!(seats & (1 << seat))) seat = 0;
  ImGui::TextDisabled("Seat 1 is normally your character; the others are partners and opponents.");
  ImGui::Separator();
  static int editing = -1;
  int shown = 5;
  if (st[8 + seat * 6 + 5] >= 0) shown = 6;
  for (int k = 0; k < shown; k++) {
    const int id = st[8 + seat * 6 + k];
    char label[96];
    if (id < 0) std::snprintf(label, sizeof label, "Slot %d: (empty)##slot%d", k + 1, k);
    else {
      const char* n = card_name_of(id);
      std::snprintf(label, sizeof label, "Slot %d: %s (#%d)##slot%d", k + 1, n ? n : "?", id, k);
    }
    ImGui::BeginDisabled(id < 0);
    if (ImGui::Button(label, ImVec2(320, 0))) { editing = k; ImGui::OpenPopup("Replace card"); }
    ImGui::EndDisabled();
  }
  if (ImGui::BeginPopup("Replace card")) {
    static char filter[64];
    ImGui::Text("Replace slot %d with:", editing + 1);
    ImGui::SetNextItemWidth(300);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint("##filter", "type to filter (name or number)", filter, sizeof filter);
    if (ImGui::BeginListBox("##cards", ImVec2(300, 320))) {
      std::string f = filter;
      std::transform(f.begin(), f.end(), f.begin(), ::tolower);
      for (const auto& c : names) {
        std::string n = c.second;
        std::transform(n.begin(), n.end(), n.begin(), ::tolower);
        if (!f.empty() && n.find(f) == std::string::npos && std::to_string(c.first).find(f) != 0) continue;
        char row[64];
        std::snprintf(row, sizeof row, "#%03d %s", c.first, c.second.c_str());
        if (ImGui::Selectable(row) && editing >= 0 && !g_storyReq.load()) {
          g_storyReq = 0x04000000 | (seat << 20) | (editing << 16) | (c.first & 0xFFFF);
          ImGui::CloseCurrentPopup();
        }
      }
      ImGui::EndListBox();
    }
    if (names.empty()) ImGui::TextDisabled("Card names arrive a moment after the battle starts.");
    ImGui::EndPopup();
  }
  if (g_storyReq.load()) ImGui::TextUnformatted("request sent, waiting for the game...");
  ImGui::Separator();
  ImGui::TextWrapped("The new card takes the place of one still in the deck (the replaced card goes back into the deck), "
                     "so the hand shows it at once. Offline battles only; online the server owns the cards.");
}

/* Misc tab: teleport to any walkable map, or a battle stage (exe: host.c debug_teleport, request 0x05), and choose the
 * stage of the next battle (request 0x06, applied in CardMode_SetNext). Offline play (scene 14) only. */
/* Checked one by one from a story-city state (temp/debug_tabs_1107/sweep): all load. Left out: map_city02 (the city
 * variant follows the story side and side 2 still loads map_city01). MapMan (stage 10) and n_map_13 (stage 16) have no
 * files on the disc: the exe refuses them unless a modpack supplies the scene (Caelum Modkit New Scene). */
struct MapDest { int area, variant; const char* name; };
static const MapDest kMaps[] = {
  {0, 0, "City (Hunters) - map_city00"}, {0, 1, "City (Arkz) - map_city01"},
  {15, 15, "Card Lobby 1 - map_cardlobby01"}, {15, 16, "Card Lobby 2 - map_cardlobby02"},
  {15, 17, "Card Lobby 3 - map_cardlobby03"}, {15, 18, "Card Lobby 4 - map_cardlobby04"},
  {15, 19, "Card Lobby 5 - map_cardlobby05"},
  {15, 0, "Lobby 1 - map_lobby_01"}, {15, 1, "Lobby 2 - map_lobby_02"}, {15, 2, "Lobby 3 - map_lobby_03"},
  {15, 3, "Lobby 4 - map_lobby_04"}, {15, 4, "Lobby 5 - map_lobby_05"}, {15, 5, "Lobby 6 - map_lobby_06"},
  {15, 6, "Lobby 7 - map_lobby_07"}, {15, 7, "Lobby 8 - map_lobby_08"}, {15, 8, "Lobby 9 - map_lobby_09"},
  {15, 9, "Lobby 10 - map_lobby_10"},
  {15, 10, "Battle lobby (red) - map_lobby_red_be00"}, {15, 11, "Battle lobby (yellow) - map_lobby_yellow_be00"},
  {15, 12, "Battle lobby (green) - map_lobby_green_be00"},
  {15, 13, "Soccer field 1 - map_soccer11"}, {15, 14, "Soccer field 2 - map_soccer12"},
  {1, 1, "Stage: Unguis Lapis - n_map_01"}, {1, 2, "Stage: Nebula Montana 1 - r_map_01"},
  {1, 3, "Stage: Lupus Silva 1 - r_map_02"}, {1, 4, "Stage: Lupus Silva 2 - r_map_03"},
  {1, 5, "Stage: Molae Venti - n_map_02"}, {1, 6, "Stage: Nebula Montana 2 - r_map_05"},
  {1, 7, "Stage: Tener Sinus - r_map_04"}, {1, 8, "Stage: Mortis Fons - n_map_04"},
  {1, 9, "Stage: Morgue - n_map_05"}, {1, 10, "Stage: Tower of Caelum - n_map_03"},
  {1, 12, "Stage: Simulator (dark without a battle) - n_map_07"}, {1, 15, "Stage: Dolor Odor - n_map_08"},
  {1, 16, "Stage: Ravum Aedes Sacra - n_map_09"},
  {1, 18, "Stage: Via Tubus - n_map_10"}, {1, 19, "Stage: Morgue (2) - n_map_06"},
  {1, 11, "Stage: new scene 10 (modpack) - MapMan"}, {1, 17, "Stage: new scene 16 (modpack) - n_map_13"},
};
const char* map_name(unsigned area, unsigned variant) {
  for (const auto& m : kMaps)
    if ((unsigned)m.area == area && (unsigned)m.variant == variant) return m.name;
  return "unlisted map";
}
void teleport_ui() {
  g_storyTabSeen = GetTickCount64();
  int st[32];
  {
    std::lock_guard<std::mutex> lock(g_battleMutex);
    std::memcpy(st, g_battleStatus, sizeof st);
  }
  const bool offline = g_battleSeen.load() && st[1] == 14;
  ImGui::TextUnformatted("Map teleport");
  static int pick = 0;
  ImGui::SetNextItemWidth(340);
  if (ImGui::BeginCombo("##map", kMaps[pick].name, ImGuiComboFlags_HeightLarge)) {
    for (int i = 0; i < (int)(sizeof kMaps / sizeof kMaps[0]); i++)
      if (ImGui::Selectable(kMaps[i].name, i == pick)) pick = i;
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(!offline || g_storyReq.load() != 0);
  if (ImGui::Button("Teleport")) g_storyReq = 0x05000000 | (kMaps[pick].area << 16) | kMaps[pick].variant;
  ImGui::EndDisabled();
  if (!offline) ImGui::TextDisabled("Offline play only (story mode or free battle: walking in the city, or in a battle).");
  bool noclip = g_flyNoclip.load() != 0;
  if (ImGui::Checkbox("Noclip (fly through walls and floors)", &noclip)) g_flyNoclip = noclip;
  ImGui::TextWrapped("While ticked your character ignores walls, floors and gravity: the stick moves it the way it "
                     "faces, Y rises, X sinks (hold R for 3x speed). Y and X do nothing else meanwhile. Untick it "
                     "above a floor: the game drops the character from there.");
  ImGui::TextWrapped("A teleported-to map has no character (the game creates it only in places it can reach): there "
                     "noclip flies the camera instead. Left stick: fly forward / sideways where you look; C-stick: "
                     "look around; Y up, X down, R faster.");
  ImGui::TextWrapped("Loads the map at once, the way the game moves between areas. Lobbies and card lobbies are online "
                     "areas: offline you can walk and look around, but nothing online works there. A battle stage opens "
                     "without a battle (no board or cards): use it to look at the scenery, then teleport back to a city. "
                     "Quick-save first (F5).");
  ImGui::Separator();
  ImGui::TextUnformatted("Stage of the next battle");
  static int stage = 0;   /* index into kMaps' stage rows, 0 = off */
  std::vector<int> stages;
  for (int i = 0; i < (int)(sizeof kMaps / sizeof kMaps[0]); i++) if (kMaps[i].area == 1) stages.push_back(i);
  const char* current = stage ? kMaps[stages[stage - 1]].name + 7 : "Off (the battle's own stage)";
  ImGui::SetNextItemWidth(340);
  if (ImGui::BeginCombo("##stage", current, ImGuiComboFlags_HeightLarge)) {
    if (ImGui::Selectable("Off (the battle's own stage)", stage == 0)) stage = 0;
    for (int i = 0; i < (int)stages.size(); i++)
      if (ImGui::Selectable(kMaps[stages[i]].name + 7, stage == i + 1)) stage = i + 1;
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(!g_battleSeen.load() || g_storyReq.load() != 0);
  if (ImGui::Button("Apply")) g_storyReq = 0x06000000 | (stage ? kMaps[stages[stage - 1]].variant : 0);
  ImGui::EndDisabled();
  if (st[4] > 0) ImGui::Text("Active: every battle starts on stage %d until you choose Off.", st[4] - 1);
  ImGui::TextWrapped("Start a battle as usual (battle counter, story battle or the Story tab's battle launcher): it is "
                     "played on the chosen stage's scenery, with the battle's own board.");
  if (g_storyReq.load()) ImGui::TextUnformatted("request sent, waiting for the game...");
}
void story_ui() {
  g_storyTabSeen = GetTickCount64();
  const bool allowed = g_storyAllowed.load() != 0;
  const int chH = g_storyChH.load(), chA = g_storyChA.load();
  ImGui::Text("Story city: %s   side: %s   Hunters chapter %d   Arkz chapter %d", allowed ? "yes" : "no",
              g_storySide.load() ? "Arkz" : "Hunters", chH + 1, chA + 1);
  if (!allowed)
    ImGui::TextWrapped("Jumps work only in story mode while walking in the city (load a story save first).");
  ImGui::Separator();
  static int side = 0, chapter = 0;
  ImGui::RadioButton("Hunters", &side, 0);
  ImGui::SameLine();
  ImGui::RadioButton("Arkz", &side, 1);
  ImGui::SameLine();
  const int chapterCount = (int)pso_story_chapter_count((unsigned)side);
  chapter = std::min(chapter, chapterCount - 1);
  ImGui::SetNextItemWidth(285);
  char preview[64];
  if (pso_story_true_final(side, chapter)) std::snprintf(preview, sizeof preview, "Chapter 23 - Great Ambition 2");
  else std::snprintf(preview, sizeof preview, "Chapter %d", chapter + 1);
  if (ImGui::BeginCombo("##chapter", preview)) {
    for (int i = 0; i < chapterCount; i++) {
      char name[64];
      if (pso_story_true_final(side, i)) std::snprintf(name, sizeof name, "Chapter 23 - Great Ambition 2");
      else std::snprintf(name, sizeof name, "Chapter %d", i + 1);
      if (ImGui::Selectable(name, i == chapter)) chapter = i;
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(!allowed);
  if (ImGui::Button("Jump to chapter")) ImGui::OpenPopup("Jump to chapter?");
  ImGui::EndDisabled();
  if (ImGui::BeginPopupModal("Jump to chapter?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Jump to %s chapter %d?", side ? "Arkz" : "Hunters", chapter + 1);
    ImGui::TextWrapped("This resets the story progress of the loaded character to the start of that chapter "
                       "(the game's own debug jump). Quick-save first (F5) or use a spare memory card.");
    if (pso_story_true_final(side, chapter))
      ImGui::TextWrapped("Great Ambition 2 uses the final Hunters city with both story-clear flags set.");
    if (ImGui::Button("Jump")) {
      g_storyReq = 0x01000000 | (side << 16) | chapter;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
  ImGui::Separator();
  ImGui::TextWrapped("Battle launcher: the developers' battle setup (play mode, map, decks incl. CPU, teams), "
                     "for any story battle map.");
  ImGui::BeginDisabled(!allowed);
  if (ImGui::Button("Open battle launcher")) g_storyReq = 0x02000000;
  ImGui::EndDisabled();
  ImGui::Separator();
  /* cheat: one copy of every story character card the player lacks (host.c story_unlock_characters); unticking
   * removes only the copies it added in this run. A chapter jump keeps cards, so one pass is enough. */
  static bool unlockAll = false;
  /* always clickable: the change waits here until the game is in the story city (the exe refuses it elsewhere) */
  static int unlockSend = 0;   /* request still to send: 0x03000000 on, 0x03000001 off */
  if (ImGui::Checkbox("Unlock all story characters (cheat)", &unlockAll))
    unlockSend = unlockAll ? 0x03000000 : 0x03000001;
  if (unlockSend && allowed && !g_storyReq.load()) { g_storyReq = unlockSend; unlockSend = 0; }
  if (unlockSend) {
    ImGui::SameLine();
    ImGui::TextUnformatted("(waits for the story city)");
  }
  ImGui::TextWrapped("Gives one card of each story character you don't own, for the deck editor. Saving the game "
                     "keeps them. Unticking removes only the cards this cheat gave in this run.");
  ImGui::Separator();
  /* cheat: the exe (host.c easy_wins_on) holds our story character's HP and sets the opponents' to 1 - only in
   * offline story mode, and only after a chapter jump or battle launch from this tab (never online) */
  bool easy = g_storyEasy.load() != 0;
  if (ImGui::Checkbox("Easy battle wins (cheat)", &easy)) g_storyEasy = easy ? 1 : 0;
  ImGui::TextWrapped("Your story character's HP never drops and the opponents start at 1 HP. Works only offline, "
                     "in chapters or battles started from this tab.");
  if (g_storyReq.load()) ImGui::TextUnformatted("request sent, waiting for the game...");
}

/* Misc tab "Show interpolated": the window as a grid of small cells, each tinted by the status of the last draw
 * covering it, so overlapping draws do not add up (draw rectangles, not exact shapes; 3D draws are not depth sorted) */
void show_interp_overlay() {
  if (!g_showInterp) return;
  static const ImU32 kCol[] = {IM_COL32(128, 128, 128, 90), IM_COL32(40, 110, 255, 110), IM_COL32(255, 200, 0, 110), IM_COL32(255, 30, 30, 110)};
  constexpr float kCell = 6.f;
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  const int w = (int)(size.x / kCell) + 1, h = (int)(size.y / kCell) + 1;
  static std::vector<unsigned char> grid;
  grid.assign((size_t)w * h, 255);
  float sx, sy, ox, oy;
  for (const auto& d : g_draws) {
    if (d.hidden || (!d.ortho && !g_showInterp3d)) continue;
    if (d.x1 - d.x0 >= 600.f && d.y1 - d.y0 >= 440.f) continue;   /* whole-screen draws would hide the rest */
    game_mapping(sx, sy, ox, oy, d.anchor);
    const int x0 = std::clamp((int)((ox + d.x0 * sx) / kCell), 0, w), x1 = std::clamp((int)((ox + d.x1 * sx) / kCell) + 1, 0, w);
    const int y0 = std::clamp((int)((oy + d.y0 * sy) / kCell), 0, h), y1 = std::clamp((int)((oy + d.y1 * sy) / kCell) + 1, 0, h);
    for (int y = y0; y < y1; y++) std::memset(&grid[(size_t)y * w + x0], d.interp & 3, x1 > x0 ? x1 - x0 : 0);
  }
  auto* list = ImGui::GetForegroundDrawList();
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w;) {                                     /* runs of one colour: one rectangle */
      const unsigned char c = grid[(size_t)y * w + x];
      int e = x + 1;
      while (e < w && grid[(size_t)y * w + e] == c) e++;
      if (c != 255) list->AddRectFilled(ImVec2(x * kCell, y * kCell), ImVec2(e * kCell, (y + 1) * kCell), kCol[c]);
      x = e;
    }
}

void debug_window(bool* open, unsigned frame) {
  show_interp_overlay();
  ImGui::SetNextWindowPos(ImVec2(20, 20), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2(520, 520), ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("Debug", open)) { ImGui::End(); return; }
  ImGui::Text("Game running (debug frame %u)", frame);
  ImGui::Text("Scene %u, sub-scene %u, session mode %u, story side %u (%s)", pso_gfx_guest_u32(0x80496520u),
              cur_sub(), pso_gfx_guest_u32(0x8057A740u), pso_gfx_guest_u32(0x8057DB18u), kSideNames[cur_side()]);
  ImGui::Separator();
  {
    static int ws = -1;
    if (ws < 0) { const char* e = std::getenv("PSO_WIDESCREEN"); ws = e && e[0] && e[0] != '0'; }
    bool on = ws != 0;
    if (ImGui::Checkbox("Widescreen (live)", &on)) { ws = on; aurora_pso_set_widescreen(on); }
    ImGui::SameLine();
    ImGui::Text("x factor %.3f", aurora_pso_wide_factor());
  }
  if (ImGui::Button(g_paused ? "Resume" : "Pause")) {
    g_paused = !g_paused;
    std::fprintf(stdout, "  [overlay] Pause button: %s\n", g_paused ? "pause" : "resume");
    std::fflush(stdout);
  }
  ImGui::SameLine();
  ImGui::Checkbox("Block game input", &g_blockGame);
  if (ImGui::BeginTabBar("debug_tabs")) {
    if (ImGui::BeginTabItem("Inspect")) {
      ImGui::Checkbox("Inspect", &g_inspect);
      ImGui::SameLine();
      ImGui::Checkbox("2D only (UI)", &g_only2d);
      ImGui::SameLine();
      fingerprint_ui();
      if (g_inspect) inspect_ui();
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Culling")) {
      culling_ui();
      ImGui::EndTabItem();
    }
    static bool selectRender = getenv("PSO_DEBUG_RENDER_TAB") != nullptr;
    const ImGuiTabItemFlags renderFlags = selectRender ? ImGuiTabItemFlags_SetSelected : 0;
    selectRender = false;
    if (ImGui::BeginTabItem("Render", nullptr, renderFlags)) {
      render_ui();
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Story")) {
      story_ui();
      ImGui::EndTabItem();
    }
    /* PSO_DEBUG_TAB=Battle / Misc: open the debug window on that tab (a test aid) */
    static const char* selectTab = getenv("PSO_DEBUG_TAB");
    const ImGuiTabItemFlags battleFlags = selectTab && !std::strcmp(selectTab, "Battle") ? ImGuiTabItemFlags_SetSelected : 0;
    const ImGuiTabItemFlags miscFlags = selectTab && !std::strcmp(selectTab, "Misc") ? ImGuiTabItemFlags_SetSelected : 0;
    if (ImGui::GetFrameCount() > 5) selectTab = nullptr;
    if (ImGui::BeginTabItem("Battle", nullptr, battleFlags)) {
      battle_ui();
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Misc", nullptr, miscFlags)) {
      teleport_ui();
      ImGui::Separator();
      bool hidePlayer = g_hidePlayer.load() != 0;
      if (ImGui::Checkbox("Hide player character", &hidePlayer)) g_hidePlayer.store(hidePlayer);
      ImGui::TextDisabled("Rendering only; resets when the game closes. Hide 2D UI is on the Render tab.");
      ImGui::Separator();
      bool slowLoading = g_forceSlowLoading.load() != 0;
      if (ImGui::Checkbox("Force slow loading", &slowLoading)) g_forceSlowLoading.store(slowLoading);
      ImGui::TextWrapped("Keep each loading screen visible for at least 4 seconds. Disable to release it immediately.");
      if (g_recordState == 1) ImGui::TextDisabled("Slow loading is suspended during recording.");
      ImGui::Separator();
      ImGui::TextUnformatted("Gameplay recording");
      if(g_paused) ImGui::TextUnformatted("Resume the game to start or stop recording.");
      ImGui::BeginDisabled(g_recordState == 1 || g_recordState == -2);
      ImGui::SetNextItemWidth(320.0f);
      ImGui::InputText("Folder name",g_recordName,sizeof g_recordName);
      ImGui::EndDisabled();
      ImGui::TextDisabled("Leave blank for an automatic name.");
      ImGui::BeginDisabled(g_recordState == 1 || g_recordState == -2 || g_paused);
      if (ImGui::Button("Record")) {
        std::memcpy(g_requestedRecordName,g_recordName,sizeof g_recordName);
        g_recordRequest.store(1);
      }
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(g_recordState != 1 || g_paused);
      if (ImGui::Button("Stop Recording")) g_recordRequest.store(2);
      ImGui::EndDisabled();
      ImGui::TextWrapped("%s",g_recordStatus.c_str());
      ImGui::TextWrapped("Recordings include a starting checkpoint and can replay without a server.");
      ImGui::Separator();
      ImGui::TextUnformatted("Frame interpolation");
      ImGui::Checkbox("Show interpolated", &g_showInterp);
      ImGui::SameLine();
      ImGui::Checkbox("Include 3D draws", &g_showInterp3d);
      ImGui::TextWrapped("Blue = interpolated, yellow = follows the camera only, red = not interpolated, grey = unknown "
                         "(unlock the framerate). Coarse rectangles, not exact shapes. Shows the exact tick frames while on, "
                         "so motion looks like 30 fps. Inspect shows the reason for a single draw.");
      ImGui::Separator();
      ImGui::TextUnformatted("Save states");
      if (ImGui::Button("Load State...")) load_state_open_dialog();
      {
        std::string pick;
        { std::lock_guard lk(g_loadStateLock); pick.swap(g_loadStatePick); }
        if (!pick.empty() && load_state(pick)) g_loadStateQuit = true;
      }
      ImGui::TextWrapped("Restarts the game from a save state (F5 saves one). It plays on a copy of the state's memory "
                         "card (saves\loaded_state_card); the state must come from this build.");
      if (!g_loadStateStatus.empty()) ImGui::TextWrapped("%s", g_loadStateStatus.c_str());
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  ImGui::End();
}

#endif  // PSO_DEBUG_BUILD
}  // namespace

extern "C" float pso_overlay_cull_strength(void) { return g_cullStrength; }
extern "C" int pso_overlay_story_poll(void) { return g_storyReq.exchange(0); }
/* the exe does its Story work only while the tab is on screen (drawn within the last half second) */
extern "C" int pso_overlay_story_easy(void) { return g_storyEasy.load(); }
// Environment switches are for private regression runs; still require debug mode.
static int debug_visibility(const std::atomic<int>& toggle, const char* name) {
  if (!debug_enabled()) return 0;
  const char* e = std::getenv(name);
  return toggle.load() || (e && e[0] && e[0] != '0');
}
extern "C" int pso_overlay_hide_player(void) { return debug_visibility(g_hidePlayer, "PSO_HIDE_PLAYER"); }
extern "C" int pso_overlay_hide_ui(void) { return debug_visibility(g_hideUi, "PSO_HIDE_UI"); }
extern "C" int pso_overlay_slow_loading(void) { return debug_enabled() ? g_forceSlowLoading.load() : 0; }
extern "C" int pso_overlay_story_wanted(void) {
  return g_debug_open && GetTickCount64() - g_storyTabSeen.load() < 500 ? 1 : 0;
}
extern "C" void pso_overlay_battle_status(const int* values, int count) {
  std::lock_guard<std::mutex> lock(g_battleMutex);
  for (int i = 0; i < 32; i++) g_battleStatus[i] = i < count ? values[i] : -1;
  g_battleSeen = 1;
}
extern "C" int pso_overlay_noclip(void) {
  if (!debug_enabled()) return 0;
  const char* e = std::getenv("PSO_NOCLIP_TEST");
  return g_flyNoclip.load() || (e && e[0] && e[0] != '0');
}
/* the exe writes draw-scope markers into the FIFO (host_gfx.c hostgfx_scope_marker) only while this is 1: the
 * Scene marker view is on or a lighting dump is under way */
extern "C" int aurora_pso_scenery_markers_wanted(void);
extern "C" int pso_overlay_scope_markers(void) {
  if (aurora_pso_scenery_markers_wanted()) return 1;   /* contact shadows / bounce light snapshot the scenery at its end */
#ifdef PSO_DEBUG_BUILD
  return debug_enabled() && (g_debugView == 6 || g_lightDumpPending) ? 1 : 0;
#else
  return 0;
#endif
}
/* a camera bookmark's pose for the exe's free camera, read once (host.c noclip_frame): eye x y z, yaw, pitch */
extern "C" int pso_overlay_freecam_take(float* pose) {
#ifdef PSO_DEBUG_BUILD
  if (!debug_enabled()) return 0;
  std::lock_guard<std::mutex> lock(g_camPoseMutex);
  if (!g_camPoseSet) return 0;
  std::memcpy(pose, g_camPose, sizeof g_camPose);
  g_camPoseSet = false;
  return 1;
#else
  (void)pose;
  return 0;
#endif
}
extern "C" void pso_overlay_card_names(const char* text) {
  std::lock_guard<std::mutex> lock(g_battleMutex);
  g_cardNames.clear();
  for (const char* p = text; p && *p;) {
    const char* end = std::strchr(p, '\n');
    std::string line(p, end ? end - p : std::strlen(p));
    const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
    if (t2 != std::string::npos) g_cardNames.emplace_back(std::atoi(line.c_str()), line.substr(t2 + 1));
    p = end ? end + 1 : nullptr;
  }
}
extern "C" void pso_overlay_story_status(int allowed, int side, int chapterHero, int chapterArkz) {
  g_storyAllowed = allowed;
  g_storySide = side;
  g_storyChH = chapterHero;
  g_storyChA = chapterArkz;
}

extern "C" void pso_overlay_install(void) {
  load_rules();
  if (g_installed) return;
  g_installed = true;
  SDL_AddEventWatch(watch, nullptr);
}

/* The overlay does NOT pause the game (online play never could pause): the game keeps running underneath while the
 * menu is shown, and pso_gfx.c hands the game neutral input (no pad, no keyboard, no wheel) while
 * pso_overlay_captures_input() is 1. Two calls per game frame, inside pso_gfx_frame_masked:
 *   pso_overlay_frame_begin() - after aurora_update: opens/closes and handles the menu input;
 *   pso_overlay_frame_draw()  - between the game's FIFO and aurora_end_frame: the ImGui debug window.
 * After it closes, input stays captured until Esc / Return / the gamepad buttons are released. */
namespace {
Rml::ElementDocument* g_doc;
std::vector<std::string> g_items;
int g_focus;
bool g_debug, g_doc_shown, g_releasing;
unsigned g_frame;
int (*g_opt_open)(const char*);     /* pso_launcher.cpp: the launcher's Options page inside the game */
int (*g_controls_open)(const char*);
int (*g_opt_frame)(int);
std::string g_page_focus = "ov-options";   /* the button that opened a launcher page (focus on return) */
bool g_options, g_confirm;
const char* const kMainItems[] = {"ov-resume", "ov-voice", "ov-options", "ov-controls", "ov-quit", "ov-snapshot"};
bool g_voice;                 /* the Voice Chat panel is open (voice_panel.cpp) */
std::chrono::steady_clock::time_point g_voice_hint;   /* until then: "only on a server that supports it" */
std::string g_voice_rml;      /* what the panel shows now: rebuilt only when it changes */
const char* const kConfirmItems[] = {"ov-reset-no", "ov-reset-yes"};

/* The online notice (host.c online_request_hook, through pso_gfx_notice): before going online the game asks here.
 * 1 = gameplay mods were used, so Caelum must restart without them (Cancel / OK); 2 = online play is off in Mod
 * Testing mode (OK). The answer is read once by the exe: -1 open, 0 Cancel, 1 OK. Closing the menu any other way
 * (Esc, the pad's B) is Cancel. */
std::atomic<int> g_noticeRequest{0}, g_noticeAnswer{-1};
int g_notice;
/* Quit Game (quit_service): 0 none, 1 asked the game, 2 saving, 3 cannot save (asking), 4 saving slowly (asking),
 * 5 back in the game while it still saves */
int g_quitPhase;
/* Kind 3: a dialog for other parts of the DLL (pso_mods.hpp DialogHooks: server modpacks, user 2026-11-17 - the native
 * windows needed a mouse or keyboard). Its own title, text and button labels ("" = no such button); the text can change
 * while it is shown (download progress); the answer goes to g_dialogAnswer (-1 open, 0 Cancel, 1 OK), not to the exe. */
std::mutex g_dialogLock;
std::string g_dialogTitle, g_dialogText, g_dialogOk, g_dialogCancel;
std::atomic<unsigned> g_dialogSerial{0};
unsigned g_dialogDrawn;
std::atomic<int> g_dialogAnswer{-1};
std::atomic<bool> g_dialogCloseRequest{false};
std::string rml_text(const std::string& s) {   /* plain text with line breaks -> RML */
  std::string out;
  for (char c : s) {
    if (c == '&') out += "&amp;"; else if (c == '<') out += "&lt;"; else if (c == '>') out += "&gt;";
    else if (c == '\n') out += "<br/>"; else out += c;
  }
  return out;
}
int dialog_cancel_answer() { std::lock_guard g(g_dialogLock); return g_dialogCancel.empty() ? 1 : 0; }
const char* const kNoticeText[] = {"",
  "Online mode needs the mods that can change gameplay turned off, so the game will now restart without them. "
  "Texture packs and other cosmetic mods stay on. Choose Cancel to stay on the title screen and keep playing offline.",
  "Online play is turned off in Mod Testing mode. To play online, turn Mod Testing mode off in the launcher "
  "(Mods > Testing...) and start the game again."};

void set_items(bool confirm) {
  g_confirm = confirm;
  if (g_doc) if (auto* block = g_doc->GetElementById("snapshot-block"))
    block->SetClass("hidden", confirm || g_notice || g_voice || !pso_snapshot_last_revision());
  g_items.clear();
  g_focus = 0;
  if (!g_doc) return;
  /* Voice Chat open: the box moves to the top of the screen and the panel fills the height (overlay.rml #box.voice) */
  if (auto* e = g_doc->GetElementById("box")) e->SetClass("voice", g_voice && !confirm && !g_notice);
  g_doc->SetClass("voice", g_voice && !confirm && !g_notice);   /* body.voice: a darker backdrop behind the panel */
  if (auto* e = g_doc->GetElementById("title")) {
    if (g_notice == 3) { std::lock_guard g(g_dialogLock); e->SetInnerRML(rml_text(g_dialogTitle)); }
    else e->SetInnerRML(g_notice ? "Online Mode" : "Menu");
  }
  if (auto* e = g_doc->GetElementById("ov-notice")) e->SetClass("hidden", !g_notice);
  if (g_notice) {
    if (auto* e = g_doc->GetElementById("ov-main")) e->SetClass("hidden", true);
    if (auto* e = g_doc->GetElementById("ov-confirm")) e->SetClass("hidden", true);
    if (g_notice == 3) {   /* the dialog of other DLL code: its own text and buttons */
      std::lock_guard g(g_dialogLock);
      g_dialogDrawn = g_dialogSerial;
      if (auto* e = g_doc->GetElementById("notice-text")) { e->SetClass("notr", true); e->SetInnerRML(rml_text(g_dialogText)); }
      if (auto* e = g_doc->GetElementById("ov-notice-cancel")) { e->SetClass("hidden", g_dialogCancel.empty()); e->SetInnerRML(rml_text(g_dialogCancel)); }
      if (auto* e = g_doc->GetElementById("ov-notice-ok")) { e->SetClass("hidden", g_dialogOk.empty()); e->SetInnerRML(rml_text(g_dialogOk)); }
      if (!g_dialogCancel.empty()) g_items.push_back("ov-notice-cancel");
      if (!g_dialogOk.empty()) g_items.push_back("ov-notice-ok");
      g_focus = g_quitPhase ? 0 : (int)g_items.size() - 1;   /* Quit Game questions: Cancel first */
      return;
    }
    if (auto* e = g_doc->GetElementById("notice-text")) { e->SetClass("notr", false); e->SetInnerRML(kNoticeText[g_notice]); }
    if (auto* e = g_doc->GetElementById("ov-notice-cancel")) { e->SetClass("hidden", g_notice == 2); e->SetInnerRML("Cancel"); }
    if (auto* e = g_doc->GetElementById("ov-notice-ok")) { e->SetClass("hidden", false); e->SetInnerRML("OK"); }
    if (g_notice == 1) g_items.push_back("ov-notice-cancel");
    g_items.push_back("ov-notice-ok");
    g_focus = (int)g_items.size() - 1;
    return;
  }
  if (auto* e = g_doc->GetElementById("ov-voice-box")) e->SetClass("hidden", !g_voice || confirm);
  /* user 2026-11-17: Voice Chat only works on a server that supports it (it sent its voice configuration): greyed out
     offline and on other servers; choosing it then shows a short note (g_voice_hint) instead of the panel */
  if (auto* e = g_doc->GetElementById("ov-voice")) e->SetClass("off", !pso_voice_server_supported());
  if (g_voice && !confirm) {
    if (auto* e = g_doc->GetElementById("ov-main")) e->SetClass("hidden", true);
    if (auto* e = g_doc->GetElementById("ov-confirm")) e->SetClass("hidden", true);
    if (auto* e = g_doc->GetElementById("title")) e->SetInnerRML("Voice Chat");
    Rml::ElementList buttons;
    if (auto* panel = g_doc->GetElementById("ov-voice-panel")) panel->QuerySelectorAll(buttons, "button");
    for (auto* b : buttons) if (!b->GetId().empty()) g_items.push_back(b->GetId());
    g_items.push_back("ov-voice-back");
    return;
  }
  if (auto* e = g_doc->GetElementById("ov-main")) e->SetClass("hidden", confirm);
  if (auto* e = g_doc->GetElementById("ov-confirm")) e->SetClass("hidden", !confirm);
  if (confirm) { for (const char* id : kConfirmItems) g_items.push_back(id); return; }
  for (const char* id : kMainItems) {
    auto* e = g_doc->GetElementById(id);
    if (e && !e->IsClassSet("hidden")) g_items.push_back(id);
  }
}

void snapshot_preview() {
  if(!g_doc)return;
  const auto revision=pso_snapshot_last_revision();
  const bool available=revision!=0 && pso_snapshot_last_path()[0];
  if(auto* block=g_doc->GetElementById("snapshot-block")) {
    block->SetClass("hidden",!available || g_confirm || g_voice);   /* would cover the Voice Chat settings */
    block->SetProperty("width",std::to_string(18.f*pso_snapshot_last_aspect())+"vh");
  }
  if(auto* button=g_doc->GetElementById("ov-snapshot")) {
    button->SetClass("hidden",!available);
    button->SetProperty("width",std::to_string(18.f*pso_snapshot_last_aspect())+"vh");
  }
  if(auto* image=g_doc->GetElementById("snapshot-image")) {
    if(available)image->SetAttribute("src","snapshot://last/"+std::to_string(revision));
    else image->RemoveAttribute("src");
  }
}

/* Reset: a cold boot, like the console's reset button - this exe starts again with the same command line (the
 * launcher is skipped, PSO_RESET_BOOT) and this process ends */
/* the environment as it was when this DLL loaded (before the boot code set PSO_* variables that change how the exe
 * starts): the reset child gets this one, else it would not start as a player */
#ifdef _WIN32
std::wstring capture_env() {
  std::wstring env;
  if (wchar_t* b = GetEnvironmentStringsW()) {
    for (const wchar_t* p = b; *p; p += wcslen(p) + 1) { env += p; env += L'\0'; }
    FreeEnvironmentStringsW(b);
  }
  return env;
}
const std::wstring g_bootEnv = capture_env();

bool relaunch(int modMode = -1) {
  std::wstring env;   /* without a Load State's PSO_RESUME: Reset is a cold boot, not that state again */
  for (size_t at = 0; at < g_bootEnv.size() && g_bootEnv[at];) {
    const std::wstring var = g_bootEnv.c_str() + at;
    at += var.size() + 1;
    if (_wcsnicmp(var.c_str(), L"PSO_RESUME=", 11) == 0 || _wcsnicmp(var.c_str(), L"PSO_RESET_BOOT=", 15) == 0) continue;
    if(modMode>=0 && _wcsnicmp(var.c_str(),L"PSO_MODS_CLEAN_BOOT=",20)==0)continue;
    env += var; env += L'\0';
  }
  if(modMode>=0){env+=modMode?L"PSO_MODS_CLEAN_BOOT=1":L"PSO_MODS_CLEAN_BOOT=0";env+=L'\0';}
  env += L"PSO_RESET_BOOT=1";
  env += L'\0';
  env += L'\0';
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  wchar_t* cmd = _wcsdup(GetCommandLineW());
  const BOOL ok = CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT, env.data(), nullptr,
                                 &si, &pi);
  std::free(cmd);
  if (!ok) { std::fprintf(stdout, "  [overlay] Reset: relaunch failed (%lu)\n", GetLastError()); std::fflush(stdout); return false; }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  std::fprintf(stdout, "  [overlay] Reset: game restarted\n");
  std::fflush(stdout);
  return true;
}
#else
/* Linux: the same - the boot environment as name=value strings, and this exe started again with its own arguments */
std::vector<std::string> capture_env() {
  std::vector<std::string> env;
  for (char** e = environ; e && *e; ++e) env.emplace_back(*e);
  return env;
}
const std::vector<std::string> g_bootEnv = capture_env();
bool env_named(const std::string& var, const char* name_eq) { return var.rfind(name_eq, 0) == 0; }
/* argv of this process (from /proc/self/cmdline), with `extra` appended */
std::vector<std::string> self_args(const std::vector<std::string>& extra) {
  std::vector<std::string> args;
  if (FILE* f = std::fopen("/proc/self/cmdline", "rb")) {
    std::string cur;
    int c;
    while ((c = std::fgetc(f)) != EOF) {
      if (c) cur += (char)c;
      else { args.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) args.push_back(cur);
    std::fclose(f);
  }
  args.insert(args.end(), extra.begin(), extra.end());
  return args;
}
/* start /proc/self/exe again with these arguments and this environment (not waited for); errno on failure */
int spawn_self(const std::vector<std::string>& args, const std::vector<std::string>& env) {
  std::vector<char*> argv, envp;
  for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  for (const auto& e : env) envp.push_back(const_cast<char*>(e.c_str()));
  envp.push_back(nullptr);
  char exe[4096];
  const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  if (n <= 0) return errno;
  exe[n] = 0;
  pid_t pid;
  return posix_spawn(&pid, exe, nullptr, nullptr, argv.data(), envp.data());
}

bool relaunch(int modMode = -1) {
  std::vector<std::string> env;   /* without a Load State's PSO_RESUME: Reset is a cold boot, not that state again */
  for (const auto& var : g_bootEnv) {
    if (env_named(var, "PSO_RESUME=") || env_named(var, "PSO_RESET_BOOT=")) continue;
    if (modMode >= 0 && env_named(var, "PSO_MODS_CLEAN_BOOT=")) continue;
    env.push_back(var);
  }
  if (modMode >= 0) env.push_back(modMode ? "PSO_MODS_CLEAN_BOOT=1" : "PSO_MODS_CLEAN_BOOT=0");
  env.push_back("PSO_RESET_BOOT=1");
  if (const int err = spawn_self(self_args({}), env)) {
    std::fprintf(stdout, "  [overlay] Reset: relaunch failed (%d)\n", err);
    std::fflush(stdout);
    return false;
  }
  std::fprintf(stdout, "  [overlay] Reset: game restarted\n");
  std::fflush(stdout);
  return true;
}
#endif

void open_overlay() {
  Rml::Context* ctx = aurora::rmlui::get_context();
  const std::string dir = find_ui_dir();
  /* the launcher's language (pso_i18n.h): set in this DLL by the launcher, or by launcher_boot.c for a reset boot */
  if (const char* lang = std::getenv("PSO_LANGUAGE"); lang && lang[0]) i18n::set_language(lang);
  if (!g_doc && ctx && !dir.empty()) {
    load_fonts(dir);
    i18n::load_fonts(dir);
    g_doc = ctx->LoadDocument(dir + "/overlay.rml");
    if (g_doc) {
      const char* ini = std::getenv("PSO_INI_PATH");
      if (!g_opt_open || !ini || !ini[0])           /* no ini (developer runs): no Options */
        if (auto* e = g_doc->GetElementById("ov-options")) e->SetClass("hidden", true);
      if (!g_controls_open || !ini || !ini[0])
        if (auto* e = g_doc->GetElementById("ov-controls")) e->SetClass("hidden", true);
      for (const char* id : {"ov-resume", "ov-options", "ov-controls", "ov-quit", "ov-snapshot",
                             "ov-notice-cancel", "ov-notice-ok", "ov-voice", "ov-voice-back"})
        if (auto* e = g_doc->GetElementById(id)) e->AddEventListener("click", &g_click);
      if (auto* e = g_doc->GetElementById("ov-voice-panel")) e->AddEventListener("click", &g_voice_click);
    }
  }
  if (!g_doc) std::fprintf(stdout, "  [overlay] launcher/overlay.rml not found: Esc again closes\n");
  if (g_doc) { snapshot_preview(); i18n::translate_tree(g_doc); g_doc->Show(); }
  g_doc_shown = g_doc != nullptr;
  g_open = true;
  g_events.clear();
  g_held = 0;
  g_voice = false;
  set_items(false);
  g_options = false;
  g_debug = false;
  std::fprintf(stdout, "  [overlay] opened (game keeps running, input goes to the menu)%s\n",
               "");
  std::fflush(stdout);
}

void close_overlay() {
  if (g_notice) {   /* closed without an answer (Esc, B, Quit): Cancel; the testing notice only informs */
    if (g_notice == 3) g_dialogAnswer = dialog_cancel_answer();
    else g_noticeAnswer = g_notice == 2 ? 1 : 0;
    g_notice = 0;
  }
  if (g_doc) g_doc->Hide();
  g_doc_shown = false;
  g_open = false;
  g_debug = false;
  g_releasing = true;
  std::fprintf(stdout, "  [overlay] closed\n");
  std::fflush(stdout);
}
}  // namespace

/* the Servers page (top-left button of the in-game menu); its frame function is the Options one */

extern "C" void pso_overlay_set_options(int (*open)(const char*), int (*frame)(int), int (*controls)(const char*)) {
  g_opt_open = open;
  g_opt_frame = frame;
  g_controls_open = controls;
}

/* 1 while the game must get neutral input: the overlay is open, or its keys / buttons are still held after it closed */
/* Mouse cursor (2026-10-29): hidden over the game's picture while no menu is open (the title bar keeps the system
 * cursor); a left click on the picture captures it (relative mouse mode: confined and still), and the overlay menu
 * or the debug window releases it and shows it again. Called once per frame after pso_overlay_frame_begin, after
 * the ImGui backend's own cursor update, so the state is asserted every frame. */
extern "C" void pso_overlay_cursor_update(SDL_Window* w, int clicked) {
  if (!w) return;
  static bool captured;
  if (g_open || g_releasing || g_debug_open) {
    if (captured) { SDL_SetWindowRelativeMouseMode(w, false); captured = false; }
    SDL_ShowCursor();
    return;
  }
  if (clicked && !captured && (SDL_GetWindowFlags(w) & SDL_WINDOW_INPUT_FOCUS)) {
    SDL_SetWindowRelativeMouseMode(w, true);
    captured = true;
  }
  SDL_HideCursor();
}

extern "C" int pso_overlay_paused(void) { return g_debug_open && g_paused; }   /* closing the window resumes */

/* Moving around any host menu must not navigate the underlying game. */
extern "C" int pso_overlay_mouse_navigation_blocked(void) {
  return g_open || g_releasing || g_debug_open;
}

extern "C" int pso_overlay_captures_input(void) {
  if (g_releasing && !key_held(SDL_SCANCODE_ESCAPE) && !key_held(SDL_SCANCODE_RETURN) &&
      !key_held(SDL_SCANCODE_KP_ENTER) && !key_held(static_cast<SDL_Scancode>(pso_launcher_menu_scancode())) &&
      g_held == 0)
    g_releasing = false;
  return g_open || g_releasing || (g_debug_open && (g_inspect || g_blockGame));   /* Inspect clicks must not reach the game */
}

/* Returns 0 when the game should end (Quit Game). */
#ifdef PSO_DEBUG_BUILD
/* Load State (debug window, Misc tab): a file dialog picks a save state (play_MMDD_HHMMSS.qN, written with F5 by
 * save-state builds), then this exe restarts like Reset, resuming from it: PSO_RESUME=<state> and, as memory card,
 * a fresh copy of the state's <state>.card folder in saves\loaded_state_card (the state folder itself is never
 * written). The state must come from the same build of the game. */
std::mutex g_loadStateLock;
std::string g_loadStatePick;          /* set by the dialog callback (any thread), taken by the debug window */
std::string g_loadStateStatus;
bool g_loadStateQuit;                 /* the restarted game is running: this one ends at the next frame */
void SDLCALL load_state_picked(void*, const char* const* files, int) {
  std::lock_guard lk(g_loadStateLock);
  if (files && files[0]) g_loadStatePick = files[0];
}
void load_state_open_dialog() {
  static std::string dir;
  if (const char* s = std::getenv("PSO_SNAPSHOT"); s && *s) {
    dir = s;
    if (const size_t cut = dir.find_last_of("\/"); cut != std::string::npos) dir.resize(cut + 1);
  }
  SDL_ShowOpenFileDialog(load_state_picked, nullptr, nullptr, nullptr, 0, dir.empty() ? nullptr : dir.c_str(), false);
}
bool load_state(const std::string& pick) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::path state = fs::u8path(pick);
  if (state.extension() == ".card" || !fs::is_regular_file(state, ec)) { g_loadStateStatus = "Not a save state file."; return false; }
  const fs::path card = fs::u8path(pick + ".card");
  if (!fs::is_directory(card, ec)) { g_loadStateStatus = "Its memory card folder (" + card.filename().string() + ") is missing."; return false; }
  const fs::path dst = exe_folder() / "saves" / "loaded_state_card";
  fs::create_directories(dst, ec);
  for (const auto& e : fs::directory_iterator(dst, ec))    /* only the files of this one folder */
    if (e.is_regular_file()) fs::remove(e.path(), ec);
  ec.clear();
  for (const auto& e : fs::directory_iterator(card, ec))
    if (e.is_regular_file()) fs::copy_file(e.path(), dst / e.path().filename(), fs::copy_options::overwrite_existing, ec);
  if (ec) { g_loadStateStatus = "Copying the memory card failed: " + ec.message(); return false; }
#ifdef _WIN32
  std::wstring env;   /* the boot environment without an earlier Load State's PSO_RESUME / PSO_RESET_BOOT (the
                         first of two equal names wins, so a second Load State reloaded the first state) */
  for (size_t at = 0; at < g_bootEnv.size() && g_bootEnv[at];) {
    const std::wstring var = g_bootEnv.c_str() + at;
    at += var.size() + 1;
    if (_wcsnicmp(var.c_str(), L"PSO_RESUME=", 11) == 0 || _wcsnicmp(var.c_str(), L"PSO_RESET_BOOT=", 15) == 0) continue;
    env += var; env += L'\0';
  }
  env += L"PSO_RESET_BOOT=1"; env += L'\0';
  env += L"PSO_RESUME=" + state.wstring(); env += L'\0';
  env += L'\0';
  std::wstring cmd = GetCommandLineW();
  cmd += L" --card-dir \"" + dst.wstring() + L"\"";      /* the last --card-dir wins (main.c) */
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT, env.data(), nullptr, &si, &pi)) {
    g_loadStateStatus = "Restarting the game failed (" + std::to_string(GetLastError()) + ").";
    return false;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
#else
  std::vector<std::string> env;   /* the boot environment without an earlier Load State's PSO_RESUME / PSO_RESET_BOOT */
  for (const auto& var : g_bootEnv)
    if (!env_named(var, "PSO_RESUME=") && !env_named(var, "PSO_RESET_BOOT=")) env.push_back(var);
  env.push_back("PSO_RESET_BOOT=1");
  env.push_back("PSO_RESUME=" + state.string());
  if (const int err = spawn_self(self_args({"--card-dir", dst.string()}), env)) {   /* the last --card-dir wins (main.c) */
    g_loadStateStatus = "Restarting the game failed (" + std::to_string(err) + ").";
    return false;
  }
#endif
  std::fprintf(stdout, "  [overlay] Load State: restarted from %s\n", pick.c_str());
  std::fflush(stdout);
  return true;
}
#endif  // PSO_DEBUG_BUILD

/* Quit Game saves first (user 2026-11-18). With an exe that supports it (pso_overlay_quit_save_supported), Quit Game
 * asks the game (host.c quit_save_poll reads pso_overlay_quit_poll at its next pad read) and shows its answer
 * (pso_overlay_quit_answer, the HOSTGFX_QUIT_* values of host_gfx.h): quit now (nothing to save), saving (the game's
 * own quit runs; a dialog without buttons until the exe says it has saved, then Caelum ends), or why the game cannot
 * save now, with Quit Without Saving / Cancel. Older exes: Quit Game ends at once, as before. */
namespace {
void dialog_show(const char* title, const char* text, const char* ok, const char* cancel);
int dialog_result();
std::atomic<bool> g_quitSaveOk{false};
std::atomic<int> g_quitRequest{0}, g_quitAnswer{-1};
std::chrono::steady_clock::time_point g_quitSince;
enum { QUIT_NOW = 0, QUIT_SAVING = 1, QUIT_SAVED = 2, QUIT_NO_BATTLE = 10, QUIT_NO_MENU = 11, QUIT_NO_BUSY = 12 };
void quit_dialog(const char* text, bool ask, const char* cancel = "Cancel") {
  const std::string title = i18n::tr("Quit Game"), body = i18n::tr(text);
  const std::string ok = ask ? i18n::tr("Quit Without Saving") : std::string(), no = ask ? i18n::tr(cancel) : std::string();
  dialog_show(title.c_str(), body.c_str(), ok.c_str(), no.c_str());
}
void quit_cannot_save(int why) {
  g_quitPhase = 3;
  quit_dialog(why == QUIT_NO_BATTLE ?
      "The game can't save during a battle. If you quit now, everything since your last save is lost. To keep your "
      "progress, finish the battle first, then choose Quit Game again." :
    why == QUIT_NO_MENU ?
      "The game can't save while one of its own menus or messages is open. If you quit now, everything since your last "
      "save is lost. To keep your progress, close the game's menus first, then choose Quit Game again." :
    why == QUIT_NO_BUSY ?
      "The game is busy (loading or changing places) and can't save right now. If you quit now, everything since your "
      "last save is lost. To keep your progress, wait a moment, then choose Quit Game again." :
      "The game can't save at this point. If you quit now, everything since your last save is lost. The game saves "
      "when you quit while walking around the city or a lobby.", true);
  std::fprintf(stdout, "  [overlay] Quit Game: the game cannot save now (%d), asking\n", why);
  std::fflush(stdout);
}
/* returns 0 when Caelum should end now */
int quit_service() {
  if (!g_quitPhase) return 1;
  const int answer = g_quitAnswer.exchange(-1);
  const auto waited = std::chrono::steady_clock::now() - g_quitSince;
  if (answer == QUIT_NOW || answer == QUIT_SAVED) {
    std::fprintf(stdout, "  [overlay] Quit Game: %s\n", answer == QUIT_SAVED ? "saved, quitting" : "nothing to save, quitting");
    std::fflush(stdout);
    g_quitPhase = 0;
    return 0;
  }
  if (g_quitPhase == 1) {
    if (answer == QUIT_SAVING) {
      g_quitPhase = 2;
      g_quitSince = std::chrono::steady_clock::now();
      quit_dialog("Saving your game... Please wait. Caelum closes by itself when saving is done.", false);
      std::fprintf(stdout, "  [overlay] Quit Game: the game is saving\n");
      std::fflush(stdout);
    } else if (answer >= 10) {
      quit_cannot_save(answer);
    } else if (waited > std::chrono::seconds(3)) {   /* the game does not read its pads now (a long load, a movie) */
      g_quitRequest = 0;
      quit_cannot_save(QUIT_NO_BUSY);
    }
    return 1;
  }
  if (g_quitPhase == 2 && waited > std::chrono::seconds(30)) {
    g_quitPhase = 4;   /* a memory card message of the game may wait for an answer the menu keeps from it */
    quit_dialog("Saving is taking longer than usual. The game may be showing a memory card message that needs your "
                "answer: choose Return to Game to answer it. Caelum still closes by itself when saving is done.",
                true, "Return to Game");
    return 1;
  }
  if (g_quitPhase == 3 || g_quitPhase == 4) {
    const int r = dialog_result();
    if (r == 1) {
      std::fprintf(stdout, "  [overlay] Quit Game: quit without saving\n");
      std::fflush(stdout);
      g_quitPhase = 0;
      return 0;
    }
    if (r == 0) g_quitPhase = g_quitPhase == 4 ? 5 : 0;   /* 5: back to the game, still waiting for the save */
  }
  return 1;
}
}  // namespace
extern "C" void pso_overlay_quit_save_supported(int on) { g_quitSaveOk = on != 0; }
extern "C" int pso_overlay_quit_poll(void) { return g_quitRequest.exchange(0); }
extern "C" void pso_overlay_quit_answer(int answer) { g_quitAnswer = answer; }

extern "C" int pso_overlay_frame_begin(void) {
  pso_snapshot_feedback_tick(pso_launcher_snapshot_gain());
  static unsigned long long snapshotRevision=0;
  if(g_doc && snapshotRevision!=pso_snapshot_last_revision()) {
    snapshotRevision=pso_snapshot_last_revision();snapshot_preview();
    if(g_open && !g_options && !g_confirm) {
      const std::string focused=g_focus<int(g_items.size())?g_items[g_focus]:"";
      set_items(false);
      const auto found=std::find(g_items.begin(),g_items.end(),focused);
      if(found!=g_items.end())g_focus=int(found-g_items.begin());
    }
  }
#ifdef PSO_DEBUG_BUILD
  if (g_loadStateQuit) return 0;
#endif
  if (!quit_service()) return 0;
  {static bool tested=false;if(!tested){tested=true;override_history_selftest();}}
  {   /* PSO_FP_UI_TEST=N: "Record fingerprints" turns on at overlay frame N (a test aid; the checkbox's own path) */
    static int n = 0, at = -2;
    if (at == -2) { const char* e = getenv("PSO_FP_UI_TEST"); at = e ? atoi(e) : -1; }
    if (at >= 0 && ++n == at) fingerprint_set(true);
  }
  {   /* PSO_QUIT_TEST=N (test aid, debug builds): the menu opens and Quit Game is chosen at overlay frame N */
    static int n = 0, at = -2;
    if (at == -2) { const char* e = getenv("PSO_QUIT_TEST"); at = e && debug_enabled() ? atoi(e) : -1; }
    if (at >= 0 && ++n == at) { if (!g_open) open_overlay(); g_click.last = "ov-quit"; }
  }
  if (cur_scene() != g_ruleScene || cur_side() != g_ruleSide || cur_sub() != g_ruleSub || cur_session_mode() != g_ruleMode) push_rules();
  if (g_doc && g_open) {
    if (g_voice_hint.time_since_epoch().count() && std::chrono::steady_clock::now() > g_voice_hint) {
      g_voice_hint = {};
      if (auto* e = g_doc->GetElementById("ov-voice-hint")) e->SetClass("hidden", true);
    }
    if (auto* e = g_doc->GetElementById("ov-voice")) e->SetClass("off", !pso_voice_server_supported());
  }
  if (g_notice == 3 && g_doc) {   /* a shown dialog: new text (download progress), or its owner took it away */
    if (g_dialogCloseRequest.exchange(false)) {
      g_notice = 0; set_items(false); close_overlay();
    } else if (g_dialogSerial != g_dialogDrawn) {
      set_items(false); i18n::translate_tree(g_doc);
      for (size_t i = 0; i < g_items.size(); i++)
        if (auto* e = g_doc->GetElementById(g_items[i])) e->SetClass("focus", (int)i == g_focus);
    }
  }
  if (const int kind = g_noticeRequest.exchange(0)) {   /* the game asks before going online (pso_overlay_notice) */
    /* (the game only asks from its own input, which it does not get while the menu or an Options page is open) */
    if (!g_open) open_overlay();
    if (!g_doc) {   /* no menu document: the online notices go on as before (OK); a dialog is answered Cancel */
      if (kind == 3) g_dialogAnswer = dialog_cancel_answer(); else g_noticeAnswer = 1;
      close_overlay(); return 1;
    }
    g_notice = kind;
    set_items(false);
    i18n::translate_tree(g_doc);
    std::fprintf(stdout, "  [overlay] online notice %d shown\n", kind);
    std::fflush(stdout);
  }
  if (!g_open) {
    if (!g_open_request) return 1;
    g_open_request = 0;
    open_overlay();
    return 1;
  }
  g_open_request = 0;                      /* Guide while open arrives as EV_GUIDE */
  if (g_options) {                         /* a shared launcher page owns input */
    int back = 0;
    for (int e : g_events) {
      if(e == EV_GUIDE)back=2;
      else if(e == EV_BACK && !back)back=1;
    }
    g_events.clear();
    g_click.last.clear();
    if (!g_opt_frame(back)) {
      g_options = false;
      if (g_doc) g_doc->Show();
      set_items(false);
      const auto found = std::find(g_items.begin(), g_items.end(), g_page_focus);
      g_focus = found != g_items.end() ? int(found - g_items.begin()) : 0;
    }
    return 1;
  }
  std::string act;
  bool back = false;
  for (int e : g_events) {
    if (e == EV_BACK || e == EV_PAD_BACK || e == EV_GUIDE) back = true;
    else if (e == EV_UP && !g_items.empty()) g_focus = (g_focus + (int)g_items.size() - 1) % (int)g_items.size();
    else if (e == EV_DOWN && !g_items.empty()) g_focus = (g_focus + 1) % (int)g_items.size();
    else if (e == EV_OK && !g_items.empty() && !g_debug) act = g_items[g_focus];
  }
  g_events.clear();
  if (!g_click.last.empty()) { act = g_click.last; g_click.last.clear(); }
  if (g_notice && debug_enabled()) {   /* PSO_NOTICE_TEST=ok|cancel (test aid, debug builds): answer after 60 frames */
    static int shown;
    const char* test = std::getenv("PSO_NOTICE_TEST");
    if (test && test[0] && ++shown >= 60) { shown = 0; act = std::strcmp(test, "ok") ? "ov-notice-cancel" : "ov-notice-ok"; }
  }
  if (g_quitPhase == 2 && g_notice == 3) { back = false; act.clear(); }   /* saving: no way out but the slow-save question */
  if (g_notice && (back || act == "ov-notice-ok" || act == "ov-notice-cancel")) {
    const int answer = act == "ov-notice-ok" || g_notice == 2 || (g_notice == 3 && act != "ov-notice-cancel" && dialog_cancel_answer()) ? 1 : 0;
    std::fprintf(stdout, "  [overlay] %s %d: %s\n", g_notice == 3 ? "dialog" : "online notice", g_notice, answer ? "OK" : "Cancel");
    std::fflush(stdout);
    if (g_notice == 3) g_dialogAnswer = answer; else g_noticeAnswer = answer;
    g_notice = 0;
    set_items(false);
    close_overlay();
    return 1;
  }
  if (g_notice) act.clear();   /* only the notice's own buttons while it is shown */
  if (back && g_voice) act = "ov-voice-back";
  else if (back) {
    if (g_confirm) set_items(false);
    else { close_overlay(); return 1; }
    return 1;
  }
  if (act == "ov-voice" || act == "ov-voice-back" || act.rfind("vc-", 0) == 0 || g_voice) {
    /* the Voice Chat panel (below Return to Game): settings and the people in the room */
    const std::string focused = !act.empty() ? act : g_focus < int(g_items.size()) ? g_items[g_focus] : "";
    if (act == "ov-voice" && !pso_voice_server_supported()) {
      if (g_doc) if (auto* e = g_doc->GetElementById("ov-voice-hint")) e->SetClass("hidden", false);
      g_voice_hint = std::chrono::steady_clock::now() + std::chrono::seconds(4);
      set_items(false);
      const auto found = std::find(g_items.begin(), g_items.end(), std::string("ov-voice"));
      if (found != g_items.end()) g_focus = int(found - g_items.begin());
      if (g_doc) {
        i18n::translate_tree(g_doc);
        for (size_t i = 0; i < g_items.size(); i++)
          if (auto* e = g_doc->GetElementById(g_items[i])) e->SetClass("focus", (int)i == g_focus);
      }
      return 1;
    }
    if (act == "ov-voice") { g_voice = true; g_voice_rml.clear(); }
    else if (act == "ov-voice-back") { g_voice = false; voice_panel::closed(); }
    else if (!act.empty()) { voice_panel::click(act); g_voice_rml.clear(); }
    static unsigned tick;
    if (g_voice && (g_voice_rml.empty() || ++tick % 6 == 0)) {   /* speaking lights and the level meter move */
      std::string rml = voice_panel::rml();
      if (rml != g_voice_rml) {
        g_voice_rml = rml;
        if (auto* panel = g_doc ? g_doc->GetElementById("ov-voice-panel") : nullptr) panel->SetInnerRML(rml);
        set_items(false);
        const auto found = std::find(g_items.begin(), g_items.end(), act == "ov-voice-back" ? std::string("ov-voice") : focused);
        g_focus = found != g_items.end() ? int(found - g_items.begin()) : 0;
      }
    } else if (!g_voice && !act.empty()) {
      set_items(false);
      const auto found = std::find(g_items.begin(), g_items.end(), std::string("ov-voice"));
      if (found != g_items.end()) g_focus = int(found - g_items.begin());
    }
    if (g_doc) {
      i18n::translate_tree(g_doc);
      for (size_t i = 0; i < g_items.size(); i++)
        if (auto* e = g_doc->GetElementById(g_items[i])) e->SetClass("focus", (int)i == g_focus);
    }
    if (g_voice || !act.empty()) return 1;
  }
  if (act == "ov-resume") { close_overlay(); return 1; }
  if (act == "ov-quit" && g_quitSaveOk && !g_quitPhase) {   /* ask the game first (quit_service) */
    g_quitAnswer = -1;
    g_quitPhase = 1;
    g_quitSince = std::chrono::steady_clock::now();
    g_quitRequest = 1;
    std::fprintf(stdout, "  [overlay] Quit Game: asking the game to save\n");
    std::fflush(stdout);
    return 1;
  }
  if (act == "ov-quit" && g_quitPhase == 5) { g_quitPhase = 2; g_quitSince = std::chrono::steady_clock::now();
    quit_dialog("Saving your game... Please wait. Caelum closes by itself when saving is done.", false); return 1; }
  if (act == "ov-quit" && !g_quitPhase) { close_overlay(); return 0; }
  if (act == "ov-quit") return 1;
  if (act == "ov-snapshot") { pso_snapshot_open_last(); return 1; }
  /* the launcher's own pages inside the game (Reset was removed from this menu on 2026-11-16) */
  int (*page)(const char*) = act == "ov-options" ? g_opt_open : act == "ov-controls" ? g_controls_open
 : nullptr;   /* Servers: Options > Misc */
  if (page) {
    const std::string dir = find_ui_dir();
    if (page(dir.c_str())) {
      g_options = true;
      g_page_focus = act;
      if (g_doc) g_doc->Hide();
      return 1;
    }
  }
  if (g_doc) {
    i18n::translate_tree(g_doc);
    for (size_t i = 0; i < g_items.size(); i++)
      if (auto* e = g_doc->GetElementById(g_items[i])) e->SetClass("focus", (int)i == g_focus);

  }
  return 1;
}

/* the dialog of other DLL code (kind 3, pso_mods.hpp DialogHooks), registered at load */
namespace {
void dialog_show(const char* title, const char* text, const char* ok, const char* cancel) {
  { std::lock_guard g(g_dialogLock); g_dialogTitle = title ? title : ""; g_dialogText = text ? text : "";
    g_dialogOk = ok ? ok : ""; g_dialogCancel = cancel ? cancel : ""; }
  g_dialogAnswer = -1; g_dialogCloseRequest = false; ++g_dialogSerial;
  g_noticeRequest = 3;
}
void dialog_text(const char* text) { { std::lock_guard g(g_dialogLock); g_dialogText = text ? text : ""; } ++g_dialogSerial; }
int dialog_result() { const int a = g_dialogAnswer.load(); if (a >= 0) g_dialogAnswer = -1; return a; }
void dialog_close() { g_dialogCloseRequest = true; }
struct DialogRegistration {
  DialogRegistration() {
    caelum::mods::dialog_hooks = {dialog_show, dialog_text, dialog_result, dialog_close};
    if (!caelum::mods::translate_hook) caelum::mods::translate_hook = [](const std::string& english) { return i18n::tr(english); };
  }
} dialog_registration;
}

/* the online notice (see g_notice): queued here, shown by the next pso_overlay_frame_begin; the exe reads the answer
 * once (pso_gfx_notice_result) */
extern "C" int pso_overlay_notice(int kind) {
  if (kind != 1 && kind != 2) return 0;
  g_noticeAnswer = -1;
  g_noticeRequest = kind;
  return 1;
}
extern "C" int pso_overlay_notice_result(void) {
  const int answer = g_noticeAnswer.load();
  if (answer >= 0) g_noticeAnswer = -1;
  return answer;
}

/* Inspect plumbing for pso_gfx.c / host_gfx.c */
extern "C" int pso_overlay_inspect_active(void) { return g_debug_open && (g_inspect || g_showInterp); }
extern "C" void pso_overlay_set_symbolizer(const char* (*fn)(unsigned)) { g_sym = fn; }
extern "C" void pso_overlay_inspect_tags(const unsigned* tags, unsigned count) {
  if (tags && count) g_tags.assign(tags, tags + (size_t)count * kTagWords); else g_tags.clear();
}
extern "C" void pso_overlay_inspect_palettes(const void* bytes, unsigned size) {
  const auto* b = static_cast<const unsigned char*>(bytes);
  if (b && size) g_pal.assign(b, b + size); else g_pal.clear();
}
extern "C" void pso_overlay_inspect_draws(const void* draws, unsigned count, unsigned recordSize, unsigned base) {
  g_draws.clear();
  if (!draws || recordSize != sizeof(InspectDraw)) return;
  const auto* d = static_cast<const InspectDraw*>(draws);
  for (unsigned i = 0; i < count; i++)
    if (d[i].fifoOffset >= base) {          /* this frame's game bytes (not the movie quad written before them) */
      g_draws.push_back(d[i]);
      g_draws.back().fifoOffset -= base;
    }
#ifdef PSO_DEBUG_BUILD
  if (std::getenv("PSO_SHOW_INTERP_TEST")) {   /* test aid: one status summary per 60 frames */
    static unsigned n;
    if (n++ % 60 == 0) {
      std::map<std::string, unsigned> by;
      for (const auto& e : g_draws) by[std::to_string(e.interp) + (e.ortho ? " 2D " : " 3D ") + (e.interpWhy ? e.interpWhy : "-")]++;
      for (const auto& [k, c] : by) std::fprintf(stdout, "  [interp-status] %5u %s%c", c, k.c_str(), 10);
      std::fflush(stdout);
    }
  }
#endif
}

extern "C" void pso_overlay_frame_draw(void) {
#ifdef PSO_DEBUG_BUILD
  {   /* test aid: PSO_SHOW_INTERP_TEST=1 opens the debug window with Show interpolated on */
    static bool once;
    if (!once && std::getenv("PSO_SHOW_INTERP_TEST")) { g_debug_open = g_showInterp = true; g_showInterp3d = std::getenv("PSO_SHOW_INTERP_TEST")[0] == '2'; }
    once = true;
  }
#endif
  if (g_debug_toggle) { g_debug_toggle = 0; g_debug_open = !g_debug_open; }
  {   /* PSO_DEBUG_RENDER_TAB=1: open the debug window on its Render tab (a test aid) */
    static bool checked = false;
    if (!checked) { checked = true; if (getenv("PSO_DEBUG_RENDER_TAB") || getenv("PSO_DEBUG_TAB")) g_debug_open = true; }
  }
#ifdef PSO_DEBUG_BUILD
  light_debug_service();
  if (!g_debug_open) return;
  bool keep = true;
  debug_window(&keep, g_frame++);
  if (!keep) g_debug_open = false;
#endif
}

extern "C" int pso_overlay_record_poll(void) { return g_recordRequest.exchange(0); }
extern "C" void pso_overlay_record_status(int state,const char* text) {
    g_recordState=state; g_recordStatus=text ? text : "";
}

extern "C" void pso_overlay_record_name(char* out,unsigned cap) {
    if(cap) std::snprintf(out,cap,"%s",g_requestedRecordName);
}

extern "C" PSO_GFX_API int pso_mod_relaunch(int online) { return relaunch(online ? 1 : 0) ? 1 : 0; }
