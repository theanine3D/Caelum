#pragma once
// Platform services of the server modpack download (mod_download.cpp): HTTP and the few dialogs it shows.
// Windows: mod_platform_win.cpp (WinHTTP, Win32 dialogs). Linux and other POSIX systems: mod_platform_posix.cpp
// (libcurl loaded at run time, zenity or kdialog dialogs).
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace caelum::mods::platform {
struct HttpHead {
  long status = 0;
  std::string content_type, final_url; // final_url: after redirects
  uint64_t length = 0;                  // Content-Length, 0 when unknown
};
// GET url, following redirects (never from HTTPS down to HTTP; no user name or password in the URL). on_head is called
// once with the final response before its body; on_body for each chunk, returning false stops the transfer. Throws on
// connection/TLS errors and rethrows what the callbacks throw. Returns early, without error, when cancel is set.
void http_get(const std::string& url, std::atomic<bool>& cancel, const std::function<void(const HttpHead&)>& on_head,
              const std::function<bool(const uint8_t*, size_t)>& on_body);
bool ask_yes_no(const std::string& title, const std::string& text);
bool ask_retry(const std::string& title, const std::string& text); // Retry / Cancel
void show_error(const std::string& title, const std::string& text);
// A ZIP chosen by the player; empty when cancelled. Throws when no file picker can be shown.
std::filesystem::path pick_zip(const std::string& title);
unsigned long process_id();
// Download progress window with a Cancel button.
class Progress {
public:
  Progress(const std::string& title, const std::string& text); // throws when the window cannot be shown
  ~Progress();
  // Shows permille (0..1000), keeps the window responsive for about 25 ms; true once the player cancelled.
  bool update(unsigned permille);
  void cancelling(); // the download is being stopped
  struct Impl;
private:
  std::unique_ptr<Impl> impl;
};
} // namespace caelum::mods::platform
