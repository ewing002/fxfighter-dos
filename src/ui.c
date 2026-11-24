/*
 * FX Fighter Turbo - open reimplementation
 * 2D sprites (see ui.h).
 */
#include <SDL.h>
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *BOUT_NAMES[] = {
    "fight", "ko", "round", "rndnumbr", "ringout", "timeover", "winner", "youwin", "youlose",
    "suddeath", "draw", "timer", "panel", "pan_cpu", "gameover", "pause",
    "pan_pl1", "pan_pl2", "pan_pl3", "pan_pl4", "pan_pl5", "pan_pl6", "pan_pl7", "pan_pl8", "pan_cr1", "pan_cr2", "pan_cr3", "pan_cr4", "pan_cr5", "pan_cr6",
    "pan_cr7", "pan_cr8", "pan_cr9", "pan_cr10", "pan_cr11", "pan_cr12" };
#define NBOUT (int)(sizeof BOUT_NAMES / sizeof *BOUT_NAMES)
static Sprite g_bout[NBOUT];
/* continue screen images (continue.c): raw .cmp, sizes fixed in the code; banner and champ use the
 * red indices 0 / 1 as background (key -2), the doors are opaque */
static const struct { const char *n; int w, h, key; } CMP_IMG[] = {
    { "doorl", 160, 240, -1 }, { "doorr", 160, 240, -1 }, { "p1cont", 192, 50, -2 }, { "p2cont", 192, 50, -2 },
    { "champ", 80, 32, -2 } };
#define NCMP (int)(sizeof CMP_IMG / sizeof *CMP_IMG)
static Sprite g_cmp[NCMP];
static float  g_ox, g_oy, g_sc;

static int pot(int v) { int p = 1; while (p < v) p <<= 1; return p; }

/* indexed image -> texture (padded to power of two, nearest filtering for crisp pixel art).
 * key >= 0: that palette index is transparent. flip: image stored bottom-up. */
static Sprite make_sprite(const uint8_t *px, int w, int h, int stride, const Rgb *pal, int key, int flip)
{
    Sprite s; memset(&s, 0, sizeof s);
    if (!px || w <= 0 || h <= 0) return s;
    int tw = pot(w), th = pot(h);
    uint8_t *rgba = calloc((size_t)tw * th, 4);
    for (int y = 0; y < h; y++) {
        const uint8_t *row = px + (size_t)(flip ? h - 1 - y : y) * stride;
        for (int x = 0; x < w; x++) {
            uint8_t v = row[x];
            uint8_t *o = rgba + ((size_t)y * tw + x) * 4;
            o[0] = pal[v].r; o[1] = pal[v].g; o[2] = pal[v].b; o[3] = ((key >= 0 && v == key) || (key == -2 && v <= 1)) ? 0 : 255;
        }
    }
    glGenTextures(1, &s.tex);
    glBindTexture(GL_TEXTURE_2D, s.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    free(rgba);
    s.w = w; s.h = h; s.u1 = (float)w / (float)tw; s.v1 = (float)h / (float)th; s.ok = 1;
    return s;
}

void ui_load_bout(const Pac *pac, const Rgb *pal)
{
    for (int i = 0; i < NBOUT; i++) {
        if (g_bout[i].ok) glDeleteTextures(1, &g_bout[i].tex);
        memset(&g_bout[i], 0, sizeof g_bout[i]);
        char path[64]; size_t sz; Pixmap pm;
        snprintf(path, sizeof path, "fight/boutgfx/%s.pix", BOUT_NAMES[i]);
        const uint8_t *d = pac_get(pac, path, &sz);
        if (d && pix_load_all(d, sz, &pm, 1) == 1) {
            g_bout[i] = make_sprite(pm.pixels, pm.width, pm.height, pm.row_bytes, pal, pm.pixels[0], 0);
            pix_free(&pm);
        }
    }
    for (int i = 0; i < NCMP; i++) {
        if (g_cmp[i].ok) glDeleteTextures(1, &g_cmp[i].tex);
        memset(&g_cmp[i], 0, sizeof g_cmp[i]);
        char path[64]; size_t sz, usz;
        snprintf(path, sizeof path, "fight/boutgfx/%s.cmp", CMP_IMG[i].n);
        const uint8_t *d = pac_get(pac, path, &sz);
        uint8_t *px = d ? cmp_decode(d, sz, &usz) : NULL;
        if (px && usz >= (size_t)CMP_IMG[i].w * CMP_IMG[i].h)
            g_cmp[i] = make_sprite(px, CMP_IMG[i].w, CMP_IMG[i].h, CMP_IMG[i].w, pal, CMP_IMG[i].key, 0);
        free(px);
    }
}

const Sprite *ui_bout(const char *name)
{
    for (int i = 0; i < NBOUT; i++) if (!strcmp(BOUT_NAMES[i], name)) return g_bout[i].ok ? &g_bout[i] : NULL;
    for (int i = 0; i < NCMP; i++) if (!strcmp(CMP_IMG[i].n, name)) return g_cmp[i].ok ? &g_cmp[i] : NULL;
    return NULL;
}

/* ------------------------------------------------------------------ */
void ui_begin(int w, int h)
{
    g_sc = (float)h / 480.0f;
    if (640.0f * g_sc > (float)w) g_sc = (float)w / 640.0f;
    g_ox = ((float)w - 640.0f * g_sc) * 0.5f;
    g_oy = ((float)h - 480.0f * g_sc) * 0.5f;
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0, w, h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);  glPushMatrix(); glLoadIdentity();
    glTranslatef(g_ox, g_oy, 0); glScalef(g_sc, g_sc, 1);
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING); glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void ui_end(void)
{
    glDisable(GL_BLEND); glDisable(GL_TEXTURE_2D); glEnable(GL_DEPTH_TEST);
    glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix(); glMatrixMode(GL_MODELVIEW);
}

