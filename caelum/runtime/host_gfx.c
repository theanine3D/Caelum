/* host_gfx.c - live rendering for the recomp (rendering bring-up).
 *
 * PSO_GFX=<path to pso_gfx.dll> (caelum/build_aurora/extra/pso_gfx.dll): the bytes the game
 * writes to the GPU's write-gather pipe (0xCC008xxx, host.c recomp_external_write) are buffered
 * here and handed to the DLL once per game frame (host.c: at each PADRead), which renders them
 * with Aurora in a window. The DLL is an MSVC build (Aurora's Dawn/SDL3 packages are MSVC), so it
 * is loaded at run time through the C interface in caelum/gfx/pso_gfx.h; its dependent DLLs
 * (SDL3, webgpu_dawn, dxcompiler, ...) are found in the DLL's own folder (SetDllDirectory).
 * Kept apart from host.c so <windows.h> stays out of it.
 *
 * Commands that read guest RAM are executed by Aurora only at the end of the frame, but the GPU
 * reads that RAM when it processes the command. The game loads every palette from ONE staging
 * buffer (0x80F238C0 at boot) that it refills between loads, so at the end of the frame all
 * palettes read the last one (the UI windows came out yellow; the user compared with Dolphin).
 * So the stream is parsed as it arrives (command lengths, incl. draws from the VCD/VAT registers)
 * and each palette load (BP 0x65) is followed by an Aurora extension command
 * (GX_AURORA_PSO_TMEM_WRITE, an aurora-source patch) carrying the palette bytes read NOW.
 *
 * GPU state across save states: the parser also keeps a shadow of the GPU state - the last value
 * of every BP and CP register, XF memory + registers (incl. LOAD_INDX matrix loads and display-list
 * contents, read from RAM when issued) and the TMEM palette area. It runs whether or not the
 * renderer is on, so every save state carries it (a "GFX1" block after host.c's HOST block; older
 * states have none and still load). After a resume, the first frame handed to Aurora is preceded
 * by a prologue that re-sends that state - Aurora starts blank, and the game set some state (the
 * palettes, loaded when a screen is built) long before the save.
 */
#include "host_gfx.h"
#include "core/asset_memory.h"
#include "host_audio.h"
#include "prompt_mask.h"
#include "host_thread.h"
#include "host_interp_timing.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int (*init_fn)(const void*, unsigned, const char*);
typedef int (*frame_fn)(const void*, unsigned);
typedef int (*masked_frame_fn)(const void*, unsigned, int);
typedef int (*interp_frame_fn)(const void*, unsigned, int, float, int, const void*);
typedef void (*shutdown_fn)(void);
typedef int (*pad_fn)(unsigned char*);
typedef int (*turbo_fn)(void);
typedef int (*focus_fn)(void);
typedef void (*title_fn)(const char*);
typedef unsigned (*hotkeys_fn)(void);
typedef int (*movie_fn)(const void*, unsigned, unsigned);
typedef void (*settyping_fn)(int);
typedef int (*scan_fn)(unsigned char*, int);

static int s_state = -1;                    /* -1 unchecked, 0 off, 1 loaded */
static int s_inited;
static init_fn s_init;
static frame_fn s_frame;
static masked_frame_fn s_masked_frame;
static interp_frame_fn s_interp_frame;          /* optional: frame interpolation presents */
static void (*s_latency_frame)(const double*); /* optional: immutable per-present diagnostic context */
static shutdown_fn s_shutdown;
static pad_fn s_pad;                        /* optional: pso_gfx.dll builds before live input lack it */
static pad_fn s_pads;                       /* optional: all four guest controller records */
static turbo_fn s_turbo;                    /* optional (frame pacing): Tab fast-forward */
static focus_fn s_focus;                    /* optional: window active? (mute audio in the background) */
static focus_fn s_poll_events;              /* optional: pump OS messages before/between game frames */
static title_fn s_title;                    /* optional (frame pacing): fps in the window title */
static hotkeys_fn s_hotkeys;                /* optional: F5 quick save */
static settyping_fn s_settyping;            /* optional: typing mode (PC keyboard as GameCube keyboard) */
static focus_fn s_typekey, s_padz;
static scan_fn s_scan;
static movie_fn s_movie;                    /* optional: movie frames (host_movie.c) */
static movie_fn s_movie_bg;                 /* optional: movie picture under the game's next frame */
typedef void (*tags_fn)(const unsigned*, unsigned);
static tags_fn s_ui_interp_tags;
static tags_fn s_inspect_tags;              /* optional: debug Inspect - this frame's draw tags */
typedef float (*widef_fn)(void);
typedef int (*storypoll_fn)(void);
typedef void (*recordstatus_fn)(int,const char*);
static storypoll_fn s_record_poll;
/* Caelum voice chat (pso_gfx.h pso_gfx_voice_*, voice_host.h); absent in older DLLs */
static void (*s_voice_server)(unsigned, const void*, unsigned);
static unsigned (*s_voice_take)(unsigned*, void*, unsigned);
static void (*s_voice_online)(int);
static void (*s_voice_positions)(const float*, const unsigned*, const float*, const char*, unsigned, int);
static int (*s_voice_talk_alpha)(unsigned);
static void (*volatile s_voice_played)(const short*, unsigned);   /* echo cancellation; called from the audio thread */
static int (*s_audio_open)(unsigned);          /* SDL3 sound output (Linux host_audio.c) */
static int (*s_audio_queued)(void);
static int (*s_audio_push)(const short*, unsigned);
static void (*s_audio_close)(void);
static recordstatus_fn s_record_status;
typedef void (*recordname_fn)(char*,unsigned);
static recordname_fn s_record_name;
static storypoll_fn s_story_poll;           /* optional: debug Story tab requests */
static int (*s_notice)(int);                /* optional: the overlay's online notice (show) */
static int (*s_quit_poll)(void);            /* optional: the overlay's Quit Game was chosen (read once) */
static void (*s_quit_answer)(int);          /* optional: what the game does about it (host.c quit_save_poll) */
static storypoll_fn s_notice_result;        /* optional: its answer (-1 open, 0 Cancel, 1 OK) */
static storypoll_fn s_story_wanted;         /* optional: 1 while the Story tab is on screen */
static storypoll_fn s_hide_player;
static void (*s_dof_camera)(float);
static void (*s_dof_battle)(float);
static storypoll_fn s_slow_loading;
static storypoll_fn s_story_easy;           /* optional: the Story tab's "Easy battle wins" checkbox */
typedef void (*storystat_fn)(int, int, int, int);
typedef void (*battlestat_fn)(const int*, int);
typedef void (*cardnames_fn)(const char*);
static battlestat_fn s_battle_status;       /* optional: debug Battle tab status */
static cardnames_fn s_card_names;           /* optional: card names for the Battle tab */
static storypoll_fn s_noclip;                /* optional: the Misc tab's noclip checkbox */
static storypoll_fn s_fpv_take;              /* optional: the "1st Person View" input (older DLLs: absent) */
static int (*s_freecam_take)(float*);        /* optional: a camera bookmark's pose (Render tab) */
static storypoll_fn s_scope_markers;         /* optional: the lighting debug tools want draw-scope markers */
static storystat_fn s_story_status;         /* optional: debug Story tab status */
static widef_fn s_wide_factor;              /* optional: culling squeeze (widescreen factor x debug cull strength; 1 = off) */
static focus_fn s_inspect_active;           /* optional: 1 while Inspect wants tags */
#define TAG_WORDS 11                        /* fifo offset, entry, r3, call chain[8] */
#define MAX_TAGS 16384
static unsigned s_tags[MAX_TAGS * TAG_WORDS];
static unsigned s_ntags;
#define UI_WORDS 9
static unsigned s_ui_tags[MAX_TAGS * UI_WORDS], s_ui_count;
/* Owner tags (battle widescreen by owner, 2026-11-26): at every GXBegin / GXCallDisplayList / Nj_DrawSpriteQuad entry
 * the FIFO position, the kind (1 GXBegin, 2 sprite, 3 display list) and the guest call chain - return address and
 * stack frame of the caller and five callers above it. Sent with every frame (with or without frame interpolation);
 * the renderer ties each draw to the newest tag since the previous draw. PSO_OWNER_TAGS=0: off. */
/* Words 26..37 (menu link, 2026-11-26): for a level whose caller is a render list (TObject_RenderChildren 80134750),
 * the frame the rendered object (r3 of that call) was first drawn, plus 1 (0: no render-list call). The windows of one
 * menu appear together (Word Select: string, list, L/R bar, buttons); a window already on screen (the lobby menu next
 * to symbol chat) has an older one. An object not drawn for a frame starts over (a freed window's address reused). */
#define OWN_WORDS 38
static unsigned s_own[MAX_TAGS * OWN_WORDS], s_own_count;
static tags_fn s_owner_tags;
static const unsigned* s_frame_own;   /* the tags draw_frame sends with its frame */
static unsigned s_frame_own_n;
static unsigned s_rt_own[MAX_TAGS * OWN_WORDS], s_rt_own_n;
static unsigned s_ui_pending=~0u;
struct UiOwner { unsigned sp,lr,layer,size; };
static struct UiOwner s_ui_owners[256];
static unsigned s_ui_owners_count;
struct UiNode { unsigned anim,table,index; };
static struct UiNode s_ui_nodes[512];
static unsigned s_ui_nodes_count;
static int s_ui_overflow;
static unsigned s_ui_epoch;
#define UI_TEXT 0x54455854u
#define UI_PART 0x50415254u
struct UiWindowScope { unsigned sp,lr,window,list,slot,method; };
struct UiPartScope { unsigned sp,lr,window,part,table,index,method; };
struct UiFontScope { unsigned sp,lr,method,text,hash,caller,glyph; };
static struct UiWindowScope s_ui_windows[256];
static struct UiPartScope s_ui_parts[2048];
static struct UiFontScope s_ui_fonts[512];
static unsigned s_ui_window_count,s_ui_part_count,s_ui_font_count;
/* FIFO-relative markers survive hand-over prefixes and partial commands. A
 * screen capture effect is a temporal operation, not another interpolated UI
 * sprite: reapplying it at presentation frequency changes its native feedback. */
static unsigned s_temporal_offsets[MAX_TAGS],s_temporal_count;
/* UI motion/opacity interpolation: part of frame interpolation; PSO_INTERP_UI=0 turns it off */
static int ui_interp_enabled(void) {
    static int on=-1;
    if(on<0){
        const char* e=getenv("PSO_INTERP_UI"),*f=getenv("PSO_FRAME_INTERP");
        on=!(e&&e[0]=='0')&&f&&f[0]=='1';
    }
    return on;
}
static int s_inspect;                       /* Inspect active (asked once per frame) */
static int s_quicksave;                     /* F5 pressed: host.c writes a save state at the batch end */
static DWORD s_saved_at;                    /* GetTickCount of the last quick save (title notice) */
static unsigned char* s_buf;
static size_t s_len, s_cap;
void hostgfx_temporal_screen_draw(void) {
    if(s_temporal_count<MAX_TAGS&&(!s_temporal_count||s_temporal_offsets[s_temporal_count-1]!=(unsigned)s_len))
        s_temporal_offsets[s_temporal_count++]=(unsigned)s_len;
}
static int temporal_frame(size_t whole) {
    return s_temporal_count&&s_temporal_offsets[0]<whole;
}
static void temporal_shift(size_t whole) {
    unsigned k=0;
    for(unsigned i=0;i<s_temporal_count;i++)if(s_temporal_offsets[i]>=whole)
        s_temporal_offsets[k++]=s_temporal_offsets[i]-(unsigned)whole;
    s_temporal_count=k;
}
static unsigned long long s_frames;
static unsigned long long s_mask_frames;
static int s_display_mask, s_display_mask_valid;
static unsigned s_display_scene, s_display_mode;
static int prompt_auto_enabled(void) {
    static int enabled=-1;
    if (enabled<0) {
        const char* e=getenv("PSO_AUTO_PROMPTS");
        enabled=!(e && e[0]=='0');
    }
    return enabled;
}
static unsigned long long s_xfb_copies;      /* BP 0x52 display copies (EFB -> XFB): frames the game drew */
static int s_tlutcheck;                     /* PSO_GFX_TLUTCHECK=1 (read in load()) */
static unsigned char s_tlut_seen[2048], s_tlut_warned[2048];
static unsigned s_preloads, s_preload_uses;

/* stream parser state */
static size_t s_parsed;                     /* start of the next unparsed command in s_buf */
static int s_desync;                        /* an unknown opcode was met: stop parsing */
static unsigned long long s_tlut_loads;

/* GPU state shadow (saved in save states) */
#define XF_WORDS 0x1058                     /* XF memory 0x0000-0x0FFF + registers 0x1000-0x1057 */
#define TMEM_SIZE 0x100000u
static unsigned g_bp[256], g_cp[256], g_xf[XF_WORDS];
static unsigned char g_bpv[256], g_cpv[256], g_xfv[XF_WORDS];
static unsigned g_bpmask = 0xFFFFFFu;       /* BP 0xFE: applies to the next BP write only */
static unsigned char g_tmem[TMEM_SIZE];
static unsigned g_tmem_lo = TMEM_SIZE, g_tmem_hi;   /* palette bytes written: [lo, hi) */
static int s_prologue_pending;              /* set by a resume that restored a GFX1 block */
static volatile LONG s_live_mute_bg = -1, s_live_stats = -1, s_live_cstick = -1, s_live_unlock = -1;
static SRWLOCK s_live_net_lock = SRWLOCK_INIT;
static char s_live_dns[256], s_live_server[256];
static unsigned s_live_net_pending;

static volatile LONG s_live_card_art = -1;
/* high-resolution card artwork (card_art.h): the launcher's live value, else PSO_CARD_ART_HIGHRES at boot (default on) */
int hostgfx_card_art_highres(void) {
    const LONG live = InterlockedCompareExchange(&s_live_card_art, -1, -1);
    static int boot = -1;
    if (boot < 0) { const char* e = getenv("PSO_CARD_ART_HIGHRES"); boot = !(e && e[0] == '0'); }
    return live >= 0 ? live : boot;
}
/* Options that change game timing (index TOPT_*): Faster COM Opponents (host.c fast_com_call) and Skip Opening
 * Intro (host.c skip_intro_call). Each is the launcher's live value, else its environment variable at boot
 * (default off). A tape must keep one value: a checkpoint recording latches the values it saved in runtime.env
 * (clip_record.inc), and a replay uses the boot values (from that runtime.env) only. */
enum { TOPT_FASTER_COM, TOPT_SKIP_INTRO, TOPT_DRESSING_ROOM, TOPT_BATTLE_CHARACTER, TOPT_DISABLE_CENSOR, TOPT_COUNT };
static const char* const s_topt_env[TOPT_COUNT] = { "PSO_FASTER_COM", "PSO_SKIP_INTRO", "PSO_DRESSING_ROOM", "PSO_BATTLE_CHARACTER", "PSO_DISABLE_CENSOR" };
static volatile LONG s_topt_live[TOPT_COUNT] = { -1, -1, -1, -1, -1 }, s_topt_latched[TOPT_COUNT] = { -1, -1, -1, -1, -1 };
static int topt_now(int i) {
    static int boot[TOPT_COUNT] = { -1, -1, -1, -1, -1 };
    const LONG live = InterlockedCompareExchange(&s_topt_live[i], -1, -1);
    if (boot[i] < 0) { const char* e = getenv(s_topt_env[i]); boot[i] = e && e[0] == '1'; }
    return live >= 0 && !hostgfx_tape_replaying() ? live : boot[i];
}
static int topt_get(int i) {
    const LONG latched = InterlockedCompareExchange(&s_topt_latched[i], -1, -1);
    return latched >= 0 ? latched : topt_now(i);
}
int hostgfx_faster_com(void) { return topt_get(TOPT_FASTER_COM); }
int hostgfx_skip_intro(void) { return topt_get(TOPT_SKIP_INTRO); }
int hostgfx_dressing_room(void) { return topt_get(TOPT_DRESSING_ROOM); }
int hostgfx_battle_character(void) { return topt_get(TOPT_BATTLE_CHARACTER); }
int hostgfx_disable_censor(void) { return topt_get(TOPT_DISABLE_CENSOR); }
void hostgfx_timing_options_latch(int on) {   /* on: freeze the current values; off: follow the options again */
    for (int i = 0; i < TOPT_COUNT; i++) InterlockedExchange(&s_topt_latched[i], on ? topt_now(i) : -1);
}
int hostgfx_cstick_camera(void) {
    const LONG live = InterlockedCompareExchange(&s_live_cstick, -1, -1);
    static int boot = -1;
    if (boot < 0) { const char* e = getenv("PSO_CSTICK_CAMERA"); boot = !(e && e[0] == '0'); }
    return live >= 0 ? live : boot;
}
static volatile LONG s_live_rumble = -1;
static int (*s_rumble)(unsigned, unsigned);
void hostgfx_rumble(unsigned chan, unsigned cmd) {
    static int boot = -1;
    LONG live;
    static int log = -1, last[4] = {-1, -1, -1, -1};
    if (log < 0) log = getenv("PSO_RUMBLE_LOG") != NULL;
    if (log && chan < 4 && last[chan] != (int)cmd) {   /* test aid: the game's requests as they change */
        last[chan] = (int)cmd;
        printf("  [rumble] pad %u motor %u\n", chan, cmd);
    }
    if (s_state != 1 || !s_inited || !s_rumble || chan >= 4) return;
    if (boot < 0) { const char* e = getenv("PSO_RUMBLE"); boot = !(e && e[0] == '0'); }
    live = InterlockedCompareExchange(&s_live_rumble, -1, -1);
    if (!(live >= 0 ? live : boot) || hostgfx_tape_replaying()) cmd = 0;   /* 0 = stop */
    s_rumble(chan, cmd);
}
static void live_option_changed(const char* key, const char* value) {
    const int v = atoi(value);
    if (!strcmp(key, "input.rumble")) InterlockedExchange(&s_live_rumble, v != 0);
    if (!strcmp(key, "audio.master_volume")) host_audio_set_volume(v);
    else if (!strcmp(key, "audio.mute_in_background")) {
        InterlockedExchange(&s_live_mute_bg, v != 0);
        host_audio_set_muted(v && s_focus && !s_focus());
    } else if (!strcmp(key, "video.show_stats")) InterlockedExchange(&s_live_stats, v != 0);
    else if (!strcmp(key, "input.cstick_camera")) InterlockedExchange(&s_live_cstick, v != 0);
    else if (!strcmp(key, "video.hd_card_art")) InterlockedExchange(&s_live_card_art, v != 0);
    else if (!strcmp(key, "gameplay.faster_com")) InterlockedExchange(&s_topt_live[TOPT_FASTER_COM], v != 0);
    else if (!strcmp(key, "gameplay.skip_intro")) InterlockedExchange(&s_topt_live[TOPT_SKIP_INTRO], v != 0);
    else if (!strcmp(key, "gameplay.dressing_room")) InterlockedExchange(&s_topt_live[TOPT_DRESSING_ROOM], v != 0);
    else if (!strcmp(key, "gameplay.battle_character")) InterlockedExchange(&s_topt_live[TOPT_BATTLE_CHARACTER], v != 0);
    else if (!strcmp(key, "gameplay.disable_censor")) InterlockedExchange(&s_topt_live[TOPT_DISABLE_CENSOR], v != 0);
    else if (!strcmp(key, "video.unlock_fps")) InterlockedExchange(&s_live_unlock, v >= 0 && v <= 4 ? v : 0);
    else if (!strcmp(key, "network.dns") || !strcmp(key, "network.server")) {
        const int dns = !strcmp(key, "network.dns");
        AcquireSRWLockExclusive(&s_live_net_lock);
        snprintf(dns ? s_live_dns : s_live_server, 256, "%s", value);
        s_live_net_pending |= dns ? 1 : 2;
        ReleaseSRWLockExclusive(&s_live_net_lock);
    }
}
static void live_network_apply(void) {
    char dns[256], server[256]; unsigned pending;
    AcquireSRWLockExclusive(&s_live_net_lock);
    pending = s_live_net_pending; s_live_net_pending = 0;
    memcpy(dns, s_live_dns, sizeof dns); memcpy(server, s_live_server, sizeof server);
    ReleaseSRWLockExclusive(&s_live_net_lock);
    if (pending & 1) _putenv_s("PSO_NET_DNS", dns);
    if (pending & 2) _putenv_s("PSO_NET_SERVER", server);
}

