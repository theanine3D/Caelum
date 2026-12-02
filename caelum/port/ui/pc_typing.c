/* pc_typing.c - the PC keyboard as the GameCube ASCII keyboard ("typing mode").
 *
 * The game already supports that keyboard: its driver (PSO3_Kbd_*, state block 0x8049AA10) turns raw scan codes into
 * key-down bits and queued characters, and the chat / name windows (TKeyBoardControl: TWindowKeyBoardHard beside the
 * on-screen TWindowKeyBoardSoft) type from them. On a console the codes come from the SI transfer; here the renderer
 * DLL reports the held PC keys as the same scan codes (the numbering of Dolphin's SI_DeviceKeyboard) and
 * PSO3_Kbd_Update (called once per frame by Input_UpdateFrame) gets them written into the driver's raw list.
 *
 * "Text entry is open" is read from the game itself:
 *   - the lobby / battle chat window (TWindowChat, permanent; flags +0x1E: 0x42 = idle one-line chat, 0x44 = the full
 *     input UI is shown (Y), 0x46 = one-line chat with a message being typed; see TWindowChat_UpdateOpenClose 0x80152218);
 *   - any other TKeyBoardControl (character name, serial number, ...), which exists only while it is shown;
 *   - the on-screen keyboard window itself accepting input.
 *
 * Typing mode starts ONLY when the "Toggle typing" key (launcher Controller Setup, Space by default) is pressed.
 * It no longer starts by itself when text entry opens (Y): the chat window needs the pad's X (often the PC key A) to
 * switch between Word Select, Symbol Chat, sound chat and the keyboard, and typing mode would type that key instead. While it is on, the PC keyboard no longer drives the pad (hostgfx_typing_set),
 * so a key bound to a GameCube button types its letter instead. It ends when
 *   - Return was pressed and is released (Return commits the text),
 *   - the gamepad's Z trigger is pressed, or
 *   - text entry that was open has been closed for a few frames (sent, cancelled with the pad).
 * Keys that are down when typing mode starts (the Y key, the Space that started it) are ignored until released.
 *
 * Driver state block (r3 of Kbd_Update): +0 port (4 = no keyboard), +1 layout kind (1 = US), +3 raw count,
 * +4 new-data flag, +5.. raw codes. PSO_TYPING_TEST="a-b:code[,code];..." replays keys headless (frames counted from
 * the start of typing mode); PSO_TYPING_TEST_TOGGLE=<frame> presses the toggle key then; PSO_TYPING_DEBUG=1 logs
 * the starts and ends. PSO_AUTO_PROMPTS=0 turns the feature off with the other PC conveniences. */
#include "pc_typing.h"
#include "../port.h"
#include "../../runtime/host_gfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KBD_PORT_NONE 4
#define KBD_LAYOUT_US 1
#define KEY_ENTER 0x61
#define MAX_SCAN 3
#define ALIVE_FRAMES 3                      /* a window counts as shown this long after its last Update */
#define CLOSED_FRAMES 5                     /* text entry closed this long ends typing mode */
#define IDLE_FRAMES 1200                    /* a safety valve: typing mode with nothing typed or open for ~20 s ends
                                             * (the keyboard must never be left detached from the pad) */
#define REENABLE_WAIT_FRAMES 30             /* the keyboard rejoins the pad once its keys are up, or after this */
#define CHAT_FLAGS 0x1E
#define CHAT_FLAG_COMPACT 0x2            /* set = the one-line chat; clear = the full input UI (keyboard / word menus) is shown */
#define CHAT_FLAG_TEXT 0x4               /* a message is being composed (text in the input) */
#define CHAT_CONTROL 0x2C                /* TWindowChat: its own TKeyBoardControl */
#define CHAT_MODE 0x1C                   /* TWindowChat: mode byte (debug log only) */
#define CHAT_ENTRY_SLOTS 0x88            /* chat options: table of 4 window pointers (one per player slot) */
#define CHAT_ENTRY_ID 0x7C               /* those windows: u16 id logged with the slot */
#define TWINDOW_OWNER 0x70               /* TWindow: owner object (its bit 0x0B is tested) */
/* Keyboard driver state block (r3 of Kbd_Update), see the header comment */
#define KBD_PORT 0                       /* u8: 4 = no keyboard, 0 = attached */
#define KBD_LAYOUT 1                     /* u8: 1 = US */
#define KBD_RAW_COUNT 3                  /* u8: number of raw scan codes */
#define KBD_NEW_DATA 4                   /* u8: 1 = Kbd_Update must process the list */
#define KBD_RAW_LIST 5                   /* u8[]: raw scan codes */
/* G_PAD_STATE fields: main stick (s16 x, s16 y) */
#define PAD_STICK_X 0x14
#define PAD_STICK_Y 0x16
/* r13-relative small-data words used by the chat receive trace */
#define R13_CHAT_SUPPRESS (-22000)       /* s16: chat suppress flag */
#define R13_CHAT_OPTIONS (-0x4FC8)       /* u32: chat options object */