static void quad(const Sprite *s, float u0, float u1, float x, float y, float w, float h, float a)
{
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, s->tex);
    glColor4f(1, 1, 1, a);
    glBegin(GL_QUADS);
    glTexCoord2f(u0, 0);     glVertex2f(x, y);
    glTexCoord2f(u1, 0);     glVertex2f(x + w, y);
    glTexCoord2f(u1, s->v1); glVertex2f(x + w, y + h);
    glTexCoord2f(u0, s->v1); glVertex2f(x, y + h);
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

void ui_draw(const Sprite *s, float x, float y, float sc, float a)
{
    if (s && s->ok) quad(s, 0, s->u1, x, y, (float)s->w * sc, (float)s->h * sc, a);
}

void ui_draw_c(const Sprite *s, float cx, float cy, float sc, float a)
{
    if (s && s->ok) ui_draw(s, cx - (float)s->w * sc * 0.5f, cy - (float)s->h * sc * 0.5f, sc, a);
}

void ui_draw_part(const Sprite *s, int sx0, int sx1, float x, float y, float sc, float a)
{
    if (!s || !s->ok || sx1 <= sx0) return;
    float tw = (float)s->w / s->u1;
    quad(s, (float)sx0 / tw, (float)sx1 / tw, x, y, (float)(sx1 - sx0) * sc, (float)s->h * sc, a);
}

void ui_rect(float x0, float y0, float x1, float y1, float r, float g, float b, float a)
{
    glDisable(GL_TEXTURE_2D);
    glColor4f(r, g, b, a);
    glBegin(GL_QUADS);
    glVertex2f(x0, y0); glVertex2f(x1, y0); glVertex2f(x1, y1); glVertex2f(x0, y1);
    glEnd();
}

/* glyph columns measured from the sprites (empty columns between digits) */
int ui_timer_digit_x(int d, int *x0, int *x1)
{
    static const int c[11][2] = { {0,23},{26,39},{48,71},{72,95},{96,119},{120,143},{144,166},{168,191},{192,214},{216,238},{240,264} };
    if (d < 0 || d > 10) return 0;
    *x0 = c[d][0]; *x1 = c[d][1]; return 1;
}

