/*
 * A GLES 1.1-ből hiányzó asztali OpenGL-hívások (csak Androidon; lásd glport.h). A glBegin/glEnd háromszögei egy tömbbe
 * gyűlnek; a kirajzolás (fx_gl_flush) csak akkor történik, ha egy állapot tényleg megváltozik, így egy modell lapjai
 * jellemzően egy-két hívásban mennek ki.
 */
#ifdef __ANDROID__
#include <GLES/gl.h>
#include <GLES/glext.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { GLfloat p[3], n[3], t[2]; GLubyte c[4]; } Vtx;
#define VMAX 12288
static Vtx g_v[VMAX + 8];
static int g_nv, g_mode, g_qn;                  /* g_qn: a megkezdett négyszög csúcsai */
static Vtx g_q[4];
static Vtx g_cur = { { 0, 0, 0 }, { 0, 0, 1 }, { 0, 0 }, { 255, 255, 255, 255 } };
static int g_arrays;

void fx_gl_flush(void)
{
    if (!g_nv) return;
    if (!g_arrays) {
        g_arrays = 1;
        glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
        glVertexPointer(3, GL_FLOAT, sizeof(Vtx), g_v[0].p);
        glNormalPointer(GL_FLOAT, sizeof(Vtx), g_v[0].n);
        glTexCoordPointer(2, GL_FLOAT, sizeof(Vtx), g_v[0].t);
        glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vtx), g_v[0].c);
    }
    int n = g_nv;
    g_nv = 0;
    glDrawArrays(GL_TRIANGLES, 0, n);
}

void fx_glBegin(GLenum mode) { g_mode = (int)mode; g_qn = 0; }
void fx_glEnd(void) { if (g_nv >= VMAX - 6) fx_gl_flush(); }

void fx_glVertex3f(GLfloat x, GLfloat y, GLfloat z)
{
    g_cur.p[0] = x; g_cur.p[1] = y; g_cur.p[2] = z;
    if (g_mode == 7) {                          /* GL_QUADS: két háromszög */
        g_q[g_qn++] = g_cur;
        if (g_qn < 4) return;
        g_qn = 0;
        g_v[g_nv++] = g_q[0]; g_v[g_nv++] = g_q[1]; g_v[g_nv++] = g_q[2];
        g_v[g_nv++] = g_q[0]; g_v[g_nv++] = g_q[2]; g_v[g_nv++] = g_q[3];
    } else g_v[g_nv++] = g_cur;
    if (g_nv >= VMAX && g_nv % 3 == 0) fx_gl_flush();
}

void fx_glNormal3f(GLfloat x, GLfloat y, GLfloat z) { g_cur.n[0] = x; g_cur.n[1] = y; g_cur.n[2] = z; }
void fx_glTexCoord2f(GLfloat u, GLfloat v) { g_cur.t[0] = u; g_cur.t[1] = v; }

static GLubyte ub(GLfloat f) { return (GLubyte)(f <= 0 ? 0 : f >= 1 ? 255 : (int)(f * 255.0f + 0.5f)); }
void fx_glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    g_cur.c[0] = ub(r); g_cur.c[1] = ub(g); g_cur.c[2] = ub(b); g_cur.c[3] = ub(a);
}

/* ---- állapotok: az ismételt beállítás nem jár kirajzolással ---- */
static const GLenum CAPS[] = { GL_TEXTURE_2D, GL_LIGHTING, GL_DEPTH_TEST, GL_BLEND, GL_ALPHA_TEST, GL_CULL_FACE, GL_SCISSOR_TEST,
                               GL_POLYGON_OFFSET_FILL, GL_COLOR_MATERIAL, GL_NORMALIZE, GL_LIGHT0 };
#define NCAP ((int)(sizeof CAPS / sizeof *CAPS))
static signed char g_cap[NCAP];
static int    g_cap_init, g_unit;               /* g_unit: 0 = az alap textúraegység */
static GLuint g_bound;

