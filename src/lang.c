/* See lang.h. */
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__ANDROID__)
#include <SDL2/SDL.h>
#endif

static struct { char *en, *to; } *list;
static int n;
static char current[16] = "en";
const char *lang_current(void) { return current; }

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    size_t l = strlen(s);
    while (l && strchr(" \t\r\n", s[l - 1])) s[--l] = 0;
    return s;
}

static void add(char *s)                         /* English text => translation */
{
    char *to;
    if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;          /* the mark some editors put at the start */
    s = trim(s);
    if (*s == '#' || !(to = strstr(s, "=>"))) return;
    *to = 0;
    to = trim(to + 2); s = trim(s);
    if (!*s || !*to) return;
    if (n % 64 == 0) { void *p = realloc(list, (n + 64) * sizeof *list); if (!p) return; list = p; }
    list[n].en = strdup(s); list[n].to = strdup(to);
    if (list[n].en && list[n].to) n++;
}

const char *lang_system(void)                    /* the code of the system's language, "en" if unknown */
{
    static char sys[16];
    strcpy(sys, "en");
#ifdef _WIN32
    GetLocaleInfoA(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), LOCALE_SISO639LANGNAME, sys, sizeof sys);
#endif
    return sys;
}

void lang_load(const char *folder, const char *code)
{
    char sys[16] = "en", path[1000], line[1200];
    for (int i = 0; i < n; i++) { free(list[i].en); free(list[i].to); }
    free(list); list = NULL; n = 0;
    strcpy(current, "en");
    if (!code || !*code || !strcmp(code, "system")) {
#ifdef _WIN32
        GetLocaleInfoA(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), LOCALE_SISO639LANGNAME, sys, sizeof sys);
#elif defined(__ANDROID__)
        SDL_Locale *loc = SDL_GetPreferredLocales();
        if (loc && loc->language) snprintf(sys, sizeof sys, "%s", loc->language);
        if (loc) SDL_free(loc);
#else
        const char *e = getenv("LANG");                      /* hu_HU.UTF-8 */
        if (e && *e && strcmp(e, "C") && strcmp(e, "POSIX")) { snprintf(sys, sizeof sys, "%s", e); sys[strcspn(sys, "_.@")] = 0; }
#endif
        code = sys;
    }
    if (!strcmp(code, "en") || strlen(code) > 12 || strpbrk(code, "/\\:.")) return;
    for (int part = 0; part < 2; part++) {
        snprintf(path, sizeof path, part ? "%s/game/%s.txt" : "%s/%s.txt", folder, code);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        while (fgets(line, sizeof line, f)) add(line);
        fclose(f);
        snprintf(current, sizeof current, "%s", code);
    }
}

const char *T(const char *en)
{
    if (en) for (int i = 0; i < n; i++) if (!strcmp(list[i].en, en)) return list[i].to;
    return en;
}
