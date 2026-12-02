/* net_dns.c - name resolution for the game's server host names.
 *
 * Order (see net_host.h): PSO_NET_SERVER overrides every name; else PSO_NET_DNS is asked directly over UDP (a
 * small A-record client: private servers usually run their own DNS that points the game's three hard-coded host
 * names at the server); else the system resolver. Names that are already dotted quads resolve to themselves.
 * Blocking, with short timeouts - fine for the connect screen, which animates anyway. */
#include "net_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

static int parse_ipv4(const char* s, unsigned* out) {
    unsigned a, b, c, d;
    char tail;
    if (sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
        return 0;
    *out = (a << 24) | (b << 16) | (c << 8) | d;
    return 1;
}

#ifndef _WIN32
#include <netdb.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define closesocket close
#endif

static int system_resolve(const char* name, unsigned* out) {
    struct addrinfo hints, *res = NULL;
    int r = -1;
#ifdef _WIN32
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
#endif
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(name, NULL, &hints, &res) == 0 && res) {
        *out = ntohl(((struct sockaddr_in*)res->ai_addr)->sin_addr.s_addr);
        r = 0;
    }
    if (res) freeaddrinfo(res);
    return r;
}

/* one A-record query to `dns`; 0 = answered (ip set), -1 = no answer / no A record */
static int udp_resolve(const char* name, unsigned dns_ip, unsigned* out) {
    unsigned char q[300], a[600];
    int n = 0, i, attempt, len;
    SOCKET s;
    struct sockaddr_in to;
#ifdef _WIN32
    DWORD tmo = 1500;                          /* receive timeout: milliseconds on Windows */
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
#else
    struct timeval tmo = {1, 500000};          /* ... a timeval elsewhere */
#endif
    memset(q, 0, sizeof q);
    q[0] = 0x50; q[1] = 0x53;                  /* id "PS" */
    q[2] = 0x01;                               /* recursion desired */
    q[5] = 1;                                  /* one question */
    n = 12;
    {
        const char* p = name;
        while (*p) {
            const char* dot = strchr(p, '.');
            int l = dot ? (int)(dot - p) : (int)strlen(p);
            if (l <= 0 || l > 63 || n + l + 6 > (int)sizeof q) return -1;
            q[n++] = (unsigned char)l;
            memcpy(q + n, p, (size_t)l);
            n += l;
            p += l + (dot ? 1 : 0);
        }
    }
    q[n++] = 0;
    q[n++] = 0; q[n++] = 1;                    /* QTYPE A */
    q[n++] = 0; q[n++] = 1;                    /* QCLASS IN */
    s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return -1;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tmo, sizeof tmo);
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    to.sin_addr.s_addr = htonl(dns_ip);
    for (attempt = 0; attempt < 3; attempt++) {
        sendto(s, (const char*)q, n, 0, (struct sockaddr*)&to, sizeof to);
        len = (int)recv(s, (char*)a, sizeof a, 0);
        if (len >= 12 && a[0] == 0x50 && a[1] == 0x53 && (a[3] & 0x0F) == 0) {
            int qd = (a[4] << 8) | a[5], an = (a[6] << 8) | a[7], pos = 12;
            for (i = 0; i < qd && pos < len; i++) {              /* skip the questions */
                while (pos < len && a[pos]) pos += (a[pos] & 0xC0) == 0xC0 ? 1 : a[pos] + 1;
                pos += 1 + 4;
            }
            for (i = 0; i < an && pos + 12 <= len; i++) {
                int type, rdlen;
                while (pos < len && a[pos]) {                    /* owner name: labels or a pointer */
                    if ((a[pos] & 0xC0) == 0xC0) { pos++; break; }
                    pos += a[pos] + 1;
                }
                pos++;
                type = (a[pos] << 8) | a[pos + 1];
                rdlen = (a[pos + 8] << 8) | a[pos + 9];
                pos += 10;
                if (type == 1 && rdlen == 4 && pos + 4 <= len) {
                    *out = ((unsigned)a[pos] << 24) | ((unsigned)a[pos + 1] << 16) | ((unsigned)a[pos + 2] << 8) | a[pos + 3];
                    closesocket(s);
                    return 0;
                }
                pos += rdlen;
            }
            break;                                               /* an answer without an A record */
        }
    }
    closesocket(s);
    return -1;
}


int host_mod_testing(void);   /* runtime/host.c: Mod Testing mode, no network at all */

int netdns_resolve(const char* name, unsigned* ip) {
    if (host_mod_testing()) { printf("  [net] name lookup refused: Mod Testing mode is on\n"); return -1; }
    const char* server = getenv("PSO_NET_SERVER");
    const char* dns = getenv("PSO_NET_DNS");
    unsigned dns_ip;
    int r = -1;
    const char* via = "system";
    const char* target = name;
    if (getenv("PSO_NET_REPLAY") && getenv("PSO_NET_REPLAY")[0]) {
        *ip = 0x7F000001u;                     /* replaying a recording: no network is touched at all */
        printf("  [net] resolve %s -> replay (127.0.0.1)\n", name);
        return 0;
    }
    if (server && server[0]) {
        target = server;                       /* the launcher's server address wins over every game host name */
        via = "server override";
    }
    if (parse_ipv4(target, ip)) {
        r = 0;
    } else if (!(server && server[0]) && dns && dns[0] && parse_ipv4(dns, &dns_ip)) {
        via = "DNS server";
        r = udp_resolve(target, dns_ip, ip);
    } else {
        r = system_resolve(target, ip);
    }
    printf("  [net] resolve %s -> %s (%s", name, r == 0 ? "ok" : "FAILED", via);
    if (r == 0) printf(": %u.%u.%u.%u", *ip >> 24, (*ip >> 16) & 255, (*ip >> 8) & 255, *ip & 255);
    printf(")\n");
    return r;
}
