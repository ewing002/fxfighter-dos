# Androidos változat

Ugyanaz a C-kód, mint a PC-n; az androidos részek `#ifdef __ANDROID__` mögött vannak.

## Fordítás
Gradle nélkül (NDK 27, SDK build-tools 36, JDK 17, SDL2 2.30.x forrás; az útvonalak környezeti változóval felülírhatók, lásd a szkript fejét):

```
py -I android/build.py            # a saját játékfájlokkal egybecsomagolva -> D:/ai/compiled/Fx Fighter Android/FXFighter.apk
py -I android/build.py --nodata   # játékfájlok nélkül -> FXFighter-nodata.apk
```
A játékfájlos APK jogvédett adatot tartalmaz: **csak saját használatra, nem tehető közzé.** Közzétenni a `--nodata` változatot lehet.
Aláírás: a gép debug kulcsa (`~/.android/debug.keystore`). Android 6.0+, arm64-v8a és armeabi-v7a.

## Felépítés
- `src/glport.h`, `src/gles.c`: az asztali OpenGL hívásai GLES 1.1 fölött. A `glBegin`/`glEnd` háromszögei egy tömbbe gyűlnek, kirajzolás csak valódi
  állapotváltáskor van. A nem kettő hatványa textúrákat átméretezi. Asztalon a fejléc csak az `SDL_opengl.h`-t húzza be.
- `src/vorbis_stb.h`, `third_party/stb_vorbis.c`: a zene (`music/trackNN.ogg`) az stb_vorbisszal, libvorbis nélkül.
- `src/android.c`, `src/touch.h`: érintőgombok (JNI), tesztparaméterek, napló. A rövid koppintás legalább 60 ms-ig látszik, hogy a 48 Hz-es játék észrevegye.
- `android/app/java`: `LauncherActivity` (indító, beállítások, import), `GameActivity` (SDL, külön `:game` folyamatban), `TouchPad` (gombok).

## Használat
- **Indító:** a PC-s launcher beállításai (`options.cfg`), automatikus indítás visszaszámlálással (alapból 10 mp, bármilyen érintés leállítja).
- **Játékfájlok:** az egybecsomagolt APK az első induláskor kimásolja őket. A másiknál „Import game files”: mappából vagy ZIP-ből (`FIGHT.EXE`, `FIGHT`,
  és ha van, `trackNN.ogg`). Helyük: `Android/data/org.fxfighterport.dos/files/`; a HD textúrák (`*.png` vagy `.tga`) a `textures/` mappába kerülnek. A ZIP-ben és a mappában a kis- és
  nagybetű, valamint a külső mappa neve mindegy; a ZIP-be a `music/` is tehető, így a zene is átjön.
- **Gombok:** bal oldalt nyolcirányú gyűrű, jobb oldalt PUNCH és KICK (a kettő közé érve mindkettő), fölül ESC, szünet (II) és ABC (betűbillentyűzet; a torna
  névbeírásánál magától megjelenik). Meccs közben az ESC / Vissza szünetet és kérdést ad; ugyanez fogad, ha a játék a háttérből tér vissza.
- **Kontroller:** Bluetooth/USB; használatakor az érintőgombok eltűnnek. Két játékos: a „First controller is player 2” bekapcsolásával az egyik érint, a
  másik kontrollerezik; vagy két kontroller.

## Kipróbálva (OnePlus NE2215, Android 15)
Indító, menük, beállítások, karakterválasztók, bolygók, harc, névbeírás 3D-ben, tornanevezés a képernyő-billentyűzettel, szünet, háttér és
visszatérés, ZIP-import. Nincs kipróbálva: kontroller, mappából importálás, 32 bites és régebbi (Android 6–14) telefon.

## HD textúrák
Az indító külön gombja: **Import HD textures** (mappából vagy ZIP-ből). Bármelyik mappából átveszi az összes `.png` és `.tga` fájlt (az `orig` nevű
almappákat kihagyja), és a `textures/` mappába teszi; a fájlnév egyezik az exportéval (`f4.png`, `floor_h3.png`, ...). A PNG előnyt élvez a TGA-val szemben.
Az indítóban a „Skin + replacements” legyen bejelölve (alapból az). A játék 2048×2048-ig biztonságos, 4096-nál a memória szűk lehet.
Az eredeti textúrák exportja PC-n megy (a launcher „Export textures” opciója), a felskálázott PNG-ket kell átvinni.

## Teszt
A játék mappájába tett `args.txt` sorai parancssori paraméterek, az `FX_NÉV=érték` sorokból környezeti változó lesz; a kiírás a `log.txt`-be megy:

```
adb shell "echo --demo > /sdcard/Android/data/org.fxfighterport.dos/files/args.txt"
adb shell am start -n org.fxfighterport.dos/.LauncherActivity
```
