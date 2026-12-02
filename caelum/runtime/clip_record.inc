/* Included by main.c after snapshot_write/read. All state transitions happen on the
 * guest thread at safe dispatch boundaries after a complete pad/render frame. A complete manifest is published only on Stop.
 * Capturing does not close/reconnect a live server connection. */
#include "clip.h"
#include "clip_io.h"
#include "host_audio.h"
#include "host_movie.h"
#include "../port/net/net_host.h"
#ifdef _WIN32
#include <direct.h>
#endif
#include <errno.h>
#include "clip_name.h"
#include "launcher_os.h"
static int clip_active;
static unsigned clip_segment_index;
static unsigned long long clip_segment_ms,clip_segment_frames,clip_export_end;
static unsigned long long clip_segment_started;
static int clip_export_done;
static u32* clip_count_base;
static void clip_count_begin(void) {
    if(!fn_count_path) return;
    if(!clip_count_base) clip_count_base=calloc(PC_SLOTS,sizeof(u32));
    if(!clip_count_base) { fprintf(stderr,"recording: cannot allocate coverage counters\n");exit(4); }
    for(u32 i=0;i<PC_SLOTS;i++) clip_count_base[i]=pc_hist[i].count;
}
static int clip_export_finished(void) { return clip_export_done; }
static char clip_dir[1024];
static void clip_count_end(void) {
    if(!clip_count_base) return;
    char path[1100];snprintf(path,sizeof path,"%s/fn.txt",clip_dir);
    FILE* f=fopen(path,"wbx");if(!f) { fprintf(stderr,"recording: cannot create coverage report\n");exit(4); }
    for(u32 i=0;i<PC_SLOTS;i++) {
        u32 delta=pc_hist[i].count-clip_count_base[i];
        if(delta) fprintf(f,"%08X %u\n",pc_hist[i].pc,delta);
    }
    if(ferror(f) || fclose(f)) { fprintf(stderr,"recording: coverage write failed\n");exit(4); }
}
static unsigned long long clip_start_frame,clip_last_frame,clip_start_batch,clip_last_batch,clip_start_block,clip_last_block;
static int clip_sidecar(FILE* f,int reading,CPUState* cpu,const char* dir) {
    if(!clip_section(f,reading,"CLP6",sizeof(CPUState))) return 0;
    CLIP_IO(clip_dispatch_phase);
    /* each part in order; a failed restore names the part (2026-11-22: charsave would not replay, cause unknown) */
    const char* part=NULL;
    if(!host_clip_state(f,reading,cpu)) part="host";
    else if(!hostgfx_clip_state(f,reading)) part="gfx/pad";
    else if(!nets_clip_state(f,reading)) part="net replay";
    else if(!net_ave_clip_state(f,reading)) part="net ave";
    else if(!pc_typing_clip_state(f,reading)) part="typing";
    else if(!host_audio_clip_state(f,reading,cpu)) part="audio";
    else if(!host_card_clip_state(f,reading,dir)) part="memory card";
    if(part) printf("pso_recomp: [recording] host state part '%s' %s\n",part,reading ? "could not be restored" : "could not be saved");
    return part==NULL;
}
static void clip_finish(void) {
    if(!clip_active) return;
    clip_active=0;
    hostgfx_timing_options_latch(0);
    clip_count_end();
    nets_clip_end();
    int ok=hostgfx_clip_end();
    char path[1100];snprintf(path,sizeof path,"%s/manifest.json",clip_dir);
    if(clip_last_frame<=clip_start_frame) ok=0;
    FILE* f=ok ? fopen(path,"wbx") : NULL;
    if(f) {
        int n=fprintf(f,"{\n  \"version\": 1,\n  \"complete\": true,\n  \"start_frame\": %llu,\n  \"end_frame\": %llu,\n  \"start_batch\": %llu,\n  \"end_batch\": %llu,\n  \"start_block\": %llu,\n  \"end_block\": %llu,\n  \"source\": %u,\n  \"audio\": %d\n}\n",
            clip_start_frame,clip_last_frame,clip_start_batch,clip_last_batch,clip_start_block,clip_last_block,pso_canonical_profile()->region,host_audio_on());
        if(n<0 || fclose(f)) ok=0;
    } else ok=0;
    char status[1200];snprintf(status,sizeof status,"%s: %s",ok ? "Saved" : "Recording failed",clip_dir);
    hostgfx_clip_status(ok ? 0 : -1,status);
    printf("pso_recomp: [recording] %s (%llu pad frames)\n",status,clip_last_frame-clip_start_frame);
    fflush(stdout);
}
/* An interrupted frame cannot be published as a complete checkpoint recording.
 * Stop Recording is the commit operation; closing/crashing leaves inspectable files. */
