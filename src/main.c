/*
 * FX Fighter Turbo - open reimplementation (SDL2 + OpenGL)
 *
 * Loads arenas, fighters, animations and move tables straight from the original
 * FIGHT.PAC. Two modes:
 *
 * FIGHT mode (default)
 *   Player 1: A/D = left/right, W = up (jump), S = down (duck), F = punch, G = kick
 *   Player 2: arrows, K = punch, L = kick   (CPU-controlled unless --2p or F3)
 *   F3 toggle P2 human/CPU   F4 toggle P1 CPU (demo)   F5 restart round   R ring-outs on/off
 *   Home fixed camera view on/off, Insert / Delete next / previous view, PageUp / PageDown distance,
 *   arrows (P2 = CPU) turn / tilt the fixed view, Shift = fine steps
 *   M music on/off   X sound effects on/off   - / = music volume   (music/trackNN.mp3 from the CD, optional)
 *   Up/Down arrows are P2 keys - fighters are changed with 1/2 (P1) and 9/0 (P2)
 *
 * VIEWER mode (F1)
 *   Left / Right clip, Up / Down fighter 1, PageUp / PageDown fighter 2, Space pause, , . step
 *
 * Front end: loading screen, main menu, fighter / arena select, VS, best-of-3 matches, 1P ladder
 * (menus: WASD or arrows, Enter/Space/F select, Esc back). --p1/--p2/--arena/--demo/--2p/--fight skip the menus.
 *
 * Both: N next arena, B background, mouse drag orbit, wheel zoom, F11 fullscreen, Esc main menu
 */
#include <SDL.h>
#include "glport.h"
#include "touch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir_p(d) _mkdir(d)
#else
#include <sys/stat.h>
#define mkdir_p(d) mkdir(d, 0755)
#endif
#include "assets.h"
#include "fight.h"
#include "fe3d_gl.h"
#include "fe3d_vm.h"
#include "audio.h"
#include "ui.h"
#include "video.h"
#include "sprfx.h"
#include "wdstack.h"
#include "dos_materials.h"
#include "dosfe.h"
#include "overlay.h"
#include "lang.h"
#ifdef _WIN32
int launcher_main(void);                       /* launcher.c */
#endif

#define MAX_PARTS 32
#define MAX_MATS  256

typedef struct {
    Model   parts[MAX_PARTS];
    int     nparts;
    AniSet  anim;
    MoveSet moves;
    FighterInfo fi;
    GLuint  tex;
    int     id;
    int     clip;
    float   time;
    uint8_t *px;                 /* a textúralap indexei (bank_match: a bőr texelének keresése) */
    int     skin_ok, skin_mask;  /* bank_match: mely TXBANKn-hez van texel (bitek), és kész-e a gyorsítótár */
    float   skin_uv[9][16][2];   /* bankonként és részenként (csempénként) a textúra texelje */
    int     skin_mode[9];        /* bankonként a leggyakoribb index (0..15) */
    char    texname[16];         /* a textúralap neve export/cseréhez: "f4", "f4b" */
    int     neck_bank;           /* a nyak bankja = a bőr (a generált textúra csak erre kerül: a kesztyű nem bőr) */
    GLuint  gen_tex[9];          /* bankonként a generált bőrtextúra (bank_tex) */
} Fighter;

typedef struct {
    Model   parts[MAX_PARTS];
    int     nparts;
    GLuint  floor_tex, bg_tex;
    Rgb     pal[256];
    FighterInfo fi;          /* arena parameters (ring size, fall depth) from fi%d.cmp */
    float   land_half;       /* extent of the lower ground at the fall depth */
    int     id;
    int     detail;          /* floor detail at load (0x4a5888): 0 none, 1 floor_m, 2 floor_h */
    float   fa_acc[18];      /* 0x4f1560: floor animation accumulators */
    int     fa_n[18];        /* steps applied since the part's matrix was last reset */
} Arena;

static Pac       g_pac;
static Material  g_mats[MAX_MATS];
static int       g_nmats;
/* DOS-os adatok (laza FIGHT\ fájlok, nincs material.mat): a palettabankok 0-tól indulnak (a Turbóban 10-től,
 * a Windows 10 rendszerszíne miatt), a csillanás színe ennek megfelelően 127 (Turbo: 137; nincs ellenőrizve) */
static int       g_dos, g_bank0 = 10, g_hl_col = 137;
static float     g_dos_ly = -1.0f;                 /* a DOS-os fény y-komponensének előjele (a forgatás iránya) */
static Arena     g_arena;
static Fighter   g_f[2];
static Model     g_shadow;
static AniSet    g_generic;              /* fighters/f0.ani: shared reaction animations */
static Fight     g_fight;
static int       g_game = 1;
static int       g_ringouts = 1;
static float     g_view_yaw = -1.5708f, g_yaw_ofs = 0, g_cam_x = 0, g_cam_y = 0;
static float     g_yaw = 0.6f, g_pitch = 0.38f, g_dist = 5.0f;
static int       g_paused = 0, g_show_bg = 1;
static float g_cam_line, g_cam_D, g_eye[3], g_cdir[3];
static int   g_cam_track;
static float g_bg_turn = 90, g_cm_pitch_bg = 88;
#define CAM_FOV_V 45.0f                 /* br_camera field_of_view 0x1ffe, aspect 0x175c2 = 1.46 */
#define CAM_ASPECT 1.46f

/* ---- front end / match state ---- */
enum { ST_FIGHT, ST_FE3D, ST_VIDEO, ST_CREDITS, ST_DOSFE };   /* ST_DOSFE: a DOS-os menük (dosfe.c) futnak */
static int  g_state = ST_FE3D, g_state_t;      /* 3D menus or a fight; ticks spent in it */
static int  g_two_players;                      /* match type: 0 = 1 player vs CPU ladder, 1 = 2 players */
static int  g_debug_fight;                      /* started from the command line: endless rounds */
static int  g_round = 1, g_match_over_t;        /* round number, ticks left on the match result */
static int  g_pick[2], g_arena_sel = 1;         /* the match the front end asked for */
static int  g_ladder[16], g_nladder, g_ladder_pos;
/* continue screen (continue.c, 0x4368c0): after a lost 1P match and after every 2P match */
static struct { int on, side, phase, n_last; float x, v; double left; unsigned prev; } g_cont;
static int  g_champ_side = -1, g_champ_streak, g_champ_keep;   /* 2P champion (0x4a1d68 / 0x4a1d6c) */
static int  g_lad_resume, g_lad_old;            /* 1P continue: keep the ladder (status 20, op ED) */
static void cont_draw(int w, int h);
static void play_videos(const char *const *names, int n, void (*done)(void));
static void video_draw(int w, int h);
static void credits_draw(int w, int h);
static double g_ladder_time;                    /* 1P ladder: fight time so far in seconds (0x4c7320, real time) */
static int  g_bank0_front;                      /* sound bank 0 holds frontend.fxl (menus) */

/* ---- options (saved in the user's preferences folder) ---- */
typedef struct { int fullscreen, vsync, music, sfx, rounds, round_secs, ringouts, rumble, difficulty, hc[2], speed, ring_guard, input_buffer, det[7], quick_cont, challenger,
                 autosave, lod[2], wide, widefill, bankmatch, bankscale, banktex, texdump, texhd, boss, planetsw, pad2; } Config;    /* DOS: a statisztika mentése, modell-részletesség (DETAIL), SCREEN WIDE */
static char g_pad_map[4][96] = { "x,y,leftshoulder,lefttrigger", "a,b,rightshoulder,righttrigger", "start", "back" };   /* ütés, rúgás, szünet, vissza */
static int g_cfg_msaa = 4;                         /* élsimítás (msaa=0/2/4/8): az ablak létrehozásakor */
static Config g_cfg = { 0, 1, 6, 9, 3, 60, 1, 1, 4, { 3, 3 }, 1, 1, 4, { 1, 1, 1, 1, 2, 2, 1 }, 0, 1, 0, { 1, 1 }, 0, 1, 1, 100, 1, 0, 1, 0, 0, 0 };   /* difficulty: CPU level 0..7 (0x4a587c); hc: handicap
                                                                 * 0..7 (0x4a5878, shown 1..8; the original's default is 2) */
/* game speed 1..3 (0x4a5899): PIT ticks per fight frame from 0x4a1cf0 (24850, 19880, 17890),
 * i.e. 48, 60 and 66.7 Hz */
static int speed_pit(int sp)
{
    static const int DOS_SPEED[4] = { 24800, 20800, 17500, 15500 };     /* DOS 0x95baf: a GAME SPEED 0..3 (*..****) */
    if (g_dos) return DOS_SPEED[sp < 0 ? 0 : sp > 3 ? 3 : sp];
    return sp >= 3 ? 17890 : sp == 2 ? 19880 : 24850;
}
static double tick_secs(void) { return (double)speed_pit(g_cfg.speed) / 1193182.0; }
static SDL_Window *g_win;
static int  g_fight_paused;
static SDL_GameController *g_pad[2];            /* game controller of player 1 / 2 */
static int  g_pad_dir[2][2];                    /* last stick direction per pad (menu navigation) */
static int  g_last_health[2];
static int  g_hidden[2];                         /* 0x4a8828: fighter not drawn yet (beaming in) */
static int  g_fe_ok, g_fe_mode = -1;            /* 3D front end loaded; mode of the match it started, -1 = none */
static void fe_enter(void);
static void fe_enter_entry(int entry);
static int challenger_ok(void);
static void challenger_join(void);
static int32_t time_digits(int secs);
static void hs_load(void);
static void hs_to_opt(FeVm *vm);
static void fe_sys(FeVm *vm, int op, void *user);
/* endurance (FUN_00419219): two teams of up to 4; after each bout only the loser brings the next
 * fighter, the winner keeps the health he has left; no time limit; the team that runs out loses */
static int  g_endu;                             /* endurance match running */
static int  g_endu_id[2][4], g_endu_human[2][4], g_endu_n[2], g_endu_pos[2];
/* tournament (FUN_00431676, Wraptour.c): 4 or 8 entrants, a placement bracket (every place is
 * played out), the 3D front end shows the VS screen between matches and the standings at the end */
static int  g_tour, g_tour_vs;                   /* tournament running; its VS screen is on */
static int  g_tour_f[8], g_tour_h[8], g_tour_n;  /* entrant fighter, human flag, count */
static int  g_tour_node, g_tour_first, g_tour_a, g_tour_b;   /* match node, entrants on the P1 / P2 side */
static int  g_tn_win[20], g_tn_lose[20];
static void tour_play(void);
static void tour_result(int winner_side);
/* fight keys as DirectInput scan codes, in the order of the original config block (0x4a588a,
 * read by FUN_00428036): per player forward and back as seen from the starting side, up, down,
 * punch, kick. The port's defaults (the original's are C X A Z V Q / N M L , B P). */
static int g_pause_key = 0x58;                  /* DOS: a szünet gombja (0x93985, alapból F12) */
static uint8_t g_keys[12] = { 0x20, 0x1e, 0x11, 0x1f, 0x21, 0x22,      /* D A W S F G */
                              0xcb, 0xcd, 0xc8, 0xd0, 0x25, 0x26 };    /* left right up down K L */
static SDL_Scancode g_key_sc[2][6];             /* per player: screen left, right, up, down, punch, kick */
static int di_scan(SDL_Scancode s);
static SDL_Scancode sdl_scan(int di);
static void keys_apply(void);

/* ------------------------------------------------------------------ */
static const uint8_t *getf(const char *fmt, int a, size_t *sz)
{
    char name[128];
    snprintf(name, sizeof name, fmt, a);
    return pac_get(&g_pac, name, sz);
}

static int next_pot(int v) { int p = 1; while (p < v) p <<= 1; return p; }

/* Indexed -> RGBA texture. Non power-of-two images (the 640x200 panoramas) are resampled
 * to power-of-two sizes so they also work on old / software OpenGL implementations. */
static GLuint upload_indexed(const uint8_t *idx, int sw, int sh, const Rgb *pal, int key0)
{
    int w = next_pot(sw), h = next_pot(sh);
    uint8_t *rgba = malloc((size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int sx = x * sw / w, sy = y * sh / h, i = y * w + x;
            uint8_t v = idx[sy * sw + sx];
            Rgb c = pal[v];
            rgba[i*4+0] = c.r; rgba[i*4+1] = c.g; rgba[i*4+2] = c.b;
            rgba[i*4+3] = (key0 && v == 0) ? 0 : 255;
        }
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    free(rgba);
    return t;
}

/* ---- textúra-export és -csere (tex_dump / tex_hd) ----
 * Export: a palettával kiszínezett textúra PNG-ként a <játék>/textures_dump/ mappába (a fájl neve a .cmp neve
 * .png kiterjesztéssel, pl. f4.png, floor_h3.png, pic3.png). Csere: ha van <játék>/textures/<név>.png (vagy .tga), azt tölti be
 * bármilyen felbontásban (HD csomag); ilyenkor a színek a képéi, nem az aréna palettájáé. Bővítés, nem az eredetiből. */
/* PNG olvasás/írás: stb_image (csak PNG) és stb_image_write, a third_party mappából */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
static char g_pac_dir[1024];
static int g_tex_noreplace;                    /* a teljes exportnál ne töltse be a cseréket */

static void tex_basename(const char *path, char *out, size_t n)
{
    const char *b = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
    snprintf(out, n, "%s", b);
    char *dot = strrchr(out, '.');
    if (dot) *dot = 0;
}

static int tex_dump_on(void)
{
    const char *e = getenv("FX_TEXDUMP");
    return (e && *e && *e != '0') || g_cfg.texdump;
}

/* a palettával kiszínezett textúra PNG-ként (a kiindulás a felskálázókhoz) */
static void png_write(const char *fn, const uint8_t *idx, int w, int h, const Rgb *pal)
{
    uint8_t *rgb = malloc((size_t)w * h * 3);
    if (!rgb) return;
    for (int i = 0; i < w * h; i++) { Rgb c = pal[idx[i]]; rgb[i*3+0] = c.r; rgb[i*3+1] = c.g; rgb[i*3+2] = c.b; }
    if (!stbi_write_png(fn, w, h, 3, rgb, w * 3)) fprintf(stderr, "%s: PNG write failed\n", fn);
    free(rgb);
}

/* PNG -> RGBA (felülről lefelé), nincs-e fájl: NULL, hangtalanul */
static uint8_t *png_read(const char *fn, int *ow, int *oh)
{
    int n;
    uint8_t *px = stbi_load(fn, ow, oh, &n, 4);
    if (!px) { FILE *f = fopen(fn, "rb"); if (f) { fclose(f); fprintf(stderr, "%s: unsupported PNG (%s)\n", fn, stbi_failure_reason()); } return NULL; }
    if (*ow > 8192 || *oh > 8192) { fprintf(stderr, "%s: PNG too large (max 8192)\n", fn); stbi_image_free(px); return NULL; }
    return px;
}

static void tga_write(const char *fn, const uint8_t *idx, int w, int h, const Rgb *pal)
{
    FILE *f = fopen(fn, "wb");
    if (!f) return;
    uint8_t hd[18] = { 0, 0, 2 };
    hd[12] = w & 255; hd[13] = w >> 8; hd[14] = h & 255; hd[15] = h >> 8; hd[16] = 32; hd[17] = 0x28;   /* felülről lefelé, 8 bit alfa */
    fwrite(hd, 1, 18, f);
    uint8_t *row = malloc((size_t)w * 4);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            Rgb c = pal[idx[y * w + x]];
            row[x*4+0] = c.b; row[x*4+1] = c.g; row[x*4+2] = c.r; row[x*4+3] = 255;
        }
        fwrite(row, 1, (size_t)w * 4, f);
    }
    free(row);
    fclose(f);
}

/* 24/32 bites, tömörítetlen (2) vagy RLE (10) TGA -> RGBA, felülről lefelé */
static uint8_t *tga_read(const char *fn, int *ow, int *oh)
{
    FILE *f = fopen(fn, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = n > 18 ? malloc((size_t)n) : NULL;
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return NULL; }
    fclose(f);
    int type = d[2], w = d[12] | d[13] << 8, h = d[14] | d[15] << 8, bpp = d[16], top = d[17] & 0x20;
    int bp = bpp / 8;
    if ((type != 2 && type != 10) || (bpp != 24 && bpp != 32) || d[1] || w <= 0 || h <= 0 || w > 8192 || h > 8192) {
        fprintf(stderr, "%s: unsupported TGA (only 24/32-bit truecolour)\n", fn); free(d); return NULL;
    }
    const uint8_t *p = d + 18 + d[0], *end = d + n;
    uint8_t *out = calloc((size_t)w * h, 4);
    long tot = (long)w * h, i = 0;
    while (i < tot) {
        int cnt = 1, rle = 0;
        if (type == 10) { if (p >= end) break; cnt = (*p & 0x7f) + 1; rle = *p++ & 0x80; }
        for (int k = 0; k < cnt && i < tot; k++, i++) {
            if (p + bp > end) { i = tot; break; }
            long y = i / w, x = i % w, row = top ? y : h - 1 - y;
            uint8_t *o = out + (row * w + x) * 4;
            o[0] = p[2]; o[1] = p[1]; o[2] = p[0]; o[3] = bp == 4 ? p[3] : 255;
            if (!rle || k == cnt - 1) p += bp;
        }
    }
    free(d);
    *ow = w; *oh = h;
    return out;
}

#ifndef GL_GENERATE_MIPMAP
#define GL_GENERATE_MIPMAP 0x8191
#endif
static GLuint upload_rgba(const uint8_t *src, int sw, int sh)
{
    int w = next_pot(sw), h = next_pot(sh);
    GLint mx = 0; glGetIntegerv(GL_MAX_TEXTURE_SIZE, &mx);
    if (mx > 0) { if (w > mx) w = mx; if (h > mx) h = mx; }
    uint8_t *rgba = (uint8_t *)src;
    if (w != sw || h != sh) {
        rgba = malloc((size_t)w * h * 4);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                memcpy(rgba + ((size_t)y * w + x) * 4, src + ((size_t)(y * sh / h) * sw + x * sw / w) * 4, 4);
    }
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);   /* GL 1.4: a nagy felbontású lapok kicsinyítve se villogjanak */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (rgba != src) free(rgba);
    return t;
}

/* az indexelt textúra feltöltése, közben export és csere a fájlnév (pl. "fight/fighters/f4.cmp") alapján */
static GLuint tex_indexed(const char *name, const uint8_t *px, int w, int h, const Rgb *pal)
{
    char base[128], fn[1400];
    tex_basename(name, base, sizeof base);
    if (tex_dump_on()) {
        snprintf(fn, sizeof fn, "%stextures_dump", g_pac_dir); mkdir_p(fn);
        snprintf(fn, sizeof fn, "%stextures_dump/%s.png", g_pac_dir, base);
        FILE *e = fopen(fn, "rb");
        if (e) fclose(e);                                   /* a már kiírtat nem írja felül (az első paletta marad) */
        else { png_write(fn, px, w, h, pal); printf("texture dumped: %s\n", fn); }
    }
    if (g_cfg.texhd && !g_tex_noreplace) {
        int tw, th;
        snprintf(fn, sizeof fn, "%stextures/%s.png", g_pac_dir, base);
        uint8_t *rgba = png_read(fn, &tw, &th), *pngbuf = rgba;
        if (!rgba) { snprintf(fn, sizeof fn, "%stextures/%s.tga", g_pac_dir, base); rgba = tga_read(fn, &tw, &th); }
        if (rgba) {
            GLuint t = upload_rgba(rgba, tw, th);
            if (pngbuf) stbi_image_free(pngbuf); else free(rgba);
            printf("texture replaced: %s (%dx%d)\n", fn, tw, th);
            return t;
        }
    }
    return upload_indexed(px, w, h, pal, 0);
}

static GLuint load_cmp_tex(const char *fmt, int a, int w, const Rgb *pal)
{
    size_t sz, usz;
    const uint8_t *d = getf(fmt, a, &sz);
    if (!d) return 0;
    uint8_t *px = cmp_decode(d, sz, &usz);
    if (!px) return 0;
    char nm[256]; snprintf(nm, sizeof nm, fmt, a);
    GLuint t = tex_indexed(nm, px, w, (int)(usz / (size_t)w), pal);
    free(px);
    return t;
}

/* ------------------------------------------------------------------ */
static void arena_free(Arena *a)
{
    for (int i = 0; i < a->nparts; i++) model_free(&a->parts[i]);
    if (a->floor_tex) glDeleteTextures(1, &a->floor_tex);
    if (a->bg_tex) glDeleteTextures(1, &a->bg_tex);
    memset(a, 0, sizeof *a);
}

/* floor part animation (0x428f0a, every frame with f = ticks since the last one; here once per tick): only at
 * the highest floor detail, not paused, not in arena 5. The floor actor's children are in reverse file order and
 * the loop stops before the last one, so file part k uses slot k + 18 - N and part 0 never moves. Used by
 * arena 0xa (two walls slide along z) and 0xb (the wireframe dome turns). Reset at round setup (0x4464c2). */
static void floor_anim_reset(Arena *a) { memset(a->fa_acc, 0, sizeof a->fa_acc); memset(a->fa_n, 0, sizeof a->fa_n); }

static void floor_anim_tick(Arena *a)
{
    if (a->detail != 2 || a->id == 5) return;
    int stop = 0;
    for (int k = a->nparts - 1; k >= 1; k--) {
        int j = k + 18 - a->nparts;
        if (j < 0) break;
        a->fa_acc[j] += a->fi.fa_speed[j];
        if (fabsf(a->fa_acc[j]) >= fabsf(a->fi.fa_limit[j])) {
            if (!(a->fi.fa_type[j] & 0x80)) { a->fa_n[j] = 0; a->fa_acc[j] = 0; }   /* identity, then this step */
            else stop = 1;                            /* one-shot: stays put (this and the later parts) */
        }
        if (!stop) a->fa_n[j]++;
    }
}

/* the part's accumulated matrix: n steps, each truncated like the original (16.16 units, BrAngle) */
static void floor_anim_apply(const Arena *a, int k)
{
    int j = k + 18 - a->nparts;
    if (a->detail != 2 || k < 1 || j < 0 || !a->fa_n[j]) return;
    float sp = a->fi.fa_speed[j], n = (float)a->fa_n[j];
    int kind = a->fi.fa_type[j] & 0x7f;
    if (kind >= 3 && kind <= 5) {
        float deg = n * truncf(sp * 182.0f) * 360.0f / 65536.0f;
        glRotatef(deg, kind == 3, kind == 4, kind == 5);
    } else {
        float d = n * truncf(sp * 65536.0f) / 65536.0f;
        glTranslatef(kind == 1 ? d : 0, kind == 1 || kind == 2 ? 0 : d, kind == 2 ? d : 0);
    }
}

static int arena_load(Arena *a, int id)
{
    arena_free(a);
    a->id = id;
    size_t sz;
    const uint8_t *d = getf("fight/bgrounds/picp%x.cmp", id, &sz);
    uint8_t *dos_bg = NULL; size_t dos_usz = 0;
    if (!d) {                                   /* DOS: a paletta a háttérkép fejléce után van (pic%d.cmp) */
        d = getf("fight/bgrounds/pic%x.cmp", id, &sz);
        dos_bg = d ? cmp_decode(d, sz, &dos_usz) : NULL;
        if (!dos_pic_split(dos_bg, dos_usz, a->pal, NULL)) { free(dos_bg); return 0; }
    } else if (!pal_load_pixelmap(d, sz, a->pal)) return 0;
    /* floor detail (0x41bfd0): 0 no floor model at all, 1 floor_m%x (the same plain ring for every arena),
     * 2 floor_h%x (the full scenery); the texture floor_%c%x.cmp falls back to the h one */
    a->detail = g_cfg.det[5] < 0 ? 0 : g_cfg.det[5] > 2 ? 2 : g_cfg.det[5];
    /* DOS (0x2d4a5 / 0x26a40: floor_%c%d, a betű a "lmh" sztring a részletesség szerint): a 0 fokozat nem "nincs padló",
     * hanem a floor_l%d.dat, egy egyszerű lapos ring (a textúra a floor_h-é, mert floor_l%d.cmp nincs) */
    if (a->detail || g_dos) {
        d = getf(a->detail == 0 ? "fight/floors/floor_l%x.dat" : a->detail == 1 ? "fight/floors/floor_m%x.dat" : "fight/floors/floor_h%x.dat", id, &sz);
        if (!d) d = getf("fight/floors/floor_h%x.dat", id, &sz);
        if (d) a->nparts = model_load_all(d, sz, a->parts, MAX_PARTS);
        if (a->detail == 1 && getf("fight/floors/floor_m%x.cmp", id, NULL))
            a->floor_tex = load_cmp_tex("fight/floors/floor_m%x.cmp", id, 256, a->pal);
        else a->floor_tex = load_cmp_tex("fight/floors/floor_h%x.cmp", id, 256, a->pal);
    }
    g_fight.no_floor = a->detail == 0 && !g_dos;     /* DOS-on mindig van padlómodell: a leesés és a ringszél működik */
    if (dos_bg) {
        size_t np; const uint8_t *px = dos_pic_split(dos_bg, dos_usz, NULL, &np);
        { char nm[64]; snprintf(nm, sizeof nm, "fight/bgrounds/pic%x.cmp", id); a->bg_tex = tex_indexed(nm, px, 640, (int)(np / 640), a->pal); }
        free(dos_bg);
    } else a->bg_tex = load_cmp_tex("fight/bgrounds/pic%x.cmp", id, 640, a->pal);
    d = getf("fight/fighters/fi%d.cmp", id, &sz);
    if (d) fighter_info_load(&a->fi, d, sz);
    a->land_half = 0;                           /* where a fighter falling out of the ring can land */
    for (int i = 0; i < a->nparts; i++)
        for (int k = 0; k < a->parts[i].nverts; k++) {
            const Vec3 *v = &a->parts[i].verts[k];
            if (fabsf(v->z - a->fi.fall_depth) < 0.25f) {
                float e = fmaxf(fabsf(v->x), fabsf(v->y));
                if (e > a->land_half) a->land_half = e;
            }
        }
    ui_load_bout(&g_pac, a->pal);               /* in-fight messages use the arena palette */
    if (g_dos) ui_load_bout_dos(&g_pac, a->pal);
    return 1;
}

static void fighter_free(Fighter *f)
{
    for (int i = 0; i < f->nparts; i++) model_free(&f->parts[i]);
    ani_free(&f->anim);
    moveset_free(&f->moves);
    if (f->tex) glDeleteTextures(1, &f->tex);
    for (int n = 0; n < 9; n++) if (f->gen_tex[n]) glDeleteTextures(1, &f->gen_tex[n]);
    free(f->px);
    memset(f, 0, sizeof *f);
}

static int fighter_exists(int id)
{
    return getf("fight/fighters/fm%d.dat", id, NULL) && getf("fight/fighters/f%d.ani", id, NULL)
        && (g_dos || getf("fight/fighters/f%d.cmp", id, NULL)) && getf("fight/moves/f%d.hdr", id, NULL)
        && getf("fight/moves/f%d.ste", id, NULL);
}

/* port extension: Jerzan (fighter 12) is unfinished in FIGHT.EXE. Its animations are Magnon's (f12.ani == f1.ani)
 * and only the skull, hands and feet of fm12.dat / fm12b.dat have a shape: every vertex of the other parts is
 * one point. Those parts take Magnon's geometry (same skeleton), drawn with Jerzan's own material and texture. */
static void jerzan_body(Fighter *f)
{
    size_t sz;
    const uint8_t *d = getf("fight/fighters/fm%d.dat", 1, &sz);
    if (!d) return;
    Model mg[MAX_PARTS];
    int n = model_load_all(d, sz, mg, MAX_PARTS);
    for (int i = 0; i < f->nparts; i++) {
        Model *m = &f->parts[i];
        float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
        for (int v = 0; v < m->nverts; v++) {
            const float *p = &m->verts[v].x;
            for (int k = 0; k < 3; k++) { if (p[k] < lo[k]) lo[k] = p[k]; if (p[k] > hi[k]) hi[k] = p[k]; }
        }
        if (m->nverts && (hi[0] - lo[0]) + (hi[1] - lo[1]) + (hi[2] - lo[2]) > 1e-4f) continue;   /* has a shape */
        for (int j = 0; j < n; j++) {
            if (strcmp(mg[j].name, m->name) || !mg[j].nverts) continue;
            Model t = mg[j];
            for (int k = 0; k < t.nfaces; k++) t.faces[k].mat = 1;    /* Jerzan's (only) material */
            free(t.mats); t.mats = m->mats; t.nmats = m->nmats; m->mats = NULL; m->nmats = 0;
            memcpy(t.name, m->name, sizeof t.name);
            model_free(m);
            *m = t;
            memset(&mg[j], 0, sizeof mg[j]);
            break;
        }
    }
    for (int j = 0; j < n; j++) model_free(&mg[j]);
}

static GLuint load_fighter_sheet(const Fighter *f, int id, int alt, const Rgb *pal);

static int fighter_load(Fighter *f, int id, const Rgb *pal)
{
    int clip = f->clip;
    fighter_free(f);
    f->id = id;
    /* Mirror match: player 2 gets the alternate costume (fm%db.dat / f%db.cmp), like FIGHT.EXE. */
    int alt = (f == &g_f[1] && g_f[0].id == id && getf("fight/fighters/fm%db.dat", id, NULL)
               && (getf("fight/fighters/f%db.cmp", id, NULL) || !getf("fight/fighters/f%d.cmp", id, NULL)));
    size_t sz;
    /* DOS (0x15xxx): DETAIL LOW (0x9396c[játékos] == 0) a low-poly fl%d.dat, HIGH az fm%d.dat; ha nincs meg, az f%d.dat */
    int low = g_dos && !g_cfg.lod[f == &g_f[1]];
    const uint8_t *d = NULL;
    if (low) d = getf(alt ? "fight/fighters/fl%db.dat" : "fight/fighters/fl%d.dat", id, &sz);
    if (!d) d = getf(alt ? "fight/fighters/fm%db.dat" : "fight/fighters/fm%d.dat", id, &sz);
    if (!d && g_dos) d = getf("fight/fighters/f%d.dat", id, &sz);
    if (!d) return 0;
    f->nparts = model_load_all(d, sz, f->parts, MAX_PARTS);
    if (id == 12) jerzan_body(f);
    d = getf("fight/fighters/f%d.ani", id, &sz);
    if (!d || !ani_load(d, sz, &f->anim)) { fprintf(stderr, "bad anim f%d\n", id); return 0; }
    f->tex = load_fighter_sheet(f, id, alt, pal);
    snprintf(f->texname, sizeof f->texname, "f%d%s", id, alt ? "b" : "");
    free(f->px); f->px = NULL; f->skin_ok = 0;
    for (int n = 0; n < 9; n++) if (f->gen_tex[n]) { glDeleteTextures(1, &f->gen_tex[n]); f->gen_tex[n] = 0; }
    { size_t psz, pusz; const uint8_t *pd = getf(alt ? "fight/fighters/f%db.cmp" : "fight/fighters/f%d.cmp", id, &psz);
      if (pd) { f->px = cmp_decode(pd, psz, &pusz); if (f->px && pusz < 65536) { free(f->px); f->px = NULL; } } }
    f->clip = clip < f->anim.nclips ? clip : 0;
    size_t hs, ss;
    const uint8_t *hd = getf("fight/moves/f%d.hdr", id, &hs), *sd = getf("fight/moves/f%d.ste", id, &ss);
    if (hd && sd) moveset_load(&f->moves, hd, hs, sd, ss);
    hd = getf("fight/fighters/fi%d.cmp", id, &hs);
    if (hd) fighter_info_load(&f->fi, hd, hs);
    return 1;
}

static int next_fighter(int id, int dir)
{
    for (int k = 0; k < 20; k++) {
        id += dir;
        if (id < 1) id = 13;
        if (id > 13) id = 1;
        if (fighter_exists(id)) return id;
    }
    return id;
}

/* ------------------------------------------------------------------ */
static void face_normal(const Vec3 *a, const Vec3 *b, const Vec3 *c, float n[3])
{
    float u[3] = { b->x - a->x, b->y - a->y, b->z - a->z };
    float v[3] = { c->x - a->x, c->y - a->y, c->z - a->z };
    n[0] = u[1]*v[2] - u[2]*v[1]; n[1] = u[2]*v[0] - u[0]*v[2]; n[2] = u[0]*v[1] - u[1]*v[0];
    float l = sqrtf(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]);
    if (l > 0) { n[0] /= l; n[1] /= l; n[2] /= l; }
}

/* Shading rules reverse engineered from the data:
 *  - Every 256x256 texture (fighters f%d.cmp, floors floor_h%x.cmp) is a 4x4 grid of
 *    64x64 tiles; the i-th model of the .dat file uses tile i, its UVs are 0..1 inside it.
 *  - Materials named TX* are textured, the rest are flat: their colour is palette bank
 *    index_base .. index_base+index_range (BANKn = 10+16*(n-1)), a dark->bright ramp. */
static const Rgb *g_cur_pal;

/* fighter detail (0x4a5883..86, per player: texture, shading; 0x444... "TYPE: FLAT / GOURARD [TEXTURED]"):
 * DM_TEX draws the textures (off: material colours), DM_SMOOTH Gouraud shading (off: flat) */
enum { DM_TEX = 1, DM_SMOOTH = 2 };
static int g_draw_mode = DM_TEX;
/* the floor pass: the floor materials (0x41cdcd) instead of the fighter ones */
static int g_floor_pass;

/* ---- BRender index lighting (SOFTRNDX, see docs/FORMATS.md "Színezés") ----
 * One direct light along world +Z with strength s = 1 / attenuation_c (0x4a4470[arena]: 0.9, or -0.6 in
 * arenas 0, 8, 9 = lit from below), no ambient light. Per vertex (Gouraud) or per face:
 *   l = ka + (d > 0 ? kd d + spec : 0),  d = s (n . L),  spec = h > 0.6172 ? h ks s / (p - p h + h) : 0,
 *   h = n . normalize(L + eye);  l is clamped to [0, 1).
 * Untextured faces: palette[base + 0.5 + range l]. Lit textured faces: colmap row 0.5 + 63 l (row 48 = the
 * raw texel, below it darker ~ row / 48, above it whitening toward palette colour 137, reached at row 60).
 * The port draws them with two texture stages: texel * min(row / 48, 1) (primary RGB), then a blend toward
 * palette[137] by clamp((row - 48) / 12, 0, 1) (primary alpha). Unlit textured faces: raw texels. */
static float g_light_eye[3] = { 0, 0, 1 }, g_light_s = 1.111f;

enum { SH_GL, SH_RAW, SH_TEXLIT, SH_RAMP, SH_FLAT };   /* SH_FLAT: one unlit palette colour */
typedef struct { int kind, smooth, base, range; float ka, kd, ks, pw; } Shade;

/* the material's bank number from its name: TXBANK6 -> 6, FBANK2 -> 2, TXGFLOOR3 -> 3 */
static int mat_bank(const char *s) { while (*s && (*s < '0' || *s > '9')) s++; return atoi(s); }

static int g_skin_mask;                           /* a rajzolt harcos: mely lapos BANKn-hez van textúra-texel (bitek, bank_match) */
static float g_skin_uv[9][16][2];                 /* bankonként és részenként a texel a textúralapon */
static GLuint g_skin_gen[9];                      /* bankonként a generált bőrtextúra (0 = nincs) */
static int g_skin_neck;                           /* a rajzolt harcos bőr-bankja (a nyak anyaga) */

