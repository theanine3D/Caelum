/* pso_gfx.dll - see pso_gfx.h. */
#define PSO_GFX_BUILD
#include "pso_gfx.h"
#include "pso_snapshot_feedback.h"
#include "voice/voice_engine.h"

#include <aurora/aurora.h>
#include <aurora/event.h>
#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>
#include <dolphin/pad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_timer.h>   /* SDL_GetTicks: Uint64 (without the prototype C took int) */
#include "pso_gfx_input.h"
static int on_title_scene(void);   /* defined below */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
/* Crash diagnostics: a host crash used to leave nothing in the run log. These hooks print the exception code and
 * the call stack as module+offset (flushed) for access violations, heap corruption, invalid CRT parameters and
 * abort(), then let the process die as before. */
#include <windows.h>
#include <signal.h>

static void pso_crash_trace(const char* what, unsigned long code) {
  void* frames[32];
  USHORT n = CaptureStackBackTrace(0, 32, frames, NULL);
  fprintf(stdout, "  [pso CRASH] %s code=0x%08lX\n", what, code);
  for (USHORT i = 0; i < n; ++i) {
    HMODULE mod = NULL;
    char name[MAX_PATH] = "?";
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)frames[i], &mod);
    if (mod) GetModuleFileNameA(mod, name, MAX_PATH);
    fprintf(stdout, "  [pso CRASH] #%u %s+0x%llX\n", (unsigned)i, name,
            (unsigned long long)((ULONG_PTR)frames[i] - (ULONG_PTR)mod));
  }
  fflush(NULL);
}

