#include "../caelum/gfx/mod_download.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <iterator>
#include <thread>
// pso_mod_download_check <url> <sha256>   download and verify one modpack link (live network)
// pso_mod_download_check --links <page>  offline checks: Drive link rewriting (mod_protocol.hpp) and the Drive
//                                         virus-scan form parser, <page> = a saved Drive "Virus scan warning" page
static int links(const char* page_file) {
  int failures=0;
  auto expect=[&](bool ok,const std::string& what){if(!ok){std::cerr<<"FAIL "<<what<<'\n';++failures;}};
  auto throws=[](const std::string& url){try{caelum::mods::direct_download_url(url);}catch(const std::exception&){return true;}return false;};
  const std::string direct="https://drive.usercontent.google.com/download?id=1AbC-d_9&export=download&confirm=t";
  using caelum::mods::direct_download_url;
  expect(direct_download_url("https://example.test/mod.zip")=="https://example.test/mod.zip","plain URL unchanged");
  expect(direct_download_url("https://drive.google.com.evil.test/file/d/1AbC/view")=="https://drive.google.com.evil.test/file/d/1AbC/view","look-alike host unchanged");
  for(const char* share:{"https://drive.google.com/file/d/1AbC-d_9/view?usp=sharing","https://drive.google.com/file/u/0/d/1AbC-d_9/view",
                         "https://DRIVE.google.com/open?id=1AbC-d_9","https://drive.google.com/uc?export=download&id=1AbC-d_9",
                         "https://docs.google.com/uc?id=1AbC-d_9#x","https://drive.usercontent.google.com/download?id=1AbC-d_9&export=download"})
    expect(direct_download_url(share)==direct,std::string("rewrite ")+share);
  expect(direct_download_url("https://drive.google.com/file/d/1AbC-d_9/view?resourcekey=0-Xy_z")==direct+"&resourcekey=0-Xy_z","resourcekey kept");
  // Dropbox: dl=1 replaces dl=0 / raw=1, other parameters kept.
  expect(direct_download_url("https://www.dropbox.com/scl/fi/abc123/pack.zip?rlkey=k9z&st=s1&dl=0")=="https://www.dropbox.com/scl/fi/abc123/pack.zip?rlkey=k9z&st=s1&dl=1","dropbox scl/fi");
  expect(direct_download_url("https://dropbox.com/s/abc123/My%20Pack.zip")=="https://www.dropbox.com/s/abc123/My%20Pack.zip?dl=1","dropbox s/");
  expect(direct_download_url("https://www.dropbox.com/s/abc123/pack.zip?raw=1#x")=="https://www.dropbox.com/s/abc123/pack.zip?dl=1","dropbox raw");
  expect(direct_download_url("https://dl.dropboxusercontent.com/s/abc/pack.zip")=="https://dl.dropboxusercontent.com/s/abc/pack.zip","dropbox direct unchanged");
  // OneDrive personal: Microsoft's share id (docs example) on the shares API.
  expect(direct_download_url("https://onedrive.live.com/redir?resid=1231244193912!12&authKey=1201919!12921!1")==
         "https://api.onedrive.com/v1.0/shares/u!aHR0cHM6Ly9vbmVkcml2ZS5saXZlLmNvbS9yZWRpcj9yZXNpZD0xMjMxMjQ0MTkzOTEyITEyJmF1dGhLZXk9MTIwMTkxOSExMjkyMSEx/root/content","onedrive docs example");
  expect(direct_download_url("https://1drv.ms/u/s!AbCdEf-12345?e=xyz#frag")==
         "https://api.onedrive.com/v1.0/shares/u!aHR0cHM6Ly8xZHJ2Lm1zL3UvcyFBYkNkRWYtMTIzNDU_ZT14eXo/root/content","onedrive 1drv.ms");
  expect(direct_download_url("https://1drv.ms/u/c/0123abcd/EaBcD?e=1")==
         "https://api.onedrive.com/v1.0/shares/u!aHR0cHM6Ly8xZHJ2Lm1zL3UvYy8wMTIzYWJjZC9FYUJjRD9lPTE/root/content","onedrive new-style 1drv.ms");
  // SharePoint / OneDrive for Business.
  expect(direct_download_url("https://contoso-my.sharepoint.com/:u:/g/personal/a_contoso_com/EaBc?e=Xy1")==
         "https://contoso-my.sharepoint.com/:u:/g/personal/a_contoso_com/EaBc?download=1","sharepoint");
  expect(direct_download_url("https://sharepoint.com/x")=="https://sharepoint.com/x","bare sharepoint.com unchanged");
  for(const char* bad:{"https://drive.google.com/drive/folders/1AbC","https://docs.google.com/document/d/1AbC/edit",
                       "https://drive.google.com/open?id=a%2Fb","https://drive.google.com/",
                       "https://www.dropbox.com/scl/fo/abc/xyz?rlkey=1","https://www.dropbox.com/sh/abc/xyz",
                       "https://www.dropbox.com/scl/fi/a\"b/p.zip","https://1drv.ms/f/s!AbC",
                       "https://contoso.sharepoint.com/:f:/s/site/EaBc"})
    expect(throws(bad),std::string("rejected ")+bad);
  std::ifstream in(page_file,std::ios::binary);std::stringstream page;page<<in.rdbuf();
  const auto next=caelum::mods::drive_confirm_url(page.str());
  expect(next.starts_with("https://drive.usercontent.google.com/download?id=")&&next.find("&confirm=t")!=std::string::npos&&next.find("&uuid=")!=std::string::npos,"virus-scan form -> "+next);
  expect(caelum::mods::drive_confirm_url("<html><title>Sign in</title></html>").empty(),"other page has no form");
  expect(caelum::mods::drive_confirm_url("<form id=\"download-form\" action=\"https://evil.test/download\"><input type=\"hidden\" name=\"id\" value=\"x\"></form>").empty(),"foreign form action refused");
  std::cout<<(failures?"FAILED ":"OK ")<<failures<<" failures\n";return failures?1:0;
}
// --probe <url>: live, cheap: start the download, stop once ZIP bytes with a known length arrive (progress > 0), so
// large Drive files are checked without downloading them. Prints the error for links that fail (sign-in, 404, page).
static int probe(const char* url) {
  std::atomic<unsigned> progress{0};std::atomic<bool> cancel{false},done{false};std::string error;
  std::thread worker([&]{try{caelum::mods::download(url,progress,cancel);}catch(const std::exception& e){error=e.what();}done=true;});
  for(int i=0;i<600&&!done&&!progress;++i)std::this_thread::sleep_for(std::chrono::milliseconds(50));
  const bool flowing=progress>0;cancel=true;worker.join();
  if(flowing){std::cout<<"OK file bytes arriving, progress "<<progress<<"/1000\n";return 0;}
  std::cout<<"ERROR "<<(error.empty()?"no data within 30 s":error)<<'\n';return 1;
}
int main(int argc,char** argv) {
  if(argc==3&&std::string(argv[1])=="--links")return links(argv[2]);
  if(argc==3&&std::string(argv[1])=="--probe")return probe(argv[2]);
  if(argc==3&&std::string(argv[1])=="--sha") { // digest() of a file, to compare with sha256sum
    std::ifstream in(argv[2],std::ios::binary);std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),{});
    std::cout<<caelum::mods::digest(bytes)<<'\n';return 0;
  }