static int s_frame;                         /* Kbd_Update calls = game frames */
static int s_softkb_frame = -1000;          /* frame of the last on-screen keyboard Update that accepted input */
#define MAX_CHATS 8                         /* TWindowChat objects (lobby, battle, per player): all permanent */
static struct { u32 win, ctrl; int frame; } s_chats[MAX_CHATS];
static u32 s_ctrl;                          /* a TKeyBoardControl updated last */
static int s_ctrl_frame = -1000;
static int s_active_run;                    /* consecutive frames text entry was open */
static int s_closed_run;                    /* consecutive frames it was not */

static int s_typing;
static int s_saw_open;                      /* text entry has been open during this typing session */
static int s_enter_seen;
static int s_toggle_was_down;
static int s_start_frame;
static int s_idle;                          /* frames typing mode has had no key and no text entry open */
static int s_release_wait;                  /* >0: typing ended, waiting for the keys to come up */
static unsigned char s_ignore[128];         /* scan codes held at the start, ignored until released */

static int enabled(void) {
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("PSO_AUTO_PROMPTS");
        on = !(e && e[0] == '0');
    }
    return on;
}

static int debug(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("PSO_TYPING_DEBUG"); on = !(e && e[0] == '0'); }    /* a few lines per typing session */
    return on;
}

/* The window can exist without being shown, so the on-screen keyboard counts when it accepts input - the test its
 * own Update makes before it reads the pad (TWindow_IsIdleAndNotFlag4 on the window, its owner's bit 0x0B clear). */
#define TWINDOW_IS_IDLE_AND_NOT_FLAG4 PSO3_TWindow_IsIdleAndNotFlag4
#define OBJECT_GET64_HALF_BIT0B PSO3_Object_Get64HalfBit0B
void pc_typing_note_softkb(CPUState* ctx, u32 window) {
    const u32 owner = g_u32(ctx, window + TWINDOW_OWNER);
    if (!guest_call(ctx, TWINDOW_IS_IDLE_AND_NOT_FLAG4, window) || guest_call(ctx, OBJECT_GET64_HALF_BIT0B, owner)) return;
    s_softkb_frame = s_frame;
}

void pc_typing_note_chat(CPUState* ctx, u32 chat) {
    int i = 0;
    while (i < MAX_CHATS - 1 && s_chats[i].win && s_chats[i].win != chat) i++;
    s_chats[i].win = chat;
    s_chats[i].ctrl = g_u32(ctx, chat + CHAT_CONTROL);
    s_chats[i].frame = s_frame;
}

void pc_typing_note_control(u32 control) {
    s_ctrl = control;
    s_ctrl_frame = s_frame;
}

static int text_entry_open(CPUState* ctx) {
    int chat = 0, ctrl = 0;
    for (int i = 0; i < MAX_CHATS && s_chats[i].win; i++) {
        if (s_frame - s_chats[i].frame > ALIVE_FRAMES) continue;
        const u32 flags = g_u16(ctx, s_chats[i].win + CHAT_FLAGS);
        if (!(flags & CHAT_FLAG_COMPACT) || (flags & CHAT_FLAG_TEXT)) chat = 1;
    }
    if (s_ctrl && s_frame - s_ctrl_frame <= ALIVE_FRAMES) {
        ctrl = 1;
        for (int i = 0; i < MAX_CHATS && s_chats[i].win; i++)
            if (s_chats[i].ctrl == s_ctrl) ctrl = 0;            /* a chat's own control is permanent */
    }
    const int soft = s_frame - s_softkb_frame <= ALIVE_FRAMES;
    if (debug() && (chat || ctrl || soft)) {
        static int last;
        const int sig = (chat ? 1 : 0) | (ctrl ? 2 : 0) | (soft ? 4 : 0);
        if (sig != last) { last = sig; printf("  [typing] text entry signals: chat=%d ctrl=%d (%08X) soft=%d frame %d" "%c", chat, ctrl, s_ctrl, soft, s_frame, 10); fflush(stdout); }
    }
    return chat || ctrl || soft;
}

