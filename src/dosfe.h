/*
 * FX Fighter (DOS) - a DOS-os menük újraírása a FIGHT.EXE alapján (ftitle.c és társai; lásd docs/DOS.md, "Menük").
 * Az eredeti a menüket szoftveresen rajzolja egy 320x200-as, 8 bites, lapozott képernyőre; ez a modul ugyanígy
 * dolgozik (saját képpuffer és paletta), és a kész lapot textúraként teszi ki, 4:3 arányban.
 * A képernyők blokkoló ciklusok, mint az eredetiben: maguk kezelik az SDL-eseményeket és a megjelenítést.
 */
#ifndef FX_DOSFE_H
#define FX_DOSFE_H
#include <SDL.h>
#include "assets.h"

typedef struct {
    const Pac  *pac;
    SDL_Window *win;
    const char *root;                       /* a játék gyökérmappája, perjellel a végén (a videók a fight/video mappában vannak) */
    unsigned  (*input)(int player);         /* a játékos pillanatnyi bemenete, IN_* bitek (menükben: P1 bal = IN_BACK) */
    int       (*scan)(SDL_Scancode sc);     /* SDL billentyű -> PC (set 1) scan kód, a kiterjesztettek +0x80 */
    void      (*event)(const SDL_Event *e); /* a modul által nem kezelt események (kontroller, teljes képernyő) */
} DosFeHost;

/* egy meccs, amit a menü kér */
typedef struct {
    int p1, p2, arena;      /* harcosok (1..9) és aréna (0..9) */
    int cpu1, cpu2;         /* gépi irányítás */
    int demo;               /* bemutató harc (bármelyik gomb megszakítja) */
    int level;              /* nehézség (0..7), -1 = a beállított */
    int hc[2];              /* hendikep (0..7), -1 = a beállított */
    int cont;               /* folytatás-képernyő a meccs után: bit 0 = ha a P1 veszt, bit 1 = ha a P2 */
} DosFeFight;

enum { DOSFE_QUIT = -1, DOSFE_FIGHT = 1 };
/* a meccs eredménye a dosfe_run-nak: az első hívásnál 0. (Az eredeti menet-függvénye, a 0x2d5ae, a VESZTEST adja
 * vissza: 2 = a P1 vesztett, 3 = a P2 vesztett; itt a győztes szerint van.) */
enum { DOSFE_RES_NONE = 0, DOSFE_RES_P1 = 2, DOSFE_RES_P2 = 3, DOSFE_RES_ABORT = -2,
       DOSFE_RES_CONT = 0x100 };       /* hozzáadva: a vesztes a folytatást választotta */

void dosfe_init(const DosFeHost *host);
/* A menük futnak, amíg meccs nem kell (DOSFE_FIGHT, *out kitöltve) vagy a játékos ki nem lép (DOSFE_QUIT). */
int  dosfe_run(int result, DosFeFight *out);
/* teszt: FX_DOSFE_SHOT=<ppm> FX_DOSFE_FRAMES=<n> [FX_DOSFE_INPUT="képkocka:GOMB ..."] */
int  dosfe_testing(void);

#endif
