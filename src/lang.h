#pragma once
/* Translations: lang/<code>.txt next to the program, UTF-8, one line per text:   English text => translation
 * Lines starting with # are comments; "language => Magyar" is the name shown in the launcher. What has no line stays English.
 * Two files per language: lang/<code>.txt (the launcher) and lang/game/<code>.txt (what the game itself shows). */
void lang_load(const char *folder, const char *code);       /* code "" = the system's language (English if there is no file for it); "en" = English */
const char *T(const char *english);
const char *lang_system(void);                              /* code of the system language */
const char *lang_current(void);                             /* "en" when no file is in use */