static Shade shade_of(const char *mn, int textured)
{
    Shade sh = { SH_GL, 0, 0, 0, 0, 0, 0, 20 };
    if (g_floor_pass) {                               /* floor materials (0x41cdcd) */
        int txf = !strncmp(mn, "TXFFLOOR", 8), txg = !strncmp(mn, "TXGFLOOR", 8);
        int n = mat_bank(mn);
        if ((txf || txg) && n >= 1 && n <= 8) {
            if (textured) { sh.kind = SH_RAW; return sh; }   /* TXF unlit; TXG without a shade table */
            sh.kind = SH_RAMP; sh.base = 16 * (n - 1) + g_bank0; sh.range = 10; sh.smooth = txg;
            if (txg) { sh.ka = .35f; sh.kd = .30f; sh.ks = .99f; } else { sh.ka = .15f; sh.kd = .45f; sh.ks = .15f; }
            return sh;
        }
        if ((!strncmp(mn, "GFLOOR", 6) || !strncmp(mn, "FFLOOR", 6)) && n >= 1 && n <= 8) {
            /* material.mat: ka .2, kd 1.2, ks 1.96, which wrap in the 16 bit fraction to .2 / .96 (guess) */
            sh.kind = SH_RAMP; sh.base = 16 * (n - 1) + g_bank0; sh.range = 10; sh.smooth = mn[0] == 'G';
            sh.ka = .2f; sh.kd = .2f; sh.ks = .96f;
            return sh;
        }
        if (!strcmp(mn, "FLOOR_COLOUR") && g_arena.detail < 2) { sh.kind = SH_FLAT; sh.base = 0x20; return sh; }
        if (!strcmp(mn, "LASER")) { sh.kind = SH_FLAT; sh.base = 100; return sh; }
        return sh;
    }
    /* fighters (0x41c6c0): mode = texture * 2 | gouraud picks ka / kd / ks (0x4a4508) */
    static const float K[4][3] = { { .3f, .3f, .5f }, { .3f, .3f, .5f }, { .4f, .3f, .5f }, { .5f, .2f, .1f } };
    int tex = (g_draw_mode & DM_TEX) != 0, gour = (g_draw_mode & DM_SMOOTH) != 0;
    int tx = mn[0] == 'T' && mn[1] == 'X', n = mat_bank(mn);
    const char *b = tx ? mn + 2 : mn;                 /* BANKn / FBANKn (2ANK / 2BANK: player 2 copies) */
    int fb = b[0] == 'F';
    if (!strstr(b, "ANK") || n < 1 || n > 8) return sh;
    const float *k = K[tex * 2 + gour];
    sh.ka = k[0]; sh.kd = k[1]; sh.ks = k[2];
    if (g_dos) {                                      /* DOS 0x14eee: TX anyag ka .45 kd .35 ks 0 power 100; BANK: ka .05 kd .3 ks .99 power 20 */
        if (tx) { sh.ka = .45f; sh.kd = .35f; sh.ks = 0; sh.pw = 100; }
        else    { sh.ka = .05f; sh.kd = .30f; sh.ks = .99f; sh.pw = 20; }
    }
    sh.smooth = gour && !fb;                          /* flags |= 5 only on TXBANK / BANK 1-8 */
    if (tx && textured) { sh.kind = gour && !fb ? SH_TEXLIT : SH_RAW; return sh; }
    sh.kind = SH_RAMP; sh.base = g_bank0 + 16 * (n - 1); sh.range = 15;
    return sh;
}

/* l for a model-space normal n (any length), with the normal matrix nm (eye space) */
static float shade_l(const Shade *sh, const float nm[9], const float n[3])
{
    float e[3] = { nm[0] * n[0] + nm[3] * n[1] + nm[6] * n[2], nm[1] * n[0] + nm[4] * n[1] + nm[7] * n[2],
                   nm[2] * n[0] + nm[5] * n[1] + nm[8] * n[2] };
    float len = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
    if (len <= 0) return sh->ka;
    e[0] /= len; e[1] /= len; e[2] /= len;
    const float *L = g_light_eye;
    float l = sh->ka, d = g_light_s * (e[0] * L[0] + e[1] * L[1] + e[2] * L[2]);
    if (d > 0) {
        l += sh->kd * d;
        if (sh->ks != 0) {
            float H[3] = { L[0], L[1], L[2] + 1 };        /* eye = (0, 0, 1) in eye space */
            float hl = sqrtf(H[0] * H[0] + H[1] * H[1] + H[2] * H[2]);
            float h = hl > 0 ? (e[0] * H[0] + e[1] * H[1] + e[2] * H[2]) / hl : 0;
            if (h > 0.6172f) l += h * sh->ks * g_light_s / (sh->pw - sh->pw * h + h);
        }
    }
    if (l < 0) l = 0;
    if (l > 1 - 1 / 65536.f) l = 1 - 1 / 65536.f;
    return l;
}

/* colmap highlights: unit 0 = texel * primary RGB, unit 1 = mix(previous, palette[137], primary alpha).
 * Needs glActiveTexture (GL 1.3, not exported by opengl32.dll); without it the highlights are left out. */
typedef void (APIENTRY *ActiveTextureFn)(GLenum);
static ActiveTextureFn g_active_tex;
static int g_hl_ok = -1, g_hl_on;

static void hl_set(int on, GLuint tex)
{
    if (g_hl_ok < 0) {
#ifdef __ANDROID__
        g_active_tex = glActiveTexture;
#else
        g_active_tex = (ActiveTextureFn)SDL_GL_GetProcAddress("glActiveTexture");
#endif
        if (!g_active_tex) g_active_tex = (ActiveTextureFn)SDL_GL_GetProcAddress("glActiveTextureARB");
        g_hl_ok = g_active_tex != NULL && getenv("FX_NOHIGHLIGHT") == NULL;
    }
    if (!g_hl_ok || on == g_hl_on) return;
    g_hl_on = on;
    if (on) {
        Rgb w = g_cur_pal ? g_cur_pal[g_hl_col] : (Rgb){ 255, 255, 255 };
        GLfloat wc[4] = { w.r / 255.f, w.g / 255.f, w.b / 255.f, 1 };
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);       /* unit 0: alpha from the texture only */
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PRIMARY_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_TEXTURE);
        g_active_tex(GL_TEXTURE1);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex);                                 /* any texture: only enables the stage */
        glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, wc);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_INTERPOLATE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_CONSTANT);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PREVIOUS);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE2_RGB, GL_PRIMARY_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_ALPHA);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_PREVIOUS);
        g_active_tex(GL_TEXTURE0);
    } else {
        g_active_tex(GL_TEXTURE1);
        glDisable(GL_TEXTURE_2D);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        g_active_tex(GL_TEXTURE0);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    }
}

static void shade_color(const Shade *sh, float l)
{
    if (sh->kind == SH_TEXLIT) {
        float row = floorf(0.5f + 63.f * l), g = row / 48.f, t = (row - 48.f) / 12.f;
        if (g > 1) g = 1;
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        glColor4f(g, g, g, g_hl_on ? t : 1.f);
    } else if (sh->kind == SH_RAMP && g_cur_pal) {
        Rgb c = g_cur_pal[(int)floorf((float)sh->base + 0.5f + (float)sh->range * l) & 255];
        glColor3ub(c.r, c.g, c.b);
    }
}

/* Generált bőrtextúra a lapos bőr-lapokhoz (bank_tex): 64x64, ismétlődő, a bank saját színeiből (a leggyakoribb index körül ±2):
 * lassú, nagy foltok (izom-árnyalat) és finom szemcse. A palettaindexek a bank 16-os tartományán belül maradnak. */
static unsigned noise_hash(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float noise_lattice(int x, int y, int period, unsigned seed)       /* 0..1, ismétlődik */
{
    return (noise_hash(((x % period) + period) % period, ((y % period) + period) % period, seed) & 1023) / 1023.0f;
}
static float noise_smooth(float fx, float fy, int period, unsigned seed)
{
    int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
    float tx = fx - x0, ty = fy - y0;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    float a = noise_lattice(x0, y0, period, seed), b = noise_lattice(x0 + 1, y0, period, seed);
    float c = noise_lattice(x0, y0 + 1, period, seed), d = noise_lattice(x0 + 1, y0 + 1, period, seed);
    return (a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty;
}
static void gen_skin_indices(uint8_t *px, int base, int mode, int bank)
{
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            float low = noise_smooth(x / 8.0f, y / 8.0f, 8, 11u + (unsigned)bank)
                      + 0.5f * noise_smooth(x / 4.0f, y / 4.0f, 16, 23u + (unsigned)bank);   /* 0..1,5 */
            float fine = noise_lattice(x, y, 64, 37u + (unsigned)bank);
            float off = (low / 1.5f - 0.5f) * 3.2f + (fine - 0.5f) * 1.2f;                    /* kb. -2..+2 */
            int d = mode + (int)floorf(off + 0.5f);
            if (d < 0) d = 0;
            if (d > 15) d = 15;
            px[y * 64 + x] = (uint8_t)(base + d);
        }
}

static GLuint gen_skin_tex(const char *tname, int base, int mode, int bank, const Rgb *pal)
{
    if (!pal || mode < 0) return 0;
    uint8_t px[64 * 64];
    gen_skin_indices(px, base, mode, bank);
    char nm[64];
    snprintf(nm, sizeof nm, "%s_skin%d", tname && *tname ? tname : "f", bank);   /* pl. f4_skin3.png */
    return tex_indexed(nm, px, 64, 64, pal);
}

/* Bőr a textúralapba (tex_hd): a modell azon csempéi, amelyeket egyetlen TXBANK-os rész sem használ, és egyszínűek
 * (a lapos BANK-részek, kéz és nyak használják), a nyak bankjának generált bőrmintáját kapják. A kimentett és
 * szerkeszthető lapon így már ott a bőr. A f->px (a bank_match texel-keresés) nem változik. */
static void paint_fighter_sheet(const Fighter *f, uint8_t *sheet)
{
    int nb = f->nparts < ANI_MAX_BONES ? f->nparts : ANI_MAX_BONES;
    int nc[9] = { 0 }, nbk = 0;
    if (6 < nb) {
        const Model *pm = &f->parts[6];
        for (int i = 0; i < pm->nfaces; i++) {
            int mi = pm->faces[i].mat;
            if (mi < 1 || mi > pm->nmats) continue;
            int n = mat_bank(pm->mats[mi - 1]);
            if (n >= 1 && n <= 8) nc[n]++;
        }
        for (int n = 1; n <= 8; n++) if (nc[n] > nc[nbk]) nbk = n;
    }
    if (!nbk) return;
    int base = g_bank0 + 16 * (nbk - 1), hist[16] = { 0 }, mode = 0;   /* a bőr leggyakoribb színe a lapon (a nyak bankjából) */
    for (int i = 0; i < 256 * 256; i++) { int d = sheet[i] - base; if (d >= 0 && d < 16) hist[d]++; }
    for (int d = 1; d < 16; d++) if (hist[d] > hist[mode]) mode = d;
    for (int t = 0; t < 16; t++) {
        int tx = 0;                                   /* a csempét használja-e textúrázott rész (a b-edik rész csempéje: b & 15) */
        for (int b = t; b < nb; b += 16) {
            const Model *pm = &f->parts[b];
            for (int i = 0; i < pm->nfaces; i++) {
                int mi = pm->faces[i].mat;
                if (mi >= 1 && mi <= pm->nmats && !strncmp(pm->mats[mi - 1], "TXBANK", 6)) tx++;
            }
        }
        if (tx) continue;
        int x0 = (t % 4) * 64, y0 = (t / 4) * 64, c = sheet[y0 * 256 + x0], flat = 1;
        for (int y = y0; y < y0 + 64 && flat; y++)
            for (int x = x0; x < x0 + 64; x++) if (sheet[y * 256 + x] != c) { flat = 0; break; }
        if (!flat) continue;
        uint8_t tile[64 * 64];
        gen_skin_indices(tile, base, mode, nbk);
        for (int y = 0; y < 64; y++) memcpy(sheet + (y0 + y) * 256 + x0, tile + y * 64, 64);
    }
}

/* a harcos textúralapja: export (eredeti + bőrös), bőr beírása és csere, a kapcsoló szerint */
static GLuint load_fighter_sheet(const Fighter *f, int id, int alt, const Rgb *pal)
{
    const char *cf = alt ? "fight/fighters/f%db.cmp" : "fight/fighters/f%d.cmp";
    size_t sz, usz;
    const uint8_t *d = getf(cf, id, &sz);
    if (!d) return 0;
    uint8_t *px = cmp_decode(d, sz, &usz);
    if (!px) return 0;
    char nm[256];
    snprintf(nm, sizeof nm, cf, id);
    int h = (int)(usz / 256);
    if (tex_dump_on() && usz == 65536) {              /* az eredeti lap: textures_dump\orig\ */
        char base[128], fn[1400];
        tex_basename(nm, base, sizeof base);
        snprintf(fn, sizeof fn, "%stextures_dump", g_pac_dir); mkdir_p(fn);
        snprintf(fn, sizeof fn, "%stextures_dump/orig", g_pac_dir); mkdir_p(fn);
        snprintf(fn, sizeof fn, "%stextures_dump/orig/%s.png", g_pac_dir, base);
        FILE *e = fopen(fn, "rb");
        if (e) fclose(e); else png_write(fn, px, 256, 256, pal);
    }
    if (usz == 65536 && (g_cfg.texhd || g_tex_noreplace)) paint_fighter_sheet(f, px);
    GLuint t = tex_indexed(nm, px, 256, h, pal);     /* a bőrös lap: textures_dump\, vagy a textures\ csere */
    free(px);
    return t;
}

static void draw_model(const Model *m, GLuint tex, int tile)
{
    const float in = 0.5f / 64.0f;
    float tu = (float)(tile & 3), tv = (float)((tile >> 2) & 3);
    static float (*vn)[3]; static int vn_cap;          /* Gouraud: vertex normals, face normals averaged */
    int smooth = m->nverts > 0;
    if (smooth) {
        if (vn_cap < m->nverts) { free(vn); vn_cap = m->nverts; vn = calloc((size_t)vn_cap, sizeof *vn); }
        if (!vn) smooth = 0;
    }
    if (smooth) {
        memset(vn, 0, sizeof *vn * (size_t)m->nverts);
        for (int i = 0; i < m->nfaces; i++) {
            const Face *f = &m->faces[i];
            if (f->v[0] >= m->nverts || f->v[1] >= m->nverts || f->v[2] >= m->nverts) continue;
            float n[3]; face_normal(&m->verts[f->v[0]], &m->verts[f->v[1]], &m->verts[f->v[2]], n);
            for (int k = 0; k < 3; k++) for (int c = 0; c < 3; c++) vn[f->v[k]][c] += n[c];
        }
    }
    GLfloat mv[16], nm[9];                             /* the model's normal matrix (rotation part, eye space) */
    glGetFloatv(GL_MODELVIEW_MATRIX, mv);
    for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) nm[c * 3 + r] = mv[c * 4 + r];
    int gl_on = 1;
    for (int i = 0; i < m->nfaces; i++) {
        const Face *f = &m->faces[i];
        if (f->v[0] >= m->nverts || f->v[1] >= m->nverts || f->v[2] >= m->nverts) continue;
        static char empty[32];
        const char *mn = (f->mat && f->mat <= m->nmats) ? m->mats[f->mat - 1] : empty;
        char skinmn[16]; int skinflat = 0, skinbank = 0;
        if (g_skin_mask && tex && !strncmp(mn, "BANK", 4) && mat_bank(mn) >= 1 && mat_bank(mn) <= 8 && (g_skin_mask & (1 << mat_bank(mn))) && (g_draw_mode & DM_TEX)) {   /* bank_match (F8): a lapos BANKn a saját TXBANKn textúrájának színét kapja */
            skinbank = mat_bank(mn); snprintf(skinmn, sizeof skinmn, "TXBANK%d", skinbank); mn = skinmn; skinflat = 1;
        }
        int textured = ((skinflat || (mn[0] == 'T' && mn[1] == 'X' && m->uvs)) && tex && (g_draw_mode & DM_TEX));
        Shade sh = shade_of(mn, textured);
        if (skinflat) { float sc = g_cfg.bankscale / 100.0f; sh.ka *= sc; sh.kd *= sc; }   /* a nagy lapos bőrlap közvetlenül kapja a fényt: visszavett fényezés, hogy ne villogjon (Siren háta) */
        if (sh.kind == SH_RAMP || sh.kind == SH_FLAT) textured = 0;
        int want_gl = sh.kind == SH_GL;
        if (want_gl != gl_on) { if (want_gl) glEnable(GL_LIGHTING); else glDisable(GL_LIGHTING); gl_on = want_gl; }
        hl_set(textured && sh.kind == SH_TEXLIT, tex);
        if (textured) {
            glEnable(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D, (skinflat && g_cfg.banktex && g_skin_gen[skinbank] && tile != 14 && skinbank == g_skin_neck) ? g_skin_gen[skinbank] : tex);   /* a koponyán (14: haj) nincs generált textúra */
            glColor3f(1, 1, 1);
        } else {
            glDisable(GL_TEXTURE_2D);
            const Material *mat = material_find(g_mats, g_nmats, mn);
            if (sh.kind == SH_FLAT && g_cur_pal) { Rgb c = g_cur_pal[sh.base & 255]; glColor3ub(c.r, c.g, c.b); }
            else if (sh.kind != SH_GL) { }
            else if (mat && g_cur_pal && mat->index_range) {
                int idx = mat->index_base + (mat->index_range * 3) / 4;
                Rgb c = g_cur_pal[idx & 255];
                glColor3ub(c.r, c.g, c.b);
            } else if (mat) glColor3ub(mat->r, mat->g, mat->b);
            else glColor3f(0.6f, 0.6f, 0.6f);
        }
        float n[3];
        face_normal(&m->verts[f->v[0]], &m->verts[f->v[1]], &m->verts[f->v[2]], n);
        int lit = sh.kind == SH_TEXLIT || sh.kind == SH_RAMP, vsm = lit && sh.smooth && smooth;
        if (lit && !vsm) shade_color(&sh, shade_l(&sh, nm, n));
        glBegin(GL_TRIANGLES);
        glNormal3fv(n);
        for (int k = 0; k < 3; k++) {
            int vi = f->v[k];
            if (want_gl && smooth && (g_draw_mode & DM_SMOOTH)) glNormal3fv(vn[vi]);
            if (vsm) shade_color(&sh, shade_l(&sh, nm, vn[vi]));
            if (textured && skinflat && g_cfg.banktex && g_skin_gen[skinbank] && tile != 14 && skinbank == g_skin_neck) {   /* generált bőrtextúra: a lap normálisa szerinti sík vetítés */
                const Vec3 *q = &m->verts[vi];
                float ax = fabsf(n[0]), ay = fabsf(n[1]), az = fabsf(n[2]);
                float uu = ax >= ay && ax >= az ? q->y : (ay >= az ? q->x : q->x), vv = ax >= ay && ax >= az ? q->z : (ay >= az ? q->z : q->y);
                glTexCoord2f(uu * 9.0f, vv * 9.0f);
            } else if (textured && skinflat) glTexCoord2f(g_skin_uv[skinbank][tile & 15][0], g_skin_uv[skinbank][tile & 15][1]);
            else if (textured) {
                float u = m->uvs[vi].u, v = m->uvs[vi].v;
                if (!(u >= in)) u = in;          /* also catches NaN / garbage values */
                if (!(v >= in)) v = in;
                if (u > 1 - in) u = 1 - in;
                if (v > 1 - in) v = 1 - in;
                glTexCoord2f((tu + u) * 0.25f, (tv + v) * 0.25f);
            }
            glVertex3f(m->verts[vi].x, m->verts[vi].y, m->verts[vi].z);
        }
        glEnd();
    }
    hl_set(0, tex);
    if (!gl_on) glEnable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glColor4f(1, 1, 1, 1);
}

static void gl_mult_br(float m[4][3])
{
    /* BRender row-vector 4x3 -> OpenGL column-major 4x4 (same memory order). */
    GLfloat g[16] = {
        m[0][0], m[0][1], m[0][2], 0,
        m[1][0], m[1][1], m[1][2], 0,
        m[2][0], m[2][1], m[2][2], 0,
        m[3][0], m[3][1], m[3][2], 1 };
    glMultMatrixf(g);
}

/* A fighter pose: animation frame + world placement (floor position, height, yaw). */
typedef struct { const AniFrame *fr; float wx, wy, wz, yaw; float sx, sy; int flash; float head; } Pose;   /* head: DOS fejkövetés (fok) */

static Pose viewer_pose(const Fighter *f, float side)
{
    Pose p = { NULL, 0, side * 0.75f, 0, side > 0 ? 0.f : 180.f, 0, 0, 0 };
    if (!f->anim.nclips) return p;
    const AniClip *cl = &f->anim.clips[f->clip];
    if (!cl->nframes) return p;
    int fi = (int)(f->time * FIGHT_HZ) % cl->nframes;
    float face = side > 0 ? -1.f : 1.f;
    p.fr = &cl->frames[fi];
    p.wy -= face * (float)(p.fr->root[2] - cl->frames[0].root[2]) * ANI_UNIT;
    p.sx = -face * (float)p.fr->root[0] * ANI_UNIT;
    p.sy = p.wy;
    return p;
}

static Pose game_pose(int i)
{
    Pose p;
    memset(&p, 0, sizeof p);
    p.fr = player_frame(&g_fight.p[i]);
    fight_place(&g_fight, i, &p.wx, &p.wy, &p.wz, &p.yaw);
    float pel[3]; fight_joint(&g_fight, i, 7, pel);
    p.sx = pel[0]; p.sy = pel[1];
    p.flash = g_fight.p[i].hit_flash;
    if (g_dos && g_fight.winner < 0) p.head = fight_head_turn(&g_fight, i);   /* 0x26d79: csak harc közben (0x9a1e4 == 0) */
    return p;
}

/* bank_match gyorsítótár: a lapos bankok texelje, a bőr bankja és a generált bőrtextúrák (gen_tex) */
static void fighter_skin_prepare(Fighter *mf, int nb, const Rgb *pal)
{
    int txhave = 0;                           /* mely bankokhoz van textúrázott anyag */
    for (int b = 0; b < nb; b++) {
        const Model *pm = &mf->parts[b];
        for (int k = 0; k < pm->nmats; k++) {
            const char *mn = pm->mats[k]; int n = mat_bank(mn);
            if (mn[0] == 'T' && mn[1] == 'X' && mn[2] == 'B' && n >= 1 && n <= 8) txhave |= 1 << n;
        }
    }
    /* hatókör: a kezek lapos bankja (a jó előző változat is ezt illesztette) + a mellkas (Thorax, 15) lapos bankjai (Kiko háta BANK3) */
    int allow = 0, hc[9] = { 0 }, hb = 0;
    for (int pb = 2; pb <= 10; pb += 8) {
        if (pb >= nb) continue;
        const Model *pm = &mf->parts[pb];
        for (int i = 0; i < pm->nfaces; i++) {
            int mi = pm->faces[i].mat;
            if (mi < 1 || mi > pm->nmats) continue;
            const char *mn = pm->mats[mi - 1]; int n = mat_bank(mn);
            if (!strncmp(mn, "BANK", 4) && n >= 1 && n <= 8) hc[n]++;
        }
    }
    for (int n = 1; n <= 8; n++) if (hc[n] > hc[hb]) hb = n;
    if (hb) allow |= 1 << hb;
    if (15 < nb) {
        const Model *pm = &mf->parts[15];
        for (int i = 0; i < pm->nfaces; i++) {
            int mi = pm->faces[i].mat;
            if (mi < 1 || mi > pm->nmats) continue;
            const char *mn = pm->mats[mi - 1]; int n = mat_bank(mn);
            if (!strncmp(mn, "BANK", 4) && n >= 1 && n <= 8) allow |= 1 << n;
        }
    }
    txhave &= allow;
    {   /* a bőr bankja a nyak (6) anyaga: a legtöbb lapot adó bank (textúrázott vagy lapos) */
        int nc[9] = { 0 }, nbk = 0;
        if (6 < nb) {
            const Model *pm = &mf->parts[6];
            for (int i = 0; i < pm->nfaces; i++) {
                int mi = pm->faces[i].mat;
                if (mi < 1 || mi > pm->nmats) continue;
                int n = mat_bank(pm->mats[mi - 1]);
                if (n >= 1 && n <= 8) nc[n]++;
            }
            for (int n = 1; n <= 8; n++) if (nc[n] > nc[nbk]) nbk = n;
        }
        mf->neck_bank = nbk;
    }
    mf->skin_mask = 0;
    for (int n = 1; n <= 8; n++) {
        if (!(txhave & (1 << n))) continue;
        int base = g_bank0 + 16 * (n - 1);
        /* t = -1: az egész lap; különben a rész saját 64x64-es csempéje (a szomszédos textúrázott résszel egyezik) */
        float gu = 0, gv = 0; int gok = 0;
        for (int t = -1; t < 16; t++) {
            int x0 = t < 0 ? 0 : (t % 4) * 64, y0 = t < 0 ? 0 : (t / 4) * 64, w = t < 0 ? 256 : 64;
            int hist[16] = { 0 }, mode = -1;
            for (int y = y0; y < y0 + w; y++) for (int x = x0; x < x0 + w; x++) { int d = mf->px[y * 256 + x] - base; if (d >= 0 && d < 16) hist[d]++; }
            for (int d = 0; d < 16; d++) if (hist[d] && (mode < 0 || hist[d] > hist[mode])) mode = d;
            int bx = -1, by = -1;
            if (mode >= 0) for (int y = y0 + 1; y < y0 + w - 1 && bx < 0; y++) for (int x = x0 + 1; x < x0 + w - 1; x++) {   /* egyszínű 3x3-as hely */
                int ok = 1;
                for (int dy = -1; dy <= 1 && ok; dy++) for (int dx = -1; dx <= 1; dx++) if (mf->px[(y + dy) * 256 + x + dx] != base + mode) { ok = 0; break; }
                if (ok) { bx = x; by = y; break; }
            }
            if (t < 0) { gok = bx >= 0; gu = (bx + 0.5f) / 256.0f; gv = (by + 0.5f) / 256.0f; mf->skin_mode[n] = mode; }
            else if (bx >= 0) { mf->skin_uv[n][t][0] = (bx + 0.5f) / 256.0f; mf->skin_uv[n][t][1] = (by + 0.5f) / 256.0f; }
            else { mf->skin_uv[n][t][0] = gu; mf->skin_uv[n][t][1] = gv; }
        }
        if (gok) mf->skin_mask |= 1 << n;
        if (gok && n == mf->neck_bank) { mf->gen_tex[n] = gen_skin_tex(mf->texname, base, mf->skin_mode[n], n, pal); }
    }
    mf->skin_ok = 1;
}

/* tex_dump: induláskor az összes textúra kimentése (háttér, padló, minden harcos mindkét ruhája és a generált bőrtextúrák).
 * A harcos lapja a saját otthoni arénája palettájával (az n. harcos az n. arénában lakik), ha az nincs, az első arénáéval. */
static void dump_all_textures(void)
{
    static Rgb pals[16][256];
    static Fighter tmp;
    int have[16] = { 0 }, first = -1, nfiles = 0;
    g_tex_noreplace = 1;
    for (int id = 0; id < 16; id++) {
        size_t sz, usz, np;
        const uint8_t *d = getf("fight/bgrounds/pic%x.cmp", id, &sz);
        uint8_t *bg = d ? cmp_decode(d, sz, &usz) : NULL;
        if (!bg || !dos_pic_split(bg, usz, pals[id], NULL)) { free(bg); continue; }
        have[id] = 1; if (first < 0) first = id;
        const uint8_t *px = dos_pic_split(bg, usz, NULL, &np);
        char nm[64]; snprintf(nm, sizeof nm, "fight/bgrounds/pic%x.cmp", id);
        GLuint t = tex_indexed(nm, px, 640, (int)(np / 640), pals[id]); glDeleteTextures(1, &t); nfiles++;
        free(bg);
        const char *fl[2] = { "fight/floors/floor_m%x.cmp", "fight/floors/floor_h%x.cmp" };
        for (int k = 0; k < 2; k++)
            if (getf(fl[k], id, NULL)) { t = load_cmp_tex(fl[k], id, 256, pals[id]); glDeleteTextures(1, &t); nfiles++; }
    }
    if (first < 0) { g_tex_noreplace = 0; return; }
    for (int id = 1; id < 16; id++)
        for (int alt = 0; alt < 2; alt++) {
            const char *cf = alt ? "fight/fighters/f%db.cmp" : "fight/fighters/f%d.cmp";
            size_t sz, usz;
            const uint8_t *d = getf(cf, id, &sz);
            if (!d) continue;
            const Rgb *pal = pals[id < 16 && have[id] ? id : first];
            memset(&tmp, 0, sizeof tmp);
            snprintf(tmp.texname, sizeof tmp.texname, "f%d%s", id, alt ? "b" : "");
            tmp.px = cmp_decode(d, sz, &usz);
            const uint8_t *md = getf(alt ? "fight/fighters/fm%db.dat" : "fight/fighters/fm%d.dat", id, &sz);
            if (!md) md = getf("fight/fighters/fm%d.dat", id, &sz);
            if (!md) md = getf("fight/fighters/f%d.dat", id, &sz);
            if (md && tmp.px && usz >= 65536) {
                tmp.nparts = model_load_all(md, sz, tmp.parts, MAX_PARTS);
                tmp.tex = load_fighter_sheet(&tmp, id, alt, pal); nfiles++;
                fighter_skin_prepare(&tmp, tmp.nparts < ANI_MAX_BONES ? tmp.nparts : ANI_MAX_BONES, pal);
                for (int n = 0; n < 9; n++) nfiles += tmp.gen_tex[n] != 0;
            }
            if (!tmp.tex) { tmp.tex = load_fighter_sheet(&tmp, id, alt, pal); nfiles++; }
            fighter_free(&tmp);
        }
    g_tex_noreplace = 0;
    printf("textures exported: %d (%stextures_dump)\n", nfiles, g_pac_dir);
}

/* DOS lövedékek: fight/weapons/weapon0n.dat (egy rész), a mozgást a fight.c adja (Weapon) */
static Model g_wmodel[5];
static int   g_wmodel_state[5];                   /* 0: nincs betöltve, 1: kész, -1: hiányzik */
static const Model *weapon_model(int n)
{
    if (n < 1 || n > 4) return NULL;
    if (!g_wmodel_state[n]) {
        size_t sz; const uint8_t *d = getf("fight/weapons/weapon%02d.dat", n, &sz);
        Model m[4];
        g_wmodel_state[n] = (d && model_load_all(d, sz, m, 4) > 0) ? 1 : -1;
        if (g_wmodel_state[n] > 0) g_wmodel[n] = m[0];
    }
    return g_wmodel_state[n] > 0 ? &g_wmodel[n] : NULL;
}

static void draw_weapons(void)
{
    for (int i = 0; i < 2; i++) {
        const Weapon *w = &g_fight.wp[i];
        if (!w->active || w->kind == 0xf4) continue;                      /* 0xf4: a modell láthatatlan (méret 0) */
        const Model *m = weapon_model(g_fight.wnum[i]);
        if (!m) continue;
        glPushMatrix();
        glTranslatef(w->base[0] + w->off[0], w->base[1] + w->off[1], w->base[2] + w->off[2]);
        glRotatef(atan2f(-w->fx, w->fy) * 57.29578f, 0, 0, 1);            /* a modell +Y tengelye a haladás iránya */
        if (w->type == 1) glRotatef(w->spin, 1, 0, 0); else if (w->type == 0) glRotatef(w->spin, 0, 1, 0);
        draw_model(m, 0, 0);
        glPopMatrix();
    }
}

static void draw_fighter(const Fighter *f, Pose p)
{
    if (!f->nparts || !p.fr) return;
    glPushMatrix();
    glTranslatef(p.wx, p.wy, p.wz);
    glRotatef(p.yaw, 0, 0, 1);                    /* models look down local -Y */
    glTranslatef((float)p.fr->root[0] * ANI_UNIT, 0, (float)p.fr->root[1] * ANI_UNIT);
    if (p.flash) { GLfloat e[4] = { 0.5f, 0.1f, 0.05f, 1 }; glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, e); }
    int nb = f->nparts < ANI_MAX_BONES ? f->nparts : ANI_MAX_BONES;
    if (getenv("FX_MATTRACE")) {                  /* teszt: részenként az anyagok lapszáma */
        static int told;
        if (!told) {
            told = 1;
            for (int b = 0; b < nb; b++) {
                const Model *pm = &f->parts[b]; int c[64] = { 0 };
                for (int i = 0; i < pm->nfaces; i++) { int mi = pm->faces[i].mat; if (mi >= 1 && mi <= pm->nmats && mi <= 63) c[mi]++; }
                printf("part %d:", b);
                for (int k = 1; k <= pm->nmats && k <= 63; k++) printf(" %s=%d", pm->mats[k - 1], c[k]);
                printf("\n");
            }
        }
    }
    g_skin_mask = 0;
    if (g_dos && g_cfg.bankmatch && f->px) {          /* bank_match: minden lapos BANKn a saját TXBANKn textúrájának színét kapja */
        Fighter *mf = (Fighter *)f;                   /* gyorsítótár: a texelek a harcoshoz tartoznak */
        if (!mf->skin_ok) fighter_skin_prepare(mf, nb, g_cur_pal);
        g_skin_mask = mf->skin_mask;
        memcpy(g_skin_uv, mf->skin_uv, sizeof g_skin_uv);
        memcpy(g_skin_gen, mf->gen_tex, sizeof g_skin_gen);
        g_skin_neck = mf->neck_bank;
    }
    for (int b = 0; b < nb; b++) {
        float m[4][3];
        if (b == 14 && p.head != 0) ani_bone_matrix_x(p.fr, b, m, p.head * 0.01745329f);   /* a koponya (DOS fejkövetés) */
        else ani_bone_matrix(p.fr, b, m);
        glPushMatrix();
        gl_mult_br(m);
        draw_model(&f->parts[b], f->tex, b);
        glPopMatrix();
    }
    g_skin_mask = 0; memset(g_skin_gen, 0, sizeof g_skin_gen);
    if (p.flash) { GLfloat e[4] = { 0, 0, 0, 1 }; glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, e); }
    glPopMatrix();
}

/* fighters/shadow0.dat drawn flat on the floor under the pelvis */
static void draw_shadow(Pose p)
{
    if (!g_shadow.nverts || !p.fr || p.wz < -0.05f) return;
    float x = p.sx;
    glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-2, -2);
    glColor4f(0, 0, 0, 0.45f);
    glPushMatrix();
    glTranslatef(x, p.sy, 0.003f);
    glScalef(1.6f, 1.6f, 0);
    glBegin(GL_TRIANGLES);
    for (int i = 0; i < g_shadow.nfaces; i++)
        for (int k = 0; k < 3; k++) {
            const Vec3 *v = &g_shadow.verts[g_shadow.faces[i].v[k] % g_shadow.nverts];
            glVertex3f(v->x, v->y, 0);
        }
    glEnd();
    glPopMatrix();
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

/* In-fight HUD from boutgfx/<name>.pix (320x240 art, drawn at x2 in the 640x480 virtual screen). */
static void draw_center_msg(const char *name, float y)
{
    ui_draw_c(ui_bout(name), 320, y, 2, 1);
}

