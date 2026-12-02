/* Checkpoint sidecar I/O: native layout, versioned, size checked; no host pointers. */
#ifndef PSO_CLIP_IO_H
#define PSO_CLIP_IO_H
#include <stdio.h>
#include <stdint.h>
#include <string.h>
static inline int clip_bytes(FILE* f, int read, void* p, size_t n) {
    return !n || (read ? fread(p,1,n,f) : fwrite(p,1,n,f)) == n;
}
static inline int clip_section(FILE* f, int read, const char tag[4], uint32_t size) {
    char t[4]; uint32_t n=size;
    if (read) return clip_bytes(f,1,t,4) && !memcmp(t,tag,4) && clip_bytes(f,1,&n,4) && n==size;
    return clip_bytes(f,0,(void*)tag,4) && clip_bytes(f,0,&n,4);
}
#define CLIP_IO(x) do { if (!clip_bytes(f,reading,(void*)&(x),sizeof(x))) return 0; } while (0)
#endif
