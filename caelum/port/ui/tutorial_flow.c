/* Tutorial controller, event waits, and message/effect ownership. PAL ABI. */
#include "port.h"

/* Object field offsets used by the functions below. */

/* TCardEffectPool: five keyed loop sounds, five messages, ten transient effects. */
enum {
    EFXPOOL_LAYER = 0x20,         /* AE layer object tested by Thunk7 */
    EFXPOOL_EFFECT_OBJ = 0x24,    /* [10] transient effect objects */
    EFXPOOL_EFFECT_FLAGS = 0x4C,  /* [10] per-effect flags, bit 0 = owned/reapable */
    EFXPOOL_MSG_TEXT = 0x74,      /* [5] message text objects */
    EFXPOOL_MSG_PENDING = 0x9C,   /* [5] message slot waiting to be detached */
    EFXPOOL_LOOP_SOUNDS = 0xB0    /* [5] keyed loop-sound ids, negative = none */
};

/* TEventScriptRunner. */
enum {
    EVSCRIPT_CALLBACK = 0x1C,    /* completion callback (guest function) */
    EVSCRIPT_WINDOW_0 = 0x20,    /* message window / table, released in state 3 */
    EVSCRIPT_WINDOW_1 = 0x24,    /* second window, released in state 3 */
    EVSCRIPT_SKIP = 0x28,        /* nonzero once the player skipped */
    EVSCRIPT_STATE = 0x98,       /* EVSTATE_* */
    EVSCRIPT_COUNTDOWN = 0x9C    /* frames until the callback fires (state 4) */
};
enum {
    EVSTATE_SUBSCRIPT = 0,  /* run the sub-script */
    EVSTATE_STEP = 1,       /* step commands until one needs a wait */
    EVSTATE_WAIT = 2,       /* command-specific wait */
    EVSTATE_CLOSE = 3,      /* release windows */
    EVSTATE_COUNTDOWN = 4,  /* count down, then call the callback */
    EVSTATE_DONE = 5
};
#define EVSCRIPT_WAIT_CMD_MAX 9u          /* highest command id with a wait handler */
#define EVSCRIPT_WAIT_TABLE G_EVSCRIPT_WAIT_TABLE   /* per-command wait handler branch table */
#define EVCMD_WINDOW_INDEX 4              /* s16 window slot inside a command record */
#define SE_MESSAGE_ADVANCE 0x52D00        /* sound id played on message advance */

/* TMessageText. */
enum {
    MSGTEXT_STATE = 0x40,       /* MSGSTATE_* */
    MSGTEXT_FLAGS = 0x58,
    MSGTEXT_FADE_VALUE = 0x60,  /* f32 fade position */
    MSGTEXT_SKIN = 0x80,        /* optional skin child object */
    MSGTEXT_FADE_TOKEN = 0x84,  /* animation token, cleared when the fade ends */
    MSGTEXT_PROMPT = 0x88,      /* optional wait-prompt child object */
    MSGTEXT_SUB90 = 0x90        /* embedded sub-object queried for pending items */
};
enum { MSGSTATE_WAIT_PROMPT = 3, MSGSTATE_FADE_IN = 4, MSGSTATE_FADE_OUT = 5 };
#define MSGTEXT_FLAG_CUSTOM_WINDOW 16  /* render with custom window, not nine-piece frame */

/* Fade constants, offsets below GUEST_R2 (r2). */
enum {
    FADE_END_LOW_OFF = 0x3AE8,   /* f32 0.0: fade-out endpoint */
    FADE_END_HIGH_OFF = 0x3AE0,  /* f32 1.0: fade-in endpoint */
    FADE_STEP_OFF = 0x3AE4       /* f32 0.25: per-frame fade step */
};

#define UI_FRAME_ELEMENT_TABLE G_UI_FRAME_ELEMENT_TABLE  /* [9] atlas element ids (11..19) */
#define UI_FRAME_ELEMENT_COUNT 9