/* DOS-os HUD (fsupport.c): a boutgfx/<név>.cmp képek a FIGHT.EXE-ből kiolvasott helyeken, 320x200-as koordinátákban.
 * Panel 0x13f01, menetóra 0x15eba, körszám 0x15fe1, feliratok 0x1615f; a 3D nézet a képernyő tetején kezdődik
 * ([0xb82a0]+0x16 = 0), ezért a panel y-ja 3. */
static const uint8_t DOS_NAME_X[10] = { 0, 6, 214, 99, 147, 195, 0, 48, 96, 144 };   /* 0x95d92: névtábla a panelképen */
static const uint8_t DOS_NAME_Y[10] = { 0, 14, 14, 24, 24, 24, 34, 34, 34, 34 };     /* 0x95d9c */
static const uint16_t DOS_RND_X[10] = { 0, 28, 48, 75, 103, 127, 155, 181, 205, 233 }; /* 0x95da4: körszám-jelek */
static const uint8_t  DOS_RND_W[10] = { 28, 20, 27, 28, 24, 28, 26, 24, 27, 24 };     /* 0x95dce */
static const uint16_t DOS_RND2_X[10] = { 0, 30, 53, 84, 114, 141, 172, 201, 227, 256 }; /* 0x95db8: a 2. lap (egyesek) */
static const uint8_t  DOS_RND2_W[10] = { 30, 23, 31, 30, 27, 31, 29, 26, 29, 28 };    /* 0x95dd8 */
static struct { int on, player, variant; double left, kick; } g_dcont;                 /* DOS: folytatás (lásd dcont_start) */

static void dos_msg(const char *name, float x, float y)
{
    const Sprite *s = ui_dos(name);
    if (s) ui_draw_sub(s, 0, 0, s->w, s->h, x, y);
}

/* DOS (0x16543 draw_combo): a kombószámláló a támadó oldalán (P1 x = 24, P2 x = 220), 8 px-es számjegyek és a COMBO felirat;
 * a sor a 15 + csúszás helyen, 20 fölött levágva (a panel alá csúszik be) */
static void draw_combo_dos(const Sprite *s, int i)
{
    int n = g_fight.acombo_shown[i] + 1;             /* DOS: a kijelzett érték + 1 (a találatok száma) */
    int y = 15 + (g_fight.acombo_slide[i] < 18 ? g_fight.acombo_slide[i] : 18), skip = y < 20 ? 20 - y : 0;
    int rows = 12 - skip;
    if (rows <= 0) return;
    int x = i ? 220 : 24, dy = y < 20 ? 20 : y;
    ui_draw_sub(s, ((n / 10) % 10) * 8, skip, 8, rows, x, dy);
    ui_draw_sub(s, (n % 10) * 8, skip, 8, rows, x + 8, dy);
    ui_draw_sub(s, 0, 12 + skip, 70, rows, x + 0x12, dy);
}

static void draw_hud_dos(int w, int h)
{
    ui_begin_dos(w, h);
    if (g_cfg.wide && !g_cfg.widefill) glTranslatef(0, 32, 0);   /* SCREEN WIDE (sávos módban): a HUD a sáv tetejéhez igazodik (0x13f01: g_view + 0x16 = 0x20) */
    const Sprite *pan = ui_dos("panel");
    ui_draw_sub(pan, 0, 0, 134, 24, 2, 3);                 /* a keret két fele */
    ui_draw_sub(pan, 134, 0, 134, 24, 184, 3);
    for (int i = 0; i < 2; i++)                             /* a kombószámláló a támadó oldalán */
        if (g_fight.acombo_shown[i] > 0) { const Sprite *cb = ui_dos("combo"); if (cb) draw_combo_dos(cb, i); }
    for (int i = 0; i < 2; i++) {
        const Player *p = &g_fight.p[i];
        int id = g_f[i].id;
        if (id >= 1 && id <= 9) ui_draw_sub(pan, DOS_NAME_X[id], DOS_NAME_Y[id], 48, 10, i ? 264 : 8, 17);
        /* életerő: 98 pixel = 120 pont; a csík kiürült részét a panelkép 24. sorából rajzolja rá */
        int hp = p->health < 0 ? 0 : p->health;
        int fill = (int)((float)hp / (float)MAX_HEALTH * 98.0f + 0.5f);
        if (hp > 0 && fill == 0) fill = 1;
        if (fill < 98) ui_draw_sub(pan, 0, 24, 98 - fill, 10, i ? (float)(202 + fill) : 20, 5);
        /* menetjelzők (8x8): megnyert (243,24), hátralévő (251,24) */
        int need = g_endu ? g_endu_n[i] - 1 : g_cfg.rounds / 2 + 1;
        for (int k = 0; k < need; k++) {
            float x = i ? (float)(248 - 8 * k) : (float)(64 + 8 * k);
            ui_draw_sub(pan, p->wins > k ? 243 : 251, 24, 8, 8, x, 18);
        }
    }
    /* menetóra: 24x24-es jelek, az egyesek x=159, a tízesek 22-vel balra; végtelen: a 10. jel x=148 */
    const Sprite *tm = ui_dos("timer");
    if (g_fight.round_secs < 0) ui_draw_sub(tm, 240, 0, 24, 24, 148, 1);
    else {
        int secs = (g_fight.round_timer + FIGHT_HZ - 1) / FIGHT_HZ;
        if (secs > 99) secs = 99;
        ui_draw_sub(tm, 24 * (secs % 10), 0, 24, 24, 159, 1);
        ui_draw_sub(tm, 24 * (secs / 10), 0, 24, 24, 137, 1);
    }
    if (g_fight_paused) dos_msg("pause", 64, 90);

    int age = g_fight.round_age;
    if (g_dcont.on) {                            /* 0x2c680: CONTINUE (43,64) és a hátralévő másodpercek (220,62) */
        int n = (int)g_dcont.left;
        if (n < 0) n = 0;
        if (n > 99) n = 99;
        const Sprite *rn = ui_dos("rndnumbr");
        dos_msg("continue", 43, 64);
        ui_draw_sub(rn, DOS_RND_X[n / 10], 0, DOS_RND_W[n / 10], 26, 220, 62);                       /* 0x15fe1: tízesek az 1. lapról */
        ui_draw_sub(rn, DOS_RND2_X[n % 10], 26, DOS_RND2_W[n % 10], 26, (float)(220 + DOS_RND_W[n / 10] + 1), 62);
    } else if (g_fight.winner < 0) {
        if (age > FIGHT_HZ * 3 / 10 && age < FIGHT_HZ * 2) {
            int rd = g_round > 9 ? 9 : g_round;
            dos_msg("round", 76, 58);
            ui_draw_sub(ui_dos("rndnumbr"), DOS_RND_X[rd], 0, DOS_RND_W[rd], 26, 212, 59);
        } else if (age >= FIGHT_HZ * 22 / 10 && age < FIGHT_HZ * 32 / 10) dos_msg("fight", 66, 90);
    } else {
        int t = 6 * FIGHT_HZ - g_fight.over_timer;
        if (t < FIGHT_HZ * 3 / 2) {
            if (g_fight.ko_reason == 1) dos_msg("ringout", 32, 80);
            else if (g_fight.ko_reason == 2) dos_msg("timeover", 46, 84);
            else dos_msg("ko", 90, 78);
        } else {
            int h0 = !g_fight.p[0].cpu, h1 = !g_fight.p[1].cpu;
            if (h0 != h1) {
                if (h0 ? g_fight.winner == 0 : g_fight.winner == 1) dos_msg("youwin", 64, 128);
                else dos_msg("youlose", 48, 128);
            } else dos_msg("winner", 68, 128);
        }
    }
    ui_end();
}

static void draw_hud(int w, int h)
{
    if (g_dos) { draw_hud_dos(w, h); return; }
    ui_begin(w, h);
    const Sprite *pan = ui_bout("panel");
    for (int i = 0; i < 2; i++) {
        const Player *p = &g_fight.p[i];
        float x = i ? 380.f : 16.f, y = 18.f;
        ui_draw_part(pan, 0, 122, x, y, 2, 1);
        float hp = (float)(p->health < 0 ? 0 : p->health) / (float)MAX_HEALTH;
        float ix0 = x + 6, ix1 = x + 238, cut = (ix1 - ix0) * (1.f - hp);
        if (cut > 0) {           /* the bar drains towards the outer edge */
            if (i == 0) ui_rect(ix0, y + 6, ix0 + cut, y + 20, 0.08f, 0.0f, 0.02f, 1);
            else        ui_rect(ix1 - cut, y + 6, ix1, y + 20, 0.08f, 0.0f, 0.02f, 1);
        }
        int need = g_endu ? g_endu_n[i] - 1 : g_cfg.rounds / 2 + 1;   /* endurance: the team behind him */
        for (int k = 0; k < need; k++) {         /* one slot per round needed to win the match */
            float wx = i ? x + k * 24.f : x + 244.f - (float)(k + 1) * 24.f;
            if (p->wins > k) ui_draw_part(pan, 134, 144, wx, y + 30, 2, 1);
            else             ui_draw_part(pan, 122, 134, wx, y + 30, 2, 1);
        }
        char nm[24];
        int id = g_f[i].id, ent = i ? g_tour_b : g_tour_a;
        snprintf(nm, sizeof nm, "pan_cr%d", id);
        if (g_tour) {                            /* tournament: "PLAYER n" / "CPU" (0x431b3b) */
            if (g_tour_h[ent]) snprintf(nm, sizeof nm, "pan_pl%d", ent + 1);
            else snprintf(nm, sizeof nm, "pan_cpu");
        }
        float lx = i ? 624.f - 128.f : 16.f;
        ui_draw(ui_bout(nm), lx, y + 30, 2, 1);
        ui_draw(ui_bout(p->cpu ? "pan_cpu" : (i ? "pan_pl2" : "pan_pl1")), lx, y + 52, 2, 1);
    }
    /* round timer */
    const Sprite *tm = ui_bout("timer");
    int secs = (g_fight.round_timer + FIGHT_HZ - 1) / FIGHT_HZ, x0, x1;
    if (secs > 99) secs = 99;
    int d0 = secs / 10, d1 = secs % 10;
    float tx = 320 - 48;
    if (g_fight.round_secs < 0) {                /* no time limit: the infinity glyph */
        if (ui_timer_digit_x(10, &x0, &x1)) ui_draw_part(tm, x0, x1, 320 - (float)(x1 - x0), 20, 2, 1);
    } else {
        if (ui_timer_digit_x(d0, &x0, &x1)) { ui_draw_part(tm, x0, x1, tx + (float)(24 - (x1 - x0)), 20, 2, 1); }
        if (ui_timer_digit_x(d1, &x0, &x1)) { ui_draw_part(tm, x0, x1, tx + 48, 20, 2, 1); }
    }
    if (g_fight_paused) draw_center_msg("pause", 240);

    /* round intro and result messages */
    int age = g_fight.round_age;
    if (g_fight.winner < 0) {
        if (age > FIGHT_HZ * 3 / 10 && age < FIGHT_HZ * 2) {
            const Sprite *r = ui_bout("round"), *n = ui_bout("rndnumbr");
            int rd = g_round > 9 ? 9 : g_round;
            if (r && n && ui_round_digit_x(rd, &x0, &x1)) {
                float tw = (float)(r->w + 8 + (x1 - x0)) * 2;
                ui_draw(r, 320 - tw * 0.5f, 180, 2, 1);
                ui_draw_part(n, x0, x1, 320 - tw * 0.5f + (float)(r->w + 8) * 2, 180, 2, 1);
            }
        } else if (age >= FIGHT_HZ * 22 / 10 && age < FIGHT_HZ * 32 / 10) draw_center_msg("fight", 200);
    } else {
        int t = 6 * FIGHT_HZ - g_fight.over_timer;   /* ticks since the round ended */
        if (g_match_over_t > 0 && !g_debug_fight && !g_two_players && g_fight.winner == 1) draw_center_msg("gameover", 200);
        else if (t < FIGHT_HZ * 3 / 2)
            draw_center_msg(g_fight.ko_reason == 1 ? "ringout" : g_fight.ko_reason == 2 ? "timeover" : "ko", 200);
        else {
            int h0 = !g_fight.p[0].cpu, h1 = !g_fight.p[1].cpu;
            if (h0 != h1) draw_center_msg((h0 ? g_fight.winner == 0 : g_fight.winner == 1) ? "youwin" : "youlose", 200);
            else {
                char nm[16]; snprintf(nm, sizeof nm, "pan_cr%d", g_f[g_fight.winner].id);
                draw_center_msg("winner", 190);
                ui_draw_c(ui_bout(nm), 320, 236, 3, 1);
            }
        }
    }
    ui_end();
}

/* vertical field of view: the original's 45 degrees at its 1.46 aspect, wider screens see more
 * at the sides, narrower ones keep the original horizontal view */
static float cam_fov_v(float aspect)
{
    if (aspect >= CAM_ASPECT) return CAM_FOV_V;
    return 2.0f * atanf(tanf(CAM_FOV_V * 0.5f / 57.29578f) * CAM_ASPECT / aspect) * 57.29578f;
}

/* rotation-only view matrix looking along d (Z up) */
static void gl_look(const float d[3])
{
    float f[3] = { d[0], d[1], d[2] }, l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int k = 0; k < 3; k++) f[k] /= l;
    float s[3] = { f[1], -f[0], 0 };                       /* f x up */
    l = sqrtf(s[0] * s[0] + s[1] * s[1]); s[0] /= l; s[1] /= l;
    float u[3] = { s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0] };
    GLfloat m[16] = { s[0], u[0], -f[0], 0,  s[1], u[1], -f[1], 0,  s[2], u[2], -f[2], 0,  0, 0, 0, 1 };
    glMultMatrixf(m);
}

/* The arena backdrop (bgrounds/pic%x.cmp) on boutgfx/bground.dat, which hangs in front of the
 * camera (FUN_0041d5b0): a band 100 units high at depth 145, one copy of the texture per 320
 * units, scrolled by 320 units per full turn of the camera, with sloped strips above and below
 * that repeat the top and bottom rows. Drawn in eye space before the 3D scene. */
static void draw_background(int w, int h)
{
    (void)w; (void)h;
    if (!g_show_bg || !g_arena.bg_tex || !g_cfg.det[6]) return;   /* F6 / detail: background off (0x41d420) */
    float turn = (g_bg_turn - 90.0f) / 360.0f;
    float xo = (turn - floorf(turn)) * 320.0f;
    float pitch = g_cm_pitch_bg;
    /* 0x44556c: t = 250 cos(pitch), taken only when it moved by more than 0.5; v = 0x4f1b5a (178 for every
     * arena, 0x4a44b0) - trunc(t); 0x41d5b0 translates the band to y = 100 - v / 2 = 11 + trunc(t) / 2 */
    static float t_h;
    float t = cosf(pitch / 57.29578f) * 250.0f;
    if (fabsf(t - t_h) > 0.5f) t_h = t;
    float yo = 100.0f - (178.0f - truncf(t_h)) * 0.5f;              /* rises when looking down */
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING); glDepthMask(GL_FALSE);
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, g_arena.bg_tex);
    glColor3f(1, 1, 1);
    const float X0 = -400, X1 = 400;
    float u0 = (X0 - xo) / 320.0f, u1 = (X1 - xo) / 320.0f;
    /* rows: y, z, v */
    static const float R[5][3] = { { 125.2f, -74, 0.0015f }, { 54.2f, -145, 0.0015f }, { -46.1f, -145, 0.9985f },
                                   { -117.1f, -74, 0.9985f }, { -183.3f, -7.8f, 0.9985f } };
    glBegin(GL_QUADS);
    for (int r = 0; r < 4; r++) {
        glTexCoord2f(u0, R[r][2]);     glVertex3f(X0, R[r][0] + yo, R[r][1]);
        glTexCoord2f(u1, R[r][2]);     glVertex3f(X1, R[r][0] + yo, R[r][1]);
        glTexCoord2f(u1, R[r + 1][2]); glVertex3f(X1, R[r + 1][0] + yo, R[r + 1][1]);
        glTexCoord2f(u0, R[r + 1][2]); glVertex3f(X0, R[r + 1][0] + yo, R[r + 1][1]);
    }
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
    glPopMatrix();
}

static void draw_background_flat(int w, int h)
{
    if (!g_show_bg || !g_arena.bg_tex) return;
    float u0 = -g_view_yaw / 6.2831853f;
    float aspect = (float)w / (float)(h ? h : 1);
    float span = 2.0f * atanf(tanf(25.0f * 3.14159f / 180.0f) * aspect) / 6.2831853f; /* 640px = 360 deg */
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0, 1, 0, 1, -1, 1);
    glMatrixMode(GL_MODELVIEW);  glPushMatrix(); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, g_arena.bg_tex);
    glColor3f(1, 1, 1);
    float top = 1.0f, bottom = 0.30f - g_pitch * 0.6f;
    glBegin(GL_QUADS);
    glTexCoord2f(u0, 1);        glVertex2f(0, bottom);
    glTexCoord2f(u0 + span, 1); glVertex2f(1, bottom);
    glTexCoord2f(u0 + span, 0); glVertex2f(1, top);
    glTexCoord2f(u0, 0);        glVertex2f(0, top);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glPopMatrix(); glMatrixMode(GL_PROJECTION); glPopMatrix(); glMatrixMode(GL_MODELVIEW);
}

static FeAssets g_fe;
static FeVm     g_vm;
static FeScene  g_fesc;
static float    g_fe_alpha = 1;     /* drawing position between the last two VM ticks */

static void render(int w, int h)
{
    if (g_state == ST_FE3D) { fe_vm_scene_lerp(&g_vm, &g_fesc, g_fe_alpha); fe_gl_render(&g_fe, &g_fesc, w, h); return; }
    if (g_state == ST_VIDEO) { video_draw(w, h); return; }
    if (g_state == ST_CREDITS) { credits_draw(w, h); return; }
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);                       /* black above the horizon (0x41d420) */
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!g_game) draw_background_flat(w, h);

    int vh = h;
    if (g_dos && g_game && g_cfg.wide) {            /* DOS SCREEN WIDE (0x9a0c3): a 3D nézet a 320×200-as kép 32..167. sora (0x88 sor),
                                                     * a képarány 1,46 helyett 2,37 (0x9a1bb), a függőleges látószög marad: oldalt több látszik */
        float sc = (float)h / 480.0f; if (640.0f * sc > (float)w) sc = (float)w / 640.0f;
        float H = 480.0f * sc, oy = ((float)h - H) * 0.5f;
        vh = (int)(H * 136.0f / 200.0f + 0.5f);
        if (!g_cfg.widefill) glViewport(0, (int)((float)h - (oy + H * 168.0f / 200.0f) + 0.5f), w, vh);
    }
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    float aspect = (float)w / (float)(vh ? vh : 1), zn = 0.05f;
    float th = tanf(cam_fov_v(aspect) * 0.5f / 57.29578f);
    if (vh != h && g_cfg.widefill) {                /* port-kapcsoló (F7, wide_fill): a WIDE vízszintes látószöge a teljes ablakon,
                                                     * a fekete sávok helyén is kép van (fölötte-alatta több látszik) */
        float hx = th * aspect, af = (float)w / (float)(h ? h : 1);
        glFrustum(-zn * hx, zn * hx, -zn * hx / af, zn * hx / af, zn, 160.0f);
    } else
        glFrustum(-zn * th * aspect, zn * th * aspect, -zn * th, zn * th, zn, 160.0f);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    if (g_game) {
        draw_background(w, h);
        gl_look(g_cdir);
        glTranslatef(-g_eye[0], -g_eye[1], -g_eye[2]);
    } else {
        glTranslatef(0, -0.15f, -g_dist);
        glRotatef(-90 + g_pitch * 57.3f, 1, 0, 0);    /* Z up */
        glRotatef(g_view_yaw * 57.3f, 0, 0, 1);
        glTranslatef(0, 0, -0.9f);
    }

    glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); glEnable(GL_COLOR_MATERIAL); glEnable(GL_NORMALIZE);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    GLfloat lp[4] = { 0.4f, -0.6f, 1.0f, 0 }, amb[4] = { 0.45f, 0.45f, 0.45f, 1 }, dif[4] = { 0.8f, 0.8f, 0.8f, 1 };
    glLightfv(GL_LIGHT0, GL_POSITION, lp);
    glLightfv(GL_LIGHT0, GL_AMBIENT, amb);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, dif);
    {   /* the fight light (0x42f6fd): world +Z in eye space, strength 1 / attenuation_c (0x4a4470[arena]) */
        GLfloat mv[16]; glGetFloatv(GL_MODELVIEW_MATRIX, mv);
        float l = sqrtf(mv[8] * mv[8] + mv[9] * mv[9] + mv[10] * mv[10]);
        if (l > 0) { g_light_eye[0] = mv[8] / l; g_light_eye[1] = mv[9] / l; g_light_eye[2] = mv[10] / l; }
        float att = (g_arena.id == 0 || g_arena.id == 8 || g_arena.id == 9) ? -0.6f : 0.9f;
        const uint8_t *e = g_fe_ok && g_arena.id >= 0 && g_arena.id < 12 ? exe_ptr(&g_fe.exe, 0x4a4470u + 4u * (uint32_t)g_arena.id, 4) : NULL;
        if (e) { float v; memcpy(&v, e, 4); if (v != 0 && fabsf(v) < 100) att = v; }
        g_light_s = 1.0f / att;
        if (g_dos) {    /* DOS 0x2d37f: irányfény, attenuation_c = 1; a mátrixa RotY(0x18e2 = 35 fok), utána RotX(0x11c6 = 25 fok) */
            float lw[3] = { 0.57358f, g_dos_ly * 0.34622f, 0.74235f };   /* a fény felé mutató irány a világban (a mátrix 3. sora) */
            if (getenv("FX_LIGHTDIR")) { float a1, a2, a3; if (sscanf(getenv("FX_LIGHTDIR"), "%f,%f,%f", &a1, &a2, &a3) == 3) { lw[0] = a1; lw[1] = a2; lw[2] = a3; } }
            float ex = mv[0] * lw[0] + mv[4] * lw[1] + mv[8] * lw[2], ey = mv[1] * lw[0] + mv[5] * lw[1] + mv[9] * lw[2],
                  ez = mv[2] * lw[0] + mv[6] * lw[1] + mv[10] * lw[2], ln = sqrtf(ex * ex + ey * ey + ez * ez);
            if (ln > 0) { g_light_eye[0] = ex / ln; g_light_eye[1] = ey / ln; g_light_eye[2] = ez / ln; }
            g_light_s = 1.0f;
        }
    }

    g_cur_pal = g_arena.pal;
    if (!g_arena.detail || !g_cfg.det[6]) {      /* 0x41d420: the floor colour below the horizon */
        Rgb c = g_arena.pal[0x20];
        float z = g_arena.detail ? g_arena.fi.fall_depth - 0.05f : 0.0f, e = 400.0f;
        glDisable(GL_LIGHTING); glColor3ub(c.r, c.g, c.b);
        glBegin(GL_QUADS); glVertex3f(-e, -e, z); glVertex3f(e, -e, z); glVertex3f(e, e, z); glVertex3f(-e, e, z); glEnd();
        glEnable(GL_LIGHTING);
    }
    g_draw_mode = (g_cfg.det[4] ? DM_TEX : 0) | DM_SMOOTH;   /* floor texture off / textured / perspective */
    g_floor_pass = 1;
    for (int i = 0; i < g_arena.nparts; i++) {
        glPushMatrix(); floor_anim_apply(&g_arena, i);
        int wire = g_arena.id == 11 && !strcmp(g_arena.parts[i].name, "J");   /* render_style EDGES (0x41bfd0) */
        if (wire) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        draw_model(&g_arena.parts[i], g_arena.floor_tex, i);
        if (wire) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glPopMatrix();
    }
    g_floor_pass = 0;
    Pose p0 = g_game ? game_pose(0) : viewer_pose(&g_f[0], -1);
    Pose p1 = g_game ? game_pose(1) : viewer_pose(&g_f[1], +1);
    int show0 = !g_game || !g_hidden[0], show1 = !g_game || !g_hidden[1];
    if (show0) draw_shadow(p0);
    if (show1) draw_shadow(p1);
    for (int i = 0; i < 2; i++) {                 /* per player detail (0x402004) */
        if (!(i ? show1 : show0)) continue;
        g_draw_mode = (g_cfg.det[2 * i] ? DM_TEX : 0) | (g_cfg.det[2 * i + 1] ? DM_SMOOTH : 0);
        draw_fighter(&g_f[i], i ? p1 : p0);
    }
    if (g_game && g_dos) { g_draw_mode = DM_SMOOTH; draw_weapons(); }
    if (g_game) sprfx_draw(g_eye, g_cdir);          /* sparks, blood, special effects (.slb) */
    g_draw_mode = DM_TEX;
    glDisable(GL_LIGHTING);
    if (g_game) draw_hud(w, h);
    if (g_cont.on) cont_draw(w, h);
}

/* ---- DOS: a névbeírás 3D jelenete (0x311d8). A 0-s aréna, a győztes harcos (az 1. játékos helyén, s = -1; a 2. a 2,0-s
 * helyre kerül, de nem látszik), a betűkerék (fonts/letters.dat, 32 modell) és az 5. alapnézet (0x99b5d: forgás 18, szög 78,
 * távolság 3; 0x2a6fa) a harc kamerájának képletével. A betűk mátrixa (row-vektor): RotZ(90°) · T(2, 0, 0,6) · RotZ(0x3800 −
 * p · 0x800), a gyökéré RotZ(−állás · 0x800): a k. betű a 90° + 11,25° · (k − állás) szögben, a kiválasztott a +Y oldalon. ---- */
static Model g_ltr[32];
static int   g_nltr = -1;
static Fight g_nfight;
static int   g_nf_fid = -1;

static void dos_name_scene(const DosFeScene *s, int x, int y, int w, int h)
{
    if (g_nltr < 0) {
        size_t sz; const uint8_t *d = getf("fight/fonts/letters.dat", 0, &sz);
        g_nltr = d ? model_load_all(d, sz, g_ltr, 32) : 0;
    }
    if (g_arena.id != 0 || g_nf_fid != s->fighter || g_f[0].id != s->fighter) {
        arena_load(&g_arena, 0);
        g_f[0].id = 0;
        fighter_load(&g_f[0], s->fighter, g_arena.pal);
        memset(&g_nfight, 0, sizeof g_nfight);
        for (int i = 0; i < 2; i++) {
            g_nfight.p[i].mesh = g_f[0].parts; g_nfight.p[i].nmesh = g_f[0].nparts;
            fight_init_player(&g_nfight.p[i], &g_f[0].moves, &g_f[0].anim, &g_generic, &g_f[0].fi);
        }
        fight_set_arena(&g_nfight, &g_arena.fi);
        g_nfight.dos = g_dos; g_nfight.round_secs = -1; g_nfight.start_delay = 0;
        fight_reset(&g_nfight);
        floor_anim_reset(&g_arena);
        g_nf_fid = s->fighter;
    }
    g_nfight.p[0].in = g_nfight.p[1].in = 0; g_nfight.p[0].cpu = g_nfight.p[1].cpu = 0;
    fight_tick(&g_nfight);                          /* a harcos áll (álló mozdulat, a saját ritmusában) */
    g_nfight.nsnd = 0; g_nfight.nfx = 0;

    /* a kamera: az 5. alapnézet, a középpont a két harcos helye (-1 és 2,0) között, a vonal a Y tengely (90 fok) */
    const float yaw = 18.0f, pitch = 78.0f, dist = 3.0f, line = 90.0f, cx = 0.0f, cy = 0.5f;
    float pr = pitch / 57.29578f, ang = (line - (yaw - 90.0f)) / 57.29578f;
    float fx = -sinf(ang), fy = cosf(ang), horiz = sinf(pr) * dist;
    float eye[3] = { cx - fx * horiz, cy - fy * horiz, cosf(pr) * dist + 0.5f };
    float elev = (pitch - 4.0f + 13.733f - 90.0f) / 57.29578f;
    float cdir[3] = { fx * cosf(elev), fy * cosf(elev), sinf(elev) };
    g_bg_turn = ang * 57.29578f; g_cm_pitch_bg = pitch;

    glViewport(x, y, w, h);
    glEnable(GL_SCISSOR_TEST); glScissor(x, y, w, h);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    float aspect = (float)w / (float)(h ? h : 1), zn = 0.05f, th = tanf(cam_fov_v(aspect) * 0.5f / 57.29578f);
    glFrustum(-zn * th * aspect, zn * th * aspect, -zn * th, zn * th, zn, 160.0f);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    draw_background(w, h);
    gl_look(cdir);
    glTranslatef(-eye[0], -eye[1], -eye[2]);
    glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); glEnable(GL_COLOR_MATERIAL); glEnable(GL_NORMALIZE);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    {   /* a DOS-os irányfény (0x2d37f), mint a harcban */
        GLfloat mv[16]; glGetFloatv(GL_MODELVIEW_MATRIX, mv);
        float lw[3] = { 0.57358f, g_dos_ly * 0.34622f, 0.74235f };
        float ex = mv[0] * lw[0] + mv[4] * lw[1] + mv[8] * lw[2], ey = mv[1] * lw[0] + mv[5] * lw[1] + mv[9] * lw[2],
              ez = mv[2] * lw[0] + mv[6] * lw[1] + mv[10] * lw[2], ln = sqrtf(ex * ex + ey * ey + ez * ez);
        if (ln > 0) { g_light_eye[0] = ex / ln; g_light_eye[1] = ey / ln; g_light_eye[2] = ez / ln; }
        g_light_s = 1.0f;
    }
    g_cur_pal = g_arena.pal;
    if (!g_arena.detail || !g_cfg.det[6]) {
        Rgb c = g_arena.pal[0x20];
        float z = g_arena.detail ? g_arena.fi.fall_depth - 0.05f : 0.0f, e = 400.0f;
        glDisable(GL_LIGHTING); glColor3ub(c.r, c.g, c.b);
        glBegin(GL_QUADS); glVertex3f(-e, -e, z); glVertex3f(e, -e, z); glVertex3f(e, e, z); glVertex3f(-e, e, z); glEnd();
        glEnable(GL_LIGHTING);
    }
    g_draw_mode = (g_cfg.det[4] ? DM_TEX : 0) | DM_SMOOTH;
    g_floor_pass = 1;
    for (int i = 0; i < g_arena.nparts; i++) {
        glPushMatrix(); floor_anim_apply(&g_arena, i);
        draw_model(&g_arena.parts[i], g_arena.floor_tex, i);
        glPopMatrix();
    }
    g_floor_pass = 0;
    Pose p;
    memset(&p, 0, sizeof p);
    p.fr = player_frame(&g_nfight.p[0]);
    fight_place(&g_nfight, 0, &p.wx, &p.wy, &p.wz, &p.yaw);
    { float pel[3]; fight_joint(&g_nfight, 0, 7, pel); p.sx = pel[0]; p.sy = pel[1]; }
    draw_shadow(p);
    g_draw_mode = (g_cfg.det[0] ? DM_TEX : 0) | (g_cfg.det[1] ? DM_SMOOTH : 0);
    draw_fighter(&g_f[0], p);
    g_draw_mode = DM_SMOOTH;                        /* a betűk: lapos FBANK6 / FBANK7 anyagok */
    for (int k = 0; k < g_nltr; k++) {
        float r = 2.0f - (k == s->sel ? 0.6f * sinf(3.14159265f * s->pop) : 0.0f);   /* a megerősített betű a gyűrű közepe felé mozdul és visszatér (0x31841: 0x14 kockán át a sugár változik; az iránya közelítés) */
        glPushMatrix();
        glRotatef(90.0f + 11.25f * ((float)k - s->cur), 0, 0, 1);
        glTranslatef(r, 0, 0.6f);
        glRotatef(90.0f, 0, 0, 1);
        draw_model(&g_ltr[k], 0, 0);
        glPopMatrix();
    }
    g_draw_mode = DM_TEX;
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
}

static void update_title(SDL_Window *win)
{
    char t[256];
    static int dbg = -1;                           /* a részletes (hibakereső) fejléc: FX_TITLE=1 */
    if (dbg < 0) dbg = getenv("FX_TITLE") != NULL;
    if (!dbg) {
        snprintf(t, sizeof t, "%s (open port)", g_dos ? "FX Fighter" : "FX Fighter Turbo");
    } else if (g_game) {
        snprintf(t, sizeof t, "%s (open port) | arena %X | P1 f%d%s %3d HP [%s]  vs  P2 f%d%s %3d HP [%s]",
                 g_dos ? "FX Fighter" : "FX Fighter Turbo", g_arena.id, g_f[0].id, g_fight.p[0].cpu ? " CPU" : "", g_fight.p[0].health, player_move_name(&g_fight.p[0]),
                 g_f[1].id, g_fight.p[1].cpu ? " CPU" : "", g_fight.p[1].health, player_move_name(&g_fight.p[1]));
    } else {
        const char *c0 = g_f[0].anim.nclips ? g_f[0].anim.clips[g_f[0].clip].name : "-";
        snprintf(t, sizeof t, "%s (viewer) | arena %X | P1 f%d P2 f%d | clip %d/%d \"%s\"%s",
                 g_dos ? "FX Fighter" : "FX Fighter Turbo", g_arena.id, g_f[0].id, g_f[1].id, g_f[0].clip, g_f[0].anim.nclips, c0, g_paused ? " [paused]" : "");
    }
    SDL_SetWindowTitle(win, t);
}


static void remember_pac_dir(const char *path)
{
    if (g_pac.size && !getf("fight/boutgfx/material.mat", 0, NULL)) {   /* DOS: path a játék gyökérmappája */
        size_t n = strlen(path);
        snprintf(g_pac_dir, sizeof g_pac_dir, "%s%s", path, n && (path[n - 1] == '/' || path[n - 1] == '\\') ? "" : "/");
        return;
    }
    snprintf(g_pac_dir, sizeof g_pac_dir, "%s", path);
    char *s1 = strrchr(g_pac_dir, '/'), *s2 = strrchr(g_pac_dir, '\\');
    char *s = s1 > s2 ? s1 : s2;
    if (s) s[1] = 0; else g_pac_dir[0] = 0;
}

static int try_open_pac(int argc, char **argv)
{
    /* DOS: a játék gyökérmappája (benne FIGHT\ és FIGHT.EXE); a pac_open mappát is elfogad */
    const char *cands[] = { argc > 1 && argv[1][0] != '-' ? argv[1] : NULL, ".", "..", "../..", "game", "../game" };
    for (size_t i = 0; i < sizeof cands / sizeof *cands; i++)
        if (cands[i] && pac_open(&g_pac, cands[i])) { printf("Loaded %s (%d files)\n", cands[i], g_pac.count); remember_pac_dir(cands[i]); return 1; }
    char *base = SDL_GetBasePath();
    if (base) {
        char p[1024];
        const char *rel[] = { "", "..", "../..", "game", "../game" };
        for (int i = 0; i < 5; i++) {
            snprintf(p, sizeof p, "%s%s", base, rel[i]);
            if (pac_open(&g_pac, p)) { printf("Loaded %s\n", p); remember_pac_dir(p); SDL_free(base); return 1; }
        }
        SDL_free(base);
    }
    return 0;
}

/* sprite effects after a fight tick: the requests of this tick (0x44c759 replays the queue), then
 * one tick for every sprite (0x44e9ea with dt in ticks) */
