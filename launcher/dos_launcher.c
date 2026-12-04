/* FX Fighter DOS launcher (Windows).
 *
 * Külön indító a DOS-os porthoz (fxfighter.exe a DOS-os buildből). A fxfighter.exe és a FIGHT.EXE / FIGHT\ mappa
 * ugyanabban a mappában legyen, mint ez a program. A beállításokat a DOS-os port fájljába írja:
 * %APPDATA%\FXFighter\DOS\options.cfg (FX_PREFDIR felülírja, tesztekhez). A fájl ismeretlen soraihoz nem nyúl
 * (a billentyűkiosztás key1..key12, a detail1..detail7, a pause_key), így a játékbeli menükkel együtt is használható.
 *
 * Használat: dos_launcher.exe            ablak: beállítások, Mentés, Indítás
 *            dos_launcher.exe --check    nincs ablak: beolvassa és visszaírja a beállításokat, 0-val lép ki
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* ---------------------------------------------------------------------------------------------- */
/* beállítások: key=value sorok; az ismeretlen sorok megmaradnak                                     */
/* ---------------------------------------------------------------------------------------------- */
#define MAXKV 160
static char g_k[MAXKV][48];
static int  g_v[MAXKV];
static int  g_n;

static int kv_find(const char *k) { for (int i = 0; i < g_n; i++) if (!strcmp(g_k[i], k)) return i; return -1; }
static int kv_get(const char *k, int def) { int i = kv_find(k); return i < 0 ? def : g_v[i]; }
static void kv_set(const char *k, int v)
{
    int i = kv_find(k);
    if (i < 0) { if (g_n >= MAXKV) return; i = g_n++; strncpy(g_k[i], k, sizeof g_k[i] - 1); g_k[i][sizeof g_k[i] - 1] = 0; }
    g_v[i] = v;
}

/* alapértékek = a DOS-os port g_cfg kezdőértékei (src/main.c). A hendikep a fájlban 1..8 (belül 0..7). */
static const struct { const char *k; int v; } DEFAULTS[] = {
    { "fullscreen", 0 }, { "vsync", 1 }, { "music", 6 }, { "sfx", 9 }, { "ringouts", 1 }, { "rumble", 1 },
    { "difficulty", 4 }, { "handicap1", 4 }, { "handicap2", 4 }, { "speed", 1 }, { "ring_guard", 1 },
    { "challenger", 1 }, { "quick_continue", 0 }, { "autosave_stats", 0 },
    { "model_detail1", 1 }, { "model_detail2", 1 }, { "wide_screen", 0 }, { "wide_fill", 1 }, { "bank_match", 1 }, { "bank_tex", 1 }, { "tex_dump", 0 }, { "tex_hd", 1 }, { "boss_playable", 0 }, { "planet_software", 0 },
};
#define NDEF ((int)(sizeof DEFAULTS / sizeof DEFAULTS[0]))

static int dflt(const char *k) { for (int i = 0; i < NDEF; i++) if (!strcmp(DEFAULTS[i].k, k)) return DEFAULTS[i].v; return 0; }
static int cget(const char *k) { return kv_get(k, dflt(k)); }

static wchar_t g_pref_dir[MAX_PATH];     /* a \-re végződő beállítási mappa */
static wchar_t g_exe_dir[MAX_PATH];      /* a launcher mappája (a játék gyökere), \-re végződik */

static void pref_init(void)
{
    wchar_t env[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"FX_PREFDIR", env, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        wcscpy(g_pref_dir, env);
    } else {
        wchar_t ap[MAX_PATH] = L"";
        SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, ap);
        swprintf(g_pref_dir, MAX_PATH, L"%ls\\FXFighter\\DOS", ap);
    }
    size_t l = wcslen(g_pref_dir);
    if (l && g_pref_dir[l - 1] != L'\\' && g_pref_dir[l - 1] != L'/') { g_pref_dir[l] = L'\\'; g_pref_dir[l + 1] = 0; }
    SHCreateDirectoryExW(NULL, g_pref_dir, NULL);
}

static void pref_path(wchar_t *out, const wchar_t *name) { swprintf(out, MAX_PATH, L"%ls%ls", g_pref_dir, name); }

static void cfg_load(void)
{
    g_n = 0;
    wchar_t p[MAX_PATH]; pref_path(p, L"options.cfg");
    FILE *f = _wfopen(p, L"r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        kv_set(line, atoi(eq + 1));
    }
    fclose(f);
}

