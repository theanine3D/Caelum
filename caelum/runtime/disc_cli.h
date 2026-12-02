/* disc_cli.h - the disc checks the builder runs (--identify, --extract-dol), shared by the game exe and the launcher
 * exe (pso_ep3_launcher_builder_plan.md). */
#ifndef PSO_DISC_CLI_H
#define PSO_DISC_CLI_H
/* returns the exit code when argv is one of the disc commands, else -1 */
int disc_cli(int argc, char** argv);
#endif
