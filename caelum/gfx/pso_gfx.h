/* pso_gfx.dll - the recomp's renderer (rendering bring-up).
 *
 * Built with MSVC inside the Aurora build tree (caelum/gfx/CMakeLists.txt); the gcc-built
 * recomp loads it at run time (host.c, PSO_GFX=<path to pso_gfx.dll>) and talks to it through
 * this plain C interface only - Aurora's Dawn/SDL3 packages are MSVC builds, so they cannot be
 * linked into the gcc executable directly.
 *
 * The recomp hands over, once per game frame, the raw bytes the game wrote to the GPU's
 * write-gather pipe (0xCC008xxx); Aurora's command processor decodes them (with the aurora-source
 * guest-memory patches: vertex arrays, textures, display lists and EFB copies resolve into the
 * guest RAM block given to pso_gfx_init).
 */
#ifndef PSO_GFX_H
#define PSO_GFX_H

#ifdef _WIN32
#  ifdef PSO_GFX_BUILD
#    define PSO_GFX_API __declspec(dllexport)
#  else
#    define PSO_GFX_API __declspec(dllimport)
#  endif
#else
#  define PSO_GFX_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Service OS events between game frames without consuming queued game input.
 * Main/video thread only. Returns zero when the window was asked to close. */
PSO_GFX_API int pso_gfx_poll_events(void);

/* Opens the window. ram = guest RAM (big-endian, physical address & 0x1FFFFFFF = offset); it must
 * stay valid until pso_gfx_shutdown. Returns 1 on success. */
PSO_GFX_API int pso_gfx_init(const void* ram, unsigned ram_size, const char* title);

/* Renders one game frame from its FIFO bytes and presents it. Returns 0 once the window was
 * closed (the caller should stop), 1 otherwise. */
PSO_GFX_API int pso_gfx_frame(const void* fifo, unsigned size);
/* guest addresses of the scene id and the session mode word in the running game build (PAL 0x80496520 / 0x8057A740) */
PSO_GFX_API void pso_gfx_set_build_addrs(unsigned scene, unsigned session_mode);

PSO_GFX_API void pso_gfx_shutdown(void);
/* Same game command execution as pso_gfx_frame; blackout affects final presentation only. */
PSO_GFX_API int pso_gfx_frame_masked(const void* fifo, unsigned size, int blackout);

/* Live input (rendering phase step 2): fills out[12] with channel 0 as a GameCube PADStatus
 * (big-endian button word at +0, s8 sticks +2..5, triggers +6/+7, analog A/B +8/+9, err +0x0A)
 * from Aurora's input - an SDL gamepad on port 0 and the keyboard (bindings in pso_gfx.c).
 * Returns 1 when a controller or the keyboard is attached. The state is the one sampled by the
 * last pso_gfx_frame (it pumps the window events). */
PSO_GFX_API int pso_gfx_pad(unsigned char out[12]);
/* Four packed guest PADStatus records; ports 0/1 are always inserted. */
PSO_GFX_API int pso_gfx_pads(unsigned char out[48]);

/* Frame pacing (rendering phase step 3): 1 while the fast-forward key (Tab) is held in the
 * window - the host then stops pacing the game to 60 Hz. */
PSO_GFX_API int pso_gfx_turbo(void);
/* 1 while the game window is the active window (has keyboard focus and is not minimized): "Mute audio when in
 * background" silences the host mixer while this is 0. */
PSO_GFX_API int pso_gfx_has_focus(void);
/* Sets the window title (the host shows its fps / speed there). */
PSO_GFX_API void pso_gfx_set_title(const char* title);
/* Hotkeys pressed since the last call (edges, window focused): bit 0 = F5 (quick save). */
PSO_GFX_API unsigned pso_gfx_hotkeys(void);
/* Typing mode (GameCube keyboard stand-in): while on, the PC keyboard no longer drives the pad. */
PSO_GFX_API void pso_gfx_set_typing(int on);
/* 1 while the launcher's "Toggle typing" key is held (the window has keyboard focus). */
PSO_GFX_API int pso_gfx_typing_key_down(void);
/* GameCube keyboard scan codes (Dolphin / the game's driver numbering) of the keys held now, modifiers first. */
PSO_GFX_API int pso_gfx_kbd_scan(unsigned char* out, int max);
/* The game's PADControlMotor(chan, cmd) for that player's gamepad (0 stop, 1 rumble, 2 hard stop); only changes are
 * sent, and the motors stay off while the window is not focused. 0 = no window. */