/* TCardTutorialMain. */
enum {
    TUTMAIN_SELECTOR = 0x1C,    /* lesson selector (IllustDemo) */
    TUTMAIN_SCRIPT = 0x20,      /* lesson script (TTutorialScript) */
    TUTMAIN_FADE = 0x24,        /* fade object */
    TUTMAIN_LESSON_ARG = 0x28,  /* passed to the selector constructor */
    TUTMAIN_FILENAME = 0x38,    /* language-formatted lesson filename buffer */
    TUTMAIN_PKG_B = 0x58,       /* selected package, second word */
    TUTMAIN_PKG_A = 0x5C,       /* selected package, first word */
    TUTMAIN_STATE = 0x60,       /* TUTSTATE_* */
    TUTMAIN_SCRIPT_ARG = 0x68
};
enum {
    TUTSTATE_LOAD = 0,
    TUTSTATE_FADE_IN = 1,
    TUTSTATE_LESSON = 2,   /* lesson selector */
    TUTSTATE_SCRIPT = 3,   /* tutorial script running */
    TUTSTATE_FADE_OUT = 4
};
#define TUTSCRIPT_OBJ_SIZE 0xA0u
#define TUTSELECTOR_OBJ_SIZE 0x4Cu
#define TUTSCRIPT_DATA G_TUTSCRIPT_DATA  /* data passed to TTutorialScript_Ctor */
static u32 global(CPUState*c,int off){return g_u32(c,c->gpr[13]+(u32)off);}
static void child_callback(CPUState*c,u32 child) {
    if(child)guest_call(c,g_u32(c,g_u32(c,child)+0x10),child);
}

/* 80291670 PSO3_TCardEffectPool_UpdateLoopSounds,25 instructions:
 * renew each nonnegative keyed loop sound. r3=pool. */
void port_TCardEffectPool_UpdateLoopSounds(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x20);
    /* Renew every loop sound that is still set. */
    for(unsigned k=0;k<5;k++) {
        s32 sound=g_s32(ctx,self+EFXPOOL_LOOP_SOUNDS+k*4);
        if(sound>=0)guest_call(ctx,PSO3_SE_PlayKeyed_80130424,(u32)sound,self,0,0,0);
    }
    port_frame_leave(ctx,0x20);
}

/* 802918F8 PSO3_TCardEffectPool_ReapFinishedEffects,52 instructions:
 * detach completed messages then delete completed transient effects. */
void port_TCardEffectPool_ReapFinishedEffects(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x30);
    /* Messages whose text has finished: detach and clear the pending slot. */
    for(u32 k=0;k<5;k++)if(g_u32(ctx,self+EFXPOOL_MSG_PENDING+4*k)) {
        if(!guest_call(ctx,PSO3_ShopSeq_HasPendingItems,g_u32(ctx,self+EFXPOOL_MSG_TEXT+4*k))) {
            guest_call(ctx,PSO3_TMessageText_AttachAndSetFlag,self,k);g_w32(ctx,self+EFXPOOL_MSG_PENDING+4*k,0);
        }
    }
    /* Transient effects that are owned and no longer busy: mark for delete. */
    for(u32 k=0;k<10;k++) {
        u32 p=g_u32(ctx,self+EFXPOOL_EFFECT_OBJ+4*k);
        if(p && (g_u32(ctx,self+EFXPOOL_EFFECT_FLAGS+4*k)&1) && !guest_call(ctx,PSO3_Object_CheckSubA4,p)) {
            guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,p);g_w32(ctx,self+EFXPOOL_EFFECT_OBJ+4*k,0);g_w32(ctx,self+EFXPOOL_EFFECT_FLAGS+4*k,0);
        }
    }
    port_frame_leave(ctx,0x30);
}

/* 80291CD8 PSO3_Field28_Bit1_Thunk7,16 instructions: pool child readiness. */
void port_Field28_Bit1_Thunk7(CPUState* ctx) {
    u32 p=g_u32(ctx,ctx->gpr[3]+EFXPOOL_LAYER);port_frame_enter(ctx,0x10);
    ctx->gpr[3]=p && guest_call(ctx,PSO3_Field28_Bit1_8024F884,p)!=0;port_frame_leave(ctx,0x10);
}

/* 80291D98 PSO3_TCardEffectPool_Update,19 instructions: update an active pool. */
void port_TCardEffectPool_Update(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    if(guest_call(ctx,PSO3_TCardEffectPool_IsActive,self)) {
        guest_call(ctx,PSO3_TCardEffectPool_ReapFinishedEffects,self);guest_call(ctx,PSO3_TCardEffectPool_TickTimer,self);guest_call(ctx,PSO3_TCardEffectPool_UpdateLoopSounds,self);
    }
    port_frame_leave(ctx,0x10);
}

