// Windows services of the server modpack download (mod_platform.hpp): WinHTTP and Win32 dialogs.
#include "mod_platform.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdexcept>

namespace caelum::mods::platform {
namespace {
struct Http {
  HINTERNET h=nullptr;
  explicit Http(HINTERNET handle):h(handle){if(!h)throw std::runtime_error("Could not open HTTP connection");}
  ~Http(){WinHttpCloseHandle(h);}
};
std::wstring wide(const std::string& s) {
  if(s.empty())return {};
  int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);
  if(!n)throw std::runtime_error("Invalid UTF-8 text");
  std::wstring out(n,0);MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),out.data(),n);return out;
}
std::string narrow(const std::wstring& s) {
  if(s.empty())return {};
  int n=WideCharToMultiByte(CP_UTF8,0,s.data(),static_cast<int>(s.size()),nullptr,0,nullptr,nullptr);
  std::string out(n,0);WideCharToMultiByte(CP_UTF8,0,s.data(),static_cast<int>(s.size()),out.data(),n,nullptr,nullptr);return out;
}
int box(const std::string& title,const std::string& text,UINT flags) {
  return MessageBoxW(nullptr,wide(text).c_str(),wide(title).c_str(),flags|MB_SETFOREGROUND);
}
}

void http_get(const std::string& url,std::atomic<bool>& cancel,const std::function<void(const HttpHead&)>& on_head,
              const std::function<bool(const uint8_t*,size_t)>& on_body) {
  const auto w=wide(url); URL_COMPONENTS parts{};parts.dwStructSize=sizeof(parts);parts.dwHostNameLength=parts.dwUrlPathLength=parts.dwExtraInfoLength=parts.dwUserNameLength=parts.dwPasswordLength=DWORD(-1);
  if(!WinHttpCrackUrl(w.c_str(),0,0,&parts)||parts.dwUserNameLength||parts.dwPasswordLength||(parts.nScheme!=INTERNET_SCHEME_HTTP&&parts.nScheme!=INTERNET_SCHEME_HTTPS))throw std::runtime_error("Invalid mod download URL");
  std::wstring host(parts.lpszHostName,parts.dwHostNameLength),path(parts.lpszUrlPath,parts.dwUrlPathLength);
  if(parts.dwExtraInfoLength)path.append(parts.lpszExtraInfo,parts.dwExtraInfoLength);
  Http session(WinHttpOpen(L"Caelum/1 modpacks",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0));
  WinHttpSetTimeouts(session.h,10000,10000,10000,10000);
  Http connection(WinHttpConnect(session.h,host.c_str(),parts.nPort,0));
  Http request(WinHttpOpenRequest(connection.h,L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,parts.nScheme==INTERNET_SCHEME_HTTPS?WINHTTP_FLAG_SECURE:0));
  DWORD redirect=WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;WinHttpSetOption(request.h,WINHTTP_OPTION_REDIRECT_POLICY,&redirect,sizeof(redirect));
  if(cancel)return;
  if(!WinHttpSendRequest(request.h,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)||!WinHttpReceiveResponse(request.h,nullptr))throw std::runtime_error("Mod download failed (connection or TLS error)");
  HttpHead head;
  DWORD status=0,size=sizeof(status);WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX);
  head.status=static_cast<long>(status);
  wchar_t type[256]{};size=sizeof(type)-sizeof(wchar_t);
  if(WinHttpQueryHeaders(request.h,WINHTTP_QUERY_CONTENT_TYPE,WINHTTP_HEADER_NAME_BY_INDEX,type,&size,WINHTTP_NO_HEADER_INDEX))head.content_type=narrow(type);
  std::wstring final_url(4096,L'\0');DWORD bytes=DWORD(final_url.size()*sizeof(wchar_t));
  if(WinHttpQueryOption(request.h,WINHTTP_OPTION_URL,final_url.data(),&bytes))head.final_url=narrow(final_url.c_str());
  DWORD length=0;size=sizeof(length);
  if(WinHttpQueryHeaders(request.h,WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&length,&size,WINHTTP_NO_HEADER_INDEX))head.length=length;
  on_head(head);
  uint8_t buffer[65536];DWORD count=0;
  while(!cancel) {
    if(!WinHttpReadData(request.h,buffer,sizeof(buffer),&count))throw std::runtime_error("Mod download interrupted");
    if(!count||!on_body(buffer,count))break;
  }
}
bool ask_yes_no(const std::string& title,const std::string& text){return box(title,text,MB_YESNO|MB_ICONQUESTION)==IDYES;}
bool ask_retry(const std::string& title,const std::string& text){return box(title,text,MB_RETRYCANCEL|MB_ICONERROR)==IDRETRY;}
void show_error(const std::string& title,const std::string& text){box(title,text,MB_OK|MB_ICONERROR);}
std::filesystem::path pick_zip(const std::string& title) {
  wchar_t path[32768]={}; OPENFILENAMEW ofn{}; ofn.lStructSize=sizeof(ofn);
  const auto caption=wide(title);
  ofn.lpstrFilter=L"Modpacks (*.zip)\0*.zip\0";ofn.lpstrFile=path;ofn.nMaxFile=32768;ofn.lpstrTitle=caption.c_str();
  ofn.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
  if(!GetOpenFileNameW(&ofn)){if(CommDlgExtendedError())throw std::runtime_error("Could not open the file picker.");return {};}
  return std::filesystem::path(path);
}
unsigned long process_id(){return GetCurrentProcessId();}

