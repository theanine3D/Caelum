/* launcher_main.c - main() of the player launcher exe (Caelum.exe in a release; the build target caelum_launcher).
 * No game code: the RmlUi launcher (pso_gfx.dll), the disc checks, and Play starting the game exe the builder made
 * (CaelumGame.exe next to it) - pso_ep3_launcher_builder_plan.md. */
#include "launcher_boot.h"
#include "disc_cli.h"
#include <stdlib.h>
#include <string.h>

int main(int argc, char** argv) {
    const int r = disc_cli(argc, argv);
    if (r >= 0) return r;
    for (int i = 1; i + 1 < argc; i++)      /* --card-dir <folder>: handed to the game through the environment */
        if (strcmp(argv[i], "--card-dir") == 0) _putenv_s("PSO_CARD_DIR", argv[i + 1]);
    return launcher_boot() ? 0 : 0;
}