/* 80291DE4 PSO3_TCardEffectPool_IsActive,20 instructions: both layers ready. */
void port_TCardEffectPool_IsActive(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    ctx->gpr[3]=guest_call(ctx,PSO3_Field28_Bit1_Thunk2,self)!=0 && guest_call(ctx,PSO3_Field28_Bit1_Thunk7,self)!=0;
    port_frame_leave(ctx,0x10);
}

/* 802926BC PSO3_TEventScriptRunner_Update,106 instructions: step the script,
 * honor waits/skip, release its windows and invoke the completion callback. */
void port_TEventScriptRunner_Update(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    /* Skip button (pad bit 8): jump straight to closing the windows. */
    if(!g_u32(ctx,self+EVSCRIPT_SKIP) && guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_MAIN,8)) {
        g_w32(ctx,self+EVSCRIPT_SKIP,1);g_w32(ctx,self+EVSCRIPT_STATE,EVSTATE_CLOSE);
    }
    /* Per-state machine, see EVSTATE_*. */
    switch(g_u32(ctx,self+EVSCRIPT_STATE)) {
    case EVSTATE_SUBSCRIPT:
        if(guest_call(ctx,PSO3_TEventScriptRunner_UpdateSubScript,self))g_w32(ctx,self+EVSCRIPT_STATE,EVSTATE_STEP);
        break;
    case EVSTATE_STEP: {
        while(guest_call(ctx,PSO3_EventScript_Step,self))guest_call(ctx,PSO3_TEventScriptRunner_ResolveBranch,self);
        u32 command=guest_call(ctx,PSO3_EventScript_CurCmd,self);
        if(g_u8(ctx,command))g_w32(ctx,self+EVSCRIPT_STATE,g_u32(ctx,self+EVSCRIPT_SKIP)?EVSTATE_CLOSE:EVSTATE_WAIT);
        break;
    }
    case EVSTATE_WAIT:
        if(!guest_call(ctx,PSO3_TEventScriptRunner_DispatchWaitCmd,self)) {
            if(g_u32(ctx,self+EVSCRIPT_SKIP))g_w32(ctx,self+EVSCRIPT_STATE,EVSTATE_CLOSE);
            else {guest_call(ctx,PSO3_TEventScriptRunner_ResolveBranch,self);g_w32(ctx,self+EVSCRIPT_STATE,EVSTATE_STEP);}
        }
        break;
    case EVSTATE_CLOSE:
        for(unsigned off=EVSCRIPT_WINDOW_0;off<=EVSCRIPT_WINDOW_1;off+=4) {
            u32 p=g_u32(ctx,self+off);
            if(p){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,p);g_w32(ctx,self+off,0);}
        }
        g_w32(ctx,self+EVSCRIPT_STATE,EVSTATE_COUNTDOWN);g_w32(ctx,self+EVSCRIPT_COUNTDOWN,2);break;
    case EVSTATE_COUNTDOWN: {
        u32 old=g_u32(ctx,self+EVSCRIPT_COUNTDOWN);g_w32(ctx,self+EVSCRIPT_COUNTDOWN,old-1);
        if((s32)(old-1)<0) {
            u32 callback=g_u32(ctx,self+EVSCRIPT_CALLBACK);
            /* Retail passes the pre-decrement countdown in r3, not this. */
            if(callback)guest_call(ctx,callback,old);
            g_w32(ctx,self+EVSCRIPT_STATE,EVSTATE_DONE);
        }
        break;
    }
    }
    port_frame_leave(ctx,0x10);
}

/* 80293170 PSO3_EventScript_WaitMessageAdvance,46 instructions: wait for
 * text completion or a confirm button; returns whether the message is busy. */
void port_EventScript_WaitMessageAdvance(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    /* Look up the text object of the current command's window slot. */
    u32 command=guest_call(ctx,PSO3_EventScript_CurCmd,self);
    u32 text=guest_call(ctx,PSO3_Table_GetSlot74,g_u32(ctx,self+EVSCRIPT_WINDOW_0),(u32)g_s16(ctx,command+EVCMD_WINDOW_INDEX));
    /* Text complete (state 3) and confirm pressed: play the sound, drop the wait prompt. */
    if(guest_call(ctx,PSO3_Object_Check40Is3,text) &&
       (guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_MAIN,4) || guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,4))) {
        guest_call(ctx,PSO3_SE_Play_80130608,SE_MESSAGE_ADVANCE,0,0,0);guest_call(ctx,PSO3_TMessageText_SetWaitPrompt,text,0);
    }
    ctx->gpr[3]=guest_call(ctx,PSO3_ShopSeq_HasPendingItems,text)!=0;port_frame_leave(ctx,0x10);
}