static void set_cap(GLenum cap, int on)
{
    if (!g_cap_init) { g_cap_init = 1; for (int i = 0; i < NCAP; i++) g_cap[i] = glIsEnabled(CAPS[i]) ? 1 : 0; }
    if (!(g_unit && cap == GL_TEXTURE_2D))      /* a 2. egység textúrázása nincs a táblában */
        for (int i = 0; i < NCAP; i++)
            if (CAPS[i] == cap) { if (g_cap[i] == on) return; g_cap[i] = (signed char)on; break; }
    fx_gl_flush();
    if (on) glEnable(cap); else glDisable(cap);
}
void fx_glEnable(GLenum cap)  { set_cap(cap, 1); }
void fx_glDisable(GLenum cap) { set_cap(cap, 0); }

void fx_glActiveTexture(GLenum unit) { fx_gl_flush(); g_unit = (int)(unit - GL_TEXTURE0); glActiveTexture(unit); }

void fx_glBindTexture(GLenum t, GLuint tex)
{
    if (!g_unit) { if (tex == g_bound) return; g_bound = tex; }
    fx_gl_flush();
    glBindTexture(t, tex);
}
void fx_glDeleteTextures(GLsizei n, const GLuint *t)
{
    fx_gl_flush();
    for (int i = 0; i < n; i++) if (t[i] == g_bound) g_bound = 0;
    glDeleteTextures(n, t);
}

/* a GLES 1.1 csak kettő hatványa méretet vállal: a többit átméretezi (az UV-k 0..1 közöttiek, nem változnak) */
void fx_glTexImage2D(GLenum t, GLint lv, GLint ifmt, GLsizei w, GLsizei h, GLint b, GLenum fmt, GLenum type, const void *px)
{
    (void)ifmt;
    fx_gl_flush();
    int pw = 1, ph = 1;
    while (pw < w) pw <<= 1;
    while (ph < h) ph <<= 1;
    if ((pw != w || ph != h) && px && type == GL_UNSIGNED_BYTE && (fmt == GL_RGBA || fmt == GL_RGB)) {
        int bp = fmt == GL_RGBA ? 4 : 3;
        uint8_t *o = malloc((size_t)pw * ph * bp);
        if (o) {
            const uint8_t *s = px;
            for (int y = 0; y < ph; y++)
                for (int x = 0; x < pw; x++)
                    memcpy(o + ((size_t)y * pw + x) * bp, s + ((size_t)(y * h / ph) * w + x * w / pw) * bp, bp);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(t, lv, (GLint)fmt, pw, ph, b, fmt, type, o);
            free(o);
            return;
        }
    }
    glTexImage2D(t, lv, (GLint)fmt, w, h, b, fmt, type, px);
}

void fx_glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void *px)
{
    fx_gl_flush();
    if (fmt != GL_RGB) { glReadPixels(x, y, w, h, fmt, type, px); return; }
    uint8_t *q = malloc((size_t)w * h * 4), *o = px;       /* a GLES csak az RGBA-t garantálja */
    if (!q) return;
    glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, q);
    for (size_t i = 0; i < (size_t)w * h; i++) { o[i * 3] = q[i * 4]; o[i * 3 + 1] = q[i * 4 + 1]; o[i * 3 + 2] = q[i * 4 + 2]; }
    free(q);
}

/* a sprfx.c használja: engedélyezések és a szín mentése */
static signed char g_sv_cap[NCAP];
static GLubyte g_sv_col[4];
void fx_glPushAttrib(unsigned mask) { (void)mask; memcpy(g_sv_cap, g_cap, sizeof g_cap); memcpy(g_sv_col, g_cur.c, 4); }
void fx_glPopAttrib(void)
{
    for (int i = 0; i < NCAP; i++) set_cap(CAPS[i], g_sv_cap[i]);
    memcpy(g_cur.c, g_sv_col, 4);
}
#endif