struct Progress::Impl { HWND win=nullptr,bar=nullptr,button=nullptr; bool cancelled=false; };
Progress::Progress(const std::string& title,const std::string& text):impl(std::make_unique<Impl>()) {
  INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_PROGRESS_CLASS};InitCommonControlsEx(&controls);
  impl->win=CreateWindowExW(WS_EX_TOPMOST|WS_EX_DLGMODALFRAME,L"STATIC",wide(title).c_str(),WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_VISIBLE,CW_USEDEFAULT,CW_USEDEFAULT,560,180,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
  if(!impl->win)throw std::runtime_error("Cannot create download progress window");
  CreateWindowW(L"STATIC",wide(text).c_str(),WS_CHILD|WS_VISIBLE,20,15,510,40,impl->win,nullptr,nullptr,nullptr);
  impl->bar=CreateWindowW(PROGRESS_CLASSW,L"",WS_CHILD|WS_VISIBLE,20,60,510,24,impl->win,nullptr,nullptr,nullptr);
  impl->button=CreateWindowW(L"BUTTON",L"Cancel",WS_CHILD|WS_VISIBLE|WS_TABSTOP,425,100,100,28,impl->win,reinterpret_cast<HMENU>(IDCANCEL),nullptr,nullptr);
  SendMessageW(impl->bar,PBM_SETRANGE32,0,1000);
}
Progress::~Progress(){if(IsWindow(impl->win))DestroyWindow(impl->win);}
bool Progress::update(unsigned permille) {
  MSG msg;
  while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
    if((msg.message==WM_COMMAND&&LOWORD(msg.wParam)==IDCANCEL)||msg.message==WM_CLOSE||msg.message==WM_QUIT||(msg.message==WM_LBUTTONUP&&msg.hwnd==impl->button))impl->cancelled=true;
    if(msg.message==WM_KEYDOWN&&msg.wParam==VK_ESCAPE)impl->cancelled=true;
    TranslateMessage(&msg);DispatchMessageW(&msg);
  }
  if(!IsWindow(impl->win))impl->cancelled=true;
  else SendMessageW(impl->bar,PBM_SETPOS,permille,0);
  MsgWaitForMultipleObjects(0,nullptr,FALSE,25,QS_ALLINPUT);
  return impl->cancelled;
}
void Progress::cancelling(){if(IsWindow(impl->win))SetWindowTextW(impl->win,L"Cancelling download...");}
} // namespace caelum::mods::platform
