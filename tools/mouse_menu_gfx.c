/* The integration fixture controls only the OS-focus boundary. All event
 * watching, locking, gesture processing and guest PAD packing remain real. */
#include <SDL3/SDL.h>
extern SDL_Window* pso_mouse_check_focus(void);
#define SDL_GetKeyboardFocus pso_mouse_check_focus
#include "../caelum/gfx/pso_gfx.c"
