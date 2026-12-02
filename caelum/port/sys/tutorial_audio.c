/* Shared audio services reached during tutorial playback. PAL guest ABI. */
#include "port.h"
#define BGM_PLAY_COUNTER_TAB G_BGM_PLAY_COUNTER_TAB /* u32[2] per-slot sample counter */
#define BGM_AFS_ENTRY_TAB G_BGM_AFS_ENTRY_TAB /* u32[2] per-slot AFS entry index */
#define BGM_SAMPLES_TAB G_BGM_SAMPLES_TAB /* u32[2] per-slot total samples */
#define VOICE_ARRAY G_ENVSOUND_TABLE
/* Small-data (r13-relative) BGM sequencer state. */
enum {
    BGM_ENABLED = -0x50D8,
    BGM_READY = -0x50D4,
    BGM_ACTIVE_SLOT = -0x50D0,
    BGM_NEXT_AFS_ENTRY = -0x50C8,
    BGM_SAMPLE_THRESHOLD = -0x50C4,
    BGM_SEGMENT_TABLES = -0x50B4,
    BGM_SEGMENT_INDEX = -0x50B0,
    BGM_SEGMENT_AGE = -0x50AC,
    BGM_INTRO_PLAYED = -0x50A8,
    BGM_TRACK = -0x50A0,
    BGM_TARGET_TRACK = -0x509C,
    BGM_MODE = -0x5098,
    BGM_SWITCH_DELAY = -0x5094,
    BGM_LAST_SLOT_HALF = -0x5084, /* s16: slot just queued */
    SND_FLAGS = -0x555C, /* bit 2: interrupts already disabled by caller */
};
/* Sound manager / voice field offsets (voice stride 0xA0, 40 voices). */
enum {
    MGR_LAST_TICK = 0x300,
    MGR_TICK_DELTA = 0x304,
    MGR_MS_DELTA = 0x308,
    MGR_FRAME_COUNT = 0x284,
    VOICE_AGE = 0x98,
    VOICE_START_DELAY = 0x90,
    VOICE_TTL = 0x92,
    VOICE_PHASE_BOUND = 0x8C,
    VOICE_PHASE_STEP = 0x74,
    VOICE_PHASE = 0x70,
    VOICE_FADE = 0x4C,
    VOICE_VOLUME = 0x48,
    VOICE_FX_HANDLE = 0x20,
    VOICE_SOUND_ID = 0x18,
    VOICE_STATE = 4, /* -1 new, 0 idle, 1 playing */
    VOICE_FLAGS = 8,
    VOICE_C = 0xC,
    VOICE_ID_HI = 0x10,
    VOICE_ID_LO = 0x14,
};
static u32 at(CPUState*c,int off){return c->gpr[13]+(u32)off;}
static u32 read_sd(CPUState*c,int off){return g_u32(c,at(c,off));}
static void write_sd(CPUState*c,int off,u32 v){g_w32(c,at(c,off),v);}

/* 80131F40 PSO3_SE_UpdateVoicesWithRng_Thunk,10 instructions: global sound tick. */
void port_SE_UpdateVoicesWithRng_Thunk(CPUState* ctx) {
    port_frame_enter(ctx,0x10);guest_call(ctx,PSO3_SE_UpdateVoicesWithRng,G_SOUND_OBJ);port_frame_leave(ctx,0x10);
}

/* 80130CF8 PSO3_BGM_AfsSegmentSequencer,160 instructions: advance/switch
 * AFS music segments once the current queue's sample threshold is reached. */
