/* Tutorial lesson selector and its paged tooltip. PAL guest ABI. */
#include "port.h"
#include <math.h>
static void wf(CPUState*c,u32 p,float f){union{float f;u32 u;}v={f};g_w32(c,p,v.u);}
static float cf(CPUState*c,int off){return g_f32(c,c->gpr[2]+(u32)off);}
static void fp(CPUState*c,int n,float f){c->fpr[n]=f;c->ps1[n]=f;}
static void copy(CPUState*c,u32 to,u32 from,u32 bytes){for(u32 k=0;k<bytes;k+=4)g_w32(c,to+k,g_u32(c,from+k));}
static void sound(CPUState*c,u32 id){guest_call(c,PSO3_SE_Play_80130608,id,0,0,0);}

/* Constant pool offsets below r2 (GUEST_R2 - x) and small-data offsets below r13. */
enum {
    CP_F32_1_0 = 0x35C8,         /* f32 1.0 */
    CP_ROW_HEIGHT = 0x35C4,      /* f32 21.0: pixel height of one lesson row */
    CP_HIGHLIGHT_HEIGHT = 0x35C0,/* f32 18.0: selected-row highlight height */
    CP_F32_0_8 = 0x35BC,         /* f32 0.8 */
    CP_F32_1000_0 = 0x35B8,      /* f32 1000.0 */
    CP_F32_255_0 = 0x35B4,       /* f32 255.0: alpha scale */
    CP_F32_0_0 = 0x35B0,         /* f32 0.0 */
    CP_LIST_Y = 0x35AC,          /* f32 -5.0: list layer Y position */
    CP_FADE_STEP = 0x35A8,       /* f32 0.1: per-frame fade-in step */
    CP_INTRO_X = 0x35A4,         /* f32 75.0: intro text X */
    CP_INTRO_Y = 0x35A0,         /* f32 340.0: intro text Y */
    CP_STR_NEWLINE = 0x359C,     /* r2-0x359C: separator string between intro lines */
    SD_SHOW_HEADER_LINES = 0x69B8/* r13-0x69B8: non-zero = add 3 extra header lines */
};

/* TNumericListSelector object fields. */
enum {
    SELECTOR_TEXT = 0x1C,         /* intro text object */
    SELECTOR_LAYER_ARG = 0x20,    /* argument passed to the TAeLayer constructor */
    SELECTOR_LAYER = 0x24,        /* TAeLayer holding the list */
    SELECTOR_UPDATE_STATE = 0x28, /* Update/Render state: 0 build, 1 wait, 2 run list */
    SELECTOR_TOOLTIP_DATA = 0x2C, /* record passed to the tooltip draw callback */
    SELECTOR_CURSOR = 0x30,       /* selected row */
    SELECTOR_SCROLL = 0x34,       /* scroll offset */
    SELECTOR_DONE = 0x38,         /* set when the selector finishes */
    SELECTOR_CONFIRMED = 0x3C,    /* set when a lesson was confirmed (not cancelled) */
    SELECTOR_STATE = 0x40,        /* list state: 1 build, 2 wait, 3 fade, 4 input, 5 done */
    SELECTOR_ALPHA = 0x48         /* fade-in alpha */
};

/* Tooltip draw: selector text record, window package and layout element fields. */
enum {
    REC_ROW_A = 0x04,      /* with REC_FIRST_ROW: selected row relative to the first shown row */
    REC_FIRST_ROW = 0x08,  /* first visible row */
    REC_STRINGS = 0x18,    /* table of {?, text id} pairs, 8 bytes each */
    REC_ALPHA = 0x1C,      /* fade alpha (f32) */
    PKG_LAYOUTS = 0x04,    /* package: layout element array */
    LAYOUT_W = 0x08,       /* layout element width (f32) */
    LAYOUT_H = 0x0C,       /* layout element height (f32) */
    LAYOUT_ELEM_STRIDE = 0x3C, /* bytes per layout element record */
    AELAYER_EMBEDDED = 0x1C,   /* TAeLayer: embedded layout element (what the LayoutElem_* calls take) */
    STK_SCREEN = 0x10,     /* vec2: anchor projected to the screen (Nj_CalcPoint result) */
    STK_ANCHOR = 0x1C,     /* vec3: world-space anchor copied from a data record */
    STK_QUAD = 0x28        /* 4 vertices of 16 bytes: highlight quad (x,y at +0, +4) */
};

