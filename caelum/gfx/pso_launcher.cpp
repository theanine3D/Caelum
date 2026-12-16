/* pso_launcher.cpp - the launcher window and disc access of pso_gfx.dll.
 *
 * pso_gfx.dll is the MSVC-built half of the port (Aurora: window, GPU, input, RmlUi, libnod). This file adds
 *   - disc access through libnod (every image format Aurora's DVD layer reads: ISO / GCM, WBFS, RVZ / WIA, CISO,
 *     GCZ, NFS, TGC): pso_disc_probe (header check) and pso_disc_open / read / size / close (the host's file layer
 *     reads the game's assets through these);
 *   - the launcher: a RmlUi document (launcher/launcher.rml next to the exe) with Start Game, Options,
 *     Controller Setup and Servers with saved favorites;
 *   - the controller setup page: keyboard keys and gamepad buttons per GameCube input, stored in caelum.ini
 *     ([input] key.<NAME> = SDL scancode, pad.<NAME> = SDL gamepad button) and applied by
 *     pso_launcher_apply_input over the defaults of pso_gfx.c.
 */
#define PSO_GFX_BUILD
extern "C" {
#include "pso_gfx.h"
}

#include <aurora/aurora.h>
#include <aurora/event.h>
#include <aurora/rmlui.hpp>
#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>
#include <dolphin/pad.h>
#include <dolphin/vi.h>
#include <aurora/gfx.h>
#include <nod.h>
#include <SDL3/SDL.h>
#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

static void (*g_live_option)(const char*, const char*);
extern "C" void pso_launcher_set_live_options(void (*changed)(const char*, const char*)) { g_live_option = changed; }
extern "C" void aurora_pso_set_widescreen(int on);
#include <string>
#include <vector>

#include "../runtime/pso_config.h"
#include "voice/voice_engine.h"
#include "voice_panel.h"
#include "../runtime/pso_lang.h"
#include "pso_i18n.h"
#include "pso_snapshot_feedback.h"
#include "launcher_background.hpp"
#include "launcher_panel.hpp"
#include "pso_mods.hpp"
#include "builder_runner.hpp"

namespace { int launcher_cfg_save(); void options_snapshot(); bool options_commit(); }

extern "C" {
int pso_gfx_open_window(const char* title);
SDL_Window* pso_gfx_window(void);
void pso_gfx_fit_and_center(void);
}

/* ---------------------------------------------------------------------------------------------------------
 * disc access
 * ------------------------------------------------------------------------------------------------------- */
static void set_err(char* err, int cap, const char* msg) {
  if (err && cap > 0) snprintf(err, (size_t)cap, "%s", msg);
}

extern "C" int pso_disc_probe(const char* path, char* id, int idcap, char* title, int titlecap, char* err,
                              int errcap) {
  NodHandle* h = nullptr;
  NodDiscHeader hdr;
  if (id && idcap > 0) id[0] = 0;
  if (title && titlecap > 0) title[0] = 0;
  if (!path || !path[0]) {
    set_err(err, errcap, "no file");
    return 0;
  }
  if (nod_disc_open(path, nullptr, &h) != NOD_RESULT_OK || !h) {
    const char* m = nod_error_message();
    set_err(err, errcap, m ? m : "not a disc image libnod can read");
    return 0;
  }
  std::memset(&hdr, 0, sizeof hdr);
  if (nod_disc_header(h, &hdr) != NOD_RESULT_OK) {
    nod_free(h);
    set_err(err, errcap, "cannot read the disc header");
    return 0;
  }
  nod_free(h);
  if (id && idcap >= 7) {
    std::memcpy(id, hdr.game_id, 6);
    id[6] = 0;
  }
  if (title && titlecap > 0) {
    char t[65];
    std::memcpy(t, hdr.game_title, 64);
    t[64] = 0;
    snprintf(title, (size_t)titlecap, "%s", t);
  }
  return 1;
}

extern "C" void* pso_disc_open(const char* path) {
  NodHandle* h = nullptr;
  if (!path || nod_disc_open(path, nullptr, &h) != NOD_RESULT_OK) return nullptr;
  return h;
}

extern "C" int pso_disc_read(void* disc, unsigned long long offset, void* buf, unsigned len) {
  NodHandle* h = static_cast<NodHandle*>(disc);
  uint8_t* p = static_cast<uint8_t*>(buf);
  if (!h) return 0;
  if (nod_seek(h, static_cast<int64_t>(offset), 0) < 0) return 0;
  while (len) {
    const int64_t n = nod_read(h, p, len);
    if (n <= 0) return 0;
    p += n;
    len -= static_cast<unsigned>(n);
  }
  return 1;
}

extern "C" unsigned long long pso_disc_size(void* disc) {
  return disc ? nod_disc_size(static_cast<NodHandle*>(disc)) : 0;
}

extern "C" void pso_disc_close(void* disc) {
  if (disc) nod_free(static_cast<NodHandle*>(disc));
}

extern "C" void pso_message_box(const char* title, const char* text) {
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title ? title : "PSO Episode III", text ? text : "", nullptr);
}

/* ---------------------------------------------------------------------------------------------------------
 * input bindings
 * ------------------------------------------------------------------------------------------------------- */
namespace {

struct Input {
  const char* name;        /* ini key suffix and label */
  const char* label;
  unsigned pad;            /* PAD_BUTTON_* (buttons) */
  int axis;                /* PAD_AXIS_* (stick directions), -1 for buttons */
};

const Input kInputs[] = {
    {"A", "A button", PAD_BUTTON_A, -1},          {"B", "B button", PAD_BUTTON_B, -1},
    {"X", "X button", PAD_BUTTON_X, -1},          {"Y", "Y button", PAD_BUTTON_Y, -1},
    {"START", "Start / Pause", PAD_BUTTON_START, -1}, {"Z", "Z trigger", PAD_TRIGGER_Z, -1},
    {"L", "L trigger", PAD_TRIGGER_L, -1},        {"R", "R trigger", PAD_TRIGGER_R, -1},
    {"UP", "D-pad up", PAD_BUTTON_UP, -1},        {"DOWN", "D-pad down", PAD_BUTTON_DOWN, -1},
    {"LEFT", "D-pad left", PAD_BUTTON_LEFT, -1},  {"RIGHT", "D-pad right", PAD_BUTTON_RIGHT, -1},
    {"LS_UP", "Control stick up", 0, PAD_AXIS_LEFT_Y_POS},
    {"LS_DOWN", "Control stick down", 0, PAD_AXIS_LEFT_Y_NEG},
    {"LS_LEFT", "Control stick left", 0, PAD_AXIS_LEFT_X_NEG},
    {"LS_RIGHT", "Control stick right", 0, PAD_AXIS_LEFT_X_POS},
    {"CS_UP", "C-stick up", 0, PAD_AXIS_RIGHT_Y_POS},
    {"CS_DOWN", "C-stick down", 0, PAD_AXIS_RIGHT_Y_NEG},
    {"CS_LEFT", "C-stick left", 0, PAD_AXIS_RIGHT_X_NEG},
    {"CS_RIGHT", "C-stick right", 0, PAD_AXIS_RIGHT_X_POS},
    {"TYPING", "Toggle typing", 0, -1},      /* keyboard only: starts typing mode (see pso_gfx_set_typing) */
    {"SNAPSHOT", "Snapshot", 0, -1},   /* key or gamepad button: a PNG without the interface (pso_gfx.c) */
    {"VOICE", "Voice Chat", 0, -1},    /* key or gamepad button: talk (push to talk) or turn the microphone on/off
                                          (open mic); read by pso_gfx.c for the voice engine (gfx/voice) */
    {"FPV", "1st Person View", 0, -1}, /* key (default Tab) or gamepad button (default the right stick pressed in):
                                          switches the first-person view on / off (pso_gfx.c fpv_poll, host.c fpv_*) */
    {"MENU", "In-game Menu", 0, -1},    /* key (default Esc) or gamepad button (default Guide): opens / closes the in-game
                                          overlay menu (pso_overlay.cpp watch). Remappable since 2026-12-15: under the
                                          Steam overlay the Guide button opens Steam's overlay instead */
};
constexpr int kTypingInput = 20;             /* index of the entry above; the PC-only inputs start here */
constexpr int kSnapshotInput = 21;           /* not a GameCube button: the renderer reads its key / button itself */
constexpr int kVoiceInput = 22;              /* likewise (voice chat, player 1 only) */
constexpr int kFpvInput = 23;                /* likewise (first-person view, player 1 only) */
constexpr int kMenuInput = 24;               /* likewise (the in-game overlay menu; every gamepad, player 1's setting) */
constexpr int kInputCount = static_cast<int>(sizeof kInputs / sizeof kInputs[0]);

std::string input_prefix(int player) { return player ? "input2." : "input."; }
std::string key_name(int input, int player=0) {
  return input_prefix(player) + "key." + kInputs[input].name;
}
std::string pad_name(int input, int player=0) {
  return input_prefix(player) + "pad." + kInputs[input].name;
}
std::string axis_name(int input,int player) { return input_prefix(player)+"axis."+kInputs[input].name; }
std::string sign_name(int input,int player) { return input_prefix(player)+"sign."+kInputs[input].name; }
int physical_axis(int i) {
  if(kInputs[i].axis>=0) return kInputs[i].axis;
  if(kInputs[i].pad==PAD_TRIGGER_L) return PAD_AXIS_TRIGGER_L;
  if(kInputs[i].pad==PAD_TRIGGER_R) return PAD_AXIS_TRIGGER_R;
  return -1;
}

}  // namespace

/* Keys the player cannot assign: Ctrl and Shift are the emote shortcuts of the original game (Ctrl + key, Ctrl + Shift +
 * key) and are read by the game itself, see port/ui/pc_typing.c. */
static bool is_reserved_key(int sc) {
  return sc == SDL_SCANCODE_LCTRL || sc == SDL_SCANCODE_RCTRL || sc == SDL_SCANCODE_LSHIFT ||
         sc == SDL_SCANCODE_RSHIFT;
}

/* The key that starts typing mode (default Space); the renderer reads it for the host. */
/* The Snapshot input (default F12) and its optional gamepad button (an SDL gamepad button, -1 none). */
extern "C" int pso_launcher_snapshot_scancode(void) {
  const int sc = pso_cfg_get_int("input.key.SNAPSHOT", -1);
  return sc >= 0 && !is_reserved_key(sc) ? sc : SDL_SCANCODE_F12;
}
extern "C" int pso_launcher_snapshot_button(void) { return pso_cfg_get_int("input.pad.SNAPSHOT", -1); }
/* The Voice Chat input (default V; optional gamepad button), and the [voice] settings for gfx/voice/voice_engine.cpp. */
extern "C" int pso_launcher_voice_scancode(void) {
  const int sc = pso_cfg_get_int("input.key.VOICE", -1);
  return sc >= 0 && !is_reserved_key(sc) ? sc : SDL_SCANCODE_V;
}
extern "C" int pso_launcher_voice_button(void) { return pso_cfg_get_int("input.pad.VOICE", -1); }
/* The 1st Person View input: default Tab, and by default the gamepad's right stick pressed in (nothing saved = the
 * default; -2 = cleared by the player). */
extern "C" int pso_launcher_fpv_scancode(void) {
  const int sc = pso_cfg_get_int("input.key.FPV", -1);
  return sc >= 0 && !is_reserved_key(sc) ? sc : SDL_SCANCODE_TAB;
}
extern "C" int pso_launcher_fpv_button(void) {
  const int b = pso_cfg_get_int("input.pad.FPV", -1);
  return b == -1 ? static_cast<int>(SDL_GAMEPAD_BUTTON_RIGHT_STICK) : b;
}
/* The In-game Menu input: default Esc and the gamepad Guide button (nothing saved = the default; key 0 / button -2 =
 * cleared by the player). With both cleared Esc still opens the menu: a player is never locked out of it. */
extern "C" int pso_launcher_menu_scancode(void) {
  const int sc = pso_cfg_get_int("input.key.MENU", -1);
  const int b = pso_cfg_get_int("input.pad.MENU", -1);
  if (sc == 0 && b == -2) return SDL_SCANCODE_ESCAPE;
  return sc >= 0 && sc < SDL_SCANCODE_COUNT && !is_reserved_key(sc) ? sc : SDL_SCANCODE_ESCAPE;
}
extern "C" int pso_launcher_menu_button(void) {
  const int b = pso_cfg_get_int("input.pad.MENU", -1);
  return b == -1 ? static_cast<int>(SDL_GAMEPAD_BUTTON_GUIDE) : b;
}
extern "C" const char* pso_launcher_cfg_get(const char* key) { return pso_cfg_get(key, nullptr); }
extern "C" void pso_launcher_cfg_set_save(const char* key, const char* value) {
  pso_cfg_set(key, value);
  launcher_cfg_save();
}
extern "C" float pso_launcher_snapshot_gain(void) {
  if(pso_cfg_get_int("audio.mute_in_background",0) && !SDL_GetKeyboardFocus())return 0.f;
  return std::clamp(pso_cfg_get_int("audio.master_volume",100),0,100)/100.f;
}

extern "C" int pso_launcher_typing_scancode(void) {
  return pso_cfg_get_int("input.key.TYPING", SDL_SCANCODE_SPACE);
}

static BOOL load_port_preference(u32 port,u32* state,char* guid,u32 guidSize,char* serial,u32 serialSize) {
  *state=0;
  if(port>=2)return TRUE;
  const std::string prefix=input_prefix(port);
  const char* device=pso_cfg_get((prefix+"device").c_str(),nullptr);
  /* Missing assignment: import the existing Aurora preference once. */
  if(!device || !device[0])return FALSE;
  if(!std::strcmp(device,"none") || !std::strcmp(device,"-1")) *state=1;
  else if(!std::strcmp(device,"controller")) {
    const char* saved=pso_cfg_get((prefix+"device.guid").c_str(),"");
    if(saved[0]) {
      *state=2;std::snprintf(guid,guidSize,"%s",saved);
      std::snprintf(serial,serialSize,"%s",pso_cfg_get((prefix+"device.serial").c_str(),""));
    }
  }
  return TRUE;
}

static void save_port_preference(u32 port,u32 state,const char* guid,const char* serial) {
  if(port>=2)return;
  const std::string prefix=input_prefix(port);
  pso_cfg_set((prefix+"device").c_str(),state==2 ? "controller" : state==1 ? "none" : "auto");
  pso_cfg_set((prefix+"device.guid").c_str(),state==2 ? guid : "");
  pso_cfg_set((prefix+"device.serial").c_str(),state==2 ? serial : "");
  if(g_pso_cfg_path[0] && !launcher_cfg_save())
    std::fprintf(stderr,"launcher: could not save controller assignment to %s\n",g_pso_cfg_path);
}

/* Install before Aurora opens any controllers, so INI preferences take priority
 * over the old .dat file even during startup/hotplug. */
extern "C" void pso_launcher_configure_input_storage(void) {
  PADSetPortPreferenceCallbacks(load_port_preference,save_port_preference);
}

/* [input] preserves existing P1 settings; [input2] owns P2. The INI stores
 * physical device identities per port, so unplugging P1 cannot shift P2 to P1.
 * Reapply each player's mappings when a different device reaches that port. */
static bool g_input_dirty = true;
static std::vector<PADKeyButtonBinding> g_def_buttons[2];
static std::vector<PADKeyAxisBinding> g_def_axes[2];
static bool g_devices_dirty;

extern "C" void pso_launcher_apply_input(void) {
  static SDL_JoystickID applied_pad[2]={0,0};
  static unsigned old_count=~0u;
  bool changed=g_input_dirty;
  if(g_devices_dirty || old_count!=PADCount()) {
    old_count=PADCount();g_devices_dirty=false;
    changed=true;
  }
  for(int player=0;player<2;player++) {
  if (g_def_buttons[player].empty()) {
    u32 nb = 0, na = 0;
    PADKeyButtonBinding* kb = PADGetKeyButtonBindings(player, &nb);
    PADKeyAxisBinding* ka = PADGetKeyAxisBindings(player, &na);
    if (kb && nb) g_def_buttons[player].assign(kb, kb + nb);
    if (ka && na) g_def_axes[player].assign(ka, ka + na);
  }
  /* keyboard: defaults, then the ini over them */
  if (changed && !g_def_buttons[player].empty() && !g_def_axes[player].empty()) {
    std::vector<PADKeyButtonBinding> b = g_def_buttons[player];
    std::vector<PADKeyAxisBinding> a = g_def_axes[player];
    for (int i = 0; i < kInputCount; i++) {
      const int sc = pso_cfg_get_int(key_name(i,player).c_str(), -1);
      if (sc < 0 || sc>=SDL_SCANCODE_COUNT || is_reserved_key(sc)) continue;
      if (kInputs[i].axis < 0) {
        for (auto& e : b)
          if (e.padButton == kInputs[i].pad) e.scancode = sc;
        /* the triggers' analog axes follow the L / R keys */
        if (kInputs[i].pad == PAD_TRIGGER_L)
          for (auto& e : a) if (e.padAxis == PAD_AXIS_TRIGGER_L) e.scancode = sc;
        if (kInputs[i].pad == PAD_TRIGGER_R)
          for (auto& e : a) if (e.padAxis == PAD_AXIS_TRIGGER_R) e.scancode = sc;
      } else {
        for (auto& e : a)
          if (e.padAxis == kInputs[i].axis) e.scancode = sc;
      }
    }
    PADSetKeyButtonBindings(player, b.data());
    PADSetKeyAxisBindings(player, a.data());
  }
  /* gamepad */
  {
    int index=PADGetIndexForPort(player);
    SDL_Gamepad* pad=index>=0 ? PADGetSDLGamepadForIndex(index) : nullptr;
    SDL_JoystickID id=pad ? SDL_GetGamepadID(pad) : 0;
    if (changed || id != applied_pad[player]) {
      applied_pad[player] = id;
      PADRestoreDefaultMapping(player);
      for (int i = 0; i < kInputCount; i++) {
        const int nb = pso_cfg_get_int(pad_name(i,player).c_str(), -1);
        if (nb!=-1 && kInputs[i].pad && kInputs[i].axis<0) {
          PADButtonMapping m{nb>=0 ? static_cast<u32>(nb) : PAD_NATIVE_BUTTON_INVALID,
                            static_cast<PADButton>(kInputs[i].pad)};
          PADSetButtonMapping(player,m);
        }
        int ax=physical_axis(i);
        int native=pso_cfg_get_int(axis_name(i,player).c_str(),-1);
        if(ax>=0 && (native!=-1 || (nb!=-1 && kInputs[i].axis<0))) {
          int sign=pso_cfg_get_int(sign_name(i,player).c_str(),1);
          PADAxisMapping m{{native>=0 ? native : -1, sign<0 ? AXIS_SIGN_NEGATIVE : AXIS_SIGN_POSITIVE},
                           -1,static_cast<PADAxis>(ax)};
          PADSetAxisMapping(player,m);
        }
      }
    }
  }
  }
  g_input_dirty=false;
}

/* ---------------------------------------------------------------------------------------------------------
 * the launcher window
 * ------------------------------------------------------------------------------------------------------- */
