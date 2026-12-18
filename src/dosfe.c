/*
 * FX Fighter (DOS) - a DOS-os menük (lásd dosfe.h). A kód a DOS-os FIGHT.EXE függvényeit követi (lapos kép, bázis
 * 0x10000; a címek a megjegyzésekben). Időegység: PIT-órajel (1 193 180 Hz), mint az eredeti 0x34c5f órája.
 */
#include <SDL.h>
#include "glport.h"
#include "touch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "dosfe.h"
#include "audio.h"
#include "fight.h"

#define SCR_W 320
#define SCR_H 200
#define SCR_N (SCR_W * SCR_H)
#define PIT_HZ 1193180u
#define PIT_SEC 0x123333u                   /* az eredeti "1 másodperc" állandója */

static DosFeHost H;

/* ------------------------------------------------------------------ */
/*  Képernyő: egy rajzpuffer, amit a 0x16e48 (BRender double buffer,    */
/*  eszközfüggvény 0x653c0) a képernyőre MÁSOL; a puffer tartalma       */
/*  megmarad a képkockák között. Paletta: a VGA DAC.                    */
/* ------------------------------------------------------------------ */
static uint8_t  g_screen[SCR_N];            /* 0xb8484: a rajzpuffer */
static uint8_t  g_front[SCR_N];             /* ami a képernyőn van (az utolsó kimásolt kép) */
static uint8_t *g_work;                     /* 0xa4378: munkapuffer (képek, elmentett képernyő) */
#define WORK_SIZE 0x100000
static uint8_t  g_palbuf[768];              /* 0xa4468: a paletta árnyékmásolata (R, G, B) */
static uint8_t  g_dac[256][3];              /* a kijelzett paletta (0x59618 állítja) */
static GLuint   g_tex;
static int      g_quit;

/* ---- teszt-üzemmód: virtuális idő, forgatókönyv szerinti bemenet, kép mentése ---- */
static int      g_test, g_test_frames, g_test_limit;
static uint32_t g_vtime;
static unsigned g_script_in[2];
static int      g_script_esc;

int dosfe_testing(void) { return g_test; }

static uint32_t fe_time(void)               /* 0x34c5f */
{
    if (g_test) return g_vtime;
    Uint64 c = SDL_GetPerformanceCounter(), f = SDL_GetPerformanceFrequency();
    return (uint32_t)((c / f) * PIT_HZ + (c % f) * PIT_HZ / f);
}

/* billentyűzet: PC scan kód szerinti állapot (0x3c438: bit 0 = lenyomva, 0x10 = lenyomták az utolsó lekérdezés óta) */
static uint8_t g_keys[256];

static void pump(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) g_quit = 1;
        else if ((e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) && H.scan) {
            int sc = H.scan(e.key.keysym.scancode) & 0xff;
            if (e.type == SDL_KEYDOWN) { if (!e.key.repeat) g_keys[sc] |= 0x11; }
            else g_keys[sc] &= (uint8_t)~1;
        } else if ((e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) &&
                   (e.cbutton.button == SDL_CONTROLLER_BUTTON_B || e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK)) {
            /* kontroller: a B és a Back az Esc (1-es scan kód) */
            if (e.type == SDL_CONTROLLERBUTTONDOWN) g_keys[1] |= 0x11; else g_keys[1] &= (uint8_t)~1;
        }
        if (H.event) H.event(&e);
    }
}

static int key_hit(int sc)                  /* 0x3c438(sc, 0, 0x10) */
{
    if (g_test && sc == 1) { int r = g_script_esc; g_script_esc = 0; return r; }
#ifdef __ANDROID__
    int r = (g_keys[sc] & 0x10) != 0;       /* az érintőgomb lenyomása és felengedése egy képkockába eshet */
#else
    int r = (g_keys[sc] & 0x11) == 0x11;
#endif
    g_keys[sc] &= (uint8_t)~0x10;
    return r;
}

static void test_script(void)
{
    g_script_in[0] = g_script_in[1] = 0;
    const char *s = getenv("FX_DOSFE_INPUT");
    for (const char *p = s; p && *p; ) {
        while (*p == ' ') p++;
        int t = atoi(p);
        const char *c = strchr(p, ':');
        if (!c) break;
        c++;
        size_t len = strcspn(c, " ");
        if (g_test_frames >= t && g_test_frames < t + 3) {
            static const struct { const char *k; unsigned b; } K[] = {
                { "UP", IN_UP }, { "DOWN", IN_DOWN }, { "LEFT", IN_BACK }, { "RIGHT", IN_FWD },
                { "PUNCH", IN_PUNCH }, { "KICK", IN_KICK } };
            int pl = len > 2 && c[0] == 'P' && (c[1] == '1' || c[1] == '2') ? c[1] - '1' : -1;
            if (pl >= 0) {
                for (size_t k = 0; k < sizeof K / sizeof *K; k++)
                    if (strlen(K[k].k) == len - 2 && !strncmp(c + 2, K[k].k, len - 2)) {
                        unsigned b = K[k].b;         /* P2: a bal gomb az "előre" (lásd menu_key) */
                        if (pl == 1 && (b == IN_BACK || b == IN_FWD)) b ^= IN_BACK | IN_FWD;
                        g_script_in[pl] |= b;
                    }
            } else if (len == 3 && !strncmp(c, "ESC", 3) && g_test_frames == t) g_script_esc = 1;
            else if (c[0] == 'K' && g_test_frames == t) g_keys[strtol(c + 1, NULL, 16) & 0xff] |= 0x11;   /* K<hex scan kód>: egy billentyű lenyomása */
        }
        p = c + len;
    }
}

static const DosFeScene *g_scene;             /* a névbeírás 3D jelenete (a host rajzolja a lap alá; a lap 0-s színe átlátszó) */
static const uint8_t *g_under;                /* a 3D réteg alatti lap (pl. a bolygók panorámája), NULL = nincs */
static void (*g_gl3d)(int x, int y, int w, int h);   /* a dosfe saját 3D rétege (a bolygók GL-ben), NULL = nincs */
static void render_page(const uint8_t *pg);
void port_present(void);                      /* main.c: FPS, üzenetek, képmentés a csere előtt */

static void test_dump(void)
{
    const char *path = getenv("FX_DOSFE_SHOT");
    const uint8_t *pg = g_front;                     /* az utoljára kitett kép */
    if ((g_scene && H.scene) || g_gl3d) {            /* 3D jelenet: a GL kép visszaolvasása (az ablak 4:3-as része) */
        render_page(pg);
        int w, h;
        SDL_GL_GetDrawableSize(H.win, &w, &h);
        uint8_t *px = malloc((size_t)w * h * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
        FILE *f = fopen(path, "wb");
        if (f && px) {
            fprintf(f, "P6\n%d %d\n255\n", w, h);
            for (int y = h - 1; y >= 0; y--) fwrite(px + (size_t)y * w * 3, 1, (size_t)w * 3, f);
        }
        if (f) fclose(f);
        free(px);
        printf("dosfe: frame %d -> %s (3D)\n", g_test_frames, path);
        fflush(stdout);
        exit(0);
    }
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
        for (int i = 0; i < SCR_N; i++) fwrite(g_dac[pg[i]], 1, 3, f);
        fclose(f);
    }
    printf("dosfe: frame %d -> %s\n", g_test_frames, path);
    fflush(stdout);
    exit(0);
}

/* egy lap kirakása a mostani palettával */
static void show(const uint8_t *pg)
{
    if (g_test) {
        g_vtime += PIT_HZ / 70;                     /* VGA: 70 képkocka másodpercenként */
        g_test_frames++;
        test_script();
        if (g_test_frames >= g_test_limit) test_dump();
        return;
    }
    pump();
    render_page(pg);
    port_present();
    SDL_GL_SwapWindow(H.win);
}

/* egy 320x200-as lap textúrás négyszögként (a 0-s szín átlátszó, ha alpha0) */
static void page_quad(const uint8_t *pg, int alpha0, GLuint *tex, float ox, float oy, float vw, float vh)
{
    static uint8_t pad[512 * 256 * 4];             /* 320x200 nem kettő hatványa: 512x256-os textúra bal felső sarkába kerül */
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++) {
            const uint8_t v = pg[y * SCR_W + x], *c = g_dac[v];
            uint8_t *d = pad + ((size_t)y * 512 + x) * 4;
            d[0] = c[0]; d[1] = c[1]; d[2] = c[2]; d[3] = alpha0 && !v ? 0 : 255;
        }
    if (!*tex) glGenTextures(1, tex);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, *tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 512, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, pad);
    float u1 = (float)SCR_W / 512.0f, v1 = (float)SCR_H / 256.0f;
    glColor4f(1, 1, 1, 1);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0);   glVertex2f(ox, oy);
    glTexCoord2f(u1, 0);  glVertex2f(ox + vw, oy);
    glTexCoord2f(u1, v1); glVertex2f(ox + vw, oy + vh);
    glTexCoord2f(0, v1);  glVertex2f(ox, oy + vh);
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

static void ortho_begin(int w, int h)
{
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0, w, h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);  glPushMatrix(); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
}

static void ortho_end(void)
{
    glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix(); glMatrixMode(GL_MODELVIEW);
}

/* a lap kirajzolása: alul a g_under lap (ha van), rá a 3D réteg (a host névbeíró jelenete vagy a g_gl3d), legfelül a lap
 * (3D réteg esetén a 0-s színe átlátszó) */
static void render_page(const uint8_t *pg)
{
    int scene = g_scene && H.scene, layered = scene || g_gl3d;
    static GLuint tex_under;
    int w, h;
    SDL_GL_GetDrawableSize(H.win, &w, &h);
    float sc = (float)h / 480.0f;
    if (640.0f * sc > (float)w) sc = (float)w / 640.0f;
    float vw = 640.0f * sc, vh = 480.0f * sc, ox = ((float)w - vw) * 0.5f, oy = ((float)h - vh) * 0.5f;
#ifdef __ANDROID__
    if (g_fx_keyboard) { vw *= 0.51f; vh *= 0.51f; ox = ((float)w - vw) * 0.5f; oy = 0; }   /* a kép a képernyő-billentyűzet fölé kerül */
#endif
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (g_under) { ortho_begin(w, h); page_quad(g_under, 0, &tex_under, ox, oy, vw, vh); ortho_end(); }
    if (layered) {                                  /* a 3D réteg a lap helyén; utána vissza a teljes ablakra */
        if (scene) H.scene(g_scene, (int)(ox + 0.5f), (int)(oy + 0.5f), (int)(vw + 0.5f), (int)(vh + 0.5f));
        else g_gl3d((int)(ox + 0.5f), (int)(oy + 0.5f), (int)(vw + 0.5f), (int)(vh + 0.5f));
        glViewport(0, 0, w, h);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
    }
    ortho_begin(w, h);
    if (layered) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
    page_quad(pg, layered, &g_tex, ox, oy, vw, vh);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    ortho_end();
}

static void flip(void)                      /* 0x16e48: a rajzpuffer kimásolása a képernyőre */
{
    memcpy(g_front, g_screen, SCR_N);
    show(g_front);
}

static void vsync(void) { show(g_front); }  /* 0x13a3e: visszafutás-várás; a kint lévő kép az új palettával látszik */

static int any_key(void)                    /* 0x1b999: bármelyik billentyű */
{
    if (g_test) { int r = g_script_esc; g_script_esc = 0; return r; }
    int hit = 0;
    for (int sc = 1; sc < 256; sc++)
        if ((g_keys[sc] & 0x11) == 0x11) { hit = sc; g_keys[sc] &= (uint8_t)~0x10; }
    return hit;
}

static void cls(void) { memset(g_screen, 0, SCR_N); }

static void wait_until(uint32_t t)          /* "do { now = time(); } while (now < t)" */
{
    if (g_test) { if ((int32_t)(t - g_vtime) > 0) g_vtime = t; return; }
    while (!g_quit && (int32_t)(t - fe_time()) > 0) { pump(); SDL_Delay(1); }
}

/* ---- paletta ---- */
static void dac_set(int i, unsigned rgb)    /* 0x59618 */
{
    g_dac[i & 255][0] = (uint8_t)(rgb >> 16); g_dac[i & 255][1] = (uint8_t)(rgb >> 8); g_dac[i & 255][2] = (uint8_t)rgb;
}
static void pal_from(const uint8_t *img, int n) { memcpy(g_palbuf, img + 0x20, (size_t)n * 3); }        /* 0x1d19a */
static void pal_apply(void) { for (int i = 0; i < 256; i++) memcpy(g_dac[i], g_palbuf + i * 3, 3); }    /* 0x1d11c */
static void pal_black(void) { for (int i = 1; i < 256; i++) dac_set(i, 0); }                            /* 0x1d1ef */
static void pal_flash(const uint8_t *img, int a, int b, int add)                                        /* 0x1d233 */
{
    for (int i = a; i <= b; i++)
        for (int c = 0; c < 3; c++) { int v = add + img[0x20 + i * 3 + c]; g_palbuf[i * 3 + c] = (uint8_t)(v < 0x100 ? v : 0xff); }
}
static void pal_fade(const uint8_t *img, int a, int b, int level)                                       /* 0x1d33b */
{
    for (int i = a; i <= b; i++)
        for (int c = 0; c < 3; c++) g_palbuf[i * 3 + c] = (uint8_t)((img[0x20 + i * 3 + c] * level) / 256);
}

/* ---- képek ---- */
/* 0x138fa: egy .cmp kicsomagolása a megadott helyre (legfeljebb max bájt) */
static int load_into(uint8_t *dst, size_t max, const char *name)
{
    size_t sz, usz;
    const uint8_t *d = pac_get(H.pac, name, &sz);
    uint8_t *u = d ? cmp_decode(d, sz, &usz) : NULL;
    if (!u) { fprintf(stderr, "dosfe: missing %s\n", name); memset(dst, 0, max); return 0; }
    memcpy(dst, u, usz < max ? usz : max);
    free(u);
    return 1;
}
static uint8_t *load_cmp(const char *name)  /* 0x137bd */
{
    size_t sz, usz;
    const uint8_t *d = pac_get(H.pac, name, &sz);
    return d ? cmp_decode(d, sz, &usz) : NULL;
}

/* 0x13b23 + 0x17ee5: egy kép darabja a képernyőre, a 0 átlátszó; xdir = -1: vízszintesen tükrözve,
 * ystep < 1 (az eredetiben -320): függőlegesen tükrözve. A vágás az eredeti szerint. */
static void piece(int x, int y, const uint8_t *src, int w, int stride, int h, int xdir, int ystep)
{
    int ow = w, oh = h;
    if (y < 0) { h += y; if (h <= 0) return; src -= y * 320; y = 0; }
    if (y + h > 200) { h = 200 - y; if (h <= 0) return; }
    if (x < 0) { w += x; if (w <= 0) return; src -= x; x = 0; }
    if (x + w > 320) { w = 320 - x; if (w <= 0) return; }
    uint8_t *dst = g_screen + y * 320 + x;
    int adv = stride - w;
    if ((int16_t)xdir < 1) { src += ow - 1; adv += w * 2; }
    if ((int16_t)ystep < 1) { adv -= 0x280; src += (uint16_t)((oh - 1) * stride); }
    do {
        int n = w;
        do { uint8_t c = *src; src += xdir; if (c) *dst = c; dst++; } while (--n);
        dst += 320 - w;
        src += adv;
    } while (--h);
}

/* 0x13a48: kép a képernyőpuffer egy pontjára, a 0 átlátszó */
static void blit0(uint8_t *dst, const uint8_t *src, int w, int stride, int h)
{
    for (; h > 0; h--, dst += 320, src += stride)
        for (int i = 0; i < w; i++) if (src[i]) dst[i] = src[i];
}
static void clear_rect(uint8_t *dst, int w, int h)         /* 0x13a81 */
{
    for (; h > 0; h--, dst += 320) memset(dst, 0, (size_t)w);
}
/* 0x34d64 (BrPixelmapRectangleCopy): átlátszóság nélküli másolás a képernyőre, vágással */
static void rect_copy(int x, int y, const uint8_t *src, int w, int h)
{
    for (int r = 0; r < h; r++) {
        int yy = y + r;
        if (yy < 0 || yy >= SCR_H) continue;
        int x0 = x < 0 ? -x : 0, x1 = x + w > SCR_W ? SCR_W - x : w;
        if (x1 > x0) memcpy(g_screen + yy * 320 + x + x0, src + r * w + x0, (size_t)(x1 - x0));
    }
}

/* ---- szöveg (0x1f42a, 0x1f576): a betűk a képernyők sprite-lapjának elején vannak (320 széles lap, 14 magas
 * betűk); a 0x96990 betűkészlet-leíró táblái: a jel helye a lapon és a szélessége, a 0x20..0x60 jelekre ---- */
static const int16_t FONT_OFS[65] = {
    4784,4736,0,0,0,0,0,0,0,0,4768,0,0,4750,0,0,4576,4592,4608,4624,4639,4655,4671,4687,4703,4719,4736,0,0,0,0,0,0,
    0,16,32,48,64,80,96,112,128,144,159,175,190,207,223,239,255,271,287,303,4480,4496,4511,4528,4544,4560,0,0,0,0,0,0 };
static const int16_t FONT_W[65] = {
    13,12,13,13,13,13,13,13,13,13,13,13,13,16,13,13,13,13,13,13,14,13,13,13,13,13,12,13,13,13,13,13,13,
    13,13,13,13,13,13,13,13,13,13,13,13,16,13,13,13,14,13,13,13,13,13,16,13,13,13,13,13,13,13,13,0 };
static const uint8_t *g_font;               /* 0x96990[0]: a betűlap */

static int text_width(const char *s)
{
    int w = 0;
    if (!g_font) return 0;
    for (; *s; s++) { unsigned c = (uint8_t)*s; if (c >= 0x20 && c <= 0x60) w += FONT_W[c - 0x20]; }
    return w;
}

/* colour: a betű színeihez adott érték 8-as lépésekben (0x13aa8: a nem 0 pixel + 8 * colour) */
static void text_draw(int x, int y, const char *s, int colour)
{
    if (!g_font) return;
    for (; *s; s++) {
        unsigned c = (uint8_t)*s;
        if (c < 0x20 || c > 0x60) continue;
        int w = FONT_W[c - 0x20];
        const uint8_t *src = g_font + FONT_OFS[c - 0x20];
        for (int r = 0; r < 14; r++) {
            int yy = y + r;
            if (yy < 0 || yy >= SCR_H) continue;
            for (int i = 0; i < w; i++) {
                int xx = x + i;
                uint8_t v = src[r * 320 + i];
                if (v && xx >= 0 && xx < SCR_W) g_screen[yy * 320 + xx] = (uint8_t)(v + 8 * colour);
            }
        }
        x += w;
    }
}

/* ------------------------------------------------------------------ */
/*  Videók: BRPP 1-es verzió, 8 bites 'BVID' folyam (0x33dd2..0x349e0)  */
/*  Darabok (0x346cf): PAL8 paletta; RLEF/RLED futáshossz (0x3469c);    */
/*  AVCF/ALCD 2x2-es blokkok 256 elemű kódkönyvből (0x34621, 0x34593)   */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t *file; size_t size, start, pos;
    int w, h, idx;
    uint8_t *pix;                           /* w * h, megmarad a képkockák között (delta) */
} Vid8;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void vid_close(Vid8 *v) { free(v->file); free(v->pix); memset(v, 0, sizeof *v); }

/* name: "fight/video/xxx.brp" a játék gyökeréhez képest (a videók nincsenek a betöltött adatok között) */
static int vid_open(Vid8 *v, const char *name)
{
    vid_close(v);
    char path[1200], up[256];
    FILE *f = NULL;
    snprintf(path, sizeof path, "%s%s", H.root ? H.root : "", name);
    f = fopen(path, "rb");
    if (!f) {                               /* kis- és nagybetűérzékeny fájlrendszer: FIGHT/VIDEO/XXX.BRP */
        size_t i = 0;
        for (; name[i] && i + 1 < sizeof up; i++) up[i] = (char)(name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 : name[i]);
        up[i] = 0;
        snprintf(path, sizeof path, "%s%s", H.root ? H.root : "", up);
        f = fopen(path, "rb");
    }
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 32) { fclose(f); return 0; }
    v->file = malloc((size_t)n);
    v->size = (size_t)n;
    if (!v->file || fread(v->file, 1, v->size, f) != v->size || memcmp(v->file, "BRPP", 4)) { fclose(f); vid_close(v); return 0; }
    fclose(f);
    uint32_t ns = rd32(v->file + 4);
    size_t p = 12;
    v->idx = -1;
    for (uint32_t i = 0; i < ns && i < 16 && p + 20 <= v->size; i++) {
        const uint8_t *e = v->file + p;
        uint32_t ex = rd32(e + 16);
        if (!memcmp(e, "BVID", 4) && ex >= 16 && p + 36 <= v->size && rd32(e + 32) == 8) {
            v->idx = (int)rd32(e + 4);
            v->w = (int)rd32(e + 24); v->h = (int)rd32(e + 28);
        }
        p += 20 + ex;
    }
    if (v->idx < 0 || v->w <= 0 || v->h <= 0 || v->w > 640 || v->h > 480) { vid_close(v); return 0; }
    v->start = v->pos = p;
    v->pix = calloc((size_t)v->w, (size_t)v->h);
    return v->pix != NULL;
}

static void vid_rewind(Vid8 *v) { v->pos = v->start; }

/* a következő képkocka; palbase: ennyivel tolódnak a színindexek (a választókban 0x80 / 0xc0).
 * 1 = kész egy képkocka, 0 = vége a folyamnak */
