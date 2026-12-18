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

Run `fxfighter.exe`: it opens the launcher. On its **Game files** page import your own copy of the game: the CD image (`.iso`), a `.zip`,
or `FIGHT.EXE` in the game's folder (ripped CD audio tracks next to the image, `02 ….ogg` …, become the music). You can also put `FIGHT.EXE`
and the `FIGHT\` folder next to the EXE by hand; music goes in a `music\` folder (`trackNN.ogg`).

Settings are saved in `%APPDATA%\FXFighter\DOS\options.cfg`. Hiscores and statistics are saved in the same folder.

The launcher ("Open Fighter", the port's own name; its background and icon are drawn by `tools/make_art.py`, nothing of the original artwork) is part of `fxfighter.exe` (the same window as the other ports): display, sound, keyboard, controller, fight, game, language
and game files pages. It starts the game by itself after 10 seconds unless you press a key or move the mouse; the delay can be changed or
turned off. Every addition to the original can be switched off one by one, or all at once with **Original**. It also has a benchmark,
tuning to a target FPS, texture export, and language files (`lang\<code>.txt`, `lang\game\<code>.txt`; Hungarian is included).
In the game: F11 fullscreen, Ctrl+F11 FPS counter, Ctrl+F12 screenshot. The full manual is `manual.html` (English and Hungarian).

## Android

`FXFighter-nodata.apk` on the releases page runs on Android 7.0+ (arm64 and 32-bit ARM). It contains no game data.
Install it, open the **Game files** page of the launcher and import a folder or a ZIP file that holds `FIGHT.EXE`, the `FIGHT\` folder
and, if you have the music, `trackNN.ogg` files.

- Touch controls: eight-way pad on the left, PUNCH and KICK on the right (touch between them for both), ESC, pause, a letter keyboard and a menu button.
  The pad and the buttons can be moved and resized; their visibility and transparency can be set.
- The menu button (or Back during a fight) opens a drop-down menu over the paused game: FPS, volume, touch buttons, leave the match.
- HD textures: "Export the textures" saves them on the phone too; "Import HD textures" takes the PNG or TGA files from a folder or a ZIP (see the texture section below for the file names).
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
  src/video.c src/sprfx.c src/dosfe.c src/wdstack.c src/overlay.c src/lang.c src/lui.c src/launcher.c \
  -L/c/msys64/mingw64/lib -lmingw32 -lSDL2main -lSDL2 -Wl,-Bstatic -lvorbisfile -lvorbis -logg -Wl,-Bdynamic \
  -lopengl32 -lcomdlg32 -lgdi32 -lshell32 -lole32 -luser32 -mwindows -o build-win/fxfighter.exe
```


## Credits and legal

The original game and its data belong to their owners. This project contains only the new code.
Use it with your own copy of the game.