PSO_GFX_API int pso_gfx_rumble(unsigned chan, unsigned cmd);
/* 1 while the connected gamepad's Z trigger is held (as of the last pso_gfx_pad). */
PSO_GFX_API int pso_gfx_pad_z_down(void);
/* One movie picture (RGBA, host memory) over the whole screen, presented at once. 0 = the window
 * was closed. The GPU state it sets is not the game's: re-send that before the next game frame. */
PSO_GFX_API int pso_gfx_movie(const void* rgba, unsigned w, unsigned h);
PSO_GFX_API int pso_gfx_movie_bg(const void* rgba, unsigned w, unsigned h);

/* ---- launcher and disc access (pso_launcher.cpp) --------------------------------------------
 * Disc images: everything libnod reads (ISO / GCM, WBFS, RVZ / WIA, CISO, GCZ, NFS, TGC ...). */
/* Checks a disc image file. Returns 1 when it opens as a GameCube disc and fills `id` (6 characters + NUL) and
 * `title`; 0 and a message in `err` otherwise. */
PSO_GFX_API int pso_disc_probe(const char* path, char* id, int idcap, char* title, int titlecap, char* err, int errcap);
/* Random access to the disc's bytes (the decoded image, as a plain GCM would be). NULL on failure. */
PSO_GFX_API void* pso_disc_open(const char* path);
PSO_GFX_API int pso_disc_read(void* disc, unsigned long long offset, void* buf, unsigned len);   /* 1 = all bytes read */
PSO_GFX_API unsigned long long pso_disc_size(void* disc);
PSO_GFX_API void pso_disc_close(void* disc);
/* Opens the window and shows the launcher (splash with Start Game / Options / Controller Setup / Card Library)
 * until the player starts the game or closes the window. launcher_dir holds launcher.rml and its graphics;
 * ini_path is the settings file (caelum.ini); the window then stays open for pso_gfx_init. 1 = start the game. */
PSO_GFX_API int pso_launcher_run(const char* launcher_dir, const char* ini_path, const char* disc_path);
/* The launcher exe (no game code): hide the launcher window while CaelumGame.exe runs, show it again afterwards
 * (pso_launcher_run then runs the same window once more). */
PSO_GFX_API void pso_launcher_hide(void);
/* The build page: runs `command` (the builder with --progress) in `cwd` and shows its progress. 1 = built, 0 = back to
 * the launcher (cancelled, or failed and Back), 2 = Retry, -1 = the window was closed. */
PSO_GFX_API int pso_launcher_build(const char* launcher_dir, const char* ini_path, const char* command, const char* cwd);
/* The same build without a window (Caelum --prepare): "progress <0..1> <text>" lines on stdout. Returns the builder's
 * exit code (0 = built). */
PSO_GFX_API int pso_launcher_build_cli(const char* command, const char* cwd);
/* The folder Caelum writes to (UTF-8, ends with a separator): CAELUM_DATA_DIR when the launcher set one (--data,
 * RecompLauncher), else the exe folder. */
PSO_GFX_API const char* pso_gfx_data_dir(void);
PSO_GFX_API void pso_launcher_show(void);
/* The self-updater (pso_ep3_updater_plan.md): the launcher exe hands over the check command (tools/caelum_update.py
 * check, run once per process in the background while the main page shows; a newer release shows a banner whose Update
 * button makes pso_launcher_run return 3). pso_launcher_update runs `command` (caelum_update.py download) on the update
 * page: 1 = downloaded and unpacked, 0 = cancelled / failed and Back, -1 = the window was closed. */
PSO_GFX_API void pso_launcher_set_update(const char* check_command, const char* cwd);
PSO_GFX_API int pso_launcher_update(const char* launcher_dir, const char* ini_path, const char* command, const char* cwd);
/* Host-owned picker validates and persists a replacement; NULL result means unchanged.
 * The returned UTF-8 path stays valid until the next picker call. Register before showing the UI. */
PSO_GFX_API void pso_launcher_set_disc_picker(const char* (*picker)(void));
/* The window size to ask for when the window opens (0 = Aurora's default). Call before the first window use. */
PSO_GFX_API void pso_gfx_request_window_size(unsigned w, unsigned h);
/* Start fullscreen (1) or windowed (0) when the window opens. Call before the first window use. */
PSO_GFX_API void pso_gfx_request_fullscreen(int on);
/* Graphics backend and vsync of the window pso_gfx_open_window creates (call before it): backend 0 = Aurora's
 * automatic choice, 1 = Vulkan, 2 = Direct3D 12 (an unavailable one falls back to the automatic choice). */
