/* Shared frame services reached by the tutorial snapshots. PAL guest ABI. */
#include "port.h"

/* r13-relative small-data slots (read with sd()). */
enum {
    SDA_BGM_SEQUENCER_ACTIVE = -0x5108,  /* u32: nonzero while the AFS segment sequencer runs */
    SDA_LOCAL_PLAYER_SLOT    = -0x5BB8,  /* u32: slot of the local player */
    SDA_LOADER_IDLE_FLAG     = -0x5C07,  /* u8: 0 on entry to the loader wait, 1 while presenting idle frames */
    SDA_LIGHT_ALLOC_CURSOR_A = -0x59E0,  /* u32: allocation cursor of the area-light bank, reset to 0 */
    SDA_LIGHT_ALLOC_CURSOR_B = -0x59E4,  /* u32: allocation cursor of the second light bank, reset to 0 */
    SDA_FONT_FLAGS           = -0x5828,  /* u32: NEC font pending flags (FONT_FLAG_*) */
    SDA_FONT_BUFFER          = -0x582C,  /* u32: pointer to the 0x80-byte font data block */
    SDA_FONT_EOR_COUNTER     = -0x5820   /* u8: end-of-render counter */
};

/* TCameraCtrl object fields. */
enum {
    CAMCTRL_BASE_MODE    = 0x20,   /* u32: base camera mode (+9 = the mode applied while flag 2 is set) */
    CAMCTRL_SPLIT_EYES   = 0x134,  /* 12-byte eye vectors, one per local split-screen slot */
    CAMCTRL_EYE_COMMIT   = 0x178,  /* 24 words: committed eye/look block */
    CAMCTRL_EYE_TARGET   = 0x1A0,  /* 24 words: eye/look computed from the target */
    CAMCTRL_EYE_BACKUP   = 0x1C8   /* 12 words: copy of the first half of the committed block */
};
enum {
    CAM_EYE_BLOCK_BYTES = 24,  /* bytes copied from EYE_TARGET to EYE_COMMIT */
    CAM_EYE_VEC_BYTES   = 12,  /* one 3-float vector */
    CAM_SPLIT_STRIDE    = 12   /* bytes per slot in CAMCTRL_SPLIT_EYES */
};

/* Spectator camera state in the game data area. */
#define SPECTATOR_BLOCKED_FLAG G_CAM_MODE_BLOCK  /* u8: nonzero disables target cycling */
#define SPECTATOR_CAM_MODE     G_SPECTATOR_CAM_MODE  /* u8: camera mode applied while following a player */
#define SPECTATOR_TARGET_SLOT  G_CAM_MODE_HALF  /* u16: slot of the player currently watched */
#define PAD_STATE_BLOCK        G_PAD_STATE_BLOCK  /* the pad state record passed to Pad_IsHeld / Pad_IsPressed */
enum {
    PAD_MASK_MODIFIER_HELD = 0x20000,  /* must be held */
    PAD_MASK_CYCLE_PRESS   = 0x10,     /* must be newly pressed */
    PAD_MASK_CYCLE_HELD    = 0x10000,  /* must be held too */
    PLAYER_FLAG_DEAD_BIT   = 0x02000000,  /* TestFlagsAt30 mask: player cannot be watched */
    PLAYER_SLOT_COUNT      = 4,
    PLAYER_AREA_FIELD      = 0x3E0
};

/* Camera scene-flag bits in G_CAM_FLAGS. */
enum {
    CAMFLAG_2     = 0x2,    /* apply the base camera mode + 9 */
    CAMFLAG_4     = 0x4,
    CAMFLAG_8     = 0x8,
    CAMFLAG_ALT   = 0xA0,   /* two bits that select the player-follow mode */
    CAMFLAG_800   = 0x800
};

/* Keyboard record fields. */
enum {
    KBD_KIND        = 0x0,   /* s8: record state; >= 4 means reset */
    KBD_KEYS_DOWN   = 0x2,   /* u8: cleared when no raw codes were consumed */
    KBD_RAW_COUNT   = 0x3,   /* u8: queued raw codes */
    KBD_DIRTY       = 0x4,   /* s8: set when new raw codes arrived */
    KBD_RAW_QUEUE   = 0x5,   /* u8[]: queued raw codes */
    KBD_STATE_WORDS = 0x90,  /* 4 words: the four key-state words */
    STK_KBD_STATE   = 0x8    /* stack: scratch copy of the four key-state words */
};

/* Frame-array reset task. */
enum {
    LIGHT_ROW_STRIDE = 44,
    LIGHT_ROW_INDEX  = 0x28,  /* sentinel index slot */
    LIGHT_ROW_CURSOR = 0x24,  /* allocation cursor slot */
    LIGHT_ROWS_BANK_A = 32,
    LIGHT_ROWS_BANK_B = 8
};

