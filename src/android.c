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
