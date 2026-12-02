/* Batch13: shared PAL menu windows, HUD frames, item effects and render lists.
 * Guest structures remain big-endian; one code path serves all source discs. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
static const u32 FN13_GetEntry=PSO3_TWindowBase_GetEntry, FN13_GetText=PSO3_WEntry_GetText, FN13_EntryMask2_10=PSO3_Object_Mask2_10;
static const u32 FN13_Clear2BitsB=PSO3_Object_Clear2BitsB, FN13_OpenWithSE=PSO3_TWindow_OpenWithSE, FN13_BeginClose=PSO3_Window_BeginClose;
static const u32 FN13_LayoutClear=PSO3_LayoutElem_Clear_8024EEE4, FN13_GetPlayerObj=PSO3_Battle_GetPlayerObj_801EC080, FN13_Participating=PSO3_Battle_IsPlayerParticipating_801EB3B0;
static const u32 FN13_DistXZSq=PSO3_Vec3_DistXZSq_8009F360, FN13_RectPtr=PSO3_TCAeFrm_GetRectPtr_802132E4;

/* Float constants in the game's constant pool (r2-relative). */
#define F32_GLOW_STEP      (GUEST_R2-0x7298)  /* f32 0.03: glow fade step per frame */
#define F32_GLOW_MAX       (GUEST_R2-0x729C)  /* f32 1.0: glow upper limit */
#define F32_GLOW_MIN       (GUEST_R2-0x72A0)  /* f32 0.0: glow lower limit */
#define F32_ASPECT_LIMIT   (GUEST_R2-0x6274)  /* f32 0.0: aspect scale limit for reopening a window */
#define F32_RAMP_DEFAULT   (GUEST_R2-0x6E50)  /* f32 0.0: default value of the float table */
#define F32_ENTRY_MAX_WIDTH (GUEST_R2-0x5DDC) /* f32 0.0: width clamp / reset value of a text entry */
#define F32_MENU_TOP_Y     (GUEST_R2-0x5C90)  /* f32 0.0: first entry y / slide target without a pending entry */
#define F32_MENU_SPACING   (GUEST_R2-0x5C74)  /* f32 2.0: spacing between menu entries */
#define F32_HALF           (GUEST_R2-0x5C80)  /* f32 0.5 */
#define F64_MENU_MIN_HEIGHT G_F64_MENU_MIN_HEIGHT       /* f64 0.0: entries not taller than this take no row */
#define F64_INT_MAGIC      G_F64_INT_MAGIC        /* f64 0x4330000000000000: int-to-double conversion bias (2^52) */
#define CAMERA_ZONE_MASKS  G_CAMERA_ZONE_MASKS        /* camera zone masks: 0xA00 bytes per map, 0x100 per zone */
#define SE_WINDOW_OPEN    0x5142Cu            /* sound effect id: window open */
enum { RECT_PLAYER=4 };    /* s16 in the frame rect: player index of the panel */
enum { OBJ_POSITION=0x38 };/* vec3 position of a player / field object */

static u32 virtual_method(CPUState* ctx,u32 object,u32 vtable_field,u32 slot){
    return g_u32(ctx,g_u32(ctx,object+vtable_field)+slot);
}
static void store_f32_13(CPUState* ctx,u32 at,f64 value){g_w32(ctx,at,lf_f32bits((f32)value));}

/** 8019620C PSO3_EffSlot_Dispatch (35 instructions).
 * r3..r8 = effect setup arguments. Looks up the active effect slot and forwards to the
 * indirect-texture setup (the Alt variant when r6 != 0). Returns the callee's result. */
void port_EffSlot_Dispatch(CPUState* ctx){
    u32 a=ctx->gpr[4],b=ctx->gpr[5],alt=ctx->gpr[6],c=ctx->gpr[7],d=ctx->gpr[8];
    s32 slot=(s8)guest_call(ctx,PSO3_Global5CF4_CheckActiveAndMode);
    if(slot==-1)return;
    u32 effect=g_u32(ctx,G_EFFECT_SLOTS+((u32)slot<<2));
    if(!effect){ctx->gpr[3]=0;return;}
    if(alt)guest_call(ctx,PSO3_Gx_SetupIndirectTextureAlt,effect,c,a,b);
    else guest_call(ctx,PSO3_Gx_SetupIndirectTexture,effect,a,b,d);
}

/* Shared body of the three TCAeFrm slot draw helpers: draw slot r5 of r3 through the
 * frame vtable entry when it has no owner and is not hidden. Returns 1 when drawn. */
static void draw_slot13(CPUState* ctx,u32 vtable_slot){
    u32 context=ctx->gpr[3],argument=ctx->gpr[4],index=ctx->gpr[5];
    u32 frame=guest_call(ctx,PSO3_BattleCtx_GetSlotEntry5910_8021CA44,context,index),drawn=0;
    if(frame&&!guest_call(ctx,PSO3_TCAeFrm_HasOwner_802132EC)&&!guest_call(ctx,PSO3_Object_Check6cPositive,frame))
        drawn=guest_call(ctx,virtual_method(ctx,frame,0x88,vtable_slot),frame,argument)!=0;
    ctx->gpr[3]=drawn;
}
/** 8021A58C PSO3_TCAeFrm_DrawSlotIfOwnerA (32 instructions). Vtable entry +0x14. */
void port_TCAeFrm_DrawSlotIfOwnerA(CPUState* ctx){draw_slot13(ctx,0x14);}
/** 8021A50C PSO3_TCAeFrm_DrawSlotIfOwnerB (32 instructions). Vtable entry +0x0C. */
void port_TCAeFrm_DrawSlotIfOwnerB(CPUState* ctx){draw_slot13(ctx,0x0C);}
/** 8021A48C PSO3_TCAeFrm_DrawSlotIfOwnerC (32 instructions). Vtable entry +0x10. */
void port_TCAeFrm_DrawSlotIfOwnerC(CPUState* ctx){draw_slot13(ctx,0x10);}

