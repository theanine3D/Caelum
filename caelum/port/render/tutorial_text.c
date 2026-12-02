/* Message text, nine-piece skins, fades and selection highlights. PAL ABI. */
#include "port.h"
#include <math.h>

/* Field offsets in the message text object (TMessageText). */
enum {
    MSG_POS_X = 0x24,            /* s32 screen x of the skin */
    MSG_POS_Y = 0x28,            /* s32 screen y of the skin */
    MSG_WIDTH = 0x2C,            /* s32 box width */
    MSG_HEIGHT = 0x30,           /* s32 box height */
    MSG_LAST_LINE = 0x38,        /* s32 index of the last line */
    MSG_STATE = 0x40,            /* u32 state; 4 and 5 draw nothing */
    MSG_LAST_LINE_LIMIT = 0x44,  /* f32 glyph limit for the last line */
    MSG_SCROLL_Y = 0x4C,         /* f32 vertical scroll offset */
    MSG_GLYPHS_DRAWN = 0x54,     /* u32 glyphs drawn on the last line */
    MSG_FLAGS = 0x58,            /* u32 flag bits, see MSGFLAG_* */
    MSG_ALPHA = 0x60,            /* f32 skin alpha 0..1 */
    MSG_LINE_COUNT = 0x20,       /* s32 number of selectable rows */
    MSG_SEL_BASE = 0x6C,         /* s32 selection row base */
    MSG_SEL_OFFSET = 0x74,       /* s32 selection row offset, added to the base */
    MSG_ACTIVE = 0x8C,           /* u32 nonzero when the message is shown */
    MSG_LINES = 0xA4        /* embedded wrapped-line string table */
};
enum { MSGFLAG_HIDDEN = 4, MSGFLAG_SELECTING = 8 };
enum { MSGSTATE_4 = 4, MSGSTATE_5 = 5 };
/* Field offsets in the fade object (TWaitThenFlag). */
enum { WAITFLAG_MODE = 0x1C, WAITFLAG_DONE = 0x20, WAITFLAG_RGBA = 0x24 };
/* Data templates copied to the stack before drawing. */
#define MSG_TMPL_TEXT_POS G_MSG_TMPL_TEXT_POS  /* 8 bytes: text position, x/y overwritten */
#define FADE_TMPL_QUAD G_FADE_TMPL_QUAD     /* 64 bytes: full-screen fade quad */
#define SKIN_TMPL_CORNERS G_SKIN_TMPL_CORNERS  /* 48 bytes: skin corner points */
#define BAR_TMPL_QUAD G_BAR_TMPL_QUAD      /* 64 bytes: selection bar quad */
/* Constant pool entries (GUEST_R2 - x). */
enum {
    POOL_LINE_HEIGHT = 0x3B14,   /* f32 21.0: line pitch */
    POOL_TEXT_SCALE = 0x3B1C,    /* f32 0.8: text scale */
    POOL_NO_LIMIT = 0x3B0C,      /* f32 1000.0: unlimited glyph count */
    POOL_ZERO_B = 0x3B20,        /* f32 0.0 */
    POOL_255_A = 0x3AF8,         /* f32 255.0: colour channel scale */
    POOL_ZERO_C = 0x3AE8,        /* f32 0.0: z */
    POOL_255_B = 0x3ADC,         /* f32 255.0: alpha scale */
    POOL_UV_SCALE = 0x3AD8,      /* f32 1/256: texel to UV */
    POOL_SPRITE_SCALE = 0x3AEC,  /* f32 0.8: sprite scale */
    POOL_ROW_HEIGHT = 0x3AD0,    /* f32 21.0: selection row pitch */
    POOL_BAR_HEIGHT = 0x3ACC     /* f32 18.0: selection bar height */
};
static void wf(CPUState*c,u32 p,float f){union{float f;u32 u;}v={f};g_w32(c,p,v.u);}
static float cf(CPUState*c,int off){return g_f32(c,c->gpr[2]+(u32)off);}
static void fp(CPUState*c,int n,float f){c->fpr[n]=f;c->ps1[n]=f;}
static void copy(CPUState*c,u32 to,u32 from,u32 bytes){for(u32 k=0;k<bytes;k+=4)g_w32(c,to+k,g_u32(c,from+k));}