/* 802933D0 PSO3_TEventScriptRunner_DispatchWaitCmd,38 instructions:
 * select the retail command-specific wait handler. */
void port_TEventScriptRunner_DispatchWaitCmd(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    u32 command=g_u8(ctx,guest_call(ctx,PSO3_EventScript_CurCmd,self)),result=0;
    if(command<=EVSCRIPT_WAIT_CMD_MAX) {
        u32 branch=g_u32(ctx,EVSCRIPT_WAIT_TABLE+command*4),callee=0;
        switch(branch) {
        case 0x80293410u:callee=PSO3_ShopSeq_HasPendingItemsIfEventCmd;break;
        case 0x8029341Cu:callee=PSO3_EventScript_WaitMessageAdvance;break;
        case 0x80293428u:callee=PSO3_ShopConfirm_UpdateInputIfEventCmd;break;
        case 0x80293434u:callee=PSO3_EventScript_TestCardObjFlag80;break;
        case 0x80293440u:callee=PSO3_Field20_IsZeroViaThunk3;break;
        case 0x8029344Cu:callee=PSO3_Object_TestHighBit;break;
        }
        if(callee)result=guest_call(ctx,callee,self);
    }
    ctx->gpr[3]=result;port_frame_leave(ctx,0x10);
}

/* 80293C64 PSO3_ShopSeq_HasPendingItems,25 instructions: shared message
 * busy predicate. r3=text object; returns a boolean. */
void port_ShopSeq_HasPendingItems(CPUState* ctx) {
    u32 self=ctx->gpr[3],busy=0;port_frame_enter(ctx,0x10);
    if(!(g_u32(ctx,self+MSGTEXT_FLAGS)&4))
        busy=(s32)guest_call(ctx,PSO3_Object_Get10,self+MSGTEXT_SUB90)>0 || g_u32(ctx,self+MSGTEXT_STATE)!=0;
    ctx->gpr[3]=busy;port_frame_leave(ctx,0x10);
}

/* 80295380 PSO3_UiSE_PlayIndex9,22 instructions: resolve one of nine frame
 * sprite elements. r3=index,r4=element output,r5=texture-list output.
 * Despite the inherited name this is an atlas lookup, not a sound player. */
void port_UiSE_PlayIndex9(CPUState* ctx) {
    s32 index=(s32)ctx->gpr[3];u32 out=ctx->gpr[4],tex=ctx->gpr[5];port_frame_enter(ctx,0x10);
    /* Clear the texture-list output, then look up the atlas element for a valid index. */
    g_w32(ctx,tex,0);
    if(index>=0 && index<UI_FRAME_ELEMENT_COUNT)guest_call(ctx,PSO3_AeLayer_GetElement10_8024FC64,global(ctx,-0x4220),g_u32(ctx,UI_FRAME_ELEMENT_TABLE+index*4),out,tex);
    port_frame_leave(ctx,0x10);
}

/* TObject fields (named in readability round 3). */
enum {
    OBJ_VTABLE = 0x18,   /* vtable pointer of every TObject (slot 3 called here) */
};

/* 8029546C PSO3_Field28_Bit1_Thunk2,21 instructions: refresh the global AE
 * layer then test readiness, reloading it after the virtual callback. */
void port_Field28_Bit1_Thunk2(CPUState* ctx) {
    port_frame_enter(ctx,0x10);u32 p=global(ctx,-0x4220),ready=0;
    /* Refresh through the layer's virtual method (vtable slot 3), then re-read the global. */
    if(p) {
        guest_call(ctx,g_u32(ctx,g_u32(ctx,p+OBJ_VTABLE)+12),p);
        ready=guest_call(ctx,PSO3_Field28_Bit1_8024F884,global(ctx,-0x4220))!=0;
    }
    ctx->gpr[3]=ready;port_frame_leave(ctx,0x10);
}

/* 802957DC PSO3_Object_ProcessSub88,14 instructions: render optional prompt. */
void port_Object_ProcessSub88(CPUState* ctx) {
    u32 p=g_u32(ctx,ctx->gpr[3]+MSGTEXT_PROMPT);port_frame_enter(ctx,0x10);
    ctx->gpr[3]=p;child_callback(ctx,p);port_frame_leave(ctx,0x10);
}
/* 80295814 PSO3_TMessageText_PromptHide,11 instructions: render wait prompt
 * only in message state3. */