namespace {

enum class Page { Main, Controls, Options, Servers, Mods, Loading, Testing, Build, Update };
/* the builder page's buttons (pso_launcher_build) */
struct BuildButtons { bool cancel = false, retry = false, back = false; };
BuildButtons g_build_btn;
/* the self-updater (pso_ep3_updater_plan.md): the launcher exe hands over the check command
 * (tools/caelum_update.py check) with pso_launcher_set_update; the main page runs it once per launcher process in the
 * background and shows a banner when GitHub has a newer release. Update returns 3 from pso_launcher_run. */
struct UpdateState {
  std::string check_cmd, cwd;
  bool checked = false, running = false;
  std::string tag, last;            /* the newer release's tag; "ok <v>" / "failed <text>" of the previous update */
  bool cancel = false, back = false;   /* pso_launcher_update's buttons */
};
UpdateState g_upd;

struct Launcher {
  Rml::ElementDocument* doc = nullptr;
  Page page = Page::Main;
  bool done = false;
  bool start = false;
  bool update = false;              /* Update pressed on the banner: pso_launcher_run returns 3 */
  int capture = -1;                /* index into kInputs while waiting for a key / button */
  int player = 0;
  Uint64 warn_until = 0;            /* SDL_GetTicks() at which the reserved-key notice goes away (0 = not shown) */
  std::string disc;
  std::string dir;
  std::string ini;
  bool overlay = false;             /* shared Options or Controller Setup page inside the game */
  int loading = 0;                  /* Start Game pressed: frames left to show "Now loading" before leaving */
  bool options_pending = false;    /* Reset starts a draft: no module settings write until Save/Cancel. */
  bool have_snapshot = false;       /* Options opened: the ini as it was, for Cancel */
  std::string snapshot;
  std::vector<std::string> live_changed;
  bool profiles_open = false;       /* Controller Setup's Saved Profiles window is shown */
  bool servers_from_options = false; /* the Servers page was opened from Options > Misc */
  bool voice_open = false;          /* Options > Audio's Voice Chat window is shown (voice_panel.cpp) */
  std::string voice_rml;            /* what that window shows now */
  int profile_ask = -1;             /* slot * 2 (+1 for Delete) while that slot asks for confirmation */
  std::string profile_note;         /* the window's last result line */
};
Launcher L;

// Once Reset has staged defaults, every save path in this module (including
// Alt+Enter and controller hotplug) must leave the draft off disk.
int launcher_cfg_save() { return L.options_pending ? 1 : pso_cfg_save(); }


void refresh_background() {
  if(!L.doc)return;
  if(L.overlay && L.page==Page::Options)return; // the game is the in-game Options background
  try {
    const auto cache=std::filesystem::u8path(L.dir)/launcher_background::cache_name;
    if(L.overlay && !std::filesystem::is_regular_file(cache))return;
    const auto result=launcher_background::ensure(cache,[] {
      std::unique_ptr<void,decltype(&pso_disc_close)> disc(pso_disc_open(L.disc.c_str()),pso_disc_close);
      if(!disc)throw std::runtime_error("Could not open selected disc for launcher background.");
      return launcher_background::disc_package([&](uint64_t offset,void* data,unsigned size) {
        return pso_disc_read(disc.get(),offset,data,size)!=0;
      });
    });
    if(auto* background=L.doc->GetElementById("bg"))background->SetAttribute("src",launcher_background::cache_name);
    std::fprintf(stdout,"launcher: %s launcher/%s\n",
                 result==launcher_background::Result::Created ? "created" : "using cached",launcher_background::cache_name);
  } catch(const std::exception& error) {
    // Art extraction failure must not block the launcher or discard an existing user image.
    std::fprintf(stderr,"launcher: background unavailable: %s\n",error.what());
  }
}
/* Keep short taps which are released before the next launcher frame polls SDL.
 * Only an active capture owns these events; typing and normal menus are untouched. */
static int g_capture_key=-1;
static volatile int g_kb_activate=0;   /* Enter / Return / Space (1 = Enter, 2 = Space) */
static volatile int g_kb_dir=0;        /* arrow keys: 1 up, 2 down, 3 left, 4 right */
static volatile bool g_pad_save_options=false;
static bool capture_key_event(void*, SDL_Event* event) {
  if (!L.overlay && L.page==Page::Options && event->type==SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
      event->gbutton.button==pso_launcher_menu_button()) g_pad_save_options=true;   /* the In-game Menu button */
  if(L.capture>=0 && event->type==SDL_EVENT_KEY_DOWN && !event->key.repeat) {
    const int sc=event->key.scancode;
    if(!((event->key.mod & SDL_KMOD_ALT) && (sc==SDL_SCANCODE_RETURN || sc==SDL_SCANCODE_KP_ENTER)))
      g_capture_key=sc;                           /* Alt+Enter toggles fullscreen, it is not a binding */
  }
  else if(L.capture<0 && event->type==SDL_EVENT_KEY_DOWN) {
    switch(event->key.scancode) {
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER:   /* Alt+Enter is the fullscreen toggle (pso_gfx.c) */
      if(!event->key.repeat && !(event->key.mod & SDL_KMOD_ALT)) g_kb_activate=1; break;
    case SDL_SCANCODE_SPACE: if(!event->key.repeat) g_kb_activate=2; break;
    case SDL_SCANCODE_UP: g_kb_dir=1; break;
    case SDL_SCANCODE_DOWN: g_kb_dir=2; break;
    case SDL_SCANCODE_LEFT: g_kb_dir=3; break;
    case SDL_SCANCODE_RIGHT: g_kb_dir=4; break;
    default: break;
    }
  }
  return true;
}
const char* (*disc_picker)(void) = nullptr;

void show_page(Page p) {
  L.page = p;
  L.capture = -1;
  L.profiles_open = false;
  L.profile_ask = -1;
  if (!L.doc) return;
  if (auto* e = L.doc->GetElementById("profiles-modal")) e->SetClass("hidden", true);
  L.doc->SetClass("ingame-options", L.overlay && p == Page::Options);
  if (auto* e = L.doc->GetElementById("page-main")) e->SetClass("hidden", p != Page::Main);
  if (auto* e = L.doc->GetElementById("page-controls")) e->SetClass("hidden", p != Page::Controls);
  if (auto* e = L.doc->GetElementById("page-options")) e->SetClass("hidden", p != Page::Options);
  if (auto* e = L.doc->GetElementById("page-servers")) e->SetClass("hidden", p != Page::Servers);
  if (auto* e = L.doc->GetElementById("page-mods")) e->SetClass("hidden", p != Page::Mods);
  if (auto* e = L.doc->GetElementById("page-testing")) e->SetClass("hidden", p != Page::Testing);
  if (auto* e = L.doc->GetElementById("page-loading")) e->SetClass("hidden", p != Page::Loading);
  if (auto* e = L.doc->GetElementById("page-build")) e->SetClass("hidden", p != Page::Build);
  if (auto* e = L.doc->GetElementById("page-update")) e->SetClass("hidden", p != Page::Update);
}

/* ---- option controls and Servers page --------------------------------------------------------------- */
std::string html_escape(const std::string& s);
void mods_message(const std::string& text) {
  std::string rml=html_escape(text);   /* line breaks (a conflict lists its files) */
  for(size_t at=0;(at=rml.find('\n',at))!=std::string::npos;)rml.replace(at,1,"<br/>"),at+=5;
  if(auto* e=L.doc->GetElementById("mods-hint"))e->SetInnerRML(rml);
}
/* Mods > Testing...: Mod Testing mode, ini [mods] testing (0/1). launcher_boot.c reads it at every start: memory cards
 * become a throwaway copy, PSO_MOD_TESTING=1 turns off the network and adds every card in the offline story city
 * (host.c). The Mods page's button shows when it is on. */
void testing_refresh() {
  const bool on=pso_cfg_get_int("mods.testing",0)!=0;
  if(auto* e=L.doc->GetElementById("btn-testing-toggle"))e->SetInnerRML(on?"Mod Testing mode: On":"Mod Testing mode: Off");
  if(auto* e=L.doc->GetElementById("testing-state"))e->SetInnerRML(on?"Mod Testing mode is on. It applies the next time the game starts.":"");
  if(auto* e=L.doc->GetElementById("btn-mods-testing"))e->SetInnerRML(on?"Testing... (On)":"Testing...");
}
int g_mod_removing = -1;   /* row showing the removal confirmation */
/* server modpacks note the server that unlocked them (pso_mods.cpp server_keys) */
const bool g_server_name_hook_set = [] {
  /* The server field is often empty (a DNS-only setup like Teaserv's): then the DNS address names the server.
     2026-11-20: an empty name used to skip the note, so the Mods page said "Not used on a server yet". */
  caelum::mods::server_name_hook = [] {
    std::string name = pso_cfg_get("network.server", "");
    return name.empty() ? std::string(pso_cfg_get("network.dns", "")) : name;
  };
  caelum::mods::translate_hook = [](const std::string& english) { return i18n::tr(english); };
  return true;
}();
/* A modpack website the Mods page shows as a link: http:// or https:// with a host, no spaces, quotes or control
   characters. Only these are handed to SDL_OpenURL (the system's default browser). */
bool mod_web_url(const std::string& url) {
  std::string lower;for(char ch:url)lower+=static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  const size_t scheme=lower.rfind("https://",0)==0?8:lower.rfind("http://",0)==0?7:0;
  if(!scheme||url.size()<=scheme||url.size()>2048)return false;
  for(unsigned char ch:url)if(ch<=0x20||ch==0x7F||ch=='"'||ch=='\''||ch=='<'||ch=='>'||ch=='\\')return false;
  return url[scheme]!='/';
}
void mods_refresh() {
  auto& c=caelum::mods::catalog();
  char id[8]={};
  pso_disc_probe(L.disc.c_str(),id,sizeof(id),nullptr,0,nullptr,0);
  c.region=id[3]=='P'?"pal":id[3]=='E'?"usa":id[3]=='J'?"japan":"unknown";
  /* Server modpacks (pso_ep3_server_modpacks.md) get their own section: they work only on their server, so they
     have no Enable button, only Remove. */
  std::string rows,serverRows;
  for(size_t i=0;i<c.packs.size();++i) {
    auto p=c.packs[i]; const bool server=p->is_server_pack(); bool usable=p->valid()&&c.compatible(*p);
    std::string status=!p->valid()?"Invalid":!c.compatible(*p)?"Disabled - requires "+p->region:server?(p->session?"In use":"Server only"):p->enabled?"Enabled":"Disabled";
    if(status=="Disabled") {   /* it replaces files an enabled pack replaces: it cannot be enabled before that one is disabled */
      const auto clash=c.conflicts(*p);
      if(!clash.empty())status="Disabled - conflicts with "+clash[0].pack->name;
    }
    std::string row;
    /* status floated right on the name's line (above the right-aligned Remove button); labelled detail lines */
    row+="<div class=\"mod-row"+std::string(usable?"":" mod-invalid")+"\"><div class=\"mod-head\"><div class=\"mod-status"+
          std::string((p->enabled||(server&&p->session))&&usable?" mod-on":"")+"\">"+html_escape(status)+"</div><div class=\"mod-name notr\">"+html_escape(p->name)+"</div></div>";
    auto detail=[&](const char* label,const std::string& value){
      if(!value.empty())row+="<div class=\"mod-detail\"><span class=\"mod-label\">"+std::string(label)+"</span> <span class=\"notr\">"+html_escape(value)+"</span></div>";
    };
    if(p->valid()){
      detail("Version:",p->version);detail("Author:",p->author);
      /* an http(s) address is a link: a click opens it in the system's default browser (mod-web-<n>, ClickListener);
         anything else (no scheme, file:, ...) stays plain text, so a pack cannot make the launcher open a local file */
      if(mod_web_url(p->website))
        row+="<div class=\"mod-detail\"><span class=\"mod-label\">Website:</span> <span class=\"notr mod-link\" id=\"mod-web-"+
             std::to_string(i)+"\" title=\""+html_escape(p->website)+"\">"+html_escape(p->website)+"</span></div>";
      else detail("Website:",p->website);
    }
    else row+="<div class=\"mod-detail notr\">"+html_escape(p->error)+"</div>";
    /* Server modpacks show no server-usage line (user 2026-11-20: it served no purpose; removed). */
    if(!server) {   /* a server download keeps its SHA-256 as the file name (mod_download.cpp) */
      const std::string stem=p->file.stem().string();
      if(stem.size()==64&&stem.find_first_not_of("0123456789abcdef")==std::string::npos)
        row+="<div class=\"mod-detail mod-label\">Downloaded from a server</div>";
    }
    row+="<div class=\"mod-buttons\">";
    const std::string n=std::to_string(i);
    if(g_mod_removing==static_cast<int>(i)) {
      row+="<div class=\"mod-confirm\">Remove this modpack from the mods folder? This cannot be undone."+std::string(p->enabled?" It will be disabled first.":"")+"</div>";
      row+="<button class=\"obtn\" id=\"mod-keep-"+n+"\">Cancel</button><button class=\"obtn\" id=\"mod-delete-"+n+"\">Yes, Remove</button></div></div>";
    } else {
      if(!server)row+="<button class=\"obtn\" id=\"mod-toggle-"+n+"\""+(usable?"":" disabled=\"disabled\"")+">"+(p->enabled?"Disable":"Enable")+"</button>";
      row+="<button class=\"obtn\" id=\"mod-remove-"+n+"\">Remove</button></div></div>";
    }
    (server?serverRows:rows)+=row;
  }
  if(rows.empty())rows=serverRows.empty()?"<div class=\"opt-note\">No modpacks installed. Use Install New... to select a ZIP file.</div>":"<div class=\"opt-note\">No offline modpacks installed.</div>";
  if(!serverRows.empty())
    rows+="<div class=\"mods-section\">Server Modpacks</div><div class=\"opt-note\">These work only on the server that provides them. They are never used offline.</div>"+serverRows;
  if(auto* e=L.doc->GetElementById("mods-list"))e->SetInnerRML(rows);
  Rml::ElementList buttons;L.doc->QuerySelectorAll(buttons,"#mods-list button");
  for(auto* e:buttons)if(e->GetAttribute("disabled"))e->SetPseudoClass("disabled",true);
}

struct Res { int w, h; };
const Res kRes[] = {{640, 480}, {960, 720}, {1280, 960}, {1600, 1200}, {1280, 720}, {1920, 1080}};
constexpr int kResCount = static_cast<int>(sizeof kRes / sizeof kRes[0]);

/* the window size when caelum.ini names none (a first launch): 1280x720 while widescreen is on (its default), else
 * 1280x960 (2026-12-02: a new PC opened a 4:3 window although widescreen is on by default) */
Res default_res() { return pso_cfg_get_int("video.widescreen", 1) ? Res{1280, 720} : Res{1280, 960}; }

int res_index() {
  int w = pso_cfg_get_int("video.width", 0), h = pso_cfg_get_int("video.height", 0);
  if (w <= 0 || h <= 0) { w = default_res().w; h = default_res().h; }
  for (int i = 0; i < kResCount; i++)
    if (kRes[i].w == w && kRes[i].h == h) return i;
  return 2;
}

/* a dotted IPv4 address (the game's DNS setting is an address); empty is allowed = not set */
bool valid_ipv4(const std::string& s) {
  if (s.empty()) return true;
  int parts = 0, val = 0, digits = 0;
  for (char c : s + ".") {
    if (c >= '0' && c <= '9') {
      val = val * 10 + (c - '0');
      if (++digits > 3 || val > 255) return false;
    } else if (c == '.') {
      if (!digits) return false;
      parts++;
      val = digits = 0;
    } else {
      return false;
    }
  }
  return parts == 4;
}

/* The Servers page's address (2026-11-24, user request: private servers on a dynamic IP use a DynDNS name): an IPv4
 * address or a domain name; empty is allowed = not set. A domain name is labels of letters, digits and '-' (1..63
 * characters, not starting or ending with '-') joined by '.', 253 characters at most; no ":port" (the game's lookup
 * takes a host name only). Something that looks like a dotted number but is no IPv4 address (192.168.1) is refused. */
bool valid_domain(const std::string& s) {
  if (s.empty() || s.size() > 253) return false;
  size_t label = 0;
  bool letter = false;
  for (size_t i = 0; i <= s.size(); i++) {
    const char c = i < s.size() ? s[i] : '.';
    if (c == '.') {
      if (label == 0 || label > 63 || s[i - 1] == '-' || s[i - label] == '-') return false;
      label = 0;
      continue;
    }
    const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (!alpha && !(c >= '0' && c <= '9') && c != '-') return false;
    letter |= alpha || c == '-';
    label++;
  }
  return letter;   /* all digits and dots: an IPv4 address or nothing */
}
bool valid_server_address(const std::string& s) { return s.empty() || valid_ipv4(s) || valid_domain(s); }

/* Favorites are explicit choices, never automatically added by visiting a server.
 * One bounded INI value per row: address (IPv4 or domain name)|optional UTF-8 nickname. Split only the first |. */
std::string html_escape(const std::string& s);
struct Favorite { std::string address, name; };
std::vector<Favorite> g_favorites;
int g_favorite_edit = -1;
std::string g_servers_loaded;   /* the address field's text when the page opened (servers_commit keeps both keys then) */
constexpr size_t kFavoriteMax = 32;
std::string trim_server(std::string s) {
  const auto first=s.find_first_not_of(" \t");
  return first==std::string::npos ? "" : s.substr(first,s.find_last_not_of(" \t")-first+1);
}
std::string server_field(const char* id) {
  auto* e=L.doc ? L.doc->GetElementById(id) : nullptr;
  return e ? trim_server(static_cast<Rml::ElementFormControlInput*>(e)->GetValue()) : "";
}
void server_field_set(const char* id,const std::string& value) {
  if(auto* e=L.doc->GetElementById(id)) static_cast<Rml::ElementFormControlInput*>(e)->SetValue(value);
}
void servers_message(const char* text) {
  if(auto* e=L.doc->GetElementById("servers-hint")) e->SetInnerRML(text);
}
void favorite_clear() {
  g_favorite_edit=-1;
  server_field_set("favorite-address","");server_field_set("favorite-name","");
  if(auto* e=L.doc->GetElementById("btn-favorite-add"))e->SetInnerRML("Add favorite");
}
void refresh_favorites() {
  std::string rows;
  for(size_t i=0;i<g_favorites.size();++i) {
    const auto& f=g_favorites[i];const auto n=std::to_string(i);
    rows+="<div class=\"favorite-row\"><span class=\"favorite-name"+std::string(f.name.empty() ? "" : " notr")+"\">"+html_escape(f.name.empty() ? "(no nickname)" : f.name)+
      "</span><span class=\"favorite-address\">"+html_escape(f.address)+"</span>";
    for(const char* action:{"Use","Edit","Remove"})
      rows+="<button class=\"obtn favorite-action short-button\" id=\"favorite-"+std::string(action)+"-"+n+"\">"+action+"</button>";
    rows+="</div>";
  }
  if(rows.empty())rows="<div class=\"opt-note\">No favorites yet. Add a server address and an optional nickname below.</div>";
  if(auto* e=L.doc->GetElementById("favorites-list"))e->SetInnerRML(rows);
}
void servers_open() {
  g_favorites.clear();
  const int count=std::clamp(pso_cfg_get_int("network.favorite_count",0),0,int(kFavoriteMax));
  for(int i=1;i<=count;++i) {
    std::string value=pso_cfg_get(("network.favorite"+std::to_string(i)).c_str(),"");
    const auto split=value.find('|');
    Favorite f{trim_server(value.substr(0,split)),split==std::string::npos ? "" : value.substr(split+1)};
    if(!f.address.empty()&&valid_server_address(f.address)&&std::none_of(g_favorites.begin(),g_favorites.end(),[&](const Favorite& x){return x.address==f.address;}))
      g_favorites.push_back(f);
  }
  /* one field shows the address in use: the server override when set (it wins in net_dns.c), else the DNS address */
  g_servers_loaded = pso_cfg_get("network.server", "");
  if (g_servers_loaded.empty()) g_servers_loaded = pso_cfg_get("network.dns", "");
  server_field_set("opt-dns",g_servers_loaded);
  favorite_clear();refresh_favorites();
  if(auto* e=L.doc->GetElementById("favorites-list"))e->SetScrollTop(0);
  servers_message("");show_page(Page::Servers);
}
bool favorite_add() {
  Favorite f{server_field("favorite-address"),server_field("favorite-name")};
  if(f.address.empty()||!valid_server_address(f.address)) {
    servers_message("Favorite address must be an IPv4 address like 192.168.1.10 or a domain name like myserver.example.org.");return false;
  }
  if(f.name.size()>240||f.name.find_first_of("\r\n")!=std::string::npos) {
    servers_message("Nickname must fit on one line (up to 240 UTF-8 bytes).");return false;
  }
  for(size_t i=0;i<g_favorites.size();++i)if(int(i)!=g_favorite_edit&&g_favorites[i].address==f.address) {
    servers_message("That address is already a favorite. Use Edit to change its nickname.");return false;
  }
  if(g_favorite_edit>=0)g_favorites[size_t(g_favorite_edit)]=f;
  else {
    if(g_favorites.size()>=kFavoriteMax){servers_message("Favorites is full (32 servers). Remove an entry first.");return false;}
    g_favorites.push_back(f);
  }
  favorite_clear();refresh_favorites();servers_message("");return true;
}
bool favorite_click(const std::string& id) {
  for(size_t i=0;i<g_favorites.size();++i) {
    const auto n=std::to_string(i);
    if(id=="favorite-Use-"+n){server_field_set("opt-dns",g_favorites[i].address);servers_message("");return true;}
    if(id=="favorite-Edit-"+n) {
      g_favorite_edit=int(i);server_field_set("favorite-address",g_favorites[i].address);server_field_set("favorite-name",g_favorites[i].name);
      L.doc->GetElementById("btn-favorite-add")->SetInnerRML("Update favorite");
      L.doc->GetElementById("favorite-name")->Focus();servers_message("");return true;
    }
    if(id=="favorite-Remove-"+n) {
      g_favorites.erase(g_favorites.begin()+i);
      if(g_favorite_edit==int(i))favorite_clear();else if(g_favorite_edit>int(i))--g_favorite_edit;
      refresh_favorites();servers_message("");return true;
    }
  }
  return false;
}


void apply_window() {
  SDL_Window* w = pso_gfx_window();
  if (!w) return;
  const bool fs = pso_cfg_get_int("video.fullscreen", 0) != 0;
  if (!fs) {
    SDL_SetWindowFullscreen(w, false);
    const Res r = kRes[res_index()];
    SDL_SetWindowSize(w, r.w, r.h);
    pso_gfx_fit_and_center();                 // a size the screen cannot hold is shrunk to fit; always centred
  } else {
    SDL_SetWindowFullscreen(w, true);
  }
}

/* ---- the options table: rows of the Enhance / Video / Audio / Misc tabs. A row is a toggle (On/Off), a cycle through named
 * values, a stepper (- / +), or one of the two window actions. Values live in caelum.ini as integers; rows marked
 * `soon` are saved but not wired to anything yet. ----------------------------------------------------------- */
extern "C" void aurora_pso_set_dump_textures(int);
extern "C" int aurora_pso_get_dump_textures();
enum class OK { Header, Note, Checkbox, Toggle, Cycle, Step, Fullscreen, WinSize, Foldout, PanelReset, OpenSnapshots, DumpTextures, LightPreset, VoiceSettings, Servers };
struct OptDef {
  int tab;                         /* 0 enhance, 1 video, 2 audio, 3 misc */
  OK kind;
  const char* key;
  const char* label;               /* Header / Note: the text */
  int def, vmin, vmax, step;
  std::vector<const char*> names;  /* Cycle */
  bool soon;                       /* placeholder: not implemented yet */
  int divisor = 0;                 /* Step: stored value / divisor is shown as a decimal; 0 = a percentage */
  int panel = 0;                   /* Foldout / PanelReset and the rows they cover: 1 Bloom, 2 Depth of field, 3 Tonemapping */
  int sub = 0;                     /* Enhance tab: the section (sub-tab) the row is in, counted by the Headers before it */
};
std::vector<OptDef> g_opts;
bool g_dumpSnapshot = false;
int g_tab = 0;
/* The Enhance tab shows one section at a time: each Header row of tab 0 is a sub-tab button, not a heading. */
std::vector<const char*> g_subNames;
int g_sub = 0;
bool g_panelOpen[4] = {};   /* by OptDef::panel; collapsed each time the launcher starts */

void build_opt_table() {
  if (!g_opts.empty()) return;
  std::vector<const char*> scale = {
      "Auto", "1x - 640x480", "2x - 1280x960", "3x - 1920x1440", "4x - 2560x1920",
      "5x - 3200x2400", "6x - 3840x2880", "7x - 4480x3360", "8x - 5120x3840",
      "9x - 5760x4320", "10x - 6400x4800", "11x - 7040x5280", "12x - 7680x5760"};
  g_opts = {
      {1, OK::Cycle, "video.unlock_fps", "Unlock framerate", 1, 0, 4, 1, {"Off (30 fps)", "Unlimited", "60 fps", "120 fps", "144 fps"}, false},
      {1, OK::Note, nullptr, "Changes apply immediately if framerate unlocking was enabled at startup. Otherwise, restart to enable it.", 0, 0, 0, 0, {}, false},
      {1, OK::Toggle, "video.show_stats", "Show FPS", 0, 0, 1, 1, {}, false},
      {1, OK::Note, nullptr, "The FPS counter appears in the game window's title bar, not on the game screen.", 0, 0, 0, 0, {}, false},
      /* 0 Auto, 1 Vulkan, 2 Direct3D 12, 3 Direct3D 11, 4 Software (WARP / lavapipe; pso_gfx.c). The Linux launcher
       * (builder plan 4e) must leave out the two Direct3D entries. */
      {1, OK::Cycle, "video.backend", "Graphics backend", 0, 0, 4, 1, {"Auto", "Vulkan", "Direct3D 12", "Direct3D 11", "Software"}, false},
      {1, OK::Note, nullptr, "The graphics backend is used the next time the game is started.", 0, 0, 0, 0, {}, false},
      {1, OK::Toggle, "video.vsync", "Enable VSync", 0, 0, 1, 1, {}, false},
      {1, OK::Toggle, "video.widescreen", "Widescreen", 1, 0, 1, 1, {}, false},
      {1, OK::Fullscreen, nullptr, "Toggle Fullscreen", 0, 0, 0, 0, {}, false},
      {1, OK::WinSize, nullptr, "Window size (windowed)", 0, 0, 0, 0, {}, false},
      {0, OK::Header, nullptr, "Gameplay", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "gameplay.faster_com", "Faster COM Opponents", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Removes artificial delays in offline COM decision-making, making their turns around 30% faster", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "gameplay.skip_intro", "Skip Opening Intro", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Goes straight to the title screen on boot, skipping the logos and the opening text", 0, 0, 0, 0, {}, false},
      // Optional native adaptations of Action Replay codes created by FuzziqerSoftware.
      {0, OK::Toggle, "gameplay.dressing_room", "Dressing Room Always Unlocked", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Makes the Dressing Room available from character selection.", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "gameplay.battle_character", "Use Your Character in Battles", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Uses your character appearance in online battles. Offline battles are unchanged.", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "gameplay.disable_censor", "Disable Chat Censoring", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Sends typed text without the game's word filter.", 0, 0, 0, 0, {}, false},
      {0, OK::Header, nullptr, "Rendering", 0, 0, 0, 0, {}, false},
      {0, OK::Cycle, "video.shadow_quality", "Drop Shadow Quality", 0, 0, 2, 1,
       {"Default", "Medium", "High"}, false},
      {0, OK::Note, nullptr, "Resolution of the game's own drop shadows under characters, creatures and NPCs. Not part of the Lighting options. Higher levels use more GPU memory.", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "video.hd_card_art", "Higher-Quality Card Thumbnails", 1, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Affects the small thumbnails in battles, deck editor and Browse Card menu", 0, 0, 0, 0, {}, false},
      {0, OK::Header, nullptr, "Lighting", 0, 0, 0, 0, {}, false},
      {0, OK::LightPreset, nullptr, "Lighting Preset", 0, 0, 0, 0, {}, false},
      {0, OK::Note, nullptr, "Sets the lighting options below together, including Shadow Quality. Low: Per-Pixel Lighting and Ambient Occlusion. Medium adds Contact Shadows and Sun Shadows. High adds Scene Bounce Light.", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "video.per_pixel_light", "Per-Pixel Lighting", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Characters, creatures and lit objects are lit per pixel instead of per vertex: smoother, more accurate shading in the game's own light colours.", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "video.ambient_occlusion", "Ambient Occlusion", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Adds soft shading where surfaces meet and around characters. The original colours are kept.", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "video.contact_shadows", "Contact Shadows", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Characters, creatures and objects cast short soft shadows away from the scene's light.", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "video.scene_bounce", "Scene Bounce Light", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Characters and objects pick up the colour and brightness of the scenery around them. The scenery itself is unchanged.", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "video.sun_shadows", "Sun Shadows", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "In open-air scenes the scenery casts full-length shadows on characters and objects.", 0, 0, 0, 0, {}, false},
      {0, OK::Cycle, "video.sun_shadow_distance", "Sun Shadow Distance", 1, 0, 2, 1,
       {"Near", "Medium", "Far"}, false},
      {0, OK::Note, nullptr, "How far from the camera sun shadows are drawn. Farther costs more GPU time.", 0, 0, 0, 0, {}, false},
      {0, OK::Cycle, "video.light_shadow_quality", "Shadow Quality", 1, 0, 3, 1,
       {"Low", "Medium", "High", "Ultra"}, false},
      {0, OK::Note, nullptr, "Sharpness of Contact Shadows and Sun Shadows. Higher levels are sharper and more accurate but cost more GPU time.", 0, 0, 0, 0, {}, false},
      {1, OK::Cycle, "video.internal_scale", "Internal resolution", 0, 0, 12, 1, scale, false},
      {1, OK::Cycle, "video.msaa", "Anti-aliasing", 0, 0, 5, 1, {"Off", "MSAA 2x", "MSAA 4x", "MSAA 8x", "FXAA", "SMAA"}, false},
      {1, OK::Note, nullptr, "Note: Anti-aliasing changes require a game restart.", 0, 0, 0, 0, {}, false},
#ifdef PSO_DEBUG_BUILD
      {3, OK::Toggle, "general.readable_ports", "Readable game code (ports)", 1, 0, 1, 1, {}, false},
      {3, OK::Note, nullptr, "Off runs the generated code instead. Used the next time the game is started.", 0, 0, 0, 0, {}, false},
#endif
      {0, OK::Header, nullptr, "Post-processing", 0, 0, 0, 0, {}, false},
      {0, OK::Toggle, "video.float_scene", "HDR Rendering", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Renders the 3D scene in 16-bit float colour. Stacked glows and bright effects can go above white, so Bloom and Cinematic tonemapping get real highlights instead of clipped ones. Takes effect when the game is next started.", 0, 0, 0, 0, {}, false},
      {0, OK::Cycle, "video.tonemap_mode", "Cinematic tonemapping", 0, 0, 1, 1, {"Off", "On"}, false},
      {0, OK::Note, nullptr, "Gives the 3D scene a film-like look. The 2D interface keeps its own colours.", 0, 0, 0, 0, {}, false},
      {0, OK::Note, nullptr, "Requires HDR Rendering.", 0, 0, 0, 0, {}, false},
      {0, OK::Foldout, "ui.tonemap_panel", "Tonemapping settings", 0, 0, 0, 0, {}, false, 0, 3},
      {0, OK::Cycle, "video.tonemap_curve", "Look", 0, 0, 1, 1, {"Filmic", "AgX"}, false, 0, 3},
      {0, OK::Step, "video.tonemap_exposure", "Exposure (stops)", 0, -600, 600, 25, {}, false, 100, 3},
      {0, OK::Step, "video.tonemap_gamma", "Gamma", 100, 10, 500, 5, {}, false, 100, 3},
      {0, OK::Cycle, "video.tonemap_contrast", "Contrast Boost", 3, 0, 4, 1,
       {"Very Low Contrast", "Low Contrast", "Base Contrast", "High Contrast", "Very High Contrast"}, false, 0, 3},
      {0, OK::PanelReset, "ui.tonemap_reset", "Reset tonemapping settings", 0, 0, 0, 0, {}, false, 0, 3},
      {0, OK::Toggle, "video.bloom", "Bloom", 0, 0, 1, 1, {}, false},
      {0, OK::Note, nullptr, "Requires HDR Rendering.", 0, 0, 0, 0, {}, false},
      {0, OK::Foldout, "ui.bloom_panel", "Bloom settings", 0, 0, 0, 0, {}, false, 0, 1},
      {0, OK::Step, "video.bloom_intensity", "Intensity", 100, 0, 500, 5, {}, false, 100, 1},
      {0, OK::Step, "video.bloom_threshold", "Threshold", 1000, 500, 4000, 50, {}, false, 1000, 1},
      {0, OK::Step, "video.bloom_soft_knee", "Soft Knee", 20, 0, 100, 5, {}, false, 100, 1},
      {0, OK::Step, "video.bloom_clamp", "Clamp", 1600, 100, 10000, 100, {}, false, 100, 1},
      {0, OK::Step, "video.bloom_diffusion", "Diffusion", 700, 100, 1000, 25, {}, false, 100, 1},
      {0, OK::PanelReset, "ui.bloom_reset", "Reset bloom settings", 0, 0, 0, 0, {}, false, 0, 1},
      {0, OK::Toggle, "video.dof", "Depth of field", 0, 0, 1, 1, {}, false},
      {0, OK::Foldout, "ui.dof_panel", "Depth of field settings", 0, 0, 0, 0, {}, false, 0, 2},
      {0, OK::Step, "video.dof_strength", "Strength", 185, 0, 500, 5, {}, false, 100, 2},
      {0, OK::Step, "video.dof_focus_range", "Focus Range", 37, 0, 200, 1, {}, false, 100, 2},
      {0, OK::Step, "video.dof_max_blur", "Max Blur", 84, 0, 500, 4, {}, false, 10000, 2},
      {0, OK::PanelReset, "ui.dof_reset", "Reset depth of field settings", 0, 0, 0, 0, {}, false, 0, 2},
      {2, OK::Step, "audio.master_volume", "Master volume", 100, 0, 100, 10, {}, false},
      {2, OK::Toggle, "audio.mute_in_background", "Mute audio when in background", 0, 0, 1, 1, {}, false},
      {2, OK::VoiceSettings, nullptr, "Voice Chat Settings...", 0, 0, 0, 0, {}, false},
      {3, OK::Checkbox, "misc.swap_memory_cards", "Swap Memory Cards A/B", 0, 0, 1, 1, {}, false},
      {3, OK::Note, nullptr, "Loads card_b in slot A and card_a in slot B. Restart the game for changes to take effect.", 0, 0, 0, 0, {}, false},
      {3, OK::Checkbox, "update.check", "Check for updates at start", 1, 0, 1, 1, {}, false},
      {3, OK::Checkbox, "builder.rebuild", "Rebuild the game at the next start", 0, 0, 1, 1, {}, false},
      {3, OK::Note, nullptr, "Builds the game from your disc again, every step, the next time you press Start Game. Use it if the game does not start or seems damaged. The option turns itself off afterwards.", 0, 0, 0, 0, {}, false},
      {3, OK::DumpTextures, nullptr, "Dump Textures", 0, 0, 1, 1, {}, false},
      {3, OK::Note, nullptr, "Dumps textures as they're loaded by the game, into a /dump folder. For use by texturepack creators. Warning: significant performance impact. Enable ONLY when actually needed.", 0, 0, 0, 0, {}, false},
      {3, OK::OpenSnapshots, nullptr, "Open Snapshots Folder", 0, 0, 0, 0, {}, false},
      {3, OK::Servers, nullptr, "Servers...", 0, 0, 0, 0, {}, false},
  };
  /* RecompLauncher installs and updates Caelum itself (it sets RECOMPLAUNCHER=1): no update option, a line instead */
  if (const char* rl = std::getenv("RECOMPLAUNCHER"); rl && rl[0] && std::strcmp(rl, "0") != 0)
    for (auto& o : g_opts)
      if (o.key && !std::strcmp(o.key, "update.check")) {
        o.kind = OK::Note;
        o.key = nullptr;
        o.label = "RecompLauncher keeps Caelum up to date.";
      }
  int section = -1;
  for (auto& o : g_opts) {
    if (o.tab != 0) continue;
    if (o.kind == OK::Header) { ++section; g_subNames.push_back(o.label); }
    o.sub = section < 0 ? 0 : section;
  }
}

/* Modern lighting presets: one row that sets the four lighting toggles together. Nothing of its own is stored: the
 * row shows the preset the four values match, or Custom. Order by measured GPU cost (pso_ep3_modern_lighting_plan.md
 * section 15). */
/* the lighting toggles, then the lighting Shadow Quality (0 Low .. 3 Ultra; Off leaves it as it is) */
constexpr int kLightToggles = 5;
const char* const kLightKeys[kLightToggles + 1] = {"video.per_pixel_light", "video.ambient_occlusion", "video.contact_shadows",
                                                   "video.scene_bounce", "video.sun_shadows", "video.light_shadow_quality"};
const int kLightPresets[4][kLightToggles + 1] = {
    {0, 0, 0, 0, 0, 1}, {1, 1, 0, 0, 0, 0}, {1, 1, 1, 0, 1, 1}, {1, 1, 1, 1, 1, 2}};   /* Off, Low, Medium, High */
const char* const kLightPresetNames[5] = {"Off", "Low", "Medium", "High", "Custom"};
int light_preset() {
  for (int p = 0; p < 4; ++p) {
    bool same = true;
    for (int k = 0; k < kLightToggles; ++k) same = same && (pso_cfg_get_int(kLightKeys[k], 0) != 0) == (kLightPresets[p][k] != 0);
    if (p != 0) same = same && pso_cfg_get_int(kLightKeys[kLightToggles], 1) == kLightPresets[p][kLightToggles];
    if (same) return p;
  }
  return 4;
}

int opt_value(const OptDef& o) {
  if(o.kind==OK::DumpTextures)return aurora_pso_get_dump_textures();
  const int value = pso_cfg_get_int(o.key, o.def);
  return o.key && !std::strcmp(o.key, "video.shadow_quality") && value == 3 ? 2 : value;
}
void migrate_shadow_quality() {
  if (pso_cfg_get_int("video.shadow_quality", 0) == 3) {
    pso_cfg_set_int("video.shadow_quality", 2);
    launcher_cfg_save();
  }
}
extern "C" int aurora_pso_shadow_quality_effective();

/* HDR Rendering (video.float_scene) in the ini: Bloom and Cinematic tonemapping need it (2026-11-15) */
/* the software renderer (WARP / lavapipe, aurora_pso_software_renderer): the heavy effects stay off for the session,
 * the saved settings are kept (pso_launcher_software_limits) */
extern "C" int aurora_pso_software_renderer();
static bool software_gfx() { return aurora_pso_software_renderer() != 0; }
/* Internal resolution: "Auto" (0) follows the window size; on a low-power GPU (Raspberry Pi V3D, Mali, PowerVR, the
 * software renderer - aurora_pso_low_power_gpu) it means 1x instead, so a 1080p window does not render at ~2.25x
 * there. A chosen 1x-12x is always used as is. (arm64 plan Phase E, 2026-11-30) */
extern "C" int aurora_pso_low_power_gpu();
static float internal_scale(int v) { return static_cast<float>(v == 0 && aurora_pso_low_power_gpu() ? 1 : v); }
bool hdr_wanted() { return pso_cfg_get_int("video.float_scene", 0) != 0 && !software_gfx(); }
bool hdr_dependent(const char* key) {
  return key && (!std::strncmp(key, "video.tonemap", 13) || !std::strncmp(key, "video.bloom", 11) || !std::strcmp(key, "ui.bloom_panel") ||
                 !std::strcmp(key, "ui.bloom_reset") || !std::strcmp(key, "ui.tonemap_panel") || !std::strcmp(key, "ui.tonemap_reset"));
}
bool option_enabled(const OptDef& o) {
  if (hdr_dependent(o.key) && !hdr_wanted()) return false;
  const bool tonemapDependent = o.key && (!std::strcmp(o.key, "video.tonemap_exposure") ||
                                        !std::strcmp(o.key, "video.tonemap_curve") ||
                                        !std::strcmp(o.key, "video.tonemap_gamma") ||
                                    !std::strcmp(o.key, "video.tonemap_contrast"));
  return !tonemapDependent || pso_cfg_get_int("video.tonemap_mode", 0) != 0;
}

std::string opt_text(const OptDef& o) {
  switch (o.kind) {
  case OK::DumpTextures: return opt_value(o) ? "On" : "Off";
  case OK::LightPreset: return kLightPresetNames[light_preset()];
  case OK::Toggle: return opt_value(o) && (!hdr_dependent(o.key) || hdr_wanted()) ? "On" : "Off";
  case OK::Cycle: {
    int v = opt_value(o);
    if (o.key && !std::strcmp(o.key, "video.tonemap_mode") && !hdr_wanted()) v = 0;   /* needs HDR Rendering */
    if (v < 0 || v >= static_cast<int>(o.names.size())) v = o.def;
    if (o.key && !std::strcmp(o.key, "video.shadow_quality")) {
      const int effective = aurora_pso_shadow_quality_effective();
      if (effective >= 0 && effective < v)
        return std::string(o.names[static_cast<size_t>(v)]) + " (limited to " + o.names[effective] + ")";
    }
    return o.names[static_cast<size_t>(v)];
  }
  case OK::Step: {
    if (!o.divisor) return std::to_string(opt_value(o)) + "%";
    char text[32];
    std::snprintf(text, sizeof text, o.divisor == 10000 ? "%.4f" : o.divisor == 1000 ? "%.3f" : "%.2f", static_cast<double>(opt_value(o)) / o.divisor);
    return text;
  }
  case OK::Foldout: return g_panelOpen[o.panel] ? "Hide" : "Show";
  case OK::PanelReset: return "Reset";
  case OK::OpenSnapshots: return "Open Snapshots Folder";
  case OK::VoiceSettings: return "Voice Chat Settings...";
  case OK::Servers: return "Servers...";
  case OK::Fullscreen: return pso_cfg_get_int("video.fullscreen", 0) ? "Borderless fullscreen" : "Windowed";
  case OK::WinSize: {
    const Res r = kRes[res_index()];
    return std::to_string(r.w) + " x " + std::to_string(r.h);
  }
  default: return "";
  }
}

struct AuroraPsoBloom {
  float intensity, threshold, softKnee, clamp, diffusion;
};
extern "C" void aurora_pso_put_bloom(const AuroraPsoBloom* in);
void apply_bloom() {
  const auto value = [](const char* key, int def, float divisor) { return static_cast<float>(pso_cfg_get_int(key, def)) / divisor; };
  const AuroraPsoBloom bloom{
      pso_cfg_get_int("video.bloom", 0) && hdr_wanted() ? value("video.bloom_intensity", 100, 100.f) : 0.f,
      value("video.bloom_threshold", 1000, 1000.f),
      value("video.bloom_soft_knee", 20, 100.f),
      value("video.bloom_clamp", 1600, 100.f),
      value("video.bloom_diffusion", 700, 100.f),
  };
  aurora_pso_put_bloom(&bloom);
}

struct AuroraPsoDof {
  float strength, focusRange, maxBlur;
};
extern "C" void aurora_pso_put_dof(const AuroraPsoDof* in);
void apply_dof() {
  const auto value = [](const char* key, int def, float divisor) { return static_cast<float>(pso_cfg_get_int(key, def)) / divisor; };
  const AuroraPsoDof dof{
      pso_cfg_get_int("video.dof", 0) && !software_gfx() ? value("video.dof_strength", 185, 100.f) : 0.f,
      value("video.dof_focus_range", 37, 100.f),
      value("video.dof_max_blur", 84, 10000.f),
  };
  aurora_pso_put_dof(&dof);
}

/* Ambient occlusion (modern lighting phase 1, pso_ep3_modern_lighting_plan.md; aurora gfx/pso_post_ao.cpp):
 * video.ambient_occlusion 0 Off (default), 1 On at strength 1. Radius, fade and power keep the renderer's defaults;
 * the debug window's Render tab changes them for a session. */
struct AuroraPsoAo {
  float strength, radius, fadeDistance, power;
};
extern "C" void aurora_pso_get_ao(AuroraPsoAo* out);
extern "C" void aurora_pso_put_ao(const AuroraPsoAo* in);
void apply_ao() {
  AuroraPsoAo ao{};
  aurora_pso_get_ao(&ao);
  ao.strength = pso_cfg_get_int("video.ambient_occlusion", 0) && !software_gfx() ? 1.f : 0.f;
  aurora_pso_put_ao(&ao);
}
/* Contact shadows (same pass): video.contact_shadows 0 Off (default), 1 On at strength 0.45. They need the exe's
 * scenery markers (readable ports on; pso_gfx_scope_markers), so the game's GPU input carries those markers while
 * this is on. */
struct AuroraPsoContactShadow {
  float strength, length, thickness, hideGameShadow, lightAngle, selfShadow;
};
extern "C" void aurora_pso_get_contact_shadow(AuroraPsoContactShadow* out);
extern "C" void aurora_pso_put_contact_shadow(const AuroraPsoContactShadow* in);
void apply_contact_shadows() {
  AuroraPsoContactShadow s{};
  aurora_pso_get_contact_shadow(&s);
  s.strength = pso_cfg_get_int("video.contact_shadows", 0) && !software_gfx() ? 0.45f : 0.f;
  aurora_pso_put_contact_shadow(&s);
}
/* Scene bounce light (same pass): video.scene_bounce 0 Off (default), 1 On at strength 0.5. Needs the scenery
 * markers like contact shadows. */
struct AuroraPsoBounce {
  float strength, showMask, responseTime, locality, world, probes;
};
extern "C" void aurora_pso_get_bounce(AuroraPsoBounce* out);
extern "C" void aurora_pso_put_bounce(const AuroraPsoBounce* in);
void apply_scene_bounce() {
  AuroraPsoBounce b{};
  aurora_pso_get_bounce(&b);   /* keeps the renderer's other values (response time) */
  b.strength = pso_cfg_get_int("video.scene_bounce", 0) && !software_gfx() ? 0.5f : 0.f;
  aurora_pso_put_bounce(&b);
}
/* Sun shadows (same pass): video.sun_shadows 0 Off (default), 1 On: on characters and objects, strength 0.5. Shadows
 * on the scenery itself were tried as a third value (2026-11-15) and dropped: the user found them uneven from scene
 * to scene; an ini's 2 reads as On, and the Render tab keeps a test box for them. video.sun_shadow_distance 0 Near (2500 units), 1 Medium (6000, default), 2 Far (12000). The scenery's
 * triangles are traced on the GPU; the renderer applies them only in scenes open toward their light. */
struct AuroraPsoSunShadow {
  float strength, angle, showAll, scenery, distance;
};
extern "C" void aurora_pso_get_sun_shadow(AuroraPsoSunShadow* out);
extern "C" void aurora_pso_put_sun_shadow(const AuroraPsoSunShadow* in);
/* Lighting shadow quality (contact and sun shadows): video.light_shadow_quality 0 Low, 1 Medium (default), 2 High, 3 Ultra. */
extern "C" void aurora_pso_set_light_shadow_quality(int level);
/* Per-Pixel Lighting: video.per_pixel_light 0 Off (default), 1 On. */
extern "C" void aurora_pso_set_per_pixel_light(int on);
void apply_per_pixel_light() { aurora_pso_set_per_pixel_light(software_gfx() ? 0 : pso_cfg_get_int("video.per_pixel_light", 0)); }
void apply_light_shadow_quality() { aurora_pso_set_light_shadow_quality(pso_cfg_get_int("video.light_shadow_quality", 1)); }
void apply_sun_shadows() {
  AuroraPsoSunShadow s{};
  aurora_pso_get_sun_shadow(&s);
  const int mode = pso_cfg_get_int("video.sun_shadows", 0);
  if (mode > 1) pso_cfg_set_int("video.sun_shadows", 1);   /* the dropped "Everything" value: On */
  const int reach = pso_cfg_get_int("video.sun_shadow_distance", 1);
  s.strength = mode && !software_gfx() ? 0.5f : 0.f;
  s.scenery = 0.f;
  s.distance = reach <= 0 ? 2500.f : reach == 1 ? 6000.f : 12000.f;
  aurora_pso_put_sun_shadow(&s);
}

/* Cinematic tonemapping: video.tonemap_mode 0 Off, 1 On: the 3D scene only, mapped inside the frame where the UI begins
 * (aurora gfx/pso_post_aa.cpp; the 2D interface keeps its colours). Until 2026-11-11 there were 1 Everything (mapped on
 * the way to the window, UI included) and 2 3D Only; the user tested 3D Only through the whole game without flicker, so
 * Everything was dropped and 3D Only became On (an ini's 2 reads as 1, migrate_tonemap). video.tonemap_curve 0 Filmic,
 * 1 AgX; defaults Filmic and High Contrast (tonemap_contrast 3). The old single setting video.tonemap (0 Off, 1 Filmic,
 * 2 AgX) is carried over once. */
extern "C" void aurora_pso_set_tonemap(int mode, float exposure, float gamma, int contrast);
extern "C" void aurora_pso_set_tonemap_scope(int threeDOnly);
/* Bloom's settings were made for an 8-bit scene (threshold 0.375, clamp 0.5: faces glowed). With HDR Rendering they
 * start again from the HDR defaults, once (video.bloom_hdr_defaults marks it done). */
void migrate_bloom_hdr() {
  if (pso_cfg_get_int("video.bloom_hdr_defaults", 0)) return;
  pso_cfg_set_int("video.bloom_intensity", 100);
  pso_cfg_set_int("video.bloom_threshold", 1000);
  pso_cfg_set_int("video.bloom_soft_knee", 20);
  pso_cfg_set_int("video.bloom_clamp", 1600);
  pso_cfg_set_int("video.bloom_diffusion", 700);
  pso_cfg_set_int("video.bloom_hdr_defaults", 1);
  launcher_cfg_save();
}
void migrate_tonemap() {
  if (pso_cfg_get_int("video.tonemap_mode", -1) > 1) { pso_cfg_set_int("video.tonemap_mode", 1); launcher_cfg_save(); }   /* 3D Only -> On */
  if (pso_cfg_get_int("video.tonemap_mode", -1) >= 0) return;
  const int old = pso_cfg_get_int("video.tonemap", 0);
  pso_cfg_set_int("video.tonemap_mode", old ? 1 : 0);
  pso_cfg_set_int("video.tonemap_curve", old == 2 ? 1 : 0);
  launcher_cfg_save();
}
void apply_tonemap() {
  const int mode = hdr_wanted() ? pso_cfg_get_int("video.tonemap_mode", 0) : 0;   /* needs HDR Rendering */
  aurora_pso_set_tonemap_scope(1);   /* On is the 3D scene only (the old "3D Only") */
  aurora_pso_set_tonemap(mode ? 1 + pso_cfg_get_int("video.tonemap_curve", 0) : 0,
                       static_cast<float>(pso_cfg_get_int("video.tonemap_exposure", 0)) / 100.f,
                       static_cast<float>(pso_cfg_get_int("video.tonemap_gamma", 100)) / 100.f,
                       pso_cfg_get_int("video.tonemap_contrast", 3));
}

/* pso_gfx.c after the renderer started on a software adapter: the heavy effects off for this session (the ini keeps
 * the player's choices; MSAA and HDR Rendering were already turned off inside the renderer) */
extern "C" void pso_launcher_software_limits(void) {
  pso_gfx_request_post_aa(0);
  apply_bloom();
  apply_dof();
  apply_ao();
  apply_contact_shadows();
  apply_scene_bounce();
  apply_sun_shadows();
  apply_per_pixel_light();
  apply_tonemap();
  std::fprintf(stderr, "launcher: software renderer - post effects, shadows, MSAA and HDR are off for this session\n");
}

/* the game window picks up a changed value at once where it can */
void apply_option(const OptDef& o) {
  if (!o.key) return;
  if (!std::strcmp(o.key, "video.shadow_quality")) pso_gfx_request_shadow_quality(opt_value(o));
  if (!std::strncmp(o.key, "video.tonemap", 13)) apply_tonemap();
  if (!std::strncmp(o.key, "video.dof", 9)) apply_dof();
  if (!std::strncmp(o.key, "video.bloom", 11)) apply_bloom();
  if (!std::strcmp(o.key, "video.ambient_occlusion")) apply_ao();
  if (!std::strcmp(o.key, "video.contact_shadows")) apply_contact_shadows();
  if (!std::strcmp(o.key, "video.scene_bounce")) apply_scene_bounce();
  if (!std::strncmp(o.key, "video.sun_shadow", 16)) apply_sun_shadows();
  if (!std::strcmp(o.key, "video.light_shadow_quality")) apply_light_shadow_quality();
  if (!std::strcmp(o.key, "video.per_pixel_light")) apply_per_pixel_light();
  if (!std::strcmp(o.key, "video.float_scene")) { apply_bloom(); apply_tonemap(); }   /* they need it */
  if (std::strcmp(o.key, "video.vsync") == 0) aurora_enable_vsync(opt_value(o) != 0);
  else if (std::strcmp(o.key, "video.internal_scale") == 0) VISetFrameBufferScale(internal_scale(opt_value(o)));
  else if (L.overlay && std::strcmp(o.key, "video.widescreen") == 0) aurora_pso_set_widescreen(opt_value(o) != 0);
  if (std::find(L.live_changed.begin(), L.live_changed.end(), o.key) == L.live_changed.end()) L.live_changed.emplace_back(o.key);
  if (L.overlay) {
    const bool hostLive = !std::strcmp(o.key,"audio.master_volume") || !std::strcmp(o.key,"audio.mute_in_background") ||
        !std::strcmp(o.key,"video.show_stats") || !std::strcmp(o.key,"video.unlock_fps") ||
        !std::strcmp(o.key,"video.hd_card_art") || !std::strcmp(o.key,"gameplay.faster_com") ||
        !std::strcmp(o.key,"gameplay.skip_intro") ||
        !std::strcmp(o.key,"gameplay.dressing_room") || !std::strcmp(o.key,"gameplay.battle_character") || !std::strcmp(o.key,"gameplay.disable_censor") ||
        !std::strcmp(o.key,"input.rumble");
    if (g_live_option && hostLive) { const auto value = std::to_string(opt_value(o)); g_live_option(o.key, value.c_str()); }
  }
}

void show_tab(int t);

/* Options > Audio > Voice Chat Settings...: the shared Voice Chat panel in a window over Options (voice_panel.cpp) */
void refresh_voice(bool force) {
  if (!L.doc) return;
  if (auto* m = L.doc->GetElementById("voice-modal")) m->SetClass("hidden", !L.voice_open);
  if (!L.voice_open) return;
  std::string rml = voice_panel::rml();
  if (!force && rml == L.voice_rml) return;
  L.voice_rml = rml;
  if (auto* panel = L.doc->GetElementById("voice-panel")) panel->SetInnerRML(rml);
  if (auto* box = L.doc->GetElementById("voice-box")) i18n::translate_tree(box);
}
bool voice_click(const std::string& id) {
  if (id == "btn-voice-close") {
    L.voice_open = false;
    voice_panel::closed();
    refresh_voice(true);
    return true;
  }
  if (!L.voice_open) return false;
  if (voice_panel::click(id)) refresh_voice(true);
  return true;   /* the window is modal: nothing else reacts while it is open */
}

void refresh_options() {
  if (!L.doc) return;
  build_opt_table();
  for (size_t i = 0; i < g_opts.size(); i++) {
    const OptDef& o = g_opts[i];
    if (o.kind == OK::Header || o.kind == OK::Note) continue;
    const bool enabled = option_enabled(o);
    const std::string control = "o-" + std::to_string(i);
    if (auto* row = L.doc->GetElementById("orow-" + std::to_string(i))) row->SetClass("option-disabled", !enabled);
    const auto setEnabled = [&](const std::string& id) {
      if (auto* e = L.doc->GetElementById(id)) {
        // RmlUi's <button> is a generic element, so set its visual state explicitly as well
        // as the attribute used by controller navigation.
        e->SetPseudoClass("disabled", !enabled);
        if (enabled) e->RemoveAttribute("disabled");
        else e->SetAttribute("disabled", "disabled");
      }
    };
    if (o.kind == OK::Step) {
      setEnabled(control + "-dec");
      setEnabled(control + "-inc");
    } else setEnabled(control);
    if (o.panel && o.kind != OK::Foldout)
      if (auto* row = L.doc->GetElementById("orow-" + std::to_string(i))) row->SetClass("hidden", !g_panelOpen[o.panel]);
    const std::string id = o.kind == OK::Step ? "o-" + std::to_string(i) + "-v" : "o-" + std::to_string(i);
    if (auto* e = L.doc->GetElementById(id)) {
      if (o.kind == OK::Checkbox) {
        const bool checked = opt_value(o) != 0;
        if (checked != e->HasAttribute("checked")) {
          if (checked) e->SetAttribute("checked", "checked");
          else e->RemoveAttribute("checked");
        }
      } else e->SetInnerRML(opt_text(o));
    }
  }

}

/* the Enhance tab's section on show */
void show_sub(int s) {
  if (s < 0 || s >= static_cast<int>(g_subNames.size())) s = 0;
  g_sub = s;
  if (!L.doc) return;
  for (int k = 0; k < static_cast<int>(g_subNames.size()); k++) {
    if (auto* e = L.doc->GetElementById("esub-" + std::to_string(k))) e->SetClass("hidden", k != s);
    if (auto* e = L.doc->GetElementById("esub-btn-" + std::to_string(k))) e->SetClass("sel", k == s);
  }
}

/* the table-driven tabs' rows, built once */
void build_option_rows() {
  build_opt_table();
  std::string tabs[4];
  std::vector<std::string> subs(g_subNames.size());
  for (size_t i = 0; i < g_opts.size(); i++) {
    const OptDef& o = g_opts[i];
    std::string& r = o.tab == 0 && !subs.empty() ? subs[static_cast<size_t>(o.sub)] : tabs[o.tab];
    const std::string n = std::to_string(i);
    if (o.kind == OK::Header) {
      if (o.tab != 0) r += "<div class=\"osub\">" + std::string(o.label) + "</div>";   /* Enhance: a sub-tab button instead */
      continue;
    }
    if (o.kind == OK::Note) { r += "<div class=\"onote\">" + std::string(o.label) + "</div>"; continue; }
    if (o.kind == OK::VoiceSettings) {
      r += "<div class=\"orow\" id=\"orow-"+n+"\"><button class=\"obtn\" style=\"width:86vh\" id=\"o-"+n+"\">Voice Chat Settings...</button></div>";
      continue;
    }
    if (o.kind == OK::OpenSnapshots) {
      r += "<div class=\"orow\" id=\"orow-"+n+"\"><button class=\"obtn\" style=\"width:86vh\" id=\"o-"+n+"\">Open Snapshots Folder</button></div>";
      continue;
    }
    if (o.kind == OK::Servers) {
      r += "<div class=\"orow\" id=\"orow-"+n+"\"><button class=\"obtn\" style=\"width:86vh\" id=\"o-"+n+"\">Servers...</button></div>";
      continue;
    }
    std::string label = o.label;
    if (o.soon) label += " <span style=\"font-size:1.6vh\">(coming soon)</span>";
    r += "<div class=\"orow" + std::string(o.panel && o.kind != OK::Foldout ? " opanel" : "") + "\" id=\"orow-" + n + "\"><span class=\"olabel" +
         std::string(o.soon ? " soon" : "") + "\">" + label + "</span>";
    if (o.kind == OK::Checkbox)
      r += "<input type=\"checkbox\" class=\"ocheck\" id=\"o-" + n + "\"/>";
    else if (o.kind == OK::Step)
      r += "<button class=\"ostep short-button\" id=\"o-" + n + "-dec\">-</button><span class=\"oval\" id=\"o-" + n + "-v\"></span>" +
           "<button class=\"ostep short-button\" id=\"o-" + n + "-inc\">+</button>";
    else
      r += "<button class=\"obtn\" id=\"o-" + n + "\"></button>";
    r += "</div>";
  }
  if (!subs.empty()) {
    // One row of sub-tab buttons (a single stop for the pad's up/down, left/right moves along it), then a block
    // per section; only the chosen block is shown.
    tabs[0] = "<div class=\"orow esubs\" id=\"orow-esub\">";
    for (size_t k = 0; k < subs.size(); k++)
      tabs[0] += "<button class=\"tab subtab\" id=\"esub-btn-" + std::to_string(k) + "\">" + g_subNames[k] + "</button>";
    tabs[0] += "</div>";
    for (size_t k = 0; k < subs.size(); k++) tabs[0] += "<div id=\"esub-" + std::to_string(k) + "\">" + subs[k] + "</div>";
  }
  if (auto* e = L.doc->GetElementById("tab-enhance")) e->SetInnerRML(tabs[0]);
  show_sub(g_sub);
  if (auto* e = L.doc->GetElementById("tab-video")) e->SetInnerRML(tabs[1]);
  if (auto* e = L.doc->GetElementById("tab-audio")) e->SetInnerRML(tabs[2]);
  if (auto* e = L.doc->GetElementById("tab-misc")) e->SetInnerRML(tabs[3]);
}

void show_tab(int t) {
  g_tab = t;
  if (!L.doc) return;
  const char* ids[] = {"tab-enhance", "tab-video", "tab-audio", "tab-misc"};
  const char* btn[] = {"tab-btn-enhance", "tab-btn-video", "tab-btn-audio", "tab-btn-misc"};
  for (int i = 0; i < 4; i++) {
    if (auto* e = L.doc->GetElementById(ids[i])) e->SetClass("hidden", i != t);
    if (auto* e = L.doc->GetElementById(btn[i])) e->SetClass("sel", i == t);
  }
}

/* a click on an option row's control; true when it was one */
void options_message(const char* text);
bool option_click(const std::string& id, void (*after)()) {
  if (id.rfind("esub-btn-", 0) == 0) { show_sub(std::atoi(id.c_str() + 9)); return true; }
  if (id.rfind("o-", 0) != 0) return false;
  build_opt_table();
  const size_t i = static_cast<size_t>(std::atoi(id.c_str() + 2));
  if (i >= g_opts.size()) return true;
  const OptDef& o = g_opts[i];
  if (!option_enabled(o)) return true;
  switch (o.kind) {
  case OK::DumpTextures:
    aurora_pso_set_dump_textures(!aurora_pso_get_dump_textures());
    return true; // Session state only: never enters the INI or a config draft.
  case OK::VoiceSettings:
    L.voice_open = true;
    refresh_voice(true);
    return true; // a window over Options: its own settings save immediately
  case OK::OpenSnapshots:
    if(!pso_snapshot_open_folder())options_message("Could not open the snapshots folder.");
    return true; // OS action only: no setting/draft/save mutation.
  case OK::Servers:
    /* The Servers page saves the whole settings file, so Options must not hold a draft: its changes are already
     * written (kept, as Save does); a Reset draft must be saved or cancelled first. */
    if (L.options_pending) { options_message("Save or cancel the reset first, then open Servers."); return true; }
    if (!options_commit()) return true;
    L.servers_from_options = true;
    servers_open();
    return true;
  case OK::Checkbox: return false; // RmlUi toggles checked and dispatches change.
  case OK::Foldout: g_panelOpen[o.panel] = !g_panelOpen[o.panel]; return true;
  case OK::PanelReset:
    for (const auto& row : g_opts) {
      if (row.panel == o.panel && (row.kind == OK::Step || row.kind == OK::Cycle)) {
        pso_cfg_set_int(row.key, row.def);
        apply_option(row);
      }
    }
    launcher_cfg_save();
    return true;
  case OK::LightPreset: {
    const int now = light_preset(), next = now >= 3 ? (now == 3 ? 0 : 1) : now + 1;   /* Custom goes on to Low */
    for (int k = 0; k < (next == 0 ? kLightToggles : kLightToggles + 1); ++k) pso_cfg_set_int(kLightKeys[k], kLightPresets[next][k]);
    launcher_cfg_save();
    for (const auto& row : g_opts)
      for (int k = 0; k < kLightToggles + 1; ++k)
        if (row.key && !std::strcmp(row.key, kLightKeys[k])) apply_option(row);
    return true;
  }
  case OK::Toggle: pso_cfg_set_int(o.key, opt_value(o) ? 0 : 1); break;
  case OK::Cycle: {
    const int n = static_cast<int>(o.names.size());
    pso_cfg_set_int(o.key, (opt_value(o) + 1) % n);
    break;
  }
  case OK::Step: {
    const bool inc = id.size() > 4 && id.compare(id.size() - 4, 4, "-inc") == 0;
    int v = opt_value(o) + (inc ? o.step : -o.step);
    if (v < o.vmin) v = o.vmin;
    if (v > o.vmax) v = o.vmax;
    pso_cfg_set_int(o.key, v);
    break;
  }
  case OK::Fullscreen:
    pso_cfg_set_int("video.fullscreen", pso_cfg_get_int("video.fullscreen", 0) ? 0 : 1);
    after();
    break;
  case OK::WinSize: {
    const Res r = kRes[(res_index() + 1) % kResCount];
    pso_cfg_set_int("video.width", r.w);
    pso_cfg_set_int("video.height", r.h);
    after();
    break;
  }
  default: return true;
  }
  launcher_cfg_save();
  apply_option(o);
  return true;
}

void options_message(const char* text) {
  if (L.doc)
    if (auto* e = L.doc->GetElementById("options-hint")) e->SetInnerRML(text);
}

/* Servers Save: validate first, then persist the DNS setting and explicit favorites. */
/* Leaving the Servers page (Save and Return, Cancel): inside the game back to the in-game menu; in the launcher back
 * to Options > Misc when it was opened from there, else to the main page. */
void servers_leave() {
  const bool from_options = L.servers_from_options;
  L.servers_from_options = false;
  if (L.overlay) { L.done = true; return; }
  if (from_options) { options_snapshot();show_page(Page::Options);show_tab(3);refresh_options();options_message(""); return; }
  show_page(Page::Main);
}

bool servers_commit() {
  /* One address field (opt-dns), saved by its kind: an IPv4 address is the DNS server the game asks for its host names
   * (network.dns, as before; network.server cleared); a domain name - e.g. a DynDNS name that follows a home server's
   * changing IP - is the server itself (network.server: every game host name goes to it, looked up again at each
   * connection, net_dns.c; network.dns cleared); empty clears both. Unchanged text keeps both keys as they were, so a
   * hand-made override survives a Save that only touched favorites. */
  std::string dns = pso_cfg_get("network.dns", ""), server = pso_cfg_get("network.server", "");
  const std::string address = server_field("opt-dns");
  if (!valid_server_address(address)) {
    servers_message("Server address must be an IPv4 address like 192.168.1.10 or a domain name like myserver.example.org (or empty).");
    return false;
  }
  if (address != g_servers_loaded) {
    if (address.empty()) { dns.clear(); server.clear(); }
    else if (valid_ipv4(address)) { dns = address; server.clear(); }
    else { server = address; dns.clear(); }
  }
  const bool serverField = true;   /* network.server is always written now */
  // Save typed editor changes as well, so Save and Return cannot silently discard a nickname.
  if((!server_field("favorite-address").empty()||!server_field("favorite-name").empty())&&!favorite_add())return false;
  std::vector<std::string> keys={"network.dns","network.favorite_count"};
  if(serverField)keys.emplace_back("network.server");
  for(size_t i=1;i<=g_favorites.size();++i)keys.push_back("network.favorite"+std::to_string(i));
  int needed=0;for(const auto& key:keys)if(!pso_cfg_get(key.c_str(),nullptr))++needed;
  if(g_pso_cfg_n+needed>PSO_CFG_MAX_ENTRIES){servers_message("Settings file is full. Favorites could not be saved.");return false;}
  const std::vector<PsoCfgEntry> previous(g_pso_cfg,g_pso_cfg+g_pso_cfg_n);
  pso_cfg_set_int("network.favorite_count",int(g_favorites.size()));
  for(size_t i=0;i<kFavoriteMax;++i) {
    const auto key="network.favorite"+std::to_string(i+1);
    if(i<g_favorites.size())pso_cfg_set(key.c_str(),(g_favorites[i].address+"|"+g_favorites[i].name).c_str());
    else if(pso_cfg_get(key.c_str(),nullptr))pso_cfg_set(key.c_str(),"");
  }
  pso_cfg_set("network.dns", dns.c_str());
  if (serverField) pso_cfg_set("network.server", server.c_str());
  if(!launcher_cfg_save()) {
    std::copy(previous.begin(),previous.end(),g_pso_cfg);g_pso_cfg_n=int(previous.size());
    servers_message("Could not write settings. Check that the INI is writable, then try Save again.");return false;
  }
  if (L.overlay && g_live_option) {
    g_live_option("network.dns", dns.c_str());
    if (serverField) g_live_option("network.server", server.c_str());
  }
  return true;
}

/* Normal edits save immediately until Reset starts a draft. Save commits that
 * draft; Cancel restores the file and live values from when Options opened. */
std::string read_file(const std::string& path) {
  std::string s;
  if (FILE* f = std::fopen(path.c_str(), "rb")) {
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    std::fclose(f);
  }
  return s;
}
void options_snapshot() {
  g_dumpSnapshot=aurora_pso_get_dump_textures()!=0;
  L.options_pending = false;
  L.live_changed.clear();
  L.have_snapshot = !L.ini.empty();
  if (L.have_snapshot) L.snapshot = read_file(L.ini);
}
void options_cancel() {
  aurora_pso_set_dump_textures(g_dumpSnapshot);
  if (!L.have_snapshot) return;
  L.have_snapshot = false;
  const int w0 = pso_cfg_get_int("video.width", 0), h0 = pso_cfg_get_int("video.height", 0),
            fs0 = pso_cfg_get_int("video.fullscreen", 0);
  if (read_file(L.ini) != L.snapshot) {
    if (FILE* f = std::fopen(L.ini.c_str(), "wb")) {
      std::fwrite(L.snapshot.data(), 1, L.snapshot.size(), f);
      std::fclose(f);
    }
  }
  pso_cfg_load(L.ini.c_str());
  L.options_pending = false;
  apply_tonemap(); // Launcher edits also reach the renderer immediately; Cancel restores them.
  for (const auto& option : g_opts)
    if (option.key && std::find(L.live_changed.begin(), L.live_changed.end(), option.key) != L.live_changed.end()) apply_option(option);
  aurora_enable_vsync(pso_cfg_get_int("video.vsync", 0) != 0);
  VISetFrameBufferScale(internal_scale(pso_cfg_get_int("video.internal_scale", 0)));
  if (w0 != pso_cfg_get_int("video.width", 0) || h0 != pso_cfg_get_int("video.height", 0) ||
      fs0 != pso_cfg_get_int("video.fullscreen", 0))
    apply_window();
}

void options_reset_tab() {
  build_opt_table();
  if(g_tab==3)aurora_pso_set_dump_textures(0);
  L.options_pending = true;
  // Stage the whole tab before applying anything, including dependent and
  // collapsed effect settings, so each live update sees one coherent draft.
  // Enhance shows one section at a time: only the section on show is reset.
  const auto shown = [](const OptDef& o) { return o.tab == g_tab && (g_tab != 0 || o.sub == g_sub); };
  for (const auto& o : g_opts) {
    if (!shown(o)) continue;
    if (o.kind == OK::Fullscreen) pso_cfg_set_int("video.fullscreen", 0);
    else if (o.kind == OK::WinSize) {
      pso_cfg_set_int("video.width", kRes[2].w);
      pso_cfg_set_int("video.height", kRes[2].h);
    } else if (o.key && o.kind != OK::Foldout && o.kind != OK::PanelReset)
      pso_cfg_set_int(o.key, o.def);
  }
  for (const auto& o : g_opts)
    if (shown(o) && o.key && o.kind != OK::Foldout && o.kind != OK::PanelReset) apply_option(o);
  if (g_tab == 1) apply_window();
  refresh_options();
  options_message(g_tab == 0 ? "Defaults restored for this section. Save and Return to keep them, or Cancel to undo."
                             : "Defaults restored for this tab. Save and Return to keep them, or Cancel to undo.");
}

bool options_commit() {
  // Bypass the draft save guard only for an explicit Save and Return.
  if (!pso_cfg_save()) {
    options_message("Could not save settings. Check that the INI is writable, then try again.");
    return false;
  }
  L.options_pending = false;
  L.have_snapshot = false;
  return true;
}

std::string key_label(int sc) {
  if (sc <= 0) return "-";
  const char* n = SDL_GetScancodeName(static_cast<SDL_Scancode>(sc));
  return (n && n[0]) ? n : "?";
}

/* the key / gamepad button currently in effect for an input (the default when the ini has nothing) */
int current_key(int i) {
  const int sc = pso_cfg_get_int(key_name(i,L.player).c_str(), -1);
  if (sc >= 0 && !is_reserved_key(sc)) return sc;
  if (i == kTypingInput) return SDL_SCANCODE_SPACE;
  if (i == kSnapshotInput) return SDL_SCANCODE_F12;
  if (i == kVoiceInput) return SDL_SCANCODE_V;
  if (i == kFpvInput) return SDL_SCANCODE_TAB;
  if (i == kMenuInput) return SDL_SCANCODE_ESCAPE;
  u32 n = 0;
  if (kInputs[i].axis < 0) {
    PADKeyButtonBinding* b = PADGetKeyButtonBindings(L.player, &n);
    for (u32 k = 0; b && k < n; k++)
      if (b[k].padButton == kInputs[i].pad) return b[k].scancode;
  } else {
    PADKeyAxisBinding* a = PADGetKeyAxisBindings(L.player, &n);
    for (u32 k = 0; a && k < n; k++)
      if (a[k].padAxis == kInputs[i].axis) return a[k].scancode;
  }
  return -1;
}

std::string current_pad(int i) {
  if (i == kTypingInput) return "-";
  if (i == kSnapshotInput || i == kVoiceInput || i == kFpvInput || i == kMenuInput) {
    /* own gamepad button (input.pad.SNAPSHOT / VOICE / FPV / MENU): none by default, except 1st Person View's right
     * stick and In-game Menu's Guide */
    const int b = i == kFpvInput ? pso_launcher_fpv_button() : i == kMenuInput ? pso_launcher_menu_button()
                : pso_cfg_get_int(pad_name(i, L.player).c_str(), -1);
    const char* n = b >= 0 ? PADGetNativeButtonName(static_cast<u32>(b)) : nullptr;
    return b >= 0 ? (n ? n : "?") : "-";
  }
  const int ax=pso_cfg_get_int(axis_name(i,L.player).c_str(),-1);
  const int nb = pso_cfg_get_int(pad_name(i,L.player).c_str(), -1);
  if(ax>=0) {
    const char* name=SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(ax));
    return std::string(name ? name : "axis")+(pso_cfg_get_int(sign_name(i,L.player).c_str(),1)<0 ? " -" : " +");
  }
  if (kInputs[i].axis >= 0) return ax==-2 ? "-" : "stick";
  if(nb==-2 && ax<0) return "-";
  if (nb >= 0) {
    const char* n = PADGetNativeButtonName(static_cast<u32>(nb));
    return n ? n : "?";
  }
  u32 n = 0;
  PADButtonMapping* m = PADGetButtonMappings(L.player, &n);
  if (!m) return "(no gamepad)";
  for (u32 k = 0; k < n; k++)
    if (m[k].padButton == kInputs[i].pad) {
      if (m[k].nativeButton == 0xFFFFFFFFu) return "trigger axis";
      const char* nm = PADGetNativeButtonName(m[k].nativeButton);
      return nm ? nm : "?";
    }
  return "-";
}

int mouse_sensitivity();
void refresh_controls() {
  if (!L.doc) return;
  auto* list = L.doc->GetElementById("control-list");
  if (!list) return;
  const int count=L.player ? kTypingInput : kInputCount;
  // Retain row elements during capture: removing the entire list resets its
  // scroll range before RmlUi lays out the replacement children.
  if(!L.doc->GetElementById("row-0") ||
     bool(L.doc->GetElementById("row-20"))!=!L.player) {
    std::string rows;
    for(int i=0;i<count;i++)
      rows+="<div class=\"row\" id=\"row-"+std::to_string(i)+"\"><span class=\"in\">"+
            kInputs[i].label+"</span><span class=\"bind\"></span><span class=\"bind\"></span></div>";
    list->SetInnerRML(rows);
  }
  for (int i = 0; i < count; i++) {
    std::string key = key_label(current_key(i));
    std::string pad = current_pad(i);
    if (L.capture == i) {
      key = "press a key...";
      pad = i != kTypingInput ? "or move gamepad..." : "";
    }
    auto* row=L.doc->GetElementById("row-"+std::to_string(i));
    row->GetChild(1)->SetInnerRML(key);
    row->GetChild(2)->SetInnerRML(pad);
  }
  if (auto* hint = L.doc->GetElementById("controls-hint"))
    hint->SetInnerRML(L.capture == kMenuInput ? "Press a key or gamepad button. Esc sets Esc."
                      : L.capture >= 0 ? "Press a key/button or move a stick. Esc cancels."
                                     : "Click an input to bind it. Clear removes this player's bindings.");
  for(int p=0;p<2;p++)
    if(auto* tab=L.doc->GetElementById(p ? "tab-player2" : "tab-player1")) tab->SetClass("sel",p==L.player);
  if(auto* device=L.doc->GetElementById("btn-controls-device")) {
    const char* name=PADGetName(L.player);
    std::string text="Gamepad: ";text+=name ? name : "None (keyboard only)";
    /* Device names come from SDL, not trusted RML markup. */
    std::string safe;
    for(char c:text) safe+= c=='&' ? "&amp;" : c=='<' ? "&lt;" : c=='>' ? "&gt;" : std::string(1,c);
    device->SetInnerRML(safe);
  }
  /* C-stick camera (PC feature, both players): the C-stick turns the field camera when no menu is open */
  if (auto* cam = L.doc->GetElementById("btn-cstick-camera"))
    cam->SetInnerRML(pso_cfg_get_int("input.cstick_camera", 1) ? "C-stick camera: On" : "C-stick camera: Off");
  /* Controller Rumble (host_gfx.c hostgfx_rumble): the game's rumble on the gamepad, both players */
  if (auto* rumble = L.doc->GetElementById("btn-rumble"))
    rumble->SetInnerRML(pso_cfg_get_int("input.rumble", 1) ? "Controller Rumble: On" : "Controller Rumble: Off");
  if (auto* value = L.doc->GetElementById("mouse-sens-value"))
    value->SetInnerRML(std::to_string(mouse_sensitivity()) + "%");
}

/* Mouse Sensitivity (the settings column of Controller Setup; in Options > Misc until 2026-11-20): how far the mouse
 * must move to step through menus, 0-100% in steps of 10 (0 = mouse movement off). Saved and applied at once. */
int mouse_sensitivity() { return std::clamp(pso_cfg_get_int("input.mouse_sensitivity", 100), 0, 100); }
bool mouse_sensitivity_click(const std::string& id) {
  if (id != "btn-mouse-less" && id != "btn-mouse-more") return false;
  const int value = std::clamp(mouse_sensitivity() + (id == "btn-mouse-more" ? 10 : -10), 0, 100);
  pso_cfg_set_int("input.mouse_sensitivity", value);
  launcher_cfg_save();
  pso_gfx_set_mouse_sensitivity(value);
  return true;
}

void set_text(const char* id, const std::string& text);
std::string html_escape(const std::string& s);
void nav_set(const std::string& id);
bool nav_in_use();

/* ---- saved input profiles: Controller Setup > Saved Profiles..., four slots kept in the ini as [profile1] ..
 * [profile4]. A profile holds both players' keyboard and gamepad bindings, each player's Gamepad choice and the
 * C-stick camera switch:
 *   saved=2026-11-09 14:22             when it was saved (an empty slot has no section)
 *   player1=A=27,,,;B=...              per input in kInputs order: key, pad, axis, sign (the [input] / [input2]
 *   player2=...                        values; empty = the default)
 *   device1=controller                 [input] device / device.guid / device.serial (auto, none or controller),
 *   device1.guid=... device1.serial=...  device1.name is the gamepad's name for the list
 *   cstick_camera=1
 * Loading writes them back to [input] / [input2] and reloads the port preferences, so a saved gamepad is taken
 * again at once when it is plugged in, or as soon as it is. ---- */
constexpr int kProfileSlots = 4;
constexpr int kProfileKeys = 12;                 /* keys one profile adds to the ini */

std::string profile_key(int slot, const std::string& field) { return "profile" + std::to_string(slot + 1) + "." + field; }
bool profile_used(int slot) {
  const char* v = pso_cfg_get(profile_key(slot, "saved").c_str(), nullptr);
  return v && v[0];
}
std::string binding_key(int field, int input, int player) {
  return field == 0 ? key_name(input, player) : field == 1 ? pad_name(input, player)
       : field == 2 ? axis_name(input, player) : sign_name(input, player);
}
std::string profile_bindings(int player) {
  std::string out;
  for (int i = 0; i < kInputCount; i++) {
    if (i) out += ';';
    out += kInputs[i].name;
    for (int f = 0; f < 4; f++) {
      out += f ? ',' : '=';
      out += pso_cfg_get(binding_key(f, i, player).c_str(), "");
    }
  }
  return out;
}
bool plain_number(const std::string& s) {   /* "", "-2", "27"; anything else (a hand-edited ini) is left out */
  if (s.size() > 6) return false;
  for (size_t i = !s.empty() && s[0] == '-' ? 1 : 0; i < s.size(); i++)
    if (s[i] < '0' || s[i] > '9') return false;
  return true;
}
void profile_restore_bindings(int player, const std::string& line) {
  for (int i = 0; i < kInputCount; i++)       /* inputs the profile does not name go back to their defaults */
    for (int f = 0; f < 4; f++) pso_cfg_set(binding_key(f, i, player).c_str(), "");
  size_t at = 0;
  while (at < line.size()) {
    size_t end = line.find(';', at);
    if (end == std::string::npos) end = line.size();
    const std::string item = line.substr(at, end - at);
    at = end + 1;
    const size_t eq = item.find('=');
    if (eq == std::string::npos) continue;
    int input = -1;
    for (int i = 0; i < kInputCount; i++)
      if (item.compare(0, eq, kInputs[i].name) == 0) input = i;
    if (input < 0) continue;
    size_t p = eq + 1;
    for (int f = 0; f < 4; f++) {
      const size_t q = item.find(',', p);
      const std::string v = item.substr(p, q == std::string::npos ? std::string::npos : q - p);
      if (plain_number(v)) pso_cfg_set(binding_key(f, input, player).c_str(), v.c_str());
      if (q == std::string::npos) break;
      p = q + 1;
    }
  }
}
std::string one_line(const char* s) {
  std::string o = s ? s : "";
  for (char& c : o)
    if (c == '\r' || c == '\n') c = ' ';
  return o;
}

/* 0 saved, 1 the ini table is full, 2 the file could not be written */
int profile_save(int slot) {
  int missing = 0;                             /* the ini table is fixed-size: never write half a profile */
  const char* fields[] = {"saved", "player1", "player2", "device1", "device1.guid", "device1.serial", "device1.name",
                          "device2", "device2.guid", "device2.serial", "device2.name", "cstick_camera"};
  static_assert(sizeof fields / sizeof fields[0] == kProfileKeys, "profile key count");
  for (const char* f : fields) missing += pso_cfg_get(profile_key(slot, f).c_str(), nullptr) ? 0 : 1;
  if (g_pso_cfg_n + missing > PSO_CFG_MAX_ENTRIES) return 1;
  for (int p = 0; p < 2; p++) {
    const std::string pre = input_prefix(p), n = std::to_string(p + 1);
    const char* device = pso_cfg_get((pre + "device").c_str(), "");
    const bool pad = !std::strcmp(device, "controller");
    pso_cfg_set(profile_key(slot, "player" + n).c_str(), profile_bindings(p).c_str());
    pso_cfg_set(profile_key(slot, "device" + n).c_str(), pad ? "controller" : !std::strcmp(device, "none") ? "none" : "auto");
    pso_cfg_set(profile_key(slot, "device" + n + ".guid").c_str(), pad ? pso_cfg_get((pre + "device.guid").c_str(), "") : "");
    pso_cfg_set(profile_key(slot, "device" + n + ".serial").c_str(), pad ? pso_cfg_get((pre + "device.serial").c_str(), "") : "");
    std::string name = one_line(PADGetName(p));
    if (name.empty() && pad) name = pso_cfg_get(profile_key(slot, "device" + n + ".name").c_str(), "");
    pso_cfg_set(profile_key(slot, "device" + n + ".name").c_str(), name.c_str());
  }
  pso_cfg_set(profile_key(slot, "cstick_camera").c_str(), pso_cfg_get_int("input.cstick_camera", 1) ? "1" : "0");
  char when[32] = "saved";
  const std::time_t now = std::time(nullptr);
  if (const std::tm* t = std::localtime(&now)) std::strftime(when, sizeof when, "%Y-%m-%d %H:%M", t);
  pso_cfg_set(profile_key(slot, "saved").c_str(), when);
  return launcher_cfg_save() ? 0 : 2;
}
std::string profile_save_note(int slot) {
  const int r = profile_save(slot);
  return r == 0 ? "Saved profile " + std::to_string(slot + 1) + "."
       : r == 1 ? "Settings file is full. The profile could not be saved."
       : "Could not save settings. Check that the INI is writable, then try again.";
}

bool profile_load(int slot) {
  if (!profile_used(slot)) return false;
  for (int p = 0; p < 2; p++) {
    const std::string pre = input_prefix(p), n = std::to_string(p + 1);
    profile_restore_bindings(p, pso_cfg_get(profile_key(slot, "player" + n).c_str(), ""));
    std::string device = pso_cfg_get(profile_key(slot, "device" + n).c_str(), "auto");
    const std::string guid = pso_cfg_get(profile_key(slot, "device" + n + ".guid").c_str(), "");
    if (device != "none" && (device != "controller" || guid.empty())) device = "auto";
    pso_cfg_set((pre + "device").c_str(), device.c_str());
    pso_cfg_set((pre + "device.guid").c_str(), device == "controller" ? guid.c_str() : "");
    pso_cfg_set((pre + "device.serial").c_str(),
                device == "controller" ? pso_cfg_get(profile_key(slot, "device" + n + ".serial").c_str(), "") : "");
  }
  pso_cfg_set("input.cstick_camera", pso_cfg_get_int(profile_key(slot, "cstick_camera").c_str(), 1) ? "1" : "0");
  const bool saved = launcher_cfg_save() != 0;
  PADReloadPortPreferences();                  /* reads input.device* back through load_port_preference */
  g_devices_dirty = true;
  g_input_dirty = true;
  pso_launcher_apply_input();
  if (L.overlay && g_live_option) g_live_option("input.cstick_camera", pso_cfg_get("input.cstick_camera", "1"));
  return saved;
}

bool profile_delete(int slot) {
  pso_cfg_remove_prefix(profile_key(slot, "").c_str());
  return launcher_cfg_save() != 0;
}

void refresh_profiles() {
  if (!L.doc) return;
  if (auto* m = L.doc->GetElementById("profiles-modal")) m->SetClass("hidden", !L.profiles_open);
  if (!L.profiles_open) return;
  std::string rows;
  for (int s = 0; s < kProfileSlots; s++) {
    const std::string n = std::to_string(s + 1);
    const bool used = profile_used(s);
    rows += "<div class=\"profile-row\" id=\"profile-row-" + n + "\"><div class=\"profile-text\">";
    rows += "<div class=\"profile-name\">Profile " + n + "</div>";
    if (!used) rows += "<div class=\"profile-detail\">Empty</div>";
    else {
      rows += "<div class=\"profile-detail\">Saved on " +
              html_escape(pso_cfg_get(profile_key(s, "saved").c_str(), "")) + "</div>";
      for (int p = 1; p <= 2; p++) {
        const std::string d = "device" + std::to_string(p);
        const std::string device = pso_cfg_get(profile_key(s, d).c_str(), "auto");
        const std::string name = pso_cfg_get(profile_key(s, d + ".name").c_str(), "");
        rows += "<div class=\"profile-detail\"><span>Player " + std::to_string(p) + ":</span> ";
        if (device == "controller" && !name.empty()) rows += "<span class=\"profile-device notr\">" + html_escape(name) + "</span>";
        else rows += std::string("<span class=\"profile-device\">") + (device == "controller" ? "Saved gamepad" : device == "none" ?
                     "None (keyboard only)" : "Auto") + "</span>";
        rows += "</div>";
      }
      rows += std::string("<div class=\"profile-detail\">") +
              (pso_cfg_get_int(profile_key(s, "cstick_camera").c_str(), 1) ? "C-stick camera: On" : "C-stick camera: Off") +
              "</div>";
    }
    rows += "</div><div class=\"profile-actions\">";
    if (L.profile_ask / 2 == s && L.profile_ask >= 0) {
      const bool del = L.profile_ask % 2;
      rows += std::string("<div class=\"profile-ask\">") + (del ? "Delete this profile?" : "Replace this profile?") + "</div>";
      rows += std::string("<button class=\"obtn\" id=\"profile-yes-") + n + "\">" + (del ? "Delete" : "Replace") + "</button>";
      rows += "<button class=\"obtn\" id=\"profile-no-" + n + "\">Cancel</button>";
    } else {
      const std::string off = used ? "\"" : " off\" disabled=\"disabled\"";   /* an empty slot: Load / Delete greyed */
      rows += "<button class=\"obtn" + off + " id=\"profile-load-" + n + "\">Load</button>";
      rows += "<button class=\"obtn\" id=\"profile-save-" + n + "\">Save</button>";
      rows += "<button class=\"obtn" + off + " id=\"profile-delete-" + n + "\">Delete</button>";
    }
    rows += "</div></div>";
  }
  if (auto* list = L.doc->GetElementById("profiles-list")) list->SetInnerRML(rows);
  if (auto* hint = L.doc->GetElementById("profiles-hint")) hint->SetInnerRML(html_escape(L.profile_note));
}

/* the Saved Profiles window's buttons; true when id was one of them */
bool profile_click(const std::string& id) {
  auto slot_of = [&](const char* prefix) {
    const size_t len = std::strlen(prefix);
    if (id.compare(0, len, prefix) != 0) return -1;
    const int s = std::atoi(id.c_str() + len) - 1;
    return s >= 0 && s < kProfileSlots ? s : -1;
  };
  auto focus = [](const std::string& target) { if (nav_in_use()) nav_set(target); };
  const std::string fail = "Could not save settings. Check that the INI is writable, then try again.";
  int s;
  if (id == "btn-controls-profiles") {
    L.capture = -1;
    g_capture_key = -1;
    L.profiles_open = true;
    L.profile_ask = -1;
    L.profile_note = "";
    refresh_profiles();
    focus("profile-save-1");
  } else if (id == "btn-profiles-close") {
    L.profiles_open = false;
    L.profile_ask = -1;
    refresh_profiles();
    focus("btn-controls-profiles");
  } else if (!L.profiles_open) {
    return false;
  } else if ((s = slot_of("profile-load-")) >= 0) {
    if (!profile_used(s)) return true;
    L.profile_note = profile_load(s) ? "Loaded profile " + std::to_string(s + 1) + "." : fail;
    refresh_profiles();
    refresh_controls();
  } else if ((s = slot_of("profile-save-")) >= 0) {
    if (profile_used(s)) {
      L.profile_ask = s * 2;
      L.profile_note = "";
      refresh_profiles();
      focus("profile-no-" + std::to_string(s + 1));
      return true;
    }
    L.profile_note = profile_save_note(s);
    refresh_profiles();
  } else if ((s = slot_of("profile-delete-")) >= 0) {
    if (!profile_used(s)) return true;
    L.profile_ask = s * 2 + 1;
    L.profile_note = "";
    refresh_profiles();
    focus("profile-no-" + std::to_string(s + 1));
  } else if ((s = slot_of("profile-yes-")) >= 0) {
    if (L.profile_ask / 2 != s || L.profile_ask < 0) return true;
    const bool del = L.profile_ask % 2;
    L.profile_ask = -1;
    if (del) L.profile_note = profile_delete(s) ? "Deleted profile " + std::to_string(s + 1) + "." : fail;
    else L.profile_note = profile_save_note(s);
    refresh_profiles();
    focus("profile-save-" + std::to_string(s + 1));   /* a deleted slot's Load / Delete are disabled */
  } else if ((s = slot_of("profile-no-")) >= 0) {
    const bool del = L.profile_ask % 2 != 0;
    L.profile_ask = -1;
    refresh_profiles();
    focus((del ? "profile-delete-" : "profile-save-") + std::to_string(s + 1));
  } else {
    return false;
  }
  return true;
}

/* ---- language ([general] language): the picker in the top-right corner; text is translated per frame
 * (lang_frame -> i18n::translate_tree), so pages keep building English and a switch relabels at once. ---- */
Rml::EventListener* g_click_listener;
void lang_init() {
  const char* v = pso_lang_normalize(pso_cfg_get("general.language", ""));
  if (!v) {                          /* first run (or a hand-edited value): the OS language */
    v = pso_lang_detect_os();
    pso_cfg_set("general.language", v);
    if (g_pso_cfg_path[0]) pso_cfg_save();
  }
  i18n::set_language(v);
  i18n::load_fonts(L.dir);
}
void lang_frame() {
  if (!L.doc) return;
  if (auto* b = L.doc->GetElementById("lang-cycle")) {   /* the one picker button shows the current code */
    std::string up = i18n::language();
    for (char& ch : up) ch = static_cast<char>(ch - 32);
    if (b->GetInnerRML() != up) b->SetInnerRML(up);
  }
  i18n::translate_tree(L.doc);
}
void lang_picker_build() {   /* one button, top-right: each click moves to the next of EN ES DE FR JA */
  if (!L.doc || L.overlay || L.doc->GetElementById("lang-picker")) return;
  Rml::ElementPtr div = L.doc->CreateElement("div");
  div->SetId("lang-picker");
  div->SetClass("notr", true);
  div->SetAttribute("style", "position: absolute; top: 1.5vh; right: 1.5vh;");
  div->SetInnerRML("<button class=\"tab short-button\" id=\"lang-cycle\" style=\"width: 7vh; margin: 0;\"></button>");
  Rml::Element* added = L.doc->AppendChild(std::move(div));
  if (added && g_click_listener) added->AddEventListener("click", g_click_listener);
}
void lang_choose(const char* code) {
  i18n::set_language(code);
  pso_cfg_set("general.language", i18n::language());
  launcher_cfg_save();
  lang_frame();
}

class ClickListener : public Rml::EventListener {
 public:
  void ProcessEvent(Rml::Event& ev) override {
    Rml::Element* t = ev.GetTargetElement();
    while (t && t->GetId().empty()) t = t->GetParentNode();
    if (!t) return;
    const Rml::String id = t->GetId();
    if (id == "lang-cycle") {
      if (ev.GetType() == "click") {
        int i = 0;
        while (i < 5 && std::strcmp(i18n::kCodes[i], i18n::language())) i++;
        lang_choose(i18n::kCodes[(i + 1) % 5]);
      }
      return;
    }
    if (ev.GetType() == "change") {
      if (id.rfind("o-", 0) == 0) {
        const size_t i = static_cast<size_t>(std::atoi(id.c_str() + 2));
        if (i < g_opts.size() && g_opts[i].kind == OK::Checkbox) {
          const int value = t->HasAttribute("checked") ? 1 : 0;
          if (value != opt_value(g_opts[i])) {
            pso_cfg_set_int(g_opts[i].key, value);
            launcher_cfg_save(); // Pending only: card paths are latched by launcher_boot.
          }
        }
      }
      return;
    }
    if (std::getenv("PSO_LAUNCHER_DEBUG")) { std::fprintf(stderr, "  [launcher] click on #%s\n", id.c_str()); std::fflush(stderr); }
    if (id == "btn-build-cancel") { g_build_btn.cancel = true; return; }
    if (id == "btn-build-retry") { g_build_btn.retry = true; return; }
    if (id == "btn-build-back") { g_build_btn.back = true; return; }
    if (id == "btn-update-cancel") { g_upd.cancel = true; return; }
    if (id == "btn-update-back") { g_upd.back = true; return; }
    if (id == "btn-update") {         /* only while a newer release is known (a test may click it blindly) */
      if (!g_upd.tag.empty() && L.page == Page::Main) { L.update = true; L.done = true; }
      return;
    }
    if (id == "btn-start") {
      L.start = true;
      show_page(Page::Loading);   /* drawn for a few frames, then the launcher returns; it stays on screen until
                                     the game's first frame replaces it */
      L.loading = 3;
    }
    else if (id == "btn-source") {   /* the GPL source: the GitHub repository in the system browser */
      SDL_OpenURL("https://www.github.com/theanine3d/caelum");
    }
    else if (id == "btn-change-disc" && disc_picker) {
      if (const char* selected = disc_picker()) {
        L.disc = selected;
        /* Config state is module-local: retain the host's newly persisted selection
         * when Options or Controller Setup next save their own settings. */
        if (!L.ini.empty()) pso_cfg_load(L.ini.c_str());
        set_text("disc-path", html_escape(L.disc));
  if (auto* e = L.doc->GetElementById("disc-path")) e->SetClass("notr", true);
        refresh_background();
      }
    }
    else if (voice_click(id)) {}
    else if (id == "btn-controls") { show_page(Page::Controls); refresh_controls(); }
    else if (profile_click(id)) {}
    else if (L.profiles_open) {}       /* the Saved Profiles window is modal */
    else if (id == "btn-controls-back") {
      L.capture=-1;g_capture_key=-1;launcher_cfg_save();
      if(L.overlay)L.done=true;else show_page(Page::Main);
    }
    else if(id=="tab-player1" || id=="tab-player2") {
      L.capture=-1;g_capture_key=-1;L.player=id=="tab-player2" ? 1 : 0;refresh_controls();
    }
    else if (mouse_sensitivity_click(id)) { L.capture = -1; refresh_controls(); }
    else if (id == "btn-cstick-camera") {
      L.capture = -1;
      pso_cfg_set("input.cstick_camera", pso_cfg_get_int("input.cstick_camera", 1) ? "0" : "1");
      launcher_cfg_save();
      if (L.overlay && g_live_option) g_live_option("input.cstick_camera", pso_cfg_get("input.cstick_camera", "1"));
      refresh_controls();
    }
    else if (id == "btn-rumble") {
      L.capture = -1;
      pso_cfg_set("input.rumble", pso_cfg_get_int("input.rumble", 1) ? "0" : "1");
      launcher_cfg_save();
      if (L.overlay && g_live_option) g_live_option("input.rumble", pso_cfg_get("input.rumble", "1"));
      refresh_controls();
    }
    else if(id=="btn-controls-device") {
      L.capture=-1;
      int index=PADGetIndexForPort(L.player)+1;
      if((unsigned)index>=PADCount()) index=-1;
      if(index>=0 && PADGetIndexForPort(1-L.player)==index) {
        PADClearPort(1-L.player);
      }
      if(index>=0) PADSetPortForIndex(index,L.player);
      else PADClearPort(L.player);
      g_devices_dirty=true;g_input_dirty=true;
      pso_launcher_apply_input();launcher_cfg_save();refresh_controls();
    }
    else if (id == "btn-options") { options_snapshot(); show_page(Page::Options); show_tab(0); refresh_options(); options_message(""); }
    else if (id == "btn-options-reset") { options_reset_tab(); }
    else if (id == "btn-options-back") {
      if (options_commit()) { if (L.overlay) L.done = true; else show_page(Page::Main); }
    }
    else if (id == "btn-options-cancel") { options_cancel(); if (L.overlay) L.done = true; else show_page(Page::Main); }
    else if (id == "tab-btn-enhance") { show_tab(0); options_message(""); }
    else if (id == "tab-btn-video") { show_tab(1); options_message(""); }
    else if (id == "tab-btn-audio") { show_tab(2); options_message(""); }
    else if (id == "tab-btn-misc") { show_tab(3); options_message(""); }
    else if (id == "btn-mods") { testing_refresh(); try { caelum::mods::refresh();mods_refresh();mods_message("");show_page(Page::Mods); } catch(const std::exception& e){mods_message(e.what());show_page(Page::Mods);} }
    else if (id == "btn-mods-back") { g_mod_removing=-1;show_page(Page::Main); }
    else if (id == "btn-mods-testing") { g_mod_removing=-1;testing_refresh();show_page(Page::Testing); }
    else if (id == "btn-testing-toggle") {
      pso_cfg_set_int("mods.testing",pso_cfg_get_int("mods.testing",0)?0:1);
      if(!launcher_cfg_save())std::fprintf(stderr,"launcher: could not save Mod Testing mode to %s\n",g_pso_cfg_path);
      testing_refresh();
    }
    else if (id == "btn-testing-back") { testing_refresh();show_page(Page::Mods); }
    else if (id == "btn-mods-install") { g_mod_removing=-1;mods_message(caelum::mods::pick_install());mods_refresh(); }
    else if (id.rfind("mod-toggle-",0)==0) {
      auto& c=caelum::mods::catalog();size_t i=std::strtoul(id.c_str()+11,nullptr,10);std::string error;
      if(i<c.packs.size()) {
        const auto clash=c.packs[i]->enabled?std::vector<caelum::mods::Conflict>{}:c.conflicts(*c.packs[i]);
        if(!clash.empty()) {   /* a short line here; which pack and which files in the conflict window */
          error=caelum::mods::conflict_summary(c.packs[i]->name,clash,false);
          caelum::mods::show_conflicts(c.packs[i]->name,clash,false);
        }
        else c.set_enabled(i,!c.packs[i]->enabled,error);
      }
      mods_refresh();mods_message(error);
    }
    else if (id.rfind("mod-web-",0)==0) {   /* a modpack's website (mod.txt website=): the system's default browser */
      auto& c=caelum::mods::catalog();const size_t i=std::strtoul(id.c_str()+8,nullptr,10);
      if(i<c.packs.size()&&mod_web_url(c.packs[i]->website)&&!SDL_OpenURL(c.packs[i]->website.c_str()))
        mods_message("Could not open the website in a browser.");
    }
    else if (id.rfind("mod-remove-",0)==0) { g_mod_removing=std::atoi(id.c_str()+11);mods_refresh();mods_message(""); }
    else if (id.rfind("mod-keep-",0)==0) { g_mod_removing=-1;mods_refresh();mods_message(""); }
    else if (id.rfind("mod-delete-",0)==0) {
      auto& c=caelum::mods::catalog();size_t i=std::strtoul(id.c_str()+11,nullptr,10);std::string error,name;
      if(i<c.packs.size()){name=c.packs[i]->name;c.remove(i,error);}
      g_mod_removing=-1;mods_refresh();mods_message(error.empty()?"Removed "+name+".":error);
    }
    else if (id == "btn-servers") { servers_open(); }
    else if (id == "btn-servers-back") { if(servers_commit())servers_leave(); }
    else if (id == "btn-servers-cancel") { favorite_clear();servers_leave(); }
    else if (id == "btn-favorite-add") { favorite_add(); }
    else if (id == "btn-favorite-clear") { favorite_clear();servers_message(""); }
    else if (favorite_click(id)) {}
    else if (option_click(id, &apply_window)) { refresh_options(); options_message(""); }
    else if (id == "btn-controls-reset" || id=="btn-controls-clear") {
      const bool clear=id=="btn-controls-clear";
      L.capture=-1;
      for (int i = 0; i < kInputCount; i++) {
        pso_cfg_set(key_name(i,L.player).c_str(),clear ? "0" : "");
        pso_cfg_set(pad_name(i,L.player).c_str(),clear ? "-2" : "");
        pso_cfg_set(axis_name(i,L.player).c_str(),clear ? "-2" : "");
        pso_cfg_set(sign_name(i,L.player).c_str(),"");
      }
      launcher_cfg_save();
      PADRestoreDefaultMapping(L.player);
      g_input_dirty = true;
      pso_launcher_apply_input();
      refresh_controls();
    }
    else if (id == "btn-quit") { L.done = true; }
    else if (id.rfind("row-", 0) == 0) {
      g_capture_key=-1;
      L.capture = std::atoi(id.c_str() + 4);
      refresh_controls();
    }
    else if (id == "control-list") {
      /* the click was caught by the list itself: find the row under the pointer */
      const Rml::Vector2f at(ev.GetParameter<float>("mouse_x", -1.f), ev.GetParameter<float>("mouse_y", -1.f));
      for (int i = 0; i < t->GetNumChildren(); i++) {
        Rml::Element* row = t->GetChild(i);
        if (row && row->IsPointWithinElement(at)) {
          L.capture = i;
          g_capture_key=-1;
          refresh_controls();
          break;
        }
      }
    }
  }
};
ClickListener g_click;
const bool g_click_listener_set = (g_click_listener = &g_click, true);

/* Shared binding path for the launcher, in-game pages, and native integration checks. */
void bind_page_events() {
  if(auto* e=L.doc->GetElementById("mods-list"))e->AddEventListener("click",&g_click);
  if(auto* e=L.doc->GetElementById("servers-box")) e->AddEventListener("click",&g_click);
  if (auto* e = L.doc->GetElementById("opt-scroll")) { e->AddEventListener("click", &g_click); e->AddEventListener("change", &g_click); }
  if (auto* e = L.doc->GetElementById("profiles-box")) e->AddEventListener("click", &g_click);
  if (auto* e = L.doc->GetElementById("voice-box")) e->AddEventListener("click", &g_click);
  for (const char* id : {"btn-start", "btn-mods", "btn-mods-back", "btn-mods-install", "btn-mods-testing", "btn-testing-toggle", "btn-testing-back", "btn-servers", "btn-options", "btn-options-back", "btn-options-reset", "btn-options-cancel", "tab-btn-video", "tab-btn-audio",
                         "tab-btn-enhance", "tab-btn-misc", "btn-controls", "btn-controls-back", "btn-controls-reset", "btn-quit",
                         "btn-change-disc", "tab-player1", "tab-player2", "btn-controls-device", "btn-controls-clear", "btn-cstick-camera", "btn-rumble", "btn-source","btn-controls-profiles", "btn-mouse-less", "btn-mouse-more",
                         "btn-build-cancel", "btn-build-retry", "btn-build-back", "btn-update", "btn-update-cancel", "btn-update-back"})
    if (auto* e = L.doc->GetElementById(id)) e->AddEventListener("click", &g_click);
  if (auto* list = L.doc->GetElementById("control-list")) list->AddEventListener("click", &g_click);
}


bool load_font(const std::string& dir) {
  launcher_panel::register_decorator();
  /* Every UI font is registered under one family name, "Caelum", which launcher.rcss / overlay.rml ask for: the
   * shipped launcher/font.ttf (Noto Sans, SIL OFL) or a modder's replacement, else a system font - the stylesheets
   * never depend on a font's own family name (with Noto Sans shipped, "Segoe UI" in the stylesheet matched nothing,
   * 2026-11-23). */
  const std::string own = dir + "/font.ttf";
  if (Rml::LoadFontFace(own, "Caelum", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Auto, true)) return true;
  static const char* sys[] = {"C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf",
                              "C:/Windows/Fonts/tahoma.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
                              "/usr/share/fonts/noto/NotoSans-Regular.ttf",
                              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"};
  for (const char* p : sys)
    if (Rml::LoadFontFace(p, "Caelum", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Auto, true)) return true;
  return false;
}

void set_text(const char* id, const std::string& text) {
  if (auto* e = L.doc->GetElementById(id)) e->SetInnerRML(text);
}

std::string html_escape(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '&') o += "&amp;";
    else o += c;
  }
  return o;
}

/* set when a gamepad press started a capture: the button that did it must be let go before the next press counts */
bool g_native_wait = false;

void show_reserved_notice(int sc) {
  if (!L.doc) return;
  const char* n = SDL_GetScancodeName(static_cast<SDL_Scancode>(sc));
  std::string name = (n && n[0]) ? n : "That key";
  if (auto* t = L.doc->GetElementById("reserved-text"))
    t->SetInnerRML(html_escape(name) + " is reserved for emotes (Ctrl + key, Ctrl + Shift + key) and can't be assigned. "
                   "Press another key.");
  if (auto* m = L.doc->GetElementById("reserved-modal")) m->SetClass("hidden", false);
  L.warn_until = SDL_GetTicks() + 3500;
}

void poll_capture() {
  if (L.warn_until && SDL_GetTicks() >= L.warn_until) {
    L.warn_until = 0;
    if (L.doc)
      if (auto* m = L.doc->GetElementById("reserved-modal")) m->SetClass("hidden", true);
  }
  if (L.capture < 0) return;
  if (std::getenv("PSO_LAUNCHER_DEBUG")) { static int c; if (!(c++ % 30)) { std::fprintf(stderr, "  [launcher] capturing input %d\n", L.capture); std::fflush(stderr); } }
  int n = 0;
  const bool* keys = SDL_GetKeyboardState(&n);
  const int tapped=g_capture_key;g_capture_key=-1;
  static int last_native = -1;
  static bool reserved_was_down = false;
  if (keys) {
    if (!keys[SDL_SCANCODE_LCTRL] && !keys[SDL_SCANCODE_RCTRL] && !keys[SDL_SCANCODE_LSHIFT] && !keys[SDL_SCANCODE_RSHIFT])
      reserved_was_down = false;
    if (keys[SDL_SCANCODE_ESCAPE] || tapped==SDL_SCANCODE_ESCAPE) {
      if (L.capture == kMenuInput) {         /* Esc is this input's own default: binding it is the only way back */
        pso_cfg_set_int(key_name(L.capture,L.player).c_str(), SDL_SCANCODE_ESCAPE);
        launcher_cfg_save();
      }
      L.capture = -1;
      refresh_controls();
      return;
    }
    for (int sc = 4; sc < n; sc++) {        /* 0..3 are reserved scancodes */
      if (sc == SDL_SCANCODE_ESCAPE) continue;
      if (keys[sc] || tapped==sc) {
        if (is_reserved_key(sc)) {
          if (!reserved_was_down) show_reserved_notice(sc);   /* one notice per press; capture goes on */
          reserved_was_down = true;
          return;
        }
        pso_cfg_set_int(key_name(L.capture,L.player).c_str(), sc);
        L.capture = -1;
        launcher_cfg_save();
        refresh_controls();
        g_input_dirty = true;
        pso_launcher_apply_input();
        return;
      }
    }
  }
  const int nb = PADGetNativeButtonPressed(L.player);
  if (g_native_wait) {
    if (nb < 0) g_native_wait = false;
    last_native = nb;
    return;
  }
  if (nb >= 0 && nb != last_native && kInputs[L.capture].axis < 0 && L.capture != kTypingInput) {
    pso_cfg_set_int(pad_name(L.capture,L.player).c_str(), nb);
    pso_cfg_set_int(axis_name(L.capture,L.player).c_str(), -2);
    g_input_dirty=true;pso_launcher_apply_input();
    L.capture = -1;
    launcher_cfg_save();
    refresh_controls();
  }
  if(L.capture>=0 && physical_axis(L.capture)>=0) {
    PADSignedNativeAxis ax=PADGetNativeAxisPulled(L.player);
    if(ax.nativeAxis>=0) {
      const int input=L.capture;
      pso_cfg_set_int(axis_name(input,L.player).c_str(),ax.nativeAxis);
      pso_cfg_set_int(sign_name(input,L.player).c_str(),ax.sign);
      if(kInputs[input].axis<0) pso_cfg_set_int(pad_name(input,L.player).c_str(),-2);
      /* Aurora represents a full signed stick axis as two opposite mappings. */
      if(input>=12 && input<20) {
        int other=input^1;
        pso_cfg_set_int(axis_name(other,L.player).c_str(),ax.nativeAxis);
        pso_cfg_set_int(sign_name(other,L.player).c_str(),-ax.sign);
      }
      L.capture=-1;g_input_dirty=true;pso_launcher_apply_input();
      launcher_cfg_save();refresh_controls();
    }
  }
  last_native = nb;
}


/* ---- gamepad navigation: stick / D-pad move a highlight between the visible buttons, fields and rows (nearest one in
 * that direction), A clicks it, B goes back. Only the gamepad drives it - the keyboard's PAD bindings are switched off
 * for the read - so typing in a field or rebinding keys is not disturbed. A capture in the Controller Setup page owns
 * the pad while it waits for a button. ---------------------------------------------------------------------- */
struct Nav {
  std::string id;                   /* the highlighted element */
  Page page = Page::Main;
  bool armed = false;               /* true once every button was up (after a capture, or at start) */
  int dir = 0;                      /* 1 up, 2 down, 3 left, 4 right while held */
  Uint64 next_ms = 0;
  bool a_was = false, b_was = false;
  bool left_tab_was = false, right_tab_was = false;
  bool first = true;
};
Nav N;
bool nav_in_use() { return !N.id.empty(); }

bool nav_ok(Rml::Element* e) {
  return e && e->GetOffsetWidth() > 0 && e->GetOffsetHeight() > 0 && e->IsVisible(true) && !e->GetAttribute("disabled") &&
         !e->GetId().empty();
}

std::vector<Rml::Element*> nav_list() {
  Rml::ElementList all;
  std::vector<Rml::Element*> out;
  if (!L.doc) return out;
  L.doc->QuerySelectorAll(all, "button, input.field, input.ocheck, div.row");
  Rml::Element* modal = L.profiles_open ? L.doc->GetElementById("profiles-box")
                      : L.voice_open ? L.doc->GetElementById("voice-box") : nullptr;
  for (auto* e : all) {
    bool inside = !modal;                       /* the Saved Profiles window keeps the highlight in itself */
    for (auto* p = e; p && !inside; p = p->GetParentNode()) inside = p == modal;
    if (inside && nav_ok(e)) out.push_back(e);
  }
  return out;
}

const char* nav_default(Page p) {
  switch (p) {
  case Page::Options: return "tab-btn-enhance";
  case Page::Mods: return "btn-mods-install";
  case Page::Testing: return "btn-testing-toggle";
  case Page::Servers: return "opt-dns";
  case Page::Controls: return "row-0";
  case Page::Build: return "btn-build-cancel";
  case Page::Update: return "btn-update-cancel";
  default: return "btn-start";
  }
}

void nav_set(const std::string& id) {
  if (auto* old = L.doc->GetElementById(N.id)) old->SetClass("focus", false);
  N.id = id;
  if (auto* e = L.doc->GetElementById(id)) {
    e->SetClass("focus", true);
    e->ScrollIntoView(false);
  }
}

void nav_move(int dir) {
  auto list = nav_list();
  Rml::Element* cur = L.doc->GetElementById(N.id);
  if (!nav_ok(cur)) {
    if (!list.empty()) nav_set(list.front()->GetId());
    return;
  }
  if (auto* ctxf = L.doc->GetContext()) {
    Rml::Element* f = ctxf->GetFocusElement();
    if (f && f != L.doc) f->Blur();         /* leave a text field */
  }
  auto centre = [](Rml::Element* e) {
    const Rml::Vector2f o = e->GetAbsoluteOffset(Rml::BoxArea::Border);
    return Rml::Vector2f(o.x + e->GetOffsetWidth() * 0.5f, o.y + e->GetOffsetHeight() * 0.5f);
  };
  const Rml::Vector2f c = centre(cur);
  // The Servers page (user 2026-11-17): fixed rows - DNS address; each favorite's Use / Edit / Remove; the editor's two
  // fields; Add favorite / Clear; Save and Return / Cancel. Up/down go row to row (nearest across), left/right stay in
  // the row. Geometric navigation skipped Clear (Nickname -> Cancel) and sent Right on Add favorite up to DNS.
  auto servers_row = [](Rml::Element* e) -> std::string {
    const auto& id = e->GetId();
    if (id == "favorite-address" || id == "favorite-name") return "editor-fields";
    if (id == "btn-favorite-add" || id == "btn-favorite-clear") return "editor-buttons";
    if (id == "btn-servers-back" || id == "btn-servers-cancel") return "servers-buttons";
    if (id.rfind("favorite-", 0) == 0) return "favorite-" + id.substr(id.rfind('-') + 1);   /* favorite-Use-3 -> row 3 */
    return id;
  };
  if ((L.page == Page::Options && (dir == 1 || dir == 2)) || L.page == Page::Servers) {
    // DOM row order stays stable when the scroll viewport moves. Geometric
    // navigation can otherwise jump to offscreen rows above/below fixed tabs
    // and footer buttons. Treat horizontal controls as one vertical stop.
    std::vector<std::string> keys;
    std::vector<std::vector<Rml::Element*>> rows;
    int current = -1;
    for (auto* e : list) {
      std::string key = e->GetId();
      if (L.page == Page::Servers) key = servers_row(e);
      else for (auto* parent = e->GetParentNode(); parent && parent != L.doc; parent = parent->GetParentNode()) {
        const auto& id = parent->GetId();
        if (id == "options-tabs" || id == "options-buttons" || id.rfind("orow-", 0) == 0) { key = id; break; }
      }
      auto it = std::find(keys.begin(), keys.end(), key);
      const size_t index = static_cast<size_t>(it - keys.begin());
      if (it == keys.end()) { keys.push_back(key); rows.emplace_back(); }
      rows[index].push_back(e);
      if (e == cur) current = static_cast<int>(index);
    }
    if (current >= 0 && !rows.empty()) {
      if (dir == 3 || dir == 4) {   /* Servers: left / right inside the row, nothing past its ends */
        const auto& row = rows[static_cast<size_t>(current)];
        const size_t i = static_cast<size_t>(std::find(row.begin(), row.end(), cur) - row.begin());
        if (dir == 3 && i > 0) nav_set(row[i - 1]->GetId());
        else if (dir == 4 && i + 1 < row.size()) nav_set(row[i + 1]->GetId());
        return;
      }
      const int count = static_cast<int>(rows.size());
      if (dir == 1 && current == 0) { nav_set(rows.back().back()->GetId()); return; }
      if (dir == 2 && current == count - 1) { nav_set(rows.front().front()->GetId()); return; }
      const auto& row = rows[static_cast<size_t>((current + (dir == 1 ? count - 1 : 1)) % count)];
      auto* target = *std::min_element(row.begin(), row.end(), [&](auto* a, auto* b) {
        return std::fabs(centre(a).x - c.x) < std::fabs(centre(b).x - c.x);
      });
      nav_set(target->GetId());
      return;
    }
  }
  if (L.page == Page::Controls && !L.profiles_open && (dir == 3 || dir == 4)) {
    // Controller Setup has two columns (2026-11-20): Left / Right step between the inputs and the settings beside
    // them, to the control nearest in height. The nearest-in-that-direction rule below went from a row to the Player 2
    // tab instead. Inside a column: Player 1 / Player 2, and Mouse Sensitivity's - / +.
    static const char* const pairs[][2] = {{"tab-player1", "tab-player2"}, {"btn-mouse-less", "btn-mouse-more"}};
    for (const auto& pair : pairs) {
      if (dir == 4 && N.id == pair[0]) { nav_set(pair[1]); return; }
      if (dir == 3 && N.id == pair[1]) { nav_set(pair[0]); return; }
    }
    auto column = [](Rml::Element* e) {
      for (auto* p = e; p; p = p->GetParentNode()) {
        if (p->GetId() == "controls-left") return 1;
        if (p->GetId() == "controls-right") return 2;
      }
      return 0;
    };
    const int from = column(cur), to = from == 1 && dir == 4 ? 2 : from == 2 && dir == 3 ? 1 : 0;
    if (to) {
      Rml::Element* nearest = nullptr;
      float nearest_dy = 1e30f;
      for (auto* e : list) {
        const float dy = std::fabs(centre(e).y - c.y);
        if (column(e) == to && dy < nearest_dy) { nearest_dy = dy; nearest = e; }
      }
      if (nearest) { nav_set(nearest->GetId()); return; }
    }
  }
  Rml::Element* best = nullptr;
  float best_score = 1e30f;
  for (auto* e : list) {
    if (e == cur) continue;
    const Rml::Vector2f p = centre(e);
    const float dx = p.x - c.x, dy = p.y - c.y;
    float main_d, side_d;
    switch (dir) {
    case 1: main_d = -dy; side_d = dx; break;
    case 2: main_d = dy; side_d = dx; break;
    case 3: main_d = -dx; side_d = dy; break;
    default: main_d = dx; side_d = dy; break;
    }
    if (main_d < 4.f) continue;
    const float score = main_d + 3.f * std::fabs(side_d);
    if (score < best_score) { best_score = score; best = e; }
  }
  if (best) nav_set(best->GetId());
}

void nav_activate() {
  Rml::Element* e = L.doc->GetElementById(N.id);
  if (!nav_ok(e)) return;
  if (e->GetTagName() == "input" && e->GetAttribute<Rml::String>("type", "") != "checkbox") { e->Focus(); return; }
  if (N.id.rfind("row-", 0) == 0) g_native_wait = true;      /* the A that selects the row must not become its binding */
  e->Click();
}

void nav_back() {
  if (L.voice_open) {
    if (auto* e = L.doc->GetElementById("btn-voice-close")) e->Click();
    return;
  }
  if (L.profiles_open) {                         /* B / Esc: leave a confirmation, then the window */
    const std::string id = L.profile_ask >= 0 ? "profile-no-" + std::to_string(L.profile_ask / 2 + 1) : "btn-profiles-close";
    if (auto* e = L.doc->GetElementById(id)) e->Click();
    return;
  }
  const char* id =L.page == Page::Controls ? "btn-controls-back" : L.page == Page::Options ? "btn-options-back" : L.page == Page::Servers ? "btn-servers-back" : L.page == Page::Testing ? "btn-testing-back" : L.page == Page::Mods ? "btn-mods-back" : nullptr;
  if (!id) return;
  if (auto* e = L.doc->GetElementById(id)) e->Click();
}

void nav_update() {
  if (L.voice_open) {   /* the Voice Chat window: speaking lights and the microphone level move */
    static unsigned tick;
    if (++tick % 6 == 0) refresh_voice(false);
  }
  if (!L.doc) return;
  if (g_pad_save_options) {
    g_pad_save_options=false;
    if (L.page==Page::Options) {
      if(auto* save=L.doc->GetElementById("btn-options-back"))save->Click();
      return;
    }
  }
  if (const int k = g_kb_activate) {   /* Enter / Return / Space: press the highlighted button */
    g_kb_activate = 0;
    Rml::Element* f = L.doc->GetContext() ? L.doc->GetContext()->GetFocusElement() : nullptr;
    const bool typing = f && f != L.doc && f->GetTagName() == "input" && f->GetAttribute<Rml::String>("type", "") != "checkbox";
    if (typing) {
      if (k == 1) f->Blur();             /* Enter leaves a text field; Space types */
    } else if (L.capture < 0) {
      if (!nav_ok(L.doc->GetElementById(N.id))) nav_set(nav_default(L.page));
      else nav_activate();
    }
  }
  if (const int d = g_kb_dir) {          /* arrow keys move the highlight like the D-pad (not inside a text field) */
    g_kb_dir = 0;
    Rml::Element* f = L.doc->GetContext() ? L.doc->GetContext()->GetFocusElement() : nullptr;
    if (!(f && f != L.doc && f->GetTagName() == "input" && f->GetAttribute<Rml::String>("type", "") != "checkbox") && L.capture < 0) {
      if (!nav_ok(L.doc->GetElementById(N.id))) nav_set(nav_default(L.page));
      else nav_move(d);
    }
  }
  PADStatus st[PAD_CHANMAX];
  PADSetKeyboardActive(0, 0);               /* the gamepad alone */
  PADSetKeyboardActive(1, 0);
  PADRead(st);
  PADSetKeyboardActive(0, 1);
  PADSetKeyboardActive(1, 1);
  const bool have = st[0].err == PAD_ERR_NONE;
  const unsigned btn = have ? st[0].button : 0;
  const int sx = have ? st[0].stickX : 0, sy = have ? st[0].stickY : 0;
  int dir = 0;
  if ((btn & PAD_BUTTON_UP) || sy > 50) dir = 1;
  else if ((btn & PAD_BUTTON_DOWN) || sy < -50) dir = 2;
  else if ((btn & PAD_BUTTON_LEFT) || sx < -50) dir = 3;
  else if ((btn & PAD_BUTTON_RIGHT) || sx > 50) dir = 4;
  const bool a = (btn & PAD_BUTTON_A) != 0, b = (btn & PAD_BUTTON_B) != 0;
  const int pad_index = PADGetIndexForPort(0);
  SDL_Gamepad* pad = pad_index >= 0 ? PADGetSDLGamepadForIndex(static_cast<unsigned>(pad_index)) : nullptr;
  const bool left_tab = pad && (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) ||
      SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > (N.left_tab_was ? 8000 : 16000));
  const bool right_tab = pad && (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) ||
      SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > (N.right_tab_was ? 8000 : 16000));
  const int tab_step = int(right_tab && !N.right_tab_was) - int(left_tab && !N.left_tab_was);
  N.left_tab_was = left_tab; N.right_tab_was = right_tab;

