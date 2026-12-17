/*
 * OpenGL: asztalon az SDL_opengl.h, Androidon a GLES 1.1 és egy vékony réteg (gles.c), ami a hiányzó asztali hívásokat
 * adja (glBegin/glEnd, glOrtho, glPushAttrib ...). A háromszögeket összegyűjti, és csak valódi állapotváltáskor rajzol.
 */
#ifndef FX_GLPORT_H
#define FX_GLPORT_H
#include <SDL.h>
#ifndef __ANDROID__
#include <SDL_opengl.h>
#else
#include <GLES/gl.h>
#include <GLES/glext.h>

typedef double GLdouble;
typedef unsigned int GLbitfield_;
#ifndef APIENTRY
#define APIENTRY
#endif
#define GL_QUADS            0x0007
#define GL_CLAMP            GL_CLAMP_TO_EDGE
#define GL_FILL             0x1B02
#define GL_LINE             0x1B01
#define GL_ENABLE_BIT       0x2000
#define GL_CURRENT_BIT      0x0001
#ifndef GL_SOURCE0_RGB
#define GL_SOURCE0_RGB      0x8580
#define GL_SOURCE1_RGB      0x8581
#define GL_SOURCE2_RGB      0x8582
#define GL_SOURCE0_ALPHA    0x8588
#define GL_SOURCE1_ALPHA    0x8589
#define GL_SOURCE2_ALPHA    0x858A
#endif

void fx_glBegin(GLenum mode);
void fx_glEnd(void);
void fx_glVertex3f(GLfloat x, GLfloat y, GLfloat z);
void fx_glNormal3f(GLfloat x, GLfloat y, GLfloat z);
void fx_glTexCoord2f(GLfloat u, GLfloat v);
void fx_glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
void fx_glEnable(GLenum cap);
void fx_glDisable(GLenum cap);
void fx_glBindTexture(GLenum t, GLuint tex);
void fx_glDeleteTextures(GLsizei n, const GLuint *t);
void fx_glTexImage2D(GLenum t, GLint lv, GLint ifmt, GLsizei w, GLsizei h, GLint b, GLenum fmt, GLenum type, const void *px);
void fx_glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void *px);
void fx_glActiveTexture(GLenum unit);
void fx_glPushAttrib(unsigned mask);
void fx_glPopAttrib(void);
void fx_gl_flush(void);                         /* az összegyűjtött háromszögek kirajzolása */

#define glBegin             fx_glBegin
#define glEnd               fx_glEnd
#define glVertex3f          fx_glVertex3f
#define glVertex2f(x, y)    fx_glVertex3f((x), (y), 0)
#define glNormal3f          fx_glNormal3f
#define glNormal3fv(n)      fx_glNormal3f((n)[0], (n)[1], (n)[2])
#define glTexCoord2f        fx_glTexCoord2f
#define glColor4f           fx_glColor4f
#define glColor3f(r, g, b)  fx_glColor4f((r), (g), (b), 1)
#define glColor3fv(c)       fx_glColor4f((c)[0], (c)[1], (c)[2], 1)
#define glColor3ub(r, g, b) fx_glColor4f((r) / 255.0f, (g) / 255.0f, (b) / 255.0f, 1)
#define glEnable            fx_glEnable
#define glDisable           fx_glDisable
#define glBindTexture       fx_glBindTexture
#define glDeleteTextures    fx_glDeleteTextures
#define glTexImage2D        fx_glTexImage2D
#define glReadPixels        fx_glReadPixels
#define glActiveTexture     fx_glActiveTexture
#define glPushAttrib        fx_glPushAttrib
#define glPopAttrib         fx_glPopAttrib
#define glPolygonMode(f, m) ((void)0)           /* a GLES-ben nincs (csak a Turbo 11-es arénája használja) */
#define glColorMaterial(f, m) ((void)0)         /* a GLES-ben mindig AMBIENT_AND_DIFFUSE, mindkét oldal */

/* az állapotváltó hívások előtt ki kell rajzolni, ami összegyűlt */
#define glOrtho(l, r, b, t, n, f)   (fx_gl_flush(), glOrthof((l), (r), (b), (t), (n), (f)))
#define glFrustum(l, r, b, t, n, f) (fx_gl_flush(), glFrustumf((l), (r), (b), (t), (n), (f)))
#define glLightModeli(p, v)         (fx_gl_flush(), glLightModelf((p), (GLfloat)(v)))
#define glMatrixMode(m)             (fx_gl_flush(), glMatrixMode(m))
#define glLoadIdentity()            (fx_gl_flush(), glLoadIdentity())
#define glLoadMatrixf(m)            (fx_gl_flush(), glLoadMatrixf(m))
#define glMultMatrixf(m)            (fx_gl_flush(), glMultMatrixf(m))
#define glPushMatrix()              (fx_gl_flush(), glPushMatrix())
#define glPopMatrix()               (fx_gl_flush(), glPopMatrix())
#define glTranslatef(x, y, z)       (fx_gl_flush(), glTranslatef((x), (y), (z)))
#define glRotatef(a, x, y, z)       (fx_gl_flush(), glRotatef((a), (x), (y), (z)))
#define glScalef(x, y, z)           (fx_gl_flush(), glScalef((x), (y), (z)))
#define glViewport(x, y, w, h)      (fx_gl_flush(), glViewport((x), (y), (w), (h)))
#define glScissor(x, y, w, h)       (fx_gl_flush(), glScissor((x), (y), (w), (h)))
#define glClear(m)                  (fx_gl_flush(), glClear(m))
#define glDepthMask(m)              (fx_gl_flush(), glDepthMask(m))
#define glDepthFunc(f)              (fx_gl_flush(), glDepthFunc(f))
#define glCullFace(f)               (fx_gl_flush(), glCullFace(f))
#define glBlendFunc(s, d)           (fx_gl_flush(), glBlendFunc((s), (d)))
#define glAlphaFunc(f, r)           (fx_gl_flush(), glAlphaFunc((f), (r)))
#define glShadeModel(m)             (fx_gl_flush(), glShadeModel(m))
#define glPolygonOffset(f, u)       (fx_gl_flush(), glPolygonOffset((f), (u)))
#define glLightfv(l, p, v)          (fx_gl_flush(), glLightfv((l), (p), (v)))
#define glMaterialfv(f, p, v)       (fx_gl_flush(), glMaterialfv((f), (p), (v)))
#define glTexEnvi(t, p, v)          (fx_gl_flush(), glTexEnvi((t), (p), (v)))
#define glTexEnvfv(t, p, v)         (fx_gl_flush(), glTexEnvfv((t), (p), (v)))
#define glTexParameteri(t, p, v)    (fx_gl_flush(), glTexParameteri((t), (p), (v)))
#define glTexSubImage2D(...)        (fx_gl_flush(), glTexSubImage2D(__VA_ARGS__))
#define SDL_GL_SwapWindow(w)        (fx_gl_flush(), SDL_GL_SwapWindow(w))
#endif
#endif