static void fx_tick(void)
{
    /* 0x444f54: the fighters appear 0x1fd999 PIT ticks (about 1.75 s, real time) after the round started,
     * when the teleport beam is at its widest */
    int pit = g_fight.tick_pit > 0 ? g_fight.tick_pit : 24850;
    if ((g_hidden[0] || g_hidden[1]) && (long long)g_fight.round_age * pit > 0x1fd999) g_hidden[0] = g_hidden[1] = 0;
    for (int k = 0; k < g_fight.nfx; k++)
        sprfx_trigger(&g_fight, g_fight.fx[k].player, g_fight.fx[k].group, g_fight.fx[k].id);
    g_fight.nfx = 0;
    sprfx_update(&g_fight, 1.0f, g_eye, g_cdir);
}

static int g_tele = 3;                          /* players that beam in at the next restart_fight() */

static void restart_fight(void)
{
    for (int i = 0; i < 2; i++)
    {
        g_fight.p[i].mesh = g_f[i].parts; g_fight.p[i].nmesh = g_f[i].nparts;
        fight_init_player(&g_fight.p[i], &g_f[i].moves, &g_f[i].anim, &g_generic, &g_f[i].fi);
    }
    fight_set_arena(&g_fight, &g_arena.fi);
    g_fight.fid[0] = g_f[0].id; g_fight.fid[1] = g_f[1].id; fight_weapons_setup(&g_fight);   /* DOS: a lövedékfájlok */
    g_fight.land_half = g_arena.land_half;
    g_fight.ringouts = g_ringouts;
    g_fight.dos = g_dos;
    fight_reset(&g_fight); floor_anim_reset(&g_arena);
    g_yaw_ofs = 0;
    /* the match's sprite libraries (0x433350) and the teleport of the fighters entering (0x44cd7c:
     * both at the start of a match, only the newcomer of an endurance bout) */
    sprfx_load(&g_pac, g_f[0].id, g_f[1].id, g_arena.id, g_arena.pal);
    g_fight.nfx = 0;
    if (g_dos) g_tele = 0;                       /* DOS: nincsenek sprite-effektek (teleport), a harcosok azonnal látszanak */
    for (int i = 0; i < 2; i++) {               /* 0x444ea6 hides the beaming fighters (actor type 0) */
        g_hidden[i] = g_tele >> i & 1;
        if (g_hidden[i]) sprfx_trigger(&g_fight, i, -2, 0x2d);
    }
    g_tele = 3;
    /* Turbo FIGHT.EXE: CD track = arena + 2. DOS FIGHT.EXE (0x1e31e, 0x1e9db, 0x1f051): 3 * (aréna - 1) + 4, az aréna
     * 1..9 (0x148e0 1 alá nem engedi), így a hosszú sávok szólnak: 4, 7, ..., 28 */
    music_play(g_dos ? 3 * (g_arena.id < 1 ? 1 : g_arena.id) + 1 : g_arena.id + 2);
    sfx_bank_load(0, g_tour ? "tour" : "generic");   /* 0x413a6d: tour.fxl = generic + the fighter names */
    g_bank0_front = 0;
    for (int i = 0; i < 2; i++)                  /* tour.fxl 20..30: the names, fighter id + 0x13 */
        g_fight.name_snd[i] = g_tour && g_f[i].id >= 1 && g_f[i].id <= 11 ? g_f[i].id + 0x13 : 0;
    sfx_bank_load(1, g_f[0].fi.name[0] ? g_f[0].fi.name : "magnon");
    sfx_bank_load(2, g_f[1].fi.name[0] ? g_f[1].fi.name : "magnon");
    { char bn[8]; snprintf(bn, sizeof bn, "b%d", g_arena.id); sfx_bank_load(3, bn); }
}

static SDL_Scancode sdl_scan(int di)
{
    for (int sc = 1; sc < SDL_NUM_SCANCODES; sc++) if (di_scan((SDL_Scancode)sc) == di) return (SDL_Scancode)sc;
    return SDL_SCANCODE_UNKNOWN;
}

/* player 1 starts on the left (forward = right), player 2 on the right (forward = left); the
 * original swaps forward and back when the fighters change sides (0x4a8300), so the keys stay
 * screen directions */
static void keys_apply(void)
{
    for (int p = 0; p < 2; p++) {
        const uint8_t *k = g_keys + 6 * p;
        g_key_sc[p][0] = sdl_scan(p == 0 ? k[1] : k[0]);
        g_key_sc[p][1] = sdl_scan(p == 0 ? k[0] : k[1]);
        for (int j = 2; j < 6; j++) g_key_sc[p][j] = sdl_scan(k[j]);
    }
}

/* a key of a human fighter: the fight hotkeys leave it alone */
/* presses since the last fight tick, per player, bit j = key slot j (left, right, up, down,
 * punch, kick): a tap that starts and ends between two ticks still counts for one tick */
static unsigned g_tap[2];

static void tap_key(SDL_Scancode sc)
{
    for (int p = 0; p < 2; p++)
        for (int j = 0; j < 6; j++) if (sc && g_key_sc[p][j] == sc) g_tap[p] |= 1u << j;
}

static int key_bound(SDL_Scancode sc)
{
    for (int p = 0; p < 2; p++)
        for (int j = 0; j < 6; j++) if (sc && g_key_sc[p][j] == sc && !g_fight.p[p].cpu) return 1;
    return 0;
}

/* DOS: bármelyik játékos beállított gombja (a gépi játékosé is) */
static int key_any(SDL_Scancode sc)
{
    for (int p = 0; p < 2; p++)
        for (int j = 0; j < 6; j++) if (sc && g_key_sc[p][j] == sc) return 1;
    return 0;
}

/* Keyboard -> FX input bits. Screen left/right are converted to forward/back
 * using the camera orientation and the fighter's facing. */
/* kontrollergombok listája ("a,x,righttrigger", a launcher pad_* kulcsai): le van-e nyomva valamelyik / benne van-e egy gomb */
static int pad_in_list(const char *list, const char *name)
{
    size_t n = strlen(name);
    for (const char *q = list; *q; q += strcspn(q, ","), q += *q == ',')
        if (strcspn(q, ",") == n && !strncmp(q, name, n)) return 1;
    return 0;
}
static int pad_held(SDL_GameController *gc, const char *list)
{
    char nm[32];
    for (const char *q = list; *q; q += strcspn(q, ","), q += *q == ',') {
        size_t n = strcspn(q, ",");
        if (n >= sizeof nm) continue;
        memcpy(nm, q, n); nm[n] = 0;
        if (!strcmp(nm, "lefttrigger")) { if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000) return 1; continue; }
        if (!strcmp(nm, "righttrigger")) { if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) return 1; continue; }
        SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(nm);
        if (b != SDL_CONTROLLER_BUTTON_INVALID && SDL_GameControllerGetButton(gc, b)) return 1;
    }
    return 0;
}

static void read_input(void)
{
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    SDL_Scancode (*keys)[6] = g_key_sc;
    float ux, uy; fight_line_dir(&g_fight, &ux, &uy);
    float screen_right_u = cosf(g_view_yaw) * ux - sinf(g_view_yaw) * uy;   /* screen right . line dir */
    for (int i = 0; i < 2; i++) {
        Player *p = &g_fight.p[i];
        if (p->cpu) { g_tap[i] = 0; continue; }
        unsigned in = 0, tap = g_tap[i] | (i == 0 ? touch_bits() : 0);
        g_tap[i] = 0;
        int down[6];
        for (int j = 0; j < 6; j++) down[j] = ks[keys[i][j]] || ((tap >> j) & 1);
        int right = down[1], left = down[0];
        float dir = (float)(right - left) * (screen_right_u >= 0 ? 1.f : -1.f);   /* along the fight line */
        if (dir * (float)p->face > 0) in |= IN_FWD;
        if (dir * (float)p->face < 0) in |= IN_BACK;
        if (down[2]) in |= IN_UP;
        if (down[3]) in |= IN_DOWN;
        if (down[4]) in |= IN_PUNCH;
        if (down[5]) in |= IN_KICK;
        SDL_GameController *gc = g_pad[i];
        if (gc) {                                /* game controller: d-pad or left stick, X/Y punch, A/B kick */
            int ax = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
            int ay = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
            int pr = SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > 14000;
            int pl = SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -14000;
            float pd = (float)(pr - pl) * (screen_right_u >= 0 ? 1.f : -1.f);
            if (pd * (float)p->face > 0) in |= IN_FWD;
            if (pd * (float)p->face < 0) in |= IN_BACK;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -14000) in |= IN_UP;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > 14000) in |= IN_DOWN;
            if (pad_held(gc, g_pad_map[0])) in |= IN_PUNCH;     /* a launcherben átállítható gombok (pad_punch, pad_kick) */
            if (pad_held(gc, g_pad_map[1])) in |= IN_KICK;
        }
        p->in = in;
    }
}

/* ---- game controllers ---- */
static void pad_added(int device)
{
    if (!SDL_IsGameController(device)) return;
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(device);
    for (int i = 0; i < 2; i++)
        if (g_pad[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad[i])) == id) return;
    for (int n = 0; n < 2; n++) {
        int i = n ^ (g_cfg.pad2 != 0);               /* pad_player2: az első kontroller a 2. játékosé (az 1. érintőgombos / billentyűzetes) */
        if (!g_pad[i]) {
            g_pad[i] = SDL_GameControllerOpen(device);
            if (g_pad[i]) printf("controller %d: %s\n", i + 1, SDL_GameControllerName(g_pad[i]));
            return;
        }
    }
}

static void pad_removed(SDL_JoystickID id)
{
    for (int i = 0; i < 2; i++)
        if (g_pad[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad[i])) == id) {
            SDL_GameControllerClose(g_pad[i]); g_pad[i] = NULL;
        }
}

static int pad_slot(SDL_JoystickID id)
{
    for (int i = 0; i < 2; i++)
        if (g_pad[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad[i])) == id) return i;
    return -1;
}

/* controller -> the keys of that player, so menus work the same way */
static void push_key(SDL_Keycode k)
{
    SDL_Event e; memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN; e.key.keysym.sym = k; e.key.repeat = 0; e.key.state = SDL_PRESSED;
    SDL_PushEvent(&e);
}

static void pad_button(int slot, int button)
{
    static const SDL_Keycode dir[2][4] = { { SDLK_w, SDLK_s, SDLK_a, SDLK_d }, { SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_RIGHT } };
    SDL_Keycode ok = slot ? SDLK_k : SDLK_f;
    if (g_state == ST_FIGHT && slot >= 0 && slot < 2) {   /* fight: remember the press until the next tick */
        static const struct { int b, bit; } T[] = {
            { SDL_CONTROLLER_BUTTON_DPAD_LEFT, 0 }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 1 }, { SDL_CONTROLLER_BUTTON_DPAD_UP, 2 },
            { SDL_CONTROLLER_BUTTON_DPAD_DOWN, 3 }, { SDL_CONTROLLER_BUTTON_X, 4 }, { SDL_CONTROLLER_BUTTON_Y, 4 },
            { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 4 }, { SDL_CONTROLLER_BUTTON_A, 5 }, { SDL_CONTROLLER_BUTTON_B, 5 },
            { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 5 } };
        for (size_t t = 0; t < 4; t++) if (T[t].b == button) g_tap[slot] |= 1u << T[t].bit;
        const char *bn = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)button);
        if (bn && pad_in_list(g_pad_map[0], bn)) g_tap[slot] |= 1u << 4;   /* ütés / rúgás: a launcher kiosztása */
        if (bn && pad_in_list(g_pad_map[1], bn)) g_tap[slot] |= 1u << 5;
    }
    {                                               /* a szünet és a vissza gombja is átállítható (pad_pause, pad_back) */
        const char *bn = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)button);
        if (bn && button != SDL_CONTROLLER_BUTTON_START && pad_in_list(g_pad_map[2], bn)) button = SDL_CONTROLLER_BUTTON_START;
        else if (bn && button != SDL_CONTROLLER_BUTTON_BACK && pad_in_list(g_pad_map[3], bn)) button = SDL_CONTROLLER_BUTTON_BACK;
    }
    switch (button) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP:    if (g_state != ST_FIGHT) push_key(dir[slot][0]); break;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  if (g_state != ST_FIGHT) push_key(dir[slot][1]); break;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  if (g_state != ST_FIGHT) push_key(dir[slot][2]); break;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: if (g_state != ST_FIGHT) push_key(dir[slot][3]); break;
    case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_X: if (g_state != ST_FIGHT) push_key(ok); break;
    case SDL_CONTROLLER_BUTTON_B: if (g_state != ST_FIGHT) push_key(SDLK_BACKSPACE); break;
    case SDL_CONTROLLER_BUTTON_START:
        if (slot == 1 && challenger_ok()) { challenger_join(); break; }   /* a challenger joins the 1P game */
        if (g_dcont.on) break;                      /* DOS folytatás: a Start ott a folytatás (dcont_tick), nem szünet */
        push_key(g_state == ST_FIGHT ? SDLK_p : ok); break;
    case SDL_CONTROLLER_BUTTON_BACK: push_key(SDLK_ESCAPE); break;
    default: break;
    }
}

static void pad_axis(int slot, int axis, int value)
{
    if (g_state == ST_FIGHT || (axis != SDL_CONTROLLER_AXIS_LEFTX && axis != SDL_CONTROLLER_AXIS_LEFTY)) return;
    int a = axis == SDL_CONTROLLER_AXIS_LEFTY, d = value > 20000 ? 1 : value < -20000 ? -1 : 0;
    if (d == g_pad_dir[slot][a]) return;
    g_pad_dir[slot][a] = d;
    if (!d) return;
    if (a) pad_button(slot, d < 0 ? SDL_CONTROLLER_BUTTON_DPAD_UP : SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    else   pad_button(slot, d < 0 ? SDL_CONTROLLER_BUTTON_DPAD_LEFT : SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
}

/* rumble the controller of a fighter who just took damage */
static void pad_rumble_hits(void)
{
    for (int i = 0; i < 2; i++) {
        int h = g_fight.p[i].health;
        if (g_cfg.rumble && g_pad[i] && h < g_last_health[i]) {
            int dmg = g_last_health[i] - h;
            Uint16 s = (Uint16)(dmg > 20 ? 0xffff : 0x5000 + dmg * 0x900);
            SDL_GameControllerRumble(g_pad[i], s, s, dmg > 20 ? 320 : 160);
        }
        g_last_health[i] = h;
    }
}

/* ---- options file ---- */
/* a file in the settings folder; FX_PREFDIR (tests) points it elsewhere */
static void pref_file(char *out, size_t n, const char *name)
{
    const char *d = getenv("FX_PREFDIR");
    if (d) { snprintf(out, n, "%s/%s", d, name); return; }
    char *pp = SDL_GetPrefPath("FXFighter", g_dos ? "DOS" : "Turbo");   /* a DOS-os port külön mappába ment (más a sebesség skálája) */
    snprintf(out, n, "%s%s", pp ? pp : "", name);
    if (pp) SDL_free(pp);
}

static void cfg_path(char *out, size_t n) { pref_file(out, n, "options.cfg"); }

/* A beállítások fájlja közös a launcherrel (lui: Windows-ini, [fxfighter] szakasz): soronként kulcs=érték. A szám nélküli
 * értékek (nyelv, billentyűnevek, kontrollergombok) a launcheréi vagy névvel megadott gombok; az ismeretlen sorok megmaradnak. */
static char g_lang_code[16];
static int key_from_text(const char *s)            /* billentyű: DirectInput-kód számmal, vagy SDL-név ("Left", "C", "Keypad 4") */
{
    if (*s >= '0' && *s <= '9' && s[1]) return atoi(s);
    if (*s >= '0' && *s <= '9' && !s[1]) { SDL_Scancode sc = SDL_GetScancodeFromName(s); return sc ? di_scan(sc) : 0; }
    SDL_Scancode sc = SDL_GetScancodeFromName(s);
    return sc ? di_scan(sc) : 0;
}
static char *cfg_trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    size_t l = strlen(s);
    while (l && strchr(" \t\r\n", s[l - 1])) s[--l] = 0;
    return s;
}
static int cfg_peek(const char *key, int def)       /* egy szám a beállításokból, mielőtt minden betöltődne (az ablakhoz) */
{
    char p[1100], line[300]; cfg_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return def;
    size_t kl = strlen(key);
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, key, kl) && (line[kl] == '=' || line[kl] == ' ')) { char *e = strchr(line, '='); if (e) def = atoi(e + 1); break; }
    fclose(f);
    return def;
}
static void cfg_load(void)
{
    char p[1100]; cfg_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[300];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (line[0] == '[' || line[0] == '#' || line[0] == ';' || !eq) continue;
        *eq = 0;
        char *k = cfg_trim(line), *s = cfg_trim(eq + 1);
        int num = (*s >= '0' && *s <= '9') || (*s == '-' && s[1] >= '0' && s[1] <= '9');
        int v = atoi(s);
        if (!strncmp(k, "key", 3) && k[3] >= '1' && k[3] <= '9') {   /* key1..key12 */
            int i = atoi(k + 3) - 1, d = key_from_text(s);
            if (i >= 0 && i < 12 && d > 0 && d < 256 && sdl_scan(d)) g_keys[i] = (uint8_t)d;
            continue;
        }
        if (!strcmp(k, "pad_punch")) { snprintf(g_pad_map[0], sizeof g_pad_map[0], "%s", s); continue; }
        if (!strcmp(k, "pad_kick")) { snprintf(g_pad_map[1], sizeof g_pad_map[1], "%s", s); continue; }
        if (!strcmp(k, "pad_pause")) { snprintf(g_pad_map[2], sizeof g_pad_map[2], "%s", s); continue; }
        if (!strcmp(k, "pad_back")) { snprintf(g_pad_map[3], sizeof g_pad_map[3], "%s", s); continue; }
        if (!strcmp(k, "language")) { snprintf(g_lang_code, sizeof g_lang_code, "%s", s); continue; }
        if (!num) continue;
        if (!strcmp(k, "fps")) ov_fps = v != 0;
        else if (!strcmp(k, "msaa")) g_cfg_msaa = v < 0 ? 0 : v > 8 ? 8 : v;
        else
        if (!strcmp(k, "fullscreen")) g_cfg.fullscreen = v != 0;
        else if (!strcmp(k, "vsync")) g_cfg.vsync = v != 0;
        else if (!strcmp(k, "music")) g_cfg.music = v < 0 ? 0 : v > 10 ? 10 : v;
        else if (!strcmp(k, "sfx")) g_cfg.sfx = v < 0 ? 0 : v > 10 ? 10 : v;
        else if (!strcmp(k, "rounds")) g_cfg.rounds = (v == 1 || v == 5 || v == 7) ? v : 3;
        else if (!strcmp(k, "round_time")) g_cfg.round_secs = (v == 30 || v == 90 || v == 99 || v == -1) ? v : 60;
        else if (!strcmp(k, "ringouts")) g_cfg.ringouts = v != 0;
        else if (!strcmp(k, "rumble")) g_cfg.rumble = v != 0;
        else if (!strcmp(k, "difficulty")) g_cfg.difficulty = v < 0 ? 0 : v > 7 ? 7 : v;
        else if (!strcmp(k, "speed")) g_cfg.speed = v < 0 ? 0 : v > 3 ? 3 : v;     /* Turbo: 1..3, DOS: 0..3 */
        else if (!strcmp(k, "autosave_stats")) g_cfg.autosave = v != 0;
        else if (!strcmp(k, "model_detail1") || !strcmp(k, "model_detail2")) g_cfg.lod[k[12] - '1'] = v != 0;
        else if (!strcmp(k, "wide_screen")) g_cfg.wide = v != 0;
        else if (!strcmp(k, "wide_fill")) g_cfg.widefill = v != 0;
        else if (!strcmp(k, "bank_match")) g_cfg.bankmatch = v != 0;
        else if (!strcmp(k, "bank_tex")) g_cfg.banktex = v != 0;
        else if (!strcmp(k, "tex_dump")) g_cfg.texdump = v != 0;
        else if (!strcmp(k, "tex_hd")) g_cfg.texhd = v != 0;
        else if (!strcmp(k, "boss_playable")) g_cfg.boss = v != 0;
        else if (!strcmp(k, "planet_software")) g_cfg.planetsw = v != 0;
        else if (!strcmp(k, "pad_player2")) g_cfg.pad2 = v != 0;
        else if (!strcmp(k, "bank_scale")) g_cfg.bankscale = v < 20 ? 20 : v > 150 ? 150 : v;
        else if (!strcmp(k, "pause_key")) g_pause_key = v;
        else if (!strcmp(k, "ring_guard")) g_cfg.ring_guard = v != 0;
        else if (!strcmp(k, "quick_continue")) g_cfg.quick_cont = v != 0;
        else if (!strcmp(k, "challenger")) g_cfg.challenger = v != 0;
        else if (!strcmp(k, "input_buffer")) g_cfg.input_buffer = v < 0 ? 0 : v > 12 ? 12 : v;
        else if (!strncmp(k, "detail", 6) && k[6] >= '1' && k[6] <= '7' && !k[7]) g_cfg.det[k[6] - '1'] = v < 0 ? 0 : v > 2 ? 2 : v;
        else if (!strcmp(k, "handicap1") || !strcmp(k, "handicap2"))
            g_cfg.hc[k[8] - '1'] = v < 1 ? 0 : v > 8 ? 7 : v - 1;
    }
    fclose(f);
}

/* a kulcs=érték sorok kiírása: a meglévő fájl sorait megtartja (a launcher kulcsai, megjegyzések), a sajátjait felülírja */
static void cfg_write(char (*k)[40], char (*v)[100], int n)
{
    char p[1100]; cfg_path(p, sizeof p);
    static char old[64 * 1024];
    size_t len = 0;
    FILE *f = fopen(p, "rb");
    if (f) { len = fread(old, 1, sizeof old - 1, f); fclose(f); }
    old[len] = 0;
    static char done[128];
    memset(done, 0, sizeof done);
    f = fopen(p, "w");
    if (!f) return;
    int header = 0;
    for (char *ln = old, *e; *ln; ln = e) {
        e = ln + strcspn(ln, "\n"); if (*e) *e++ = 0;
        char *cr = strchr(ln, '\r'); if (cr) *cr = 0;
        if (!*ln) continue;
        if (ln[0] == '[') { if (!header) { fprintf(f, "[fxfighter]\n"); header = 1; } continue; }
        if (!header) { fprintf(f, "[fxfighter]\n"); header = 1; }
        char *eq = strchr(ln, '=');
        int hit = -1;
        if (eq) {
            size_t kl = (size_t)(eq - ln);
            while (kl && ln[kl - 1] == ' ') kl--;
            for (int i = 0; i < n; i++) if (strlen(k[i]) == kl && !strncmp(ln, k[i], kl)) hit = i;
        }
        if (hit < 0) fprintf(f, "%s\n", ln);
        else if (!done[hit]) { fprintf(f, "%s=%s\n", k[hit], v[hit]); done[hit] = 1; }
    }
    if (!header) fprintf(f, "[fxfighter]\n");
    for (int i = 0; i < n; i++) if (!done[i]) fprintf(f, "%s=%s\n", k[i], v[i]);
    fclose(f);
}

static void cfg_save(void)
{
    static char k[100][40], v[100][100];
    int n = 0;
#define KV(name, ...) (snprintf(k[n], sizeof k[n], "%s", name), snprintf(v[n], sizeof v[n], __VA_ARGS__), n++)
    KV("fullscreen", "%d", g_cfg.fullscreen); KV("vsync", "%d", g_cfg.vsync); KV("music", "%d", g_cfg.music); KV("sfx", "%d", g_cfg.sfx);
    KV("rounds", "%d", g_cfg.rounds); KV("round_time", "%d", g_cfg.round_secs); KV("ringouts", "%d", g_cfg.ringouts); KV("rumble", "%d", g_cfg.rumble);
    KV("difficulty", "%d", g_cfg.difficulty); KV("handicap1", "%d", g_cfg.hc[0] + 1); KV("handicap2", "%d", g_cfg.hc[1] + 1);
    KV("speed", "%d", g_cfg.speed); KV("ring_guard", "%d", g_cfg.ring_guard); KV("input_buffer", "%d", g_cfg.input_buffer);
    for (int i = 0; i < 7; i++) { char nm[16]; snprintf(nm, sizeof nm, "detail%d", i + 1); KV(nm, "%d", g_cfg.det[i]); }
    KV("quick_continue", "%d", g_cfg.quick_cont); KV("challenger", "%d", g_cfg.challenger); KV("pause_key", "%d", g_pause_key);
    KV("autosave_stats", "%d", g_cfg.autosave); KV("model_detail1", "%d", g_cfg.lod[0]); KV("model_detail2", "%d", g_cfg.lod[1]);
    KV("wide_screen", "%d", g_cfg.wide); KV("wide_fill", "%d", g_cfg.widefill); KV("bank_match", "%d", g_cfg.bankmatch);
    KV("bank_scale", "%d", g_cfg.bankscale); KV("bank_tex", "%d", g_cfg.banktex); KV("tex_dump", "%d", g_cfg.texdump); KV("tex_hd", "%d", g_cfg.texhd);
    KV("boss_playable", "%d", g_cfg.boss); KV("planet_software", "%d", g_cfg.planetsw); KV("pad_player2", "%d", g_cfg.pad2);
    KV("fps", "%d", ov_fps);
    for (int i = 0; i < 12; i++) {                  /* a billentyűk névvel (a launcher is így írja) */
        char nm[16]; snprintf(nm, sizeof nm, "key%d", i + 1);
        const char *kn = SDL_GetScancodeName(sdl_scan(g_keys[i]));
        if (kn && *kn) KV(nm, "%s", kn); else KV(nm, "%d", g_keys[i]);
    }
#undef KV
    cfg_write(k, v, n);
}

