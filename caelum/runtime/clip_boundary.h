#ifndef PSO_CLIP_BOUNDARY_H
#define PSO_CLIP_BOUNDARY_H
#include <stddef.h>
/* A checkpoint can repeat pending register assignments after its GPU prologue:
 * they are idempotent. Lupus Silva 2 leaves fog BP assignments after each frame.
 * Never admit geometry, display lists, trigger registers or incomplete commands. */
static int pso_clip_fifo_boundary(const unsigned char* fifo,size_t size,size_t parsed,unsigned mask) {
    if(size!=parsed || mask!=0xFFFFFFu) return 0;
    size_t at=0;
    while(at<size) {
        unsigned op=fifo[at];size_t bytes;
        if(op==0) bytes=1;
        else if(op==0x08) bytes=6; /* CP register */
        else if(op==0x10) { /* XF register range */
            if(size-at<5) return 0;
            bytes=5+4*((((unsigned)fifo[at+1]<<8)|fifo[at+2])+1);
        } else if(op==0x61) {
            if(size-at<5) return 0;
            unsigned reg=fifo[at+1];
            if(reg==0x0F || (reg>=0x45 && reg<=0x48) || reg==0x52 ||
               reg==0x63 || (reg>=0x65 && reg<=0x67) || reg==0xFE) return 0;
            bytes=5;
        } else return 0;
        if(bytes>size-at) return 0;
        at+=bytes;
    }
    return 1;
}
#endif
