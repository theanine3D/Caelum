/* Exercise the real launcher table, label, preference handler and INI codec.
 * Usage: pso_shadow_launcher_check NEW_PRIVATE_INI_PATH */
#include "../caelum/gfx/pso_launcher.cpp"
#include <cassert>

int main(int argc, char** argv) {
  if (argc != 2 || std::filesystem::exists(argv[1])) return 2;
  pso_cfg_load(argv[1]);
  build_opt_table();
  const auto it = std::find_if(g_opts.begin(), g_opts.end(), [](const OptDef& o) {
    return o.key && !std::strcmp(o.key, "video.shadow_quality");
  });
  if (it == g_opts.end() || it->tab != 0 || it->kind != OK::Cycle || it->soon ||
      it->def != 0 || it->vmin != 0 || it->vmax != 2 || it->names.size() != 3) return 3;
  if (opt_value(*it) != 0 || opt_text(*it) != "Default") return 4;
  const char* names[] = {"Default", "Medium", "High"};
  for (int q : {0, 1, 2, 0}) {
    pso_cfg_set_int(it->key, q);
    apply_option(*it);
    if (opt_text(*it) != names[q]) return 5;
    pso_cfg_save(); pso_cfg_load(argv[1]);
    if (pso_cfg_get_int(it->key, -1) != q) return 6;
  }
  pso_cfg_set_int(it->key, 3); pso_cfg_save();
  if (opt_text(*it) != "High") return 8;
  migrate_shadow_quality(); pso_cfg_load(argv[1]);
  if (pso_cfg_get_int(it->key, -1) != 2 || opt_text(*it) != "High") return 9;
  for (int q : {-1, 4, 999}) {
    pso_cfg_set_int(it->key, q); apply_option(*it);
    if (opt_text(*it) != "Default") return 7;
  }
  pso_cfg_set_int(it->key, 0); pso_cfg_save();
  std::puts("PASS: Enhance row, three labels, preference API, persistence, retired-value migration, Default and invalid-value handling.");
  return 0;
}
