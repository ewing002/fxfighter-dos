# FX Fighter (DOS) – nyílt port, a Turbo port forkja

## Cél
A DOS-os FX Fighter (1995) natív újraírása modern rendszerre. A kód a `D:\ai\visszaforditasok\Fx Fighter Win\port`
(FX Fighter Turbo) port forkja (`dos` ág; a Turbo repó a `turbo` távoli tároló, javítások `git cherry-pick`-kel jöhetnek át).
Az új C/SDL2 kód az eredeti DOS-os adatokon fut: a játék gyökérmappáján (benne a `FIGHT\` mappa és a `FIGHT.EXE`), nincs `FIGHT.PAC`.
A dokumentáció és a felhasználóval folytatott kommunikáció magyar nyelvű.

**A DOS-os állapot, az összevetés és a teendők: `docs/DOS.md`.** Az alábbi „Hol tart most” rész és a technikai tudnivalók
nagy része a Turbóból öröklött: a benne lévő `0x4xxxxx` címek a Turbo `FIGHT.EXE`-re vonatkoznak, a DOS-os EXE-ben nem érvényesek.

## DOS: hol tart most
- **Kész:** laza fájlos betöltés (`pac_open` mappát is elfogad), anyagok a DOS EXE-ből (`src/dos_materials.h`, `tools/gen_dos_mats.py`),
  paletta és háttér a `pic%d.cmp`-ből (`dos_pic_split`), palettabankok 0-tól (`g_bank0`), mind a 9 harcos és 10 aréna, a harc fut.
  A menük helyett egyből harc indul (`g_dos` → `g_debug_fight`).
- **Kész:** HUD a DOS EXE szerint (`draw_hud_dos`), a kicsomagoló −1-es eltolása (`cmp_dos_bias`).
- **Kész:** zene Ogg Vorbisból (`music/trackNN.ogg`, libvorbisfile statikusan), harcban a DOS-os sáv (`3·aréna + 1`).
- **Kész:** a DOS-os menük váza (`src/dosfe.c`: szoftveres 320×200-as képpuffer, az eredeti állapotgép `0x1d915`) és a főmenü (`0x17fd4`).
  Kész a DOS-os videólejátszás is (8 bites BRPP: PAL8/RLEF/RLED/AVCF/ALCD; logók, bevezető, bolygórobbanások, záróvideók) és a két harcosválasztó.
  Kész a folytatás (a harctéren, `dcont_*` a `main.c`-ben) és a két játékos statisztika (`stats_screen`).
  Kész a bolygóképernyő (3D, GL-ben, `planets_gl`; `FX_SWPLANETS=1`: szoftveres raszterezés, `planet_screen`) és a meccs előtti VS-képernyő (`vs_screen`).
  Kész a beállítások képernyő (`config_screen`: BOUT OPTIONS, DETAIL LEVELS, KEYBOARD; a JOYSTICK az analóg kalibrálás, SDL-kontrollerrel értelmetlen; a DOS-os build a `FXFighter/DOS` mappába ment).
  Kész a rekordtábla (`hiscore_screen`) és a névbeírás (3D jelenet: 0-s aréna, a győztes harcos, a `letters.dat` betűkereke, `dos_name_scene`).
  Kész a harcos-ismertető (`info_screen`).
  Kész a torna (`tour_register`, `tour_bracket`, `tour_advance`, `tour_result`: regisztráció, párosítás, fa, meccsek, végeredmény).
  Kész a DETAIL LOW (low-poly `fl%d.dat`), a SCREEN WIDE (sávos nézet, F6) és az AUTOSAVE STATS (`statinfo.dat`).
- **Kész:** androidos változat (GLES 1.1, érintőgombok, indító, ZIP-import; `android/build.py`). Leírás: `docs/ANDROID.md`.
- **Kész:** egységes launcher a Walker port alapján (`C:\Users\pmiha\.claude\CLAUDE.md` „Játékportok egységes felülete”, `D:\ai\workdir\walker-amiga\docs\launcher-howto.md`):
  PC-n a `fxfighter.exe` része (`src/launcher.c`, `src/lui.c`, `src/lang.c`), Androidon a `portui` csomag (`LauncherActivity`, `PlayMenu`, `TouchPad`).
  A launcher háttere és az ikon saját rajzolású (`tools/make_art.py`, `assets/`), a port neve Open Fighter. Közös `options.cfg`, FPS és üzenetek (`src/overlay.c`), benchmark/hangolás, textúra-kimentés, nyelvi fájlok (`lang/`), leírás (`docs/manual.html`).
  Részletek: `docs/DOS.md` „Indító”, `docs/ANDROID.md`. Build: `D:\ai\workdir\Fx Fighter\tools\build.sh [copy]` (a `copy` a `lang` és a `manual.html` mappát is viszi).
- **Hiányzik:**
  a DOS EXE-ből kinyert táblák (most a Turbóé fut).
- **Visszafejtés:** Ghidra fej nélkül (`D:\ai\workdir\Fx Fighter\tools\ghidra_dos.bat`, szkriptek: `tools/ghidra/`), dekompilált kód:
  `D:\ai\workdir\Fx Fighter\decomp\fight_dos_decomp.c`; fordítás: `D:\ai\workdir\Fx Fighter\tools\build.sh [copy]`. Részletek: `docs/DOS.md`, „Menük”.
- DOS EXE: `tools/le.py` (LE-betöltő, fixupokkal; lapos kép bázisa `0x10000`).

## Turbo (öröklött): hol tart most
- **Kész:** asset-betöltés (modellek, textúrák, arénák, animációk), harcmotor (ütések, blokk, dobás, ugrás, ringből kiesés, körök, időzítő), hang (CD-zene MP3-ban, ASF-effektek, bankok, bemondó), 3D kamera az EXE-ből visszafejtett paraméterekkel, HUD az eredeti sprite-okkal, főmenü, betöltőkép, karakter- és arénaválasztó, VS-képernyő, 3 körös meccs, 1 játékos létra (az eredeti sorrendtábla), gépi ellenfél (az eredeti AI, `0x425892`), kontrollertámogatás, OPTIONS menü nehézségi szinttel, mentett beállítások.
- **Nincs élőben kipróbálva:** igazi Windowson és igazi kontrollerrel. A tesztek Linuxon, Xvfb-ben és headless szimulátorral futottak.

## Könyvtárszerkezet
- `src/assets.[ch]` – PAC, CMP, pixmap, modell, anyag, ANI betöltés
- `src/fight.[ch]` – harcmotor (mozgás, találat, állapotgép)
- `src/audio.[ch]` – hangkeverő, ASF-dekóder, zene (`dr_mp3.h`)
- `src/ui.[ch]` – a harc 2D sprite-jai (boutgfx), 640×480 virtuális képernyő
- `src/sprfx.[ch]` – sprite-effektek (`fight/sfx/*.slb`): blokk-szikra, vér, mozdulat-effektek, teleport
- `src/main.c` – renderelés, kamera, menük, meccslogika, bemenet, opciók
- `src/dosfe.[ch]` – a DOS-os menük (szoftveres képpuffer, főmenü, állapotgép); `src/dos_materials.h` – a DOS EXE anyagai
- `src/fe3d.[ch]` – a 3D front end: jelenet-assetek és a szkript-bájtkód a `FIGHT.EXE`-ből (készül, lásd `docs/FRONTEND.md`)
- `src/fe3d_gl.[ch]` – a 3D front end renderelője (háttér, két párhuzamos oldalnézet, fő perspektivikus nézet)
- `src/fe3d_vm.[ch]` – a 3D front end szkript-VM-je (az eredeti bájtkódot futtatja; teszt: `tests/fevm.c`)
- `tests/fecheck.c` – a front end assetjeinek ellenőrzése
- `src/tables.h` – EXE-ből kinyert táblák (ütésvonalak, reakciók)
- `tools/` – Python segédek (unpac, cmp, brmodel, brmat, ani, moves, asf, pixlib, rip_cd, pe, stratdis, menutab)
- `tests/fightsim.c` – headless CPU-vs-CPU szimuláció
- `docs/FORMATS.md`, `docs/ROADMAP.md`, `docs/FRONTEND.md`, `README.md` – formátumleírás, mérföldkövek, a 3D front end terve, használat
- `bin-win64/` – Windows-os exe és SDL2.dll

## Referenciaanyagok (nem része a repónak)
- Eredeti `FIGHT.EXE` és `FIGHT.PAC` – a játék mappájából. A futtatáshoz a `FIGHT.PAC` kell.
- Ghidra-dekompilált EXE (`fight_decomp.c`) – függvénykeresésre. Ha nincs meg, a `docs/FORMATS.md` és a kommentek az elsődleges forrás.
- Kicsomagolt adatok – `tools/unpac.py` állítja elő a `FIGHT.PAC`-ból.

Az EXE-ben való kereséshez használt cím-táblázat a `docs/ROADMAP.md` alján van.

## Fordítás és futtatás
- **DOS-os adatok ezen a gépen:** a CD-kép (`..\01 Fx Fighter.iso`) kicsomagolva a `D:\ai\workdir\Fx Fighter\iso\` mappában
  (benne `FIGHT\` és `FIGHT.EXE`). A program első paramétere ez a mappa (a régi `FIGHT.PAC` helyett), vagy a program
  maga keresi a saját mappájában, eggyel/kettővel feljebb, illetve egy `game\` almappában.
- **Kész build:** `D:\ai\compiled\Fx Fighter\` (exe, `SDL2.dll`, mellette a `FIGHT\` mappa, a `FIGHT.EXE` és a `music\trackNN.ogg`;
  ez utóbbit a `tools/copy_dos_music.py ".." "D:/ai/compiled/Fx Fighter/music"` másolja a CD-rip OGG-fájljaiból).
- **Teszt (rejtett ablak, hang nélkül):**
  `SDL_AUDIODRIVER=dummy FX_AUTOTEST=1 FX_PREFDIR="D:/ai/workdir/Fx Fighter/pref" ./build-win/fxfighter.exe "D:/ai/workdir/Fx Fighter/iso" --p1 1 --p2 3 --ticks 130 --screenshot out.ppm`;
  szimulátor: `./build-win/fs.exe "D:/ai/workdir/Fx Fighter/iso" 1 2 4000 7`.
- **Linux:** `mkdir -p build && cd build && cmake .. && make`
- **Windows (MinGW keresztfordítás, SDL2 2.30.9):**
  ```
  S=<sdl2>/x86_64-w64-mingw32
  x86_64-w64-mingw32-gcc -O2 -std=c11 -Dmain=SDL_main -I$S/include/SDL2 \
    src/main.c src/assets.c src/fight.c src/audio.c src/ui.c src/fe3d.c src/fe3d_gl.c src/fe3d_vm.c src/video.c src/sprfx.c \
    -L$S/lib -lmingw32 -lSDL2main -lSDL2 -lopengl32 -mwindows -o bin-win64/fxfighter.exe
  ```
  A `SDL2.dll` a `bin-win64/` mappában van.
- **Windows (natív, ezen a gépen):** MSYS2 MinGW64 gcc és SDL2 a `C:\msys64\mingw64` alatt. Git Bash-ből, a port mappájában:
  ```
  export PATH=/c/msys64/mingw64/bin:$PATH
  mkdir -p build-win
  gcc -O2 -std=c11 -Dmain=SDL_main -I/c/msys64/mingw64/include/SDL2 \
    src/main.c src/assets.c src/fight.c src/audio.c src/ui.c src/fe3d.c src/fe3d_gl.c src/fe3d_vm.c src/video.c src/sprfx.c src/dosfe.c src/wdstack.c \
    -L/c/msys64/mingw64/lib -lmingw32 -lSDL2main -lSDL2 -Wl,-Bstatic -lvorbisfile -lvorbis -logg -Wl,-Bdynamic -lopengl32 -mwindows -o build-win/fxfighter.exe
  gcc -O2 -Isrc tests/fightsim.c src/fight.c src/assets.c -lm -o build-win/fs.exe
  gcc -O2 -Isrc tests/fecheck.c src/fe3d.c src/assets.c -lm -o build-win/fecheck.exe
  gcc -O2 -Isrc tests/fevm.c src/fe3d_vm.c src/fe3d.c src/assets.c -lm -o build-win/fevm.exe
  ```
  Futtatáshoz a `bin-win64/SDL2.dll`-t a `build-win/` mellé kell másolni. A `FIGHT.PAC` eggyel feljebb van: `../FIGHT.PAC`. Windowson nincs szükség Xvfb-re, a `--screenshot` közvetlenül futtatható.
- **Szimulátor:** `gcc -O2 -Isrc tests/fightsim.c src/fight.c src/assets.c -lm -o fs`, majd `./fs <FIGHT.PAC> <p1> <p2> <ticks> <seed>`.
- **Front end ellenőrzés:** `./fecheck <FIGHT.PAC> [FIGHT.EXE]` (alapból a `FIGHT.PAC` melletti `FIGHT.EXE`); `V=1` a modelltípusokat és a hiányzó textúrákat is kiírja. A 3D front end a bájtkódot futás közben a `FIGHT.EXE`-ből olvassa.
- **CMake:** a `fxfighter` mellett a `fightsim` és a `fecheck` célt is építi.
  - Környezeti változók: `V=1` (mozdulatok), `SND=1` (hangok), `FLOOR=1` (talajtávolság), `FORCE_IN=<hex>` és `HOLD=<tick>` (adott bemenet tartása), `NOMESH=1` (modell nélkül), `AI=<0..7>` (nehézség, alapértéke 4). A játékban és a szimulátorban `FX_AITRACE=1` kiírja az AI döntéseit.
- **Képernyőkép:** `./build/fxfighter <FIGHT.PAC> --p1 4 --p2 6 --ticks 130 --screenshot out.ppm`. Menühöz `--screen title|menu|select|arena|vs|options`, a 3D front endhez `--screen fe3d`. Headless futtatáshoz `xvfb-run -a`.
- **Gyorstesztelés:** `FX_AUTOTEST=1` (állapotnapló), `FX_AUTOWIN=1` (a 2. játékos ne legyen CPU), `FX_SPEED=8` (gyorsított idő).
- Parancssori kapcsolók, amelyek kihagyják a menüt: `--p1`, `--p2`, `--arena`, `--2p`, `--demo`, `--fight`, `--viewer`.

## Fontos technikai tudnivalók
- Játékfrekvencia: 48 Hz (`FIGHT_HZ`).
- Harcosmodellek: `fm%d.dat`, a modell lokális −Y irányba néz, Z felfelé.
- Mozdulattáblák: `moves/f%d.hdr` (36 bájtos rekordok) és `.ste` (12 bájtos állapotgép-lépések). Részletek: `docs/FORMATS.md`.
- Kamera: `0x4231c0` (képlet; középpont és D a harcmotor követett medence-pozícióiból, `Player.tx/ty`), `0x4a4be8` (előbeállítások), `0x4221b2` (rendező: mozdulatkamera, ring széle). A mozdulat 0x21-es bájtja választja ki az előbeállítást. `FX_CAMTRACE=1` kiírja a ring szélén használt nézet váltásait.
- Találat: a támadó dobozai összevonva az előző ellenőrzés dobozával (söprés), `0x4491f7`. Az ütközések (találat, taszítás, ringhatár, kiesés) az eredeti szerint mennek, az eredeti hibáival együtt. Részletek: `docs/FORMATS.md`.
- Ugrás: `FUN_00440f42` képlete, +0,3 alappal.
- Talajhoz igazítás: a modell legalacsonyabb pontja (`lowest_joint`).
- Hangbankok: FXL fájlok. A `frontend` bank menüben, a `generic` harcban van.
- AI: nem gombot nyom, hanem átmenetet választ a mozdulatfejléc 0x19–0x20-as bájtjai alapján. Részletek: `docs/FORMATS.md`.

## Nyitott feladatok (prioritás szerint)
1. **AI:** az eredeti AI kész, a `0x424d8f` ringszél-vizsgálattal együtt. A 13-as harcos befejezetlen adat (nincs `fi13.cmp` és `f13.cmp`, a játékban sem választható); a szimulátor ilyenkor hibaüzenettel kilép.
2. **Jerzan (12. harcos):** az eredetiben félbehagyott tartalom: a létratáblában (`0x496150`) az ő sorai üresek, a `fm12.dat`/`fm12b.dat` testrészei pontnyira zsugorítottak (csak a fej, a kezek és a lábfejek látszanak), az animációja Magnoné (`f12.ani` = `f1.ani`), a mozdulatkészlete saját. A port rejtett harcosként játszhatóvá teszi (bővítés): a pontnyi testrészek Magnon geometriáját kapják Jerzan anyagával (`jerzan_body`), a választóban Magnonon rúgást nyomva tartva ütéssel választható (1P létra, 2P), a létrája Magnoné, a rekordtáblába Magnonként kerül. Teszt: a `match: p1 .. p2 ..` sor (`FX_AUTOTEST`).
3. **Kábulás (dizzy):** a mechanika kész (kábulásmérő, DAZE mozdulatok, kombó-skálázás, kiszabadulás nyomkodással). Látványeffekt nincs: a `0x4f1a48` (`= 0x17f`, `0x449148`) változót az eredeti csak írja, sehol nem olvassa; a kábulás látható része a DAZE mozdulat (`0x401785(i, 0x68)`), ez a portban is megvan.
4. **Kamera:** kész a ring szélén használt nézet (`0x4221b2`), a 8 rögzített nézet (`0x421728`) és a rázkódás. A SAT/CAR/SIDE CAM csak halott BRender-adat (`0x4a1e38`), nincs mit portolni. A ringből kiesés kamerája saját.
5. **Menük (3D front end):** az eredeti menük egy szkript-VM-mel mozgatott BRender 3D jelenet. Felderítés, terv és állapot: `docs/FRONTEND.md` (eszközök: `tools/stratdis.py`, `tools/menutab.py`). Kész az 5. lépés: a 3D menü az alapértelmezés (bemenet, hangok, zene, beállítások, meccsindítás és visszatérés). A 6. lépés is kész: a régi 2D-s menük kikerültek, a menü csak a 3D front end (`FIGHT.EXE` nélkül hibaüzenet; menü nélküli harc: `--p1/--p2/--arena`). A `--screen fe3d` a VM jelenetét rajzolja `FX_FE_TICKS=<n>` tick és `FX_FE_INPUT="30:P1DOWN 75:P1PUNCH 130:P2PUNCH"` után; a szkript a valódi futásban is hat (`FX_AUTOTEST=1 FX_SPEED=10`, kiírja a módokat; ilyenkor az ablak rejtett, nincs teljes képernyő, és mindkét harcos gépi – futtasd `SDL_AUDIODRIVER=dummy`-val és `FX_PREFDIR=<külön mappa>`-val, hogy ne szóljon és ne írja a felhasználó `options.cfg`-jét és `hiscores.dat`-ját; az `APPDATA` átírása ehhez nem elég, mert az SDL a valódi mappát kérdezi le). `FX_FE_ENTRY=<mód> FX_FE_G="59=60000,63=80000"` a képernyőkép-módban egy belépési módot mutat (pl. 1 = torna VS, 2 = rekord-névbeírás `62=50000,61=00000105`-tel, 6 = eredmények). A kihívó becsatlakozása az eredetiben halott kód; a port bővítésként megvalósítja (`challenger`, teszt: `FX_CHALLENGE=<mp>`).
6. **Folytatás, stáblista, FMV:** a CONTINUE képernyő, a rekordtábla, a videók (`src/video.c`, a CD-ről `tools/rip_video.py`-jal) és a stáblista kész. Tesztben a videók nem futnak (`FX_AUTOTEST`), csak `FX_VIDEOTEST=1`-gyel; `FX_NOVIDEO=1` kikapcsolja őket.
7. **Színezés:** az eredeti BRender-indexvilágítás CPU-n számolva (`shade_of` / `shade_l` a `src/main.c`-ben; leírás: `docs/FORMATS.md`, „Színezés”). A megvilágított textúrákat két textúrafokozattal közelíti: a `colmap` sorának fényereje, 48 fölött a paletta 137-es színe felé keverés (csillanás, a 60. sorra teljes; `FX_NOHIGHLIGHT=1` kikapcsolja). Az eredeti affin textúrázása nincs meg.
8. **Háttér és padló:** a háttér helyzete, a padló-részletesség három beállítása és a padló-animáció (`0x428f0a`, 0xa és 0xb aréna) az eredeti szerint kész.
9. **Sprite-effektek (`.slb`):** kész (`src/sprfx.c`): blokk-szikra és vér a találatnál, a `0xe1` mozdulat-esemény effektjei (töltés, torkolattűz, fúvókák, vízi fröccsenés), teleport a meccs elején (a harcosok és árnyékuk 1,75 mp-ig, a csóva legszélesebb pontjáig láthatatlanok, `0x444ea6` / `0x444f54`). A harcmotor a kéréseket a `Fight.fx` sorba teszi (képkockánként 4), a `main.c` minden tick után indítja és lépteti őket. `FX_SPRTRACE=1` kiírja a kéréseket. A lövedékek (`Sfxproj.c`) halott kód: egyik mozdulattábla sem indítja őket. Nyitott: a 2–4-es fajtájú sprite-ok elforgatása (Euler-szög) csak az eredeti képletéből van, élő összevetés nélkül.

## Eldöntött kérdések (a felhasználóval)
- Hálózati játék nem lesz a portban (szándékosan kimarad).
- Az ugrás közben tiltott ringből való kiesés saját döntés, nem az eredetiből származik; így marad.
- Az ugrás végén a földet érés után a harcos egy lépésben kerül a padlóra (`land_snap`, mint az eredeti `cb4e0` igazítása),
  így a JUMP LAND 3 eleji medence-ugrás megszűnt; a maradék kis eltérés az animációk pózkülönbsége.

## Munkamód
- Kis lépésekben haladunk. Minden változtatás után buildelünk, screenshotot vagy szimulációs logot nézünk, és frissítjük a dokumentációt.
- Kiadás előtt a Linuxos és a Windowsos buildet is ellenőrizzük.
- A felhasználó visszajelzései alapján haladunk a következő mérföldkőre, a `docs/ROADMAP.md` szerint.
- A felhasználóval magyarul beszélünk, a kódkommentek és a dokumentáció is magyar.