/* Prop3 fields (named in readability round 3). */
enum {
    PROP3_ATTACHED = 0x10,   /* u32[3] the three attached prop objects */
};

/** 80256810 PSO3_StageComp_Prop_80256ae8_Render (38 instructions).
 * r3 = prop group. When 3D rendering is enabled, renders its three props inside a saved
 * Ninja state with render flag 0x400 set. No result. */
void port_StageComp_Prop_80256ae8_Render(CPUState* ctx){
    u32 group=ctx->gpr[3],sp=port_frame_enter(ctx,0x40);
    if(g_u32(ctx,G_NJ_DRAW_MODE)&2){
        guest_call(ctx,PSO3_NjStateSave_Ctor_8022199C,sp+8);
        g_w32(ctx,G_NJ_RENDER_MODE,g_u32(ctx,G_NJ_RENDER_MODE)|0x400);
        for(u32 i=0;i<3;i++)if(guest_call(ctx,PSO3_StageComp_Prop_80256ae8_GetPropByIndex,group,i)){
            u32 prop=g_u32(ctx,group+PROP3_ATTACHED+i*4);
            guest_call(ctx,virtual_method(ctx,prop,0x24,0xC),prop);
        }
        guest_call(ctx,PSO3_NjStateSave_Dtor_80221934,sp+8,0xFFFFFFFFu);
    }
    port_frame_leave(ctx,0x40);
}

/** 802CFB2C PSO3_TMatrixRenderer_Render (36 instructions).
 * r3 = matrix renderer. Draws each 0x40-byte entry (matrix, then model with scale +0x30,
 * model +0x34 and texture list +0x38) between push/pop matrix. No result. */
void port_TMatrixRenderer_Render(CPUState* ctx){
    enum { ENTRIES=0x1C, COUNT=0x20, STRIDE=0x40, ENTRY_SCALE=0x30, ENTRY_MODEL=0x34, ENTRY_TEXLIST=0x38 };
    u32 renderer=ctx->gpr[3];
    if(!(g_u32(ctx,G_NJ_DRAW_MODE)&2))return;
    for(s32 i=0;i<(s32)g_u32(ctx,renderer+COUNT);i++){
        guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx,PSO3_Nj_SetMatrix_803879A8,0,g_u32(ctx,renderer+ENTRIES)+(u32)i*STRIDE);
        u32 entry=g_u32(ctx,renderer+ENTRIES)+(u32)i*STRIDE;
        f64 scale=g_f32(ctx,entry+ENTRY_SCALE);ctx->fpr[1]=scale;ctx->ps1[1]=scale;
        guest_call(ctx,PSO3_Model_IteratePrimitivesWithTexList,g_u32(ctx,entry+ENTRY_MODEL),g_u32(ctx,entry+ENTRY_TEXLIST));
        guest_call(ctx,PSO3_Nj_PopMatrix_80388200);
    }
}

/** 8026307C PSO3_TCAeLayEPanel_IsBlinkOn (38 instructions).
 * r3 = panel frame. Always on for player states 1, 3, 7 and 8; otherwise blinks on during
 * the second half of each 60-frame cycle. Returns 0/1. */
void port_TCAeLayEPanel_IsBlinkOn(CPUState* ctx){
    u32 frame=ctx->gpr[3];
    /* Player index of this panel, from the frame rect. */
    u32 rect=guest_call(ctx,FN13_RectPtr);
    s32 player=g_s16(ctx,rect+RECT_PLAYER);
    /* Look up that player's state. */
    u32 item=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,frame);
    s32 state=(s32)guest_call(ctx,PSO3_Object_GetAt5e08_801E06D0,item,(u32)player);
    /* States 1, 3, 7, 8: always on. */
    if(state==1||state==3||state==7||state==8){ctx->gpr[3]=1;return;}
    /* Otherwise on during the second half of each 60-frame cycle. */
    u32 tick=guest_call(ctx,PSO3_Global_Get164OrNull_802296B8);
    ctx->gpr[3]=tick%60u>30u;
}

/** 8007A39C PSO3_TItemEquip_GetHoldMode (34 instructions).
 * r3 = equipped item. Returns 0/1/2 for the owner's action mask bits 0x20/0x40/0x80,
 * or -1 when none (or no owner). */
void port_TItemEquip_GetHoldMode(CPUState* ctx){
    enum { OWNER=0xF0, MASK_MODE0=0x20, MASK_MODE1=0x40, MASK_MODE2=0x80 };
    u32 item=ctx->gpr[3];s32 mode=-1;
    /* Only an equipped item with an owner has a hold mode: first matching action mask bit wins. */
    if(g_u32(ctx,item+OWNER)){
        if(guest_call(ctx,PSO3_TObjPlayer_ActionMaskTest,g_u32(ctx,item+OWNER),MASK_MODE0))mode=0;
        else if(guest_call(ctx,PSO3_TObjPlayer_ActionMaskTest,g_u32(ctx,item+OWNER),MASK_MODE1))mode=1;
        else if(guest_call(ctx,PSO3_TObjPlayer_ActionMaskTest,g_u32(ctx,item+OWNER),MASK_MODE2))mode=2;
    }
    ctx->gpr[3]=(u32)mode;
}

/** 8007AFC4 PSO3_TItemDualTrail_StepGlowFade (41 instructions).
 * r3 = dual-trail item. Steps the glow (+0x1D0) up or down by flag 0x2000000 and flips the
 * flag at the upper/lower limits. No result. */
