/* Batch14: shared PAL menu windows, HUD frames, player updates and board regions.
 * Guest structures remain big-endian; one code path serves all source discs. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
static const u32 FN14_SysFree=PSO3_SysFree_8002C634, FN14_FrmCtor=PSO3_TCAeFrm_Ctor, FN14_FrmDtor=PSO3_TCAeFrm_Dtor;
static const u32 FN14_SetClassName=PSO3_TCFrameItem_SetClassName, FN14_MarkForDelete=PSO3_UIObject_MarkForDelete_80017B74, FN14_HeapAlloc=PSO3_Heap_Alloc_80134514;
static const u32 FN14_IsSubScene0F=PSO3_TObjPlayer_IsSubScene0F_800CBFEC, FN14_Regen=PSO3_TObjPlayer_TickRegenCounter, FN14_IsPassable=PSO3_Board_IsPassable;
static const u32 FN14_ShortCutActive=PSO3_ShortCut_IsActive_Thunk, FN14_PlayerBusyPad=PSO3_TCDeckEdit_GetC20UnlessPlayerBusy;
static const u32 PADS14=G_BATTLE_SEAT_TABLE, GRID_MASKS14=0x8041B070u;

#define FRMKIND_AEOBJ       0x12   /* drives an Ae object */
#define FRMKIND_LAYOUT_TEXT 0x13   /* layout element showing text / a card */

/* Offsets inside game objects, named by the class that owns them. */
enum {
    /* TObjPlayer */
    PLAYER_PARTY_WINDOW = 0x4AC,   /* party window flags / effect sub-object */
    PLAYER_PARTICLE = 0x380,       /* status particle sub-object */
    PLAYER_STATUS_BITS = 0x360,    /* status bit set (bit 4 tested) */
    PLAYER_TECH_TABLE = 0x428,     /* technique level table */
    PLAYER_CONTROLLER = 0x40C,     /* controller object (virtual, slot +0x18 used) */
    /* TCAeFrm and derived frames */
    FRAME_VTABLE = 0x88,
    FRM_KIND = 0x30,
    FRM_AE_OBJ = 0x90,
    FRAME_COLOR_BASE = 0x94,       /* 4 entries of 0xC bytes (3 words each) */
    FRAME_COLOR_STRIDE = 0xC,
    FRAME_EXTRA_CHILD = 0xDC,
    FRM_DRAW_CARD = 0xCC,          /* non-zero: draws the card through the layout callback */
    FRM_LAYOUT_FRAME = 0xC4,
    FRM_ANCHOR = 0xD0,             /* f32 x, y anchor offset */
    FRM_HIGHLIGHT = 0x6C,
    FRAME_TICKS = 0xD8,            /* frame counter */
    /* TWindowMenu (shared with the other TWindowBase menus) */
    MENU_PARTS = 0x24,
    SLMENU_FLAGS = 0x30,
    MENU_FADE = 0x60,
    WMENU_SCROLL_STATE = 0x6C,
    MENU_FLAGS = 0x74,
    SLMENU_SCROLL_B = 0x88,
    MENU_HELPER_Q = 0x90,
    /* TTypewriterText */
    TW_FLAGS = 0x2,
    TW_STRING = 0x24,
    /* Pad record */
    PAD_BUTTON_STATE = 0x20,
    PAD_STICK_H = 0x3A,
    DCH_UI_OBJ = 0x48,             /* TDrawCallbackHolder: callback object */
    DECKEDIT_REPEAT_TIMER = 0xC1C,
    /* Pad table */
    PAD_STRIDE = 0x50
};

#define TCAEFRM_VTABLE G_TCAEFRM_VTABLE          /* vtable written by the TCAeFrm ctor and dtor */
#define TCAELAYEPANEL_VTABLE G_TCAELAYEPANEL_VTABLE    /* TCAeLayEPanel vtable */
#define TTYPEWRITER_VTABLE G_TTYPEWRITER_VTABLE      /* TTypewriterText vtable */
#define TCAEFRMNEXT_VTABLE G_TCAEFRMNEXT_VTABLE      /* TCAeFrmNext vtable */
#define TCAEFRM_DERIVED_VTABLE G_ONELINE_VTABLE  /* vtable of the frame built by CreateWithCtor */
#define DRAWCALLBACK_VTABLE G_DRAWCALLBACK_VTABLE     /* TDrawCallbackHolder vtable */

static u32 virtual_method(CPUState* ctx,u32 object,u32 vtable_field,u32 slot){
    return g_u32(ctx,g_u32(ctx,object+vtable_field)+slot);
}
static void set_fpr(CPUState* ctx,int reg,f64 value){ctx->fpr[reg]=value;ctx->ps1[reg]=value;}
/* Virtual destructor call with delete flag 1 (vtable at +0, entry +8). */
static void delete_child14(CPUState* ctx,u32 child){
    if(child)guest_call(ctx,virtual_method(ctx,child,0,8),child,1);
}

/** 800D1158 PSO3_TObjPlayer_GetU16ForSlot (34 instructions).
 * r3 = player. Clears the party-window flags when the slot's linked player is absent or
 * itself; otherwise updates them and sends the party window effect on the action button. */
void port_TObjPlayer_GetU16ForSlot(CPUState* ctx){
    u32 player=ctx->gpr[3];
    /* Linked player of this slot; 0xFFFF means none. */
    u32 linked=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_Thunk8,player);
    if((linked&0xFFFF)==0xFFFF||(linked&0xFFFF)==(guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,player)&0xFFFF)){
        guest_call(ctx,PSO3_Flags_AndNotViaThunk2,player+PLAYER_PARTY_WINDOW);return;
    }
    guest_call(ctx,PSO3_Object_ProcessSub4c,player+PLAYER_PARTY_WINDOW);
    if(guest_call(ctx,PSO3_TObjPlayer_TestActionButtonMask,player))guest_call(ctx,PSO3_WindowEffectParty_CreateAndSend,player+PLAYER_PARTY_WINDOW,player,linked);
}

