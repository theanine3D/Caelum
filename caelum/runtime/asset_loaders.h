/* Expanded-memory loader audit, PAL execution addresses. Shared by host dispatch
 * and generated entries; original stream, chunk, skinning and callback readers
 * still consume the files. All persistent buffer/slot ownership is guest data. */
#ifndef CAELUM_ASSET_LOADERS_H
#define CAELUM_ASSET_LOADERS_H
#include "asset_loader_buffers.h"
u32 host_asset_player_budget(CPUState*,u32);
void port_Bml_LoadExec(CPUState*);
void port_TBinModel_LoadByName(CPUState*);
extern int port_bml_ignore_flag9;   /* port/sys/zz_modkit_loaders.c: a synchronous load reads header +9 as 0 */
static u32 asset_loader_be(const u8* p) { return read_be32(p); }
static int asset_loader_name(CPUState* c,u32 ptr,char name[256]) {
    for (u32 n=0;n<256;n++) {
        if (!asset_loader_range(c,ptr+n,1)) return 0;
        name[n]=(char)mem_read8(c,ptr+n);
        if (!name[n]) return n!=0;
    }
    return 0;
}
static u32 asset_loader_file(CPUState* c,u32 name,u32* offset) {
    char text[256];u32 off=0,size=0;
    if (!asset_loader_name(c,name,text) || !host_disc_lookup(c,text,&off,&size)) return 0;
    if (size>ASSET_FILE_LIMIT) return 0xFFFFFFFFu; /* present but unsafe; never run the unchecked reader */
    if (offset) *offset=off;
    return size;
}
typedef struct {u32 off,size,models,motions,async,read,decoded,header;int valid;} AssetBmlPlan;
/* Validate every consumed compressed stream before any original unbounded PRS
 * reader runs. Plans contain sizes only and can be rebuilt after restoration. */
static int asset_bml_plan(CPUState* c,u32 name,u32 models,u32 motions,int async,AssetBmlPlan* out) {
    u32 off=0,size=asset_loader_file(c,name,&off);
    if (!size) return 0; /* original missing-file handling */
    AssetBmlPlan plan={off,size,models,motions,(u32)async,0,0,0,0};
    u8* data=NULL;
    if (models>2000 || motions>2000 || models+motions>2000 || size<64 || size>ASSET_FILE_LIMIT) goto done;
    plan.header=((models+motions+1)*64+2047)&~2047u;
    if (plan.header>size) goto done;
    data=(u8*)malloc(size);
    if (!data || !host_disc_read(off,data,size)) goto done;
    const int compressed=data[8]=='P';
    const int embedded=data[9] && !(port_bml_ignore_flag9 && !async);   /* see port_bml_ignore_flag9 */
    const u32 step=async || !embedded?2048:32;
    u32 pos=plan.header;
    for (u32 i=0;i<models+motions;i++) {
        const u8* entry=data+64+i*64;
        if (async && i<models) {
            char texture[37];memcpy(texture,entry,32);texture[32]=0;
            char* dot=strrchr(texture,'.');if (dot) *dot=0;
            strcat(texture,".gvm");u32 texoff=0,texsize=0;
            if (host_disc_lookup(c,texture,&texoff,&texsize)) {
                if (texsize>ASSET_FILE_LIMIT) goto done;
                const u32 rounded=(texsize+2047)&~2047u;
                if (plan.read<rounded) plan.read=rounded;
            }
        }
        for (unsigned part=0;part<2;part++) {
            if (part && (async || !embedded || i>=models)) continue;
            const u32 stored=asset_loader_be(entry+(part?0x2C:0x20));
            const u32 declared=asset_loader_be(entry+(part?0x30:0x28));
            if (part && !stored) continue;
            if (!stored || stored>ASSET_FILE_LIMIT || pos>size || stored>size-pos) goto done;
            int decoded=(int)stored;
            if (part || compressed) decoded=pso_prs_decompress(data+pos,stored,NULL,ASSET_FILE_LIMIT,NULL);
            if (decoded<=0 || (async && compressed && (u32)decoded>declared)) goto done;
            if (plan.decoded<(u32)decoded) plan.decoded=(u32)decoded;
            if (async && declared>plan.decoded) plan.decoded=declared;
            const u32 rounded=(stored+2047)&~2047u;
            if (plan.read<rounded) plan.read=rounded;
            pos=(pos+stored+step-1)&~(step-1);
        }
    }
    if (async) plan.decoded=0;else plan.read=0; /* native sync reads use their own actual-sized blocks */
    plan.valid=1;
done:
    free(data);*out=plan;return plan.valid?1:-1;
}
static int asset_loader_bml_buffers(CPUState* c,const AssetBmlPlan* p) {
    return asset_loader_grow(c,ASSET_SD(0x5DD8),p->header,0x4000) &&
           (!p->decoded || asset_loader_grow(c,ASSET_SD(0x5ED0),p->decoded,0x80000)) &&
           (!p->read || asset_loader_grow(c,ASSET_SD(0x5DE4),p->read,0x37000));
}
/* Player part arenas: one independently sized slot per kind, no relocation of
 * already loaded parts when another part is appended. Size is the worst complete
 * body/head/hair/cap combination in the active disc+pack view. */