static int cfg_save(void)
{
    wchar_t p[MAX_PATH]; pref_path(p, L"options.cfg");
    FILE *f = _wfopen(p, L"w");
    if (!f) return 0;
    for (int i = 0; i < g_n; i++) fprintf(f, "%s=%d\n", g_k[i], g_v[i]);
    fclose(f);
    return 1;
}

/* ---------------------------------------------------------------------------------------------- */
/* felület                                                                                          */
/* ---------------------------------------------------------------------------------------------- */
enum {
    ID_FULL = 100, ID_VSYNC, ID_WIDE, ID_AUTOSAVE, ID_MDL1, ID_MDL2, ID_WIDEFILL, ID_BANKMATCH, ID_BANKTEX, ID_TEXDUMP, ID_TEXHD, ID_BOSS, ID_PLANETSW,
    ID_RINGOUTS, ID_RINGGUARD, ID_RUMBLE, ID_CHALLENGER, ID_QUICK,
    ID_MUSIC, ID_SFX, ID_MUSICV, ID_SFXV,
    ID_DIFF, ID_SPEED, ID_HC1, ID_HC2,
    ID_SAVE, ID_PLAY, ID_RESET, ID_CLOSE, ID_STATUS, ID_GAMEINFO, ID_AUTO
};

static HWND g_wnd;
static HFONT g_font;
static int g_check_only;

/* Szabály minden launcherre: ha beavatkozás nélkül eltelik a beállított idő (alap 10 mp), a játék magától indul.
 * A visszaszámlálás a Play gombon látszik; valódi bemenet (az egér 4 pixelnél többet mozdul, vagy lenyomott gomb/billentyű)
 * leállítja. Az első 1 mp nem számít (az indító kattintás). 100 ms-os időzítő; FXDOS_LAUNCHER_TEST=1: nincs bemenetfigyelés. */
#define ID_TIMER 1
#define GRACE_TICKS 10
static const int AUTO_CHOICES[] = { 0, 3, 5, 10, 15, 20, 30, 60 };       /* másodperc, 0 = ki */
#define N_AUTO ((int)(sizeof AUTO_CHOICES / sizeof AUTO_CHOICES[0]))
static int g_auto_secs = 10, g_countdown, g_ticks, g_tick_in_sec;
static POINT g_base_pos;

static int user_input(void)
{
    POINT p;
    if (GetCursorPos(&p) && (abs(p.x - g_base_pos.x) > 4 || abs(p.y - g_base_pos.y) > 4)) return 1;
    for (int vk = 1; vk < 255; vk++) if (GetAsyncKeyState(vk) & 0x8000) return 1;
    return 0;
}

/* launcher.cfg (a beállítási mappában): az automatikus indítás ideje, autostart=N */
static void launcher_cfg_load(void)
{
    wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%lslauncher.cfg", g_pref_dir);
    FILE *f = _wfopen(p, L"r");
    if (!f) return;
    char line[128]; int v;
    while (fgets(line, sizeof line, f)) if (sscanf(line, "autostart=%d", &v) == 1 && v >= 0 && v <= 600) g_auto_secs = v;
    fclose(f);
}

static void launcher_cfg_save(void)
{
    wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%lslauncher.cfg", g_pref_dir);
    FILE *f = _wfopen(p, L"w");
    if (!f) return;
    fprintf(f, "autostart=%d\n", g_auto_secs);
    fclose(f);
}

static HWND C(int id) { return GetDlgItem(g_wnd, id); }
static void set_check(int id, int v) { SendMessageW(C(id), BM_SETCHECK, v ? BST_CHECKED : BST_UNCHECKED, 0); }
static int  get_check(int id) { return SendMessageW(C(id), BM_GETCHECK, 0, 0) == BST_CHECKED; }

