/* gxreplay (rendering bring-up): play a GX FIFO capture from the recomp in an
 * Aurora window.
 *
 *   gxreplay <prefix> [--frame N] [--frames K] [--cut B] [--shot <png>]
 *
 * --cut B: each frame's FIFO stops after B bytes (a command boundary; draw bisection).
 * --shot <png>: snapshot (pso_snapshot.cpp, 3D only) near the end (needs --frames >= 4).
 *
 * <prefix>.fifo = the bytes the game wrote to the write-gather pipe (host.c PSO_GXDUMP),
 * <prefix>.idx  = "frame <n> offset <o>" per captured frame + "end offset <o>",
 * <prefix>.ram  = guest RAM after the last captured frame (big-endian, base 0x80000000).
 * The RAM is handed to Aurora as guest memory (GXAuroraSetGuestMemory, an aurora-source patch),
 * so the stream's physical addresses - vertex arrays, textures, display lists - resolve into it.
 * Each window frame replays one captured frame (cycling, or only --frame N); GPU state carries
 * over between them as on the hardware, so state set before the capture is missing only until
 * the stream sets it again.
 */
#include <aurora/aurora.h>
#include <aurora/event.h>
#include <aurora/main.h>
#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FRAMES 256

extern void aurora_pso_snapshot_request(const char* path);

static unsigned char* load(const char* prefix, const char* ext, long* size) {
  char path[1024];
  snprintf(path, sizeof path, "%s%s", prefix, ext);
  FILE* f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "gxreplay: cannot open %s\n", path);
    exit(1);
  }
  fseek(f, 0, SEEK_END);
  *size = ftell(f);
  fseek(f, 0, SEEK_SET);
  unsigned char* p = (unsigned char*)malloc(*size ? *size : 1);
  if (fread(p, 1, *size, f) != (size_t)*size) {
    fprintf(stderr, "gxreplay: short read %s\n", path);
    exit(1);
  }
  fclose(f);
  return p;
}

static void log_callback(AuroraLogLevel level, const char* module, const char* message, unsigned int len) {
  static const char* names[] = {"DEBUG", "INFO", "WARNING", "ERROR", "FATAL"};
  (void)len;
  if (level < (getenv("GXREPLAY_DEBUG") ? LOG_DEBUG : LOG_WARNING)) return;
  fprintf(level >= LOG_ERROR ? stderr : stdout, "[%s: %s] %s\n", names[level], module, message);
  if (level == LOG_FATAL) {
    fflush(NULL);
    abort();
  }
}

int main(int argc, char* argv[]) {
  if (argc < 2) {
    fprintf(stderr, "usage: gxreplay <prefix> [--frame N] [--frames K]\n");
    return 1;
  }
  setvbuf(stdout, NULL, _IONBF, 0);
  setvbuf(stderr, NULL, _IONBF, 0);
  const char* prefix = argv[1];
  long only = -1, limit = -1, cut = -1;
  const char* shot = NULL;
  for (int i = 2; i + 1 < argc; i++) {
    if (!strcmp(argv[i], "--frame")) only = atol(argv[i + 1]);
    if (!strcmp(argv[i], "--frames")) limit = atol(argv[i + 1]);
    if (!strcmp(argv[i], "--cut")) cut = atol(argv[i + 1]);
    if (!strcmp(argv[i], "--shot")) shot = argv[i + 1];
  }

  long fifoSize = 0, ramSize = 0, idxSize = 0;
  unsigned char* fifo = load(prefix, ".fifo", &fifoSize);
  unsigned char* ram = load(prefix, ".ram", &ramSize);
  char* idx = (char*)load(prefix, ".idx", &idxSize);
  idx = (char*)realloc(idx, idxSize + 1);
  idx[idxSize] = 0;

  long frameNo[MAX_FRAMES], frameOff[MAX_FRAMES + 1];
  int n = 0;
  for (char* line = strtok(idx, "\n"); line && n < MAX_FRAMES; line = strtok(NULL, "\n")) {
    long a, b;
    if (sscanf(line, "frame %ld offset %ld", &a, &b) == 2) {
      frameNo[n] = a;
      frameOff[n++] = b;
    } else if (sscanf(line, "end offset %ld", &b) == 1) {
      frameOff[n] = b;
    }
  }
  printf("gxreplay: %d frames, %ld FIFO bytes, %ld RAM bytes\n", n, fifoSize, ramSize);

  const AuroraConfig config = {
      .appName = "PSO Ep3 GX replay",
      .logCallback = &log_callback,
  };
  aurora_initialize(1, argv, &config);   /* our own arguments are not Aurora's */
  printf("gxreplay: Aurora initialized\n");
  GXAuroraSetGuestMemory(ram, (u32)ramSize);

  int exiting = 0, cur = 0;
  long shown = 0;
  while (!exiting) {
    const AuroraEvent* event = aurora_update();
    while (event != NULL && event->type != AURORA_NONE) {
      if (event->type == AURORA_EXIT) exiting = 1;
      ++event;
    }
    if (exiting || !aurora_begin_frame()) continue;
    int k = cur;
    if (only >= 0) {
      for (k = 0; k < n && frameNo[k] != only; k++) {}
      if (k == n) k = 0;
    }
    long len = frameOff[k + 1] - frameOff[k];
    if (cut >= 0 && cut < len) len = cut;
    if (shot && limit > 0 && shown + 4 == limit) aurora_pso_snapshot_request(shot);   /* 3 frames left for the PNG write */
    GXAuroraWriteFifo(fifo + frameOff[k], (u32)len);
    aurora_end_frame();
    cur = (cur + 1) % n;
    if (limit > 0 && ++shown >= limit) exiting = 1;
  }
  aurora_shutdown();
  return 0;
}
