/* Native hooks for FuzziqerSoftware AR-derived Enhance options. Included after host_guest_call. */
#include "enhance_ar.h"
static bool enhance_ar_call(CPUState* ctx,u32 address) {
    const u32 lr=ctx->lr&~3u;
    if(address==0x80347A18u&&lr==0x800F32C8u)
        enhance_ar_info_text(ctx,ctx->gpr[3],0xAC);
    if(address==0x8034791Cu&&(lr==0x800F009Cu||lr==0x800F06B8u)){
        const u32 dst=ctx->gpr[3],src=ctx->gpr[4],count=ctx->gpr[5];
        if(!enhance_ar_span(ctx,dst,count)||!enhance_ar_span(ctx,src,count))return false;
        u32 c=1;
        for(u32 i=0;i<count;i++){if(c)c=g_u8(ctx,src+i);g_w8(ctx,dst+i,c);}
        enhance_ar_info_text(ctx,dst,count);ctx->gpr[3]=dst;ctx->pc=lr;return true;
    }
    if(address==0x8012FD44u&&hostgfx_disable_censor()){
        const u32 dest=ctx->gpr[4];
        if(!enhance_ar_copy_chat(ctx,ctx->gpr[3],dest))return false;
        ctx->gpr[3]=dest;ctx->pc=lr;return true;
    }
    if(address==0x801A3028u&&lr==0x801A1C88u&&hostgfx_dressing_room()){
        ctx->gpr[3]=1;ctx->pc=lr;return true;
    }
    if(address==0x80200170u&&enhance_ar_character_seat(ctx,ctx->gpr[4])==1){
        const u32 player=ctx->gpr[4],card=ctx->gpr[3];
        const u32 identity=host_guest_call(ctx,0x8011B56Cu,1,&player);
        if(!identity){ctx->gpr[3]=card;return false;}
        ctx->gpr[3]=identity+0x370;ctx->pc=lr;return true;
    }
    if(address==0x801E9AA4u&&(lr==0x802A5EF0u||lr==0x80201128u||lr==0x80200190u)){
        const int own=enhance_ar_character_seat(ctx,ctx->gpr[4]);
        if(own>=0){ctx->gpr[3]=(u32)own;ctx->pc=lr;return true;}
    }
    return false;
}

