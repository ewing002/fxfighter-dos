/* Android: az érintőgombok állapota és a tesztek segédei (android.c). Asztalon üres. */
#ifndef FX_TOUCH_H
#define FX_TOUCH_H
/* bit j = az 1. játékos j. gombja: bal, jobb, fel, le, ütés, rúgás (mint a g_tap) */
#ifdef __ANDROID__
unsigned touch_bits(void);                      /* a lenyomott gombok; a rövid koppintás is látszik legalább 60 ms-ig */
int      touch_pressed(void);                   /* volt-e új ütés/rúgás az utolsó lekérdezés óta */
void     android_args(int *argc, char **argv);  /* az FX_NÉV=érték alakú paraméterekből környezeti változó lesz */
extern volatile int g_fx_in_fight;              /* a Java kérdezi: folyik-e meccs (az Esc előtt megerősítés kell) */
extern volatile int g_fx_keyboard;              /* a Java kérdezi: kell-e betűbillentyűzet (tornanevezés) */
#define FX_KEYBOARD(on) (g_fx_keyboard = (on))
#else
#define touch_bits() 0u
#define FX_KEYBOARD(on) ((void)0)
#endif
#endif
