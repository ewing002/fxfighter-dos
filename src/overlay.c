/* A port saját feliratai a játék képe fölött: FPS-kijelzés (Ctrl+F11), rövid üzenetek (pl. "FPS: on", benchmark eredménye).
 * A betűket a rendszer rajzolja a saját betűtípusával (Windowson Segoe UI, Androidon Roboto a GameActivity.renderText-tel),
 * a kész képet textúraként tesszük ki. A szövegek angolok, a lang/game/<kód>.txt fordítja őket (T()). */
#include "overlay.h"
#include "glport.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ov_fps;
static char g_msg[160];
static Uint32 g_msg_until;
static float g_fps_val;
static Uint32 g_fps_t0;
static int g_fps_frames;

void ov_show(const char *msg)
{
    snprintf(g_msg, sizeof g_msg, "%s", msg);
    g_msg_until = SDL_GetTicks() + 2200;
}

void ov_show_long(const char *msg, int ms)
{
    snprintf(g_msg, sizeof g_msg, "%s", msg);
    g_msg_until = SDL_GetTicks() + (Uint32)ms;
}

/* ---- a szöveg képe: alfa-csatorna (0..255), w × h */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static Uint8 *text_bitmap(const char *utf8, int size, int *w, int *h)
{
    wchar_t ws[200];
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, ws, 200) - 1;
    if (n <= 0) return NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HFONT f = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    HGDIOBJ old = SelectObject(dc, f);
    SIZE e;
    GetTextExtentPoint32W(dc, ws, n, &e);
    int bw = e.cx + 4, bh = e.cy + 4;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = bw; bi.bmiHeader.biHeight = -bh;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    Uint32 *bits = NULL;
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    HGDIOBJ ob = SelectObject(dc, bm);
    Uint8 *a = NULL;
    if (bits) {
        memset(bits, 0, 4u * bw * bh);
        SetTextColor(dc, RGB(255, 255, 255)); SetBkMode(dc, TRANSPARENT);
        TextOutW(dc, 2, 2, ws, n);
        GdiFlush();
        if ((a = malloc((size_t)bw * bh)))
            for (int i = 0; i < bw * bh; i++) { Uint32 p = bits[i]; Uint8 r = p >> 16, g = p >> 8, b = (Uint8)p; a[i] = r > g ? (r > b ? r : b) : (g > b ? g : b); }
        *w = bw; *h = bh;
    }
    SelectObject(dc, ob); SelectObject(dc, old);
    DeleteObject(bm); DeleteObject(f); DeleteDC(dc);
    return a;
}
#elif defined(__ANDROID__)
int android_render_text(const char *utf8, int size, int *w, int *h, Uint8 **alpha);   /* android.c */
static Uint8 *text_bitmap(const char *utf8, int size, int *w, int *h)
{
    Uint8 *a = NULL;
    return android_render_text(utf8, size, w, h, &a) ? a : NULL;
}
#else
static Uint8 *text_bitmap(const char *utf8, int size, int *w, int *h) { (void)utf8; (void)size; (void)w; (void)h; return NULL; }
#endif

/* kis gyorsítótár: a kész szövegek textúrái (2 hatvány méretű, a szöveg a bal felső sarokban) */
static struct { char text[160]; int size, w, h, tw, th; GLuint tex; Uint32 used; } cache[12];

static int text_tex(const char *s, int size)
{
    int oldest = 0;
    for (int i = 0; i < 12; i++) {
        if (cache[i].tex && cache[i].size == size && !strcmp(cache[i].text, s)) { cache[i].used = SDL_GetTicks(); return i; }
        if (!cache[i].tex) oldest = i;
        else if (cache[oldest].tex && cache[i].used < cache[oldest].used) oldest = i;
    }
    int w = 0, h = 0;
    Uint8 *a = text_bitmap(s, size, &w, &h);
    if (!a) return -1;
    int tw = 1, th = 1;
    while (tw < w) tw <<= 1;
    while (th < h) th <<= 1;
    Uint8 *px = calloc((size_t)tw * th, 4);
    if (!px) { free(a); return -1; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) { Uint8 *p = px + 4 * ((size_t)y * tw + x); p[0] = p[1] = p[2] = 255; p[3] = a[y * w + x]; }
    free(a);
    if (cache[oldest].tex) glDeleteTextures(1, &cache[oldest].tex);
    glGenTextures(1, &cache[oldest].tex);
    glBindTexture(GL_TEXTURE_2D, cache[oldest].tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    free(px);
    snprintf(cache[oldest].text, sizeof cache[oldest].text, "%s", s);
    cache[oldest].size = size; cache[oldest].w = w; cache[oldest].h = h; cache[oldest].tw = tw; cache[oldest].th = th;
    cache[oldest].used = SDL_GetTicks();
    return oldest;
}

static void quad(float x, float y, float w, float h, float u1, float v1)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex3f(x, y, 0);
    glTexCoord2f(u1, 0); glVertex3f(x + w, y, 0);
    glTexCoord2f(u1, v1); glVertex3f(x + w, y + h, 0);
    glTexCoord2f(0, v1); glVertex3f(x, y + h, 0);
    glEnd();
}

/* align: 0 = bal felső sarok (x, y), 1 = vízszintesen középre x körül */
static void draw_text(const char *s, int size, float x, float y, int align, float alpha)
{
    int i = text_tex(s, size);
    if (i < 0) return;
    float w = (float)cache[i].w, h = (float)cache[i].h;
    if (align) x -= w / 2;
    glDisable(GL_TEXTURE_2D);                       /* sötét, áttetsző alap */
    glColor4f(0, 0, 0, 0.55f * alpha);
    quad(x - size * 0.4f, y - 2, w + size * 0.8f, h + 4, 0, 0);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, cache[i].tex);
    glColor4f(0, 0, 0, 0.8f * alpha);               /* árnyék */
    quad(x + 1, y + 1, w, h, w / cache[i].tw, h / cache[i].th);
    glColor4f(1, 1, 1, alpha);
    quad(x, y, w, h, w / cache[i].tw, h / cache[i].th);
}

void ov_draw(int w, int h)
{
    Uint32 now = SDL_GetTicks();
    g_fps_frames++;
    if (!g_fps_t0) g_fps_t0 = now;
    if (now - g_fps_t0 >= 500) { g_fps_val = g_fps_frames * 1000.0f / (float)(now - g_fps_t0); g_fps_frames = 0; g_fps_t0 = now; }
    int msg = g_msg[0] && (int)(g_msg_until - now) > 0;
    if (!ov_fps && !msg) return;
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT);
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    glOrtho(0, w, h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING); glDisable(GL_FOG); glDisable(GL_CULL_FACE); glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    int size = h / 36 < 14 ? 14 : h / 36;
    if (ov_fps) {
        char t[32];
        snprintf(t, sizeof t, "%.0f FPS", g_fps_val);
        draw_text(t, size, (float)size * 0.6f, (float)h - size * 1.9f, 0, 1);
    }
    if (msg) {
        float left = (float)(g_msg_until - now), a = left > 400 ? 1 : left / 400.0f;
        draw_text(g_msg, size + size / 4, w / 2.0f, h * 0.72f, 1, a);
    }
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glPopAttrib();
    glColor4f(1, 1, 1, 1);
}