void port_TItemDualTrail_StepGlowFade(CPUState* ctx){
    enum { GLOW=0x1D0 };const u32 FADING=0x2000000u;
    u32 item=ctx->gpr[3];
    u32 fading=guest_call(ctx,PSO3_TItemEffCane_TestFlags1C0_80063BCC,item,FADING);
    f64 glow=g_f32(ctx,item+GLOW),step=g_f32(ctx,F32_GLOW_STEP);
    store_f32_13(ctx,item+GLOW,fading?glow-step:glow+step);
    f64 high=g_f32(ctx,F32_GLOW_MAX);
    if(high<=g_f32(ctx,item+GLOW)){
        g_w32(ctx,item+GLOW,g_u32(ctx,F32_GLOW_MAX));
        guest_call(ctx,PSO3_TItem_OrFlags1C0,item,FADING);
    }
    f64 low=g_f32(ctx,F32_GLOW_MIN);
    if(g_f32(ctx,item+GLOW)<=low){
        g_w32(ctx,item+GLOW,g_u32(ctx,F32_GLOW_MIN));
        guest_call(ctx,PSO3_Object_Clear1c0,item,FADING);
    }
}

/** 8015726C PSO3_TWindowCtrlScreen_Render (40 instructions).
 * No arguments: renders the window controller's screen layer, chat backdrop and the four
 * per-player window layers with fog disabled. */
void port_TWindowCtrlScreen_Render(CPUState* ctx){
    enum { LAYER_STRIDE=0x1C, LAYER_COUNT=4 };
    const u32 RENDER_CHILDREN=PSO3_TObject_RenderChildren_80134750,SET_LAYER=PSO3_Global_Set4fbc,LAYERS=G_CHAT_LOG_LISTS;
    /* Nothing to draw while the layout flag is set. */
    if(!guest_call(ctx,PSO3_UiLayout_IsFlag0Clear))return;
    guest_call(ctx,PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
    u32 slot=guest_call(ctx,PSO3_Lobby_GetNthPlayerSlot)&0xFFFF;
    /* Fog off, then the screen layer, chat backdrop and full-screen view reset. */
    guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);
    guest_call(ctx,PSO3_Fog_Disable_800FB938);
    guest_call(ctx,RENDER_CHILDREN,g_u32(ctx,G_WINCTRL_SUB_ROOT_CHILD));
    guest_call(ctx,PSO3_TWindowCtrlScreen_DrawChatLogBackdrop,slot);
    guest_call(ctx,PSO3_Gx_ResetFullScreenView_8001E7A8);
    guest_call(ctx,PSO3_TWindowCtrlScreen_EmptyStub,slot);
    /* One window layer per player: select the layer, render its children, restore layer 6. */
    for(u32 i=0;i<LAYER_COUNT;i++){
        guest_call(ctx,SET_LAYER,i);
        guest_call(ctx,RENDER_CHILDREN,g_u32(ctx,LAYERS+i*LAYER_STRIDE));
        guest_call(ctx,SET_LAYER,6);
    }
    /* Restore screen shift and fog. */
    guest_call(ctx,PSO3_Gx_ApplyScreenShift_8001E674);
    guest_call(ctx,PSO3_Fog_Enable_800FB95C);
}

/** 800C8FF8 PSO3_Player_CheckOutOfRange (31 instructions).
 * No arguments. Returns 1 when any of the four pads has buttons held or an analog value
 * outside the +/-40 dead zone, else 0. */
void port_Player_CheckOutOfRange(CPUState* ctx){
    enum { PAD_COUNT=4, PAD_BUTTONS=0x10, PAD_ANALOG_18=0x18, PAD_ANALOG_1A=0x1A, PAD_STICK_X=0x1C, PAD_STICK_Y=0x1E, DEAD_ZONE=0x28 };
    const u32 PADS=G_BATTLE_CARD_TABLE;
    /* Any pad with buttons held or an analog value outside the dead zone counts as input. */
    for(u32 i=0;i<PAD_COUNT;i++){
        u32 pad=g_u32(ctx,PADS+i*4);
        s32 x=g_s16(ctx,pad+PAD_STICK_X),y=g_s16(ctx,pad+PAD_STICK_Y);
        if(g_u32(ctx,pad+PAD_BUTTONS)||g_u16(ctx,pad+PAD_ANALOG_18)>=DEAD_ZONE||g_u16(ctx,pad+PAD_ANALOG_1A)>=DEAD_ZONE||
           x>=DEAD_ZONE||x<=-DEAD_ZONE||y>=DEAD_ZONE||y<=-DEAD_ZONE){ctx->gpr[3]=1;return;}
    }
    ctx->gpr[3]=0;
}

/** 8016FAC8 PSO3_TWindowMessage_AdvanceReadCursor (46 instructions).
 * r3 = message window. Skips past already-read entries (text with mask bit 0x10), wrapping
 * at +0x90 and stopping at the write cursor +0x74; clears each new entry's flag 8. */
void port_TWindowMessage_AdvanceReadCursor(CPUState* ctx){
    enum { READ=0x78, WRITE=0x74, COUNT=0x90, FLAGS=0x80 };
    u32 window=ctx->gpr[3];
    u32 entry=guest_call(ctx,FN13_GetEntry,window,g_u32(ctx,window+READ));
    while(guest_call(ctx,FN13_GetText,entry)&&guest_call(ctx,FN13_EntryMask2_10,entry)){
        s32 read=(s32)g_u32(ctx,window+READ)+1;
        g_w32(ctx,window+READ,(u32)read);
        if(read>=(s32)g_u32(ctx,window+COUNT))g_w32(ctx,window+READ,0);
        if(g_u32(ctx,window+READ)==g_u32(ctx,window+WRITE))return;
        entry=guest_call(ctx,FN13_GetEntry,window,g_u32(ctx,window+READ));
        u32 at=g_u32(ctx,window+FLAGS)+(g_u32(ctx,window+READ)<<3),flags=g_u32(ctx,at);
        if(flags&8){g_w32(ctx,at,flags&~8u);guest_call(ctx,FN13_Clear2BitsB);}
    }
}