static int vid_frame(Vid8 *v, int palbase)
{
    if (!v->file) return 0;
    while (v->pos + 12 <= v->size) {
        uint32_t st = rd32(v->file + v->pos), sz = rd32(v->file + v->pos + 8);
        const uint8_t *c = v->file + v->pos + 12;
        if (st == 0xffffffffu || v->pos + 12 + sz > v->size) break;
        v->pos += 12 + sz;
        if ((int)st != v->idx || sz < 4) continue;
        size_t n = (size_t)v->w * v->h;
        if (!memcmp(c, "PAL8", 4)) {
            int first = c[4] | c[5] << 8, cnt = c[6] | c[7] << 8;
            for (int i = 0; i < cnt && 8 + (size_t)i * 3 + 3 <= sz; i++) {
                const uint8_t *q = c + 8 + i * 3;
                dac_set(first + palbase + i, (unsigned)q[0] << 16 | (unsigned)q[1] << 8 | q[2]);
            }
            continue;
        }
        if (!memcmp(c, "RLEF", 4) || !memcmp(c, "RLED", 4)) {
            const uint8_t *q = c + 4, *e = c + sz;
            size_t o = 0;
            while (o < n && q + 2 <= e) {
                unsigned cnt = q[0], val = q[1];
                q += 2;
                if (!cnt) { o += val; continue; }                   /* kihagyás: az előző kép marad */
                for (; cnt && o < n; cnt--) v->pix[o++] = (uint8_t)(val + palbase);
            }
            return 1;
        }
        if (!memcmp(c, "AVCF", 4) || !memcmp(c, "ALCD", 4)) {
            int delta = c[1] == 'L', bw = v->w / 2, bh = v->h / 2;
            if (sz < 0x404) return 1;
            const uint8_t *book = c + 4, *mask = c + 0x404, *e = c + sz;
            const uint8_t *ix = delta ? mask + ((v->w * v->h + 0x1f) >> 5) : mask;
            unsigned bits = 0, nb = 0;
            for (int by = 0; by < bh; by++)
                for (int bx = 0; bx < bw; bx++) {
                    if (delta) {
                        if (!nb) { if (mask >= e) return 1; bits = *mask++; nb = 8; }
                        int set = bits & 0x80;
                        bits <<= 1; nb--;
                        if (!set) continue;
                    }
                    if (ix >= e) return 1;
                    const uint8_t *b = book + (size_t)*ix++ * 4;
                    uint8_t *d = v->pix + (size_t)(by * 2) * v->w + bx * 2;
                    d[0] = (uint8_t)(b[0] + palbase); d[1] = (uint8_t)(b[1] + palbase);
                    d[v->w] = (uint8_t)(b[2] + palbase); d[v->w + 1] = (uint8_t)(b[3] + palbase);
                }
            return 1;
        }
        return 1;                           /* ismeretlen darab: az eredeti is képkockának veszi */
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/*  Bemenet a menükben                                                  */
/* ------------------------------------------------------------------ */
static unsigned g_deb[2];                   /* 0xa4788: az ütés/rúgás éldetektora */

static unsigned raw_input(int p)
{
    if (g_test) return g_script_in[p];
    return H.input ? H.input(p) : 0;
}

/* Az eredeti billentyű-ESEMÉNYEKET kap (0x12adc gyűrűpuffer): gombnyomásonként egy lépés, nem a lenyomva tartott
 * állapotot. A port szintalapú bemenetéből éleket képez: az irányok lenyomáskor lépnek, majd 0,4 mp után 0,16 mp-enként
 * ismétlődnek; az ütés/rúgás csak lenyomáskor számít. slot: 0, 1 = menu_key (P1, P2), 2, 3 = a választók. */
static struct { unsigned prev; uint32_t next[4]; } g_ed[4];
static unsigned fe_edge(int slot, unsigned in, int prime)
{
    uint32_t now = fe_time();
    unsigned out = 0;
    for (int b = 0; b < 6; b++) {
        unsigned bit = 1u << b;
        if (!(in & bit)) continue;
        if (!(g_ed[slot].prev & bit)) {
            if (!prime) out |= bit;
            if (b < 4) g_ed[slot].next[b] = now + 0x74800;
        } else if (b < 4 && (int32_t)(now - g_ed[slot].next[b]) >= 0) {
            out |= bit;
            g_ed[slot].next[b] = now + 0x30888;
        }
    }
    g_ed[slot].prev = in;
    return out;
}
static unsigned raw_input(int p);
static unsigned merged_input(void)          /* egy játékos mód: bármelyik eszköz (a P2 bal/jobb felcserélve) */
{
    unsigned a = raw_input(0), o = raw_input(1);
    if (o & (IN_FWD | IN_BACK)) o ^= IN_FWD | IN_BACK;
    return a | o;
}
static void ed_prime(void)                  /* a már lenyomott gombok nem számítanak: a képernyő váltásakor hívjuk */
{
    fe_edge(0, raw_input(0), 1); fe_edge(1, raw_input(1), 1);
    fe_edge(2, merged_input(), 1); fe_edge(3, raw_input(1), 1);
}

/* 0x201e8 (0x12adc + 0x1ffda + 0x20114): a két játékos bemenetéből egy menükód:
 * fel 0xc8, le 0xd0, bal 0xcb, jobb 0xcd, ütés vagy rúgás 0x39 (a kódok VAGY-olódnak, mint az eredetiben) */
static uint8_t menu_key(void)
{
    uint8_t k = 0;
    for (int p = 0; p < 2; p++) {
        unsigned in = fe_edge(p, raw_input(p), 0);
        for (unsigned b = 0x10; b <= 0x20; b <<= 1) {
            if (!(in & b)) g_deb[p] &= ~b;
            else if (!(g_deb[p] & b)) g_deb[p] |= b;
            else in ^= b;                       /* nyomva tartva nem ismétlődik */
        }
        if (in & 8) k |= 0xc8;
        if (in & 4) k |= 0xd0;
        if (in & 2) k |= p == 0 ? 0xcb : 0xcd;
        if (in & 1) k |= p == 0 ? 0xcd : 0xcb;
        if (in & 0x30) k |= 0x39;
    }
    return k;
}

/* a képkockák közti lépés (0x982f2 / 0x982f6): az eltelt idő a játéksebesség egységében (alapból 24800 = 48 Hz) */
static int g_acc, g_step = 1;
static int g_unit = 24800;                  /* 0x95bc7 = 0x95baf[sebesség]: 24800, 20800, 17500, 15500 (a beállított játéksebesség) */

static void frame_step(uint32_t t0)
{
    g_acc += (int)(fe_time() - t0);
    g_step = g_acc / g_unit;
    if (g_step < 1) g_step = 1;
    g_acc -= g_step * g_unit;
}

/* ------------------------------------------------------------------ */
/*  Állapot (0xa445c) és a meccsek adatai                               */
/* ------------------------------------------------------------------ */
static int g_state = 9;                     /* 0xa445c */
static int g_fighter[2] = { 1, 4 };         /* 0x9839e, 0x983a2 */
static int g_humans;                        /* 0xa4464: bit 0 = P1 ember, bit 1 = P2 ember */
static int g_phase;                         /* a futó mód lépése a meccsek között (a port állapotgépe) */
static int g_demo_p1 = 0xff;                /* 0x1d915 local_24: a bemutató harcok P1-e körbejár */
static uint8_t g_ladder[9];                 /* 0xb84c0: az 1 játékos mód ellenfelei */
static int g_lad_pos;                       /* 0x9a180 */
static unsigned g_beaten;                   /* 0x967f0: a legyőzött (és a saját) harcosok bitjei */
static int g_lad_wins;                      /* 0x96879 */
static int g_credits[2] = { 4, 4 };         /* 0x9a1de: ennyiszer folytathat a játékos az egy játékos módban */

/* ------------------------------------------------------------------ */
/*  Teljes képernyős videó (0x1bdec)                                    */
/* ------------------------------------------------------------------ */
static const uint8_t *g_csheet;             /* a 0x96880 betűkészlet lapja (alapból a 0xfde0, a regisztrációnál 0x11b20) */
static void ctext(int x, int y, const char *s, int colour);
static int cfg_blink(void) { return (fe_time() >> 14 & 0x1f) < 0xf; }     /* a kijelölt pont villog */
static int g_vid_sfx;                       /* 0x9707b: a következő videó elején szóljon az 1-es bank 1-es hangja */

/* loop: a végén elölről; skippable: gombnyomásra megszakad, de csak min_secs másodperc után.
 * Visszaad: 0 = végigment, 1 = megszakították vagy nincs meg a fájl */
static int play_video(const char *name, int loop, int skippable, int min_secs)
{
    Vid8 v = { 0 };
    if (getenv("FX_NOVIDEO") || !vid_open(&v, name)) { g_vid_sfx = 0; return 1; }
    uint32_t t_next = fe_time(), t_min = t_next + (uint32_t)min_secs * PIT_SEC;
    int res = 0;
    if (g_vid_sfx) sfx_play(1, 1);
    g_vid_sfx = 0;
    while (!res && !g_quit) {
        while (!vid_frame(&v, 0)) {
            if (!loop) { res = 1; break; }
            vid_rewind(&v);
        }
        rect_copy((320 - v.w) / 2, (200 - v.h) / 2, v.pix, v.w, v.h);
        flip();
        wait_until(t_next);
        uint32_t now = fe_time();
        t_next += 0x1369d;                  /* 15 képkocka másodpercenként */
        if (skippable && (any_key() || raw_input(0) || raw_input(1)) && (int32_t)(now - t_min) > 0) {
            g_deb[0] = g_deb[1] = 0;
            res = 2;
        }
    }
    vid_close(&v);
    cls(); flip();
    return res > 1;
}

/* ------------------------------------------------------------------ */
/*  Harcosválasztók (0x241ef egy játékos, 0x24b22 két játékos)           */
/*  Kép: front/select1p.cmp / select2p.cmp, 320x400: felül a háttér,    */
/*  a 168. sortól a nyolc arckép (40 px széles), alul betűk, keretek,   */
/*  az ablak ajtaja. Az ablakban a harcos videója megy (f%d.brp).       */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t  pending;                       /* 0x97d61: melyik harcos videója jön, ha a mostani véget ér (0 = marad) */
    int16_t  cur, target;                   /* 0x97d63, 0x97d67: az arcképsor eltolása és a célja */
    uint8_t  door;                          /* 0x97d6b: az ajtó állapota (1..6) */
    int16_t  doorw;                         /* 0x97d6d: az ajtószárny szélessége: 6 nyitva, 0x30 zárva */
    uint8_t  ok;                            /* 0x97d42: választott */
    uint8_t  doorsnd;                       /* 0x97e35 */
    uint8_t  moving;                        /* local_24 */
    uint8_t  boss;                          /* port-bővítés: a 9-es harcost választotta (Fel nyomva tartva) */
    unsigned in;                            /* 0x97d3a */
    unsigned pend;                          /* az eddig be nem dolgozott gombnyomások (az eredeti gyűrűpuffere) */
    uint32_t hc_t;                          /* 0xa4874: a hendikep állításának ismétlése */
    uint32_t next;                          /* a videó következő képkockájának ideje */
    Vid8     vid;
} SelP;
static SelP    S[2];
static int16_t g_hc[2] = { 3, 3 };          /* 0x97d16: hendikep (két játékos mód) */
static uint8_t g_keep[2];                   /* 0x97d44: a játékos megtartja a harcosát (a választó nem kérdezi) */
static char    g_names[10][17];             /* 0xa487c: a harcosok neve a fighters/fi%d.cmp-ből */
static const uint8_t *g_doorspr;            /* 0x97d51: az ablak ajtaja (két 48 px-es szárny, 96 magas) */

static const char *const SEL_VIDEO[8] = {   /* 0x97d71 */
    "fight/video/f1.brp", "fight/video/f2.brp", "fight/video/f3.brp", "fight/video/f4.brp",
    "fight/video/f5.brp", "fight/video/f6.brp", "fight/video/f7.brp", "fight/video/f8.brp" };

static void names_load(void)                /* 0x23190 */
{
    if (g_names[1][0]) return;
    for (int i = 0; i < 10; i++) {
        char nm[64]; size_t sz; FighterInfo fi;
        snprintf(nm, sizeof nm, "fight/fighters/fi%d.cmp", i);
        const uint8_t *d = pac_get(H.pac, nm, &sz);
        if (d && fighter_info_load(&fi, d, sz)) snprintf(g_names[i], sizeof g_names[i], "%s", fi.name);
    }
}

/* 0x23c6e: az arcképsor a képernyő teljes szélességében, körbeforgatva */
static void sel_strip(const uint8_t *strip, int y, int scroll)
{
    if (scroll != 0x140) blit0(g_screen + y * 320, strip + scroll, 0x140 - scroll, 0x140, 0x20);
    if (scroll != 0) blit0(g_screen + y * 320 + (0x140 - scroll), strip, scroll, 0x140, 0x20);
}

/* 0x23478: balra/jobbra léptet (40 px egy harcos), két játékos módban fel/le a hendikep; 1 = ütés vagy rúgás */
static int sel_input(int p, uint32_t now)
{
    SelP *s = &S[p];
    s->in = s->pend; s->pend = 0;
    if (p == 0) {
        if ((s->in & 1) == 1) { sfx_play(1, 1); s->target += 0x28; }
        if (s->in & 2) { sfx_play(1, 1); s->target -= 0x28; }
    } else {
        if ((s->in & 1) == 1) { sfx_play(p + 1, 1); s->target -= 0x28; }
        if (s->in & 2) { sfx_play(p + 1, 1); s->target += 0x28; }
    }
    if (s->target < 0) { s->target += 0x140; s->cur += 0x140; }
    if (s->target > 0x140) { s->target -= 0x140; s->cur -= 0x140; }
    if (s->in == 4) {
        if (g_state == 0x15 && (int32_t)(now - s->hc_t) > 0) {
            if (--g_hc[p] < 0) g_hc[p] = 0; else sfx_play(p + 1, 1);
            s->hc_t = now + 0x48ccc;
        }
    } else if (s->in == 8 && g_state == 0x15 && (int32_t)(now - s->hc_t) > 0) {
        if (++g_hc[p] < 8) sfx_play(p + 1, 1); else g_hc[p] = 7;
        s->hc_t = now + 0x48ccc;
    }
    if (!(s->in & 0x30)) { s->in = 0; return 0; }
    return 1;
}

/* 0x23de9: az ablak ajtaja. mode 1: az egy játékos ablak (80,25), 2: a két játékos ablakai (12 / 212, 50) */
static void sel_doors(int p, int step, int secs, int mode)
{
    SelP *s = &S[p];
    switch (s->door) {
    case 1:
        sfx_play(p + 1, 2);
        s->door++;
        /* fallthrough */
    case 2:                                 /* nyílik */
        if (s->ok) s->door = 4;
        s->doorw = (int16_t)(s->doorw - step);
        if (s->doorw < 7) { s->doorw = 6; s->door++; }
        break;
    case 4:
        if (!s->doorsnd) { sfx_play(p + 1, 2); s->doorsnd = 1; }
        /* fallthrough */
    case 5:                                 /* csukódik */
        s->doorw = (int16_t)(s->doorw + step * 2);
        if (s->doorw > 0x2f) { s->doorw = 0x30; s->door++; }
        break;
    case 6:                                 /* zárva: lejárt idővel is választottnak számít */
        if (secs == 0) s->ok = 1;
        if (s->ok) s->pending = 0;
        s->doorsnd = 0;
        break;
    }
    if (s->doorw <= 0) return;
    static const uint8_t DX[2] = { 0x0c, 0xd4 };       /* 0x230f8 */
    uint8_t *base = mode == 1 ? g_screen + 0x1f90 : g_screen + 16000 + DX[p];
    blit0(base, g_doorspr + 0x30 - s->doorw, s->doorw, 0x140, 0x60);
    blit0(base + 0x60 - s->doorw, g_doorspr + 0x30, s->doorw, 0x140, 0x60);
}

/* a játékos ablakának videója: 30 képkocka/mp; ha véget ér, elölről, vagy a kijelölt harcosé töltődik be */
static void sel_video(int p, uint32_t now, int palbase)
{
    SelP *s = &S[p];
    if ((int32_t)(now - s->next) < 0) return;
    for (int tries = 0; tries < 3; tries++) {
        int got = vid_frame(&s->vid, palbase);
        s->next = now + 0x9b4e;
        if (got) return;
        if (!s->pending) vid_rewind(&s->vid);
        else {                              /* a kijelölt harcos videója, és nyílik az ajtó */
            vid_open(&s->vid, SEL_VIDEO[(s->pending - 1) & 7]);
            s->pending = 0;
            s->door = 1;
        }
        if (!s->vid.file) return;
    }
}

static void sel_begin(const char *image)
{
    load_into(g_work, 0x1f720, image);
    g_font = g_work + 0xfd20;
    g_doorspr = g_work + 0x12049;
    names_load();
    sfx_stop_all();
    sfx_bank_load(1, "select");
}

/* port-bővítés (boss_playable): ha be van kapcsolva, a választáskor Fel nyomva tartva a 9-es harcos (a főellenség) a választás */
static int boss_enabled(void)
{
    DosFeCfg c;
    if (!H.config) return 0;
    memset(&c, 0, sizeof c);
    H.config(&c, DOSFE_CFG_GET);
    return c.boss;
}

static void boss_pick(SelP *s, unsigned held)
{
    if (!s->ok || s->boss || !(held & IN_UP) || !boss_enabled()) return;
    s->boss = 1;
    vid_close(&s->vid);
    vid_open(&s->vid, "fight/video/f9.brp");       /* a 9-es harcos ajtó-videója megvan az adatok között (az eredetiben nem használt) */
}

/* 0x241ef: visszaad 0-t, ha a játékos választott (g_fighter[0]), 1-et, ha Esc-kel kilépett */
static int select_1p(void)
{
    SelP *s = &S[0];
    int ret = 0, done = 0, keep_acc = g_acc, secs = 1, timeout = 0, fin = 0;
    uint32_t fin_t = 0;
    vid_close(&S[0].vid); vid_close(&S[1].vid);
    memset(S, 0, sizeof S);
    s->target = s->cur = (int16_t)((((g_fighter[0] & 7) - 3) & 7) * 0x28);
    s->doorw = 0x30;
    s->door = 1;
    vid_open(&s->vid, SEL_VIDEO[((g_fighter[0] & 7) - 1) & 7]);    /* az eredeti itt hibával kilép, ha nincs meg */
    sel_begin("fight/front/select1p.cmp");
    const uint8_t *strip = g_work + 0xd520, *marker = g_work + 0x120ac;
    cls();
    clear_rect(g_work + 0x14287, 9, 6);
    flip();
    memcpy(g_screen, g_work + 800, 0x3480 * 4);
    g_deb[0] = g_deb[1] = 0; ed_prime();
    uint32_t t0 = fe_time(), deadline = t0 + 0x234332d;            /* 31 másodperc */
    s->hc_t = S[1].hc_t = t0;
    S[0].next = S[1].next = t0;     /* a videó órája: a 0 kezdőérték a körbeforduló PIT-időnél fél óránként megállította a videót */
    pal_from(g_work, 0x100); pal_apply();
    for (;;) {
        if (done || g_quit) break;
        uint32_t now = fe_time();
        sel_strip(strip, 0xa2, s->cur);
        s->pend |= fe_edge(2, merged_input(), 0);   /* egy játékos módban bármelyik eszköz vezérel: a nyilak (P2) is */
        if (getenv("FX_SELTRACE")) {                /* teszt: 4 mp-enként jobbra lép, kiírja az ajtó és a videó állapotát */
            static int fr, lastdoor = -1, lastpend = -1, steps; static uint32_t tnext;
            ++fr;
            if (!tnext) tnext = now + 3 * PIT_SEC;
            if ((int32_t)(now - tnext) > 0 && steps < 5) { s->pend |= 1; steps++; tnext = now + 3 * PIT_SEC; }
            if (steps >= 5 && (int32_t)(now - tnext) > 0) { ret = 1; break; }
            if (s->door != lastdoor || s->pending != lastpend) {
                printf("sel fr %d door %d pending %d cur %d target %d moving %d vid %s\n", fr, s->door, s->pending, s->cur, s->target, s->moving, s->vid.file ? "van" : "nincs");
                fflush(stdout); lastdoor = s->door; lastpend = s->pending;
            }
        }
        if (key_hit(1)) { cls(); flip(); ret = 1; break; }
        if (!s->ok) {
            if (s->cur == s->target) {
                s->ok = (uint8_t)sel_input(0, now);
                boss_pick(s, merged_input());
                if (s->ok && s->door < 4) s->door = 4;
                if (s->cur == s->target && s->moving) {
                    s->moving = 0;
                    s->pending = (uint8_t)(s->target / 0x28 + 3);
                }
            } else {
                s->moving = 1;
                if (s->door < 4) s->door = 4;
                if (s->cur < s->target) { s->cur = (int16_t)(s->cur + g_step * 2); if (s->target < s->cur) s->cur = s->target; }
                else { s->cur = (int16_t)(s->cur - g_step * 2); if (s->cur < s->target) s->cur = s->target; }
            }
        }
        sel_video(0, now, 0x80);
        if (s->vid.pix) rect_copy(0x58, 0x19, s->vid.pix, s->vid.w, s->vid.h);
        sel_doors(0, g_step, secs, 1);
        const char *nm = g_names[s->boss ? 9 : (s->cur / 0x28 + 2) % 8 + 1];
        clear_rect(g_screen + 0x2d7, 0x52, 0xe);
        text_draw(0x7f - (text_width(nm) >> 1), 2, nm, 0);
        if (!s->boss) blit0(g_screen + 0xc5d0, marker, 0x28, 0x140, 0x24);   /* a 9-es harcos nincs a portrésoron */
        secs = (int32_t)(deadline - now) / (int)PIT_SEC;
        if (secs < 0) {
            secs = 0;
            if (!timeout) { timeout = 1; S[1].door = 4; s->door = 4; }
        }
        char buf[16];
        snprintf(buf, sizeof buf, "%02d", secs);
        clear_rect(g_screen + 0x27b6, 0x1b, 0xe);
        text_draw(0x103 - (text_width(buf) >> 1), 0x1f, buf, 0);
        flip();
        if (s->ok && s->door == 6 && !fin) { fin = 1; fin_t = now + 0x246666; }
        if (fin && (int32_t)(now - fin_t) > 0) done = 1;
        frame_step(now);
    }
    g_acc = keep_acc;
    cls(); flip();
    vid_close(&s->vid);
    if (s->ok) g_fighter[0] = s->boss ? 9 : (s->cur / 0x28 + 2) % 8 + 1;
    sfx_stop_all();
    return ret;
}

/* 0x24b22: két játékos. Felül a P1 arcképsora (a kijelölt a 40. oszlopnál), alul a P2-é (a 240.-nél) */
static int select_2p(void)
{
    int ret = 0, done = 0, keep_acc = g_acc, secs = 1, timeout = 0, fin = 0;
    uint32_t fin_t = 0;
    static const int ADD[2] = { 1, 6 };     /* 0x97e25: az eltolásból a harcos sorszáma */
    static const int VX[2] = { 20, 220 };   /* 0x97e2d: a videó helye */
    static const int HX[2] = { 0x87, 0xac };/* 0x23110: a hendikep számjegyének helye */
    vid_close(&S[0].vid); vid_close(&S[1].vid);
    memset(S, 0, sizeof S);
    S[0].cur = S[0].target = (int16_t)((((g_fighter[0] & 7) - 2) & 7) * 0x28);
    S[1].cur = S[1].target = (int16_t)((((g_fighter[1] & 7) - 7) & 7) * 0x28);
    for (int p = 0; p < 2; p++) {
        S[p].doorw = 0x30;
        S[p].ok = g_keep[p] != 0;
        S[p].door = !S[p].ok;
        vid_open(&S[p].vid, SEL_VIDEO[((g_fighter[p] & 7) - 1) & 7]);
    }
    sel_begin("fight/front/select2p.cmp");
    sfx_bank_load(2, "select");
    const uint8_t *strip = g_work + 0xd520, *marker = g_work + 0x12020;
    cls();
    flip();
    memcpy(g_screen + 0x2a80, g_work + 800, 0x27b0 * 4);
    g_deb[0] = g_deb[1] = 0; ed_prime();
    uint32_t t0 = fe_time(), deadline = t0 + 0x234332d;
    S[0].hc_t = S[1].hc_t = t0;
    S[0].next = S[1].next = t0;     /* a videó órája (lásd az egy játékos választót) */
    pal_from(g_work, 0x100); pal_apply();
    for (;;) {
        if (done || g_quit) break;
        uint32_t now = fe_time();
        sel_strip(strip, 1, S[0].cur);
        sel_strip(strip, 0xa2, S[1].cur);
        S[0].pend |= fe_edge(2, raw_input(0), 0); S[1].pend |= fe_edge(3, raw_input(1), 0);
        if (key_hit(1)) { cls(); flip(); ret = 1; break; }
        for (int p = 0; p < 2; p++) {
            SelP *s = &S[p];
            if (!s->ok) {
                if (s->cur == s->target) {
                    s->ok = (uint8_t)sel_input(p, now);
                    boss_pick(s, raw_input(p));
                    if (s->ok && s->door < 4) s->door = 4;
                    if (s->cur == s->target && s->moving) {
                        s->moving = 0;
                        s->pending = (uint8_t)(s->target / 0x28 + ADD[p] + 1);
                    }
                } else {
                    s->moving = 1;
                    s->door = 4;
                    if (s->cur < s->target) { s->cur = (int16_t)(s->cur + g_step * 2); if (s->target < s->cur) s->cur = s->target; }
                    else { s->cur = (int16_t)(s->cur - g_step * 2); if (s->cur < s->target) s->cur = s->target; }
                }
            }
            sel_video(p, now, p * 0x40 + 0x80);
            if (s->vid.pix) rect_copy(VX[p], 0x32, s->vid.pix, s->vid.w, s->vid.h);
            sel_doors(p, g_step, secs, 2);
        }
        const char *nm = g_names[S[0].boss ? 9 : (S[0].cur / 0x28 + 1) % 8 + 1];
        clear_rect(g_screen + 0xb913, 0x52, 0xe);
        text_draw(0x3b - (text_width(nm) >> 1), 0x94, nm, 0);
        nm = g_names[S[1].boss ? 9 : (S[1].cur / 0x28 + 6) % 8 + 1];
        clear_rect(g_screen + 0xb9db, 0x52, 0xe);
        text_draw(0x103 - (text_width(nm) >> 1), 0x94, nm, 0);
        if (!S[0].boss) blit0(g_screen + 0x168, marker, 0x28, 0x140, 0x24);
        if (!S[1].boss) blit0(g_screen + 0xc670, marker + 0x2d00, 0x28, 0x140, 0x24);
        secs = (int32_t)(deadline - now) / (int)PIT_SEC;
        if (secs < 0) {
            secs = 0;
            if (!timeout) { timeout = 1; S[1].door = 4; S[0].door = 4; }
        }
        char buf[16];
        snprintf(buf, sizeof buf, "%02d", secs);
        clear_rect(g_screen + 0x4413, 0x1b, 0xe);
        text_draw(0xa0 - (text_width(buf) >> 1), 0x36, buf, 0);
        for (int p = 0; p < 2; p++) {
            clear_rect(g_screen + HX[p] + 0x7800, 0xe, 0xe);
            snprintf(buf, sizeof buf, "%d", g_hc[p]);
            text_draw(HX[p], 0x60, buf, 0);
        }
        flip();
        if (S[0].ok && S[1].ok && S[0].door == 6 && S[1].door == 6 && !fin) { fin = 1; fin_t = now + 0x246666; }
        if (fin && (int32_t)(now - fin_t) > 0) done = 1;
        frame_step(now);
    }
    g_acc = keep_acc;
    cls(); flip();
    vid_close(&S[1].vid); vid_close(&S[0].vid);
    if (S[0].ok) g_fighter[0] = S[0].boss ? 9 : (S[0].cur / 0x28 + 1) % 8 + 1;
    if (S[1].ok) g_fighter[1] = S[1].boss ? 9 : (S[1].cur / 0x28 + 6) % 8 + 1;
    sfx_stop_all();
    return ret;
}

/* ------------------------------------------------------------------ */
/*  Kép kirakása be- és kiúsztatással (0x1ba66)                          */
/* ------------------------------------------------------------------ */
static void show_picture(const char *name, int secs)
{
    pal_black();
    cls(); flip();
    (void)menu_key();
    uint8_t *img = load_cmp(name);
    if (!img) return;
    pal_from(img, 0x100);
    memcpy(g_screen, img + 800, SCR_N);
    flip();
    for (int l = 0; l < 0xff && !g_quit; l += 6) { pal_fade(img, 0, 0xff, l); vsync(); pal_apply(); }
    wait_until(fe_time() + (uint32_t)secs * PIT_SEC);
    for (int l = 0xff; l > 0 && !g_quit; l -= 0xc) { pal_fade(img, 0, 0xff, l); vsync(); pal_apply(); }
    cls(); flip();
    free(img);
}

/* ------------------------------------------------------------------ */
/*  Főmenü (ftitle.c, 0x17fd4)                                          */
/* ------------------------------------------------------------------ */
static int g_sel, g_ang;                    /* 0x96868 kijelölt pont, 0x96874 a henger elfordulása (textúrasor) */
static int g_champ_reset;                   /* a két játékos módba lépve a bajnok-sorozat nullázódik (0x9a181 = -1) */
static int g_by;                            /* 0xa4410: a henger y helye */
static uint32_t g_idle;                     /* 0x95df4: az utolsó gombnyomás ideje */
static uint8_t *g_barrel;                   /* 0x9686c: front/barrel.cmp, 112x128 */
static const uint8_t *g_doors;              /* 0x96870: front/doors.cmp pixelei, 320x200 */

/* 0x16e91: a henger sorainak textúrasora (a görbület) */
static const uint8_t BARREL_ROW[48] = {
    6, 11, 14, 16, 18, 20, 22, 24, 25, 27, 28, 30, 31, 32, 34, 35, 36, 38, 39, 40, 41, 42, 43, 44,
    45, 46, 47, 49, 50, 52, 53, 54, 56, 57, 58, 60, 61, 62, 64, 65, 67, 69, 71, 72, 75, 77, 80, 84 };

/* 0x18d3c: a menüpontok felirata a 0x70..0x76-os színekkel van rajzolva; a kijelölté fehér, a többié fekete */
static void title_colours(void)
{
    for (int i = 0; i < 7; i++) dac_set(i + 0x70, 0);
    if ((g_sel & 7) < 6) dac_set((g_sel & 7) + 0x70, 0xffffff);
}

/* 0x18ef3: a henger: a textúra sorai a görbület szerint, a széle felé sötétítve */
static void barrel_draw(int x, int y, int w, int h, int ang, const uint8_t *tex)
{
    uint8_t *dst = g_screen + x + y * 320;
    if (y + h > 200) { h = 200 - y; if (h <= 0) return; }
    for (int r = 0; r < h; r++) {
        const uint8_t *row = tex + (((int)BARREL_ROW[r] + ang) & 0x7f) * 0x70;
        uint8_t *d = dst + r * 320;
        int dark = r < 0x10 ? (0x10 - r) / 3 : r < 0x21 ? -1 : (r - 0x20) / 3;
        for (int i = 0; i < w; i++) {
            int c = row[i];
            if (dark >= 0 && c > 0x75 && c < 0x81) { c -= dark; if (c < 0x76) c = 0x76; }
            d[i] = (uint8_t)c;
        }
    }
}

static void title_barrel(void)              /* 0x18da1 */
{
    barrel_draw(0x68, g_by, 0x70, 0x30, g_ang - 0x23, g_barrel);
    piece(0x50, g_by, g_doors + 0xa0, 0x18, 0x140, 0x38, -1, 0x140);
    piece(0xd8, g_by, g_doors + 0xa0, 0x18, 0x140, 0x38, 1, 0x140);
    piece(0x68, g_by + 0x30, g_doors + 0xb8, 0x38, 0x140, 0x38, -1, 0x140);
    piece(0xa0, g_by + 0x30, g_doors + 0xb8, 0x38, 0x140, 0x38, 1, 0x140);
}

static int title_input(uint8_t *key)        /* 0x17df7 */
{
    uint8_t k = *key;
    if (k < 200) {
        if (k == 0x39) { sfx_play(1, 2); return 1; }
    } else if (k < 0xc9) {
        g_sel--; sfx_play(1, 1); g_idle = fe_time(); title_colours();
    } else if (k == 0xd0) {
        g_sel++; sfx_play(1, 1); g_idle = fe_time(); title_colours();
    }
    *key = 0;
    return 0;
}

static void title_exit(void)                /* 0x18cf4 */
{
    cls(); flip();
    free(g_barrel); g_barrel = NULL;
}

/* visszaad: 0 = az állapot (g_state) be van állítva, -1 = kilépés */
static int title_menu(void)
{
    int l = 0, phase = 0;                   /* local_5c, local_24 */
    uint8_t key = 0, prev;
    sfx_stop_all();
    sfx_bank_load(1, "title");
    sfx_bank_load(2, "title");
    g_humans = 0;
    g_idle = fe_time();
    uint8_t *img = g_work + 64000;          /* a doors.cmp RAW képe: fejléc, paletta, pixelek */
    load_into(img, 0xfd20, "fight/front/doors.cmp");
    g_barrel = load_cmp("fight/front/barrel.cmp");
    if (!g_barrel) g_barrel = calloc(1, 112 * 128);
    g_doors = g_work + 64800;
    pal_from(img, 0x100); pal_apply();
    cls(); flip(); cls(); flip();
    g_deb[0] = g_deb[1] = 0; ed_prime();
    g_by = 0xf0;
    g_step = 1;
    title_colours();
    g_sel &= 7;
    g_ang &= 0x7f;
    for (;;) {
        if (g_quit) { title_exit(); return -1; }
        uint32_t now = fe_time();           /* 0x9a13f */
        switch (phase) {
        case 0:
            cls();
            phase = 1; l = 0x9f;
            break;
        case 1:                             /* a négy ajtónegyed becsúszik a sarkokból */
            l -= g_step * 3;
            if (l < 1) l = 0;
            piece(-l, -l, g_doors, 0xa0, 0x140, 100, 1, 0x140);
            piece(l + 0xa0, -l, g_doors, 0xa0, 0x140, 100, -1, 0x140);
            piece(-l, l + 100, g_doors, 0xa0, 0x140, 100, 1, -0x140);
            piece(l + 0xa0, l + 100, g_doors, 0xa0, 0x140, 100, -1, -0x140);
            if (l < 1) {
                memcpy(g_work, g_screen, SCR_N);
                phase = 2; l = 0;
                sfx_play(1, 6); sfx_play(2, 5);
            }
            break;
        case 2:                             /* oldalsó elemek kétoldalról */
            memcpy(g_screen, g_work, SCR_N);
            l += g_step * 3;
            if (l > 0x9f) l = 0xa0;
            piece(l - 0xa0, 0, g_doors + 0x46a0, 0xa0, 0x140, 0x2c, 1, -0x140);
            piece(l - 0x50, 0x2c, g_doors + 0xf0, 0x50, 0x140, 0x38, 1, -0x140);
            piece(0x140 - l, 0, g_doors + 0x46a0, 0xa0, 0x140, 0x2c, -1, -0x140);
            piece(0x140 - l, 0x2c, g_doors + 0xf0, 0x50, 0x140, 0x38, -1, -0x140);
            piece(l - 0xa0, 0x9c, g_doors + 0x46a0, 0xa0, 0x140, 0x2c, 1, 0x140);
            piece(l - 0x50, 100, g_doors + 0xf0, 0x50, 0x140, 0x38, 1, 0x140);
            piece(0x140 - l, 0x9c, g_doors + 0x46a0, 0xa0, 0x140, 0x2c, -1, 0x140);
            piece(0x140 - l, 100, g_doors + 0xf0, 0x50, 0x140, 0x38, -1, 0x140);
            if (l > 0x9f) {
                phase = 3;
                memcpy(g_work, g_screen, SCR_N);
                l = 0;
                sfx_play(1, 6); sfx_play(2, 5);
            }
            break;
        case 3:                             /* felső és alsó elemek */
            l += g_step * 2;
            if (l > 0x60) l = 0x61;
            memcpy(g_screen, g_work, SCR_N);
            piece(0x18, l - 0x20, g_doors + 0xc800, 0x60, 0x140, 0x28, 1, 0x140);
            piece(200, l - 0x20, g_doors + 0xc800, 0x60, 0x140, 0x28, -1, 0x140);
            piece(0x78, l - 0x20, g_doors + 0xc840, 0x28, 0x140, 0x28, 1, 0x140);
            piece(0xa0, l - 0x20, g_doors + 0xc840, 0x28, 0x140, 0x28, -1, 0x140);
            piece(0x30, l - 0x48, g_doors + 0x9618, 0x18, 0x140, 0x28, 1, 0x140);
            piece(0x30, l - 0x70, g_doors + 0x9600, 0x18, 0x140, 0x28, 1, 0x140);
            piece(0xf7, l - 0x48, g_doors + 0x9618, 0x18, 0x140, 0x28, 1, 0x140);
            piece(0xf7, l - 0x70, g_doors + 0x9600, 0x18, 0x140, 0x28, 1, 0x140);
            piece(0x18, 200 - l, g_doors + 0xc800, 0x60, 0x140, 0x28, 1, -0x140);
            piece(200, 200 - l, g_doors + 0xc800, 0x60, 0x140, 0x28, -1, -0x140);
            piece(0x78, 200 - l, g_doors + 0xc840, 0x28, 0x140, 0x28, 1, -0x140);
            piece(0xa0, 200 - l, g_doors + 0xc840, 0x28, 0x140, 0x28, -1, -0x140);
            piece(0x30, 0x118 - l, g_doors + 0x9618, 0x18, 0x140, 0x28, 1, 0x140);
            piece(0x30, 0xf0 - l, g_doors + 0x9600, 0x18, 0x140, 0x28, 1, 0x140);
            piece(0xf7, 0x118 - l, g_doors + 0x9618, 0x18, 0x140, 0x28, 1, 0x140);
            piece(0xf7, 0xf0 - l, g_doors + 0x9600, 0x18, 0x140, 0x28, 1, 0x140);
            if (l > 0x60) {
                phase = 4;
                memcpy(g_work, g_screen, SCR_N);
                l = 0;
                sfx_play(1, 6);
            }
            break;
        case 4:                             /* palettavillanás, aztán a logó */
            for (int a = 0; a < 200 && !g_quit; a += 0x14) { pal_flash(img, 0, 0xff, a); vsync(); pal_apply(); }
            for (int a = 200; a > 0 && !g_quit; a -= 10) { pal_flash(img, 0, 0xff, a); vsync(); pal_apply(); }
            vsync();
            pal_from(img, 0x100); pal_apply();
            piece(0x40, 0x3a, g_doors + 0xc370, 0xb0, 0x140, 0x2c, 1, 0x140);
            memcpy(g_work, g_screen, SCR_N);
            l = 0;
            phase = 5;
            sfx_play(1, 3);
            break;
        case 5:
            l += g_step;
            if (l > 0x36) l = 0x37;
            memcpy(g_screen, g_work, SCR_N);
            if (l > 0x36) { l = 0xa0; phase = 6; }
            break;
        case 6:
            piece(0x30, 0x68, g_doors + 0x9660, 0xdc, 0x140, 0x24, 1, 0x140);
            memcpy(g_work, g_screen, SCR_N);
            l = 0xa0;
            g_ang = g_sel << 4;
            g_idle = fe_time();
            sfx_play(1, 3); sfx_play(2, 4);
            phase = 7;
            title_colours();
            break;
        case 7:                             /* a henger feljön és a kijelölt pontra fordul */
            memcpy(g_screen, g_work, SCR_N);
            if (g_by < 0x8d) g_by = 0x8c;
            else { g_by -= g_step; g_ang = g_by - 0x8c; }
            if (g_ang < g_sel * 0x10) g_ang += g_step;
            if (g_sel * 0x10 < g_ang) g_ang -= g_step;
            title_barrel();
            if ((g_sel & 7) >= 5) {         /* a három üres pontot átugorja, abba az irányba, amerre forog */
                if (g_ang < g_sel * 0x10) g_sel++; else g_sel--;
                title_colours();
            }
            break;
        }
        { uint8_t k2 = menu_key(); if (k2) key = k2; }      /* az élképzés a menu_key-ben van (fe_edge) */
        prev = key;
        if (title_input(&key)) {
            switch (g_sel & 7) {
            case 0: g_humans = 1; g_state = 0x14; title_exit(); return 0;
            case 1: g_humans = 3; g_state = 0x15; g_champ_reset = 1; title_exit(); return 0;
            case 2: g_state = 0x16; title_exit(); return 0;
            case 3: g_state = 0xf; title_exit(); return 0;
            case 4: title_exit(); return -1;
            }
        }
        flip();
        if ((int32_t)(now - g_idle) > 10000000) break;   /* előjelesen: a g_idle a képkocka közben frissülhet (now után), az eredeti durva órájával ez nem fordult elő */
        if (key_hit(1)) {                   /* Esc: a QUIT pontra ugrik */
            g_sel = 4;
            title_colours();
            g_idle = fe_time();
        }
        frame_step(now);
    }
    if (getenv("FX_AUTOTEST")) { printf("dosfe: title idle -> demo (%u ms)\n", (unsigned)(fe_time() - g_idle) / 1193u); fflush(stdout); }
    g_state = 0xe;                          /* 8,4 mp tétlenség: bemutató */
    title_exit();
    return 0;
}

/* ------------------------------------------------------------------ */
/*  "Terminál": betűnként kiíródó szöveg (0x19170, 0x191c8, 0x19573,    */
/*  0x198c7). 8x8-as jelek a képernyők sprite-lapjának elején (40 jel    */
/*  egy sorban, a 0x20-as jeltől); a szöveg a háttérkép egy részére      */
/*  íródik, onnan kerül a képernyőre.                                   */
/* ------------------------------------------------------------------ */
static struct {
    int cols, rows, col, row;               /* 0x96cc4, 0x96cc5, 0xa4783, 0xa4782 */
    uint32_t next, delay;                   /* 0x96cc6: a következő jel ideje, 0x96cc0: a jelek közti idő */
    const char *txt;                        /* 0xa477c */
} T;

static void term_init(int cols, int rows, uint32_t now, uint32_t delay)
{
    T.cols = cols; T.rows = rows; T.col = T.row = 0; T.next = now; T.delay = delay; T.txt = "";
}

static uint8_t *term_at(uint8_t *buf) { return buf + T.col * 8 + T.row * 0xa00; }

/* 0x191c8: a kurzor az adott helyre áll, és innen íródik ki a szöveg */
static void term_goto(uint8_t *buf, const uint8_t *font, int col, int row, const char *text)
{
    blit0(term_at(buf), font, 8, 0x140, 8);
    T.row = row; T.col = col; T.txt = text;
}

/* 0x19573: az esedékes jelek kiírása; 1, ha a szöveg végére ért (ilyenkor a kurzor villog) */
static int term_type(const uint8_t *font, uint8_t *buf, uint32_t now)
{
    int done = 0;
    while ((int32_t)(now - T.next) >= 0 && !done) {
        if (!*T.txt) { done = 1; break; }
        unsigned c = (uint8_t)(*T.txt - 0x20);
        if (c == 0x5c) {                    /* '|': új sor, az utolsó sorban görgetés */
            blit0(term_at(buf), font, 8, 0x140, 8);
            T.col = 0;
            if (T.row < T.rows) T.row++;
            else blit0(buf, buf + 0xa00, T.cols << 3, 0x140, T.rows * 8 + 8);
        } else {
            blit0(term_at(buf), font + (c / 0x28) * 0xa00 + (c % 0x28) * 8, 8, 0x140, 8);
            T.col++;
        }
        T.next = now + T.delay;
        T.txt++;
        blit0(term_at(buf), font + 0x1478, 8, 0x140, 8);        /* a kurzor (teli négyzet) */
    }
    if (done) blit0(term_at(buf), ((now / 0x1369d) & 2) ? font + 0x1478 : font, 8, 0x140, 8);
    return done;
}

/* 0x198c7: a kurzor előtti jelek fényesebbek: a "colour" színű pixelekhez a tábla értéke adódik.
 * A tábla 32 elemű, de az eredeti túlolvas rajta (kész szövegnél és a sor elején): az utána álló bájtok is itt vannak */
static void term_glow(uint8_t *scr, int done, uint8_t colour)
{
    static const uint8_t GLOW[96] = {       /* 0x96cca */
        1,1,1,2,2,2,3,3,3,4,4,4,4,5,5,5,5,6,6,6,6,7,7,7,7,7,7,7,7,7,7,7,1,4,0,194,255,30,0,110,0,78,0,110,110,42,128,129,
        130,74,0,182,0,6,1,214,0,110,110,42,131,132,133,250,0,86,1,166,1,134,1,110,110,42,134,135,136,130,1,238,1,62,2,14,
        2,110,110,42,137,138,139,0,0,0,0,0 };
    uint8_t *p = scr + T.row * 0xa00;
    int x0 = T.col * 8 - 0x18, k0 = 0;
    if (x0 < 0) { k0 = -x0; x0 = 0; }
    if (done) { x0 += 0x18; k0 += 0x18; }
    for (int r = 0; r < 8; r++)
        for (int x = x0, k = k0; x < x0 + 0x20; x++, k++) {
            uint8_t *q = p + r * 0x140 + x;
            if (q >= g_screen && q < g_screen + SCR_N && k < 96 && *q == colour) *q = (uint8_t)(*q + GLOW[k]);
        }
}

/* ------------------------------------------------------------------ */
/*  Statisztika a két játékos módban (0x1d789 könyvelés, 0x1c79b kép)    */
/* ------------------------------------------------------------------ */
static int16_t g_stat_w[2][10], g_stat_l[2][10];    /* 0xb7fbc: játékosonként és harcosonként győzelem, vereség */
static int g_champ = -1, g_streak;                  /* 0x9a181: az utolsó győztes, 0x9a183: sorozatban nyert meccsei */

static void stats_update(int winner)        /* 0x1d789 (a menetenkénti számlálók nélkül, azok nem látszanak sehol) */
{
    int loser = winner ^ 1;
    g_stat_w[winner][g_fighter[winner] % 10]++;
    g_stat_l[loser][g_fighter[loser] % 10]++;
    if (winner == g_champ) g_streak++;
    else { g_champ = winner; g_streak = 1; }
}

static void stats_screen(void)              /* 0x1c79b */
{
    static const int COL[2] = { 4, 0x1c }, CCOL[2] = { 3, 0x1b };      /* 0x19138, 0x19148 */
    static char buf[48];
    int phase = 0, done = 0, f = 0, pl = 0, tw[2] = { 0, 0 }, tl[2] = { 0, 0 };
    music_play(0x1e);
    load_into(g_work, 0x1f720, "fight/front/statistx.cmp");
    names_load();
    const uint8_t *font = g_work + 0xfd20;
    uint8_t *tb = g_work + 0xd28;           /* a szövegmező a háttérkép (8,8) pontjától */
    pal_from(g_work, 0x100); pal_apply();
    memcpy(g_screen, g_work + 800, 0x3e30 * 4);
    uint32_t now = fe_time();
    term_init(0x26, 0x16, now, 0x1369);
    term_goto(tb, font, 0, 0, "");
    g_deb[0] = g_deb[1] = 0;
    (void)any_key();
    for (;;) {
        if (g_quit) break;
        switch (phase) {
        case 0: term_goto(tb, font, 0xe, 1, "STATISTICS"); phase++; f = 1; break;
        case 1: if (done) { term_goto(tb, font, 3, 4, "PLAYER 1                PLAYER 2"); phase++; } break;
        case 2: if (done) { term_goto(tb, font, 4, 5, "  W   L    CHARACTER      W   L"); phase++; f = 1; } break;
        case 3:
            if (done) {
                if (f < 9) { term_goto(tb, font, 0x10, f + 6, g_names[f]); f++; }
                else phase++;
            }
            break;
        case 4: term_goto(tb, font, 0x10, 0x10, "TOTAL"); phase++; f = 1; pl = 0; break;
        case 5:
            if (done) {
                if (f < 9) {
                    snprintf(buf, sizeof buf, "%3d %3d", g_stat_w[pl][f], g_stat_l[pl][f]);
                    term_goto(tb, font, COL[pl], f + 6, buf);
                    if (pl) f++;
                    pl ^= 1;
                } else phase++;
            }
            break;
        case 6:
            tw[0] = tw[1] = tl[0] = tl[1] = 0;
            for (int i = 1; i < 9; i++) for (int p = 0; p < 2; p++) { tw[p] += g_stat_w[p][i]; tl[p] += g_stat_l[p][i]; }
            phase++; f = 0;
            /* fallthrough */
        case 7:
            if (done) {
                if (f < 2) {
                    snprintf(buf, sizeof buf, "%3d %3d", tw[f], tl[f]);
                    term_goto(tb, font, COL[f], 0x10, buf);
                    f++;
                } else phase++;
            }
            break;
        case 8:
            if (done) {
                if (g_champ < 0) term_goto(tb, font, 0, 0x12, "                                      ");
                else {
                    if (g_streak < 2) snprintf(buf, sizeof buf, "CHAMPION!");
                    else snprintf(buf, sizeof buf, "%3d WINS", g_streak);
                    term_goto(tb, font, CCOL[g_champ], 0x12, buf);
                }
                phase++;
            }
            break;
        case 9: if (done) { term_goto(tb, font, 8, 0x15, "F1 - RESET STATISTICS"); phase++; } break;
        case 10: phase++; break;
        case 0xb:
            if (done) { term_goto(tb, font, 0, 0x16, ""); phase++; }
            g_deb[0] = g_deb[1] = 0;
            T.delay = 0x1369;
            break;
        }
        int key = any_key();
        unsigned in = raw_input(0) | raw_input(1);
        if (phase < 0xc) {
            if (in || key) T.delay = 0;     /* gombnyomásra a szöveg azonnal kiíródik */
        } else if (in || key) {
            if (key != 0x3b) break;         /* F1: a statisztika törlése, a számok újra kiíródnak */
            memset(g_stat_w, 0, sizeof g_stat_w); memset(g_stat_l, 0, sizeof g_stat_l);
            g_champ = -1; g_streak = 0;
            phase = 5; f = 1; pl = 0;
        }
        done = term_type(font, tb, now);
        blit0(g_screen + 0xa08, tb, 0x130, 0x140, 0xb0);
        term_glow(g_screen + 0xa08, done, 0x20);
        flip();
        now = fe_time();
    }
    cls(); flip();
}

/* ------------------------------------------------------------------ */
/*  Rekordok (0x1cf93): front/hiscore.cmp; hívásonként váltakozva a     */
/*  „TOP TEN BEST COMBOS” (0x1ce64) és a legjobb idők görgetett listája  */
/*  (0x30d17, 20 sor), 8 mp vagy gombnyomásig. A névbeírás (0x311d8) a   */
/*  betűk 3D-s kerekén (fonts/letters.dat) forgatva választ (wheel_*).   */
/* ------------------------------------------------------------------ */
typedef struct { char name[12]; int32_t time; char chr[12]; } HiRec;     /* 0x1c bájt (0x9a292) */
static HiRec g_hi[20];
static int g_hi_ok;
static uint16_t g_combo[10] = { 2307, 1026, 514, 770, 1282, 1793, 1025, 2049, 1537, 257 };   /* 0x9a16c: harcos << 8 | találat */

/* DOS FUN_0001d623: a meccs végén (győzelemnél) a két játékos legjobb kombója bekerül a top 10-be. A ciklus a
 * helyeken belül halad, és minden helyen előbb az 1., aztán a 2. játékost nézi; a beszúrás a találatot (+1) menti.
 * (A DOS-kód szerinti egyezést nem próbáltuk ki élőben.) */
void dosfe_combo_record(const int best[2])
{
    for (int i = 0; i < 10; i++)
        for (int p = 0; p < 2; p++) {
            if ((g_combo[i] & 0xff) < best[p] + 1) {
                for (int k = 9; k > i; k--) g_combo[k] = g_combo[k - 1];
                g_combo[i] = (uint16_t)((g_fighter[p] << 8) | ((best[p] + 1) & 0xff));
                return;
            }
        }
}
int64_t dosfe_total_pit;                    /* a ladder meccseinek összideje PIT-órajelben (a main.c gyűjti; 0xb8434 + 0xb8438) */

static void pref_path(char *out, size_t n, const char *name)
{
    const char *d = getenv("FX_PREFDIR");
    if (d) { snprintf(out, n, "%s/%s", d, name); return; }
    char *pp = SDL_GetPrefPath("FXFighter", "DOS");
    snprintf(out, n, "%s%s", pp ? pp : "", name);
    if (pp) SDL_free(pp);
}

static void hi_path(char *out, size_t n) { pref_path(out, n, "hiscores.dat"); }

/* AUTOSAVE STATS: a statisztika (0xb7fbc) a DOS-os fight/statinfo.dat formátumában, a beállítások mappájában.
 * 2 játékos × 9 harcos × 0x18 bájt: +0 győzelem, +2 vereség (int16), utána öt menetszámláló (int32, a port nem vezeti őket,
 * a beolvasottakat változatlanul visszaírja); minden bájt ~b + 7 (0x1c58a ment, 0x1c67c tölt) */
static uint8_t g_stat_rest[2][9][20];

static void stats_load(int autosave)        /* 0x1c67c: kikapcsolt mentésnél nulláz (0x1d5a3) */
{
    memset(g_stat_rest, 0, sizeof g_stat_rest);
    if (!autosave) return;
    char p[1100]; pref_path(p, sizeof p, "statinfo.dat");
    FILE *f = fopen(p, "rb");
    if (!f) return;
    uint8_t r[0x18];
    for (int pl = 0; pl < 2; pl++)
        for (int k = 0; k < 9; k++) {
            if (fread(r, 1, sizeof r, f) != sizeof r) { fclose(f); return; }
            for (int i = 0; i < 0x18; i++) r[i] = (uint8_t)~(uint8_t)(r[i] - 7);
            g_stat_w[pl][k] = (int16_t)(r[0] | r[1] << 8);
            g_stat_l[pl][k] = (int16_t)(r[2] | r[3] << 8);
            memcpy(g_stat_rest[pl][k], r + 4, 20);
        }
    fclose(f);
}

static void stats_save(void)                /* 0x1c58a */
{
    char p[1100]; pref_path(p, sizeof p, "statinfo.dat");
    FILE *f = fopen(p, "wb");
    if (!f) return;
    uint8_t r[0x18];
    for (int pl = 0; pl < 2; pl++)
        for (int k = 0; k < 9; k++) {
            r[0] = (uint8_t)g_stat_w[pl][k]; r[1] = (uint8_t)((uint16_t)g_stat_w[pl][k] >> 8);
            r[2] = (uint8_t)g_stat_l[pl][k]; r[3] = (uint8_t)((uint16_t)g_stat_l[pl][k] >> 8);
            memcpy(r + 4, g_stat_rest[pl][k], 20);
            for (int i = 0; i < 0x18; i++) r[i] = (uint8_t)(~r[i] + 7);
            fwrite(r, 1, sizeof r, f);
        }
    fclose(f);
}

/* kilépés a menükből (0x1d915 vége): bekapcsolt AUTOSAVE STATS mellett ment */
static int dosfe_quit(void)
{
    if (H.config) { DosFeCfg c; H.config(&c, DOSFE_CFG_GET); if (c.autosave) stats_save(); }
    return DOSFE_QUIT;
}

static void hi_load(void)
{
    if (g_hi_ok) return;
    static const char *const N[20] = { "STE","SIM","DAV","SCT","NIN","ADR","PLS","OLF","JEZ","PSE","AIN","CAN","AOW","DGY","NIK","CLV","KEN","NIN","TNY","JER" };
    static const char *const C[20] = { "VENAM","CYBEN","JAKE","KIKO","VENAM","ASHRAF","MAGNON","CYBEN","SHEBA","MAGNON",
                                       "CYBEN","SHEBA","SIREN","KIKO","VENAM","ASHRAF","MAGNON","VENAM","SIREN","ASHRAF" };
    for (int i = 0; i < 20; i++) {          /* az EXE kezdőértékei (0x9a292) */
        memset(&g_hi[i], 0, sizeof g_hi[i]);
        snprintf(g_hi[i].name, sizeof g_hi[i].name, "%s", N[i]);
        g_hi[i].time = 0x7fffffff;
        snprintf(g_hi[i].chr, sizeof g_hi[i].chr, "%s", C[i]);
    }
    char p[1100]; hi_path(p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (f) { HiRec t[20]; if (fread(t, sizeof t[0], 20, f) == 20) memcpy(g_hi, t, sizeof g_hi); fclose(f); }
    g_hi_ok = 1;
}

static void hi_save(void)                   /* 0x31cd3 */
{
    char p[1100]; hi_path(p, sizeof p);
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(g_hi, sizeof g_hi[0], 20, f); fclose(f); }
}

/* 0x30fbd: szöveg a g_font betűivel, függőlegesen a 0x27..0xb6 sorok közé vágva */
static void text_clip(int x, int y, const char *s)
{
    if (!g_font) return;
    for (; *s; s++) {
        unsigned c = (uint8_t)*s;
        if (c < 0x20 || c > 0x60) continue;
        int w = FONT_W[c - 0x20];
        const uint8_t *src = g_font + FONT_OFS[c - 0x20];
        for (int r = 0; r < 14; r++) {
            int yy = y + r;
            if (yy < 0x27 || yy >= 0xb6 || yy >= SCR_H) continue;
            for (int i = 0; i < w; i++) {
                uint8_t v = src[r * 320 + i];
                if (v && x + i >= 0 && x + i < SCR_W) g_screen[yy * 320 + x + i] = v;
            }
        }
        x += w;
    }
}

static void hi_row(int y, int i, const char *namebuf)     /* 0x30e79: y a sor teteje a 0x28 előtt */
{
    char b[32];
    snprintf(b, sizeof b, "%2d", i + 1);
    text_clip(4, y + 0x28, b);
    text_clip(0x2c, y + 0x28, namebuf ? namebuf : g_hi[i].name);
    int mins = (int)((int64_t)g_hi[i].time / 72000000);
    if (mins) { snprintf(b, sizeof b, "%2d", mins); text_clip(0x6c, y + 0x28, b); }
    snprintf(b, sizeof b, "%2.2d", (int)((int64_t)g_hi[i].time / 1200000) - mins * 60);
    text_clip(0x90, y + 0x28, b);
    text_clip(0xd0, y + 0x28, g_hi[i].chr);
}

/* 0: végigment, -1: gombnyomás */
static int hiscore_screen(void)
{
    static int which;                       /* 0x9707c */
    char b[40];
    which ^= 1;
    hi_load(); names_load();
    music_play(0);
    load_into(g_work, 0x1f720, "fight/front/hiscore.cmp");
    pal_from(g_work, 0x100); pal_apply();
    g_font = g_work + 0xfd20;
    uint32_t t0 = fe_time(), now = t0;
    int ret = 0, ph = 0, scroll = 0, timer = 0, a4c2 = 0;
    g_step = 1;
    (void)any_key();
    while (!ret && !g_quit) {
        memcpy(g_screen, g_work + 800, 0x3e30 * 4);
        if (which == 0) {                   /* 0x30d17 */
            int done = 0;
            if (a4c2 == 0) { if (timer > 0xbe) { a4c2 = 2; scroll = 1; } timer += 2; }
            else { a4c2 += 2; scroll = a4c2 >> 1; }
            if (scroll > 0xb2) scroll = 0xb2;
            if (scroll == 0xb2 && (timer += g_step, timer > 400)) done = 1;
            if (!done) {
                text_draw(0x26, 0xc, "NAME", 0); text_draw(0x70, 0xc, "TIME", 0); text_draw(0xbe, 0xc, "CHARACTER", 0);
                for (int l = scroll; l < scroll + 0xa0; l += 0x10) {
                    int row = l >> 4;
                    if (row < 20) hi_row(((l | 0xf) ^ 0xf) - scroll, row, NULL);
                }
            } else ret = 1;
        } else {                            /* 0x1ce64 */
            text_draw(0x20, 6, "TOP TEN BEST COMBOS", 0);
            for (int i = 0; i < 10; i++) {
                int ch = (g_combo[i] & 0xf00) >> 8, hits = g_combo[i] & 0xff;
                snprintf(b, sizeof b, "%2d", i + 1);
                text_draw(0x10, i * 16 + 0x20, b, 0);
                text_draw(0x3a, i * 16 + 0x20, g_names[ch], 0);
                snprintf(b, sizeof b, hits == 1 ? "%3d HIT" : "%3d HITS", hits);
                text_draw(0xc0, i * 16 + 0x20, b, 0);
            }
        }
        if ((int32_t)(now - t0) >= 0x919998) ret = 1;
        if (any_key() || raw_input(0) || raw_input(1)) ret = -1;
        flip();
        frame_step(now);
        now = fe_time();
        (void)ph;
    }
    cls(); flip();
    return ret < 0 ? -1 : 0;
}

/* ---- névbeírás: a betűkerék elemei (a 0x31841 szerint): A..Z, ! - * szóköz, törlés, vége ---- */
static const char *const HI_ITEM[32] = { "A","B","C","D","E","F","G","H","I","J","K","L","M","N","O","P","Q","R","S","T","U","V","W","X","Y","Z",
                                         "!","-","*","SP","<","END" };

/* a játékos ideje (PIT) bekerül-e a listába; ha igen, a névbeírás után ment. Visszatérés: -1 = Esc */
static void wheel_load(void);                 /* a 3D betűkerék (lent, a bolygók raszterezője után) */
static void wheel_draw(float cur, int sel, float pop);

static int hi_name_entry(int fighter, int64_t total)
{
    hi_load(); names_load();
    int t = total > 0x7ffffffe ? 0x7ffffffe : (int)total;
    int rank = 0;
    while (rank < 20 && g_hi[rank].time < t) rank++;
    if (rank >= 20) return 0;
    for (int i = 19; i > rank; i--) g_hi[i] = g_hi[i - 1];
    memset(&g_hi[rank], 0, sizeof g_hi[rank]);
    g_hi[rank].time = t;
    snprintf(g_hi[rank].chr, sizeof g_hi[rank].chr, "%s", g_names[fighter]);
    char nm[4] = { 0, 0, 0, 0 };
    load_into(g_work, 0x1f720, "fight/front/hiscore.cmp");
    pal_from(g_work, 0x100); pal_apply();
    g_font = g_work + 0xfd20;
    int sel = 0, len = 0, ret = 0, hold = 0;
    float cur = 0, pop = 0;                         /* a kerék állása (betűben) és a megerősített betű kiugrása */
    DosFeScene scn = { fighter, 0, 0, 0 };
    if (H.scene && !getenv("FX_NOSCENE")) g_scene = &scn;   /* a 3D jelenet a hostban (0-s aréna, a győztes harcos, a betűkerék) */
    else wheel_load();
    g_deb[0] = g_deb[1] = 0; ed_prime(); (void)any_key();
    while (!g_quit) {
        if (key_hit(1)) { ret = -1; break; }
        uint8_t k = menu_key();
        if (!hold) {
            if (k == 0xcb) { sel = (sel + 31) & 31; sfx_play(1, 1); }
            else if (k == 0xcd) { sel = (sel + 1) & 31; sfx_play(1, 1); }
            else if (k == 0x39) {
                sfx_play(1, 1); pop = 1.0f;
                if (sel == 31) len = 3;             /* END */
                else if (sel == 30) { if (len > 0) nm[--len] = 0; }
                else { nm[len++] = sel < 26 ? (char)('A' + sel) : sel == 26 ? '!' : sel == 27 ? '-' : sel == 28 ? '*' : ' '; nm[len] = 0; }
            }
        }
        if (g_scene) memset(g_screen, 0, SCR_N);    /* a 3D jelenet fölé csak a szövegek kerülnek */
        else memcpy(g_screen, g_work + 800, 0x3e30 * 4);
        text_draw(0x50, 8, "ENTER NAME", 0);
        char shown[8]; snprintf(shown, sizeof shown, "%-3s", nm);
        if (len < 3 && cfg_blink()) shown[len] = '_';
        snprintf(g_hi[rank].name, sizeof g_hi[rank].name, "%s", len >= 3 ? nm : shown);
        hi_row(0, rank, NULL);
        {                                           /* a 3D kerék: a 0x800-as lépés 400 / kocka (kb. 5 kocka) */
            float diff = (float)sel - cur;
            while (diff > 16) diff -= 32;
            while (diff < -16) diff += 32;
            float stp = 400.0f / 2048.0f * 0.7f;    /* 48 Hz-es egység a 70 Hz-es kockához */
            if (diff > stp) cur += stp; else if (diff < -stp) cur -= stp; else cur = (float)sel;
            if (cur < 0) cur += 32; else if (cur >= 32) cur -= 32;
            if (g_scene) { scn.cur = cur; scn.sel = sel; scn.pop = pop; }
            else wheel_draw(cur, sel, pop);
            if (pop > 0) { pop -= 1.0f / 14.0f; if (pop < 0) pop = 0; }
        }
        flip();
        if (len >= 3) {                             /* kész: a sor még egy kicsit látszik */
            if (!hold) hold = 1;
            static int n; if (++n > 100) { n = 0; break; }
        }
        frame_step(fe_time());
    }
    g_scene = NULL;
    cls(); flip();
    if (ret == 0) { hi_save(); return 0; }
    g_hi_ok = 0; hi_load();                          /* Esc: nem kerül be */
    return -1;
}

/* ------------------------------------------------------------------ */
/*  Harcos-ismertető (0x1c194): front/playinfo.cmp, a harcos videója     */
/*  (video/f%d.brp, 30 képkocka/mp) a (0x40,0x10) pontnál, a neve a      */
/*  lap névsávjából, a leírás (fi%d.cmp +0x146) a terminálban; a szöveg  */
/*  végén 3 mp, vagy gombnyomás (-1)                                    */
/* ------------------------------------------------------------------ */
static int info_screen(int fighter)
{
    int idx = (fighter - 1) & 7;
    char nm[64], text[512] = "";
    load_into(g_work, 0x1f720, "fight/front/playinfo.cmp");
    pal_from(g_work, 0x100); pal_apply();
    const uint8_t *strip = g_work + 0x10ea0 + (idx - 1) * 0x1180;      /* az eredeti (idx − 1)-et használ, a 0. harcosnál a betűlapra mutat */
    uint8_t *font = g_work + 0x18920, *tb = g_work + 0x1027e;
    music_play(0);
    snprintf(nm, sizeof nm, "fight/fighters/fi%d.cmp", fighter);
    { size_t sz, usz; const uint8_t *d = pac_get(H.pac, nm, &sz);
      uint8_t *u = d ? cmp_decode(d, sz, &usz) : NULL;
      if (u && usz > 0x146) { size_t n = usz - 0x146 < sizeof text - 1 ? usz - 0x146 : sizeof text - 1; memcpy(text, u + 0x146, n); text[n] = 0; }
      free(u); }
    Vid8 v = { 0 };
    snprintf(nm, sizeof nm, "fight/video/f%d.brp", idx + 1);
    vid_open(&v, nm);
    memcpy(g_screen, g_work + 800, 0x3e30 * 4);
    blit0(g_screen + 0x1727, strip, 0x51, 0x140, 0xe);
    uint32_t t = fe_time();
    term_init(0x15, 4, t, 0x1369);
    term_goto(tb, font, 0, 0, text);
    int res = 0, finishing = 0;
    uint32_t end = 0;
    (void)any_key(); g_deb[0] = g_deb[1] = 0; ed_prime(); (void)menu_key();
    while (!res && !g_quit) {
        if (finishing && (int32_t)(fe_time() - end) >= 0) res = 1;
        if (menu_key() || any_key()) res = -1;
        memcpy(g_screen, g_work + 800, 0x3e30 * 4);
        blit0(g_screen + 0x1727, strip, 0x51, 0x140, 0xe);
        if (!vid_frame(&v, 0x80)) { vid_rewind(&v); vid_frame(&v, 0x80); }
        if (v.pix) rect_copy(0x40, 0x10, v.pix, v.w, v.h);
        int done = term_type(font, tb, fe_time());
        blit0(g_screen + 0x97a6, tb, 0xa8, 0x140, 0x28);
        term_glow(g_screen + 0x97a6, done, 0x20);
        if (done && !finishing) { finishing = 1; end = fe_time() + 0x369999; }
        flip();
        wait_until(t);
        t += 0x9b4e;
    }
    vid_close(&v);
    cls(); flip();
    return res < 0 ? -1 : 0;
}

/* ------------------------------------------------------------------ */
/*  Torna (0x19ceb): regisztráció. Legfeljebb 8 játékos nevét kell      */
/*  billentyűzettel beírni (6 jel), üres név: vége; a hiányzó helyeket   */
/*  CPU n nevű gépiek töltik fel 4-ig vagy 8-ig                         */
/* ------------------------------------------------------------------ */
typedef struct { char name[10]; uint8_t fighter, human; } TPlayer;     /* 0x12 bájt (0x96d25) */
static TPlayer g_tp[8];

static const uint8_t KEYCHAR[0x3a] = {      /* 0x939c8: PC scan kód -> jel */
    [2] = '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', [0xe] = 8,
    [0x10] = 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', [0x1c] = 13,
    [0x1e] = 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', [0x2c] = 'Z', 'X', 'C', 'V', 'B', 'N', 'M', [0x39] = ' ' };

typedef struct { uint8_t *buf; int cols, rows, col, row; } Term2;     /* a 0x96cc4.. és 0xa4782.. változók egyszerű másolata */

static void t2_cell(Term2 *t, const uint8_t *font, int idx)           /* egy 8x8-as jel a kurzor helyére */
{
    blit0(t->buf + t->col * 8 + t->row * 0xa00, font + (idx / 0x28) * 0xa00 + (idx % 0x28) * 8, 8, 0x140, 8);
}
static void t2_newline(Term2 *t)
{
    t->col = 0;
    if (t->row < t->rows) t->row++;
    else blit0(t->buf, t->buf + 0xa00, t->cols << 3, 0x140, t->rows * 8 + 8);
}
static void t2_str(Term2 *t, const uint8_t *font, const char *s)      /* 0x19416 */
{
    t2_cell(t, font, 0);
    for (; *s; s++) {
        unsigned c = (uint8_t)*s - 0x20u;
        if (c == 0x5c) t2_newline(t);
        else { t2_cell(t, font, (int)c); t->col++; }
    }
}
static void t2_put(Term2 *t, const uint8_t *font, int ch)             /* 0x1923c */
{
    if (!ch) return;
    if (ch == 8) { t2_cell(t, font, 0); t->col--; t2_cell(t, font, 0); return; }
    if (ch == '|') { t2_cell(t, font, 0); t2_newline(t); return; }
    t2_cell(t, font, ch - 0x20); t->col++;
}
static void t2_cursor(Term2 *t, const uint8_t *font, uint32_t now)    /* 0x1981a */
{
    if ((now / 0x1369d) & 2) blit0(t->buf + t->col * 8 + t->row * 0xa00, font + 0x1478, 8, 0x140, 8);
    else t2_cell(t, font, 0);
}

/* a regisztrált játékosok száma (4 vagy 8), 0: Esc */
static int tour_register(void)
{
    static const uint8_t *dummy;
    (void)dummy;
    load_into(g_work, 0x1f720, "fight/front/register.cmp");
    music_play(3);
    const uint8_t *font = g_work + 0xfd20;
    pal_from(g_work, 0x100);
    memcpy(g_screen, g_work + 800, 0x3e30 * 4);
    g_csheet = g_work + 0x11b20;            /* a REGISTRATION felirat betűi */
    ctext(100, 4, "REGISTRATION", 0);
    g_csheet = NULL;
    pal_apply();
    memset(g_tp, 0, sizeof g_tp);
    for (int i = 0; i < 8; i++) g_tp[i].fighter = 0, g_tp[i].human = 1;
    Term2 a = { g_work + 0xb740, 0x20, 4, 0, 0 }, b = { g_work + 0x3f88, 0xe, 9, 0, 0 };
    t2_cell(&a, font, 0);
    t2_str(&a, font, "    PLEASE ENTER YOUR NAMES||  ENTER A BLANK NAME TO FINISH");
    blit0(g_screen + 0x2d08 * 4, a.buf, 0x100, 0x140, 0x20);   /* g_screen az eredetiben dword-mutató */
    t2_str(&b, font, "1: ");
    b.col = 3; b.row = 0;
    int cur = 0, len = 0, mode = 0, res = 0, cpu = 1;
    uint32_t t = fe_time(), now = t, timer = t;
    (void)any_key();
    while (!res && !g_quit) {
        FX_KEYBOARD(mode == 0);                 /* Android: betűbillentyűzet a névhez */
        if (mode == 0) {
            for (int sc = 1; sc < 0xff; sc++) {
                if (!key_hit(sc)) continue;
                if (sc == 1) continue;                           /* az Esc lent van kezelve */
                if (sc == 0xd3) {                                /* Delete: a név törlése */
                    char l[16]; snprintf(l, sizeof l, "%d:         ", cur + 1);
                    b.col = 0; b.row = cur; t2_str(&b, font, l);
                    b.col = 3; len = 0; g_tp[cur].name[0] = 0;
                    continue;
                }
                int c = sc < 0x3a ? KEYCHAR[sc] : 0;
                if (!c) continue;
                if (c == 8) { if (!len) c = 0; else len--; g_tp[cur].name[len] = 0; }
                else if (c == 13) {
                    g_tp[cur].name[len] = 0; g_tp[cur].human = 1;
                    if (!len) mode++;                            /* üres név: vége, a gépiek jönnek */
                    else if (cur < 7) {
                        cur++; len = (int)strlen(g_tp[cur].name);
                        char l[16]; snprintf(l, sizeof l, "%d: ", cur + 1);
                        b.col = 0; b.row = cur; t2_str(&b, font, l);
                        t2_str(&b, font, g_tp[cur].name);
                    } else { mode = 2; cur = 8; timer = now + 0x246666; }
                    c = 0;
                } else if (c == ' ') c = 0;
                else if (len < 6) g_tp[cur].name[len++] = (char)c, g_tp[cur].name[len] = 0;
                else c = 0;
                if (c) t2_put(&b, font, c);
            }
            if (cur < 8) { b.row = cur; b.col = 3 + len; t2_cursor(&b, font, now); }
        } else if (mode == 1) {
            if ((int32_t)(timer - now) < 0) {
                if ((cur & 3) == 0 && cur != 0) { mode++; timer = now + 0x246666; }
                else {
                    int ok;
                    do {
                        snprintf(g_tp[cur].name, sizeof g_tp[cur].name, "CPU %d", cpu);
                        ok = 1;
                        for (int k = 0; k < cur; k++) if (!strcmp(g_tp[k].name, g_tp[cur].name)) ok = 0;
                        cpu++;
                    } while (!ok);
                    g_tp[cur].human = 0;
                    char l[24]; snprintf(l, sizeof l, "%d: %s", cur + 1, g_tp[cur].name);
                    b.col = 0; b.row = cur; t2_str(&b, font, l);
                    cur++;
                    timer = now + 0x91999;
                }
            }
        } else if ((int32_t)(timer - now) < 0) res = 1;
        blit0(g_screen + 0xf1c * 4, b.buf, 0x70, 0x140, 0x48);
        if (key_hit(1)) res = -1;
        flip();
        wait_until(t);
        t += 0x4da7;
        now = fe_time();
    }
    cls(); flip();
    FX_KEYBOARD(0);
    return res > 0 ? cur : 0;
}

/* ------------------------------------------------------------------ */
/*  Meccs előtti képernyő (0x236d8): front/seltvs.cmp, a két harcos      */
/*  videója és neve, 3 mp vagy gombnyomásig                             */
/* ------------------------------------------------------------------ */
static void vs_screen(void)
{
    static const int CX[2] = { 0x5f, 0xdf };            /* 0x230f4: a nevek közepe */
    load_into(g_work, 0x1f720, "fight/front/seltvs.cmp");
    g_font = g_work + 0xfd20;
    names_load();
    pal_from(g_work, 0x100); pal_apply();
    Vid8 v[2] = { { 0 }, { 0 } };
    for (int p = 0; p < 2; p++) if (g_fighter[p] != 9) vid_open(&v[p], SEL_VIDEO[(g_fighter[p] - 1) % 9 & 7]);   /* a 9-esnek nincs VS-videója: üres ablak */
    music_play(0);
    memcpy(g_screen, g_work + 800, 0x3e30 * 4);
    for (int p = 0; p < 2; p++) {
        const char *nm = g_names[g_fighter[p] % 10];
        text_draw(CX[p] - (text_width(nm) >> 1), 0x11, nm, 0);
    }
    uint32_t t = fe_time(), end = t + 0x369999;
    int skip = any_key();                   /* a már lenyomott gomb nem számít */
    (void)skip;
    g_deb[0] = g_deb[1] = 0; ed_prime(); (void)menu_key();
    for (int done = 0; !done && !g_quit; ) {
        if ((int32_t)(fe_time() - end) >= 0) done = 1;
        if (menu_key() || any_key()) done = 1;
        for (int p = 0; p < 2; p++) {
            if (g_fighter[p] == 9) continue;
            if (!vid_frame(&v[p], p * 0x40 + 0x80)) { vid_rewind(&v[p]); vid_frame(&v[p], p * 0x40 + 0x80); }
            if (v[p].pix) rect_copy(p ? 0xba : 0x36, 0x28, v[p].pix, v[p].w, v[p].h);
        }
        flip();
        wait_until(t);
        t += 0x9b4e;
    }
    vid_close(&v[0]); vid_close(&v[1]);
    cls(); flip();
}

/* ------------------------------------------------------------------ */
/*  Bolygóképernyő (0x16f11, képkockánként 0x17739): az egy játékos mód  */
/*  ellenfelének választása. A BRender-jelenetet itt egy kis szoftveres  */
/*  raszterező rajzolja a 8 bites képpufferbe (z-pufferrel).            */
/* ------------------------------------------------------------------ */
#include "dos_materials.h"

static Model    g_pm[24];
static int      g_npm;
static float    g_pc[24][3];                /* a modellek középpontja (a modell saját koordinátáiban) */
static float  (*g_pn[24])[3];               /* sarok-normálisok: laponként 3 (a simítási csoportok szerint, mint a BrModelPrepare) */
static uint8_t *g_ptex;                     /* fighters/planets.cmp, 256x256: a THESUN anyag textúrája */
static float    g_zb[SCR_N];
static char     g_pdesc[9][257];            /* a bolygók leírása (FIGHT.EXE 0x95e7e, 9 × 256 bájt) */

static void planets_load(void)
{
    if (g_npm) return;
    size_t sz, usz;
    const uint8_t *d = pac_get(H.pac, "fight/fighters/planets.dat", &sz);
    if (d) g_npm = model_load_all(d, sz, g_pm, 24);
    for (int i = 0; i < g_npm; i++) {
        Model *m = &g_pm[i];
        float c[3] = { 0, 0, 0 };
        for (int k = 0; k < m->nverts; k++) { c[0] += m->verts[k].x; c[1] += m->verts[k].y; c[2] += m->verts[k].z; }
        for (int a = 0; a < 3; a++) g_pc[i][a] = m->nverts ? c[a] / (float)m->nverts : 0;
    }
    /* a lapok normálisa a körüljárásból; az előjelet a gömbök adják (a középpontjuktól kifelé mutasson), a többi modell ugyanezt kapja */
    int sgn = 0;
    for (int i = 0; i < g_npm; i++) {
        const Model *m = &g_pm[i];
        if (m->nfaces < 50 || m->nverts > 100) continue;     /* a gömbök (52 vagy 100 csúcs) */
        for (int f = 0; f < m->nfaces; f++) {
            const Face *fc = &m->faces[f];
            if (fc->v[0] >= m->nverts || fc->v[1] >= m->nverts || fc->v[2] >= m->nverts) continue;
            const Vec3 *a = &m->verts[fc->v[0]], *b = &m->verts[fc->v[1]], *e = &m->verts[fc->v[2]];
            float u[3] = { b->x - a->x, b->y - a->y, b->z - a->z }, w[3] = { e->x - a->x, e->y - a->y, e->z - a->z };
            float n[3] = { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] };
            float out[3] = { a->x - g_pc[i][0], a->y - g_pc[i][1], a->z - g_pc[i][2] };
            sgn += n[0] * out[0] + n[1] * out[1] + n[2] * out[2] >= 0 ? 1 : -1;
        }
    }
    float fs = sgn >= 0 ? 1.0f : -1.0f;
    for (int i = 0; i < g_npm; i++) {
        Model *m = &g_pm[i];
        int nf = m->nfaces ? m->nfaces : 1;
        float (*fn)[3] = calloc((size_t)nf, sizeof *fn);
        g_pn[i] = calloc((size_t)nf * 3, sizeof *g_pn[i]);
        for (int f = 0; f < m->nfaces; f++) {
            const Face *fc = &m->faces[f];
            if (fc->v[0] >= m->nverts || fc->v[1] >= m->nverts || fc->v[2] >= m->nverts) continue;
            const Vec3 *a = &m->verts[fc->v[0]], *b = &m->verts[fc->v[1]], *e = &m->verts[fc->v[2]];
            float u[3] = { b->x - a->x, b->y - a->y, b->z - a->z }, w[3] = { e->x - a->x, e->y - a->y, e->z - a->z };
            float n[3] = { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] };
            float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (l > 0) for (int a2 = 0; a2 < 3; a2++) fn[f][a2] = fs * n[a2] / l;
        }
        /* a sarok normálisa: a csúcsot használó lapok normálisainak összege, ha van közös simítási csoportjuk (a 0-s csoport: lapos) */
        for (int f = 0; f < m->nfaces; f++) {
            const Face *fc = &m->faces[f];
            for (int c = 0; c < 3; c++) {
                float *n = g_pn[i][f * 3 + c];
                n[0] = fn[f][0]; n[1] = fn[f][1]; n[2] = fn[f][2];
                if (!fc->smooth) continue;
                for (int g = 0; g < m->nfaces; g++) {
                    const Face *gc = &m->faces[g];
                    if (g == f || !(gc->smooth & fc->smooth)) continue;
                    if (gc->v[0] != fc->v[c] && gc->v[1] != fc->v[c] && gc->v[2] != fc->v[c]) continue;
                    n[0] += fn[g][0]; n[1] += fn[g][1]; n[2] += fn[g][2];
                }
                float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (l > 0) { n[0] /= l; n[1] /= l; n[2] /= l; }
            }
        }
        free(fn);
    }
    d = pac_get(H.pac, "fight/fighters/planets.cmp", &sz);
    g_ptex = d ? cmp_decode(d, sz, &usz) : NULL;
    if (g_ptex && usz < 65536) { free(g_ptex); g_ptex = NULL; }
    /* a leírások a FIGHT.EXE adatai között: "Inferno  :|..." -tól 9 × 256 bájt */
    char path[1200];
    snprintf(path, sizeof path, "%sFIGHT.EXE", H.root ? H.root : "");
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        uint8_t *x = n > 0 ? malloc((size_t)n) : NULL;
        if (x && fread(x, 1, (size_t)n, f) == (size_t)n)
            for (long i = 0; i + 9 * 256 <= n; i++)
                if (!memcmp(x + i, "Inferno  :", 10)) {
                    for (int k = 0; k < 9; k++) { memcpy(g_pdesc[k], x + i + k * 256, 256); g_pdesc[k][256] = 0; }
                    break;
                }
        free(x);
        fclose(f);
    }
}

