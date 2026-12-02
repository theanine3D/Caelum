#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void pso_snapshot_feedback_init(void);
void pso_snapshot_feedback_tick(float gain);
void pso_snapshot_feedback_shutdown(void);
const char* pso_snapshot_next_path(void);
const char* pso_snapshot_last_path(void);
unsigned long long pso_snapshot_last_revision(void);
float pso_snapshot_last_aspect(void);
int pso_snapshot_open_last(void);
int pso_snapshot_open_folder(void);
#ifdef __cplusplus
}
#endif
