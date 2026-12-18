# Androidos változat

Ugyanaz a C-kód, mint a PC-n; az androidos részek `#ifdef __ANDROID__` mögött vannak.

## Fordítás
Gradle nélkül (NDK 27, SDK build-tools 36, JDK 17, SDL2 2.30.x forrás; az útvonalak környezeti változóval felülírhatók, lásd a szkript fejét):

```
py -I android/build.py            # a saját játékfájlokkal egybecsomagolva -> D:/ai/compiled/Fx Fighter Android/FXFighter.apk
py -I android/build.py --nodata   # játékfájlok nélkül -> FXFighter-nodata.apk
```
A játékfájlos APK jogvédett adatot tartalmaz: **csak saját használatra, nem tehető közzé.** Közzétenni a `--nodata` változatot lehet.
Aláírás: a gép debug kulcsa (`~/.android/debug.keystore`). Android 7.0+ (API 24: a közös `portui` a `java.util.function`-t használja), arm64-v8a és armeabi-v7a.
A háttér és az ikon saját rajzolású (`tools/make_art.py`, a build hívja; `assets/launcher_scene.bmp`), ezért a `--nodata` APK-ban is benne van. Az APK-ba kerül még a `lang\`, a fordítói sablonok (`tools/lang_templates.py`) és a `docs/manual.html`.

## Felépítés
- `src/glport.h`, `src/gles.c`: az asztali OpenGL hívásai GLES 1.1 fölött. A `glBegin`/`glEnd` háromszögei egy tömbbe gyűlnek, kirajzolás csak valódi
  állapotváltáskor van. A nem kettő hatványa textúrákat átméretezi. Asztalon a fejléc csak az `SDL_opengl.h`-t húzza be.
- `src/vorbis_stb.h`, `third_party/stb_vorbis.c`: a zene (`music/trackNN.ogg`) az stb_vorbisszal, libvorbis nélkül.
- `src/android.c`, `src/touch.h`: érintőgombok (JNI), tesztparaméterek, napló. A rövid koppintás legalább 60 ms-ig látszik, hogy a 48 Hz-es játék észrevegye.
- `android/app/java/org/portui`: a portok közös androidos indítója (a Walker portból: `Ui`, `Ini`, `Lang`, `Files`, `PortLauncher`; az FX miatt két
  bővítés: `iniFile()` felülírható, és a háttérkép a `files` mappából is jöhet).
- `android/app/java/org/fxfighterport/dos`: `LauncherActivity` (a `PortLauncher` oldalai, import, benchmark), `GameActivity` (SDL, külön `:game`
  folyamatban; `renderText`, `openMenu`), `PlayMenu` (a lenyíló menü), `TouchPad` (gombok, áthelyezés).

## Használat
- **Indító:** a PC-s launcherrel azonos felépítés (bal oldalt cím, állapot, Play visszaszámlálással; jobbra az oldalak: Display, Sound, Touch
  controls, Controller, Fight, Game, Language, Game files). A beállítások a `files/options.cfg`-ben, ugyanazokkal a kulcsokkal, mint PC-n.
  Kontrollerrel is kezelhető (A = választ, B = vissza, Start = Play). A leírás (`manual.html`) az alkalmazáson belül nyílik.
- **Játékfájlok:** az egybecsomagolt APK az első induláskor kimásolja őket. A másiknál a Game files oldalon: mappából vagy ZIP-ből (`FIGHT.EXE`, `FIGHT`,
  és ha van, `trackNN.ogg` vagy a CD-rip `NN ….ogg` sávjai). Helyük: `Android/data/org.fxfighterport.dos/files/`. A kis- és nagybetű és a külső mappa neve mindegy.
- **Gombok:** bal oldalt nyolcirányú gyűrű, jobb oldalt PUNCH és KICK (a kettő közé érve mindkettő), fölül ESC, ABC (betűbillentyűzet; a torna
  névbeírásánál magától megjelenik), szünet (II) és jobb szélen a menü (☰). A gyűrű és az ütés/rúgás pár áthelyezhető és átméretezhető
  (`touch_pad_x/y/s`, `touch_act_x/y/s` az `options.cfg`-ben), a láthatóság `touchshow` (0 ki, 1 automatikus, 2 mindig), az átlátszóság `touchalpha`.
- **Lenyíló menü (`PlayMenu`):** a ☰, harc közben a Vissza gomb, vagy a kontroller Select gombja nyitja; a harc szünetel alatta. FPS, zene és
  effekt hangereje (a játék alkalmazza és menti: `nativeSetting` → `port_setting`), érintőgombok, áthelyezés, vissza / kilépés a meccsből / az indítóba.
- **Kontroller:** Bluetooth/USB; használatakor az érintőgombok eltűnnek (automatikus módban). A gombok átállíthatók (`pad_punch` …), mint PC-n.
- **Benchmark, hangolás, textúra-kimentés:** a launcher `--benchmark` / `--tune <fps>` / `--export-textures` kapcsolóval indítja a játékot; az
  eredmény a `files` mappába kerül (`benchmark.txt`, `tune.txt`), visszatéréskor az indító kiírja.

## Kipróbálva (OnePlus NE2215, Android 15; a v0.6.0 új indítója és menüje még nincs telefonon kipróbálva)
Indító, menük, beállítások, karakterválasztók, bolygók, harc, névbeírás 3D-ben, tornanevezés a képernyő-billentyűzettel, szünet, háttér és
visszatérés, ZIP-import. Nincs kipróbálva: kontroller, mappából importálás, 32 bites és régebbi (Android 6–14) telefon.

## HD textúrák
A Game oldal gombja: **Import HD textures** (mappából vagy ZIP-ből); az **Export the textures** a telefonon is kimenti őket (`textures_dump`). Bármelyik mappából átveszi az összes `.png` és `.tga` fájlt (az `orig` nevű
almappákat kihagyja), és a `textures/` mappába teszi; a fájlnév egyezik az exportéval (`f4.png`, `floor_h3.png`, ...). A PNG előnyt élvez a TGA-val szemben.
Az indítóban a „HD textures” legyen bekapcsolva (alapból az). A játék 2048×2048-ig biztonságos, 4096-nál a memória szűk lehet.

## Teszt
A játék mappájába tett `args.txt` sorai parancssori paraméterek, az `FX_NÉV=érték` sorokból környezeti változó lesz; a kiírás a `log.txt`-be megy:

```
adb shell "echo --demo > /sdcard/Android/data/org.fxfighterport.dos/files/args.txt"
adb shell am start -n org.fxfighterport.dos/.LauncherActivity
```