void port_BGM_AfsSegmentSequencer(CPUState* ctx) {
    /* Only runs while BGM is enabled and ready; bump the active slot counter. */
    port_frame_enter(ctx,0x10);
    if(read_sd(ctx,BGM_ENABLED)!=1 || read_sd(ctx,BGM_READY)!=1)goto done;
    u32 slot=read_sd(ctx,BGM_ACTIVE_SLOT),counter=BGM_PLAY_COUNTER_TAB+4*slot;
    g_w32(ctx,counter,g_u32(ctx,counter)+1);
    s32 delay=(s32)read_sd(ctx,BGM_SWITCH_DELAY);
    if(delay>0)write_sd(ctx,BGM_SWITCH_DELAY,(u32)delay-1);
    else if(!read_sd(ctx,BGM_MODE) && read_sd(ctx,BGM_TARGET_TRACK)!=read_sd(ctx,BGM_TRACK)) {
        write_sd(ctx,BGM_MODE,1);write_sd(ctx,BGM_SWITCH_DELAY,600);
    }
    if(g_s32(ctx,counter)<(s32)read_sd(ctx,BGM_SAMPLE_THRESHOLD) &&
       guest_call(ctx,SDK_ADXT_GetNumFiles,g_u32(ctx,G_ADX_TABLE))!=1)goto done;
    u32 table=read_sd(ctx,BGM_SEGMENT_TABLES)+0x2C,track=read_sd(ctx,BGM_TRACK);
    u32 segment=g_u32(ctx,table+track*4)+read_sd(ctx,BGM_SEGMENT_INDEX)*10;
    switch(read_sd(ctx,BGM_MODE)) {
    case 0: {
        u32 age=read_sd(ctx,BGM_SEGMENT_AGE)+1;write_sd(ctx,BGM_SEGMENT_AGE,age);
        if((s32)age>=g_s16(ctx,segment+4)) {
            u32 next=(u32)g_s16(ctx,segment+8);write_sd(ctx,BGM_SEGMENT_INDEX,next);write_sd(ctx,BGM_SEGMENT_AGE,0);
            segment=g_u32(ctx,table+track*4)+next*10;
            if(read_sd(ctx,BGM_INTRO_PLAYED))write_sd(ctx,BGM_NEXT_AFS_ENTRY,(u32)g_s16(ctx,segment+2));
            else {write_sd(ctx,BGM_NEXT_AFS_ENTRY,(u32)g_s16(ctx,segment));write_sd(ctx,BGM_INTRO_PLAYED,1);}
        } else write_sd(ctx,BGM_NEXT_AFS_ENTRY,(u32)g_s16(ctx,segment)+age);
        break;
    }
    case 1: {
        u32 next=(u32)g_s16(ctx,segment+8);write_sd(ctx,BGM_SEGMENT_INDEX,next);write_sd(ctx,BGM_SEGMENT_AGE,0);
        write_sd(ctx,BGM_TRACK,1-track);write_sd(ctx,BGM_SWITCH_DELAY,600);
        s32 transition=g_s16(ctx,segment+6);
        if(transition>=0){write_sd(ctx,BGM_NEXT_AFS_ENTRY,(u32)transition);write_sd(ctx,BGM_MODE,2);}
        else {
            u32 p=g_u32(ctx,table+4*read_sd(ctx,BGM_TARGET_TRACK))+next*10;
            write_sd(ctx,BGM_NEXT_AFS_ENTRY,(u32)g_s16(ctx,p));write_sd(ctx,BGM_INTRO_PLAYED,1);write_sd(ctx,BGM_MODE,0);
        }
        break;
    }
    case 2:
        if(read_sd(ctx,BGM_INTRO_PLAYED))write_sd(ctx,BGM_NEXT_AFS_ENTRY,(u32)g_s16(ctx,segment+2));
        else {write_sd(ctx,BGM_NEXT_AFS_ENTRY,(u32)g_s16(ctx,segment));write_sd(ctx,BGM_INTRO_PLAYED,1);}
        write_sd(ctx,BGM_MODE,0);break;
    }
    slot=read_sd(ctx,BGM_ACTIVE_SLOT);
    g_w32(ctx,BGM_AFS_ENTRY_TAB+4*slot,read_sd(ctx,BGM_NEXT_AFS_ENTRY));
    g_w16(ctx,at(ctx,BGM_LAST_SLOT_HALF),slot);
    guest_call(ctx,SDK_ADXT_EntryAfs,g_u32(ctx,G_ADX_TABLE),0xBE,g_u32(ctx,BGM_AFS_ENTRY_TAB+4*slot));
    slot=1-read_sd(ctx,BGM_ACTIVE_SLOT);write_sd(ctx,BGM_ACTIVE_SLOT,slot);
    u32 handle=g_u32(ctx,G_ADX_TABLE+4*slot);g_w32(ctx,BGM_PLAY_COUNTER_TAB+4*slot,0);
    u32 samples=guest_call(ctx,SDK_ADXT_GetNumSmpl,handle);
    g_w32(ctx,BGM_SAMPLES_TAB+4*read_sd(ctx,BGM_ACTIVE_SLOT),samples);
done:port_frame_leave(ctx,0x10);
}

/* 8014B858 PSO3_SoundBank_PollLoad: now render/zz_modkit_audio.c port_SoundBank_PollLoad (proven, step 6). */