/* PSO_TYPING_TEST: the keys the script holds at typing frame f (-1 without a script) */
static int test_scan(unsigned char* out, int max) {
    static const char* spec = (const char*)-1;
    if (spec == (const char*)-1) spec = getenv("PSO_TYPING_TEST");
    if (!spec) return -1;
    int n = 0;
    const int f = s_frame - s_start_frame;
    for (const char* p = spec; *p;) {
        char* e;
        const long a = strtol(p, &e, 10);
        if (*e != '-') break;
        const long b = strtol(e + 1, &e, 10);
        if (*e != ':') break;
        p = e + 1;
        for (;;) {
            const long c = strtol(p, &e, 16);
            if (e == p) break;
            if (f >= a && f <= b && n < max) out[n++] = (unsigned char)c;
            p = e;
            if (*p == ',') p++; else break;
        }
        if (*p == ';') p++;
    }
    return n;
}

static int scan(unsigned char* out, int max) {
    const int t = test_scan(out, max);
    if (t >= 0) return t;
    return hostgfx_kbd_scan(out, max);
}

static void start(const char* why, int open, const unsigned char* held, int nheld) {
    s_typing = 1;
    s_saw_open = open;
    s_enter_seen = 0;
    s_start_frame = s_frame;
    s_release_wait = 0;
    s_idle = 0;
    memset(s_ignore, 0, sizeof s_ignore);
    for (int i = 0; i < nheld; i++) s_ignore[held[i] & 0x7F] = 1;
    hostgfx_typing_set(1);
    if (debug()) { printf("  [typing] start (%s) frame %d\n", why, s_frame); fflush(stdout); }
}

static void write_raw(CPUState* ctx, u32 kbd, const unsigned char* codes, int n, int attached) {
    g_w8(ctx, kbd + KBD_PORT, attached ? 0 : KBD_PORT_NONE);
    if (attached) g_w8(ctx, kbd + KBD_LAYOUT, KBD_LAYOUT_US);
    g_w8(ctx, kbd + KBD_RAW_COUNT, (u32)n);
    for (int i = 0; i < n; i++) g_w8(ctx, kbd + KBD_RAW_LIST + (u32)i, codes[i]);
    g_w8(ctx, kbd + KBD_NEW_DATA, 1);                  /* new data: Kbd_Update processes the list */
}

/* Ctrl chord: the original game played emotes on Ctrl + a key (Ctrl+Shift + key for the alternate one) at any time
 * (PSO3_PlyMotionSet_HandleKeyboardInput 0x800DED10: Kbd_IsCtrlHeldGlobal and HasQueuedChar(code)). While Ctrl is held
 * the PC keyboard is the GameCube keyboard as in typing mode; the moment Ctrl comes up it is back on the pad. Shift
 * alone does not start it (Shift + letter is typing, and the chat would open); with Ctrl held it is part of the
 * chord. Keys already down when Ctrl goes down (a walking key) are ignored until released. */
#define KEY_CTRL 0x56
static int s_chord;

