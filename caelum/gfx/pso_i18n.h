/* pso_i18n.h - language of the launcher and the in-game overlay menu (pso_gfx.dll).
 *
 * The setting is [general] language in caelum.ini (en es de fr ja; pso_lang.h detects the OS language on
 * first run). Text is translated where RmlUi shows it: translate_tree() walks a document's text nodes and maps
 * any known English text - or its translation in another language, so a switch needs no rebuild of the page -
 * to the current language (table: pso_i18n_table.inc). Code that builds pages keeps writing English. */
#pragma once
#include <string>

namespace Rml { class Element; }

namespace i18n {
extern const char* const kCodes[5];        /* "en", "es", "de", "fr", "ja" - the picker's order */
void set_language(const char* code);      /* unknown or null: English */
const char* language();
std::string tr(const std::string& english);   /* the current language's text (English when there is none) */
void translate_tree(Rml::Element* root);  /* skips elements with class "notr" (user text) */
void load_fonts(const std::string& launcher_dir);   /* a Japanese fallback face (Windows / Linux system fonts) */
}