PSO_GFX_API void pso_gfx_request_backend(int backend);
PSO_GFX_API void pso_gfx_request_vsync(int on);
/* MSAA sample count of that window (Aurora drops an unsupported count to the next one it can create). */
PSO_GFX_API void pso_gfx_request_msaa(unsigned samples);
/* Post-process anti-aliasing of the 3D scene: 0 off, 1 FXAA, 2 SMAA. */
PSO_GFX_API void pso_gfx_request_post_aa(int mode);
PSO_GFX_API void pso_gfx_request_shadow_quality(int quality);
PSO_GFX_API void pso_gfx_set_mouse_sensitivity(int percent);   /* menu mouse navigation, 0-100 percent (0 = disabled, 100 = default) */
/* The follow camera's eye-to-target distance this tick: depth of field focuses there. */
PSO_GFX_API void pso_gfx_dof_camera(float distance);
PSO_GFX_API void pso_gfx_dof_battle(float distance);   /* battle overview camera: eye to look-at distance */
/* Shows a modal-ish message in the window's own style (used for "not a PSO Episode III disc"). */
PSO_GFX_API void pso_message_box(const char* title, const char* text);

/* Caelum voice chat (gfx/voice): the server's voice messages (F2 flags 0x10 config, 0x12 roster, 0x13 signal) in;
 * pso_gfx_voice_take returns the next message for the server (flag + payload, 0 when none); online 0 when leaving
 * the server; positions: listener6 = position xyz + camera right xyz, then room members by Guild Card (valid only in
 * the lobby / city; battles do not fade). */
PSO_GFX_API void pso_gfx_voice_server(unsigned flag, const void* data, unsigned size);
PSO_GFX_API unsigned pso_gfx_voice_take(unsigned* flag, void* out, unsigned cap);
PSO_GFX_API void pso_gfx_voice_online(int online);
PSO_GFX_API void pso_gfx_voice_positions(const float* listener6, const unsigned* slots, const float* xyz,
                                         const char* names24, unsigned count, int valid);
/* the talking icon left of a lobby name tag (port/render/text.c): 0..255, fading, for lobby slot `slot` */
PSO_GFX_API int pso_gfx_voice_talk_alpha(unsigned slot);
/* the game's sound mix as it goes to the speakers (48 kHz stereo 16-bit, host_audio.c), for echo cancellation */
PSO_GFX_API void pso_gfx_voice_played(const short* stereo, unsigned frames);
/* The game's sound output through SDL3 (host_audio.c on Linux; Windows keeps waveOut in the exe): 48 kHz-class stereo
 * 16-bit. open: 1 = a playback device is open. queued: frames waiting to be played. push: 1 = queued. */
PSO_GFX_API int pso_gfx_audio_open(unsigned rate);
PSO_GFX_API int pso_gfx_audio_queued(void);
PSO_GFX_API int pso_gfx_audio_push(const short* stereo, unsigned frames);
PSO_GFX_API void pso_gfx_audio_close(void);

/* Function-pointer types for GetProcAddress (host.c). */
typedef int (*pso_gfx_init_fn)(const void*, unsigned, const char*);
PSO_GFX_API void pso_launcher_set_live_options(void (*changed)(const char*, const char*));
PSO_GFX_API void pso_gfx_latency_frame(const double* values); /* optional ten-double diagnostic context */
typedef int (*pso_gfx_frame_fn)(const void*, unsigned);
typedef void (*pso_gfx_shutdown_fn)(void);
typedef int (*pso_gfx_pad_fn)(unsigned char*);
typedef int (*pso_gfx_turbo_fn)(void);
typedef void (*pso_gfx_set_title_fn)(const char*);
typedef unsigned (*pso_gfx_hotkeys_fn)(void);

PSO_GFX_API int pso_gfx_hide_player(void); /* debug Misc: hide the local avatar render passes */
PSO_GFX_API int pso_gfx_fpv_take(void);    /* 1: the "1st Person View" input was pressed since the last call (host.c fpv_*) */
PSO_GFX_API int pso_gfx_slow_loading(void); /* debug Misc: hold native loading animation */

#ifdef __cplusplus
}
#endif

#endif
