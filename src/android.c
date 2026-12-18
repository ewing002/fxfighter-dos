/* Android: a Java-oldal (GameActivity, TouchPad) és a játék közti kapcsolat. */
#ifdef __ANDROID__
#include <SDL.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "touch.h"

static SDL_atomic_t g_bits, g_new;              /* a lenyomott gombok; új ütés/rúgás */
static SDL_atomic_t g_when[6];                  /* a lenyomás ideje (ms) */
volatile int g_fx_in_fight, g_fx_keyboard;

JNIEXPORT void JNICALL Java_org_fxfighterport_dos_GameActivity_nativeTouch(JNIEnv *env, jclass cls, jint bits)
{
    (void)env; (void)cls;
    int old = SDL_AtomicGet(&g_bits), add = bits & ~old;
    for (int j = 0; j < 6; j++) if (add >> j & 1) SDL_AtomicSet(&g_when[j], (int)SDL_GetTicks() | 1);
    if (add & 0x30) SDL_AtomicSet(&g_new, 1);
    SDL_AtomicSet(&g_bits, bits);
}

JNIEXPORT jint JNICALL Java_org_fxfighterport_dos_GameActivity_nativeState(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return g_fx_in_fight | (g_fx_keyboard ? 2 : 0);
}

unsigned touch_bits(void)
{
    unsigned b = (unsigned)SDL_AtomicGet(&g_bits);
    int now = (int)SDL_GetTicks();
    for (int j = 0; j < 6; j++) { int t = SDL_AtomicGet(&g_when[j]); if (t && now - t < 60) b |= 1u << j; }
    if ((b & 3) == 3) b = (b & ~3u) | ((unsigned)SDL_AtomicGet(&g_bits) & 3);        /* bal-jobb váltáskor az új irány számít */
    if ((b & 12) == 12) b = (b & ~12u) | ((unsigned)SDL_AtomicGet(&g_bits) & 12);
    return b;
}

int touch_pressed(void) { return SDL_AtomicSet(&g_new, 0); }

/* a lenyíló menü (PlayMenu) változásai: a Java szálán jönnek, a játék a saját szálán veszi ki őket (android_setting_poll) */
static SDL_SpinLock g_set_lock;
static struct { char key[24]; int value; } g_set[16];
static int g_nset;
JNIEXPORT void JNICALL Java_org_fxfighterport_dos_GameActivity_nativeSetting(JNIEnv *env, jclass cls, jstring key, jint value)
{
    (void)cls;
    const char *k = (*env)->GetStringUTFChars(env, key, NULL);
    if (!k) return;
    SDL_AtomicLock(&g_set_lock);
    if (g_nset < 16) { snprintf(g_set[g_nset].key, sizeof g_set[0].key, "%s", k); g_set[g_nset].value = value; g_nset++; }
    SDL_AtomicUnlock(&g_set_lock);
    (*env)->ReleaseStringUTFChars(env, key, k);
}
int android_setting_poll(char *key, int size, int *value)
{
    int got = 0;
    SDL_AtomicLock(&g_set_lock);
    if (g_nset > 0) {
        snprintf(key, (size_t)size, "%s", g_set[0].key); *value = g_set[0].value;
        memmove(g_set, g_set + 1, sizeof g_set[0] * (size_t)--g_nset);
        got = 1;
    }
    SDL_AtomicUnlock(&g_set_lock);
    return got;
}

/* A szöveg Androidon a rendszer betűtípusával (Roboto): GameActivity.renderText -> {szélesség, magasság, ARGB ...}; *alpha: malloc-olt alfa */
int android_render_text(const char *utf8, int size, int *w, int *h, Uint8 **alpha)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity();
    int ok = 0;
    if (!env || !act) return 0;
    jclass c = (*env)->GetObjectClass(env, act);
    jmethodID m = (*env)->GetMethodID(env, c, "renderText", "(Ljava/lang/String;I)[I");
    jstring s = (*env)->NewStringUTF(env, utf8);
    jintArray r = m && s ? (jintArray)(*env)->CallObjectMethod(env, act, m, s, (jint)size) : NULL;
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (r) {
        jsize n = (*env)->GetArrayLength(env, r);
        jint *p = (*env)->GetIntArrayElements(env, r, NULL);
        if (p && n >= 2 && p[0] > 0 && p[1] > 0 && n >= 2 + p[0] * p[1] && (*alpha = malloc((size_t)p[0] * p[1]))) {
            *w = p[0]; *h = p[1];
            for (int i = 0; i < p[0] * p[1]; i++) (*alpha)[i] = (Uint8)((unsigned)p[2 + i] >> 24);
            ok = 1;
        }
        if (p) (*env)->ReleaseIntArrayElements(env, r, p, JNI_ABORT);
        (*env)->DeleteLocalRef(env, r);
    }
    if (s) (*env)->DeleteLocalRef(env, s);
    (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, act);
    return ok;
}

void android_args(int *argc, char **argv)
{
    int n = 1;
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");      /* különben az SDL az álló tájolást is engedné */
    for (int i = 1; i < *argc; i++) {
        char *eq = strncmp(argv[i], "FX_", 3) ? NULL : strchr(argv[i], '=');
        if (!eq) { argv[n++] = argv[i]; continue; }
        *eq = 0; setenv(argv[i], eq + 1, 1); *eq = '=';
    }
    *argc = n;
    if (n > 1) {                                /* a kiírások a játék mappájának log.txt fájljába mennek */
        char p[1100]; snprintf(p, sizeof p, "%s/log.txt", argv[1]);
        if (freopen(p, "w", stdout)) setvbuf(stdout, NULL, _IOLBF, 0);
        dup2(fileno(stdout), fileno(stderr));
    }
}
#endif