static uint8_t g_wramp[64];                  /* a betűkerék színrámpája (a paletta narancs elemei) */
static int     g_nwramp = 1;

typedef struct { float x, y, z, a, b; } PV;  /* képernyő x, y, mélység (-z), és a két interpolált érték */

/* egy háromszög: mode 0 = színrámpa (a = fény 0..1; base, range), 1 = textúra (a, b = u, v) */
static void tri(const PV *p0, const PV *p1, const PV *p2, int mode, int base, int range)
{
    float minx = fminf(p0->x, fminf(p1->x, p2->x)), maxx = fmaxf(p0->x, fmaxf(p1->x, p2->x));
    float miny = fminf(p0->y, fminf(p1->y, p2->y)), maxy = fmaxf(p0->y, fmaxf(p1->y, p2->y));
    int x0 = (int)floorf(minx), x1 = (int)ceilf(maxx), y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W - 1) x1 = SCR_W - 1;
    if (y1 > SCR_H - 2) y1 = SCR_H - 2;     /* az utolsó sor a panelé (0x16f11 törli) */
    float area = (p1->x - p0->x) * (p2->y - p0->y) - (p2->x - p0->x) * (p1->y - p0->y);
    if (fabsf(area) < 1e-6f) return;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f;
            float w0 = ((p1->x - px) * (p2->y - py) - (p2->x - px) * (p1->y - py)) / area;
            float w1 = ((p2->x - px) * (p0->y - py) - (p0->x - px) * (p2->y - py)) / area;
            float w2 = 1 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float z = w0 * p0->z + w1 * p1->z + w2 * p2->z;
            int i = y * SCR_W + x;
            if (z >= g_zb[i]) continue;
            g_zb[i] = z;
            float a = w0 * p0->a + w1 * p1->a + w2 * p2->a;
            if (mode == 0) {
                if (a < 0) a = 0;
                if (a > 0.9999f) a = 0.9999f;
                g_screen[i] = (uint8_t)(base + (int)(a * (float)range));
            } else if (mode == 2) {
                if (a < 0) a = 0;
                if (a > 0.9999f) a = 0.9999f;
                g_screen[i] = g_wramp[(int)(a * (float)g_nwramp)];
            } else if (g_ptex) {
                float b = w0 * p0->b + w1 * p1->b + w2 * p2->b;
                int u = (int)(a * 256.0f) & 255, v = (int)(b * 256.0f) & 255;
                g_screen[i] = g_ptex[v * 256 + u];
            }
        }
}

