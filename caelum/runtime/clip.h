/* Debug recording from a restorable gameplay checkpoint. */
#ifndef PSO_CLIP_H
#define PSO_CLIP_H
#include "core/cpu.h"
#include <stdio.h>
int host_clip_state(FILE*,int,CPUState*);
int hostgfx_clip_state(FILE*,int);
int host_audio_clip_state(FILE*,int,CPUState*);
void host_audio_clip_clock(void);
int host_card_clip_state(FILE*,int,const char*);
int nets_clip_state(FILE*,int);
int net_ave_clip_state(FILE*,int);
int net_ave_clip_ready(void);
int pc_typing_clip_state(FILE*,int);
int nets_clip_begin(const char*);
void nets_clip_end(void);
int hostgfx_clip_begin(const char*);
int hostgfx_clip_end(void);
void hostgfx_clip_clock(void);
int hostgfx_clip_boundary(void);
void hostgfx_tape_extra(char,void*,int);
int hostgfx_clip_poll(void);
void hostgfx_clip_name(char*,unsigned);
void hostgfx_clip_status(int,const char*);
unsigned long long host_pad_frame(void);
#endif