static void load(void) {
    const char* p = getenv("PSO_GFX");
    s_tlutcheck = getenv("PSO_GFX_TLUTCHECK") != NULL;
    s_state = 0;
    if (!p || !p[0]) return;
    char dir[MAX_PATH];
    snprintf(dir, sizeof dir, "%s", p);
    char* slash = strrchr(dir, '\\');
    char* fwd = strrchr(dir, '/');
    if (fwd > slash) slash = fwd;
    if (slash) { *slash = 0; SetDllDirectoryA(dir); }
    HMODULE h = LoadLibraryA(p);
    if (!h) {
        printf("pso_recomp: PSO_GFX: cannot load %s (error %lu)\n", p, (unsigned long)GetLastError());
        return;
    }
    s_init = (init_fn)(void*)GetProcAddress(h, "pso_gfx_init");
    s_frame = (frame_fn)(void*)GetProcAddress(h, "pso_gfx_frame");
    s_masked_frame = (masked_frame_fn)(void*)GetProcAddress(h, "pso_gfx_frame_masked");
    s_interp_frame = (interp_frame_fn)(void*)GetProcAddress(h, "pso_gfx_frame_interp");
    s_latency_frame = (void (*)(const double*))(void*)GetProcAddress(h, "pso_gfx_latency_frame");
    s_shutdown = (shutdown_fn)(void*)GetProcAddress(h, "pso_gfx_shutdown");
    s_pad = (pad_fn)(void*)GetProcAddress(h, "pso_gfx_pad");
    s_pads = (pad_fn)(void*)GetProcAddress(h, "pso_gfx_pads");
#ifdef PSO_DEBUG_BUILD
    s_turbo = (turbo_fn)(void*)GetProcAddress(h, "pso_gfx_turbo");
#endif
    s_focus = (focus_fn)(void*)GetProcAddress(h, "pso_gfx_has_focus");
    s_poll_events = (focus_fn)(void*)GetProcAddress(h, "pso_gfx_poll_events");
    s_title = (title_fn)(void*)GetProcAddress(h, "pso_gfx_set_title");
    s_hotkeys = (hotkeys_fn)(void*)GetProcAddress(h, "pso_gfx_hotkeys");
    s_settyping = (settyping_fn)(void*)GetProcAddress(h, "pso_gfx_set_typing");
    s_typekey = (focus_fn)(void*)GetProcAddress(h, "pso_gfx_typing_key_down");
    s_padz = (focus_fn)(void*)GetProcAddress(h, "pso_gfx_pad_z_down");
    s_rumble = (int (*)(unsigned, unsigned))(void*)GetProcAddress(h, "pso_gfx_rumble");   /* older DLLs: absent */
    s_scan = (scan_fn)(void*)GetProcAddress(h, "pso_gfx_kbd_scan");
    s_movie = (movie_fn)(void*)GetProcAddress(h, "pso_gfx_movie");
    s_movie_bg = (movie_fn)(void*)GetProcAddress(h, "pso_gfx_movie_bg");
    s_ui_interp_tags = (tags_fn)(void*)GetProcAddress(h, "pso_gfx_ui_interp_tags");
    s_inspect_tags = (tags_fn)(void*)GetProcAddress(h, "pso_gfx_inspect_tags");
    s_owner_tags = (tags_fn)(void*)GetProcAddress(h, "pso_gfx_owner_tags");
    s_record_poll=(storypoll_fn)(void*)GetProcAddress(h,"pso_gfx_record_poll");
    s_voice_server = (void (*)(unsigned, const void*, unsigned))(void*)GetProcAddress(h, "pso_gfx_voice_server");
    s_voice_take = (unsigned (*)(unsigned*, void*, unsigned))(void*)GetProcAddress(h, "pso_gfx_voice_take");
    s_voice_online = (void (*)(int))(void*)GetProcAddress(h, "pso_gfx_voice_online");
    s_voice_positions = (void (*)(const float*, const unsigned*, const float*, const char*, unsigned, int))(void*)GetProcAddress(h, "pso_gfx_voice_positions");
    s_voice_talk_alpha = (int (*)(unsigned))(void*)GetProcAddress(h, "pso_gfx_voice_talk_alpha");
    s_voice_played = (void (*)(const short*, unsigned))(void*)GetProcAddress(h, "pso_gfx_voice_played");
    s_audio_open = (int (*)(unsigned))(void*)GetProcAddress(h, "pso_gfx_audio_open");   /* older DLLs: absent */
    s_audio_queued = (int (*)(void))(void*)GetProcAddress(h, "pso_gfx_audio_queued");
    s_audio_push = (int (*)(const short*, unsigned))(void*)GetProcAddress(h, "pso_gfx_audio_push");
    s_audio_close = (void (*)(void))(void*)GetProcAddress(h, "pso_gfx_audio_close");
    s_record_status=(recordstatus_fn)(void*)GetProcAddress(h,"pso_gfx_record_status");
    s_record_name=(recordname_fn)(void*)GetProcAddress(h,"pso_gfx_record_name");
    s_story_poll = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_story_poll");
    s_notice = (int (*)(int))(void*)GetProcAddress(h, "pso_gfx_notice");          /* older DLLs: absent */
    s_notice_result = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_notice_result");
    s_quit_poll = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_quit_poll");      /* older DLLs: absent */
    s_quit_answer = (void (*)(int))(void*)GetProcAddress(h, "pso_gfx_quit_answer");
    {   /* tell the overlay that its Quit Game may save first (host.c quit_save_poll); older exes never do */
        void (*save_ok)(int) = (void (*)(int))(void*)GetProcAddress(h, "pso_gfx_quit_save_supported");
        if (save_ok && s_quit_poll && s_quit_answer) save_ok(1);
    }
    s_story_wanted = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_story_wanted");
    s_story_easy = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_story_easy");
    s_hide_player = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_hide_player");
    s_dof_camera = (void (*)(float))(void*)GetProcAddress(h, "pso_gfx_dof_camera");
    s_dof_battle = (void (*)(float))(void*)GetProcAddress(h, "pso_gfx_dof_battle");   /* older DLLs: absent */
    s_slow_loading = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_slow_loading");
    s_story_status = (storystat_fn)(void*)GetProcAddress(h, "pso_gfx_story_status");
    s_battle_status = (battlestat_fn)(void*)GetProcAddress(h, "pso_gfx_battle_status");
    s_card_names = (cardnames_fn)(void*)GetProcAddress(h, "pso_gfx_card_names");
    s_noclip = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_noclip");
    s_fpv_take = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_fpv_take");   /* older DLLs: absent */
    s_freecam_take = (int (*)(float*))(void*)GetProcAddress(h, "pso_gfx_freecam_take");   /* older DLLs: absent */
    s_scope_markers = (storypoll_fn)(void*)GetProcAddress(h, "pso_gfx_scope_markers");   /* older DLLs: absent */
    s_wide_factor = (widef_fn)(void*)GetProcAddress(h, "pso_gfx_cull_factor");
    if (!s_wide_factor) s_wide_factor = (widef_fn)(void*)GetProcAddress(h, "pso_gfx_wide_factor");   /* older DLL */
    s_inspect_active = (focus_fn)(void*)GetProcAddress(h, "pso_gfx_inspect_active");
    {   /* the DLL names guest addresses with the exe's symbol table */
        extern const char* pso_sym_describe(unsigned int addr);
        void (*setsym)(const char* (*)(unsigned)) =
            (void (*)(const char* (*)(unsigned)))(void*)GetProcAddress(h, "pso_gfx_set_symbolizer");
        if (setsym) setsym(pso_sym_describe);
    }
    if (!s_init || !s_frame || !s_shutdown) {
        printf("pso_recomp: PSO_GFX: %s lacks the pso_gfx_* exports\n", p);
        return;
    }
    {   /* the renderer reads the scene and session-mode words of the running build (they differ per game build) */
        void (*setaddrs)(unsigned, unsigned) = (void (*)(unsigned, unsigned))(void*)GetProcAddress(h, "pso_gfx_set_build_addrs");
        if (setaddrs) setaddrs(0x80496520u, 0x8057A740u);
    }
    s_state = 1;
    {
        void (*live)(void (*)(const char*, const char*)) =
            (void (*)(void (*)(const char*, const char*)))(void*)GetProcAddress(h, "pso_launcher_set_live_options");
        if (live) live(live_option_changed);
    }
    printf("pso_recomp: PSO_GFX: renderer %s loaded\n", p);
}

int hostgfx_enabled(void) {
    if (s_state < 0) load();
    return s_state == 1;
}

static int s_rt;
static volatile int s_rt_closed;
void hostgfx_poll_events(void) {
    static ULONGLONG last_poll;
    if (s_rt) {   /* the main thread pumps the window's messages while no frames come */
        if (!s_rt_closed) return;
        printf("pso_recomp: window closed during loading - exiting\n");
        host_audio_shutdown();
        hostgfx_shutdown();
        exit(0);
    }
    if (!hostgfx_enabled() || !s_poll_events) return;
    ULONGLONG now = GetTickCount64();
    if (last_poll && now - last_poll < 16) return;
    last_poll = now;
    if (!s_poll_events()) {
        printf("pso_recomp: window closed during loading - exiting\n");
        host_audio_shutdown();
        hostgfx_shutdown();
        exit(0);
    }
}

unsigned long long hostgfx_xfb_copies(void) { return s_xfb_copies; }

int hostgfx_quicksave_requested(void) {
    int r = s_quicksave;
    s_quicksave = 0;
    return r;
}

void hostgfx_quicksave_done(void) { s_saved_at = GetTickCount(); }

/* typing mode (port/ui/pc_typing.c); all inert without the window */
/* --- input tape (PSO_PAD_RECORD / PSO_PAD_REPLAY, see host.c padrec_frame): everything the window feeds the
 * game, in call order - pad frames ('P', 48 bytes), the widescreen cull factor per pad frame ('W', float), the PC
 * keyboard typing reads ('A' available, 'T' toggle key, 'Z' pad Z, 'K' scanned keys). Recorded live, replayed
 * headless, so an online session plays back frame-exact with no window and no server (with PSO_NET_REPLAY).
 * File: "PREC" + u32 version 2 (big endian), then records { u8 tag, u16 length (big endian), data }. --- */
static int s_clip_output;
static FILE* s_tape_out;
static FILE* s_tape_in;
static int s_tape_init, s_tape_ended;
static void tape_init(void) {
    if (s_tape_init) return;
    s_tape_init = 1;
    const char* r = getenv("PSO_PAD_RECORD");
    const char* p = getenv("PSO_PAD_REPLAY");
    if (p && p[0]) {
        unsigned char h[8];
        s_tape_in = fopen(p, "rb");
        if (!s_tape_in || fread(h, 1, 8, s_tape_in) != 8 || memcmp(h, "PREC\0\0\0\2", 8) != 0) {
            printf("pso_recomp: PSO_PAD_REPLAY: cannot read %s (not a version 2 recording)\n", p);
            if (s_tape_in) fclose(s_tape_in);
            s_tape_in = NULL;
        } else {
            printf("pso_recomp: PSO_PAD_REPLAY: input from %s\n", p);
        }
    } else if (r && r[0]) {
        s_tape_out = fopen(r, "wb");
        if (s_tape_out) {
            fwrite("PREC\0\0\0\2", 1, 8, s_tape_out);
            printf("pso_recomp: PSO_PAD_RECORD: input to %s (deterministic game clock, no movies)\n", r);
        } else {
            printf("pso_recomp: PSO_PAD_RECORD: cannot write %s\n", r);
        }
    }
    fflush(stdout);
}
int hostgfx_tape_replaying(void) { tape_init(); return s_tape_in != NULL || s_tape_ended; }
int hostgfx_tape_recording(void) { tape_init(); return s_tape_out != NULL; }
/* record buf[len] under tag, or (replay) fill buf with the next record, which must carry this tag; returns the
 * record's length, or -1 when there is no replay data (no tape, or it ended / went out of step) */
static int clip_tape(char tag, void* buf, int len) {
    tape_init();
    if (s_tape_out && !s_tape_in && !s_tape_ended) {
        unsigned char h[3] = {(unsigned char)tag, (unsigned char)(len >> 8), (unsigned char)len};
        fwrite(h, 1, 3, s_tape_out);
        if (len > 0) fwrite(buf, 1, (size_t)len, s_tape_out);
        if(ferror(s_tape_out)) { fprintf(stderr,"recording: input write failed\n");exit(4); }
        if (tag == 'P') { static unsigned n; if ((++n & 255u) == 0) fflush(s_tape_out); }   /* a crash keeps most of it */
        return len;
    }
    if (!s_tape_in) return -1;
    /* Out of step (the game asks for another record than the next one - its state has left the recording's):
     * the frame records 'P' / 'W' skip ahead to the next record of their kind, so the pad input stays on its
     * frames; any other read gets "no record" (the caller's idle value) and the record stays for later.
     * PSO_PAD_REPLAY_STRICT=1 stops the replay at the first such point instead. */
    static int strict = -1;
    static unsigned resyncs;
    if (strict < 0) { const char* e = getenv("PSO_PAD_REPLAY_STRICT"); strict = e && e[0] == '1'; }
    unsigned char h[3];
    for (;;) {
        const long at = ftell(s_tape_in);
        if (fread(h, 1, 3, s_tape_in) != 3) {
            printf("pso_recomp: PSO_PAD_REPLAY: end of the recording\n");
            break;
        }
        const int n = (h[1] << 8) | h[2];
        if ((char)h[0] == tag && n <= len && (n == 0 || fread(buf, 1, (size_t)n, s_tape_in) == (size_t)n)) return n;
        if ((char)h[0] == tag) { printf("pso_recomp: PSO_PAD_REPLAY: bad record '%c' (%d bytes)\n", tag, n); break; }
        if (++resyncs <= 5 || (resyncs & 1023u) == 0)
            printf("pso_recomp: PSO_PAD_REPLAY: out of step (recorded '%c', the game asked for '%c')%s [%u]\n", h[0], tag,
                   strict ? " - replay stops" : "", resyncs);
        if (strict) break;
        if (tag == 'P' || tag == 'W') { fseek(s_tape_in, at + 3 + n, SEEK_SET); continue; }   /* skip it */
        fseek(s_tape_in, at, SEEK_SET);   /* leave it for its own read */
        return -1;
    }
    fflush(stdout);
    if(strict) exit(4); /* a checkpoint must reach its exact end boundary, not resynchronize */
    fclose(s_tape_in);
    s_tape_in = NULL;
    s_tape_ended = 1;
    return -1;
}
/* PSO_PORT_VERIFY runs a port and then its original from the same state: both must read the same records */
long hostgfx_tape_mark(void) { tape_init(); return s_tape_in ? ftell(s_tape_in) : -1; }
void hostgfx_tape_rewind(long mark) { if (s_tape_in && mark >= 0) fseek(s_tape_in, mark, SEEK_SET); }
int hostgfx_tape(char tag, void* buf, int len) {
    int source=s_tape_in!=NULL || s_tape_ended;
    int n=clip_tape(tag,buf,len);
    if(source && s_tape_out) {
        /* Export the values actually observed, including an old source replay's
         * documented fallback reads. Never carry its resynchronization gaps into
         * the new, strictly ordered tape. */
        int saved=n;
        if(saved<0) {
            saved=len;
            if(tag=='K') saved=0;
            else if(tag=='A' || tag=='T' || tag=='Z') memset(buf,0,len);
            else if(tag=='W') { float one=1.f;memcpy(buf,&one,4); }
            else if(tag=='P') {
                unsigned char* st=buf;
                for(int ch=0;ch<4;ch++) { memset(st+ch*12,0,10);st[ch*12+10]=ch<2 ? 0 : 255; }
            } /* D/S retain the supplied live fallback. */
        }
        unsigned char h[3]={(unsigned char)tag,(unsigned char)(saved>>8),(unsigned char)saved};
        if(fwrite(h,1,3,s_tape_out)!=3 || (saved && fwrite(buf,1,saved,s_tape_out)!=(size_t)saved)) {
            fprintf(stderr,"recording: input write failed\n");exit(4);
        }
    }
    return n;
}
static int tape_flag(char tag, int live) {   /* one-byte reads: recorded / replayed */
    unsigned char v = (unsigned char)(live != 0);
    if (hostgfx_tape_replaying()) return hostgfx_tape(tag, &v, 1) == 1 ? v : 0;
    if (hostgfx_tape_recording()) hostgfx_tape(tag, &v, 1);
    return v;
}
static float s_tape_wide = 1.f;   /* the cull factor of this pad frame while recording / replaying */
void hostgfx_tape_frame(void) {   /* once per pad frame, after the 'P' record (host.c) */
    float f = 1.f;
    if (hostgfx_tape_recording()) { f = hostgfx_wide_factor(); hostgfx_tape('W', &f, 4); }
    else if (hostgfx_tape_replaying()) { if(hostgfx_tape('W', &f, 4)!=4) f=1.f; }
    else return;
    s_tape_wide = f;
}