/** 800CB41C PSO3_TObjPlayer_UpdateStatusParticles (52 instructions).
 * r3 = player. Spawns the status particle in challenge/battle rules when the player is
 * idle, and updates the particle while action bit 2 and status bit 4 are set. No result. */
void port_TObjPlayer_UpdateStatusParticles(CPUState* ctx){
    const u32 ACTION_TEST=PSO3_TObjPlayer_ActionMaskTest,FLAG30=PSO3_TObjPlayer_IsFlag30_2000000;
    u32 player=ctx->gpr[3];
    /* Spawn the particle when idle in challenge/battle rules. */
    if(guest_call(ctx,PSO3_TObjPlayer_IsChallengeOrBattleRules,player)&&!guest_call(ctx,PSO3_TObjPlayer_ReturnMinus1,player)&&guest_call(ctx,PSO3_TObjPlayer_ReturnZero,player)&&
       !guest_call(ctx,ACTION_TEST,player,0x408000)&&!guest_call(ctx,FLAG30,player)&&!guest_call(ctx,PSO3_TObjPlayer_TestFlag334_800000,player))
        guest_call(ctx,PSO3_TObjPlayer_SpawnParticle114,player+PLAYER_PARTICLE);
    /* Keep updating it while action bit 2 and status bit 4 hold. */
    if(!guest_call(ctx,FLAG30,player)&&guest_call(ctx,ACTION_TEST,player,2)&&guest_call(ctx,PSO3_TObjPlayer_TestBit4,player+PLAYER_STATUS_BITS))
        guest_call(ctx,PSO3_TObjPlayer_UpdateParticleAt24,player+PLAYER_PARTICLE);
}

/* Model fields (named in readability round 3). */
enum {
    BINMODEL_TEXTURES = 0x430,   /* TBinModel: -> table of 0x10-byte texture entries */
    BINTEX_OBJECT = 0xC,   /* texture entry: object / texture list word */
    BINTEX1_OBJECT = 0x1C,   /* texture entry 1 (0x10 + 0xC): object / texture list word */
    BINTEX1_DATA = 0x18,   /* texture entry 1 (0x10 + 8): data word, the model */
};

/** 802D1A08 PSO3_Model_IteratePrimitivesWithTexList (51 instructions).
 * r3 = draw value, r4 = pass (0 first, 1 second, <0 both), f1 = scale. Draws the active
 * model's two primitive lists with their texture lists, passing {scale, value} (second
 * pass value*2) to the primitive callback 802D18E8. No result. */
void port_Model_IteratePrimitivesWithTexList(CPUState* ctx){
    const u32 SET_TEXLIST=PSO3_Nj_SetTexList_80388E20,ITERATE=PSO3_Model_IteratePrimitives,CALLBACK=PSO3_Ui_SetScaledShort;
    u32 value=ctx->gpr[3];s32 pass=(s32)ctx->gpr[4];f64 scale=ctx->fpr[1];
    u32 sp=port_frame_enter(ctx,0x20);
    if(g_u32(ctx,G_GAME_ENVMAP_BIN)){
        guest_call(ctx,SET_TEXLIST,g_u32(ctx,g_u32(ctx,g_u32(ctx,G_GAME_ENVMAP_BIN)+BINMODEL_TEXTURES)+BINTEX_OBJECT));
        u32 model=g_u32(ctx,g_u32(ctx,g_u32(ctx,G_GAME_ENVMAP_BIN)+BINMODEL_TEXTURES)+8);
        g_w32(ctx,sp+0xC,value);g_w32(ctx,sp+8,lf_f32bits((f32)scale));
        if(pass<=0)guest_call(ctx,ITERATE,g_u32(ctx,model+4),CALLBACK,sp+8);
        guest_call(ctx,SET_TEXLIST,g_u32(ctx,g_u32(ctx,g_u32(ctx,G_GAME_ENVMAP_BIN)+BINMODEL_TEXTURES)+BINTEX1_OBJECT));
        model=g_u32(ctx,g_u32(ctx,g_u32(ctx,G_GAME_ENVMAP_BIN)+BINMODEL_TEXTURES)+BINTEX1_DATA);
        g_w32(ctx,sp+0xC,value<<1);
        if(pass<0||pass==1)guest_call(ctx,ITERATE,g_u32(ctx,model+4),CALLBACK,sp+8);
    }
    port_frame_leave(ctx,0x20);
}

/** 8021E31C PSO3_TCAeFrm_Ctor (55 instructions).
 * r3 = frame, r4 = parent, r5 = layout descriptor. Base frame-item constructor, class name,
 * default colors/scales, then builds the sprite (mode 0x10 for animated layouts, else 1).
 * Returns the frame. */
void port_TCAeFrm_Ctor(CPUState* ctx){
    u32 frame=ctx->gpr[3],parent=ctx->gpr[4],desc=ctx->gpr[5];
    /* Base constructor, vtable and class name, then default colors/scales. */
    guest_call(ctx,PSO3_TCFrameItem_Ctor,frame,parent,desc);
    g_w32(ctx,frame+FRAME_VTABLE,TCAEFRM_VTABLE);
    guest_call(ctx,FN14_SetClassName,frame,frame,G_STR_TCAE_FRM);
    u32 zero_f32=g_u32(ctx,GUEST_R2-0x427C);   /* f32 0.0 */
    for(u32 i=0;i<4;i++){g_w32(ctx,frame+FRAME_COLOR_BASE+i*FRAME_COLOR_STRIDE,zero_f32);g_w32(ctx,frame+FRAME_COLOR_BASE+4+i*FRAME_COLOR_STRIDE,zero_f32);g_w32(ctx,frame+FRAME_COLOR_BASE+8+i*FRAME_COLOR_STRIDE,zero_f32);}
    g_w32(ctx,frame+FRM_AE_OBJ,0);g_w32(ctx,frame+FRM_DRAW_CARD,0);g_w16(ctx,frame+FRM_LAYOUT_FRAME,0xFFFF);
    g_w32(ctx,frame+FRM_ANCHOR,zero_f32);g_w32(ctx,frame+FRM_ANCHOR+4,zero_f32);
    if((s32)g_u32(ctx,frame+FRM_KIND)!=FRMKIND_AEOBJ)g_w32(ctx,frame+FRM_HIGHLIGHT,0);
    /* Sprite mode 0x10 for animated layouts, else 1. */
    guest_call(ctx,PSO3_TCAeFrm_RebuildSprite_8021DFF4,frame,g_s16(ctx,desc+6)?0x10:1);
    ctx->gpr[3]=frame;
}