static HWND mk(const wchar_t *cls, const wchar_t *txt, DWORD style, int x, int y, int w, int h, int id)
{
    HWND h2 = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style, x, y, w, h, g_wnd, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    if (g_font) SendMessageW(h2, WM_SETFONT, (WPARAM)g_font, TRUE);
    return h2;
}
static void label(const wchar_t *t, int x, int y, int w) { mk(L"STATIC", t, SS_LEFT, x, y + 3, w, 20, 0); }
static void check(const wchar_t *t, int x, int y, int w, int id) { mk(L"BUTTON", t, BS_AUTOCHECKBOX | WS_TABSTOP, x, y, w, 22, id); }
/* names: a feliratok (NULL: a szám); nnames: hány felirat van (a többi elem a száma) */
static HWND combo(int x, int y, int w, int id, int lo, int hi, const wchar_t *const *names, int nnames)
{
    HWND c = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, x, y, w, 200, id);
    for (int v = lo; v <= hi; v++) {
        wchar_t b[64];
        if (names && v - lo < nnames) wcscpy(b, names[v - lo]);
        else swprintf(b, 64, L"%d", v);
        int i = (int)SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)b);
        SendMessageW(c, CB_SETITEMDATA, i, v);
    }
    return c;
}
static void combo_set(int id, int v)
{
    HWND c = C(id);
    int n = (int)SendMessageW(c, CB_GETCOUNT, 0, 0);
    for (int i = 0; i < n; i++) if ((int)SendMessageW(c, CB_GETITEMDATA, i, 0) == v) { SendMessageW(c, CB_SETCURSEL, i, 0); return; }
    SendMessageW(c, CB_SETCURSEL, 0, 0);
}
static int combo_get(int id) { HWND c = C(id); int i = (int)SendMessageW(c, CB_GETCURSEL, 0, 0); return i < 0 ? 0 : (int)SendMessageW(c, CB_GETITEMDATA, i, 0); }

static const wchar_t *SPEED_NAMES[4] = { L"0 (*: slowest)", L"1 (**)", L"2 (***)", L"3 (****: fastest)" };
static const wchar_t *LEVEL_NAMES[8] = { L"0 (easiest)", L"1", L"2", L"3", L"4", L"5", L"6", L"7 (hardest)" };

static void slider_label(int v, int labid)
{
    wchar_t b[16]; swprintf(b, 16, L"%d", v); SetWindowTextW(C(labid), b);
}

static void ui_from_cfg(void)
{
    set_check(ID_FULL, cget("fullscreen"));
    set_check(ID_VSYNC, cget("vsync"));
    set_check(ID_WIDE, cget("wide_screen"));
    set_check(ID_WIDEFILL, cget("wide_fill"));
    set_check(ID_BANKMATCH, cget("bank_match"));
    set_check(ID_BANKTEX, cget("bank_tex"));
    set_check(ID_TEXDUMP, cget("tex_dump"));
    set_check(ID_TEXHD, cget("tex_hd"));
    set_check(ID_BOSS, cget("boss_playable"));
    set_check(ID_PLANETSW, cget("planet_software"));
    set_check(ID_AUTOSAVE, cget("autosave_stats"));
    set_check(ID_MDL1, cget("model_detail1"));
    set_check(ID_MDL2, cget("model_detail2"));
    set_check(ID_RINGOUTS, cget("ringouts"));
    set_check(ID_RINGGUARD, cget("ring_guard"));
    set_check(ID_RUMBLE, cget("rumble"));
    set_check(ID_CHALLENGER, cget("challenger"));
    set_check(ID_QUICK, cget("quick_continue"));
    SendMessageW(C(ID_MUSIC), TBM_SETPOS, TRUE, cget("music"));
    SendMessageW(C(ID_SFX), TBM_SETPOS, TRUE, cget("sfx"));
    slider_label(cget("music"), ID_MUSICV);
    slider_label(cget("sfx"), ID_SFXV);
    combo_set(ID_DIFF, cget("difficulty"));
    combo_set(ID_SPEED, cget("speed"));
    combo_set(ID_HC1, cget("handicap1"));
    combo_set(ID_HC2, cget("handicap2"));
}