/* 802945C4 PSO3_TMessageText_Render,119 instructions: draw a message skin,
 * visible lines, selection bar and prompt; retain active-line glyph progress. */
void port_TMessageText_Render(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x80);
    /* skip when inactive or flagged hidden */
    if(!g_u32(ctx,self+MSG_ACTIVE) || (g_u32(ctx,self+MSG_FLAGS)&MSGFLAG_HIDDEN))goto done;
    /* let the text stream finish, then skip states 4 and 5 */
    guest_call(ctx,PSO3_TMessageText_OnStreamEnd,self);
    if(g_u32(ctx,self+MSG_STATE)==MSGSTATE_4 || g_u32(ctx,self+MSG_STATE)==MSGSTATE_5)goto done;
    /* box origin x at sp+12, y at sp+8 */
    guest_call(ctx,PSO3_TMessageText_GetBoxOrigin,self,sp+12,sp+8);
    for(u32 line=0;(s32)line<=g_s32(ctx,self+MSG_LAST_LINE);line++) {
    /* one iteration per line: draw its frame strip, then its text */
        u32 frame=guest_call(ctx,PSO3_TutorialWindow_DrawFrame);
        float x=g_f32(ctx,sp+12),y=g_f32(ctx,sp+8);
        fp(ctx,1,x);fp(ctx,2,y);
        fp(ctx,3,(float)(x+(float)g_s32(ctx,self+MSG_WIDTH)));
        fp(ctx,4,(float)(y+(float)g_s32(ctx,self+MSG_HEIGHT)));guest_call(ctx,PSO3_Obj_SetVec3C);
    /* text position: template with x/y replaced; y = origin + 21.0 * line - scroll */
        copy(ctx,sp+16,MSG_TMPL_TEXT_POS,8);
        wf(ctx,sp+16,g_f32(ctx,sp+12));
        float baseline=(float)fma(cf(ctx,-POOL_LINE_HEIGHT),(float)(s32)line,g_f32(ctx,sp+8));
        wf(ctx,sp+20,(float)(baseline-g_f32(ctx,self+MSG_SCROLL_Y)));
        fp(ctx,1,cf(ctx,-POOL_TEXT_SCALE));fp(ctx,2,cf(ctx,-POOL_NO_LIMIT));guest_call(ctx,PSO3_UI_SetPending4F98_801599CC,frame,1,0);
    /* only the last line is limited to the revealed glyph count */
        float limit=line==g_u32(ctx,self+MSG_LAST_LINE)?g_f32(ctx,self+MSG_LAST_LINE_LIMIT):cf(ctx,-POOL_NO_LIMIT);
        u32 index=guest_call(ctx,PSO3_TMessageText_WrapLineIndex,self,line);
        u32 string=guest_call(ctx,PSO3_TMessageText_GetLinePtr,self+MSG_LINES,index);
        fp(ctx,1,limit);fp(ctx,2,cf(ctx,-POOL_ZERO_B));
        u32 drawn=guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+16,string,0xFFFFFFFFu,0);
        if(line==g_u32(ctx,self+MSG_LAST_LINE))g_w32(ctx,self+MSG_GLYPHS_DRAWN,drawn);
    }
    /* selection bar and the continue prompt go on top */
    guest_call(ctx,PSO3_TMessageText_DrawSelectionBar,self);guest_call(ctx,PSO3_TMessageText_PromptHide,self);
done:port_frame_leave(ctx,0x80);
}

/* 80295080 PSO3_TWaitThenFlag_Render,65 instructions: draw the full-screen
 * fade quad with RGBA converted by the original unsigned conversion helper. */