int hostgfx_typing_available(void) {
    if (hostgfx_tape_replaying()) return tape_flag('A', 0);
    return tape_flag('A', s_state == 1 && s_scan && s_settyping);
}
static int rt_typing_job(void* arg) { s_settyping(*(int*)arg); return 1; }
static int rt_call(int (*fn)(void*), void* arg);
void hostgfx_typing_set(int on) { if (s_state == 1 && s_settyping) rt_call(rt_typing_job, &on); }
int hostgfx_typing_key_down(void) {
    if (hostgfx_tape_replaying()) return tape_flag('T', 0);
    return tape_flag('T', s_state == 1 && s_typekey && s_typekey());
}
int hostgfx_pad_z_down(void) {
    if (hostgfx_tape_replaying()) return tape_flag('Z', 0);
    return tape_flag('Z', s_state == 1 && s_padz && s_padz());
}
int hostgfx_kbd_scan(unsigned char* out, int max) {
    if (hostgfx_tape_replaying()) { const int n = hostgfx_tape('K', out, max); return n > 0 ? n : 0; }
    const int n = (s_state == 1 && s_scan) ? s_scan(out, max) : 0;
    if (hostgfx_tape_recording()) hostgfx_tape('K', out, n > 0 ? n : 0);
    return n;
}

int hostgfx_pad(unsigned char out[12]) {
    return s_state == 1 && s_pad && s_pad(out);
}
int hostgfx_pads(unsigned char out[48]) {
    memset(out,0,48);
    out[34]=out[46]=255;
    if(s_state!=1) return 0;
    if(s_pads) return s_pads(out);
    /* An older renderer supplies P1; leave P2 inserted and neutral. */
    return s_pad && s_pad(out);
}

/* ---- frame pacing (rendering phase step 3) ----
 * The game flips once it sees the VI retrace count reach last flip + its frame interval
 * (Ninja's flip, FUN_8038b688: VIGetRetraceCount / VIWaitForRetrace). Headless, host.c advances
 * the count on every call, so the game never waits. In a live window the count follows a real
 * 59.94 Hz clock instead and VIWaitForRetrace sleeps to the next tick, so the game paces itself
 * (60 or 30 fps, whatever interval it set). The guest timebase (OSGetTime) follows real time too.
 * Rebasing keeps both monotonic across fast-forward (Tab) and slow host frames. */
#define VI_HZ 59.94
#define TB_HZ 40500000.0                    /* GameCube timebase: bus clock / 4 */
static int s_clock = -1;                    /* -1 unchecked, 0 off, 1 real-time */
static LARGE_INTEGER s_qpf;
/* The VI base may be NEGATIVE (the game's count behind real time since s_t0 - e.g. a fresh
 * boot, whose disc loading takes real seconds), so "started" is its own flag. Formerly a
 * base < 0 meant "not started": on a fresh boot the timebase then re-started every batch and stood
 * still at ~10 s of game time, and anything waiting on OSGetTime (the fade after the calendar
 * screen) waited forever. Resumed save states hid it (their clock is far ahead: positive bases). */
static long long s_vi_base;                 /* VI count = s_vi_base + ticks since s_t0 */
static unsigned long long s_tb_anchor;      /* integer epoch: dates exceed double's exact integer range */
static double s_tb_at;                      /* elapsed host seconds at that anchor */
static int s_vi_started, s_tb_started;
static LARGE_INTEGER s_t0;
static int s_fast, s_fast_checked;

/* per-frame time breakdown (performance work): seconds spent in the renderer call
 * (pso_gfx_frame: Aurora's command processing + present) and in the retrace wait; the rest of a
 * frame is the recompiled game code + host hooks. Shown in the window title; PSO_GFX_PROF=1 also
 * logs one line per second. */
static double p_render, p_wait;
static unsigned long long s_prof_bytes;
static unsigned p_frames;
static double prof_now(void) {
    static LARGE_INTEGER f, t0;
    LARGE_INTEGER t;
    if (!f.QuadPart) { QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0); }
    QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - t0.QuadPart) / (double)f.QuadPart;
}

static double seconds(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - s_t0.QuadPart) / (double)s_qpf.QuadPart;
}

int hostgfx_live_clock(void) {
    if (s_clock < 0) {
        const char* e = getenv("PSO_GFX_PACE");
        /* PSO_NO_DRAW=1 (launcher_boot.c) leaves the renderer out, but the game must see the same clock path
         * as a drawn replay (under PSO_DET_CLOCK it needs nothing from the renderer) */
        const char* nd = getenv("PSO_NO_DRAW");
        s_clock = (hostgfx_enabled() || (nd && nd[0] == '1')) && !(e && e[0] == '0');
        if (s_clock) {
            QueryPerformanceFrequency(&s_qpf);
            QueryPerformanceCounter(&s_t0);
            s_vi_started = 0;
            s_tb_started = 0;
            timeBeginPeriod(1);             /* 1 ms Sleep granularity */
            printf("pso_recomp: PSO_GFX: frame pacing on (VI clock %.2f Hz; hold Tab to fast-forward, PSO_GFX_PACE=0 turns it off)\n", VI_HZ);
        }
    }
    return s_clock == 1;
}

/* Tab held in the window: sampled once per pad frame (hostgfx_frame) */
static int fast(void) { return s_fast; }

/* PSO_DET_CLOCK=1 (on by itself while PSO_PAD_RECORD records): the window still runs at normal speed, but the
 * game sees the headless clock - the VI count moves one per retrace wait, the timebase one frame per dispatch
 * batch - instead of real time. A recorded session (pad + network, host.c) then replays headless frame-exact. */
static volatile LONG s_clip_clock;
void hostgfx_clip_clock(void) { InterlockedExchange(&s_clip_clock,1); }
int hostgfx_det_clock(void) {
    if(s_clip_clock) return 1;
    static int v = -1;
    if (v < 0) {
        const char* d = getenv("PSO_DET_CLOCK");
        const char* r = getenv("PSO_PAD_RECORD");
        v = (d && d[0] && d[0] != '0') || (r && r[0]) ? 1 : 0;
    }
    return v;
}

unsigned hostgfx_vi_count(unsigned cur, int wait) {
    if (hostgfx_det_clock()) {
        static long long n;                 /* retrace waits since t0: paced at VI_HZ unless Tab is held */
        static double t0 = -1;
        /* Recording (s_clip_clock) paces whole game frames instead (det_frame_pace): the game also polls the
         * count, so per-wait pacing alone let a recorded session run ~3x faster than real time. */
        /* A replay runs as fast as it can, unless PSO_REPLAY_PACE=1 (test aid, 2026-11-26): then it is paced like
         * live play, so timing-dependent effects (frame interpolation, presents per tick) match the user's session.
         * The game sees the same values either way: pacing only sleeps. */
        static int replay_pace = -1;
        if (replay_pace < 0) { const char* e = getenv("PSO_REPLAY_PACE"); replay_pace = e && e[0] == '1'; }
        if (wait && !s_clip_clock && !fast() && (!hostgfx_tape_replaying() || replay_pace)) {
            const double now = prof_now();
            if (t0 < 0 || now - (t0 + (double)n / VI_HZ) > 0.25) { t0 = now; n = 0; }   /* start / far behind */
            n++;
            const double due = t0 + (double)n / VI_HZ;
            for (;;) {
                const double left = due - prof_now();
                if (left <= 0) break;
                if (left > 0.002) Sleep((DWORD)((left - 0.0015) * 1000.0));
            }
        }
        return cur + 1u;                    /* as headless (host.c): every call moves the count by one */
    }
    double now = seconds();
    long long ticks = (long long)(now * VI_HZ);
    if (!s_vi_started) { s_vi_base = (long long)cur - ticks; s_vi_started = 1; }
    if (fast()) {                           /* unpaced: count per call, then continue from there */
        s_vi_base = (long long)cur + (wait ? 1 : 0) - ticks;
        return cur + (wait ? 1u : 0u);
    }
    long long v = s_vi_base + ticks;
    if (wait) {
        /* sleep to the next tick boundary (Sleep for the bulk, spin the last ~1.5 ms) */
        long long target = (v >= (long long)cur ? v : (long long)cur) + 1;
        double due = (double)(target - s_vi_base) / VI_HZ;
        double w0 = prof_now();
        for (;;) {
            double left = due - seconds();
            if (left <= 0) break;
            if (left > 0.002) Sleep((DWORD)((left - 0.0015) * 1000.0));
        }
        p_wait += prof_now() - w0;
        v = target;
    }
    if (v < (long long)cur) {               /* never run the count backwards */
        s_vi_base += (long long)cur - v;
        v = cur;
    }
    return (unsigned)v;
}

unsigned long long hostgfx_timebase(unsigned long long tb, unsigned long long headless_step) {
    if (hostgfx_det_clock()) return tb + headless_step;   /* the headless clock (see hostgfx_det_clock) */
    double now = seconds();
    if (!s_tb_started || fast()) {          /* start, or fast-forward: old per-batch step, rebased */
        unsigned long long t = !s_tb_started ? tb : tb + headless_step;
        s_tb_anchor = t;
        s_tb_at = now;
        s_tb_started = 1;
        return t;
    }
    double elapsed = now - s_tb_at;
    unsigned long long t = s_tb_anchor + (elapsed > 0 ? (unsigned long long)(elapsed * TB_HZ) : 0);
    /* Clamp without moving the origin: polling/rounding must never permanently
     * accelerate the clock. Explicit fast-forward above is the only rebase. */
    return t > tb ? t : tb;
}

static void reserve(size_t extra) {
    if (s_len + extra <= s_cap) return;
    while (s_len + extra > s_cap) s_cap = s_cap ? s_cap * 2 : (1u << 20);
    s_buf = (unsigned char*)realloc(s_buf, s_cap);
}

static unsigned be32(const unsigned char* p) {
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

static unsigned bits(unsigned v, int lo, int n) { return (v >> lo) & ((1u << n) - 1); }

/* bytes per vertex for VAT format fmt (the same rules as tools/gxfifo.py vertex_size) */
static unsigned vertex_size(int fmt) {
    static const unsigned comp[8] = {1, 1, 2, 2, 4, 0, 0, 0};
    static const unsigned clr[8] = {2, 3, 4, 2, 3, 4, 0, 0};
    unsigned lo = g_cp[0x50], hi = g_cp[0x60], a = g_cp[0x70 + fmt], b = g_cp[0x80 + fmt], c = g_cp[0x90 + fmt];
    unsigned size = bits(lo, 0, 1);
    for (int i = 0; i < 8; i++) size += bits(lo, 1 + i, 1);
#define IDX(t) ((t) == 2 ? 1u : (t) == 3 ? 2u : 0u)
    unsigned t = bits(lo, 9, 2);
    size += t == 1 ? (bits(a, 0, 1) ? 3 : 2) * comp[bits(a, 1, 3)] : IDX(t);
    t = bits(lo, 11, 2);
    if (t == 1) size += (bits(a, 9, 1) ? 9 : 3) * comp[bits(a, 10, 3)];
    else if (t) size += IDX(t) * ((bits(a, 9, 1) && bits(a, 31, 1)) ? 3 : 1);
    t = bits(lo, 13, 2); size += t == 1 ? clr[bits(a, 14, 3)] : IDX(t);
    t = bits(lo, 15, 2); size += t == 1 ? clr[bits(a, 18, 3)] : IDX(t);
    const unsigned tc[8][3] = {{a, 21, 22}, {b, 0, 1}, {b, 9, 10}, {b, 18, 19}, {b, 27, 28}, {c, 5, 6}, {c, 14, 15}, {c, 23, 24}};
    for (int i = 0; i < 8; i++) {
        t = bits(hi, 2 * i, 2);
        size += t == 1 ? (bits(tc[i][0], tc[i][1], 1) ? 2 : 1) * comp[bits(tc[i][0], tc[i][2], 3)] : IDX(t);
    }
#undef IDX
    return size;
}

/* length of the command at p: 0 = not complete yet, (size_t)-1 = unknown opcode */
static size_t cmd_len(const unsigned char* p, size_t avail) {
    unsigned op = p[0];
    if (op == 0x50 && avail >= 3 && p[1] == 0 && p[2] == 0x53) return 4;
    if (op == 0x00 || op == 0x48) return 1;
    if (op == 0x08) return 6;
    if (op == 0x61) return 5;
    if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) return 5;
    if (op == 0x40) return 9;
    if (op == 0x10) return avail < 5 ? 0 : 5 + 4 * (size_t)((be32(p + 1) >> 16) + 1);
    if (op >= 0x80 && op <= 0xBF)
        return avail < 3 ? 0 : 3 + (size_t)((unsigned)p[1] << 8 | p[2]) * vertex_size(op & 7);
    return (size_t)-1;
}

static void track_span(const unsigned char* p, size_t n, const unsigned char* ram, unsigned ram_size, int depth);

/* ---- PSO_GXLOG: the rendering proof ----
 * PSO_GXLOG=<file> writes one line per pad frame with a digest of EVERYTHING the GPU consumed in
 * that frame: every command as it arrives (display lists expanded, at the time they are called),
 * plus the guest RAM the commands make the GPU read - the indexed vertex-array ranges a draw
 * touches, the texture images its TEV stages sample (level 0 + mip levels; de-duplicated per frame
 * by address/size/format), palette loads (BP 0x65), TMEM preloads (BP 0x63) and indexed matrix
 * loads (LOAD_INDX). Two runs that render the same way give the same lines - tools/gx_ab.py runs a
 * save state with and without PSO_PORT and compares them, as port_ab.py does for the card logs.
 * PSO_GXLOG_DETAIL=<from>:<count> adds one line per command for those frames (to find the first
 * differing command). Not covered: EFB copies (the GPU writes RAM there, nothing to read) and
 * vertex arrays read through a VAT/VCD change inside one draw (cannot happen). */
static FILE* s_gl;
static int s_gl_state = -1;                 /* -1 unread, 0 off, 1 on */
static unsigned long long s_gl_frame, s_gl_dfrom = ~0ull, s_gl_dto;
static unsigned long long s_gl_h, s_gl_bytes, s_gl_cmds, s_gl_draws, s_gl_dl, s_gl_tex, s_gl_texbytes, s_gl_arrbytes;
#define GL_TEXSEEN 1024
static struct { unsigned addr, size, fmt; unsigned long long frame; } s_gl_seen[GL_TEXSEEN];

/* 8 bytes per step (2026-11-19): the byte-wise FNV-1a cost card-test runs ~45 ms per frame (every texture and vertex
 * array is hashed each frame), more than half the frame. Digests differ from logs written before this change, so
 * compare only logs from builds on the same side of it. */