static void cfg_apply(void)
{
#ifdef __ANDROID__
    g_cfg.fullscreen = 1;                                   /* a rendszersávok nélkül */
#endif
    if (g_win) {
        int fs = (SDL_GetWindowFlags(g_win) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
        if (fs != g_cfg.fullscreen && !getenv("FX_AUTOTEST")) SDL_SetWindowFullscreen(g_win, g_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
    SDL_GL_SetSwapInterval(g_cfg.vsync ? 1 : 0);
    music_set_volume((float)g_cfg.music / 10.0f);
    sfx_set_volume((float)g_cfg.sfx / 10.0f);
    g_ringouts = g_cfg.ringouts;
    g_fight.ai_level = g_cfg.difficulty;
    g_fight.handicap[0] = g_cfg.hc[0]; g_fight.handicap[1] = g_cfg.hc[1];
    g_fight.tick_pit = speed_pit(g_cfg.speed);
    g_fight.ring_guard = g_cfg.ring_guard;
    g_fight.dos = g_dos;                        /* a DOS-os találat-szabályok (fight.c, fdetect.c) */
    g_fight.input_buffer = g_cfg.input_buffer;
    keys_apply();
}

/* Game camera (FUN_004231c0): perpendicular to the fight line, distance and height from the
 * distance between the fighters, the line angle followed with a dead zone. */

static float wrap180(float a) { while (a > 180) a -= 360; while (a < -180) a += 360; return a; }

/* camera presets 0x4a4be8: yaw offset, angle from the vertical, distance, rate (first 20) */
static const float CAM_PRESET[20][4] = {
    { 90, 95, 3, 32 }, { 180, -5, 30, 24 }, { 0, -5, 30, 24 }, { 180, 80, 20, 32 }, { 0, 80, 20, 32 },
    { 270, 50, 34, 32 }, { -90, 50, 34, 32 }, { 90, 40, 32, 32 }, { 96, 90, 8, 32 }, { 138, 78, 8, 32 },
    { 60, 78, 8, 32 }, { 90, 62, 6, 32 }, { 144, 62, 6, 32 }, { 46, 62, 6, 32 }, { 162, 74, 4, 32 },
    { 36, 74, 4, 32 }, { 5, 60, 2, 32 }, { -252, 66, 3, 32 }, { 54, 66, 3, 32 }, { -126, 48, 2, 32 } };
static float cam_preset(int k, int j)
{
    if (k >= 0 && k < 20) return CAM_PRESET[k][j];
    /* 20..127 (same table) */
    static const float T[108][3] = {
        {10,84,2},{108,47,3},{48,65,3},{2,90,2},{-36,60,2},{-204,54,3},{-18,45,3},{-252,66,3},{132,42,2},{150,40,3},
        {30,60,3},{-33,72,2.4f},{-18,54,3},{150,60,3},{42,27,3},{-6,78,2.6f},{120,70,3},{150,70,3},{30,30,4},{60,30,4},
        {120,30,4},{150,30,4},{30,40,4},{60,40,4},{120,40,4},{150,40,4},{30,60,4},{60,60,4},{120,60,4},{150,60,4},
        {-6,90,2.5f},{60,70,4},{120,70,4},{150,70,4},{30,30,5},{6,90,3},{120,30,5},{150,30,5},{30,40,5},{60,40,5},
        {120,40,5},{150,40,5},{30,60,5},{60,60,5},{120,60,5},{150,60,5},{30,70,5},{60,70,5},{120,70,5},{150,70,5},
        {30,30,8},{60,30,8},{120,30,8},{150,30,8},{30,40,8},{60,40,8},{120,40,8},{150,40,8},{50,75,3.2f},{60,40,5},
        {120,40,5},{150,40,5},{30,60,5},{60,60,5},{120,60,5},{150,60,5},{30,70,5},{60,70,5},{120,70,5},{150,70,5},
        {30,30,8},{60,30,8},{120,30,8},{150,30,8},{30,40,8},{60,40,8},{120,40,8},{150,40,8},{50,75,3.2f},{60,40,5},
        {120,40,5},{150,40,5},{30,60,5},{60,60,5},{120,60,5},{150,60,5},{30,70,5},{60,70,5},{120,70,5},{150,70,5},
        {30,30,8},{60,30,8},{120,30,8},{150,30,8},{30,40,8},{60,40,8},{120,40,8},{150,40,8},{50,75,3.2f},{60,40,5},
        {120,40,5},{150,40,5},{30,60,5},{60,60,5},{120,60,5},{150,60,5},{30,70,5},{60,70,5} };
    if (k >= 20 && k < 128) return j < 3 ? T[k - 20][j] : 32.f;
    return CAM_PRESET[0][j];
}

/* camera direction (FUN_0042106c / the move camera bytes in FUN_00420e80):
 * mode 0 follows the fight, mode 2 eases the angles back, mode 1 eases everything to a preset */
static int   g_cm_mode, g_cm_auto, g_cm_focus = -1, g_cm_preset, g_cm_hold, g_cm_ringcam;
static float g_cm_yaw = 90, g_cm_pitch = 88, g_cm_dist = 3.4f, g_cm_ty, g_cm_tp, g_cm_td, g_cm_rate = 32;
static int   g_cm_edge;                     /* 4a4bc8 1/2: ring edge view active (FUN_004221b2) */
/* fixed views (FUN_00421728): Home toggles, Insert / Delete pick one of the presets 8..15,
 * PageUp / PageDown distance, arrows (when player 2 is the CPU) turn and tilt; Shift = fine */
static int   g_fixed_view, g_fixed_k = 8;
static float g_fixed[8][3] = { { 96, 90, 8 }, { 138, 78, 8 }, { 60, 78, 8 }, { 90, 62, 6 },
                               { 144, 62, 6 }, { 46, 62, 6 }, { 162, 74, 4 }, { 36, 74, 4 } };
static float g_shake_amp, g_shake_dec, g_shake_ph;   /* 4a4bd4 / 4a4bd8 / 4a4bdc */

static void fixed_view_key(SDL_Keycode k, int fine)
{
    float *v = g_fixed[g_fixed_k - 8];
    switch (k) {
    case SDLK_HOME:     g_fixed_view = !g_fixed_view; break;
    case SDLK_INSERT:   g_fixed_k = ((g_fixed_k + 1) & 7) + 8; break;
    case SDLK_DELETE:   g_fixed_k = ((g_fixed_k - 1) & 7) + 8; break;
    case SDLK_PAGEUP:   v[2] -= fine ? 0.1f : 1.f; if (v[2] < 2) v[2] = 2; break;
    case SDLK_PAGEDOWN: v[2] += fine ? 0.1f : 1.f; if (v[2] > 8) v[2] = 8; break;
    case SDLK_LEFT:     v[0] -= fine ? 2.f : 5.f; if (v[0] <= 0) v[0] += 360; break;
    case SDLK_RIGHT:    v[0] += fine ? 2.f : 5.f; if (v[0] > 360) v[0] -= 360; break;
    case SDLK_UP:       v[1] -= fine ? 2.f : 5.f; if (v[1] <= 30) v[1] = 30; break;
    case SDLK_DOWN:     v[1] += fine ? 2.f : 5.f; if (v[1] > 80) v[1] = 80; break;
    default: break;
    }
}

/* DOS: a mozdulatok kamerái (0x99c07, 70 elem: forgás, szög a függőlegestől, távolság); a Turbo 128-as táblájának 15. elemtől
 * kezdődő része (a DOS n. eleme = a Turbo n + 15., az 1. elemtől) */
static const float DOS_MOVECAM[70][3] = {
        {90,87.179,3},{5,60,2},{-252,66,3},{54,66,3},{-126,48,2},{10,84,2},{108,47,3},{48,65,3},
        {2,90,2},{-36,60,2},{-204,54,3},{-18,45,3},{-252,66,3},{132,42,2},{150,40,3},{30,60,3},
        {-33,72,2.4},{-18,54,3},{150,60,3},{42,27,3},{-6,78,2.6},{120,70,3},{150,70,3},{30,30,4},
        {60,30,4},{120,30,4},{150,30,4},{30,40,4},{60,40,4},{120,40,4},{150,40,4},{30,60,4},
        {60,60,4},{120,60,4},{150,60,4},{-6,90,2.5},{60,70,4},{120,70,4},{150,70,4},{30,30,5},
        {6,90,3},{120,30,5},{150,30,5},{30,40,5},{60,40,5},{120,40,5},{150,40,5},{30,60,5},
        {60,60,5},{120,60,5},{150,60,5},{30,70,5},{60,70,5},{120,70,5},{150,70,5},{30,30,8},
        {60,30,8},{120,30,8},{150,30,8},{30,40,8},{60,40,8},{120,40,8},{150,40,8},{150,40,8},
        {30,20,3},{30,60,3},{0,0,0},{0,0,0},{0,0,0},{0,0,0} };

/* DOS (0x27a33): a harcos háttal áll-e az ellenfelének (a függő 0xd8-as megfordulással együtt). A DOS a két harcos vonalon mért
 * távolságát (P2 − P1) 65536-tal szorozva kerekíti; ha ez 0, mindkét jelző 1 (0xa4928 / 0xa492c). */
static int dos_faces_away(int i)
{
    long v = lroundf((g_fight.p[1].s - g_fight.p[0].s) * 65536.0f);
    if (v == 0) return 1;
    const Player *p = &g_fight.p[i];
    int eff = p->turn_flag ? -p->face : p->face;    /* 0x2a3d0 előtt: b7f14 (0xd8) megfordítja az előjelet */
    return !(eff * (i ? -v : v) > 0);
}

/* DOS (0x2a3d0): a mozdulat-kamera forgásának tükrözése a kamerát kérő harcos (who) szerint. A DOS a vonal saját irányához
 * méri a forgást (0x2bd0f: acos a vonal mátrixából), nem teszi balra az 1. harcost; a port kerete (camera_step) igen, így P2 − P1 < 0
 * esetén a port képe az alapnézettel együtt a DOS-os kép 180 fokkal elforgatottja: a forgás ugyanaz a szám, átváltás nélkül */
static float dos_mirror_yaw(float y, int who)
{
    float dir = g_fight.p[1].s - g_fight.p[0].s;   /* DAT_000b7f04 */
    int away = dos_faces_away(who);
    if (who == 0) {
        if (dir >= 0) { if (away) y = 180.0f - y; }
        else if (!away) y = 180.0f - y;
    } else {
        if (dir >= 0) y = away ? 360.0f - y : y + 180.0f;
        else          y = away ? y + 180.0f : 360.0f - y;
    }
    return y;
}

static int g_cm_who;                               /* DOS: a mozdulat-kamerát kérő harcos (0x2a3d0 param_1) */
static int g_cm_p2set;                             /* teszt (FX_CAMSTOP): a 2. harcos mozdulat-kamerái eddig */

static void cam_set_preset(int k, int focus, int mode)
{
    g_cm_mode = mode; g_cm_focus = focus; g_cm_auto = (k == 0);
    g_cm_ty = cam_preset(k, 0); g_cm_tp = cam_preset(k, 1); g_cm_td = cam_preset(k, 2); g_cm_rate = cam_preset(k, 3);
    if (g_dos && k >= 1000) {                /* DOS: mozdulat-kamera a 0x99c07 táblából, 30-as sebességgel (0x2a3d0 hívása: 0x41f00000) */
        const float *c = DOS_MOVECAM[(k - 1000) % 70];
        if (c[2] > 0) { g_cm_ty = c[0]; g_cm_tp = c[1]; g_cm_td = c[2]; }
        g_cm_rate = 30;
        g_cm_ty = dos_mirror_yaw(g_cm_ty, g_cm_who);
        if (k == 1000 && fabsf(g_cm_ty - g_cm_yaw) > 180.0f) g_cm_yaw += g_cm_ty - g_cm_yaw >= 0 ? 360.0f : -360.0f;   /* a 0. elemnél: ±360 */
        return;                              /* a Turbo-féle 180 − forgás tükrözés helyett */
    }
    if (focus == 1) g_cm_ty = 180.0f - g_cm_ty;          /* mirrored for the fighter on the right */
}

static float ease(float cur, float tgt, float rate, float snap_step)
{
    float st = (tgt - cur) / (rate > 0.5f ? rate : 0.5f);
    if (fabsf(st) > snap_step || fabsf(tgt - cur) < 0.05f) return tgt;
    return cur + st;
}

static void camera_step(int snap)
{
    float x0, y0, z0, a0, x1, y1, z1, a1;
    fight_place(&g_fight, 0, &x0, &y0, &z0, &a0);
    fight_place(&g_fight, 1, &x1, &y1, &z1, &a1);
    float ux, uy; fight_line_dir(&g_fight, &ux, &uy);
    float dx = x1 - x0, dy = y1 - y0;
    if (dx * ux + dy * uy < 0) { ux = -ux; uy = -uy; }    /* keep player 1 on the left */
    /* FUN_004231c0 works with the pelvis positions followed by the fight engine (a8320 / a8330,
     * 0.1 dead zone, 1/4 rate): distance = sqrt(dx^2 + dy^2 + h^2), h = the higher pelvis, only
     * updated while the fighters are closer than 3 (bd990); 0.01 dead zone */
    (void)z0; (void)z1;
    const Player *q0 = &g_fight.p[0], *q1 = &g_fight.p[1];
    float tdx = q1->tx - q0->tx, tdy = q1->ty - q0->ty;
    static float s_cam_h2 = 1.0f;
    if (snap || fabsf(q1->s - q0->s) < 3.0f) {
        float p0[3], p1[3];
        fight_joint(&g_fight, 0, 7, p0); fight_joint(&g_fight, 1, 7, p1);
        float h = p0[2] > p1[2] ? p0[2] : p1[2];
        s_cam_h2 = h * h;
    }
    float D = sqrtf(tdx * tdx + tdy * tdy + s_cam_h2);
    if (snap || fabsf(D - g_cam_D) > 0.01f) g_cam_D = D;
    /* line angle: starts following when more than 30 degrees off, 1/32 of the error per tick */
    float target = atan2f(uy, ux) * 57.29578f;
    if (snap) { g_cam_line = target; g_cam_track = 0; g_cm_mode = 0; g_cm_preset = 0; g_cm_ringcam = 0; g_cm_focus = -1; g_cm_edge = 0; }
    static int s_intro;                     /* DOS (0x2a77f): a kör eleji kamera innen ereszkedik a megszokott nézetbe */
    if (snap && g_dos) {
        /* 0x99f5b: forgás, szög a függőlegestől, távolság, sebesség; az 1. körben a 0. vagy 1. (felülről, 30 egység magasról),
         * a többiben a 2..6. közül véletlenül */
        static const float INTRO[8][4] = { { 180, -5, 30, 24 }, { 0, -5, 30, 24 }, { 180, 80, 20, 32 }, { 0, 80, 20, 32 },
                                           { 270, 50, 34, 32 }, { -90, 50, 34, 32 }, { 90, 40, 32, 32 }, { 90, -5, 40, 32 } };
        int k = g_round <= 1 ? (rand() & 1) : rand() % 5 + 2;
        g_cm_yaw = INTRO[k][0]; g_cm_pitch = INTRO[k][1]; g_cm_dist = INTRO[k][2]; g_cm_rate = INTRO[k][3];
        s_intro = 1;
    }
    float d = wrap180(target - g_cam_line);
    if (d < -30 || d > 30) g_cam_track = 1;
    if (g_cam_track) {
        g_cam_line += d / 32.0f;
        if (d > -1 && d < 1) { g_cam_line = target; g_cam_track = 0; }
    }
    g_cam_line = wrap180(g_cam_line);

    /* camera presets of the moves being played (throws, victory, defeat) */
    int mc = 0, who = 0;
    for (int i = 0; i < 2 && !mc; i++) if ((mc = player_move_cam(&g_fight.p[i])) != 0) who = i;
    if (g_dos) {                            /* DOS (0x2a9xx): a két harcos kamerabájtja közül a nagyobb (egyenlőnél a 2. harcosé) */
        int c0 = player_move_cam(&g_fight.p[0]), c1 = player_move_cam(&g_fight.p[1]);
        if (c0 || c1) { mc = c0 > c1 ? c0 : c1; who = c0 > c1 ? 0 : 1; }
    }
    if (g_dcont.on) mc = 0;                 /* DOS folytatás (0x2a77f): a kamera az elején beállított nézet marad, a mozdulatok kamerái nem írják felül */
    if (mc) {
        int k = mc & 0x7f;
        if (g_dos && k != g_cm_preset) {     /* DOS (0x2a9xx): 0x30 fölött a 8-as csoportból véletlen, az index a 70 elemű táblába */
            int kk = k >= 0x30 ? (mc & 0x78) + (rand() & 7) : k;
            g_cm_preset = k;
            g_cm_who = who; if (who == 1) g_cm_p2set++;
            cam_set_preset(1000 + kk % 0x46, (mc & 0x80) ? who : -1, (mc & 0x80) ? 1 : 2);
            if (getenv("FX_CAMTRACE")) printf("%d move cam: P%d preset %d away %d dir %.2f -> yaw %.0f pitch %.0f dist %.1f\n", g_fight.round_age, who + 1, kk % 0x46, dos_faces_away(who), g_fight.p[1].s - g_fight.p[0].s, g_cm_ty, g_cm_tp, g_cm_td);
        } else if (k != g_cm_preset) {
            if ((mc & 0x40) && k >= 0x40) k = ((rand() & 7) + (mc & 0x38)) & 0x7f;
            g_cm_preset = mc & 0x7f;
            cam_set_preset(k, (mc & 0x80) || k >= 0x3c ? who : -1, (mc & 0x80) || k >= 0x3c ? 1 : 2);
        }
        g_cm_hold = 0;
    } else if (g_cm_preset && !g_dcont.on && ++g_cm_hold > FIGHT_HZ) {
        g_cm_preset = 0; cam_set_preset(0, -1, 2);
    }
    /* ring edge (FUN_004221b2): a fighter within 1.8 of the edge and the two closer than 4.0:
     * the camera swings by 12 * (3.5 - gap) degrees and drops to 83 - 8 * (3.5 - gap) */
    if (!mc && !g_cm_preset && !g_fight.p[0].ringout && !g_fight.p[1].ringout && !snap && !g_fight.no_floor) {
        float lim = g_fight.ring_half - 1.8f;
        int e = 0;
        if (fabsf(q0->tx) > lim || fabsf(q0->ty) > lim) e |= 1;          /* followed pelvis positions (a8320 / a8330) */
        if (fabsf(q1->tx) > lim || fabsf(q1->ty) > lim) e |= 2;
        if (e == 3) e = (q0->tx * q0->tx + q0->ty * q0->ty <= q1->tx * q1->tx + q1->ty * q1->ty) ? 2 : 1;   /* the one further out */
        float gp = fabsf(g_fight.p[1].s - g_fight.p[0].s);
        if ((e == 1 || e == 2) && gp < 4.0f) {
            float a = 3.5f - gp; if (a < 0) a = 0;
            /* player 1 is always on the left here, which the original gets by flipping the sign */
            g_cm_mode = 2; g_cm_auto = 0; g_cm_focus = -1; g_cm_rate = 32;
            g_cm_ty = 90.f + (e == 1 ? -12.f : 12.f) * a;
            g_cm_tp = 83.f - 8.f * a;
            if (getenv("FX_CAMTRACE") && g_cm_edge != e) printf("%d edge view: P%d gap %.2f -> yaw %.0f pitch %.0f\n", g_fight.round_age, e, gp, g_cm_ty, g_cm_tp);
            g_cm_edge = e;
        } else if (g_cm_edge) {
            if (getenv("FX_CAMTRACE")) printf("%d edge view off (gap %.2f)\n", g_fight.round_age, gp);
            g_cm_edge = 0; cam_set_preset(0, -1, 2);           /* FUN_00420f87(0, 2): ease back */
        }
    }
    /* falling out of the ring: look at the faller */
    for (int i = 0; i < 2; i++)
        if (g_fight.p[i].ringout && !g_cm_ringcam && !mc) { g_cm_ringcam = 1; g_cm_preset = 0x7f; cam_set_preset(11, i, 1);
            g_cm_tp = 45; g_cm_td = 5.5f; g_cm_rate = 16; g_cm_hold = -3 * FIGHT_HZ; }   /* steeper than preset 11 to see the fall */
    if (!g_fight.p[0].ringout && !g_fight.p[1].ringout) g_cm_ringcam = 0;

    float auto_pitch = 95.0f - g_cam_D / 0.3f; if (auto_pitch < 0) auto_pitch = 0;
    float auto_dist = 0.9f * g_cam_D + 1.6f;
    if (s_intro) {                          /* DOS: ereszkedés a kör eleji nézetből (minden tengely a saját sebességével) */
        g_cm_yaw = ease(g_cm_yaw, 90, g_cm_rate, 45);
        g_cm_pitch = ease(g_cm_pitch, auto_pitch, g_cm_rate, 15);
        g_cm_dist = ease(g_cm_dist, auto_dist, g_cm_rate, 15);
        g_cm_focus = -1;
        if (fabsf(g_cm_yaw - 90) < 0.1f && fabsf(g_cm_pitch - auto_pitch) < 0.1f && fabsf(g_cm_dist - auto_dist) < 0.05f) { s_intro = 0; g_cm_mode = 0; }
    } else if (snap || g_cm_mode == 0) { g_cm_yaw = 90; g_cm_pitch = auto_pitch; g_cm_dist = auto_dist; g_cm_focus = -1; }
    else if (g_cm_mode == 2) {
        float tp = g_cm_auto ? auto_pitch : g_cm_tp;
        g_cm_yaw = ease(g_cm_yaw, g_cm_ty, g_cm_rate, 45);
        g_cm_pitch = ease(g_cm_pitch, tp, g_cm_rate, 15);
        g_cm_dist = auto_dist;
        if (g_cm_auto && fabsf(g_cm_yaw - g_cm_ty) < 0.1f && fabsf(g_cm_pitch - tp) < 0.1f) g_cm_mode = 0;
    } else {
        g_cm_yaw = ease(g_cm_yaw, g_cm_ty, g_cm_rate, 45);
        g_cm_pitch = ease(g_cm_pitch, g_cm_tp, g_cm_rate, 15);
        g_cm_dist = ease(g_cm_dist, g_cm_td, g_cm_rate, 15);
    }
    float yaw = g_cm_yaw, cpitch = g_cm_pitch, cdist = g_cm_dist;
    if (g_fixed_view && g_fight.winner < 0) {               /* 4a4be0: fixed view (off for the round end) */
        const float *v = g_fixed[g_fixed_k - 8];
        yaw = v[0]; cpitch = v[1]; cdist = v[2]; g_cm_focus = -1;
    }
    if (g_fight.cam_shake) {                               /* self damage: vertical shake */
        g_fight.cam_shake = 0;
        g_shake_amp = 0.1f; g_shake_dec = 0.008f; g_shake_ph = 0;
    }
    float shake = 0;
    if (g_shake_amp > 0) {
        shake = sinf(g_shake_ph / 57.29578f) * g_shake_amp;
        g_shake_amp -= g_shake_dec;
        g_shake_ph += 45.f;
    }
    /* centre: between the fighters, or on the fighter the preset focuses on */
    /* (the followed pelvis positions; changes within 0.01 are ignored, otherwise no smoothing) */
    float cx = (q0->tx + q1->tx) * 0.5f, cy = (q0->ty + q1->ty) * 0.5f;
    if (g_cm_focus == 0) { cx = q0->tx; cy = q0->ty; }
    if (g_cm_focus == 1) { cx = q1->tx; cy = q1->ty; }
    if (snap || fabsf(cx - g_cam_x) > 0.01f) g_cam_x = cx;
    if (snap || fabsf(cy - g_cam_y) > 0.01f) g_cam_y = cy;

    float zoom = g_dist / 3.6f;
    float dist = cdist * zoom;
    float pitch = cpitch - (g_pitch - 0.28f) * 57.3f;      /* mouse: tilt */
    float pr = pitch / 57.29578f;
    float ang = (g_cam_line - (yaw - 90.0f) + g_yaw_ofs * 57.29578f) / 57.29578f;
    float fx = -sinf(ang), fy = cosf(ang);               /* towards the scene, line to the right */
    float horiz = sinf(pr) * dist;
    g_eye[0] = g_cam_x - fx * horiz;
    g_eye[1] = g_cam_y - fy * horiz;
    g_eye[2] = cosf(pr) * dist + 0.5f + shake;
    /* camera tilt: RotX(pitch - 4 deg) . RotX(0x9c4 = 13.73 deg) from looking straight down */
    float elev = (pitch - 4.0f + 13.733f - 90.0f) / 57.29578f;
    g_cdir[0] = fx * cosf(elev); g_cdir[1] = fy * cosf(elev); g_cdir[2] = sinf(elev);
    g_view_yaw = -ang;
    g_bg_turn = ang * 57.29578f;
    g_cm_pitch_bg = pitch;
}

static void update_camera(float dt, int snap)
{
    (void)dt;
    if (!g_game) { g_view_yaw = g_yaw; return; }
    if (snap) camera_step(1);
}

/* ================================================================== */
/*  Front end (winfront.c in the original): title, menu, fighter and   */
/*  arena select, VS screen, best-of-three matches and the 1P ladder.  */
/* ================================================================== */
static void set_state(int s)
{
    g_state = s; g_state_t = 0;
    if (getenv("FX_AUTOTEST")) { printf("state %d round %d wins %d:%d ladder %d\n", s, g_round, g_fight.p[0].wins, g_fight.p[1].wins, g_ladder_pos); fflush(stdout); }
    if (s != ST_FIGHT && s != ST_DOSFE) {             /* a DOS-os menük maguk választják a zenét (a Turbo 14-es sávja ott más) */
        if (!g_bank0_front) { sfx_bank_load(0, "frontend"); g_bank0_front = 1; }
        music_play(14);                                         /* attract / menu music */
    }
}

static void begin_match(int p1, int p2, int arena, int cpu1, int cpu2)
{
    arena_load(&g_arena, arena);
    g_f[0].id = 0;                                  /* fighter_load() checks g_f[0] for the mirror costume */
    fighter_load(&g_f[0], p1, g_arena.pal);
    fighter_load(&g_f[1], p2, g_arena.pal);
    g_fight.p[0].wins = g_fight.p[1].wins = 0;
    g_fight.p[0].cpu = cpu1 || getenv("FX_AUTOTEST"); g_fight.p[1].cpu = (cpu2 || getenv("FX_AUTOTEST")) && !getenv("FX_AUTOWIN");
    g_fight.hold = 1;
    g_fight.start_delay = FIGHT_HZ * 22 / 10;      /* ROUND n ... FIGHT! */
    g_fight.round_secs = g_endu ? -1 : g_cfg.round_secs;   /* endurance: 0x4a587e = -1 */
    g_ringouts = g_cfg.ringouts;
    g_fight.ai_level = g_cfg.difficulty;
    g_fight_paused = 0;
    g_round = 1; g_match_over_t = 0;
    g_game = 1; g_yaw = -1.5708f; g_pitch = 0.28f; g_dist = 3.6f;
    restart_fight();
    update_camera(0, 1);
    set_state(ST_FIGHT);
}

/* 1 player ladder (0x496150, built by the function around 0x41a6xx): 4 orders per fighter,
 * 7 regulars then the bosses 10, 11, 9 (fighter 9 meets 10, 11 last). The rows of fighter 12
 * (JERZAN) are empty: the original never sends him; fm12.dat only has head, hands and feet. */
static const uint8_t LADDER[11][4][10] = {
    { {6,3,5,8,2,4,7,10,11,9}, {6,2,4,7,3,5,8,10,11,9}, {7,4,6,3,5,2,8,10,11,9}, {7,5,2,8,4,6,3,10,11,9} },
    { {7,8,3,1,5,4,6,10,11,9}, {7,5,4,6,8,3,1,10,11,9}, {5,6,3,7,1,4,8,10,11,9}, {5,1,4,8,6,3,7,10,11,9} },
    { {2,7,1,4,8,5,6,10,11,9}, {2,8,5,6,7,1,4,10,11,9}, {8,6,4,2,1,5,7,10,11,9}, {8,1,5,7,6,4,2,10,11,9} },
    { {3,5,1,6,2,7,8,10,11,9}, {3,2,7,8,5,1,6,10,11,9}, {8,2,5,3,1,6,7,10,11,9}, {8,1,6,7,2,5,3,10,11,9} },
    { {2,4,8,1,3,7,6,10,11,9}, {2,3,7,6,4,8,1,10,11,9}, {1,4,3,2,7,8,6,10,11,9}, {1,7,8,6,4,3,2,10,11,9} },
    { {4,7,2,5,8,1,3,10,11,9}, {4,8,1,3,7,2,5,10,11,9}, {5,4,7,2,1,8,3,10,11,9}, {5,1,8,3,4,7,2,10,11,9} },
    { {6,2,8,1,5,4,3,10,11,9}, {6,5,4,3,2,8,1,10,11,9}, {4,3,1,8,2,6,5,10,11,9}, {4,2,6,5,3,1,8,10,11,9} },
    { {3,7,5,1,2,4,6,10,11,9}, {3,2,4,6,7,5,1,10,11,9}, {1,5,3,4,7,2,6,10,11,9}, {1,7,2,6,5,3,4,10,11,9} },
    { {8,5,4,7,6,2,1,3,10,11}, {8,6,2,1,3,5,4,7,10,11}, {6,1,5,7,8,2,4,3,10,11}, {6,8,2,4,3,1,5,7,10,11} },
    { {7,2,8,6,4,3,1,5,11,9}, {7,4,3,1,5,2,8,6,11,9}, {2,7,5,1,6,4,3,8,11,9}, {2,6,4,3,8,7,5,1,11,9} },
    { {3,7,2,6,4,8,1,5,10,9}, {3,4,8,1,5,7,2,6,10,9}, {1,5,3,4,7,2,8,6,10,9}, {1,7,2,8,6,5,3,4,10,9} },
};

static void build_ladder(int player)
{
    g_nladder = 0;
    if (player >= 1 && player <= 12) {             /* 12 = the hidden Jerzan: Magnon's orders (all 10 opponents) */
        int v = rand() & 3;                         /* the original picks one of the 4 orders at random */
        for (int k = 0; k < 10; k++) {
            int id = LADDER[player == 12 ? 0 : player - 1][v][k];
            if (id != player && fighter_exists(id)) g_ladder[g_nladder++] = id;
        }
    } else {
        for (int id = 1; id <= 11; id++) if (id != player && fighter_exists(id)) g_ladder[g_nladder++] = id;
        for (int i = g_nladder - 1; i > 0; i--) { int j = rand() % (i + 1), t = g_ladder[i]; g_ladder[i] = g_ladder[j]; g_ladder[j] = t; }
    }
    g_ladder_pos = 0;
    g_ladder_time = 0;
}

static int vs_opponent(void) { return g_two_players ? g_pick[1] : g_ladder[g_ladder_pos]; }

static void start_vs_fight(void)
{
    if (g_two_players) begin_match(g_pick[0], g_pick[1], g_arena_sel, 0, 0);
    else { int o = vs_opponent(); begin_match(g_pick[0], o, o <= 11 ? o : 0, 0, 1); }
}

/* ---- FMV (Video.c, player 0x42aad0; docs/FORMATS.md ".BRP") ----
 * The videos are on the CD (tools/rip_video.py copies them to video/). A sequence plays one after
 * the other; ESC skips the rest of the sequence (0x4a5cf0), any other key the current video. */
static const char *g_vq[8];
static int  g_vq_n, g_vq_i;
static void (*g_vq_done)(void);
static Video *g_vid;
static double g_vid_t, g_vid_end;
static uint32_t g_vid_ts;
static int  g_vid_pending, g_vid_eof, g_vid_tw, g_vid_th;
static GLuint g_vid_tex;
static int  g_vid_keep_music, g_vid_esc;      /* credits: the CD music goes on; Esc ends the credits */
static char g_vid_dirs[5][1100];

static void video_dirs_init(void)
{
    char *base = SDL_GetBasePath();
    snprintf(g_vid_dirs[0], sizeof g_vid_dirs[0], "%svideo/", base ? base : "");
    snprintf(g_vid_dirs[1], sizeof g_vid_dirs[1], "%s../video/", base ? base : "");
    snprintf(g_vid_dirs[2], sizeof g_vid_dirs[2], "%sport/video/", g_pac_dir);
    snprintf(g_vid_dirs[3], sizeof g_vid_dirs[3], "%svideo/", g_pac_dir);
    snprintf(g_vid_dirs[4], sizeof g_vid_dirs[4], "%sFIGHT/VIDEO/", g_pac_dir);   /* the installed game's */
    if (base) SDL_free(base);
}

static void video_finish(void)
{
    audio_stream_stop();
    video_close(g_vid); g_vid = NULL;
}

static void video_start_next(void)
{
    while (g_vq_i < g_vq_n) {
        const char *nm = g_vq[g_vq_i++];
        for (int d = 0; d < 5 && !g_vid; d++) {
            char p[1200]; snprintf(p, sizeof p, "%.1100s%.40s.brp", g_vid_dirs[d], nm);
            g_vid = video_open(p);
        }
        if (!g_vid) continue;                        /* not ripped from the CD: skipped */
        size_t fr; int rate;
        const int16_t *pcm = video_audio(g_vid, &fr, &rate);
        audio_stream_play(pcm, fr, rate);
        g_vid_t = 0; g_vid_end = 0; g_vid_pending = 0; g_vid_eof = 0;
        int w = video_width(g_vid), h = video_height(g_vid), tw = 1, th = 1;
        while (tw < w) tw <<= 1;
        while (th < h) th <<= 1;
        if (!g_vid_tex) glGenTextures(1, &g_vid_tex);
        glBindTexture(GL_TEXTURE_2D, g_vid_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        uint8_t *black = calloc((size_t)tw * th, 3);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, tw, th, 0, GL_RGB, GL_UNSIGNED_BYTE, black);
        free(black);
        g_vid_tw = tw; g_vid_th = th;
        g_state = ST_VIDEO; g_state_t = 0;
        if (getenv("FX_AUTOTEST")) { printf("video %s %dx%d", nm, w, h); puts(""); fflush(stdout); }
        return;
    }
    g_vq_n = g_vq_i = 0;
    void (*done)(void) = g_vq_done;
    g_vq_done = NULL;
    if (done) done();
}

static void play_videos(const char *const *names, int n, void (*done)(void))
{
    if ((getenv("FX_AUTOTEST") && !getenv("FX_VIDEOTEST")) || getenv("FX_NOVIDEO")) { if (done) done(); return; }   /* tests: none */
    if (!g_vid_keep_music) music_stop();
    g_vid_esc = 0;
    g_vq_n = n > 8 ? 8 : n; g_vq_i = 0; g_vq_done = done;
    for (int i = 0; i < g_vq_n; i++) g_vq[i] = names[i];
    video_start_next();
}

static void video_update(double dt)
{
    if (!g_vid) return;
    g_vid_t += dt;
    double now_ms = g_vid_t * 1000.0;
    int show = 0;
    for (;;) {                                       /* catch up: decode until the next frame is due later */
        if (!g_vid_pending) {
            if (g_vid_eof || !video_next(g_vid, &g_vid_ts)) {
                if (!g_vid_eof) { g_vid_eof = 1; g_vid_end = g_vid_t; }
                break;
            }
            g_vid_pending = 1;
        }
        if ((double)g_vid_ts > now_ms) break;
        show = 1; g_vid_pending = 0;
        glBindTexture(GL_TEXTURE_2D, g_vid_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, video_width(g_vid), video_height(g_vid), GL_RGB, GL_UNSIGNED_BYTE, video_rgb(g_vid));
    }
    (void)show;
    if (g_vid_eof && g_vid_t >= g_vid_end + 0.07) { video_finish(); video_start_next(); }   /* after the last frame */
}

static void video_key(SDL_Keycode k)
{
    if (k == SDLK_ESCAPE) { g_vq_i = g_vq_n; g_vid_esc = 1; }   /* skip the whole sequence */
    video_finish();
    video_start_next();
}

static void video_draw(int w, int h)
{
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!g_vid) return;
    ui_begin(w, h);
    int vw = video_width(g_vid), vh = video_height(g_vid);
    Sprite sp = { g_vid_tex, vw, vh, (float)vw / (float)g_vid_tw, (float)vh / (float)g_vid_th, 1 };
    ui_draw(&sp, 320.f - (float)vw, 240.f - (float)vh, 2.f, 1.f);   /* 320 wide at 2x, centred */
    ui_end();
}

/* ---- end credits (Credits.c, 0x429800; docs/FRONTEND.md) ----
 * credits.txt, line by line (empty lines skipped): '#' comment; prefix keywords List / Fmv / Sound
 * set the mode; mode 1 "name;title;x;y" = the team screen, mode 2 = one scrolled line ('>' = heading
 * in the big orange font), mode 3 = a clip from fight/video, mode 4 = a spoken name (credits.fxl).
 * Drawn into a 640x480 8-bit canvas (demo.pal) with fight/frontend/text.pix, glyph tables 0x4a5994. */
static struct {
    int on, mode, phase, abort, st, lim, hd, x, have_font, steps;
    char *txt; size_t len, pos;
    double t;
    uint8_t canvas[640 * 480], shown[640 * 480];
    float bright;
    char line[256];
    Pixmap font;
    GLuint tex;
    int dirty;
} g_cr;
enum { CR_PARSE, CR_TEAM, CR_SCROLL, CR_CLIP };

static void cr_glyph(int x0, int y0, int sx, int sy, int w, int h)
{
    const Pixmap *f = &g_cr.font;
    for (int y = 0; y < h; y++) {
        int Y = y0 + y, SY = sy + y;
        if (Y < 0 || Y >= 480 || SY < 0 || SY >= f->height) continue;
        for (int x = 0; x < w; x++) {
            int X = x0 + x, SX = sx + x;
            if (X >= 0 && X < 640 && SX >= 0 && SX < f->width) g_cr.canvas[Y * 640 + X] = f->pixels[SY * f->row_bytes + SX];
        }
    }
}

/* the glyph table pair (x, w) of character c, style 1 (big) or 0 (small), as the EXE indexes it */
static void cr_tab(int c, int big, int *x, int *w)
{
    const uint8_t *e = exe_ptr(&g_fe.exe, 0x4a5994u + (uint32_t)c * 4 + (big ? 0 : 0x68), 4);
    *x = e ? e[0] | e[1] << 8 : 0; *w = e ? e[2] | e[3] << 8 : 16;
}

static int cr_up(int c) { return c > 0x60 && c < 0x7b ? c - 0x20 : c; }

/* the pen advance of character c (already upper-cased). The original 0x42a312 advances big digits and
   punctuation by garbage table entries and 0x42a20e measures with other widths than it advances, so lines
   came out off-centre and ">S 3   Code" was pushed off the screen; the port uses one advance for both. */
static int cr_adv(int c, int big)
{
    int gx, gw;
    if (c > 0x40 && c < 0x5b) {
        if (!big) return c == 'I' ? 7 : 16;
        if (c == 'I') return 16;
        cr_tab(c, 1, &gx, &gw); return gw;
    }
    if (c > 0x2f && c < 0x3a) return big ? 24 : 16;
    return big ? 12 : 8;                               /* space, and punctuation (no glyph) */
}

static int cr_width(const char *str, int big)
{
    int w = 0;
    for (const unsigned char *p = (const unsigned char *)str; *p; p++) w += cr_adv(cr_up(*p), big);
    return w;
}

static void cr_text(int x, int y, const char *str, int big)  /* 0x42a312, opaque, origin = centre */
{
    int pen = 0, gx, gw;
    for (const unsigned char *p = (const unsigned char *)str; *p; p++) {
        int c = cr_up(*p), dx = 320 + x + pen, dy = 240 + y;
        if (c > 0x40 && c < 0x5b) {
            cr_tab(c, big, &gx, &gw);
            if (!big) { if (c == 'I') cr_glyph(dx, dy, gx + 3, 0, 8, 16); else cr_glyph(dx, dy, gx, 0, 16, 16); }
            else { if (c == 'I') cr_glyph(dx, dy, gx + 3, 19, 18, 18); else cr_glyph(dx, dy, gx, 19, gw, 18); }
        }
        if (c > 0x2f && c < 0x3a) {
            if (!big) cr_glyph(dx, dy, (c - '0') * 16, 56, 16, 16); else cr_glyph(dx, dy, (c - '0') * 24, 36, 24, 18);
        }
        pen += cr_adv(c, big);
    }
}

static void cr_show(void) { memcpy(g_cr.shown, g_cr.canvas, sizeof g_cr.shown); g_cr.dirty = 1; }

static void credits_end(void)
{
    g_cr.on = 0;
    free(g_cr.txt); g_cr.txt = NULL;
    if (g_cr.have_font) { pix_free(&g_cr.font); g_cr.have_font = 0; }
    music_stop();                                     /* 0x43b077(-2): the CD music fades out */
    if (getenv("FX_AUTOTEST")) { printf("credits: end"); puts(""); fflush(stdout); }
    fe_enter_entry(2);                                /* then the high score name entry */
}

static void cr_clip_done(void)
{
    g_vid_keep_music = 0;
    if (g_vid_esc) { credits_end(); return; }        /* Esc in a clip ends the credits (0x4a5cf4) */
    g_cr.phase = CR_PARSE;
    g_state = ST_CREDITS;
}

static void credits_start(void)
{
    if ((getenv("FX_AUTOTEST") && !getenv("FX_VIDEOTEST")) || getenv("FX_NOVIDEO")) { fe_enter_entry(2); return; }
    size_t sz;
    const uint8_t *d = pac_get(&g_pac, "fight/credits.txt", &sz);
    size_t fsz = 0;
    const uint8_t *f = pac_get(&g_pac, "fight/frontend/text.pix", &fsz);
    if (!d || !f || !g_fe_ok) { fe_enter_entry(2); return; }
    memset(&g_cr, 0, sizeof g_cr);
    g_cr.txt = malloc(sz + 1);
    if (!g_cr.txt) { fe_enter_entry(2); return; }
    memcpy(g_cr.txt, d, sz); g_cr.txt[sz] = 0; g_cr.len = sz;
    g_cr.have_font = pix_load_all(f, fsz, &g_cr.font, 1) == 1 && g_cr.font.pixels;
    if (!g_cr.have_font) { free(g_cr.txt); fe_enter_entry(2); return; }
    g_cr.on = 1; g_cr.mode = 1; g_cr.phase = CR_PARSE; g_cr.bright = 1;
    sfx_bank_load(0, "credits");                      /* bank 0 = the spoken names */
    g_bank0_front = 0;
    music_play(2);                                    /* CD track 2 */
    cr_show();
    g_state = ST_CREDITS; g_state_t = 0;
    if (getenv("FX_AUTOTEST")) { printf("credits: start"); puts(""); fflush(stdout); }
}

/* the next non-empty line (strtok on "\n\r"), NULL at the end */
static const char *cr_next_line(void)
{
    while (g_cr.pos < g_cr.len) {
        size_t a = g_cr.pos, b = a;
        while (b < g_cr.len && g_cr.txt[b] != '\n' && g_cr.txt[b] != '\r') b++;
        g_cr.pos = b + 1;
        if (b == a) continue;
        size_t n = b - a < sizeof g_cr.line - 1 ? b - a : sizeof g_cr.line - 1;
        memcpy(g_cr.line, g_cr.txt + a, n); g_cr.line[n] = 0;
        return g_cr.line;
    }
    return NULL;
}

static void credits_update(double dt)
{
    if (!g_cr.on) return;
    g_cr.t += dt;
    if (g_cr.phase == CR_TEAM) {                     /* 0x429fb5: fade in 1.28 s, hold 1.5 s, down to 72 % */
        double t = g_cr.t;
        if (t < 1.28) g_cr.bright = (float)(t / 1.28 * 252.0 / 256.0);
        else if (t < 2.78) g_cr.bright = 1.f;
        else if (t < 3.16) g_cr.bright = (float)(1.0 - (t - 2.78) / 0.38 * (72.0 / 255.0));
        else {                                        /* cut to black */
            memset(g_cr.canvas, 0, sizeof g_cr.canvas); cr_show(); g_cr.bright = 1;
            g_cr.phase = CR_PARSE;
        }
        g_cr.dirty = 1;
        if (g_cr.phase == CR_TEAM) return;
    }
    if (g_cr.phase == CR_SCROLL) {                    /* 3 px per 60 ms step (0x429c71) */
        while (g_cr.phase == CR_SCROLL && g_cr.t >= 0.06) {
            g_cr.t -= 0.06;
            cr_text(g_cr.x, 240 - g_cr.st, g_cr.line, g_cr.hd);   /* screen row 480 - t */
            cr_show();
            memmove(g_cr.canvas, g_cr.canvas + 3 * 640, 640 * 477);
            memset(g_cr.canvas + 640 * 477, 0, 640 * 3);
            g_cr.st += 3; g_cr.steps++;
            if (g_cr.st > g_cr.lim) g_cr.phase = CR_PARSE;
        }
        if (g_cr.phase == CR_SCROLL) return;
        if (g_cr.abort) { credits_end(); return; }    /* Esc / Space, checked between lines */
    }
    if (g_cr.phase != CR_PARSE) return;
    for (;;) {
        const char *l = cr_next_line();
        if (!l) { credits_end(); return; }
        if (l[0] == '#') continue;
        if (!SDL_strncasecmp(l, "List", 4)) { g_cr.mode = 2; continue; }
        if (!SDL_strncasecmp(l, "Fmv", 3)) { g_cr.mode = 3; continue; }
        if (!SDL_strncasecmp(l, "Sound", 5)) { g_cr.mode = 4; continue; }
        if (g_cr.mode == 1) {                         /* name;title;x;y */
            char tmp[256]; snprintf(tmp, sizeof tmp, "%s", l);
            char *name = strtok(tmp, ";"), *title = strtok(NULL, ";"), *xs = strtok(NULL, ";"), *ys = strtok(NULL, ";");
            if (!name || !title || !xs || !ys) continue;      /* "Scroll,Dn", "Code:": nothing */
            memset(g_cr.canvas, 0, sizeof g_cr.canvas);
            int x = atoi(xs), y = atoi(ys);
            cr_text(x, y - 50, name, 0);
            cr_text(x, y, title, 1);
            cr_show(); g_cr.bright = 0;
            g_cr.phase = CR_TEAM; g_cr.t = 0;
            return;
        }
        if (g_cr.mode == 2) {                         /* one scrolled line */
            g_cr.hd = l[0] == '>';
            if (g_cr.hd) g_cr.line[0] = ' ';
            /* centre the visible text: the heading's leading blank (12 px) stays left of the centre */
            g_cr.x = g_cr.hd ? -(cr_width(g_cr.line + 1, 1) / 2) - 12 : -(cr_width(g_cr.line, 0) / 2);
            g_cr.lim = g_cr.hd ? 18 : 16; g_cr.st = 0;
            g_cr.phase = CR_SCROLL; g_cr.t = 0.06;    /* the first step at once */
            credits_update(0);
            return;
        }
        if (g_cr.mode == 3) {                         /* a clip: fight/video/<name>.brp, silent */
            g_cr.mode = 1;
            static char clip[64];
            snprintf(clip, sizeof clip, "%.60s", l);
            for (char *q = clip + strlen(clip); q > clip && q[-1] == ' '; ) *--q = 0;
            static const char *one[1]; one[0] = clip;
            g_cr.phase = CR_CLIP;
            g_vid_keep_music = 1;
            play_videos(one, 1, cr_clip_done);
            return;
        }
        if (g_cr.mode == 4) { g_cr.mode = 1; sfx_play(0, atoi(l)); }   /* the spoken name */
        if (g_cr.abort) { credits_end(); return; }
    }
}

static void credits_draw(int w, int h)
{
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!g_cr.tex) {
        glGenTextures(1, &g_cr.tex);
        glBindTexture(GL_TEXTURE_2D, g_cr.tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 1024, 512, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
        g_cr.dirty = 1;
    }
    if (g_cr.dirty) {
        static uint8_t rgb[640 * 480 * 3];
        int k = (int)(g_cr.bright * 256.f);
        for (int i = 0; i < 640 * 480; i++) {
            const Rgb *c = &g_fe.pal[g_cr.shown[i]];
            rgb[3 * i] = (uint8_t)(c->r * k >> 8); rgb[3 * i + 1] = (uint8_t)(c->g * k >> 8); rgb[3 * i + 2] = (uint8_t)(c->b * k >> 8);
        }
        glBindTexture(GL_TEXTURE_2D, g_cr.tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 640, 480, GL_RGB, GL_UNSIGNED_BYTE, rgb);
        g_cr.dirty = 0;
    }
    ui_begin(w, h);
    Sprite sp = { g_cr.tex, 640, 480, 640.f / 1024.f, 480.f / 512.f, 1 };
    ui_draw(&sp, 0, 0, 1.f, 1.f);
    ui_end();
}

/* after the last ladder fight: the win video, then the name entry (status 11 -> entry 2) */
static void after_win_video(void) { credits_start(); }   /* 0x413f5f: the credits, then the name entry */
static void after_lose_video(void) { fe_enter(); }

/* ---- continue screen (continue.c, 0x4368c0, docs/FRONTEND.md) ----
 * The steel doors close in (x += v, v += 1.2 per frame), then the banner "PLAYER n CONTINUE", in 2P
 * the champion's cup with his winning streak, and a countdown 10..0 (real time, 10.98 s). Only the
 * loser's input counts: punch or kick continue (punch = rematch with QUICK CONTINUE), any other
 * press takes 0.25 s off. Results: 0 (timeout) / 1 (continue via the select screen) / 2 (rematch). */
static void cont_start(int side)
{
    memset(&g_cont, 0, sizeof g_cont);
    g_cont.on = 1; g_cont.side = side; g_cont.v = 1.0f; g_cont.n_last = -1;
    g_cont.prev = g_fight.p[side].in;
    sfx_bank_load(0, "continue");                    /* bank slot 0 during the screen */
    g_bank0_front = 0;
    sfx_play(0, 1);                                  /* doorslde */
    if (getenv("FX_AUTOTEST")) { printf("continue: side %d", side); puts(""); fflush(stdout); }
}

static void cont_finish(int r)
{
    g_cont.on = 0;
    music_set_volume((float)g_cfg.music / 10.0f);
    if (getenv("FX_AUTOTEST")) { printf("continue: result %d", r); puts(""); fflush(stdout); }
    if (g_fe_mode == 1) {                            /* 0x41aec7: 0 game over, 1 status 20, 2 same fight */
        if (r == 2) { start_vs_fight(); return; }
        if (r == 1) {
            g_lad_resume = 1; g_lad_old = g_f[0].id;
            g_vm.G[67] = (g_ladder_pos + 1) << 16;   /* 0x413ffc: the place on the ladder */
            fe_enter_entry(3);                       /* pick a fighter, then the ladder goes on */
            return;
        }
        static const char *const LOSE[1] = { "lose" };   /* 1P game over (0x413e9d): not after Rygil */
        if (g_f[0].id != 9) play_videos(LOSE, 1, after_lose_video); else fe_enter();
        return;
    }
    if (r == 2) { start_vs_fight(); return; }        /* 2P (0x40413a): rematch */
    if (r == 1) { g_champ_keep = 1; fe_enter_entry(4); return; }   /* status 22: 2P select */
    fe_enter();                                      /* status -1: main menu */
}

static void cont_tick(void)
{
    if (g_cont.phase == 0) {                         /* doors closing (0x436d91) */
        g_cont.x += g_cont.v; g_cont.v += 1.2f;
        if (g_cont.x > 160.f) {
            g_cont.x = 160.f; g_cont.phase = 1;
            g_cont.left = 10.98;                     /* 0xC7E58A timer units */
            sfx_play(0, 2); sfx_play(0, 5);          /* doorshut, "Continue?" */
            music_set_volume((float)g_cfg.music / 20.0f);   /* 0x40113b(-3): music down */
        }
        return;
    }
    g_cont.left -= tick_secs();
    if (g_cont.left < 0) { cont_finish(0); return; }
    int n = (int)g_cont.left; if (n > 10) n = 10;
    if (n != g_cont.n_last) { g_cont.n_last = n; sfx_play(0, (n & 1) ? 4 : 3); }   /* tick2 / tick1 */
    read_input();
    unsigned in = g_fight.p[g_cont.side].in, press = in & ~g_cont.prev;
    g_cont.prev = in;
    if (press & IN_PUNCH) cont_finish(g_cfg.quick_cont ? 2 : 1);
    else if (press & IN_KICK) cont_finish(1);
    else if (press) g_cont.left -= 0.25;             /* 0x48CCC */
}

static void cont_draw(int w, int h)
{
    ui_begin(w, h);
    int x = (int)g_cont.x;
    const Sprite *dl = ui_bout("doorl"), *dr = ui_bout("doorr");
    if (x > 0) {                                     /* 320x240 screen drawn at 2x */
        ui_draw_part(dl, 160 - x, 160, 0, 0, 2, 1);
        ui_draw_part(dr, 0, x, (float)(320 - x) * 2, 0, 2, 1);
    }
    if (g_cont.phase == 1) {
        ui_draw(ui_bout(g_cont.side ? "p2cont" : "p1cont"), 64 * 2, 51 * 2, 2, 1);
        const Sprite *ch = ui_bout("champ"), *tm = ui_bout("timer"), *rn = ui_bout("rndnumbr");
        int x0, x1;
        if (g_fe_mode == 2 && g_champ_side >= 0 && ch) {   /* the champion's cup under his half */
            float cx = g_champ_side ? 200.f : 40.f, cy = 184.f;
            ui_draw(ch, cx * 2, cy * 2, 2, 1);
            int st = g_champ_streak > 99 ? 99 : g_champ_streak;
            if (tm && ui_timer_digit_x(st / 10, &x0, &x1)) ui_draw_part(tm, x0, x1, (cx + 33) * 2, (cy + 6) * 2, 2, 1);
            if (tm && ui_timer_digit_x(st % 10, &x0, &x1)) ui_draw_part(tm, x0, x1, (cx + 56) * 2, (cy + 6) * 2, 2, 1);
        }
        int n = g_cont.n_last < 0 ? 10 : g_cont.n_last;
        float dx = 134.f;
        int dg[2] = { n / 10, n % 10 };
        for (int k = 0; k < 2 && rn; k++)
            if (ui_round_digit_x(dg[k], &x0, &x1)) { ui_draw_part(rn, x0, x1, dx * 2, 151 * 2, 2, 1); dx += (float)(x1 - x0) + 1; }
    }
    ui_end();
}

/* ---- a DOS-os menük (dosfe.c) bekötése ---- */
static int g_dos_fe, g_dos_result;              /* a menük élnek; az utolsó meccs eredménye a menüknek */
static int g_dos_cont;                          /* a futó meccs után kinek jár folytatás-képernyő (DosFeFight.cont) */
static void pad_added(int device);
static void pad_removed(SDL_JoystickID id);

static unsigned dos_menu_input(int p)           /* a menükben P1 bal = IN_BACK, P2 bal = IN_FWD (0x20114) */
{
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    SDL_Scancode (*keys)[6] = g_key_sc;
    unsigned b = 0;
    int l = ks[keys[p][0]], r = ks[keys[p][1]];
    if (ks[keys[p][2]]) b |= IN_UP;
    if (ks[keys[p][3]]) b |= IN_DOWN;
    if (ks[keys[p][4]]) b |= IN_PUNCH;
    if (ks[keys[p][5]]) b |= IN_KICK;
    if (p == 0 && (ks[SDL_SCANCODE_SPACE] || ks[SDL_SCANCODE_RETURN] || ks[SDL_SCANCODE_KP_ENTER])) b |= IN_PUNCH;
    if (p == 0) {                                   /* Android: az érintőgombok */
        unsigned t = touch_bits();
        if (t & 1) l = 1;
        if (t & 2) r = 1;
        b |= (t & 4 ? IN_UP : 0) | (t & 8 ? IN_DOWN : 0) | (t & 16 ? IN_PUNCH : 0) | (t & 32 ? IN_KICK : 0);
    }
    if (p == 0) {                                   /* a menükben a nyilak is működnek (az eredeti gombkiosztás mellett) */
        if (ks[SDL_SCANCODE_UP]) b |= IN_UP;
        if (ks[SDL_SCANCODE_DOWN]) b |= IN_DOWN;
        if (ks[SDL_SCANCODE_LEFT]) l = 1;
        if (ks[SDL_SCANCODE_RIGHT]) r = 1;
    }
    SDL_GameController *gc = g_pad[p];
    if (gc) {
        int ax = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
        int ay = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -20000) l = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > 20000) r = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -20000) b |= IN_UP;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > 20000) b |= IN_DOWN;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A) || SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_X) ||
            SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START)) b |= IN_PUNCH;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_Y)) b |= IN_KICK;
    }
    if (l) b |= p == 0 ? IN_BACK : IN_FWD;
    if (r) b |= p == 0 ? IN_FWD : IN_BACK;
    return b;
}

