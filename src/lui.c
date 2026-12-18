/* See lui.h. */
#define WIN32_LEAN_AND_MEAN
#include "lui.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

#pragma GCC optimize("no-strict-aliasing")          /* GetProcAddress results are stored through FARPROC pointers */
#define W 980
#define H 620
#define NAV_W 232
#define PX (NAV_W + 12)         /* the settings panel */
#define PY 52
#define PW (W - PX - 24)
#define PH (H - PY - 96)
#define ROW 44
#define LIST 9                  /* lines of an open list */

static const lui_app *A;
static HWND wnd;
static float S = 1;             /* window pixels per unit */
static int bw, bh;              /* the window in pixels */
static uint32_t *bits, *back, *glass;      /* what is shown; background; blurred background */
static HDC mem;
static HBITMAP dib;
static int page, focus = -1, hover_kind, hover_i = -1;   /* focus: item index, -1 = Play */
static int closing;

/* ------------------------------------------------------------------ settings */
int lui_get(const char *k, int def) { return (int)GetPrivateProfileIntA(A->section, k, def, A->ini); }
void lui_set(const char *k, int v) { char b[16]; snprintf(b, sizeof b, "%d", v); WritePrivateProfileStringA(A->section, k, b, A->ini); }
void lui_get_str(const char *k, const char *def, char *out, int n) { GetPrivateProfileStringA(A->section, k, def, out, n, A->ini); }
void lui_set_str(const char *k, const char *v) { WritePrivateProfileStringA(A->section, k, v, A->ini); }

static int enabled(const lui_item *it) { return it->type != LUI_NOTE && (!it->enabled || it->enabled()); }
static int choice(const lui_item *it)
{
    if (it->get) return it->get();
    int v = lui_get(it->key, it->def), d = 0;
    for (int i = 0; i < it->n; i++) {
        int x = it->values ? it->values[i] : i;
        if (x == v) return i;
        if (x == it->def) d = i;
    }
    return d;
}
static void choose(const lui_item *it, int i)
{
    if (i < 0 || i >= it->n) return;
    if (it->set) it->set(i); else lui_set(it->key, it->values ? it->values[i] : i);
}
static int slider(const lui_item *it) { int v = lui_get(it->key, it->def); return v < it->min ? it->min : v > it->max ? it->max : v; }
static void slide(const lui_item *it, int v)
{
    v = it->min + (v - it->min + it->step / 2) / it->step * it->step;
    lui_set(it->key, v < it->min ? it->min : v > it->max ? it->max : v);
}
void lui_reset(void)
{
    for (int p = 0; p < A->npages; p++)
        for (int i = 0; i < A->pages[p].n; i++) {
            const lui_item *it = &A->pages[p].items[i];
            if (it->set) it->set(it->def);
            else if (it->key && (it->type == LUI_KEY || it->type == LUI_PAD)) lui_set_str(it->key, it->sdef ? it->sdef : "");
            else if (it->key) lui_set(it->key, it->def);
        }
    lui_redraw();
}

/* ------------------------------------------------------------------ drawing: shapes are blended here, text is GDI's */
#define INK RGB(236, 238, 245)
#define DIM RGB(176, 181, 200)
#define FAINT RGB(112, 116, 136)
#define GREY RGB(90, 94, 112)
#define WHITE RGB(255, 255, 255)
#define ON_ACCENT RGB(24, 16, 8)

static void dot(uint32_t *p, COLORREF c, int a)
{
    uint32_t d = *p;
    int r = d >> 16 & 255, g = d >> 8 & 255, b = d & 255;
    r += (GetRValue(c) - r) * a / 255; g += (GetGValue(c) - g) * a / 255; b += (GetBValue(c) - b) * a / 255;
    *p = (uint32_t)(r << 16 | g << 8 | b);
}

/* a rounded rectangle with smooth edges; line > 0: only its outline, that wide */
static void shape(float x, float y, float w, float h, float r, float line, COLORREF c, int alpha)
{
    GdiFlush();
    x *= S; y *= S; w *= S; h *= S; r *= S; line *= S;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    float cx = x + w / 2, cy = y + h / 2, ex = w / 2 - r, ey = h / 2 - r;
    int x0 = (int)floorf(x), x1 = (int)ceilf(x + w), y0 = (int)floorf(y), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > bw) x1 = bw;
    if (y1 > bh) y1 = bh;
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) {
            float qx = fabsf(i + 0.5f - cx) - ex, qy = fabsf(j + 0.5f - cy) - ey;
            float ax = qx > 0 ? qx : 0, ay = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
            float d = sqrtf(ax * ax + ay * ay) + (in < 0 ? in : 0) - r;      /* distance to the edge, negative inside */
            float k = 0.5f - d;
            if (line > 0) { float k2 = d + line + 0.5f; if (k2 < k) k = k2; }
            if (k <= 0) continue;
            dot(&bits[j * bw + i], c, k >= 1 ? alpha : (int)(alpha * k));
        }
}
static void box(float x, float y, float w, float h, float r, COLORREF c, int a) { shape(x, y, w, h, r, 0, c, a); }

static void stroke(float x0, float y0, float x1, float y1, float w, COLORREF c, int alpha)
{
    GdiFlush();
    x0 *= S; y0 *= S; x1 *= S; y1 *= S; w *= S / 2;
    float dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
    for (int j = (int)(fminf(y0, y1) - w - 1); j <= fmaxf(y0, y1) + w + 1; j++)
        for (int i = (int)(fminf(x0, x1) - w - 1); i <= fmaxf(x0, x1) + w + 1; i++) {
            if (i < 0 || j < 0 || i >= bw || j >= bh) continue;
            float px = i + 0.5f - x0, py = j + 0.5f - y0, t = l2 > 0 ? (px * dx + py * dy) / l2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            float ex = px - t * dx, ey = py - t * dy, k = w + 0.5f - sqrtf(ex * ex + ey * ey);
            if (k > 0) dot(&bits[j * bw + i], c, k >= 1 ? alpha : (int)(alpha * k));
        }
}