void port_TMessageText_PromptHide(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    if(g_u32(ctx,self+MSGTEXT_STATE)==MSGSTATE_WAIT_PROMPT)guest_call(ctx,PSO3_Object_ProcessSub88,self);
    port_frame_leave(ctx,0x10);
}
/* 80295AB0 PSO3_Anim_AdvanceFade,31 instructions: advance a message fade,
 * clamp at its endpoint and clear the animation token. */
void port_Anim_AdvanceFade(CPUState* ctx) {
    u32 self=ctx->gpr[3],state=g_u32(ctx,self+MSGTEXT_STATE);
    if(state==MSGSTATE_FADE_IN || state==MSGSTATE_FADE_OUT) {
        float old=g_f32(ctx,self+MSGTEXT_FADE_VALUE),step=g_f32(ctx,ctx->gpr[2]-FADE_STEP_OFF);
        float value=state==MSGSTATE_FADE_IN?(float)(old+step):(float)(old-step);
        float end=g_f32(ctx,ctx->gpr[2]-(state==MSGSTATE_FADE_IN?FADE_END_HIGH_OFF:FADE_END_LOW_OFF));
        union{float f;u32 u;}v={value};g_w32(ctx,self+MSGTEXT_FADE_VALUE,v.u);
        if(state==MSGSTATE_FADE_IN?value>=end:value<=end) {v.f=end;g_w32(ctx,self+MSGTEXT_FADE_VALUE,v.u);g_w32(ctx,self+MSGTEXT_FADE_TOKEN,0);}
    }
}
/* 80295B60 PSO3_Object_ProcessSub80,14 instructions: render optional skin. */
void port_Object_ProcessSub80(CPUState* ctx) {
    u32 p=g_u32(ctx,ctx->gpr[3]+MSGTEXT_SKIN);port_frame_enter(ctx,0x10);
    ctx->gpr[3]=p;child_callback(ctx,p);port_frame_leave(ctx,0x10);
}
/* 8029666C PSO3_TMessageText_OnStreamEnd,13 instructions: select custom
 * window rendering or the built-in nine-piece frame. */
void port_TMessageText_OnStreamEnd(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    guest_call(ctx,(g_u32(ctx,self+MSGTEXT_FLAGS)&MSGTEXT_FLAG_CUSTOM_WINDOW)?PSO3_Object_ProcessSub80:PSO3_SetCharDataReady,self);
    port_frame_leave(ctx,0x10);
}

/* 802BF894 PSO3_Scene24_Tutorial_Tick,34 instructions: tutorial scene frame,
 * including input, tasks, disc errors and transitions. */
void port_Scene24_Tutorial_Tick(CPUState* ctx) {
    port_frame_enter(ctx,0x10);
    guest_call(ctx,PSO3_Nj_ApplyViewport_8038B558);guest_call(ctx,PSO3_Pad_Update_800C97E8);guest_call(ctx,PSO3_Input_UpdateFrame_800C9790);
    guest_call(ctx,PSO3_ObjList_PreUpdate_Stub_80133498,G_GAME_SPECIALCAM_OBJ);guest_call(ctx,PSO3_Task_UpdateWithLayerMask_80133E70,G_GAME_SPECIALCAM_OBJ);
    guest_call(ctx,PSO3_ObjList_Draw_80133834,G_GAME_SPECIALCAM_OBJ);guest_call(ctx,PSO3_ObjList_Present_80133440,G_GAME_SPECIALCAM_OBJ);
    guest_call(ctx,PSO3_FileServer_AsyncReadUpdate_8004DBB0);guest_call(ctx,PSO3_Sound_FrameUpdate_80130860);
    if((s8)guest_call(ctx,PSO3_Disc_PollError_800C96DC))guest_call(ctx,PSO3_Scene_ReturnToSaved);
    if(guest_call(ctx,PSO3_Loader_WaitIdleThenIsReady_8004D418))guest_call(ctx,PSO3_Scene_Request_8000EA98,0);
    guest_call(ctx,PSO3_Frame_End_800FC81C);port_frame_leave(ctx,0x10);
}

/* 802BFA10 PSO3_TCardTutorialMain_Step_RunScript,37 instructions: create
 * the lesson script and move back to the selector when it finishes. */