/** 8014EBA8 PSO3_TWindow_OpenWithSE (42 instructions).
 * r3 = window. Cancels a pending close or marks a reopen; otherwise opens the window (flags
 * 3), resetting +0x60 when the aspect scale exceeds the limit, with the open sound unless
 * muted (flag 0x20). No result. */
void port_TWindow_OpenWithSE(CPUState* ctx){
    enum { FLAGS=0x30, ASPECT_INDEX=0x20, SLIDE_FRAMES=0x60 };
    u32 window=ctx->gpr[3],flags=g_u32(ctx,window+FLAGS);
    if(flags&1){g_w32(ctx,window+FLAGS,flags&~4u);return;}
    if(flags&2){g_w32(ctx,window+FLAGS,flags|4u);return;}
    guest_call(ctx,PSO3_Video_GetAspectScale,(u32)g_s16(ctx,window+ASPECT_INDEX));
    if(ctx->fpr[1]>g_f32(ctx,F32_ASPECT_LIMIT))g_w32(ctx,window+SLIDE_FRAMES,0);
    g_w32(ctx,window+FLAGS,g_u32(ctx,window+FLAGS)|3u);
    if(!(g_u32(ctx,window+FLAGS)&0x20))guest_call(ctx,PSO3_SE_Play_80130608,SE_WINDOW_OPEN,0,0,0);
    guest_call(ctx,PSO3_TAdDrawLineTask_ClearFlag10_80018220,window);
}

/** 80158294 PSO3_Window_OpenWithSEForPlayer (33 instructions).
 * r3 = window owner. Opens its window (+0x2C) while the player is outside battle and the
 * owner's hide bits are clear, otherwise begins closing it. No result. */
void port_Window_OpenWithSEForPlayer(CPUState* ctx){
    enum { OWNER_WINDOW=0x2C, OWNER_PLAYER=0x20 };
    u32 owner=ctx->gpr[3];
    /* No window, or window masked: nothing to do. */
    if(!g_u32(ctx,owner+OWNER_WINDOW))return;
    if(guest_call(ctx,PSO3_Object_Mask4_4,g_u32(ctx,owner+OWNER_WINDOW)))return;
    /* Open while the player is not in battle and the owner is not hidden, else close. */
    int open=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,g_u32(ctx,owner+OWNER_PLAYER))&&
             !guest_call(ctx,PSO3_Object_Get1cHalfBit0B,owner)&&!guest_call(ctx,PSO3_Object_Get1cHalfBit3,owner);
    guest_call(ctx,open?FN13_OpenWithSE:FN13_BeginClose,g_u32(ctx,owner+OWNER_WINDOW));
}

/** 80157FE4 PSO3_Window_OpenWithSEAtLayout (36 instructions).
 * r3 = window owner. Closes the window (+0x28) when hidden; otherwise opens it and moves it
 * to layout widget 0x21 or 0x20. No result. */
void port_Window_OpenWithSEAtLayout(CPUState* ctx){
    enum { OWNER_WINDOW=0x28, WIDGET_ALT=0x21, WIDGET_MAIN=0x20 };
    u32 owner=ctx->gpr[3];
    if(!g_u32(ctx,owner+OWNER_WINDOW))return;
    /* Hidden: begin closing. */
    if(guest_call(ctx,PSO3_Object_Get1cHalfBit0B)){guest_call(ctx,FN13_BeginClose,g_u32(ctx,owner+OWNER_WINDOW));return;}
    /* Otherwise open, then move the window to the position of the layout widget. */
    guest_call(ctx,FN13_OpenWithSE,g_u32(ctx,owner+OWNER_WINDOW));
    u32 widget=guest_call(ctx,PSO3_Object_QuerySub24,owner)?WIDGET_ALT:WIDGET_MAIN;
    u32 position=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,widget);
    guest_call(ctx,PSO3_Object_SetPairAndState,g_u32(ctx,owner+OWNER_WINDOW),position);
}

/** 802E6F28 PSO3_TCardTextMan_Update (38 instructions).
 * r3 = card text manager. Counts down the 16 text lifetimes and destroys expired texts.
 * No result. */
void port_TCardTextMan_Update(CPUState* ctx){
    enum { TEXT=0x1C, TIMER=0x9C, ID=0x5C, TEXT_COUNT=16 };
    u32 manager=ctx->gpr[3];
    for(u32 i=0;i<TEXT_COUNT;i++){
        u32 slot=manager+i*4;
        if(!g_u32(ctx,slot+TEXT))continue;
        /* Count the lifetime down; the text expires when it was already 0. */
        u32 timer=g_u32(ctx,slot+TIMER);
        g_w32(ctx,slot+TIMER,timer-1);
        if(timer)continue;
        /* Destroy the text through its vtable and free the slot. */
        u32 text=g_u32(ctx,slot+TEXT);
        if(text)guest_call(ctx,virtual_method(ctx,text,0x18,8),text,1);
        g_w32(ctx,slot+TEXT,0);g_w32(ctx,slot+TIMER,0);g_w32(ctx,slot+ID,0xFFFFFFFFu);
    }
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_EMBEDDED = 0x1C,   /* TAeLayer: embedded layout element */
};

/** 802F406C PSO3_TWindowTacticalSituation_ClearAllElements (38 instructions).
 * r3 = tactical-situation window: clears its seven layout elements. No result. */
void port_TWindowTacticalSituation_ClearAllElements(CPUState* ctx){
    enum { TACSIT_LAYER=0x28 };  /* TWindowTacticalSituation: layer object */
    static const u32 elements[7]={0x43,0x46,0x4B,0x4C,0x4D,0x44,0x45};
    u32 window=ctx->gpr[3];
    for(int i=0;i<7;i++)guest_call(ctx,FN13_LayoutClear,g_u32(ctx,window+TACSIT_LAYER)+AELAYER_EMBEDDED,elements[i]);
}