static HFONT font(int size, int bold)
{
    static struct { int size, bold; HFONT f; } cache[12];
    for (int i = 0; i < 12; i++) {
        if (cache[i].f && cache[i].size == size && cache[i].bold == bold) return cache[i].f;
        if (!cache[i].f) {
            cache[i].size = size; cache[i].bold = bold;
            return cache[i].f = CreateFontA(-(int)(size * S + 0.5f), 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                            ANTIALIASED_QUALITY, 0, "Segoe UI");
        }
    }
    return cache[0].f;
}
/* translated and made UTF-16 (texts are UTF-8; Windows paths in them may not be) */
static const wchar_t *wide(const char *t)
{
    static wchar_t w[6000];
    t = T(t);
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, t, -1, w, 6000) && !MultiByteToWideChar(CP_ACP, 0, t, -1, w, 6000)) w[0] = 0;
    return w;
}
static int hidden;
int lui_ask(const char *t, UINT flags) { return hidden ? (fprintf(stderr, "launcher: %s\n", t), IDYES) : MessageBoxW(wnd, wide(t), L"", flags); }
static void text(const char *t, float x, float y, float w, float h, int size, int bold, COLORREF c, UINT how)
{
    RECT r = { (int)(x * S), (int)(y * S), (int)((x + w) * S), (int)((y + h) * S) };
    SelectObject(mem, font(size, bold));
    SetTextColor(mem, c);
    SetBkMode(mem, TRANSPARENT);
    DrawTextW(mem, wide(t), -1, &r, how | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
}
static float text_w(const char *t, int size, int bold)
{
    SIZE z;
    SelectObject(mem, font(size, bold));
    const wchar_t *w = wide(t);
    GetTextExtentPoint32W(mem, w, (int)wcslen(w), &z);
    return z.cx / S;
}

/* ------------------------------------------------------------------ the background */
typedef struct { uint32_t *px; int w, h; } image;
static image load_bmp(const char *file, RECT crop)
{
    image im = { 0 };
    HBITMAP b = file ? (HBITMAP)LoadImageA(NULL, file, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION) : NULL;
    if (!b) return im;
    BITMAP bm;
    GetObject(b, sizeof bm, &bm);
    if (crop.right <= crop.left) { crop.left = crop.top = 0; crop.right = bm.bmWidth; crop.bottom = bm.bmHeight; }
    im.w = crop.right - crop.left; im.h = crop.bottom - crop.top;
    uint32_t *all = malloc(4u * bm.bmWidth * bm.bmHeight);
    BITMAPINFO bi = { { sizeof bi.bmiHeader, bm.bmWidth, -bm.bmHeight, 1, 32, BI_RGB } };
    HDC dc = GetDC(NULL);
    if (all && GetDIBits(dc, b, 0, bm.bmHeight, all, &bi, DIB_RGB_COLORS)) {
        im.px = malloc(4u * im.w * im.h);
        for (int y = 0; im.px && y < im.h; y++)
            for (int x = 0; x < im.w; x++) {
                int sx = x + crop.left, sy = y + crop.top;
                im.px[y * im.w + x] = sx < bm.bmWidth && sy < bm.bmHeight ? all[sy * bm.bmWidth + sx] & 0xFFFFFF : 0;
            }
    }
    ReleaseDC(NULL, dc);
    free(all); DeleteObject(b);
    return im;
}
/* smooth sample (smoothstep weights: keeps some of the pixel look without hard blocks) */
static void sample(const image *im, float u, float v, float out[3])
{
    u -= 0.5f; v -= 0.5f;
    int x = (int)floorf(u), y = (int)floorf(v);
    float fx = u - x, fy = v - y;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    out[0] = out[1] = out[2] = 0;
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++) {
            int a = x + i, b = y + j;
            a = a < 0 ? 0 : a >= im->w ? im->w - 1 : a; b = b < 0 ? 0 : b >= im->h ? im->h - 1 : b;
            uint32_t p = im->px[b * im->w + a];
            float k = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
            out[0] += k * (p >> 16 & 255); out[1] += k * (p >> 8 & 255); out[2] += k * (p & 255);
        }
}
static void blur(uint32_t *p, int r)                /* box blur, both ways, twice: close to a Gauss blur */
{
    uint32_t *t = malloc(4u * (bw > bh ? bw : bh));
    if (!t) return;
    for (int pass = 0; pass < 4; pass++) {
        int across = pass & 1, n = across ? bh : bw, lines = across ? bw : bh, st = across ? bw : 1;
        for (int l = 0; l < lines; l++) {
            uint32_t *q = p + (across ? l : l * bw);
            int s[3] = { 0 }, d = 2 * r + 1;
#define AT(i) q[((i) < 0 ? 0 : (i) >= n ? n - 1 : (i)) * st]
            for (int i = -r; i <= r; i++) { uint32_t c = AT(i); s[0] += c >> 16 & 255; s[1] += c >> 8 & 255; s[2] += c & 255; }
            for (int i = 0; i < n; i++) {
                t[i] = (uint32_t)(s[0] / d) << 16 | (uint32_t)(s[1] / d) << 8 | (uint32_t)(s[2] / d);
                uint32_t a = AT(i - r), b = AT(i + r + 1);
                s[0] += (int)(b >> 16 & 255) - (int)(a >> 16 & 255); s[1] += (int)(b >> 8 & 255) - (int)(a >> 8 & 255); s[2] += (int)(b & 255) - (int)(a & 255);
            }
#undef AT
            for (int i = 0; i < n; i++) q[i * st] = t[i];
        }
    }
    free(t);
}
static uint32_t pack(float r, float g, float b) { return (uint32_t)(int)r << 16 | (uint32_t)(int)g << 8 | (uint32_t)(int)b; }
static int has_logo;
static void make_background(void)
{
    image sc = load_bmp(A->scene, A->scene_crop), lg = load_bmp(A->logo, A->logo_crop);
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            float c[3], fx = (float)x / bw, fy = (float)y / bh;
            if (sc.px) {                            /* cover the window, keep the aspect */
                float k = fmaxf((float)bw / sc.w, (float)bh / sc.h);
                sample(&sc, (x + 0.5f - bw / 2.0f) / k + sc.w / 2.0f, (y + 0.5f - bh / 2.0f) / k + sc.h / 2.0f, c);
            } else {
                float g = 1 - sqrtf((fx - 0.75f) * (fx - 0.75f) + (fy - 0.3f) * (fy - 0.3f));
                if (g < 0) g = 0;
                c[0] = 16 + g * GetRValue(A->accent) * 0.25f; c[1] = 18 + g * GetGValue(A->accent) * 0.25f; c[2] = 28 + g * GetBValue(A->accent) * 0.25f;
            }
            /* darker at the bottom (the Play bar) and a little at the top left (the logo) */
            float dark = 1 - 0.6f * fmaxf(0, (fy - 0.75f) / 0.25f) - 0.45f * fmaxf(0, 1 - fx * 3) * fmaxf(0, 1 - fy * 2.5f);
            back[y * bw + x] = pack(c[0] * dark, c[1] * dark, c[2] * dark);
        }
    memcpy(glass, back, 4u * bw * bh);
    blur(glass, (int)(9 * S));
    has_logo = lg.px != NULL;
    if (lg.px) {                                    /* the logo, above the menu */
        float k = fminf((NAV_W - 16) * S / lg.w, 132 * S / lg.h), w = lg.w * k, h = lg.h * k, x0 = (8 + (NAV_W - 16) / 2.0f) * S - w / 2, y0 = 16 * S;
        for (int y = (int)y0; y < y0 + h && y < bh; y++)
            for (int x = (int)x0; x < x0 + w && x < bw; x++) {
                float c[3];
                if (x < 0) continue;
                sample(&lg, (x + 0.5f - x0) / k, (y + 0.5f - y0) / k, c);
                float a = fminf(1, fmaxf(c[0], fmaxf(c[1], c[2])) / 56);
                uint32_t *p = &back[y * bw + x], d = *p;
                *p = pack(c[0] * a + (d >> 16 & 255) * (1 - a), c[1] * a + (d >> 8 & 255) * (1 - a), c[2] * a + (d & 255) * (1 - a));
            }
    }
    free(sc.px); free(lg.px);
}
static void pane(float x, float y, float w, float h, float r, int tint)        /* a sheet of tinted, frosted glass */
{
    GdiFlush();
    int x0 = (int)(x * S), y0 = (int)(y * S), x1 = (int)((x + w) * S), y1 = (int)((y + h) * S), rr = (int)(r * S);
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) {
            int dx = i < x0 + rr ? x0 + rr - i : i >= x1 - rr ? i - (x1 - rr - 1) : 0, dy = j < y0 + rr ? y0 + rr - j : j >= y1 - rr ? j - (y1 - rr - 1) : 0;
            float k = dx && dy ? rr + 0.5f - sqrtf((float)(dx * dx + dy * dy)) : 1;
            if (k <= 0) continue;
            uint32_t g = glass[j * bw + i];
            dot(&g, RGB(14, 15, 24), tint);
            dot(&bits[j * bw + i], RGB(g >> 16 & 255, g >> 8 & 255, g & 255), k >= 1 ? 255 : (int)(255 * k));
        }
    shape(x, y, w, h, r, 1, WHITE, 34);
}