static unsigned long long gl_hash(unsigned long long h, const unsigned char* p, size_t n) {
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        unsigned long long w;
        memcpy(&w, p + i, 8);
        h ^= w; h *= 0x100000001B3ull; h ^= h >> 29;
    }
    for (; i < n; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    return h;
}
static unsigned long long gl_hash_u32(unsigned long long h, unsigned v) {
    unsigned char b[4] = {(unsigned char)(v >> 24), (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v};
    return gl_hash(h, b, 4);
}
static int gl_detail(void) { return s_gl_frame >= s_gl_dfrom && s_gl_frame < s_gl_dto; }

static void gl_close(void) { if (s_gl) { fflush(s_gl); fclose(s_gl); s_gl = NULL; } s_gl_state = 0; }

static void gl_init(void) {
    const char* p = getenv("PSO_GXLOG");
    s_gl_state = 0;
    if (!p || !p[0]) return;
    s_gl = fopen(p, "w");
    if (!s_gl) { printf("pso_recomp: PSO_GXLOG: cannot open %s\n", p); return; }
    const char* d = getenv("PSO_GXLOG_DETAIL");
    if (d && d[0]) {
        unsigned long long a = 0, n = 1;
        if (sscanf(d, "%llu:%llu", &a, &n) >= 1) { s_gl_dfrom = a; s_gl_dto = a + (n ? n : 1); }
    }
    s_gl_h = 0xCBF29CE484222325ull;
    s_gl_state = 1;
    atexit(gl_close);
    printf("pso_recomp: PSO_GXLOG: GPU input digest per frame -> %s\n", p);
}

/* hash a RAM range the GPU reads (clipped to RAM); tag = what it is, for the detail lines */
static void gl_ram(const unsigned char* ram, unsigned ram_size, unsigned addr, unsigned size, const char* tag,
                   unsigned long long* counter) {
    addr &= 0x1FFFFFFFu;
    if (addr >= ram_size) size = 0;
    else if (size > ram_size - addr) size = ram_size - addr;
    unsigned long long h = gl_hash(0xCBF29CE484222325ull, ram + addr, size);
    s_gl_h = gl_hash_u32(gl_hash_u32(s_gl_h, addr), size);
    s_gl_h ^= h; s_gl_h *= 0x100000001B3ull;
    *counter += size;
    if (gl_detail()) fprintf(s_gl, "      %s %08X +%X h=%016llX\n", tag, 0x80000000u | addr, size, h);
}

/* bytes of one texture level */
static unsigned gl_tex_level(unsigned fmt, unsigned w, unsigned h) {
    unsigned bw, bh, bb = 32;
    switch (fmt) {
    case 0x0: case 0x8: case 0xE: bw = 8; bh = 8; break;              /* I4, C4, CMPR */
    case 0x1: case 0x2: case 0x9: bw = 8; bh = 4; break;              /* I8, IA4, C8 */
    case 0x3: case 0x4: case 0x5: case 0xA: bw = 4; bh = 4; break;    /* IA8, RGB565, RGB5A3, C14X2 */
    case 0x6: bw = 4; bh = 4; bb = 64; break;                         /* RGBA8 */
    default: return 0;
    }
    return ((w + bw - 1) / bw) * ((h + bh - 1) / bh) * bb;
}

/* the textures the current TEV stages sample */
static void gl_textures(const unsigned char* ram, unsigned ram_size) {
    unsigned stages = bits(g_bp[0x00], 10, 4) + 1, maps = 0;
    for (unsigned s = 0; s < stages; s++) {
        unsigned f = (s & 1) ? g_bp[0x28 + s / 2] >> 12 : g_bp[0x28 + s / 2];
        if (bits(f, 6, 1)) maps |= 1u << bits(f, 0, 3);
    }
    for (unsigned m = 0; m < 8; m++) {
        if (!(maps & (1u << m))) continue;
        unsigned i0 = g_bp[m < 4 ? 0x88 + m : 0xA8 + m - 4], i1 = g_bp[m < 4 ? 0x8C + m : 0xAC + m - 4];
        unsigned i3 = g_bp[m < 4 ? 0x94 + m : 0xB4 + m - 4];
        unsigned m0 = g_bp[m < 4 ? 0x80 + m : 0xA0 + m - 4], m1 = g_bp[m < 4 ? 0x84 + m : 0xA4 + m - 4];
        if (bits(i1, 21, 1)) continue;          /* preloaded TMEM: its bytes were hashed at the preload */
        unsigned w = bits(i0, 0, 10) + 1, h = bits(i0, 10, 10) + 1, fmt = bits(i0, 20, 4);
        unsigned addr = (i3 & 0xFFFFFFu) << 5, size = gl_tex_level(fmt, w, h);
        unsigned minf = bits(m0, 5, 3);
        if (minf != 0 && minf != 4)             /* a mipmapping filter: the levels up to the max LOD */
            for (unsigned l = bits(m1, 8, 8) / 16; l-- && (w > 1 || h > 1);) {
                w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1;
                size += gl_tex_level(fmt, w, h);
            }
        unsigned slot = (addr * 2654435761u ^ size * 40503u ^ fmt) % GL_TEXSEEN;
        if (s_gl_seen[slot].frame == s_gl_frame + 1 && s_gl_seen[slot].addr == addr &&
            s_gl_seen[slot].size == size && s_gl_seen[slot].fmt == fmt)
            continue;                           /* already hashed this frame */
        s_gl_seen[slot].addr = addr; s_gl_seen[slot].size = size; s_gl_seen[slot].fmt = fmt;
        s_gl_seen[slot].frame = s_gl_frame + 1;
        s_gl_tex++;
        gl_ram(ram, ram_size, addr, size, "tex", &s_gl_texbytes);
    }
}

/* a draw: the vertex-array ranges its indexed attributes reach, then its textures */
static void gl_draw(const unsigned char* p, const unsigned char* ram, unsigned ram_size) {
    static const unsigned comp[8] = {1, 1, 2, 2, 4, 0, 0, 0};
    static const unsigned clr[8] = {2, 3, 4, 2, 3, 4, 0, 0};
    int fmt = p[0] & 7;
    unsigned n = (unsigned)p[1] << 8 | p[2];
    unsigned lo = g_cp[0x50], hi = g_cp[0x60], a = g_cp[0x70 + fmt], b = g_cp[0x80 + fmt], c = g_cp[0x90 + fmt];
    /* the attributes in vertex order: input size, array (-1 = none), element size, indices */
    struct { unsigned size; int arr; unsigned elem, nidx; } at[21];
    int na = 0;
    for (int i = 0; i < 9; i++)                 /* the matrix indices: one byte each, direct */
        if (bits(lo, i, 1)) { at[na].size = 1; at[na].arr = -1; at[na].elem = 0; at[na].nidx = 0; na++; }
    const unsigned tc[8][3] = {{a, 21, 22}, {b, 0, 1}, {b, 9, 10}, {b, 18, 19}, {b, 27, 28}, {c, 5, 6}, {c, 14, 15}, {c, 23, 24}};
    for (int k = 0; k < 12; k++) {
        unsigned t = k < 4 ? bits(lo, 9 + 2 * k, 2) : bits(hi, 2 * (k - 4), 2), elem, idx = 1;
        if (!t) continue;
        if (k == 0) elem = (bits(a, 0, 1) ? 3 : 2) * comp[bits(a, 1, 3)];
        else if (k == 1) {
            elem = (bits(a, 9, 1) ? 9 : 3) * comp[bits(a, 10, 3)];
            if (bits(a, 9, 1) && bits(a, 31, 1)) { elem = 3 * comp[bits(a, 10, 3)]; idx = 3; }
        } else if (k < 4) elem = clr[bits(a, k == 2 ? 14 : 18, 3)];
        else elem = (bits(tc[k - 4][0], tc[k - 4][1], 1) ? 2 : 1) * comp[bits(tc[k - 4][0], tc[k - 4][2], 3)];
        at[na].arr = t == 1 ? -1 : k;
        at[na].elem = elem;
        at[na].nidx = t == 1 ? 0 : idx;
        at[na].size = t == 1 ? elem : (t == 2 ? 1u : 2u) * idx;
        na++;
    }
    unsigned maxi[12] = {0}, used = 0, vsize = 0;
    for (int i = 0; i < na; i++) vsize += at[i].size;
    for (unsigned v = 0; v < n; v++) {
        const unsigned char* q = p + 3 + (size_t)v * vsize;
        for (int i = 0; i < na; q += at[i].size, i++) {
            if (at[i].arr < 0) continue;
            unsigned isz = at[i].size / at[i].nidx;
            for (unsigned j = 0; j < at[i].nidx; j++) {
                unsigned x = isz == 1 ? q[j] : (unsigned)q[2 * j] << 8 | q[2 * j + 1];
                if (x == (isz == 1 ? 0xFFu : 0xFFFFu)) continue;    /* the "skip" index */
                int k = at[i].arr;
                if (!(used & (1u << k)) || x > maxi[k]) maxi[k] = x;
                used |= 1u << k;
            }
        }
    }
    for (int k = 0; k < 12; k++) {
        if (!(used & (1u << k))) continue;
        unsigned elem = 0;
        for (int i = 0; i < na; i++) if (at[i].arr == k) elem = at[i].elem;
        unsigned stride = g_cp[0xB0 + k] & 0xFFu;
        gl_ram(ram, ram_size, g_cp[0xA0 + k], maxi[k] * stride + elem, "arr", &s_gl_arrbytes);
    }
    gl_textures(ram, ram_size);
}

/* one complete command, before the state shadow takes it */
static void gl_cmd(const unsigned char* p, const unsigned char* ram, unsigned ram_size, int depth) {
    if (p[0] == 0x50) return; /* host pass metadata is outside the guest GX digest */
    unsigned op = p[0];
    size_t len = cmd_len(p, (size_t)-2);
    if (len == (size_t)-1) return;
    s_gl_h = gl_hash(s_gl_h ^ (unsigned)depth, p, len);
    s_gl_bytes += len;
    s_gl_cmds++;
    if (gl_detail()) {
        unsigned long long h = gl_hash(0xCBF29CE484222325ull, p, len);
        fprintf(s_gl, "  %s%02X len %zu h=%016llX", depth ? "  dl " : "", op, len, h);
        /* a draw shows up to 160 bytes (direct vertex data, to see which value differs) */
        const size_t show = (op >= 0x80 && op <= 0xBF) || op == 0x10 ? 161 : 13;   /* and XF loads */
        for (size_t i = 1; i < len && i < show; i++) fprintf(s_gl, "%s%02X", i == 1 ? " : " : "", p[i]);
        fprintf(s_gl, "%s\n", len > show ? " .." : "");
    }
    if (op >= 0x80 && op <= 0xBF) { s_gl_draws++; gl_draw(p, ram, ram_size); }
    else if (op == 0x40) s_gl_dl++;
    else if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) {
        unsigned k = (op - 0x20) / 8, idx = (unsigned)p[1] << 8 | p[2], al = (unsigned)p[3] << 8 | p[4];
        gl_ram(ram, ram_size, (g_cp[0xAC + k] & 0x1FFFFFFFu) + idx * (g_cp[0xBC + k] & 0xFFu), 4 * ((al >> 12) + 1),
               "indx", &s_gl_arrbytes);
    } else if (op == 0x61) {
        unsigned v = be32(p + 1), reg = v >> 24;
        if (reg == 0x65)                        /* palette load: RAM -> TMEM */
            gl_ram(ram, ram_size, (g_bp[0x64] & 0xFFFFFFu) << 5, bits(v, 10, 11) * 32, "tlut", &s_gl_texbytes);
        else if (reg == 0x63)                   /* TMEM preload */
            gl_ram(ram, ram_size, (g_bp[0x60] & 0xFFFFFFu) << 5, bits(v, 0, 15) * 32, "preload", &s_gl_texbytes);
    }
}

/* the end of a pad frame: its line */
static void gl_frame(void) {
    if (s_gl_state != 1) return;
    fprintf(s_gl, "frame %llu bytes %llu cmds %llu draws %llu dl %llu tex %llu texbytes %llu arrbytes %llu hash %016llX%s\n",
            s_gl_frame, s_gl_bytes, s_gl_cmds, s_gl_draws, s_gl_dl, s_gl_tex, s_gl_texbytes, s_gl_arrbytes, s_gl_h,
            s_desync ? " DESYNC" : "");
    s_gl_frame++;
    s_gl_h = 0xCBF29CE484222325ull;
    s_gl_bytes = s_gl_cmds = s_gl_draws = s_gl_dl = s_gl_tex = s_gl_texbytes = s_gl_arrbytes = 0;
    if ((s_gl_frame & 63) == 0) fflush(s_gl);
}

/* update the state shadow for one complete command */
static void track_cmd(const unsigned char* p, const unsigned char* ram, unsigned ram_size, int depth) {
    unsigned op = p[0];
    if (s_gl_state == 1) gl_cmd(p, ram, ram_size, depth);
    if (op == 0x08) {
        g_cp[p[1]] = be32(p + 2);
        g_cpv[p[1]] = 1;
    } else if (op == 0x61) {
        unsigned v = be32(p + 1), reg = v >> 24;
        if (reg == 0xFE) { g_bpmask = v & 0xFFFFFFu; return; }
        g_bp[reg] = (g_bp[reg] & ~g_bpmask) | (v & g_bpmask & 0xFFFFFFu);
        g_bpv[reg] = 1;
        g_bpmask = 0xFFFFFFu;
        if (reg == 0x52 && (g_bp[reg] & (1u << 14))) {
            s_xfb_copies++;
            /* PADRead presents this image after the session may have already
             * replaced its controller. Bind the policy to the image now, while
             * its session still exists. Keep it until a newer display copy. */
            s_display_mask=pso_prompt_frame_black(ram,ram_size,prompt_auto_enabled());
            s_display_mask_valid=1;
            s_display_scene=pso_prompt_word(ram,ram_size,0x80496520u);
            s_display_mode=pso_prompt_word(ram,ram_size,0x8057A740u);
        }
        if (s_tlutcheck) {                      /* PSO_GFX_TLUTCHECK: palette / preload diagnostics */
            if (reg == 0x65)
                for (unsigned u = bits(v, 0, 10), n = (bits(v, 10, 11) * 32 + 511) / 512; n--; u++)
                    s_tlut_seen[u & 2047] = 1;
            if ((reg >= 0x98 && reg <= 0x9B) || (reg >= 0xB8 && reg <= 0xBB)) {
                unsigned u = bits(v, 0, 10);
                if (!s_tlut_seen[u] && s_tlut_warned[u]++ == 0)
                    printf("  [tlutcheck] frame %llu: SETTLUT (BP %02X) uses TMEM palette %03X (+0x%05X) never loaded in this run\n",
                           s_frames, reg, u, u << 9);
            }
            if (reg == 0x63 && s_preloads++ < 8)
                printf("  [tlutcheck] frame %llu: TMEM preload (BP 63 = %06X, src %06X)\n", s_frames, v & 0xFFFFFFu,
                       (g_bp[0x60] & 0xFFFFFFu) << 5);
            if (((reg >= 0x8C && reg <= 0x8F) || (reg >= 0xAC && reg <= 0xAF)) && (v & (1u << 21)) &&
                s_preload_uses++ < 8)
                printf("  [tlutcheck] frame %llu: texture reads preloaded TMEM (BP %02X = %06X)\n", s_frames, reg,
                       v & 0xFFFFFFu);
        }
        if (reg == 0x65) {                      /* palette load: RAM -> TMEM, as the GPU does */
            unsigned tmem = bits(v, 0, 10) << 9, size = bits(v, 10, 11) * 32;
            unsigned src = ((g_bp[0x64] & 0xFFFFFFu) << 5) & 0x1FFFFFFFu;
            if (src < ram_size && tmem < TMEM_SIZE) {
                if (size > ram_size - src) size = ram_size - src;
                if (size > TMEM_SIZE - tmem) size = TMEM_SIZE - tmem;
                memcpy(g_tmem + tmem, ram + src, size);
                if (tmem < g_tmem_lo) g_tmem_lo = tmem;
                if (tmem + size > g_tmem_hi) g_tmem_hi = tmem + size;
            }
        }
    } else if (op == 0x10) {
        unsigned hdr = be32(p + 1), cnt = (hdr >> 16) + 1, addr = hdr & 0xFFFF;
        for (unsigned k = 0; k < cnt; k++)
            if (addr + k < XF_WORDS) { g_xf[addr + k] = be32(p + 5 + 4 * k); g_xfv[addr + k] = 1; }
    } else if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) {
        /* indexed XF load from the CP 0xAC.. arrays, read from RAM now */
        unsigned k = (op - 0x20) / 8, idx = (unsigned)p[1] << 8 | p[2], al = (unsigned)p[3] << 8 | p[4];
        unsigned len = (al >> 12) + 1, dst = al & 0xFFF;
        unsigned src = ((g_cp[0xAC + k] & 0x1FFFFFFFu) + idx * (g_cp[0xBC + k] & 0xFFu)) & 0x1FFFFFFFu;
        for (unsigned w = 0; w < len && src + 4 * w + 4 <= ram_size; w++)
            if (dst + w < XF_WORDS) { g_xf[dst + w] = be32(ram + src + 4 * w); g_xfv[dst + w] = 1; }
    } else if (op == 0x40 && depth == 0) {
        /* display list: the state it sets, read from RAM now (lists cannot nest) */
        unsigned addr = be32(p + 1) & 0x1FFFFFFFu, size = be32(p + 5);
        if (addr < ram_size && size <= ram_size - addr) track_span(ram + addr, size, ram, ram_size, 1);
    }
}

static void track_span(const unsigned char* p, size_t n, const unsigned char* ram, unsigned ram_size, int depth) {
    size_t pos = 0;
    while (pos < n) {
        size_t need = cmd_len(p + pos, n - pos);
        if (need == 0 || need == (size_t)-1 || need > n - pos) return;
        track_cmd(p + pos, ram, ram_size, depth);
        pos += need;
    }
}

static size_t put_tmem_write(unsigned char* p, unsigned tmem, const unsigned char* data, unsigned size) {
    p[0] = 0x50;                                /* GX_AURORA */
    p[1] = 0x00; p[2] = 0x50;                   /* GX_AURORA_PSO_TMEM_WRITE */
    p[3] = tmem >> 24; p[4] = tmem >> 16; p[5] = tmem >> 8; p[6] = tmem;
    p[7] = size >> 24; p[8] = size >> 16; p[9] = size >> 8; p[10] = size;
    memcpy(p + 11, data, size);
    return 11 + size;
}

/* a palette load just completed at s_buf[end]: insert GX_AURORA_PSO_TMEM_WRITE with the bytes
 * (already copied into the TMEM shadow by track_cmd) */
static void inject_tlut(size_t end, unsigned v65) {
    unsigned tmem = bits(v65, 0, 10) << 9, size = bits(v65, 10, 11) * 32;
    if (!size || tmem >= TMEM_SIZE) return;
    if (size > TMEM_SIZE - tmem) size = TMEM_SIZE - tmem;
    size_t n = 11 + size;
    reserve(n);
    memmove(s_buf + end + n, s_buf + end, s_len - end);
    put_tmem_write(s_buf + end, tmem, g_tmem + tmem, size);
    s_len += n;
    s_parsed += n;                              /* the injected command is not re-parsed */
    s_tlut_loads++;
}

/* parse every complete command after s_parsed */
/* bytes the pending (incomplete) command still needs before parse can make progress; hostgfx_write skips parse
 * until they have arrived (a draw's vertex data comes one 4-byte FIFO write at a time: re-parsing the same
 * unfinished command after every word cost ~20 % of the game thread in busy scenes, 2026-10-22). Relative, so it
 * survives the buffer shifts of the frame hand-over and the resume prologue. */
static size_t s_wait_bytes;
static void parse(const unsigned char* ram, unsigned ram_size) {
    s_wait_bytes = 0;
    while (!s_desync && s_parsed < s_len) {
        const unsigned char* p = s_buf + s_parsed;
        size_t need = cmd_len(p, s_len - s_parsed);
        if (need == (size_t)-1) {
            s_desync = 1;
            printf("pso_recomp: PSO_GFX: unknown GX opcode %02X at frame byte %zu - GPU tracking off\n",
                   p[0], s_parsed);
            return;
        }
        if (need == 0) return;   /* header incomplete: its length is not known yet */
        if (s_len - s_parsed < need) { s_wait_bytes = need - (s_len - s_parsed); return; }
        if(s_ui_pending<s_ui_count&&s_parsed>=s_ui_tags[s_ui_pending*UI_WORDS]&&
           ((p[0]>=0x80&&p[0]<=0xBF)||p[0]==0x40)){
            // Identical replay passes may share one logical sprite. Certify
            // their actual complete vertex command before allowing deduplication.
            if(p[0]>=0x80&&p[0]<=0xBF){unsigned long long h=0xCBF29CE484222325ull;
              for(size_t i=0;i<need;i++)h=(h^p[i])*0x100000001B3ull;
              // Same vertices with different opacity are different draws, not
              // identical repeated passes. Reject that reused owner up front.
              h=(h^g_xf[0x100C])*0x100000001B3ull;
              if(s_ui_tags[s_ui_pending*UI_WORDS+1]==UI_TEXT||s_ui_tags[s_ui_pending*UI_WORDS+1]==UI_PART){
                for(unsigned k=0x101A;k<=0x101F;k++)h=(h^g_xf[k])*0x100000001B3ull;
                for(unsigned k=0x20;k<=0x21;k++)h=(h^g_bp[k])*0x100000001B3ull;
                h=(h^g_bp[0x59])*0x100000001B3ull;
              }
              s_ui_tags[s_ui_pending*UI_WORDS+7]=(unsigned)(h>>32);s_ui_tags[s_ui_pending*UI_WORDS+8]=(unsigned)h;
            }
            s_ui_pending=~0u;
        }
        track_cmd(p, ram, ram_size, 0);
        unsigned op = p[0], v = op == 0x61 ? be32(p + 1) : 0;
        s_parsed += need;
        if (op == 0x61 && (v >> 24) == 0x65) inject_tlut(s_parsed, v);
    }
}

void hostgfx_write(const void* ram, unsigned ram_size, unsigned long long value, unsigned size) {
    static int slow = -1;   /* PSO_GX_SLOWPATH=1: parse after every write, as before (A/B check of the shortcut) */
    if (slow < 0) { slow = getenv("PSO_GX_SLOWPATH") != NULL; if (s_gl_state < 0) gl_init(); }
    if (s_len + 8 > s_cap) reserve(8);
    unsigned char* d = s_buf + s_len;
    if (size == 4) { d[0] = (unsigned char)(value >> 24); d[1] = (unsigned char)(value >> 16); d[2] = (unsigned char)(value >> 8); d[3] = (unsigned char)value; }
    else for (int i = (int)size - 1; i >= 0; i--) { d[i] = (unsigned char)value; value >>= 8; }
    s_len += size;
    if (!slow && s_wait_bytes > size) { s_wait_bytes -= size; return; }   /* the pending command is still incomplete */
    parse((const unsigned char*)ram, ram_size);
}