/* a port gyorsgombjai, minden képernyőn: Ctrl+F11 FPS-kijelzés, Ctrl+F12 képmentés (screenshots\) */
static int g_shot_pending;
static int port_hotkey(SDL_Keycode k)
{
    if (!(SDL_GetModState() & KMOD_CTRL)) return 0;
    if (k == SDLK_F11) { ov_fps = !ov_fps; cfg_save(); ov_show(T(ov_fps ? "FPS: on" : "FPS: off")); return 1; }
    if (k == SDLK_F12) { g_shot_pending = 1; return 1; }
    return 0;
}
static void base_dir(char *out, size_t n)          /* a program mappája (a nyelvek, a benchmark eredménye; Androidon a belső files mappa, az indítóé) */
{
#ifdef __ANDROID__
    const char *p = SDL_AndroidGetInternalStoragePath();
    snprintf(out, n, "%s/", p ? p : ".");
#else
    char *b = SDL_GetBasePath();
    snprintf(out, n, "%s", b ? b : "");
    if (b) SDL_free(b);
#endif
}
static void save_screenshot(int w, int h)
{
    uint8_t *px = malloc((size_t)w * h * 3), *fl = malloc((size_t)w * h * 3);
    char d[1100], fn[1200];
    if (px && fl) {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
        for (int y = 0; y < h; y++) memcpy(fl + (size_t)y * w * 3, px + (size_t)(h - 1 - y) * w * 3, (size_t)w * 3);
#ifdef __ANDROID__
        snprintf(d, sizeof d, "%s", g_pac_dir);         /* a játék mappája: USB-n is látszik */
#else
        base_dir(d, sizeof d);
#endif
        snprintf(fn, sizeof fn, "%sscreenshots", d); mkdir_p(fn);
        time_t t = time(NULL); struct tm *tm = localtime(&t);
        snprintf(fn, sizeof fn, "%sscreenshots/fxfighter_%04d%02d%02d_%02d%02d%02d.png", d, tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec);
        if (stbi_write_png(fn, w, h, 3, fl, w * 3)) ov_show(T("Screenshot saved"));
    }
    free(px); free(fl);
}
/* ---- benchmark (--benchmark) és hangolás (--tune <fps>), a launcherből indítva ----
 * Mindig ugyanaz a jelenet: Magnon és Ashraf gépi harca Ashraf arénájában, képkockánként pontosan egy harci tickkel, függőleges
 * szinkron és várakozás nélkül. A benchmark a végén kiírja az átlagot és a leglassabb 1%-ot (benchmark.txt, soronként egy futás).
 * A hangolás a részletességi fokozatokat próbálja a legszebbtől a leggyorsabb felé; az első, ami a leglassabb 5%-ban is tartja
 * a célt, elmentődik (tune.txt: "1|0 <cél> <fokozat> <FPS>"). */
static int g_bench_on, g_tune_target;
#define BENCH_WARM 90
#define BENCH_N 1440
#define TUNE_N 300
static float g_bench_ms[BENCH_N];
static int g_bench_i, g_bench_variant;
static Uint64 g_bench_last;
static Uint32 g_bench_quit;
static const char *const TUNE_NAMES[] = { "Every detail on", "Floor texture off", "Flat shading", "Fighter textures off", "Background off" };
#define NTUNE 5
static void tune_apply(int v)
{
    for (int i = 0; i < 7; i++) if (i != 5) g_cfg.det[i] = 1;
    if (v >= 1) g_cfg.det[4] = 0;
    if (v >= 2) g_cfg.det[1] = g_cfg.det[3] = 0;
    if (v >= 3) g_cfg.det[0] = g_cfg.det[2] = 0;
    if (v >= 4) g_cfg.det[6] = 0;
}
static int cmp_desc(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return x < y ? 1 : x > y ? -1 : 0; }
static float slowest_fps(float *ms, int n, int part)          /* a leglassabb n/part képkocka átlaga, FPS-ben */
{
    qsort(ms, (size_t)n, sizeof *ms, cmp_desc);
    int k = n / part < 1 ? 1 : n / part;
    double t = 0;
    for (int i = 0; i < k; i++) t += ms[i];
    return t > 0 ? (float)(1000.0 * k / t) : 0;
}
static void bench_frame(void)
{
    Uint64 now = SDL_GetPerformanceCounter();
    float ms = g_bench_last ? (float)((double)(now - g_bench_last) * 1000.0 / (double)SDL_GetPerformanceFrequency()) : 0;
    g_bench_last = now;
    static int frame;
    if (g_bench_quit) { if (SDL_GetTicks() > g_bench_quit) exit(0); return; }
    if (++frame <= BENCH_WARM) return;
    int need = g_tune_target ? TUNE_N : BENCH_N;
    g_bench_ms[g_bench_i++] = ms;
    if (g_bench_i < need) return;
    char d[1100], fn[1200], line[300];
    base_dir(d, sizeof d);
    double tot = 0;
    for (int i = 0; i < g_bench_i; i++) tot += g_bench_ms[i];
    float avg = tot > 0 ? (float)(1000.0 * g_bench_i / tot) : 0;
    if (!g_tune_target) {
        float low = slowest_fps(g_bench_ms, g_bench_i, 100);
        int w, h; SDL_GL_GetDrawableSize(g_win, &w, &h);
        time_t t = time(NULL); struct tm *tm = localtime(&t);
        snprintf(line, sizeof line, "%04d-%02d-%02d %02d:%02d  %.0f FPS %s, %.0f FPS %s  (%dx%d)", tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
                 tm->tm_hour, tm->tm_min, avg, T("average"), low, T("slowest 1%"), w, h);
        snprintf(fn, sizeof fn, "%sbenchmark.txt", d);
        FILE *f = fopen(fn, "a");
        if (f) { fprintf(f, "%s\n", line); fclose(f); }
        printf("benchmark: %s\n", line); fflush(stdout);
        snprintf(line, sizeof line, "%.0f FPS %s  -  %.0f FPS %s", avg, T("average"), low, T("slowest 1%"));
        ov_show_long(line, 4000);
        g_bench_quit = SDL_GetTicks() + 4000;
        return;
    }
    float low = slowest_fps(g_bench_ms, g_bench_i, 20);
    printf("tune: %s: slowest 5%% %.0f FPS (target %d)\n", TUNE_NAMES[g_bench_variant], low, g_tune_target); fflush(stdout);
    int ok = low >= g_tune_target;
    if (!ok && g_bench_variant + 1 < NTUNE) {               /* a következő, gyorsabb fokozat */
        tune_apply(++g_bench_variant);
        g_bench_i = 0; frame = BENCH_WARM - 30;
        snprintf(line, sizeof line, "%s: %s", T("Measuring"), T(TUNE_NAMES[g_bench_variant]));
        ov_show_long(line, 3000);
        return;
    }
    cfg_load();                                             /* a felhasználó többi beállítása marad, csak a fokozatok változnak */
    tune_apply(g_bench_variant);
    cfg_save();
    snprintf(fn, sizeof fn, "%stune.txt", d);
    FILE *f = fopen(fn, "w");
    if (f) { fprintf(f, "%d %d %d %.0f\n", ok, g_tune_target, g_bench_variant, low); fclose(f); }
    snprintf(line, sizeof line, "%s (%.0f FPS)", T(TUNE_NAMES[g_bench_variant]), low);
    ov_show_long(line, 3000);
    g_bench_quit = SDL_GetTicks() + 3000;
}

/* minden kép végén, a csere előtt (a dosfe.c is ezt hívja) */
#ifdef __ANDROID__
int android_setting_poll(char *key, int size, int *value);   /* android.c */
#endif
/* a játékbeli menü (Android: PlayMenu) egy változása: alkalmazás és mentés */
static void port_setting(const char *k, int v)
{
    if (!strcmp(k, "fps")) ov_fps = v != 0;
    else if (!strcmp(k, "music")) g_cfg.music = v < 0 ? 0 : v > 10 ? 10 : v;
    else if (!strcmp(k, "sfx")) g_cfg.sfx = v < 0 ? 0 : v > 10 ? 10 : v;
    else return;
    cfg_apply();
    cfg_save();
}
void port_present(void)
{
    int w, h;
#ifdef __ANDROID__
    { char k[24]; int v; while (android_setting_poll(k, sizeof k, &v)) port_setting(k, v); }
#endif
    SDL_GL_GetDrawableSize(g_win, &w, &h);
    if (g_shot_pending) { g_shot_pending = 0; save_screenshot(w, h); }
    ov_draw(w, h);
    {   /* teszt: FX_OVSHOT=<képkocka>:<fájl.png> - a rendes futás egy képe a feliratokkal, utána kilépés */
        static int frame;
        const char *e = getenv("FX_OVSHOT");
        if (e && ++frame == atoi(e) && strchr(e, ':')) {
            uint8_t *px = malloc((size_t)w * h * 3), *fl = malloc((size_t)w * h * 3);
            if (px && fl) {
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
                for (int y = 0; y < h; y++) memcpy(fl + (size_t)y * w * 3, px + (size_t)(h - 1 - y) * w * 3, (size_t)w * 3);
                stbi_write_png(strchr(e, ':') + 1, w, h, 3, fl, w * 3);
            }
            exit(0);
        }
    }
}

static void dos_fe_event(const SDL_Event *e)
{
    if (e->type == SDL_CONTROLLERDEVICEADDED) pad_added(e->cdevice.which);
    else if (e->type == SDL_CONTROLLERDEVICEREMOVED) pad_removed(e->cdevice.which);
    else if (e->type == SDL_KEYDOWN && !e->key.repeat) {
        SDL_Keycode k = e->key.keysym.sym;
        if (port_hotkey(k)) return;
        if (k == SDLK_F11 || (k == SDLK_RETURN && (SDL_GetModState() & KMOD_ALT))) {
            g_cfg.fullscreen = !g_cfg.fullscreen; cfg_apply(); cfg_save();
        }
    }
}

/* a beállítások képernyő (dosfe.c, 0x22dda) és a port beállításai közti átjárás */
static int vol_to_idx(int v) { int i = (v * 7 + 5) / 10; return i < 0 ? 0 : i > 7 ? 7 : i; }   /* 0..10 -> 0..7 */
static int idx_to_vol(int i) { return (i * 10 + 3) / 7; }

static void dos_fe_config(DosFeCfg *c, int op)
{
    if (op == DOSFE_CFG_LOAD) { cfg_load(); cfg_apply(); }
    if (op == DOSFE_CFG_DEFAULT) {                  /* 0x1fd7f: 60 mp, 5 menet (0x9396a = 2), 4-es szint, ** sebesség, statisztika-mentés ki,
                                                     * hang 0x60 (6), CD 0xff (7), részletesség: mind be, padló textúrás, magas részletesség */
        g_cfg.round_secs = 60; g_cfg.rounds = 5; g_cfg.difficulty = 4; g_cfg.speed = 1; g_cfg.autosave = 0;
        g_cfg.sfx = idx_to_vol(6); g_cfg.music = idx_to_vol(7);
        for (int i = 0; i < 4; i++) g_cfg.det[i] = 1;
        g_cfg.det[4] = 1; g_cfg.det[5] = 2; g_cfg.lod[0] = g_cfg.lod[1] = 1; g_cfg.wide = 0; g_cfg.widefill = 1; g_cfg.bankmatch = 1; g_cfg.bankscale = 100; g_cfg.banktex = 1; g_cfg.texdump = 0; g_cfg.texhd = 1; g_cfg.boss = 0;
        { static const uint8_t DK[12] = { 0x2e, 0x2d, 0x1e, 0x2c, 0x2f, 0x10, 0x31, 0x32, 0x26, 0x33, 0x30, 0x19 };
          memcpy(g_keys, DK, sizeof DK); g_pause_key = 0x58; keys_apply(); }
        cfg_apply();
    }
    if (op == DOSFE_CFG_GET || op == DOSFE_CFG_LOAD || op == DOSFE_CFG_DEFAULT) {
        memset(c, 0, sizeof *c);
        c->time = g_cfg.round_secs == 30 ? 0 : g_cfg.round_secs < 0 ? 3 : g_cfg.round_secs >= 90 ? 2 : 1;
        c->rounds = g_cfg.rounds >= 7 ? 2 : g_cfg.rounds == 5 ? 1 : 0;
        c->level = g_cfg.difficulty;
        c->speed = g_cfg.speed < 0 ? 0 : g_cfg.speed > 3 ? 3 : g_cfg.speed;
        c->autosave = g_cfg.autosave;
        c->sfx = vol_to_idx(g_cfg.sfx); c->cd = vol_to_idx(g_cfg.music);
        for (int p = 0; p < 2; p++) { c->tex[p] = g_cfg.det[2 * p] != 0; c->shade[p] = g_cfg.det[2 * p + 1] != 0; c->lod[p] = g_cfg.lod[p]; }
        c->floor = g_cfg.det[4]; c->floordet = g_cfg.det[5]; c->wide = g_cfg.wide;
        for (int p = 0; p < 2; p++) for (int j = 0; j < 6; j++) c->key[p][j] = g_keys[6 * p + j];
        c->pause = g_pause_key; c->boss = g_cfg.boss; c->planetsw = g_cfg.planetsw;
        return;
    }
    if (op == DOSFE_CFG_VOLUME) {
        music_set_volume((float)idx_to_vol(c->cd) / 10.0f);
        sfx_set_volume((float)idx_to_vol(c->sfx) / 10.0f);
        return;
    }
    static const int TIME[4] = { 30, 60, 90, -1 };   /* 0x97080 (0 = végtelen) */
    g_cfg.round_secs = TIME[c->time & 3];
    g_cfg.rounds = 2 * c->rounds + 3;
    g_cfg.difficulty = c->level;
    g_cfg.speed = c->speed;
    g_cfg.autosave = c->autosave;
    g_cfg.sfx = idx_to_vol(c->sfx); g_cfg.music = idx_to_vol(c->cd);
    for (int p = 0; p < 2; p++) { g_cfg.det[2 * p] = c->tex[p]; g_cfg.det[2 * p + 1] = c->shade[p]; g_cfg.lod[p] = c->lod[p]; }
    g_cfg.det[4] = c->floor; g_cfg.det[5] = c->floordet; g_cfg.wide = c->wide;
    for (int p = 0; p < 2; p++) for (int j = 0; j < 6; j++) g_keys[6 * p + j] = c->key[p][j];
    g_pause_key = c->pause; g_cfg.boss = c->boss; g_cfg.planetsw = c->planetsw;
    cfg_apply();
    if (op == DOSFE_CFG_SAVE) cfg_save();
}

/* a menü kért egy meccset */
static void dos_fe_fight(const DosFeFight *ff)
{
    g_endu = 0; g_tour = g_tour_vs = 0; g_debug_fight = 0;
    g_fe_mode = ff->demo ? 0 : (ff->cpu2 ? 1 : 2);
    g_two_players = !ff->cpu1 && !ff->cpu2;
    begin_match(ff->p1, ff->p2, ff->arena, ff->cpu1, ff->cpu2);
    if (ff->level >= 0) g_fight.ai_level = ff->level;
    g_dos_cont = ff->demo ? 0 : ff->cont;
    for (int i = 0; i < 2; i++) g_fight.handicap[i] = ff->hc[i] >= 0 ? ff->hc[i] : g_cfg.hc[i];
    if (getenv("FX_AUTOTEST")) {
        printf("dos match: p1 %d p2 %d arena %d cpu %d%d demo %d\n", ff->p1, ff->p2, ff->arena, ff->cpu1, ff->cpu2, ff->demo);
        fflush(stdout);
    }
}

/* vissza a DOS-os menükbe a meccs eredményével */
static void dos_fe_return(int result)
{
    g_dos_result = result;
    dosfe_wins[0] = g_fight.p[0].wins; dosfe_wins[1] = g_fight.p[1].wins;
    if ((result & 0xff) == DOSFE_RES_P1 || (result & 0xff) == DOSFE_RES_P2)   /* DOS: a győztes meccs után (0x1d623) */
        dosfe_combo_record(g_fight.best_combo);
    g_dcont.on = 0;
    g_fight_paused = 0;
    sprfx_clear();
    set_state(ST_DOSFE);
}

/* ---- DOS: folytatás a meccs után (0x2c680). A harc jelenete fut tovább (a vesztes fekszik), a kamera lassan
 * forog vagy távolodik (öt változat), fölötte a CONTINUE felirat és a visszaszámlálás (14 mp, CD 29-es sáv).
 * A vesztes ütés gombja: folytatás; a rúgás gyorsítja a számlálót; Esc vagy a lejárat: nincs folytatás. ---- */
static void dcont_start(int loser)
{
    memset(&g_dcont, 0, sizeof g_dcont);
    g_dcont.on = 1; g_dcont.player = loser;
    g_dcont.left = (double)0xfeccca / 1193180.0;
    g_dcont.variant = rand() % 5;
    /* 0x2a77f: ha a vesztes a 97-es (0x61, RO DEADNESS: ringből kiesett) mozdulatban van, a kamera a 0x41-es (a 0x9a1d7 számláló 0-nál)
     * vagy a 0x40-es nézet a 0x99c07 táblából; egyébként a kamerabájt 0x80 bitje (0 = automatikus nézet) */
    if (g_dos && g_fight.p[loser].move == 0x61) {
        g_cm_who = loser; g_cm_preset = 0x41;
        cam_set_preset(1000 + 0x41, -1, 2);
    }
    music_play(0x1d);
    if (getenv("FX_AUTOTEST")) { printf("dos continue: player %d\n", loser + 1); fflush(stdout); }
}

static void dcont_finish(int yes)
{
    int res = g_fight.winner == 0 ? DOSFE_RES_P1 : DOSFE_RES_P2;
    g_dcont.on = 0;
    music_stop();
    g_yaw_ofs = 0; g_dist = 3.6f;
    if (getenv("FX_AUTOTEST")) { printf("dos continue: %s\n", yes ? "yes" : "no"); fflush(stdout); }
    dos_fe_return(res | (yes ? DOSFE_RES_CONT : 0));
}

static void dcont_tick(void)                    /* egy játéklépés (0x982f6 = 1) */
{
    int v = g_dcont.variant;                    /* 0x99b11 rotn (fok), 0x99b19 dist; állandók: 0x915d8.. */
    if (g_dos && g_cm_preset == 0x41) {         /* a beállított nézet (dcont_start) célja csúszik, pontosan mint az eredetiben (0x99b11 / 0x99b19) */
        if (v == 0 || v == 3) g_cm_ty -= 0.1f;
        if (v == 1 || v == 4) g_cm_ty += 0.1f;
        if (v >= 2) g_cm_td += 0.01f;
    } else {
        if (v == 0 || v == 3) g_yaw_ofs -= 0.1f / 57.29578f;
        if (v == 1 || v == 4) g_yaw_ofs += 0.1f / 57.29578f;
        if (v >= 2) g_dist += 0.01f;            /* a port kamerájának nagyításán át (közelítés, ha nincs beállított nézet) */
    }
    g_fight.p[0].in = g_fight.p[1].in = 0;
    fight_tick(&g_fight);
    for (int s = 0; s < g_fight.nsnd; s++) sfx_play(g_fight.snd[s].bank, g_fight.snd[s].index);
    g_fight.nsnd = 0;
    camera_step(0);
    fx_tick();
    g_dcont.left -= tick_secs();
    g_dcont.kick -= tick_secs();
    unsigned in = dos_menu_input(g_dcont.player);
    const char *t = getenv("FX_DOSCONT");       /* teszt: "y" = 1 mp után folytat, "n" = azonnal nem */
    if (t && *t == 'y' && g_dcont.left < 13.0) in |= IN_PUNCH;
    if (t && *t == 'n') g_dcont.left = -2;
    if ((int)g_dcont.left < 0) { dcont_finish(0); return; }     /* a 00 után még egy másodperc */
    if (in & IN_PUNCH) { dcont_finish(1); return; }
    if ((in & IN_KICK) && g_dcont.kick <= 0) { g_dcont.left -= (double)0x48ccc / 1193180.0; g_dcont.kick = (double)0x24666 / 1193180.0; }
}

static void after_match(void)
{
    if (g_dos_fe) {
        int w = g_fight.winner, l = w ^ 1;
        if (w >= 0 && (g_dos_cont >> l & 1)) { dcont_start(l); return; }
        dos_fe_return(w == 0 ? DOSFE_RES_P1 : DOSFE_RES_P2);
        return;
    }
    if (g_debug_fight) {                            /* command line fight: keep going */
        g_fight.p[0].wins = g_fight.p[1].wins = 0; g_round = 1;
        fight_reset(&g_fight); floor_anim_reset(&g_arena); sprfx_clear(); g_yaw_ofs = 0; camera_step(1);
        return;
    }
    if (g_endu && g_fight.winner >= 0) {          /* status 5/6 "WINS endurance" (0x413e24, data 0x41970d) */
        int w = g_fight.winner, l = w ^ 1;
        g_endu = 0;
        g_vm.G[59] = g_f[w].id << 16; g_vm.G[60] = g_f[l].id << 16;   /* winner's / loser's fighter */
        g_vm.G[61] = w << 16; g_vm.G[62] = l << 16;                   /* their sides: 1P / 2P labels */
        fe_enter_entry(7);                           /* WINNER / LOSER screen */
        return;
    }
    g_endu = 0;
    if (g_tour) { tour_result(g_fight.winner); return; }
    if (g_fe_mode == 2) {                            /* 2P: champion streak (0x40179e), then the continue screen */
        int w = g_fight.winner, l = w ^ 1;
        if (w == g_champ_side) g_champ_streak++; else { g_champ_side = w; g_champ_streak = 1; }
        if (w >= 0 && !g_fight.p[l].cpu) { cont_start(l); return; }
        g_champ_keep = 1; fe_enter_entry(4);         /* no human loser (tests): straight to the 2P select */
        return;
    }
    if (g_fe_mode == 1 && g_fight.winner == 1 && !g_fight.p[0].cpu) { cont_start(0); return; }   /* 1P lost */
    if (g_fe_mode == 1 && g_fight.winner == 0 && ++g_ladder_pos < g_nladder) { start_vs_fight(); return; }
    if (g_fe_mode == 1 && g_fight.winner == 0) {   /* "1 Player HAS BEATEN AI" (0x413ea7) */
        int secs = (int)g_ladder_time;
        if (getenv("FX_AUTOTEST")) { printf("ladder beaten: fighter %d time %d:%02d" "%s", g_f[0].id, secs / 60, secs % 60, "\n"); fflush(stdout); }
        g_vm.G[62] = (g_f[0].id == 12 ? 1 : g_f[0].id) << 16;   /* the winner's fighter (the hidden Jerzan has no
                                                  * portrait in the table: he is entered as Magnon) */
        g_vm.G[61] = time_digits(secs);          /* time taken, digits M M S S (0x41b0c5) */
        static const char *const WIN[1] = { "win" };   /* 0x413f2d */
        play_videos(WIN, 1, after_win_video);
        return;
    }
    fe_enter();                                     /* back to the 3D front end */
}

/* called once per FIGHT_HZ tick while fighting */
static void camera_step(int snap);

/* the loser of an endurance bout brings his next fighter (FUN_00419219 loop) */
static void endurance_next(void)
{
    int win = g_fight.winner, lose = win ^ 1;
    if (++g_endu_pos[lose] >= g_endu_n[lose]) { g_match_over_t = 3 * FIGHT_HZ; return; }   /* team out */
    if (getenv("FX_AUTOTEST")) { printf("endurance: side %d lost, next %d/%d, winner health %d\n", lose, g_endu_pos[lose] + 1, g_endu_n[lose], g_fight.p[win].health); fflush(stdout); }
    int keep = g_fight.p[win].health;
    int id = g_endu_id[lose][g_endu_pos[lose]];
    if (lose == 0) g_f[0].id = 0;                   /* fighter_load: no mirror costume for player 1 */
    fighter_load(&g_f[lose], id, g_arena.pal);
    g_fight.p[lose].cpu = !g_endu_human[lose][g_endu_pos[lose]] || (lose == 0 && getenv("FX_AUTOTEST"));
    g_tele = 1 << lose;
    restart_fight();                                 /* new bout: both back to the start */
    g_fight.p[win].health = keep;                    /* 0x4cb480: only the loser's health is reset */
    for (int i = 0; i < 2; i++) g_fight.p[i].wins = g_endu_n[i] - 1 - g_endu_pos[i];
    g_round++;
    if (g_endu_pos[0] == g_endu_n[0] - 1 || g_endu_pos[1] == g_endu_n[1] - 1) sfx_play(0, 11);   /* "last fighter" */
    g_yaw_ofs = 0; camera_step(1);
}