  if (L.capture >= 0 || L.warn_until || !have) {      /* a capture owns the pad; resume after everything is released */
    N.armed = false;
    N.a_was = a;
    N.b_was = b;
    N.dir = dir;
    return;
  }
  if (!N.armed) {
    if (!btn && !dir && !left_tab && !right_tab) N.armed = true;
    N.a_was = a;
    N.b_was = b;
    N.dir = dir;
    return;
  }
  if (N.page != L.page || N.first) {                  /* a new page: start on its first control */
    N.page = L.page;
    N.first = false;
    nav_set(nav_default(L.page));
  }
  if (tab_step && L.page == Page::Options) {
    static const char* tabs[] = {"tab-btn-enhance", "tab-btn-video", "tab-btn-audio", "tab-btn-misc"};
    show_tab((g_tab + tab_step + 4) % 4);
    refresh_options();
    nav_set(tabs[g_tab]);
    N.dir = 0;
  }
  if (!nav_ok(L.doc->GetElementById(N.id))) {
    auto list = nav_list();
    if (!list.empty()) nav_set(list.front()->GetId());
  } else if (auto* e = L.doc->GetElementById(N.id)) {
    if (!e->IsClassSet("focus")) e->SetClass("focus", true);   /* a rebuilt row loses the class */
  }
  const Uint64 now = SDL_GetTicks();
  if (dir && (dir != N.dir || now >= N.next_ms)) {
    nav_move(dir);
    N.next_ms = now + (dir != N.dir ? 380 : 120);
  }
  N.dir = dir;
  if (a && !N.a_was) nav_activate();
  if (b && !N.b_was) nav_back();
  N.a_was = a;
  N.b_was = b;
}

}  // namespace