/* ------------------------------------------------------------------ names of keys and controller buttons */
static const struct { int vk; const char *name; } keys[] = {
    { VK_SPACE, "Space" }, { VK_RETURN, "Return" }, { VK_TAB, "Tab" }, { VK_BACK, "Backspace" }, { VK_UP, "Up" }, { VK_DOWN, "Down" },
    { VK_LEFT, "Left" }, { VK_RIGHT, "Right" }, { VK_LCONTROL, "Left Ctrl" }, { VK_RCONTROL, "Right Ctrl" }, { VK_LSHIFT, "Left Shift" },
    { VK_RSHIFT, "Right Shift" }, { VK_LMENU, "Left Alt" }, { VK_RMENU, "Right Alt" }, { VK_NUMPAD0, "Keypad 0" }, { VK_NUMPAD1, "Keypad 1" },
    { VK_NUMPAD2, "Keypad 2" }, { VK_NUMPAD3, "Keypad 3" }, { VK_NUMPAD4, "Keypad 4" }, { VK_NUMPAD5, "Keypad 5" }, { VK_NUMPAD6, "Keypad 6" },
    { VK_NUMPAD7, "Keypad 7" }, { VK_NUMPAD8, "Keypad 8" }, { VK_NUMPAD9, "Keypad 9" }, { VK_ADD, "Keypad +" }, { VK_SUBTRACT, "Keypad -" },
    { VK_MULTIPLY, "Keypad *" }, { VK_DIVIDE, "Keypad /" }, { 0, NULL } };
static const char *padnames[][2] = {                /* in the order of SDL's button numbers, then the two triggers */
    { "a", "A" }, { "b", "B" }, { "x", "X" }, { "y", "Y" }, { "back", "Back" }, { "guide", "Guide" }, { "start", "Start" }, { "leftstick", "L3" },
    { "rightstick", "R3" }, { "leftshoulder", "LB" }, { "rightshoulder", "RB" }, { "dpup", "D-pad up" }, { "dpdown", "D-pad down" },
    { "dpleft", "D-pad left" }, { "dpright", "D-pad right" }, { "lefttrigger", "LT" }, { "righttrigger", "RT" } };
#define NPAD 17
enum { PB_A, PB_B, PB_START = 6, PB_LB = 9, PB_RB, PB_UP, PB_DOWN, PB_LEFT, PB_RIGHT };

static unsigned pad_mask(const char *list)
{
    unsigned m = 0;
    for (; *list; list += strcspn(list, ","), list += *list == ',')
        for (int i = 0; i < NPAD; i++)
            if (strlen(padnames[i][0]) == strcspn(list, ",") && !strncmp(list, padnames[i][0], strlen(padnames[i][0]))) m |= 1u << i;
    return m;
}
static void pad_list(unsigned m, int shown, char *out, int size)
{
    int n = 0;
    out[0] = 0;
    for (int i = 0; i < NPAD; i++)
        if (m & (1u << i) && n < size) n += snprintf(out + n, size - n, "%s%s", n ? (shown ? "  " : ",") : "", padnames[i][shown]);
}

/* ------------------------------------------------------------------ drawing the window */
enum { HIT_NONE, HIT_NAV, HIT_ITEM, HIT_SEG, HIT_SLIDER, HIT_PLAY, HIT_CLOSE, HIT_MIN, HIT_POP };
static struct { float x, y, w, h; int kind, i, part; } hits[160];
static int nhits;
static void hit(float x, float y, float w, float h, int kind, int i, int part)
{
    if (nhits >= 160) return;
    hits[nhits].x = x; hits[nhits].y = y; hits[nhits].w = w; hits[nhits].h = h;
    hits[nhits].kind = kind; hits[nhits].i = i; hits[nhits].part = part; nhits++;
}
static float slot_x[64], slot_y[64], slot_w[64];        /* where each item of the page is */
static int capture = -1, capture_add, capture_wait;     /* the item waiting for a key or a button */
static int pop = -1, pop_scroll, pop_hot;               /* the item whose list is open */
static int countdown;
static char pad_name[80];
const char *lui_pad_name(void) { return pad_name; }