/* NEC font end-of-render flags. */
enum {
    FONT_FLAG_EOR_PENDING   = 0x1,  /* advance the end-of-render counter */
    FONT_FLAG_FLUSH_PENDING = 0x2,  /* flush the font data to the GPU FIFO */
    FONT_FLUSH_BYTES        = 0x80
};
#define FONT_FIFO_WRITE_FN 0x8038973Cu  /* unnamed SDK helper: (0, 2, bytes, buffer) */

/* Screen flash dispatch. */
#define SCREENFLASH_JUMP_TABLE G_SCREENFLASH_JUMP_TABLE  /* 15-entry table indexed by MemCard op state - 5 */
#define SCREENFLASH_CASE_PULSE_DRAW 0x801BC268u  /* case: update pulse + draw */
#define SCREENFLASH_CASE_PULSE_A    0x801BC278u  /* case: update pulse(0) + draw */
#define SCREENFLASH_CASE_PULSE_B    0x801BC288u  /* case: update pulse(1) + draw */

static u32 sd(CPUState* c,int off) { return c->gpr[13]+(u32)off; }
static void copy_words(CPUState* c,u32 to,u32 from,unsigned bytes) {
    for(unsigned k=0;k<bytes;k+=4)g_w32(c,to+k,g_u32(c,from+k));
}

/* 8000E84C PSO3_BGM_SegmentSequencerUpdate,16 instructions: update audio tasks. */
void port_BGM_SegmentSequencerUpdate(CPUState* ctx) {
    port_frame_enter(ctx,0x10);
    /* clear the global, then update the sound-effect voices */
    guest_call(ctx,PSO3_Global_Clear5cd0);guest_call(ctx,PSO3_SE_UpdateVoicesWithRng_Thunk);
    /* run the AFS segment sequencer while it is active */
    if(g_u32(ctx,sd(ctx,SDA_BGM_SEQUENCER_ACTIVE)))guest_call(ctx,PSO3_BGM_AfsSegmentSequencer);
    /* update the children of the object at 0x804AA2F0 */
    guest_call(ctx,PSO3_TObject_UpdateChildren_801347B0,G_GLOBAL_TOBJECT_C);port_frame_leave(ctx,0x10);
}

/* 8001F218 PSO3_TCameraCtrl_CommitEyeFromTarget,40 instructions: commit camera
 * eye/look vectors and the local split-screen eye. r3=camera. */
void port_TCameraCtrl_CommitEyeFromTarget(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    /* target eye/look block -> committed block, then keep a backup of its first half */
    copy_words(ctx,self+CAMCTRL_EYE_COMMIT,self+CAMCTRL_EYE_TARGET,CAM_EYE_BLOCK_BYTES);
    copy_words(ctx,self+CAMCTRL_EYE_BACKUP,self+CAMCTRL_EYE_COMMIT,CAM_EYE_VEC_BYTES);
    if(guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)) {
        /* split screen: store the eye in the local player's slot */
        u32 slot=guest_call(ctx,PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
        copy_words(ctx,self+CAMCTRL_SPLIT_EYES+slot*CAM_SPLIT_STRIDE,self+CAMCTRL_EYE_COMMIT,CAM_EYE_VEC_BYTES);
    }
    port_frame_leave(ctx,0x10);
}

/* 8001F8C0 PSO3_TCameraCtrl_CycleSpectatorTarget,120 instructions: modifier
 * shortcut selects a living player in the same area and refreshes held items. */
void port_TCameraCtrl_CycleSpectatorTarget(CPUState* ctx) {
    port_frame_enter(ctx,0x20);
    /* not in split screen / with that global set */
    if(guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0) || guest_call(ctx,PSO3_GetGlobal54A8_8001FAA0))goto done;
    /* needs the modifier held, the cycle button newly pressed and its second input held */
    if(!guest_call(ctx,PSO3_Pad_IsHeld,PAD_STATE_BLOCK,PAD_MASK_MODIFIER_HELD) ||
       !guest_call(ctx,PSO3_Pad_IsPressed,PAD_STATE_BLOCK,PAD_MASK_CYCLE_PRESS) ||
       !guest_call(ctx,PSO3_Pad_IsHeld,PAD_STATE_BLOCK,PAD_MASK_CYCLE_HELD))goto done;
    u32 local=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,sd(ctx,SDA_LOCAL_PLAYER_SLOT)));
    if(!local || g_u8(ctx,SPECTATOR_BLOCKED_FLAG))goto done;
    /* scenes in which cycling is disabled (sub-scene ids) */
    static const int excluded[]={11,12,13,14,30,31,32,33,15,18,0};
    for(unsigned k=0;k<sizeof excluded/sizeof *excluded;k++)
        if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==(u32)excluded[k])goto done;
    /* try the next slots in turn, wrapping at 4 */
    u32 slot=g_u16(ctx,SPECTATOR_TARGET_SLOT);
    for(unsigned tries=0;tries<PLAYER_SLOT_COUNT;tries++) {
        slot++;if((u16)slot>=PLAYER_SLOT_COUNT)slot=0;
        u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,(u16)slot);
        if(!player)continue;
        /* the target must be in the same area as the local player */
        u32 area=guest_call(ctx,PSO3_TObjPlayer_Get3E0,local);
        if(guest_call(ctx,PSO3_TObjPlayer_Get3E0,player)!=area)continue;
        if(guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,player,PLAYER_FLAG_DEAD_BIT))continue;
        /* switch to it and refresh the held items of every player */
        g_w16(ctx,SPECTATOR_TARGET_SLOT,slot);guest_call(ctx,PSO3_TObjPlayer_AttachCameraTargets,player,0);
        for(u32 j=0;j<PLAYER_SLOT_COUNT;j++) {
            u32 p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,j);
            if(p)guest_call(ctx,PSO3_TObjPlayer_CallHeldItemVfA8,p);
        }
        break;
    }