extern "C" void pso_launcher_set_disc_picker(const char* (*picker)(void)) {
  disc_picker = picker;
}

extern "C" void aurora_pso_request_float_scene(int on);
/* window size / fullscreen / backend / vsync from the ini, before the window opens (also the Reset boot, which
 * skips the launcher) */
extern "C" PSO_GFX_API void pso_launcher_window_prefs(const char* ini_path) {
  if (ini_path && ini_path[0]) pso_cfg_load(ini_path);
  pso_voice_set_host(pso_launcher_cfg_get, pso_launcher_cfg_set_save, pso_launcher_voice_scancode, pso_launcher_voice_button);
  migrate_shadow_quality();
  migrate_tonemap();
  migrate_bloom_hdr();
  const int w = pso_cfg_get_int("video.width", 0), h = pso_cfg_get_int("video.height", 0);
  if (w > 0 && h > 0) pso_gfx_request_window_size(static_cast<unsigned>(w), static_cast<unsigned>(h));
  else pso_gfx_request_window_size(static_cast<unsigned>(default_res().w), static_cast<unsigned>(default_res().h));
  {  /* Play pressed in RecompLauncher's Big Picture mode: full screen for this run (the setting is not changed) */
    const char* mode = std::getenv("RECOMPLAUNCHER_MODE");
    const bool big_picture = mode && !std::strcmp(mode, "bigpicture");
    pso_gfx_request_fullscreen(big_picture ? 1 : pso_cfg_get_int("video.fullscreen", 0));
  }
  pso_gfx_request_backend(pso_cfg_get_int("video.backend", 0));
  pso_gfx_request_vsync(pso_cfg_get_int("video.vsync", 0));
  const int msaa = pso_cfg_get_int("video.msaa", 0);  /* row index: 0 off, 1 2x, 2 4x, 3 8x, 4 FXAA, 5 SMAA */
  pso_gfx_request_msaa(msaa >= 1 && msaa <= 3 ? 1u << msaa : 1u);
  pso_gfx_request_post_aa(msaa == 4 ? 1 : msaa == 5 ? 2 : 0);
  aurora_pso_request_float_scene(pso_cfg_get_int("video.float_scene", 0));   /* HDR Rendering: needs the window's start */
  pso_gfx_request_shadow_quality(pso_cfg_get_int("video.shadow_quality", 0));
  pso_gfx_set_mouse_sensitivity(pso_cfg_get_int("input.mouse_sensitivity", 100));
  apply_bloom();
  apply_dof();
  apply_ao();
  apply_contact_shadows();
  apply_scene_bounce();
  apply_sun_shadows();
  apply_light_shadow_quality();
  apply_per_pixel_light();
  apply_tonemap();
}