/* port extension: a challenger joins a running 1P ladder. FIGHT.EXE has the unfinished hook for it (match result
 * 12 -> status 12, "OTHER Player joining in on 1P game : GOTO 2P selection", 0x41afe4 / 0x413f69), but the match
 * never returns 12. Here player 2's PUNCH key (or START on the second pad) ends the ladder and opens the 2P
 * selection (entry 4, as after status 22) for a new 2P session. Option: challenger (options.cfg). */
static int challenger_ok(void)
{
    if (g_dos) return 0;                         /* a DOS-os portban nincs 3D-s menü, ahova a kihívó léphetne */
    return g_cfg.challenger && g_state == ST_FIGHT && g_fe_mode == 1 && !g_tour && !g_endu && !g_cont.on &&
           g_fight.p[1].cpu && (!g_fight.p[0].cpu || getenv("FX_AUTOTEST")) && g_match_over_t == 0;
}

static void challenger_join(void)
{
    if (getenv("FX_AUTOTEST")) { printf("challenger joins: ladder %d fighter %d", g_ladder_pos, g_f[0].id); puts(""); fflush(stdout); }
    g_lad_resume = 0; g_champ_keep = 0;             /* the ladder is over, a new 2P session starts */
    g_vm.G[67] = 0;
    fe_enter_entry(4);                               /* the 2P selection */
}

static void match_tick(void)
{
    if (!g_fight_paused) floor_anim_tick(&g_arena);
    {   /* tests: FX_CHALLENGE=<s> joins after s seconds of ladder fight time */
        const char *e = getenv("FX_CHALLENGE");
        if (e && challenger_ok() && g_ladder_time >= atof(e)) { challenger_join(); return; }
    }
    if (g_fight.winner < 0 && g_fight.round_age >= g_fight.start_delay && !g_fight_paused) g_ladder_time += tick_secs();   /* 0x445989 */
    if (g_match_over_t > 0) { if (--g_match_over_t == 0) after_match(); return; }
    if (g_endu && g_fight.winner >= 0 && g_fight.over_timer <= 0) { endurance_next(); return; }
    if (g_fight.winner >= 0 && g_fight.over_timer <= 0) {
        int need = g_fe_mode == 0 ? 1 : g_cfg.rounds / 2 + 1;   /* attract demo: one round */
        if (g_fight.p[0].wins >= need || g_fight.p[1].wins >= need) g_match_over_t = 3 * FIGHT_HZ;
        else { g_round++; fight_reset(&g_fight); floor_anim_reset(&g_arena); sprfx_clear(); g_yaw_ofs = 0; camera_step(1); }
    }
}

static int random_fighter(void)
{
    int ids[12], n = 0;
    for (int id = 1; id <= 11; id++) if (fighter_exists(id)) ids[n++] = id;
    return n ? ids[rand() % n] : 1;
}

/* ---- 3D front end test (docs/FRONTEND.md, step 4): the strat VM runs FX_FE_TICKS ticks
 * (default 60) with the input script FX_FE_INPUT ("tick:KEY ..." with KEY = P1UP, P1DOWN,
 * P1LEFT, P1RIGHT, P1PUNCH, P1KICK, the same with P2, ESC, RAW<hex DirectInput code>; each press
 * lasts 3 ticks), then one frame is drawn ---- */
static unsigned g_script_bits[2];               /* the menu input bits the test script set this tick */
static void fe_script_input(FeVm *vm, const char *script, int tick)
{
    unsigned bits[2] = { 0, 0 }; int esc = 0;
    for (const char *p = script; p && *p; ) {
        while (*p == ' ') p++;
        int t = atoi(p);
        const char *c = strchr(p, ':');
        if (!c) break;
        c++;
        size_t len = strcspn(c, " ");
        if (tick >= t && tick < t + 3) {
            static const struct { const char *k; unsigned b; } K[] = {
                { "UP", IN_UP }, { "DOWN", IN_DOWN }, { "LEFT", IN_BACK }, { "RIGHT", IN_FWD },
                { "PUNCH", IN_PUNCH }, { "KICK", IN_KICK } };
            int pl = len > 2 && c[0] == 'P' && (c[1] == '1' || c[1] == '2') ? c[1] - '1' : -1;
            for (size_t k = 0; pl >= 0 && k < sizeof K / sizeof K[0]; k++)
                if (len == strlen(K[k].k) + 2 && !strncmp(c + 2, K[k].k, len - 2)) bits[pl] |= K[k].b;
            if (len == 3 && !strncmp(c, "ESC", 3)) esc = 1;
            if (len > 3 && !strncmp(c, "RAW", 3)) fe_vm_key_raw(vm, (int)strtol(c + 3, NULL, 16), 1);
        }
        if (tick == t + 3 && len > 3 && !strncmp(c, "RAW", 3)) fe_vm_key_raw(vm, (int)strtol(c + 3, NULL, 16), 0);
        p = c + len;
    }
    fe_vm_set_input(vm, 0, bits[0]);
    fe_vm_set_input(vm, 1, bits[1]);
    fe_vm_key_esc(vm, esc);
    g_script_bits[0] = bits[0]; g_script_bits[1] = bits[1];
}

static int fe3d_shot(const char *path, SDL_Window *win)
{
    static FeAssets fe;
    static FeScene sc;
    char exe[1100];
    snprintf(exe, sizeof exe, "%sFIGHT.EXE", g_pac_dir);
    const char *err = NULL;
    if (!fe_assets_load(&fe, &g_pac, exe, &err)) { fprintf(stderr, "3D front end: %s\n", err); return 1; }
    fe_gl_init(&fe);
    static FeVm vm;
    if (!fe_vm_init(&vm, &fe)) { fprintf(stderr, "3D front end: VM init failed\n"); return 1; }
    vm.sys = fe_sys;
    hs_load();
    hs_to_opt(&vm);
    if (getenv("FX_FE_ENTRY")) {                /* testing: FX_FE_G="59=60000,60=40000" (hex), entry mode */
        for (const char *p = getenv("FX_FE_G"); p && *p; ) {
            char *e; int g = (int)strtol(p, &e, 10);
            if (*e != '=') break;
            uint32_t v = (uint32_t)strtoul(e + 1, &e, 16);
            if (g >= 0 && g < FEVM_NG) vm.G[g] = (int32_t)v;
            p = *e == ',' ? e + 1 : e;
        }
        fe_vm_restart(&vm, atoi(getenv("FX_FE_ENTRY")));
    }
    const char *ticks = getenv("FX_FE_TICKS"), *input = getenv("FX_FE_INPUT");
    int n = ticks ? atoi(ticks) : 60;
    for (int t = 0; t < n && vm.mode < 0; t++) { fe_script_input(&vm, input, t); fe_vm_tick(&vm); }
    fe_vm_scene_lerp(&vm, &sc, getenv("FX_FE_ALPHA") ? (float)atof(getenv("FX_FE_ALPHA")) : 1.0f);
    int w, h;
    SDL_GL_GetDrawableSize(win, &w, &h);
    fe_gl_render(&fe, &sc, w, h);
    uint8_t *px = malloc((size_t)w * h * 3);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--) fwrite(px + (size_t)y * w * 3, 1, (size_t)w * 3, f);
    fclose(f);
    free(px);
    fe_gl_free();
    fe_assets_free(&fe);
    return 0;
}

/* ==================================================================
 * 3D front end (docs/FRONTEND.md, step 5): the original menu scripts run in the strat VM;
 * the port feeds the input, plays the sounds and music, keeps the options in sync and starts
 * the match the scripts ask for (op 0xD7).
 * ================================================================== */
#define FE_TICK (1.0 / 15.0)                    /* the scripts run at 15 Hz */
static uint8_t  g_fe_latch[SDL_NUM_SCANCODES];  /* keys pressed since the last VM tick */
static unsigned g_fe_bits[2], g_fe_prev[2];     /* menu input this / last tick */
static int      g_jerzan[2];                    /* secret: this player confirmed with KICK held */
static int      g_fe_ticks;                     /* ticks since fe_enter (FX_FE_INPUT test scripts) */

/* SDL scan code -> DirectInput (PC set 1) scan code, as stored in fight.prf and read by op 0xE4 */
static int di_scan(SDL_Scancode s)
{
    static uint8_t t[SDL_NUM_SCANCODES];
    static int init;
    if (!init) {
        static const char *rows[3] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
        static const uint8_t base[3] = { 0x10, 0x1e, 0x2c };
        for (int r = 0; r < 3; r++)
            for (int k = 0; rows[r][k]; k++) t[SDL_SCANCODE_A + (rows[r][k] - 'a')] = (uint8_t)(base[r] + k);
        for (int k = 0; k < 9; k++) t[SDL_SCANCODE_1 + k] = (uint8_t)(2 + k);
        t[SDL_SCANCODE_0] = 0x0b;
        for (int k = 0; k < 10; k++) t[SDL_SCANCODE_F1 + k] = (uint8_t)(0x3b + k);
        static const struct { SDL_Scancode s; uint8_t d; } x[] = {
            { SDL_SCANCODE_ESCAPE, 0x01 }, { SDL_SCANCODE_MINUS, 0x0c }, { SDL_SCANCODE_EQUALS, 0x0d },
            { SDL_SCANCODE_BACKSPACE, 0x0e }, { SDL_SCANCODE_TAB, 0x0f }, { SDL_SCANCODE_LEFTBRACKET, 0x1a },
            { SDL_SCANCODE_RIGHTBRACKET, 0x1b }, { SDL_SCANCODE_RETURN, 0x1c }, { SDL_SCANCODE_LCTRL, 0x1d },
            { SDL_SCANCODE_SEMICOLON, 0x27 }, { SDL_SCANCODE_APOSTROPHE, 0x28 }, { SDL_SCANCODE_GRAVE, 0x29 },
            { SDL_SCANCODE_LSHIFT, 0x2a }, { SDL_SCANCODE_BACKSLASH, 0x2b }, { SDL_SCANCODE_COMMA, 0x33 },
            { SDL_SCANCODE_PERIOD, 0x34 }, { SDL_SCANCODE_SLASH, 0x35 }, { SDL_SCANCODE_RSHIFT, 0x36 },
            { SDL_SCANCODE_KP_MULTIPLY, 0x37 }, { SDL_SCANCODE_LALT, 0x38 }, { SDL_SCANCODE_SPACE, 0x39 },
            { SDL_SCANCODE_CAPSLOCK, 0x3a }, { SDL_SCANCODE_KP_7, 0x47 }, { SDL_SCANCODE_KP_8, 0x48 },
            { SDL_SCANCODE_KP_9, 0x49 }, { SDL_SCANCODE_KP_MINUS, 0x4a }, { SDL_SCANCODE_KP_4, 0x4b },
            { SDL_SCANCODE_KP_5, 0x4c }, { SDL_SCANCODE_KP_6, 0x4d }, { SDL_SCANCODE_KP_PLUS, 0x4e },
            { SDL_SCANCODE_KP_1, 0x4f }, { SDL_SCANCODE_KP_2, 0x50 }, { SDL_SCANCODE_KP_3, 0x51 },
            { SDL_SCANCODE_KP_0, 0x52 }, { SDL_SCANCODE_KP_PERIOD, 0x53 }, { SDL_SCANCODE_F11, 0x57 },
            { SDL_SCANCODE_F12, 0x58 }, { SDL_SCANCODE_KP_ENTER, 0x9c }, { SDL_SCANCODE_RCTRL, 0x9d },
            { SDL_SCANCODE_KP_DIVIDE, 0xb5 }, { SDL_SCANCODE_RALT, 0xb8 }, { SDL_SCANCODE_HOME, 0xc7 },
            { SDL_SCANCODE_UP, 0xc8 }, { SDL_SCANCODE_PAGEUP, 0xc9 }, { SDL_SCANCODE_LEFT, 0xcb },
            { SDL_SCANCODE_RIGHT, 0xcd }, { SDL_SCANCODE_END, 0xcf }, { SDL_SCANCODE_DOWN, 0xd0 },
            { SDL_SCANCODE_PAGEDOWN, 0xd1 }, { SDL_SCANCODE_INSERT, 0xd2 }, { SDL_SCANCODE_DELETE, 0xd3 } };
        for (size_t k = 0; k < sizeof x / sizeof x[0]; k++) t[x[k].s] = x[k].d;
        init = 1;
    }
    return (unsigned)s < SDL_NUM_SCANCODES ? t[s] : 0;
}

/* options: the port keeps options.cfg; the scripts see the same values in the config block
 * (volumes 1..8 there, 0..10 in the port; round time 30/60/90/none; rounds to win 1..3) */
static int vol_to_fe(int v) { int r = (v * 8 + 5) / 10; return r < 1 ? 1 : r > 8 ? 8 : r; }
static int vol_from_fe(int v) { if (v < 1) v = 1; if (v > 8) v = 8; return (v * 10 + 4) / 8; }
static int vol_sync(int port, int fe) { return vol_to_fe(port) == fe ? port : vol_from_fe(fe); }   /* no drift */

static void port_to_fecfg(void)
{
    uint8_t *c = g_vm.cfg;
    c[FECFG_DIFF] = (uint8_t)g_cfg.difficulty;
    c[FECFG_HC] = (uint8_t)g_cfg.hc[0]; c[FECFG_HC + 1] = (uint8_t)g_cfg.hc[1];
    c[FECFG_SPEED] = (uint8_t)g_cfg.speed;
    for (int i = 0; i < 7; i++) c[FECFG_DET + i] = (uint8_t)g_cfg.det[i];
    c[0x26] = (uint8_t)(g_cfg.quick_cont != 0);   /* QUICK CONTINUE (kwikcon, G55) */
    int rt = g_cfg.round_secs > 90 ? 90 : g_cfg.round_secs;          /* 99 s: not in the original */
    c[FECFG_RTIME] = (uint8_t)(rt & 0xff); c[FECFG_RTIME + 1] = (uint8_t)((rt >> 8) & 0xff);
    c[FECFG_ROUNDS] = (uint8_t)((g_cfg.rounds + 1) / 2);
    c[FECFG_SVOL] = (uint8_t)vol_to_fe(g_cfg.sfx);
    c[FECFG_CDVOL] = (uint8_t)vol_to_fe(g_cfg.music);
    memcpy(c + FECFG_KEYS, g_keys, sizeof g_keys);
}

static void fecfg_to_port(void)
{
    const uint8_t *c = g_vm.cfg;
    g_cfg.difficulty = c[FECFG_DIFF] > 7 ? 7 : c[FECFG_DIFF];
    for (int i = 0; i < 2; i++) g_cfg.hc[i] = c[FECFG_HC + i] > 7 ? 3 : c[FECFG_HC + i];
    g_cfg.speed = c[FECFG_SPEED] < 1 ? 1 : c[FECFG_SPEED] > 3 ? 3 : c[FECFG_SPEED];
    for (int i = 0; i < 7; i++) g_cfg.det[i] = c[FECFG_DET + i] > 2 ? 1 : c[FECFG_DET + i];
    g_cfg.quick_cont = c[0x26] != 0;
    int rt = (int16_t)(c[FECFG_RTIME] | c[FECFG_RTIME + 1] << 8);
    g_cfg.round_secs = rt < 0 ? -1 : (rt == 30 || rt == 90) ? rt : 60;
    int r = c[FECFG_ROUNDS];
    g_cfg.rounds = r <= 1 ? 1 : r == 2 ? 3 : 5;
    g_cfg.sfx = vol_sync(g_cfg.sfx, c[FECFG_SVOL]);
    g_cfg.music = vol_sync(g_cfg.music, c[FECFG_CDVOL]);
    for (int i = 0; i < 12; i++) if (sdl_scan(c[FECFG_KEYS + i])) g_keys[i] = c[FECFG_KEYS + i];
}

/* ---- high score table (hiscores.dat, 0x4a7b40): 10 x { 3 letters, fighter, time } ----
 * the time is in DOS timer ticks (18.2 Hz) as 16.16; the scripts see the table in OPT[0..19]
 * (FUN_0043b513: OPT[i] = letters - 'A' in the top three bytes, fighter in the low one,
 * OPT[10 + i] = the time as the digits M M S S, one per byte) and write it back by op DE */
static uint8_t g_hs[80] = {
    0x53,0x49,0x4d,0x06, 0x84,0xff,0x13,0x2c,  0x43,0x4c,0x56,0x07, 0x71,0xff,0xd4,0x32,
    0x44,0x49,0x47,0x08, 0xd3,0x65,0x65,0x34,  0x44,0x41,0x4e,0x03, 0x39,0xcc,0x89,0x34,
    0x50,0x48,0x4c,0x01, 0x01,0x99,0x3e,0x36,  0x48,0x55,0x4e,0x09, 0xca,0x65,0x98,0x37,
    0x4f,0x57,0x4e,0x02, 0x93,0x32,0xf2,0x38,  0x53,0x55,0x45,0x04, 0xbf,0x65,0x81,0x3b,
    0x5a,0x48,0x52,0x05, 0x86,0x32,0x91,0x3d,  0x4a,0x41,0x53,0x01, 0xac,0x65,0x42,0x42,
};

static void hs_path(char *out, size_t n) { pref_file(out, n, "hiscores.dat"); }

static void hs_load(void)
{
    char p[1100]; hs_path(p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return;
    uint8_t b[80];
    if (fread(b, 1, sizeof b, f) == sizeof b) memcpy(g_hs, b, sizeof b);
    fclose(f);
}

static void hs_save(void)
{
    char p[1100]; hs_path(p, sizeof p);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fwrite(g_hs, 1, sizeof g_hs, f);
    fclose(f);
}

/* minutes and seconds as digits M M S S (FUN_0043b45e / FUN_0043b7c3) */
static int32_t time_digits(int secs)
{
    int m = secs / 60, sec = secs % 60;
    if (m > 99) m = 99;
    return (int32_t)((m / 10) << 24 | (m % 10) << 16 | (sec / 10) << 8 | sec % 10);
}

static void hs_to_opt(FeVm *vm)
{
    for (int i = 0; i < 10; i++) {
        const uint8_t *e = g_hs + 8 * i;
        uint32_t t = (uint32_t)(e[4] | e[5] << 8 | e[6] << 16 | e[7] << 24);
        vm->OPT[i] = (int32_t)((uint32_t)(e[0] - 'A') << 24 | (uint32_t)(e[1] - 'A') << 16 | (uint32_t)(e[2] - 'A') << 8 | e[3]);
        int m = (int)(t / 0x443fff4u), sec = (int)((t - (uint32_t)m * 0x443fff4u) / 0x123333u);
        vm->OPT[10 + i] = time_digits((m > 99 ? 99 : m) * 60 + (sec > 59 ? 59 : sec));
    }
    for (int i = 0; i < 11; i++) vm->OPT[20 + i] = 2;   /* FUN_0043b77b: 0x4a1d48 (fight.prf), always 2 */
}

static void opt_to_hs(const FeVm *vm)                   /* FUN_0043b5f0 (op DE) */
{
    for (int i = 0; i < 10; i++) {
        uint8_t *e = g_hs + 8 * i;
        uint32_t o = (uint32_t)vm->OPT[i], d = (uint32_t)vm->OPT[10 + i];
        e[0] = (uint8_t)((o >> 24) + 'A'); e[1] = (uint8_t)((o >> 16) + 'A'); e[2] = (uint8_t)((o >> 8) + 'A'); e[3] = (uint8_t)o;
        uint32_t m = (d >> 24 & 0xff) * 10 + (d >> 16 & 0xff), sec = (d >> 8 & 0xff) * 10 + (d & 0xff);
        uint32_t t = m * 0x443fff4u + sec * 0x123333u;
        e[4] = (uint8_t)t; e[5] = (uint8_t)(t >> 8); e[6] = (uint8_t)(t >> 16); e[7] = (uint8_t)(t >> 24);
    }
}

/* system ops of the scripts (see FeVmSysFn). Like the original, the options are saved only
 * by the SAVE item and read back by LOAD; the volumes follow the sliders live. */
static void fe_sys(FeVm *vm, int op, void *user)
{
    (void)user;
    switch (op) {
    case 0xd8: cfg_load(); cfg_apply(); port_to_fecfg(); fe_vm_cfg_to_g(vm); break;   /* LOAD */
    case 0xd9: case 0xdd: fecfg_to_port(); cfg_apply(); cfg_save(); break;           /* SAVE */
    case 0xdf: g_cfg.sfx = vol_sync(g_cfg.sfx, vm->cfg[FECFG_SVOL]); sfx_set_volume((float)g_cfg.sfx / 10.0f); break;
    case 0xe0: g_cfg.music = vol_sync(g_cfg.music, vm->cfg[FECFG_CDVOL]); music_set_volume((float)g_cfg.music / 10.0f); break;
    case 0xde: opt_to_hs(vm); hs_save(); break;                                      /* high scores */
    case 0xec: g_cfg.speed = vm->cfg[FECFG_SPEED] < 1 ? 1 : vm->cfg[FECFG_SPEED] > 3 ? 3 : vm->cfg[FECFG_SPEED];
               g_fight.tick_pit = speed_pit(g_cfg.speed); break;                     /* game speed (0x40bee3) */
    default: break;
    }
}

static int fe_load(void)
{
    char exe[1100];
    snprintf(exe, sizeof exe, "%sFIGHT.EXE", g_pac_dir);
    const char *err = "VM init failed";
    if (!fe_assets_load(&g_fe, &g_pac, exe, &err) || !fe_vm_init(&g_vm, &g_fe)) {
        fprintf(stderr, "3D front end unavailable (%s)\n", err);
        return 0;
    }
    g_vm.sys = fe_sys;
    hs_load();
    hs_to_opt(&g_vm);
    fe_gl_init(&g_fe);
    return 1;
}

/* back to the 3D front end; entry type (G58): 0 main menu, 2 the 1P ladder was beaten */
static void fe_enter_entry(int entry)
{
    if (!g_fe_ok) {                              /* nincs 3D-s menü (DOS): a beállítatlan VM újraindítása végtelen ciklus lenne */
        if (g_dos_fe) dos_fe_return(DOSFE_RES_ABORT);
        return;
    }
    g_fe_mode = -1; g_endu = 0; g_tour = g_tour_vs = 0; g_game = 1; g_debug_fight = 0; g_fight_paused = 0;
    port_to_fecfg();
    if (g_cont.on) { g_cont.on = 0; music_set_volume((float)g_cfg.music / 10.0f); }
    hs_to_opt(&g_vm);                            /* 0x413cf9: on every return */
    if (getenv("FX_AUTOTEST")) { printf("fe3d entry %d G59 %x G60 %x G61 %x G62 %x", entry, (unsigned)g_vm.G[59], (unsigned)g_vm.G[60], (unsigned)g_vm.G[61], (unsigned)g_vm.G[62]); puts(""); fflush(stdout); }
    fe_vm_restart(&g_vm, entry);
    memset(g_fe_latch, 0, sizeof g_fe_latch);
    g_jerzan[0] = g_jerzan[1] = 0;
    g_fe_ticks = 0;
    set_state(ST_FE3D);
}

static void fe_enter(void) { fe_enter_entry(0); }

/* ---- tournament (FUN_00431676) ---- */
static const int8_t TN_NEXT[20] = { -1, 0, 1, 2, 5, 3, 7, 4, 9, 10, 11, 6, -1, -1, -1, -1, -1, -1, -1, -1 };
static const int8_t TN_A[20] = { 4, 4, 6, 6, 8, 10, 8, 10, 12, 14, 16, 18 }, TN_B[20] = { 5, 5, 7, 7, 9, 11, 9, 11, 13, 15, 17, 19 };
static const uint8_t TN_WIN[20] = { 1, 0, 1, 0, 1, 1, 0, 0, 1, 1, 1, 1 };   /* 0x80: winners node, else losers */

static int *tn_field(int node, int child_b)
{
    int c = child_b ? TN_B[node] : TN_A[node];
    return TN_WIN[node] ? &g_tn_win[c] : &g_tn_lose[c];
}

static void tour_fight(void)
{
    int a = g_tour_a, b = g_tour_b;
    g_two_players = g_tour_h[a] && g_tour_h[b];
    begin_match(g_tour_f[a], g_tour_f[b], g_tour_f[b] <= 11 ? g_tour_f[b] : 1, !g_tour_h[a], !g_tour_h[b]);   /* arena: P2's */
}

/* the next match of the bracket: skip nodes with an empty side, put a human on the P1 side */
static void tour_play(void)
{
    int nd = g_tour_node;
    while (nd >= 0 && (*tn_field(nd, 0) < 0 || *tn_field(nd, 1) < 0)) nd = TN_NEXT[nd];
    g_tour_node = nd;
    if (nd < 0) return;
    int *fa = tn_field(nd, 0), *fb = tn_field(nd, 1);
    if (!g_tour_h[*fa] && g_tour_h[*fb]) { int t = *fa; *fa = *fb; *fb = t; }
    g_tour_a = *fa; g_tour_b = *fb;
    if (getenv("FX_AUTOTEST")) { printf("tournament: node %d: entrant %d (f%d%s) vs %d (f%d%s)\n", nd, g_tour_a, g_tour_f[g_tour_a], g_tour_h[g_tour_a] ? " human" : "", g_tour_b, g_tour_f[g_tour_b], g_tour_h[g_tour_b] ? " human" : ""); fflush(stdout); }
    if (g_tour_first) { g_tour_first = 0; tour_fight(); return; }   /* the menu already showed the first pair */
    /* VS screen of the front end (0x433900): entry mode 1, G59/G60 fighters, G63 labels (8 = cpu) */
    g_vm.G[59] = g_tour_f[g_tour_a] << 16;
    g_vm.G[60] = g_tour_f[g_tour_b] << 16;
    g_vm.G[63] = (int32_t)(((uint32_t)(g_tour_h[g_tour_a] ? g_tour_a : 8) << 24) | ((uint32_t)(g_tour_h[g_tour_b] ? g_tour_b : 8) << 16));
    port_to_fecfg();
    fe_vm_restart(&g_vm, 1);
    memset(g_fe_latch, 0, sizeof g_fe_latch);
    g_fe_ticks = 0;
    g_tour_vs = 1;
    set_state(ST_FE3D);
}

/* a match is over: winners / losers go up the bracket; after the final the standings */
static void tour_result(int winner_side)
{
    int nd = g_tour_node, w = winner_side ? 1 : 0;
    g_tn_win[nd] = *tn_field(nd, w);
    g_tn_lose[nd] = *tn_field(nd, !w);
    g_tour_node = TN_NEXT[nd];
    tour_play();
    if (g_tour_node >= 0) return;
    /* standings (0x43125c): places 1..8 = final, 3rd, 5th, 7th place nodes; G58 = 6 shows them */
    uint32_t ent[2] = { 0, 0 }, fig[2] = { 0, 0 };
    for (int p = 0; p < 8; p++) {
        int e = (p & 1) ? g_tn_lose[p / 2] : g_tn_win[p / 2];
        uint32_t en = e < 0 ? 0xff : g_tour_h[e] ? (uint32_t)e : 8, fi = e < 0 ? 0 : (uint32_t)g_tour_f[e];
        ent[p / 4] |= en << (24 - 8 * (p % 4));
        fig[p / 4] |= fi << (24 - 8 * (p % 4));
    }
    if (getenv("FX_AUTOTEST")) { printf("tournament over: places %08x %08x fighters %08x %08x\n", ent[0], ent[1], fig[0], fig[1]); fflush(stdout); }
    g_tour = 0;
    g_fe_mode = -1; g_game = 1;
    port_to_fecfg();
    g_vm.G[59] = (int32_t)fig[0]; g_vm.G[60] = (int32_t)fig[1];   /* raw bytes, not 16.16 */
    g_vm.G[64] = (int32_t)ent[0]; g_vm.G[65] = (int32_t)ent[1];
    fe_vm_restart(&g_vm, 6);
    memset(g_fe_latch, 0, sizeof g_fe_latch);
    g_fe_ticks = 0;
    set_state(ST_FE3D);
}

/* match asked for by START_GAME: 0 demo, 1 one player ladder, 2 two players,
 * 3 endurance / 4 tournament */
static void fe_start_match(int m)
{
    int p1 = g_vm.p1, p2 = g_vm.p2, ar = g_vm.arena;
    fe_vm_g_to_cfg(&g_vm);                       /* the options as set in the menu, saved or not */
    if (m == 2) {                                /* 2 players: the handicaps of START_GAME (0x40bce7) */
        g_vm.cfg[FECFG_HC] = (uint8_t)(g_vm.hc1 - 1); g_vm.cfg[FECFG_HC + 1] = (uint8_t)(g_vm.hc2 - 1);
    }
    fecfg_to_port();
    cfg_apply();
    if (m == 3) {                               /* endurance: 4 slots per side, top byte first */
        for (int sd = 0; sd < 2; sd++) {
            uint32_t v = (uint32_t)(sd ? g_vm.p2 : g_vm.p1);
            g_endu_n[sd] = 0; g_endu_pos[sd] = 0;
            for (int b = 3; b >= 0; b--) {
                int c = (int)(v >> (8 * b)) & 0xff;
                if (!c) continue;
                int id = c & 0xf;                    /* bit 0x20: human controlled (0x4f3264) */
                g_endu_id[sd][g_endu_n[sd]] = fighter_exists(id) ? id : random_fighter();
                g_endu_human[sd][g_endu_n[sd]] = (c & 0x20) != 0;
                g_endu_n[sd]++;
            }
            if (!g_endu_n[sd]) { g_endu_id[sd][0] = random_fighter(); g_endu_human[sd][0] = sd == 0; g_endu_n[sd] = 1; }
        }
        int a1 = g_endu_id[0][0], a2 = g_endu_id[1][0];
        g_fe_mode = 3; g_endu = 1; g_two_players = g_endu_human[1][0];
        begin_match(a1, a2, a2 <= 11 ? a2 : 1, !g_endu_human[0][0], !g_endu_human[1][0]);   /* arena: 0x4a8308 */
        for (int i = 0; i < 2; i++) g_fight.p[i].wins = g_endu_n[i] - 1;
        return;
    }
    if (m == 4) {                               /* tournament: bytes p1>>24, p2>>24, p1>>16, ... (0x431063) */
        uint32_t a = (uint32_t)g_vm.p1, b = (uint32_t)g_vm.p2;
        int n = 0;
        for (int k = 0; k < 8; k++) {
            int c = (int)(((k & 1) ? b : a) >> (24 - 8 * (k / 2))) & 0xff;
            if (!c) break;
            g_tour_f[n] = fighter_exists(c & 0x1f) ? (c & 0x1f) : random_fighter();
            g_tour_h[n] = (c & 0x20) != 0;
            n++;
        }
        if (n == 4 || n == 8) {
            g_tour_n = n; g_tour = 1; g_tour_first = 1; g_fe_mode = 4;
            for (int k = 0; k < 20; k++) g_tn_win[k] = g_tn_lose[k] = -1;
            int nd = n, side = 0;                    /* seeding 0x430dbc: slot order, node 8 (or 4) first */
            for (int i = 0; i < n; i++) {
                g_tn_win[side ? TN_B[nd] : TN_A[nd]] = i;
                if (side) nd = TN_NEXT[nd];
                side ^= 1;
            }
            g_tour_node = n;
            tour_play();
            return;
        }
        p1 = g_vm.G[11] >> 16; m = 1;            /* unexpected count: a one player ladder */
    }
    /* port extension, the hidden fighter: picking Magnon with KICK held while PUNCH confirms gives Jerzan
     * (fighter 12, Magnon's animations; see jerzan_body) in a 1P ladder or a 2P match */
    if ((m == 1 || m == 2) && fighter_exists(12)) {
        if (g_jerzan[0] && p1 == 1) p1 = 12;
        if (m == 2 && g_jerzan[1] && p2 == 1) p2 = 12;
    }
    g_jerzan[0] = g_jerzan[1] = 0;
    if (getenv("FX_AUTOTEST") && (m == 1 || m == 2)) { printf("match: p1 %d p2 %d", p1, p2); puts(""); fflush(stdout); }
    if (!fighter_exists(p1)) p1 = random_fighter();
    if (!fighter_exists(p2) || p2 == p1) p2 = next_fighter(p1, 1);
    g_fe_mode = m;
    if (m == 2) {
        if (!g_champ_keep) { g_champ_side = -1; g_champ_streak = 0; }   /* a new 2P session */
        g_champ_keep = 0;
        g_two_players = 1; g_pick[0] = p1; g_pick[1] = p2;
        g_arena_sel = ar >= 1 && ar <= 11 ? ar : (p2 <= 11 ? p2 : 1);
        start_vs_fight();
    } else if (m == 1) {
        g_two_players = 0; g_pick[0] = p1;
        if (g_lad_resume && g_nladder > 0) {     /* continue (0x41a7e0): same ladder and place; if the new
                                                  * fighter is still to come, the old one takes his slot */
            for (int k = g_ladder_pos; k < g_nladder; k++) if (g_ladder[k] == p1) g_ladder[k] = g_lad_old;
        } else build_ladder(p1);
        g_lad_resume = 0;
        start_vs_fight();
    } else {
        g_two_players = 0;
        begin_match(p1, p2, ar >= 1 && ar <= 11 ? ar : (p2 <= 11 ? p2 : 1), 1, 1);
    }
}

/* one VM tick; returns 0 when the scripts asked to quit */
static int fe_tick(void)
{
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
#define FE_KD(sc) (ks[sc] || g_fe_latch[sc])
    SDL_Scancode (*keys)[6] = g_key_sc;
    int esc = FE_KD(SDL_SCANCODE_ESCAPE) || FE_KD(SDL_SCANCODE_BACKSPACE);
    for (int p = 0; p < 2; p++) {
        unsigned b = 0;
        if (FE_KD(keys[p][0])) b |= IN_BACK;                    /* menus: IN_BACK = left, IN_FWD = right */
        if (FE_KD(keys[p][1])) b |= IN_FWD;
        if (FE_KD(keys[p][2])) b |= IN_UP;
        if (FE_KD(keys[p][3])) b |= IN_DOWN;
        if (FE_KD(keys[p][4])) b |= IN_PUNCH;
        if (FE_KD(keys[p][5])) b |= IN_KICK;
        if (p == 0 && (FE_KD(SDL_SCANCODE_SPACE) || FE_KD(SDL_SCANCODE_RETURN) || FE_KD(SDL_SCANCODE_KP_ENTER))) b |= IN_PUNCH;
        SDL_GameController *gc = g_pad[p];
        if (gc) {
            int ax = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
            int ay = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -20000) b |= IN_BACK;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > 20000) b |= IN_FWD;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -20000) b |= IN_UP;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > 20000) b |= IN_DOWN;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A) || SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_X) ||
                SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START)) b |= IN_PUNCH;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_Y)) b |= IN_KICK;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_B) || SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_BACK)) esc = 1;
        }
        fe_vm_set_input(&g_vm, p, b);
        g_fe_bits[p] = b;
    }
    for (int sc = 1; sc < SDL_NUM_SCANCODES; sc++) {             /* raw keys (redefine screens) */
        int d = di_scan((SDL_Scancode)sc);
        if (d > 1) fe_vm_key_raw(&g_vm, d, FE_KD(sc));
    }
    fe_vm_key_esc(&g_vm, esc);