static void draw_item(int i, float x, float y, float w)
{
    const lui_item *it = &A->pages[page].items[i];
    int on = enabled(it), foc = focus == i, hov = hover_kind && hover_kind != HIT_NAV && hover_i == i && on;
    COLORREF ink = on ? INK : FAINT;
    if (it->type == LUI_NOTE) { text(it->text ? it->text() : it->label, x + 12, y, w - 24, ROW, 14, 0, DIM, DT_LEFT); return; }
    if (foc || hov) box(x, y + 2, w, ROW - 4, 8, WHITE, foc ? 22 : 12);
    if (foc) box(x, y + 12, 3, ROW - 24, 1.5f, A->accent, 255);
    if (it->type != LUI_BUTTON) text(it->label, x + 12, y, w * 0.5f, ROW, 15, 0, ink, DT_LEFT);
    if (on) hit(x, y, w, ROW, HIT_ITEM, i, 0);
    float r = x + w - 12;
    switch (it->type) {
    case LUI_TOGGLE: {
        int v = lui_get(it->key, it->def) != 0;
        box(r - 42, y + 11, 42, 22, 11, v && on ? A->accent : GREY, v ? 255 : 150);
        box(r - (v ? 20 : 40), y + 13, 18, 18, 9, WHITE, on ? 255 : 120);
        break;
    }
    case LUI_SEG: {
        float tw = 0;
        for (int k = 0; k < it->n; k++) tw += text_w(it->names[k], 13, 0) + 24;
        float sx = r - tw - 6;
        int sel = choice(it);
        box(sx, y + 7, tw + 6, 30, 8, 0, 90);
        sx += 3;
        for (int k = 0; k < it->n; k++) {
            float cw = text_w(it->names[k], 13, 0) + 24;
            if (k == sel) box(sx, y + 10, cw, 24, 6, on ? A->accent : GREY, 255);
            text(it->names[k], sx, y + 10, cw, 24, 13, 0, k == sel && on ? ON_ACCENT : on ? DIM : FAINT, DT_CENTER);
            if (on) hit(sx, y + 7, cw, 30, HIT_SEG, i, k);
            sx += cw;
        }
        break;
    }
    case LUI_DROP: {
        float cw = w * 0.5f - 12;
        box(r - cw, y + 7, cw, 30, 8, 0, 90);
        shape(r - cw, y + 7, cw, 30, 8, 1, pop == i ? A->accent : WHITE, pop == i ? 255 : 40);
        text(it->names[choice(it)], r - cw + 12, y + 7, cw - 40, 30, 13, 0, ink, DT_LEFT);
        stroke(r - 22, y + 20, r - 17, y + 25, 1.6f, ink, 255); stroke(r - 17, y + 25, r - 12, y + 20, 1.6f, ink, 255);
        break;
    }
    case LUI_SLIDER: {
        char t[32];
        int v = slider(it);
        float tw = w * 0.5f - 76, tx = r - 60 - tw, p = (float)(v - it->min) / (it->max - it->min);
        snprintf(t, sizeof t, "%d%s", v, it->unit ? it->unit : "");
        box(tx, y + 20, tw, 4, 2, WHITE, 50);
        box(tx, y + 20, tw * p, 4, 2, on ? A->accent : GREY, 255);
        box(tx + tw * p - 8, y + 14, 16, 16, 8, WHITE, on ? 255 : 110);
        text(t, r - 52, y, 52, ROW, 14, 0, ink, DT_RIGHT);
        if (on) hit(tx - 8, y, tw + 16, ROW, HIT_SLIDER, i, 0);
        break;
    }
    case LUI_KEY: case LUI_PAD: {
        char v[160], t[200];
        float cw = w * (it->half ? 0.52f : 0.5f) - 12;
        lui_get_str(it->key, it->sdef ? it->sdef : "", v, sizeof v);
        if (it->type == LUI_PAD) pad_list(pad_mask(v), 1, t, sizeof t); else snprintf(t, sizeof t, "%s", v);
        if (!t[0]) snprintf(t, sizeof t, "-");
        if (capture == i) snprintf(t, sizeof t, it->type == LUI_PAD ? "press a button" : "press a key");
        box(r - cw, y + 7, cw, 30, 8, capture == i ? A->accent : 0, capture == i ? 60 : 90);
        shape(r - cw, y + 7, cw, 30, 8, 1, capture == i ? A->accent : WHITE, capture == i ? 255 : 40);
        text(t, r - cw + 6, y + 7, cw - 12, 30, 13, 0, ink, DT_CENTER);
        break;
    }
    case LUI_BUTTON: {
        float cw = it->half ? w - 24 : text_w(it->label, 14, 0) + 36;
        box(x + 12, y + 6, cw, 32, 8, WHITE, on ? (hov || foc ? 60 : 30) : 14);
        shape(x + 12, y + 6, cw, 32, 8, 1, WHITE, on ? 60 : 24);
        text(it->label, x + 12, y + 6, cw, 32, 14, 0, ink, DT_CENTER);
        break;
    }
    default: break;
    }
}

