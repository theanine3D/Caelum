#ifndef PSO_SNAPSHOT_PHASE_H
#define PSO_SNAPSHOT_PHASE_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
/* Optional host scheduling metadata immediately before the existing 24-byte
 * PSOPRF01 footer. Older snapshots have no chunk and start at a batch boundary.
 * Saving at a dispatch boundary must not advance the guest clock or lose the
 * remaining batch phase when the snapshot is resumed. */
static int pso_snapshot_phase_write(FILE* f,uint64_t batch,uint64_t phase) {
    uint64_t words[2]={batch,phase};
    return batch && phase<=batch && fwrite("PSOPHS01",1,8,f)==8 && fwrite(words,sizeof words,1,f)==1;
}
static int pso_snapshot_phase_read(FILE* f,uint64_t* batch,uint64_t* phase) {
    long pos=ftell(f);char tag[8];uint64_t words[2];int ok=1;
    *batch=*phase=0;
    if(pos<0)return 0;
    if(fseek(f,0,SEEK_END)!=0)ok=0;
    else if(ftell(f)>=48 && fseek(f,-48,SEEK_END)==0 && fread(tag,1,8,f)==8 && !memcmp(tag,"PSOPHS01",8)) {
        ok=fread(words,sizeof words,1,f)==1 && words[0] && words[1]<=words[0];
        if(ok){*batch=words[0];*phase=words[1];}
    }
    if(fseek(f,pos,SEEK_SET)!=0)ok=0;
    return ok;
}
#endif