/** 8021DF64 PSO3_TCAeFrm_Dtor (36 instructions).
 * r3 = frame, r4 = delete flag. Releases the loading frame object, destroys the base and
 * frees when r4 > 0. Returns the frame. */
void port_TCAeFrm_Dtor(CPUState* ctx){
    u32 frame=ctx->gpr[3],flag=ctx->gpr[4];
    if(!frame){ctx->gpr[3]=0;return;}
    g_w32(ctx,frame+FRAME_VTABLE,TCAEFRM_VTABLE);
    if(g_u32(ctx,frame+FRM_AE_OBJ)){guest_call(ctx,PSO3_TCAeFrm_SetLoadingFrame_8021DA70,0);delete_child14(ctx,g_u32(ctx,frame+FRM_AE_OBJ));}
    /* Destroy the base, free the memory only when the delete flag is positive. */
    guest_call(ctx,PSO3_TCFrameItem_Dtor,frame,0);
    if((s16)flag>0)guest_call(ctx,FN14_SysFree,frame);
    ctx->gpr[3]=frame;
}

/* TWindowMenu fields (named in readability round 3). */
enum {
    MENU_HIDDEN = 0x94,   /* u32 nonzero = menu is not drawn (Render skips it) */
};

/** 8016C958 PSO3_TWindowMenu_Render (43 instructions).
 * r3 = menu window. Builds the scrolled draw parameters and draws parts, cursors, the
 * attached sub-object and the scrollbar. No result. */
void port_TWindowMenu_Render(CPUState* ctx){
    u32 menu=ctx->gpr[3];
    /* Nothing to draw while the hidden field is set. */
    if(g_u32(ctx,menu+MENU_HIDDEN))return;
    /* Scrolled draw parameters, then parts, cursors, sub-object, scrollbar. */
    u32 params=guest_call(ctx,PSO3_TWindow_BuildDrawParamsScrolled);
    guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,menu,params);
    guest_call(ctx,PSO3_WinParts_UpdateAll,menu,menu+MENU_PARTS,params);
    if(!(g_u16(ctx,menu+MENU_FLAGS)&0x80)){guest_call(ctx,PSO3_TWindowMenu_DrawCursor,menu,params);guest_call(ctx,PSO3_TWindowMenu_DrawSecondaryCursor,menu,params);}
    if(g_u32(ctx,menu+MENU_HELPER_Q))guest_call(ctx,PSO3_Thunk_80182978,g_u32(ctx,menu+MENU_HELPER_Q),params);
    if(g_u32(ctx,menu+SLMENU_SCROLL_B))guest_call(ctx,PSO3_TWindowMenu_DrawScrollbarIfNeeded,g_u32(ctx,menu+SLMENU_SCROLL_B),params,menu+WMENU_SCROLL_STATE);
}

/** 801F079C PSO3_TDirectionSelect_AdjustHudFlags (31 instructions).
 * r3 = action list, r4 = seat, r5 = HUD flags. Sets 0x200 for the active seat and 0x40
 * when the active action's kind is 7. No result. */
void port_TDirectionSelect_AdjustHudFlags(CPUState* ctx){
    const u32 FIND_ACTIVE=PSO3_ActionList_FindActive;
    u32 list=ctx->gpr[3],seat=ctx->gpr[4],flags=ctx->gpr[5];
    guest_call(ctx,FIND_ACTIVE,list);
    /* 0x200 marks the active seat. */
    if(seat==(u32)(s32)(s16)guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC))g_w32(ctx,flags,g_u32(ctx,flags)|0x200);
    /* 0x40 when the active action reports kind 7 (vtable +0x14). */
    u32 action=guest_call(ctx,FIND_ACTIVE,list);
    if(guest_call(ctx,virtual_method(ctx,action,8,0x14),action)==7)g_w32(ctx,flags,g_u32(ctx,flags)|0x40);
}

/** 80161F34 PSO3_TTypewriterText_Dtor (33 instructions).
 * r3 = typewriter text, r4 = delete flag. Frees an owned text copy, destroys the widget
 * base and frees when r4 > 0. Returns the object. */
void port_TTypewriterText_Dtor(CPUState* ctx){
    u32 text=ctx->gpr[3],flag=ctx->gpr[4];
    if(!text){ctx->gpr[3]=0;return;}
    g_w32(ctx,text+8,TTYPEWRITER_VTABLE);
    if(g_u32(ctx,text+TW_STRING)&&(g_u16(ctx,text+TW_FLAGS)&0x20)){
        g_w16(ctx,text+TW_FLAGS,(u16)(g_u16(ctx,text+TW_FLAGS)&~0x20u));
        guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,text+TW_STRING));
    }
    guest_call(ctx,PSO3_TUIWidgetBase2_Dtor,text,0);
    if((s16)flag>0)guest_call(ctx,FN14_SysFree,text);
    ctx->gpr[3]=text;
}

/* Shared body of the two scaled window sprite quads: r3 = window, f1/f2 = position,
 * f3 = depth, f4 = horizontal offset applied when it passes the threshold test. */