static void cfg_from_ui(void)
{
    kv_set("fullscreen", get_check(ID_FULL));
    kv_set("vsync", get_check(ID_VSYNC));
    kv_set("wide_screen", get_check(ID_WIDE));
    kv_set("wide_fill", get_check(ID_WIDEFILL));
    kv_set("bank_match", get_check(ID_BANKMATCH));
    kv_set("bank_tex", get_check(ID_BANKTEX));
    kv_set("tex_dump", get_check(ID_TEXDUMP));
    kv_set("tex_hd", get_check(ID_TEXHD));
    kv_set("boss_playable", get_check(ID_BOSS));
    kv_set("planet_software", get_check(ID_PLANETSW));
    kv_set("autosave_stats", get_check(ID_AUTOSAVE));
    kv_set("model_detail1", get_check(ID_MDL1));
    kv_set("model_detail2", get_check(ID_MDL2));
    kv_set("ringouts", get_check(ID_RINGOUTS));
    kv_set("ring_guard", get_check(ID_RINGGUARD));
    kv_set("rumble", get_check(ID_RUMBLE));
    kv_set("challenger", get_check(ID_CHALLENGER));
    kv_set("quick_continue", get_check(ID_QUICK));
    kv_set("music", (int)SendMessageW(C(ID_MUSIC), TBM_GETPOS, 0, 0));
    kv_set("sfx", (int)SendMessageW(C(ID_SFX), TBM_GETPOS, 0, 0));
    kv_set("difficulty", combo_get(ID_DIFF));
    kv_set("speed", combo_get(ID_SPEED));
    kv_set("handicap1", combo_get(ID_HC1));
    kv_set("handicap2", combo_get(ID_HC2));
}

static void set_status(const wchar_t *t) { SetWindowTextW(C(ID_STATUS), t); }

static int file_exists(const wchar_t *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

static void update_gameinfo(void)
{
    wchar_t exe[MAX_PATH], fexe[MAX_PATH], fdir[MAX_PATH], msg[512];
    swprintf(exe, MAX_PATH, L"%lsfxfighter.exe", g_exe_dir);
    swprintf(fexe, MAX_PATH, L"%lsFIGHT.EXE", g_exe_dir);
    swprintf(fdir, MAX_PATH, L"%lsFIGHT", g_exe_dir);
    int ok_exe = file_exists(exe);
    int ok_data = file_exists(fexe) && (GetFileAttributesW(fdir) & FILE_ATTRIBUTE_DIRECTORY);
    if (ok_exe && ok_data) wcscpy(msg, L"Game found. The launcher is next to it.");
    else wcscpy(msg, L"Game files missing: fxfighter.exe, FIGHT.EXE, FIGHT\\");
    SetWindowTextW(C(ID_GAMEINFO), msg);
    EnableWindow(C(ID_PLAY), ok_exe && ok_data);
}

static int do_save(int quiet)
{
    cfg_from_ui();
    if (!cfg_save()) { MessageBoxW(g_wnd, L"The settings file could not be written.", L"FX Fighter DOS", MB_ICONERROR); return 0; }
    if (!quiet) set_status(L"Settings saved.");
    return 1;
}

static void do_play(void)
{
    if (!do_save(1)) return;
    wchar_t exe[MAX_PATH], cmd[MAX_PATH + 8];
    swprintf(exe, MAX_PATH, L"%lsfxfighter.exe", g_exe_dir);
    swprintf(cmd, MAX_PATH + 8, L"\"%ls\"", exe);
    STARTUPINFOW si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, g_exe_dir, &si, &pi)) {
        MessageBoxW(g_wnd, L"The game could not be started.", L"FX Fighter DOS", MB_ICONERROR);
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    AllowSetForegroundWindow(pi.dwProcessId);
    DestroyWindow(g_wnd);
}