/* The build page (pso_ep3_launcher_builder_plan.md step 3): runs the builder command (tools/caelum_builder.py ...
 * --progress) and shows its machine lines: @stage <name> start|done|skip, @step compile <n> <total>, @error <stage>
 * <text>, @done <exe>. Returns 1 built, 0 back to the launcher (cancelled / failed and Back), 2 Retry, -1 window closed. */
namespace {
struct BuildStage { const char* name; int weight; };
const BuildStage kBuildStages[] = {{"identify", 2}, {"layout", 3}, {"recompile", 3}, {"entries", 2}, {"leaves", 5},
                                   {"compile", 80}, {"check", 5}};
std::string build_clock(Uint64 ms) {
  const unsigned s = static_cast<unsigned>(ms / 1000);
  char b[32];
  std::snprintf(b, sizeof b, "%u:%02u", s / 60, s % 60);
  return b;
}
}  // namespace

extern "C" int pso_launcher_build(const char* launcher_dir, const char* ini_path, const char* command, const char* cwd) {
  static unsigned char fifo_mem[0x10000];
  L = Launcher();
  L.dir = launcher_dir ? launcher_dir : "launcher";
  L.ini = ini_path ? ini_path : "";
  g_build_btn = BuildButtons();
  pso_launcher_window_prefs(ini_path);
  if (!pso_gfx_open_window("Caelum")) return 0;
  Rml::Context* ctx = aurora::rmlui::get_context();
  if (!ctx) return 0;
  load_font(L.dir);
  lang_init();
  L.doc = ctx->LoadDocument(L.dir + "/launcher.rml");
  if (!L.doc) return 0;
  bind_page_events();
  show_page(Page::Build);
  lang_frame();
  L.doc->Show();

  std::string error;
  const bool started = builder_runner::start(command ? command : "", cwd ? cwd : "", error);
  const Uint64 t0 = SDL_GetTicks();
  std::string active, failed_stage, fail_text, status = i18n::tr("Starting...");
  int step_n = 0, step_total = 0, exit_code = 0, result = -2;   /* -2: still running */
  bool running = started, done_line = false;
  Uint64 compile_t0 = 0, done_at = 0;
  std::vector<std::string> log;
  std::vector<std::string> stage_state(sizeof kBuildStages / sizeof kBuildStages[0]);
  if (!started) { fail_text = error; running = false; }
  const char* clicks = std::getenv("PSO_BUILD_CLICKS");   /* test aid: "frame:id,frame:id" clicks on the build page */
  int frame = 0;
  bool gx_ready = false;

  auto set_class_only = [](const char* id, const char* cls) {
    if (auto* e = L.doc->GetElementById(id))
      for (const char* c : {"active", "done", "skip", "failed"}) e->SetClass(c, std::strcmp(c, cls) == 0);
  };
  auto show_buttons = [](bool cancel, bool retry, bool back) {
    if (auto* e = L.doc->GetElementById("btn-build-cancel")) e->SetClass("hidden", !cancel);
    if (auto* e = L.doc->GetElementById("btn-build-retry")) e->SetClass("hidden", !retry);
    if (auto* e = L.doc->GetElementById("btn-build-back")) e->SetClass("hidden", !back);
  };

  while (result == -2) {
    const AuroraEvent* ev = aurora_update();
    bool quit = false;
    while (ev && ev->type != AURORA_NONE) {
      if (ev->type == AURORA_EXIT) quit = true;
      ++ev;
    }
    if (quit) { if (running) builder_runner::cancel(); result = -1; break; }
    if (clicks && *clicks) {          /* "frame:id" entries in order */
      int at = std::atoi(clicks);
      const char* colon = std::strchr(clicks, ':');
      if (colon && frame >= at) {
        const char* end = std::strchr(colon, ',');
        const std::string id = end ? std::string(colon + 1, end) : std::string(colon + 1);
        clicks = end ? end + 1 : "";
        if (auto* e = L.doc->GetElementById(id)) e->Click();
      }
    }
    ++frame;
    /* the builder's output */
    for (std::string& line : builder_runner::take_lines()) {
      if (line.rfind("@stage ", 0) == 0) {
        char name[32] = {}, what[16] = {};
        if (std::sscanf(line.c_str() + 7, "%31s %15s", name, what) == 2) {
          for (size_t i = 0; i < stage_state.size(); i++)
            if (!std::strcmp(kBuildStages[i].name, name)) stage_state[i] = what;
          if (!std::strcmp(what, "start")) {
            active = name;
            if (!std::strcmp(name, "compile")) compile_t0 = SDL_GetTicks();
          }
        }
      } else if (line.rfind("@step compile ", 0) == 0) {
        std::sscanf(line.c_str() + 14, "%d %d", &step_n, &step_total);
      } else if (line.rfind("@error ", 0) == 0) {
        const size_t sp = line.find(' ', 7);
        failed_stage = line.substr(7, sp == std::string::npos ? std::string::npos : sp - 7);
        fail_text = sp == std::string::npos ? line : line.substr(sp + 1);
      } else if (line.rfind("@done ", 0) == 0) {
        done_line = true;
      } else if (!line.empty()) {
        log.push_back(line);
        if (log.size() > 6) log.erase(log.begin());
      }
    }
    if (running && builder_runner::finished(exit_code)) {
      running = false;
      builder_runner::close();
      if (exit_code == 0 && done_line) done_at = SDL_GetTicks();
      else if (fail_text.empty()) fail_text = "the builder stopped (exit code " + std::to_string(exit_code) + ")";
    }
    if (g_build_btn.cancel && running) {
      builder_runner::cancel();
      builder_runner::close();
      running = false;
      result = 0;
      break;
    }
    if (g_build_btn.retry) { result = 2; break; }
    if (g_build_btn.back) { result = 0; break; }
    if (done_at && SDL_GetTicks() - done_at > 1500) { result = 1; break; }   /* "Build complete" shown briefly */

    /* the page */
    double progress = 0;
    for (size_t i = 0; i < stage_state.size(); i++) {
      const std::string& st = stage_state[i];
      const std::string id = std::string("bs-") + kBuildStages[i].name;
      if (!failed_stage.empty() && failed_stage == kBuildStages[i].name) set_class_only(id.c_str(), "failed");
      else if (st == "done" || st == "skip") set_class_only(id.c_str(), st.c_str());
      else if (st == "start") set_class_only(id.c_str(), "active");
      else set_class_only(id.c_str(), "");
      if (st == "done" || st == "skip") progress += kBuildStages[i].weight;
      else if (st == "start" && !std::strcmp(kBuildStages[i].name, "compile") && step_total > 0)
        progress += kBuildStages[i].weight * static_cast<double>(step_n) / step_total;
    }
    if (done_at) progress = 100;
    if (auto* e = L.doc->GetElementById("build-fill")) e->SetProperty("width", std::to_string(static_cast<int>(progress)) + "%");
    const Uint64 now = SDL_GetTicks();
    std::string time_line = i18n::tr("Elapsed: *").replace(i18n::tr("Elapsed: *").find('*'), 1, build_clock(now - t0));
    if (done_at) status = i18n::tr("Build complete");
    else if (!running && !fail_text.empty()) status = i18n::tr("Build failed");
    else if (active == "compile" && step_total > 0) {
      std::string s = i18n::tr("Compiling * of *");
      s.replace(s.find('*'), 1, std::to_string(step_n));
      s.replace(s.find('*'), 1, std::to_string(step_total));
      status = s;
      if (step_n >= 10 && compile_t0) {
        const Uint64 per = (now - compile_t0) / static_cast<Uint64>(step_n);
        std::string left = i18n::tr("About * left");
        left.replace(left.find('*'), 1, build_clock(per * static_cast<Uint64>(step_total - step_n) + 15000));
        time_line += "   " + left;
      }
    } else if (!active.empty()) {
      for (size_t i = 0; i < stage_state.size(); i++)
        if (active == kBuildStages[i].name)
          if (auto* e = L.doc->GetElementById((std::string("bs-") + active).c_str()))
            status = i18n::tr(e->GetInnerRML().c_str());
    }
    set_text("build-status", html_escape(status));
    set_text("build-time", html_escape(time_line));
    {
      std::string tail;
      for (const std::string& l : (!running && !fail_text.empty()) ? std::vector<std::string>{fail_text} : log)
        tail += html_escape(l) + "<br/>";
      set_text("build-log", tail);
    }
    show_buttons(running, !running && !done_at, !running && !done_at);

    if (!aurora_begin_frame()) continue;
    if (!gx_ready) {
      GXAuroraSetGuestMemory(nullptr, 0);
      GXInit(fifo_mem, sizeof fifo_mem);
      gx_ready = true;
    }
    pso_launcher_apply_input();
    nav_update();
    lang_frame();
    aurora_end_frame();
  }
  if (running) { builder_runner::cancel(); builder_runner::close(); }
  if (L.doc) {
    L.doc->Close();
    ctx->Update();
    L.doc = nullptr;
  }
  std::fprintf(stderr, "launcher: build page result %d%s%s\n", result, fail_text.empty() ? "" : " - ", fail_text.c_str());
  return result == -2 ? 0 : result;
}