static bool chord_tick(CPUState* ctx, u32 kbd) {
    unsigned char raw[MAX_SCAN], keep[MAX_SCAN];
    const int n = scan(raw, MAX_SCAN);
    int ctrl = 0, kept = 0;
    for (int i = 0; i < n; i++) ctrl |= raw[i] == KEY_CTRL;
    if (!s_chord) {
        if (!ctrl) return false;
        s_chord = 1;
        memset(s_ignore, 0, sizeof s_ignore);
        for (int i = 0; i < n; i++)
            if (raw[i] < 0x54 || raw[i] > 0x57) s_ignore[raw[i] & 0x7F] = 1;      /* not the modifiers (0x54-0x57) */
        hostgfx_typing_set(1);
        if (debug()) { printf("  [typing] Ctrl chord start frame %d%c", s_frame, 10); fflush(stdout); }
    }
    if (!ctrl) {                             /* Ctrl released: the keys are gamepad inputs again at once */
        s_chord = 0;
        write_raw(ctx, kbd, NULL, 0, 0);
        hostgfx_typing_set(0);
        if (debug()) { printf("  [typing] Ctrl chord end frame %d%c", s_frame, 10); fflush(stdout); }
        return false;
    }
    unsigned char down[128] = {0};
    for (int i = 0; i < n; i++) down[raw[i] & 0x7F] = 1;
    for (int c = 0; c < 128; c++)
        if (s_ignore[c] && !down[c]) s_ignore[c] = 0;
    for (int i = 0; i < n; i++)
        if (!s_ignore[raw[i] & 0x7F]) keep[kept++] = raw[i];
    write_raw(ctx, kbd, keep, kept, 1);
    return false;
}

bool pc_typing_kbd_update(CPUState* ctx) {
    const u32 kbd = ctx->gpr[3];
    unsigned char raw[MAX_SCAN];
    int n = 0;
    s_frame++;
    if (!enabled()) return false;
    if (!hostgfx_typing_available() && !getenv("PSO_TYPING_TEST")) return false;

    if (debug()) {                           /* what the game sees: the pad stick, and the chat window state */
        static int stick_on = -1;
        static u32 chat_flags[MAX_CHATS];
        const int sx = (s16)g_u16(ctx, G_PAD_STATE + PAD_STICK_X), sy = (s16)g_u16(ctx, G_PAD_STATE + PAD_STICK_Y);
        const int on = abs(sx) > 20 || abs(sy) > 20;
        if (on != stick_on) { stick_on = on; printf("  [pad] stick %s (%d,%d) typing=%d frame %d%c", on ? "active" : "idle", sx, sy, s_typing, s_frame, 10); fflush(stdout); }
        for (int i = 0; i < MAX_CHATS && s_chats[i].win; i++) {
            const u32 f = g_u16(ctx, s_chats[i].win + CHAT_FLAGS);
            if (f != chat_flags[i]) { chat_flags[i] = f; printf("  [chat] window %08X flags %04X mode %u frame %d%c", s_chats[i].win, f, g_u8(ctx, s_chats[i].win + CHAT_MODE), s_frame, 10); fflush(stdout); }
        }
    }
    const int open = text_entry_open(ctx);
    if (open) { s_active_run++; s_closed_run = 0; } else { s_closed_run++; s_active_run = 0; }
    const int toggle_down = hostgfx_typing_key_down();
    const char* tt = getenv("PSO_TYPING_TEST_TOGGLE");
    const int toggled = (toggle_down && !s_toggle_was_down) || (tt && s_frame == atoi(tt));
    s_toggle_was_down = toggle_down;

    if (!s_typing && !s_release_wait) {
        if (!toggled) return chord_tick(ctx, kbd);
        if (s_chord) { s_chord = 0; }        /* typing mode takes over from a Ctrl chord */
        n = scan(raw, MAX_SCAN);
        start("toggle key", open, raw, n);
    }

    n = scan(raw, MAX_SCAN);
    if (s_release_wait) {                    /* typing ended: the driver is cleared, the keyboard rejoins the pad */
        if (n == 0 || ++s_release_wait > REENABLE_WAIT_FRAMES) {
            s_release_wait = 0;
            hostgfx_typing_set(0);
            if (debug()) { printf("  [typing] keyboard back on the pad\n"); fflush(stdout); }
        }
        return false;
    }

    /* keys held from before are ignored until they are up once */
    unsigned char keep[MAX_SCAN];
    int kept = 0, enter_down = 0;
    unsigned char down[128] = {0};
    for (int i = 0; i < n; i++) down[raw[i] & 0x7F] = 1;
    for (int c = 0; c < 128; c++)
        if (s_ignore[c] && !down[c]) s_ignore[c] = 0;
    for (int i = 0; i < n; i++) {
        if (s_ignore[raw[i] & 0x7F]) continue;
        if (raw[i] == KEY_ENTER) { enter_down = 1; s_enter_seen = 1; }
        keep[kept++] = raw[i];
    }
    if (open) s_saw_open = 1;
    if (open || kept) s_idle = 0; else s_idle++;

    const char* why = (s_enter_seen && !enter_down) ? "Return" : hostgfx_pad_z_down() ? "gamepad Z" :
                      (s_saw_open && s_closed_run >= CLOSED_FRAMES) ? "text entry closed" :
                      s_idle >= IDLE_FRAMES ? "idle" : NULL;
    if (why) {
        s_typing = 0;
        s_release_wait = 1;
        write_raw(ctx, kbd, NULL, 0, 0);     /* detach the keyboard: the driver clears its key state */
        if (debug()) { printf("  [typing] end (%s) frame %d\n", why, s_frame); fflush(stdout); }
        return false;
    }
    write_raw(ctx, kbd, keep, kept, 1);
    return false;                            /* the original Kbd_Update now processes what was written */
}

