/* Az Open Fighter launchere, a fxfighter.exe része: a beállítások (a játékkal közös options.cfg, [fxfighter] szakasz), a játékfájlok
 * importja a felhasználó saját példányából, a textúrák kimentése, a benchmark, és a Play. Maga az ablak a lui.c, közös minden porttal.
 * Minden szöveg angol, rajzoláskor a lang/<kód>.txt fordítja (lang.c). Magában indítva a fxfighter.exe ezt mutatja; a Play
 * --play-jel indítja újra a programot. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lui.h"
#include "lang.h"

#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))
#define VERSION "0.6.0"                                  /* ugyanaz, mint a VER az android/build.py-ban */

static char dir[MAX_PATH], self[MAX_PATH], ini[MAX_PATH], pref[MAX_PATH], scene[MAX_PATH], langs[MAX_PATH], gamedir[MAX_PATH];
static HANDLE bench_proc;
static int game_ok, music_n, tex_n;
static char status_text[600];

static int exists(const char *f) { return GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES; }
static int is_dir(const char *f) { DWORD a = GetFileAttributesA(f); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static void join(char *out, const char *a, const char *b) { snprintf(out, MAX_PATH, "%.*s%s", (int)(MAX_PATH - 1 - strlen(b)), a, b); }

/* ------------------------------------------------------------------ a játék fájljai: FIGHT.EXE és a FIGHT mappa (a program mappájában,
 * eggyel feljebb vagy a game\ almappában, ahogy a játék is keresi) */
static int has_game(const char *d)
{
    char f[MAX_PATH], g[MAX_PATH];
    join(f, d, "FIGHT.EXE"); join(g, d, "FIGHT\\FIGHTERS");
    return exists(f) && is_dir(g);
}
static int count_files(const char *pattern)
{
    WIN32_FIND_DATAA fd;
    int n = 0;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) n++; while (FindNextFileA(h, &fd));
    FindClose(h);
    return n;
}
static void find_game(void)
{
    static const char *const sub[] = { "", "..\\", "..\\..\\", "game\\", "..\\game\\" };
    char d[MAX_PATH], f[MAX_PATH];
    game_ok = 0;
    snprintf(gamedir, sizeof gamedir, "%s", dir);
    for (int i = 0; i < COUNT(sub); i++) {
        join(d, dir, sub[i]);
        if (has_game(d)) { snprintf(gamedir, sizeof gamedir, "%s", d); game_ok = 1; break; }
    }
    join(f, dir, "music\\track*.ogg"); music_n = count_files(f);
    if (!music_n) { join(f, gamedir, "music\\track*.ogg"); music_n = count_files(f); }
    join(f, gamedir, "textures\\*.png"); tex_n = count_files(f);
    join(f, gamedir, "textures\\*.tga"); tex_n += count_files(f);
}

static int ready(void) { return game_ok && !bench_proc; }
static int idle(void) { return !bench_proc; }
static const char *status(void)
{
    if (status_text[0]) return status_text;
    return game_ok ? "Ready to play" : "The game's files are missing: import them on the Game files page";
}
static const char *files_note(void)
{
    static char t[400];
    if (!game_ok) return "The game's files are not here yet. Choose your own FX Fighter CD image (.iso), a .zip, or FIGHT.EXE in the game's folder.";
    snprintf(t, sizeof t, "%s %s", T("The game's files are here, it can be played."),
             T(music_n ? "Music: found." : "Music: none (music\\trackNN.ogg from the CD's audio tracks)."));
    return t;
}
static const char *tex_note(void)
{
    static char t[200];
    if (!tex_n) return "No HD textures yet (textures folder)";
    snprintf(t, sizeof t, "%s: %d", T("HD textures in the textures folder"), tex_n);
    return t;
}

/* ------------------------------------------------------------------ a fxfighter.exe újraindítása */
static HANDLE launch(const char *options, int hidden)
{
    char cmd[2 * MAX_PATH + 64];
    snprintf(cmd, sizeof cmd, "\"%s\" %s", self, options);
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(self, cmd, NULL, NULL, FALSE, hidden ? CREATE_NO_WINDOW : 0, NULL, dir, &si, &pi)) {
        lui_ask("The game could not be started.", MB_ICONERROR);
        return NULL;
    }
    CloseHandle(pi.hThread);
    AllowSetForegroundWindow(pi.dwProcessId);
    return pi.hProcess;
}
static void play(void)
{
    char o[MAX_PATH + 16];
    snprintf(o, sizeof o, "\"%.*s\" --play", (int)strlen(gamedir) - 1, gamedir);   /* a záró \ nélkül (különben a " elé kerülne) */
    HANDLE p = launch(o, 0);
    if (!p) return;
    CloseHandle(p);
    lui_close();
}

/* ------------------------------------------------------------------ import: a felhasználó saját példányából (.iso, .zip, vagy a FIGHT.EXE
 * a játék mappájában). Az .iso-t és a .zip-et a Windows saját tar.exe-je bontja ki egy ideiglenes mappába, külön program nélkül. */