/* The build without a window (Caelum --prepare, RecompLauncher's setup step; pso_ep3_recomplauncher_plan.md): runs the
 * same builder command as the build page and turns its machine lines into "progress <0..1> <text>" lines on stdout,
 * with the build page's stage weights. Other builder lines are passed through. A line at least every 2 minutes (an
 * arm64 compile can be quiet for long). Returns the builder's exit code (0 only after its @done line); the builder's
 * @error text is printed last. */
extern "C" int pso_launcher_build_cli(const char* command, const char* cwd) {
  static const char* const kLabels[] = {"Checking your disc", "Laying out the game data", "Recompiling the game code",
                                        "Finding the entry points", "Preparing the code", "Compiling", "Checking the build"};
  std::string error;
  if (!builder_runner::start(command ? command : "", cwd ? cwd : "", error)) {
    std::printf("%s\n", error.c_str());
    std::fflush(stdout);
    return 1;
  }
  std::vector<std::string> stage_state(sizeof kBuildStages / sizeof kBuildStages[0]);
  std::string label = "Starting the build", fail_text;
  int step_n = 0, step_total = 0, exit_code = 0;
  bool done_line = false;
  double last_shown = -1;
  Uint64 last_print = SDL_GetTicks();
  auto progress = [&]() {
    double p = 0;
    for (size_t i = 0; i < stage_state.size(); i++) {
      const std::string& st = stage_state[i];
      if (st == "done" || st == "skip") p += kBuildStages[i].weight;
      else if (st == "start" && !std::strcmp(kBuildStages[i].name, "compile") && step_total > 0)
        p += kBuildStages[i].weight * static_cast<double>(step_n) / step_total;
    }
    return p / 100.0;
  };
  auto show = [&](bool force) {
    const double p = progress();
    if (!force && p - last_shown < 0.005) return;
    std::string text = label;
    if (label == "Compiling" && step_total > 0) text += " " + std::to_string(step_n) + " of " + std::to_string(step_total);
    std::printf("progress %.3f %s\n", p > 0.999 ? 0.999 : p, text.c_str());
    std::fflush(stdout);
    last_shown = p;
    last_print = SDL_GetTicks();
  };
  show(true);
  for (;;) {
    bool any = false;
    for (std::string& line : builder_runner::take_lines()) {
      any = true;
      if (line.rfind("@stage ", 0) == 0) {
        char name[32] = {}, what[16] = {};
        if (std::sscanf(line.c_str() + 7, "%31s %15s", name, what) == 2) {
          for (size_t i = 0; i < stage_state.size(); i++)
            if (!std::strcmp(kBuildStages[i].name, name)) {
              stage_state[i] = what;
              if (!std::strcmp(what, "start")) label = kLabels[i];
            }
          show(!std::strcmp(what, "start"));
        }
      } else if (line.rfind("@step compile ", 0) == 0) {
        std::sscanf(line.c_str() + 14, "%d %d", &step_n, &step_total);
        show(false);
      } else if (line.rfind("@error ", 0) == 0) {
        const size_t sp = line.find(' ', 7);
        fail_text = sp == std::string::npos ? line : line.substr(sp + 1);
      } else if (line.rfind("@done ", 0) == 0) {
        done_line = true;
      } else if (!line.empty() && line[0] != '@') {
        std::printf("%s\n", line.c_str());
        std::fflush(stdout);
        last_print = SDL_GetTicks();
      }
    }
    if (!any && builder_runner::finished(exit_code)) break;   /* every line read first */
    if (SDL_GetTicks() - last_print > 120000) show(true);
    if (!any) SDL_Delay(100);
  }
  builder_runner::close();
  if (exit_code == 0 && !done_line) exit_code = 1;
  if (exit_code != 0) {
    std::printf("The build stopped (code %d)%s%s\n", exit_code, fail_text.empty() ? "." : ": ", fail_text.c_str());
    std::fflush(stdout);
  }
  return exit_code;
}

