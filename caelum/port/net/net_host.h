/* net_host.h - the port's network transport (BSD sockets / Winsock) behind the game's AVE-TCP calls.
 *
 * The game talks to its TCP/IP stack (AVE-TCP) through 12 entry points; net_ave.c stands in for them with the
 * functions of net_socket.c (sockets) and net_dns.c (name resolution). See pso_ep3_network_port_plan.md. */
#ifndef PSO_NET_HOST_H
#define PSO_NET_HOST_H

#include <stdbool.h>
#include "core/cpu.h"

/* ---- net_socket.c: host sockets, handles 0..NETS_MAX-1 (the game's AVE socket handles) ---- */
#define NETS_MAX 48
#define NETS_STATE_NONE 0         /* free / closed */
#define NETS_STATE_CONNECTING 2
#define NETS_STATE_ESTABLISHED 4  /* the game waits for >= 4 */
#define NETS_STATE_ERROR (-1)

int nets_create(void);                                   /* handle, or -1 */
int nets_connect(int h, unsigned ip_host_order, unsigned port);   /* starts a non-blocking connect; 0 or -1 */
int nets_state(int h);                                   /* NETS_STATE_* */
int nets_send(int h, const unsigned char* data, int len);/* 0 = all sent, -1 = error */
int nets_recv(int h, unsigned char* buf, int cap);       /* >0 bytes, 0 nothing yet, -1 closed / error */
void nets_close(int h);
int nets_open_count(void);                               /* open game sockets; > 0 while online */
void nets_shutdown_all(void);
void nets_set_frame(unsigned frame);                     /* pad frame counter, for record / replay stamps */

/* ---- net_dns.c ---- */
/* Resolves a host name to an IPv4 address (host byte order, a.b.c.d = 0xAABBCCDD). The answer follows the
 * launcher's settings: PSO_NET_SERVER (every name -> that server), else PSO_NET_DNS (UDP query to that DNS
 * server), else the system resolver. 0 = ok, -1 = not found / failed. */
int netdns_resolve(const char* name, unsigned* ip_host_order);

/* ---- net_ave.c ---- */
bool net_host_call(CPUState* ctx, u32 address);          /* the AVE / link-layer stand-ins: true = handled */
void net_pump(CPUState* ctx);                            /* once per pad frame: deliver received data */

#endif