void port_TCardTutorialMain_Step_RunScript(CPUState* ctx) {
    u32 self=ctx->gpr[3],script=g_u32(ctx,self+TUTMAIN_SCRIPT);port_frame_enter(ctx,0x10);
    /* No script yet: allocate and construct it. */
    if(!script) {
        u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,TUTSCRIPT_OBJ_SIZE);
        if(p)p=guest_call(ctx,PSO3_TTutorialScript_Ctor,p,g_u32(ctx,self+TUTMAIN_SCRIPT_ARG),self+TUTMAIN_FILENAME,TUTSCRIPT_DATA,0);
        g_w32(ctx,self+TUTMAIN_SCRIPT,p);
    /* Script finished (state 5): delete it and go back to the selector. */
    } else if(guest_call(ctx,PSO3_Object_Check98Is5,script)) {
        guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,g_u32(ctx,self+TUTMAIN_SCRIPT));g_w32(ctx,self+TUTMAIN_SCRIPT,0);g_w32(ctx,self+TUTMAIN_STATE,TUTSTATE_LESSON);
    }
    port_frame_leave(ctx,0x10);
}
/* 802BFAA4 PSO3_TCardTutorialMain_Step_RunLesson,52 instructions: create
 * lesson selector, retain selected package/script or fade out on cancel. */
void port_TCardTutorialMain_Step_RunLesson(CPUState* ctx) {
    u32 self=ctx->gpr[3],selector=g_u32(ctx,self+TUTMAIN_SELECTOR);port_frame_enter(ctx,0x10);
    /* No selector yet: allocate and construct it. */
    if(!selector) {
        u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,TUTSELECTOR_OBJ_SIZE);
        if(p)p=guest_call(ctx,PSO3_IllustDemo_CreateWithPackage,p,self,g_u32(ctx,self+TUTMAIN_LESSON_ARG),g_u32(ctx,self+TUTMAIN_PKG_A),g_u32(ctx,self+TUTMAIN_PKG_B));
        g_w32(ctx,self+TUTMAIN_SELECTOR,p);
    /* Selector closed: keep the chosen lesson, or fade out when cancelled. */
    } else if(guest_call(ctx,PSO3_Object_Get38,selector)) {
        if(guest_call(ctx,PSO3_Object_Get3c,g_u32(ctx,self+TUTMAIN_SELECTOR))) {
            guest_call(ctx,PSO3_Object_GetPair30,g_u32(ctx,self+TUTMAIN_SELECTOR),self+TUTMAIN_PKG_A,self+TUTMAIN_PKG_B);
            guest_call(ctx,PSO3_Text_FormatLangFilename,g_u32(ctx,self+TUTMAIN_SELECTOR),self+TUTMAIN_FILENAME);g_w32(ctx,self+TUTMAIN_STATE,TUTSTATE_SCRIPT);
        } else {guest_call(ctx,PSO3_UiFade_Start,g_u32(ctx,self+TUTMAIN_FADE),0,5);g_w32(ctx,self+TUTMAIN_STATE,TUTSTATE_FADE_OUT);}
        guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,g_u32(ctx,self+TUTMAIN_SELECTOR));g_w32(ctx,self+TUTMAIN_SELECTOR,0);
    }
    port_frame_leave(ctx,0x10);
}
/* 802BFC54 PSO3_TCardTutorialMain_Update,43 instructions: dispatch loading,
 * fade, selector, script and exit states. */
void port_TCardTutorialMain_Update(CPUState* ctx) {
    u32 self=ctx->gpr[3],state=g_u32(ctx,self+TUTMAIN_STATE);port_frame_enter(ctx,0x10);
    switch(state) {
    case TUTSTATE_LOAD:guest_call(ctx,PSO3_TCardTutorialMain_Step_LoadPackage,self);break;
    case TUTSTATE_FADE_IN:case TUTSTATE_FADE_OUT:
        if(!guest_call(ctx,PSO3_Field20_IsZero,g_u32(ctx,self+TUTMAIN_FADE)))g_w32(ctx,self+TUTMAIN_STATE,state+1);
        break;
    case TUTSTATE_LESSON:guest_call(ctx,PSO3_TCardTutorialMain_Step_RunLesson,self);break;
    case TUTSTATE_SCRIPT:guest_call(ctx,PSO3_TCardTutorialMain_Step_RunScript,self);break;
    default:guest_call(ctx,PSO3_Scene_Request_8000EA98,2);break;
    }
    port_frame_leave(ctx,0x10);
}