static void scaled_quad14(CPUState* ctx,int add_when_above,u32 const_u0,u32 const_v1){
    u32 window=ctx->gpr[3],sp=port_frame_enter(ctx,0x40);
    f64 x=ctx->fpr[1],y=ctx->fpr[2],depth=ctx->fpr[3],offset=ctx->fpr[4];
    f64 threshold=g_f32(ctx,GUEST_R2-0x5B80);
    g_w32(ctx,sp+8,lf_f32bits((f32)x));g_w32(ctx,sp+0xC,lf_f32bits((f32)y));
    if(add_when_above?offset>threshold:offset<threshold)g_w32(ctx,sp+8,lf_f32bits((f32)((f64)(f32)x+offset)));
    f64 width=(f32)(g_f32(ctx,GUEST_R2-0x5B7C)+g_f32(ctx,sp+8));
    f64 height=(f32)(g_f32(ctx,GUEST_R2-0x5B78)+g_f32(ctx,sp+0xC));
    g_w32(ctx,sp+0x10,lf_f32bits((f32)width));g_w32(ctx,sp+0x14,lf_f32bits((f32)height));
    g_w32(ctx,sp+0x18,g_u32(ctx,GUEST_R2-const_u0));g_w32(ctx,sp+0x1C,g_u32(ctx,GUEST_R2-0x5B70));
    g_w32(ctx,sp+0x20,g_u32(ctx,GUEST_R2-const_v1));g_w32(ctx,sp+0x24,g_u32(ctx,GUEST_R2-0x5B68));
    set_fpr(ctx,0,g_f32(ctx,GUEST_R2-0x5B68));set_fpr(ctx,1,g_f32(ctx,GUEST_R2-const_v1));
    set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x5B70));set_fpr(ctx,3,g_f32(ctx,GUEST_R2-const_u0));
    set_fpr(ctx,4,height);set_fpr(ctx,5,width);
    guest_call(ctx,PSO3_Window_ScaleRect_801585A0,window,sp+8);
    ctx->fpr[1]=depth;
    guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+8);
    port_frame_leave(ctx,0x40);
}
/** 801729CC PSO3_Window_DrawScaledSpriteQuadA (41 instructions).
 * Scaled window sprite quad; the offset applies when above the threshold. No result. */
void port_Window_DrawScaledSpriteQuadA(CPUState* ctx){scaled_quad14(ctx,1,0x5B64,0x5B60);}
/** 80172928 PSO3_Window_DrawScaledSpriteQuadB (41 instructions).
 * Mirrored variant: offset applies below the threshold, other UVs. No result. */
void port_Window_DrawScaledSpriteQuadB(CPUState* ctx){scaled_quad14(ctx,0,0x5B74,0x5B6C);}

/** 800E8DF4 PSO3_PlayerAct_Idle_Update (48 instructions).
 * r3 = player. Moves with collision, then ticks TP and HP regeneration while the
 * respective flags are set outside sub-scene 0x0F. No result. */
void port_PlayerAct_Idle_Update(CPUState* ctx){
    u32 player=ctx->gpr[3];
    /* Move: 0 = apply velocity, 1 = vector buffer thunk. */
    u32 moved=guest_call(ctx,PSO3_TObjPlayer_TryMoveWithCollision,player);
    if(moved==0)guest_call(ctx,PSO3_TObjPlayer_ApplyVelocity,player);
    else if(moved==1)guest_call(ctx,PSO3_csnVectorUnderUseBuffer_Thunk,player);
    /* TP regeneration tick. */
    if(guest_call(ctx,PSO3_TObjPlayer_TestFlag890Bit3,player)&&!guest_call(ctx,FN14_IsSubScene0F)&&guest_call(ctx,FN14_Regen,player))
        guest_call(ctx,PSO3_TObjPlayer_AddTP,player,1);
    /* HP regeneration tick. */
    if(guest_call(ctx,PSO3_Object_Get890Bit3,player)&&!guest_call(ctx,FN14_IsSubScene0F)&&guest_call(ctx,FN14_Regen,player))
        guest_call(ctx,PSO3_TObj_Heal,player,1);
}

/* slw: shift amounts 32..63 give 0. */
static u32 slw14(u32 value,u32 shift){shift&=0x3F;return shift>31?0:value<<shift;}

/** 80259478 PSO3_GridRegion_BuildRadius (34 instructions).
 * r3 = grid (row words), r4 = board row, r5 = center column, r6 = radius. Clears the grid
 * and sets the radius mask (shifted to the row) for each passable column in range. */
void port_GridRegion_BuildRadius(CPUState* ctx){
    u32 grid=ctx->gpr[3],row=ctx->gpr[4];s32 center=(s32)ctx->gpr[5],radius=(s32)ctx->gpr[6];
    guest_call(ctx,PSO3_GridRegion_Clear);
    /* Mask shifted to the row, written per passable column in range. */
    u32 shift=0xFu-row,mask=g_u32(ctx,GRID_MASKS14+((u32)radius<<2));
    for(s32 column=center-radius;column<=center+radius;column++)
        if(guest_call(ctx,FN14_IsPassable,row,(u32)column))g_w32(ctx,grid+((u32)column<<2),slw14(mask,shift));
}

/** 8008F18C PSO3_LightFlash_AddOrUpdate (44 instructions).
 * r3 = flash id, f1/f2 = parameters. Updates the flash with this id among the 8 slots
 * (stopping at the 0xFFFF end marker) or appends a new one. No result. */