static u32 asset_player_slot(CPUState* c,u32 kind,int reset) {
    if (kind>=12 || !mem_read32(c,ASSET_SD(0x4EF0)) || (kind>=4 && !mem_read32(c,ASSET_SD(0x4EEC)))) return 0;
    u32 table=asset_loader_table(c,8,12*12);
    if (!table) return 0;
    const u32 cell=table+kind*12;
    u32 ptr=mem_read32(c,cell),cap=asset_memory_capacity(c,ptr);
    if (reset || !ptr) {
        u32 budget=mem_read32(c,cell+8);
        if (!budget) budget=host_asset_player_budget(c,0xFFFFFFFFu);
        if (!budget || budget>ASSET_FILE_LIMIT) return 0;
        if (cap<budget) {
            u32 next=asset_memory_alloc(c,budget,CAELUM_ASSET_SYSTEM);
            if (!next) return 0;
            if (ptr) asset_memory_free(c,ptr,CAELUM_ASSET_SYSTEM);
            ptr=next;mem_write32(c,cell,ptr);
            if (getenv("PSO_LOG_ASSET")) fprintf(stderr,"  [asset] player slot %u: %u bytes at %08X\n",kind,budget,ptr);
        }
        mem_write32(c,cell+4,0);
    }
    return cell;
}
#define ASSET_ITEM_MAGIC 0x4944594Eu /* IDYN */
static u32 asset_item_table(CPUState* c,int create) {
    u32 table=mem_read32(c,ASSET_SD(0x5AA4));
    if (asset_memory_capacity(c,table)>=128 && mem_read32(c,table)==ASSET_ITEM_MAGIC) return table;
    if (!create || !table) return 0;
    u32 next=asset_memory_alloc(c,128,CAELUM_ASSET_SYSTEM);
    if (!next) return 0;
    memset(c->ram+next-GC_RAM_BASE,0,128);mem_write32(c,next,ASSET_ITEM_MAGIC);
    /* Retain old slots while equipped models from an old save can refer to them. */
    mem_write32(c,next+8,table);mem_write32(c,ASSET_SD(0x5AA4),next);
    return next;
}
static void asset_loader_release(CPUState* c,u32 ptr) {
    const u32 table=asset_item_table(c,0);
    if (table && ptr==table) {
        for (u32 i=0;i<12;i++) {
            u32 block=mem_read32(c,table+32+i*8);
            if (block) asset_memory_free(c,block,CAELUM_ASSET_SYSTEM);
        }
        u32 old=mem_read32(c,table+8);
        if (old) {
            if (asset_memory_contains(c,old)) asset_memory_free(c,old,CAELUM_ASSET_SYSTEM);
            else {const u32 a[]={old};host_guest_call(c,0x8002C674u,1,a);}
        }
        mem_write32(c,table,0); /* prevent a second teardown */
    }
    const u32 players=mem_read32(c,CAELUM_ASSET_BASE+8);
    if (players && asset_memory_capacity(c,players)>=144) {
        const u32 a=mem_read32(c,ASSET_SD(0x4EF0)),b=mem_read32(c,ASSET_SD(0x4EEC));
        if (ptr && (ptr==a || ptr==b)) for (u32 k=ptr==a?0:4;k<(ptr==a?4:12);k++) {
            u32 cell=players+k*12,block=mem_read32(c,cell);
            if (block) asset_memory_free(c,block,CAELUM_ASSET_SYSTEM);
            mem_write32(c,cell,0);mem_write32(c,cell+4,0);mem_write32(c,cell+8,0);
        }
    }
}
/* Expanded buffers are a preparation hook: false means run the original reader
 * with its arguments preserved (apart from an explicitly replaced buffer). */
