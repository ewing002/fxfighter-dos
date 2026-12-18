/* lui: the launcher window shared by all the ports. Custom drawn on plain Win32 / GDI, no libraries; SDL2.dll is used, when it
 * is next to the exe, to read the controller. The game supplies its texts, pictures, accent colour and settings (lui_app);
 * every setting is kept in an ini file as soon as it is changed. All texts are looked up in the language file when drawn (lang.h).
 * Mouse, keyboard (arrows, Enter, Tab) and controller (d-pad, A, LB / RB, Start = Play) all work. */
#pragma once
#include <windows.h>

typedef enum { LUI_TOGGLE, LUI_SEG, LUI_DROP, LUI_SLIDER, LUI_KEY, LUI_PAD, LUI_BUTTON, LUI_NOTE } lui_type;

typedef struct {
    lui_type type;
    const char *label, *help;           /* help: one line at the bottom of the panel */
    const char *key;                    /* ini key */
    int def;                            /* default value (with get / set: the default index) */
    const char *const *names;           /* SEG, DROP: the choices ... */
    const int *values;                  /* ... and what is stored for them (NULL: 0, 1, 2 ...) */
    int n;
    int min, max, step;                 /* SLIDER; TOGGLE: max = the value stored for "on" if it is not 1 */
    const char *unit;
    const char *sdef;                   /* KEY, PAD: default (SDL names; PAD: comma separated) */
    int group;                          /* PAD: a button is used only once within a group */
    int half;                           /* two such items in a row share a line */
    int (*enabled)(void);
    void (*action)(void);               /* BUTTON: pressed */
    int (*get)(void);                   /* SEG, DROP: own storage (index of the choice) */
    void (*set)(int index);
    const char *(*text)(void);          /* NOTE: changing text instead of label */
} lui_item;

typedef struct { const char *name; const lui_item *items; int n; } lui_page;

typedef struct {
    const char *title, *subtitle;
    COLORREF accent;
    const char *ini, *section;
    const char *scene;                  /* background picture (.bmp), or NULL / missing: a plain drawn one */
    RECT scene_crop;                    /* part of it to show; all 0 = everything */
    const char *logo;                   /* picture over the menu (.bmp), black is see-through; missing: the title as text */
    RECT logo_crop;
    const lui_page *pages;
    int npages, first_page;
    int (*ready)(void);                 /* can the game be started? */
    const char *(*status)(void);        /* text left of Play */
    void (*play)(void);                 /* start it; the window is closed by lui_close() */
    void (*timer)(void);                /* every half second, or NULL */
    const char *version;                /* small text at the bottom left (the version), or NULL */
    const char *test_env;               /* environment variable: input does not stop the countdown; <env>_SHOT=page:file.bmp draws a page and quits */
} lui_app;

void lui_use(const lui_app *app);       /* first: the settings functions work from here on */
int lui_run(void);
int lui_ask(const char *text, UINT flags);                      /* message box; the text is translated */
int lui_template(const char *file, const char *const *more, int nmore);    /* writes every text of the tables for translators */
int lui_get(const char *key, int def);
void lui_set(const char *key, int v);
void lui_get_str(const char *key, const char *def, char *out, int size);
void lui_set_str(const char *key, const char *v);
void lui_reset(void);                   /* every setting back to its default */
void lui_redraw(void);
void lui_stop_countdown(void);
void lui_show_page(int page);
void lui_close(void);
HWND lui_window(void);
const char *lui_pad_name(void);         /* the controller in use, "" = none */