/** 80215C54 PSO3_TCAeFrmPlayer_Update (30 instructions).
 * r3 = player frame. Base update, frame counter, then frame kind = the player index, or 4
 * while that player participates. No result. */
void port_TCAeFrmPlayer_Update(CPUState* ctx){
    enum { FRAME_TICKS=0xD8, FRAME_PLAYER=0x28, KIND_PARTICIPATING=4 };
    u32 frame=ctx->gpr[3];
    /* Base update and frame counter. */
    guest_call(ctx,PSO3_TCAeFrm_Update_8021DAD0,frame);
    g_w32(ctx,frame+FRAME_TICKS,g_u32(ctx,frame+FRAME_TICKS)+1);
    u32 item=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,frame);
    guest_call(ctx,PSO3_Object_GetAt5e08_801E06D0,item,(u32)g_s16(ctx,frame+FRAME_PLAYER));
    /* Kind = player index, or 4 while that player participates. */
    s32 kind=g_s16(ctx,frame+FRAME_PLAYER);
    if(guest_call(ctx,FN13_GetPlayerObj,(u32)kind)&&guest_call(ctx,FN13_Participating))kind=KIND_PARTICIPATING;
    guest_call(ctx,PSO3_TCAeFrm_SetKind38_80213070,frame,(u32)kind);
}

/** 8020A074 PSO3_CFigure_IsOwnPlayerEligible (30 instructions).
 * r3 = creature figure. Returns 1 when its card slot's player is active and participating. */
void port_CFigure_IsOwnPlayerEligible(CPUState* ctx){
    guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,ctx->gpr[3],0xFFFFFFFFu);
    u32 sub=guest_call(ctx,PSO3_CardSlot_GetSubD8_80144FA0);
    s32 player=g_s8(ctx,sub);
    u32 eligible=0;
    if(guest_call(ctx,PSO3_Battle_IsPlayerActive_801EB9E4,(u32)player))
        eligible=guest_call(ctx,FN13_GetPlayerObj,(u32)player)&&guest_call(ctx,FN13_Participating);
    ctx->gpr[3]=eligible;
}

/** 8005D5B4 PSO3_TItem_BuildItemRecord (47 instructions).
 * r3 = item, r4 = record. Clears the record, copies item code bytes and id, lets the item
 * fill its data (vtable +0x48), then adds the text value and type/nibble flags. Returns 1
 * (0 without a record). */
void port_TItem_BuildItemRecord(CPUState* ctx){
    enum { CODE=0xEC, ID=0xD8, FLAGS=0xDC, VALUE=0xE8, NIBBLE=0xEA, RECORD_ID=0xC, CODE_BYTES=3, HAS_VALUE=0x100, HAS_TYPE=0x400 };
    u32 item=ctx->gpr[3],record=ctx->gpr[4];
    if(!record){ctx->gpr[3]=0;return;}
    /* Clear the record, copy the 3 code bytes and the id. */
    guest_call(ctx,PSO3_ClearCardEventData,record);
    for(u32 i=0;i<CODE_BYTES;i++)g_w8(ctx,record+i,(u8)g_u8(ctx,item+CODE+i));
    g_w32(ctx,record+RECORD_ID,g_u32(ctx,item+ID));
    /* Let the item fill in its own data. */
    guest_call(ctx,virtual_method(ctx,item,0x18,0x48),item,record);
    /* Optional text value and type/nibble flags. */
    if(g_u32(ctx,item+FLAGS)&HAS_VALUE)guest_call(ctx,PSO3_TextEntry_SetValue,record,g_u16(ctx,item+VALUE));
    if(g_u32(ctx,item+FLAGS)&HAS_TYPE){
        guest_call(ctx,PSO3_Record_SetTypeFlag,record);
        guest_call(ctx,PSO3_Record_SetNibbleFlag,record,(u32)g_s8(ctx,item+NIBBLE));
    }
    ctx->gpr[3]=1;
}

/* Array fields (named in readability round 3). */
enum {
    ARRAY_RAMP_TABLE = 0x40,   /* embedded 10-entry float ramp table (Object_Set0I / GetAt8B) */
    ARRAY_RAMP_DEFAULT = 0x18,   /* f32 default ramp value (copy of F32_RAMP_DEFAULT) */
};

/** 8009B838 PSO3_Array_BuildFloatRamp (30 instructions).
 * r3 = owner. Resets the 10-entry table at +0x40 to the default float with id 0xFFFF. */
void port_Array_BuildFloatRamp(CPUState* ctx){
    const u32 GET_AT=PSO3_Object_GetAt8B;
    u32 owner=ctx->gpr[3];
    guest_call(ctx,PSO3_Object_Set0I,owner+ARRAY_RAMP_TABLE,0);
    g_w32(ctx,owner+ARRAY_RAMP_DEFAULT,g_u32(ctx,F32_RAMP_DEFAULT));
    for(u32 i=0;i<10;i++){
        guest_call(ctx,GET_AT,owner+ARRAY_RAMP_TABLE,i);
        f64 value=g_f32(ctx,F32_RAMP_DEFAULT);ctx->fpr[1]=value;ctx->ps1[1]=value;
        guest_call(ctx,PSO3_Object_SetFloat4B);
        u32 entry=guest_call(ctx,GET_AT,owner+ARRAY_RAMP_TABLE,i);
        guest_call(ctx,PSO3_Object_SetHalf0H,entry,0xFFFF);
    }
}

/** 800B94D0 PSO3_TObjCardCityDoor_AnyPlayerWithinRadius (34 instructions).
 * f1 = squared radius, r4 = position. Returns 1 when a walking player (state 0 or 0x12)
 * is within the radius on the XZ plane. */
