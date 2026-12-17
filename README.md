# FX Fighter (DOS) – open port

An open-source C11 / SDL2 / OpenGL port of the original 1995 DOS version of FX Fighter.
It runs on your own copy of the original game data and does not emulate the original EXE.

This repository is a fork of the Turbo port (`fxfighter-turbo`). It keeps the Turbo engine and replaces the
data loading, the menus and several rules with the ones taken from the DOS `FIGHT.EXE`.

**Status:** playable. Fights, the original menus (title, character and arena select, VS screen, options,
hiscores, tournament, planet screen), the videos and the music work. Some details are still being checked
against the original; see `docs/DOS.md` for the state of each part (in Hungarian).

## Requirements

- The original DOS game files, extracted into one folder. It must contain `FIGHT.EXE` and the `FIGHT\` folder.
  No game data is included in this repository.
- Windows 10/11 (the DOS build is tested on Windows; the code is portable C11 with SDL2 and OpenGL).

## Running

Put `fxfighter.exe` and `SDL2.dll` next to `FIGHT.EXE` and the `FIGHT\` folder, then run `fxfighter.exe`.
Music tracks, if you have them, go in a `music\` folder next to the EXE (`trackNN.ogg`).

Settings are saved in `%APPDATA%\FXFighter\DOS\options.cfg`. Hiscores and statistics are saved in the same folder.

A launcher, `fxfighter-dos-launcher.exe`, edits these settings with normal controls, saves them and starts the game.
It starts the game by itself after 10 seconds unless you press a key or move the mouse; the delay can be changed or turned off.

## Android

`FXFighter-nodata.apk` on the releases page runs on Android 6.0+ (arm64 and 32-bit ARM). It contains no game data.
Install it, choose "Import game files" in the launcher and pick a folder or a ZIP file that holds `FIGHT.EXE`, the `FIGHT\` folder
and, if you have the music, `trackNN.ogg` files.

- Touch controls: eight-way pad on the left, PUNCH and KICK on the right (touch between them for both), ESC, pause and a letter keyboard.
- HD textures: "Import HD textures" takes the PNG or TGA files from a folder or a ZIP (see the texture section below for the file names).
- Bluetooth and USB controllers use the same code as on the PC, but have not been tested on Android yet.
- Build: `py -I android/build.py --nodata` (NDK, SDK build-tools and JDK 17, no Gradle). Details: `docs/ANDROID.md` (in Hungarian).

## Texture export and HD replacement

- **Export:** turn on "Export textures" in the launcher (or set `tex_dump=1`, or `FX_TEXDUMP=1`). At start-up all fighter, floor and
  background textures are saved as PNG files in a `textures_dump\` folder in the game folder (`f4.png`, `floor_h3.png`,
  `pic3.png`, ...), together with the port's generated skin textures (`f4_skin3.png`). Existing files are not overwritten.
- **Replacement:** put a PNG (or a 24/32-bit TGA) with the same name in a `textures\` folder in the game folder. It is loaded instead of the
  original, at any resolution up to 8192 (for example 2048×2048 instead of 256×256); a PNG wins over a TGA. Upscale the exported PNGs and copy them over. Keep the layout of the original sheet.
  "Skin in sheet + replacements" in the launcher (`tex_hd`) turns this on or off. When it is on, the empty single-colour tiles
  of the sheet get the generated skin, and the original sheet is saved as well in `textures_dump\orig\`.
- The original fighter textures take a slight tint from each arena's palette; a replacement texture keeps its own colours.

## Playable boss

Tick "Playable boss" in the launcher (`boss_playable=1`). On the character select screen, hold Up while you press punch or kick to pick the
final opponent (Rygil, fighter 9). Works in one- and two-player modes.

## Controls

The keys can be changed in the options menu (CONTROLS → REDEFINE KEYS). Esc leaves a fight.

## Debug and test switches

Environment variables used for testing (none are needed to play):

- `FX_PREFDIR=<folder>` – use another settings folder.
- `FX_AUTOTEST=1` – print state changes to the console.
- `FX_COMBOTRACE=1`, `FX_SELTRACE=1`, `FX_LIETRACE=1`, `FX_KO=1` – traces for the combo counter, the character select, lying fighters and KO screenshots.
- `--demo --arena N --p1 N --p2 N --ticks N --screenshot out.ppm` – run a fight headless and save a picture.

## Building (Windows, MSYS2 MinGW64)

Install the MSYS2 MinGW64 packages for gcc, SDL2 and libvorbis, then from the repository folder:

```
gcc -O2 -std=c11 -Wall -Wno-unused-function -Dmain=SDL_main -I/c/msys64/mingw64/include/SDL2 \
  src/main.c src/assets.c src/fight.c src/audio.c src/ui.c src/fe3d.c src/fe3d_gl.c src/fe3d_vm.c \
  src/video.c src/sprfx.c src/dosfe.c src/wdstack.c \
  -L/c/msys64/mingw64/lib -lmingw32 -lSDL2main -lSDL2 -Wl,-Bstatic -lvorbisfile -lvorbis -logg -Wl,-Bdynamic \
  -lopengl32 -mwindows -o build-win/fxfighter.exe
```

Launcher:

```
windres -i launcher/dos_launcher.rc -o res.o
gcc -O2 -municode -mwindows launcher/dos_launcher.c res.o -o fxfighter-dos-launcher.exe -lcomctl32 -lshell32 -lole32 -luuid
```

## Credits and legal

The original game and its data belong to their owners. This project contains only the new code.
Use it with your own copy of the game.
