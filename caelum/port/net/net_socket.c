/* net_socket.c - the host side of the game's TCP sockets (Winsock2 on Windows, BSD sockets on Linux).
 *
 * Plain non-blocking TCP: the game polls (AVE_GetStatus) until the connection is established, sends with a
 * blocking call and receives through a one-shot callback armed per socket (net_ave.c pumps it once a frame).
 * PSO_NET_LOG=1 prints connect / send / receive events with a hex dump of the first bytes. */
#include "net_host.h"
#include "../../runtime/pso_mod_api.h"
#include "../../runtime/host.h"
#include "../../runtime/clip.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int net_socklen;
/* the last call failed only because the non-blocking socket is not ready yet */
static int net_would_block(void) { return WSAGetLastError() == WSAEWOULDBLOCK; }
#define NET_SEND_FLAGS 0
#else
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
typedef int SOCKET;
typedef socklen_t net_socklen;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define closesocket close
static int net_would_block(void) { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS; }
#define NET_SEND_FLAGS MSG_NOSIGNAL     /* a closed peer is an error return, not SIGPIPE */
#endif

typedef struct {
    SOCKET s;
    int state;          /* NETS_STATE_* */
    int in_use;
    ULONGLONG connect_t0;   /* GetTickCount64 when the connect started */
} NetSock;

/* A connect that is neither answered nor refused: the real stack gave up after its SYN retries; we do after this
 * many milliseconds (PSO_NET_CONNECT_TIMEOUT_MS, default 12000). */
static ULONGLONG connect_timeout_ms(void) {
    const char* e = getenv("PSO_NET_CONNECT_TIMEOUT_MS");
    const long v = e ? atol(e) : 0;
    return v > 0 ? (ULONGLONG)v : 12000ull;
}

static NetSock g_s[NETS_MAX];
static int g_wsa;

static int net_log(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("PSO_NET_LOG");
        v = (e && e[0] && e[0] != '0') ? 1 : 0;
    }
    return v;
}

static void hexdump(const char* tag, const unsigned char* p, int n) {
    int i, m = n < 48 ? n : 48;
    printf("  [net] %s %d bytes:", tag, n);
    for (i = 0; i < m; i++) printf(" %02X", p[i]);
    printf(n > m ? " ...\n" : "\n");
}

static int wsa_up(void) {
#ifdef _WIN32
    if (!g_wsa) {
        WSADATA d;
        if (WSAStartup(MAKEWORD(2, 2), &d) != 0) return 0;
        g_wsa = 1;
    }
#else
    (void)g_wsa;
#endif
    return 1;
}

static int real_create(void) {
    int i;
    if (!wsa_up()) return -1;
    for (i = 0; i < NETS_MAX; i++) {
        if (!g_s[i].in_use) {
            SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            int nodelay = 1;
            if (s == INVALID_SOCKET) return -1;
#ifdef _WIN32
            u_long nb = 1;
            ioctlsocket(s, FIONBIO, &nb);
#else
            fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nodelay, sizeof nodelay);
            g_s[i].s = s;
            g_s[i].in_use = 1;
            g_s[i].state = NETS_STATE_NONE;
            return i;
        }
    }
    return -1;
}

static int real_connect(int h, unsigned ip, unsigned port) {
    struct sockaddr_in a;
    int r;
    if (h < 0 || h >= NETS_MAX || !g_s[h].in_use) return -1;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    a.sin_addr.s_addr = htonl(ip);
    if (net_log())
        printf("  [net] connect socket %d -> %u.%u.%u.%u:%u\n", h, ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255,
               port);
    if (host_mod_testing()) {   /* Mod Testing mode: no network at all (host.c) */
        printf("  [net] connect refused: Mod Testing mode is on\n");
        g_s[h].state = NETS_STATE_ERROR;
        return -1;
    }
    if(!host_mods_online_connect())return -1;
    r = connect(g_s[h].s, (struct sockaddr*)&a, sizeof a);
    if (r == 0) {
        g_s[h].state = NETS_STATE_ESTABLISHED;
        return 0;
    }
    if (net_would_block()) {
        g_s[h].state = NETS_STATE_CONNECTING;
        g_s[h].connect_t0 = GetTickCount64();
        return 0;
    }
    g_s[h].state = NETS_STATE_ERROR;
    return -1;
}

