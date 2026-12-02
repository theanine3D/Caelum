/* net_ave.c - the game's TCP/IP stack (AVE-TCP) replaced by host sockets.
 *
 * The game reaches AVE-TCP through 12 entry points (pso_ep3_network_port_plan.md section 1). Each is answered
 * here from net_socket.c / net_dns.c; the game's own socket object (TTcpSocket), its send / receive code, its
 * V3 stream ciphers and every protocol handler stay the recompiled original (or later readable ports).
 *
 * Calling convention of the hooks: arguments in ctx->gpr[3..], result in r3 (a s16 for the AVE calls), then the
 * hook returns to its caller (pc = lr). The hooks see CROSS-chunk calls only; every AVE entry is called from the
 * game's socket code in another chunk, as are IsLinkUp / StackStartup (called from the online scene and the
 * socket code). The link bring-up behind StackStartup (modem / PPPoE / DHCP / BBA, ~35 vendor functions) never
 * runs: the host's network is always "up".
 *
 * Receive: AVE_SetRecvCallback arms a ONE-SHOT delivery (buffer + callback); net_pump() - once per pad frame -
 * copies whatever has arrived into that buffer and calls the game's Net_OnReceive(len, handle) with it, or with
 * len = -1 when the connection ended.
 *
 * PSO_NET_SPIKE=<host:port> (M0 bring-up aid): at pad frame PSO_NET_SPIKE_AT (default 400) the host builds a
 * TTcpSocket by itself, resolves + connects + sends a line through the game's REAL socket code and logs what the
 * server answers - no online scene needed.
 */
#include "port.h"
#include "net_host.h"
#include "../../runtime/clip.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <process.h>
#else
#include <pthread.h>
#endif

/* AVE-TCP entry points (library band) */
#define AVE_INIT SDK_AVE_Init
#define AVE_SOCKET_CREATE SDK_AVE_SocketCreate
#define AVE_SET_SOCK_OPT SDK_AVE_SetSockOpt
#define AVE_BIND SDK_AVE_Bind
#define AVE_CONNECT SDK_AVE_Connect
#define AVE_GET_STATUS SDK_AVE_GetStatus
#define AVE_SEND SDK_AVE_Send
#define AVE_SET_RECV_CALLBACK SDK_AVE_SetRecvCallback
#define AVE_CLOSE SDK_AVE_Close
#define AVE_SHUTDOWN_SOCK 0x803D3278u   /* unnamed: called first by TTcpSocket_Close */
#define AVE_RELEASE_SOCK 0x803D320Cu    /* unnamed: called second by TTcpSocket_Close */
#define AVE_DNS_START SDK_AVE_DnsQueryStart
#define AVE_DNS_POLL SDK_AVE_DnsQueryPoll
#define AVE_DNS_RELEASE SDK_AVE_DnsQueryRelease
/* game-level link layer */
#define NET_IS_CONNECTION_CONFIGURED PSO3_Net_IsConnectionConfigured
#define EXI_DEVICE_KIND 0x803E0B58u    /* unnamed: classifies the device on EXI channel 0 / device 2 ("Serial Port 1") */
#define NET_LOAD_SETTINGS PSO3_Net_LoadSettingsFromCard   /* PSO3_Net_LoadSettingsFromCard: nonzero = network settings found on the card */
#define NET_IS_LINK_UP PSO3_Net_IsLinkUp
#define NET_STACK_STARTUP PSO3_Net_StackStartup
#define NET_STACK_SHUTDOWN_THUNK PSO3_Net_StackShutdown_Thunk
#define NET_STACK_SHUTDOWN PSO3_Net_StackShutdown
/* the game's socket code (for the spike) */
#define TTCPSOCKET_CTOR PSO3_TTcpSocket_Ctor
#define NET_RESOLVE_HOST PSO3_Net_ResolveHost
#define OBJ_SET_FIELD20 PSO3_Object_SetField20
#define NET_CONNECT PSO3_Net_Connect
#define NET_START_RECEIVE PSO3_Net_StartReceive
#define TTCPSOCKET_SEND_STRING PSO3_TTcpSocket_SendString
#define HEAP_ALLOC PSO3_Heap_Alloc_80134514