static void paint(void)
{
    nhits = 0;
    GdiFlush();
    memcpy(bits, back, 4u * bw * bh);
    /* menu */
    if (!has_logo) text(A->title, 24, 60, NAV_W - 32, 44, 32, 1, INK, DT_LEFT);
    text(A->subtitle, 16, 150, NAV_W - 24, 18, 12, 0, DIM, DT_CENTER);
    if (A->version) text(A->version, 16, H - 30, NAV_W - 24, 16, 11, 0, FAINT, DT_CENTER);
    float y = 180;
    for (int p = 0; p < A->npages; p++, y += 42) {
        int hov = hover_kind == HIT_NAV && hover_i == p;
        if (p == page) box(16, y, NAV_W - 24, 36, 8, A->accent, 255);
        else { pane(16, y, NAV_W - 24, 36, 8, 165); if (hov) box(16, y, NAV_W - 24, 36, 8, WHITE, 22); }
        text(A->pages[p].name, 32, y, NAV_W - 56, 36, 15, p == page, p == page ? ON_ACCENT : INK, DT_LEFT);
        hit(16, y, NAV_W - 24, 40, HIT_NAV, p, 0);
    }
    /* window buttons */
    for (int b = 0; b < 2; b++) {
        float bx = W - 44 - b * 40, by = 10;
        int hov = hover_kind == (b ? HIT_MIN : HIT_CLOSE);
        box(bx, by, 34, 30, 8, hov ? (b ? WHITE : RGB(214, 60, 60)) : 0, hov ? (b ? 60 : 230) : 90);
        if (b) stroke(bx + 11, by + 16, bx + 23, by + 16, 1.6f, INK, 255);
        else { stroke(bx + 12, by + 10, bx + 22, by + 20, 1.6f, INK, 255); stroke(bx + 22, by + 10, bx + 12, by + 20, 1.6f, INK, 255); }
        hit(bx, by, 34, 30, b ? HIT_MIN : HIT_CLOSE, -1, 0);
    }
    /* settings */
    const lui_page *p = &A->pages[page];
    pane(PX, PY, PW, PH, 14, 178);
    float iy = PY + 12, iw = PW - 28;
    for (int i = 0; i < p->n; i++) {
        int pair = p->items[i].half && i + 1 < p->n && p->items[i + 1].half;
        float w = p->items[i].half ? iw / 2 - 4 : iw;
        slot_x[i] = PX + 14; slot_y[i] = iy; slot_w[i] = w;
        draw_item(i, slot_x[i], iy, w);
        if (pair) { i++; slot_x[i] = PX + 14 + iw / 2 + 4; slot_y[i] = iy; slot_w[i] = w; draw_item(i, slot_x[i], iy, w); }
        iy += ROW;
    }
    int hi = hover_kind && hover_kind != HIT_NAV && hover_i >= 0 ? hover_i : focus;
    const char *help = capture >= 0 ? (p->items[capture].type == LUI_PAD ? "Press the controller button. Esc leaves it as it was." : "Press the key. Esc leaves it as it was.")
        : hi >= 0 && hi < p->n ? p->items[hi].help : NULL;
    if (help) {
        box(PX + 26, PY + PH - 37, PW - 52, 1, 0, WHITE, 26);
        text(help, PX + 26, PY + PH - 34, PW - 52, 28, 13, 0, DIM, DT_LEFT);
    }
    /* Play */
    int ok = A->ready();
    char t[80];
    if (countdown > 0) snprintf(t, sizeof t, "%s (%d)", T("Play"), countdown); else snprintf(t, sizeof t, "Play");
    box(W - 214, H - 76, 190, 52, 10, ok ? A->accent : RGB(80, 84, 100), 255);
    if (ok && hover_kind == HIT_PLAY) box(W - 214, H - 76, 190, 52, 10, WHITE, 50);
    if (focus == -1 && ok) shape(W - 218, H - 80, 198, 60, 13, 2, WHITE, 150);
    text(t, W - 214, H - 76, 190, 52, 20, 1, ok ? ON_ACCENT : RGB(150, 154, 170), DT_CENTER);
    if (ok) hit(W - 214, H - 76, 190, 52, HIT_PLAY, -1, 0);
    text(A->status(), PX, H - 76, PW - 214, 52, 14, 0, INK, DT_LEFT);
    /* an open list lies over everything */
    if (pop >= 0) {
        const lui_item *it = &p->items[pop];
        int vis = it->n < LIST ? it->n : LIST;
        float w = slot_w[pop] * 0.5f - 12, x = slot_x[pop] + slot_w[pop] - 12 - w, h = vis * 30 + 8, py = slot_y[pop] + 40;
        if (py + h > H - 12) py = slot_y[pop] + 4 - h;
        if (py < 8) py = 8;
        box(x, py, w, h, 10, RGB(26, 28, 42), 255);
        shape(x, py, w, h, 10, 1, WHITE, 60);
        int sel = choice(it);
        for (int k = 0; k < vis; k++) {
            int e = k + pop_scroll;
            if (e == pop_hot) box(x + 4, py + 4 + k * 30, w - 8, 30, 7, WHITE, 26);
            text(it->names[e], x + 16, py + 4 + k * 30, w - 34, 30, 13, e == sel, e == sel ? A->accent : INK, DT_LEFT);
            hit(x, py + 4 + k * 30, w, 30, HIT_POP, pop, e);
        }
        if (it->n > vis) box(x + w - 7, py + 6 + (h - 12) * pop_scroll / it->n, 3, (h - 12) * vis / it->n, 1.5f, WHITE, 90);
    }
    GdiFlush();
}

                                        /* tests: <env>_HIDE: the window is never shown; messages can be posted to it */
void lui_redraw(void) { if (wnd && hidden) paint(); else if (wnd) InvalidateRect(wnd, NULL, FALSE); }
HWND lui_window(void) { return wnd; }
void lui_close(void) { closing = 1; if (wnd) DestroyWindow(wnd); }
void lui_show_page(int p)
{
    page = p < 0 ? A->npages - 1 : p >= A->npages ? 0 : p;
    focus = pop = capture = -1; hover_kind = 0;
    lui_redraw();
}

/* ------------------------------------------------------------------ using the controls */
static void play(void) { if (A->ready() && !closing) { lui_stop_countdown(); A->play(); } }