typedef struct { const char *name; unsigned colour; int opacity; float ka, kd, ks, power; int flags, base, range; } DosMat_;
static const DosMat_ *mat_find(const char *n);

/* a jelenet: rot[k] a k. szereplő elfordulása (fok); vis[k] látszik-e; a kamera (pos, sorok) */
static void planets_render(const float *rot, const uint8_t *vis, const float cam[3], const float R[3][3])
{
    const float sc = 1.0f / tanf(22.5f / 57.29578f);    /* field_of_view 45°, aspect 1.46 (0x96790) */
    for (int i = 0; i < SCR_N; i++) g_zb[i] = 1e30f;
    for (int k = -1; k < 15; k++) {
        int mi = k < 0 ? 15 : 14 - k;                  /* a szereplők listája a fájl fordítottja; a Nap a gyökérben */
        if (mi >= g_npm || (k >= 0 && !vis[k])) continue;
        const Model *m = &g_pm[mi];
        float ang = (k >= 0 && k < 10) ? rot[k] / 57.29578f : 0, c = cosf(ang), s = sinf(ang);
        PV *pv = malloc(sizeof *pv * (size_t)(m->nverts ? m->nverts : 1));
        float (*wpos)[3] = malloc(sizeof *wpos * (size_t)(m->nverts ? m->nverts : 1));
        int *ok = malloc(sizeof *ok * (size_t)(m->nverts ? m->nverts : 1));
        for (int v = 0; v < m->nverts; v++) {
            const Vec3 *q = &m->verts[v];
            /* BrMatrix34RotateY: sor-vektor szorzás, (x, y, z) -> (x c + z s, y, -x s + z c) */
            float w[3] = { q->x * c + q->z * s, q->y, -q->x * s + q->z * c };
            wpos[v][0] = w[0]; wpos[v][1] = w[1]; wpos[v][2] = w[2];
            float r[3] = { w[0] - cam[0], w[1] - cam[1], w[2] - cam[2] };
            float xc = r[0] * R[0][0] + r[1] * R[0][1] + r[2] * R[0][2];
            float yc = r[0] * R[1][0] + r[1] * R[1][1] + r[2] * R[1][2];
            float zc = r[0] * R[2][0] + r[1] * R[2][1] + r[2] * R[2][2];
            ok[v] = -zc > 0.1f && -zc < 150.0f;
            float iz = ok[v] ? 1.0f / -zc : 0;
            pv[v].x = 160.0f + xc * iz * sc / 1.46f * 160.0f;
            pv[v].y = 100.0f - yc * iz * sc * 100.0f;
            pv[v].z = -zc;
            pv[v].a = 0; pv[v].b = 0;
            if (m->uvs) { pv[v].a = m->uvs[v].u; pv[v].b = m->uvs[v].v; }
        }
        for (int f = 0; f < m->nfaces; f++) {
            const Face *fc = &m->faces[f];
            if (fc->v[0] >= m->nverts || fc->v[1] >= m->nverts || fc->v[2] >= m->nverts) continue;
            if (!ok[fc->v[0]] || !ok[fc->v[1]] || !ok[fc->v[2]]) continue;
            const char *mn = fc->mat && fc->mat <= m->nmats ? m->mats[fc->mat - 1] : "";
            const DosMat_ *mt = mat_find(mn);
            PV a = pv[fc->v[0]], b = pv[fc->v[1]], e = pv[fc->v[2]];
            if (!strcmp(mn, "THESUN") && m->uvs) tri(&a, &b, &e, 1, 0, 0);
            else {
                float ka = mt ? mt->ka : 0.55f, kd = mt ? mt->kd : 0.2f;
                int base = mt ? mt->base : 0, range = mt ? mt->range : 16;
                float lt[3];
                for (int cc = 0; cc < 3; cc++) {        /* pontfény a Nap helyén (0x16f11: light, típus 0, attenuation_c = 1), a sarok normálisával */
                    const float *n0 = g_pn[mi][f * 3 + cc], *w = wpos[fc->v[cc]];
                    float n[3] = { n0[0] * c + n0[2] * s, n0[1], -n0[0] * s + n0[2] * c };
                    float L[3] = { -w[0], -w[1], -w[2] }, ll = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
                    lt[cc] = ll > 0 ? (n[0] * L[0] + n[1] * L[1] + n[2] * L[2]) / ll : 0;
                }
                a.a = ka + kd * fmaxf(0, lt[0]); b.a = ka + kd * fmaxf(0, lt[1]); e.a = ka + kd * fmaxf(0, lt[2]);
                tri(&a, &b, &e, 0, base, range);
            }
        }
        free(pv); free(wpos); free(ok);
    }
}