static int copy_tree(const char *from, const char *to)          /* mappa másolása, 0 = hiba */
{
    char p[MAX_PATH], q[MAX_PATH];
    WIN32_FIND_DATAA fd;
    int ok = 1;
    CreateDirectoryA(to, NULL);
    snprintf(p, sizeof p, "%.250s\\*", from);
    HANDLE h = FindFirstFileA(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
        snprintf(p, sizeof p, "%.200s\\%.50s", from, fd.cFileName);
        snprintf(q, sizeof q, "%.200s\\%.50s", to, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ok &= copy_tree(p, q);
        else { ok &= CopyFileA(p, q, FALSE) != 0; SetFileAttributesA(q, FILE_ATTRIBUTE_NORMAL); }   /* a CD-ről jövő fájl csak olvasható */
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return ok;
}
static void delete_tree(const char *d)
{
    char p[MAX_PATH];
    WIN32_FIND_DATAA fd;
    snprintf(p, sizeof p, "%.250s\\*", d);
    HANDLE h = FindFirstFileA(p, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..") || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            snprintf(p, sizeof p, "%.200s\\%.50s", d, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) delete_tree(p);
            else { SetFileAttributesA(p, FILE_ATTRIBUTE_NORMAL); DeleteFileA(p); }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(d);
}
static int find_root(const char *d, char *out, int depth)      /* a mappa, amiben a FIGHT.EXE és a FIGHT van */
{
    char p[MAX_PATH], s[MAX_PATH];
    WIN32_FIND_DATAA fd;
    snprintf(s, sizeof s, "%.250s\\", d);
    if (has_game(s)) { snprintf(out, MAX_PATH, "%s", d); return 1; }
    if (depth > 3) return 0;
    snprintf(p, sizeof p, "%.250s\\*", d);
    HANDLE h = FindFirstFileA(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int found = 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        snprintf(p, sizeof p, "%.200s\\%.50s", d, fd.cFileName);
        found = find_root(p, out, depth + 1);
    } while (!found && FindNextFileA(h, &fd));
    FindClose(h);
    return found;
}
/* a CD zenéje: a lemezkép mellett a rip sávjai ("04 Fx Fighter.ogg") -> music\\trackNN.ogg (újrakódolás nélkül) */
static void copy_rip_music(const char *path)
{
    char d[MAX_PATH], pat[MAX_PATH], src[MAX_PATH], dst[MAX_PATH];
    WIN32_FIND_DATAA fd;
    snprintf(d, sizeof d, "%s", path);
    char *sl = strrchr(d, '\\');
    if (!sl) return;
    sl[1] = 0;
    join(pat, d, "*.ogg");
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    join(dst, dir, "music");
    CreateDirectoryA(dst, NULL);
    do {
        int n = atoi(fd.cFileName);
        if (fd.cFileName[0] < '0' || fd.cFileName[0] > '9' || n < 2 || n > 99) continue;
        join(src, d, fd.cFileName);
        snprintf(dst, sizeof dst, "%.250smusic\\track%02d.ogg", dir, n);
        CopyFileA(src, dst, FALSE);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}
static const char *import_from(const char *path)                /* "" = rendben, különben a hiba szövege */
{
    char tmp[MAX_PATH] = "", root[MAX_PATH], src[MAX_PATH], dst[MAX_PATH];
    const char *dot = strrchr(path, '.'), *why = "";
    if (dot && (!_stricmp(dot, ".iso") || !_stricmp(dot, ".zip"))) {
        char sys[MAX_PATH], cmd[4 * MAX_PATH];
        GetTempPathA(sizeof sys, sys);
        snprintf(tmp, sizeof tmp, "%.200sfxfighter_import_%lu", sys, GetCurrentProcessId());
        delete_tree(tmp);
        if (!CreateDirectoryA(tmp, NULL)) return "The files could not be written.";
        GetSystemDirectoryA(sys, sizeof sys);
        snprintf(cmd, sizeof cmd, "\"%s\\tar.exe\" -xf \"%s\" -C \"%s\"", sys, path, tmp);
        STARTUPINFOA si = { sizeof si };
        PROCESS_INFORMATION pi;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, tmp, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 300000);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
        if (!find_root(tmp, root, 0)) why = "No FX Fighter files were found in what you chose (FIGHT.EXE and the FIGHT folder are needed).";
    } else {
        snprintf(root, sizeof root, "%s", path);
        char *sl = strrchr(root, '\\');
        if (sl) *sl = 0;                                     /* a kiválasztott FIGHT.EXE mappája */
        if (!find_root(root, root, 2)) why = "FIGHT.EXE and the FIGHT folder have to be in the same folder.";
    }
    if (!*why) {
        char fexe[MAX_PATH];
        snprintf(src, sizeof src, "%.250s\\FIGHT.EXE", root); join(dst, dir, "FIGHT.EXE");
        if (_stricmp(src, dst) && !CopyFileA(src, dst, FALSE)) why = "The files could not be written.";
        SetFileAttributesA(dst, FILE_ATTRIBUTE_NORMAL);
        snprintf(src, sizeof src, "%.250s\\FIGHT", root); join(dst, dir, "FIGHT");
        if (!*why && _stricmp(src, dst) && !copy_tree(src, dst)) why = "The files could not be written.";
        snprintf(src, sizeof src, "%.250s\\music", root); join(dst, dir, "music");
        if (!*why && is_dir(src) && _stricmp(src, dst)) copy_tree(src, dst);   /* a zene (trackNN.ogg), ha ott van */
        join(fexe, dir, "FIGHT\\FIGHTERS\\FM1.DAT");
        if (!*why && !exists(fexe)) why = "Not all of the game's files are there (FIGHT\\FIGHTERS is incomplete).";
    }
    if (tmp[0]) delete_tree(tmp);
    if (!*why) copy_rip_music(path);
    return why;
}
static void got_file(const char *given)
{
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s", given);
    for (char *q = path; *q; q++) if (*q == '/') *q = '\\';
    HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    snprintf(status_text, sizeof status_text, "%s", T("Importing ..."));
    lui_redraw();
    const char *why = import_from(path);
    SetCursor(old);
    find_game();
    snprintf(status_text, sizeof status_text, "%s", *why ? "" : T("The game's files were imported"));
    lui_redraw();
    if (*why && !getenv("FXDOS_LAUNCHER_TEST")) lui_ask(why, MB_ICONERROR);
    else if (*why) fprintf(stderr, "%s\n", why);
}
static void choose_files(void)
{
    char buf[MAX_PATH] = "";
    lui_stop_countdown();
    OPENFILENAMEA o = { sizeof o };
    o.hwndOwner = lui_window();
    o.lpstrFilter = "FX Fighter (*.iso;*.zip;FIGHT.EXE)\0*.iso;*.zip;FIGHT.EXE\0*.*\0*.*\0";
    o.lpstrFile = buf; o.nMaxFile = sizeof buf;
    o.lpstrTitle = "FX Fighter: .iso / .zip / FIGHT.EXE";
    o.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&o)) got_file(buf);
}

/* ------------------------------------------------------------------ textúrák: kimentés (a játék --export-textures, rejtve), mappák */
static int exporting;
static void export_textures(void)
{
    char o[MAX_PATH + 32];
    if (!ready()) return;
    lui_stop_countdown();
    snprintf(o, sizeof o, "\"%.*s\" --export-textures", (int)strlen(gamedir) - 1, gamedir);
    if ((bench_proc = launch(o, 1))) { exporting = 1; snprintf(status_text, sizeof status_text, "%s", T("Exporting the textures ...")); }
    lui_redraw();
}
static void open_folder(const char *name)
{
    char f[MAX_PATH];
    join(f, gamedir, name);
    CreateDirectoryA(f, NULL);
    lui_stop_countdown();
    ShellExecuteA(lui_window(), "open", f, NULL, NULL, SW_SHOWNORMAL);
}
static void open_dump(void) { open_folder("textures_dump"); }
static void open_textures(void) { open_folder("textures"); }
static void open_shots(void)
{
    char f[MAX_PATH];
    join(f, dir, "screenshots");
    CreateDirectoryA(f, NULL);
    lui_stop_countdown();
    ShellExecuteA(lui_window(), "open", f, NULL, NULL, SW_SHOWNORMAL);
}
static void open_manual(void)
{
    char f[MAX_PATH];
    join(f, dir, "manual.html");
    lui_stop_countdown();
    ShellExecuteA(lui_window(), "open", f, NULL, NULL, SW_SHOWNORMAL);
}

/* ------------------------------------------------------------------ benchmark és hangolás (a játék --benchmark / --tune <fps>) */
static char bench_last[260];
static void read_bench(void)
{
    char f[MAX_PATH], line[260];
    join(f, dir, "benchmark.txt");
    FILE *b = fopen(f, "r");
    if (!b) return;
    while (fgets(line, sizeof line, b)) { line[strcspn(line, "\r\n")] = 0; if (line[0]) strcpy(bench_last, line); }
    fclose(b);
}
static const char *bench_note(void)
{
    static char t[400];
    if (!bench_last[0]) return "The benchmark has not been run yet";
    snprintf(t, sizeof t, "%s: %s", T("Last benchmark"), bench_last);
    return t;
}
static void benchmark(void)
{
    char o[MAX_PATH + 32];
    if (!ready()) return;
    lui_stop_countdown();
    snprintf(o, sizeof o, "\"%.*s\" --benchmark", (int)strlen(gamedir) - 1, gamedir);
    if ((bench_proc = launch(o, 0))) snprintf(status_text, sizeof status_text, "%s", T("Benchmark is running ..."));
    lui_redraw();
}
static int tuning;
static void tune(void)
{
    char o[MAX_PATH + 40];
    if (!ready()) return;
    lui_stop_countdown();
    snprintf(o, sizeof o, "\"%.*s\" --tune %d", (int)strlen(gamedir) - 1, gamedir, lui_get("targetfps", 60));
    if ((bench_proc = launch(o, 0))) { tuning = 1; snprintf(status_text, sizeof status_text, "%s", T("Measuring the settings ...")); }
    lui_redraw();
}
static const char *const tune_names[] = { "Every detail on", "Floor texture off", "Flat shading", "Fighter textures off", "Background off" };
static void tune_result(void)
{
    char f[MAX_PATH];
    int ok, want, v, fps;
    tuning = 0;
    join(f, dir, "tune.txt");
    FILE *t = fopen(f, "r");
    if (!t) return;
    if (fscanf(t, "%d %d %d %d", &ok, &want, &v, &fps) == 4 && v >= 0 && v < COUNT(tune_names))
        snprintf(status_text, sizeof status_text, "%s: %s (%d FPS)", T(ok ? "Set" : "The target cannot be reached; the fastest is set"), T(tune_names[v]), fps);
    fclose(t);
    DeleteFileA(f);
}
static void timer(void)
{
    if (bench_proc && WaitForSingleObject(bench_proc, 0) == WAIT_OBJECT_0) {
        CloseHandle(bench_proc); bench_proc = NULL;
        status_text[0] = 0;
        if (tuning) tune_result();
        else if (exporting) { exporting = 0; snprintf(status_text, sizeof status_text, "%s", T("The textures were exported (textures_dump folder)")); open_dump(); }
        else read_bench();
        find_game();
        lui_redraw();
    }
}

/* ------------------------------------------------------------------ nyelv: a lang\ mappa fájljai; language=<kód>, üres = a rendszeré */
#define MAXLANG 40
static char lang_code[MAXLANG][16] = { "", "en" }, lang_text[MAXLANG][64] = { "System language", "English" };
static const char *lang_names[MAXLANG] = { lang_text[0], lang_text[1] };
static int nlang = 2;
static void find_in(const char *folder)
{
    char pat[MAX_PATH], line[300], code[16];
    WIN32_FIND_DATAA fd;
    join(pat, folder, "\\*.txt");
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char *dot = strrchr(fd.cFileName, '.');
        int k = 0;
        if (!dot || dot - fd.cFileName > 12 || nlang >= MAXLANG) continue;
        snprintf(code, sizeof code, "%.*s", (int)(dot - fd.cFileName), fd.cFileName);
        while (k < nlang && strcmp(lang_code[k], code)) k++;
        if (k < nlang || !strcmp(code, "template")) continue;
        strcpy(lang_code[nlang], code);
        snprintf(lang_text[nlang], sizeof lang_text[0], "%s", code);
        snprintf(pat, sizeof pat, "%.200s\\%.50s", folder, fd.cFileName);
        FILE *f = fopen(pat, "rb");
        while (f && fgets(line, sizeof line, f)) {
            char *to = strstr(line, "=>");
            if (strncmp(line, "language", 8) || !to) continue;
            to += 2 + strspn(to + 2, " \t");
            to[strcspn(to, "\r\n")] = 0;
            if (*to) snprintf(lang_text[nlang], sizeof lang_text[0], "%.60s", to);
            break;
        }
        if (f) fclose(f);
        lang_names[nlang] = lang_text[nlang];
        nlang++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}
static lui_item language[];
static void find_languages(void)
{
    char g[MAX_PATH];
    join(g, langs, "\\game");
    nlang = 2;
    find_in(langs); find_in(g);
    language[0].n = nlang;
}
static int get_language(void)
{
    char c[16];
    lui_get_str("language", "", c, sizeof c);
    for (int i = 0; i < nlang; i++) if (!strcmp(c, lang_code[i])) return i;
    return 0;
}
static int game_template(const char *file);
static void ensure_game_texts(const char *code)       /* a használt nyelv játékbeli szövegfájlja, ha még nincs meg */
{
    char d[MAX_PATH], f[MAX_PATH];
    if (!*code || !strcmp(code, "system")) code = lang_system();
    if (!strcmp(code, "en") || strlen(code) > 12 || strpbrk(code, "/\\:.")) return;
    snprintf(d, sizeof d, "%.200s\\game", langs);
    CreateDirectoryA(langs, NULL); CreateDirectoryA(d, NULL);
    snprintf(f, sizeof f, "%.200s\\%s.txt", d, code);
    if (!exists(f)) game_template(f);
}
static void set_language(int i) { lui_set_str("language", lang_code[i]); ensure_game_texts(lang_code[i]); lang_load(langs, lang_code[i]); status_text[0] = 0; lui_redraw(); }

static const char *const more_texts[], *const game_messages[];
static const int nmore, nmessages;
static int game_template(const char *file)
{
    FILE *f = fopen(file, "wb");
    if (!f) return 1;
    fprintf(f, "# texts: game\r\n# Write the translations after the arrows, save it as UTF-8, name it after the language (de-game.txt, fr-game.txt ...)\r\n"
               "# and load it with the launcher's button. A line without a translation stays English.\r\n"
               "# The game's own menus are pictures in the original data: they cannot be translated here. These are the texts the port writes.\r\nlanguage => \r\n\r\n");
    for (int i = 0; i < nmessages; i++) fprintf(f, "%s => %s\r\n", game_messages[i], strcmp(T(game_messages[i]), game_messages[i]) ? T(game_messages[i]) : "");
    fclose(f);
    return 0;
}
static void save_texts(int game)
{
    char file[MAX_PATH];
    snprintf(file, sizeof file, game ? "xx-game.txt" : "xx-launcher.txt");
    OPENFILENAMEA o = { sizeof o };
    lui_stop_countdown();
    o.hwndOwner = lui_window();
    o.lpstrFilter = "*.txt\0*.txt\0";
    o.lpstrFile = file; o.nMaxFile = sizeof file; o.lpstrDefExt = "txt";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameA(&o)) return;
    int bad = game ? game_template(file) : lui_template(file, more_texts, nmore);
    lui_ask(bad ? "The file could not be saved." : "The texts were saved.", bad ? MB_ICONERROR : MB_ICONINFORMATION);
}
static const struct { const char *code, *name; } known[] = {   /* minden ISO 639-1 nyelv */
    { "ab", "Abkhazian" }, { "aa", "Afar" }, { "af", "Afrikaans" }, { "ak", "Akan" }, { "sq", "Albanian" },
    { "am", "Amharic" }, { "ar", "Arabic" }, { "an", "Aragonese" }, { "as", "Assamese" }, { "av", "Avaric" },
    { "ay", "Aymara" }, { "az", "Azerbaijani" }, { "bm", "Bambara" }, { "ba", "Bashkir" }, { "eu", "Basque" },
    { "be", "Belarusian" }, { "bn", "Bengali" }, { "bh", "Bihari" }, { "bi", "Bislama" }, { "bs", "Bosnian" },
    { "br", "Breton" }, { "bg", "Bulgarian" }, { "my", "Burmese" }, { "ca", "Catalan" }, { "ch", "Chamorro" },
    { "ce", "Chechen" }, { "ny", "Chichewa" }, { "zh", "Chinese" }, { "cu", "Church Slavic" }, { "cv", "Chuvash" },
    { "kw", "Cornish" }, { "co", "Corsican" }, { "cr", "Cree" }, { "hr", "Croatian" }, { "cs", "Czech" },
    { "da", "Danish" }, { "dv", "Divehi" }, { "nl", "Dutch" }, { "dz", "Dzongkha" }, { "eo", "Esperanto" },
    { "et", "Estonian" }, { "ee", "Ewe" }, { "fo", "Faroese" }, { "fj", "Fijian" }, { "fi", "Finnish" },
    { "fr", "French" }, { "ff", "Fulah" }, { "gl", "Galician" }, { "lg", "Ganda" }, { "ka", "Georgian" },
    { "de", "German" }, { "el", "Greek" }, { "gn", "Guarani" }, { "gu", "Gujarati" }, { "ht", "Haitian Creole" },
    { "ha", "Hausa" }, { "he", "Hebrew" }, { "hi", "Hindi" }, { "ho", "Hiri Motu" }, { "hu", "Hungarian" },
    { "is", "Icelandic" }, { "io", "Ido" }, { "ig", "Igbo" }, { "id", "Indonesian" }, { "ia", "Interlingua" },
    { "ie", "Interlingue" }, { "iu", "Inuktitut" }, { "ik", "Inupiaq" }, { "ga", "Irish" }, { "it", "Italian" },
    { "ja", "Japanese" }, { "jv", "Javanese" }, { "kl", "Kalaallisut" }, { "kn", "Kannada" }, { "kr", "Kanuri" },
    { "ks", "Kashmiri" }, { "kk", "Kazakh" }, { "km", "Khmer" }, { "ki", "Kikuyu" }, { "rw", "Kinyarwanda" },
    { "rn", "Kirundi" }, { "kv", "Komi" }, { "kg", "Kongo" }, { "ko", "Korean" }, { "kj", "Kuanyama" },
    { "ku", "Kurdish" }, { "ky", "Kyrgyz" }, { "lo", "Lao" }, { "la", "Latin" }, { "lv", "Latvian" },
    { "li", "Limburgish" }, { "ln", "Lingala" }, { "lt", "Lithuanian" }, { "lu", "Luba-Katanga" }, { "lb", "Luxembourgish" },
    { "mk", "Macedonian" }, { "mg", "Malagasy" }, { "ms", "Malay" }, { "ml", "Malayalam" }, { "mt", "Maltese" },
    { "gv", "Manx" }, { "mi", "Maori" }, { "mr", "Marathi" }, { "mh", "Marshallese" }, { "mn", "Mongolian" },
    { "na", "Nauru" }, { "nv", "Navajo" }, { "ng", "Ndonga" }, { "ne", "Nepali" }, { "nd", "North Ndebele" },
    { "se", "Northern Sami" }, { "no", "Norwegian" }, { "nb", "Norwegian Bokmal" }, { "nn", "Norwegian Nynorsk" }, { "oc", "Occitan" },
    { "or", "Odia" }, { "oj", "Ojibwa" }, { "om", "Oromo" }, { "os", "Ossetian" }, { "pi", "Pali" },
    { "ps", "Pashto" }, { "fa", "Persian" }, { "pl", "Polish" }, { "pt", "Portuguese" }, { "pa", "Punjabi" },
    { "qu", "Quechua" }, { "ro", "Romanian" }, { "rm", "Romansh" }, { "ru", "Russian" }, { "sm", "Samoan" },
    { "sg", "Sango" }, { "sa", "Sanskrit" }, { "sc", "Sardinian" }, { "gd", "Scottish Gaelic" }, { "sr", "Serbian" },
    { "sn", "Shona" }, { "ii", "Sichuan Yi" }, { "sd", "Sindhi" }, { "si", "Sinhala" }, { "sk", "Slovak" },
    { "sl", "Slovenian" }, { "so", "Somali" }, { "nr", "South Ndebele" }, { "st", "Southern Sotho" }, { "es", "Spanish" },
    { "su", "Sundanese" }, { "sw", "Swahili" }, { "ss", "Swati" }, { "sv", "Swedish" }, { "tl", "Tagalog" },
    { "ty", "Tahitian" }, { "tg", "Tajik" }, { "ta", "Tamil" }, { "tt", "Tatar" }, { "te", "Telugu" },
    { "th", "Thai" }, { "bo", "Tibetan" }, { "ti", "Tigrinya" }, { "to", "Tongan" }, { "ts", "Tsonga" },
    { "tn", "Tswana" }, { "tr", "Turkish" }, { "tk", "Turkmen" }, { "tw", "Twi" }, { "uk", "Ukrainian" },
    { "ur", "Urdu" }, { "ug", "Uyghur" }, { "uz", "Uzbek" }, { "ve", "Venda" }, { "vi", "Vietnamese" },
    { "vo", "Volapuk" }, { "wa", "Walloon" }, { "cy", "Welsh" }, { "fy", "Western Frisian" }, { "wo", "Wolof" },
    { "xh", "Xhosa" }, { "yi", "Yiddish" }, { "yo", "Yoruba" }, { "za", "Zhuang" }, { "zu", "Zulu" } };