static LONG WINAPI pso_veh(PEXCEPTION_POINTERS ep) {
  DWORD c = ep->ExceptionRecord->ExceptionCode;
  if (c == 0xC0000005 || c == 0xC00000FD || c == 0xC000001D || c == 0xC0000094 || c == 0xC0000096 ||
      c == 0xC0000374 || c == 0xC0000409) {
    static int once;
    if (!once++) {
      pso_crash_trace("exception", c);
      if (c == 0xC0000005 && ep->ExceptionRecord->NumberParameters >= 2)
        fprintf(stdout, "  [pso CRASH] access %s at 0x%llX\n", ep->ExceptionRecord->ExceptionInformation[0] ? "write" : "read",
                (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1]);
      fflush(NULL);
    }
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

static void pso_sigabrt(int sig) {
  (void)sig;
  pso_crash_trace("SIGABRT (abort())", 0);
}

static void pso_invalid_param(const wchar_t* e, const wchar_t* f, const wchar_t* file, unsigned line, uintptr_t r) {
  (void)e; (void)f; (void)file; (void)line; (void)r;
  pso_crash_trace("invalid CRT parameter", 0);
}

static void pso_install_crash_hooks(void) {
  AddVectoredExceptionHandler(1, pso_veh);
  signal(SIGABRT, pso_sigabrt);
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  _set_invalid_parameter_handler(pso_invalid_param);
}
#else
static void pso_install_crash_hooks(void) {}
#endif

static int s_open;
static int s_exit;
/* Event producer and game-thread consumer can run on different threads. */
static SDL_AtomicInt s_quicksave_pending;
static SDL_AtomicInt s_mouse_clicked;          /* a left click on the picture since the last frame (cursor capture) */
static SDL_Window* s_window;
static const void* s_ram;
static unsigned s_ram_size;
static int s_movie_run;                    /* 1 while consecutive frames are movie pictures */

/* Keyboard on port 0, Dolphin's default GameCube keyboard layout (except the D-pad):
 * X = A, Z = B, C = X, S = Y, D = Z, Enter = Start, Q = L, W = R, arrows = D-pad,
 * I/J/K/L = main stick, numpad 8/4/2/6 = C stick (set after PADInit, so they replace any
 * keyboard_bindings.dat in Aurora's user path). */
static PADKeyButtonBinding s_keys[PAD_BUTTON_COUNT] = {
    {SDL_SCANCODE_X, PAD_BUTTON_A},       {SDL_SCANCODE_Z, PAD_BUTTON_B},
    {SDL_SCANCODE_C, PAD_BUTTON_X},       {SDL_SCANCODE_S, PAD_BUTTON_Y},
    {SDL_SCANCODE_RETURN, PAD_BUTTON_START}, {SDL_SCANCODE_D, PAD_TRIGGER_Z},
    {SDL_SCANCODE_Q, PAD_TRIGGER_L},      {SDL_SCANCODE_W, PAD_TRIGGER_R},
    {SDL_SCANCODE_UP, PAD_BUTTON_UP},     {SDL_SCANCODE_DOWN, PAD_BUTTON_DOWN},
    {SDL_SCANCODE_LEFT, PAD_BUTTON_LEFT}, {SDL_SCANCODE_RIGHT, PAD_BUTTON_RIGHT},
};
static PADKeyAxisBinding s_axes[PAD_AXIS_COUNT] = {
    {SDL_SCANCODE_L, PAD_AXIS_LEFT_X_POS, 0},   {SDL_SCANCODE_J, PAD_AXIS_LEFT_X_NEG, 0},
    {SDL_SCANCODE_I, PAD_AXIS_LEFT_Y_POS, 0},   {SDL_SCANCODE_K, PAD_AXIS_LEFT_Y_NEG, 0},
    {SDL_SCANCODE_KP_6, PAD_AXIS_RIGHT_X_POS, 0}, {SDL_SCANCODE_KP_4, PAD_AXIS_RIGHT_X_NEG, 0},
    {SDL_SCANCODE_KP_8, PAD_AXIS_RIGHT_Y_POS, 0}, {SDL_SCANCODE_KP_2, PAD_AXIS_RIGHT_Y_NEG, 0},
    {SDL_SCANCODE_Q, PAD_AXIS_TRIGGER_L, 0},    {SDL_SCANCODE_W, PAD_AXIS_TRIGGER_R, 0},
};

static void log_callback(AuroraLogLevel level, const char* module, const char* message, unsigned int len) {
  static const char* names[] = {"DEBUG", "INFO", "WARNING", "ERROR", "FATAL"};
  (void)len;
  if (level < (getenv("PSO_GFX_DEBUG") ? LOG_DEBUG : LOG_WARNING)) return;
  fprintf(stdout, "  [gfx %s: %s] %s\n", names[level], module, message);
  if (getenv("PSO_GFX_DEBUG")) fflush(stdout);
  if (level == LOG_FATAL) {
    fflush(NULL);
    abort();
  }
}

/* Shared with pso_launcher.cpp: the launcher opens the window before the game starts, pso_gfx_init then reuses it. */
extern void pso_launcher_apply_input(void);   /* applies the [input] keys of caelum.ini over the defaults */
extern void pso_launcher_configure_input_storage(void);
static unsigned s_req_w, s_req_h;
static int s_req_fs;

void pso_gfx_request_window_size(unsigned w, unsigned h) {
  s_req_w = w;
  s_req_h = h;
}

void pso_gfx_request_fullscreen(int on) { s_req_fs = on; }
static int s_req_backend;
static int s_req_vsync;
void pso_gfx_request_backend(int backend) { s_req_backend = backend; }
void pso_gfx_request_vsync(int on) { s_req_vsync = on; }
static unsigned s_req_msaa = 1;
void pso_gfx_request_msaa(unsigned samples) { s_req_msaa = samples; }
extern void aurora_pso_set_post_aa(int mode);
void pso_gfx_request_post_aa(int mode) { aurora_pso_set_post_aa(mode); }
extern void aurora_pso_set_shadow_quality(int quality);
void pso_gfx_request_shadow_quality(int quality) { aurora_pso_set_shadow_quality(quality); }
extern void aurora_pso_dof_camera(float distance);
void pso_gfx_dof_camera(float distance) { aurora_pso_dof_camera(distance); }
extern void aurora_pso_dof_battle(float distance);
void pso_gfx_dof_battle(float distance) { aurora_pso_dof_battle(distance); }

SDL_Window* pso_gfx_window(void) { return s_window; }

/* Fits the (windowed) window into the usable area of the display it is on - below the taskbar, title bar and
 * borders included - keeping its aspect ratio, and centres it. Called when the window opens and whenever the
 * launcher changes its size. A fullscreen window is left alone. */
void pso_gfx_fit_and_center(void) {
  SDL_Rect usable;
  int w = 0, h = 0, top = 0, left = 0, bottom = 0, right = 0;
  SDL_DisplayID disp;
  if (!s_window || (SDL_GetWindowFlags(s_window) & SDL_WINDOW_FULLSCREEN)) return;
  disp = SDL_GetDisplayForWindow(s_window);
  if (!disp) disp = SDL_GetPrimaryDisplay();
  if (!disp || !SDL_GetDisplayUsableBounds(disp, &usable)) return;
  SDL_GetWindowSize(s_window, &w, &h);
  if (!SDL_GetWindowBordersSize(s_window, &top, &left, &bottom, &right)) top = left = bottom = right = 0;
  if (top == 0 && left == 0) top = 32;                     /* borders are unknown before the window is shown */
  {
    const int max_w = usable.w - left - right - 16, max_h = usable.h - top - bottom - 16;
    if (w > max_w || h > max_h) {
      const double k = (max_w / (double)w < max_h / (double)h) ? max_w / (double)w : max_h / (double)h;
      w = (int)(w * k);
      h = (int)(h * k);
      if (w < 320) w = 320;
      if (h < 240) h = 240;
      SDL_SetWindowSize(s_window, w, h);
    }
  }
  SDL_SetWindowPosition(s_window, usable.x + (usable.w - (w + left + right)) / 2 + left,
                        usable.y + (usable.h - (h + top + bottom)) / 2 + top);
}

extern void pso_overlay_install(void);              /* pso_overlay.cpp: pause overlay (Esc / Guide) */
extern int pso_overlay_frame_begin(void);           /* 0 = Quit Game was chosen */
extern void pso_overlay_frame_draw(void);
extern void pso_overlay_cursor_update(SDL_Window* w, int clicked);   /* hide / capture / release the cursor */
extern int pso_overlay_paused(void);                 /* debug window Pause */
extern void aurora_pso_ws_frame(void);               /* aurora-source command_processor.cpp patch: screen markers */
static int render_frame(const void* fifo, unsigned size, int blackout);
extern int pso_overlay_captures_input(void);
extern int pso_overlay_inspect_active(void);        /* debug Inspect: capture the draws of this frame */
extern void pso_overlay_inspect_draws(const void* draws, unsigned count, unsigned record_size, unsigned base);
extern void pso_overlay_inspect_tags(const unsigned* tags, unsigned count);
extern void pso_overlay_set_symbolizer(const char* (*fn)(unsigned));
extern void aurora_pso_inspect_begin(int on);       /* aurora-source command_processor.cpp patch */
extern unsigned aurora_pso_fifo_size(void);         /* aurora-source fifo.cpp patch */
extern const void* aurora_pso_inspect_result(unsigned* count, unsigned* record_size);
extern const void* aurora_pso_inspect_palettes(unsigned* bytes);
extern void pso_overlay_inspect_palettes(const void* bytes, unsigned size);        /* 1 = the game gets neutral input (menu open / keys still held) */
static bool mouse_watch(void* user, SDL_Event* e);   /* mouse wheel notches for the menus + Alt+Enter, see below */
extern void pso_launcher_toggle_fullscreen(void);    /* pso_launcher.cpp: flips video.fullscreen, saves, applies */
static int s_alt_enter_held;                         /* the Enter of Alt+Enter is down: it presses no pad button */
static float s_wheel_pending;                        /* wheel notches not yet turned into D-pad pulses (+ = up) */
extern int pso_overlay_mouse_navigation_blocked(void);
static PsoMouseMotion s_mouse_motion;
static SDL_SpinLock s_mouse_motion_lock;
static int s_mouse_motion_enabled;
/* Mouse movement scale for menu navigation: the launcher's Mouse Sensitivity (percent). 100% is half the raw
 * movement - at full rate a tiny nudge crossed whole menus. */
static SDL_AtomicInt s_mouse_sensitivity = {100};
void pso_gfx_set_mouse_sensitivity(int percent) {
  SDL_LockSpinlock(&s_mouse_motion_lock);
  SDL_SetAtomicInt(&s_mouse_sensitivity, percent < 0 ? 0 : percent > 100 ? 100 : percent);
  /* Discard held taps and partial gestures immediately when movement is disabled. */
  if (percent <= 0) {
    s_mouse_motion_enabled = 0;
    pso_input_motion_clear(&s_mouse_motion);
  }
  SDL_UnlockSpinlock(&s_mouse_motion_lock);
}
static SDL_WindowID s_mouse_window_id;

static void mouse_motion_gate(void) {
  const int enabled = s_ram && SDL_GetKeyboardFocus() == s_window && !pso_overlay_mouse_navigation_blocked();
  SDL_LockSpinlock(&s_mouse_motion_lock);
  s_mouse_motion_enabled = enabled && SDL_GetAtomicInt(&s_mouse_sensitivity) > 0;
  if (!s_mouse_motion_enabled) pso_input_motion_clear(&s_mouse_motion);
  SDL_UnlockSpinlock(&s_mouse_motion_lock);
}

/* Portable install (user rule 2026-11-23: Caelum never stores anything outside its own folder, on any OS): Aurora's
 * user files (controller mappings, keyboard_bindings.dat, imgui.ini) go to <exe folder>/user and the GPU pipeline
 * cache to <exe folder>/cache (PSO_GPU_CACHE_DIR still overrides it for test runs) - instead of SDL_GetPrefPath, which
 * is %APPDATA%\Caelum on Windows and ~/.local/share/Caelum on Linux. Caelum.exe and CaelumGame.exe share both. */
static char s_user_dir[1024], s_cache_dir[1024];
/* With a data folder (CAELUM_DATA_DIR, set by the launcher exe from --data or RecompLauncher's RECOMPLAUNCHER_DATA;
 * pso_ep3_recomplauncher_plan.md) everything Caelum writes goes there instead of next to the exe. */
static char s_data_dir[1100];
PSO_GFX_API const char* pso_gfx_data_dir(void) {
  if (!s_data_dir[0]) {
    const char* d = getenv("CAELUM_DATA_DIR");
    if (d && d[0]) {
      const size_t n = strlen(d);
#ifdef _WIN32
      const char* sep = "\\";
#else
      const char* sep = "/";
#endif
      snprintf(s_data_dir, sizeof s_data_dir, "%s%s", d, (d[n - 1] == '/' || d[n - 1] == '\\') ? "" : sep);
    } else {
      const char* base = SDL_GetBasePath();      /* UTF-8, ends with the separator; owned by SDL */
      snprintf(s_data_dir, sizeof s_data_dir, "%s", base ? base : "");
    }
  }
  return s_data_dir;
}
static int data_dir_given(void) {
  const char* d = getenv("CAELUM_DATA_DIR");
  return d && d[0];
}
static void portable_dirs(void) {
  const char* base = pso_gfx_data_dir();
  if (!base || !base[0]) return;
  snprintf(s_user_dir, sizeof s_user_dir, "%suser", base);
  snprintf(s_cache_dir, sizeof s_cache_dir, "%scache", base);
  SDL_CreateDirectory(s_user_dir);
  SDL_CreateDirectory(s_cache_dir);
}

/* Older development folders kept those files in %APPDATA%\Caelum (earlier Cardinal / ReRoll): a missing portable
 * user folder is filled once from there. Only reads that folder; never creates or changes anything outside. */
static void migrate_pref_dir(void) {
#ifdef _WIN32
  wchar_t base[MAX_PATH], from[MAX_PATH + 32], to[1100], pat[MAX_PATH + 32];
  DWORD n = GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH);
  if (n == 0 || n >= MAX_PATH || !s_user_dir[0]) return;
  MultiByteToWideChar(CP_UTF8, 0, s_user_dir, -1, to, 1100);
  {   /* only into an empty portable folder (portable_dirs just made it) */
    wchar_t probe[1200];
    WIN32_FIND_DATAW pf;
    _snwprintf(probe, 1200, L"%ls\\*.*", to);
    HANDLE ph = FindFirstFileW(probe, &pf);
    int has = 0;
    if (ph != INVALID_HANDLE_VALUE) {
      do { if (!(pf.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) has = 1; } while (!has && FindNextFileW(ph, &pf));
      FindClose(ph);
    }
    if (has) return;
  }
  _snwprintf(from, MAX_PATH + 32, L"%ls\\Caelum", base);
  if (GetFileAttributesW(from) == INVALID_FILE_ATTRIBUTES) _snwprintf(from, MAX_PATH + 32, L"%ls\\Cardinal", base);
  if (GetFileAttributesW(from) == INVALID_FILE_ATTRIBUTES) _snwprintf(from, MAX_PATH + 32, L"%ls\\ReRoll", base);
  if (GetFileAttributesW(from) == INVALID_FILE_ATTRIBUTES) return;
  _snwprintf(pat, MAX_PATH + 32, L"%ls\\*", from);
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(pat, &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    if (!_wcsnicmp(fd.cFileName, L"pipeline_cache", 14)) continue;   /* a cache, rebuilt in cache/ */
    wchar_t a[2 * MAX_PATH + 40], b[2 * MAX_PATH + 1140];
    _snwprintf(a, 2 * MAX_PATH + 40, L"%ls\\%ls", from, fd.cFileName);
    _snwprintf(b, 2 * MAX_PATH + 1140, L"%ls\\%ls", to, fd.cFileName);
    CopyFileW(a, b, TRUE);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
#endif
}

/* Aurora window + PAD, once. Returns 1 when open. */
int pso_gfx_open_window(const char* title) {
  static char* argv[] = {"Caelum", NULL};
  static AuroraConfig config;
  if (s_open) return 1;
  pso_install_crash_hooks();
  portable_dirs();
  if (!data_dir_given()) migrate_pref_dir();   /* never copies into a data folder (RecompLauncher's rules) */
  /* window/taskbar icon: icon resource 1 of the exe (caelum/res/caelum.rc) */
  SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
  SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
  config.appName = title ? title : "Caelum";
  /* Private replay/launcher checks must not share the player's GPU cache. */
  config.cachePath = getenv("PSO_GPU_CACHE_DIR");
  if (config.cachePath && !config.cachePath[0]) config.cachePath = NULL;
  if (!config.cachePath && s_cache_dir[0]) config.cachePath = s_cache_dir;   /* portable: <exe folder>/cache */
  if (s_user_dir[0]) config.userPath = s_user_dir;                          /* portable: <exe folder>/user */
  config.logCallback = &log_callback;
  {   /* PSO_WINDOW_SIZE=WxH: the window size for test runs that skip the launcher's ini (e.g. 1280x720 for widescreen) */
    const char* e = getenv("PSO_WINDOW_SIZE");
    unsigned w = 0, h = 0;
    if (e && sscanf(e, "%ux%u", &w, &h) == 2 && w >= 320 && h >= 240) { s_req_w = w; s_req_h = h; }
  }
  config.windowWidth = s_req_w;
  config.windowHeight = s_req_h;
  config.startFullscreen = s_req_fs != 0;
  {   /* Options > Video > Graphics backend (video.backend): 0 Auto, 1 Vulkan, 2 Direct3D 12, 3 Direct3D 11, 4 Software
       * (WARP on Windows, lavapipe on Linux). Auto and the explicit APIs fall back to the others and, when no GPU
       * backend works, to the software renderer. PSO_BACKEND=auto|vulkan|d3d12|d3d11|software overrides it (tests). */
    int b = s_req_backend;
    const char* e = getenv("PSO_BACKEND");
    if (e && e[0])
      b = !strcmp(e, "vulkan") ? 1 : !strcmp(e, "d3d12") ? 2 : !strcmp(e, "d3d11") ? 3 : !strcmp(e, "software") ? 4 : 0;
    config.desiredBackend = b == 1 ? BACKEND_VULKAN : b == 2 ? BACKEND_D3D12 : b == 3 ? BACKEND_D3D11 : BACKEND_AUTO;
    config.softwareRenderer = b == 4 ? 2 : 1;
  }
  config.vsync = s_req_vsync != 0;
  {   /* PSO_FLOAT_SCENE=0/1: HDR Rendering for test runs (else the launcher's ini, pso_launcher_window_prefs) */
    extern void aurora_pso_request_float_scene(int on);
    const char* e = getenv("PSO_FLOAT_SCENE");
    if (e && e[0]) aurora_pso_request_float_scene(atoi(e));
  }
  {   /* PSO_MSAA=N: the sample count for test runs */
    const char* e = getenv("PSO_MSAA");
    config.msaa = e && e[0] ? (uint32_t)atoi(e) : s_req_msaa;
  }
  pso_launcher_configure_input_storage();
  s_window = aurora_initialize(1, argv, &config).window;
  {   /* a software renderer (WARP / lavapipe): the heavy effects off for this session (pso_launcher.cpp) */
    extern int aurora_pso_software_renderer(void);
    extern void pso_launcher_software_limits(void);
    static const char* const names[] = {"Auto", "Direct3D 11", "Direct3D 12", "Metal", "Vulkan", "OpenGL", "OpenGL ES",
                                        "WebGPU", "Null"};
    const int be = (int)aurora_get_backend();
    const int sw = aurora_pso_software_renderer();
    fprintf(stdout, "  [gfx] graphics backend: %s%s\n", be >= 0 && be < 9 ? names[be] : "?",
            sw ? " (software renderer)" : "");
    fflush(stdout);
    if (sw) pso_launcher_software_limits();
  }
  {   /* PSO_INTERNAL_SCALE=N: the internal resolution for test runs that skip the launcher */
    extern void VISetFrameBufferScale(float scale);
    extern void aurora_pso_set_bloom(float strength);
    const char* bloom = getenv("PSO_BLOOM");   /* percent */
    if (bloom && bloom[0]) aurora_pso_set_bloom((float)atoi(bloom) / 100.f);
    extern void aurora_pso_set_tonemap(int mode, float exposure, float gamma, int contrast);
    const char* tonemap = getenv("PSO_TONEMAP");   /* mode,exposure stops,contrast,gamma: 0 off, 1 Filmic, 2 AgX */
    if (tonemap && tonemap[0]) {
      int mode = 0;
      float stops = 0.f;
      int contrast = 3;
      float gamma = 1.f;
      sscanf(tonemap, "%d,%f,%d,%f", &mode, &stops, &contrast, &gamma);
      aurora_pso_set_tonemap(mode, stops, gamma, contrast);
      {   /* PSO_TONEMAP_3D=1: "3D Only" (the UI keeps its colours) */
        extern void aurora_pso_set_tonemap_scope(int threeDOnly);
        const char* scope = getenv("PSO_TONEMAP_3D");
        aurora_pso_set_tonemap_scope(scope && scope[0] == '1');
      }
    }
    const char* params = getenv("PSO_BLOOM_PARAMS");   /* intensity,threshold,knee,clamp,diffusion */
    if (params && params[0]) {
      extern void aurora_pso_put_bloom(const float* in);
      float p[5] = {1.f, 0.8f, 0.5f, 1.f, 7.f};
      if (sscanf(params, "%f,%f,%f,%f,%f", &p[0], &p[1], &p[2], &p[3], &p[4]) == 5) aurora_pso_put_bloom(p);
    }
    const char* dof = getenv("PSO_DOF_PARAMS");   /* strength,focus range,max blur */
    if (dof && dof[0]) {
      extern void aurora_pso_put_dof(const float* in);
      float p[3] = {1.85f, 0.37f, 0.0084f};
      if (sscanf(dof, "%f,%f,%f", &p[0], &p[1], &p[2]) == 3) aurora_pso_put_dof(p);
    }
    const char* aa = getenv("PSO_POST_AA");
    if (aa && aa[0]) aurora_pso_set_post_aa(atoi(aa));
    const char* e = getenv("PSO_INTERNAL_SCALE");
    if (e && e[0]) VISetFrameBufferScale((float)atoi(e));
  }
  pso_gfx_fit_and_center();
  PADInit();
  PADSetKeyButtonBindings(0, s_keys);
  PADSetKeyAxisBindings(0, s_axes);
  PADSetKeyboardActive(0, 1);
  /* P2 keyboard input is opt-in. Keep the binding slots for INI overrides,
   * but supply no default keys (including analog triggers). */
  PADKeyButtonBinding keys2[PAD_BUTTON_COUNT];
  PADKeyAxisBinding axes2[PAD_AXIS_COUNT];
  memcpy(keys2,s_keys,sizeof keys2);
  memcpy(axes2,s_axes,sizeof axes2);
  for(int i=0;i<PAD_BUTTON_COUNT;i++) keys2[i].scancode=SDL_SCANCODE_UNKNOWN;
  for(int i=0;i<PAD_AXIS_COUNT;i++) axes2[i].scancode=SDL_SCANCODE_UNKNOWN;
  PADSetKeyButtonBindings(1,keys2);
  PADSetKeyAxisBindings(1,axes2);
  PADSetKeyboardActive(1,1);
  pso_launcher_apply_input();
  s_mouse_window_id = SDL_GetWindowID(s_window);
  SDL_AddEventWatch(mouse_watch, NULL);
  pso_overlay_install();
  pso_snapshot_feedback_init();
  s_open = 1;
  return 1;
}

int pso_gfx_poll_events(void) {
  if (!s_open) return 1;
  SDL_PumpEvents();
  /* Leave events queued for Aurora's normal frame processing. In particular,
   * early keyboard/controller input must not disappear during initialization. */
  if (SDL_HasEvent(SDL_EVENT_QUIT) || SDL_HasEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED)) s_exit = 1;
  return !s_exit;
}

extern void aurora_pso_set_widescreen(int on);     /* aurora-source patch (pso_ep3_widescreen_plan.md) */

int pso_gfx_init(const void* ram, unsigned ram_size, const char* title) {
  pso_gfx_open_window(title);
  {   /* PSO_WIDESCREEN=1 (launcher: Options > Video > Widescreen, ini video.widescreen) */
    const char* e = getenv("PSO_WIDESCREEN");
    aurora_pso_set_widescreen(e && e[0] && e[0] != '0');
  }
  pso_gfx_fit_and_center();
  GXAuroraSetGuestMemory(ram, ram_size);
  s_ram = ram;
  s_ram_size = ram_size;
  s_wheel_pending = 0.f;                   /* notches turned in the launcher are not menu steps */
  SDL_LockSpinlock(&s_mouse_motion_lock);
  pso_input_motion_clear(&s_mouse_motion);
  SDL_UnlockSpinlock(&s_mouse_motion_lock);
  mouse_motion_gate();
  SDL_SetAtomicInt(&s_quicksave_pending, 0); /* launcher key presses are not in-game saves */
  if (title && s_window) SDL_SetWindowTitle(s_window, title);
  return 1;
}

static unsigned char s_bg[640 * 480 * 4];
static unsigned s_bg_w, s_bg_h;
static int s_bg_pending;
static void draw_movie_quad(const void* rgba, unsigned w, unsigned h);

/* A movie picture to be drawn UNDER the next game frame (the game's own overlay objects - the credits text - are
 * drawn on top of it by that frame's FIFO). Copied; at most 640x480. */
int pso_gfx_movie_bg(const void* rgba, unsigned w, unsigned h) {
  if (!s_open || !rgba || w > 640 || h > 480) return 0;
  memcpy(s_bg, rgba, (size_t)w * h * 4);
  s_bg_w = w;
  s_bg_h = h;
  s_bg_pending = 1;
  return 1;
}

int pso_gfx_frame_masked(const void* fifo, unsigned size, int blackout) {
  if (!s_open) return 1;
  const AuroraEvent* event = aurora_update();
  while (event != NULL && event->type != AURORA_NONE) {
    if (event->type == AURORA_EXIT) s_exit = 1;
    ++event;
  }
  if (s_exit) return 0;
  if (!pso_overlay_frame_begin()) {                 /* overlay Quit Game */
    s_exit = 1;
    return 0;
  }
  pso_overlay_cursor_update(s_window, SDL_SetAtomicInt(&s_mouse_clicked, 0));
  mouse_motion_gate();
  if (!render_frame(fifo, size, blackout)) return 1;
  /* debug window Pause: the game thread waits here; the same frame is drawn again so the debug window and
   * Inspect stay live (guest memory does not change while the game is held) */
  if (pso_overlay_paused()) { fprintf(stdout, "  [gfx] debug Pause: game held\n"); fflush(stdout); }
  while (pso_overlay_paused() && !s_exit) {
    event = aurora_update();
    while (event != NULL && event->type != AURORA_NONE) {
      if (event->type == AURORA_EXIT) s_exit = 1;
      ++event;
    }
    if (s_exit || !pso_overlay_frame_begin()) { s_exit = 1; return 0; }
    pso_overlay_cursor_update(s_window, SDL_SetAtomicInt(&s_mouse_clicked, 0));
    render_frame(fifo, size, blackout);
    if (!pso_overlay_paused()) { fprintf(stdout, "  [gfx] debug Pause: resumed\n"); fflush(stdout); }
  }
  return 1;
}

extern float aurora_pso_wide_factor(void);
static volatile float s_wide_cache = 1.f;   /* widescreen factor, refreshed each frame on the render path */

/* "Snapshot" (launcher Controller Setup: a key, default F12, and/or a gamepad button): a PNG of the 3D scene without
 * the 2D interface, like the original game's snapshot (which saved to the memory card and needed a second
 * controller). Saved in snapshots/ next to the exe at the window's resolution (Aurora pso_snapshot.cpp). Only where
 * there is a 3D scene: not on the title screen, and not when the last frame drew fewer than 30 perspective draws. */
extern int pso_launcher_snapshot_scancode(void);
extern int pso_launcher_snapshot_button(void);
extern void aurora_pso_snapshot_request(const char* path);
extern void aurora_pso_debug_hide_ui(int hidden);
extern int pso_overlay_hide_ui(void);
extern unsigned aurora_pso_last_persp_draws(void);
/* Voice Chat input (launcher Controller Setup, default V and/or a gamepad button): held = talk in push-to-talk mode,
 * a press switches the microphone on/off in open-mic mode (gfx/voice). Not while typing or in the overlay. */
extern int pso_gfx_typing_on(void);
static void voice_key_poll(void) {
  int n = 0;
  const bool* st = SDL_GetKeyboardState(&n);
  const int sc = pso_voice_key_scancode();
  bool down = st && sc > 0 && sc < n && st[sc] && SDL_GetKeyboardFocus() != NULL && !pso_gfx_typing_on();
  const int nb = pso_voice_key_button();
  if (nb >= 0 && nb < SDL_GAMEPAD_BUTTON_COUNT) {
    const int index = PADGetIndexForPort(0);
    SDL_Gamepad* pad = index >= 0 ? PADGetSDLGamepadForIndex(index) : NULL;
    if (pad && SDL_GetGamepadButton(pad, (SDL_GamepadButton)nb)) down = true;
  }
  pso_voice_set_talk_key(down && !pso_overlay_captures_input());
}

/* "1st Person View" (launcher Controller Setup: a key, default Tab, and / or a gamepad button, default the right
 * stick pressed in): each press asks the host to switch the first-person view on or off (host.c fpv_*; the host decides
 * whether it may right now). Not while typing or in the overlay menu.
 * Developer builds: Tab is also the fast-forward key (pso_gfx_turbo). While the two share that key, a short tap (let
 * go within 250 ms) switches the view and a longer hold fast-forwards. */
extern int pso_launcher_fpv_scancode(void);
extern int pso_launcher_fpv_button(void);
static SDL_AtomicInt s_fpv_presses;
static Uint64 s_fpv_key_since;   /* when the shared key went down (0: it is up) */
static int fpv_key_shared(void) {
#ifdef PSO_DEBUG_BUILD
  return pso_launcher_fpv_scancode() == SDL_SCANCODE_TAB;
#else
  return 0;
#endif
}
static void fpv_poll(void) {
  static bool key_was, pad_was;
  int n = 0;
  const bool* st = SDL_GetKeyboardState(&n);
  const int sc = pso_launcher_fpv_scancode();
  const bool key = st && sc > 0 && sc < n && st[sc] && SDL_GetKeyboardFocus() != NULL;
  bool pad_down = false;
  const int nb = pso_launcher_fpv_button();
  if (nb >= 0 && nb < SDL_GAMEPAD_BUTTON_COUNT) {
    const int index = PADGetIndexForPort(0);
    SDL_Gamepad* pad = index >= 0 ? PADGetSDLGamepadForIndex(index) : NULL;
    if (pad && SDL_GetGamepadButton(pad, (SDL_GamepadButton)nb)) pad_down = true;
  }
  bool pressed = pad_down && !pad_was;
  if (fpv_key_shared()) {
    if (key && !key_was) s_fpv_key_since = SDL_GetTicks();
    if (!key && key_was && s_fpv_key_since && SDL_GetTicks() - s_fpv_key_since < 250) pressed = true;
    if (!key) s_fpv_key_since = 0;
  } else {
    if (key && !key_was) pressed = true;
    s_fpv_key_since = 0;
  }
  key_was = key;
  pad_was = pad_down;
  if (pressed && !pso_overlay_captures_input() && !pso_gfx_typing_on()) SDL_AddAtomicInt(&s_fpv_presses, 1);
}
/* 1: the player pressed the input since the last call (an odd number of times) */
PSO_GFX_API int pso_gfx_fpv_take(void) { return SDL_SetAtomicInt(&s_fpv_presses, 0) & 1; }

static void snapshot_poll(void) {
  static bool was;
  int n = 0;
  const bool* st = SDL_GetKeyboardState(&n);
  const int sc = pso_launcher_snapshot_scancode();
  bool down = st && sc > 0 && sc < n && st[sc] && SDL_GetKeyboardFocus() != NULL;
  const int nb = pso_launcher_snapshot_button();
  if (nb >= 0 && nb < SDL_GAMEPAD_BUTTON_COUNT) {
    const int index = PADGetIndexForPort(0);
    SDL_Gamepad* pad = index >= 0 ? PADGetSDLGamepadForIndex(index) : NULL;
    if (pad && SDL_GetGamepadButton(pad, (SDL_GamepadButton)nb)) down = true;
  }
  bool pressed = down && !was;
  was = down;
  {   /* PSO_SNAPSHOT_TEST=<frame>[:<count>[:<step>]]: press it at that rendered frame, or at <count> rendered frames
       * from there, every <step>th (default 1) (test aid: flicker hunts need every presented frame of a short stretch) */
    static unsigned frames;
    const char* e = getenv("PSO_SNAPSHOT_TEST");
    if (e) {
      const unsigned first = (unsigned)atoi(e);
      const char* colon = strchr(e, ':');
      const unsigned count = colon ? (unsigned)atoi(colon + 1) : 1u;
      const char* colon2 = colon ? strchr(colon + 1, ':') : NULL;
      const unsigned step = colon2 && atoi(colon2 + 1) > 0 ? (unsigned)atoi(colon2 + 1) : 1u;
      ++frames;
      if (frames >= first && (frames - first) % step == 0 && (frames - first) / step < count) pressed = true;
    }
  }
  if (!pressed || pso_overlay_captures_input()) return;
  if (on_title_scene() || aurora_pso_last_persp_draws() < 30) {
    fprintf(stdout, "  [snapshot] no 3D scene here - nothing saved\n");
    fflush(stdout);
    return;
  }
  const char* path = pso_snapshot_next_path();
  if (path && *path) aurora_pso_snapshot_request(path);
}
extern void aurora_pso_ui_interp_tags(const unsigned*,unsigned);
extern void aurora_pso_ui_interp_base(unsigned);
/* owner tags (battle widescreen by owner): GXBegin / sprite / display-list call chains of this frame's draws */
extern void aurora_pso_owner_tags(const unsigned*,unsigned);
extern void aurora_pso_owner_base(unsigned);
PSO_GFX_API void pso_gfx_owner_tags(const unsigned* tags,unsigned count){aurora_pso_owner_tags(tags,count);}
PSO_GFX_API void pso_gfx_ui_interp_tags(const unsigned* tags,unsigned count){aurora_pso_ui_interp_tags(tags,count);}
extern void aurora_pso_interp_present(float alpha, int newTick, const void* ram, unsigned ramSize);
extern void aurora_pso_interp_prescan(const void* fifo, unsigned size, const void* ram, unsigned ramSize);
extern void aurora_pso_interp_profile_end(void);
static int s_interp_on, s_interp_new;
static float s_interp_alpha = 1.f;
static int render_frame(const void* fifo, unsigned size, int blackout) {
  /* minimized or paused: the frame is dropped; the GPU state it would have set is lost, which
   * the game's per-frame state setup mostly repairs */
  s_movie_run = 0;
  if (!aurora_begin_frame()) return 0;
  aurora_pso_debug_hide_ui(pso_overlay_hide_ui());
  if (s_bg_pending) {
    /* movie picture first, then the game's commands (the host re-sends the whole GPU state before them) */
    static u8 fifo_mem[0x10000];
    s_bg_pending = 0;
    GXAuroraSetGuestMemory(NULL, 0);
    GXInit(fifo_mem, sizeof fifo_mem);
    draw_movie_quad(s_bg, s_bg_w, s_bg_h);
    GXAuroraSetGuestMemory(s_ram, s_ram_size);
  }
  {
    /* debug Inspect: record this frame's draws; Aurora processes the FIFO on a worker thread, so the records
     * are read after aurora_end_frame, with offsets made relative to this frame's FIFO bytes */
    const int inspect = pso_overlay_inspect_active();
    const unsigned base = aurora_pso_fifo_size();
    aurora_pso_inspect_begin(inspect);
    aurora_pso_ws_frame();                          /* widescreen screen markers: a new frame */
    s_wide_cache = aurora_pso_wide_factor();        /* for the exe's culling (game thread, see below) */
    if (size && !blackout) snapshot_poll();
    fpv_poll();
    voice_key_poll();         /* before the FIFO: a snapshot frame hides its 2D draws */
    if (s_interp_on && size) {   /* a dropped present (minimized) keeps the new tick pending */
      aurora_pso_interp_present(s_interp_alpha, s_interp_new, s_ram, s_ram_size);
      /* a new tick: find the characters drawn unblended this tick (a blink, per-character fallback) */
      if (s_interp_new) aurora_pso_interp_prescan(fifo, size, s_ram, s_ram_size);
      s_interp_new = 0;
    }
    aurora_pso_ui_interp_base(base);
    aurora_pso_owner_base(base);
    if (size) GXAuroraWriteFifo(fifo, size);
    pso_overlay_frame_draw();                       /* the ImGui debug window, over the game */
    if (blackout) aurora_end_frame_black();
    else aurora_end_frame();
    if(s_interp_on)aurora_pso_interp_profile_end();
    aurora_pso_inspect_begin(0);
    if (inspect) {
      unsigned n = 0, rs = 0;
      const void* d = aurora_pso_inspect_result(&n, &rs);
      pso_overlay_inspect_draws(d, n, rs, base);
      {
        unsigned pb = 0;
        const void* pal = aurora_pso_inspect_palettes(&pb);
        pso_overlay_inspect_palettes(pal, pb);
      }
    }
  }
  return 1;
}

static int s_typing;                           /* typing mode (defined with its code below) */
/* debug Inspect: called by the exe (host_gfx.c) */
int pso_gfx_inspect_active(void) { return pso_overlay_inspect_active(); }
void pso_gfx_inspect_tags(const unsigned* tags, unsigned count) { pso_overlay_inspect_tags(tags, count); }
void pso_gfx_set_symbolizer(const char* (*fn)(unsigned)) { pso_overlay_set_symbolizer(fn); }
/* widescreen: the share of the window the game's 640 spans (1 = 4:3 / off) - the exe widens the game's on-screen
 * culling tests by it (host.c, Nj_ProjectToScreen) */
/* the game thread calls these between frames, when Aurora may have no render target (city load crashed in
 * get_render_target_size), so they return the factor cached by the last rendered frame */
PSO_GFX_API float pso_gfx_wide_factor(void) { return s_wide_cache; }
/* the culling tests' X squeeze (host.c widescreen_cull_*): widescreen factor times the debug menu's cull strength */
extern float pso_overlay_cull_strength(void);
/* debug window Story tab <-> the exe (host.c story_service) */
extern int pso_overlay_story_poll(void);
extern void pso_overlay_story_status(int allowed, int side, int chapterHero, int chapterArkz);
extern int pso_overlay_story_easy(void);
PSO_GFX_API int pso_gfx_story_easy(void) { return pso_overlay_story_easy(); }
extern int pso_overlay_story_wanted(void);
PSO_GFX_API int pso_gfx_story_wanted(void) { return pso_overlay_story_wanted(); }
PSO_GFX_API int pso_gfx_story_poll(void) { return pso_overlay_story_poll(); }
/* the online notice (host.c online_request_hook): kind 1 = online needs the clean restart (OK / Cancel), 2 = online is
 * off in Mod Testing mode (OK); the answer is read once: -1 open, 0 Cancel, 1 OK */
extern int pso_overlay_notice(int kind);
extern int pso_overlay_notice_result(void);
PSO_GFX_API int pso_gfx_notice(int kind) { return pso_overlay_notice(kind); }
PSO_GFX_API int pso_gfx_notice_result(void) { return pso_overlay_notice_result(); }
/* the overlay's Quit Game saves first (pso_overlay.cpp quit_service, host.c quit_save_poll) */
extern void pso_overlay_quit_save_supported(int on);
extern int pso_overlay_quit_poll(void);
extern void pso_overlay_quit_answer(int answer);
PSO_GFX_API void pso_gfx_quit_save_supported(int on) { pso_overlay_quit_save_supported(on); }
PSO_GFX_API int pso_gfx_quit_poll(void) { return pso_overlay_quit_poll(); }
PSO_GFX_API void pso_gfx_quit_answer(int answer) { pso_overlay_quit_answer(answer); }
extern void pso_overlay_battle_status(const int* values, int count);
extern void pso_overlay_card_names(const char* text);
PSO_GFX_API void pso_gfx_battle_status(const int* values, int count) { pso_overlay_battle_status(values, count); }
PSO_GFX_API void pso_gfx_card_names(const char* text) { pso_overlay_card_names(text); }
extern int pso_overlay_noclip(void);
PSO_GFX_API int pso_gfx_noclip(void) { return pso_overlay_noclip(); }
/* debug Render tab: a camera bookmark's pose for the free camera (eye x y z, yaw, pitch), read once */
extern int pso_overlay_freecam_take(float* pose);
PSO_GFX_API int pso_gfx_freecam_take(float* pose) { return pso_overlay_freecam_take(pose); }
/* lighting debug tools: 1 while the exe should write draw-scope markers into the FIFO */
extern int pso_overlay_scope_markers(void);
PSO_GFX_API int pso_gfx_scope_markers(void) { return pso_overlay_scope_markers(); }
PSO_GFX_API void pso_gfx_story_status(int allowed, int side, int chapterHero, int chapterArkz) {
  pso_overlay_story_status(allowed, side, chapterHero, chapterArkz);
}
PSO_GFX_API float pso_gfx_cull_factor(void) { return s_wide_cache * pso_overlay_cull_strength(); }

/* for pso_overlay.cpp */
int pso_gfx_typing_on(void) { return s_typing; }
const unsigned char* pso_gfx_guest_ptr(unsigned addr, unsigned len) {
  addr &= 0x1FFFFFFFu;                              /* 0x80/0xC0 mirrors -> physical */
  if (!s_ram || addr + (unsigned long long)len > s_ram_size) return NULL;
  return (const unsigned char*)s_ram + addr;
}
unsigned pso_gfx_guest_u32(unsigned addr) {
  const unsigned char* p;
  if (!s_ram || addr < 0x80000000u || addr - 0x80000000u + 4 > s_ram_size) return 0;
  p = (const unsigned char*)s_ram + (addr - 0x80000000u);
  return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

int pso_gfx_frame(const void* fifo, unsigned size) {
  return pso_gfx_frame_masked(fifo, size, 0);
}

/* frame interpolation (host_gfx.c render thread): present a tick's FIFO with blend factor alpha (0 = the previous
 * tick's matrices, 1 = this tick's); new_tick = this tick's first present; ram = the guest RAM copy it reads */
extern void aurora_pso_latency_frame(const double* values);
PSO_GFX_API void pso_gfx_latency_frame(const double* values) { aurora_pso_latency_frame(values); }
PSO_GFX_API int pso_gfx_frame_interp(const void* fifo, unsigned size, int blackout, float alpha, int new_tick,
                                     const void* ram) {
  if (ram) s_ram = ram;
  s_interp_on = 1;
  s_interp_alpha = alpha;
  s_interp_new |= new_tick;
  const int r = pso_gfx_frame_masked(fifo, size, blackout);
  s_interp_on = 0;
  return r;
}

/* the quad itself (GX API on host pointers); GXInit first, as the game drives the GPU with raw FIFO bytes */
static void draw_movie_quad(const void* rgba, unsigned w, unsigned h) {
  static GXTexObj tex;
  static const GXColor black = {0, 0, 0, 0};
  f32 proj[4][4] = {{2, 0, 0, -1}, {0, -2, 0, 1}, {0, 0, -1, 0}, {0, 0, 0, 1}};   /* ortho 0..1, y down */
  f32 mv[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
  GXSetViewport(0, 0, 640, 480, 0, 1);
  GXSetScissor(0, 0, 640, 480);
  GXSetProjection(proj, GX_ORTHOGRAPHIC);
  GXLoadPosMtxImm(mv, GX_PNMTX0);
  GXSetCurrentMtx(GX_PNMTX0);
  GXClearVtxDesc();
  GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
  GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
  GXSetVtxAttrFmt(GX_VTXFMT7, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
  GXSetVtxAttrFmt(GX_VTXFMT7, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
  GXSetNumChans(0);
  GXSetNumTexGens(1);
  GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
  GXSetNumIndStages(0);
  GXSetNumTevStages(1);
  GXSetTevDirect(GX_TEVSTAGE0);
  GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
  GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
  GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
  GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
  GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
  GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
  GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
  GXSetZCompLoc(GX_TRUE);
  GXSetCullMode(GX_CULL_NONE);
  GXSetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 1.0f, black);
  GXSetColorUpdate(GX_TRUE);
  GXSetAlphaUpdate(GX_TRUE);
  GXSetDstAlpha(GX_FALSE, 0);
  GXInvalidateTexAll();
  GXInitTexObj(&tex, rgba, (u16)w, (u16)h, GX_TF_RGBA8_PC, GX_CLAMP, GX_CLAMP, GX_FALSE);
  GXInitTexObjLOD(&tex, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
  GXLoadTexObj(&tex, GX_TEXMAP0);
  GXBegin(GX_QUADS, GX_VTXFMT7, 4);
  GXPosition3f32(0.0f, 0.0f, 0.5f); GXTexCoord2f32(0.0f, 0.0f);
  GXPosition3f32(1.0f, 0.0f, 0.5f); GXTexCoord2f32(1.0f, 0.0f);
  GXPosition3f32(1.0f, 1.0f, 0.5f); GXTexCoord2f32(1.0f, 1.0f);
  GXPosition3f32(0.0f, 1.0f, 0.5f); GXTexCoord2f32(0.0f, 1.0f);
  GXEnd();
}

/* One movie picture: RGBA (host memory, top row first) as a quad over the whole 640x480 screen.
 * Drawn with the GX API on host pointers, so the guest-memory mode of the raw FIFO path is
 * switched off for this frame. It leaves its own GPU state behind: the caller re-sends the
 * game's (host_gfx.c hostgfx_movie_end). */
int pso_gfx_movie(const void* rgba, unsigned w, unsigned h) {
  if (!s_open) return 1;
  const AuroraEvent* event = aurora_update();
  while (event != NULL && event->type != AURORA_NONE) {
    if (event->type == AURORA_EXIT) s_exit = 1;
    ++event;
  }
  if (s_exit) return 0;
  /* Blocking movies bypass the normal game-frame path. Service the same host
   * menus here, including queued close/quit actions, even if presentation is
   * temporarily unavailable. Otherwise an already-open menu captures the pad
   * for the entire movie without ever processing its own input. */
  if (!pso_overlay_frame_begin()) { s_exit = 1; return 0; }
  pso_overlay_cursor_update(s_window, SDL_SetAtomicInt(&s_mouse_clicked, 0));
  mouse_motion_gate();
  if (!aurora_begin_frame()) return 1;
  GXAuroraSetGuestMemory(NULL, 0);
  if (!s_movie_run) {
    /* the game drives the GPU with raw FIFO bytes, so Aurora's GX API shadow (which skips
     * unchanged values) knows nothing of the real state: GXInit rewrites both to the defaults */
    static u8 fifo_mem[0x10000];
    GXInit(fifo_mem, sizeof fifo_mem);
    s_movie_run = 1;
  }
  draw_movie_quad(rgba, w, h);
  pso_overlay_frame_draw();
  aurora_end_frame();
  GXAuroraSetGuestMemory(s_ram, s_ram_size);
  return 1;
}

static unsigned s_last_buttons;                  /* PADStatus.button of the last pso_gfx_pad call */
static int s_pad_fresh;                          /* a pad was read since typing mode detached the keyboard */

/* ---- mouse in the game window: the wheel steps the menus like the D-pad (up / down), a left click is the A
 * button and a right click the B button wherever the pointer is, and on the title screens a click and the Space key are Start ("Press Start"). ----- */
static int s_wheel_pulse, s_wheel_gap, s_wheel_dir;

static float s_wheel_residual;                   /* fractions of a notch (smooth-scrolling wheels send small steps) */
static Uint64 s_wheel_last_ms;

/* A notch (or the first bit of a wheel gesture) steps the menu at once; the rest of a gesture counts whole notches, so
 * a smooth-scrolling wheel's small steps neither delay the first step nor multiply it. */
static int s_wheel_horizontal;                   /* the middle button toggles: wheel up / down = D-pad left / right */
static int s_wheel_axis;                         /* the axis of the pulse in progress (set when it starts) */

static bool mouse_watch(void* user, SDL_Event* e) {
  (void)user;
  /* Event watches can run off-thread. Only consume this window's deltas under
   * the lock; the normal frame/PAD paths decide focus and host-menu ownership. */
  if ((e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_MOUSE_LEAVE) &&
      e->window.windowID == s_mouse_window_id) {
    SDL_LockSpinlock(&s_mouse_motion_lock);
    s_mouse_motion_enabled = 0;
    pso_input_motion_clear(&s_mouse_motion);
    SDL_UnlockSpinlock(&s_mouse_motion_lock);
  }
  if (e->type == SDL_EVENT_MOUSE_MOTION && e->motion.windowID == s_mouse_window_id) {
    SDL_LockSpinlock(&s_mouse_motion_lock);
    if (s_mouse_motion_enabled)
    {
      const float k = 0.5f * (float)SDL_GetAtomicInt(&s_mouse_sensitivity) / 100.f;
      pso_input_motion_feed(&s_mouse_motion, e->motion.xrel * k, e->motion.yrel * k, SDL_GetTicks());
    }
    SDL_UnlockSpinlock(&s_mouse_motion_lock);
  }
  /* Native SDL key-down events name the window that received the press. Latch
   * at event time, before KEY_UP or a focus change can hide a short tap from
   * the slower game loop. No window queries here: event watches may run off
   * the main thread. Repeated key-downs while holding F5 must not save again.
   * Multiple taps while one save is still pending coalesce into that save. */
#ifdef PSO_DEBUG_BUILD
  if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_F5 &&
      !e->key.repeat && e->key.windowID != 0)
    SDL_SetAtomicInt(&s_quicksave_pending, 1);
#endif
  if (e->type == SDL_EVENT_KEY_DOWN && getenv("PSO_KEY_LOG")) {
    fprintf(stdout, "  [gfx] key down sc=%d mod=0x%x repeat=%d\n", (int)e->key.scancode, (unsigned)e->key.mod, (int)e->key.repeat);
    fflush(stdout);
  }
  if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && (e->key.mod & SDL_KMOD_ALT) &&
      (e->key.scancode == SDL_SCANCODE_RETURN || e->key.scancode == SDL_SCANCODE_KP_ENTER)) {
    s_alt_enter_held = 1;                        /* Alt+Enter: windowed <-> borderless fullscreen, on every screen */
    pso_launcher_toggle_fullscreen();
    return true;
  }
  if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT)
    SDL_SetAtomicInt(&s_mouse_clicked, 1);       /* client-area clicks only: the title bar sends no SDL button event */
  if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_MIDDLE) {
    s_wheel_horizontal = !s_wheel_horizontal;
    s_wheel_pending = 0.f;
    fprintf(stdout, "  [gfx] mouse wheel: %s menus\n", s_wheel_horizontal ? "horizontal (left / right)" : "vertical (up / down)");
    fflush(stdout);
    return true;
  }
  if (e->type != SDL_EVENT_MOUSE_WHEEL) return true;
  float y = e->wheel.y;
  if (e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) y = -y;
  if (y == 0.f) return true;
  static int last_dir;
  const int dir = y > 0 ? 1 : -1;
  const float mag = y > 0 ? y : -y;
  const Uint64 now = SDL_GetTicks();
  if (now - s_wheel_last_ms > 150 || dir != last_dir) {          /* a new gesture: step at once */
    const float whole = mag >= 1.f ? (float)(int)mag : 1.f;
    s_wheel_pending += dir * whole;
    s_wheel_residual = 0.f;
  } else {
    s_wheel_residual += mag;
    while (s_wheel_residual >= 1.f) { s_wheel_pending += dir; s_wheel_residual -= 1.f; }
  }
  last_dir = dir;
  s_wheel_last_ms = now;
  if (s_wheel_pending > 8.f) s_wheel_pending = 8.f;
  if (s_wheel_pending < -8.f) s_wheel_pending = -8.f;
  return true;
}

/* wheel up = D-pad up (or left in horizontal mode), wheel down = D-pad down (or right) */
static void wheel_dpad(PADStatus* st) {
  if (s_wheel_axis) st->button |= s_wheel_dir > 0 ? PAD_BUTTON_LEFT : PAD_BUTTON_RIGHT;
  else st->button |= s_wheel_dir > 0 ? PAD_BUTTON_UP : PAD_BUTTON_DOWN;
}

static unsigned guest_word(unsigned addr) {
  const unsigned o = addr & 0x1FFFFFFFu;
  if (!s_ram || o + 4 > s_ram_size) return 0;
  const unsigned char* b = (const unsigned char*)s_ram + o;
  return ((unsigned)b[0] << 24) | ((unsigned)b[1] << 16) | ((unsigned)b[2] << 8) | b[3];
}

/* The one PAL execution ABI is used with every source disc. */
static unsigned s_addr_scene = 0x80496520u, s_addr_mode = 0x8057A740u;
PSO_GFX_API void pso_gfx_set_build_addrs(unsigned scene, unsigned session_mode) {
  s_addr_scene = scene;
  s_addr_mode = session_mode;
}

static int on_title_scene(void) {
  return pso_input_on_title(guest_word(s_addr_scene), guest_word(s_addr_mode));
}

/* Aurora adds the keyboard's stick / trigger keys to the pad status and then, when a gamepad is connected, overwrites
 * the sticks and triggers with the gamepad's own values - so with a gamepad attached the I/J/K/L (stick) keys do
 * nothing. The keyboard's axis keys are added again here, after the read, so both devices work together. While typing
 * mode has detached the keyboard its bindings are not returned and nothing is added. */
static void merge_keyboard_axes(PADStatus* st, unsigned port) {
  u32 na = 0;
  int n = 0, v[6] = {0, 0, 0, 0, 0, 0};
  PADKeyAxisBinding* ka = PADGetKeyAxisBindings(port, &na);
  const bool* keys = SDL_GetKeyboardState(&n);
  if (!ka || !na || !keys || SDL_GetKeyboardFocus() == NULL) return;
  for (u32 i = 0; i < na; i++) {
    if (ka[i].scancode <= 0 || ka[i].scancode >= n || !keys[ka[i].scancode]) continue;
    switch (ka[i].padAxis) {
      case PAD_AXIS_LEFT_X_POS: v[0] += 127; break;
      case PAD_AXIS_LEFT_X_NEG: v[0] -= 127; break;
      case PAD_AXIS_LEFT_Y_POS: v[1] += 127; break;
      case PAD_AXIS_LEFT_Y_NEG: v[1] -= 127; break;
      case PAD_AXIS_RIGHT_X_POS: v[2] += 127; break;
      case PAD_AXIS_RIGHT_X_NEG: v[2] -= 127; break;
      case PAD_AXIS_RIGHT_Y_POS: v[3] += 127; break;
      case PAD_AXIS_RIGHT_Y_NEG: v[3] -= 127; break;
      case PAD_AXIS_TRIGGER_L: v[4] += 255; break;
      case PAD_AXIS_TRIGGER_R: v[5] += 255; break;
      default: break;
    }
  }
#define MERGE_S8(field, add) do { int t = (int)(field) + (add); (field) = (s8)(t < -127 ? -127 : t > 127 ? 127 : t); } while (0)
#define MERGE_U8(field, add) do { int t = (int)(field) + (add); (field) = (u8)(t > 255 ? 255 : t); } while (0)
  MERGE_S8(st->stickX, v[0]);
  MERGE_S8(st->stickY, v[1]);
  MERGE_S8(st->substickX, v[2]);
  MERGE_S8(st->substickY, v[3]);
  MERGE_U8(st->triggerLeft, v[4]);
  MERGE_U8(st->triggerRight, v[5]);
#undef MERGE_S8
#undef MERGE_U8
}

int pso_gfx_pads(unsigned char out[48]) {
  PADStatus st[PAD_CHANMAX];
  static int logged;
  if (!s_open) return 0;
  mouse_motion_gate();
  pso_launcher_apply_input();   /* cheap: only acts when the controller changed */
  PADRead(st);
  if (!logged) {
    logged = 1;
    const char* name = PADGetName(0);
    fprintf(stdout, "  [gfx] live input on port 0: %s + keyboard\n", name ? name : "no controller");
  }
  merge_keyboard_axes(&st[0],0);
  merge_keyboard_axes(&st[1],1);
  if (s_alt_enter_held) {                         /* until Enter is let go, the buttons bound to it stay up */
    int n = 0;
    const bool* keys = SDL_GetKeyboardState(&n);
    if (!keys || (!keys[SDL_SCANCODE_RETURN] && !keys[SDL_SCANCODE_KP_ENTER])) s_alt_enter_held = 0;
    else
      for (u32 port = 0; port < 2; port++) {
        u32 nb = 0;
        const PADKeyButtonBinding* kb = PADGetKeyButtonBindings(port, &nb);
        for (u32 i = 0; kb && i < nb; i++)
          if (kb[i].scancode == SDL_SCANCODE_RETURN || kb[i].scancode == SDL_SCANCODE_KP_ENTER)
            st[port].button &= (u16)~kb[i].padButton;
      }
  }
  if (SDL_GetKeyboardFocus() != NULL) {
    const int title = on_title_scene();
    const SDL_MouseButtonFlags mouse = SDL_GetMouseState(NULL, NULL);
    st[0].button |= pso_input_mouse_buttons(mouse,title);
    if (title) {
      int n = 0;
      const bool* keys = SDL_GetKeyboardState(&n);
      if (keys && keys[SDL_SCANCODE_SPACE]) st[0].button |= PAD_BUTTON_START;
    }
  }
  if (s_wheel_pulse > 0) {                        /* one notch = a short press of the D-pad, then a gap */
    wheel_dpad(&st[0]);
    if (--s_wheel_pulse == 0) s_wheel_gap = 1;
  } else if (s_wheel_gap > 0) {
    s_wheel_gap--;
  } else if (s_wheel_pending >= 1.f || s_wheel_pending <= -1.f) {
    s_wheel_dir = s_wheel_pending > 0 ? 1 : -1;
    s_wheel_axis = s_wheel_horizontal;
    s_wheel_pending += s_wheel_dir > 0 ? -1.f : 1.f;
    s_wheel_pulse = 2;
    wheel_dpad(&st[0]);
    s_wheel_pulse--;
  }
  SDL_LockSpinlock(&s_mouse_motion_lock);
  if (s_mouse_motion_enabled) {
    /* Wheel, keyboard and gamepad directions take priority over pending mouse
     * motion, rather than combining into an unintended diagonal. */
    if (st[0].button & (PAD_BUTTON_UP | PAD_BUTTON_DOWN | PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT))
      pso_input_motion_clear(&s_mouse_motion);
    else st[0].button |= (u16)pso_input_motion_read(&s_mouse_motion, SDL_GetTicks());
  }
  SDL_UnlockSpinlock(&s_mouse_motion_lock);
  if (pso_overlay_captures_input()) {               /* the overlay owns the input: the running game sees idle pads */
    for (int ch = 0; ch < 2; ch++) {
      st[ch].button = 0;
      st[ch].stickX = st[ch].stickY = st[ch].substickX = st[ch].substickY = 0;
      st[ch].triggerLeft = st[ch].triggerRight = st[ch].analogA = st[ch].analogB = 0;
    }
    s_wheel_pending = 0.f;
    s_wheel_pulse = s_wheel_gap = 0;
  }
  s_last_buttons = st[0].button;
  s_pad_fresh = 1;
  memset(out,0,48);
  for(int ch=0;ch<4;ch++) {
    unsigned char* p=out+ch*12;
    if(ch>=2) {p[10]=255;continue;}
    p[0]=(unsigned char)(st[ch].button>>8);p[1]=(unsigned char)st[ch].button;
    p[2]=(unsigned char)st[ch].stickX;p[3]=(unsigned char)st[ch].stickY;
    p[4]=(unsigned char)st[ch].substickX;p[5]=(unsigned char)st[ch].substickY;
    p[6]=st[ch].triggerLeft;p[7]=st[ch].triggerRight;
    p[8]=st[ch].analogA;p[9]=st[ch].analogB;
    /* Two logical controllers remain inserted even with all sources cleared. */
  }
  return 1;
}

/* Legacy single-port entry point for older runtimes. */
int pso_gfx_pad(unsigned char out[12]) {
  unsigned char pads[48];
  if(!pso_gfx_pads(pads)) return 0;
  memcpy(out,pads,12);return 1;
}

/* ---- typing mode (the GameCube ASCII keyboard stand-in) ------------------------------------------------------
 * While the player types, the PC keyboard stops driving the pad (PADSetKeyboardActive off) and its keys are reported
 * as the GameCube keyboard's scan codes (the numbering Dolphin's SI_DeviceKeyboard and the game's own driver at
 * 0x8049AA10 share). */
extern int pso_launcher_typing_scancode(void);   /* the "Toggle typing" key of the launcher's controller setup */
static int s_typing;

static const struct { SDL_Scancode sc; unsigned char gc; } s_gckeys[] = {
    /* modifiers first: three slots are all a packet has, and a letter must not push Shift out */
    {SDL_SCANCODE_LSHIFT, 0x54}, {SDL_SCANCODE_RSHIFT, 0x55}, {SDL_SCANCODE_LCTRL, 0x56}, {SDL_SCANCODE_RCTRL, 0x56},
    {SDL_SCANCODE_RALT, 0x57}, {SDL_SCANCODE_LALT, 0x57},
    {SDL_SCANCODE_HOME, 0x06}, {SDL_SCANCODE_END, 0x07},
    {SDL_SCANCODE_A, 0x10}, {SDL_SCANCODE_B, 0x11}, {SDL_SCANCODE_C, 0x12}, {SDL_SCANCODE_D, 0x13},
    {SDL_SCANCODE_E, 0x14}, {SDL_SCANCODE_F, 0x15}, {SDL_SCANCODE_G, 0x16}, {SDL_SCANCODE_H, 0x17},
    {SDL_SCANCODE_I, 0x18}, {SDL_SCANCODE_J, 0x19}, {SDL_SCANCODE_K, 0x1A}, {SDL_SCANCODE_L, 0x1B},
    {SDL_SCANCODE_M, 0x1C}, {SDL_SCANCODE_N, 0x1D}, {SDL_SCANCODE_O, 0x1E}, {SDL_SCANCODE_P, 0x1F},
    {SDL_SCANCODE_Q, 0x20}, {SDL_SCANCODE_R, 0x21}, {SDL_SCANCODE_S, 0x22}, {SDL_SCANCODE_T, 0x23},
    {SDL_SCANCODE_U, 0x24}, {SDL_SCANCODE_V, 0x25}, {SDL_SCANCODE_W, 0x26}, {SDL_SCANCODE_X, 0x27},
    {SDL_SCANCODE_Y, 0x28}, {SDL_SCANCODE_Z, 0x29},
    {SDL_SCANCODE_1, 0x2A}, {SDL_SCANCODE_2, 0x2B}, {SDL_SCANCODE_3, 0x2C}, {SDL_SCANCODE_4, 0x2D},
    {SDL_SCANCODE_5, 0x2E}, {SDL_SCANCODE_6, 0x2F}, {SDL_SCANCODE_7, 0x30}, {SDL_SCANCODE_8, 0x31},
    {SDL_SCANCODE_9, 0x32}, {SDL_SCANCODE_0, 0x33},
    {SDL_SCANCODE_MINUS, 0x34}, {SDL_SCANCODE_EQUALS, 0x35}, {SDL_SCANCODE_LEFTBRACKET, 0x37},
    {SDL_SCANCODE_RIGHTBRACKET, 0x38}, {SDL_SCANCODE_SEMICOLON, 0x39}, {SDL_SCANCODE_APOSTROPHE, 0x3A},
    {SDL_SCANCODE_COMMA, 0x3C}, {SDL_SCANCODE_PERIOD, 0x3D}, {SDL_SCANCODE_SLASH, 0x3E},
    {SDL_SCANCODE_BACKSLASH, 0x52}, {SDL_SCANCODE_GRAVE, 0x4F},
    {SDL_SCANCODE_ESCAPE, 0x4C}, {SDL_SCANCODE_DELETE, 0x4E}, {SDL_SCANCODE_BACKSPACE, 0x50},
    {SDL_SCANCODE_TAB, 0x51}, {SDL_SCANCODE_SPACE, 0x59},
    {SDL_SCANCODE_LEFT, 0x5C}, {SDL_SCANCODE_DOWN, 0x5D}, {SDL_SCANCODE_UP, 0x5E}, {SDL_SCANCODE_RIGHT, 0x5F},
    {SDL_SCANCODE_RETURN, 0x61}, {SDL_SCANCODE_KP_ENTER, 0x61},
};

/* typing mode on: the keyboard no longer maps to the pad. Off: it does again. */
void pso_gfx_set_typing(int on) {
  on = on != 0;
  if (!s_open || on == s_typing) return;
  s_typing = on;
  s_pad_fresh = 0;                                 /* the last read still holds the keyboard's keys */
  PADSetKeyboardActive(0, !on);
  PADSetKeyboardActive(1, !on);
}

/* the "Toggle typing" key is down (and the game has keyboard focus) */
int pso_gfx_typing_key_down(void) {
  int n = 0;
  const bool* st = SDL_GetKeyboardState(&n);
  const int sc = pso_launcher_typing_scancode();
  return s_open && st && sc > 0 && sc < n && st[sc] && SDL_GetKeyboardFocus() != NULL && !on_title_scene() &&
         !pso_overlay_captures_input();
}

/* GameCube scan codes of the keys held now (up to `max`, modifiers first); 0 keys without focus */
int pso_gfx_kbd_scan(unsigned char* out, int max) {
  int n = 0, cnt = 0;
  const bool* st = SDL_GetKeyboardState(&n);
  if (!s_open || !st || SDL_GetKeyboardFocus() == NULL || pso_overlay_captures_input()) return 0;
  for (size_t i = 0; i < sizeof s_gckeys / sizeof s_gckeys[0] && cnt < max; i++) {
    if (s_gckeys[i].sc >= n || !st[s_gckeys[i].sc]) continue;
    if (s_alt_enter_held && s_gckeys[i].gc == 0x61) continue;   /* the Enter of Alt+Enter is not typed */
    int dup = 0;
    for (int k = 0; k < cnt; k++) dup |= out[k] == s_gckeys[i].gc;
    if (!dup) out[cnt++] = s_gckeys[i].gc;
  }
  return cnt;
}

/* the Z trigger of the connected gamepad is held (read at the last pso_gfx_pad) */
int pso_gfx_pad_z_down(void) { return s_pad_fresh && (s_last_buttons & PAD_TRIGGER_Z) != 0; }

int pso_gfx_turbo(void) {
#ifndef PSO_DEBUG_BUILD
  return 0;                                      /* Tab fast-forward desyncs online play: developers only */
#endif
  int n = 0;
  const bool* keys = SDL_GetKeyboardState(&n);
  if (!s_open || !keys || n <= SDL_SCANCODE_TAB) return 0;
  /* Tab is also "1st Person View" by default: then only a hold of 250 ms or more fast-forwards (fpv_poll) */
  if (fpv_key_shared() && !(s_fpv_key_since && SDL_GetTicks() - s_fpv_key_since >= 250)) return 0;
  return keys[SDL_SCANCODE_TAB] && SDL_GetKeyboardFocus() == s_window;
}

int pso_gfx_has_focus(void) {
  if (!s_open || !s_window) return 1;
  const SDL_WindowFlags f = SDL_GetWindowFlags(s_window);
  return (f & SDL_WINDOW_INPUT_FOCUS) && !(f & SDL_WINDOW_MINIMIZED) && !(f & SDL_WINDOW_HIDDEN);
}

/* The game's rumble request for one player (PADControlMotor: 0 stop, 1 rumble, 2 hard stop), passed to Aurora's
 * PADControlMotor, which rumbles the gamepad Controller Setup assigned to that player (SDL_RumbleGamepad; a GameCube
 * adapter's motor bit). The game asks every frame: only changes go on, and while the window is not focused the motors
 * stay off. Called on the game thread like the pad reads. */
int pso_gfx_rumble(unsigned chan, unsigned cmd) {
  static int s_motor[PAD_CHANMAX] = {-1, -1, -1, -1};
  if (!s_open || chan >= PAD_CHANMAX) return 0;
  const int want = cmd == PAD_MOTOR_RUMBLE && pso_gfx_has_focus();
  if (want == s_motor[chan]) return 1;
  s_motor[chan] = want;
  PADControlMotor(chan, want ? PAD_MOTOR_RUMBLE : PAD_MOTOR_STOP);
  return 1;
}

void pso_gfx_set_title(const char* title) {
  if (s_open && s_window && title) SDL_SetWindowTitle(s_window, title);
}

unsigned pso_gfx_hotkeys(void) {
  if (!s_open) return 0;
  /* Atomic exchange cannot lose a key-down racing this read. A press arriving
   * afterwards remains pending for the next game frame / safe batch boundary. */
  return SDL_SetAtomicInt(&s_quicksave_pending, 0) ? 1u : 0u;
}

void pso_gfx_shutdown(void) {
  if (!s_open) return;
  SDL_LockSpinlock(&s_mouse_motion_lock);
  s_mouse_motion_enabled = 0;
  pso_input_motion_clear(&s_mouse_motion);
  SDL_UnlockSpinlock(&s_mouse_motion_lock);
  s_ram = NULL;
  SDL_RemoveEventWatch(mouse_watch, NULL);
  pso_snapshot_feedback_shutdown();
  pso_voice_stop();
  aurora_shutdown();
  SDL_SetAtomicInt(&s_quicksave_pending, 0);
  s_open = 0;
}

extern int pso_overlay_record_poll(void);
extern void pso_overlay_record_status(int,const char*);
PSO_GFX_API int pso_gfx_record_poll(void) { return pso_overlay_record_poll(); }
PSO_GFX_API void pso_gfx_record_status(int state,const char* text) { pso_overlay_record_status(state,text); }

extern void pso_overlay_record_name(char*,unsigned);
PSO_GFX_API void pso_gfx_record_name(char* out,unsigned cap) { pso_overlay_record_name(out,cap); }

extern int pso_overlay_hide_player(void);
PSO_GFX_API int pso_gfx_hide_player(void) { return pso_overlay_hide_player(); }
extern int pso_overlay_slow_loading(void);
PSO_GFX_API int pso_gfx_slow_loading(void) { return pso_overlay_slow_loading(); }

/* Caelum voice chat (gfx/voice, pso_ep3_caelum_voice_chat.md): the host passes the server's voice messages (F2 flags
 * 0x10-0x13) in, sends what pso_gfx_voice_take returns, and reports positions for distance fading. */
void pso_gfx_voice_server(unsigned flag, const void* data, unsigned size) { pso_voice_server(flag, data, size); }
unsigned pso_gfx_voice_take(unsigned* flag, void* out, unsigned cap) { return pso_voice_take(flag, out, cap); }
void pso_gfx_voice_online(int online) { pso_voice_online(online); }
void pso_gfx_voice_positions(const float* listener6, const unsigned* slots, const float* xyz, const char* names24,
                             unsigned count, int valid) {
  pso_voice_set_positions(listener6, slots, xyz, names24, count, valid);
}
int pso_gfx_voice_talk_alpha(unsigned slot) { return pso_voice_talk_alpha(slot); }
void pso_gfx_voice_played(const short* stereo, unsigned frames) { pso_voice_played(stereo, frames); }

/* ---- game sound output through SDL3 (pso_gfx.h pso_gfx_audio_*): the Linux exe has no audio API of its own ---- */
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>
static SDL_AudioStream* s_game_audio;
int pso_gfx_audio_open(unsigned rate) {
  if (s_game_audio) return 1;
  if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    printf("  [audio] SDL audio unavailable: %s\n", SDL_GetError());
    return 0;
  }
  SDL_AudioSpec spec;
  spec.format = SDL_AUDIO_S16;
  spec.channels = 2;
  spec.freq = (int)rate;
  s_game_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
  if (!s_game_audio) {
    printf("  [audio] no SDL playback device: %s\n", SDL_GetError());
    return 0;
  }
  SDL_ResumeAudioStreamDevice(s_game_audio);
  return 1;
}
int pso_gfx_audio_queued(void) {
  if (!s_game_audio) return 0;
  const int bytes = SDL_GetAudioStreamQueued(s_game_audio);
  return bytes > 0 ? bytes / 4 : 0;
}
int pso_gfx_audio_push(const short* stereo, unsigned frames) {
  return s_game_audio && SDL_PutAudioStreamData(s_game_audio, stereo, (int)(frames * 4u));
}
void pso_gfx_audio_close(void) {
  if (s_game_audio) SDL_DestroyAudioStream(s_game_audio);
  s_game_audio = NULL;
}