static void open_list(int i)
{
    const lui_item *it = &A->pages[page].items[i];
    pop = i; pop_hot = choice(it);
    pop_scroll = pop_hot - LIST / 2;
    if (pop_scroll > it->n - LIST) pop_scroll = it->n - LIST;
    if (pop_scroll < 0) pop_scroll = 0;
}
static void step_item(int i, int d)                     /* left / right on an item */
{
    const lui_item *it = &A->pages[page].items[i];
    if (it->type == LUI_TOGGLE) lui_set(it->key, d > 0 ? (it->max ? it->max : 1) : 0);
    else if (it->type == LUI_SEG || it->type == LUI_DROP) choose(it, choice(it) + d);
    else if (it->type == LUI_SLIDER) slide(it, slider(it) + d * it->step);
}
static void use(int i, int add)                         /* click / Enter / A on an item */
{
    const lui_item *it = &A->pages[page].items[i];
    if (!enabled(it)) return;
    switch (it->type) {
    case LUI_TOGGLE: lui_set(it->key, lui_get(it->key, it->def) ? 0 : it->max ? it->max : 1); break;
    case LUI_SEG: choose(it, (choice(it) + 1) % it->n); break;
    case LUI_DROP: open_list(i); break;
    case LUI_KEY: case LUI_PAD: capture = i; capture_add = add; capture_wait = 1; break;
    case LUI_BUTTON: it->action(); break;
    default: break;
    }
}
static void captured_pad(int b)
{
    const lui_page *p = &A->pages[page];
    const lui_item *it = &p->items[capture];
    char v[160];
    for (int i = 0; i < p->n; i++) {                    /* take it away from the other actions of the group */
        const lui_item *o = &p->items[i];
        if (o->type != LUI_PAD || o->group != it->group || i == capture) continue;
        lui_get_str(o->key, o->sdef, v, sizeof v);
        unsigned m = pad_mask(v);
        if (m & (1u << b)) { pad_list(m & ~(1u << b), 0, v, sizeof v); lui_set_str(o->key, v); }
    }
    lui_get_str(it->key, it->sdef, v, sizeof v);
    pad_list((capture_add ? pad_mask(v) : 0) | 1u << b, 0, v, sizeof v);
    lui_set_str(it->key, v);
    capture = -1;
    lui_redraw();
}
static void captured_key(int vk)
{
    const lui_item *it = &A->pages[page].items[capture];
    char one[2] = { 0 };
    const char *name = NULL;
    if (vk == VK_ESCAPE) { capture = -1; lui_redraw(); return; }
    if (it->type != LUI_KEY) return;
    if (vk == VK_CONTROL) vk = GetKeyState(VK_RCONTROL) < 0 ? VK_RCONTROL : VK_LCONTROL;
    if (vk == VK_MENU) vk = GetKeyState(VK_RMENU) < 0 ? VK_RMENU : VK_LMENU;
    if (vk == VK_SHIFT) vk = GetKeyState(VK_RSHIFT) < 0 ? VK_RSHIFT : VK_LSHIFT;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { one[0] = (char)vk; name = one; }
    for (int i = 0; keys[i].name; i++) if (keys[i].vk == vk) name = keys[i].name;
    if (!name) return;                                  /* a key the game uses for itself (F11, Insert ...): keep waiting */
    lui_set_str(it->key, name);
    capture = -1;
    lui_redraw();
}

enum { N_UP, N_DOWN, N_LEFT, N_RIGHT, N_USE, N_BACK };
static void nav(int c)
{
    const lui_page *p = &A->pages[page];
    if (pop >= 0) {
        const lui_item *it = &p->items[pop];
        if (c == N_UP && pop_hot > 0) pop_hot--;
        if (c == N_DOWN && pop_hot < it->n - 1) pop_hot++;
        if (pop_hot < pop_scroll) pop_scroll = pop_hot;
        if (pop_hot >= pop_scroll + LIST) pop_scroll = pop_hot - LIST + 1;
        if (c == N_USE) choose(it, pop_hot);
        if (c == N_USE || c == N_BACK) pop = -1;
        lui_redraw();
        return;
    }
    hover_kind = 0;
    if (c == N_UP || c == N_DOWN) {
        int d = c == N_DOWN ? 1 : -1, f = focus;
        for (int k = 0; k <= p->n; k++) {               /* Play is between the last and the first item */
            f += d;
            if (f < -1) f = p->n - 1;
            if (f >= p->n) f = -1;
            if (f == -1 || enabled(&p->items[f])) break;
        }
        focus = f;
    } else if (c == N_USE) { if (focus == -1) { play(); return; } use(focus, 0); }
    else if ((c == N_LEFT || c == N_RIGHT) && focus >= 0 && enabled(&p->items[focus])) step_item(focus, c == N_RIGHT ? 1 : -1);
    lui_redraw();
}

/* ------------------------------------------------------------------ the controller, through SDL2.dll if there is one */
static struct {
    int (*Init)(unsigned); void (*Quit)(void); int (*SetHint)(const char *, const char *); void (*Pump)(void); int (*Num)(void); int (*Is)(int);
    void *(*Open)(int); void (*Close)(void *); int (*Attached)(void *); const char *(*Name)(void *); unsigned char (*Button)(void *, int);
    short (*Axis)(void *, int);
} sdl;
static void *pad;
static void pad_start(void)
{
    HMODULE m = LoadLibraryA("SDL2.dll");
    if (!m) return;
#define F(f, n) if (!(*(FARPROC *)&sdl.f = GetProcAddress(m, n))) { memset(&sdl, 0, sizeof sdl); return; }
    F(SetHint, "SDL_SetHint") F(Pump, "SDL_PumpEvents") F(Num, "SDL_NumJoysticks") F(Is, "SDL_IsGameController")
    F(Open, "SDL_GameControllerOpen") F(Close, "SDL_GameControllerClose") F(Attached, "SDL_GameControllerGetAttached")
    F(Name, "SDL_GameControllerName") F(Button, "SDL_GameControllerGetButton") F(Axis, "SDL_GameControllerGetAxis")
    F(Quit, "SDL_Quit") F(Init, "SDL_Init")
#undef F
    sdl.SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
    if (sdl.Init(0x2000) != 0) memset(&sdl, 0, sizeof sdl);         /* SDL_INIT_GAMECONTROLLER */
}
static void pad_tick(void)
{
    static unsigned was;
    static int held;
    if (!sdl.Init) return;
    sdl.Pump();
    if (pad && !sdl.Attached(pad)) { sdl.Close(pad); pad = NULL; }
    if (!pad) for (int i = 0; i < sdl.Num() && !pad; i++) if (sdl.Is(i)) pad = sdl.Open(i);
    char name[80];
    snprintf(name, sizeof name, "%s", pad && sdl.Name(pad) ? sdl.Name(pad) : "");
    if (strcmp(name, pad_name)) { strcpy(pad_name, name); lui_redraw(); }
    if (!pad) return;
    unsigned now = 0;
    for (int i = 0; i < 15; i++) if (sdl.Button(pad, i)) now |= 1u << i;
    if (sdl.Axis(pad, 4) > 16000) now |= 1u << 15;
    if (sdl.Axis(pad, 5) > 16000) now |= 1u << 16;
    unsigned dirs = now;
    if (sdl.Axis(pad, 1) < -18000) dirs |= 1u << PB_UP;
    if (sdl.Axis(pad, 1) > 18000) dirs |= 1u << PB_DOWN;
    if (sdl.Axis(pad, 0) < -18000) dirs |= 1u << PB_LEFT;
    if (sdl.Axis(pad, 0) > 18000) dirs |= 1u << PB_RIGHT;
    if (GetForegroundWindow() != wnd) { was = dirs; return; }
    if (dirs) lui_stop_countdown();
    if (capture >= 0) {
        if (A->pages[page].items[capture].type == LUI_PAD) {
            if (capture_wait) capture_wait = now != 0;                  /* the button that chose the item must be released first */
            else for (int i = 0; i < NPAD; i++) if (now & (1u << i)) { captured_pad(i); break; }
        }
        was = dirs;
        return;
    }
    unsigned press = dirs & ~was, arrows = dirs & (15u << PB_UP);
    held = arrows && arrows == (was & (15u << PB_UP)) ? held + 1 : 0;
    if (held > 14) { press |= arrows; held -= 3; }                      /* held down: repeat */
    was = dirs;
    if (press & (1u << PB_UP)) nav(N_UP);
    if (press & (1u << PB_DOWN)) nav(N_DOWN);
    if (press & (1u << PB_LEFT)) nav(N_LEFT);
    if (press & (1u << PB_RIGHT)) nav(N_RIGHT);
    if (press & (1u << PB_B)) nav(N_BACK);
    if (press & (1u << PB_LB)) lui_show_page(page - 1);
    if (press & (1u << PB_RB)) lui_show_page(page + 1);
    if (press & (1u << PB_A)) nav(N_USE);
    else if (press & (1u << PB_START)) play();
}

