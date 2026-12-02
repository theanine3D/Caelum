/* Scene render passes used by tutorial and other game scenes. */
#include "port.h"
/* r13 (small-data base) offsets: each slot holds a pointer to a UI object tree. The comment gives the guest
 * address r13+offset (all zero-initialised data, filled at run time). */
enum {
    SDA_TREE_CEBC = -0x5064, /* 8057CEBC */
    SDA_TREE_CEC0 = -0x5060, /* 8057CEC0: the special final tree drawn by Scene_Draw3D */
    SDA_TREE_CEC8 = -0x5058, /* 8057CEC8 */
    SDA_TREE_CED0 = -0x5050, /* 8057CED0 */
    SDA_TREE_CED4 = -0x504C, /* 8057CED4 (= G_GAME_OBJ_ROOT_C) */
    SDA_TREE_CEDC = -0x5044, /* 8057CEDC */
    SDA_TREE_CEE0 = -0x5040, /* 8057CEE0 (= G_GAME_OBJ_ROOT_D) */
    SDA_TREE_CEE4 = -0x503C, /* 8057CEE4 (= G_GAME_OBJ_ROOT_F) */
    SDA_TREE_CEE8 = -0x5038, /* 8057CEE8 */
    SDA_TREE_CEEC = -0x5034, /* 8057CEEC */
    SDA_TREE_CEF0 = -0x5030, /* 8057CEF0 (= G_GAME_OBJ_ROOT_E) */
    SDA_TREE_CEF4 = -0x502C, /* 8057CEF4 */
    SDA_SAVED_CONTROL3D = -0x3194 /* 8057ED8C = G_NJ_RENDER_MODE: Control3D mode to restore */
};
/* TObject field: the task's flag word (bit 2 = render in progress). */
enum { TASK_FLAGS = 0x1C, TASK_RENDERING = 2 };
/* Special-final-tree begin/end hooks called around the last tree in Scene_Draw3D. */
#define FINAL_TREE_BEGIN 0x80393D60u
#define FINAL_TREE_END 0x80393D68u

/* Read the object pointer stored at r13+offset. */
static u32 object(CPUState* c,int offset) { return g_u32(c,c->gpr[13]+(u32)offset); }
/* Hide (hide=1: set flag 0x10) or show (clear flag 0x10) the object tree at r13+offset. */
static void flag(CPUState* c,int offset,int hide) {
    guest_call(c,hide?PSO3_UIObject_SetFlag0x10_80018538:PSO3_TAdDrawLineTask_ClearFlag10_80018220,object(c,offset));
}

/* 801339E0 PSO3_TAdDrawLineTask_RenderWithControl3D,27 instructions:
 * draw the two overlay trees under a saved Control3D mask. */
void port_TAdDrawLineTask_RenderWithControl3D(CPUState* ctx) {
    port_frame_enter(ctx,0x10);
    /* Set the Z mode and render state for the overlay pass. */
    guest_call(ctx,PSO3_Gx_SetZModeAndCompLoc_8009EECC);guest_call(ctx,PSO3_Nj_SetModel_8009EDC8,1);guest_call(ctx,PSO3_RenderState_Save);
    /* Remember the current Control3D mode, switch to mode 1 for the overlay trees. */
    u32 saved=object(ctx,SDA_SAVED_CONTROL3D);guest_call(ctx,PSO3_Nj_Control3D_8038D514,1);
    flag(ctx,SDA_TREE_CEDC,0);guest_call(ctx,PSO3_TObject_RenderChildren_80134750,object(ctx,SDA_TREE_CEDC));
    flag(ctx,SDA_TREE_CEE8,0);guest_call(ctx,PSO3_TObject_RenderChildren_80134750,object(ctx,SDA_TREE_CEE8));
    /* Put the saved Control3D mode and render state back. */
    guest_call(ctx,PSO3_Nj_Control3D_8038D514,saved);guest_call(ctx,PSO3_RenderState_Restore);
    port_frame_leave(ctx,0x10);
}

/* 80133A4C PSO3_TObject_RenderChildrenWithState,16 instructions: render two
 * UI object trees with a saved render state. */
void port_TObject_RenderChildrenWithState(CPUState* ctx) {
    port_frame_enter(ctx,0x10);
    guest_call(ctx,PSO3_Gfx_ResetZState_8009EFB0);guest_call(ctx,PSO3_Nj_SetModel_8009EDC8,1);guest_call(ctx,PSO3_RenderState_Save);
    guest_call(ctx,PSO3_TObject_RenderChildren_80134750,object(ctx,SDA_TREE_CEE0));
    guest_call(ctx,PSO3_TObject_RenderChildren_80134750,object(ctx,SDA_TREE_CEE4));guest_call(ctx,PSO3_RenderState_Restore);
    port_frame_leave(ctx,0x10);
}