void port_LightFlash_AddOrUpdate(CPUState* ctx){
    enum { PARAM_A=0x1C, PARAM_B=0x20, FLAGS=0x24, ID=0x28, STRIDE=0x2C };
    const u32 FLASHES=G_GAME_AREA_LIGHTS;
    u32 id=ctx->gpr[3];s32 count=(s32)g_u32(ctx,G_GAME_AREA_LIGHT_COUNT);
    if(count>=8)return;
    u32 a=lf_f32bits((f32)ctx->fpr[1]),b=lf_f32bits((f32)ctx->fpr[2]);
    for(u32 i=0;i<8;i++){
        u32 flash=FLASHES+i*STRIDE,existing=g_u32(ctx,flash+ID);
        if(existing==id){
            g_w32(ctx,flash+ID,id);g_w32(ctx,flash+PARAM_A,a);g_w32(ctx,flash+PARAM_B,b);
            g_w32(ctx,flash+FLAGS,g_u32(ctx,flash+FLAGS)|1);return;
        }
        if(existing==0xFFFF)break;
    }
    u32 flash=FLASHES+(u32)count*STRIDE;
    g_w32(ctx,flash+ID,id);g_w32(ctx,flash+PARAM_A,a);g_w32(ctx,flash+PARAM_B,b);
    u32 flags=g_u32(ctx,flash+FLAGS);
    g_w32(ctx,G_GAME_AREA_LIGHT_COUNT,g_u32(ctx,G_GAME_AREA_LIGHT_COUNT)+1);
    g_w32(ctx,flash+FLAGS,flags|1);
    ctx->gpr[3]=flags;
}

/** 801BA024 PSO3_TChoiceMenu_UpdateChoice (46 instructions).
 * r3 = choice menu owner. Creates the choice window; on a decision either recreates it
 * (choice 1) or stores the choice and state 2; on cancel recreates it. No result. */
void port_TChoiceMenu_UpdateChoice(CPUState* ctx){
    enum { CHOICE=0x20, STATE=0x24, MENU=0x40 };const u32 CREATE=PSO3_TChoiceMenu_CreateChoiceMenu;
    u32 owner=ctx->gpr[3];
    if(!g_u32(ctx,owner+MENU)){g_w32(ctx,owner+MENU,guest_call(ctx,CREATE,owner,0));return;}
    if(guest_call(ctx,PSO3_Object_CheckField30,g_u32(ctx,owner+MENU))){
        u32 choice=guest_call(ctx,PSO3_Object_GetIndexed2cc,g_u32(ctx,owner+MENU));
        if((s32)choice==1){guest_call(ctx,FN14_MarkForDelete,g_u32(ctx,owner+MENU));g_w32(ctx,owner+MENU,guest_call(ctx,CREATE,owner,1));}
        else{g_w32(ctx,owner+CHOICE,choice);g_w32(ctx,owner+STATE,2);}
    }else if(guest_call(ctx,PSO3_Object_CheckField34,g_u32(ctx,owner+MENU))){
        guest_call(ctx,FN14_MarkForDelete,g_u32(ctx,owner+MENU));
        g_w32(ctx,owner+MENU,guest_call(ctx,CREATE,owner,0));
    }
}

/** 803070D8 PSO3_TDrawCursor_Render (33 instructions).
 * r3 = cursor. Draws its four corner sprites (modes 0x8000001/0/3/2). No result. */
void port_TDrawCursor_Render(CPUState* ctx){
    static const u32 corners[4][2]={{0x20,0x8000001u},{0x2C,0x8000000u},{0x38,0x8000003u},{0x44,0x8000002u}};
    u32 cursor=ctx->gpr[3];
    for(int i=0;i<4;i++)guest_call(ctx,PSO3_TCardModTex_DrawCardSpriteWithModulate,cursor+corners[i][0],g_u32(ctx,cursor+0x1C),corners[i][1],0xFFFFFFFFu);
}

/** 800DDF9C PSO3_TPlyOnCountOver_GetPlayerMarkerKind (33 instructions).
 * r3 = count-over state. Returns marker kind 1..4 for the first set status bit, else 0. */
void port_TPlyOnCountOver_GetPlayerMarkerKind(CPUState* ctx){
    u32 state=ctx->gpr[3],kind;
    if(guest_call(ctx,PSO3_TPlyOnCountOver_TestBit2_b,state))kind=1;
    else if(guest_call(ctx,PSO3_TObjPlayer_TestBit4,state))kind=2;
    else if(guest_call(ctx,PSO3_TPlyOnCountOver_TestBit8_b,state))kind=3;
    else kind=guest_call(ctx,PSO3_TPlyOnCountOver_TestBit10,state)?4:0;
    ctx->gpr[3]=kind;
}

/* UpdatePlaytime fields (named in readability round 3). */
enum {
    GAMEDATA_PLAYTIME = 0xC,   /* u32 play time in seconds of the save record */
};

/** 80119AB8 PSO3_UpdatePlaytime (32 instructions).
 * No arguments. Adds the seconds elapsed since the last calendar sample to the active save
 * record's play time and returns the total (0 without a record). */
void port_UpdatePlaytime(CPUState* ctx){
    const u32 CLOCK=G_CHAR_TIME_RECORD,TO_SECONDS=PSO3_Time_ToSecondsSince2000;
    u32 sp=port_frame_enter(ctx,0x10);
    if(!g_u32(ctx,G_SAVE_GAMEDATA_COPY_8057CB14)){ctx->gpr[3]=0;port_frame_leave(ctx,0x10);return;}
    guest_call(ctx,TO_SECONDS,CLOCK,sp+0xC);
    guest_call(ctx,PSO3_GetCalendarTime,CLOCK);
    guest_call(ctx,TO_SECONDS,CLOCK,sp+8);
    u32 record=g_u32(ctx,G_SAVE_GAMEDATA_COPY_8057CB14);
    g_w32(ctx,record+GAMEDATA_PLAYTIME,g_u32(ctx,record+GAMEDATA_PLAYTIME)+(g_u32(ctx,sp+8)-g_u32(ctx,sp+0xC)));
    ctx->gpr[3]=g_u32(ctx,g_u32(ctx,G_SAVE_GAMEDATA_COPY_8057CB14)+GAMEDATA_PLAYTIME);
    port_frame_leave(ctx,0x10);
}

/* TWindowSubStatusDisp fields (named in readability round 3). */
enum {
    STATUSDISP_MODE_OBJ = 0x68,   /* -> object whose first byte selects the ptmf row (page list) */
};