static void do_reset(void)
{
    if (MessageBoxW(g_wnd, L"Reset the settings shown here to the defaults?\n(Nothing is written until you press Save or Play.)",
                    L"FX Fighter DOS", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    for (int i = 0; i < NDEF; i++) kv_set(DEFAULTS[i].k, DEFAULTS[i].v);
    ui_from_cfg();
    set_status(L"Defaults restored (not saved yet).");
}

static void build_ui(void)
{
    int y = 10;
    mk(L"BUTTON", L"Display", BS_GROUPBOX, 10, y, 250, 110, 0);
    check(L"Fullscreen", 22, y + 22, 230, ID_FULL);
    check(L"Vertical sync (VSync)", 22, y + 46, 230, ID_VSYNC);
    check(L"SCREEN WIDE (F6)", 22, y + 70, 230, ID_WIDE);

    mk(L"BUTTON", L"Sound", BS_GROUPBOX, 270, y, 250, 110, 0);
    label(L"Music", 282, y + 22, 60);
    mk(L"msctls_trackbar32", L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 340, y + 20, 140, 26, ID_MUSIC);
    SendMessageW(C(ID_MUSIC), TBM_SETRANGE, TRUE, MAKELONG(0, 10));
    mk(L"STATIC", L"", SS_RIGHT, 486, y + 23, 24, 20, ID_MUSICV);
    label(L"Sound effects", 282, y + 56, 90);
    mk(L"msctls_trackbar32", L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 370, y + 54, 110, 26, ID_SFX);
    SendMessageW(C(ID_SFX), TBM_SETRANGE, TRUE, MAKELONG(0, 10));
    mk(L"STATIC", L"", SS_RIGHT, 486, y + 57, 24, 20, ID_SFXV);
    label(L"Auto-start", 282, y + 84, 80);
    {
        HWND c = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 370, y + 82, 110, 200, ID_AUTO);
        for (int i = 0; i < N_AUTO; i++) {
            wchar_t b[32];
            if (AUTO_CHOICES[i]) swprintf(b, 32, L"%d s", AUTO_CHOICES[i]); else wcscpy(b, L"Off");
            int k = (int)SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)b);
            SendMessageW(c, CB_SETITEMDATA, k, AUTO_CHOICES[i]);
        }
    }

    y = 130;
    mk(L"BUTTON", L"Fight", BS_GROUPBOX, 10, y, 510, 170, 0);
    label(L"CPU level:", 22, y + 22, 135);
    combo(165, y + 20, 110, ID_DIFF, 0, 7, LEVEL_NAMES, 8);
    label(L"Game speed:", 22, y + 50, 135);
    combo(165, y + 48, 110, ID_SPEED, 0, 3, SPEED_NAMES, 4);
    label(L"Handicap P1:", 22, y + 78, 135);
    combo(165, y + 76, 60, ID_HC1, 1, 8, NULL, 0);
    label(L"Handicap P2:", 22, y + 106, 135);
    combo(165, y + 104, 60, ID_HC2, 1, 8, NULL, 0);
    check(L"Flat colours match skin (F8)", 22, y + 140, 240, ID_BANKMATCH);
    check(L"Generated skin texture (F9)", 280, y + 140, 230, ID_BANKTEX);
    check(L"Win by ring-out", 280, y + 22, 230, ID_RINGOUTS);
    check(L"Ring guard (stay on ring)", 280, y + 46, 230, ID_RINGGUARD);
    check(L"Controller rumble", 280, y + 70, 230, ID_RUMBLE);
    check(L"Challenger (CPU)", 280, y + 94, 230, ID_CHALLENGER);
    check(L"Quick continue", 280, y + 118, 230, ID_QUICK);

    y = 310;
    mk(L"BUTTON", L"Other", BS_GROUPBOX, 10, y, 510, 152, 0);
    check(L"Auto-save statistics", 22, y + 22, 240, ID_AUTOSAVE);
    check(L"WIDE: fill window, no bars (F7)", 280, y + 22, 230, ID_WIDEFILL);
    check(L"Detailed model: P1", 22, y + 44, 240, ID_MDL1);
    check(L"Detailed model: P2", 280, y + 44, 230, ID_MDL2);
    check(L"Skin + replacements (textures\\)", 22, y + 66, 240, ID_TEXHD);
    check(L"Export textures (textures_dump\\)", 280, y + 66, 230, ID_TEXDUMP);
    check(L"Playable boss (hold Up when choosing)", 22, y + 90, 480, ID_BOSS);
    check(L"Planets in software, original look (slower, pixelated)", 22, y + 114, 480, ID_PLANETSW);

    mk(L"STATIC", L"", SS_LEFT, 10, 472, 510, 20, ID_GAMEINFO);
    mk(L"STATIC", L"", SS_LEFT, 10, 496, 510, 20, ID_STATUS);
    mk(L"BUTTON", L"Save", BS_PUSHBUTTON | WS_TABSTOP, 10, 524, 110, 28, ID_SAVE);
    mk(L"BUTTON", L"Defaults", BS_PUSHBUTTON | WS_TABSTOP, 130, 524, 110, 28, ID_RESET);
    mk(L"BUTTON", L"Play", BS_DEFPUSHBUTTON | WS_TABSTOP, 330, 524, 110, 28, ID_PLAY);
    mk(L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, 450, 524, 70, 28, ID_CLOSE);
}

static void show_countdown(void)
{
    wchar_t t[32];
    if (g_countdown > 0) swprintf(t, 32, L"Play (%d)", g_countdown); else wcscpy(t, L"Play");
    SetWindowTextW(C(ID_PLAY), t);
}