void port_TObjCardCityDoor_AnyPlayerWithinRadius(CPUState* ctx){
    enum { PLAYER_SLOTS=4, STATE_WALKING_A=0, STATE_WALKING_B=0x12 };
    f64 radius=ctx->fpr[1];u32 position=ctx->gpr[4];
    for(u32 slot=0;slot<PLAYER_SLOTS;slot++){
        u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,slot);
        if(!player)continue;
        /* Only walking players count. */
        s32 state=(s32)guest_call(ctx,PSO3_TObjPlayer_Get3DC);
        if(state!=STATE_WALKING_A&&state!=STATE_WALKING_B)continue;
        /* Squared XZ distance to the door position against the squared radius. */
        guest_call(ctx,FN13_DistXZSq,position,player+OBJ_POSITION);
        if(ctx->fpr[1]<radius){ctx->gpr[3]=1;return;}
    }
    ctx->gpr[3]=0;
}

/** 8026BB98 PSO3_CameraZone_Select (60 instructions).
 * r3 = camera. Picks the first camera zone whose 16x16 mask covers every active cell
 * (+0xDC grid); falls back to the last zone. Remembers the previous zone at +0xD8. */
void port_CameraZone_Select(CPUState* ctx){
    enum { PREVIOUS=0xD8, CURRENT=0xD4, MAP=0xC4, CELLS=0xDC, MAP_STRIDE=0xA00, ZONE_STRIDE=0x100, GRID=16, CELL_ROW_STRIDE=0x40, MASK_ROW_STRIDE=0x10 };
    u32 camera=ctx->gpr[3];
    /* Remember the previous zone. */
    g_w32(ctx,camera+PREVIOUS,g_u32(ctx,camera+CURRENT));
    /* Try each zone in order: its mask must cover every active cell of the grid. */
    s32 zones=g_s8(ctx,G_DIR_COPY_BYTE);
    for(s32 zone=0;zone<zones;zone++){
        u32 mask=CAMERA_ZONE_MASKS+g_u32(ctx,camera+MAP)*MAP_STRIDE+(u32)zone*ZONE_STRIDE;
        int covers=1;
        for(u32 row=0;covers&&row<GRID;row++)
            for(u32 column=0;covers&&column<GRID;column++)
                if(g_u32(ctx,camera+row*CELL_ROW_STRIDE+CELLS+column*4)&&!g_s8(ctx,mask+row*MASK_ROW_STRIDE+column))covers=0;
        if(covers){g_w32(ctx,camera+CURRENT,(u32)zone);return;}
    }
    /* No zone covers them: fall back to the last one. */
    g_w32(ctx,camera+CURRENT,(u32)(zones-1));
}

/** 80263240 PSO3_TCAeLayEPanel_FillPlayerCounters (45 instructions).
 * r3 = panel frame. Fills the two labelled player counters (fields 0x228 and 0x230).
 * No result. */
void port_TCAeLayEPanel_FillPlayerCounters(CPUState* ctx){
    enum { PANEL_LAYOUT=0x90 };
    const u32 SET_TEXT=PSO3_LayoutElem_SetTextByIndex_8024EFF0,SET_NUMBER=PSO3_LayoutElem_SetGlyphNumber;
    u32 frame=ctx->gpr[3];
    u32 rect=guest_call(ctx,FN13_RectPtr);
    /* Player of this panel; nothing to fill without one. */
    u32 player=guest_call(ctx,FN13_GetPlayerObj,(u32)g_s16(ctx,rect+RECT_PLAYER));
    if(!player)return;
    /* First counter: label 0x87, then the number from player field 0x228. */
    guest_call(ctx,SET_TEXT,g_u32(ctx,frame+PANEL_LAYOUT),0x9D,0x87);
    rect=guest_call(ctx,FN13_RectPtr,frame);
    u32 value=guest_call(ctx,PSO3_AI_Sim_GetPlayerField228_801EE460,player,(u32)g_s16(ctx,rect+RECT_PLAYER));
    guest_call(ctx,SET_NUMBER,g_u32(ctx,frame+PANEL_LAYOUT),0x9E,0x227,value,0);
    /* Second counter: label 0x88, then the number from player field 0x230. */
    guest_call(ctx,SET_TEXT,g_u32(ctx,frame+PANEL_LAYOUT),0x9C,0x88);
    rect=guest_call(ctx,FN13_RectPtr,frame);
    value=guest_call(ctx,PSO3_Battle_GetPlayerField230,player,(u32)g_s16(ctx,rect+RECT_PLAYER));
    guest_call(ctx,SET_NUMBER,g_u32(ctx,frame+PANEL_LAYOUT),0x9F,0x227,value,0);
}

/** 80161C74 PSO3_WEntry_SetText (58 instructions).
 * r3 = window entry, r4 = text, r5 = flags. Frees an owned old copy, then stores the text
 * (copied when flag 0x20 asks for ownership), clamps the width and merges flags 0x2C1. */