/* ---- the self-updater (pso_ep3_updater_plan.md) ---- */
namespace {
void update_banner() {
  if (!L.doc) return;
  std::string text;
  if (!g_upd.tag.empty()) {
    text = i18n::tr("Update available: *");
    text.replace(text.find('*'), 1, g_upd.tag);
  }
  if (g_upd.last.rfind("failed", 0) == 0) {
    if (!text.empty()) text += "<br/>";
    text += html_escape(i18n::tr("The last update failed - your previous version was kept."));
  }
  set_text("update-text", text);
  if (auto* e = L.doc->GetElementById("btn-update")) e->SetClass("hidden", g_upd.tag.empty());
  if (auto* e = L.doc->GetElementById("update-banner")) e->SetClass("hidden", text.empty());
}
}  // namespace

/* once per launcher process, when the launcher exe set a check command and Options > Misc > "Check for updates at
 * start" is on; the main page's frames poll it */
static void update_check_start() {
  update_banner();
  if (g_upd.checked || g_upd.check_cmd.empty() || pso_cfg_get_int("update.check", 1) == 0) return;
  g_upd.checked = true;
  std::string error;
  g_upd.running = builder_runner::start(g_upd.check_cmd, g_upd.cwd, error);
  if (!g_upd.running) std::fprintf(stderr, "launcher: update check cannot start: %s\n", error.c_str());
}