static int real_state(int h) {
    if (h < 0 || h >= NETS_MAX || !g_s[h].in_use) return NETS_STATE_ERROR;
    if (g_s[h].state == NETS_STATE_CONNECTING) {
        fd_set w, e;
        struct timeval tv = {0, 0};
        FD_ZERO(&w);
        FD_ZERO(&e);
        FD_SET(g_s[h].s, &w);
        FD_SET(g_s[h].s, &e);
        if (select((int)g_s[h].s + 1, NULL, &w, &e, &tv) > 0) {
            if (FD_ISSET(g_s[h].s, &e)) {
                g_s[h].state = NETS_STATE_ERROR;
            } else {
                int err = 0;
                net_socklen len = sizeof err;
                getsockopt(g_s[h].s, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
                g_s[h].state = err ? NETS_STATE_ERROR : NETS_STATE_ESTABLISHED;
            }
            if (net_log()) printf("  [net] socket %d %s\n", h, g_s[h].state == NETS_STATE_ESTABLISHED ? "connected" : "connect FAILED");
        } else if (GetTickCount64() - g_s[h].connect_t0 > connect_timeout_ms()) {
            g_s[h].state = NETS_STATE_ERROR;
            printf("  [net] socket %d: connect timed out\n", h);
        }
    }
    return g_s[h].state;
}

static int real_send(int h, const unsigned char* data, int len) {
    int off = 0, stalls = 0;
    if (h < 0 || h >= NETS_MAX || !g_s[h].in_use || g_s[h].state != NETS_STATE_ESTABLISHED) return -1;
    if (net_log()) hexdump("send", data, len);
    while (off < len) {
        int n = (int)send(g_s[h].s, (const char*)data + off, len - off, NET_SEND_FLAGS);
        if (n > 0) {
            off += n;
            stalls = 0;
        } else if (n == SOCKET_ERROR && net_would_block() && stalls < 50) {
            fd_set w;
            struct timeval tv = {0, 100000};
            FD_ZERO(&w);
            FD_SET(g_s[h].s, &w);
            select((int)g_s[h].s + 1, NULL, &w, NULL, &tv);
            stalls++;
        } else {
            g_s[h].state = NETS_STATE_ERROR;
            return -1;
        }
    }
    return 0;
}

static int real_recv(int h, unsigned char* buf, int cap) {
    int n;
    if (h < 0 || h >= NETS_MAX || !g_s[h].in_use) return -1;
    if (g_s[h].state != NETS_STATE_ESTABLISHED) return g_s[h].state == NETS_STATE_ERROR ? -1 : 0;
    n = (int)recv(g_s[h].s, (char*)buf, cap, 0);
    if (n > 0) {
        if (net_log()) hexdump("recv", buf, n);
        return n;
    }
    if (n == 0) {
        g_s[h].state = NETS_STATE_ERROR;           /* orderly close by the peer */
        if (net_log()) printf("  [net] socket %d closed by the peer\n", h);
        return -1;
    }
    if (net_would_block()) return 0;
    g_s[h].state = NETS_STATE_ERROR;
    return -1;
}

static void real_close(int h) {
    if (h < 0 || h >= NETS_MAX || !g_s[h].in_use) return;
    closesocket(g_s[h].s);
    memset(&g_s[h], 0, sizeof g_s[h]);
    if (net_log()) printf("  [net] socket %d closed\n", h);
}

static void real_shutdown_all(void) {
    int i;
    for (i = 0; i < NETS_MAX; i++) real_close(i);
}


/* ---------------------------------------------------------------------------------------------------------
 * record / replay (M3)
 *
 *   PSO_NET_RECORD=<file>   every connect, every byte sent and received and every close, stamped with the frame
 *                           (pad frames since that connection started), written to <file>.
 *   PSO_NET_REPLAY=<file>   no sockets at all: connects succeed at once, sent bytes are compared with the recorded
 *                           ones (differences are reported), received bytes come back at the recorded frames.
 *
 * Lets the protocol ports (and the game's own receive code) be run and A/B-compared offline, with no server.
 * File: "NREC" + u32 version (1), then records { u8 kind, u8 conn, u16 len, u32 rel_frame, u8 data[len] } (big
 * endian) with kind 0 = received, 1 = sent, 2 = peer closed, 3 = connect (data = u32 ip, u16 port).
 * ------------------------------------------------------------------------------------------------------- */
/* Record kinds of the NREC file (the "kind" byte of every record). */
enum {
    NREC_RECV    = 0,   /* bytes received from the server */
    NREC_SENT    = 1,   /* bytes the game sent */
    NREC_CLOSED  = 2,   /* peer closed the connection */
    NREC_CONNECT = 3,   /* connect: data = u32 ip + u16 port */
    NREC_SEED    = 4    /* clip start: outgoing cipher seed + words already sent (replay transport ignores it) */
};
#define NREC_HDR_BYTES 8        /* record header: kind, conn, u16 len, u32 rel_frame */
#define NET_MAX_CONN 64         /* connection ordinals the replay tables hold */
#define NET_INIT_BYTES 76       /* the server's handshake (0x17 / 0x02 packet) that carries the 4-byte cipher seeds */
#define NET_REPLAY_DIFF_BYTES 16    /* how many bytes a sent-bytes difference report prints */

typedef struct {
    unsigned char kind, conn;
    unsigned short len;
    unsigned rel;
    unsigned char* data;
} NetRec;

static FILE* g_rec;
static NetRec* g_play;
static int g_play_n, g_play_pos_in[NET_MAX_CONN], g_play_pos_out[NET_MAX_CONN];
static int g_mode = -1;                     /* 0 live, 1 record, 2 replay */
static unsigned g_frame;
static unsigned g_conn_frame[NETS_MAX];
static int g_conn_of[NETS_MAX];             /* connection ordinal of a handle */
static int g_conn_count;
static int g_virtual_next;
static int g_replay_diffs;
static int g_clip_record, g_clip_restore, g_first_free;
static int g_created[NETS_MAX];
/* Track only handshake + outgoing cipher position; no boot-to-clip traffic retained. */
static unsigned char g_init[NETS_MAX][NET_INIT_BYTES];
static unsigned g_init_n[NETS_MAX],g_sent_words[NETS_MAX];
static void track_recv(int h,const unsigned char* p,int n) {
    if(n<=0 || h<0 || h>=NETS_MAX) return;
    unsigned take=NET_INIT_BYTES-g_init_n[h]; if(take>(unsigned)n) take=n;
    memcpy(g_init[h]+g_init_n[h],p,take);g_init_n[h]+=take;
}

/* Append one record (header + data) to the NREC file, stamped with the frames since the connection started. */
static void rec_write(int kind, int h, const unsigned char* d, int len) {
    unsigned char hdr[NREC_HDR_BYTES];
    const unsigned rel = g_frame - g_conn_frame[h];
    if (!g_rec) return;
    hdr[0] = (unsigned char)kind;
    hdr[1] = (unsigned char)g_conn_of[h];
    hdr[2] = (unsigned char)(len >> 8);
    hdr[3] = (unsigned char)len;
    hdr[4] = (unsigned char)(rel >> 24);
    hdr[5] = (unsigned char)(rel >> 16);
    hdr[6] = (unsigned char)(rel >> 8);
    hdr[7] = (unsigned char)rel;
    fwrite(hdr, 1, NREC_HDR_BYTES, g_rec);
    if (len) fwrite(d, 1, (size_t)len, g_rec);
    fflush(g_rec);
}

static void mode_init(void) {
    const char* rec = getenv("PSO_NET_RECORD");
    const char* rep = getenv("PSO_NET_REPLAY");
    g_mode = 0;
    if (rep && rep[0]) {
        FILE* f = fopen(rep, "rb");
        unsigned char hdr[NREC_HDR_BYTES];
        int cap = 0;
        if (!f || fread(hdr, 1, NREC_HDR_BYTES, f) != NREC_HDR_BYTES || memcmp(hdr, "NREC\0\0\0\1", 8) != 0) {
            printf("  [net] PSO_NET_REPLAY: cannot read %s\n", rep);
            if (f) fclose(f);
            exit(4); /* replay must never fall back to live sockets */
        }
        while (fread(hdr, 1, NREC_HDR_BYTES, f) == NREC_HDR_BYTES) {
            NetRec r;
            r.kind = hdr[0];
            r.conn = hdr[1];
            r.len = (unsigned short)((hdr[2] << 8) | hdr[3]);
            r.rel = ((unsigned)hdr[4] << 24) | ((unsigned)hdr[5] << 16) | ((unsigned)hdr[6] << 8) | hdr[7];
            r.data = (unsigned char*)malloc(r.len ? r.len : 1);
            if(r.conn>=NET_MAX_CONN || r.kind>NREC_SEED || !r.data || (r.len && fread(r.data,1,r.len,f)!=r.len)) {
                fprintf(stderr,"recording: malformed network tape\n");exit(4);
            }
            if (g_play_n == cap) {
                cap = cap ? cap * 2 : 256;
                g_play = (NetRec*)realloc(g_play, (size_t)cap * sizeof(NetRec));
            }
            g_play[g_play_n++] = r;
        }
        fclose(f);
        g_mode = 2;
        /* Opt-in test evidence: capture actual encrypted sends without changing
         * replay traffic. Uses the same NREC record format; receive keys remain
         * in the original recording. Never enabled for ordinary play. */
        const char* sent = getenv("PSO_NET_REPLAY_SENT");
        if (sent && sent[0]) {
            g_rec = fopen(sent, "wbx");  /* refuse to replace existing evidence/input */
            if (!g_rec) {
                fprintf(stderr, "  [net] cannot create replay send capture\n");
                exit(4);
            }
            fwrite("NREC\0\0\0\1", 1, 8, g_rec);
        }
        printf("  [net] replay: %d records from %s (no sockets)\n", g_play_n, rep);
    } else if (rec && rec[0]) {
        g_rec = fopen(rec, "wb");
        if (g_rec) {
            fwrite("NREC\0\0\0\1", 1, 8, g_rec);
            g_mode = 1;
            printf("  [net] recording to %s\n", rec);
        }
    }
}

/* next recorded entry of a connection (index into g_play, -1 if none): received side (kind 0 / 2) or sent side (kind 1), from *pos on */
static int play_next(int conn, int received, int* pos) {
    int i;
    for (i = *pos; i < g_play_n; i++) {
        if (g_play[i].conn != conn) continue;
        if (received ? (g_play[i].kind == NREC_RECV || g_play[i].kind == NREC_CLOSED) : g_play[i].kind == NREC_SENT) return i;
    }
    return -1;
}

/* the host's pad-frame counter; record and replay timestamps are relative to it */
void nets_set_frame(unsigned frame) { g_frame = frame; }

/* new game socket: a real one, or in replay mode a virtual handle (clip restore reuses the first free one) */
int nets_create(void) {
    if (g_mode < 0) mode_init();
    int h;
    if (g_mode==2 && g_clip_restore && g_first_free) {
        for(h=0;h<NETS_MAX;h++) if(!g_created[h]) break;
        if(h==NETS_MAX) return -1;
    } else h=g_mode==2 ? g_virtual_next++ % NETS_MAX : real_create();
    hostgfx_tape_extra('H',&h,sizeof h);
    if(h>=0 && h<NETS_MAX) g_created[h]=1;
    return h;
}

/* start a connection; resets the handshake tracking and numbers the connection for the recording */
int nets_connect(int h, unsigned ip, unsigned port) {
    unsigned char d[6];
    if (g_mode < 0) mode_init();
    if (h >= 0 && h < NETS_MAX) {
        g_init_n[h]=g_sent_words[h]=0;
        memset(g_init[h],0,NET_INIT_BYTES);
        g_conn_frame[h] = g_frame;
        g_conn_of[h] = g_conn_count++;
    }
    d[0] = (unsigned char)(ip >> 24); d[1] = (unsigned char)(ip >> 16); d[2] = (unsigned char)(ip >> 8);
    d[3] = (unsigned char)ip; d[4] = (unsigned char)(port >> 8); d[5] = (unsigned char)port;
    if ((g_mode == 1 || g_clip_record) && h >= 0 && h < NETS_MAX) rec_write(NREC_CONNECT, h, d, 6);
    int rc=g_mode==2 ? 0 : real_connect(h,ip,port);
    hostgfx_tape_extra('C',&rc,sizeof rc);return rc;
}

/* open game sockets (live, recorded or replayed): > 0 while the game is online (Faster COM gate, host.c) */
int nets_open_count(void) {
    int n = 0;
    for (int h = 0; h < NETS_MAX; h++) n += g_created[h] != 0;
    return n;
}

int nets_state(int h) {
    if (g_mode == 2) return (h >= 0 && h < NETS_MAX) ? NETS_STATE_ESTABLISHED : NETS_STATE_ERROR;
    return real_state(h);
}

/* send to the server; in replay mode compare against the recorded sent bytes and report differences */
int nets_send(int h, const unsigned char* data, int len) {
    if(h>=0 && h<NETS_MAX) g_sent_words[h]+=(unsigned)len/4;
    if (g_mode == 1 && h >= 0 && h < NETS_MAX) rec_write(NREC_SENT, h, data, len);
    if (g_mode == 2 && h >= 0 && h < NETS_MAX) {
        rec_write(NREC_SENT, h, data, len);
        const int conn = g_conn_of[h];
        if (getenv("PSO_NET_LOG")) printf("  [net] replay: game sends %d bytes (connection %d, frame %u)\n", len, conn,
                                          g_frame - g_conn_frame[h]);
        const int i = play_next(conn, 0, &g_play_pos_out[conn & (NET_MAX_CONN - 1)]);
        if (i < 0 || g_play[i].len != len || memcmp(g_play[i].data, data, (size_t)len) != 0) {
            g_replay_diffs++;
            printf("  [net] replay: sent bytes differ from the recording (connection %d, %d bytes)%s\n", conn, len,
                   i < 0 ? ": nothing was sent at this point in the recording" : "");
            if (i >= 0) {   /* where: the recorded length, the first differing byte and 16 bytes from there */
                int o = 0;
                const int n = len < g_play[i].len ? len : g_play[i].len;
                while (o < n && g_play[i].data[o] == data[o]) o++;
                printf("  [net]   recorded %d bytes, first difference at +0x%X\n  [net]   recorded:", g_play[i].len, o);
                for (int k = o; k < o + NET_REPLAY_DIFF_BYTES && k < g_play[i].len; k++) printf(" %02X", g_play[i].data[k]);
                printf("\n  [net]   replay:  ");
                for (int k = o; k < o + NET_REPLAY_DIFF_BYTES && k < len; k++) printf(" %02X", data[k]);
                printf("\n");
            }
        }
        if (i >= 0) g_play_pos_out[conn & (NET_MAX_CONN - 1)] = i + 1;
        int rc=0;hostgfx_tape_extra('V',&rc,sizeof rc);return rc;
    }
    int rc=real_send(h,data,len);hostgfx_tape_extra('V',&rc,sizeof rc);return rc;
}

/* receive: >0 bytes, 0 nothing yet, -1 closed or error; replay delivers recorded bytes at their recorded frame */
int nets_recv(int h, unsigned char* buf, int cap) {
    if (g_mode == 2) {
        int conn, i;
        if (h < 0 || h >= NETS_MAX) return -1;
        conn = g_conn_of[h];
        i = play_next(conn, 1, &g_play_pos_in[conn & (NET_MAX_CONN - 1)]);
        if (i < 0 || g_frame - g_conn_frame[h] < g_play[i].rel) return 0;
        if (g_play[i].kind == NREC_CLOSED) {
            if(g_clip_record) rec_write(NREC_CLOSED,h,NULL,0);
            g_play_pos_in[conn & (NET_MAX_CONN - 1)] = i + 1;
            return -1;
        }
        {
            const int n = g_play[i].len < cap ? g_play[i].len : cap;
            memcpy(buf, g_play[i].data, (size_t)n);
            track_recv(h,buf,n);
            if(g_clip_record) rec_write(NREC_RECV,h,buf,n);
            printf("  [net] replay: delivered %d bytes (connection %d, frame %u)\n", n, conn, g_frame - g_conn_frame[h]);
            if (n < g_play[i].len) {             /* bigger than the receive buffer: the rest comes on the next call */
                memmove(g_play[i].data, g_play[i].data + n, (size_t)(g_play[i].len - n));
                g_play[i].len = (unsigned short)(g_play[i].len - n);
            } else {
                g_play_pos_in[conn & (NET_MAX_CONN - 1)] = i + 1;
            }
            return n;
        }
    }
    {
        const int n = real_recv(h, buf, cap);
        track_recv(h,buf,n);
        if (g_mode == 1 && h >= 0 && h < NETS_MAX) {
            if (n > 0) rec_write(NREC_RECV, h, buf, n);
            else if (n < 0) rec_write(NREC_CLOSED, h, NULL, 0);
        }
        return n;
    }
}

/* close one game socket (replay has no real socket to close) */
void nets_close(int h) {
    if(h>=0 && h<NETS_MAX) g_created[h]=0;
    if (g_mode == 2) return;
    real_close(h);
}

void nets_shutdown_all(void) {
    memset(g_created,0,sizeof g_created);
    if (g_mode == 2) {
        printf("  [net] replay: %d difference(s) in the bytes the game sent\n", g_replay_diffs);
        return;
    }
    real_shutdown_all();
}

#include "../../runtime/clip_io.h"
/* No native SOCKET values cross the checkpoint boundary. Existing handles become
 * virtual; unread OS bytes are captured when the live game consumes them later. */
int nets_clip_state(FILE* f,int reading) {
    if(g_mode<0) mode_init();
    if(!clip_section(f,reading,"NCL2",sizeof(g_conn_frame))) return 0;
    if(!reading && g_mode!=2) g_first_free=1;
    CLIP_IO(g_first_free); CLIP_IO(g_frame); CLIP_IO(g_conn_frame); CLIP_IO(g_conn_of); CLIP_IO(g_conn_count);
    CLIP_IO(g_virtual_next); CLIP_IO(g_created); CLIP_IO(g_init); CLIP_IO(g_init_n); CLIP_IO(g_sent_words);
    if(g_conn_count>NET_MAX_CONN || g_conn_count<0) return 0;
    for(int h=0;h<NETS_MAX;h++) if(g_init_n[h]>NET_INIT_BYTES) return 0;
    if(reading) { if(g_mode!=2) return 0;g_clip_restore=1; }
    return 1;
}
int nets_clip_begin(const char* path) {
    if(g_mode<0) mode_init();
    if(g_rec || g_conn_count>NET_MAX_CONN) return 0;
    for(int h=0;h<NETS_MAX;h++) if(g_created[h] && g_init_n[h]>0 && g_init_n[h]<NET_INIT_BYTES) return 0;
    g_rec=fopen(path,"wbx");if(!g_rec) return 0;
    if(fwrite("NREC\0\0\0\1",1,8,g_rec)!=8) { fclose(g_rec);g_rec=NULL;return 0; }
    for(int h=0;h<NETS_MAX;h++) if(g_created[h] && g_init_n[h]==NET_INIT_BYTES) {
        /* NREC kind4: outgoing V3 seed + words already consumed, big endian.
         * Replay transport ignores it; offline comparison uses it to decrypt tails. */
        unsigned char d[8];unsigned seed=(unsigned)g_init[h][72] | (unsigned)g_init[h][73]<<8 |
            (unsigned)g_init[h][74]<<16 | (unsigned)g_init[h][75]<<24;
        if(g_init[h][0]!=2 && g_init[h][0]!=0x17) { fclose(g_rec);g_rec=NULL;return 0; }
        for(int i=0;i<4;i++) { d[i]=(unsigned char)(seed>>(24-i*8));d[i+4]=(unsigned char)(g_sent_words[h]>>(24-i*8)); }
        rec_write(NREC_SEED,h,d,8);
    }
    g_clip_record=1;
    if(g_mode==0) g_mode=1;
    return !ferror(g_rec);
}
void nets_clip_end(void) {
    if(!g_clip_record) return;
    int ok=!ferror(g_rec);if(fclose(g_rec)) ok=0;g_rec=NULL;g_clip_record=0;
    if(g_mode==1) g_mode=0;
    if(!ok) { fprintf(stderr,"recording: network write failed\n");exit(4); }
}