void port_WEntry_SetText(CPUState* ctx){
    enum { FLAGS=2, TEXT=0x24, WIDTH=0x20, MEASURED=0x2C };const u32 OWNED=0x20;
    u32 entry=ctx->gpr[3],text=ctx->gpr[4],flags=ctx->gpr[5];
    if(g_u32(ctx,entry+TEXT)&&(g_u16(ctx,entry+FLAGS)&OWNED)){
        g_w16(ctx,entry+FLAGS,(u16)(g_u16(ctx,entry+FLAGS)&~OWNED));
        guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,entry+TEXT));
    }
    if(text&&(flags&OWNED)){
        u32 length=guest_call(ctx,PSO3_strnlen,text,0x400);
        g_w32(ctx,entry+TEXT,guest_call(ctx,PSO3_OperatorNew_800A5494,length+1));
        guest_call(ctx,SDK_strncpy,g_u32(ctx,entry+TEXT),text,length);
        g_w8(ctx,g_u32(ctx,entry+TEXT)+length,0);
        g_w16(ctx,entry+FLAGS,(u16)(g_u16(ctx,entry+FLAGS)|OWNED));
    }else g_w32(ctx,entry+TEXT,text);
    if(g_f32(ctx,entry+MEASURED)>g_f32(ctx,F32_ENTRY_MAX_WIDTH))g_w32(ctx,entry+WIDTH,g_u32(ctx,F32_ENTRY_MAX_WIDTH));
    g_w16(ctx,entry+FLAGS,(u16)(g_u16(ctx,entry+FLAGS)&0xFD2Eu));
    g_w16(ctx,entry+FLAGS,(u16)(g_u16(ctx,entry+FLAGS)|(flags&0x2C1u)));
}

/** 800B2DEC PSO3_TODragonfly_AnyPlayerWithin (42 instructions).
 * r3 = dragonfly object, f1 = squared radius. Returns 1 when a player-range field object
 * (id < 0x1000) of the current scene is within the radius on the XZ plane. */
void port_TODragonfly_AnyPlayerWithin(CPUState* ctx){
    enum { PLAYER_RANGE_LIMIT=0x1000 };
    u32 self=ctx->gpr[3];f64 radius=ctx->fpr[1];
    for(u32 i=0;(s32)(i&0xFFFF)<(s32)g_u32(ctx,G_FIELD_OBJ_COUNT);i++){
        u32 object=guest_call(ctx,PSO3_FieldObjRegistry_At,i&0xFFFF);
        /* Only live player-range objects of the current scene count. */
        if(!object)continue;
        if((guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0)&0xFFFF)>=PLAYER_RANGE_LIMIT)continue;
        u32 scene=guest_call(ctx,PSO3_Scene_GetCurrentSceneObj);
        if(guest_call(ctx,PSO3_TObjPlayer_Get3E0,object)!=scene)continue;
        /* Squared XZ distance against the squared radius. */
        guest_call(ctx,FN13_DistXZSq,self+OBJ_POSITION,object+OBJ_POSITION);
        if(ctx->fpr[1]<radius){ctx->gpr[3]=1;return;}
    }
    ctx->gpr[3]=0;
}

/** 801B6EA8 PSO3_TDeferredRenderList_RenderAll (30 instructions).
 * r3 = deferred render list: renders every live object (vtable +0x10). No result. */
void port_TDeferredRenderList_RenderAll(CPUState* ctx){
    enum { OBJECTS=0x20, COUNT=0x80 };
    u32 list=ctx->gpr[3];
    for(s32 i=0;i<(s32)g_u32(ctx,list+COUNT);i++){
        u32 at=list+OBJECTS+(u32)i*4;
        if(!g_u32(ctx,at)||!guest_call(ctx,PSO3_TObject_IsAliveChain_8013453C,g_u32(ctx,at)))continue;
        /* Render the live object through its vtable. */
        u32 object=g_u32(ctx,at);
        guest_call(ctx,virtual_method(ctx,object,0x18,0x10),object);
    }
}

/** 801732A8 PSO3_TWindowRoom_Update (37 instructions).
 * r3 = room window. Opens or closes it by the shortcut state (sub-scene 0x0F) or the
 * shortcut flag, then updates and draws its parts. No result. */
void port_TWindowRoom_Update(CPUState* ctx){
    enum { SUBSCENE_SHORTCUT=0xF, PARTS=0x24 };
    u32 window=ctx->gpr[3];
    int open;
    /* Open/close decision: shortcut state in sub-scene 0x0F, the shortcut flag otherwise. */
    if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==SUBSCENE_SHORTCUT)open=!guest_call(ctx,PSO3_ShortCut_Invoke_ThunkC,g_u32(ctx,G_GAME_HUD_SEAT));
    else open=guest_call(ctx,PSO3_Object_GetFlag,g_u32(ctx,G_GAME_HUD_SEAT))!=0;
    /* Apply it, then update and draw the window parts. */
    guest_call(ctx,open?FN13_OpenWithSE:FN13_BeginClose,window);
    guest_call(ctx,PSO3_TWindow_Thunk150ebc,window);
    guest_call(ctx,PSO3_WinParts_DrawAll,window,window+PARTS);
}

/** 8016C1A8 PSO3_TWindowMenu_LayoutEntryHeights (46 instructions).
 * r3 = menu window. Assigns each text entry its y (+0x10), advancing by height (+0x18)
 * plus spacing for entries taller than the minimum. No result. */
void port_TWindowMenu_LayoutEntryHeights(CPUState* ctx){
    enum { ENTRY_Y=0x10, ENTRY_HEIGHT=0x18, ENTRY_COUNT=0x7A };
    u32 menu=ctx->gpr[3];
    f64 y=g_f32(ctx,F32_MENU_TOP_Y),spacing=g_f32(ctx,F32_MENU_SPACING);
    f64 minimum=lf_f64(((u64)g_u32(ctx,F64_MENU_MIN_HEIGHT)<<32)|g_u32(ctx,F64_MENU_MIN_HEIGHT+4u));
    for(u32 i=0;i<(u32)(s32)g_s16(ctx,menu+ENTRY_COUNT);i++){
        u32 entry=guest_call(ctx,FN13_GetEntry,menu,i);
        if(!guest_call(ctx,FN13_GetText))continue;
        store_f32_13(ctx,entry+ENTRY_Y,y);
        f64 height=g_f32(ctx,entry+ENTRY_HEIGHT);
        if(height<=minimum)continue;
        y=(f64)(f32)(y+(f64)(f32)(spacing+height));
    }
}