/* 802C7FDC PSO3_TutorialWindow_DrawTooltip,148 instructions: draw up to11
 * localized lesson descriptions and the selected-row highlight.
 * r3=package,r4=layout element index,r5=selector text record. */
void port_TutorialWindow_DrawTooltip(CPUState* ctx) {
    u32 package=ctx->gpr[3],element=ctx->gpr[4],text=ctx->gpr[5],sp=port_frame_enter(ctx,0xE0);
    copy(ctx,sp+STK_ANCHOR,G_TUTORIAL_TOOLTIP_ANCHOR_VEC3,12);guest_call(ctx,PSO3_Nj_CalcPoint_80386F90,0,sp+STK_ANCHOR,sp+STK_SCREEN);
    u32 layout=g_u32(ctx,package+PKG_LAYOUTS)+element*LAYOUT_ELEM_STRIDE;
    float x=g_f32(ctx,sp+STK_SCREEN),y=g_f32(ctx,sp+STK_SCREEN+4),w=g_f32(ctx,layout+LAYOUT_W),h=g_f32(ctx,layout+LAYOUT_H);
    if(g_f32(ctx,text+REC_ALPHA)>=cf(ctx,-CP_F32_1_0)) {
        float row=(float)(s32)(g_u32(ctx,text+REC_ROW_A)-g_u32(ctx,text+REC_FIRST_ROW));
        float top=(float)fma(cf(ctx,-CP_ROW_HEIGHT),row,y),bottom=(float)(cf(ctx,-CP_HIGHLIGHT_HEIGHT)+top);
        copy(ctx,sp+STK_QUAD,G_TUTORIAL_HIGHLIGHT_QUAD_TEMPLATE,64);
        wf(ctx,sp+STK_QUAD,x);wf(ctx,sp+STK_QUAD+4,top);wf(ctx,sp+STK_QUAD+0x10,x);wf(ctx,sp+STK_QUAD+0x14,bottom);
        wf(ctx,sp+STK_QUAD+0x20,(float)(x+w));wf(ctx,sp+STK_QUAD+0x24,top);
        wf(ctx,sp+STK_QUAD+0x30,(float)(x+w));wf(ctx,sp+STK_QUAD+0x34,bottom);
        guest_call(ctx,PSO3_Nj_Draw2DSprites,sp+STK_QUAD,4,1);
    }
    u32 frame=guest_call(ctx,PSO3_TutorialWindow_DrawFrame);
    fp(ctx,1,x);fp(ctx,2,y);fp(ctx,3,(float)(x+w));fp(ctx,4,(float)(y+h));guest_call(ctx,PSO3_Obj_SetVec3C);
    fp(ctx,1,cf(ctx,-CP_F32_0_8));fp(ctx,2,cf(ctx,-CP_F32_1000_0));guest_call(ctx,PSO3_UI_SetPending4F98_801599CC,frame,1,0);
    u32 row=g_u32(ctx,text+REC_FIRST_ROW);
    for(u32 n=0;n<11 && (s32)row<g_s32(ctx,text);n++,row++) {
        fp(ctx,1,(float)(cf(ctx,-CP_F32_255_0)*g_f32(ctx,text+REC_ALPHA)));
        u32 color=guest_call(ctx,SDK___cvt_fp2unsigned)<<24;
        wf(ctx,sp+8,x);wf(ctx,sp+12,(float)fma(cf(ctx,-CP_ROW_HEIGHT),(float)(s32)n,y));
        u32 string=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x24,g_u32(ctx,g_u32(ctx,text+REC_STRINGS)+row*8));
        fp(ctx,1,cf(ctx,-CP_F32_1000_0));fp(ctx,2,cf(ctx,-CP_F32_0_0));
        guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+8,string,color,0);
    }
    port_frame_leave(ctx,0xE0);
}