static void update_check_poll() {
  if (!g_upd.running) return;
  bool changed = false;
  for (std::string& line : builder_runner::take_lines()) {
    if (line.rfind("@update available ", 0) == 0) {
      char tag[64] = {};
      if (std::sscanf(line.c_str() + 18, "%63s", tag) == 1) { g_upd.tag = tag; changed = true; }
    } else if (line.rfind("@last ", 0) == 0) {
      g_upd.last = line.substr(6);
      changed = true;
    }
    if (!line.empty() && line[0] == '@') std::fprintf(stderr, "launcher: update check: %s\n", line.c_str());
  }
  int code = 0;
  if (builder_runner::finished(code)) {
    builder_runner::close();
    g_upd.running = false;
  }
  if (changed) update_banner();
}

extern "C" void pso_launcher_set_update(const char* check_command, const char* cwd) {
  g_upd.check_cmd = check_command ? check_command : "";
  g_upd.cwd = cwd ? cwd : "";
}

/* The update page: runs `command` (tools/caelum_update.py download) and shows its progress. 1 = the new release is
 * downloaded and unpacked (the launcher exe then closes and hands over to caelum_update.py apply), 0 = cancelled or
 * failed and Back, -1 = the window was closed. */
extern "C" int pso_launcher_update(const char* launcher_dir, const char* ini_path, const char* command, const char* cwd) {
  static unsigned char fifo_mem[0x10000];
  L = Launcher();
  L.dir = launcher_dir ? launcher_dir : "launcher";
  L.ini = ini_path ? ini_path : "";
  g_upd.cancel = g_upd.back = false;
  pso_launcher_window_prefs(ini_path);
  if (!pso_gfx_open_window("Caelum")) return 0;
  Rml::Context* ctx = aurora::rmlui::get_context();
  if (!ctx) return 0;
  load_font(L.dir);
  lang_init();
  L.doc = ctx->LoadDocument(L.dir + "/launcher.rml");
  if (!L.doc) return 0;
  bind_page_events();
  show_page(Page::Update);
  {
    std::string sub = i18n::tr("Version *");
    sub.replace(sub.find('*'), 1, g_upd.tag.empty() ? "?" : g_upd.tag);
    set_text("update-sub", html_escape(sub));
  }
  lang_frame();
  L.doc->Show();

  std::string error, fail_text, status = i18n::tr("Starting..."), phase;
  const bool started = builder_runner::start(command ? command : "", cwd ? cwd : "", error);
  bool running = started, done = false, gx_ready = false;
  long long n = 0, total = 0;
  Uint64 done_at = 0;
  int result = -2, exit_code = 0;
  if (!started) fail_text = error;
  while (result == -2) {
    const AuroraEvent* ev = aurora_update();
    bool quit = false;
    while (ev && ev->type != AURORA_NONE) {
      if (ev->type == AURORA_EXIT) quit = true;
      ++ev;
    }
    if (quit) { result = -1; break; }
    for (std::string& line : builder_runner::take_lines()) {
      if (line.rfind("@step ", 0) == 0) {
        char what[16] = {};
        if (std::sscanf(line.c_str() + 6, "%15s %lld %lld", what, &n, &total) == 3) phase = what;
      } else if (line.rfind("@error ", 0) == 0) {
        const size_t sp = line.find(' ', 7);
        fail_text = sp == std::string::npos ? line : line.substr(sp + 1);
      } else if (line.rfind("@done", 0) == 0) {
        done = true;
      }
    }
    if (running && builder_runner::finished(exit_code)) {
      running = false;
      builder_runner::close();
      if (exit_code == 0 && done) done_at = SDL_GetTicks();
      else if (fail_text.empty()) fail_text = "the updater stopped (exit code " + std::to_string(exit_code) + ")";
      std::fprintf(stderr, "launcher: update download exit %d%s%s\n", exit_code, fail_text.empty() ? "" : " - ",
                   fail_text.c_str());
    }
    if (g_upd.cancel && running) { result = 0; break; }
    if (g_upd.back) { result = 0; break; }
    if (done_at && SDL_GetTicks() - done_at > 1200) { result = 1; break; }

    double progress = 0;
    if (phase == "download" && total > 0) {
      progress = 90.0 * static_cast<double>(n) / static_cast<double>(total);
      char b[96];
      std::snprintf(b, sizeof b, "%.1f / %.1f MB", n / 1e6, total / 1e6);
      status = i18n::tr("Downloading");
      set_text("update-log", b);
    } else if (phase == "extract" && total > 0) {
      progress = 90.0 + 10.0 * static_cast<double>(n) / static_cast<double>(total);
      status = i18n::tr("Unpacking");
      set_text("update-log", "");
    }
    if (done_at) { progress = 100; status = i18n::tr("Update ready - restarting"); }
    else if (!running && !fail_text.empty()) {
      status = i18n::tr("Update failed");
      set_text("update-log", html_escape(fail_text));
    }
    if (auto* e = L.doc->GetElementById("update-fill")) e->SetProperty("width", std::to_string(static_cast<int>(progress)) + "%");
    set_text("update-status", html_escape(status));
    if (auto* e = L.doc->GetElementById("btn-update-cancel")) e->SetClass("hidden", !running);
    if (auto* e = L.doc->GetElementById("btn-update-back")) e->SetClass("hidden", running || done_at);

    if (!aurora_begin_frame()) continue;
    if (!gx_ready) {
      GXAuroraSetGuestMemory(nullptr, 0);
      GXInit(fifo_mem, sizeof fifo_mem);
      gx_ready = true;
    }
    pso_launcher_apply_input();
    nav_update();
    lang_frame();
    aurora_end_frame();
  }
  if (running) { builder_runner::cancel(); builder_runner::close(); }
  if (L.doc) {
    L.doc->Close();
    ctx->Update();
    L.doc = nullptr;
  }
  std::fprintf(stderr, "launcher: update page result %d\n", result);
  return result == -2 ? 0 : result;
}

/* The launcher exe (no game code, pso_ep3_launcher_builder_plan.md): Play hides the launcher window while CaelumGame.exe
 * runs and shows it again when the game exits; pso_launcher_run then runs the same window once more. */
extern "C" void pso_launcher_hide(void) {
  if (SDL_Window* w = pso_gfx_window()) SDL_HideWindow(w);
}
extern "C" void pso_launcher_show(void) {
  if (SDL_Window* w = pso_gfx_window()) {
    SDL_SetWindowTitle(w, "Caelum");
    SDL_ShowWindow(w);
    SDL_RaiseWindow(w);
  }
}

extern "C" int pso_launcher_run(const char* launcher_dir, const char* ini_path, const char* disc_path) {
  static unsigned char fifo_mem[0x10000];
  L = Launcher();
  L.dir = launcher_dir ? launcher_dir : "launcher";
  L.disc = disc_path ? disc_path : "";
  L.ini = ini_path ? ini_path : "";
  pso_launcher_window_prefs(ini_path);
  if (!pso_gfx_open_window("Caelum")) return 0;
  SDL_AddEventWatch(capture_key_event,nullptr);
  VISetFrameBufferScale(internal_scale(pso_cfg_get_int("video.internal_scale", 0)));
  Rml::Context* ctx = aurora::rmlui::get_context();
  if (!ctx) {
    std::fprintf(stderr, "launcher: RmlUi is not available\n");
    return 1;                            /* no UI: just start the game */
  }
  if (!load_font(L.dir)) std::fprintf(stderr, "launcher: no font found (launcher/font.ttf)\n");
  lang_init();
  L.doc = ctx->LoadDocument(L.dir + "/launcher.rml");
  if (!L.doc) {
    std::fprintf(stderr, "launcher: cannot load %s/launcher.rml\n", L.dir.c_str());
    return 1;
  }
  set_text("disc-path", html_escape(L.disc));
  refresh_background();
  if (!disc_picker)
    if (auto* e = L.doc->GetElementById("btn-change-disc")) e->SetAttribute("disabled", "disabled");
  build_option_rows();
  bind_page_events();
  lang_picker_build();
  show_page(Page::Main);
  lang_frame();
  L.doc->Show();
  update_check_start();

  bool gx_ready = false;
  int frames_shown = 0;
  while (!L.done) {
    update_check_poll();
    {   /* PSO_LAUNCHER_CLICKS=id,id,...: click one element every 45 frames (a test aid). "key:suffix" names an option row. */
      static int frame = 0;
      static const char* clicks = std::getenv("PSO_LAUNCHER_CLICKS");
      if (clicks && *clicks && ++frame % 45 == 0) {
        const char* end = std::strchr(clicks, ',');
        std::string id = end ? std::string(clicks, end) : std::string(clicks);
        clicks = end ? end + 1 : "";
        if (const size_t colon = id.find(':'); colon != std::string::npos) {
          const std::string key = id.substr(0, colon), suffix = id.substr(colon + 1);
          for (size_t i = 0; i < g_opts.size(); i++)
            if (g_opts[i].key && key == g_opts[i].key) id = "o-" + std::to_string(i) + suffix;
        }
        if (auto* e = L.doc->GetElementById(id)) e->Click();
      }
    }
    const AuroraEvent* ev = aurora_update();
    while (ev && ev->type != AURORA_NONE) {
      if (ev->type == AURORA_EXIT) L.done = true;
      ++ev;
    }
    if (L.done) break;
    if (!aurora_begin_frame()) continue;
    if (!gx_ready) {
      GXAuroraSetGuestMemory(nullptr, 0);
      GXInit(fifo_mem, sizeof fifo_mem);
      gx_ready = true;
    }
    pso_launcher_apply_input();
    static unsigned controls_count=~0u;
    if(controls_count!=PADCount()) {
      controls_count=PADCount();
      if(L.page==Page::Controls) refresh_controls();
    }
    if (L.page != Page::Loading) {
      nav_update();
      poll_capture();
    } else if (--L.loading <= 0) {
      L.done = true;                       /* this frame (with "Now loading") is the last one the launcher shows */
    }
    lang_frame();
    if (++frames_shown == 3) pso_gfx_fit_and_center();   // the borders are known once the window is on screen
    aurora_end_frame();
  }
  if (L.doc) {
    L.doc->Close();
    ctx->Update();
    L.doc = nullptr;
  }
  SDL_RemoveEventWatch(capture_key_event,nullptr);
  if (g_upd.running) { builder_runner::cancel(); builder_runner::close(); g_upd.running = false; }
  if (L.update) return 3;
  if (L.start) SDL_SetWindowTitle(pso_gfx_window(), i18n::tr("Phantasy Star Online Episode III - Starting game...").c_str());
  return L.start ? 1 : 0;
}

/* ---- shared launcher pages inside the running game ----
 * Loads launcher.rml and opens Options or Controller Setup; Back/Save (or Esc / B) closes it. The game keeps
 * running underneath. Settings that the exe reads only at boot take effect after a restart. */
extern "C" void pso_overlay_set_options(int (*open)(const char*), int (*frame)(int), int (*controls)(const char*));
namespace {
int overlay_page_open(const char* dir,Page page) {
  Rml::Context* ctx = aurora::rmlui::get_context();
  const char* ini = std::getenv("PSO_INI_PATH");
  if (!ctx || !dir || !ini || !ini[0]) return 0;
  L = Launcher();
  L.dir = dir;
  L.ini = ini;
  L.overlay = true;
  L.page = page;
  pso_cfg_load(ini);
  migrate_shadow_quality();
  migrate_tonemap();
  load_font(L.dir);
  lang_init();
  L.doc = ctx->LoadDocument(L.dir + "/launcher.rml");
  if (!L.doc) return 0;
  refresh_background();
  build_option_rows();
  bind_page_events();
  options_snapshot();
  SDL_AddEventWatch(capture_key_event, nullptr);
  show_page(page);
  if(page==Page::Controls)refresh_controls();
  else {
    show_tab(0);refresh_options();
    options_message("Some settings take effect after a restart.");
  }
  N = Nav();
  lang_frame();
  L.doc->Show();
  return 1;
}
int overlay_options_open(const char* dir) { return overlay_page_open(dir,Page::Options); }
int overlay_controls_open(const char* dir) { return overlay_page_open(dir,Page::Controls); }
/* back: 1 Esc, 2 Guide/Home (explicit Save and Return). Returns 0 once closed. */
int overlay_options_frame(int back) {
  if (!L.doc) return 0;
  if (back) {
    if(back==2 && L.page==Page::Options) {
      if(auto* save=L.doc->GetElementById("btn-options-back"))save->Click();
    }
    /* capturing a binding: Esc and the In-game Menu button are read by poll_capture itself (Esc cancels, or binds Esc
     * to In-game Menu; the menu button can be bound to an input), so the overlay's back does not cancel it here */
    else if(L.page==Page::Controls&&L.capture>=0){}
    else nav_back();
  }
  if (!L.done) nav_update();
  if (!L.done) lang_frame();
  if(!L.done&&L.page==Page::Controls){
    pso_launcher_apply_input();
    poll_capture();
    static unsigned count=~0u;
    if(count!=PADCount()){count=PADCount();refresh_controls();}
  }
  if (L.done) {
    L.doc->Close();
    L.doc = nullptr;
    L.overlay = false;
    SDL_RemoveEventWatch(capture_key_event, nullptr);
    return 0;
  }
  return 1;
}
struct RegisterOptions {
  RegisterOptions() {
    pso_overlay_set_options(overlay_options_open, overlay_options_frame, overlay_controls_open);
  }
} g_register_options;
}  // namespace

/* Alt+Enter (pso_gfx.c, any screen): windowed <-> borderless fullscreen, saved to the ini like the Options row */
extern "C" void pso_launcher_toggle_fullscreen(void) {
  pso_cfg_set_int("video.fullscreen", pso_cfg_get_int("video.fullscreen", 0) ? 0 : 1);
  launcher_cfg_save();
  apply_window();
  refresh_options();
}