/* ------------------------------------------------------------------ the automatic start
 * Without mouse, keyboard or controller input for the chosen time the game starts by itself; the countdown is on the Play
 * button and real input stops it: the cursor moving more than 4 pixels or a key / mouse button held down, checked every
 * 100 ms after a second of grace (the click or key release that started the launcher does not count). */
enum { T_AUTO = 1, T_PAD, T_APP };
static int ticks, part;
static POINT base_pos;
static int user_input(void)
{
    POINT p;
    if (GetCursorPos(&p) && (abs(p.x - base_pos.x) > 4 || abs(p.y - base_pos.y) > 4)) return 1;
    for (int vk = 1; vk < 255; vk++) if (GetAsyncKeyState(vk) & 0x8000) return 1;
    return 0;
}
void lui_stop_countdown(void) { if (countdown > 0) { countdown = 0; KillTimer(wnd, T_AUTO); lui_redraw(); } }
static void auto_tick(void)
{
    if (countdown <= 0) return;
    if (ticks < 10) { ticks++; GetCursorPos(&base_pos); return; }
    if (!getenv(A->test_env) && user_input()) { lui_stop_countdown(); return; }
    if (++part < 10) return;
    part = 0;
    if (--countdown == 0) { KillTimer(wnd, T_AUTO); play(); return; }
    lui_redraw();
}

/* ------------------------------------------------------------------ window messages */
static int find_hit(int px, int py)
{
    float x = px / S, y = py / S;
    for (int i = nhits - 1; i >= 0; i--)
        if (x >= hits[i].x && x < hits[i].x + hits[i].w && y >= hits[i].y && y < hits[i].y + hits[i].h) return i;
    return -1;
}
static int drag = -1;
static float drag_x, drag_w;
static void drag_to(int px)
{
    const lui_item *it = &A->pages[page].items[drag];
    float p = (px / S - drag_x) / drag_w;
    p = p < 0 ? 0 : p > 1 ? 1 : p;
    slide(it, it->min + (int)(p * (it->max - it->min) + 0.5f));
    lui_redraw();
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    int x = (short)LOWORD(l), y = (short)HIWORD(l);
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint();
        BitBlt(dc, 0, 0, bw, bh, mem, 0, 0, SRCCOPY);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_NCHITTEST: {                                /* the top strip moves the window */
        POINT p = { x, y };
        ScreenToClient(h, &p);
        return p.y < PY * S && pop < 0 && find_hit(p.x, p.y) < 0 ? HTCAPTION : HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        if (drag >= 0) { drag_to(x); return 0; }
        int i = find_hit(x, y), k = i < 0 ? 0 : hits[i].kind, n = i < 0 ? -1 : hits[i].i;
        if (k == HIT_POP) { if (pop_hot != hits[i].part) { pop_hot = hits[i].part; lui_redraw(); } return 0; }
        if (pop >= 0) return 0;
        if (k != hover_kind || n != hover_i) { hover_kind = k; hover_i = n; lui_redraw(); }
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
        TrackMouseEvent(&t);
        return 0;
    }
    case WM_NCMOUSEMOVE: case WM_MOUSELEAVE: if (hover_kind) { hover_kind = 0; hover_i = -1; lui_redraw(); } break;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: {
        int i = find_hit(x, y);
        if (capture >= 0) { capture = -1; lui_redraw(); return 0; }
        if (pop >= 0) {
            if (i >= 0 && hits[i].kind == HIT_POP) choose(&A->pages[page].items[pop], hits[i].part);
            pop = -1; lui_redraw(); return 0;
        }
        if (i < 0) return 0;
        int n = hits[i].i;
        if (m == WM_RBUTTONDOWN) {                      /* a further button for the same action; a key: none */
            if (hits[i].kind != HIT_ITEM) return 0;
            if (A->pages[page].items[n].type == LUI_PAD) use(n, 1);
            if (A->pages[page].items[n].type == LUI_KEY) lui_set_str(A->pages[page].items[n].key, "");
            lui_redraw();
            return 0;
        }
        switch (hits[i].kind) {
        case HIT_NAV: lui_show_page(n); break;
        case HIT_SEG: focus = n; choose(&A->pages[page].items[n], hits[i].part); break;
        case HIT_SLIDER: focus = drag = n; drag_x = hits[i].x + 8; drag_w = hits[i].w - 16; SetCapture(h); drag_to(x); break;
        case HIT_ITEM: {
            lui_type t = A->pages[page].items[n].type;
            focus = n;
            if (t != LUI_SLIDER && t != LUI_SEG) use(n, 0);
            break;
        }
        case HIT_PLAY: play(); return 0;
        case HIT_CLOSE: lui_close(); return 0;
        case HIT_MIN: ShowWindow(h, SW_MINIMIZE); return 0;
        }
        lui_redraw();
        return 0;
    }
    case WM_LBUTTONUP: if (drag >= 0) { drag = -1; ReleaseCapture(); } return 0;
    case WM_CAPTURECHANGED: drag = -1; return 0;
    case WM_MOUSEWHEEL:
        if (pop >= 0) {
            int n = A->pages[page].items[pop].n;
            pop_scroll += (short)HIWORD(w) > 0 ? -2 : 2;
            if (pop_scroll > n - LIST) pop_scroll = n - LIST;
            if (pop_scroll < 0) pop_scroll = 0;
            lui_redraw();
        }
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (capture >= 0) { captured_key((int)w); return 0; }
        if (m == WM_SYSKEYDOWN) break;
        switch (w) {
        case VK_UP: nav(N_UP); return 0;
        case VK_DOWN: nav(N_DOWN); return 0;
        case VK_LEFT: nav(N_LEFT); return 0;
        case VK_RIGHT: nav(N_RIGHT); return 0;
        case VK_RETURN: case VK_SPACE: nav(N_USE); return 0;
        case VK_TAB: lui_show_page(page + (GetKeyState(VK_SHIFT) < 0 ? -1 : 1)); return 0;
        case VK_ESCAPE: if (pop >= 0) nav(N_BACK); else lui_close(); return 0;
        }
        break;
    case WM_TIMER:
        if (w == T_AUTO) auto_tick();
        if (w == T_PAD) pad_tick();
        if (w == T_APP && A->timer) A->timer();
        return 0;
    case WM_DESTROY: wnd = NULL; PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static int save_shot(const char *file)
{
    BITMAPFILEHEADER fh = { 0x4D42, (DWORD)(54 + 4 * bw * bh), 0, 0, 54 };
    BITMAPINFOHEADER ih = { sizeof ih, bw, -bh, 1, 32, BI_RGB };
    FILE *f = fopen(file, "wb");
    if (!f) return 1;
    fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f); fwrite(bits, 4, (size_t)bw * bh, f);
    fclose(f);
    return 0;
}