static const DosMat_ *mat_find(const char *n)
{
    for (size_t i = 0; i < sizeof DOS_MATERIALS / sizeof *DOS_MATERIALS; i++)
        if (!strcmp(DOS_MATERIALS[i].name, n)) return (const DosMat_ *)&DOS_MATERIALS[i];
    return NULL;
}

/* ------------------------------------------------------------------ */
/*  A névbeírás betűkereke (0x311d8): fonts/letters.dat, 32 modell      */
/*  (A-Z, !, -, *, szóköz, nyíl = törlés, END), egy 2,0 sugarú gyűrűn,  */
/*  11,25 fokonként (0x800 a 0x10000-ből; a kiválasztott a 78,75°-nál,  */
/*  0x3800). A kerék lépésenként 0x800-at fordul (400 / kocka).          */
/*  A port a gyűrűt a bolygók szoftveres raszterezőjével rajzolja       */
/*  (laposan árnyalva, a betűk a font narancs rámpájával); az eredeti   */
/*  jelenet (0-s aréna, a győztes harcos középen, 0x2a6fa kamera)       */
/*  nincs meg.                                                          */
/* ------------------------------------------------------------------ */
static Model g_wm[32];
static int   g_nwm;

static void wheel_load(void)
{
    if (!g_nwm) {
        size_t sz;
        const uint8_t *d = pac_get(H.pac, "fight/fonts/letters.dat", &sz);
        if (d) g_nwm = model_load_all(d, sz, g_wm, 32);
    }
    int n = 0;                                      /* rámpa: a paletta narancs (r >= g >= b) elemei fényesség szerint */
    int idx[256], lum[256];
    for (int i = 1; i < 256; i++) {
        int r = g_palbuf[i * 3], g = g_palbuf[i * 3 + 1], b = g_palbuf[i * 3 + 2];
        if (r >= g && g >= b && r - b > 40 && r > 40 && g * 10 >= r * 4 && g * 10 <= r * 8 && b * 10 <= r * 5) { idx[n] = i; lum[n] = r + g; n++; }
    }
    for (int i = 1; i < n; i++)                     /* beszúró rendezés */
        for (int j = i; j > 0 && lum[j] < lum[j - 1]; j--) {
            int t = lum[j]; lum[j] = lum[j - 1]; lum[j - 1] = t; t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t;
        }
    if (n > 64) n = 64;
    if (n < 1) { g_wramp[0] = 1; n = 1; } else for (int i = 0; i < n; i++) g_wramp[i] = (uint8_t)idx[i];
    g_nwramp = n;
}

