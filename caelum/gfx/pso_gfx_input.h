#ifndef PSO_GFX_INPUT_H
#define PSO_GFX_INPUT_H

/* PAL scene table 0x8043443C: these scenes share SessionTick/SessionExit.
 * Their entry mode can change without changing the scene number. In particular,
 * quitting online returns through scene9 and then switches to title mode0. */
static inline int pso_input_on_title(unsigned scene, unsigned mode) {
  if (scene == 18) return 1;
  switch (scene) {
    case 2: case 4: case 6: case 7: case 9: case 10:
    case 11: case 13: case 22: case 23: case 25:
      return mode == 0;
    default: return 0;
  }
}

/* Pure mapping shared by the live PAD path and its integration checks. */
static inline unsigned pso_input_mouse_buttons(unsigned mouse, int title) {
  unsigned buttons = 0;
  if (mouse & SDL_BUTTON_LMASK) {
    buttons |= PAD_BUTTON_A;
    if (title) buttons |= PAD_BUTTON_START;
  }
  if (mouse & SDL_BUTTON_RMASK) buttons |= PAD_BUTTON_B;
  return buttons;
}

/* Mouse displacement becomes distinct D-pad taps, like the wheel. A gesture
 * needs 24 pixels per step; its dominant axis wins so diagonal drift cannot
 * press two menu directions. Keep at most two steps, expire after 150 ms of
 * inactivity, and use the wheel's two-read press / one-read release cadence. */
typedef struct PsoMouseMotion {
  float x, y;
  unsigned long long last_ms;
  unsigned pending_button, button;
  int pending, hold, gap;
} PsoMouseMotion;

static inline void pso_input_motion_clear(PsoMouseMotion* m) {
  PsoMouseMotion empty = {0};
  *m = empty;
}

static inline void pso_input_motion_feed(PsoMouseMotion* m, float dx, float dy, unsigned long long now) {
  /* Ignore invalid deltas and cap event work even for a very large swipe. */
  if (!(dx >= -1000000.f && dx <= 1000000.f && dy >= -1000000.f && dy <= 1000000.f)) return;
  if (dx == 0.f && dy == 0.f) return;
  if (now - m->last_ms > 150) pso_input_motion_clear(m);
  if ((dx > 0 && m->x < 0) || (dx < 0 && m->x > 0)) m->x = 0;
  if ((dy > 0 && m->y < 0) || (dy < 0 && m->y > 0)) m->y = 0;
  m->x += dx; m->y += dy; m->last_ms = now;
  const float ax = m->x < 0 ? -m->x : m->x, ay = m->y < 0 ? -m->y : m->y;
  if (ax < 24.f && ay < 24.f) return;
  const int horizontal = ax > ay;
  const float distance = horizontal ? ax : ay;
  const unsigned button = horizontal ? (m->x < 0 ? PAD_BUTTON_LEFT : PAD_BUTTON_RIGHT)
                                     : (m->y < 0 ? PAD_BUTTON_UP : PAD_BUTTON_DOWN);
  const int steps = distance >= 48.f ? 2 : 1;
  if (m->pending_button != button) m->pending = 0;
  m->pending_button = button;
  m->pending += steps;
  if (m->pending > 2) m->pending = 2;
  const float remainder = distance < 72.f ? distance - 24.f * (int)(distance / 24.f) : 0.f;
  if (horizontal) { m->x = m->x < 0 ? -remainder : remainder; m->y = 0; }
  else { m->y = m->y < 0 ? -remainder : remainder; m->x = 0; }
}

static inline unsigned pso_input_motion_read(PsoMouseMotion* m, unsigned long long now) {
  if (now - m->last_ms > 150) pso_input_motion_clear(m);
  if (m->hold) {
    if (--m->hold == 0) m->gap = 1;
    return m->button;
  }
  if (m->gap) { --m->gap; return 0; }
  if (!m->pending) return 0;
  --m->pending; m->button = m->pending_button; m->hold = 1;
  return m->button;
}

#endif