int ui_round_digit_x(int d, int *x0, int *x1)
{
    static const int c[10][2] = { {0,26},{30,44},{50,76},{77,103},{104,130},{131,157},{158,184},{185,211},{212,238},{239,265} };
    if (d < 0 || d > 9) return 0;
    *x0 = c[d][0]; *x1 = c[d][1]; return 1;
}

/* ------------------------------------------------------------------ */
/* DOS: boutgfx/<név>.cmp. A méreteket a FIGHT.EXE rajzoló hívásai adják (0x13a48(cél, forrás, szélesség, sorhossz,
 * magasság), a cél a 320 széles képernyő); a kirajzoló a 0 értékű pixeleket kihagyja (a kicsomagoló -1-et von le). */
static const struct { const char *n; int w, h; } DOS_IMG[] = {
    { "panel", 268, 44 },    { "continue", 174, 24 }, { "draw", 172, 46 },  { "fight", 180, 46 },
    { "ringout", 252, 40 },  { "round", 130, 28 },    { "suddeath", 180, 64 }, { "timeover", 230, 32 },
    { "youlose", 226, 32 },  { "youwin", 194, 32 },   { "winner", 188, 36 }, { "timer", 264, 24 },
    { "ko", 138, 44 },       { "rndnumbr", 284, 52 }, { "combo", 79, 34 },   { "pause", 192, 32 } };
#define NDOS (int)(sizeof DOS_IMG / sizeof *DOS_IMG)
static Sprite g_dos[NDOS];
static float  g_dsx, g_dsy;

void ui_load_bout_dos(const Pac *pac, const Rgb *pal)
{
    for (int i = 0; i < NDOS; i++) {
        if (g_dos[i].ok) glDeleteTextures(1, &g_dos[i].tex);
        memset(&g_dos[i], 0, sizeof g_dos[i]);
        char path[64]; size_t sz, usz;
        snprintf(path, sizeof path, "fight/boutgfx/%s.cmp", DOS_IMG[i].n);
        const uint8_t *d = pac_get(pac, path, &sz);
        uint8_t *px = d ? cmp_decode(d, sz, &usz) : NULL;
        int h = DOS_IMG[i].h;
        if (px && usz < (size_t)DOS_IMG[i].w * h) h = (int)(usz / (size_t)DOS_IMG[i].w);
        if (px && h > 0) g_dos[i] = make_sprite(px, DOS_IMG[i].w, h, DOS_IMG[i].w, pal, 0, 0);
        free(px);
    }
}

const Sprite *ui_dos(const char *name)
{
    for (int i = 0; i < NDOS; i++) if (!strcmp(DOS_IMG[i].n, name)) return g_dos[i].ok ? &g_dos[i] : NULL;
    return NULL;
}

void ui_begin_dos(int w, int h)
{
    ui_begin(w, h);                 /* 640x480 virtuális, 4:3 doboz */
    g_dsx = 2.0f; g_dsy = 2.4f;     /* 320x200 -> 640x480 */
    glScalef(g_dsx, g_dsy, 1);
}

void ui_draw_sub(const Sprite *s, int sx, int sy, int sw, int sh, float x, float y)
{
    if (!s || !s->ok || sw <= 0 || sh <= 0) return;
    float tw = (float)s->w / s->u1, th = (float)s->h / s->v1;
    float u0 = (float)sx / tw, u1 = (float)(sx + sw) / tw, v0 = (float)sy / th, v1 = (float)(sy + sh) / th;
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, s->tex);
    glColor4f(1, 1, 1, 1);
    glBegin(GL_QUADS);
    glTexCoord2f(u0, v0); glVertex2f(x, y);
    glTexCoord2f(u1, v0); glVertex2f(x + (float)sw, y);
    glTexCoord2f(u1, v1); glVertex2f(x + (float)sw, y + (float)sh);
    glTexCoord2f(u0, v1); glVertex2f(x, y + (float)sh);
    glEnd();
    glDisable(GL_TEXTURE_2D);
}