#undef FE_KD
    if (getenv("FX_FE_INPUT")) {                                 /* testing */
        fe_script_input(&g_vm, getenv("FX_FE_INPUT"), g_fe_ticks);
        g_fe_bits[0] = g_script_bits[0]; g_fe_bits[1] = g_script_bits[1];
    }
    for (int p = 0; p < 2; p++) {                 /* secret Jerzan: PUNCH pressed while KICK is held */
        if ((g_fe_bits[p] & IN_PUNCH) && !(g_fe_prev[p] & IN_PUNCH) && (g_fe_bits[p] & IN_KICK)) g_jerzan[p] = 1;
        g_fe_prev[p] = g_fe_bits[p];
    }
    g_fe_ticks++;
    memset(g_fe_latch, 0, sizeof g_fe_latch);

    fe_vm_tick(&g_vm);
    for (int s; (s = fe_vm_pop_sound(&g_vm)) >= 0; ) sfx_play(0, s);
    if (g_vm.music == 2) music_play(14);                         /* op E9: menu music */
    else if (g_vm.music == -2) music_stop();                     /* op EA, START_GAME */
    g_vm.music = 0;
    if (g_vm.mode < 0) return 1;
    int m = g_vm.mode;
    if (getenv("FX_AUTOTEST")) { printf("fe3d mode %d p1 %d p2 %d arena %d\n", m, g_vm.p1, g_vm.p2, g_vm.arena); fflush(stdout); }
    if (m == 6 && g_tour_vs) {                                   /* tournament VS screen done */
        g_tour_vs = 0;
        tour_fight();
        return 1;
    }
    if (m == 6) return 0;                                        /* Exit */
    if (m >= 7) { fe_vm_restart(&g_vm, m == 7 ? 0 : m); return 1; }
    if (m == 5) { fe_vm_restart(&g_vm, 0); return 1; }           /* network: not available */
    fe_start_match(m);
    return 1;
}

static int screenshot_mode(const char *path, SDL_Window *win)
{
    int w, h;
    SDL_GL_GetDrawableSize(win, &w, &h);
    if (!g_game) update_camera(0, 1);
    render(w, h);
    uint8_t *px = malloc((size_t)w * h * 3);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--) fwrite(px + (size_t)y * w * 3, 1, (size_t)w * 3, f);
    fclose(f);
    free(px);
    return 0;
}

/* ---- őrszem: ha a fő ciklus 3 mp-nél tovább nem lép (fagyás), a beállítások mappájába írja a hang.txt-t
 * (melyik lépésnél állt meg, a játék és a két harcos állapota), hogy a hiba visszakereshető legyen ---- */
static volatile int g_wd_beat, g_wd_on;
static const char *volatile g_wd_stage = "";
static char g_wd_path[1100];

static void wd_dump(const char *why)
{
    FILE *f = fopen(g_wd_path, "a");
    if (!f) return;
    fprintf(f, "%s, lépés: %s; állapot %d, kör %d, dcont %d, szünet %d\n",
            why, g_wd_stage, g_state, g_round, g_dcont.on, g_fight_paused);
    for (int i = 0; i < 2; i++) {
        const Player *p = &g_fight.p[i];
        fprintf(f, "  P%d %s: mozdulat %d (%s) rekord %d képkocka %d mód %d z %.3f s %.3f élet %d cpu %d\n",
                i + 1, g_f[i].fi.name, p->move, player_move_name(p), p->sp, p->frame, p->mode, p->z, p->s, p->health, p->cpu);
    }
    fprintf(f, "  győztes %d, kör ideje %d, kamera %.1f %.1f %.1f\n", g_fight.winner, g_fight.round_age, g_cm_yaw, g_cm_pitch, g_cm_dist);
    fclose(f);
}

static void wd_dump_stack(void) { FILE *f = fopen(g_wd_path, "a"); if (f) { wd_stack_dump(f); fclose(f); } }

static int SDLCALL watchdog_thread(void *arg)
{
    (void)arg;
    int last = -1, still = 0, done = 0;
    for (;;) {
        SDL_Delay(500);
        int b = g_wd_beat;
        if (!g_wd_on || b != last) { last = b; still = 0; done = 0; continue; }
        if (++still < 6 || done) continue;
        done = 1;
        wd_dump("fagyás: a fő ciklus 3 mp óta áll");
        wd_dump_stack();
    }
    return 0;
}

/* a harcmotor elakadása (a program fut, de mindkét harcos 10 mp óta ugyanabban a mozdulatban, rekordban és képkockában áll) */
static void wd_logic_check(void)
{
    static int key[2][3], still, done;
    int same = g_fight.winner < 0 && !g_fight_paused;
    for (int i = 0; i < 2; i++) {
        const Player *p = &g_fight.p[i];
        if (key[i][0] != p->move || key[i][1] != p->sp || key[i][2] != p->frame) same = 0;
        key[i][0] = p->move; key[i][1] = p->sp; key[i][2] = p->frame;
    }
    if (!same) { still = 0; done = 0; return; }
    if (++still >= 10 * FIGHT_HZ && !done) { done = 1; wd_dump("elakadás: mindkét harcos 10 mp óta áll"); }
}

static void watchdog_start(void)
{
#ifdef __ANDROID__
    return;                                     /* a háttérbe tett játék áll: az nem fagyás */
#endif
    pref_file(g_wd_path, sizeof g_wd_path, "hang.txt");
    wd_stack_init();
    g_wd_on = 1;
    SDL_Thread *t = SDL_CreateThread(watchdog_thread, "watchdog", NULL);
    if (t) SDL_DetachThread(t);
}

int main(int argc, char **argv)
{
#ifdef __ANDROID__
    android_args(&argc, argv);
#endif
#ifdef _WIN32
    /* egy program: magában indítva a launcher, aminek a Play gombja --play-jel indítja újra (külön folyamatként) */
    if (argc < 2 || !strcmp(argv[1], "--launcher") || strstr(argv[1], "-template") || !strcmp(argv[1], "--import-texts") || !strcmp(argv[1], "--import"))
        return launcher_main();
#endif
    int export_tex = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--benchmark")) g_bench_on = 1;
        else if (!strcmp(argv[i], "--tune") && i + 1 < argc) { g_bench_on = 1; g_tune_target = atoi(argv[i + 1]); if (g_tune_target < 1) g_tune_target = 60; }
        else if (!strcmp(argv[i], "--export-textures")) export_tex = 1;
    }
    if (!try_open_pac(argc, argv)) {
        fprintf(stderr, "The game's files were not found (FIGHT.EXE and the FIGHT folder).\n");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FX Fighter", "The game's files were not found (FIGHT.EXE and the FIGHT folder).\nImport them in the launcher (Game files page).", NULL);
        return 1;
    }
    { size_t z; if (!pac_get(&g_pac, "fight/boutgfx/material.mat", &z)) g_dos = 1; }   /* a beállítások mappája ettől függ (DOS / Turbo) */
    g_cfg_msaa = cfg_peek("msaa", 4);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0 && SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
#ifdef __ANDROID__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#endif
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, g_cfg_msaa > 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, g_cfg_msaa);
    SDL_Window *win = SDL_CreateWindow("Open Fighter", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       1280, 960, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                       (getenv("FX_AUTOTEST") || export_tex ? SDL_WINDOW_HIDDEN : 0));   /* tests: no window on the screen */
    if (!win) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        win = SDL_CreateWindow("Open Fighter", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               1280, 960, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | (getenv("FX_AUTOTEST") || export_tex ? SDL_WINDOW_HIDDEN : 0));
    }
    if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    g_win = win;
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) { fprintf(stderr, "GL: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetSwapInterval(1);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    size_t sz;
    const uint8_t *md = pac_get(&g_pac, "fight/boutgfx/material.mat", &sz);
    if (md) g_nmats = material_load_all(md, sz, g_mats, MAX_MATS);
    else {                                      /* DOS: az anyagok a FIGHT.EXE-be fordítva (tools/gen_dos_mats.py) */
        g_dos = 1; g_bank0 = 0; g_hl_col = 127;
        { static const uint8_t DK[12] = { 0x2e, 0x2d, 0x1e, 0x2c, 0x2f, 0x10, 0x31, 0x32, 0x26, 0x33, 0x30, 0x19 };   /* 0x9398a */
          memcpy(g_keys, DK, sizeof DK); }
        for (int i = 0; i < (int)(sizeof DOS_MATERIALS / sizeof *DOS_MATERIALS) && g_nmats < MAX_MATS; i++) {
            Material *m = &g_mats[g_nmats++];
            memset(m, 0, sizeof *m);
            snprintf(m->name, sizeof m->name, "%s", DOS_MATERIALS[i].name);
            m->r = (uint8_t)(DOS_MATERIALS[i].colour >> 16); m->g = (uint8_t)(DOS_MATERIALS[i].colour >> 8);
            m->b = (uint8_t)DOS_MATERIALS[i].colour; m->opacity = (uint8_t)DOS_MATERIALS[i].opacity;
            m->ka = DOS_MATERIALS[i].ka; m->kd = DOS_MATERIALS[i].kd; m->ks = DOS_MATERIALS[i].ks;
            m->power = DOS_MATERIALS[i].power; m->flags = (uint16_t)DOS_MATERIALS[i].flags;
            m->index_base = (uint8_t)DOS_MATERIALS[i].base; m->index_range = (uint8_t)DOS_MATERIALS[i].range;
        }
    }

    float cli_pitch = -99, cli_dist = -1;
    int arena = -1, p1 = -1, p2 = -1, ticks = 0, two_players = 0, demo = 0, screen = -1;
    const char *shot = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--arena") && i + 1 < argc) { arena = atoi(argv[++i]); g_debug_fight = 1; }
        else if (!strcmp(argv[i], "--p1") && i + 1 < argc) { p1 = atoi(argv[++i]); g_debug_fight = 1; }
        else if (!strcmp(argv[i], "--p2") && i + 1 < argc) { p2 = atoi(argv[++i]); g_debug_fight = 1; }
        else if (!strcmp(argv[i], "--clip") && i + 1 < argc) g_f[0].clip = g_f[1].clip = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--time") && i + 1 < argc) g_f[0].time = g_f[1].time = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--yaw") && i + 1 < argc) g_yaw = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--pitch") && i + 1 < argc) cli_pitch = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--dist") && i + 1 < argc) cli_dist = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--ticks") && i + 1 < argc) ticks = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--viewer")) { g_game = 0; g_debug_fight = 1; }
        else if (!strcmp(argv[i], "--2p")) { two_players = 1; g_debug_fight = 1; }
        else if (!strcmp(argv[i], "--demo")) { demo = 1; g_debug_fight = 1; }
        else if (!strcmp(argv[i], "--fight")) g_debug_fight = 1;
        else if (!strcmp(argv[i], "--screen") && i + 1 < argc) { if (!strcmp(argv[++i], "fe3d")) screen = 1; }
    }
    if (g_bench_on) { p1 = 1; p2 = 7; arena = 7; demo = 1; g_debug_fight = 1; }   /* mindig ugyanaz a jelenet */
    md = pac_get(&g_pac, "fight/fighters/shadow0.dat", &sz);
    if (md) model_load_all(md, sz, &g_shadow, 1);
    md = pac_get(&g_pac, "fight/fighters/f0.ani", &sz);
    if (!md || !ani_load(md, sz, &g_generic)) fprintf(stderr, "f0.ani missing\n");
    if (!shot) {
        char *base = SDL_GetBasePath();
        char d[6][1100];
        snprintf(d[0], sizeof d[0], "%smusic/", base ? base : "");
        snprintf(d[1], sizeof d[1], "%s../music/", base ? base : "");
        snprintf(d[2], sizeof d[2], "%sport/music/", g_pac_dir);
        snprintf(d[3], sizeof d[3], "%smusic/", g_pac_dir);
        snprintf(d[4], sizeof d[4], "music/");
        snprintf(d[5], sizeof d[5], "../music/");
        const char *dirs[6] = { d[0], d[1], d[2], d[3], d[4], d[5] };
        audio_init(&g_pac, dirs, 6);
        if (getenv("FX_MUSICTEST")) {               /* teszt: egy sáv dekódolása hangkimenet nélkül */
            long r = music_test_decode(atoi(getenv("FX_MUSICTEST")), 44100L * 5);
            return r > 0 ? 0 : 1;
        }
        if (base) SDL_free(base);
        cfg_load();
        {   char ld[1100];                         /* a port feliratainak nyelve: lang/game/<kód>.txt (options.cfg language=, üres: a rendszeré) */
            base_dir(ld, sizeof ld);
            strncat(ld, "lang", sizeof ld - strlen(ld) - 1);
            lang_load(ld, g_lang_code);
        }
        if (export_tex) { g_cfg.texdump = 1; dump_all_textures(); return 0; }   /* a launcher gombja: minden textúra kimentése */
        if (g_tune_target) tune_apply(0);
        cfg_apply();
        if (g_bench_on) { SDL_GL_SetSwapInterval(0); music_set_volume(0); sfx_set_volume(0); srand(1234u); }
        for (int i = 0; i < SDL_NumJoysticks(); i++) pad_added(i);
        if (g_dos && !g_debug_fight) {          /* DOS: a saját menük (dosfe.c) */
            DosFeHost host = { &g_pac, win, g_pac_dir, dos_menu_input, di_scan, dos_fe_event, dos_fe_config, dos_name_scene };
            dosfe_init(&host);
            g_dos_fe = 1;
        }
        if (!g_debug_fight && !g_dos_fe) g_fe_ok = fe_load();
        video_dirs_init();
    } else if (getenv("FX_PREFDIR")) cfg_load();   /* tests: screenshots with a given options.cfg */
    srand(shot || g_bench_on ? 1234u : (unsigned)SDL_GetTicks() ^ 0x5eed);
    if (g_dos && tex_dump_on()) dump_all_textures();   /* tex_dump: induláskor minden textúra kimentése */

    if (g_debug_fight || (shot && screen < 0)) {
        if (p1 < 0) p1 = next_fighter(0, 1);
        if (p2 < 0) p2 = next_fighter(p1, 1);
        /* like the original: fight in the opponent's home arena (fighter n lives in arena n) */
        if (arena < 0) arena = (p2 >= 1 && p2 <= 11) ? p2 : 1;
        int keep_game = g_game;
        float yaw = g_yaw;
        begin_match(p1, p2, arena, demo, !two_players);
        if (!keep_game) { g_game = 0; g_yaw = yaw; g_pitch = 0.38f; g_dist = 5.0f; }
        if (cli_pitch > -90) g_pitch = cli_pitch;
        if (cli_dist > 0) g_dist = cli_dist;
        if (getenv("FX_KEEP_YAW")) g_yaw = yaw;
        g_two_players = two_players;
    } else if (g_dos_fe) {
        set_state(ST_DOSFE);
    } else if (g_fe_ok) {                           /* 0x44427a: the logos, then the intro */
        static const char *const INTRO[4] = { "arglogo", "brender", "fxlogo", "fxintro" };
        play_videos(INTRO, 4, fe_enter);
    } else if (!shot) {                            /* the menus are the original's scripts: they need FIGHT.EXE */
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FX Fighter Turbo",
            "The menus need the original FIGHT.EXE next to FIGHT.PAC (see README.md).\n"
            "A single fight without menus: fxfighter FIGHT.PAC --p1 1 --p2 2", win);
        return 1;
    }

    if (shot) {
        if (screen >= 0) return fe3d_shot(shot, win);   /* 3D front end, driven by the VM */
        if (ticks < 0) {                  /* --ticks -N: run until a ring-out, then N more ticks */
            int t = 0, after = -1;
            while (t++ < 48 * 60 * 20 && after != 0) {
                fight_tick(&g_fight); match_tick(); camera_step(0); fx_tick();
                g_fight.nsnd = 0;
                if (after > 0) after--;
                if (after < 0 && g_fight.winner >= 0 && (getenv("FX_KO") || g_fight.ko_reason == 1)) { after = -ticks; printf("ring out / KO at tick %d\n", t); }   /* FX_KO: bármilyen vég (a legyőzött fekszik) */
            }
        }
        int wait_end = 0, rounds = 0, stuck[2] = { 0, 0 }, smove[2] = { -1, -1 }, ssp[2] = { -1, -1 }, sfr[2] = { -1, -1 };
        for (int t = 0; t < ticks; t++) {
            if (getenv("FX_STUCK") && atoi(getenv("FX_STUCK")) == 2) {   /* teszt: az 1. játékos ember, véletlen gombnyomásokkal */
                g_fight.p[0].cpu = 0;
                if (t % 6 == 0) g_fight.p[0].in = (unsigned)rand() & 0x3f;
            }
            if (getenv("FX_SEQ")) {          /* teszt: "tick:hexbemenet:hossz,..." az 1. játékosnak, a 2. áll */
                g_fight.p[0].cpu = 0; g_fight.p[1].cpu = 0; g_fight.p[0].in = 0; g_fight.p[1].in = 0;
                for (const char *q = getenv("FX_SEQ"); q && *q; ) {
                    char *e; long t0 = strtol(q, &e, 10); unsigned v = 0; long len = 1;
                    if (*e == ':') { v = (unsigned)strtoul(e + 1, &e, 16); if (*e == ':') len = strtol(e + 1, &e, 10); }
                    if (t >= t0 && t < t0 + len) g_fight.p[0].in |= v;
                    q = *e == ',' ? e + 1 : e; if (*e != ',') break;
                }
            }
            fight_tick(&g_fight); match_tick(); camera_step(0); fx_tick(); g_fight.nsnd = 0;
            { static int wstop; if (getenv("FX_WPNSTOP") && (g_fight.wp[0].active || g_fight.wp[1].active) && ++wstop >= atoi(getenv("FX_WPNSTOP"))) break; }   /* teszt: kép N tickkel az első lövedék indítása után */
            { static int cshown; if (getenv("FX_COMBOSTOP") && (g_fight.acombo_shown[0] > 0 || g_fight.acombo_shown[1] > 0) && ++cshown >= atoi(getenv("FX_COMBOSTOP"))) break; }
            { static int after; if (getenv("FX_CAMSTOP") && g_cm_p2set && ++after >= atoi(getenv("FX_CAMSTOP"))) break; }   /* teszt: kép a 2. harcos mozdulat-kamerája után */
            if (getenv("FX_STUCK"))       /* teszt: egy harcos sokáig ugyanabban az állapotban (mozdulat, rekord, képkocka) */
                for (int i = 0; i < 2; i++) {
                    const Player *pl = &g_fight.p[i];
                    if (pl->move == smove[i] && pl->sp == ssp[i] && pl->frame == sfr[i] && g_fight.winner < 0) {
                        if (++stuck[i] == 300)
                            printf("STUCK t=%d P%d move %d (%s) sp %d frame %d mode %d z %.2f | opp move %d (%s)\n", t, i + 1, pl->move,
                                   pl->cur->moves[pl->move].name, pl->sp, pl->frame, pl->mode, pl->z, g_fight.p[i ^ 1].move,
                                   g_fight.p[i ^ 1].cur->moves[g_fight.p[i ^ 1].move].name);
                    } else { stuck[i] = 0; smove[i] = pl->move; ssp[i] = pl->sp; sfr[i] = pl->frame; }
                }
            if (getenv("FX_STUCK")) {      /* teszt: érvénytelen szám (NaN/végtelen) a kamerában vagy a harcosok helyzetében */
                float v[] = { g_cm_yaw, g_cm_pitch, g_cm_dist, g_cam_line, g_cam_D, g_eye[0], g_eye[1], g_eye[2],
                              g_fight.p[0].s, g_fight.p[1].s, g_fight.p[0].z, g_fight.p[1].z, g_fight.ang, g_fight.ox, g_fight.oy,
                              g_fight.p[0].tx, g_fight.p[0].ty, g_fight.p[1].tx, g_fight.p[1].ty };
                static int nan_told;
                for (int k = 0; k < (int)(sizeof v / sizeof *v) && !nan_told; k++)
                    if (!isfinite(v[k])) { nan_told = 1; printf("NAN t=%d var %d | P1 %s P2 %s\n", t, k, player_move_name(&g_fight.p[0]), player_move_name(&g_fight.p[1])); }
            }
            if (getenv("FX_STUCK") && g_fight.winner >= 0 && ++wait_end > 200) { wait_end = 0; restart_fight(); rounds++; }
        }
        if (getenv("FX_STUCK")) printf("rounds %d\n", rounds);
        return screenshot_mode(shot, win);
    }
    update_title(win);

    Uint64 last = SDL_GetPerformanceCounter();
    double acc = 0;
    int running = 1, dragging = 0, title_cnt = 0;
    watchdog_start();
    while (running) {
        g_wd_beat++; g_wd_stage = "ciklus";
        if (g_state == ST_DOSFE) {                  /* a DOS-os menük blokkolnak, amíg meccs nem kell */
            DosFeFight ff;
            g_wd_on = 0;                            /* a menük saját ciklusa: az őrszem nem figyel */
#ifdef __ANDROID__
            g_fx_in_fight = 0;
#endif
            int r = dosfe_run(g_dos_result, &ff);
            g_dos_result = DOSFE_RES_NONE;
            if (r == DOSFE_QUIT) break;
            dos_fe_fight(&ff);
            g_wd_on = 1;
            last = SDL_GetPerformanceCounter(); acc = 0;
            continue;
        }
#ifdef __ANDROID__
        g_fx_in_fight = g_state == ST_FIGHT && g_fe_mode != 0 ? (g_fight_paused ? 5 : 1) : 0;
        if (touch_pressed() && g_state == ST_FIGHT && (g_fe_mode == 0 || (g_tour && g_fight.p[0].cpu && g_fight.p[1].cpu))) push_key(SDLK_SPACE);
#endif
        SDL_Event e;
        while ((g_wd_stage = "SDL_PollEvent", SDL_PollEvent(&e))) {
            g_wd_stage = "esemény";
            if (e.type == SDL_QUIT) running = 0;
            else if (e.type == SDL_CONTROLLERDEVICEADDED) pad_added(e.cdevice.which);
            else if (e.type == SDL_CONTROLLERDEVICEREMOVED) pad_removed(e.cdevice.which);
            else if (e.type == SDL_CONTROLLERBUTTONDOWN) { int s = pad_slot(e.cbutton.which); if (s >= 0) pad_button(s, e.cbutton.button); }
            else if (e.type == SDL_CONTROLLERAXISMOTION) { int s = pad_slot(e.caxis.which); if (s >= 0) pad_axis(s, e.caxis.axis, e.caxis.value); }
            else if (e.type == SDL_MOUSEBUTTONDOWN) dragging = 1;
            else if (e.type == SDL_MOUSEBUTTONUP) dragging = 0;
            else if (e.type == SDL_MOUSEMOTION && dragging && g_state == ST_FIGHT) {
                if (g_game) g_yaw_ofs += e.motion.xrel * 0.01f; else g_yaw += e.motion.xrel * 0.01f;
                g_pitch += e.motion.yrel * 0.005f;
                if (g_pitch < -0.3f) g_pitch = -0.3f;
                if (g_pitch > 1.2f) g_pitch = 1.2f;
            } else if (e.type == SDL_MOUSEWHEEL && g_state == ST_FIGHT) {
                g_dist *= e.wheel.y > 0 ? 0.9f : 1.1f;
                if (g_dist < 0.8f) g_dist = 0.8f;
                if (g_dist > 12) g_dist = 12;
            } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                Fighter *a = &g_f[0], *b = &g_f[1];
                SDL_Keycode k = e.key.keysym.sym;
                if (port_hotkey(k)) continue;
                if (g_state == ST_VIDEO) { if (k != SDLK_F11) { video_key(k); continue; } }
                if (g_state == ST_CREDITS) { if (k == SDLK_ESCAPE || k == SDLK_SPACE) g_cr.abort = 1; continue; }
                if (g_state == ST_FIGHT && g_fe_mode == 0 && g_dos_fe) { dos_fe_return(DOSFE_RES_ABORT); continue; }
                if (g_state == ST_FIGHT && g_fe_mode == 0) { fe_enter(); continue; }   /* any key ends the demo */
                if (g_state == ST_FIGHT && g_tour && g_fight.p[0].cpu && g_fight.p[1].cpu && k != SDLK_ESCAPE &&
                    !getenv("FX_AUTOTEST")) {           /* 0x445874: a CPU match is skipped, random winner */
                    g_match_over_t = 0;
                    tour_result(rand() & 1);
                    continue;
                }
                if (e.key.keysym.scancode == g_key_sc[1][4] && challenger_ok()) { challenger_join(); continue; }
                if (g_state == ST_FIGHT && g_game && k != SDLK_ESCAPE && key_bound(e.key.keysym.scancode)) { tap_key(e.key.keysym.scancode); continue; }
                if (g_dos && g_state == ST_FIGHT && key_any(e.key.keysym.scancode)) continue;   /* DOS: a gépi játékos gombjai (P, M, B, N ...) se szüneteljenek, kapcsoljanak vagy cseréljenek arénát */
                if (g_state == ST_FE3D) {             /* the scripts poll the keys once per tick */
                    SDL_Scancode sc = e.key.keysym.scancode ? e.key.keysym.scancode : SDL_GetScancodeFromKey(k);
                    if ((unsigned)sc < SDL_NUM_SCANCODES) g_fe_latch[sc] = 1;
                }
                /* keys valid everywhere */
                if (k == SDLK_m) music_toggle();
                else if (k == SDLK_MINUS || k == SDLK_KP_MINUS) { if (g_cfg.music > 0) g_cfg.music--; cfg_apply(); cfg_save(); }
                else if (k == SDLK_EQUALS || k == SDLK_PLUS || k == SDLK_KP_PLUS) { if (g_cfg.music < 10) g_cfg.music++; cfg_apply(); cfg_save(); }
                else if (k == SDLK_F11 || (k == SDLK_RETURN && (SDL_GetModState() & KMOD_ALT))) {
                    g_cfg.fullscreen = !g_cfg.fullscreen; cfg_apply(); cfg_save();
                }
                else if (g_state == ST_FE3D) { }
                else if (g_dos && k == SDLK_F9) { g_cfg.banktex ^= 1; cfg_save(); }   /* a lapos bőr generált bőrtextúrával / egyszínű texellel */
                else if (g_dos && k == SDLK_F8) { g_cfg.bankmatch ^= 1; cfg_save(); }   /* lapos színek: eredeti (sötét) / a textúra fényével */
                else if (g_dos && k == SDLK_F7) { g_cfg.widefill ^= 1; cfg_save(); }   /* WIDE: sávok / teljes ablak (port-kapcsoló) */
                else if (k == SDLK_ESCAPE) {             /* the fight ends: back to the menus (no menus: quit) */
                    if (g_dos_fe && g_dcont.on) dcont_finish(0);    /* a folytatás alatt: nincs folytatás */
                    else if (g_dos_fe) dos_fe_return(DOSFE_RES_ABORT);
                    else if (g_fe_ok) fe_enter(); else running = 0;
                }
                else if (g_dos_fe && g_state == ST_FIGHT && k != SDLK_p && k != SDLK_PAUSE && k != SDLK_x &&
                         !(k >= SDLK_F1 && k <= SDLK_F6) && !(g_pause_key && di_scan(e.key.keysym.scancode) == g_pause_key)) { }   /* DOS-os meccs: nincsenek Turbo-hibakereső gombok (N aréna, B háttér, 1/2/9/0 harcos, F3–F5, R) */
                else if (k == SDLK_p || k == SDLK_PAUSE || (g_dos && g_pause_key && di_scan(e.key.keysym.scancode) == g_pause_key)) g_fight_paused = !g_fight_paused;
                else if (k == SDLK_x) sfx_toggle();
                else if (!g_debug_fight && k >= SDLK_F1 && k <= SDLK_F6) {   /* 0x4414c7: detail keys in a fight */
                    static const int SLOT[6] = { 0, 2, 1, 3, 4, 6 };       /* F1/F2 texture, F3/F4 shading P1/P2 */
                    int d = SLOT[k - SDLK_F1];
                    if (g_dos && k == SDLK_F6) g_cfg.wide ^= 1;              /* DOS (0x40): SCREEN FULL / WIDE */
                    else if (d == 4) g_cfg.det[4] = (g_cfg.det[4] + 1) % 3;      /* F5: floor texture off / tx / per */
                    else g_cfg.det[d] ^= 1;                                  /* F6: background on / off */
                }
                else if (k == SDLK_F1) { g_game = !g_game; if (g_game) { g_yaw = -1.5708f; g_pitch = 0.28f; g_dist = 3.6f; } }
                else if (k == SDLK_n) {
                    arena_load(&g_arena, g_arena.id == 0 ? 1 : (g_arena.id == 11 ? 0 : g_arena.id + 1));
                    fighter_load(a, a->id, g_arena.pal);
                    fighter_load(b, b->id, g_arena.pal);
                    restart_fight();
                }
                else if (k == SDLK_b) g_show_bg = !g_show_bg;
                else if (g_game) {
                    int fine = (SDL_GetModState() & KMOD_SHIFT) != 0;
                    int arrow = k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_UP || k == SDLK_DOWN;
                    if (k == SDLK_HOME || k == SDLK_INSERT || k == SDLK_DELETE || k == SDLK_PAGEUP || k == SDLK_PAGEDOWN ||
                        (arrow && g_fixed_view && g_fight.p[1].cpu))   /* arrows are player 2's keys otherwise */
                        fixed_view_key(k, fine);
                    switch (k) {
                    case SDLK_F3: g_fight.p[1].cpu = !g_fight.p[1].cpu; break;
                    case SDLK_F4: g_fight.p[0].cpu = !g_fight.p[0].cpu; break;
                    case SDLK_F5: g_round = 1; g_fight.p[0].wins = g_fight.p[1].wins = 0; g_match_over_t = 0; restart_fight(); break;
                    case SDLK_r: g_ringouts = !g_ringouts; g_fight.ringouts = g_ringouts; break;
                    case SDLK_1: fighter_load(a, next_fighter(a->id, -1), g_arena.pal); fighter_load(b, b->id, g_arena.pal); restart_fight(); break;
                    case SDLK_2: fighter_load(a, next_fighter(a->id, 1), g_arena.pal); fighter_load(b, b->id, g_arena.pal); restart_fight(); break;
                    case SDLK_9: fighter_load(b, next_fighter(b->id, -1), g_arena.pal); restart_fight(); break;
                    case SDLK_0: fighter_load(b, next_fighter(b->id, 1), g_arena.pal); restart_fight(); break;
                    default: break;
                    }
                } else {
                    switch (k) {
                    case SDLK_RIGHT: a->clip = (a->clip + 1) % a->anim.nclips; a->time = 0;
                                     b->clip = b->anim.nclips ? a->clip % b->anim.nclips : 0; b->time = 0; break;
                    case SDLK_LEFT:  a->clip = (a->clip + a->anim.nclips - 1) % a->anim.nclips; a->time = 0;
                                     b->clip = b->anim.nclips ? a->clip % b->anim.nclips : 0; b->time = 0; break;
                    case SDLK_UP:    fighter_load(a, next_fighter(a->id, 1), g_arena.pal); fighter_load(b, b->id, g_arena.pal); restart_fight(); break;
                    case SDLK_DOWN:  fighter_load(a, next_fighter(a->id, -1), g_arena.pal); fighter_load(b, b->id, g_arena.pal); restart_fight(); break;
                    case SDLK_PAGEUP:   fighter_load(b, next_fighter(b->id, 1), g_arena.pal); restart_fight(); break;
                    case SDLK_PAGEDOWN: fighter_load(b, next_fighter(b->id, -1), g_arena.pal); restart_fight(); break;
                    case SDLK_SPACE: g_paused = !g_paused; break;
                    case SDLK_PERIOD: a->time += 1.0f / FIGHT_HZ; b->time += 1.0f / FIGHT_HZ; break;
                    case SDLK_COMMA:  a->time -= 1.0f / FIGHT_HZ; b->time -= 1.0f / FIGHT_HZ;
                                      if (a->time < 0) a->time = 0;
                                      if (b->time < 0) b->time = 0;
                                      break;
                    default: break;
                    }
                }
                update_title(win);
            }
        }
        Uint64 now = SDL_GetPerformanceCounter();
        double dt = (double)(now - last) / (double)SDL_GetPerformanceFrequency();
        last = now;
        if (dt > 0.25) dt = 0.25;
        if (getenv("FX_SPEED")) dt *= atof(getenv("FX_SPEED"));   /* testing: fast forward */
        if (g_bench_on) dt = tick_secs();                 /* benchmark: képkockánként pontosan egy harci tick */
        acc += dt;
        if (g_state == ST_VIDEO) { video_update(dt); acc = 0; }
        else if (g_state == ST_CREDITS) { credits_update(dt); acc = 0; }
        else if (g_state == ST_FE3D) {
            while (acc >= FE_TICK && g_state == ST_FE3D) { if (!fe_tick()) running = 0; acc -= FE_TICK; }
            if (g_state != ST_FE3D) acc = 0;
            g_fe_alpha = (float)(acc / FE_TICK);   /* 15 Hz scripts, smooth drawing */
            if (++title_cnt % 30 == 0) SDL_SetWindowTitle(win, "FX Fighter Turbo (open port)");
        } else if (g_dcont.on) {                     /* DOS: folytatás, a jelenet fut tovább */
            while (g_dcont.on && acc >= tick_secs()) { dcont_tick(); acc -= tick_secs(); }
            if (!g_dcont.on) acc = 0;
            update_camera((float)dt, 0);
        } else if (g_cont.on) {                      /* continue screen: the fight is frozen */
            while (g_cont.on && acc >= tick_secs()) { cont_tick(); acc -= tick_secs(); }
            if (!g_cont.on) acc = 0;
        } else if (g_game) {
            if (g_fight_paused) acc = 0;
            while (acc >= tick_secs() && g_state == ST_FIGHT) {
                g_wd_stage = "fight_tick";
                read_input();
                fight_tick(&g_fight);
                g_wd_stage = "hang, meccs, kamera";
                if (g_dos_fe && g_fight.winner < 0) dosfe_total_pit += g_fight.tick_pit ? g_fight.tick_pit : 24850;   /* a rekord ideje */
                pad_rumble_hits();
                for (int s = 0; s < g_fight.nsnd; s++) sfx_play(g_fight.snd[s].bank, g_fight.snd[s].index);
                g_fight.nsnd = 0;
                match_tick();
                camera_step(0);
                fx_tick();
                wd_logic_check();
                acc -= tick_secs();
            }
            if (++title_cnt % 15 == 0) update_title(win);
            update_camera((float)dt, 0);
        } else { acc = 0; if (!g_paused) { g_f[0].time += (float)dt; g_f[1].time += (float)dt; } update_camera((float)dt, 0); }
        int w, h;
        g_wd_stage = "render";
        if (getenv("FX_WDTEST") && g_state == ST_FIGHT && g_fight.round_age > 100) { static int once; if (!once++) SDL_Delay(4000); }   /* teszt: az őrszem */
        SDL_GL_GetDrawableSize(win, &w, &h);
        render(w, h);
        g_wd_stage = "swap";
        if (g_dcont.on && getenv("FX_DCONT_SHOT") && g_dcont.left < 11.5)   /* teszt: kép a folytatás-képernyőről */
            return screenshot_mode(getenv("FX_DCONT_SHOT"), win);
        port_present();
        SDL_GL_SwapWindow(win);
        if (g_bench_on) bench_frame();
        else if (!g_cfg.vsync) SDL_Delay(1);
    }
    for (int i = 0; i < 2; i++) if (g_pad[i]) SDL_GameControllerClose(g_pad[i]);
    audio_shutdown();
    fighter_free(&g_f[0]); fighter_free(&g_f[1]); arena_free(&g_arena);
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    pac_close(&g_pac);
    return 0;
}