#define LINK_FLAGS_OFF (-0x57E8)       /* r13-relative: bit 3 stack up, 0xE0 / 1 link layers up (BringUpBroadband) */
#define LINK_FLAGS_UP 0xE9u
#define AVE_ERR_SEND (-0x45)
#define AVE_ERR_DNS_NOT_FOUND (-0x42)
#define DNS_SLOTS 8

/* small-data (r13-relative) game variables written by the stack hooks */
#define SDA_EXI_KIND_CACHE 0x2C20u     /* cached result of the EXI device classification */
#define SDA_DNS_CONFIGURED 0x57D4u     /* 1 = DNS configured (Net_ConfigureDns) */

/* TTcpSocket field offsets used by the M0 spike */
enum {
    TCPSOCK_ADDR = 0x1C,        /* resolved IPv4 address bytes */
    TCPSOCK_FLAGS = 0x2A,       /* bit 0 = error */
    TCPSOCK_RECV_LEN = 0x2C,    /* received length */
    TCPSOCK_RECV_DATA = 0x74,   /* received bytes */
    TCPSOCK_V3CRYPT = 0x2884    /* embedded TV3Crypt wire cipher state */
};
#define SPIKE_BLOCK_SIZE 0x4000   /* heap block holding the spike's socket object */
#define SPIKE_NAME_OFF 0x3C00     /* host name string, past the object */
#define SPIKE_LINE_OFF 0x3D00     /* line sent to the server */

typedef struct {
    int armed;
    u32 cb, buf;
    int bufsize;
} RecvArm;

/* name resolution runs on its own thread so the game keeps animating (it polls AVE_DnsQueryPoll each frame) */
enum { DNS_FREE = 0, DNS_PENDING = 1, DNS_OK = 2, DNS_FAILED = 3, DNS_ABANDONED = 4 };
typedef struct {
    volatile LONG state;   /* 32 bits on Windows and Linux: recordings serialize this struct (clip state ACL1) */
    unsigned ip;
    char name[96];
} DnsSlot;

static RecvArm g_arm[NETS_MAX];
static DnsSlot g_dns[DNS_SLOTS];

static void dns_thread_body(DnsSlot* d) {
    const long done = netdns_resolve(d->name, &d->ip) == 0 ? DNS_OK : DNS_FAILED;
    /* the game may have released the query meanwhile: then the slot is ours to free */
    if (InterlockedCompareExchange(&d->state, done, DNS_PENDING) == DNS_ABANDONED)
        InterlockedExchange(&d->state, DNS_FREE);
}
#ifdef _WIN32
static unsigned __stdcall dns_thread(void* arg) { dns_thread_body((DnsSlot*)arg); return 0; }
/* the lookup runs on its own thread (it may take seconds); 1 = started */
static int dns_start(DnsSlot* d) {
    uintptr_t th = _beginthreadex(NULL, 0, dns_thread, d, 0, NULL);
    if (th) CloseHandle((HANDLE)th);
    return th != 0;
}
#else
static void* dns_thread(void* arg) { dns_thread_body((DnsSlot*)arg); return NULL; }
static int dns_start(DnsSlot* d) {
    pthread_t th;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    const int ok = pthread_create(&th, &a, dns_thread, d) == 0;
    pthread_attr_destroy(&a);
    return ok;
}
#endif

/* session recording (runtime/host_gfx.c input tape, PSO_PAD_RECORD / PSO_PAD_REPLAY): the answers that depend on
 * real time - when a DNS query is answered ('D', per poll: 0 pending, 1 answered, 2 failed) and a socket's
 * connection state ('S', per status call) - are taped, so a replay meets them on the same frames as the session.
 * Recordings made before these records (2026-10-21 first session): PSO_NET_REPLAY_DNS_DELAY=<polls> answers a DNS
 * query only after that many pending polls. */
int hostgfx_tape(char tag, void* buf, int len);
int hostgfx_tape_replaying(void);
int hostgfx_tape_recording(void);
static int tape_has_net(void) {   /* this replay's tape has the network records */
    static int v = -1;
    if (v < 0) { const char* e = getenv("PSO_NET_REPLAY_DNS_DELAY"); v = !(e && e[0]); }
    return v;
}
static int tape_u8(char tag, int live) {   /* live value, recorded; or the recorded value in a replay */
    unsigned char b = (unsigned char)live;
    if (hostgfx_tape_replaying() && tape_has_net()) return hostgfx_tape(tag, &b, 1) == 1 ? b : live;
    if (hostgfx_tape_recording()) hostgfx_tape(tag, &b, 1);
    return live;
}