/* 80133A8C PSO3_TAdDrawLineTask_RenderWithZState,27 instructions:
 * draw r3's tree with the UI depth pass and hidden unrelated layers. */
void port_TAdDrawLineTask_RenderWithZState(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    guest_call(ctx,PSO3_Gfx_ResetZState_8009EFB0);guest_call(ctx,PSO3_Nj_SetModel_8009EDC8,2);guest_call(ctx,PSO3_RenderState_Save);
    flag(ctx,SDA_TREE_CEBC,1);flag(ctx,SDA_TREE_CEC8,1);flag(ctx,SDA_TREE_CED0,1);
    flag(ctx,SDA_TREE_CED4,0);flag(ctx,SDA_TREE_CEC0,1);
    guest_call(ctx,PSO3_TObject_RenderChildren_80134750,self);guest_call(ctx,PSO3_RenderState_Restore);port_frame_leave(ctx,0x10);
}

/* 80133AF8 PSO3_Scene_Draw3D,53 instructions: render opaque scene layers,
 * then the special final tree before restoring the global texture state. */
void port_Scene_Draw3D(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    guest_call(ctx,PSO3_Gfx_SetOpaqueZState);guest_call(ctx,PSO3_Nj_SetModel_8009EDC8,1);guest_call(ctx,PSO3_RenderState_Save);
    flag(ctx,SDA_TREE_CEBC,0);flag(ctx,SDA_TREE_CEC8,0);flag(ctx,SDA_TREE_CED0,0);
    static const int hidden[]={SDA_TREE_CED4,SDA_TREE_CEDC,SDA_TREE_CEE0,SDA_TREE_CEE4,SDA_TREE_CEE8,SDA_TREE_CEEC,SDA_TREE_CEF0,SDA_TREE_CEF4,SDA_TREE_CEC0};
    for(unsigned k=0;k<sizeof hidden/sizeof *hidden;k++)flag(ctx,hidden[k],1);
    guest_call(ctx,PSO3_TObject_RenderChildren_80134750,self);guest_call(ctx,PSO3_RenderState_Restore);
    guest_call(ctx,PSO3_Nj_SetModel_8009EDC8,1);guest_call(ctx,FINAL_TREE_BEGIN,1);
    flag(ctx,SDA_TREE_CEC0,0);guest_call(ctx,PSO3_TObject_RenderChildren_80134750,object(ctx,SDA_TREE_CEC0));
    guest_call(ctx,FINAL_TREE_END);flag(ctx,SDA_TREE_CEC0,1);guest_call(ctx,PSO3_Call38af88With804a07d8_8009ED9C);
    port_frame_leave(ctx,0x10);
}

/* 80133DD8 PSO3_Scene_DrawOverlay,38 instructions: bracket three overlay
 * trees with the task's render-in-progress flag and saved Control3D state. */
void port_Scene_DrawOverlay(CPUState* ctx) {
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    g_w32(ctx,self+TASK_FLAGS,g_u32(ctx,self+TASK_FLAGS)|TASK_RENDERING);
    /* Set the Z mode and render state for the overlay pass. */
    guest_call(ctx,PSO3_Gx_SetZModeAndCompLoc_8009EECC);guest_call(ctx,PSO3_Nj_SetModel_8009EDC8,1);guest_call(ctx,PSO3_RenderState_Save);
    /* Remember the current Control3D mode, switch to mode 1 for the overlay trees. */
    u32 saved=object(ctx,SDA_SAVED_CONTROL3D);guest_call(ctx,PSO3_Nj_Control3D_8038D514,1);
    static const int trees[]={SDA_TREE_CEEC,SDA_TREE_CEF0,SDA_TREE_CEF4};
    for(unsigned k=0;k<3;k++) {
        flag(ctx,trees[k],0);guest_call(ctx,PSO3_TObject_RenderChildren_80134750,object(ctx,trees[k]));
    }
    /* Put the saved Control3D mode and render state back. */
    guest_call(ctx,PSO3_Nj_Control3D_8038D514,saved);guest_call(ctx,PSO3_RenderState_Restore);
    g_w32(ctx,self+TASK_FLAGS,g_u32(ctx,self+TASK_FLAGS)&~(u32)TASK_RENDERING);port_frame_leave(ctx,0x10);
}