/* SE voice record fields (named in readability round 3). */
enum {
    VOICE_PITCH_BEND = 0x64,   /* u32 pitch bend (14-bit ctrl 0x80), sent when it differs from the cache at +0x68 */
    VOICE_PAN = 0x30,   /* u32 pan target (0x40 = centre), sent with ctrl 10 */
    VOICE_STUDIO = 0x94,   /* u32 studio index passed to sndFXStartParaInfo */
};

/* 8014BD68 PSO3_SE_UpdateVoicesWithRng,80 instructions: measure elapsed
 * audio time, advance RNG/bank loading and update all forty voices. r3=manager. */
void port_SE_UpdateVoicesWithRng(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x20);
    u32 tick=guest_call(ctx,SDK_OSGetTick),elapsed=tick-g_u32(ctx,self+MGR_LAST_TICK);
    g_w32(ctx,self+MGR_TICK_DELTA,elapsed);g_w32(ctx,self+MGR_LAST_TICK,tick);
    u32 ticks_per_ms=(g_u32(ctx,0x800000F8u)>>2)/1000;
    g_w32(ctx,self+MGR_MS_DELTA,ticks_per_ms?elapsed/ticks_per_ms:0);
    guest_call(ctx,PSO3_Adx_CloseAndFree,self);guest_call(ctx,PSO3_Rng_NextLCG,self);
    for(u32 k=0;k<40;k++)guest_call(ctx,PSO3_SE_VoiceUpdate,VOICE_ARRAY+k*0xA0);
    /* The retail pair of post-update scans tests one word against both6 and25.
     * No voice can satisfy that conjunction; their remaining loops have no
     * memory/call effects. Preserve the resulting zero count, then tick. */
    g_w32(ctx,self+MGR_FRAME_COUNT,g_u32(ctx,self+MGR_FRAME_COUNT)+1);ctx->gpr[3]=0;
    port_frame_leave(ctx,0x20);
}

/* Apply the sound library's per-voice parameter block. Stack layout is part
 * of sndFXStartParaInfo's ABI. Caller owns the retail0x30-byte guest frame. */
static void start_voice(CPUState* ctx,u32 self,u32 sp,int initial) {
    if(initial) {
        guest_call(ctx,PSO3_Stub_Nop_BG,self);guest_call(ctx,PSO3_Rng_NextLCG_Thunk,self);
    }
    guest_call(ctx,PSO3_Stub_Nop_BH,self);guest_call(ctx,PSO3_Rng_NextLCG_Thunk2,self);
    guest_call(ctx,PSO3_EnvSound_UpdatePanVolume,self);guest_call(ctx,PSO3_EnvSound_ComputeLevels,self);guest_call(ctx,PSO3_ScrollTween_Update,self);
    g_w8(ctx,sp+8,1);g_w32(ctx,sp+12,sp+16);g_w8(ctx,sp+16,0x80);
    g_w16(ctx,sp+18,g_u32(ctx,self+VOICE_PITCH_BEND));
    /* r31 remains the caller's value when interrupts were already disabled. */
    u32 interrupts=ctx->gpr[31];
    if(!(read_sd(ctx,SND_FLAGS)&2) && !g_s8(ctx,G_GBA_LINK_DETECTED))
        interrupts=guest_call(ctx,SDK_OSDisableInterrupts);
    g_w32(ctx,self+VOICE_FX_HANDLE,guest_call(ctx,SDK_sndFXStartParaInfo,g_u32(ctx,self+VOICE_SOUND_ID)&0xFFFF,0x7F,
        g_u32(ctx,self+VOICE_PAN)&0xFF,g_u32(ctx,self+VOICE_STUDIO)&0xFF,sp+8));
    guest_call(ctx,PSO3_Sound_FXCtrl,self);
    if(!(read_sd(ctx,SND_FLAGS)&2) && !g_s8(ctx,G_GBA_LINK_DETECTED))guest_call(ctx,SDK_OSRestoreInterrupts,interrupts);
    guest_call(ctx,PSO3_Sound_ApplySlotVolume,self);g_w32(ctx,self+VOICE_STATE,1);
}

/* SE voice record fields (named in readability round 3). */
enum {
    VOICE_SENT_VOLUME = 0x24,   /* u32 last volume sent with ctrl 7; 0x88888888 forces a resend */
    VOICE_SENT_CTRL83 = 0x34,   /* u32 last value sent with ctrl 0x83; 0x88888888 forces a resend */
    VOICE_SENT_PAN = 0x2C,   /* u32 last pan sent with ctrl 10; 0x88888888 forces a resend */
};

