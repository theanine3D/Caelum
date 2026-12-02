// builder_runner.hpp - run the builder (tools/caelum_builder.py --progress) as a child process for the launcher's build
// page: its output is read line by line on a worker thread; Cancel ends the whole process tree (a Windows Job Object
// with kill-on-close, so no Python, gcc or DolRecomp process is ever left running). pso_ep3_launcher_builder_plan.md.
#pragma once
#include <string>
#include <vector>

namespace builder_runner {
// start `command_utf8` (a full command line) in `cwd_utf8`; false and `error` set when it cannot start
bool start(const std::string& command_utf8, const std::string& cwd_utf8, std::string& error);
// the lines printed since the last call (stdout and stderr together)
std::vector<std::string> take_lines();
// true once the process has exited and all of its output was read; `exit_code` then holds its exit code
bool finished(int& exit_code);
// end the process tree now (Cancel, window closed)
void cancel();
// release the handles (after finished() or cancel())
void close();
}