/** 8017D050 PSO3_TWindowSubStatusDisp_Update (30 instructions).
 * r3 = sub-status window. Handles page input (rebuilding entries), mode dispatch, then
 * updates and draws its parts. No result. */
void port_TWindowSubStatusDisp_Update(CPUState* ctx){
    u32 window=ctx->gpr[3];
    if(!(g_u32(ctx,window+SLMENU_FLAGS)&2))g_w32(ctx,window+MENU_FADE,0x1000000u);
    if(guest_call(ctx,PSO3_WinList_HandlePageInput,g_u32(ctx,window+STATUSDISP_MODE_OBJ))){
        guest_call(ctx,PSO3_WEntryArray_Free,window+MENU_PARTS);
        guest_call(ctx,PSO3_TWindowSubStatusDisp_DispatchByModeB,window);
    }
    guest_call(ctx,PSO3_TWindowSubStatusDisp_DispatchByModeA,window);
    guest_call(ctx,PSO3_TWindow_Thunk150ebc,window);
    guest_call(ctx,PSO3_WinParts_DrawAll,window,window+MENU_PARTS);
}

/** 80259500 PSO3_GridRegion_BuildFromBoardPassable (54 instructions).
 * r3 = grid, r4 = board row, r5 = column, r6 = length. Clears the grid, then walks left and
 * right from the column over passable cells, writing the decreasing-width masks. */
void port_GridRegion_BuildFromBoardPassable(CPUState* ctx){
    u32 grid=ctx->gpr[3],row=ctx->gpr[4];s32 column=(s32)ctx->gpr[5],length=(s32)ctx->gpr[6];
    guest_call(ctx,PSO3_GridRegion_Clear);
    /* Walk left, then right, writing the decreasing-width masks. */
    u32 shift=0xFu-row,start=GRID_MASKS14+((u32)length<<2);
    u32 mask=start;
    for(s32 left=length;left>=0;left--){
        if(!guest_call(ctx,FN14_IsPassable,row,(u32)column))break;
        u32 bits=g_u32(ctx,mask),at=grid+((u32)column<<2);
        column--;mask-=4;
        g_w32(ctx,at,slw14(bits,shift));
    }
    mask=start;
    for(s32 left=length;left>=0;left--){
        if(!guest_call(ctx,FN14_IsPassable,row,(u32)column))break;
        u32 bits=g_u32(ctx,mask),at=grid+((u32)column<<2);
        column++;mask-=4;
        g_w32(ctx,at,slw14(bits,shift));
    }
}

/** 802C3124 PSO3_TCCAdGetCard_SetTimeLimitText (48 instructions).
 * r3 = get-card screen, r4 = frames left. Formats the remaining seconds (frames / frame
 * step) into its text buffer and shows it in layout element 0x116. No result. */
void port_TCCAdGetCard_SetTimeLimitText(CPUState* ctx){
    enum { TEXT=0x18C, LAYOUT=0x8C, STYLE=0x17C };
    u32 screen=ctx->gpr[3];s32 frames=(s32)ctx->gpr[4];
    u32 sp=port_frame_enter(ctx,0x20);
    if(frames<0)frames=0;
    guest_call(ctx,SDK_memset,screen+TEXT,0,0x14);
    /* seconds = frames / frame step (int to double via the 0x43300000 magic). */
    guest_call(ctx,PSO3_Video_GetFrameStep);
    f64 step=ctx->fpr[1];
    u32 low=(u32)frames^0x80000000u;
    g_w32(ctx,sp+0xC,low);g_w32(ctx,sp+8,0x43300000u);
    f64 magic=lf_f64(((u64)g_u32(ctx,G_F64_I2F_BIAS_17D0)<<32)|g_u32(ctx,0x804217D4u));
    f64 value=(f64)(f32)(lf_f64(((u64)0x43300000u<<32)|low)-magic);
    value=(f64)(f32)(value/step);
    u64 bits=lf_f64bits(value),converted;
    if(ppc_fctiw(ctx,value,true,&converted))bits=converted;
    g_w32(ctx,sp+0x10,(u32)(bits>>32));g_w32(ctx,sp+0x14,(u32)bits);
    ctx->fpr[0]=lf_f64(bits);ctx->fpr[2]=magic;
    u32 format=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x29,0x15);
    ctx->cr&=~(1u<<25);   /* integer-only varargs */
    guest_call(ctx,SDK_snprintf,screen+TEXT,0x13,format,(u32)bits);
    u32 layout=g_u32(ctx,screen+LAYOUT);
    if(layout)guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,layout+0x1C,0x116,screen+STYLE);
    port_frame_leave(ctx,0x20);
}

/** 802849C8 PSO3_TCDeckEdit_SubMenu_SelectCard_Update (54 instructions).
 * r3 = deck-edit select-card submenu. Deletes itself when finished; otherwise drops the
 * hold flags when the stick is held, runs its state (vtable +0x18) and plays the queued
 * cursor sound (flag 0x800). No result. */
void port_TCDeckEdit_SubMenu_SelectCard_Update(CPUState* ctx){
    enum { DECKEDIT_FLAGS=0x2558 };
    u32 menu=ctx->gpr[3];
    if(guest_call(ctx,PSO3_Object_Get2558Bit0,menu)){
        if(g_u32(ctx,menu+DECKEDIT_FLAGS)&0x400)guest_call(ctx,FN14_MarkForDelete,menu);
        return;
    }
    if(!guest_call(ctx,FN14_ShortCutActive)){
        u32 pad=guest_call(ctx,FN14_PlayerBusyPad,menu);
        if(guest_call(ctx,PSO3_Pad_IsHeldWithStick,PADS14+pad*PAD_STRIDE+PAD_BUTTON_STATE,0x6F6))g_w32(ctx,menu+DECKEDIT_FLAGS,g_u32(ctx,menu+DECKEDIT_FLAGS)&0xFFFFBE7Fu);
    }
    guest_call(ctx,virtual_method(ctx,menu,0x18,0x18),menu);
    if(g_u32(ctx,menu+DECKEDIT_FLAGS)&0x800){
        guest_call(ctx,PSO3_SE_Play_80130608,0x5145Cu,0,0,0);
        g_w32(ctx,menu+DECKEDIT_FLAGS,g_u32(ctx,menu+DECKEDIT_FLAGS)&~0x800u);
    }
}