/** 8016BC8C PSO3_TWindowMenu_UpdateSlideY (39 instructions).
 * r3 = menu window. Eases the slide offset (+0x70) toward the target y over the remaining
 * slide frames (+0x54); snaps when none remain. No result. */
void port_TWindowMenu_UpdateSlideY(CPUState* ctx){
    enum { SLIDE_FLAGS=0x74, SLIDE_FRAMES_LEFT=0x54, SLIDE_Y=0x70, SLIDE_START=0x40, SLIDE_END=0x50, TOP_ENTRY_Y=0x10, STK_FRAMES=0xC, STK_CONV_HI=8 };
    const u32 SLIDE_TO_ENTRY=0x20u;
    u32 menu=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    f64 target;
    /* Target y: the current entry's y when flag 0x20 is set, otherwise the top. */
    if(g_u16(ctx,menu+SLIDE_FLAGS)&SLIDE_TO_ENTRY){u32 entry=guest_call(ctx,PSO3_TWindow_GetEntry_Thunk2);target=g_f32(ctx,entry+TOP_ENTRY_Y);}
    else target=g_f32(ctx,F32_MENU_TOP_Y);
    u32 frames=g_u32(ctx,menu+SLIDE_FRAMES_LEFT);
    /* No frames left: snap to the target. */
    if(!frames)store_f32_13(ctx,menu+SLIDE_Y,target);
    else{
        f64 delta=(f64)(f32)(g_f32(ctx,menu+SLIDE_START)-g_f32(ctx,menu+SLIDE_END));
        g_w32(ctx,sp+STK_FRAMES,frames);
        f64 current=g_f32(ctx,menu+SLIDE_Y);
        g_w32(ctx,sp+STK_CONV_HI,0x43300000u); /* u32 -> f64 conversion scratch (high word of 2^52) */
        ctx->fpr[2]=g_f32(ctx,F32_HALF);ctx->fpr[0]=delta;ctx->fpr[4]=target;
        lf_fma(ctx,4,2,0,4,1,0,0);
        f64 magic=lf_f64(((u64)g_u32(ctx,F64_INT_MAGIC)<<32)|g_u32(ctx,F64_INT_MAGIC+4u));
        f64 remaining=(f64)(f32)(ctx->fpr[4]-current);
        f64 count=(f64)(f32)(lf_f64(((u64)0x43300000u<<32)|frames)-magic);
        store_f32_13(ctx,menu+SLIDE_Y,(f64)(f32)(current+(f64)(f32)(remaining/count)));
    }
    port_frame_leave(ctx,0x20);
}

/** 8016BBC8 PSO3_TWindowMenu_SkipEmptyTopEntries (45 instructions).
 * r3 = menu window. Advances the top entry (+0x78) past hidden text entries (mask bit
 * 0x10), clearing each new entry's flag 2. No result. */
void port_TWindowMenu_SkipEmptyTopEntries(CPUState* ctx){
    enum { TOP=0x78, COUNT=0x7A, FLAGS=0x84 };
    u32 menu=ctx->gpr[3];
    /* Nothing to skip when the top entry is already past the end. */
    if(g_s16(ctx,menu+TOP)>=g_s16(ctx,menu+COUNT))return;
    u32 entry=guest_call(ctx,FN13_GetEntry,menu,(u32)g_s16(ctx,menu+TOP));
    /* Advance past hidden text entries; each newly reached entry loses its flag 2. */
    while(guest_call(ctx,FN13_GetText,entry)&&guest_call(ctx,FN13_EntryMask2_10,entry)){
        g_w16(ctx,menu+TOP,(u16)(g_s16(ctx,menu+TOP)+1));
        if(g_s16(ctx,menu+TOP)>=g_s16(ctx,menu+COUNT))return;
        entry=guest_call(ctx,FN13_GetEntry,menu,(u32)g_s16(ctx,menu+TOP));
        u32 at=g_u32(ctx,menu+FLAGS)+((u32)g_s16(ctx,menu+TOP)<<3),flags=g_u32(ctx,at);
        if(flags&2){g_w32(ctx,at,flags&~2u);guest_call(ctx,FN13_Clear2BitsB);}
    }
}

/** 800D12B4 PSO3_TObjPlayer_LocalFrameUpdate (42 instructions).
 * r3 = player. For the local player: syncs status flags, ticks the status timer at +0x730,
 * updates enemy-set flags and the count-over camera effect. No result. */
void port_TObjPlayer_LocalFrameUpdate(CPUState* ctx){
    enum { STATUS_TIMER=0x730, ENEMY_SET=0x63C, COUNT_OVER=0x5B0 };
    u32 player=ctx->gpr[3];
    /* Local player only. */
    if(!guest_call(ctx,PSO3_TObjPlayer_IsState324Eq1,player))return;
    /* Sync status flags and tick the status timer. */
    guest_call(ctx,PSO3_TObjPlayer_SyncStatusFlagChanges,player);
    guest_call(ctx,PSO3_TObj_GetU16_1C_Thunk7,player);
    guest_call(ctx,PSO3_TObjPlayer_GetU16ForSlot,player);
    if(guest_call(ctx,PSO3_TObj_TestFlag334Bit1,player)&&(s16)guest_call(ctx,PSO3_Object_GetSignedHalf0E,player+STATUS_TIMER)>=0&&
       !guest_call(ctx,PSO3_Object_DecTimer0AndCheck,player+STATUS_TIMER))guest_call(ctx,PSO3_TObj_GetU16_1C_Thunk3,player);
    /* Enemy-set flags and the count-over camera effect. */
    guest_call(ctx,PSO3_SetData_GetEnemySetFlags,player+ENEMY_SET,player);
    if(guest_call(ctx,PSO3_TItemMag_TestBit1At4,player+COUNT_OVER))guest_call(ctx,PSO3_TPlyOnCountOver_ScaleEffect_UpdateCamera,player+COUNT_OVER);
}