#define NKNOWN (int)(sizeof known / sizeof known[0])
static char add_text[NKNOWN + 2][80];
static const char *add_names[NKNOWN + 2];
static void name_in(const char *file, const char *name)      /* "language => " -> "language => Név" */
{
    static char b[200000];
    FILE *f = fopen(file, "rb");
    size_t n = f ? fread(b, 1, sizeof b - 200, f) : 0, k;
    if (f) fclose(f);
    b[n] = 0;
    char *p = strstr(b, "language => \r\n");
    if (!p) return;
    k = strlen(name);
    memmove(p + 12 + k, p + 12, strlen(p + 12) + 1);
    memcpy(p + 12, name, k);
    if ((f = fopen(file, "wb"))) { fputs(b, f); fclose(f); }
}
static void add_language(int i)
{
    if (i < 1) return;
    const char *code = i == 1 ? lang_system() : known[i - 2].code, *name = code;
    char f[MAX_PATH], g[MAX_PATH];
    for (int k = 0; k < NKNOWN; k++) if (!strcmp(known[k].code, code)) name = known[k].name;
    if (!strcmp(code, "en")) return;
    {
        char q[200];
        snprintf(q, sizeof q, "%s: %s (%s)?", T("Add this language and switch to it"), name, code);
        if (lui_ask(q, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    }
    snprintf(f, sizeof f, "%.200s\\%s.txt", langs, code);
    snprintf(g, sizeof g, "%.200s\\game\\%s.txt", langs, code);
    CreateDirectoryA(langs, NULL);
    { char gd[MAX_PATH]; snprintf(gd, sizeof gd, "%.200s\\game", langs); CreateDirectoryA(gd, NULL); }
    if (!exists(f)) { lui_template(f, more_texts, nmore); name_in(f, name); }
    if (!exists(g)) { game_template(g); name_in(g, name); }
    find_languages();
    for (int k = 0; k < nlang; k++) if (!strcmp(lang_code[k], code)) set_language(k);
    snprintf(status_text, sizeof status_text, "%s: %s", T("Language added; its files are in the lang folder"), name);
    lui_redraw();
}
static void fill_add_names(void)
{
    const char *sys = lang_system(), *sn = sys;
    for (int k = 0; k < NKNOWN; k++) if (!strcmp(known[k].code, sys)) sn = known[k].name;
    snprintf(add_text[0], sizeof add_text[0], "%s", "Choose ...");
    snprintf(add_text[1], sizeof add_text[1], "%s (%s)", sn, sys);
    for (int k = 0; k < NKNOWN; k++) snprintf(add_text[k + 2], sizeof add_text[0], "%s (%s)", known[k].name, known[k].code);
    for (int k = 0; k < NKNOWN + 2; k++) add_names[k] = add_text[k];
}
static int add_get(void) { return 0; }
static void save_launcher_texts(void) { save_texts(0); }
static void save_game_texts(void) { save_texts(1); }
static int import_texts(const char *file)                     /* de-launcher.txt / de-game.txt; melyik, azt az első sora mondja meg */
{
    static char b[400000];
    char code[16], to[MAX_PATH], *t;
    const char *name = file;
    for (const char *p = file; *p; p++) if (*p == '\\' || *p == '/') name = p + 1;
    size_t c = strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"), n;
    if (c < 2 || c > 3 || !strncmp(name, "xx", 2)) return 0;
    snprintf(code, sizeof code, "%.*s", (int)c, name);
    _strlwr(code);
    FILE *f = fopen(file, "rb");
    if (!f) return 0;
    n = fread(b, 1, sizeof b - 1, f);
    b[n] = 0;
    fclose(f);
    if (!strstr(b, "=>")) return 0;
    t = strstr(b, "texts:");
    int game = t ? !strncmp(t + 6, " game", 5) : strstr(name, "game") != NULL;
    CreateDirectoryA(langs, NULL);
    snprintf(to, sizeof to, "%.200s\\game", langs);
    CreateDirectoryA(to, NULL);
    snprintf(to, sizeof to, "%.200s%s\\%s.txt", langs, game ? "\\game" : "", code);
    if (!CopyFileA(file, to, FALSE)) return 0;
    find_languages();
    for (int i = 0; i < nlang; i++) if (!strcmp(lang_code[i], code)) set_language(i);
    return 1;
}
static void load_texts(void)
{
    char file[MAX_PATH] = "";
    OPENFILENAMEA o = { sizeof o };
    lui_stop_countdown();
    o.hwndOwner = lui_window();
    o.lpstrFilter = "*.txt\0*.txt\0";
    o.lpstrFile = file; o.nMaxFile = sizeof file;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameA(&o)) return;
    int ok = import_texts(file);
    lui_ask(ok ? "The translation was loaded." : "This is not a translation. The name of the file has to start with the code of the language (de-launcher.txt, de-game.txt).", ok ? MB_ICONINFORMATION : MB_ICONERROR);
}

/* ------------------------------------------------------------------ beállítások */
static int is_wide(void) { return lui_get("wide_screen", 0); }

/* az eredetihez képest hozzáadott dolgok mind ki (a játék az eredeti minőségben) */
static void original(void)
{
    static const struct { const char *key; int v; } off[] = {
        { "msaa", 0 }, { "fps", 0 }, { "wide_fill", 0 }, { "bank_match", 0 }, { "bank_tex", 0 }, { "tex_hd", 0 }, { "boss_playable", 0 },
        { "planet_software", 1 }, { "ring_guard", 0 }, { "input_buffer", 0 }, { "challenger", 0 }, { "quick_continue", 0 } };
    for (int i = 0; i < COUNT(off); i++) lui_set(off[i].key, off[i].v);
    lui_stop_countdown();
    snprintf(status_text, sizeof status_text, "%s", T("Original settings: every addition is switched off"));
    lui_redraw();
}
static void reset_all(void)
{
    lui_stop_countdown();
    if (lui_ask("Set everything back to its default, the keys and controller buttons too?", MB_YESNO | MB_ICONQUESTION) == IDYES) lui_reset();
}

static const char *const window_full[] = { "Window", "Fullscreen" };
static const char *const msaa_names[] = { "Off", "2x", "4x", "8x" };
static const int msaa_values[] = { 0, 2, 4, 8 };
static const char *const floor_names[] = { "Low", "Medium", "High" };
static const char *const levels[] = { "0", "1", "2", "3", "4", "5", "6", "7" };
static const char *const speeds[] = { "Slowest", "Normal", "Fast", "Fastest" };
static const char *const rounds_names[] = { "1", "3", "5", "7" };
static const int rounds_values[] = { 1, 3, 5, 7 };
static const char *const time_names[] = { "30 s", "60 s", "90 s", "No limit" };
static const int time_values[] = { 30, 60, 90, -1 };
static const char *const hc_names[] = { "1", "2", "3", "4", "5", "6", "7", "8" };
static const int hc_values[] = { 1, 2, 3, 4, 5, 6, 7, 8 };
static const char *const autos[] = { "Off", "3", "5", "10", "15", "20", "30", "60" };
static const int auto_values[] = { 0, 3, 5, 10, 15, 20, 30, 60 };
static const char *const targets[] = { "50", "60", "75", "90", "120", "144", "165", "240" };
static const int target_values[] = { 50, 60, 75, 90, 120, 144, 165, 240 };

static const char *pad_note(void)
{
    static char t[200];
    if (!lui_pad_name()[0]) return "No controller found (it can be connected at any time)";
    snprintf(t, sizeof t, "%s: %s", T("Connected"), lui_pad_name());
    return t;
}

static lui_item display[] = {
    { LUI_SEG, "Mode", "F11 or Alt+Enter switches in the game.", "fullscreen", 0, window_full, NULL, 2 },
    { LUI_TOGGLE, "Vertical sync", "Off: as many frames as the computer can draw.", "vsync", 1, .half = 1 },
    { LUI_TOGGLE, "Show FPS", "Frames per second in the corner. In the game: Ctrl+F11.", "fps", 0, .half = 1 },
    { LUI_SEG, "Anti-aliasing", "Smooth edges (an addition: the original had none). Takes effect at the next start.", "msaa", 4, msaa_names, msaa_values, 4 },
    { LUI_TOGGLE, "SCREEN WIDE", "The original's letterboxed view. In the fight: F6.", "wide_screen", 0, .half = 1 },
    { LUI_TOGGLE, "Wide: fill the window", "Addition: picture instead of the black bars. In the fight: F7.", "wide_fill", 1, .enabled = is_wide, .half = 1 },
    { LUI_TOGGLE, "Player 1: detailed model", "Off: the low-polygon model (the original's DETAIL LOW).", "model_detail1", 1, .half = 1 },
    { LUI_TOGGLE, "Player 2: detailed model", "Off: the low-polygon model (the original's DETAIL LOW).", "model_detail2", 1, .half = 1 },
    { LUI_TOGGLE, "Player 1: textures", "The original's DETAIL LEVELS.", "detail1", 1, .half = 1 },
    { LUI_TOGGLE, "Player 1: smooth shading", "The original's DETAIL LEVELS.", "detail2", 1, .half = 1 },
    { LUI_TOGGLE, "Player 2: textures", "The original's DETAIL LEVELS.", "detail3", 1, .half = 1 },
    { LUI_TOGGLE, "Player 2: smooth shading", "The original's DETAIL LEVELS.", "detail4", 1, .half = 1 },
    { LUI_TOGGLE, "Floor texture", "The original's DETAIL LEVELS.", "detail5", 1, .half = 1 },
    { LUI_TOGGLE, "Background", "The original's DETAIL LEVELS.", "detail7", 1, .half = 1 },
    { LUI_SEG, "Floor detail", "The original's DETAIL LEVELS.", "detail6", 2, floor_names, NULL, 3 },
    { LUI_TOGGLE, "Flat colours match the skin", "Addition: the hands and chest get the colour of the texture. In the fight: F8.", "bank_match", 1, .half = 1 },
    { LUI_TOGGLE, "Skin texture", "Addition: textured skin on the flat parts. In the fight: F9.", "bank_tex", 1, .half = 1 },
};
static lui_item sound[] = {
    { LUI_SLIDER, "Music", "In the fight: - and +, M switches the music off and on.", "music", 6, .max = 10, .step = 1 },
    { LUI_SLIDER, "Sound effects", NULL, "sfx", 9, .max = 10, .step = 1 },
    { LUI_NOTE, .text = NULL, .label = "The music is the CD's audio tracks: music\\track02.ogg ... next to the game." },
};
#define KEY(label, k, d) { LUI_KEY, label, "Click, then press a key. Right click: no key. The game's own KEYBOARD menu sets the same keys.", k, .sdef = d, .half = 1 }
static lui_item keyboard[] = {
    KEY("Player 1: left", "key2", "X"), KEY("Player 1: right", "key1", "C"), KEY("Player 1: up (jump)", "key3", "A"), KEY("Player 1: down (crouch)", "key4", "Z"),
    KEY("Player 1: punch", "key5", "V"), KEY("Player 1: kick", "key6", "Q"),
    KEY("Player 2: left", "key7", "N"), KEY("Player 2: right", "key8", "M"), KEY("Player 2: up (jump)", "key9", "L"), KEY("Player 2: down (crouch)", "key10", ","),
    KEY("Player 2: punch", "key11", "B"), KEY("Player 2: kick", "key12", "P"),
    { LUI_NOTE, "F12: pause (the game's KEYBOARD menu)", .half = 1 }, { LUI_NOTE, "Esc: back to the menu", .half = 1 },
    { LUI_NOTE, "F11 / Alt+Enter: fullscreen", .half = 1 }, { LUI_NOTE, "Ctrl+F11: FPS, Ctrl+F12: screenshot", .half = 1 },
    { LUI_NOTE, "F6: wide view, F7: fill the window", .half = 1 }, { LUI_NOTE, "F8: flat colours, F9: skin texture", .half = 1 },
};
#define PAD(label, k, d, g) { LUI_PAD, label, "Click (A), then press the button. Right click: one more button for the same action.", k, .sdef = d, .group = g, .half = 1 }
static lui_item controller[] = {
    { LUI_NOTE, .text = pad_note },
    PAD("Punch", "pad_punch", "x,y,leftshoulder,lefttrigger", 0), PAD("Kick", "pad_kick", "a,b,rightshoulder,righttrigger", 0),
    PAD("Pause", "pad_pause", "start", 0), PAD("Back (Esc)", "pad_back", "back", 0),
    { LUI_TOGGLE, "Rumble", "The controller shakes when the fighter is hit.", "rumble", 1, .half = 1 },
    { LUI_TOGGLE, "First controller is player 2", "Player 1 uses the keyboard, the first controller plays player 2.", "pad_player2", 0, .half = 1 },
    { LUI_NOTE, "Moving: d-pad or left stick. In the menus A / X chooses, B goes back. It can be connected at any time." },
};
static lui_item fight[] = {
    { LUI_SEG, "CPU level", "How strong the computer opponent is (the original's BOUT OPTIONS).", "difficulty", 4, levels, NULL, 8 },
    { LUI_SEG, "Game speed", "The original's four speeds.", "speed", 1, speeds, NULL, 4 },
    { LUI_SEG, "Rounds", NULL, "rounds", 3, rounds_names, rounds_values, 4, .half = 1 },
    { LUI_SEG, "Round time", NULL, "round_time", 60, time_names, time_values, 4, .half = 1 },
    { LUI_SEG, "Handicap: player 1", "Higher: stronger hits.", "handicap1", 4, hc_names, hc_values, 8 },
    { LUI_SEG, "Handicap: player 2", "Higher: stronger hits.", "handicap2", 4, hc_names, hc_values, 8 },
    { LUI_TOGGLE, "Ring-outs", "Falling out of the ring loses the round.", "ringouts", 1, .half = 1 },
    { LUI_TOGGLE, "Save the statistics", "The original's AUTOSAVE STATS.", "autosave_stats", 0, .half = 1 },
    { LUI_TOGGLE, "Ring guard", "Addition: your own moves do not take you out of the ring (a hit still can).", "ring_guard", 1, .half = 1 },
    { LUI_TOGGLE, "Challenger", "Addition: player 2 can join a one-player game with Start.", "challenger", 1, .half = 1 },
    { LUI_SLIDER, "Input buffer", "Addition: a punch or kick pressed a little early still counts (fight ticks, 0 = original).", "input_buffer", 4, .max = 12, .step = 1 },
    { LUI_TOGGLE, "Quick continue", "Addition: continue goes straight back to the fight.", "quick_continue", 0, .half = 1 },
    { LUI_TOGGLE, "Playable boss", "Addition: hold Up on the select screen and press punch or kick.", "boss_playable", 0, .half = 1 },
    { LUI_TOGGLE, "Planets as in the original", "Off (addition): the planets drawn in 3D at the window's resolution.", "planet_software", 0, .half = 1 },
};
static lui_item game[] = {
    { LUI_TOGGLE, "HD textures", "Addition: the skin sheets and your own pictures from the textures folder.", "tex_hd", 1, .half = 1 },
    { LUI_NOTE, .text = tex_note, .half = 1 },
    { LUI_BUTTON, "Export the textures", "Every texture as PNG into textures_dump (originals: textures_dump\\orig). Edit them and put them into textures.", .action = export_textures, .enabled = ready, .half = 1 },
    { LUI_BUTTON, "Open the textures folder", "The pictures here (.png or .tga, any size up to 8192) replace the game's.", .action = open_textures, .half = 1 },
    { LUI_SEG, "Start by itself after (s)", "Seconds without any input.", "autostart", 10, autos, auto_values, 8 },
    { LUI_SEG, "Target FPS", "What the button below aims at. The fight itself runs at 48 ticks per second; more is smoother.", "targetfps", 60, targets, target_values, 8 },
    { LUI_BUTTON, "Tune the settings to it", "Tries the detail levels one after the other and keeps the finest that holds the target.", .action = tune, .enabled = ready, .half = 1 },
    { LUI_BUTTON, "Original", "Switches every addition off: anti-aliasing, FPS, wide fill, colours, textures, fight helpers.", .action = original, .half = 1 },
    { LUI_BUTTON, "Reset all settings", "Everything back to its default, the keys and buttons too.", .action = reset_all, .half = 1 },
    { LUI_BUTTON, "Run benchmark", "The same fight at full speed, with the settings chosen here.", .action = benchmark, .enabled = ready, .half = 1 },
    { LUI_BUTTON, "Open screenshots folder", "Ctrl+F12 in the game saves the picture there.", .action = open_shots, .half = 1 },
    { LUI_BUTTON, "Open the manual", "All the keys, the additions and how to switch them off (manual.html).", .action = open_manual, .half = 1 },
    { LUI_NOTE, .text = bench_note },
};
static lui_item language[] = {
    { LUI_DROP, "Language", "Language of the launcher and of the port's messages in the game.", NULL, 0, lang_names, NULL, 2, .get = get_language, .set = set_language },
    { LUI_DROP, "Add a language", "The Windows language is the first choice. Both text files are written to the lang folder, ready to translate.", NULL, 0, add_names, NULL, NKNOWN + 2, .get = add_get, .set = add_language },
    { LUI_BUTTON, "Save the launcher's texts", "All the texts of this window, for translating.", .action = save_launcher_texts, .half = 1 },
    { LUI_BUTTON, "Save the game's texts", "The messages the port writes in the game, for translating.", .action = save_game_texts, .half = 1 },
    { LUI_BUTTON, "Load a translated file", "Its name tells the language: de-launcher.txt, de-game.txt.", .action = load_texts, .half = 1 },
    { LUI_NOTE, "The game's own menus and captions are pictures in the original data, they stay English." },
};
static lui_item files[] = {
    { LUI_NOTE, .text = files_note },
    { LUI_BUTTON, "Import the game's files", "Your FX Fighter CD image (.iso), a .zip, or FIGHT.EXE in the game's folder. Ripped CD tracks next to it (02 ... .ogg) become the music. Your files are only read.", .action = choose_files, .enabled = idle },
};
static lui_page pages[] = {
    { "Display", display, COUNT(display) }, { "Sound", sound, COUNT(sound) }, { "Keyboard", keyboard, COUNT(keyboard) },
    { "Controller", controller, COUNT(controller) }, { "Fight", fight, COUNT(fight) }, { "Game", game, COUNT(game) }, { "Language", language, COUNT(language) },
    { "Game files", files, COUNT(files) },
};

/* a táblákban nem szereplő szövegek a fordítók sablonjához */
static const char *const more_texts[] = {
    "DOS fighting game - native PC port", "Ready to play", "The game's files are missing: import them on the Game files page", "The game's files are here, it can be played.",
    "Music: found.", "Music: none (music\\trackNN.ogg from the CD's audio tracks).",
    "The game's files are not here yet. Choose your own FX Fighter CD image (.iso), a .zip, or FIGHT.EXE in the game's folder.",
    "The game could not be started.", "Importing ...", "The game's files were imported",
    "No FX Fighter files were found in what you chose (FIGHT.EXE and the FIGHT folder are needed).",
    "FIGHT.EXE and the FIGHT folder have to be in the same folder.", "Not all of the game's files are there (FIGHT\\FIGHTERS is incomplete).",
    "The files could not be written.", "No HD textures yet (textures folder)", "HD textures in the textures folder",
    "Exporting the textures ...", "The textures were exported (textures_dump folder)",
    "The benchmark has not been run yet", "Last benchmark", "Benchmark is running ...", "Measuring the settings ...", "Set",
    "The target cannot be reached; the fastest is set", "Every detail on", "Floor texture off", "Flat shading", "Fighter textures off", "Background off",
    "Original settings: every addition is switched off", "Set everything back to its default, the keys and controller buttons too?",
    "No controller found (it can be connected at any time)", "Connected", "System language", "Choose ...", "Add this language and switch to it",
    "Language added; its files are in the lang folder", "The texts were saved.", "The file could not be saved.", "The translation was loaded.",
    "This is not a translation. The name of the file has to start with the code of the language (de-launcher.txt, de-game.txt)." };
static const int nmore = COUNT(more_texts);
/* amit a port maga ír a játék képére (overlay.c, main.c) */
static const char *const game_messages[] = {
    "FPS: on", "FPS: off", "Screenshot saved", "average", "slowest 1%", "Measuring",
    "Every detail on", "Floor texture off", "Flat shading", "Fighter textures off", "Background off" };
static const int nmessages = COUNT(game_messages);

static const char version_text[] = "v" VERSION "  (" __DATE__ ")";

/* a régi options.cfg-ben a billentyűk DirectInput-kóddal (számmal) vannak: a launcher névvel mutatja és írja őket (a játék mindkettőt érti) */
static const char *di_name(int c)
{
    static const char *const row1 = "1234567890", *const q = "QWERTYUIOP", *const a = "ASDFGHJKL", *const z = "ZXCVBNM";
    static char one[2];
    if (c >= 0x02 && c <= 0x0B) { one[0] = row1[c - 2]; return one; }
    if (c >= 0x10 && c <= 0x19) { one[0] = q[c - 0x10]; return one; }
    if (c >= 0x1E && c <= 0x26) { one[0] = a[c - 0x1E]; return one; }
    if (c >= 0x2C && c <= 0x32) { one[0] = z[c - 0x2C]; return one; }
    switch (c) {
    case 0x33: return ","; case 0x34: return "."; case 0x35: return "/"; case 0x27: return ";"; case 0x28: return "'"; case 0x1A: return "[";
    case 0x1B: return "]"; case 0x2B: return "\\"; case 0x0C: return "-"; case 0x0D: return "="; case 0x29: return "`";
    case 0x39: return "Space"; case 0x1C: return "Return"; case 0x0F: return "Tab"; case 0x0E: return "Backspace";
    case 0x1D: return "Left Ctrl"; case 0x9D: return "Right Ctrl"; case 0x2A: return "Left Shift"; case 0x36: return "Right Shift";
    case 0x38: return "Left Alt"; case 0xB8: return "Right Alt"; case 0xC8: return "Up"; case 0xD0: return "Down"; case 0xCB: return "Left"; case 0xCD: return "Right";
    case 0x52: return "Keypad 0"; case 0x4F: return "Keypad 1"; case 0x50: return "Keypad 2"; case 0x51: return "Keypad 3"; case 0x4B: return "Keypad 4";
    case 0x4C: return "Keypad 5"; case 0x4D: return "Keypad 6"; case 0x47: return "Keypad 7"; case 0x48: return "Keypad 8"; case 0x49: return "Keypad 9";
    case 0x4E: return "Keypad +"; case 0x4A: return "Keypad -"; case 0x37: return "Keypad *"; case 0xB5: return "Keypad /";
    }
    return NULL;
}
static void key_names(void)
{
    for (int i = 1; i <= 12; i++) {
        char k[8], v[32];
        snprintf(k, sizeof k, "key%d", i);
        GetPrivateProfileStringA("fxfighter", k, "", v, sizeof v, ini);
        if (strlen(v) < 2 || v[0] < '0' || v[0] > '9') continue;          /* üres, név, vagy egyjegyű név ("5") */
        const char *n = di_name(atoi(v));
        if (n) WritePrivateProfileStringA("fxfighter", k, n, ini);
    }
}

/* a régi options.cfg-nek nincs szakaszfeje: a Windows-ini olvasóhoz kell */
static void add_section(void)
{
    static char b[64 * 1024];
    FILE *f = fopen(ini, "rb");
    if (!f) return;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    char *p = b + strspn(b, " \r\n\t");
    if (*p == '[' || !*p) return;
    if ((f = fopen(ini, "wb"))) { fputs("[fxfighter]\n", f); fwrite(b, 1, n, f); fclose(f); }
}

int launcher_main(void)
{
    char code[16], env[MAX_PATH];
    GetModuleFileNameA(NULL, self, sizeof self);
    snprintf(dir, sizeof dir, "%s", self);
    char *sl = strrchr(dir, '\\');
    if (sl) sl[1] = 0;
    SetCurrentDirectoryA(dir);
    /* a beállítások helye ugyanaz, mint a játéké: %APPDATA%\FXFighter\DOS (FX_PREFDIR: tesztekhez) */
    DWORD en = GetEnvironmentVariableA("FX_PREFDIR", env, sizeof env);
    if (en > 0 && en < sizeof env) snprintf(pref, sizeof pref, "%s", env);
    else {
        char ap[MAX_PATH] = "";
        SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, ap);
        snprintf(pref, sizeof pref, "%.200s\\FXFighter\\DOS", ap);
    }
    for (char *q = pref; *q; q++) if (*q == '/') *q = '\\';
    if (pref[strlen(pref) - 1] != '\\') strncat(pref, "\\", sizeof pref - strlen(pref) - 1);
    SHCreateDirectoryExA(NULL, pref, NULL);
    join(ini, pref, "options.cfg"); join(scene, dir, "data\\launcher_scene.bmp"); join(langs, dir, "lang");
    add_section();
    key_names();
    find_game();
    find_languages();
    fill_add_names();
    read_bench();

    lui_app app = { "Open Fighter", "DOS fighting game - native PC port", RGB(120, 200, 90), ini, "fxfighter", scene, { 0 }, NULL, { 0 },
                    pages, COUNT(pages), game_ok ? 0 : COUNT(pages) - 1, ready, status, play, timer, version_text, "FXDOS_LAUNCHER_TEST" };
    lui_use(&app);
    lui_get_str("language", "", code, sizeof code);
    ensure_game_texts(code);
    lang_load(langs, code);
    for (int i = 1; i < __argc; i++) {
        if (!strcmp(__argv[i], "--template")) {
            char f[MAX_PATH];
            join(f, langs, "\\template.txt");
            return lui_template(f, more_texts, nmore);
        }
        if (!strcmp(__argv[i], "--game-template") && i + 1 < __argc) return game_template(__argv[i + 1]);
        if (!strcmp(__argv[i], "--import-texts") && i + 1 < __argc) return !import_texts(__argv[i + 1]);
        if (!strcmp(__argv[i], "--import") && i + 1 < __argc) { got_file(__argv[i + 1]); return game_ok ? 0 : 1; }   /* teszt: import ablak nélkül */
    }
    return lui_run();
}