#ifndef _WIN32
  // --prompt <url> <sha256>: the whole server prompt (download_prompt) into $PSO_MODS with the platform dialogs
  // (tests point PATH at a scripted zenity). Linux test build only: on Windows it opens real message boxes.
  if(argc==4&&std::string(argv[1])=="--prompt") {
    std::vector<std::shared_ptr<caelum::mods::Pack>> packs;std::string error;
    const bool ok=caelum::mods::download_prompt({{argv[3],"Prompt test pack",argv[2]}},packs,error);
    if(!ok||packs.size()!=1){std::cout<<"DECLINED "<<error<<'\n';return 1;}
    std::cout<<"INSTALLED "<<packs[0]->file.string()<<(packs[0]->session?" session":"")<<(packs[0]->enabled?" enabled":" disabled")<<'\n';
    return caelum::mods::digest(packs[0]->bytes)==argv[3]?0:1;
  }
#endif
  if(argc!=3)return 2;
  std::atomic<unsigned> progress{0};std::atomic<bool> cancel{false};
  try {
    auto bytes=caelum::mods::download(argv[1],progress,cancel);
    if(caelum::mods::digest(bytes)!=argv[2] || progress!=1000)return 1;
    std::cout<<"Downloaded and verified "<<bytes.size()<<" bytes\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 3;}
}
