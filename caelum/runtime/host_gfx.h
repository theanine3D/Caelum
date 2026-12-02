/* host_gfx - live rendering for the recomp (PSO_GFX, rendering bring-up); see host_gfx.c. */
#ifndef HOST_GFX_H
#define HOST_GFX_H

/* 1 when PSO_GFX named a pso_gfx.dll that loaded (checked once) */
int hostgfx_enabled(void);
/* one write to the write-gather pipe: size bytes of value, big-endian; ram = guest RAM (palette
 * loads are captured from it as they are issued) */
void hostgfx_write(const void* ram, unsigned ram_size, unsigned long long value, unsigned size);
/* end of a game frame: render the buffered bytes. 0 = the window was closed */
void hostgfx_hold_tick(void);   /* keep the last picture for the tick being built (host_gfx.c) */
int hostgfx_frame(const void* ram, unsigned ram_size);
/* Debug Inspect (pso_ep3_overlay_debug.md): 1 while the debug menu's Inspect mode wants draw tags this frame.
 * hostgfx_inspect_tag records, at a guest GXBegin / GXCallDisplayList entry, the FIFO position and the guest call
 * chain (lr, then the stack back-chain from r1) and r3; they go to pso_gfx.dll with the frame. */
int hostgfx_inspect_on(void);
void hostgfx_ui_layer(const void*,unsigned,unsigned,unsigned,unsigned,unsigned);
void hostgfx_ui_node(const void*,unsigned,unsigned,unsigned);
void hostgfx_ui_sprite(const void*,unsigned,unsigned,unsigned);
/* Read-only provenance for native window parts and individual string glyphs. */
void hostgfx_ui_call(const void*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
void hostgfx_ui_draw(const void*,unsigned,unsigned);
/* owner tag of the draw that follows: kind 1 GXBegin, 2 Nj_DrawSpriteQuad, 3 GXCallDisplayList (call chain) */
void hostgfx_owner_tag(const void* ram, unsigned ram_size, unsigned r1, unsigned lr, unsigned kind);
void hostgfx_call_entry(unsigned sp, unsigned fn, unsigned r3);   /* every dispatched call: caller frame -> function called */
/* the same, inline for the dispatcher (host.c ui_entry): per caller stack frame (r1 at entry) the function it called
 * last, its r3 and how many calls that frame has made (owner tags, host_gfx.c) */
#define HOSTGFX_CALL_SLOTS 8192
struct HostgfxCallSlot { unsigned sp, fn, seq, obj; };
extern struct HostgfxCallSlot hostgfx_calls[HOSTGFX_CALL_SLOTS];
extern int hostgfx_owner_on;
int hostgfx_owner_on_init(void);
static inline void hostgfx_track_call(unsigned sp, unsigned fn, unsigned r3) {
    if (hostgfx_owner_on <= 0 && (hostgfx_owner_on == 0 || !hostgfx_owner_on_init())) return;
    struct HostgfxCallSlot* s = &hostgfx_calls[(sp >> 3) & (HOSTGFX_CALL_SLOTS - 1)];
    if (s->sp != sp) { s->sp = sp; s->seq = 0; }
    s->fn = fn; s->obj = r3; s->seq++;
}
void hostgfx_ui_return(unsigned,unsigned);
/* Full-screen captured-image effects must retain one application per game tick. */
void hostgfx_temporal_screen_draw(void);
int hostgfx_story_wanted(void);    /* 1 while the debug window shows its Story tab */
int hostgfx_hide_player(void);
void hostgfx_dof_camera(float distance);   /* follow camera: eye to target, world units */
void hostgfx_dof_battle(float distance);   /* battle overview (orbit) camera: eye to its look-at point */
void hostgfx_shadow_marker(const void* ram, unsigned ram_size, unsigned kind);
int hostgfx_slow_loading(void);   /* debug Misc: minimum native loading-screen duration */
int hostgfx_story_easy(void);      /* the Story tab's "Easy battle wins" checkbox */
int hostgfx_story_poll(void);      /* debug Story tab: a pending request (0 = none), see host.c story_service */
int hostgfx_notice(int kind);      /* overlay online notice (host.c online_request_hook): 1 shown, 0 not available */
int hostgfx_notice_result(void);   /* its answer: -1 still open, 0 Cancel, 1 OK (each answer read once) */
int hostgfx_quit_poll(void);       /* 1 once when the overlay's Quit Game was chosen and waits for the game (host.c) */
void hostgfx_quit_answer(int answer);   /* HOSTGFX_QUIT_*: quit now, saving, saved, or why it cannot save now */
enum { HOSTGFX_QUIT_NOW = 0, HOSTGFX_QUIT_SAVING = 1, HOSTGFX_QUIT_SAVED = 2,
       HOSTGFX_QUIT_NO_BATTLE = 10, HOSTGFX_QUIT_NO_MENU = 11, HOSTGFX_QUIT_NO_BUSY = 12, HOSTGFX_QUIT_NO_PLACE = 13 };
void hostgfx_story_status(int allowed, int side, int chapterHero, int chapterArkz);
void hostgfx_battle_status(const int* values, int count);   /* debug Battle tab / Misc teleport status */
void hostgfx_card_names(const char* text);
void hostgfx_scope_marker(const void* ram, unsigned ram_size, unsigned kind);   /* lighting: 3/4 scenery, 5/6 sky */
int hostgfx_scope_wanted(void);   /* the renderer asks for those markers (a lighting option or debug view is on) */
int hostgfx_fpv_take(void);   /* 1: the "1st Person View" input was pressed since the last call (host.c fpv_*) */
int hostgfx_freecam_take(float* pose);   /* debug Render tab: a camera bookmark's pose (x y z yaw pitch), read once */
int hostgfx_noclip(void);   /* debug Misc tab: noclip (fly) checkbox */                  /* id TAB type TAB name lines for the Battle tab */
float hostgfx_wide_factor(void);   /* widescreen: share of the window the game's 640 spans (1 = off) */
void hostgfx_inspect_tag(const void* ram, unsigned ram_size, unsigned r1, unsigned lr, unsigned r3, unsigned entry);
void hostgfx_shutdown(void);
/* live input (PSO_GFX window): channel 0 as a 12-byte GameCube PADStatus from the window's
 * controller/keyboard. 0 = none attached (or a renderer DLL without input support) */
int hostgfx_pad(unsigned char out[12]);
int hostgfx_pads(unsigned char out[48]);
void hostgfx_input_sampled(void); /* diagnostic wall-clock stamp; next FIFO tick owns this input */
int hostgfx_cstick_camera(void); /* current live preference, boot environment until explicitly edited */
/* the game's PADControlMotor(chan, cmd) for the PC controller of that player (pso_gfx_rumble): off when Controller
 * Setup > Controller Rumble is off (live; boot: PSO_RUMBLE, default on) and while a pad tape replays */
void hostgfx_rumble(unsigned chan, unsigned cmd);
int hostgfx_faster_com(void);       /* Faster COM Opponents (host.c fast_com_call): live launcher value, else boot environment */
int hostgfx_skip_intro(void);       /* Skip Opening Intro (host.c skip_intro_call): live launcher value, else boot environment */
int hostgfx_dressing_room(void); /* Optional FuzziqerSoftware AR adaptation. */
int hostgfx_battle_character(void); /* Optional FuzziqerSoftware AR adaptation. */
int hostgfx_disable_censor(void); /* Optional FuzziqerSoftware AR adaptation. */
void hostgfx_timing_options_latch(int on); /* recordings: freeze Faster COM + Skip Intro / release them */
int hostgfx_card_art_highres(void); /* high-resolution card artwork (card_art.h): live launcher value, else boot environment */
/* typing mode: the PC keyboard as the GameCube ASCII keyboard (port/ui/pc_typing.c). The DLL decides: scan codes of
 * the held keys, the "Toggle typing" key, the gamepad's Z; hostgfx_typing_set(1) detaches the keyboard from the pad. */
int hostgfx_typing_available(void);
void hostgfx_typing_set(int on);
int hostgfx_typing_key_down(void);
int hostgfx_pad_z_down(void);
int hostgfx_kbd_scan(unsigned char* out, int max);
/* display copies (EFB -> XFB) seen so far: one per frame the game finished drawing */
unsigned long long hostgfx_xfb_copies(void);

/* F5 in the window (read once: the request is cleared) / the save state was written */
int hostgfx_quicksave_requested(void);
void hostgfx_quicksave_done(void);

/* frame pacing: 1 when the renderer is on and PSO_GFX_PACE is not 0 (checked once) */
int hostgfx_live_clock(void);
int hostgfx_det_clock(void);   /* PSO_DET_CLOCK / PSO_PAD_RECORD: paced window, headless (deterministic) game clock */
void hostgfx_voice_played(const short* stereo, unsigned frames);   /* host_audio.c: speaker sound for voice echo cancellation */
/* the game's sound output through the window DLL's SDL3 (host_audio.c on Linux) */
int hostgfx_audio_open(unsigned rate);
int hostgfx_audio_queued(void);
int hostgfx_audio_push(const short* stereo, unsigned frames);
void hostgfx_audio_close(void);
int hostgfx_tape_replaying(void);   /* PSO_PAD_REPLAY input tape (host_gfx.c) */
int hostgfx_tape_recording(void);   /* PSO_PAD_RECORD */
int hostgfx_tape(char tag, void* buf, int len);
long hostgfx_tape_mark(void);         /* replay read position (-1: none), for PSO_PORT_VERIFY */
void hostgfx_tape_rewind(long mark);  /* back to a hostgfx_tape_mark position */
void hostgfx_tape_frame(void);      /* per pad frame, after hostgfx_frame: the cull factor record */
/* Main-thread event heartbeat, also before the first presented frame. Throttled;
 * no-op headless/with an older DLL. A user close request exits normally. */
void hostgfx_poll_events(void);
/* render thread (host_gfx.c): main.c runs the game on its own thread and the main thread here */
int hostgfx_rt_wanted(void);         /* a window, and PSO_RENDER_THREAD is not 0 */
void hostgfx_rt_main_loop(void);     /* the main thread: draws handed-over frames until hostgfx_rt_game_done */
void hostgfx_rt_game_done(void);
void hostgfx_rt_ram_watched(void* ram, unsigned size);   /* guest RAM has MEM_WRITE_WATCH: copy written pages only */
/* the VI retrace count on a real 59.94 Hz clock (cur = the count so far); wait = VIWaitForRetrace:
 * sleeps to the next tick. While Tab is held (fast-forward) it counts per call as headless. */
unsigned hostgfx_vi_count(unsigned cur, int wait);
/* the guest timebase on a real-time clock (tb = current value, headless_step = the per-batch
 * step used when unpaced) */
unsigned long long hostgfx_timebase(unsigned long long tb, unsigned long long headless_step);

/* movies (host_movie.c): 1 when the renderer can show movie pictures; one RGBA picture, full
 * screen (0 = the window was closed); after the last picture, restore the game's GPU state */
int hostgfx_movie_supported(void);
/* a movie picture composited UNDER the game's next frame (0 = not supported / failed) */
int hostgfx_movie_bg(const void* rgba, unsigned w, unsigned h);
int hostgfx_movie_frame(const void* ram, unsigned ram_size, const void* rgba, unsigned w, unsigned h);
void hostgfx_movie_end(void);

#include <stdio.h>
/* save states: the GPU state shadow ("GFX1" block after host.c's HOST block) */
int hostgfx_state_write(FILE* f);
/* optional block: older states lack it (then rendering after the resume starts blank) */
void hostgfx_state_read(FILE* f);
/* Save-state palette compatibility: fill an empty TMEM palette only. */
int hostgfx_restore_empty_palette(unsigned offset, const void* data, unsigned bytes);

#endif