/** 80263694 PSO3_TCAeLayEPanel_Dtor (34 instructions).
 * r3 = panel, r4 = delete flag. Deletes its child (+0xDC), destroys the base frame and
 * frees when r4 > 0. Returns the panel. */
void port_TCAeLayEPanel_Dtor(CPUState* ctx){
    u32 panel=ctx->gpr[3],flag=ctx->gpr[4];
    if(!panel){ctx->gpr[3]=0;return;}
    g_w32(ctx,panel+FRAME_VTABLE,TCAELAYEPANEL_VTABLE);
    if(g_u32(ctx,panel+FRAME_EXTRA_CHILD)){delete_child14(ctx,g_u32(ctx,panel+FRAME_EXTRA_CHILD));g_w32(ctx,panel+FRAME_EXTRA_CHILD,0);}
    guest_call(ctx,FN14_FrmDtor,panel,0);
    if((s16)flag>0)guest_call(ctx,FN14_SysFree,panel);
    ctx->gpr[3]=panel;
}

/** 80262FD8 PSO3_TCAeLayEPanel_Create (41 instructions).
 * r3 = parent, r4 = layout. Allocates and constructs a panel; returns it or 0. */
void port_TCAeLayEPanel_Create(CPUState* ctx){
    u32 parent=ctx->gpr[3],layout=ctx->gpr[4];
    u32 panel=guest_call(ctx,PSO3_SysAlloc_8002C654,0xE0);
    if(panel)panel=guest_call(ctx,PSO3_TCAeLayEPanel_Ctor,panel,parent,layout);
    ctx->gpr[3]=panel;
}

/** 80283B54 PSO3_TCDeckEdit_SubMenu_SelectCard_BeginHoldIfStickHeld (51 instructions).
 * r3 = deck edit. In select mode with the stick held on a card entry, activates the entry
 * and pushes hold mode 2. No result. */
void port_TCDeckEdit_SubMenu_SelectCard_BeginHoldIfStickHeld(CPUState* ctx){
    u32 edit=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    if(guest_call(ctx,PSO3_TCDeckEdit_IsMode,edit,1)&&guest_call(ctx,PSO3_TCDeckEdit_Is255C,edit,0)){
        g_w32(ctx,sp+8,0);
        if(!guest_call(ctx,PSO3_Object_Get2558Bit3,edit)&&guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,edit,sp+8)){
            s32 held=0;
            if(!guest_call(ctx,FN14_ShortCutActive)){
                u32 pad=guest_call(ctx,FN14_PlayerBusyPad,edit);
                held=g_s16(ctx,PADS14+pad*PAD_STRIDE+PAD_STICK_H);
            }
            if(held){
                guest_call(ctx,PSO3_Object_Activate2,g_u32(ctx,sp+8));
                g_w32(ctx,edit+DECKEDIT_REPEAT_TIMER,0);
                guest_call(ctx,PSO3_TCDeckEdit_PushMode,edit,2);
            }
        }
    }
    port_frame_leave(ctx,0x20);
}

/* TGameModeSelect fields (named in readability round 3). */
enum {
    GMSELECT_UI = 0x20,   /* UI object marked for delete in the dtor */
};

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_EMBEDDED = 0x1C,   /* embedded layout element of a TAeLayer */
};

/** 801BAD70 PSO3_TGameModeSelect_StartExitTransition (60 instructions).
 * r3 = game mode select. Once: starts the exit layer and BGM crossfade (selections 0/2/3)
 * or a scene task, and marks the transition started. Returns 1 when the exit layer has
 * finished, else the done flag (bit 4). */
void port_TGameModeSelect_StartExitTransition(CPUState* ctx){
    enum { FLAGS=0x3C, MODESEL_LAYER_B=0x50 };
    u32 select=ctx->gpr[3];
    if(!(g_u32(ctx,select+FLAGS)&2)){
        u32 selection=guest_call(ctx,PSO3_TGameModeSelect_GetSelection);
        if(selection==0||selection==2||selection==3){
            u32 layer=guest_call(ctx,FN14_HeapAlloc,0xA4);
            if(layer)layer=guest_call(ctx,PSO3_TAeLayer_Ctor,layer,g_u32(ctx,select+GMSELECT_UI),g_u32(ctx,select+0x4C),0x1BD,0x10);
            g_w32(ctx,select+MODESEL_LAYER_B,layer);
            guest_call(ctx,PSO3_Bgm_BeginCrossfade,0x1E);
        }else{
            u32 task=guest_call(ctx,FN14_HeapAlloc,0x28);
            if(task)guest_call(ctx,PSO3_TTask80438f98_Ctor,task,g_u32(ctx,G_GAME_OBJ_ROOT_E),PSO3_UIObject_MarkForDeleteAndSetVisible);
        }
        g_w32(ctx,select+FLAGS,g_u32(ctx,select+FLAGS)|2);
    }
    u32 layer=g_u32(ctx,select+MODESEL_LAYER_B);
    if(layer&&guest_call(ctx,PSO3_CardObjFlags_Test80,layer+AELAYER_EMBEDDED)){ctx->gpr[3]=1;return;}
    ctx->gpr[3]=g_u32(ctx,select+FLAGS)&4;
}

/** 802971E4 PSO3_TCAeFrmNext_Ctor (33 instructions).
 * r3 = frame, r4/r5 = base constructor arguments. Builds a "next" button frame with the
 * highlight enabled. Returns the frame. */