static void wheel_draw(float cur, int sel, float pop)
{
    if (!g_nwm) return;
    for (int i = 0; i < SCR_N; i++) g_zb[i] = 1e30f;
    const float PI = 3.14159265f, R0 = 2.0f;
    const float phi = 78.75f * PI / 180.0f, D = 5.2f, Hh = 2.6f, F = 225.0f;
    float C[3] = { D * cosf(phi), D * sinf(phi), Hh }, T[3] = { 0, 0, 0.0f };
    float f[3] = { T[0] - C[0], T[1] - C[1], T[2] - C[2] };
    float fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int a = 0; a < 3; a++) f[a] /= fl;
    float r[3] = { f[1], -f[0], 0 };                /* f x Z */
    float rl = sqrtf(r[0] * r[0] + r[1] * r[1]);
    r[0] /= rl; r[1] /= rl;
    float u[3] = { r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0] };
    const float L[3] = { 0.35f, 0.55f, 0.75f };     /* a fény iránya (felülről, a kamera felől) */
    float ll = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    for (int k = 0; k < g_nwm; k++) {
        const Model *m = &g_wm[k];
        float th = phi + (float)(k - cur) * (11.25f * PI / 180.0f);       /* a kijelölt a 78,75°-nál; a nagyobb index balra megy */
        float rad = R0 + (k == sel ? 0.8f * sinf(PI * pop) : 0);
        float ct = cosf(th), st = sinf(th);
        float P[3] = { rad * ct, rad * st, 0 };
        float tg[3] = { -st, ct, 0 }, ou[3] = { ct, st, 0 };               /* érintő, kifelé */
        PV *pv = malloc(sizeof *pv * (size_t)(m->nverts ? m->nverts : 1));
        float (*wp)[3] = malloc(sizeof *wp * (size_t)(m->nverts ? m->nverts : 1));
        for (int v = 0; v < m->nverts; v++) {
            const Vec3 *q = &m->verts[v];
            /* a betű előlapja a -Y irány: a helyi x az érintő, a -y kifelé, a z fölfelé */
            float w[3] = { P[0] + q->x * tg[0] - q->y * ou[0], P[1] + q->x * tg[1] - q->y * ou[1], P[2] + q->z };
            memcpy(wp[v], w, sizeof w);
            float d[3] = { w[0] - C[0], w[1] - C[1], w[2] - C[2] };
            float xc = d[0] * r[0] + d[1] * r[1] + d[2] * r[2];
            float yc = d[0] * u[0] + d[1] * u[1] + d[2] * u[2];
            float zc = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
            float iz = zc > 0.1f ? 1.0f / zc : 0;
            pv[v].x = 160.0f + xc * iz * F;
            pv[v].y = 134.0f - yc * iz * F;
            pv[v].z = zc; pv[v].a = 0; pv[v].b = 0;
        }
        for (int fi = 0; fi < m->nfaces; fi++) {
            const Face *fc = &m->faces[fi];
            if (fc->v[0] >= m->nverts || fc->v[1] >= m->nverts || fc->v[2] >= m->nverts) continue;
            const float *A = wp[fc->v[0]], *B = wp[fc->v[1]], *E = wp[fc->v[2]];
            float e1[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, e2[3] = { E[0] - A[0], E[1] - A[1], E[2] - A[2] };
            float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
            float nl2 = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (nl2 < 1e-9f) continue;
            for (int a = 0; a < 3; a++) n[a] /= nl2;
            float vc[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
            if (n[0] * vc[0] + n[1] * vc[1] + n[2] * vc[2] < 0) { n[0] = -n[0]; n[1] = -n[1]; n[2] = -n[2]; }
            float lam = (n[0] * L[0] + n[1] * L[1] + n[2] * L[2]) / ll;
            float sh = 0.30f + 0.70f * (lam > 0 ? lam : 0);
            if (fc->mat == 2) sh *= 0.75f;          /* FBANK6: az oldalak sötétebbek */
            if (k == sel) sh += 0.25f;              /* a kiválasztott betű fényesebb */
            PV a = pv[fc->v[0]], b = pv[fc->v[1]], e = pv[fc->v[2]];
            if (a.z < 0.2f || b.z < 0.2f || e.z < 0.2f) continue;
            a.a = b.a = e.a = sh;
            tri(&a, &b, &e, 2, 0, 0);
        }
        free(pv); free(wp);
    }
}

/* 0x16f11: def = a sorrend szerinti ellenfél (0..8). Visszaad: a választott harcos (1..9) vagy -1 (Esc) */
/* a bolygók GL-ben (port-bővítés, az alapértelmezés; FX_SWPLANETS=1: a szoftveres raszterező): ugyanaz a jelenet, fény és
 * rámpa, de a színek a rámpán folytonosan simítva (a két szomszédos palettaszín keveréke), a Nap textúrája szűrve */
static struct { const float *rot; const uint8_t *vis; float cam[3], R[3][3]; } g_pgl;
static GLuint g_psun_tex;
static int    g_psun_ok;

static void ramp_rgb(int base, int range, float a, float out[3])
{
    if (a < 0) a = 0;
    float f = a * (float)range - 0.5f;             /* a rámpa elemeinek közepe */
    if (f < 0) f = 0;
    if (f > (float)(range - 1)) f = (float)(range - 1);
    int i = (int)f; float t = f - (float)i;
    int j = i + 1 < range ? i + 1 : i;
    const uint8_t *c0 = g_dac[(base + i) & 255], *c1 = g_dac[(base + j) & 255];
    for (int k = 0; k < 3; k++) out[k] = ((float)c0[k] * (1 - t) + (float)c1[k] * t) / 255.0f;
}

static void planets_gl(int x, int y, int w, int h)
{
    if (!g_psun_ok && g_ptex) {                     /* a Nap textúrája a mostani palettával (256x256) */
        uint8_t *rgba = malloc(256 * 256 * 4);
        if (rgba) {
            for (int i = 0; i < 65536; i++) { const uint8_t *c = g_dac[g_ptex[i]]; rgba[i * 4] = c[0]; rgba[i * 4 + 1] = c[1]; rgba[i * 4 + 2] = c[2]; rgba[i * 4 + 3] = 255; }
            if (!g_psun_tex) glGenTextures(1, &g_psun_tex);
            glBindTexture(GL_TEXTURE_2D, g_psun_tex);
            glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            free(rgba);
            g_psun_ok = 1;
        }
    }
    glViewport(x, y, w, h);
    glEnable(GL_SCISSOR_TEST); glScissor(x, y, w, h);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LESS);
    glDisable(GL_LIGHTING); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
    glShadeModel(GL_SMOOTH);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    const float zn = 0.1f, t = zn * tanf(22.5f / 57.29578f);    /* field_of_view 45°, aspect 1,46, hither 0,1, yon 150 (0x96790) */
    glFrustum(-t * 1.46f, t * 1.46f, -t, t, zn, 150.0f);
    glMatrixMode(GL_MODELVIEW);
    const float (*R)[3] = g_pgl.R; const float *cam = g_pgl.cam;
    GLfloat m[16] = { R[0][0], R[1][0], R[2][0], 0,  R[0][1], R[1][1], R[2][1], 0,  R[0][2], R[1][2], R[2][2], 0,
                      -(R[0][0] * cam[0] + R[0][1] * cam[1] + R[0][2] * cam[2]),
                      -(R[1][0] * cam[0] + R[1][1] * cam[1] + R[1][2] * cam[2]),
                      -(R[2][0] * cam[0] + R[2][1] * cam[1] + R[2][2] * cam[2]), 1 };
    glLoadMatrixf(m);
    for (int k = -1; k < 15; k++) {
        int mi = k < 0 ? 15 : 14 - k;              /* a szereplők listája a fájl fordítottja; a Nap a gyökérben */
        if (mi >= g_npm || (k >= 0 && !g_pgl.vis[k])) continue;
        const Model *md = &g_pm[mi];
        float ang = (k >= 0 && k < 10) ? g_pgl.rot[k] : 0, c = cosf(ang / 57.29578f), sn = sinf(ang / 57.29578f);
        glPushMatrix();
        glRotatef(ang, 0, 1, 0);                    /* BrMatrix34RotateY */
        for (int f = 0; f < md->nfaces; f++) {
            const Face *fc = &md->faces[f];
            if (fc->v[0] >= md->nverts || fc->v[1] >= md->nverts || fc->v[2] >= md->nverts) continue;
            const char *mn = fc->mat && fc->mat <= md->nmats ? md->mats[fc->mat - 1] : "";
            int sun = !strcmp(mn, "THESUN") && md->uvs && g_psun_ok;
            const DosMat_ *mt = sun ? NULL : mat_find(mn);
            float ka = mt ? mt->ka : 0.55f, kd = mt ? mt->kd : 0.2f;
            int base = mt ? mt->base : 0, range = mt ? mt->range : 16;
            if (sun) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, g_psun_tex); glColor3f(1, 1, 1); }
            glBegin(GL_TRIANGLES);
            for (int cc = 0; cc < 3; cc++) {
                const Vec3 *q = &md->verts[fc->v[cc]];
                if (sun) glTexCoord2f(md->uvs[fc->v[cc]].u, md->uvs[fc->v[cc]].v);
                else {                              /* pontfény a Nap helyén, a sarok normálisával (mint a szoftveres raszterezőben) */
                    float w[3] = { q->x * c + q->z * sn, q->y, -q->x * sn + q->z * c };
                    const float *n0 = g_pn[mi][f * 3 + cc];
                    float n[3] = { n0[0] * c + n0[2] * sn, n0[1], -n0[0] * sn + n0[2] * c };
                    float ll = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
                    float lt = ll > 0 ? -(n[0] * w[0] + n[1] * w[1] + n[2] * w[2]) / ll : 0;
                    float rgb[3]; ramp_rgb(base, range, ka + kd * fmaxf(0, lt), rgb);
                    glColor3fv(rgb);
                }
                glVertex3f(q->x, q->y, q->z);
            }
            glEnd();
            if (sun) glDisable(GL_TEXTURE_2D);
        }
        glPopMatrix();
    }
    glDisable(GL_DEPTH_TEST);
}

/* port-beállítás (planet_software, az indító): a bolygók szoftveresen, az eredeti szerint */
static int planet_sw_enabled(void)
{
    DosFeCfg c;
    memset(&c, 0, sizeof c);
    H.config(&c, DOSFE_CFG_GET);
    return c.planetsw;
}

static int planet_screen(int def)
{
    static const uint8_t ORDER[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };   /* 0x9677e: választás -> harcos - 1 */
    static const uint8_t ACTOR[9] = { 2, 4, 3, 5, 1, 6, 7, 8, 0 };   /* 0x96787: választás -> szereplő */
    static const float SPEED[10] = { 0.41f, 0.35f, 0.32f, 0.29f, 0.26f, 0.24f, 0.22f, 0.19f, 0.15f, 0.15f };  /* 0x967b0 */
    static float rot[10];                    /* 0xa43d0: a keringés szöge (fok); a képernyő elején 0 */
    uint8_t vis[15];
    planets_load();
    if (!g_npm) return -1;
    memset(rot, 0, sizeof rot);
    memset(vis, 1, sizeof vis);
    for (int i = 0; i < 9; i++) if (g_beaten & (1u << i)) vis[ACTOR[i]] = 0;   /* a legyőzöttek bolygója már nincs meg */
    if (!vis[8]) vis[9] = 0;
    load_into(g_work, 0x1f720, "fight/fighters/planetsb.cmp");
    const uint8_t *pano = g_work + 800;
    uint8_t *ttl = load_cmp("fight/fighters/planettl.cmp"), *pan = load_cmp("fight/fighters/planetpa.cmp");
    uint8_t *ch = load_cmp("fight/fighters/planetch.cmp"), *font = load_cmp("fight/fonts/grnfont.cmp");
    static uint8_t tbuf[0x3c00];             /* 0xa441c: a szövegmező, 320x48, 0xa5 háttérrel */
    memset(tbuf, 0xa5, sizeof tbuf);
    cls(); flip();
    pal_from(g_work, 0x100); pal_apply();
    int hw = !getenv("FX_SWPLANETS") && !(H.config && planet_sw_enabled());   /* port: a bolygók GL-ben (az indítóban vagy FX_SWPLANETS=1: az eredeti szerinti szoftveres raszterezés) */
    static uint8_t under[SCR_N];
    g_psun_ok = 0;
    int sel = 0;
    for (int i = 0; i < 9; i++) if (ORDER[i] == def) sel = i;
    int fighter = ORDER[sel];
    float zoom_t = 0.35f, zoom = 5.0f, cx = 0, cy = 0, cz = 0;      /* 0xa4434, 0xa443c, 0xa4440.. */
    sfx_stop_all();
    sfx_bank_load(1, "planets");
    uint32_t now = fe_time();
    term_init(0x1d, 4, now, 0x9b4e);
    if (font) term_goto(tbuf, font, 0, 0, g_pdesc[sel]);
    g_deb[0] = g_deb[1] = 0;
    int res = 0;
    (void)any_key();
    ed_prime();
    while (!res && !g_quit) {
        now = fe_time();
        /* ---- 0x17739: bemenet ---- */
        uint8_t k = menu_key();
        if (k >= 0xcb) {
            if (k < 0xcc || (k > 0xcc && k < 0xce)) {
                if (sel < 8) {
                    int dir = k < 0xcc ? 1 : -1;
                    do { sel += dir; if (sel > 7) sel = 0; if (sel < 0) sel = 7; } while (g_beaten >> ORDER[sel] & 1);
                    sfx_play(1, 1);
                    memset(tbuf, 0xa5, sizeof tbuf);
                    if (font) term_goto(tbuf, font, 0, 0, g_pdesc[sel]);
                }
            } else if (k == 0xd0 && sel < 8) {
                if (zoom_t < 3.35f) zoom_t += 0.5f;
                if (zoom_t > 3.35f) zoom_t = 3.35f;
            }
        } else if (k == 0x39) { res = ORDER[sel] + 1; sfx_play(1, 1); }
        else if (k == 200 && sel < 8) {
            if (zoom_t > 0.35f) zoom_t -= 0.5f;
            if (zoom_t < 0.35f) zoom_t = 0.35f;
        }
        if (key_hit(1)) { res = -1; sfx_play(1, 1); }
        fighter = ORDER[sel];
        int act = ACTOR[sel], mi = 14 - act;
        float tx = mi < g_npm ? g_pc[mi][0] : 0, ty = mi < g_npm ? g_pc[mi][1] : 0, tz = mi < g_npm ? g_pc[mi][2] : 0;
        float f = (float)g_step * 0.075f;
        if (f > 1) f = 1;
        zoom += (zoom_t - zoom) * f;
        cx += (tx - cx) * f; cy += (ty - cy) * f; cz += (tz - cz) * f;
        float r = sqrtf(cx * cx + cz * cz), th = 0;
        if (fabsf(cz) != 0) {
            th = atanf(cx / cz);
            if (cz < 0) th += -3.14159265f;
            th = (th - 1.5707963f) * 360.0f / 6.2831853f;
        }
        for (int i = 0; i < 10; i++) rot[i] += (float)g_step * SPEED[i];
        th += rot[act];
        /* kamera: T(r, cy, zoom) * RotY(th) (0x38af4, 0x39b14) */
        float c = cosf(th / 57.29578f), s = sinf(th / 57.29578f);
        float R[3][3] = { { c, 0, -s }, { 0, 1, 0 }, { s, 0, c } };
        float cam[3] = { r * c + zoom * s, cy, -r * s + zoom * c };
        /* ---- rajz: panoráma (0x157f5: 11 sorral lejjebb, a tetején kitöltés), jelenet, rátétek ---- */
        int off = ((int)lroundf(-th)) % 640;
        if (off < 0) off += 640;
        uint8_t *bg = hw ? under : g_screen;
        memset(bg, pano[0], 12 * 320);
        for (int y = 12; y < SCR_H; y++) {
            const uint8_t *src = pano + (y - 11) * 640;
            for (int x = 0; x < SCR_W; x++) bg[y * 320 + x] = src[(x + off) % 640];
        }
        memset(bg + 199 * 320, 0, 320);
        if (hw) {                                   /* GL: a panoráma alul, a bolygók rá, a rátétek a lapon (0 = átlátszó) */
            memset(g_screen, 0, SCR_N);
            g_pgl.rot = rot; g_pgl.vis = vis;
            memcpy(g_pgl.cam, cam, sizeof cam); memcpy(g_pgl.R, R, sizeof R);
            g_under = under; g_gl3d = planets_gl;
        } else planets_render(rot, vis, cam, R);
        if (ttl) blit0(g_screen + 0x7bf, ttl, 200, 200, 0xe);
        if (pan) blit0(g_screen + 0x2d00 * 4, pan, 0x140, 0x140, 0x36);
        if (ch) {
            blit0(g_screen + 0xc096, ch + fighter * 0x28, 0x28, 0x188, 0x20);
            blit0(g_screen + 0x1a64 * 4, ch + 0x168, 0x20, 0x188, 0x20);
        }
        if (font) {
            int done = term_type(font, tbuf, now);
            blit0(g_screen + 0xbe43, tbuf, 0xe8, 0x140, 0x28);
            term_glow(g_screen + 0xbe43, done, 0xf0);
        }
        flip();
        frame_step(now);
    }
    free(ttl); free(pan); free(ch); free(font);
    g_under = NULL; g_gl3d = NULL;
    cls(); flip();
    sfx_stop_all();
    return res;
}

/* ------------------------------------------------------------------ */
/*  A felső szintű állapotgép (0x1d915)                                 */
/* ------------------------------------------------------------------ */
/* ------------------------------------------------------------------ */
/*  Beállítások (0x22dda): front/configmn.cmp főmenü öt ponttal; a     */
/*  BOUT OPTIONS (0x20569) és a DETAIL LEVELS (0x20b34) a configsc.cmp  */
/*  lapon, alul a LOAD / SAVE / DEFAULT / EXIT gombokkal                */
/* ------------------------------------------------------------------ */
/* a beállítások betűkészlete (0x96880): 10 pixel magas jelek a kép 0xfde0. bájtjától (a 200. sor 192. oszlopa), 320 széles lap */
static const int16_t CFONT_OFS[65] = {
    9720,0,0,6480,0,0,12860,6473,12839,12850,9600,9610,6429,6510,6436,6451,9620,9630,9640,9650,9660,9670,9680,9690,9700,9710,
    6463,12890,0,12880,0,0,0,0,10,20,30,40,50,60,70,80,90,100,110,3200,3210,3220,3230,3240,3250,3260,3270,3280,3290,3300,3310,
    6400,6410,6489,6420,6501,0,0,12871 };
static const uint8_t CFONT_W[65] = {
    8,10,10,8,10,10,10,7,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,
    10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,8 };


static void ctext(int x, int y, const char *s, int colour)    /* 0x1f42a a 0x96880 betűkészlettel */
{
    const uint8_t *sheet = g_csheet ? g_csheet : g_work + 0xfde0;
    for (; *s; s++) {
        unsigned c = (uint8_t)*s;
        if (c < 0x20 || c > 0x60) continue;
        int w = CFONT_W[c - 0x20];
        const uint8_t *src = sheet + CFONT_OFS[c - 0x20];
        for (int r = 0; r < 10; r++) {
            int yy = y + r;
            if (yy < 0 || yy >= SCR_H) continue;
            for (int i = 0; i < w; i++) {
                int xx = x + i;
                uint8_t v = src[r * 320 + i];
                if (v && xx >= 0 && xx < SCR_W) g_screen[yy * 320 + xx] = (uint8_t)(v + 8 * colour);
            }
        }
        x += w;
    }
}



/* szövegrekord (0x1a bájt az EXE-ben): szöveg, x, y, szín */
typedef struct { const char *t; int16_t x, y; uint8_t col; } CRec;

/* a gombok (0x97118, 0x1c bájtos rekordok): a forrás a képfájl 200. sorától, normál / kijelölt / lenyomott, x, y, w, h */
static const struct { int n, s, p, x, y, w, h; } CBTN[4] = {
    { 47, 7727, 15407, 48, 168, 48, 24 }, { 0, 7680, 15360, 104, 168, 48, 24 },
    { 96, 7776, 15456, 168, 168, 48, 24 }, { 145, 7825, 15505, 224, 168, 47, 24 } };
static int g_cbtn_t;                        /* 0xa4828: a lenyomott gomb még ennyi képkockáig látszik */

static void cfg_buttons(int sel)            /* 0x1f637 */
{
    const uint8_t *sheet = g_work + 800 + 64000;
    for (int i = 0; i < 4; i++) {
        int o = i != sel ? CBTN[i].n : g_cbtn_t ? CBTN[i].p : CBTN[i].s;
        blit0(g_screen + CBTN[i].y * 320 + CBTN[i].x, sheet + o, CBTN[i].w, 320, CBTN[i].h);
    }
    if (g_cbtn_t) g_cbtn_t--;
}

/* egy beállítás-lap (0x20569 / 0x20b34): n pont, utána a gombsor (az n. pont) */
typedef struct {
    int n;                                  /* értékes pontok száma */
    const int *cnt;                         /* pontonként a lehetséges értékek száma */
    const CRec *lab; int nlab;              /* feliratok (az utolsó a cím) */
    const CRec *val;                        /* az értékek szövegei pontonként egymás után; a helyük a pont első rekordjáé */
    int cx, cy, cw, ch;                     /* a törlendő értékterület */
} CPage;

static void cfg_to_v(const DosFeCfg *c, int page, int *v)
{
    if (page == 0) { v[0] = c->time; v[1] = c->rounds; v[2] = c->level; v[3] = c->speed; v[4] = c->autosave; v[5] = c->sfx; v[6] = c->cd; }
    else { v[0] = c->lod[0]; v[1] = c->shade[0]; v[2] = c->tex[0]; v[3] = c->lod[1]; v[4] = c->shade[1]; v[5] = c->tex[1];
           v[6] = c->floor; v[7] = c->floordet; v[8] = c->wide; }
}
static void v_to_cfg(const int *v, int page, DosFeCfg *c)
{
    if (page == 0) { c->time = v[0]; c->rounds = v[1]; c->level = v[2]; c->speed = v[3]; c->autosave = v[4]; c->sfx = v[5]; c->cd = v[6]; }
    else { c->lod[0] = v[0]; c->shade[0] = v[1]; c->tex[0] = v[2]; c->lod[1] = v[3]; c->shade[1] = v[4]; c->tex[1] = v[5];
           c->floor = v[6]; c->floordet = v[7]; c->wide = v[8]; }
}

static void cfg_apply_speed(const DosFeCfg *c)
{
    static const int SPEED[4] = { 24800, 20800, 17500, 15500 };     /* 0x95baf */
    g_unit = SPEED[c->speed & 3];
}

