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

/* a beállítások képernyő (0x22dda) értékei, az eredeti menüpontjainak indexei szerint */
typedef struct {
    int time;               /* 0..3: 30, 60, 90 mp, végtelen (0x97080) */
    int rounds;             /* 0..2: 3, 5, 7 menet (0x9396a = 1..3: ennyi győzelem kell + 1) */
    int level;              /* 0..7 */
    int speed;              /* 0..3 (0x95baf: 24800, 20800, 17500, 15500) */
    int autosave;           /* a statisztika mentése */
    int sfx, cd;            /* hangerő 0..7 (0x97652 / 0x9765a) */
    int lod[2];             /* DETAIL: 0 = LOW (fl%d.dat), 1 = HIGH */
    int shade[2], tex[2];   /* SHADING, TEXTURES (ki/be) */
    int floor;              /* 0..2: FLAT, TEXTURED, PERSPECTIVE */
    int floordet;           /* 0..2: LOW, MEDIUM, HIGH */
    int wide;               /* SCREEN: 0 = FULL, 1 = WIDE */
    uint8_t key[2][6];      /* KEYBOARD: játékosonként ATTACK, RETREAT, JUMP, DUCK, PUNCH, KICK (PC scan kód, 0 = nincs) */
    int pause;              /* a szünet gombja */
    int boss;               /* port-bővítés: a 9-es harcos (a főellenség) választható (Fel nyomva tartva a választáskor) */
    int planetsw;           /* port-beállítás: a bolygók szoftveres (eredeti) raszterezése GL helyett */
} DosFeCfg;

/* a config() műveletei */
enum { DOSFE_CFG_GET,        /* a mostani beállítások -> *c */
       DOSFE_CFG_SET,        /* *c -> a beállítások (mentés nélkül) */
       DOSFE_CFG_SAVE,       /* *c -> a beállítások, és mentés (az eredetiben config.def) */
       DOSFE_CFG_LOAD,       /* a mentett beállítások visszatöltése -> *c */
       DOSFE_CFG_DEFAULT,    /* az alapértékek (0x1fd7f) -> a beállítások és *c */
       DOSFE_CFG_VOLUME };   /* csak a két hangerő alkalmazása (előhallgatás a menüben) */

/* a névbeírás 3D jelenete (0x311d8), a host rajzolja a menü képe alá (lásd DosFeHost.scene) */
typedef struct {
    int   fighter;          /* a győztes harcos (1..9) */
    float cur;              /* a betűkerék állása (betűben, 0..32) */
    int   sel;              /* a kiválasztott betű (a modell sorszáma, 0..31) */
    float pop;              /* a megerősített betű kiugrása (1 -> 0) */
} DosFeScene;

typedef struct {
    const Pac  *pac;
    SDL_Window *win;
    const char *root;                       /* a játék gyökérmappája, perjellel a végén (a videók a fight/video mappában vannak) */
    unsigned  (*input)(int player);         /* a játékos pillanatnyi bemenete, IN_* bitek (menükben: P1 bal = IN_BACK) */
    int       (*scan)(SDL_Scancode sc);     /* SDL billentyű -> PC (set 1) scan kód, a kiterjesztettek +0x80 */
    void      (*event)(const SDL_Event *e); /* a modul által nem kezelt események (kontroller, teljes képernyő) */
    void      (*config)(DosFeCfg *c, int op);   /* a beállítások olvasása / írása (DOSFE_CFG_*) */
    void      (*scene)(const DosFeScene *s, int x, int y, int w, int h);   /* a névbeírás 3D jelenete az ablak (x, y, w, h) részén (GL, lent az y = 0); NULL: szoftveres kerék */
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

extern int dosfe_wins[2];             /* az utolsó meccs nyert körei (a main.c tölti: a torna eredménylistájához) */
extern int64_t dosfe_total_pit;       /* a ladder meccseinek összideje (PIT-órajel), a main.c gyűjti */
void dosfe_combo_record(const int best[2]);   /* a meccs legjobb kombói a TOP TEN BEST COMBOS listába (0x1d623) */


void dosfe_init(const DosFeHost *host);
/* A menük futnak, amíg meccs nem kell (DOSFE_FIGHT, *out kitöltve) vagy a játékos ki nem lép (DOSFE_QUIT). */
int  dosfe_run(int result, DosFeFight *out);
/* teszt: FX_DOSFE_SHOT=<ppm> FX_DOSFE_FRAMES=<n> [FX_DOSFE_INPUT="képkocka:GOMB ..."] */
int  dosfe_testing(void);

#endif