void port_TCAeFrmNext_Ctor(CPUState* ctx){
    u32 frame=ctx->gpr[3];
    guest_call(ctx,FN14_FrmCtor,frame,ctx->gpr[4],ctx->gpr[5]);
    g_w32(ctx,frame+FRAME_VTABLE,TCAEFRMNEXT_VTABLE);
    guest_call(ctx,FN14_SetClassName,frame,frame,G_STR_TCAE_FRM_NEXT);
    g_w32(ctx,frame+FRAME_TICKS,0);
    if((s32)g_u32(ctx,frame+FRM_KIND)==FRMKIND_LAYOUT_TEXT)g_w32(ctx,frame+FRM_DRAW_CARD,1);
    g_w32(ctx,frame+FRAME_EXTRA_CHILD,0);
    guest_call(ctx,PSO3_TCAeFrm_SetHighlight,frame,1,0);
    ctx->gpr[3]=frame;
}

/* TCAeFrmOneLine fields (named in readability round 3). */
enum {
    ONELINE_LAST_SLOT = 0x268,   /* s32 last shown slot (init 0xB) */
    ONELINE_FORMAT = 0x270,   /* s32 format switch */
    ONELINE_RESULT = 0x26C,   /* s32 result flag */
    ONELINE_PLAN = 0x274,   /* text-box plan record (copied from default) */
};

/** 80215508 PSO3_TCAeFrm_CreateWithCtor (30 instructions).
 * r3 = frame, r4/r5 = base constructor arguments. Builds the derived frame with default
 * scales, kind 0xB and the default offset vector. Returns the frame. */
void port_TCAeFrm_CreateWithCtor(CPUState* ctx){
    u32 frame=ctx->gpr[3];
    guest_call(ctx,FN14_FrmCtor,frame,ctx->gpr[4],ctx->gpr[5]);
    g_w32(ctx,frame+FRAME_VTABLE,TCAEFRM_DERIVED_VTABLE);
    u32 scale=g_u32(ctx,GUEST_R2-0x4314);   /* f32 0.0 */
    g_w32(ctx,frame+FRAME_TICKS,0);g_w8(ctx,frame+FRAME_EXTRA_CHILD,0);
    g_w32(ctx,frame+0x25C,scale);g_w32(ctx,frame+0x260,scale);g_w32(ctx,frame+0x264,scale);
    g_w32(ctx,frame+ONELINE_LAST_SLOT,0xB);g_w32(ctx,frame+ONELINE_FORMAT,0);g_w32(ctx,frame+ONELINE_RESULT,0);
    guest_call(ctx,PSO3_Vec3_Copy_ThunkN,frame+ONELINE_PLAN,0x80474858u);
    ctx->gpr[3]=frame;
}

/** 800E4E54 PSO3_TObjPlayer_SetTechLevelClamped (34 instructions).
 * r3 = player, r4 = level, r5 = technique. In state 3, clamps the level to the
 * technique's maximum, then stores it. No result. */
void port_TObjPlayer_SetTechLevelClamped(CPUState* ctx){
    const u32 MAX_LEVEL=PSO3_TObjPlayer_GetByte5C;
    u32 player=ctx->gpr[3],level=ctx->gpr[4],tech=ctx->gpr[5];
    if(guest_call(ctx,PSO3_TObjPlayer_IsState324Eq3,player)&&!guest_call(ctx,PSO3_U8_IsNotFF,level)){
        u32 maximum=guest_call(ctx,MAX_LEVEL,player+PLAYER_TECH_TABLE,tech)&0xFF;
        if((level&0xFF)>maximum)level=guest_call(ctx,MAX_LEVEL,player+PLAYER_TECH_TABLE,tech);
    }
    guest_call(ctx,PSO3_Object_SetByteAt48,player+PLAYER_TECH_TABLE,tech,level);
}

/** 800CBDF8 PSO3_TObjPlayer_Controller_SetValueAndSync (38 instructions).
 * r3 = player, r4 = controller value. When it changes (and the scene is 0x0E/0x0F),
 * forwards it to the controller (vtable +0x18) and updates the motion. No result. */
void port_TObjPlayer_Controller_SetValueAndSync(CPUState* ctx){
    u32 player=ctx->gpr[3];s32 value=(s16)ctx->gpr[4];
    if(value==(s32)guest_call(ctx,PSO3_TObjPlayer_Controller_Call1950f8,g_u32(ctx,player+PLAYER_CONTROLLER)))return;
    if(!guest_call(ctx,PSO3_TObjPlayer_IsScene0EOr0F,G_CURRENT_SCENE))return;
    u32 current=guest_call(ctx,PSO3_TObjPlayer_Controller_GetValue_b,player);
    u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,player)&0xFFFF;
    u32 controller=g_u32(ctx,player+PLAYER_CONTROLLER);
    guest_call(ctx,virtual_method(ctx,controller,8,0x18),controller,id,current,(u32)value);
    guest_call(ctx,PSO3_TObjPlayer_SetMotionFromController,player);
}

/* TDrawCallbackHolder fields (named in readability round 3). */
enum {
    DCH_VTABLE = 0x18,   /* vtable pointer, reset to DRAWCALLBACK_VTABLE in the dtor */
};

/** 802D0738 PSO3_TDrawCallbackHolder_Dtor (32 instructions).
 * r3 = holder, r4 = delete flag. Deletes the callback object (+0x48), destroys the base
 * object and frees it to the heap when r4 > 0. Returns the holder. */
void port_TDrawCallbackHolder_Dtor(CPUState* ctx){
    u32 holder=ctx->gpr[3],flag=ctx->gpr[4];
    if(!holder){ctx->gpr[3]=0;return;}
    g_w32(ctx,holder+DCH_VTABLE,DRAWCALLBACK_VTABLE);
    delete_child14(ctx,g_u32(ctx,holder+DCH_UI_OBJ));
    guest_call(ctx,PSO3_TObject_Dtor,holder,0);
    if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,holder);
    ctx->gpr[3]=holder;
}