static void ret(CPUState* ctx, u32 value) {
    ctx->gpr[3] = value;
    ctx->pc = ctx->lr & ~3u;
}

static void guest_cstr(CPUState* ctx, u32 addr, char* out, size_t cap) {
    size_t i = 0;
    while (i + 1 < cap) {
        char c = (char)g_u8(ctx, addr + (u32)i);
        if (!c) break;
        out[i++] = c;
    }
    out[i] = 0;
}

bool net_host_call(CPUState* ctx, u32 address) {
    switch (address) {
    case AVE_INIT:
    case AVE_SET_SOCK_OPT:
    case AVE_BIND:
    case AVE_SHUTDOWN_SOCK:
        ret(ctx, 0);
        return true;

    case AVE_SOCKET_CREATE:
        ret(ctx, (u32)(s32)nets_create());
        return true;

    case AVE_CONNECT: {      /* (sock, &{4, ip}, port, local) -> 0 or negative */
        const u32 remote = ctx->gpr[4];
        const unsigned ip = remote ? g_u32(ctx, remote + 4) : 0;
        const int h = (s16)ctx->gpr[3];
        const int rc = nets_connect(h, ip, ctx->gpr[5] & 0xFFFFu);
        printf("  [net] connect %u.%u.%u.%u:%u -> %s\n", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255,
               ctx->gpr[5] & 0xFFFFu, rc == 0 ? "started" : "REFUSED");
        fflush(stdout);
        ret(ctx, rc == 0 ? 0u : (u32)-1);
        return true;
    }

    case AVE_GET_STATUS: {   /* (sock, &s16 state, 0, &u32 sendable, &u32 queued) */
        const int h = (s16)ctx->gpr[3];
        const int st = (s8)tape_u8('S', nets_state(h));
        g_w16(ctx, ctx->gpr[4], (u32)(st == NETS_STATE_NONE ? 0 : st == NETS_STATE_ERROR ? -1 : st));
        if (ctx->gpr[6]) g_w32(ctx, ctx->gpr[6], 0x8000u);
        if (ctx->gpr[7]) g_w32(ctx, ctx->gpr[7], 0);
        ret(ctx, 0);
        return true;
    }

    case AVE_SEND: {         /* (sock, wait, count, iov*) with iov[i] = {s16 len, pad, u32 ptr}; 0 = sent */
        const int h = (s16)ctx->gpr[3];
        const int count = (int)(s8)ctx->gpr[5];
        const u32 iov = ctx->gpr[6];
        int i, rc = 0;
        for (i = 0; i < count && i < 3 && rc == 0; i++) {
            const int len = (s16)g_u16(ctx, iov + 8u * (u32)i);
            const u32 ptr = g_u32(ctx, iov + 8u * (u32)i + 4);
            if (len > 0 && nets_send(h, g_ptr(ctx, ptr), len) != 0) rc = AVE_ERR_SEND;
        }
        ret(ctx, (u32)(s32)rc);
        return true;
    }

    case AVE_SET_RECV_CALLBACK: {   /* (sock, callback, bufsize, buf): one-shot, re-armed by the game */
        const int h = (s16)ctx->gpr[3];
        if (h >= 0 && h < NETS_MAX) {
            g_arm[h].armed = 1;
            g_arm[h].cb = ctx->gpr[4];
            g_arm[h].bufsize = (s16)ctx->gpr[5];
            g_arm[h].buf = ctx->gpr[6];
        }
        ret(ctx, 0);
        return true;
    }

    case AVE_RELEASE_SOCK:
    case AVE_CLOSE: {
        const int h = (s16)ctx->gpr[3];
        if (h >= 0 && h < NETS_MAX) g_arm[h].armed = 0;
        nets_close(h);
        ret(ctx, 0);
        return true;
    }

    case AVE_DNS_START: {    /* (name, len, 4) -> query id; the answer arrives through AVE_DNS_POLL */
        int id;
        for (id = 0; id < DNS_SLOTS && g_dns[id].state != DNS_FREE; id++) {}
        if (id == DNS_SLOTS) {
            ret(ctx, (u32)-0x47);
            return true;
        }
        guest_cstr(ctx, ctx->gpr[3], g_dns[id].name, sizeof g_dns[id].name);
        g_dns[id].ip = 0;
        printf("  [net] dns query %d: '%s'\n", id, g_dns[id].name);
        fflush(stdout);
        g_dns[id].state = DNS_PENDING;
        {
            if(hostgfx_tape_replaying()) {
                /* netdns_resolve's replay branch cannot open a network socket.
                 * D observations provide timing; I provides the exact resolved IP. */
                g_dns[id].state=netdns_resolve(g_dns[id].name,&g_dns[id].ip)==0 ? DNS_OK : DNS_FAILED;
            } else if (!dns_start(&g_dns[id])) g_dns[id].state = DNS_FAILED;
        }
        ret(ctx, (u32)id);
        return true;
    }

    case AVE_DNS_POLL: {     /* (id, &{u32 size, u8 addr[4]}, &s16 count, ...) -> 0 done, -1 pending, <0 failed */
        const int id = (s16)ctx->gpr[3];
        long st = (id >= 0 && id < DNS_SLOTS) ? g_dns[id].state : DNS_FREE;
        if (st == DNS_PENDING || st == DNS_OK || st == DNS_FAILED) {   /* taped: when the answer came */
            const int t = tape_u8('D', st == DNS_OK ? 1 : st == DNS_FAILED ? 2 : 0);
            st = t == 1 ? DNS_OK : t == 2 ? DNS_FAILED : DNS_PENDING;
            if (st == DNS_OK && g_dns[id].state != DNS_OK) st = DNS_PENDING;   /* not resolved here yet (cannot happen in a replay) */
        }
        if(st==DNS_OK) hostgfx_tape_extra('I',&g_dns[id].ip,sizeof g_dns[id].ip);
        if (st == DNS_OK && !tape_has_net()) {   /* old recording: hold the answer for the given number of polls */
            static int held[DNS_SLOTS];
            if (held[id] < atoi(getenv("PSO_NET_REPLAY_DNS_DELAY"))) { held[id]++; st = DNS_PENDING; }
        }
        if (st == DNS_PENDING) {
            ret(ctx, (u32)-1);
        } else if (st == DNS_OK) {
            const u32 out = ctx->gpr[4];
            printf("  [net] dns query %d answered %u.%u.%u.%u\n", id, g_dns[id].ip >> 24, (g_dns[id].ip >> 16) & 255,
                   (g_dns[id].ip >> 8) & 255, g_dns[id].ip & 255);
            fflush(stdout);
            g_w32(ctx, out, 4);
            g_w8(ctx, out + 4, g_dns[id].ip >> 24);
            g_w8(ctx, out + 5, g_dns[id].ip >> 16);
            g_w8(ctx, out + 6, g_dns[id].ip >> 8);
            g_w8(ctx, out + 7, g_dns[id].ip);
            if (ctx->gpr[5]) g_w16(ctx, ctx->gpr[5], 1);
            ret(ctx, 0);
        } else if (st == DNS_FAILED) {
            printf("  [net] dns query %d failed\n", id);
            fflush(stdout);
            ret(ctx, (u32)AVE_ERR_DNS_NOT_FOUND);
        } else {
            ret(ctx, (u32)-2);                       /* no such query */
        }
        return true;
    }

    case AVE_DNS_RELEASE: {
        const int id = (s16)ctx->gpr[3];
        if (id >= 0 && id < DNS_SLOTS) {
            /* a pending query is freed by its thread when it finishes */
            if (InterlockedCompareExchange(&g_dns[id].state, DNS_ABANDONED, DNS_PENDING) != DNS_PENDING)
                g_dns[id].state = DNS_FREE;
        }
        ret(ctx, 0);
        return true;
    }

    /* ---- game-level link layer: the host's network is always up ---- */
    case EXI_DEVICE_KIND: {
        /* (u32* kind) -> 0. The game asks what is plugged into Serial Port 1 before it goes online: 0 nothing, 1
         * unknown, 2 modem, 5 broadband adapter that answered its handshake. The host network stands in for a
         * connected broadband adapter (the original reads the EXI ID 0x04020200 and probes the adapter). */
        if (ctx->gpr[3]) g_w32(ctx, ctx->gpr[3], 5);
        g_w32(ctx, ctx->gpr[13] - SDA_EXI_KIND_CACHE, 5);                 /* the game's cached result */
        ret(ctx, 0);
        return true;
    }

    case NET_LOAD_SETTINGS:
        /* "Online Game" at the title: TAdExNetConfirmGC asks whether network settings are on the memory card and, when
         * they are not, boots switcher.dol (the Sega browser that configures the connection - it ends the run on the
         * host). The launcher's Options are the settings: answer "present", the game goes on to the next screens. */
        ret(ctx, 1);
        return true;

    case NET_IS_LINK_UP:
    case NET_IS_CONNECTION_CONFIGURED:    /* no connection profile on the card is needed: the launcher is the setting */
        ret(ctx, 1);
        return true;

    case NET_STACK_STARTUP: {
        const u32 flags = ctx->gpr[13] + (u32)LINK_FLAGS_OFF;
        g_w32(ctx, flags, g_u32(ctx, flags) | LINK_FLAGS_UP);    /* what BringUpBroadband leaves set */
        g_w32(ctx, ctx->gpr[13] - 0x57D0u, 0);
        g_w32(ctx, ctx->gpr[13] - SDA_DNS_CONFIGURED, 1);                   /* DNS configured (Net_ConfigureDns) */
        printf("  [net] stack startup: link up (host network), DNS %s\n", getenv("PSO_NET_DNS") ? getenv("PSO_NET_DNS") : "system");
        ret(ctx, 0);
        return true;
    }

    case NET_STACK_SHUTDOWN_THUNK:
    case NET_STACK_SHUTDOWN: {
        const u32 flags = ctx->gpr[13] + (u32)LINK_FLAGS_OFF;
        g_w32(ctx, flags, g_u32(ctx, flags) & ~LINK_FLAGS_UP);
        nets_shutdown_all();
        memset(g_arm, 0, sizeof g_arm);
        ret(ctx, 0);
        return true;
    }
    default:
        return false;
    }
}

