// builder_runner.cpp - see builder_runner.hpp. Windows: CreateProcessW suspended, assigned to a kill-on-close Job
// Object, stdout + stderr on one pipe, a reader thread splitting lines. Linux: fork + /bin/sh -c in its own process
// group (Cancel kills the group), the same pipe and reader thread.
#include "builder_runner.hpp"

#include <atomic>
#include <mutex>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace builder_runner {
namespace {
std::mutex g_mutex;
std::vector<std::string> g_lines;
std::atomic<bool> g_read_done{false};
std::thread g_reader;
HANDLE g_job = nullptr, g_process = nullptr, g_read = nullptr;

std::wstring widen(const std::string& s) {
  if (s.empty()) return std::wstring();
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
  if (!w.empty() && w.back() == L'\0') w.pop_back();
  return w;
}

void reader(HANDLE pipe) {
  std::string pending;
  char buf[4096];
  DWORD got = 0;
  while (ReadFile(pipe, buf, sizeof buf, &got, nullptr) && got) {
    pending.append(buf, got);
    size_t at;
    while ((at = pending.find('\n')) != std::string::npos) {
      std::string line = pending.substr(0, at);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      pending.erase(0, at + 1);
      std::lock_guard<std::mutex> lock(g_mutex);
      g_lines.push_back(std::move(line));
    }
  }
  if (!pending.empty()) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_lines.push_back(pending);
  }
  g_read_done = true;
}
}  // namespace

bool start(const std::string& command_utf8, const std::string& cwd_utf8, std::string& error) {
  close();
  g_read_done = false;
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof sa;
  sa.bInheritHandle = TRUE;
  HANDLE write = nullptr;
  if (!CreatePipe(&g_read, &write, &sa, 0)) { error = "cannot create a pipe"; return false; }
  SetHandleInformation(g_read, HANDLE_FLAG_INHERIT, 0);
  g_job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (g_job) SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
  STARTUPINFOW si{};
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = write;
  si.hStdError = write;
  si.hStdInput = nullptr;
  PROCESS_INFORMATION pi{};
  std::wstring cmd = widen(command_utf8), cwd = widen(cwd_utf8);
  const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                                 nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
  CloseHandle(write);
  if (!ok) {
    error = "cannot start the builder (Windows error " + std::to_string(GetLastError()) + ")";
    CloseHandle(g_read);
    g_read = nullptr;
    return false;
  }
  if (g_job) AssignProcessToJobObject(g_job, pi.hProcess);
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread);
  g_process = pi.hProcess;
  g_reader = std::thread(reader, g_read);
  return true;
}

std::vector<std::string> take_lines() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<std::string> out;
  out.swap(g_lines);
  return out;
}

bool finished(int& exit_code) {
  if (!g_process || WaitForSingleObject(g_process, 0) != WAIT_OBJECT_0 || !g_read_done) return false;
  DWORD code = 1;
  GetExitCodeProcess(g_process, &code);
  exit_code = static_cast<int>(code);
  return true;
}

void cancel() {
  if (g_job) TerminateJobObject(g_job, 1);         // the builder and everything it started
  else if (g_process) TerminateProcess(g_process, 1);
  if (g_process) WaitForSingleObject(g_process, 5000);
}

void close() {
  if (g_reader.joinable()) g_reader.join();         // ends when the pipe closes (process tree gone)
  if (g_read) { CloseHandle(g_read); g_read = nullptr; }
  if (g_process) { CloseHandle(g_process); g_process = nullptr; }
  if (g_job) { CloseHandle(g_job); g_job = nullptr; }   // kill-on-close: nothing of the tree survives
  std::lock_guard<std::mutex> lock(g_mutex);
  g_lines.clear();
}
}  // namespace builder_runner

#else
// Linux: /bin/sh -c <command> in its own process group (Cancel kills the group: Python, gcc, DolRecomp), stdout + stderr
// on one pipe, the same reader thread. PR_SET_PDEATHSIG ends the shell if the launcher dies.
#include <csignal>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace builder_runner {
namespace {
std::mutex g_mutex;
std::vector<std::string> g_lines;
std::atomic<bool> g_read_done{false};
std::thread g_reader;
pid_t g_pid = -1;
int g_read = -1, g_status = 0;
bool g_exited = false;

void reader(int fd) {
  std::string pending;
  char buf[4096];
  for (;;) {
    const ssize_t got = read(fd, buf, sizeof buf);
    if (got < 0 && errno == EINTR) continue;
    if (got <= 0) break;
    pending.append(buf, static_cast<size_t>(got));
    size_t at;
    while ((at = pending.find('\n')) != std::string::npos) {
      std::string line = pending.substr(0, at);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      pending.erase(0, at + 1);
      std::lock_guard<std::mutex> lock(g_mutex);
      g_lines.push_back(std::move(line));
    }
  }
  if (!pending.empty()) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_lines.push_back(pending);
  }
  g_read_done = true;
}
}  // namespace

bool start(const std::string& command_utf8, const std::string& cwd_utf8, std::string& error) {
  close();
  g_read_done = false;
  g_exited = false;
  int fd[2];
  if (pipe(fd) != 0) { error = "cannot create a pipe"; return false; }
  const pid_t parent = getpid();
  const pid_t pid = fork();
  if (pid < 0) {
    error = std::string("cannot start the builder: ") + std::strerror(errno);
    ::close(fd[0]);
    ::close(fd[1]);
    return false;
  }
  if (pid == 0) {
    setpgid(0, 0);
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (getppid() != parent) _exit(1);
    dup2(fd[1], 1);
    dup2(fd[1], 2);
    ::close(fd[0]);
    ::close(fd[1]);
    const int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0) dup2(devnull, 0);
    if (!cwd_utf8.empty() && chdir(cwd_utf8.c_str()) != 0) _exit(126);
    execl("/bin/sh", "sh", "-c", command_utf8.c_str(), static_cast<char*>(nullptr));
    _exit(127);
  }
  setpgid(pid, pid);
  ::close(fd[1]);
  g_pid = pid;
  g_read = fd[0];
  g_reader = std::thread(reader, g_read);
  return true;
}

std::vector<std::string> take_lines() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<std::string> out;
  out.swap(g_lines);
  return out;
}

bool finished(int& exit_code) {
  if (g_pid <= 0) return false;
  if (!g_exited) {
    int st = 0;
    if (waitpid(g_pid, &st, WNOHANG) != g_pid) return false;
    g_exited = true;
    g_status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
  }
  if (!g_read_done) return false;
  exit_code = g_status;
  return true;
}

void cancel() {
  if (g_pid > 0) {
    kill(-g_pid, SIGKILL);                         // the builder and everything it started
    if (!g_exited) {
      int st = 0;
      waitpid(g_pid, &st, 0);
      g_exited = true;
      g_status = 1;
    }
  }
}

void close() {
  if (g_pid > 0 && !g_exited) cancel();            // nothing of the tree survives
  if (g_reader.joinable()) g_reader.join();         // ends when every writer of the pipe is gone
  if (g_read >= 0) { ::close(g_read); g_read = -1; }
  g_pid = -1;
  std::lock_guard<std::mutex> lock(g_mutex);
  g_lines.clear();
}
}  // namespace builder_runner
#endif
