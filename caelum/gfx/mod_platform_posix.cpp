// Linux / POSIX services of the server modpack download (mod_platform.hpp).
// HTTP: libcurl, loaded at run time (libcurl.so.4, present on desktop Linux and SteamOS), so building needs no curl
// headers and a system without it only loses server downloads. Option and info numbers are libcurl's stable ABI values
// (curl.h: CURLOPTTYPE_LONG 0, OBJECTPOINT 10000, FUNCTIONPOINT 20000; CURLINFO_STRING 0x100000, LONG 0x200000,
// OFF_T 0x600000).
// Dialogs: zenity (GNOME, SteamOS, most desktops), else kdialog (KDE); CAELUM_DIALOG=zenity|kdialog|none picks one.
// Without either, questions are declined and messages go to stderr. Tools run as child processes (posix_spawnp), so
// the calling thread needs no GUI toolkit of its own.
#include "mod_platform.hpp"
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <vector>

extern char** environ;

namespace caelum::mods::platform {
namespace {
// ---- libcurl -------------------------------------------------------------------------------------------------------
using CURL = void;
using curl_off_t = long long;
enum : int {
  OPT_WRITEDATA = 10001, OPT_URL = 10002, OPT_WRITEFUNCTION = 20011, OPT_USERAGENT = 10018,
  OPT_LOW_SPEED_LIMIT = 19, OPT_LOW_SPEED_TIME = 20, OPT_NOPROGRESS = 43, OPT_FOLLOWLOCATION = 52,
  OPT_XFERINFODATA = 10057, OPT_MAXREDIRS = 68, OPT_CONNECTTIMEOUT = 78, OPT_NOSIGNAL = 99,
  OPT_PROTOCOLS = 181, OPT_REDIR_PROTOCOLS = 182, OPT_XFERINFOFUNCTION = 20219,
};
enum : int { INFO_EFFECTIVE_URL = 0x100001, INFO_RESPONSE_CODE = 0x200002, INFO_CONTENT_TYPE = 0x100012,
             INFO_CONTENT_LENGTH_DOWNLOAD_T = 0x60000F };
constexpr long PROTO_HTTP = 1, PROTO_HTTPS = 2, GLOBAL_DEFAULT = 3;
constexpr int E_OK = 0, E_WRITE_ERROR = 23, E_ABORTED_BY_CALLBACK = 42;
struct Curl {
  void* lib = nullptr;
  int (*global_init)(long) = nullptr;
  CURL* (*easy_init)() = nullptr;
  int (*easy_setopt)(CURL*, int, ...) = nullptr;
  int (*easy_perform)(CURL*) = nullptr;
  int (*easy_getinfo)(CURL*, int, ...) = nullptr;
  void (*easy_cleanup)(CURL*) = nullptr;
  const char* (*easy_strerror)(int) = nullptr;
};
const Curl& curl() {
  static Curl c;static std::once_flag once;
  std::call_once(once,[]{
    for(const char* name:{"libcurl.so.4","libcurl-gnutls.so.4","libcurl.so","libcurl.4.dylib","libcurl.dylib"})
      if((c.lib=dlopen(name,RTLD_NOW|RTLD_LOCAL)))break;
    if(!c.lib)return;
    auto sym=[&](auto& f,const char* n){f=reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(c.lib,n));return f!=nullptr;};
    if(!(sym(c.global_init,"curl_global_init")&&sym(c.easy_init,"curl_easy_init")&&sym(c.easy_setopt,"curl_easy_setopt")&&
         sym(c.easy_perform,"curl_easy_perform")&&sym(c.easy_getinfo,"curl_easy_getinfo")&&sym(c.easy_cleanup,"curl_easy_cleanup")&&
         sym(c.easy_strerror,"curl_easy_strerror"))||c.global_init(GLOBAL_DEFAULT)!=E_OK){c.easy_init=nullptr;}
  });
  if(!c.easy_init)throw std::runtime_error("Server modpack downloads need libcurl (libcurl.so.4); install your system's libcurl package");
  return c;
}
struct Transfer {
  const Curl* c; CURL* h;
  std::atomic<bool>* cancel;
  const std::function<void(const HttpHead&)>* on_head;
  const std::function<bool(const uint8_t*,size_t)>* on_body;
  bool head_sent=false, stopped=false; std::exception_ptr error;
  void send_head() {
    if(head_sent)return;
    head_sent=true;
    HttpHead head; long status=0; char* text=nullptr; curl_off_t length=-1;
    c->easy_getinfo(h,INFO_RESPONSE_CODE,&status);head.status=status;
    if(c->easy_getinfo(h,INFO_CONTENT_TYPE,&text)==E_OK&&text)head.content_type=text;
    text=nullptr;if(c->easy_getinfo(h,INFO_EFFECTIVE_URL,&text)==E_OK&&text)head.final_url=text;
    if(c->easy_getinfo(h,INFO_CONTENT_LENGTH_DOWNLOAD_T,&length)==E_OK&&length>0)head.length=static_cast<uint64_t>(length);
    (*on_head)(head);
  }
};
size_t write_cb(char* data,size_t size,size_t count,void* user) {
  auto& t=*static_cast<Transfer*>(user);const size_t n=size*count;
  try {
    long status=0;t.c->easy_getinfo(t.h,INFO_RESPONSE_CODE,&status);
    if(status>=300&&status<400)return n; // body of a redirect being followed
    t.send_head();
    if(*t.cancel||!(*t.on_body)(reinterpret_cast<const uint8_t*>(data),n)){t.stopped=true;return 0;}
    return n;
  }catch(...){t.error=std::current_exception();return 0;}
}
int progress_cb(void* user,curl_off_t,curl_off_t,curl_off_t,curl_off_t){return *static_cast<Transfer*>(user)->cancel?1:0;}

// ---- dialogs -------------------------------------------------------------------------------------------------------
enum class Tool { none, zenity, kdialog };
bool on_path(const char* name) {
  const char* path=std::getenv("PATH");if(!path)return false;
  std::string dirs=path;size_t start=0;
  while(start<=dirs.size()) {
    const auto end=std::min(dirs.find(':',start),dirs.size());
    const std::string file=(end>start?dirs.substr(start,end-start):std::string("."))+"/"+name;
    if(access(file.c_str(),X_OK)==0)return true;
    start=end+1;
  }
  return false;
}
Tool tool() {
  const char* forced=std::getenv("CAELUM_DIALOG");
  if(forced&&*forced) {
    if(!std::strcmp(forced,"zenity"))return Tool::zenity;
    if(!std::strcmp(forced,"kdialog"))return Tool::kdialog;
    return Tool::none;
  }
  if(on_path("zenity"))return Tool::zenity;
  if(on_path("kdialog"))return Tool::kdialog;
  return Tool::none;
}
// zenity reads Pango markup in --text.
std::string markup(const std::string& s) {
  std::string out;
  for(char c:s){if(c=='&')out+="&amp;";else if(c=='<')out+="&lt;";else if(c=='>')out+="&gt;";else out+=c;}
  return out;
}
struct Child { pid_t pid=-1; int out=-1; };
// Starts argv; stdin_fd/stdout_fd (or -1) become the child's stdin/stdout. Throws when it cannot start.
Child spawn(const std::vector<std::string>& args,int stdin_fd,int stdout_fd) {
  std::vector<char*> argv;for(auto& a:args)argv.push_back(const_cast<char*>(a.c_str()));argv.push_back(nullptr);
  posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
  if(stdin_fd>=0)posix_spawn_file_actions_adddup2(&actions,stdin_fd,0);
  if(stdout_fd>=0)posix_spawn_file_actions_adddup2(&actions,stdout_fd,1);
  Child child;const int rc=posix_spawnp(&child.pid,argv[0],&actions,nullptr,argv.data(),environ);
  posix_spawn_file_actions_destroy(&actions);
  if(rc!=0)throw std::runtime_error("Cannot start "+args[0]);
  return child;
}
int wait_exit(pid_t pid) {
  int status=0;while(waitpid(pid,&status,0)<0&&errno==EINTR){}
  return WIFEXITED(status)?WEXITSTATUS(status):-1;
}
// Runs a dialog to completion: exit code, and its stdout in *out when given.
int run(const std::vector<std::string>& args,std::string* out=nullptr) {
  int pipe_fd[2]={-1,-1};
  if(out&&pipe2(pipe_fd,O_CLOEXEC)!=0)throw std::runtime_error("Cannot start "+args[0]);
  Child child;
  try{child=spawn(args,-1,out?pipe_fd[1]:-1);}catch(...){if(out){close(pipe_fd[0]);close(pipe_fd[1]);}throw;}
  if(out) {
    close(pipe_fd[1]);char buffer[4096];ssize_t n;
    while((n=read(pipe_fd[0],buffer,sizeof(buffer)))>0||(n<0&&errno==EINTR))if(n>0)out->append(buffer,size_t(n));
    close(pipe_fd[0]);
  }
  return wait_exit(child.pid);
}
std::mutex dialog_mutex; // one dialog at a time, as a modal message box would be
}