static void stop_countdown(void)
{
    if (g_countdown > 0) { g_countdown = 0; KillTimer(g_wnd, ID_TIMER); show_countdown(); }
}

static LRESULT CALLBACK wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_TIMER:                                  /* 100 ms-onként */
        if (w == ID_TIMER && g_countdown > 0) {
            if (g_ticks < GRACE_TICKS) { g_ticks++; GetCursorPos(&g_base_pos); return 0; }
            if (!getenv("FXDOS_LAUNCHER_TEST") && user_input()) { stop_countdown(); return 0; }
            if (++g_tick_in_sec >= 10) {
                g_tick_in_sec = 0;
                if (--g_countdown == 0) { KillTimer(h, ID_TIMER); show_countdown(); do_play(); return 0; }
                show_countdown();
            }
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(w) == ID_AUTO && HIWORD(w) == CBN_SELCHANGE) {
            int i = (int)SendMessageW(C(ID_AUTO), CB_GETCURSEL, 0, 0);
            if (i >= 0) g_auto_secs = (int)SendMessageW(C(ID_AUTO), CB_GETITEMDATA, i, 0);
            launcher_cfg_save();
            return 0;
        }
        switch (LOWORD(w)) {
        case ID_SAVE: do_save(0); update_gameinfo(); break;
        case ID_PLAY: do_play(); break;
        case ID_RESET: do_reset(); break;
        case ID_CLOSE: DestroyWindow(h); break;
        }
        return 0;
    case WM_HSCROLL:
        if ((HWND)l == C(ID_MUSIC)) slider_label((int)SendMessageW(C(ID_MUSIC), TBM_GETPOS, 0, 0), ID_MUSICV);
        if ((HWND)l == C(ID_SFX)) slider_label((int)SendMessageW(C(ID_SFX), TBM_GETPOS, 0, 0), ID_SFXV);
        return 0;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* ---------------------------------------------------------------------------------------------- */
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, PWSTR cmd, int show)
{
    (void)hp; (void)show;
    INITCOMMONCONTROLSEX ic = { sizeof ic, ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&ic);

    GetModuleFileNameW(NULL, g_exe_dir, MAX_PATH);
    wchar_t *sl = wcsrchr(g_exe_dir, L'\\');
    if (sl) sl[1] = 0;

    pref_init();
    cfg_load();
    launcher_cfg_load();
    g_check_only = cmd && wcsstr(cmd, L"--check");
    if (g_check_only) return cfg_save() ? 0 : 1;      /* a beolvasott és visszaírt fájl próba */

    WNDCLASSW wc; memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wnd_proc; wc.hInstance = hi; wc.lpszClassName = L"FXFighterDOSLauncher";
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassW(&wc);

    g_font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    RECT r = { 0, 0, 530, 562 };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW & ~(WS_MAXIMIZEBOX | WS_THICKFRAME), FALSE);
    g_wnd = CreateWindowExW(0, wc.lpszClassName, L"FX Fighter DOS launcher", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2, (GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) / 2,
                            r.right - r.left, r.bottom - r.top, NULL, NULL, hi, NULL);
    build_ui();
    ui_from_cfg();
    update_gameinfo();
    set_status(L"");
    {   /* az automatikus indítás ideje a legördülőben; visszaszámlálás csak akkor, ha a játék indítható */
        int k = 0, n = (int)SendMessageW(C(ID_AUTO), CB_GETCOUNT, 0, 0);
        for (int i = 0; i < n; i++) if ((int)SendMessageW(C(ID_AUTO), CB_GETITEMDATA, i, 0) == g_auto_secs) k = i;
        SendMessageW(C(ID_AUTO), CB_SETCURSEL, k, 0);
        g_countdown = IsWindowEnabled(C(ID_PLAY)) ? g_auto_secs : 0;
    }
    GetCursorPos(&g_base_pos);
    show_countdown();
    if (g_countdown > 0) SetTimer(g_wnd, ID_TIMER, 100, NULL);
    ShowWindow(g_wnd, SW_SHOW);
    UpdateWindow(g_wnd);
    {   /* előtérbe kerül akkor is, ha egy másik program indította */
        keybd_event(VK_MENU, 0, 0, 0);
        keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        SetWindowPos(g_wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        SetWindowPos(g_wnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        SetForegroundWindow(g_wnd);
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(g_wnd, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    if (g_font) DeleteObject(g_font);
    return 0;
}
