# FX Fighter (DOS, 1995) – a Turbo port DOS-os forkja

Ez a repó a `D:\ai\visszaforditasok\Fx Fighter Win\port` (FX Fighter Turbo, Windows, 1996) port forkja, a `dos` ágon.
A Turbo repó `turbo` néven távoli tárolóként van beállítva, a közös git-történet miatt a javítások `git cherry-pick`-kel áthozhatók.

## Az eredeti
- CD: `01 Fx Fighter.iso` (adat) + 31 hangsáv OGG-ban (`02`–`32 Fx Fighter.ogg`), `Fx Fighter.cue`.
- `FIGHT.EXE`: Watcom C, DOS/4G (LE formátum), BRender 1.1 (1995. február, fixpontos).
  A benne maradt RCS-azonosítók: `fight.c 1.230`, `fmoves.c 1.180`, `fcamera.c 1.135`, `fai.c 1.53`, `fspmoves.c 1.45`,
  `fsupport.c 1.118`, `ffloors.c 1.10`, `fhscores.c 1.48` (1995. május). A Turbo ugyanennek a kódnak a továbbfejlesztése
  (MSVC, BRender 1.2.2).
- Az adatok laza fájlok a `FIGHT\` mappában (nincs `FIGHT.PAC`).

## Összevetés a Turbóval (az adatformátumok)
| | DOS | Turbo | A portban |
|---|---|---|---|
| Modellek (`.dat`) | BRender, 16 testrész | ugyanaz | változatlan betöltő |
| Animációk (`.ani`) | 16 csont | ugyanaz | változatlan |
| Tömörítés (`.cmp`) | ugyanaz, de a DOS-os kicsomagoló (`0x111fa`) minden kimeneti bájtból 1-et levon | a Turbo-port nem von le (a `fi%d.cmp`-nél kézzel igen) | `cmp_dos_bias` |
| Hangok (`.asf`, `.fxl`) | ugyanaz | | változatlan |
| Mozdulatok (`.hdr` 36 B, `.ste` 12 B) | ugyanaz a formátum; a lista a Turbo listájának eleje, azonos indexekkel, de a mozdulatok 20–30%-ánál más a fejléc vagy az átmenet | | változatlan (az adat hozza a DOS-os viselkedést) |
| Anyagok | a `FIGHT.EXE`-be fordítva (0x93ac8, 110 db, `br_material` 0x4c bájt) | `boutgfx/material.mat` | `src/dos_materials.h` (`tools/gen_dos_mats.py`) |
| Paletta | a `bgrounds/pic%d.cmp` fejléce után | `bgrounds/picp%x.cmp` | `dos_pic_split` |
| Palettabankok | `BANKn` = 16·(n−1) | 10 + 16·(n−1) | `g_bank0` |
| Háttér | `pic%d.cmp`: RAW kép („mhwanh”, 32 B fejléc: BE szélesség, magasság, színszám) + 768 B RGB paletta + 640×200 | 640×200 nyers | `dos_pic_split` |
| HUD | `boutgfx/<név>.cmp` nyers képek, a méretük és a helyük a kódban, 320×200-as képernyőre | `boutgfx/*.pix` | `draw_hud_dos`, `ui_load_bout_dos` |
| Menük | 2D képernyők (`front/*.cmp`, `fighters/planets*`) | 3D szkript-VM | kész: `src/dosfe.c` (szoftveres 320×200, az eredeti állapotgép); a `fe3d*` nem használható |
| Fejkövetés | `0x26d79`: harc közben a koponya (14. csont) az X-tengely körül többletforgást kap: (az ellenfél mellkasa − a sajátja) magasság · 28,64 fok; lefelé kétszeres (kivéve a földön, 0x15. bájt & 0x3f = 3), legfeljebb −20 fok; a mozdulat 0x19. bájtjának 0x20 bitje kikapcsolja. Az alkalmazás: `0x2d5xx` (a csont X-forgásához adva) | nincs | kész: `fight_head_turn`, `ani_bone_matrix_x`, `Pose.head` |
| Sprite-effektek | nincsenek (`sfx/*.slb` nincs), így nincs teleport sem: a harcosok a kör elejétől látszanak | | kimarad (`g_tele = 0`) |
| Kör eleji kamera | `0x2a77f`: a `0x99f5b` táblából (forgás, szög a függőlegestől, távolság, sebesség) az 1. körben a 0. vagy 1. (felülről, 30 egység magasról), a többiben a 2–6. közül véletlenül; innen ereszkedik a megszokott nézetbe | a Turbóban a teleport takarja | kész: `camera_step` (`s_intro`), a port `ease` függvényével (lépésenként a különbség / sebesség) |
| Videók (`.brp`) | BRPP 1-es verzió | 2-es verzió | kész (`video.c`: PAL8/RLEF/RLED/AVCF/ALCD) |
| Zene | 31 sáv, Ogg Vorbis (44,1 kHz sztereó); harcban `3·aréna + 1` | 13 sáv, MP3; harcban `aréna + 2` | `music/trackNN.ogg` (libvorbisfile), `tools/copy_dos_music.py` |
| Harcosok | 9 (`fm1`–`fm9`) + low-poly `fl%d.dat` (4 MB-os mód); a 8-asnak nincs textúrája | 11 + Jerzan | a textúra opcionális |
| Arénák | 10 (0–9), padló: `floor_h/m/l%d` | 12 | |
| Megvilágítás | egy irányfény, `attenuation_c` = 1, a mátrixa RotY(35°) · RotX(25°) (`0x2d37f`); harcosanyagok (`0x14eee`): TX ka .45 / kd .35 / ks 0 / power 100 (árnyalótábla, 64 sor), BANK ka .05 / kd .3 / ks .99 / power 20 | felülről jövő irányfény, arénánkénti erősség (`0x4a4470`), más ka/kd/ks | `shade_of`, a fény a `render`-ben (`g_dos`); a fény y-komponensének előjele (a forgatás iránya) képről választva (`g_dos_ly`), `FX_LIGHTDIR=x,y,z` felülírja |
| Egyéb | `weapons/weapon01-04.dat`, `fonts/`, `front/colmap.tab`, `front/planets.tab` | | használva: `weapons/weapon01-04.dat` (lövedékek), `fonts/grnfont.cmp`; nincs használva: `fonts/hifont.cmp`, `fonts/letters.dat` (a 3D névbeíró betűi), `front/colmap.tab`, `front/planets.tab`, `front/box.dat`, `front/intro.dat/.pix` |

## A DOS-os FIGHT.EXE visszafejtése
- `tools/le.py`: LE-betöltő. Az objektumokat a báziscímükre rakja és alkalmazza a fixupokat, így a címek közvetlenül olvashatók.
  `python tools/le.py FIGHT.EXE fight_dos.bin` lapos képet is ír (bázis `0x10000`, Ghidrában raw binaryként betölthető).
  Objektumok: 1 = kód (`0x10000`, `0x60238` bájt), 2 = `0x80000`, 3 = adat (`0x90000`, `0x3e4d0` bájt), belépési pont `0x3bf50`.
- A Turbo címei (`docs/ROADMAP.md`, kódkommentek `0x4xxxxx`) itt **nem érvényesek**; a DOS-os megfelelőiket egyenként kell megkeresni.
- Ami eddig megvan:
  - `0x93ac8`: anyagtábla, `0x95b70`: darabszám, `0x2d0bf`: a másoló ciklus (BrMaterialAllocate).
  - Fájlofszet szerint bájtra egyező táblák: `COMBO_SCALE` (fájl `0x93283`), `REACT_NORMAL` (fájl `0x91c18`).
  - A `VICTIM_PARTS` bájtos tömbként van (fájl `0x93218`), a Turbóban int32.
  - Nem találhatók meg változatlanul: `REACT_MOVE`, `LIMB_SETS`, a kamera-előbeállítások, a létratábla – ezeket újra ki kell nyerni.

## Állapot
- Kész (1. lépés): laza fájlos betöltés (`pac_open` mappát is elfogad), DOS-os anyagok, paletta és háttér, a 9 harcos és a 10 aréna
  betölt, a harc fut (szimulátorban és képernyőképen ellenőrizve). A menük helyett egyből harc indul.
- Kész (2. lépés): a DOS-os kicsomagoló −1-es eltolása (`cmp_dos_bias`), és a HUD a DOS EXE szerint (lásd lent).
- Kész (3. lépés): zene Ogg Vorbisból, a harci sáv a DOS EXE szerint (lásd lent, „Zene”).
- Kész (4. lépés): Ghidra-dekompilálás, a menük állapotgépe, az eredeti főmenü és a meccsek indítása a menüből (`src/dosfe.c`).
- A harcmotor és az AI a Turbóból öröklött kód; a táblák, a kamera, a lövedékek, a pózeltolás stb. a DOS EXE szerintiek (részletek lent).

## Teendők (javasolt sorrend)
1. **Táblák és konstansok** a DOS EXE-ből: reakciók, ütésvonalak, kamera, AI, létra, ugrás, játékfrekvencia (a Turbo 48 Hz-e itt is áll-e).
   Eddigi ellenőrzés (`tables.h` értékei a FIGHT.EXE-ben, `tools/le.py`-val):
   - `REACT_NORMAL` (128 × i16): **azonos**, a DOS EXE 0x98418-tól.
   - `REACT_BLOCK` (128 × i16): **azonos**, a DOS EXE 0x98618-tól.
   - `REACT_BLOCK_ALL` (128 × i16): **azonos** a DOS EXE 0x98818-as táblájával. `COMBO_SCALE`: **azonos** (0x99a83).
   - **A találat (fdetect.c, `0x2990e`) a DOS-ban más, kész a portban (`f->dos`, `src/dos_tables.h`, `tools/gen_dos_tables.py`):** a reakciótáblát és a
     vizsgált testrészek listáját az áldozat mozdulatának osztálya (a mozdulat 0x16. bájtja, 0–3) és az állapotrekord műveleti kódja (0xff / 0xfd / 0xfe / más)
     választja; 11 tábla (0x98418-tól 0x200-anként; a Turbo három táblája a 0. osztályé), 11 lista (0x99a18..; a 2. osztályéból a fej, 14 hiányzik).
     A testrészek sorban: az átfedőnél a magasság (0,4 / 1,0 alatt) adja a zónát, és ha arra a táblában nincs reakció, a következő testrész jön.
     A 0xfe (a Turbóban sérthetetlen) itt egy csupa nulla táblát kap. A combo-jelző (`0xa4980`, a Turbóban a `REACT_MOVE` tábla) itt: minden új mozdulat törli,
     a sebző találat beállítja; a sebződés feltétele a reakció első rekordjának műveleti kódja ≠ 0xff (a Turbóban < 0xfa). Kábulás: a stun 75 fölött, ha az
     áldozat (már a reakció-mozdulatában) nem a földön van (osztály ≠ 3).
   - A `REACT_MOVE` táblát a DOS nem használja (a 0x93787-es egyezés véletlen). `VICTIM_PARTS` = a 0. osztály listája.
   - `LIMB_SETS`: a DOS-ban nincs ilyen tábla, a mozdulat 0x14. bájtja közvetlenül a támadó testrész (0–15, `0x295a5` / `0x2955c`); a port
     `LIMB_SETS` 0–15. sora pontosan ezt adja (a DOS-os mozdulatokban 16–23 nem fordul elő).
   - AI: a táblák (`AI_RANGE` 0x93840, `AI_MUL` 0x9384c, `AI_ATTACK_P` 0x938c4, `AI_DEFEND_P` 0x938cc, `AI_SIT_W` 0x9391c, `AI_MASH` 0x93927) **azonosak**.
   - AI: a pontozás, a rand-hívások sorrendje és a ringszél-vizsgálat egyezik a DOS-sal (`0x11dc9` think, `0x116fa` choose, `0x11bfa` defend). DOS-módban javítva: a közeli lövedékre védekezés,
     dobás közben csak a fordulás marad ki (nem az egész AI), a `prev` az előző hívásból marad. Ismert, nem javított eltérések: a wait/armed/ai_def a DOS-ban közös a két CPU-nak (a port játékosonként);
     minden AI-hívás elején `srand(timer)` (Watcom LCG; a port közös `rand()`); a threat-szkennelés terminátora `val==0 && ctx==0`; az AI rekordindexet ad vissza, a 0xc9-es op ilyenkor is indul; a kábulás bitje egész mérőt néz.
   - Létratábla: a DOS-os menük saját sorrendje kész (`ladder_init`, `0x1d53e`); a Turbo-féle a DOS-os módban nem fut.
   - Kamera: a DOS-ban több tábla van: `0x99b5d` (6 alapnézet), `0x99c07` (a mozdulatok kamerái, 66 elem: a Turbo 128-as táblájának a 15. elemtől
     kezdődő része, az 1. elemtől: a DOS n. eleme = a Turbo n + 15.; a 0. elem 90 / 87,18 / 3), `0x99f5b` (a kör eleji nézetek, kész). A mozdulat-kamerák kész (`DOS_MOVECAM`, `cam_set_preset`):
     a két harcos 0x21. bájtja közül a nagyobb; 0x30-tól a 8-as csoportból véletlen; az index mod 70; 0x80: a harcosra fókuszál (minden tengely), különben csak a
     forgás és a szög változik; sebesség 30. A tükrözés (`0x2a3d0`) kész, lásd lent a „Tükrözés” részt. Hátra van:
     a 6 alapnézet (`0x2a30d`) használata. Megállapítás: a `0x2a30d(0)` a `0x99b5d` 0. sorát (90 fok, 95, 3) állítja célként, és ezt hívja a
     mozdulat-kamera végén (`0x2d…`, a `DAT_00099b49` törlésénél). A portban ennek a helyén az automatikus képlet áll (`auto_pitch`, `auto_dist`). Ez
     eltérés, de nincs kipróbálva, melyik nézet látszik a DOS-ban a mozdulat után; ezt élő összevetéssel kell eldönteni.
2. **Menük** (lásd „Menük”): a DOS-os videókodekek (logók, bevezető, harcosválasztó előnézete), harcosválasztók, bolygóképernyő (3D),
   torna.
3. **Színezés**: kész a DOS-os anyagértékekkel és fényiránnyal (lásd az összevető táblát); a csillanás színe (most 127) tipp,
   a fény y-előjele képről választva.
4. Videók, low-poly mód, fegyverek: kész.

## HUD (fsupport.c, kész)
A képek betöltője `0x137bd` (beolvasás + kicsomagolás, méret nélkül). A kirajzoló `0x13a48(cél, forrás, szélesség, sorhossz, magasság)`:
a cél a 320 széles képernyő (`[0xb8484]` + y·320 + x), a 0 értékű pixeleket kihagyja. A 3D nézet teteje `[0xb82a0]+0x16` (harcban 0).
A port 320×200-as koordinátákban rajzol, 4:3-ra nyújtva (`ui_begin_dos`).

| Kép | Méret | Hely (x, y) | Megjegyzés |
|---|---|---|---|
| `panel` | 268×44 lap | keret: (0,0,134,24) → (2,3), (134,0,134,24) → (184,3) | `0x13f01` |
| névtábla | 48×10 a panelképről | P1 (8,17), P2 (264,17) | lapon x: `0x95d92`, y: `0x95d9c` harcosonként |
| életerőcsík | 98 px = 120 pont | P1 x=20, P2 x=202, y=5 | a kiürült részt a lap (0,24) sorából rajzolja rá (P1 balról, P2 jobbról) |
| menetjelző | 8×8 | P1 (64+8k,18), P2 (248−8k,18) | megnyert: lap (243,24), hátralévő: (251,24) |
| végzáró | 3×8, lap (259,24) | (64+c,18), (253−c,18) | `c` = `0x95d8e` (0); a port nem rajzolja |
| `timer` | 264×24, 24×24-es jelek | egyesek (159,1), tízesek (137,1) | `0x15eba`; 10. jel = végtelen (148,1) |
| `round` + `rndnumbr` | 130×28; 284×52 (két 26 soros lap) | (76,58); számjegy (212,59) | `0x15fe1`; jelek x/szélesség: `0x95da4`/`0x95dce` (1. lap), `0x95db8`/`0x95dd8` (2. lap) |
| `fight` | 180×46 | (66,90) | `0x1615f` (ugrótábla `0x16130`) |
| `ko` | 138×44 | (90,78) | |
| `ringout` | 252×40 | (32,80) | |
| `timeover` | 230×32 | (46,84) | |
| `draw` | 172×46 | (70,76) | a port még nem használja |
| `suddeath` | 180×64 | (70,68) | a fájl 800 bájttal hosszabb; a port még nem használja |
| `winner` | 188×36 | (68,128) | |
| `youwin` / `youlose` | 194×32 / 226×32 | (64,128) / (48,128) | |
| `pause` | 192×32 | (64,90) | `0x2dd53` |
| `continue` | 174×24 | (43,64) | `0x2cb01`; a port még nem használja |
| `combo` | 79×34 lap | P1 x=24, P2 x=220, y = 15 + animáció | `0x16543`: két 8 px-es számjegy + felirat (70 px); kész (`draw_combo_dos`) |
| óra (perc:mp) | `timer` jelek | (250, 170), (296, 170) | `0x16480`, külön módban (`0xa49c0`/`0xa49c4`); a port nem rajzolja |

A nem használt képekhez (DRAW, SUDDEATH, CONTINUE) a megfelelő játékmenet-ág is kell; ezek a menükkel együtt jönnek.

### Kombószámláló (`0x166b7`, `0x16543`; kész: `combo_tick` a `fight.c`-ben, `draw_combo_dos` a `main.c`-ben)
- Támadónként: a `0xb818c` a jelenlegi kombó találatai az első után; a sebző találat, ha az áldozat már reagált, +1, különben 0
  (`resolve_hit`, DOS ág). Amikor az áldozat már nem reagál, a kombó lezárul: a kijelzett érték (`0xb8194`) a számláló, a megjelenített
  szám = a találatok száma (+1), a kijelzés hossza 100 tick (`0xb8174`).
- A csúszás (`0xa4372`, fázis `0xa43c4`): 0..50 fölfelé, megáll, majd visszacsúszik 14-ig, aztán kicsúszik; a kirajzolt sor 15 + min(csúszás, 18),
  20 fölött a panel alá van vágva. A port 1 csúszási egységet tesz egy tickenként: a DOS-os lépés `0x982f6` az eltelt idő / a képkockánkénti PIT-idő (legalább 1), vagyis a kihagyott képkockákat pótolja; a portban a tick fix, így 1 a helyes (ellenőrizve a visszafejtett kódban).
- Teszt: `FX_COMBOTRACE=1` kiírja a lezárult kombókat (`combo P1: 2 találat`), `FX_COMBOSTOP=<n>` a képernyőkép-módban n tick
  után, amikor a számláló látszik, készít képet.
- Legjobb kombó: a meccs elején (a harc újraindításakor) játékosonként 0; a lezárult kombók közül a legnagyobb marad (`0xa185` / `0xa186`,
  a portban `best_combo`). A győztes meccs után (`dos_fe_return`, a DOS `0x1d623`) a két játékos legjobb kombója a TOP TEN listába kerül
  (`dosfe_combo_record`): a listában az első olyan hely, ahol a találat kisebb, mint a beszúrandó + 1; a sorok a rekordok közt léptetődnek.
  A lista a memóriában van, nem mentődik. A DOS-kód szerinti egyezést (a +1-es eltolás) nem próbáltuk ki élőben.

## Kiesés a ringből (saját javítás)
- A kiesés esése a Turbo szerinti (`ground`, a medence a szélen túl: a mélybe esik), de a test többi része még a dobogó fölött lehetett,
  így belesüllyedt a dobogó oldalába. DOS módban (`edge_slide`): ha egy ízület a dobogó teteje alá került, de még a ring területén van,
  a harcos a harc vonalán kifelé csúszik (5 cm-es lépésekben, tickenként legfeljebb 10-szer). Az eredeti DOS-os viselkedéssel nem vetettük össze.
- Teszt: `--demo --arena 1 --p1 1 --p2 4 --ticks -15 --screenshot ro.ppm` (a kiesés után 15 tickkel készít képet).

## Indító (launcher, a fxfighter.exe része)
- `src/launcher.c` (az FX Fighter oldalai) és `src/lui.c` / `src/lang.c` (a portok közös launcher-ablaka és nyelvi fájljai, a Walker portból:
  `D:\ai\workdir\walker-amiga\docs\launcher-howto.md`). Egyetlen exe: magában indítva (vagy `--launcher`-rel) a launcher, a Play `--play`-jel
  indítja újra a programot. Az első paraméterként mappát kapó hívás (tesztek) a launcher nélkül indul.
- A beállítások közösek a játékkal: `%APPDATA%\FXFighter\DOS\options.cfg` (`FX_PREFDIR` felülírja), `[fxfighter]` szakaszfejjel (a Windows-ini
  olvasóhoz). A játék `cfg_load` soronként olvas, a szám nélküli értékeket (nyelv, billentyűnevek, kontrollergombok) külön kezeli; a `cfg_save`
  (`cfg_write`) a meglévő sorokat megtartja és csak a sajátjait írja felül. A billentyűk (`key1..12`) SDL-névvel mentődnek (`C`, `Left`, `,`);
  a régi számos (DirectInput) értékeket a launcher induláskor névre cseréli (`key_names`), a játék mindkettőt érti.
- Oldalak: Display, Sound, Keyboard, Controller, Fight, Game, Language, Game files. A Fight a harc szabályai és a harci kiegészítések (a szabály
  szerinti hét oldal mellé: a Game oldalra nem fértek ki). Szűrők és CRT-effektek nincsenek: a harc 3D-ben, az ablak felbontásában készül.
- **Original:** minden kiegészítés ki (`msaa`, `fps`, `wide_fill`, `bank_match`, `bank_tex`, `tex_hd`, `boss_playable`, `ring_guard`,
  `input_buffer`, `challenger`, `quick_continue` = 0, `planet_software` = 1).
- **Kontroller:** `pad_punch`, `pad_kick`, `pad_pause`, `pad_back` (vesszővel elválasztott SDL-gombnevek; `main.c`: `pad_held`, `pad_in_list`).
- **Játékfájlok:** import `.iso`-ból vagy `.zip`-ből (a Windows `tar.exe`-je bontja ki), vagy a kiválasztott `FIGHT.EXE` mappájából; a lemezkép
  melletti `NN ….ogg` sávok a `music\trackNN.ogg`-ba kerülnek. Teszt ablak nélkül: `fxfighter.exe --import <iso>`.
- **Képek (ikon, háttér):** saját rajzolásúak, kódból (`tools/make_art.py`: sötét ring, zöld kiemelés, két sziluett; az ikon egy „F” a gyűrűben).
  Az eredeti játék grafikájából semmi nem készül, ezért a repóba és a kiadásba is mehetnek: `assets/launcher_scene.bmp` (a launcher a `data\`
  mappából olvassa az exe mellett), az ikon a `build.sh`-ban készül és kerül az exébe (a CI is így). A port neve: **Open Fighter** (launcher
  címe, ablak, androidos alkalmazás neve); az eredeti játék nevét nem rajzoljuk logóként.
- **FPS és üzenetek:** `src/overlay.c` (Windowson Segoe UI GDI-vel, Androidon Roboto a `GameActivity.renderText`-tel, GL-textúraként).
  `port_present()` minden kép végén (a `dosfe.c` is hívja). Ctrl+F11: FPS, Ctrl+F12: képmentés (`screenshots\*.png`).
- **Benchmark / hangolás:** `--benchmark` (Magnon–Ashraf gépi harc, képkockánként egy tick, szinkron nélkül; 90 bemelegítő, 1440 mért kép;
  `benchmark.txt`), `--tune <fps>` (öt részletességi fokozat, a leglassabb 5% alapján; `tune.txt`). `--export-textures`: minden textúra ki, rejtett ablakkal.
- **Nyelvek:** `lang\<kód>.txt` (launcher), `lang\game\<kód>.txt` (a port feliratai a játékban). A játék saját menüi képek, nem fordíthatók.
- Teszt: `FXDOS_LAUNCHER_TEST=1` (a bemenet nem állítja le a visszaszámlálást), `FXDOS_LAUNCHER_TEST_SHOT=<oldal>:<fájl.bmp>` (egy oldal képe,
  kilépés), `FXDOS_LAUNCHER_NOART=1` (nincs háttérkép-rajzolás), `FX_OVSHOT=<képkocka>:<fájl.png>` (a játék képe a feliratokkal).
- Verzió: `VERSION` a `src/launcher.c`-ben; Androidon a `versionName`/`versionCode` az `android/app/AndroidManifest.xml`-ben (együtt emelendők).

## Fekvő harcos a talajon (saját javítás)
- A talajszintet a legalacsonyabb csúcs adta (`lowest_joint`); fekvő harcosnál (a legyőzött, mozdulat stance 7) egyetlen kilógó testrész
  (Sheba 14-es, Venam 10-es, Cyben 14-es része) a talajon tartotta a testet, a többi rész 0,1–0,2 magasan lebegett. DOS módban a fekvő
  harcosnál a **második legalacsonyabb testrész** a talajszint (`lowest_support`; a medence ruhadarabjait itt is kihagyja). A kilógó
  rész ezért legfeljebb 0,06–0,2-vel süllyed a talajba. Az eredeti DOS-os viselkedéssel nem vetettük össze.
- Teszt: `FX_KO=1 FX_LIETRACE=1 fxfighter --demo --arena 1 --p1 1 --p2 2 --ticks -200 --screenshot x.ppm` részenként kiírja a legalacsonyabb
  csúcs magasságát a legyőzött harcosnál (`FX_KO`: a kép a KO után, nem csak kieséskor készül).

## Játszható főellenség (port-bővítés: `boss_playable`)
- A 9-es harcos (Rygil, az egyjátékos mód utolsó ellenfele) teljes adat (modell, textúra, mozdulatok, `f9.brp` videó), de a választón csak 8 portré van.
  A `boss_playable` kapcsoló (launcher: Fight oldal, „Playable boss”; alapból ki) bekapcsolva a választáskor a Fel gombot nyomva tartva (és ütés / rúgás) a 9-es
  harcos a választás: a név (RYGIL) és az ajtó-videó (`f9.brp`) átvált, a kijelölő keret eltűnik. Egy és két játékos módban is működik.
- A VS-képernyőn a 9-eshez nincs saját videó, ott az ablak üres marad (a név látszik); az egyjátékos módban a létra végén a saját fogja magát (tükörharc, `f9b.cmp`).
- Teszt: `FX_DOSFE_STATE=0x14 FX_DOSFE_INPUT="30:P1UP 30:P1PUNCH" FX_DOSFE_FRAMES=110 FX_DOSFE_SHOT=x.ppm` a `boss_playable=1` beállítással.

## Lövedékek (kész: `weapon_*` a `fight.c`-ben, `draw_weapons` a `main.c`-ben)
- Kik lőnek: Magnon `LAVA BREATH` (B, F+K, majd még egy K; fegyver 1), Venam `VENAM SPIT` (B, F+P, majd P; 2), Kiko `THROW STAR` (B, F+P; 3),
  Ashraf `FIRE BALL` (B, F+P; 4), Siren `ENERGY*` az ellenfele fegyverét (a 6-os harcos a másik játékos fájlját kapja, `0x2fb55`). Jake, Sheba,
  Cyben és a 9-es harcos nem lő. A GameFAQs- és pixcom-útmutatók ugyanezeket írják (Fireball, Throwing Star, Fire Breath, Acid Spit).
- Indítás: a mozdulat `0xd3` eseménye (`0x30539`); a lövedék fajtája a mozdulat fejlécének 0x18-as bájtja (`0xf0..0xf4`), a kiindulás a
  fejléc 0x14-es bájtja szerinti csont (kéz, Magnonnál a fej). Fajtánként (típus, sebesség tick/egység, hatótáv): f0 lehelet/energia (0, 0,1, 4,0),
  f1 csillag (1, 0,05, 6,0), f2 tűzgolyó (0, 0,05, 6,0), f3 köpés (2, ív 1,5, 20°-os kilövés, y = v·sin·t − 0,2943·t², vége z < −1),
  f4 láthatatlan (nincs ilyen mozdulat). A 0-s típus 5°/tick fázissal lebeg (±0,05) és 15°/tick-kel forog, az 1-es −13°/tick-kel forog.
- Találat (`0x2ffda`): ha a lövedék az ellenfél medencéjétől 1,5-en belül van (x és y külön), a lövedék doboza (fél oldal `fi+0x9c` = 0,1445) a
  végtagok helyett kerül a közös találatvizsgálóba (`hit_test_ex`); a sebzés `fi+0x98` (8, a 9-es harcosnál 30) a szokásos támadó- és
  védekező szorzókkal; az irány a `0xd3` rekord cond-jának felső két bitje. Találat után a lövedék eltűnik. Két lövedék (0,25-ös dobozok) kioltja egymást
  (`0x2ff11`). A kör elején nincs lövedék (`0x2fd05`).
- Siren elnyelése: az `0xdb` esemény (ENERGY2) élesíti (`absorb_armed`, a mozdulatindítás törli); élesen a lövedék elnyelődik: nem sebez, a fajtáját
  megjegyzi (`absorb_kind`, `0x9840e`), és egy lépésig az ellenfél "állása" 7 az átmenetek feltételeinél (`0x9840a`, `ost_override`). Az ENERGY5
  (fajta f0) a megjegyzett fajtát lövi vissza. Az ENERGY1 bemenettel az eredeti átmenettáblák szerint sem érhető el: a RETREAT-ből a `0x2600` (hátra + le + rúgás) a megelőző DUCK (`0x0400`) mögött áll, a KICK-ből a BACK KICK (`0x2202`) mögött (a KICK sora 7. kockánál); a REL4-ből csak ENERGY után jön. A CPU-s próbáknál (6 vs 7, 6 seed) a Siren sem választotta. Valószínűleg az eredeti halott/ritka ága, nem port-hiba, ezért az elnyelést
  csak erőltetett éleszéssel teszteltem (`FORCE_ARM=0` a szimulátorban); a teljes lánc végigpróbálva (Siren az 1. játékos, a szimulátorban `FORCE_MOVE="50:307"` kényszeríti az ENERGY1-et, a 2. játékos Ashraf tűzgolyója `FORCE_SEQ2="70:02:6,77:11:3"`): elnyelés (ENERGY2, nincs sebzés) → ENERGY3 → ENERGY5, a visszalőtt tűzgolyó eltalálja az ellenfelet (5 sebzés).
- A lövedék lépése az eredetiben `0x982f6` · (`0x95baf[sebesség]` / `0x95bc7`); a két érték azonos, így a lépés a kihagyott képkockák száma (≥1), a portban tickenként 1: pontos.
- Közelítések: az irány a harcos arca, a modell +Y tengelye néz előre;
  a találat nem használja a végtag-dobozok söprését; a CPU a közeli lövedékre védekezik (blokk, `weapon_near` = `0xb859e`).
- Teszt: szimulátor `FORCE_SEQ="61:02:6,68:11:3" FX_WPNTRACE=1 V=1 ./fs <játék> 7 2 400 7` (Ashraf), a Magnonhoz `61:02:6,68:21:2,72:20:3`, a Venamhoz
  `61:02:6,68:11:2,72:10:3`; `FORCE_SEQ2` a 2. játékosnak. Kép: `FX_SEQ="180:02:6,187:11:3" FX_WPNSTOP=10 fxfighter <játék> --demo --p1 7 --p2 2 --arena 7 --ticks 900 --screenshot x.ppm`.

## FLOOR DETAIL LOW = floor_l (kész)
- Az eredetiben a padlófájl neve `floor_%c%d` (`0x26a40`, `0x2d4a5`), a betű az `lmh` sztring (`0x13d58`) a részletesség szerint. A LOW (0) tehát
  a `floor_l%d.dat`: egy egyszerű, lapos ring (18 lap, ±5,1; a 6-os pályán 40 lap, ±7,6), a textúra a `floor_h%d.cmp` (floor_l%d.cmp nincs).
- A port a Turbótól örökölte a „0 = nincs padlómodell” szabályt (nincs leesés, a távolság 8,0-ra szorítva), ezért a LOW egyszínű felületet
  mutatott. DOS-on a menüben nincs „nincs padló” lehetőség: a 0 fokozat is betölti a `floor_l`-t, és a `no_floor` nem kapcsol be (`arena_load`).

## A póz 2 képkockával a számláló előtt jár (kész; GitHub #1)
- Hiba: Jake hátra + rúgása (RETREAT → `ROUND HOUSE KICK`, 130) nem talált. A találatvizsgálat a 22. képkockán fut, a láb viszont a klip
  24–25. képkockáján megy át az ellenfél fején; a 22.-en még 0,45-tel oldalt van.
- Ok: a DOS-os kód a klip képkockáit eltolva címzi. A betöltő (`0x16c52`, `0x16d3a`: `INC EAX`) a klip kezdetének `első + 1`-et tárol, a
  mozdulatindítás (`0x25c1e`, `0x263f8`: `INC EDX`) erre még 1-et ad, a póz (`0x2eb1e`) pedig `kezdet + számláló`. A mutatott póz tehát a klip
  `számláló + 2`. képkockája. A felső korlát (`vég − kezdet`) miatt a számláló `képkockák − 3`-ig megy, és a mozdulat ott ér véget (`0x12917`).
- Port: `Player.fbias` (DOS 2, Turbo 0); a `player_frame` ezzel olvas, a `check_end` és a tick végi korlát ezzel számol. Minden póz-olvasás a
  `player_frame`-en át megy (találat, talaj, kiesés, rajzolás), így mind együtt tolódik.
- Hatás: minden DOS-os mozdulat találata a szerzői szándék szerinti pózban dől el. Jake sima rúgása (`KICK`, 11. képkocka) eddig épp csak a
  gyomrot érte (HIT STOMACH), most a fejet (HIT HEAD LEFT), ahogy az animáció mutatja; a ROUND HOUSE KICK fejen talál (HIT HEAD RIGHT).
- Teszt: `FORCE_SEQ="61:01:70,170:02:30,173:20:3" V=1 FX_TRACE=1 ./build-win/fs.exe <játék> 4 2 300 7` (előre fut, majd hátra + rúgás).
  A szimulátor DOS-os adatokon mostantól a DOS-os szabályokkal fut (`f.dos`; `DOS=0` kikapcsolja). `JOINT=<rész>` tickenként kiírja az
  1. játékos testrészének helyét, `FX_BOXTRACE=1` a találatvizsgálat dobozait.

## Lapos színek a textúra bőrszínéhez (port-kapcsoló)
- GitHub #2 („Strange textures”): Jake háta (Thorax) és két keze `BANK3` anyagú, vagyis lapos szín, nem textúra. A DOS-os anyagtábla
  (`0x14eee`) szerint a `BANK` fényezése ka 0,05 / kd 0,3 / ks 0,99, a `TXBANK`-é ka 0,45 / kd 0,35 / ks 0: a lapos rész a palettabank
  (32–47) sötétebb, vörösebb végéről kap színt, míg a textúra bőre főleg a 40-es index. A textúrázott bőr és a lapos rész színe ezért eltért.
- Kapcsoló (`bank_match`, harc közben F8, a launcherben is; alapból be): a kezek lapos `BANKn` anyaga és a mellkas (Thorax) lapos bankjai, ha a
  harcosnak van `TXBANKn` textúrázott anyaga (a többi lapos rész, pl. a Ashraf-mellény vagy a haj, az eredeti marad), a textúralap egy színhelyes texelét kapja (a bank leggyakoribb indexe a rész saját 64×64-es csempéjén, egyszínű 3×3-as
  helyen) és a textúrázott anyag fényezésével rajzolódik. Így a lapos hát, kéz és haj a saját bankja textúrájának színe, és nem fényes
  (a lapos `BANK` fényezésének ks 0,99 csillanása szűnik meg). Fontos: a bankok harcosonként mások (Kikónál a hát `BANK3` = bőr, a kéz és a haj
  `BANK6` = ruha), ezért bankonként kell párosítani, nem egy „bőr” bankot választani. A fényezés (ka, kd) szorzója `bank_scale`
  (százalék, alap 100; a launcherben nincs). Kikapcsolva az eredeti lapos szín. Az eredeti DOS-os színnel élőben nem vetettük össze.
- Generált bőrtextúra (`bank_tex`, harc közben F9; alapból be): a lapos bőr-lapok egyetlen texel helyett egy 64×64-es, ismétlődő, generált
  textúrát kapnak (`gen_skin_tex`): a bank leggyakoribb indexe körül ±2 index, lassú nagy foltok (izom-árnyalat) és finom szemcse; a
  textúrakoordináta a lap normálisa szerinti sík vetítés a modell koordinátáiból (a lapos lapok saját UV-je nem használható). Kikapcsolva
  (F9, vagy a launcher „Generated skin texture” jelölőnégyzete) az egyszínű texel marad. A generált textúra csak a harcos bőrére kerül (a bank = a nyak anyaga): a kesztyűre (Kiko keze) és a koponyára (14: haj) nem, ott az egyszínű texel marad.
- Teszt: `FX_MATTRACE=1` részenként kiírja az anyagok lapszámát.

## Textúrák kimentése és cseréje (HD csomag, port-bővítés)
- Export (`tex_dump`, alapból ki; a launcherben „Export textures”, vagy `FX_TEXDUMP=1`): a program induláskor az összes textúrát
  palettával kiszínezett PNG-ként a játék gyökerében lévő `textures_dump\` mappába menti (`dump_all_textures`; most 51 fájl).
  A fájlnév a `.cmp` neve `.tga`-val: `f4.tga` (Jake), `f4b.tga` (a második ruha), `floor_h3.tga` / `floor_m3.tga` (padló), `pic3.tga`
  (640 széles háttér). Mellettük a port saját, generált bőrtextúrái (`bank_tex`): `f4_skin3.tga` = Jake bőre (a 3. palettabank), 64×64.
  A harcos lapja a saját otthoni arénájának palettájával készül (az n. harcos az n. arénában lakik). A már meglévő fájlt nem írja felül,
  így a módosított fájlokat érdemes a `textures\` mappába másolni, és ott szerkeszteni.
- Csere (`tex_hd`, alapból be; launcher: „Use replacement textures”): ha a játék gyökerében van `textures\<név>.png` (vagy `.tga`; a PNG előnyt élvez), a program azt tölti be
  az eredeti helyett, bármilyen felbontásban (pl. 1024×1024 a 256×256 helyett; a nem kettőhatvány méretet átméretezi). Elfogadott formátum:
  24/32 bites TGA, tömörítetlen vagy RLE, alulról vagy felülről kezdve. A nagy lapok mipmapet kapnak. A csempék elrendezése (4×4 darab 64×64-es
  rész a 256-os lapon) arányosan ugyanaz kell maradjon, mert a modellek UV-je ehhez van szabva.
- Figyelem: a harcosok textúrája az aréna palettáját használja, így az eredetiben arénánként kicsit más az árnyalatuk (átlagosan ~8/255
  eltérés). A cseretextúra színei rögzítettek, ezt az árnyalást nem kapják meg. Az export az első betöltött aréna palettájával készül.
- A lapos bőrszín-igazítás (`bank_match`) a cseretextúrából veszi a színt (normalizált UV). A generált bőrtextúra (`bank_tex`) az eredeti
  palettás lapból készül, de ez is cserélhető: `textures4_skin3.tga` (bármilyen méretben, ismétlődő mintaként rajzolódik a hátra, nyakra, kézre).
- Bőr a textúralapba (`tex_hd` be): a harcos lapjának azon csempéi, amelyeket egyetlen textúrázott rész sem használ, és egyszínűek
  (a lapos BANK-részek: kéz, nyak; Jake-nél a 2-es és a 10-es), a nyak bankjának generált bőrmintáját kapják (`paint_fighter_sheet`).
  Így a kimentett lapon már ott a bőr, és egy HD-csomag készítője a lapon szerkeszthet.
- Két változat mentődik: `textures_dump\orig\f4.tga` az eredeti, `textures_dump\f4.tga` a bőrös lap. A `tex_hd` kapcsoló dönti el,
  melyik töltődik be: be = a bőrös (vagy a `textures\` csere), ki = az eredeti lap.
- Kód: `tex_indexed`, `tga_write`, `tga_read`, `upload_rgba`, `dump_all_textures`, `fighter_skin_prepare` a `main.c`-ben.

## Zene (kész a harci részre)
- A CD-lejátszás MSCDEX-en át (int 2Fh, `0x1510`): `0x33690(meghajtó, sáv)` indít, `0x3378c` újraindítja, ha véget ért
  (automatikus ismétlés; a `-r` kapcsoló kikapcsolja), `0x338ee` leállít; a közös belépő `0x3389b(sáv)`:
  `sáv > 0` lejátszás, `< 0` leállítás, `0` = nem vált. Az aktuális sáv: `0xb88dc`.
- Harc (`0x1e31e`, `0x1e9db`, `0x1f051`): `3 · (aréna − 1) + 4`, az aréna (`0x983da`) 1–9 (`0x148e0` 1 alá nem engedi),
  vagyis a hosszú sávok: 4, 7, 10, 13, 16, 19, 22, 25, 28.
- Menük: 2 (`0x1db6c`…, `0x1b556`), 3 (`0x1edcc`, `0x1e161`, `0x1e954`), 30 (`0x1c7ec`), 32 (`0x1e35b`),
  `3·n + 5` (`0x1eb55`, egy menüválasztás szerint). A rövid sávok (`3·n + 5`, `3·n + 6`, 29, 31) pontos helye a menükkel együtt jön.
- A port: `music/trackNN.ogg` (vagy `.mp3`), libvorbisfile, ismétléssel; a CD-rip OGG-fájlait a `tools/copy_dos_music.py`
  másolja át újrakódolás nélkül. Teszt hangkimenet nélkül: `FX_MUSICTEST=<sáv>` (dekódol 5 mp-et és kilép);
  `FX_AUTOTEST=1` mellett a program kiírja az indított sávot (`music: track N (ogg)`).

## Menük (ftitle.c és társai; `src/dosfe.c`)
A menüket az eredeti szoftveresen rajzolja egy 320×200-as, 8 bites rajzpufferbe, amit a `0x16e48` (BRender double buffer, eszközfüggvény
`0x653c0`) a képernyőre **másol**: egyetlen puffer van, a tartalma megmarad a képkockák között (ezért elég pl. a választó hátterét egyszer kirajzolni).
A port ugyanígy dolgozik: `dosfe.c` egy rajzpufferrel, palettával és az eredeti kirajzolókkal; a kimásolt kép textúraként kerül ki, 4:3-ban.
A képernyők blokkoló ciklusok, mint az eredetiben; a meccs idejére a vezérlés visszakerül a főciklushoz (`dosfe_run` ↔ `ST_FIGHT`).

### Visszafejtő környezet
- Ghidra 12.2 fej nélkül: `D:\ai\workdir\Fx Fighter\tools\ghidra_dos.bat import|export` (a lapos képet tölti be, bázis `0x10000`).
  Szkriptek: `tools/ghidra/SeedDos.java` (Watcom `__watcall` konvenció: EAX, EDX, EBX, ECX; függvénykezdetek; adatmutatók a fixupokból),
  `tools/ghidra/ExportDos.java` (hivatkozások, `names.txt` szerinti nevek, a `__CHK` verem-ellenőrző kiiktatása, cdecl-felismerés, export).
  Kimenet: `D:\ai\workdir\Fx Fighter\decomp\fight_dos_decomp.c` és `fight_dos_asm.txt` (1066 függvény). Az ismert nevek: `tools/ghidra/names_dos.txt`
  (az exporthoz a `decomp\names.txt`-be kell másolni). Egy függvény kiírása: `tools\fn.sh <név vagy cím>`.

### A felső szintű állapotgép (`0x1d915`, állapot: `0xa445c`)
| Állapot | Mi történik | Függvények | A portban |
|---|---|---|---|
| 9 | logók: `gte.brp`, `front/gtecopy.cmp` (2 mp, úsztatva), `argonaut.brp` | `0x1bdec` videó, `0x1ba66` kép | **kész** |
| 0xb, 0x21 | bevezető: `welcome` hangbank, `kw_1.brp`, 1 mp, `cuts.brp` (CD 2-es sáv) | | **kész** |
| 0xd | főmenü, CD 2-es sáv | `0x17fd4` | **kész** |
| 0xe | bemutató: P1 körbejár 1–8, P2 véletlen, aréna = P1 (1/16: 0), 7-es nehézség; előtte harcos-ismertető (`0x1c194`, `playinfo.cmp` + `f%d.brp`), utána rekordtábla (`0x1cf93`) és `intro1–8.brp` / `credits.brp` | `0x2d5ae(1,1)` | a harc és az utána jövő videó kész; az ismertető és a rekordtábla hiányzik |
| 0xf | beállítások | `0x22dda` | kész a BOUT OPTIONS, a DETAIL LEVELS és a KEYBOARD; a JOYSTICK nincs (lásd lent) |
| 0x14 | 1 játékos: CD 3; harcosválasztó (`0x241ef`, `select1p.cmp` + `f%d.brp`), ellenfelek sorrendje `0x1d53e` = 7, 6, 2, 5, 3, 8, 4, 1, 9; meccs előtt bolygóképernyő (`0x236d8` / `0x16f11`, 3D); aréna = az ellenfélé; győzelem után `px%d.brp`, 8 győzelem után `win.brp` + `pxan.brp` → 0x20; vereség: folytatás (`0x2c680`), `lose.brp` | | kész: választó, bolygóképernyő (az ellenfél választása), meccs előtti VS-képernyő, sorrend, meccsek, folytatás (4 kredit), a bolygórobbanás- és a záróvideók |
| 0x15 | két játékos: CD 3; választó `0x24b22` (`select2p.cmp`); meccs után folytatás, statisztika (`0x1c79b`) | | kész: választó (hendikeppel), VS-képernyő, meccs, folytatás, statisztika, utána újra a választó vagy a főmenü |
| 0x16 | torna: nevezés `0x19ceb` (`register.cmp`), ágrajz `0x1aaec` (`tree.cmp`), rangsor `0x1b4fb` (`tourrank.cmp`) | | kész (`tour_*`) |
| 0x20 | befejezés: CD 31, rekord-névbeírás `0x311d8` (3D betűk), `credits.brp` | | a videó kész, a névbeírás 3D jelenete kész (`dos_name_scene` a `main.c`-ben) |

Egy `0x2d5ae` hívás egy menet; az eredménye 1 = a meccs folytatódik, 2 / 3 = a P1 / P2 **vesztette el** a meccset, −2 = megszakítva.
Az 1 játékos módban a győzelmek száma `0x96879`, a legyőzöttek bitjei `0x967f0`; a játékos kreditjei `0x9a1de` (4).

### Főmenü (`0x17fd4`, kész)
- Képek: `front/doors.cmp` (320×200 RAW: az ajtók és minden keretelem egy lapon), `front/barrel.cmp` (112×128: a henger palástja, 8 pont × 16 sor).
- Hangbank: `title` az 1-es és 2-es helyen (`0x32430`), lejátszás `0x32a11(bank, sorszám)`.
- Fázisok: 1 ajtónegyedek a sarkokból (3 px/lépés), 2 oldalsó elemek, 3 felső/alsó elemek (2 px/lépés), 4 palettavillanás (`0x1d233`) és az FX logó,
  5 várakozás 0x37 lépésig, 6 a FIGHTER felirat, 7 a henger feljön (y 240 → 140) és a kijelölt pontra fordul.
- A darabok kirajzolója `0x17ee5(x, y, forrás, szél, 320, mag, xirány, ylépés)` → `0x13b23` (0 = átlátszó, vízszintes/függőleges tükrözés).
- A henger `0x18ef3`: soronként a `0x16e91` görbülettábla szerinti textúrasor, a szélek felé a 0x76–0x80 színek sötétítve.
  A menüpontok felirata a 0x70+n színnel van rajzolva: a kijelölté fehér, a többié fekete (`0x18d3c`).
- Bemenet `0x201e8`: a két játékos bemenetéből fel 0xc8, le 0xd0, bal 0xcb, jobb 0xcd, ütés/rúgás 0x39; ismétlés 0x30888 órajelenként (1/6 mp).
  Esc a QUIT pontra ugrik. 10 000 000 órajel (8,4 mp) tétlenség után bemutató (0xe).
- Időzítés: PIT-órajel (1 193 180 Hz, `0x34c5f`); a lépés a játéksebesség egysége (`0x95baf`: 24800, 20800, 17500, 15500; alap 24800 = 48 Hz).
- A rekordtábla-görgetés a főmenüben (`0x30d17`) halott kód (`0x95df0` sosem 0).

### Képek és adatok a menükhöz
- `select1p`, `select2p`, `seltvs`, `configmn`, `playinfo`, `register`, `hiscore`, `statistx`, `tourrank`, `tree_fg`: 320×400 RAW, felül háttér, alul sprite-lap.
- `fighters/planetch.cmp`: 392×32, a 9 arckép és a kijelölő keret; `planetpa.cmp`: 320×57 panel; `planettl.cmp`: 200×14 „CHOOSE YOUR OPPONENT”;
  `fonts/hifont.cmp`: 320×28, `fonts/grnfont.cmp`: 320×24; `front/keytable.cmp`: billentyűnevek, 10 bájtos rekordok.
- 3D: `fighters/planets.dat` / `planets4.dat` (bolygók: MOON, CYBEN, ASHRAF, SIREN, JAKE, SHEBA, VENAM, MAGNON, KIKO, KWONDO, SUN),
  `fonts/letters.dat` (3D betűk), `front/intro.dat`, `front/planets.tab` (árnyalótábla).
- Videók (`fight/video/*.brp`): lásd lent, „Videók”.

### Videók (BRPP 1-es verzió, kész: `Vid8` a `dosfe.c`-ben)
- Konténer: `BRPP`, folyamszám, majd folyamleírók (`BVID`: sorszám, …, 16 bájt: képkockaszám, szélesség, magasság, 8 bit), utána darabok:
  folyam (u32), időbélyeg ms (u32), méret (u32), adat. Hang nincs (a hangot a CD és a hangbankok adják).
- Darabok (`0x346cf(darab, kép, formátum, palettaeltolás)`):
  - `PAL8`: u16 első szín, u16 darab, RGB hármasok → a DAC (első + eltolás).
  - `RLEF` / `RLED` (`0x3469c`): (darab, érték) párok; darab = 0: `érték` pixel kihagyása (az előző kép marad), különben `darab` × (érték + eltolás).
  - `AVCF` (`0x34621`): 256 × 4 bájtos kódkönyv (bal felső, jobb felső, bal alsó, jobb alsó), utána 2×2-es blokkonként egy index.
  - `ALCD` (`0x34593`): kódkönyv, utána blokkonként egy bit (a bájtok felső bitjétől; a szélesség·magasság/32 bájt), majd az 1-es bitekhez egy-egy index.
- Teljes képernyős lejátszó `0x1bdec(név, ismétlés, megszakítható, min. mp)`: 15 képkocka/mp (`0x1369d` órajel), a kép a képernyő közepén;
  bármelyik gomb megszakítja a megadott idő után. Ha `0x9707b` be van állítva, az elején megszólal az 1-es bank 1-es hangja.
- A választók ablakában 30 képkocka/mp-cel megy (`0x9b4e` órajel), 0x80 (P1) / 0xc0 (P2) palettaeltolással (a videók 64 színűek).
- `FX_NOVIDEO=1` kikapcsolja a teljes képernyős videókat.

### Harcosválasztók (`0x241ef` egy játékos, `0x24b22` két játékos; kész)
- Kép: `front/select1p.cmp` / `select2p.cmp` (320×400): a háttér a lap tetején (1P: 168 sor a képernyő tetejére; 2P: 127 sor a 34. sortól),
  a 168. sorban a nyolc 40 px-es arckép (`0x23c6e` körbeforgatva rajzolja), a 200. sortól a betűk (`0x96990` leíró: jelenként hely és szélesség, 14 magas),
  a 228. sorban a P1 / P2 keret (40×36) és az ablak ajtaja (két 48×96-os szárny).
- 1P: az arcképsor y = 162, a kijelölt a 80. oszlopnál (keret: 80,158); az ablak (80,25), a videó (88,25); név középre a (127,2) körül, óra (259,31).
  A harcos = (eltolás/40 + 2) mod 8 + 1.
- 2P: a P1 sora y = 1 (kijelölt: 40. oszlop), a P2-é y = 162 (240. oszlop); ablakok (12,50) és (212,50), videók x = 20 / 220; nevek y = 148;
  óra (160,54); hendikep-számjegyek x = 135 / 172, y = 96 (fel/le állítja, 0–7, alap 3; `0x97d16`).
- Az ablak videója a kijelölt harcosé: léptetéskor az ajtó bezárul, a mostani videó végén töltődik be az új, és az ajtó kinyílik.
  Javítva: a videó órája (`next`) 0-ról indult, a 32 bites, óránként körbeforduló PIT-időnél fél óránként `now − 0 < 0` lett, így a videó
  nem indult el, és az ajtó az első nyitás után nem nyílt ki újra. Most a képernyő kezdetének idejéről indul.
- Teszt: `FX_DOSFE_STATE=0x14 FX_SELTRACE=1` 3 mp-enként jobbra lép (5-ször), és kiírja az ajtó és a videóváltás állapotát.
- Játékosonként (`0x97d61`…): betöltendő videó, eltolás és cél (40 px egy harcos, 2 px/lépés), az ajtó állapota (1–3 nyílik, 4–6 csukódik; `0x23de9`),
  szélessége (6 nyitva, 48 zárva), „választott” jelző. Léptetéskor az ajtó becsukódik, a futó videó végén töltődik be az új harcosé, és újra kinyílik.
- 31 mp visszaszámlálás (`0x234332d` órajel); lejártakor az ajtók becsukódnak és a kijelölt harcos lesz a választott. Választás után 2 mp-cel lép tovább.
  Esc: vissza a főmenübe. A 9-es harcos (RYGIL) nem választható.

### Folytatás (`0x2c680`, kész: `dcont_*` a `main.c`-ben)
- Nem külön menükép: a harc jelenete fut tovább (a szimuláció bemenet nélkül megy, a vesztes fekszik), fölötte a `boutgfx/continue.cmp`
  (43,64) és a hátralévő másodpercek a körszám-jelekkel (`0x15fe1(62, 220, mp, 0)`: a tízesek az 1., az egyesek a 2. lapról), a panel és az óra.
- 14 mp (`0xfeccca` órajel), CD 29-es sáv. A vesztes ütés gombja: folytatás; a rúgás 0,25 mp-cel előrébb hozza a határidőt (0,125 mp-enként);
  Esc vagy a lejárat (a 00 után még egy másodperc): nincs folytatás.
- A kamera lassan mozog, öt változat (a hívó `rand % 5`-öt ad): `rotn` −0,1 / +0,1 fok lépésenként, `dist` +0,01, vagy a kettő együtt
  (`0x99b11` rotn, `0x99b15` elev, `0x99b19` dist; állandók `0x915d8`…). A portban a forgás pontos; a távolodás ringből kiesés után (0x41-es nézet) pontos (a nézet célja csúszik), egyébként a port kameranagyításán át megy (közelítés).
- Egy játékos mód: csak akkor jön, ha a játékosnak van kreditje (`0x9a1de`, induláskor 4); a folytatás egy kreditbe kerül, és ugyanaz az ellenfél jön újra.
  Két játékos módban a kredit nem fogy; folytatás után újra a választó, különben a főmenü jön (mindkét esetben a statisztika után).
- A kamera kezdőnézete (`0x2a77f` → `0x2a595`, a `0x99c07` tábla 12 bájtos sorai): ha a vesztes a 97-es mozdulatban van (RO DEADNESS, ringből kiesett),
  a 0x41-es (65.) vagy 0x40-es (64.) elem (`0x9a1d7` számláló: 0 → 0x41; a port mindig a 0x41-est veszi), különben a kamerabájt 0x80 bitje (0 = automatikus nézet).
  A mozdulat-kamerák ezután nem írják felül. Kész (`dcont_start`); a `0x9a1d7` számlálót a port nem követi.
- Teszt: `FX_DOSCONT=y` (1 mp után folytat) / `n` (azonnal nem), `FX_DCONT_SHOT=<ppm>` képet ment a folytatás alatt.

### Statisztika (`0x1c79b`, `0x1d789`; kész: `stats_screen` a `dosfe.c`-ben)
- Kép: `front/statistx.cmp` (keret, a szövegmező a (8,8) ponttól 304×176, 0x37-es színnel kitöltve), CD 30-as sáv.
- „Terminál” (`0x19170` beállítás, `0x191c8` kurzor + szöveg, `0x19573` kiírás, `0x198c7` fénylés): 38×23 jel, 8×8-as jelek a lap 200. sorától
  (40 jel egy sorban, a szóköztől; a jel háttere 0x37, a betű 0x20-as szín). Képkockánként egy jel íródik ki (`0x1369` órajel a jelek között),
  gombnyomásra a többi azonnal; a kurzor (0x7f jel) a szöveg végén villog; a kurzor előtti 32 pixelen a 0x20-as szín 0x21–0x27-re fényesedik
  (a 32 elemű tábla `0x96cca`; az eredeti a sor elején és kész szövegnél túlolvas rajta, a port a mögötte lévő bájtokkal együtt veszi át).
- Tartalom: STATISTICS; PLAYER 1 / PLAYER 2; W L oszlopok harcosonként (1–8), TOTAL; a bajnoknál CHAMPION! vagy „n WINS” (egymás után nyert meccsek,
  `0x9a181` / `0x9a183`); „F1 - RESET STATISTICS”. F1 töröl, más gomb továbblép.
- Az adatok: `0xb7fbc`, játékosonként (2 × 0xd8) és harcosonként (0x18) rekord: győzelem, vereség (2 short), utána menetenkénti számlálók (nem látszanak).
  A `fight/statinfo.dat` ugyanez kódolva (bájt = ~(b − 7)); a port bekapcsolt AUTOSAVE STATS mellett menti (lásd „Beállítások”), a menetenkénti számlálókat nem vezeti.

### Meccs előtti képernyő (`0x236d8`, kész: `vs_screen`)
- `front/seltvs.cmp` (VS felirat, két ablak), a két harcos videója (54,40) és (186,40), 0x80 / 0xc0 palettaeltolással, 30 képkocka/mp;
  a nevek a 95. és a 223. oszlop közepére, y = 17 (`0x230f4`). 3 mp (`0x369999` órajel) vagy gombnyomásig. Minden meccs előtt (1P és 2P).

### Bolygóképernyő (`0x16f11`, képkockánként `0x17739`; kész: `planet_screen`)
- Az egy játékos mód minden meccse előtt (a folytatás után is): a játékos a még élő bolygók közül választja a következő ellenfelet;
  Esc: a sorrend szerinti ellenfél. A 9-es (RYGIL, KWONDO bolygó) csak akkor jön, ha mindenki más legyőzve (akkor a választás le van zárva).
- Jelenet (BRender): `fighters/planets.dat` (a hardverkímélő módban `planets4.dat`); a modellek eleve a helyükön vannak (a Nap az origóban).
  A szereplők listája a fájl fordítottja (BrActorAdd az elejére fűz): 0 = OKWONDO, 1 = NKIKO, 2 = MMAGNON … 9 = FDUMMY; a PSUN a gyökérben áll.
  Az első 10 szereplő az Y tengely körül kering (`BrMatrix34RotateY`), lépésenként `0x967b0` fokkal (0,41 … 0,15).
  A legyőzött harcosok bolygója nem látszik (a szereplő típusa NONE). Választás → szereplő: `0x96787` = 2, 4, 3, 5, 1, 6, 7, 8, 0.
- Anyagok: PLANETS1–8 megvilágított színrámpa (ka 0,55, kd 0,2, 16 szín a bankban), pontfény a Napban; THESUN: a `fighters/planets.cmp` (256×256) textúra fény nélkül.
- Kamera (`main_camera`, `0x96790`): perspektivikus, 45°, hither 0,1, yon 150, aspect 1,46. A célpont (a kijelölt modell csúcsainak átlaga) és a
  távolság (0,35–3,35, kezdetben 5, fel/le ±0,5) lépésenként 0,075-ös súllyal közelít. A kamera mátrixa `T(r, y, távolság) · RotY(θ)`,
  ahol r a célpont vízszintes távolsága, θ = atan(x/z) (z < 0: −π) − π/2 fokban + a bolygó keringési szöge.
- Rátétek: a `fighters/planetsb.cmp` (640×200) panoráma a −θ-val görgetve, 11 sorral lejjebb (`0x157f5`); `planettl.cmp` cím (63,6),
  `planetpa.cmp` panel (y = 144), arckép a `planetch.cmp`-ből (22,154), célkereszt (144,84); a bolygó leírása a FIGHT.EXE-ből
  (`0x95e7e`, 9 × 256 bájt; a port a „Inferno  :” szöveg alapján keresi meg) a terminálban (29 oszlop, `fonts/grnfont.cmp`, 0xa5 háttér, (67,152)).
- A port a jelenetet szoftveresen rajzolja a 8 bites képpufferbe (z-puffer). Az eredeti szerint: a fény pontfény az origóban (a Nap; a fény-szereplő típusa 0,
  `attenuation_c` = 1, gyengülés nélkül), a PLANETS1–8 anyag fényezett, simított színrámpa (flags 5: ka 0,55 + kd 0,2 · N·L, a rámpán 16 szín, csúcsonként, a
  rámpaindex interpolálva); a sarkok normálisa a simítási csoportok szerint (BrModelPrepare: a csúcsot használó, közös csoportú lapok normálisainak összege,
  a 0-s csoport lapos; ez Kwondo bolygóján, az állomáson számít), a lapok iránya a körüljárásból. A THESUN a `planets.cmp` textúra fény nélkül (a `0x16f11`
  a flagjeit 0-ra állítja), affin. A `front/planets.tab` (64 × 256 árnyalótábla) a PLANETS és a THESUN anyagé, de a PLANETS anyagot egyik modell sem használja,
  a THESUN pedig fény nélküli, így nem kell. A `planets4.dat` csak 4,5 MB alatti memóriánál (vagy parancssori kapcsolóval) jön, a port mindig a `planets.dat`-ot tölti.
  Ami nincs meg: a BRender raszterezőjének pontos szabályai (fixpontos interpoláció, kitöltési szabály). Teszt: `FX_DOSFE_STATE=0x29 FX_DOSFE_PLANET=<0..8>`.
  Port-bővítés (az alapértelmezés): a bolygók GL-ben, az ablak felbontásában (`planets_gl`): a lap három rétegből áll (`render_page`): alul a panoráma
  (`g_under`), rá a 3D jelenet, felül a rátétek (a lap 0-s színe átlátszó). A fény és a rámpa ugyanaz, de a szín a rámpán folytonos (a két szomszédos
  palettaszín keveréke), a Nap textúrája szűrt (mipmap). `FX_SWPLANETS=1`, vagy az indítóban a „Planets in software” jelölőnégyzet (`planet_software=1` az `options.cfg`-ben): az eredeti szerinti szoftveres, 320×200-as raszterezés.
  `FX_NOPLANETS=1` kihagyja a képernyőt.

### Beállítások (`0x22dda`; kész: `config_screen` a `dosfe.c`-ben)
- Főmenü: `front/configmn.cmp` (paletta is), CONFIGURATION (95,4), az öt pont x = 95-nél, y = 50 + 13·i (`0x22bfe`): BOUT OPTIONS,
  KEYBOARD, JOYSTICK, DETAIL LEVELS, MAIN MENU. Fel/le körbeforog, Space/ütés választ, Esc vagy a MAIN MENU vissza.
  A kijelölt pont villog: `(idő >> 14 & 31) < 15` alatt 1-es színnel.
- Betűkészlet (`0x96880`): 10 pixel magas jelek a betöltött kép `0xfde0`. bájtjától (a 200. sor 192. oszlopa, 320 széles lap),
  a jelek helye és szélessége a leíróban; a szín a nem 0 pixelhez adott 8·szín (`ctext`).
- BOUT OPTIONS (`0x20569`, kép: `front/configsc.cmp`, a palettát nem cseréli): TIME 30/60/90/00 (végtelen), ROUNDS 3/5/7
  (`0x9396a` = 1..3, a győzelemhez `+1` kell), LEVEL 0–7, GAME SPEED * – **** (`0x95baf`: 24800, 20800, 17500, 15500 PIT-órajel
  képkockánként, ez a menük léptetése is), AUTOSAVE STATS, SOUND VOLUME és CD VOLUME 8 fokozatban (`0x97652`: 0x00–0x70,
  `0x9765a`: 0x00–0xff; váltáskor azonnal hallható). Feliratok `0x97582`, értékek `0x971c0` (0x1a bájtos rekordok: szöveg, x, y, szín),
  az értékek darabszáma `0x9709c`.
- DETAIL LEVELS (`0x20b34`): játékosonként DETAIL LOW/HIGH (`fl%d` / `fm%d` modell), SHADING, TEXTURES; FLOOR FLAT/TEXTURED/PERSPECTIVE,
  FLOOR DETAIL LOW/MEDIUM/HIGH, SCREEN FULL/WIDE (feliratok `0x9786a`, értékek `0x97662`, darabszám `0x970bc`).
- Mindkét lap alján négy gomb (`0x97118`, a képfájl 200. sora alatti lapról normál / kijelölt / lenyomott kép): LOAD (`config.def`
  visszatöltése), SAVE (alkalmaz és ment), RESET (alapértékek, `0x1fd7f`), OK (alkalmaz és vissza). A lenyomott gomb 30 képkockáig
  látszik, közben nincs bemenet. Esc: a változtatások elvetése (`0x1fb37`).
- Alapértékek (`0x1fd7f`): 60 mp, 5 menet, 4-es szint, ** sebesség, statisztika-mentés ki, hang 0x60, CD 0xff, minden részlet be,
  padló textúrás, magas padló-részletesség, teljes képernyő.
- A port a beállításokat a saját `options.cfg`-jébe menti (a DOS-os build a `FXFighter/DOS` mappába, a Turbo a `FXFighter/Turbo`-ba);
  a hangerők a port 0–10-es skálájára képeződnek. A DOS-os sebesség-skála 0..3 (`speed_pit`).
- KEYBOARD (`0x21184`, rajzolás `0x20c6e`, kép: `front/configsc.cmp`): PLAYER 1 / PLAYER 2 oszlop (jobb illetve bal szélre igazítva,
  x = 0x72 − szélesség és 0xcd), sorok: ATTACK, RETREAT, JUMP, DUCK, PUNCH, KICK (y = 42 + 13·i), PAUSE (0xaf,123), alul a négy gomb.
  A gombnevek a `front/keytable.cmp`-ből jönnek (10 bájt egy PC scan kódra). Fel/le sor, bal/jobb oszlop (a gombsoron gomb), ütés: átállítás:
  előbb minden gombot el kell engedni, aztán a következő lenyomott gomb lesz az új (Esc és F1–F8 nem jó; ugyanaz a gomb máshol törlődik),
  közben „PRESS CHOSEN KEY”. Az eredeti alapértékei (`0x9398a`, a DOS-os build ezekkel indul): P1 C X A Z V Q, P2 N M L , B P (ATTACK…KICK),
  szünet F12 (`0x58`). A sorrend megegyezik a port `g_keys` tömbjével (ATTACK = előre, RETREAT = hátra).
- JOYSTICK (`0x222e0`, `front/configjs.cmp`): az eredeti analóg botkalibrálás (DOS joystick-port); a port SDL-kontrollert használ,
  ennek nincs megfelelője, ezért a menüpont nem csinál semmit. A kontroller kiosztása rögzített (lásd „Vezérlés”).
- DETAIL LOW/HIGH (`0x9396c[játékos]`, kész: `fighter_load`): 0 = a low-poly `fl%d.dat` (tükörmeccsben a 2. játékosnak `fl%db.dat`),
  1 = `fm%d.dat`; ha egyik sem töltődik be, az `f%d.dat` a tartalék. Az eredeti alapértéke a gép sebességétől függ (`0xa4830 < 70000`), a port alapja HIGH.
- SCREEN FULL/WIDE (`0x9a0c3` / `0x93974`, kész: `render`, `draw_hud_dos`): WIDE-nál a 3D nézet a 320×200-as kép 32..167. sora
  (`g_view + 0x16` = 0x20, `+ 0x1a` = 0x88), a képarány 1,46 helyett 2,37 (`0x9a1bb`: 0x175c2 → 0x25eb8), a függőleges látószög
  marad, így oldalt több látszik és a harcosok kisebbek; a HUD 32 sorral lejjebb, a sáv tetejére kerül (`0x13f01`). Harc közben az F6 (0x40) váltja
  (a Turbóban az F6 a háttér volt).
  Port-kapcsoló (`wide_fill`, harc közben F7, a launcherben is; alapból be): a fekete sávok helyén is kép van. A WIDE vízszintes
  látószöge marad, a nézet a teljes ablakot kitölti (fölötte-alatta több látszik), a HUD a kép tetején marad. Kikapcsolva az eredeti sávos kép.
- AUTOSAVE STATS (`0x93984`, kész: `stats_load` / `stats_save` a `dosfe.c`-ben): a statisztika (`0xb7fbc`) a DOS-os `fight\statinfo.dat`
  formátumában, a port beállítások-mappájában (`statinfo.dat`): 2 játékos × 9 harcos × 0x18 bájt (+0 győzelem, +2 vereség int16, utána öt
  menetszámláló int32, amit a port nem vezet, de a beolvasottat változatlanul visszaírja), minden bájt `~b + 7`. Indításkor tölt (`0x1c67c`;
  kikapcsolt mentésnél nulláz, `0x1d5a3`), kilépéskor ment (`0x1c58a`, a `0x1d915` vége). Teszt: `FX_DOSFE_STATE=0x28` (a statisztika
  képernyője, utána a rendes kilépés).

### Harcos-ismertető (`0x1c194`; kész: `info_screen`)
- A bemutató harc előtt (a következő bemutató-harcosról), CD 0: `front/playinfo.cmp` (paletta + háttér; a névsáv a `0x10ea0`-tól, 14 sor / harcos,
  a (167,18) pontra 0x51 széles; az eredeti `(idx − 1)`-et használ, a 0. harcosnál a betűlapra mutat), a harcos videója (`video/f1..f8.brp`, 30 képkocka/mp,
  palettaeltolás 0x80) a (0x40,0x10) pontnál, a leírás (`fi%d.cmp` `+0x146`-tól) a terminálban (21 × 5 jel, a jelek a `0x18920`-tól, a szövegmező `0x1027e`,
  a képernyő (102,121) pontján 168 × 40 pixel). A szöveg végén 3 mp (`0x369999`), vagy gombnyomás: ekkor nincs bemutató harc (vissza a főmenübe).
- Teszt: `FX_DOSFE_STATE=0x24 FX_DOSFE_FIGHTER=<1..8>`.

### Rekordok (`0x1cf93`, névbeírás `0x311d8`; kész: `hiscore_screen`, `hi_name_entry`)
- A bemutató harc után (a soron következő videó előtt), CD 0 (nincs zene), `front/hiscore.cmp` (paletta, betűk a `0xfd20`-tól), 8 mp (`0x919998` órajel)
  vagy gombnyomásig (az megszakítja a videót is). Hívásonként váltakozik (`0x9707c`, először a combo-lista):
  - „TOP TEN BEST COMBOS” (`0x1ce64`): `0x9a16c` 10 szó (harcos << 8 | találatszám), sorok y = 16·i + 32, a név x = 0x3a, a szám x = 0xc0.
    A portban a kezdőértékek a DOS-os kezdőértékek; a meccs végi beszúrás a harcmotorból jön (lásd Kombószámláló).
  - Legjobb idők (`0x30d17`, sorok `0x30e79`): 20 sor; 96 képkockányi (a számláló 2-esével, `0xbe`-ig) várakozás után a lista függőlegesen görög
    (`0xb2` pixelig, a sorok 16 magasak), a végén 400 lépés pihenő. A szöveget a 0x27..0xb6 sorokra vágja (`0x30fbd`). Oszlopok: sorszám x = 4,
    név x = 0x2c, az idő percei x = 0x6c (ha nem 0), másodpercei x = 0x90, a harcos neve x = 0xd0; fejléc NAME / TIME / CHARACTER y = 12.
    Az idő PIT-órajelben: perc = idő / 72 000 000, másodperc = idő / 1 200 000 − 60 · perc.
- Adat: `fight/hiscores.dat`, 20 × 0x1c bájt (név[12], idő int32, harcos[12]); az EXE kezdőértékei (0x9a292): STE, SIM, DAV… 0x7fffffff idővel.
  A port a `FXFighter/DOS` mappába ment (`hiscores.dat`, `FX_PREFDIR` felülírja).
- Név: az egy játékos mód befejezésekor (állapot `0x20`, CD 31) a ladder összideje (`0xb8434 + 0xb8438`; a portban a `main.c` a ladder meccseinek
  tickjeit gyűjti, `dosfe_total_pit`) bekerül, ha jobb a 20. helyezettnél. Az eredetiben a 3 betűt egy 3D-s betűkerék (`fonts/letters.dat`, 32 elem:
  A–Z, `!`, `-`, `*`, szóköz, törlés, vége) forgatásával választja; a port a kereket valóban 3D-ben rajzolja (`wheel_load` / `wheel_draw` a `dosfe.c`-ben, a bolygók szoftveres raszterezőjével, `tri` 2-es módja):
  32 betű egy 2,0 sugarú függőleges tengelyű gyűrűn (`0x311d8`: `0x800` = 11,25° lépés, a kiválasztott a 78,75°-nál), a betű előlapja kifelé;
  a kerék lépésenként 0x800-at fordul (400 / kocka, `0x31841`), a megerősített betű kiugrik (a `0x31841` `0x14` kockás animációja), a kiválasztott fényesebb.
  A kiosztás az eredeti kódból: a modell sorszáma = a kerék állása mod 32 (0–25 A–Z, 26 `!`, 27 `-`, 28 `*`, 29 szóköz, 30 törlés, 31 vége); bal/jobb léptet,
  ütés választ; a harmadik betű után kész; Esc: nem kerül be. A színek a font narancs rámpájából jönnek (az eredeti FBANK6/7 a harci paletta elemei).
  A szoftveres kerék csak tartalék (`FX_NOSCENE=1`, vagy ha a hostnak nincs `scene` visszahívása). Az igazi jelenet a hostban (`DosFeHost.scene` → `dos_name_scene`):
  a dosfe lapja a 3D kép fölé kerül, a 0-s színe átlátszó. A jelenet az eredeti szerint: a 0-s aréna (`g_arena = 0`, `0x14899`), a győztes harcos az 1. játékos
  helyén (s = −1; a 2. a 2,0-s helyre kerül, `0xb85a4/a8`, a port nem rajzolja), álló mozdulat (`0x25c1e(0, 0)`); a kamera az 5. alapnézet (`0x2a6fa(0, 5)`,
  a `0x99b5d` tábla: forgás 18°, szög 78°, távolság 3) a harc kamerájának képletével, a középpont a két harcos között. A BRender-mátrixok
  (`0x38934` = RotateZ, `0x39c44` = PostTranslate, `0x39b7c` = PostRotateZ): a betű `RotZ(90°) · T(2, 0, 0,6) · RotZ(0x3800 − p · 0x800)`, a gyökér
  `RotZ(−állás · 0x800)`, így a k. modell a 90° + 11,25° · (k − állás) szögben áll, 0,6 magasan, előlappal kifelé; a kiválasztott mindig a +Y oldalon, a kamera előtt.
  A betűk anyaga FBANK6/FBANK7 (az aréna palettája). Közelítés: a megerősített betű mozgása (a sugár 0x14 kockán át változik, a port a középpont felé mozdítja),
  a hangok (az eredeti a `sound/hiscore.fxl` bankot tölti, `0x32a11(2, 1..3)`; a port a menü hangját adja). Teszt: `FX_DOSFE_STATE=0x23 FX_DOSFE_SHOT=x.ppm`
  (3D jelenetnél az ablak GL képét menti).
- Teszt: `FX_DOSFE_STATE=0x22` (rekordképernyő; `FX_DOSFE_HI=1`: kétszer, így a második a lista), `0x23` (névbeírás, `FX_DOSFE_TIME` másodperc).

### Torna (`0x19ceb` és társai; kész, a fa és az eredménylista közelítésekkel)
- Kész: **regisztráció** (`tour_register`, `0x19ceb`; `front/register.cmp`, REGISTRATION felirat a `0x11b20` betűlapról a (100,4) pontra). Két terminál a kép
  mezőibe írva: fent a középső keretben a névlista (`0x3f88`, 14 × 9 jel, a képernyőn a (112,48) ponton), lent az utasítás (`0xb740`, a (32,144) ponton). **Figyelem:**
  a dekompilátor `g_screen + n` kifejezései dword-mutató aritmetikák (n × 4 bájt), a `(int)g_screen + n` bájtos. Legfeljebb 8 név, 6 jellel (betű, szám; a scan kód → jel
  tábla `0x939c8`); Backspace töröl, Delete az egész nevet; üres név (Enter): vége, a hiányzó helyeket „CPU n” nevű gépiek töltik fel 0,5 mp-enként 4-ig vagy
  8-ig, 2 mp múlva kész. A játékos rekord 0x12 bájt: név[9], harcos (+9), ember-jelző (+10).
- Kész: a harcosválasztás (az emberek az egyjátékos választóval, a gépiek véletlen, páronként különböző harcost kapnak).
- Kész: **a párosítás és a meccsek** (`tour_setup`, `tour_advance`, `tour_report`). A `0x96e8d` csomópontlista 12 meccs (8 játékosnál; 4-nél a 0–3. csak a
  játékosok helye): 0–3 nyitó, 4 és 5 az első kör vesztesei, 6 és 7 az első kör nyertesei, 8 a 7–8., 9 az 5–6., 10 a 3–4. helyért, 11 a döntő. A „nyertes ágú” (0x80)
  meccs a gyerekei nyerteseit (`+0x10`), a másik a veszteseit (`+0x11`) játszatja; az eredmény a csomópontban marad (nyertes, vesztes). Játékosnál a `0x19a39` véletlen
  sorsolása; 4 játékosnál a 6., 7. meccs gyerekei (0–3) tartják a játékosokat, a 8., 9. kimarad (nincs két résztvevője). A kihagyás szabálya: csak az a meccs
  megy, amelyiknek mindkét résztvevője megvan. Az ember az 1. oldalra kerül; az aréna a 2. harcosé; folytatás nincs. A gépi–gépi meccs is lejátszódik. Esc: vissza a főmenübe.
- Kész: **a fa képernyője** (`tour_bracket`, `0x1aaec` / `0x1a378`): a `tree.cmp` 640 széles panoráma, 320 széles ablakkal görgetve (a 4 meccsből álló oldalak helye:
  scroll −62, 74, 250, 386; egy meccs három doboza: x = 30/110/78, 182/262/214, 342/422/390, y = 110/110/42, az oldal a lejátszott meccsek száma mod 4 szerint),
  rajta az arcképek (`tree_fg.cmp` `0x1aef`, 40 × 32), a harcos neve zárójelben és a játékos neve a terminál betűivel; az eredmény után a nyertes keret pirosra, a vesztes
  szürkére színeződik (a keretek paletta-elemei 0x80–0x8b); a fedőréteg a cím (N. ROUND), az oldalsávok és az alsó sáv a meccs nevével. Az eredetiben gombnyomásig áll.
  A görgetés: egyenletes, 120 képkocka (60 Hz, `0x4da7`): `local_4c` += 0,25 (`0x90a6f`) képkockánként 30-ig (`0x90a67`), a pozíció = kezdet + (cél − kezdet) · `local_4c` / 30. Pontos.
- Kész: **a végeredmény** (`tour_result`, `0x1b4fb`, `0x1b21e`): 1–2. a döntő, 3–4. a 3–4. meccs, 5–6., 7–8.; soronként a helyezés, az arckép, a név és a három meccs
  (W/L, nyert körök, az ellenfél). Közelítés: a port lapozza a 4 soros oldalakat, az eredeti folyamatosan görget; a háttér a lap tetejének ismételt sávja.
- Teszt: `FX_DOSFE_STATE=0x16` + `FX_DOSFE_INPUT` (a regisztráció, a választó gombjai), `FX_DOSFE_TOURAUTO=1` nem vár gombra; `FX_DOSFE_STATE=0x27` egy kitalált torna végeredménye
  (`FX_DOSFE_TOURN=4|8`). A naplóban: `tour: match n (k of m played)`, `tour: result [...]`.
- Teszt: `FX_DOSFE_STATE=0x25` a regisztráció; a gombokhoz `FX_DOSFE_INPUT="10:K1e 40:K1c"` (K + PC scan kód hexában).

### Vezérlés
- Billentyűzet: a harc gombjai; Space / Enter = az 1. játékos ütése, Esc = vissza.
- Kontroller (az 1. a P1, a 2. a P2): d-pad vagy bal kar; A / X / Start = ütés (választás), Y = rúgás; B / Back = Esc (`pump` a `dosfe.c`-ben).
  Harcban Start = szünet, Back = kilépés a menübe; a folytatás-képernyőn a Start a folytatás (nem szünet), a Back: nincs folytatás.
- Harc közben (DOS-os meccsben) a gépi játékos beállított gombjai hatástalanok (a DOS-os alapkiosztásban a P, M, B, N a 2. játékosé, így nem szüneteltetnek, nem kapcsolják a zenét, nem cserélnek arénát), és nincsenek a Turbo hibakereső gombjai (N, B, 1/2/9/0, F3–F5, R). Szünet: a beállított szünetgomb (alapból F12) és a Pause. A Turbo „kihívó becsatlakozása” a DOS-ban ki van kapcsolva: a 2. játékos ütésével (B) a beállítatlan 3D-menü-VM újraindítása végtelen ciklusba futott (`fe_vm_restart`), ez okozta a harc közbeni fagyást (2026-11, az őrszem naplója alapján).

### Teszt
`FX_DOSFE_SHOT=<ppm> FX_DOSFE_FRAMES=<n>`: virtuális idővel (70 képkocka/mp) fut, az n. lapozásnál 320×200-as képet ment és kilép.
`FX_DOSFE_INPUT="340:P1DOWN 400:P1PUNCH 500:ESC"`: gombok adott képkockánál (3 képkockáig tartanak). `FX_DOSFE_STATE=0xd`: kezdőállapot.
`FX_AUTOTEST=1` mellett a kért meccsek kiíródnak (`dos match: ...`).


### Fagyás-őrszem és elakadás-teszt
- **Őrszem** (`watchdog_thread`, `wd_logic_check` a `main.c`-ben): ha a fő ciklus 3 mp-nél tovább nem lép, vagy harc közben
  mindkét harcos 10 mp óta ugyanabban a mozdulatban, rekordban és képkockában áll (szünet nélkül), a beállítások mappájába
  (`%APPDATA%\FXFighter\DOS\hang.txt`) hozzáfűzi: melyik lépésnél állt meg (`SDL_PollEvent`, `esemény`, `fight_tick`, `render` …), az állapotot, a két
  harcos mozdulatát, helyzetét, életét és a kamerát. A DOS-os menük saját ciklusa alatt nem figyel. Teszt: `FX_WDTEST=1`
  (harc közben egyszer 4 mp-re megállítja a rajzolást).
- **Elakadás-teszt** a képernyőkép-módban: `FX_STUCK=1 ... --demo --p1 a --p2 b --ticks 100000 --screenshot x.ppm`
  körről körre újraindítja a harcot, és kiírja, ha egy harcos 300 ticknél tovább áll (`STUCK`), vagy ha a kamerában vagy a
  harcosok helyzetében érvénytelen szám (NaN, végtelen) jelenik meg (`NAN`). `FX_STUCK=2`: az 1. játékos ember, véletlen
  gombnyomásokkal. 2026-11: mind a 81 párosításban (gép–gép és véletlen gombok, párosításonként 70–120 kör) hiba nélkül futott.
  Fagyáskor a főszál hívási láncát is kiírja (`src/wdstack.c`: a figyelő szál megállítja a főszálat, és a `.pdata` alapján
  visszagörgeti a vermét); a saját exe címei: `addr2line -f -i -p -e build-win/fxfighter.exe <cím>` (a build `-g`-vel fordul).

### Tükrözés (`0x2a3d0`, `0x27a33`; kész: `dos_mirror_yaw`, `dos_faces_away` a `main.c`-ben)
- Konstansok (a FIGHT.EXE-ből, `le.py`): `0x91270` = 180, `0x91284` = 90, `0x91288` = 270, `0x9128c` = 180, `0x91290` = 180,
  `0x91294` = 90, `0x91298` = 270, `0x9129c` = 90, `0x912a0` = 90, `0x912c4` = 180, `0x912d0` = 90, `0x912d4` = 90;
  a `0x912a8` / `0x912b0` qword −360 / +360.
- Nézetirány: `DAT_000b7f04` = P2 − P1 a vonalon (`0x98312 − 0x9830e`; a portban `p[1].s − p[0].s`).
- A „háttal áll” jelző (`0xa4928` / `0xa492c`, `0x27a33`; Ghidra elrejti, a gépi kódból): `v = round(dir · 65536)`, a 0xd8-as
  megfordulás (`b7f14`, a portban `turn_flag`) negálja; az irány (`0x982fe` / `0x98302`, 0x8000 = a port `face = +1`, 0 = `face = −1`)
  alapján 0, ha a harcos az ellenfele felé néz, különben 1; `v == 0` esetén mindkettő 1.
- A forgás (`param_1` = a kamerát kérő harcos, mindig, nem csak fókusznál): 1. harcos: dir ≥ 0 és háttal: `180 − yaw`; dir < 0 és nem háttal:
  `180 − yaw`. 2. harcos: dir ≥ 0: nem háttal `yaw + 180`, háttal `360 − yaw`; dir < 0: nem háttal `360 − yaw`, háttal `yaw + 180`.
  A 0. elemnél, ha a cél és a jelenlegi forgás több mint 180 fokra van, a jelenlegit ±360-nal tolja.
- Keret: a DOS a vonal saját irányához méri a forgást (`0x2bd0f`: acos a vonal mátrixából, `0x9a08f + 0x28/0x2c`), nem teszi balra az
  1. harcost; a port (`camera_step`) igen. Így dir < 0 esetén a port képe az alapnézettel együtt a DOS-os kép 180 fokkal elforgatottja,
  és a mozdulat-kamera forgása átváltás nélkül ugyanaz a szám. Eltérés marad: a DOS alapnézete oldalcsere után a vonal ugyanazon oldalán
  marad (az 1. harcos jobbra kerül), a porté átfordul; ezt élő összevetéssel kell eldönteni.
- A Turbo-féle `focus == 1 → 180 − yaw` szabály a DOS-ban nem fut. Teszt: `FX_CAMTRACE=1` kiírja a mozdulat-kamerákat (harcos, elem, jelző, dir,
  forgás); `FX_CAMSTOP=<n>` a képernyőkép-módban a 2. harcos első mozdulat-kamerája után n tickkel készít képet (a győztes 2. harcos így szemből látszik).