static bool asset_loaders_call(CPUState* c,u32 address) {
    if (!asset_memory_available(c)) return false;
    const u32 ret=c->lr&~3u;
    u32 args[8];memcpy(args,c->gpr+3,sizeof args);
    if (address==0x8002C674u || address==0x8038CFECu) {
        asset_loader_release(c,args[0]);memcpy(c->gpr+3,args,sizeof args);return false;
    }
    if (address==0x80185A60u) {
        /* Reset of a character request knows the class before GetSlotBuffer.
         * A large class must not reserve that class's budget for every player. */
        const u32 kind=mem_read32(c,args[0]+64);
        if (kind<12) {
            const u32 a[]={mem_read32(c,args[0]+56)};
            const u32 cls=host_guest_call(c,0x80186CDCu,1,a);
            const u32 table=asset_loader_table(c,8,144);
            if (table) mem_write32(c,table+kind*12+8,host_asset_player_budget(c,cls));
        }
        memcpy(c->gpr+3,args,sizeof args);return false;
    }
    if (address==0x80185F64u || address==0x80185F40u || address==0x80185E54u) {
        u32 cell=asset_player_slot(c,args[0],address==0x80185F64u),result=0;
        if (cell) {
            const u32 base=mem_read32(c,cell),used=mem_read32(c,cell+4),capacity=asset_memory_capacity(c,base);
            const u32 need=address==0x80185E54u?args[1]:0;
            if (need<=ASSET_FILE_LIMIT && used<=capacity && need<=capacity-used && ((need+31)&~31u)<=capacity-used) {
                const u32 next=used+((need+31)&~31u);mem_write32(c,cell+4,next);result=base+next;
                mem_write32(c,(args[0]<4?0x804ACAF0u:0x804ACB00u)+(args[0]<4?args[0]:args[0]-4)*4,result);
            }
        }
        c->gpr[3]=result;c->pc=ret;return true;
    }
    if ((address==0x8001C990u && (args[1]&1)) || (address==0x8001BA20u && mem_read32(c,args[0]+0x10)==0)) {
        const int async=address==0x8001BA20u;
        AssetBmlPlan plan;
        const u32 models=async?mem_read32(c,args[0]+0x438):(u32)(s32)(s16)mem_read16(c,args[2]+12);
        const u32 motions=async?mem_read32(c,args[0]+0x43C):(u32)(s32)(s16)mem_read16(c,args[2]+14);
        const u32 name=async?args[1]:mem_read32(c,args[2]);
        const int found=asset_bml_plan(c,name,models,motions,async,&plan);
        if (found<0 || (found>0 && !asset_loader_bml_buffers(c,&plan))) {
            fprintf(stderr,"  [mods] model archive cannot be loaded safely (invalid data or insufficient asset memory)\n");
            if (!async) {
                const u32 a[]={args[0]};host_guest_call(c,0x8001C958u,1,a);
                mem_write32(c,args[0],args[1]|0x400);c->gpr[3]=args[0];
            } else {mem_write32(c,args[0]+0x10,11);c->gpr[3]=0xFFFFFFFFu;}
            c->pc=ret;return true;
        }
        memcpy(c->gpr+3,args,sizeof args);
        if (async) {port_Bml_LoadExec(c);c->pc=ret;return true;}
        if (port_bml_ignore_flag9) {port_TBinModel_LoadByName(c);c->pc=ret;return true;}   /* the native reader honours +9 */
        return false;
    }
    if (address==0x8001BA20u) {
        /* The same proven native reader with a capacity-aware loose-texture
         * branch. Always dispatch it here, including with readable ports OFF. */
        port_Bml_LoadExec(c);c->pc=ret;return true;
    }
    if (address==0x8001CF94u) {
        u32 largest=1;
        /* Reserve the full temporary read before async callbacks capture it. */
        for (unsigned group=0;group<2;group++) for (u32 i=0;i<128;i++) {
            const u32 at=args[2+group]+4*i;
            if (!asset_loader_range(c,at,4)) break;
            const u32 name=mem_read32(c,at);if (!name) break;
            u32 size=asset_loader_file(c,name,NULL);if (size>largest) largest=size;
            if (!group) {
                char text[256];u32 off=0,tex=0;
                if (asset_loader_name(c,name,text)) {
                    char* dot=strrchr(text,'.');if (dot) *dot=0;
                    if (strlen(text)<251) {strcat(text,".gvm");if (host_disc_lookup(c,text,&off,&tex) && tex>largest) largest=tex;}
                }
            }
        }
        if (largest>ASSET_FILE_LIMIT || !asset_loader_grow(c,ASSET_SD(0x5DE4),(largest+2047)&~2047u,0x37000)) {
            const u32 a[]={args[0]};host_guest_call(c,0x8001C958u,1,a);mem_write32(c,args[0],args[1]|0x400);
            c->gpr[3]=args[0];c->pc=ret;return true;
        }
        memcpy(c->gpr+3,args,sizeof args);return false;
    }
    if (address==0x8001B90Cu) {
        /* The original reads <name>.gvm into the shared read buffer (r13-0x5DE4) with gsSctLoadFile
         * and uploads it: flag 1 when the read gave bytes, 2 when it didn't. Its callers already own
         * that buffer (TBinModel_CtorLoadLists holds it as "TBinModel NORMAL"), so the read must not
         * ask TmpBuf_Alloc for it again: psoLoadTexturePvmFile did, got 0 for every bank up to
         * 0x37000 bytes and left the texture list empty (the garbled sky of a large custom lobby).
         * Here the buffer only grows when the bank is bigger; when it is owned and too small, a
         * private block takes the read. */
        const u32 sp=port_frame_enter(c,0x130);
        guest_call(c,0x8008C4C4u,sp+8,args[1],0x80587340u-0x7E90u);   /* Filename_ReplaceExt */
        const u32 size=asset_loader_file(c,sp+8,NULL);
        s32 result=-1;
        if (size && size<=ASSET_FILE_LIMIT) {
            const u32 need=(size+2047)&~2047u;
            u32 buffer=asset_loader_grow(c,ASSET_SD(0x5DE4),need,0x37000),own=0;
            if (!buffer) buffer=own=asset_memory_alloc(c,need,CAELUM_ASSET_SYSTEM);
            if (buffer) {
                result=(s32)guest_call(c,0x800592BCu,sp+8,buffer);         /* gsSctLoadFile */
                const u32 slot=mem_read32(c,args[0]+0x430)+args[2]*16;
                if (result>0) guest_call(c,0x8038C7E0u,buffer,mem_read32(c,slot+12));   /* Gvr_UploadToGX */
                if (own) asset_memory_free(c,own,CAELUM_ASSET_SYSTEM);
            }
        }
        const u32 slot=mem_read32(c,args[0]+0x430)+args[2]*16;
        mem_write32(c,slot,mem_read32(c,slot)|(result>0?1:2));
        if (result<=0) fprintf(stderr,"  [mods] model textures not loaded (bank missing or no memory)\n");
        port_frame_leave(c,0x130);
        c->pc=ret;return true;
    }
    if (address==0x8001C70Cu || address==0x8001C630u) {
        u32 size=asset_loader_file(c,args[1],NULL);
        if (size && !asset_loader_grow(c,ASSET_SD(0x5DE4),(size+2047)&~2047u,0x37000)) {c->gpr[3]=0;c->pc=ret;return true;}
        memcpy(c->gpr+3,args,sizeof args);return false;
    }
    if (address==0x8006A908u) {
        const u32 table=asset_item_table(c,1);
        if (table) {
            const u32 index=(args[1]-table)/0x2C00u;
            if (args[1]>=table && (args[1]-table)%0x2C00u==0 && index<12) c->gpr[4]=table+32+index*8;
        }
        return false;
    }
    if (address==0x8006B254u && args[1]==mem_read32(c,ASSET_SD(0x5AB4))) {
        const u64 bytes=(u64)mem_read32(c,args[0]+12)*2048;
        const u32 table=asset_item_table(c,1);
        u32 buffer=bytes && bytes<=ASSET_FILE_LIMIT?asset_loader_grow(c,ASSET_SD(0x5AB4),(u32)bytes,0x6000):0;
        memcpy(c->gpr+3,args,sizeof args);
        if (!buffer) {item_fail_loader(c,args[0]);c->pc=ret;return true;}
        if (table) mem_write32(c,table+12,(u32)bytes);
        c->gpr[4]=buffer;return false;
    }
    if (address==0x8006A978u || address==0x8006ABD4u) {
        if (mem_read32(c,ASSET_SD(0x5DDC))!=1) return false;
        const u32 table=asset_item_table(c,1),src=mem_read32(c,ASSET_SD(0x5AB4));
        u32 cap=asset_memory_capacity(c,src);
        if (!cap) {
            cap=0x6000;
            const u32 old=table?mem_read32(c,table+8):0;
            if (asset_loader_range(c,old,32) && mem_read32(c,old)==ITEM_MAGIC0 && mem_read32(c,old+4)==ITEM_MAGIC1) {
                const u32 legacy=mem_read32(c,old+12);
                if (legacy>=cap && legacy<=0x40000) cap=legacy;
            }
        }
        u32 bytes=table?mem_read32(c,table+12):0;if (!bytes || bytes>cap) bytes=cap;
        const int n=asset_loader_range(c,src,bytes)?pso_prs_decompress(c->ram+src-GC_RAM_BASE,bytes,NULL,ASSET_FILE_LIMIT,NULL):-1;
        u32 tmp=n>0?asset_loader_grow(c,ASSET_SD(0x5DE4),(u32)n,0x37000):0;
        if (!tmp || !table) goto item_failed;
        if (address==0x8006A978u) {
            const u32 dst=mem_read32(c,args[0]+0x24);
            u32 cell=0;
            if (dst>=table+32 && dst<table+128 && (dst-table-32)%8==0) cell=dst;
            else {
                u32 old=mem_read32(c,table+8),base=old,stride=0x2C00;
                if (asset_loader_range(c,old,32) && mem_read32(c,old)==0x4341454C && mem_read32(c,old+4)==0x49424947) {
                    base+=32;stride=mem_read32(c,old+8);
                }
                if (stride && dst>=base && (dst-base)%stride==0 && (dst-base)/stride<12) cell=table+32+(dst-base)/stride*8;
            }
            if (!cell) for (u32 k=0;k<12;k++) {
                const u32 candidate=table+32+k*8;
                if (mem_read32(c,candidate)==dst && asset_memory_capacity(c,dst)) {cell=candidate;break;}
            }
            /* Cross-chunk dispatch and the generated entry can both prepare the
             * same call. An already assigned live destination is valid too. */
            if (!cell || pso_prs_decompress(c->ram+src-GC_RAM_BASE,bytes,c->ram+tmp-GC_RAM_BASE,(u32)n,NULL)!=n) goto item_failed;
            const s64 need=item_slot_bytes(c->ram+tmp-GC_RAM_BASE,(u32)n);
            if (need<=0 || need>ASSET_FILE_LIMIT || !asset_loader_grow(c,cell,(u32)need,0)) goto item_failed;
            mem_write32(c,args[0]+0x24,mem_read32(c,cell));
        }
        memcpy(c->gpr+3,args,sizeof args);return false;
item_failed:
        fprintf(stderr,"  [mods] item cannot be loaded safely (invalid data or insufficient asset memory)\n");
        item_fail_loader(c,args[0]);c->pc=ret;return true;
    }
    return false;
}
#endif
