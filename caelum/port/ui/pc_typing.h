/* pc_typing.h - the PC keyboard as the GameCube ASCII keyboard; see pc_typing.c. */
#ifndef PSO_PC_TYPING_H
#define PSO_PC_TYPING_H

#include <stdbool.h>
#include "core/cpu.h"

/* PSO3_Kbd_Update (0x8008D354) entry: feeds the driver the held PC keys while typing mode is on. Always false: the
 * original runs afterwards. */
bool pc_typing_kbd_update(CPUState* ctx);
/* the on-screen keyboard (TWindowKeyBoardSoft) updated this frame */
void pc_typing_note_softkb(CPUState* ctx, u32 window);
/* TWindowChat_Update (0x8015261C) and TKeyBoardControl_Update (0x8008C910): the windows that carry text entry */
void pc_typing_note_chat(CPUState* ctx, u32 chat);
void pc_typing_note_control(u32 control);

/* debug trace of the chat receive path (never changes behavior) */
void pc_typing_trace_chat(CPUState* ctx, u32 address);
/* true when it ran PSO3_ChatLog_Post itself (debug logging of the result) */
bool pc_typing_chat_post(CPUState* ctx);

#endif
