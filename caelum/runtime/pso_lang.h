/* pso_lang.h - the player's UI language ([general] language in caelum.ini).
 * Two-letter codes en es de fr ja (the five PAL languages). The launcher, the in-game overlay and the
 * game itself (PSO_LANGUAGE, canonical_data.c) follow it. Header-only so the exe and pso_gfx.dll share it. */
#ifndef PSO_LANG_H
#define PSO_LANG_H

#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* Returns a supported code for a locale name like "de-DE", "fr_FR.UTF-8", "ja", or NULL. */
static inline const char* pso_lang_from_locale(const char* s) {
    static const char* codes[] = {"en", "es", "de", "fr", "ja"};
    if (!s || !s[0] || !s[1]) return NULL;
    for (int i = 0; i < 5; i++)
        if ((s[0] | 32) == codes[i][0] && (s[1] | 32) == codes[i][1] &&
            (s[2] == 0 || s[2] == '-' || s[2] == '_' || s[2] == '.' || s[2] == '@')) return codes[i];
    return NULL;
}

/* The operating system's UI language, mapped to one of the five; English when it is none of them. */
static inline const char* pso_lang_detect_os(void) {
    const char* r = NULL;
#ifdef _WIN32
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_ENGLISH: r = "en"; break;
    case LANG_SPANISH: r = "es"; break;
    case LANG_GERMAN: r = "de"; break;
    case LANG_FRENCH: r = "fr"; break;
    case LANG_JAPANESE: r = "ja"; break;
    default: {
        wchar_t w[LOCALE_NAME_MAX_LENGTH];
        char a[LOCALE_NAME_MAX_LENGTH];
        if (GetUserDefaultLocaleName(w, LOCALE_NAME_MAX_LENGTH) &&
            WideCharToMultiByte(CP_UTF8, 0, w, -1, a, sizeof a, NULL, NULL)) r = pso_lang_from_locale(a);
    }
    }
#else
    const char* vars[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    for (int i = 0; i < 3 && !r; i++) {
        const char* v = getenv(vars[i]);
        if (v && v[0]) { r = pso_lang_from_locale(v); if (!r) break; }   /* first set variable wins (POSIX order) */
    }
#endif
    return r ? r : "en";
}

/* A stored setting, normalised; NULL when missing or unknown. */
static inline const char* pso_lang_normalize(const char* v) { return pso_lang_from_locale(v); }

#endif