/* 802C8230 PSO3_TNumericListSelector_UpdateListSelect,184 instructions:
 * construct/fade the list, process confirm/cancel and scroll within bounds. */
void port_TNumericListSelector_UpdateListSelect(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x20);
    switch(g_u32(ctx,self+SELECTOR_STATE)) {
    case 1: { /* build the TAeLayer list, replacing any old one, and hook the tooltip draw */
        u32 old=g_u32(ctx,self+SELECTOR_LAYER);
        if(old){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,old);g_w32(ctx,self+SELECTOR_LAYER,0);}
        u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xA4);
        if(p)p=guest_call(ctx,PSO3_TAeLayer_Ctor,p,self,g_u32(ctx,self+SELECTOR_LAYER_ARG),10,16);
        g_w32(ctx,self+SELECTOR_LAYER,p);
        fp(ctx,1,cf(ctx,-CP_F32_0_0));fp(ctx,2,cf(ctx,-CP_LIST_Y));
        guest_call(ctx,PSO3_CardObj_SetXY18_8024F2E0,g_u32(ctx,self+SELECTOR_LAYER)+AELAYER_EMBEDDED);
        guest_call(ctx,PSO3_LayoutElem_SetDrawCallback_8024EF14,g_u32(ctx,self+SELECTOR_LAYER)+AELAYER_EMBEDDED,8,PSO3_TutorialWindow_DrawTooltip,self+SELECTOR_TOOLTIP_DATA);
        g_w32(ctx,self+SELECTOR_STATE,2);break;
    }
    case 2: { /* wait until the layer reports ready (flag 0x80) */
        u32 p=g_u32(ctx,self+SELECTOR_LAYER);
        if(p && guest_call(ctx,PSO3_CardObjFlags_Test80,p+AELAYER_EMBEDDED))g_w32(ctx,self+SELECTOR_STATE,3);
        break;
    }
    case 3: { /* fade in by 0.1 per call up to 1.0 */
        float alpha=(float)(g_f32(ctx,self+SELECTOR_ALPHA)+cf(ctx,-CP_FADE_STEP)),end=cf(ctx,-CP_F32_1_0);
        wf(ctx,self+SELECTOR_ALPHA,alpha);
        if(alpha>=end){wf(ctx,self+SELECTOR_ALPHA,end);g_w32(ctx,self+SELECTOR_STATE,4);}
        break;
    }
    case 4: { /* input: up/down repeat, confirm (A), cancel (B) */
        u32 up=guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,G_PAD_MAIN,0x10,6,1);
        u32 down=guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,G_PAD_MAIN,0x20,6,1);
        u32 confirm=guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,G_PAD_MAIN,4,6,1);
        u32 cancel=guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,G_PAD_MAIN,2,6,1);
        guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_MAIN,0x30000);
        if(confirm && guest_call(ctx,PSO3_Record_CheckFirstByte,self,0xFFFFFFFFu)) {
            g_w32(ctx,self+SELECTOR_DONE,1);g_w32(ctx,self+SELECTOR_CONFIRMED,1);g_w32(ctx,self+SELECTOR_STATE,5);sound(ctx,0x51424);
        } else if(cancel) {
            g_w32(ctx,self+SELECTOR_DONE,1);g_w32(ctx,self+SELECTOR_STATE,5);sound(ctx,0x51426);
        }
        if(up && guest_call(ctx,PSO3_Object_Check30Positive,self)) {
            if(guest_call(ctx,PSO3_Object_CheckDelta,self))g_w32(ctx,self+SELECTOR_SCROLL,g_u32(ctx,self+SELECTOR_SCROLL)-1);
            g_w32(ctx,self+SELECTOR_CURSOR,g_u32(ctx,self+SELECTOR_CURSOR)-1);sound(ctx,0x5145C);
        } else if(down && guest_call(ctx,PSO3_Object_CheckWrap,self)) {
            if(guest_call(ctx,PSO3_Object_CheckDeltaBit,self))g_w32(ctx,self+SELECTOR_SCROLL,g_u32(ctx,self+SELECTOR_SCROLL)+1);
            g_w32(ctx,self+SELECTOR_CURSOR,g_u32(ctx,self+SELECTOR_CURSOR)+1);sound(ctx,0x5145C);
        }
        break;
    }
    }
    port_frame_leave(ctx,0x20);
}