/* In-band metadata travels with the buffered FIFO, recordings and interpolated
 * replay. It is never written into the guest FIFO or its GX state snapshot. */
void hostgfx_shadow_marker(const void* ram, unsigned ram_size, unsigned kind) {
    parse((const unsigned char*)ram, ram_size);
    if (s_desync || s_parsed != s_len) return;
    reserve(4);
    s_buf[s_len++] = 0x50; s_buf[s_len++] = 0; s_buf[s_len++] = 0x53; s_buf[s_len++] = (unsigned char)kind;
    s_parsed = s_len;
}

/* Draw-scope markers for the lighting debug tools (pso_ep3_modern_lighting_plan.md): 3 / 4 = scenery begin / end
 * (TScene_Render), 5 / 6 = sky begin / end (TSceneSora_Render). Same in-band command as the shadow marker. Written
 * only while the renderer asks for them (pso_gfx_scope_markers: a debug view or a lighting dump), so the FIFO of
 * every other run is unchanged. */
int hostgfx_scope_wanted(void) { return s_state == 1 && s_inited && s_scope_markers && s_scope_markers(); }
void hostgfx_scope_marker(const void* ram, unsigned ram_size, unsigned kind) {
    if (!hostgfx_scope_wanted()) return;
    hostgfx_shadow_marker(ram, ram_size, kind);
}

/* BP registers that TRIGGER something (copies, palette loads, cache invalidation, tokens,
 * preloads, the mask) - never re-sent by the resume prologue */
static int bp_is_trigger(unsigned reg) {
    return reg == 0x45 || reg == 0x46 || reg == 0x47 || reg == 0x48 || reg == 0x52 || reg == 0x63 ||
           reg == 0x65 || reg == 0x66 || reg == 0x67 || reg == 0xFE || reg == 0x0F;
}

/* the resume prologue: the shadowed state as commands, inserted before the first frame */
static void insert_prologue(void) {
    size_t cap = 256 * 6 + 256 * 5 + XF_WORDS * 5 + 64 + (g_tmem_hi > g_tmem_lo ? 11 + (g_tmem_hi - g_tmem_lo) : 0);
    unsigned char* pro = (unsigned char*)malloc(cap);
    size_t n = 0;
    for (unsigned r = 0; r < 256; r++)
        if (g_cpv[r]) {
            pro[n++] = 0x08; pro[n++] = (unsigned char)r;
            pro[n++] = g_cp[r] >> 24; pro[n++] = g_cp[r] >> 16; pro[n++] = g_cp[r] >> 8; pro[n++] = g_cp[r];
        }
    for (unsigned a = 0; a < XF_WORDS;) {       /* runs of known XF words, at most 16 per load */
        if (!g_xfv[a]) { a++; continue; }
        unsigned e = a;
        while (e < XF_WORDS && g_xfv[e] && e - a < 16) e++;
        unsigned hdr = ((e - a - 1) << 16) | a;
        pro[n++] = 0x10;
        pro[n++] = hdr >> 24; pro[n++] = hdr >> 16; pro[n++] = hdr >> 8; pro[n++] = hdr;
        for (unsigned w = a; w < e; w++) {
            pro[n++] = g_xf[w] >> 24; pro[n++] = g_xf[w] >> 16; pro[n++] = g_xf[w] >> 8; pro[n++] = g_xf[w];
        }
        a = e;
    }
    for (unsigned r = 0; r < 256; r++)
        if (g_bpv[r] && !bp_is_trigger(r)) {
            unsigned v = r << 24 | (g_bp[r] & 0xFFFFFFu);
            pro[n++] = 0x61; pro[n++] = v >> 24; pro[n++] = v >> 16; pro[n++] = v >> 8; pro[n++] = v;
        }
    if (g_tmem_hi > g_tmem_lo)
        n += put_tmem_write(pro + n, g_tmem_lo, g_tmem + g_tmem_lo, g_tmem_hi - g_tmem_lo);
    reserve(n);
    memmove(s_buf + n, s_buf, s_len);
    memcpy(s_buf, pro, n);
    s_len += n;
    s_parsed += n;
    for (unsigned i = 0; i < s_ntags; i++) s_tags[i * TAG_WORDS] += (unsigned)n;   /* Inspect tags move with the bytes */
    for (unsigned i=0;i<s_ui_count;i++) s_ui_tags[i*UI_WORDS]+=(unsigned)n;
    for (unsigned i=0;i<s_own_count;i++) s_own[i*OWN_WORDS]+=(unsigned)n;
    for (unsigned i=0;i<s_temporal_count;i++) s_temporal_offsets[i]+=(unsigned)n;
    free(pro);
    printf("pso_recomp: PSO_GFX: resume prologue: %zu bytes of GPU state re-sent\n", n);
}

int hostgfx_inspect_on(void) { return s_inspect; }
int hostgfx_story_wanted(void) { return s_state == 1 && s_inited && s_story_wanted ? s_story_wanted() : 0; }
int hostgfx_hide_player(void) { return s_state == 1 && s_inited && s_hide_player ? s_hide_player() : 0; }
void hostgfx_dof_camera(float distance) { if (s_state == 1 && s_inited && s_dof_camera) s_dof_camera(distance); }
void hostgfx_dof_battle(float distance) { if (s_state == 1 && s_inited && s_dof_battle) s_dof_battle(distance); }
int hostgfx_slow_loading(void) { return s_state == 1 && s_inited && s_slow_loading ? s_slow_loading() : 0; }
int hostgfx_story_easy(void) { return s_state == 1 && s_inited && s_story_easy ? s_story_easy() : 0; }
int hostgfx_story_poll(void) { return s_state == 1 && s_inited && s_story_poll ? s_story_poll() : 0; }
/* the overlay's online notice (host.c online_request_hook): show it on the render thread; 0 = this DLL has none */
static int rt_notice_job(void* arg) { return s_notice(*(const int*)arg); }
int hostgfx_notice(int kind) {
    if (s_state != 1 || !s_inited || !s_notice || !s_notice_result) return 0;
    return rt_call(rt_notice_job, &kind);
}
int hostgfx_notice_result(void) { return s_state == 1 && s_inited && s_notice_result ? s_notice_result() : 0; }
/* overlay Quit Game saves first (host.c quit_save_poll): both only set or read the overlay's atomics */
int hostgfx_quit_poll(void) { return s_state == 1 && s_inited && s_quit_poll && s_quit_answer ? s_quit_poll() : 0; }
void hostgfx_quit_answer(int answer) { if (s_state == 1 && s_inited && s_quit_answer) s_quit_answer(answer); }
static int rt_story_status_job(void* arg) { const int* a = (const int*)arg; s_story_status(a[0], a[1], a[2], a[3]); return 1; }
void hostgfx_story_status(int allowed, int side, int chapterHero, int chapterArkz) {
    if (s_state == 1 && s_inited && s_story_status) {
        int a[4] = { allowed, side, chapterHero, chapterArkz };
        rt_call(rt_story_status_job, a);
    }
}
struct battle_status_arg { const int* v; int n; };
static int rt_battle_status_job(void* arg) { const struct battle_status_arg* a = (const struct battle_status_arg*)arg; s_battle_status(a->v, a->n); return 1; }
void hostgfx_battle_status(const int* values, int count) {
    if (s_state == 1 && s_inited && s_battle_status) { struct battle_status_arg a = { values, count }; rt_call(rt_battle_status_job, &a); }
}
static int rt_card_names_job(void* arg) { s_card_names((const char*)arg); return 1; }
int hostgfx_noclip(void) { return s_state == 1 && s_inited && s_noclip ? s_noclip() : 0; }
int hostgfx_fpv_take(void) { return s_state == 1 && s_inited && s_fpv_take ? s_fpv_take() : 0; }
int hostgfx_freecam_take(float* pose) { return s_state == 1 && s_inited && s_freecam_take ? s_freecam_take(pose) : 0; }
void hostgfx_card_names(const char* text) { if (s_state == 1 && s_inited && s_card_names) rt_call(rt_card_names_job, (void*)text); }
static int s_interp;                            /* frame interpolation on (defined with its code below) */
float hostgfx_wide_factor(void) {
    static int env = -1;
    static float env_f;
    if (env < 0) { const char* e = getenv("PSO_CULL_FACTOR"); env = e && *e; if (env) env_f = (float)atof(e); }
    if (env) return env_f;                  /* test override (headless culling checks) */
    if (s_tape_init && (s_tape_in || s_tape_ended)) return s_tape_wide;   /* replay: the recorded frame's factor */
    float f = s_state == 1 && s_inited && s_wide_factor ? s_wide_factor() : 1.f;
    /* the first frames after a save state loads run before the renderer has drawn a frame and reports its factor
     * (it reads 1 until then): culling used 4:3 and scenery popped in a few frames later (play_1029_153628.q1).
     * With widescreen on, assume a 16:9 window until the renderer has reported a widescreen factor once. */
    static int reported;
    if (f < 1.f) reported = 1;
    else if (!reported) {
        const char* ws = getenv("PSO_WIDESCREEN");
        if (ws && ws[0] == '1') f = 0.75f;
    }
    float w = f >= 0.f && f < 1.f ? f : 1.f;   /* 0 = nothing is culled by the screen edges */
    /* widescreen: the tests check a point / small radius, so scenery whose body reaches into the window sides was
     * still culled until its tested point crossed the edge, then popped in (final battle opening fly-in,
     * play_1029_145712.q2: needed <= 0.45 at factor 0.75; play_1029_153628.q1 right after loading: <= 0.3).
     * Keep a 60% margin past the window edges. */
    static float wideMargin = -1.f;   /* PSO_WIDE_CULL_MARGIN=<factor>, 1 = none (A/B) */
    if (wideMargin < 0.f) { const char* e = getenv("PSO_WIDE_CULL_MARGIN"); wideMargin = e && *e ? (float)atof(e) : 0.4f; }
    if (w < 1.f) w *= wideMargin;
    /* frame interpolation shows the camera up to one tick behind the game's: keep objects that are just off the
     * game's screen (a door turning out of view) drawn, 25% wider, or they vanish while still in the picture */
    static float margin = -1.f;   /* PSO_INTERP_CULL_MARGIN=<factor>, 1 = none (A/B) */
    if (margin < 0.f) { const char* e = getenv("PSO_INTERP_CULL_MARGIN"); margin = e && *e ? (float)atof(e) : 0.8f; }
    return s_interp ? w * margin : w;
}

/* the owner tags inside a frame of `whole` bytes (they are in FIFO order) */
static unsigned owner_frame_count(size_t whole) {
    unsigned n = 0;
    while (n < s_own_count && s_own[n * OWN_WORDS] < whole) n++;
    return n;
}
int hostgfx_owner_on = -1;   /* PSO_OWNER_TAGS=0: off; read once (host_gfx.h hostgfx_track_call) */
int hostgfx_owner_on_init(void) {
    const char* e = getenv("PSO_OWNER_TAGS");
    return hostgfx_owner_on = !(e && e[0] == '0');
}
static int owner_tags_on(void) {
    return hostgfx_owner_on >= 0 ? hostgfx_owner_on : hostgfx_owner_on_init();
}
/* Calls per caller stack frame: ported code calls through a shared synthetic return address, so a frame's saved LR
 * names no function. Instead every dispatched call records, for the caller's frame (r1 at entry), the function it
 * called and how many calls that frame has made. In a live call chain the function owning frame f(k) is the last one
 * called from frame f(k+1), and that call's number tells two calls of one widget function apart. */
#define CALL_SLOTS HOSTGFX_CALL_SLOTS
struct HostgfxCallSlot hostgfx_calls[HOSTGFX_CALL_SLOTS];   /* written inline by every dispatched call (host.c) */
#define s_calls hostgfx_calls
void hostgfx_call_entry(unsigned sp, unsigned fn, unsigned r3) { hostgfx_track_call(sp, fn, r3); }
/* first frame each rendered object was drawn (open addressing; a full probe run takes over the home slot) */
#define SEEN_SLOTS 4096
static struct { unsigned obj; unsigned long long first, last; } s_seen[SEEN_SLOTS];
static unsigned object_first_drawn(unsigned obj) {
    unsigned home = (obj * 2654435761u >> 20) & (SEEN_SLOTS - 1), at = home;
    for (int n = 0; n < 16; n++, at = (at + 1) & (SEEN_SLOTS - 1)) {
        if (s_seen[at].obj == obj) {
            if (s_seen[at].last + 1 < s_frames) s_seen[at].first = s_frames;   /* not drawn for a frame: new object */
            s_seen[at].last = s_frames;
            return (unsigned)s_seen[at].first + 1;
        }
        if (!s_seen[at].obj || s_seen[at].last + 2 < s_frames) break;
    }
    if (s_seen[at].obj != obj && s_seen[at].obj && s_seen[at].last + 2 >= s_frames) at = home;
    s_seen[at].obj = obj; s_seen[at].first = s_seen[at].last = s_frames;
    return (unsigned)s_frames + 1;
}
/* The previous tag's chain (words 2..37), reused while the same caller frame draws again (a glyph loop: one GXBegin
 * per glyph): frame f0 = r1 and its caller frame f1 unchanged, f1 has made no call since (its call count is the same,
 * so f0 is the same invocation and every frame above it with it) and the same frame is being built. */
static struct { unsigned r1, f1, seq; unsigned long long frame; int valid; unsigned words[OWN_WORDS - 2]; } s_own_last;
void hostgfx_owner_tag(const void* ram, unsigned ram_size, unsigned r1, unsigned lr, unsigned kind) {
    if (!owner_tags_on() || s_own_count >= MAX_TAGS) return;
    (void)lr;
    const unsigned char* m = (const unsigned char*)ram;
    unsigned* t = s_own + s_own_count++ * OWN_WORDS;
    t[0] = (unsigned)s_len;
    t[1] = kind;
    if (s_own_last.valid && s_own_last.r1 == r1 && s_own_last.frame == s_frames && r1 >= 0x80000000u &&
        r1 - 0x80000000u + 4 <= ram_size && be32(m + (r1 - 0x80000000u)) == s_own_last.f1) {
        const unsigned i = (s_own_last.f1 >> 3) & (CALL_SLOTS - 1);
        if (s_own_last.f1 && s_calls[i].sp == s_own_last.f1 && s_calls[i].seq == s_own_last.seq) {
            memcpy(t + 2, s_own_last.words, sizeof s_own_last.words);
            return;
        }
    }
    memset(t + 2, 0, (OWN_WORDS - 2) * sizeof(unsigned));
    /* frames f0 = r1 (the caller of GXBegin / the sprite call), f1.. its callers; depth k: the function owning f(k)
     * (t[2+k]) and that call's identity (t[8+k]: frame f(k+1) and its call number) */
    unsigned f[13] = {r1};
    for (int i = 1; i < 13; i++) {
        unsigned next = 0;
        if (f[i - 1] >= 0x80000000u && f[i - 1] - 0x80000000u + 4 <= ram_size) next = be32(m + (f[i - 1] - 0x80000000u));
        if (next <= f[i - 1] || next - 0x80000000u + 8 > ram_size) break;
        f[i] = next;
    }
    unsigned obj[12] = {0};
    for (int k = 0; k < 12 && f[k + 1]; k++) {
        const unsigned i = (f[k + 1] >> 3) & (CALL_SLOTS - 1);
        if (s_calls[i].sp != f[k + 1]) continue;
        t[2 + k] = s_calls[i].fn;
        t[14 + k] = (f[k + 1] * 2654435761u) ^ s_calls[i].seq;
        obj[k] = s_calls[i].obj;
    }
    for (int k = 0; k + 1 < 12; k++)
        if (t[2 + k] && t[3 + k] == 0x80134750u && obj[k]) t[26 + k] = object_first_drawn(obj[k]);
    s_own_last.r1 = r1; s_own_last.f1 = f[1]; s_own_last.frame = s_frames; s_own_last.valid = f[1] != 0;
    s_own_last.seq = f[1] ? s_calls[(f[1] >> 3) & (CALL_SLOTS - 1)].seq : 0;
    memcpy(s_own_last.words, t + 2, sizeof s_own_last.words);
}
void hostgfx_inspect_tag(const void* ram, unsigned ram_size, unsigned r1, unsigned lr, unsigned r3, unsigned entry) {
    const unsigned char* m = (const unsigned char*)ram;
    if (!s_inspect || s_ntags >= MAX_TAGS) return;
    unsigned* t = s_tags + s_ntags++ * TAG_WORDS;
    t[0] = (unsigned)s_len;
    t[1] = entry;
    t[2] = r3;
    t[3] = lr;
    unsigned sp = r1;
    for (int i = 1; i < 8; i++) {
        unsigned next = 0, ret = 0;
        if (sp >= 0x80000000u && sp - 0x80000000u + 4 <= ram_size) next = be32(m + (sp - 0x80000000u));
        if (next > sp && next - 0x80000000u + 8 <= ram_size) ret = be32(m + (next - 0x80000000u) + 4);
        t[3 + i] = ret;
        if (!ret) break;
        sp = next;
    }
}

/* Experimental AE UI identity: read-only host metadata. A sprite must have a
 * currently live layer frame in the guest back chain; stale last-drawn owners
 * are never accepted. Both generated and readable execution use these hooks. */