void http_get(const std::string& url,std::atomic<bool>& cancel,const std::function<void(const HttpHead&)>& on_head,
              const std::function<bool(const uint8_t*,size_t)>& on_body) {
  const bool https=url.starts_with("https://");
  if(!https&&!url.starts_with("http://"))throw std::runtime_error("Invalid mod download URL");
  const auto start=url.find("://")+3,end=std::min(url.find_first_of("/?#",start),url.size());
  if(url.substr(start,end-start).find('@')!=std::string::npos||end==start)throw std::runtime_error("Invalid mod download URL");
  const Curl& c=curl();
  CURL* h=c.easy_init();if(!h)throw std::runtime_error("Could not open HTTP connection");
  struct Cleanup{const Curl& c;CURL* h;~Cleanup(){c.easy_cleanup(h);}} cleanup{c,h};
  Transfer t{&c,h,&cancel,&on_head,&on_body,false,false,nullptr};
  c.easy_setopt(h,OPT_URL,url.c_str());
  c.easy_setopt(h,OPT_USERAGENT,"Caelum/1 modpacks");
  c.easy_setopt(h,OPT_PROTOCOLS,PROTO_HTTP|PROTO_HTTPS);
  c.easy_setopt(h,OPT_REDIR_PROTOCOLS,https?PROTO_HTTPS:PROTO_HTTP|PROTO_HTTPS); // never HTTPS down to HTTP
  c.easy_setopt(h,OPT_FOLLOWLOCATION,1L);c.easy_setopt(h,OPT_MAXREDIRS,10L);
  c.easy_setopt(h,OPT_CONNECTTIMEOUT,10L);c.easy_setopt(h,OPT_LOW_SPEED_LIMIT,1L);c.easy_setopt(h,OPT_LOW_SPEED_TIME,10L);
  c.easy_setopt(h,OPT_NOSIGNAL,1L);
  c.easy_setopt(h,OPT_WRITEFUNCTION,&write_cb);c.easy_setopt(h,OPT_WRITEDATA,&t);
  c.easy_setopt(h,OPT_NOPROGRESS,0L);c.easy_setopt(h,OPT_XFERINFOFUNCTION,&progress_cb);c.easy_setopt(h,OPT_XFERINFODATA,&t);
  if(cancel)return;
  const int rc=c.easy_perform(h);
  if(t.error)std::rethrow_exception(t.error);
  if(cancel||t.stopped)return;
  if(rc!=E_OK) {
    if(rc==E_ABORTED_BY_CALLBACK||rc==E_WRITE_ERROR)return;
    throw std::runtime_error(std::string("Mod download failed (")+c.easy_strerror(rc)+")");
  }
  t.send_head(); // a response without a body
}