/* Chat receive trace (typing debug): PSO3_NetRcv_06_Chat 0x800F7D54 (packet arrived), PSO3_NetCb_ChatReceived 0x80155134
 * (callback with the sender and text), PSO3_ChatLog_Post 0x80155F40 (the line is handed to the window). The log shows
 * which step a message that never appears does not reach. */
void pc_typing_trace_chat(CPUState* ctx, u32 address) {
    if (!debug()) return;       /* log only: the hooks behind it change nothing */
    const u32 r13 = ctx->gpr[13];
    if (address == PSO3_NetRcv_06_Chat)
        printf("  [chat] packet 0x06 received (frame %d)%c", s_frame, 10);
    else if (address == PSO3_NetCb_ChatReceived)
        printf("  [chat] callback: sender %08X suppress=%d options=%08X (frame %d)%c", g_u32(ctx, ctx->gpr[3] + 4),
               (int)(s16)g_u16(ctx, r13 + R13_CHAT_SUPPRESS), g_u32(ctx, r13 + R13_CHAT_OPTIONS), s_frame, 10);
    else if (address == PSO3_ChatLog_Post) {
        const u32 opts = g_u32(ctx, r13 + R13_CHAT_OPTIONS);
        printf("  [chat] log post: player %u options=%08X flags %08X slots", ctx->gpr[3] & 0xFFFF, opts, ctx->gpr[5]);
        for (u32 i = 0; i < 4 && opts; i++) {
            const u32 w = g_u32(ctx, opts + CHAT_ENTRY_SLOTS + 4 * i);
            printf(" %08X(%u)", w, w ? (u32)g_u16(ctx, w + CHAT_ENTRY_ID) : 0u);
        }
        printf(" (frame %d)%c", s_frame, 10);
    }
    fflush(stdout);
}

/* ChatLog_Post run through the original so its result (the speech balloon, 0 = none) can be logged. Chat lines showed
 * reliably only with this wrapper in place, so it runs whether or not the typing log is on. */
bool pc_typing_chat_post(CPUState* ctx) {
    const u32 lr = ctx->lr, pc = ctx->pc;
    const u32 res = guest_call_original(ctx, PSO3_ChatLog_Post, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
    if (debug()) { printf("  [chat] log post result: balloon %08X (frame %d)%c", res, s_frame, 10); fflush(stdout); }
    (void)pc;
    ctx->gpr[3] = res;
    ctx->pc = lr & ~3u;
    return true;
}

#include "../../runtime/clip_io.h"
int pc_typing_clip_state(FILE* f,int reading) {
    if (!clip_section(f,reading,"KCL1",sizeof(s_chats))) return 0;
    CLIP_IO(s_frame); CLIP_IO(s_softkb_frame); CLIP_IO(s_chats); CLIP_IO(s_ctrl);
    CLIP_IO(s_ctrl_frame); CLIP_IO(s_active_run); CLIP_IO(s_closed_run); CLIP_IO(s_typing);
    CLIP_IO(s_saw_open); CLIP_IO(s_enter_seen); CLIP_IO(s_toggle_was_down);
    CLIP_IO(s_chord); CLIP_IO(s_start_frame); CLIP_IO(s_idle); CLIP_IO(s_release_wait); CLIP_IO(s_ignore);
    if (reading) hostgfx_typing_set(s_typing);
    return 1;
}