void hostgfx_ui_layer(const void* ram,unsigned bytes,unsigned sp,unsigned lr,unsigned layer,unsigned size) {
    if(!ui_interp_enabled())return;
    if(s_ui_owners_count==256){s_ui_overflow=1;return;}
    s_ui_owners[s_ui_owners_count++]=(struct UiOwner){sp,lr,layer,size};
}
void hostgfx_ui_node(const void* ram,unsigned bytes,unsigned anim,unsigned index) {
    if(!ui_interp_enabled()||anim<0x80000000u||(unsigned long long)(anim-0x80000000u)+8>bytes)return;
    const unsigned char* m=ram;
    for(unsigned i=0;i<s_ui_nodes_count;i++)if(s_ui_nodes[i].anim==anim){s_ui_nodes[i].table=be32(m+anim-0x80000000u+4);s_ui_nodes[i].index=index;return;}
    if(s_ui_nodes_count<512)s_ui_nodes[s_ui_nodes_count++]=(struct UiNode){anim,be32(m+anim-0x80000000u+4),index};
}
void hostgfx_ui_sprite(const void* ram,unsigned bytes,unsigned sp,unsigned sprite) {
    if(!ui_interp_enabled()||s_ui_count==MAX_TAGS)return;
    const unsigned char* m=ram;
    s_ui_pending=s_ui_count;
    unsigned* t=s_ui_tags+s_ui_count++*UI_WORDS;memset(t,0,UI_WORDS*sizeof(unsigned));t[0]=(unsigned)s_len;
    if(s_ui_overflow||sprite<0x80000000u||(unsigned long long)(sprite-0x80000000u)+0x28>bytes)return;
    if(be32(m+sprite-0x80000000u+0x24))return; // projected world effect, not UI
    for(unsigned i=s_ui_owners_count;i>0;i--){
        const struct UiOwner* o=&s_ui_owners[i-1];unsigned at=sp;int live=0;
        for(unsigned n=0;n<96;n++){
            if(at<0x80000000u||(unsigned long long)(at-0x80000000u)+8>bytes)break;
            unsigned next=be32(m+at-0x80000000u);
            if(at==o->sp-o->size&&next==o->sp&&o->sp>=0x80000000u&&
               (unsigned long long)(o->sp-0x80000000u)+8<=bytes&&be32(m+o->sp-0x80000000u+4)==o->lr){live=1;break;}
            if(next<=at)break;at=next;
        }
        if(!live)continue;
        if(o->layer<0x80000000u||(unsigned long long)(o->layer-0x80000000u)+0x88>bytes)return;
        unsigned def=be32(m+sprite-0x80000000u);
        if(def<0x80000000u||(unsigned long long)(def-0x80000000u)+16>bytes)return;
        const struct UiNode* node=NULL;
        for(unsigned k=0;k<s_ui_nodes_count;k++)if(s_ui_nodes[k].anim==sprite&&s_ui_nodes[k].table==be32(m+sprite-0x80000000u+4)){node=&s_ui_nodes[k];break;}
        if(!node)return;
        t[1]=o->layer;t[2]=be32(m+o->layer-0x80000000u+0x84);t[3]=node->table;t[4]=def;
        unsigned h=2166136261u;for(unsigned k=0;k<16;k++)h=(h^m[def-0x80000000u+k])*16777619u;t[5]=h;
        // Reused layers draw multiple widgets at different stable placement anchors.
        // Key the anchor, not animated node vertices: externally moved anchors snap.
        unsigned instance=((2166136261u^node->index)*16777619u^s_ui_epoch)*16777619u;
        instance=(instance^be32(m+o->layer-0x80000000u+0x18))*16777619u;
        instance=(instance^be32(m+o->layer-0x80000000u+0x1C))*16777619u;
        // The game can render the same UI again in a different viewport/copy
        // pass. State-derived pass identity is stable; no per-draw ordinal.
        for(unsigned k=0x101A;k<=0x101F;k++)instance=(instance^g_xf[k])*16777619u;
        for(unsigned k=0x20;k<=0x21;k++)instance=(instance^g_bp[k])*16777619u;
        instance=(instance^g_bp[0x49])*16777619u;instance=(instance^g_bp[0x4A])*16777619u;
        t[6]=instance;return;
    }
}

static int native_ui_enabled(void){
    static int on=-1;if(on<0){const char* e=getenv("PSO_INTERP_TEXT");on=!(e&&e[0]=='0');}
    return on&&ui_interp_enabled();
}
static int ui_valid(unsigned bytes,unsigned p,unsigned size){
    return p>=0x80000000u&&(unsigned long long)(p-0x80000000u)+size<=bytes;
}
/* A recorded entry is usable only while its own frame is in the live back chain
 * and its saved return address still agrees. No last-drawn/stale owner fallback. */
static int ui_live(const unsigned char* m,unsigned bytes,unsigned at,unsigned entry,unsigned lr){
    if(!ui_valid(bytes,entry,8)||be32(m+entry-0x80000000u+4)!=lr)return 0;
    for(unsigned n=0;n<96&&ui_valid(bytes,at,4);n++){
        unsigned next=be32(m+at-0x80000000u);
        if(next==entry&&at<entry)return 1;
        if(next<=at)break;at=next;
    }
    return 0;
}
static struct UiPartScope* ui_part(const unsigned char* m,unsigned bytes,unsigned sp){
    for(unsigned i=s_ui_part_count;i>0;i--)
        if(ui_live(m,bytes,sp,s_ui_parts[i-1].sp,s_ui_parts[i-1].lr))return &s_ui_parts[i-1];
    return NULL;
}
static struct UiFontScope* ui_font(const unsigned char* m,unsigned bytes,unsigned sp){
    for(unsigned i=s_ui_font_count;i>0;i--)
        if(ui_live(m,bytes,sp,s_ui_fonts[i-1].sp,s_ui_fonts[i-1].lr))return &s_ui_fonts[i-1];
    return NULL;
}
void hostgfx_ui_call(const void* ram,unsigned bytes,unsigned sp,unsigned lr,unsigned method,unsigned r3,unsigned r4){
    if(!native_ui_enabled())return;
    const unsigned char* m=ram;
    if(method==0x80150C7Cu||method==0x8015022Cu){ /* native window panel/frame */
        if(s_ui_part_count<2048&&ui_valid(bytes,r3,0x1C))
            s_ui_parts[s_ui_part_count++]=(struct UiPartScope){sp,lr,r3,r3,be32(m+r3-0x80000000u+0x18)^method,0,method};
        return;
    }
    if(method==0x8015ED7Cu||method==0x8015EDF4u){ /* window's virtual part dispatches */
        if(s_ui_window_count<256&&ui_valid(bytes,r3,0x1C)&&ui_valid(bytes,r4,8))
            s_ui_windows[s_ui_window_count++]=(struct UiWindowScope){sp,lr,r3,r4,method==0x8015ED7Cu?0x10:0xC,method};
        return;
    }
    if(method==0x8015961Cu||method==0x800A2C18u||method==0x80159440u||method==0x801653CCu){
        unsigned text=method==0x800A2C18u?r3:r4,h=2166136261u,length=0;
        if(method==0x801653CCu){if(!ui_valid(bytes,r3,0xA4))return;text=be32(m+r3-0x80000000u+0xA0);}
        if(s_ui_font_count==512||!ui_valid(bytes,text,1))return;
        if(method==0x801653CCu){ /* keyboard's length-prefixed, SJIS line records */
            while(length<4096&&ui_valid(bytes,text+length,1)&&m[text-0x80000000u+length]){
                if(!ui_valid(bytes,text+length,3))return;
                unsigned n=3+m[text-0x80000000u+length+1];
                if(length+n>=4096||!ui_valid(bytes,text+length,n))return;
                for(unsigned i=0;i<n;i++)h=(h^m[text-0x80000000u+length++])*16777619u;
            }
        }else while(length<4096&&ui_valid(bytes,text+length,1)&&m[text-0x80000000u+length])
            h=(h^m[text-0x80000000u+length++])*16777619u;
        if(length==4096||!ui_valid(bytes,text+length,1))return;
        unsigned caller=(lr^s_ui_epoch)*16777619u,at=ui_valid(bytes,sp,4)?be32(m+sp-0x80000000u):0;
        for(unsigned i=0;i<8&&ui_valid(bytes,at,8);i++){
            caller=(caller^be32(m+at-0x80000000u+4))*16777619u;
            unsigned next=be32(m+at-0x80000000u);if(next<=at)break;at=next;
        }
        struct UiPartScope* p=ui_part(m,bytes,sp);
        if(p){caller=(caller^p->window)*16777619u;caller=(caller^p->part)*16777619u;caller=(caller^p->table)*16777619u;}
        s_ui_fonts[s_ui_font_count++]=(struct UiFontScope){sp,lr,method,text,h,caller,0};
        return;
    }
    if(method==0x800A2700u||method==0x80052624u){ /* character conversion, including clipped-out glyphs */
        struct UiFontScope* f=ui_font(m,bytes,sp);
        if(f&&((f->method==0x80159440u)==(method==0x80052624u)))f->glyph++;
        return;
    }
    if(method<0x8014E000u||method>=0x80184000u||!ui_valid(bytes,r3,12)||s_ui_part_count==2048)return;
    unsigned table=be32(m+r3-0x80000000u+8);
    if(!ui_valid(bytes,table,0x14))return;
    for(unsigned i=s_ui_window_count;i>0;i--){
        const struct UiWindowScope* w=&s_ui_windows[i-1];
        if(!ui_live(m,bytes,sp,w->sp,w->lr))continue;
        if(be32(m+table-0x80000000u+w->slot)!=method)continue;
        unsigned count=be32(m+w->list-0x80000000u),items=be32(m+w->list-0x80000000u+4);
        if(count>1024||!ui_valid(bytes,items,count*4))return;
        for(unsigned j=0;j<count;j++)if(be32(m+items-0x80000000u+j*4)==r3){
            s_ui_parts[s_ui_part_count++]=(struct UiPartScope){sp,lr,w->window,r3,table,0,method};return;
        }
    }
}
void hostgfx_ui_return(unsigned sp,unsigned method){
    if(!native_ui_enabled())return;
    /* Readable calls share a synthetic LR. Explicit lifetime cleanup prevents a
     * later call reusing the same stack address from inheriting an old owner. */
    for(unsigned i=0;i<s_ui_font_count;)if(s_ui_fonts[i].sp==sp&&s_ui_fonts[i].method==method){
        memmove(s_ui_fonts+i,s_ui_fonts+i+1,(--s_ui_font_count-i)*sizeof(*s_ui_fonts));
    }else i++;
    for(unsigned i=0;i<s_ui_part_count;)if(s_ui_parts[i].sp==sp&&s_ui_parts[i].method==method){
        memmove(s_ui_parts+i,s_ui_parts+i+1,(--s_ui_part_count-i)*sizeof(*s_ui_parts));
    }else i++;
    for(unsigned i=0;i<s_ui_window_count;)if(s_ui_windows[i].sp==sp&&s_ui_windows[i].method==method){
        memmove(s_ui_windows+i,s_ui_windows+i+1,(--s_ui_window_count-i)*sizeof(*s_ui_windows));
    }else i++;
}
void hostgfx_ui_draw(const void* ram,unsigned bytes,unsigned sp){
    if(!native_ui_enabled()||s_ui_count==MAX_TAGS)return;
    const unsigned char* m=ram;
    struct UiFontScope* f=ui_font(m,bytes,sp);
    struct UiPartScope* p=f?NULL:ui_part(m,bytes,sp);
    if(!f&&!p)return;
    s_ui_pending=s_ui_count;
    unsigned* t=s_ui_tags+s_ui_count++*UI_WORDS;memset(t,0,UI_WORDS*sizeof(unsigned));t[0]=(unsigned)s_len;
    if(f&&f->glyph){t[1]=UI_TEXT;t[2]=f->method;t[3]=f->text;t[4]=f->hash;t[5]=f->caller;t[6]=f->glyph;}
    else if(p){t[1]=UI_PART;t[2]=p->window;t[3]=p->part;t[4]=p->table;t[5]=s_ui_epoch;t[6]=p->index++;}
}

/* ---- render thread ----
 * With a window, the game runs on its own thread (main.c) and the process's main thread - the one that owns the
 * window - draws. The game hands over a frame (its FIFO bytes and a copy of guest RAM, from which the renderer reads
 * vertex arrays, textures and display lists) and goes on with the next frame while this one is drawn: a frame costs
 * the longer of game and render time instead of their sum. At most one frame is in flight, so the game is never more
 * than one frame ahead of the picture. Calls that touch the window or the overlay also run on the main thread
 * (rt_call); the input queries only sample state and stay on the game thread. PSO_RENDER_THREAD=0: one thread. */
typedef int (*rt_fn)(void*);
/* s_rt: 1 = the game runs on its own thread (declared with hostgfx_poll_events) */
static ht_event s_rt_req, s_rt_done;            /* auto-reset: a job is waiting / the job is finished */
static int s_rt_events;
static volatile LONG s_rt_pending;              /* 1 = a job was handed over, 2 = the main thread ran it (rt_wait clears) */
static volatile LONG s_rt_game_done;
static rt_fn s_rt_job_fn;
static void* s_rt_job_arg;
static int s_rt_job_result;
/* s_rt_closed: the window was closed (seen by the main thread) */
static volatile double s_rt_render;             /* main thread: seconds spent drawing (frame profile) */
static volatile unsigned s_rt_presents;          /* main thread: presents drawn (frame interpolation) */
static double p_rtwait;                         /* game thread: seconds waited for the previous frame */
static unsigned char* s_rt_ram;                 /* the RAM copy the renderer reads (fixed: given to s_init) */
static unsigned s_rt_ram_size;
static void* s_rt_watch;                        /* the game's RAM, when it has write tracking (main.c) */
static unsigned s_rt_watch_size;
static void** s_rt_pages;
void hostgfx_rt_ram_watched(void* ram, unsigned size) { s_rt_watch = ram; s_rt_watch_size = size; }
/* bring the renderer's RAM copy up to date: the pages written since the last copy, else all of it */
static void rt_copy_ram(const void* ram, unsigned ram_size) {
    const unsigned n = asset_memory_copy_size(ram, ram_size < s_rt_ram_size ? ram_size : s_rt_ram_size);
    if (s_rt_watch == ram && s_rt_watch_size >= n) {
        const size_t max = ((size_t)ram_size + 4095) / 4096;
        if (!s_rt_pages) s_rt_pages = (void**)malloc(max * sizeof(void*));
        size_t gran = 0;
        const long count = s_rt_pages ? ht_ram_written((unsigned char*)ram, n, s_rt_pages, max, &gran) : -1;
        if (count >= 0) {
            for (long i = 0; i < count; i++) {
                const size_t off = (size_t)((const unsigned char*)s_rt_pages[i] - (const unsigned char*)ram);
                const size_t len = off + gran <= n ? gran : n - off;
                memcpy(s_rt_ram + off, (const unsigned char*)ram + off, len);
            }
            return;
        }
    }
    memcpy(s_rt_ram, ram, n);   /* no page list: all of it (the tracking was reset) */
}
static double prof_now(void);

int hostgfx_rt_wanted(void) {
    const char* e = getenv("PSO_RENDER_THREAD");
    if (e && e[0] == '0') return 0;
    const char* nd = getenv("PSO_NO_DRAW");
    if (nd && nd[0] == '1') return 0;
    if (!hostgfx_enabled()) return 0;
    if (!s_rt_events) {   /* before the game thread starts: its first rt_call must already see s_rt */
        s_rt_events = 1;
        s_rt = ht_event_init(&s_rt_req) && ht_event_init(&s_rt_done);
    }
    return s_rt;
}

static void rt_wait(void) {
    if (!s_rt || !HT_LOAD_ACQ(&s_rt_pending)) return;
    const double t0 = prof_now();
    ht_event_wait(&s_rt_done, -1);
    HT_STORE_REL(&s_rt_pending, 0);
    p_rtwait += prof_now() - t0;
}
/* run fn(arg) on the main thread; `wait` 0 returns at once (the next rt_call/rt_wait waits for it) */
static int rt_run(rt_fn fn, void* arg, int wait) {
    if (!s_rt) return fn(arg);
    rt_wait();
    s_rt_job_fn = fn;
    s_rt_job_arg = arg;
    HT_STORE_REL(&s_rt_pending, 1);   /* after the job: the main thread may see the flag without the event */
    ht_event_set(&s_rt_req);
    if (!wait) return 1;
    rt_wait();
    return s_rt_job_result;
}
static int rt_call(rt_fn fn, void* arg) { return rt_run(fn, arg, 1); }

void hostgfx_rt_game_done(void) {
    s_rt_game_done = 1;
    if (s_rt_events) ht_event_set(&s_rt_req);
}

/* frame interpolation state (defined with its code below) */
static int s_interp;
static volatile long s_iposted, s_iadopted;
static volatile int s_iposted_idx;
static ht_event s_rt_adopt;
static double s_imax_fps;
static double s_itick_ready[2], s_itick_input[2], s_itick_publish[2], s_itick_adopt[2];
static PsoInterpClock s_iclock;
static int s_ilow_latency = 1, s_irender_lead = 1;
static int interp_present(int front, double tick_at, double period, int* new_tick);
static volatile int s_interp_hold;

void hostgfx_rt_main_loop(void) {
    unsigned long long last_job = ht_ticks_ms();
    int front = -1, new_tick = 0, shown = 1;
    double tick_at = 0, period = 1.0 / 30.0, next_present = 0;
    LONG last_unlock = -1;
    ht_timer present_timer;ht_timer_init(&present_timer);
    printf("pso_recomp: PSO_GFX: render thread on (the game runs on its own thread; PSO_RENDER_THREAD=0 turns it off)\n");
    while (!s_rt_game_done) {
        const int interp = HT_LOAD_ACQ(&s_interp);   /* gfx_init (game thread) publishes it */
        const LONG unlock = InterlockedCompareExchange(&s_live_unlock, -1, -1);
        if (interp && unlock >= 0 && unlock != last_unlock) {
            static const double caps[] = {0,0,60,120,144};
            s_imax_fps = caps[unlock]; next_present = 0; last_unlock = unlock;
        }
        const int presenting = interp && front >= 0 && !shown;
        const int got = ht_event_wait(&s_rt_req, presenting ? 0 : 16);
        if (interp && s_iadopted != HT_LOAD_ACQ(&s_iposted)) {   /* a new tick: present it from now on */
            front = s_iposted_idx;
            const double now = prof_now();
            tick_at = pso_interp_adopt(&s_iclock, s_itick_ready[front], now, s_ilow_latency);
            period = s_iclock.period;
            s_itick_adopt[front] = now;
            new_tick = 1;
            shown = 0;
            ht_atomic_inc(&s_iadopted);
            ht_event_set(&s_rt_adopt);
            last_job = ht_ticks_ms();
        }
        if (HT_LOAD_ACQ(&s_rt_pending) == 1 && (got || presenting)) {
            s_rt_job_result = s_rt_job_fn(s_rt_job_arg);
            last_job = ht_ticks_ms();
            HT_STORE_REL(&s_rt_pending, 2);   /* ran: a present before the game thread wakes must not run it again */
            ht_event_set(&s_rt_done);
        } else if (!got && HT_LOAD_ACQ(&s_inited) && s_poll_events && !s_rt_closed &&
                   ht_ticks_ms() - last_job > 50) {
            /* loading: no frames come, the window still needs its messages */
            if (!s_poll_events()) s_rt_closed = 1;
        }
        if (s_interp_hold) { shown = 1; s_interp_hold = 0; }   /* a movie owns the picture until the next tick */
        if (interp && front >= 0 && !shown && !s_rt_closed) {
            const double now = prof_now();
            if (s_imax_fps > 0 && now < next_present) {
                const double left=next_present-now;
                ht_timer_wait(&present_timer,&s_rt_req,(unsigned)(left*1000000.0)+1u);
                continue;
            }
            if(s_imax_fps>0){
                const double step=1.0/s_imax_fps;
                // Preserve cadence across small wake-up delays; discard missed
                // slots after a slow render/loading pause instead of bursting.
                if(next_present<=0||now-next_present>step)next_present=now+step;
                else next_present+=step;
            }
            shown = interp_present(front, tick_at, period, &new_tick);
        }
    }
    ht_timer_destroy(&present_timer);
}

