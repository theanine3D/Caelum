/* pso_i18n.cpp - see pso_i18n.h. */
#include "pso_i18n.h"

#include <RmlUi/Core.h>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace i18n {
namespace {
struct Row { const char* t[5]; };   /* en es de fr ja */
const Row kRows[] = {
#include "pso_i18n_table.inc"
};
constexpr int kRowCount = static_cast<int>(sizeof kRows / sizeof kRows[0]);

int g_lang = 0;
std::unordered_map<std::string, int> g_exact;   /* text in any language -> row (English wins a clash) */
std::vector<int> g_wild;                         /* rows with a '*' */

void build() {
  if (!g_exact.empty()) return;
  for (int l = 0; l < 5; l++)
    for (int r = 0; r < kRowCount; r++) {
      if (std::strchr(kRows[r].t[0], '*')) { if (l == 0) g_wild.push_back(r); continue; }
      g_exact.emplace(kRows[r].t[l], r);
    }
}

/* text = prefix + middle + suffix of pattern p ('*' once); fills middle */
bool wild_match(const std::string& text, const char* p, std::string& middle) {
  const char* star = std::strchr(p, '*');
  const size_t pre = static_cast<size_t>(star - p), suf = std::strlen(star + 1);
  if (text.size() < pre + suf + 1 || text.compare(0, pre, p, pre) || text.compare(text.size() - suf, suf, star + 1)) return false;
  middle = text.substr(pre, text.size() - pre - suf);
  return true;
}

bool lookup(const std::string& text, std::string& out) {
  build();
  if (auto it = g_exact.find(text); it != g_exact.end()) { out = kRows[it->second].t[g_lang]; return true; }
  std::string middle;
  for (int r : g_wild)
    for (int l = 0; l < 5; l++)
      if (wild_match(text, kRows[r].t[l], middle)) {
        if (auto it = g_exact.find(middle); it != g_exact.end()) middle = kRows[it->second].t[g_lang];
        const char* p = kRows[r].t[g_lang];
        const char* star = std::strchr(p, '*');
        out.assign(p, star);
        out += middle;
        out += star + 1;
        return true;
      }
  return false;
}

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
}  // namespace

const char* const kCodes[5] = {"en", "es", "de", "fr", "ja"};

void set_language(const char* code) {
  g_lang = 0;
  for (int i = 0; code && code[0] && code[1] && i < 5; i++)
    if ((code[0] | 32) == kCodes[i][0] && (code[1] | 32) == kCodes[i][1]) g_lang = i;
}
const char* language() { return kCodes[g_lang]; }

std::string tr(const std::string& english) {
  std::string out;
  return lookup(english, out) ? out : english;
}

void translate_tree(Rml::Element* root) {
  if (!root || root->IsClassSet("notr")) return;
  if (auto* doc = root->GetOwnerDocument(); doc && doc == root)   /* Japanese wraps at any character (launcher.rcss) */
    doc->SetClass("lang-ja", g_lang == 4);
  const int n = root->GetNumChildren();
  for (int i = 0; i < n; i++) {
    Rml::Element* c = root->GetChild(i);
    if (auto* t = dynamic_cast<Rml::ElementText*>(c)) {
      const Rml::String& s = t->GetText();
      size_t a = 0, b = s.size();
      while (a < b && is_space(s[a])) a++;
      while (b > a && is_space(s[b - 1])) b--;
      if (a == b) continue;
      std::string out;
      if (lookup(s.substr(a, b - a), out)) {
        Rml::String full = s.substr(0, a) + out + s.substr(b);
        if (full != s) t->SetText(full);
      }
    } else {
      translate_tree(c);
    }
  }
}

void load_fonts(const std::string& dir) {
  /* The launcher fonts (launcher/font.ttf, Segoe UI, Arial) have no kana or kanji: one Japanese fallback face.
   * launcher/font_ja.ttf (a modder's choice) first, then the system's own. */
  static bool done = false;
  if (done) return;
  done = true;
  if (!dir.empty() && Rml::LoadFontFace(dir + "/font_ja.ttf", true)) return;
  static const char* sys[] = {
#ifdef _WIN32
      "C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/meiryo.ttc", "C:/Windows/Fonts/msgothic.ttc",
      "C:/Windows/Fonts/YuGothR.ttc",
#else
      "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
      "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/OTF/NotoSansCJK-Regular.ttc",
      "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto/NotoSansCJK-Regular.ttc",
      "/usr/share/fonts/opentype/ipafont-gothic/ipagp.ttf", "/usr/share/fonts/truetype/takao-gothic/TakaoPGothic.ttf",
      "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
#endif
  };
  for (const char* p : sys)
    if (Rml::LoadFontFace(p, true)) return;
}
}  // namespace i18n