done:port_frame_leave(ctx,0x20);
}

/* 80020174 PSO3_TCameraCtrl_UpdateBgmAndCameraOwner,40 instructions: apply
 * the camera mode implied by scene flags. r3=camera. */
void port_TCameraCtrl_UpdateBgmAndCameraOwner(CPUState* ctx) {
    u32 self=ctx->gpr[3],flags=g_u32(ctx,G_CAM_FLAGS);port_frame_enter(ctx,0x10);
    if((flags&CAMFLAG_4) || !(flags&CAMFLAG_8) || (flags&CAMFLAG_ALT) || (flags&CAMFLAG_800)) {
        /* flag 2: base mode + 9; otherwise the follow mode of the spectated player */
        if(flags&CAMFLAG_2)guest_call(ctx,PSO3_Camera_ApplyMode,g_u32(ctx,self+CAMCTRL_BASE_MODE)+9);
        else if(flags&CAMFLAG_ALT) {
            guest_call(ctx,PSO3_Camera_ApplyMode,g_u8(ctx,SPECTATOR_CAM_MODE));
            u32 p=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,sd(ctx,SDA_LOCAL_PLAYER_SLOT)));
            if(p)guest_call(ctx,PSO3_TObjPlayer_AttachCameraTargets,p,0);
        }
    }
    port_frame_leave(ctx,0x10);
}

/* 8004C404 PSO3_Loader_WaitIdleFrames,25 instructions: present disc-status
 * frames until ready. The loop intentionally follows the retail readiness gate. */
void port_Loader_WaitIdleFrames(CPUState* ctx) {
    port_frame_enter(ctx,0x10);g_w8(ctx,sd(ctx,SDA_LOADER_IDLE_FLAG),0);
    /* draw the disc status screen until it reports ready (1) */
    while(guest_call(ctx,PSO3_Disc_DrawStatusScreen)!=1) {
        /* scene 15 (battle end): run the win refund handler */
        if(guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==15)guest_call(ctx,PSO3_TLobby_OnBattleEnd_WinRefund);
        guest_call(ctx,PSO3_Global_Set4fe8,1);guest_call(ctx,PSO3_Global_Set49e0_A);
        g_w8(ctx,sd(ctx,SDA_LOADER_IDLE_FLAG),1);guest_call(ctx,PSO3_Frame_End_800FC81C);
    }
    port_frame_leave(ctx,0x10);
}

/* 8008D354 PSO3_Kbd_Update,60 instructions: consume queued raw codes into
 * four key-state words, then prune repeats. r3=keyboard record. */
void port_Kbd_Update(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    /* nothing new arrived: clear the key-down byte */
    if(g_s8(ctx,self+KBD_DIRTY)<=0)g_w8(ctx,self+KBD_KEYS_DOWN,0);
    else {
        g_w8(ctx,self+KBD_DIRTY,0);
        if(g_s8(ctx,self+KBD_KIND)>=4) {
            /* record in reset state: clear the key state and the raw queue */
            guest_call(ctx,PSO3_Kbd_ClearState,self);guest_call(ctx,PSO3_Kbd_ClearRaw,self);
        } else {
            g_w8(ctx,self+KBD_KEYS_DOWN,0);
            /* zero the scratch key-state words on the stack */
            for(unsigned k=0;k<16;k+=4)g_w32(ctx,sp+STK_KBD_STATE+k,0);
            /* feed every queued raw code to the processor, emptying the queue */
            for(u32 k=0;k<g_u8(ctx,self+KBD_RAW_COUNT);k++) {
                guest_call(ctx,PSO3_Kbd_ProcessRawCode,self,g_u8(ctx,self+KBD_RAW_QUEUE+k),sp+STK_KBD_STATE);
                g_w8(ctx,self+KBD_RAW_QUEUE+k,0);
            }
            /* publish the new key-state words and prune key repeats */
            g_w8(ctx,self+KBD_RAW_COUNT,0);copy_words(ctx,self+KBD_STATE_WORDS,sp+STK_KBD_STATE,16);
            guest_call(ctx,PSO3_Kbd_PruneRepeat,self);
        }
    }
    port_frame_leave(ctx,0x30);
}