/* one frame's hand-over (game thread fills it once the previous frame is drawn) */
static unsigned char* s_rt_fifo;
static size_t s_rt_fifo_cap;
static unsigned s_rt_whole;
static int s_rt_blackout;
static unsigned s_rt_tags[MAX_TAGS * TAG_WORDS];
static unsigned s_rt_ntags;
static int s_rt_tags_on;
static char s_rt_title_text[256];
static volatile int s_rt_title_pending;
static int s_rt_frame_r = 1;                    /* the last drawn frame's result (0 = window closed) */

static int draw_frame(const unsigned char* buf, unsigned whole, int blackout,
                      const unsigned* tags, unsigned ntags, int tags_on) {
    int r;
    if (s_inspect_tags) s_inspect_tags(tags_on ? tags : NULL, tags_on ? ntags : 0);
    if (s_owner_tags) s_owner_tags(s_frame_own, s_frame_own ? s_frame_own_n : 0);
    if (s_masked_frame) r=s_masked_frame(buf,whole,blackout);
    else if (blackout && s_movie) {
        /* Older DLL: never present the skipped prompt first. The existing movie
         * path shows black; replay the tracked GPU state before the next frame. */
        static const unsigned char black[4]={0,0,0,255};
        r=s_movie(black,1,1);
        s_prologue_pending=1;
    } else r=s_frame(buf,whole);
    return r;
}
static int rt_frame_job(void* arg) {
    (void)arg;
    const double t0 = prof_now();
    s_frame_own = s_rt_own; s_frame_own_n = s_rt_own_n;
    s_rt_frame_r = draw_frame(s_rt_fifo, s_rt_whole, s_rt_blackout, s_rt_tags, s_rt_ntags, s_rt_tags_on);
    if (HT_LOAD_ACQ(&s_rt_title_pending) && s_title) { s_title(s_rt_title_text); s_rt_title_pending = 0; }
    s_rt_render += prof_now() - t0;
    if (!s_rt_frame_r) s_rt_closed = 1;
    return s_rt_frame_r;
}
/* ---- frame interpolation (PSO_FRAME_INTERP=1, render thread only) ----
 * The game still ticks 30 times a second. The main thread presents the newest tick again and again until the next
 * one comes, blending the previous tick to this one. The presentation clock starts when the tick is ready,
 * including hand-over age and a bounded estimate of render cost; alpha never advances beyond the newest pose.
 * One tick of interpolation delay remains. Two hand-over buffers: the game fills one while the other is presented. PSO_INTERP_MAX_FPS caps
 * the presents per second (0 = as fast as vsync / rendering allow). */
static int s_interp;                            /* 1 = interpolation presents */
static unsigned char* s_iram[2];
static unsigned char* s_ififo[2];
static size_t s_ififo_cap[2];
static unsigned s_iwhole[2];
static int s_iblack[2];
static int s_itemporal[2];
static unsigned s_itags[2][MAX_TAGS * TAG_WORDS];
static unsigned s_intags[2];
static unsigned s_iui_tags[2][MAX_TAGS*UI_WORDS],s_iui_count[2];
static unsigned s_iown[2][MAX_TAGS*OWN_WORDS],s_iown_n[2];
static int s_itags_on[2];
static int s_iback;                             /* game thread: the buffer it fills next */
static volatile long s_iposted, s_iadopted;     /* ticks handed over / taken by the main thread */
static volatile int s_iposted_idx;
static ht_event s_rt_adopt;                     /* the main thread took the posted tick */
static void** s_iprev_pages;                    /* pages written in the previous hand-over (the other buffer missed) */
static long s_iprev_count = -1;                 /* -1: unknown - copy everything */
static double s_imax_fps;
static double s_latency_pending_input, s_latency_frame_input;

/* PADRead samples the input for the NEXT FIFO tick. Do not attach that new
 * sample to the already-completed frame handed over by the same PADRead. */
void hostgfx_input_sampled(void) {
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("PSO_INTERP_LATENCY_LOG") != NULL;
    if (enabled) s_latency_pending_input = prof_now();
}

static void interp_copy_pages(unsigned char* dst, const unsigned char* ram, size_t n, void** pages, long count,
                              size_t gran) {
    for (long i = 0; i < count; i++) {
        const size_t off = (size_t)((const unsigned char*)pages[i] - ram);
        if (off >= n) continue;
        memcpy(dst + off, ram + off, off + gran <= n ? gran : n - off);
    }
}
/* bring buffer `b` up to date: it last got the hand-over before the previous one, so it needs the pages written
 * in both hand-overs (all of RAM when either list is unknown) */
static void interp_copy_ram(int b, const void* ram, unsigned ram_size) {
    const size_t n = asset_memory_copy_size(ram, ram_size < s_rt_ram_size ? ram_size : s_rt_ram_size);
    const size_t max = ((size_t)ram_size + 4095) / 4096;
    size_t gran = 4096;
    long count = -1;
    if (s_rt_watch == ram && s_rt_watch_size >= n) {
        if (!s_rt_pages) s_rt_pages = (void**)malloc(max * sizeof(void*));
        if (!s_iprev_pages) s_iprev_pages = (void**)malloc(max * sizeof(void*));
        if (s_rt_pages && s_iprev_pages) count = ht_ram_written((unsigned char*)ram, n, s_rt_pages, max, &gran);
    }
    if (count < 0 || s_iprev_count < 0) memcpy(s_iram[b], ram, n);
    else {
        interp_copy_pages(s_iram[b], (const unsigned char*)ram, n, s_rt_pages, count, gran);
        interp_copy_pages(s_iram[b], (const unsigned char*)ram, n, s_iprev_pages, s_iprev_count, gran);
    }
    if (count >= 0) memcpy(s_iprev_pages, s_rt_pages, (size_t)count * sizeof(void*));
    s_iprev_count = count;
}
/* game thread: hand this tick over (the main thread presents it until the next) */
static void interp_post(const void* ram, unsigned ram_size, size_t whole, int blackout, double input_at) {
    const double t0 = prof_now();
    while (HT_LOAD_ACQ(&s_iadopted) != s_iposted && !s_rt_closed && !s_rt_game_done) ht_event_wait(&s_rt_adopt, 5);
    p_rtwait += prof_now() - t0;
    const int b = s_iback;
    if (s_ififo_cap[b] < whole) {
        free(s_ififo[b]);
        s_ififo_cap[b] = whole + whole / 2 + 65536;
        s_ififo[b] = (unsigned char*)malloc(s_ififo_cap[b]);
    }
    memcpy(s_ififo[b], s_buf, whole);
    interp_copy_ram(b, ram, ram_size);
    s_iwhole[b] = (unsigned)whole;
    s_iblack[b] = blackout;
    s_itemporal[b] = temporal_frame(whole);
    s_itags_on[b] = s_inspect;
    s_intags[b] = s_inspect ? s_ntags : 0;
    if (s_intags[b]) memcpy(s_itags[b], s_tags, s_intags[b] * TAG_WORDS * sizeof(unsigned));
    s_iui_count[b]=s_ui_count;
    if(s_ui_count)memcpy(s_iui_tags[b],s_ui_tags,s_ui_count*UI_WORDS*sizeof(unsigned));
    s_iown_n[b]=owner_frame_count(whole);
    if(s_iown_n[b])memcpy(s_iown[b],s_own,s_iown_n[b]*OWN_WORDS*sizeof(unsigned));
    s_itick_ready[b] = t0;
    s_itick_input[b] = input_at;
    s_itick_publish[b] = prof_now();
    s_iposted_idx = b;
    ht_atomic_inc(&s_iposted);   /* publishes the buffer filled above */
    ht_event_set(&s_rt_req);
    s_iback ^= 1;
}
/* main thread: present the current tick once with the blend factor for this moment; 1 = the tick is fully shown */
static int interp_present(int front, double tick_at, double period, int* new_tick) {
    const double now = prof_now();
    const double lead = pso_interp_render_lead(&s_iclock, s_ilow_latency && s_irender_lead);
    double alpha = pso_interp_phase(now, tick_at, period, lead);
    /* Captured-frame feedback/zoom runs at the game's cadence. Rendering one
     * exact present also prevents replays from overwriting its persistent GPU
     * texture with several differently interpolated pictures during one tick. */
    const char* temporal_override=getenv("PSO_INTERP_TEMPORAL_NATIVE");
    const int native_effect=s_itemporal[front]&&!(temporal_override&&temporal_override[0]=='0');
    /* The producer tagged the complete FIFO before its first present. Waiting
     * until the renderer sees the blur quad is too late for that tick's world
     * draw and capture, and can mix an interpolated first capture with native
     * later presents. Keep the entire feedback tick at the game's cadence. */
    if(native_effect)alpha=1.0;
    /* a movie under the game's frame (credits): the picture goes in with the tick's first present, and drawing it again
     * would reset the GPU state the tick's FIFO relies on. One exact present per tick, so no present lacks the movie. */
    {extern int host_movie_coop_active(void);if(host_movie_coop_active())alpha=1.0;}
    if (s_itags_on[front]) alpha = 1.0;          /* debug Inspect: exact frames only */
    if (InterlockedCompareExchange(&s_live_unlock, -1, -1) == 0) alpha = 1.0;
    if (alpha > 1.0) alpha = 1.0;
    if(s_itemporal[front]&&getenv("PSO_INTERP_TEMPORAL_TRACE")){
        printf("  [interp-screen] tick=%llu new=%d native=%d alpha=%.6f\n",s_frames,*new_tick,native_effect,alpha);fflush(stdout);
    }
    if (*new_tick && s_inspect_tags)
        s_inspect_tags(s_itags_on[front] ? s_itags[front] : NULL, s_itags_on[front] ? s_intags[front] : 0);
    const double t0 = prof_now();
    if(*new_tick&&s_ui_interp_tags)s_ui_interp_tags(s_iui_tags[front],s_iui_count[front]);
    if(*new_tick&&s_owner_tags)s_owner_tags(s_iown[front],s_iown_n[front]);
    if (s_latency_frame && getenv("PSO_INTERP_LATENCY_LOG")) {
        const double sample[10] = {s_itick_input[front], s_itick_ready[front], s_itick_publish[front],
            s_itick_adopt[front], now, period, alpha, lead, (double)*new_tick, prof_now()};
        s_latency_frame(sample);
    }
    const int r = s_interp_frame(s_ififo[front], s_iwhole[front], s_iblack[front], (float)alpha, *new_tick, s_iram[front]);
    *new_tick = 0;
    if (HT_LOAD_ACQ(&s_rt_title_pending) && s_title) { s_title(s_rt_title_text); s_rt_title_pending = 0; }
    const double render_seconds = prof_now() - t0;
    pso_interp_render_sample(&s_iclock, render_seconds);
    s_rt_render += render_seconds;
    s_rt_presents++;
    if (!r) { s_rt_frame_r = 0; s_rt_closed = 1; }
    return alpha >= 1.0;
}

typedef struct { const void* ram; unsigned size; } RtInit;
static int rt_init_job(void* arg) { const RtInit* a = (const RtInit*)arg; return s_init(a->ram, a->size, "Caelum"); }
/* s_init with the renderer's RAM: the copy on the render thread, else the game's own */
static int gfx_init(const void* ram, unsigned ram_size) {
    if (!s_rt) return s_init(ram, ram_size, "Caelum");
    if (!s_rt_ram) {
        s_rt_ram = (unsigned char*)calloc(1, ram_size);   /* unwritten pages are zero, as in the game's RAM */
        if (!s_rt_ram) { s_rt = 0; return s_init(ram, ram_size, "Caelum"); }
        s_rt_ram_size = ram_size;
        rt_copy_ram(ram, ram_size);   /* no page list yet: all of it (and the tracking starts) */
    }
    if (s_interp_frame) {
        const char* e = getenv("PSO_FRAME_INTERP");
        int on = e && e[0] == '1';
        for (int b = 0; b < 2 && on; b++) {
            s_iram[b] = (unsigned char*)calloc(1, ram_size);
            if (!s_iram[b]) on = 0;
            else memcpy(s_iram[b], s_rt_ram, asset_memory_copy_size(s_rt_ram, ram_size));
        }
        on = on && ht_event_init(&s_rt_adopt);
        const char* m = getenv("PSO_INTERP_MAX_FPS");
        s_imax_fps = m ? atof(m) : 0.0;
        const char* low = getenv("PSO_INTERP_LATENCY");
        const char* lead = getenv("PSO_INTERP_RENDER_LEAD");
        s_ilow_latency = !(low && low[0] == '0');
        s_irender_lead = !(lead && lead[0] == '0');
        HT_STORE_REL(&s_interp, on);   /* the main loop reads the settings above once it sees the flag */
        if (s_interp) printf("pso_recomp: PSO_FRAME_INTERP: presents between game ticks are interpolated\n");
    }
    RtInit a = { s_interp ? s_iram[0] : s_rt_ram, ram_size };
    return rt_call(rt_init_job, &a);
}

/* Once per game frame. Live play measures the real frame interval; after the debug menu's Record switched
 * to the deterministic clock, each frame waits for that same interval, so the session keeps the speed it had
 * (online, the server's timing then matches - an unpaced recording desynced trades). Sleeping changes no
 * value the game sees, so recordings still replay exactly. Fast-forward and replays stay unpaced. */
static void det_frame_pace(void) {
    static double last = -1, period, due = -1;
    const double now = prof_now();
    if (!s_clip_clock) {
        if (last >= 0) {
            const double d = now - last;
            if (d > 0.001 && d < 0.25) period = period > 0 ? period * 0.95 + d * 0.05 : d;
        }
        last = now;
        return;
    }
    if (s_clock != 1 || fast() || hostgfx_tape_replaying()) { due = -1; return; }
    const double step = period > 0 ? period : 1.0 / 30.0;
    if (due < 0 || now - due > 0.25) due = now;   /* start, or far behind: no catch-up burst */
    due += step;
    const double w0 = now;
    for (;;) {
        const double left = due - prof_now();
        if (left <= 0) break;
        if (left > 0.002) Sleep((DWORD)((left - 0.0015) * 1000.0));
    }
    p_wait += prof_now() - w0;
}

/* The game asked to keep the last picture for this tick (host.c scripted_path_call: the in-between pose of a camera
 * cut inside a scripted path). Its commands are consumed but not drawn; the GPU state they set is sent again before
 * the next frame (the prologue), as after a movie frame. The game's own state is untouched. */