void port_TWaitThenFlag_Render(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x60);
    /* nothing to draw while the mode is 1 and the done flag is set */
    if(g_u32(ctx,self+WAITFLAG_MODE)==1 && g_u32(ctx,self+WAITFLAG_DONE))goto done;
    /* convert float RGBA (0..1) to 8-bit channels packed as 0xRRGGBBAA */
    guest_call(ctx,PSO3_ParticleCtrl_CopyRgba_Thunk7,self+WAITFLAG_RGBA,sp+8);
    fp(ctx,1,(float)(cf(ctx,-POOL_255_A)*g_f32(ctx,sp+12)));u32 color=guest_call(ctx,SDK___cvt_fp2unsigned)<<16;
    fp(ctx,1,(float)(cf(ctx,-POOL_255_A)*g_f32(ctx,sp+8)));u32 red=guest_call(ctx,SDK___cvt_fp2unsigned)<<24;
    fp(ctx,1,(float)(cf(ctx,-POOL_255_A)*g_f32(ctx,sp+16)));color+=guest_call(ctx,SDK___cvt_fp2unsigned)<<8;
    fp(ctx,1,(float)(cf(ctx,-POOL_255_A)*g_f32(ctx,sp+20)));color+=guest_call(ctx,SDK___cvt_fp2unsigned);color+=red;
    /* fill the four vertices of the fade quad with the colour and draw it */
    copy(ctx,sp+0x18,FADE_TMPL_QUAD,64);
    for(u32 k=0;k<4;k++)g_w32(ctx,sp+0x24+16*k,color);
    guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,0);guest_call(ctx,PSO3_Nj_UnitMatrix_80387358,0);
    guest_call(ctx,PSO3_Nj_Draw2DSprites,sp+0x18,4,1);guest_call(ctx,PSO3_Nj_PopMatrixN_80387EE0,1);
done:port_frame_leave(ctx,0x60);
}

/* 80295B98 PSO3_SetCharDataReady,693 instructions: inherited name; draws
 * the message's nine-piece atlas skin. r3=message. Texture lookup order and
 * transformed corner positions are the original's, including asymmetric pads. */
void port_SetCharDataReady(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x290);
    /* four corner points of the box, sized from width and height, transformed to screen */
    copy(ctx,sp+0x6C,SKIN_TMPL_CORNERS,48);
    wf(ctx,sp+0x7C,(float)g_s32(ctx,self+MSG_HEIGHT));
    wf(ctx,sp+0x84,(float)g_s32(ctx,self+MSG_WIDTH));
    wf(ctx,sp+0x90,(float)g_s32(ctx,self+MSG_WIDTH));wf(ctx,sp+0x94,(float)g_s32(ctx,self+MSG_HEIGHT));
    guest_call(ctx,PSO3_Nj_UnitMatrix_80387358,sp+0x3C);
    fp(ctx,1,(float)g_s32(ctx,self+MSG_POS_X));fp(ctx,2,(float)g_s32(ctx,self+MSG_POS_Y));fp(ctx,3,cf(ctx,-POOL_ZERO_C));
    guest_call(ctx,PSO3_Nj_TranslateM_80387CA8,sp+0x3C);
    guest_call(ctx,PSO3_Nj_CalcPoints_80386FBC,sp+0x3C,sp+0x6C,sp+0x9C,4);
    /* skin colour: alpha = 255 * message alpha, white RGB */
    fp(ctx,1,(float)(cf(ctx,-POOL_255_B)*g_f32(ctx,self+MSG_ALPHA)));
    u32 color=(guest_call(ctx,SDK___cvt_fp2unsigned)<<24)+0xFFFFFF;
    guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,0);guest_call(ctx,PSO3_Nj_UnitMatrix_80387358,0);guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);
    /* draw the nine pieces: corners, edges, then centre */
    static const u32 pieces[]={0,6,2,4,1,5,7,3,8};
    for(unsigned k=0;k<9;k++) {
        guest_call(ctx,PSO3_UiSE_PlayIndex9,pieces[k],sp+12,sp+8);
        guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,sp+8));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,g_u16(ctx,sp+12),color);
        float px=(float)g_u16(ctx,sp+0x16),py=(float)g_u16(ctx,sp+0x18);
        float x[4],y[4];for(unsigned n=0;n<4;n++){x[n]=g_f32(ctx,sp+0x9C+12*n);y[n]=g_f32(ctx,sp+0xA0+12*n);}
        float left,right,top,bottom;
        switch(k) {
        case 0:left=(float)(x[0]-px);top=(float)(y[0]-py);right=x[0];bottom=y[0];break;
        case 1:left=(float)(x[1]-px);top=y[1];right=x[1];bottom=(float)(y[1]+py);break;
        case 2:left=x[2];top=(float)(y[2]-py);right=(float)(x[2]+px);bottom=y[2];break;
        case 3:left=x[3];top=y[3];right=(float)(x[3]+px);bottom=(float)(y[3]+py);break;
        case 4:left=x[0];top=(float)(y[0]-py);right=x[2];bottom=y[2];break;
        case 5:left=x[1];top=y[1];right=x[3];bottom=(float)(y[3]+py);break;
        case 6:left=(float)(x[0]-px);top=y[0];right=x[1];bottom=y[1];break;
        case 7:left=x[2];top=y[2];right=(float)(x[3]+px);bottom=y[3];break;
        default:left=x[0];top=y[0];right=x[3];bottom=y[3];break;
        }
    /* texture UVs from the piece rectangle in texels */
        float scale=cf(ctx,-POOL_UV_SCALE);
        wf(ctx,sp+0x1C,left);wf(ctx,sp+0x20,top);wf(ctx,sp+0x24,right);wf(ctx,sp+0x28,bottom);
        wf(ctx,sp+0x2C,(float)((float)g_u16(ctx,sp+14)*scale));
        wf(ctx,sp+0x30,(float)((float)g_u16(ctx,sp+16)*scale));
        wf(ctx,sp+0x34,(float)((float)(g_u16(ctx,sp+14)+g_u16(ctx,sp+18))*scale));
        wf(ctx,sp+0x38,(float)((float)(g_u16(ctx,sp+16)+g_u16(ctx,sp+20))*scale));
        fp(ctx,1,cf(ctx,-POOL_SPRITE_SCALE));guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+0x1C);
    }
    guest_call(ctx,PSO3_Nj_End2D_8038D650);guest_call(ctx,PSO3_Nj_PopMatrixN_80387EE0,1);port_frame_leave(ctx,0x290);
}