int lui_template(const char *file, const char *const *more, int nmore)
{
    static const char *own[] = { "Play", "press a button", "press a key", "Press the controller button. Esc leaves it as it was.", "Press the key. Esc leaves it as it was." };
    const char *seen[600];
    int n = 0;
    FILE *f = fopen(file, "wb");
    if (!f) return 1;
    fprintf(f, "# texts: launcher\r\n# Write the translations after the arrows, save it as UTF-8, name it after the language (de-launcher.txt, fr-launcher.txt ...)\r\n# and load it with the launcher's button.\r\n"
               "# A line without a translation stays English.\r\nlanguage => \r\n");
#define ADD(s) do { const char *a = s; int k = 0; if (!a || !*a || *a == '%' || (*a >= '0' && *a <= '9' && !strchr(a, 'b')) || !strncmp(a, "  ", 2)) break; \
        while (k < n && strcmp(seen[k], a)) k++; if (k == n && n < 600) { seen[n++] = a; fprintf(f, "%s => \r\n", a); } } while (0)
    for (int p = 0; p < A->npages; p++) {
        fprintf(f, "\r\n# %s\r\n", A->pages[p].name);
        ADD(A->pages[p].name);
        for (int i = 0; i < A->pages[p].n; i++) {
            const lui_item *it = &A->pages[p].items[i];
            ADD(it->label); ADD(it->help);
            for (int c = 0; c < it->n && it->type == LUI_SEG; c++) ADD(it->names[c]);
        }
    }
    fprintf(f, "\r\n# others\r\n");
    for (int i = 0; i < (int)(sizeof own / sizeof own[0]); i++) ADD(own[i]);
    for (int i = 0; i < nmore; i++) ADD(more[i]);
#undef ADD
    fclose(f);
    return 0;
}

void lui_use(const lui_app *app) { A = app; page = app->first_page; }

int lui_run(void)
{
    const lui_app *app = A;
    BOOL (WINAPI *aware)(void) = NULL;
    *(FARPROC *)&aware = GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDPIAware");
    if (aware) aware();
    RECT work;
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    HDC sdc = GetDC(NULL);
    S = GetDeviceCaps(sdc, LOGPIXELSX) / 96.0f;
    S = fminf(S, fminf((work.right - work.left) * 0.96f / W, (work.bottom - work.top) * 0.96f / H));
    bw = (int)(W * S); bh = (int)(H * S);
    BITMAPINFO bi = { { sizeof bi.bmiHeader, bw, -bh, 1, 32, BI_RGB } };
    mem = CreateCompatibleDC(sdc);
    dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    ReleaseDC(NULL, sdc);
    back = malloc(4u * bw * bh); glass = malloc(4u * bw * bh);
    if (!dib || !back || !glass) return 1;
    SelectObject(mem, dib);
    make_background();

    char env[80];
    snprintf(env, sizeof env, "%s_SHOT", app->test_env);
    const char *shot = getenv(env);
    if (shot) {                                         /* tests: page:file.bmp, without a window */
        const char *f = strchr(shot, ':'), *st = getenv("LUI_STATE");       /* LUI_STATE=focus,list,wait */
        int list = -1, wait = -1;
        if (!f) return 1;
        page = atoi(shot);
        if (st) sscanf(st, "%d,%d,%d", &focus, &list, &wait);
        if (list >= 0) open_list(list);
        capture = wait;
        paint();
        return save_shot(f + 1);
    }

    HINSTANCE hi = GetModuleHandleA(NULL);
    WNDCLASSA wc = { 0 };
    wc.style = CS_DROPSHADOW; wc.lpfnWndProc = proc; wc.hInstance = hi; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.lpszClassName = "PortLauncher";
    wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1));
    RegisterClassA(&wc);
    char cap[120];
    snprintf(cap, sizeof cap, "%s - launcher", app->title);
    wnd = CreateWindowA("PortLauncher", cap, WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU, (work.left + work.right - bw) / 2, (work.top + work.bottom - bh) / 2,
                        bw, bh, NULL, NULL, hi, NULL);
    if (!wnd) return 1;
    HMODULE d = LoadLibraryA("dwmapi.dll");             /* Windows 11: rounded corners */
    if (d) {
        HRESULT (WINAPI *attr)(HWND, DWORD, LPCVOID, DWORD) = NULL;
        int round = 2;
        *(FARPROC *)&attr = GetProcAddress(d, "DwmSetWindowAttribute");
        if (attr) attr(wnd, 33, &round, sizeof round);
    }
    countdown = app->ready() ? lui_get("autostart", 10) : 0;
    snprintf(env, sizeof env, "%s_HIDE", app->test_env);
    hidden = getenv(env) != NULL;
    if (hidden) paint();
    else {
    ShowWindow(wnd, SW_SHOW);
    keybd_event(VK_MENU, 0, 0, 0);                      /* to the front, even when started from another program */
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
    SetWindowPos(wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetWindowPos(wnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(wnd);
    }
    GetCursorPos(&base_pos);
    if (countdown > 0) SetTimer(wnd, T_AUTO, 100, NULL);
    SetTimer(wnd, T_APP, 500, NULL);
    pad_start();
    SetTimer(wnd, T_PAD, 30, NULL);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageA(&msg); }
    if (sdl.Quit) sdl.Quit();
    return 0;
}