/* Visszatérés: 0 = EXIT (alkalmazva), -1 = Esc (elvetve) */
static int cfg_page(int page, const CPage *pg)
{
    DosFeCfg c;
    int v[12] = { 0 }, sel = 0, btn = 0, ret = 1, run = 1;
    H.config(&c, DOSFE_CFG_GET);
    cfg_to_v(&c, page, v);
    load_into(g_work, 0x1f720, "fight/front/configsc.cmp");
    memcpy(g_screen, g_work + 800, SCR_N);
    g_cbtn_t = 0;
    (void)any_key();
    while (run || g_cbtn_t) {
        if (g_quit) { ret = -1; break; }
        if (!g_cbtn_t && run) {
            if (key_hit(1)) {               /* Esc: a változtatások elvetése (0x1fb37 visszaolvas) */
                H.config(&c, DOSFE_CFG_GET); H.config(&c, DOSFE_CFG_VOLUME);
                sfx_play(1, 1); ret = -1; break;
            }
            uint8_t k = menu_key();
            if (k == 0x39 && sel == pg->n) {
                g_cbtn_t = 0x1e; sfx_play(1, 1);
                v_to_cfg(v, page, &c);
                switch (btn) {
                case 0: H.config(&c, DOSFE_CFG_LOAD); cfg_to_v(&c, page, v); break;    /* LOAD (config.def; hiba esetén alapértékek) */
                case 1: H.config(&c, DOSFE_CFG_SAVE); break;                           /* SAVE */
                case 2: H.config(&c, DOSFE_CFG_DEFAULT); cfg_to_v(&c, page, v); break; /* DEFAULT */
                case 3: H.config(&c, DOSFE_CFG_SET); run = 0; ret = 0; break;          /* EXIT */
                }
                cfg_apply_speed(&c);
            } else if (k == 0xc8 && sel > 0) { sel--; sfx_play(1, 1); }
            else if (k == 0xd0 && sel < pg->n) { sel++; sfx_play(1, 1); }
            else if (k == 0xcb || k == 0xcd) {
                int *pv = sel == pg->n ? &btn : &v[sel], max = sel == pg->n ? 4 : pg->cnt[sel];
                if (k == 0xcb && *pv > 0) { (*pv)--; sfx_play(1, 1); }
                if (k == 0xcd && *pv < max - 1) { (*pv)++; sfx_play(1, 1); }
                if (page == 0 && (sel == 5 || sel == 6)) {      /* a hangerő azonnal hallható */
                    DosFeCfg t = c; v_to_cfg(v, page, &t); H.config(&t, DOSFE_CFG_VOLUME);
                }
            }
        }
        /* rajzolás (0x1f7ab / 0x206b8) */
        clear_rect(g_screen + pg->cy * 320 + pg->cx, pg->cw, pg->ch);
        for (int i = 0; i < pg->nlab; i++) ctext(pg->lab[i].x, pg->lab[i].y, pg->lab[i].t, pg->lab[i].col);
        int bl = cfg_blink();
        for (int i = 0, first = 0; i < pg->n; first += pg->cnt[i], i++) {
            const CRec *r = &pg->val[first];
            ctext(r->x, r->y, pg->val[first + v[i]].t, sel == i && bl ? 1 : 0);
        }
        cfg_buttons(sel == pg->n ? btn : -1);
        flip();
    }
    cls(); flip();
    return ret;
}

/* ------------------------------------------------------------------ */
/*  KEYBOARD (0x21184): a gombok átállítása; a billentyűk nevei a       */
/*  front/keytable.cmp-ből (10 bájt egy kódra)                          */
/* ------------------------------------------------------------------ */
static int ctext_width(const char *s)
{
    int w = 0;
    for (; *s; s++) { unsigned c = (uint8_t)*s; if (c >= 0x20 && c <= 0x60) w += CFONT_W[c - 0x20]; }
    return w;
}

static void keyboard_page(void)
{
    static const CRec LAB[10] = {            /* 0x979aa */
        { "ATTACK", 130, 0, 2 }, { "RETREAT", 125, 0, 2 }, { "JUMP", 139, 0, 2 }, { "DUCK", 139, 0, 2 }, { "PUNCH", 133, 0, 2 },
        { "KICK", 139, 0, 2 }, { "PAUSE", 114, 0, 2 }, { "PLAYER 1", 36, 0, 2 }, { "PLAYER 2", 205, 0, 2 }, { "KEYBOARD CONTROL", 83, 0, 3 } };
    DosFeCfg c;
    int row = 0, col = 0, saved_col = 0, mode = 0, btn = 0, ret = 1, run = 1;
    int key[2][7], pause;
    H.config(&c, DOSFE_CFG_GET);
    for (int p = 0; p < 2; p++) { for (int j = 0; j < 6; j++) key[p][j] = c.key[p][j]; key[p][6] = 0; }
    pause = c.pause;
    uint8_t *names = load_cmp("fight/front/keytable.cmp");
    load_into(g_work, 0x1f720, "fight/front/configsc.cmp");
    memcpy(g_screen, g_work + 800, SCR_N);
    g_cbtn_t = 0;
    (void)any_key();
    while (run || g_cbtn_t) {
        if (g_quit) { ret = -1; break; }
        if (mode == 0 && !g_cbtn_t && run) {
            if (key_hit(1)) { H.config(&c, DOSFE_CFG_GET); sfx_play(1, 1); ret = -1; break; }
            uint8_t k = menu_key();
            if (k == 0x39) {
                if (row == 7) {
                    g_cbtn_t = 0x1e; sfx_play(1, 1);
                    for (int p = 0; p < 2; p++) for (int j = 0; j < 6; j++) c.key[p][j] = (uint8_t)key[p][j];
                    c.pause = pause;
                    switch (btn) {
                    case 0: H.config(&c, DOSFE_CFG_LOAD); break;
                    case 1: H.config(&c, DOSFE_CFG_SAVE); break;
                    case 2: H.config(&c, DOSFE_CFG_DEFAULT); break;
                    case 3: H.config(&c, DOSFE_CFG_SET); run = 0; ret = 0; break;
                    }
                    if (btn == 0 || btn == 2) {
                        for (int p = 0; p < 2; p++) for (int j = 0; j < 6; j++) key[p][j] = c.key[p][j];
                        pause = c.pause;
                    }
                } else {
                    saved_col = col;
                    if (row == 6) col = 0;
                    sfx_play(1, 1);
                    mode = 1;                /* előbb minden gombot el kell engedni */
                }
            } else if (k == 0xc8 && row > 0) { row--; sfx_play(1, 1); }
            else if (k == 0xd0 && row < 7) { row++; sfx_play(1, 1); }
            else if (k == 0xcb) {
                if (row == 7) { if (btn > 0) { btn--; sfx_play(1, 1); } } else col = 0;
            } else if (k == 0xcd) {
                if (row == 7) { if (btn < 3) { btn++; sfx_play(1, 1); } } else col = 1;
            }
        } else if (mode == 1) {
            int down = 0;
            for (int i = 0; i < 0xff; i++) if (g_keys[i] & 1) down++;
            if (!down) mode = 2;
        } else if (mode == 2) {
            int code = 0;
            for (int i = 0; i < 0xff; i++) if (g_keys[i] & 1) code = i;
            if (code == 1 || (code > 0x3a && code < 0x43)) code = 0;     /* Esc és F1..F8 nem használható */
            if (code && code != 0xaa) {
                mode = 3;
                if (row == 6) pause = code; else key[col][row] = code;
                for (int j = 0; j < 7; j++) {        /* ugyanaz a gomb máshol törlődik (a 6. a szünet) */
                    int *a = j == 6 ? &pause : &key[0][j], *b = &key[1][j];
                    if ((row != j || col == 1) && *a == code && !(j == 6 && row == 6)) *a = 0;
                    if (j < 6 && (row != j || col == 0) && *b == code) *b = 0;
                }
            }
        } else if (mode == 3) {
            int down = 0;
            for (int i = 0; i < 0xff; i++) if (g_keys[i] & 1) down++;
            if (!down) { mode = 0; col = saved_col; (void)any_key(); ed_prime(); g_deb[0] = g_deb[1] = 0; }
        }
        /* rajzolás (0x20c6e) */
        clear_rect(g_screen + 0x320f, 0x122, 0x70);
        for (int i = 0; i < 10; i++) {
            static const int Y[10] = { 42, 55, 68, 81, 94, 107, 123, 28, 28, 4 };
            ctext(LAB[i].x, Y[i], LAB[i].t, LAB[i].col);
        }
        int bl = cfg_blink();
        for (int i = 0; i < 6; i++) {
            const char *n0 = names ? (const char *)names + key[0][i] * 10 : "", *n1 = names ? (const char *)names + key[1][i] * 10 : "";
            int y = i * 13 + 0x2a;
            ctext(0x72 - ctext_width(n0), y, n0, row == i && col == 0 && bl && mode != 2 ? 1 : 0);
            ctext(0xcd, y, n1, row == i && col == 1 && bl && mode != 2 ? 1 : 0);
        }
        { const char *n = names ? (const char *)names + pause * 10 : "";
          ctext(0xaf, 0x7b, n, row == 6 && bl && mode != 2 ? 1 : 0); }
        cfg_buttons(row == 7 ? btn : -1);
        if (mode) ctext(0x51, 0x8e, "PRESS CHOSEN KEY", 2);
        flip();
    }
    free(names);
    cls(); flip();
    (void)ret;
}

static void bout_options(void)              /* 0x20569 */
{
    static const int CNT[7] = { 4, 3, 8, 4, 2, 8, 8 };       /* 0x9709c */
    static const CRec LAB[8] = {             /* 0x97582 */
        { "TIME", 123, 35, 2 }, { "ROUNDS", 103, 48, 2 }, { "LEVEL", 113, 61, 2 }, { "GAME SPEED", 65, 82, 2 },
        { "AUTOSAVE STATS", 25, 102, 2 }, { "SOUND VOLUME", 45, 124, 2 }, { "CD VOLUME", 75, 137, 2 }, { "CONFIGURATION", 95, 4, 3 } };
    static const CRec VAL[37] = {            /* 0x971c0 */
        { "30", 179, 35, 0 }, { "60", 0, 0, 0 }, { "90", 0, 0, 0 }, { "00", 0, 0, 0 },
        { "3", 189, 48, 0 }, { "5", 0, 0, 0 }, { "7", 0, 0, 0 },
        { "0", 189, 61, 0 }, { "1", 0, 0, 0 }, { "2", 0, 0, 0 }, { "3", 0, 0, 0 }, { "4", 0, 0, 0 }, { "5", 0, 0, 0 }, { "6", 0, 0, 0 }, { "7", 0, 0, 0 },
        { "*", 189, 83, 0 }, { "**", 0, 0, 0 }, { "***", 0, 0, 0 }, { "****", 0, 0, 0 },
        { "OFF", 189, 102, 0 }, { "ON", 0, 0, 0 },
        { "*-------", 189, 125, 0 }, { "-*------", 0, 0, 0 }, { "--*-----", 0, 0, 0 }, { "---*----", 0, 0, 0 },
        { "----*---", 0, 0, 0 }, { "-----*--", 0, 0, 0 }, { "------*-", 0, 0, 0 }, { "-------*", 0, 0, 0 },
        { "*-------", 189, 138, 0 }, { "-*------", 0, 0, 0 }, { "--*-----", 0, 0, 0 }, { "---*----", 0, 0, 0 },
        { "----*---", 0, 0, 0 }, { "-----*--", 0, 0, 0 }, { "------*-", 0, 0, 0 }, { "-------*", 0, 0, 0 } };
    static const CPage PG = { 7, CNT, LAB, 8, VAL, 164, 32, 0x80, 0x80 };     /* törlés: 0x28a4 */
    cfg_page(0, &PG);
}

static void detail_levels(void)             /* 0x20b34 */
{
    static const int CNT[9] = { 2, 2, 2, 2, 2, 2, 3, 3, 2 };   /* 0x970bc */
    static const CRec LAB[12] = {            /* 0x9786a */
        { "PLAYER 1", 20, 26, 2 }, { "PLAYER 2", 20, 66, 2 }, { "DETAIL", 111, 26, 2 }, { "DETAIL", 111, 66, 2 },
        { "SHADING", 101, 37, 2 }, { "SHADING", 101, 77, 2 }, { "TEXTURES", 91, 48, 2 }, { "TEXTURES", 91, 88, 2 },
        { "FLOOR", 121, 108, 2 }, { "FLOOR DETAIL", 53, 119, 2 }, { "SCREEN", 111, 140, 2 }, { "DETAIL LEVELS", 96, 4, 3 } };
    static const CRec VAL[20] = {            /* 0x97662 */
        { "LOW", 189, 26, 0 }, { "HIGH", 0, 0, 0 }, { "OFF", 189, 37, 0 }, { "ON", 0, 0, 0 }, { "OFF", 189, 48, 0 }, { "ON", 0, 0, 0 },
        { "LOW", 189, 66, 0 }, { "HIGH", 0, 0, 0 }, { "OFF", 189, 77, 0 }, { "ON", 0, 0, 0 }, { "OFF", 189, 88, 0 }, { "ON", 0, 0, 0 },
        { "FLAT", 189, 108, 0 }, { "TEXTURED", 0, 0, 0 }, { "PERSPECTIVE", 0, 0, 0 },
        { "LOW", 189, 119, 0 }, { "MEDIUM", 0, 0, 0 }, { "HIGH", 0, 0, 0 }, { "FULL", 189, 140, 0 }, { "WIDE", 0, 0, 0 } };
    static const CPage PG = { 9, CNT, LAB, 12, VAL, 184, 20, 0x74, 0x8c };    /* törlés: 0x19b8 */
    cfg_page(1, &PG);
}

static void config_screen(void)             /* 0x22dda */
{
    static const char *ITEM[5] = { "BOUT OPTIONS", "  KEYBOARD", "  JOYSTICK", "DETAIL LEVELS", "  MAIN MENU" };   /* 0x97c77 */
    int sel = 0;                            /* 0x97c75 */
    load_into(g_work, 0x1f720, "fight/front/configmn.cmp");
    memcpy(g_screen, g_work + 800, SCR_N);
    pal_from(g_work, 0x100); pal_apply();
    (void)any_key();
    for (;;) {
        if (g_quit) break;
        if (key_hit(1)) { sfx_play(1, 1); break; }
        uint8_t k = menu_key();
        int act = 0;
        if (k == 0x39) { sfx_play(1, 1); act = 1; }
        else if (k == 0xc8) { sfx_play(1, 1); if (--sel < 0) sel = 4; }
        else if (k == 0xd0) { sfx_play(1, 1); if (++sel > 4) sel = 0; }
        if (act) {
            if (sel == 4) break;
            if (sel == 0) bout_options();
            else if (sel == 3) detail_levels();
            else if (sel == 1) keyboard_page();
            /* TODO: JOYSTICK (0x222e0) */
            if (g_quit) break;
            load_into(g_work, 0x1f720, "fight/front/configmn.cmp");
            memcpy(g_screen, g_work + 800, SCR_N);
            pal_from(g_work, 0x100); pal_apply();
            (void)any_key();
        }
        int bl = cfg_blink();               /* 0x22bfe */
        ctext(0x5f, 4, "CONFIGURATION", 3);
        for (int i = 0; i < 5; i++) ctext(0x5f, i * 13 + 0x32, ITEM[i], sel == i && bl ? 1 : 0);
        flip();
    }
    cls(); flip();
}

void dosfe_init(const DosFeHost *host)
{
    H = *host;
    if (!g_work) g_work = calloc(1, WORK_SIZE);
    const char *shot = getenv("FX_DOSFE_SHOT");
    if (shot && *shot) {
        g_test = 1;
        g_test_limit = getenv("FX_DOSFE_FRAMES") ? atoi(getenv("FX_DOSFE_FRAMES")) : 300;
    }
    if (getenv("FX_DOSFE_STATE")) g_state = (int)strtol(getenv("FX_DOSFE_STATE"), NULL, 0);
    if (H.config) { DosFeCfg c; H.config(&c, DOSFE_CFG_GET); cfg_apply_speed(&c); }   /* a menük léptetése a játéksebességgel */
}

static void ladder_init(void)               /* 0x1d53e */
{
    static const uint8_t ORDER[9] = { 7, 6, 2, 5, 3, 8, 4, 1, 9 };
    memcpy(g_ladder, ORDER, 9);
    g_lad_pos = 0;
}

static void fight_req(DosFeFight *out, int demo)
{
    memset(out, 0, sizeof *out);
    out->p1 = g_fighter[0]; out->p2 = g_fighter[1];
    out->cpu1 = !(g_humans & 1); out->cpu2 = !(g_humans & 2);
    out->demo = demo;
    out->level = -1;
    out->hc[0] = out->hc[1] = -1;
}

/* a bolygó felrobbanása (px%d.brp) az "explode" hanggal */
static void planet_video(int fighter, int skippable)
{
    char nm[64];
    sfx_stop_all();
    sfx_bank_load(1, "explode");
    g_vid_sfx = 1;
    snprintf(nm, sizeof nm, "fight/video/px%d.brp", fighter);
    play_video(nm, 0, skippable, 0);
    sfx_stop_all();
}

/* az egy játékos mód következő meccse: az ellenfél a sorrend szerint (0x1e1c9).
 * TODO: a bolygóképernyő (0x16f11), ahol a játékos választhat a még le nem győzöttek közül */
static int ladder_next(DosFeFight *out)
{
    music_stop();
    if (g_ladder[g_lad_pos] == g_fighter[0] && ++g_lad_pos > 8) g_lad_pos = 8;
    g_fighter[1] = g_ladder[g_lad_pos];
    int pick = getenv("FX_NOPLANETS") ? -1 : planet_screen(g_ladder[g_lad_pos] - 1);   /* 0x16f11 */
    if (pick > 0) g_fighter[1] = pick;
    vs_screen();                            /* 0x236d8 */
    g_humans = 1;
    fight_req(out, 0);
    out->arena = g_fighter[1];
    out->cont = g_credits[0] > 0 ? 1 : 0;   /* 0x1e5xx: kredit nélkül nincs folytatás-képernyő */
    g_phase = 1;
    return DOSFE_FIGHT;
}