/* 80296A4C PSO3_TMessageText_DrawSelectionBar,80 instructions: draw the
 * current valid selection as a colored four-vertex quad. r3=message. */
void port_TMessageText_DrawSelectionBar(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x70);
    /* only while the selection bit is set and the row is valid */
    if(!(g_u32(ctx,self+MSG_FLAGS)&MSGFLAG_SELECTING))goto done;
    u32 row=g_u32(ctx,self+MSG_SEL_BASE)+g_u32(ctx,self+MSG_SEL_OFFSET);
    if((s32)row<0 || (s32)row>=g_s32(ctx,self+MSG_LINE_COUNT))goto done;
    guest_call(ctx,PSO3_TMessageText_GetBoxOrigin,self,sp+12,sp+8);
    /* bar corners: x..x+width, y..y+18 with y = origin + 21 * row */
    copy(ctx,sp+16,BAR_TMPL_QUAD,64);
    float x=g_f32(ctx,sp+12),y=(float)fma(cf(ctx,-POOL_ROW_HEIGHT),(float)(s32)row,g_f32(ctx,sp+8));
    float bottom=(float)(cf(ctx,-POOL_BAR_HEIGHT)+y),right=(float)(x+(float)g_s32(ctx,self+MSG_WIDTH));
    wf(ctx,sp+16,x);wf(ctx,sp+20,y);wf(ctx,sp+32,x);wf(ctx,sp+36,bottom);
    wf(ctx,sp+48,right);wf(ctx,sp+52,y);wf(ctx,sp+64,right);wf(ctx,sp+68,bottom);
    guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,0);guest_call(ctx,PSO3_Nj_UnitMatrix_80387358,0);
    guest_call(ctx,PSO3_Nj_Draw2DSprites,sp+16,4,1);guest_call(ctx,PSO3_Nj_PopMatrixN_80387EE0,1);
done:port_frame_leave(ctx,0x70);
}
