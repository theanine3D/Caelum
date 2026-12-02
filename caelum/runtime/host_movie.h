/* host_movie - host movie player for the recomp; see host_movie.c. */
#ifndef HOST_MOVIE_H
#define HOST_MOVIE_H

#include "core/cpu.h"

/* play a Sofdec movie (a CRI file name, e.g. "opning_episode3_e.sfd") in the render window,
 * blocking until it ends or Start/A skips it. 1 = played, 0 = not played (no window, PSO_MOVIE=0,
 * file missing), -1 = the window was closed. */
int host_movie_play(CPUState* ctx, const char* name);

/* cooperative playback for the credits movie (see host_movie.c): the game's own per-frame loop drives it */
int host_movie_coop_open(CPUState* ctx, const char* name);
int host_movie_coop_next(CPUState* ctx);
int host_movie_coop_resume(CPUState* ctx, const char* name, unsigned frames);
int host_movie_coop_done(void);
int host_movie_coop_active(void);
void host_movie_coop_close(void);
#endif