/* 802C8550 PSO3_TNumericListSelector_Render,15 instructions: dispatch its
 * intentionally empty state2 render hook. */
void port_TNumericListSelector_Render(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    if(g_u32(ctx,self+SELECTOR_UPDATE_STATE)==2)guest_call(ctx,PSO3_TNumericListSelector_EmptyStub,self);
    port_frame_leave(ctx,0x10);
}

/* 802C858C PSO3_TNumericListSelector_Update,108 instructions: build the
 * introductory text, wait for it, then run the lesson list. */
void port_TNumericListSelector_Update(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    switch(g_u32(ctx,self+SELECTOR_UPDATE_STATE)) {
    case 0: { /* build the intro text object and queue its lines */
        if(!guest_call(ctx,PSO3_Field28_Bit1_Thunk2,self))break;
        u32 text=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xB4);
        if(text)text=guest_call(ctx,PSO3_Object_CtorThunk21,text,self);
        g_w32(ctx,self+SELECTOR_TEXT,text);
        guest_call(ctx,PSO3_Buffer_FreeAndAlloc_Thunk,g_u32(ctx,self+SELECTOR_TEXT),0x1000,0x80,3);
        guest_call(ctx,PSO3_Object_SetBit58_5,g_u32(ctx,self+SELECTOR_TEXT),1);
        guest_call(ctx,PSO3_Object_Clear58Bits345,g_u32(ctx,self+SELECTOR_TEXT));
        fp(ctx,1,cf(ctx,-CP_INTRO_X));fp(ctx,2,cf(ctx,-CP_INTRO_Y));
        guest_call(ctx,PSO3_Object_SetIntPairFromFloats,g_u32(ctx,self+SELECTOR_TEXT));
        guest_call(ctx,PSO3_Grid_ComputeDerivedIndices,g_u32(ctx,self+SELECTOR_TEXT),0x28,3);
        guest_call(ctx,PSO3_AeHost_SetClipState4,g_u32(ctx,self+SELECTOR_TEXT));
        if(g_u32(ctx,ctx->gpr[13]-SD_SHOW_HEADER_LINES)) {
            for(u32 k=0;k<3;k++) {
                u32 line=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x24,k);
                guest_call(ctx,PSO3_RingBuffer_PutByteAt90,g_u32(ctx,self+SELECTOR_TEXT),line);
            }
        }
        guest_call(ctx,PSO3_RingBuffer_PutByteAt90,g_u32(ctx,self+SELECTOR_TEXT),ctx->gpr[2]-CP_STR_NEWLINE);
        u32 line=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x24,3);
        guest_call(ctx,PSO3_RingBuffer_PutByteAt90,g_u32(ctx,self+SELECTOR_TEXT),line);
        guest_call(ctx,PSO3_RingBuffer_PutByteAt90,g_u32(ctx,self+SELECTOR_TEXT),ctx->gpr[2]-CP_STR_NEWLINE);
        g_w32(ctx,self+SELECTOR_UPDATE_STATE,1);break;
    }
    case 1:
        if(!guest_call(ctx,PSO3_ShopSeq_HasPendingItems,g_u32(ctx,self+SELECTOR_TEXT)))g_w32(ctx,self+SELECTOR_UPDATE_STATE,2);
        break;
    case 2:guest_call(ctx,PSO3_TNumericListSelector_UpdateListSelect,self);break;
    }
    port_frame_leave(ctx,0x10);
}