/* ---- M0 spike ------------------------------------------------------------------------------------------ */
static u32 s_spike_obj;
static unsigned pump_frame;

static void spike_start(CPUState* ctx, const char* spec) {
    char host[96];
    unsigned port = 0;
    const char* colon = strrchr(spec, ':');
    u32 blk, name, line, i, h;
    if (!colon || sscanf(colon + 1, "%u", &port) != 1 || (size_t)(colon - spec) >= sizeof host) {
        printf("  [net] PSO_NET_SPIKE=<host:port> expected, got '%s'\n", spec);
        return;
    }
    memcpy(host, spec, (size_t)(colon - spec));
    host[colon - spec] = 0;
    blk = guest_call(ctx, HEAP_ALLOC, SPIKE_BLOCK_SIZE);
    if (blk < 0x80000000u) {
        printf("  [net] spike: Heap_Alloc failed\n");
        return;
    }
    for (i = 0; i < SPIKE_BLOCK_SIZE; i += 4) g_w32(ctx, blk + i, 0);
    name = blk + SPIKE_NAME_OFF;                       /* past the object (its cipher state ends at about +0x3900) */
    line = blk + SPIKE_LINE_OFF;
    for (i = 0; i <= strlen(host); i++) g_w8(ctx, name + i, (u32)(unsigned char)host[i]);
    {
        static const char hello[] = "PSO-M0-HELLO\n";
        for (i = 0; i < sizeof hello; i++) g_w8(ctx, line + i, (u32)(unsigned char)hello[i]);
    }
    printf("  [net] spike: Exi_IsDeviceKind = %d, Net_IsLinkStateUsable(0) = %d\n",
           (int)guest_call(ctx, PSO3_Exi_IsDeviceKind), (int)guest_call(ctx, PSO3_Net_IsLinkStateUsable, 0));
    guest_call(ctx, TTCPSOCKET_CTOR, blk);
    /* the wire cipher: first key-stream words of the game's own TV3Crypt (socket object +0x2884) for seed 0x12345678;
     * tools/v3crypt.py must print the same */
    guest_call(ctx, PSO3_TV3Crypt_V3Crypt_Init, blk + TCPSOCK_V3CRYPT, 0x12345678u);
    printf("  [net] spike: V3 cipher seed 0x12345678:");
    for (i = 0; i < 6; i++) printf(" %08X", guest_call(ctx, PSO3_TV3Crypt_V3Crypt_Next, blk + TCPSOCK_V3CRYPT));
    printf("\n");
    {
        const int rr = (int)guest_call(ctx, NET_RESOLVE_HOST, blk, name);
        printf("  [net] spike: TTcpSocket at 0x%08X; ResolveHost('%s') = %d, address bytes at +0x1C: %u.%u.%u.%u\n",
               blk, host, rr, g_u8(ctx, blk + TCPSOCK_ADDR), g_u8(ctx, blk + TCPSOCK_ADDR + 1), g_u8(ctx, blk + TCPSOCK_ADDR + 2), g_u8(ctx, blk + TCPSOCK_ADDR + 3));
    }
    guest_call(ctx, OBJ_SET_FIELD20, blk, port);
    h = guest_call(ctx, NET_CONNECT, blk);
    printf("  [net] spike: Net_Connect = %d\n", (int)(s16)h);
    if ((s16)h >= 0) {
        guest_call(ctx, NET_START_RECEIVE, blk);
        printf("  [net] spike: SendString = %d\n", (int)guest_call(ctx, TTCPSOCKET_SEND_STRING, blk, line));
    }
    s_spike_obj = blk;
}