bool ask_yes_no(const std::string& title,const std::string& text) {
  std::lock_guard lock(dialog_mutex);
  switch(tool()) {
  case Tool::zenity: return run({"zenity","--question","--title="+title,"--text="+markup(text),"--ok-label=Yes","--cancel-label=No","--width=480"})==0;
  case Tool::kdialog: return run({"kdialog","--title",title,"--yesno",text})==0;
  default: std::fprintf(stderr,"%s\n%s\n(declined: install zenity or kdialog to answer)\n",title.c_str(),text.c_str());return false;
  }
}
bool ask_retry(const std::string& title,const std::string& text) {
  std::lock_guard lock(dialog_mutex);
  switch(tool()) {
  case Tool::zenity: return run({"zenity","--question","--icon-name=dialog-error","--title="+title,"--text="+markup(text),"--ok-label=Retry","--cancel-label=Cancel","--width=480"})==0;
  case Tool::kdialog: return run({"kdialog","--title",title,"--warningcontinuecancel",text,"--continue-label","Retry"})==0;
  default: std::fprintf(stderr,"%s\n%s\n",title.c_str(),text.c_str());return false;
  }
}
void show_error(const std::string& title,const std::string& text) {
  std::lock_guard lock(dialog_mutex);
  try {
    switch(tool()) {
    case Tool::zenity: run({"zenity","--error","--title="+title,"--text="+markup(text),"--width=480"});return;
    case Tool::kdialog: run({"kdialog","--title",title,"--error",text});return;
    default: break;
    }
  }catch(const std::exception&){}
  std::fprintf(stderr,"%s\n%s\n",title.c_str(),text.c_str());
}
std::filesystem::path pick_zip(const std::string& title) {
  std::lock_guard lock(dialog_mutex);
  std::string out;int rc;
  switch(tool()) {
  case Tool::zenity: rc=run({"zenity","--file-selection","--title="+title,"--file-filter=Modpacks (*.zip) | *.zip *.ZIP"},&out);break;
  case Tool::kdialog: rc=run({"kdialog","--title",title,"--getopenfilename",".","*.zip *.ZIP|Modpacks (*.zip)"},&out);break;
  default: throw std::runtime_error("Choosing a file needs zenity or kdialog.");
  }
  while(!out.empty()&&(out.back()=='\n'||out.back()=='\r'))out.pop_back();
  if(rc!=0||out.empty())return {};
  return std::filesystem::u8path(out);
}
unsigned long process_id(){return static_cast<unsigned long>(getpid());}