/* 8008E5D0 PSO3_TArrayResetTask_Update,50 instructions: reset the two frame
 * arrays (32+8 records, stride44), sentinel indices and allocation cursors. */
void port_TArrayResetTask_Update(CPUState* ctx) {
    u32 zero=g_u32(ctx,ctx->gpr[2]-0x6EA0);  /* r2-0x6EA0: u32 0 (constant-pool zero) */
    for(unsigned bank=0;bank<2;bank++)for(unsigned k=0;k<(bank?LIGHT_ROWS_BANK_B:LIGHT_ROWS_BANK_A);k++) {
        u32 row=(bank?G_GAME_AREA_LIGHTS:G_GAME_AREA_LIGHTS_B)+LIGHT_ROW_STRIDE*k;
        /* sentinel index 0xFFFF */
        g_w32(ctx,row+LIGHT_ROW_INDEX,0xFFFF);
        /* clear the record's words in the retail order */
        static const unsigned order[]={0,4,8,12,16,20,24,32,28};
        for(unsigned n=0;n<9;n++)g_w32(ctx,row+order[n],zero);
        g_w32(ctx,row+LIGHT_ROW_CURSOR,0);
    }
    /* reset both allocation cursors */
    g_w32(ctx,sd(ctx,SDA_LIGHT_ALLOC_CURSOR_A),0);g_w32(ctx,sd(ctx,SDA_LIGHT_ALLOC_CURSOR_B),0);
}

/* 800A1F50 PSO3_TNECFontEORFunction_Update,29 instructions: flush pending
 * font data and advance the end-of-render counter. */
void port_TNECFontEORFunction_Update(CPUState* ctx) {
    port_frame_enter(ctx,0x10);
    /* flush-pending: write the font block out through the SDK and clear the flag */
    if(g_u32(ctx,sd(ctx,SDA_FONT_FLAGS))&FONT_FLAG_FLUSH_PENDING) {
        guest_call(ctx,SDK_DCFlushRange,g_u32(ctx,sd(ctx,SDA_FONT_BUFFER)),FONT_FLUSH_BYTES);
        guest_call(ctx,FONT_FIFO_WRITE_FN,0,2,FONT_FLUSH_BYTES,g_u32(ctx,sd(ctx,SDA_FONT_BUFFER)));
        g_w32(ctx,sd(ctx,SDA_FONT_FLAGS),g_u32(ctx,sd(ctx,SDA_FONT_FLAGS))&~2u);
    }
    u32 flags=g_u32(ctx,sd(ctx,SDA_FONT_FLAGS));
    /* end-of-render pending: clear the flag and advance the counter */
    if(flags&FONT_FLAG_EOR_PENDING) {
        u32 counter=g_u8(ctx,sd(ctx,SDA_FONT_EOR_COUNTER));
        g_w32(ctx,sd(ctx,SDA_FONT_FLAGS),flags&~1u);g_w8(ctx,sd(ctx,SDA_FONT_EOR_COUNTER),counter+1);
    }
    port_frame_leave(ctx,0x10);
}

/* 801BC234 PSO3_ScreenFlash_UpdateAndDraw,28 instructions: dispatch card-I/O
 * pulse mode, preserving the retail table and its inactive cases. */
void port_ScreenFlash_UpdateAndDraw(CPUState* ctx) {
    port_frame_enter(ctx,0x10);u32 index=guest_call(ctx,PSO3_MemCard_GetOpState)-5;
    if(index<=14) {
        /* the retail jump table holds the code address of each case; match on it */
        u32 branch=g_u32(ctx,SCREENFLASH_JUMP_TABLE+index*4);
        if(branch==SCREENFLASH_CASE_PULSE_DRAW) {
            guest_call(ctx,PSO3_Global_Get53f0);guest_call(ctx,PSO3_ScreenFlash_UpdatePulse);guest_call(ctx,PSO3_ScreenFlash_Draw);
        } else if(branch==SCREENFLASH_CASE_PULSE_A || branch==SCREENFLASH_CASE_PULSE_B) {
            guest_call(ctx,PSO3_ScreenFlash_UpdatePulse,branch==SCREENFLASH_CASE_PULSE_B);guest_call(ctx,PSO3_ScreenFlash_Draw);
        }
    }
    port_frame_leave(ctx,0x10);
}