static void clip_abandon(void) {
    if(!clip_active) return;
    clip_active=0;hostgfx_timing_options_latch(0);nets_clip_end();hostgfx_clip_end();
    printf("pso_recomp: [recording] incomplete capture retained: %s (use Stop Recording to finalize)\n",clip_dir);
}
static int clip_make_dir(void) {
    char requested[256]={0},name[CLIP_NAME_MAX+1];
    hostgfx_clip_name(requested,sizeof requested);
    const char* scripted=getenv("PSO_CLIP_NAME");
    char segment_name[81];
    if(clip_segment_index) {
        snprintf(segment_name,sizeof segment_name,"segment_%03u",clip_segment_index);
        scripted=segment_name;
    }
    const char* error=clip_name_check(scripted ? scripted : requested,name);
    if(error) { hostgfx_clip_status(-1,error);return -1; }
    char base[900];const char* override=getenv("PSO_RECORD_DIR");
    if(override && override[0]) snprintf(base,sizeof base,"%s",override);
    else {
        los_exe_path(base,sizeof base-32);size_t n=strlen(base);
        if(!n || n>=sizeof base-32) return 0;
        char* slash=strrchr(base,LOS_SEP);if(!slash) return 0;
        strcpy(slash+1,"recordings");
    }
    if(_mkdir(base) && !los_file_exists(base)) return 0;
    struct { int wYear,wMonth,wDay,wHour,wMinute,wSecond; } t;
    los_local_time(&t.wYear,&t.wMonth,&t.wDay,&t.wHour,&t.wMinute,&t.wSecond);
    for(int i=0;i<1000;i++) {
        if(name[0]) {
            if(i) snprintf(clip_dir,sizeof clip_dir,"%s/%s (%d)",base,name,i+1);
            else snprintf(clip_dir,sizeof clip_dir,"%s/%s",base,name);
        } else snprintf(clip_dir,sizeof clip_dir,"%s/clip_%04u%02u%02u_%02u%02u%02u_%03d",base,
            t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,i);
        if(!_mkdir(clip_dir)) return 1;
        if(errno!=EEXIST) return 0;
    }
    return 0;
}
static int clip_copy_settings(void) {
    char ini[1024],to[1100];los_exe_path(ini,sizeof ini-32);size_t n=strlen(ini);
    if(!n || n>=sizeof ini-32) return 0;
    char* slash=strrchr(ini,LOS_SEP);if(!slash) return 0;strcpy(slash+1,"caelum.ini");
    snprintf(to,sizeof to,"%s/caelum.ini",clip_dir);
    if(los_file_exists(to) || !los_copy_file(ini,to)) return 0;
    /* Freeze the original build for future baseline replay; --exe can select new ports. */
    char build[1100];snprintf(build,sizeof build,"%s/build",clip_dir);if(_mkdir(build)) return 0;
    /* the running exe itself (Caelum.exe; older builds were pso_recomp.exe), frozen as build/Caelum.exe */
    char self[1024];los_exe_path(self,sizeof self);n=strlen(self);if(!n || n>=sizeof self-1) return 0;
    snprintf(to,sizeof to,"%s/build/Caelum" LOS_EXE,clip_dir);
    if(los_file_exists(to) || !los_copy_file(self,to)) return 0;
    strcpy(slash+1,LOS_GFX_LIB);snprintf(to,sizeof to,"%s/build/" LOS_GFX_LIB,clip_dir);
    if(los_file_exists(to) || !los_copy_file(ini,to)) return 0;
    snprintf(to,sizeof to,"%s/runtime.env",clip_dir);FILE* f=fopen(to,"wbx");if(!f) return 0;
    const char* keys[]={"PSO_AUTO_PROMPTS","PSO_CSTICK_ZOOM","PSO_MEDIA_MARKER","PSO_AUDIO_STUB",
        "PSO_TB_PER_PAD","PSO_BATTLE_QUICKWIN","PSO_FREEZE_HP","PSO_WIDESCREEN",NULL};
    int ok=1;
    for(int i=0;keys[i];i++) { const char* v=getenv(keys[i]);
        if(v && !strchr(v,'\n') && !strchr(v,'\r') && fprintf(f,"%s=%s\n",keys[i],v)<0) ok=0;
    }
    /* Faster COM Opponents / Skip Opening Intro change game timing: the recording keeps the values it starts
     * with (host_gfx.c hostgfx_timing_options_latch) */
    hostgfx_timing_options_latch(1);
    if(fprintf(f,"PSO_FASTER_COM=%d\nPSO_SKIP_INTRO=%d\nPSO_DRESSING_ROOM=%d\nPSO_BATTLE_CHARACTER=%d\nPSO_DISABLE_CENSOR=%d\n",hostgfx_faster_com() ? 1 : 0,hostgfx_skip_intro() ? 1 : 0,hostgfx_dressing_room() ? 1 : 0,hostgfx_battle_character() ? 1 : 0,hostgfx_disable_censor() ? 1 : 0)<0) ok=0;
    if(fclose(f)) ok=0;
    return ok;
}
static void clip_begin(CPUState* cpu,u64 blocks,unsigned long long batches) {
    if(clip_active) return;
    if(hostgfx_tape_recording()) { hostgfx_clip_status(-1,"A boot recording is already active.");return; }
    if(host_movie_coop_active() || !net_ave_clip_ready()) {
        hostgfx_clip_status(-1,"Please try again after the movie or DNS lookup finishes.");return;
    }
    /* Extracted host-file handles cannot be reopened by the existing snapshot loader. */
    if(getenv("PSO_HOST_FILES")) { hostgfx_clip_status(-1,"Recording requires a disc image.");return; }
    int made=clip_make_dir();
    if(made<=0) { if(!made) hostgfx_clip_status(-1,"Cannot create recording folder.");return; }
    char path[1100];
    host_audio_clip_clock(); /* audio thread cannot advance players after this boundary */
    clip_start_frame=clip_last_frame=host_pad_frame();
    clip_start_batch=clip_last_batch=batches;clip_start_block=clip_last_block=blocks;
    snprintf(path,sizeof path,"%s/start.state",clip_dir);
    int ok=clip_copy_settings() && snapshot_write(path,cpu,blocks,batches);
    snprintf(path,sizeof path,"%s/host.state",clip_dir);
    FILE* f=ok ? fopen(path,"wbx") : NULL;
    if(f) { ok=clip_sidecar(f,0,cpu,clip_dir);if(fclose(f)) ok=0; } else ok=0;
    snprintf(path,sizeof path,"%s/session.net",clip_dir);
    if(ok) ok=nets_clip_begin(path);
    snprintf(path,sizeof path,"%s/session.pad",clip_dir);
    if(ok) ok=hostgfx_clip_begin(path);
    if(!ok) {
        nets_clip_end();hostgfx_clip_end();hostgfx_timing_options_latch(0);
        hostgfx_clip_status(-1,"Capture failed. Incomplete folder retained for diagnosis.");return;
    }
    clip_count_begin();clip_segment_started=GetTickCount64();
    clip_active=1;atexit(clip_abandon);
    char status[1200];snprintf(status,sizeof status,"Recording: %s",clip_dir);
    hostgfx_clip_status(1,status);printf("pso_recomp: [recording] %s at pad frame %llu\n",clip_dir,clip_start_frame);fflush(stdout);
}
static int clip_restore(CPUState* cpu,const char* dir) {
    char path[1100];snprintf(path,sizeof path,"%s/host.state",dir);
    FILE* f=fopen(path,"rb");if(!f) return 0;
    int ok=clip_sidecar(f,1,cpu,dir) && fgetc(f)==EOF;
    fclose(f);printf("pso_recomp: [recording] checkpoint host state %s\n",ok ? "restored" : "FAILED");
    return ok;
}
static void clip_service(CPUState* cpu,u64 blocks,unsigned long long batches) {
    static int init,tried,stopped;
    static unsigned long long at,end,last_seen;
    static int pending;
    if(!init) {
        const char* v=getenv("PSO_CLIP_AT");at=v ? strtoull(v,NULL,0) : 0;
        v=getenv("PSO_CLIP_STOP_AT");end=v ? strtoull(v,NULL,0) : 0;
        v=getenv("PSO_CLIP_SEGMENT_SECONDS");clip_segment_ms=v ? (unsigned long long)(atof(v)*1000.0) : 0;
        v=getenv("PSO_CLIP_SEGMENT_FRAMES");clip_segment_frames=v ? strtoull(v,NULL,0) : 0;
        v=getenv("PSO_CLIP_EXPORT_END");clip_export_end=v ? strtoull(v,NULL,0) : 0;
        if(clip_segment_ms || clip_segment_frames) { clip_segment_index=1;at=1; }
        init=1;
    }
    unsigned long long now_frame=host_pad_frame();
    int advanced=now_frame!=last_seen;
    int req=hostgfx_clip_poll();
    if(!req && !pending && !clip_active && (!at || tried)) return;
    clip_last_frame=host_pad_frame();clip_last_batch=batches;clip_last_block=blocks;
    if(at && !tried && clip_last_frame>=at) { tried=1;req=1; }
    if(end && !stopped && clip_active && clip_last_frame>=end) { stopped=1;req=2; }
    if(req) pending=req;
    /* A pad read and a safe FIFO boundary can occur on separate dispatches.
     * Consume the frame only when its recording work can actually be serviced. */
    if(!advanced || !hostgfx_clip_boundary()) return;
    last_seen=now_frame;
    req=pending;pending=0;
    if(clip_segment_index && clip_active) {
        if(clip_export_end && now_frame>=clip_export_end) {
            clip_finish();clip_export_done=1;return;
        }
        if(now_frame>clip_start_frame &&
           ((clip_segment_ms && GetTickCount64()-clip_segment_started>=clip_segment_ms) ||
            (clip_segment_frames && now_frame-clip_start_frame>=clip_segment_frames))) {
            clip_finish();clip_segment_index++;req=1;
        }
    }
    if(req==2) clip_finish();
    if(req==1) {
        clip_begin(cpu,blocks,batches);
        if(clip_segment_index && !clip_active) { fprintf(stderr,"recording: automatic segment capture failed\n");exit(4); }
    }
}
