/* host_audio - host sound for the recomp; see host_audio.c. */
#ifndef HOST_AUDIO_H
#define HOST_AUDIO_H

#include "core/cpu.h"
#include <stddef.h>

/* 1 when host audio is on: PSO_AUDIO=1, or a live render window unless PSO_AUDIO=0 (checked once) */
int host_audio_on(void);
/* the CRI ADXT / MusyX entry points the game calls (cross-chunk): true = served on the host */
bool host_audio_call(CPUState* ctx, u32 address);
/* The next ADXT_StartMemIdx comes from PSO3_Jingle_PlayAcx (jingle index in r30); the original call is recognised by
 * its return address, a readable port's guest_call (sentinel LR) announces it with this. */
void host_audio_note_jingle_start(void);
/* once per pad frame: keeps the game's three ADXT handles in step with the mode (tokens with host
 * audio, 0 without) and restarts the music a resumed save state says is playing */
void host_audio_frame(CPUState* ctx);
void host_audio_shutdown(void);
/* Options > Sound default: the console SRAM is not modelled, so the guest's SRAM image starts all-zero (monaural).
 * Called once, before the game's first OSGetSoundMode: applies caelum.ini [audio] sound_mode, else makes a
 * never-written SRAM stereo like a real console. Safe to call repeatedly (only the first call acts). */
void host_sound_init_sram(CPUState* ctx);
/* 1 = the mixer outputs silence (the players keep running): the window is in the background */
void host_audio_set_muted(int muted);
void host_audio_set_volume(int percent); /* thread-safe live mixer preference, also before audio starts */

/* figure_skin.h (caelum_card_sound.txt): play a modpack sound once with the sound effects' volume. pcm is 16-bit,
 * interleaved when stereo, and must stay valid (the caller caches it for the run). Returns 1 when a voice took it. */
int host_audio_custom_play(const s16* pcm, u32 frames, int channels, int rate);

/* caelum_scene.h (server extension music): the next time the ADX file `name` is started, begin `seconds` into it
 * (wrapped into the loop for a looped file; a file without loop that is already over stays silent). One-shot. */
void host_audio_seek_next(const char* name, double seconds);

/* host_movie.c: play / stop a movie's ADX sound track (the data is copied) */
void host_audio_movie_start(CPUState* ctx, const u8* data, u32 len);
void host_audio_movie_stop(void);

/* host.c: resolve a CRI file name on the disc image like ADXF_Open (cwd first, then the root) */
bool host_disc_lookup(CPUState* ctx, const char* name, u32* off, u32* len);
/* host.c: read at an offset host_disc_lookup returned (the disc image or a mod overlay file) */
bool host_disc_read(u64 off, void* dst, size_t n);

#endif