static void spike_report(CPUState* ctx) {
    const u32 len = g_u16(ctx, s_spike_obj + TCPSOCK_RECV_LEN);
    u32 i;
    printf("  [net] spike: received length field = %u, error flag (+0x2A bit 0) = %u; first bytes at +0x74:", len,
           g_u8(ctx, s_spike_obj + TCPSOCK_FLAGS) & 1u);
    for (i = 0; i < 24; i++) printf(" %02X", g_u8(ctx, s_spike_obj + TCPSOCK_RECV_DATA + i));
    printf("\n");
}

void net_pump(CPUState* ctx) {
    static int busy;
    static unsigned spike_at = ~0u;
#define frame pump_frame
    int h;
    if (busy) return;
    busy = 1;
    /* This pump interrupts PADRead; callbacks are asynchronous guest work, not
     * callees of PADRead. Preserve its complete register context, particularly
     * r3 (the caller's controller-buffer pointer). RAM/socket effects remain. */
    const CPUState interrupted = *ctx;
    for (h = 0; h < NETS_MAX; h++) {
        unsigned char tmp[0x2800];
        int n;
        if (!g_arm[h].armed) continue;
        n = nets_recv(h, tmp, g_arm[h].bufsize > 0 && g_arm[h].bufsize <= (int)sizeof tmp ? g_arm[h].bufsize : (int)sizeof tmp);
        if (n > 0) {
            const u32 cb = g_arm[h].cb;
            memcpy(g_ptr(ctx, g_arm[h].buf), tmp, (size_t)n);
            g_arm[h].armed = 0;                       /* one-shot: the game re-arms from its handler */
            if (cb) guest_call(ctx, cb, (u32)n, (u32)h);
        } else if (n < 0) {
            const u32 cb = g_arm[h].cb;
            g_arm[h].armed = 0;
            if (cb) guest_call(ctx, cb, (u32)-1, (u32)h);
        }
    }
    frame++;
    nets_set_frame(frame);
    {
        const char* spec = getenv("PSO_NET_SPIKE");
        if (spec && spec[0]) {
            if (spike_at == ~0u) {
                const char* at = getenv("PSO_NET_SPIKE_AT");
                spike_at = at ? (unsigned)atoi(at) : 400u;
            }
            if (frame == spike_at) spike_start(ctx, spec);
            if (s_spike_obj && frame == spike_at + 30) spike_report(ctx);
        }
    }
    const u64 elapsed_timebase = ctx->timebase;
    *ctx = interrupted;
    if (elapsed_timebase > ctx->timebase) ctx->timebase = elapsed_timebase;
    busy = 0;
}

#undef frame
#include "../../runtime/clip_io.h"
int net_ave_clip_ready(void) {
    for(int i=0;i<DNS_SLOTS;i++) if(g_dns[i].state==DNS_PENDING || g_dns[i].state==DNS_ABANDONED) return 0;
    return 1;
}
int net_ave_clip_state(FILE* f,int reading) {
    if (!clip_section(f,reading,"ACL1",sizeof(g_arm)+sizeof(g_dns))) return 0;
    CLIP_IO(g_arm); CLIP_IO(g_dns); CLIP_IO(pump_frame);
    return 1;
}