// zenity --progress reads "<percent>" and "# <text>" lines from stdin and exits when the player cancels. Its stdin is a
// socket (not a pipe) so that writing after it exited fails with EPIPE instead of raising SIGPIPE in the game.
struct Progress::Impl { pid_t pid=-1; int fd=-1; int last=-1; bool cancelled=false; };
Progress::Progress(const std::string& title,const std::string& text):impl(std::make_unique<Impl>()) {
  if(tool()!=Tool::zenity){std::fprintf(stderr,"%s: %s\n",title.c_str(),text.c_str());return;} // no progress window
  int fds[2];
  if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,fds)!=0)throw std::runtime_error("Cannot create download progress window");
  try {
    impl->pid=spawn({"zenity","--progress","--title="+title,"--text="+markup(text),"--percentage=0","--auto-close","--width=480"},fds[1],-1).pid;
  }catch(...){close(fds[0]);close(fds[1]);throw;}
  close(fds[1]);impl->fd=fds[0];shutdown(impl->fd,SHUT_RD);
}
Progress::~Progress() {
  if(impl->pid>0){if(!impl->cancelled)kill(impl->pid,SIGTERM);wait_exit(impl->pid);}
  if(impl->fd>=0)close(impl->fd);
}
bool Progress::update(unsigned permille) {
  if(impl->pid>0&&!impl->cancelled) {
    int status=0;
    if(waitpid(impl->pid,&status,WNOHANG)==impl->pid){impl->pid=-1;impl->cancelled=true;} // closed or Cancel
    else if(const int percent=static_cast<int>(std::min(permille,999u)/10);percent!=impl->last) {
      impl->last=percent;const std::string line=std::to_string(percent)+"\n";
      if(send(impl->fd,line.data(),line.size(),MSG_NOSIGNAL)<0&&errno==EPIPE)impl->cancelled=true;
    }
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  return impl->cancelled;
}
void Progress::cancelling() {
  static const char line[]="# Cancelling download...\n";
  if(impl->pid>0)send(impl->fd,line,sizeof(line)-1,MSG_NOSIGNAL);
}
} // namespace caelum::mods::platform