/* ------------------------------------------------------------------ */
/*  Torna: a párosítás (0x19a39, a 0x96e8d.. csomópontlista), a fa      */
/*  képernyője (0x1aaec, 0x1a378), a meccsek sorrendje (0x1ec19..) és a   */
/*  végeredmény (0x1b4fb)                                               */
/*                                                                     */
/*  A lista 12 meccs (8 játékosnál; 4-nél a 0. és 1. meccsek csak a      */
/*  játékosok helyei): 0..3 nyitó, 4, 5 az első kör vesztesei, 6, 7 az   */
/*  első kör nyertesei, 8 a 7-8., 9 az 5-6., 10 a 3-4. helyért, 11 a      */
/*  döntő. A "nyertes ágú" meccs (0x80) a gyerekei nyerteseit, a másik a  */
/*  vesztesei játszatja egymással.                                      */
/* ------------------------------------------------------------------ */
typedef struct { int ch[2]; int wb; int leaf; int name8, name4; int w, l; } TMatch;
static TMatch g_tm[12];
static int g_tn, g_tslot[8], g_tcec, g_tcur;              /* játékosok száma, a helyek (0x19a39), lejátszott meccsek (0x96cec), a mostani meccs */
static const int T_ORDER8[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const int T_ORDER4[6] = { 6, 7, 8, 9, 10, 11 };
static struct { int opp, own, oppw, valid; } g_trec[8][3];        /* 0x96d31: játékosonként a meccsek (az ellenfél, a saját és az ellenfél nyert köre) */
int dosfe_wins[2];                          /* az utolsó meccs körei (a main.c tölti) */

static void tour_setup(int n)               /* 0x19a39 */
{
    static const int CH[12][2] = { {0,0}, {0,0}, {0,0}, {0,0}, {0,1}, {2,3}, {0,1}, {2,3}, {4,5}, {4,5}, {6,7}, {6,7} };
    static const int WB[12] = { 1, 1, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1 };
    static const int N8[12] = { 0, 0, 0, 0, 2, 2, 1, 1, 3, 4, 5, 6 }, N4[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 6 };
    g_tn = n; g_tcec = 0;
    for (int m = 0; m < 12; m++) {
        g_tm[m].ch[0] = CH[m][0]; g_tm[m].ch[1] = CH[m][1]; g_tm[m].wb = WB[m]; g_tm[m].leaf = m < 4 ? 2 * m : -1;
        g_tm[m].name8 = N8[m]; g_tm[m].name4 = N4[m]; g_tm[m].w = g_tm[m].l = -1;
    }
    int used[8] = { 0 };
    for (int i = 0; i < n; i++) {           /* véletlen sorsolás */
        int pos = rand() % n;
        while (used[pos]) pos = (pos + 1) % n;
        g_tslot[pos] = i; used[pos] = 1;
    }
    memset(g_trec, 0, sizeof g_trec);
    for (int i = n; i < 8; i++) g_tslot[i] = -1;
}

static int tour_part(int m, int side)       /* a meccs egyik résztvevője (-1: még nincs) */
{
    const TMatch *t = &g_tm[m];
    if (g_tn == 8 && t->leaf >= 0) return g_tslot[t->leaf + side];
    int c = t->ch[side];
    if (g_tn == 4 && c < 4) return g_tslot[c];
    return t->wb ? g_tm[c].w : g_tm[c].l;
}

static int tour_playable(int m) { return tour_part(m, 0) >= 0 && tour_part(m, 1) >= 0; }

static int tour_list(int idx) { return g_tn == 8 ? T_ORDER8[idx] : T_ORDER4[idx]; }
static int tour_count(void) { return g_tn == 8 ? 12 : 6; }

static int tour_next_idx(int from)          /* a következő lejátszható meccs a listában */
{
    for (int i = from; i < tour_count(); i++) if (g_tm[tour_list(i)].w < 0 && tour_playable(tour_list(i))) return i;
    return -1;
}

static int g_tswap;                         /* a mostani meccsen felcserélődött a két oldal (az ember az 1. oldalra kerül) */

static void tour_report(int winner_side, int ia)    /* a 0x1f2f8 utáni könyvelés; winner_side: 0 = a g_fighter[0] oldala nyert */
{
    TMatch *t = &g_tm[tour_list(ia)];
    int a = tour_part(tour_list(ia), 0), b = tour_part(tour_list(ia), 1);
    int ws = winner_side ^ g_tswap;
    int w = ws ? b : a, l = ws ? a : b;
    t->w = w; t->l = l;
    int wa = g_tswap ? dosfe_wins[1] : dosfe_wins[0], wb = g_tswap ? dosfe_wins[0] : dosfe_wins[1];
    int k = g_tcec / (g_tn >> 1);           /* a kör száma (0x19b22) */
    if (k > 2) k = 2;
    g_trec[a][k].opp = b; g_trec[a][k].own = wa; g_trec[a][k].oppw = wb; g_trec[a][k].valid = 1;
    g_trec[b][k].opp = a; g_trec[b][k].own = wb; g_trec[b][k].oppw = wa; g_trec[b][k].valid = 1;
    g_tcec++;
}

/* ---- a fa képernyője ---- */
static uint8_t *g_tpan;                     /* a panoráma (tree.cmp, 640 x 200) */
static float g_tscroll = -320;              /* 0x9706d */

static void tglyphs(uint8_t *dst, int stride, const uint8_t *font, int x, int y, const char *s)   /* 8x8-as jelek (a terminál betűi) */
{
    for (; *s; s++, x += 8) {
        unsigned c = (uint8_t)*s - 0x20u;
        if (c >= 0x5c) continue;
        const uint8_t *g = font + (c / 0x28) * 0xa00 + (c % 0x28) * 8;
        for (int r = 0; r < 8; r++)
            for (int i = 0; i < 8; i++)
                if (g[r * 320 + i] && x + i >= 0 && x + i < 640) dst[(y + r) * stride + x + i] = g[r * 320 + i];
    }
}

static void tpic(uint8_t *dst, int stride, const uint8_t *sheet, int idx, int x, int y)       /* 40 x 32 arckép */
{
    const uint8_t *src = sheet + (idx >> 2) * 0x2800 + (idx & 3) * 40;
    for (int r = 0; r < 32; r++) memcpy(dst + (y + r) * stride + x, src + r * 320, 40);
}

/* a 4 meccsből álló oldal a panorámára (0x1a378); pos = a meccs helye az oldalon */
static void tnode(int ia, int pos, const uint8_t *sheet, const uint8_t *font)
{
    static const int SC[4] = { -62, 74, 250, 386 };
    static const int X[4][3] = { { 30, 110, 78 }, { 182, 262, 214 }, { 342, 422, 390 }, { 494, 574, 526 } };
    static const int Y[3] = { 110, 110, 42 };
    static const int COL[4][3] = { { 0x80, 0x81, 0x82 }, { 0x83, 0x84, 0x85 }, { 0x86, 0x87, 0x88 }, { 0x89, 0x8a, 0x8b } };
    (void)SC;
    int m = tour_list(ia);
    int p[3] = { tour_part(m, 0), tour_part(m, 1), g_tm[m].w };
    for (int s = 0; s < 3; s++) {
        int x = X[pos][s], y = Y[s];
        char b[40];
        if (p[s] < 0) tpic(g_tpan, 640, sheet, 8, x, y);
        else {
            tpic(g_tpan, 640, sheet, g_tp[p[s]].fighter - 1, x, y);
            snprintf(b, sizeof b, "(%s)", g_names[g_tp[p[s]].fighter]);
            tglyphs(g_tpan, 640, font, x + 20 - (int)strlen(b) * 4, y + 0x24, b);
            tglyphs(g_tpan, 640, font, x + 20 - (int)strlen(g_tp[p[s]].name) * 4, y + 0x2e, g_tp[p[s]].name);
        }
    }
    if (g_tm[m].w >= 0) {                   /* a nyertes pirosra, a vesztes szürkére színeződik (a keretek palettaelemei) */
        for (int s = 0; s < 2; s++) {
            int win = p[s] == g_tm[m].w;
            g_palbuf[COL[pos][s] * 3] = win ? 0xff : 0x33; g_palbuf[COL[pos][s] * 3 + 1] = win ? 0 : 0x33; g_palbuf[COL[pos][s] * 3 + 2] = win ? 0 : 0x33;
        }
        g_palbuf[COL[pos][2] * 3] = 0xff; g_palbuf[COL[pos][2] * 3 + 1] = 0; g_palbuf[COL[pos][2] * 3 + 2] = 0;
    }
}

/* 1: tovább, -1: Esc */
static int tour_bracket(int ia)
{
    static const int SC[4] = { -62, 74, 250, 386 };
    static const char *const RT[3] = { "1ST ROUND", "2ND ROUND", "3RD ROUND" };
    static const char *const NM[7] = { "OPENING ROUND", "1ST ROUND WINNERS", "1ST ROUND LOSERS", "7&8 RANK PLAYOFF", "5&6 RANK PLAYOFF", "3&4 RANK PLAYOFF", "THE FINAL" };
    uint8_t *tree = load_cmp("fight/front/tree.cmp");
    uint8_t *fg = load_cmp("fight/front/tree_fg.cmp");
    if (!tree || !fg) { free(tree); free(fg); return 1; }
    pal_from(tree, 0x100);
    if (!g_tpan) { g_tpan = malloc(640 * 200); memcpy(g_tpan, tree + 800, 640 * 200); }
    const uint8_t *sheet = fg + 0x1aef, *font = fg + 0xfd20;
    int group = g_tcec & 3;
    /* az oldal 4 meccse: a mostanitól visszafelé (group db), majd előre */
    int list[4], nl = 0, from = ia;
    for (int back = group; back > 0 && from > 0; ) {
        from--;
        if (g_tm[tour_list(from)].w >= 0 || tour_playable(tour_list(from))) back--;
    }
    for (int i = from; i < tour_count() && nl < 4; i++)
        if (tour_playable(tour_list(i)) || g_tm[tour_list(i)].w >= 0) list[nl++] = i;
    for (int k = 0; k < nl; k++) tnode(list[k], k, sheet, font);
    pal_apply();
    /* a fedőréteg: az 1. oldalon a kör neve, alul a meccs neve */
    uint8_t *ov = malloc(SCR_N); memcpy(ov, fg + 800, SCR_N);
    for (int y = 19; y < 168; y++)          /* a fedőrétegből csak a cím (0..18. sor), a két oldalsáv (15 széles) és az alsó sáv (168. sortól) kell: a többi a sprite-lapok helye */
        for (int x = 15; x < 305; x++) ov[y * 320 + x] = 0;
    uint8_t *keep = g_screen; (void)keep;
    int r = g_tcec / (g_tn >> 1); if (r > 2) r = 2;
    { uint8_t *sv = malloc(SCR_N); memcpy(sv, g_screen, SCR_N);
      memcpy(g_screen, ov, SCR_N); g_csheet = fg + 0x956f;
      ctext(0x73, 4, RT[r], 0);
      { const TMatch *t = &g_tm[tour_list(ia)]; const char *nm = NM[g_tn == 8 ? t->name8 : t->name4];
        ctext((320 - ctext_width(nm)) >> 1, 172, nm, 0); }
      g_csheet = NULL;
      memcpy(ov, g_screen, SCR_N); memcpy(g_screen, sv, SCR_N); free(sv); }
    float start = group == 0 ? -320.0f : g_tscroll, target = (float)SC[group];
    uint32_t t = fe_time();
    int res = 0, state = 0;
    float prog = 0;
    (void)any_key();
    while (!res && !g_quit) {
        if (state == 0) {
            prog += 0.25f / 30.0f;      /* 0x1aaec: local_4c += 0.25 (0x90a6f) képkockánként 30-ig (0x90a67): 120 képkocka, egyenletes */
            if (prog >= 1) { prog = 1; state = 1; }
            g_tscroll = start + (target - start) * prog;
        } else if (any_key() || getenv("FX_DOSFE_TOURAUTO")) res = 1;     /* a teszt nem vár gombra */
        int x0 = (int)g_tscroll;
        for (int y = 0; y < 200; y++)
            for (int x = 0; x < 320; x++) {
                int px = x0 + x;
                g_screen[y * 320 + x] = (px >= 0 && px < 640) ? g_tpan[y * 640 + px] : 0;
            }
        for (int i = 0; i < SCR_N; i++) if (ov[i]) g_screen[i] = ov[i];
        if (key_hit(1)) res = -1;
        flip();
        wait_until(t);
        t += 0x4da7;
    }
    free(ov); free(tree); free(fg);
    cls(); flip();
    return res;
}

/* ---- a végeredmény (0x1b4fb) ---- */
static void tour_result(void)
{
    if (getenv("FX_AUTOTEST")) { printf("tour: result"); for (int m = 11; m >= 8; m--) printf(" [%d %d]", g_tm[m].w, g_tm[m].l); printf("\n"); fflush(stdout); }
    uint8_t *tr = load_cmp("fight/front/tourrank.cmp");
    if (!tr) return;
    music_play(2);
    pal_from(tr, 0x100); pal_apply();
    const uint8_t *sheet = tr + 0x3520;
    int order[8], n = 0;
    for (int m = 11; m >= 8; m--) {         /* 1., 2.: a döntő; 3., 4.: a 3-4.; 5., 6.; 7., 8. */
        if (g_tm[m].w >= 0) order[n++] = g_tm[m].w;
        if (g_tm[m].l >= 0) order[n++] = g_tm[m].l;
    }
    static const char *const ORD[8] = { "1ST", "2ND", "3RD", "4TH", "5TH", "6TH", "7TH", "8TH" };
    int per = 4, pages = (n + per - 1) / per, page = 0;
    uint32_t t = fe_time();
    (void)any_key();
    int done = 0, wait = 0;
    while (!done && !g_quit) {
        for (int y = 0; y < 200; y++) memcpy(g_screen + y * 320, tr + 800 + (y % 40) * 320, 320);   /* háttér: a lap tetejének sávja (a többi a sprite-lapok helye) */
        g_csheet = tr + 0x35c0;
        ctext((320 - ctext_width("TOURNAMENT RESULT")) >> 1, 6, "TOURNAMENT RESULT", 0);
        for (int i = 0; i < per; i++) {
            int rank = page * per + i;
            if (rank >= n) break;
            int p = order[rank], y = 28 + i * 42;
            tpic(g_screen, 320, sheet, g_tp[p].fighter - 1, 16, y);
            ctext(64, y + 2, ORD[rank], 0);
            ctext(110, y + 2, g_tp[p].name, 1);
            char b[64];
            for (int k = 0; k < 3; k++) {
                if (!g_trec[p][k].valid) continue;
                snprintf(b, sizeof b, "%c %d-%d %s", g_trec[p][k].own > g_trec[p][k].oppw ? 'W' : 'L', g_trec[p][k].own, g_trec[p][k].oppw, g_tp[g_trec[p][k].opp].name);
                tglyphs(g_screen, 320, tr + 0x8520, 64, y + 14 + k * 9, b);
            }
        }
        g_csheet = NULL;
        flip();
        if (any_key() || key_hit(1) || (getenv("FX_DOSFE_TOURAUTO") && wait > 30)) done = 1;
        wait_until(t);
        t += 0x4da7;
        if (++wait > 60 * 4 && pages > 1) { page = (page + 1) % pages; wait = 0; }
    }
    free(tr);
    cls(); flip();
}

static int g_tia;                           /* a mostani meccs a listában */

/* a következő meccs elkészítése (fa, VS-képernyő); 1: jöhet a harc, 0: vége (végeredmény megjelent) vagy megszakítva */
static int tour_advance(DosFeFight *out)
{
    int ia = tour_next_idx(0);
    if (ia < 0) { tour_result(); return 0; }
    if (tour_bracket(ia) < 0 || g_quit) return 0;
    g_tia = ia;
    if (getenv("FX_AUTOTEST")) { printf("tour: match %d (%d of %d played)\n", tour_list(ia), g_tcec, tour_count()); fflush(stdout); }
    int m = tour_list(ia), a = tour_part(m, 0), b = tour_part(m, 1);
    if (!g_tp[a].human && g_tp[b].human) { int t = a; a = b; b = t; }      /* az ember az 1. oldalra (0x1a378) */
    g_fighter[0] = g_tp[a].fighter; g_fighter[1] = g_tp[b].fighter;
    g_humans = (g_tp[a].human ? 1 : 0) | (g_tp[b].human ? 2 : 0);
    vs_screen();
    fight_req(out, 0);
    out->arena = g_fighter[1];
    out->cont = 0;
    g_tswap = tour_part(m, 0) != a;
    return 1;
}

int dosfe_run(int result, DosFeFight *out)
{
    static int intro_n;                     /* 0x9707e: a bemutató utáni videó sorszáma */
    int cont = result > 0 && (result & DOSFE_RES_CONT);       /* a vesztes a folytatást választotta */
    if (result > 0) result &= ~DOSFE_RES_CONT;
    static int stats_ok;
    if (!stats_ok) {                        /* az indulásnál (0x1d915: 0x1c67c) */
        stats_ok = 1;
        DosFeCfg c; memset(&c, 0, sizeof c);
        if (H.config) H.config(&c, DOSFE_CFG_GET);
        stats_load(c.autosave);
    }
    for (;;) {
        if (g_quit) return dosfe_quit();
        switch (g_state) {
        case 9:                             /* logók */
            play_video("fight/video/gte.brp", 0, 1, 1);
            if (g_quit) break;
            show_picture("fight/front/gtecopy.cmp", 2);
            play_video("fight/video/argonaut.brp", 0, 1, 1);
            g_state = 0xb;
            break;
        case 0xb:                           /* bevezető */
        case 0x21:
            sfx_stop_all();
            sfx_bank_load(1, "welcome");
            g_vid_sfx = 1;
            play_video("fight/video/kw_1.brp", 0, 1, 2);
            wait_until(fe_time() + PIT_SEC);
            music_play(2);
            play_video("fight/video/cuts.brp", 0, 1, 1);
            g_state = 0xd;
            break;
        case 0xc:
        case 0xd:
            g_phase = 0;
            music_play(2);
            if (title_menu() < 0) return dosfe_quit();
            break;
        case 0xe:                           /* bemutató harc: előtte a harcos ismertetője (0x1c194), utána a rekordtábla (0x1cf93) */
            if (g_phase == 0) {
                g_demo_p1 = (g_demo_p1 + 1) & 7;
                if (info_screen(g_demo_p1 + 1) != 0) { g_state = 0xd; break; }       /* gombnyomás: vissza a főmenübe */
                int keep0 = g_fighter[0], keep1 = g_fighter[1], hum = g_humans;
                g_fighter[0] = g_demo_p1 + 1;
                g_fighter[1] = (rand() & 7) + 1;
                g_humans = 0;
                fight_req(out, 1);
                out->arena = (rand() & 0xf) == 7 ? 0 : g_fighter[0];
                out->level = 7;
                g_fighter[0] = keep0; g_fighter[1] = keep1; g_humans = hum;
                g_phase = 1;
                return DOSFE_FIGHT;
            }
            g_phase = 0;
            g_state = 0xd;
            if (result != DOSFE_RES_ABORT && hiscore_screen() != 0) result = DOSFE_RES_ABORT;   /* rekordok; gombnyomás: nincs videó */
            if (result != DOSFE_RES_ABORT) {    /* a bemutató végigment: a soron következő videó */
                static const char *const V[10] = {
                    "intro1", "intro2", "intro3", "intro4", "intro5", "intro6", "intro7", "intro8", "credits", "argonaut" };
                char nm[64];
                snprintf(nm, sizeof nm, "fight/video/%s.brp", V[intro_n % 10]);
                play_video(nm, 0, 1, 0);
                if (intro_n % 10 == 9) intro_n += 2;
                intro_n = (intro_n + 1) % 10;
            }
            result = DOSFE_RES_NONE;
            break;
        case 0xf:                           /* beállítások (0x22dda) */
            config_screen();
            g_state = 0xd;
            break;
        case 0x14:                          /* egy játékos. TODO: bolygóképernyő (az ellenfél választása), rekordok */
            if (g_phase == 0) {
                g_credits[0] = g_credits[1] = 4;
                dosfe_total_pit = 0;
                music_play(3);
                if (select_1p() || g_quit) { g_state = 0xd; break; }
                g_humans = 1;
                ladder_init();
                g_beaten = 1u << (g_fighter[0] - 1);
                g_lad_wins = 0;
                return ladder_next(out);
            }
            if (result == DOSFE_RES_P2 && cont) {   /* vereség után folytatás: egy kredit, újra ugyanaz az ellenfél */
                g_credits[0]--;
                result = DOSFE_RES_NONE; cont = 0;
                return ladder_next(out);
            }
            g_phase = 0;
            if (result == DOSFE_RES_P1) {       /* az ellenfél vesztett: felrobban a bolygója, jön a következő */
                if (++g_lad_wins < 8) {
                    planet_video(g_fighter[1], 1);
                    g_beaten |= 1u << (g_fighter[1] - 1);
                    while (g_lad_pos < 8 && (g_beaten & (1u << (g_ladder[g_lad_pos] - 1)))) g_lad_pos++;
                    result = DOSFE_RES_NONE;
                    return ladder_next(out);
                }
                sfx_stop_all();                 /* mind a nyolc ellenfél legyőzve */
                sfx_bank_load(1, "youw");
                g_vid_sfx = 1;
                play_video("fight/video/win.brp", 0, 0, 0);
                play_video("fight/video/pxan.brp", 0, 0, 0);
                g_state = 0x20;
            } else if (result == DOSFE_RES_P2) {  /* a játékos vesztett, és nem folytatja: a saját bolygója robban fel */
                if (g_lad_wins < 6) planet_video(g_fighter[0], 0);
                else {
                    sfx_stop_all();
                    sfx_bank_load(1, "youl");
                    g_vid_sfx = 1;
                    play_video("fight/video/lose.brp", 0, 0, 0);
                    char nm[64];
                    snprintf(nm, sizeof nm, "fight/video/px%d.brp", g_fighter[0]);
                    play_video(nm, 0, 0, 0);
                }
                g_state = 0xd;
            } else g_state = 0xd;
            result = DOSFE_RES_NONE;
            break;
        case 0x15:                          /* két játékos. TODO: a meccs előtti képernyő (0x236d8) */
            if (g_phase == 1) {             /* meccs után: a vesztes folytatása már megvolt a harctéren (0x2c680) */
                g_phase = 0;
                if (result == DOSFE_RES_P1 || result == DOSFE_RES_P2) {
                    g_keep[0] = g_keep[1] = 0;
                    stats_update(result == DOSFE_RES_P1 ? 0 : 1);
                    stats_screen();
                    if (!cont) g_state = 0xd;       /* a vesztes nem folytatja: vissza a főmenübe */
                } else g_state = 0xd;
                result = DOSFE_RES_NONE; cont = 0;
                break;
            }
            if (g_phase == 0 && g_champ_reset) { g_champ = -1; g_streak = 0; g_champ_reset = 0; }
            music_play(3);
            if (select_2p() || g_quit) { g_state = 0xd; break; }
            g_humans = 3;
            vs_screen();                    /* 0x236d8 */
            fight_req(out, 0);
            out->arena = g_fighter[1];
            out->hc[0] = g_hc[0]; out->hc[1] = g_hc[1];
            out->cont = 3;
            g_phase = 1;
            return DOSFE_FIGHT;
        case 0x20:                          /* befejezés: CD 31, rekord-névbeírás (0x311d8) */
            music_play(0x1f);
            hi_name_entry(g_fighter[0], dosfe_total_pit);
            music_stop();
            g_lad_wins = 0; g_lad_pos = 0;
            g_state = 0xd;
            cls(); flip();
            play_video("fight/video/credits.brp", 0, 1, 0x3c);
            break;
        case 0x29:                          /* teszt: a bolygóképernyő (FX_DOSFE_PLANET = a kijelölt bolygó, 0..8) */
            planet_screen(getenv("FX_DOSFE_PLANET") ? atoi(getenv("FX_DOSFE_PLANET")) : 0);
            g_state = 0xd;
            break;
        case 0x24:                          /* teszt: a harcos-ismertető (FX_DOSFE_FIGHTER) */
            info_screen(getenv("FX_DOSFE_FIGHTER") ? atoi(getenv("FX_DOSFE_FIGHTER")) : 1);
            g_state = 0xd;
            break;
        case 0x22:                          /* teszt: a rekordtábla (FX_DOSFE_STATE=0x22, FX_DOSFE_HI=1: a másik tábla) */
            hiscore_screen();
            if (getenv("FX_DOSFE_HI")) hiscore_screen();
            g_state = 0xd;
            break;
        case 0x23:                          /* teszt: névbeírás a FX_DOSFE_TIME (mp) idővel */
            hi_name_entry(3, (int64_t)(getenv("FX_DOSFE_TIME") ? atoi(getenv("FX_DOSFE_TIME")) : 100) * 1193182);
            g_state = 0xd;
            break;
        case 0x16: {                        /* torna (0x19ceb, 0x1ec19..) */
            if (g_phase == 1) {             /* egy meccs véget ért */
                g_phase = 2;
                if (result == DOSFE_RES_ABORT) { g_phase = 0; g_state = 0xd; result = DOSFE_RES_NONE; break; }
                tour_report(result == DOSFE_RES_P1 ? 0 : 1, g_tia);
                result = DOSFE_RES_NONE;
            }
            if (g_phase == 2) {
                if (tour_advance(out)) { g_phase = 1; return DOSFE_FIGHT; }
                g_phase = 0; g_state = 0xd;
                break;
            }
            int n = tour_register();
            if (!n || g_quit) { g_state = 0xd; break; }
            int aborted = 0;
            for (int i = 0; i < n && !aborted; i++) {      /* 0x1ec19: az emberi játékosok választanak, a gépiek véletlent kapnak (mind különböző) */
                if (g_tp[i].human) {
                    music_play(3);
                    if (select_1p() || g_quit) { aborted = 1; break; }
                    g_tp[i].fighter = (uint8_t)g_fighter[0];
                } else {
                    int f = rand() % 8 + 1, again;
                    do {
                        again = 0;
                        for (int k = 0; k < i; k++) if (g_tp[k].fighter == f) { if (++f > 8) f = 1; again = 1; break; }
                    } while (again);
                    g_tp[i].fighter = (uint8_t)f;
                }
            }
            if (aborted || g_quit) { g_state = 0xd; break; }
            tour_setup(n);
            g_tscroll = -320;
            free(g_tpan); g_tpan = NULL;
            g_phase = 2;
            break;
        }
        case 0x26:                          /* teszt: egy kép (FX_DOSFE_PIC=fight/front/tree.cmp) */
            { uint8_t *img = load_cmp(getenv("FX_DOSFE_PIC") ? getenv("FX_DOSFE_PIC") : "fight/front/tree.cmp");
              if (img) { pal_from(img, 0x100); pal_apply(); memcpy(g_screen, img + 800, SCR_N); flip(); flip(); } }
            g_state = 0xd;
            break;
        case 0x28:                          /* teszt: a statisztika képernyője, utána kilépés a rendes úton (AUTOSAVE: mentés) */
            stats_screen();
            return dosfe_quit();
        case 0x27: {                        /* teszt: egy kitalált 8 fős torna végeredménye (FX_DOSFE_TOURN=4 a 4 fősé) */
            int n = getenv("FX_DOSFE_TOURN") ? atoi(getenv("FX_DOSFE_TOURN")) : 8;
            names_load();
            for (int i = 0; i < 8; i++) { snprintf(g_tp[i].name, sizeof g_tp[i].name, i < 2 ? "PLAYER%d" : "CPU %d", i + 1); g_tp[i].fighter = (uint8_t)(i + 1); g_tp[i].human = i < 2; }
            tour_setup(n);
            for (int k = 0; k < tour_count(); k++) {
                int ia = tour_next_idx(0);
                if (ia < 0) break;
                dosfe_wins[0] = 2; dosfe_wins[1] = k & 1;
                g_tswap = 0;
                tour_report(k % 3 == 0 ? 1 : 0, ia);
            }
            tour_result();
            g_state = 0xd;
            break;
        }
        case 0x25:                          /* teszt: a torna regisztrációja */
            tour_register();
            g_state = 0xd;
            break;
        default:
            g_state = 0xd;
            break;
        }
    }
}