static int s_hold_tick;
void hostgfx_hold_tick(void) { s_hold_tick = 1; }
int hostgfx_frame(const void* ram, unsigned ram_size) {
    det_frame_pace();
    live_network_apply();
    const double frame_input_at = s_latency_frame_input;
    s_latency_frame_input = s_latency_pending_input;
    static int mask_trace=-1, last_mask=-1;
    if (mask_trace<0) {
        mask_trace=getenv("PSO_PROMPT_MASK_LOG")!=NULL;
    }
    int blackout=s_display_mask_valid ? s_display_mask :
        pso_prompt_frame_black(ram,ram_size,prompt_auto_enabled());
    s_mask_frames+=blackout!=0;
    if(mask_trace && blackout!=last_mask) {
        printf("  [prompt-mask] black=%d scene=%u mode=%u transition=%u copy_valid=%d copy_scene=%u copy_mode=%u\n",blackout,
               pso_prompt_word(ram,ram_size,0x80496520u),pso_prompt_word(ram,ram_size,0x8057A740u),
               pso_prompt_word(ram,ram_size,0x8057CF30u),s_display_mask_valid,s_display_scene,s_display_mode);
        fflush(stdout);last_mask=blackout;
    }
    if (s_gl_state < 0) gl_init();
    gl_frame();
    size_t whole = s_desync ? s_len : s_parsed;
    if (s_state != 1) {                         /* tracking only: drop the parsed bytes */
        temporal_shift(whole);
        memmove(s_buf, s_buf + whole, s_len - whole);
        s_len -= whole;
        s_parsed -= s_desync ? s_parsed : whole;
        return 1;
    }
    if (!s_inited) {
        HT_STORE_REL(&s_inited, gfx_init(ram, ram_size));
        if (!s_inited) { s_state = 0; return 1; }
    }
    if (s_prologue_pending) {
        s_prologue_pending = 0;
        insert_prologue();
        whole = s_desync ? s_len : s_parsed;
    }
    /* hand over the complete commands; a command still being written stays for the next frame */
    s_prof_bytes += whole;
    double r0 = prof_now();
    int r;
    if (s_hold_tick) { s_hold_tick = 0; s_prologue_pending = 1; r = !(s_rt && !s_rt_frame_r); }   /* the last picture stays */
    else if (s_rt && !s_rt_frame_r) r = 0;          /* the window was closed while the last frame was drawn */
    else if (s_rt && s_interp) {
        interp_post(ram, ram_size, whole, blackout, frame_input_at);
        r = 1;
    } else if (s_rt) {
        /* hand the frame over: wait until the previous one is drawn, then copy what this one needs */
        rt_wait();
        if (s_rt_closed) r = 0;
        else {
            if (s_rt_fifo_cap < whole) {
                free(s_rt_fifo);
                s_rt_fifo_cap = whole + whole / 2 + 65536;
                s_rt_fifo = (unsigned char*)malloc(s_rt_fifo_cap);
            }
            memcpy(s_rt_fifo, s_buf, whole);
            rt_copy_ram(ram, ram_size);
            s_rt_whole = (unsigned)whole;
            s_rt_blackout = blackout;
            s_rt_tags_on = s_inspect;
            s_rt_ntags = s_inspect ? s_ntags : 0;
            if (s_rt_ntags) memcpy(s_rt_tags, s_tags, s_rt_ntags * TAG_WORDS * sizeof(unsigned));
            s_rt_own_n = owner_frame_count(whole);
            if (s_rt_own_n) memcpy(s_rt_own, s_own, s_rt_own_n * OWN_WORDS * sizeof(unsigned));
            rt_run(rt_frame_job, NULL, 0);
            r = 1;
        }
    } else {
        s_frame_own = s_own; s_frame_own_n = owner_frame_count(whole);
        r = draw_frame(s_buf, (unsigned)whole, blackout, s_tags, s_ntags, s_inspect);
    }
    p_render += prof_now() - r0;
    p_frames++;
    s_fast = s_turbo ? s_turbo() : 0;
    if (s_hotkeys && (s_hotkeys() & 1u)) s_quicksave = 1;
    {   /* Options > "Mute audio when in background" (PSO_AUDIO_MUTE_BG=1 from the launcher's ini) */
        static int mute_bg = -1;
        if (mute_bg < 0) { const char* e = getenv("PSO_AUDIO_MUTE_BG"); mute_bg = e && e[0] && e[0] != '0'; }
        const LONG live = InterlockedCompareExchange(&s_live_mute_bg, -1, -1);
        host_audio_set_muted((live >= 0 ? live : mute_bg) && s_focus && !s_focus());
    }
    if (s_title) {                          /* fps / speed in the title, once a second */
        static DWORD last;
        static unsigned long long last_copies;
        DWORD now = GetTickCount();
        if (!last) { last = now; last_copies = s_xfb_copies; }
        else if (now - last >= 1000) {
            char t[256];
            double fps = (double)(s_xfb_copies - last_copies) * 1000.0 / (double)(now - last);
            /* frame interpolation: the window shows presents, the game still ticks at `fps` */
            const double ticks = fps, presents = (double)s_rt_presents * 1000.0 / (double)(now - last);
            /* per pad frame, ms: game code (the rest), renderer call, retrace wait */
            double n = p_frames ? (double)p_frames : 1.0, tot = (double)(now - last) / n;
            double rn = p_render * 1000.0 / n, wt = p_wait * 1000.0 / n, cpu = tot - rn - wt;
            /* render thread: "render" is the main thread's drawing (in parallel), "hand-over" the game thread's
             * share (RAM / FIFO copy and waiting for the previous frame) */
            const double hand = rn, rwait = p_rtwait * 1000.0 / n;
            if (s_rt) rn = s_rt_render * 1000.0 / n;
            if (s_rt && s_interp)
                snprintf(t, sizeof t, "Caelum - %.0f fps (game %.0f ticks/s)%s%s%s - per tick: game %.1f ms, wait %.1f ms - render %.1f ms per frame",
                         presents, ticks, s_clock == 1 ? "" : " (unpaced)", s_fast ? " - FAST FORWARD" : "",
                         s_saved_at && now - s_saved_at < 3000 ? " - SAVED" : "", cpu, wt,
                         s_rt_presents ? s_rt_render * 1000.0 / s_rt_presents : 0.0);
            else if (s_rt)
                snprintf(t, sizeof t, "Caelum - %.0f fps%s%s%s - per frame: game %.1f ms, render %.1f ms (parallel), hand-over %.1f ms, wait %.1f ms",
                         fps, s_clock == 1 ? "" : " (unpaced)", s_fast ? " - FAST FORWARD" : "",
                         s_saved_at && now - s_saved_at < 3000 ? " - SAVED" : "", cpu, rn, hand, wt);
            else
            snprintf(t, sizeof t, "Caelum - %.0f fps%s%s%s - per frame: game %.1f ms, render %.1f ms, wait %.1f ms",
                     fps, s_clock == 1 ? "" : " (unpaced)", s_fast ? " - FAST FORWARD" : "",
                     s_saved_at && now - s_saved_at < 3000 ? " - SAVED" : "", cpu, rn, wt);
            {   /* the stats are the Options > "Frame counter" setting (PSO_SHOW_STATS; unset = on for development runs) */
                static int show = -1;
                if (show < 0) { const char* e = getenv("PSO_SHOW_STATS"); show = (e && e[0]) ? atoi(e) != 0 : 1; }
                const LONG live = InterlockedCompareExchange(&s_live_stats, -1, -1);
                if (!(live >= 0 ? live : show))
                    snprintf(t, sizeof t, "Caelum%s",
                             s_saved_at && now - s_saved_at < 3000 ? " - SAVED" : "");
            }
            if (s_rt) { snprintf(s_rt_title_text, sizeof s_rt_title_text, "%s", t); HT_STORE_REL(&s_rt_title_pending, 1); }
            else s_title(t);
            if (getenv("PSO_GFX_PROF")) {
                printf("  [prof] %.0f fps, %u pad frames/s: game %.1f ms, render %.1f ms, wait %.1f ms (fifo %u KB/frame)\n",
                       fps, p_frames, cpu, rn, wt, (unsigned)(s_prof_bytes / (p_frames ? p_frames : 1) / 1024));
                if (s_rt) printf("  [prof] render thread: hand-over %.1f ms (waiting for the previous frame %.1f ms)\n", hand, rwait);
                if (s_interp) printf("  [prof] frame interpolation: %.2f presents/s\n", presents);
            }
            p_render = p_wait = 0; p_frames = 0; s_prof_bytes = 0;
            s_rt_render = 0; p_rtwait = 0; s_rt_presents = 0;
            last = now;
            last_copies = s_xfb_copies;
        }
    }
    memmove(s_buf, s_buf + whole, s_len - whole);
    s_len -= whole;
    s_parsed -= s_desync ? s_parsed : whole;
    {   /* Inspect tags of bytes still waiting stay for the next frame */
        unsigned k = 0;
        for (unsigned i = 0; i < s_ntags; i++)
            if (s_tags[i * TAG_WORDS] >= whole) {
                memmove(s_tags + k * TAG_WORDS, s_tags + i * TAG_WORDS, TAG_WORDS * sizeof(unsigned));
                s_tags[k * TAG_WORDS] -= (unsigned)whole;
                k++;
            }
        s_ntags = k;
        s_inspect = s_inspect_active ? s_inspect_active() : 0;
        if (!s_inspect) s_ntags = 0;
    }
    { unsigned k=0;
      for(unsigned i=0;i<s_ui_count;i++)if(s_ui_tags[i*UI_WORDS]>=whole){
        memmove(s_ui_tags+k*UI_WORDS,s_ui_tags+i*UI_WORDS,UI_WORDS*sizeof(unsigned));s_ui_tags[k*UI_WORDS]-=(unsigned)whole;k++;
      }
      s_ui_count=k;s_ui_owners_count=0;s_ui_nodes_count=0;s_ui_overflow=0;s_ui_pending=~0u;
      s_ui_window_count=s_ui_part_count=s_ui_font_count=0;
    }
    { unsigned k=0;   /* owner tags of bytes still waiting stay for the next frame */
      for(unsigned i=0;i<s_own_count;i++)if(s_own[i*OWN_WORDS]>=whole){
        memmove(s_own+k*OWN_WORDS,s_own+i*OWN_WORDS,OWN_WORDS*sizeof(unsigned));s_own[k*OWN_WORDS]-=(unsigned)whole;k++;
      }
      s_own_count=k;
    }
    s_frames++;
    temporal_shift(whole);
    return r;
}

/* movies (host_movie.c): one RGBA picture as a full-screen quad. It is drawn through Aurora's GX
 * API, which changes GPU state behind the game's back - hostgfx_movie_end re-sends the shadowed
 * state before the game's next frame (the save-state prologue). */
/* no movies while recording: headless replays skip them too (and their pace is real time) */
int hostgfx_movie_supported(void) { return hostgfx_enabled() && s_movie != NULL && !hostgfx_det_clock(); }

typedef struct { const void* rgba; unsigned w, h; } RtMovie;
static volatile int s_interp_hold;              /* a movie frame was shown: no more presents of the old tick */
static int rt_movie_job(void* arg) { const RtMovie* a = (const RtMovie*)arg; s_interp_hold = 1; return s_movie(a->rgba, a->w, a->h); }
static int rt_movie_bg_job(void* arg) { const RtMovie* a = (const RtMovie*)arg; return s_movie_bg(a->rgba, a->w, a->h); }
int hostgfx_movie_frame(const void* ram, unsigned ram_size, const void* rgba, unsigned w, unsigned h) {
    if (!hostgfx_movie_supported()) return 1;
    if (!s_inited) {
        HT_STORE_REL(&s_inited, gfx_init(ram, ram_size));
        if (!s_inited) { s_state = 0; return 1; }
    }
    RtMovie a = { rgba, w, h };
    return rt_call(rt_movie_job, &a);
}

/* a movie picture drawn UNDER the game's next frame (the game's overlay - credits text - on top): the shadowed GPU
 * state is re-sent first, as after a standalone movie frame */
int hostgfx_movie_bg(const void* rgba, unsigned w, unsigned h) {
    if (!s_movie_bg || !s_inited || s_state != 1) return 0;
    RtMovie a = { rgba, w, h };
    if (!rt_call(rt_movie_bg_job, &a)) return 0;
    s_prologue_pending = 1;
    return 1;
}

void hostgfx_movie_end(void) {
    if (s_state == 1 && s_inited) s_prologue_pending = 1;
}

static int rt_shutdown_job(void* arg) { (void)arg; s_shutdown(); return 1; }
void hostgfx_shutdown(void) {
    /* The launcher can own an open Aurora window before game-side init. The
     * DLL's shutdown handles an unopened window as a no-op. */
    if (s_state == 1 && s_shutdown) rt_call(rt_shutdown_job, NULL);
    HT_STORE_REL(&s_inited, 0);
    if (getenv("PSO_PROMPT_MASK_LOG"))
        printf("  [prompt-mask] black frames=%llu\n",s_mask_frames);
    printf("pso_recomp: PSO_GFX: %llu frames, %llu palette loads captured%s\n", s_frames, s_tlut_loads,
           s_desync ? " (parser lost sync)" : "");
}

/* save states: "GFX1", the shadow, the TMEM palette range */
int hostgfx_state_write(FILE* f) {
    unsigned lo = g_tmem_lo, hi = g_tmem_hi;
    if (hi < lo) lo = hi = 0;
    return fwrite("GFX1", 1, 4, f) == 4 &&
           fwrite(g_bp, sizeof g_bp, 1, f) == 1 && fwrite(g_bpv, sizeof g_bpv, 1, f) == 1 &&
           fwrite(g_cp, sizeof g_cp, 1, f) == 1 && fwrite(g_cpv, sizeof g_cpv, 1, f) == 1 &&
           fwrite(g_xf, sizeof g_xf, 1, f) == 1 && fwrite(g_xfv, sizeof g_xfv, 1, f) == 1 &&
           fwrite(&lo, 4, 1, f) == 1 && fwrite(&hi, 4, 1, f) == 1 &&
           (hi == lo || fwrite(g_tmem + lo, hi - lo, 1, f) == 1);
}

/* optional: a state written before the GFX1 block existed simply ends here */
int hostgfx_restore_empty_palette(unsigned offset, const void* data, unsigned bytes) {
    if (!bytes || offset < 0x40000u || offset > TMEM_SIZE || bytes > TMEM_SIZE-offset ||
        offset < g_tmem_lo || offset+bytes > g_tmem_hi) return 0;
    for (unsigned i=0; i<bytes; ++i) if (g_tmem[offset+i]) return 0;
    memcpy(g_tmem+offset,data,bytes);
    s_prologue_pending=1;
    return 1;
}

void hostgfx_state_read(FILE* f) {
    s_temporal_count=0;
    s_ui_epoch++;s_ui_count=s_ui_owners_count=s_ui_nodes_count=0;s_ui_pending=~0u;s_ui_overflow=0;
    s_ui_window_count=s_ui_part_count=s_ui_font_count=0;
    /* The renderer's old displayed image does not belong to the restored run. */
    s_display_mask_valid=0;
    char tag[4];
    unsigned lo = 0, hi = 0;
    if (fread(tag, 1, 4, f) != 4 || memcmp(tag, "GFX1", 4) != 0) {
        printf("pso_recomp: resume: no GPU state in this save state (older format) - rendering starts blank\n");
        return;
    }
    if (fread(g_bp, sizeof g_bp, 1, f) != 1 || fread(g_bpv, sizeof g_bpv, 1, f) != 1 ||
        fread(g_cp, sizeof g_cp, 1, f) != 1 || fread(g_cpv, sizeof g_cpv, 1, f) != 1 ||
        fread(g_xf, sizeof g_xf, 1, f) != 1 || fread(g_xfv, sizeof g_xfv, 1, f) != 1 ||
        fread(&lo, 4, 1, f) != 1 || fread(&hi, 4, 1, f) != 1 || hi > TMEM_SIZE || lo > hi ||
        (hi > lo && fread(g_tmem + lo, hi - lo, 1, f) != 1)) {
        printf("pso_recomp: resume: GPU state block unreadable - rendering starts blank\n");
        memset(g_bpv, 0, sizeof g_bpv); memset(g_cpv, 0, sizeof g_cpv); memset(g_xfv, 0, sizeof g_xfv);
        return;
    }
    g_tmem_lo = hi > lo ? lo : TMEM_SIZE;
    g_tmem_hi = hi > lo ? hi : 0;
    s_prologue_pending = 1;
    printf("pso_recomp: resume: GPU state restored (TMEM palettes %u bytes)\n", hi - lo);
}

#include "clip_io.h"
#include "clip_boundary.h"
int hostgfx_clip_boundary(void) {
    return pso_clip_fifo_boundary(s_buf,s_len,s_parsed,g_bpmask);
}
void hostgfx_clip_name(char* out,unsigned cap) {
    if(cap) out[0]=0;
    if(s_record_name) s_record_name(out,cap);
}
int hostgfx_clip_poll(void) { return s_record_poll ? s_record_poll() : 0; }
/* Caelum voice chat: available when the window DLL has it (voice_host.h) */
int hostgfx_voice_available(void) { return s_state == 1 && s_voice_server && s_voice_take && s_voice_online; }
void hostgfx_voice_server(unsigned flag, const void* data, unsigned size) { if (hostgfx_voice_available()) s_voice_server(flag, data, size); }
unsigned hostgfx_voice_take(unsigned* flag, void* out, unsigned cap) { return hostgfx_voice_available() ? s_voice_take(flag, out, cap) : 0; }
void hostgfx_voice_online(int online) { if (hostgfx_voice_available()) s_voice_online(online); }
void hostgfx_voice_positions(const float* listener6, const unsigned* ids, const float* xyz, const char* names24, unsigned count, int valid) {
    if (hostgfx_voice_available() && s_voice_positions) s_voice_positions(listener6, ids, xyz, names24, count, valid);
}
/* the game's sound as it goes to the speakers (host_audio.c, audio thread), for voice chat echo cancellation */
void hostgfx_voice_played(const short* stereo, unsigned frames) {
    if (hostgfx_voice_available() && s_voice_played) s_voice_played(stereo, frames);
}
/* the game's sound output through the window DLL (SDL3; host_audio.c on Linux). open: 1 = device open */
int hostgfx_audio_open(unsigned rate) {
    return hostgfx_enabled() && s_audio_open && s_audio_queued && s_audio_push && s_audio_open(rate);
}
int hostgfx_audio_queued(void) { return s_audio_queued ? s_audio_queued() : 0; }
int hostgfx_audio_push(const short* stereo, unsigned frames) { return s_audio_push && s_audio_push(stereo, frames); }
void hostgfx_audio_close(void) { if (s_audio_close) s_audio_close(); }
/* the talking icon next to a lobby name tag (port/render/text.c): 0..255, 0 without voice chat */
int hostgfx_voice_talk_alpha(unsigned slot) {
    return hostgfx_voice_available() && s_voice_talk_alpha ? s_voice_talk_alpha(slot) : 0;
}
typedef struct { int state; const char* text; } RtStatus;
static int rt_record_status_job(void* arg) { const RtStatus* a = (const RtStatus*)arg; s_record_status(a->state, a->text); return 1; }
void hostgfx_clip_status(int state,const char* text) {
    printf("pso_recomp: [recording] %s\n",text);fflush(stdout);
    if(s_record_status) { RtStatus a = { state, text }; rt_call(rt_record_status_job, &a); }
}
int hostgfx_clip_begin(const char* path) {
    tape_init();
    if(s_tape_out) return 0;
    s_tape_out=fopen(path,"wbx");
    if(!s_tape_out) return 0;
    if(fwrite("PREC\0\0\0\2",1,8,s_tape_out)!=8) { fclose(s_tape_out);s_tape_out=NULL;return 0; }
    s_clip_output=1;
    return 1;
}
int hostgfx_clip_end(void) {
    if(!s_tape_out) return 1;
    s_clip_output=0;
    int ok=!ferror(s_tape_out); if(fclose(s_tape_out)) ok=0; s_tape_out=NULL;
    return ok;
}
/* Pending FIFO bytes and parser/hash accumulators are needed even between presented frames.
 * GPU register/TMEM state is in start.state; actual DLL state is rehydrated by its prologue.
 * Do not hash the synthetic prologue as gameplay. */
int hostgfx_clip_state(FILE* f,int reading) {
    if(s_gl_state<0) gl_init();
    if(!clip_section(f,reading,"GCL1",sizeof(g_xf))) return 0;
    CLIP_IO(s_len); CLIP_IO(s_parsed); CLIP_IO(s_wait_bytes); CLIP_IO(s_desync);
    if(s_len>64*1024*1024 || s_parsed>s_len) return 0;
    if(reading) { size_t n=s_len; s_len=0;reserve(n);s_len=n; }
    if(!clip_bytes(f,reading,s_buf,s_len)) return 0;
    CLIP_IO(g_bpmask); CLIP_IO(s_xfb_copies); CLIP_IO(s_frames);
    CLIP_IO(s_display_mask); CLIP_IO(s_display_mask_valid); CLIP_IO(s_display_scene); CLIP_IO(s_display_mode);
    CLIP_IO(s_gl_frame); CLIP_IO(s_gl_h); CLIP_IO(s_gl_bytes); CLIP_IO(s_gl_cmds);
    CLIP_IO(s_gl_draws); CLIP_IO(s_gl_dl); CLIP_IO(s_gl_tex); CLIP_IO(s_gl_texbytes);
    CLIP_IO(s_gl_arrbytes); CLIP_IO(s_gl_seen); CLIP_IO(s_tape_wide);
    if(reading) { s_vi_started=s_tb_started=0; hostgfx_clip_clock(); }
    return 1;
}

/* Versioned checkpoint-only observations. Legacy boot tapes have no such tags.
 * When trimming a legacy replay, write the live value without asking its tape. */
void hostgfx_tape_extra(char tag,void* data,int size) {
    static int replay=-1;
    if(replay<0) { const char* e=getenv("PSO_CLIP_REPLAY");replay=e && e[0]; }
    if(replay) {
        if(hostgfx_tape(tag,data,size)!=size) {
            /* PSO_CLIP_LOOSE=1 (a test aid): a run that leaves its recording on purpose (a mod changes the story
             * path) keeps the live value instead of stopping */
            static int loose=-1;
            if(loose<0) { const char* e=getenv("PSO_CLIP_LOOSE");loose=e && e[0]=='1'; }
            if(loose) { static int told;if(!told++)printf("pso_recomp: PSO_CLIP_LOOSE: the run left its recording; live observations from here\n");return; }
            fprintf(stderr,"recording: missing extra observation\n");exit(4);
        }
    } else if(s_clip_output && s_tape_out) {
        unsigned char h[3]={(unsigned char)tag,(unsigned char)(size>>8),(unsigned char)size};
        if(fwrite(h,1,3,s_tape_out)!=3 || fwrite(data,1,size,s_tape_out)!=(size_t)size) {
            fprintf(stderr,"recording: extra observation write failed\n");exit(4);
        }
    }
}