/* 8014C71C PSO3_SE_VoiceUpdate,202 instructions: voice startup, modulation,
 * fade/key-off and environmental-sound restart. r3=voice; returns0. */
void port_SE_VoiceUpdate(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    if(g_u32(ctx,self+VOICE_C))goto done;
    s32 state=g_s32(ctx,self+VOICE_STATE);
    if(state==-1) {
        g_w32(ctx,self+VOICE_AGE,g_u32(ctx,self+VOICE_AGE)+1);
        u32 sound=guest_call(ctx,PSO3_Table_LookupRangeOffset,g_u32(ctx,self),g_u32(ctx,self+VOICE_C),g_u32(ctx,self+VOICE_ID_HI),g_u32(ctx,self+VOICE_ID_LO));
        g_w32(ctx,self+VOICE_SOUND_ID,sound);
        if((s32)sound<0){g_w32(ctx,self+VOICE_STATE,0);goto done;}
        s32 delay=g_s16(ctx,self+VOICE_START_DELAY);
        if(delay){g_w16(ctx,self+VOICE_START_DELAY,(u32)delay-1);goto done;}
        start_voice(ctx,self,sp,1);goto done;
    }
    if(state!=1)goto done;
    if(g_u32(ctx,self+VOICE_FLAGS)&0x80) {
        u32 step=g_u32(ctx,self+VOICE_PHASE_STEP),phase=g_u32(ctx,self+VOICE_PHASE)+step;
        g_w32(ctx,self+VOICE_PHASE,phase);
        s32 bound=g_s16(ctx,self+VOICE_PHASE_BOUND);
        if((s32)step>0 ? (s32)phase>bound : (s32)phase < -bound)
            g_w32(ctx,self+VOICE_PHASE_STEP,0-step);
    }
    g_w32(ctx,self+VOICE_AGE,g_u32(ctx,self+VOICE_AGE)+1);
    s32 volume=g_s32(ctx,self+VOICE_VOLUME);
    if(volume<=-127){guest_call(ctx,SDK_sndFXKeyOff,g_u32(ctx,self+VOICE_FX_HANDLE));g_w32(ctx,self+VOICE_STATE,0);goto done;}
    u32 fade=g_u32(ctx,self+VOICE_FADE);
    if(fade)g_w32(ctx,self+VOICE_VOLUME,(u32)volume-fade);
    if(!(g_u32(ctx,self+VOICE_FLAGS)&1) || g_s16(ctx,self+VOICE_TTL)>=5)guest_call(ctx,PSO3_EnvSound_UpdatePanVolume,self);
    g_w16(ctx,self+VOICE_TTL,(u32)g_s16(ctx,self+VOICE_TTL)-1);
    guest_call(ctx,PSO3_Sound_ApplySlotVolume,self);guest_call(ctx,PSO3_EnvSound_ComputeLevels,self);guest_call(ctx,PSO3_ScrollTween_Update,self);
    if(guest_call(ctx,SDK_sndFXCheck,g_u32(ctx,self+VOICE_FX_HANDLE))==0xFFFFFFFFu) {
        if((g_u32(ctx,self+VOICE_FLAGS)&1) && g_s16(ctx,self+VOICE_TTL)>=0) {
            guest_call(ctx,SDK_sndFXKeyOff,g_u32(ctx,self+VOICE_FX_HANDLE));
            g_w32(ctx,self+VOICE_SENT_VOLUME,0x88888888u);g_w32(ctx,self+VOICE_SENT_CTRL83,0x88888888u);g_w32(ctx,self+VOICE_SENT_PAN,0x88888888u);
            start_voice(ctx,self,sp,0);
        } else g_w32(ctx,self+VOICE_STATE,0);
    } else {
        guest_call(ctx,PSO3_Sound_FXCtrl,self);guest_call(ctx,PSO3_Sound_FXCtrl14,self);
        if((g_u32(ctx,self+VOICE_FLAGS)&1) && g_s16(ctx,self+VOICE_TTL)<0) {
            guest_call(ctx,SDK_sndFXKeyOff,g_u32(ctx,self+VOICE_FX_HANDLE));g_w32(ctx,self+VOICE_STATE,0);
        }
    }
done:ctx->gpr[3]=0;port_frame_leave(ctx,0x30);
}
