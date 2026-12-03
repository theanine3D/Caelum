/* launcher_main.c - main() of the player launcher exe (Caelum.exe in a release; the build target caelum_launcher).
 * No game code: the RmlUi launcher (pso_gfx.dll), the disc checks, and Play starting the game exe the builder made
 * (CaelumGame.exe next to it) - pso_ep3_launcher_builder_plan.md.
 *
 * Options (all optional; without them Caelum behaves as it always has):
 *   --card-dir <folder>   the memory card folder (handed to the game through PSO_CARD_DIR)
 *   --data <folder>       one folder for everything Caelum writes: settings, saves, logs, caches, mods, the builder's
 *                         work (CAELUM_DATA_DIR; RECOMPLAUNCHER_DATA does the same when this is not given)
 *   --game=<disc image>   play this disc image for this run, without the disc dialog (CAELUM_DISC; not saved)
 *   --launcher            show the Caelum launcher window under RecompLauncher (it is skipped there otherwise)
 *   --prepare             no window: build the game from the disc of --game and exit (RecompLauncher's setup step;
 *                         prints "progress <0..1> <text>" lines) - pso_ep3_recomplauncher_plan.md */
#include "launcher_boot.h"
#include "launcher_os.h"
#include "disc_cli.h"
#include <stdlib.h>
#include <string.h>

/* "--name=value" or "--name value"; returns the value (and advances *i past a separate value) or NULL */
static const char* option_value(int argc, char** argv, int* i, const char* name) {
    const size_t n = strlen(name);
    if (strncmp(argv[*i], name, n) != 0) return NULL;
    if (argv[*i][n] == '=') return argv[*i] + n + 1;
    if (argv[*i][n] == 0 && *i + 1 < argc) return argv[++*i];
    return NULL;
}

int main(int argc, char** argv) {
    const int r = disc_cli(argc, argv);
    int prepare = 0;
    if (r >= 0) return r;
    for (int i = 1; i < argc; i++) {
        const char* v;
        if ((v = option_value(argc, argv, &i, "--card-dir"))) los_setenv("PSO_CARD_DIR", v);
        else if ((v = option_value(argc, argv, &i, "--data"))) los_setenv("CAELUM_DATA_DIR", v);
        else if ((v = option_value(argc, argv, &i, "--game"))) los_setenv("CAELUM_DISC", v);
        else if (strcmp(argv[i], "--launcher") == 0) los_setenv("CAELUM_SHOW_LAUNCHER", "1");
        else if (strcmp(argv[i], "--prepare") == 0) prepare = 1;
    }
    if (prepare) return launcher_prepare();
    launcher_boot();
    return launcher_exit_code();
}
