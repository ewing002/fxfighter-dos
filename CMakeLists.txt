cmake_minimum_required(VERSION 3.16)
project(fxfighter C)

set(CMAKE_C_STANDARD 11)

if(ANDROID)
  # SDL2 forrásból (-DSDL2_SRC=<mappa>), GLES 1.1, stb_vorbis; az APK-t az android/build.py rakja össze
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  set(SDL_TEST OFF CACHE BOOL "" FORCE)
  add_subdirectory(${SDL2_SRC} sdl2)
  add_library(main SHARED src/main.c src/assets.c src/fight.c src/audio.c src/ui.c src/fe3d.c src/fe3d_gl.c src/fe3d_vm.c
    src/video.c src/sprfx.c src/dosfe.c src/wdstack.c src/gles.c src/android.c src/overlay.c src/lang.c third_party/stb_vorbis.c)
  # mint a PC-n: előjeles char, összevont szorzás-összeadás nélkül
  target_compile_options(main PRIVATE -fsigned-char -ffp-contract=off -Wall -Wno-unused-function)
  set_source_files_properties(third_party/stb_vorbis.c PROPERTIES COMPILE_OPTIONS -w)
  target_link_libraries(main PRIVATE SDL2::SDL2 GLESv1_CM m log)
  return()
endif()
find_package(SDL2 REQUIRED)
find_package(OpenGL REQUIRED)

add_executable(fxfighter WIN32 src/main.c src/assets.c src/fight.c src/audio.c src/ui.c src/fe3d.c src/fe3d_gl.c src/fe3d_vm.c src/video.c src/sprfx.c src/dosfe.c src/wdstack.c
  src/overlay.c src/lang.c)
if(WIN32)   # a launcher a fxfighter.exe része (src/launcher.c, az ablak: src/lui.c)
  target_sources(fxfighter PRIVATE src/lui.c src/launcher.c)
  target_link_libraries(fxfighter PRIVATE comdlg32 gdi32 shell32 ole32 user32)
endif()
target_include_directories(fxfighter PRIVATE ${SDL2_INCLUDE_DIRS})
if(TARGET SDL2::SDL2)
  target_link_libraries(fxfighter PRIVATE SDL2::SDL2main SDL2::SDL2 OpenGL::GL)
else()
  target_link_libraries(fxfighter PRIVATE ${SDL2_LIBRARIES} OpenGL::GL)
endif()
if(NOT MSVC)
  target_link_libraries(fxfighter PRIVATE m)
  target_compile_options(fxfighter PRIVATE -Wall -Wextra -O2)
endif()
# a DOS-os CD zenéje Ogg Vorbis (music/trackNN.ogg): libvorbisfile
find_package(PkgConfig REQUIRED)
pkg_check_modules(VORBISFILE REQUIRED IMPORTED_TARGET vorbisfile)
target_link_libraries(fxfighter PRIVATE PkgConfig::VORBISFILE)

# headless checks (no SDL): fight simulator, the 3D front end asset check and its script VM
add_executable(fightsim tests/fightsim.c src/fight.c src/assets.c)
add_executable(fecheck tests/fecheck.c src/fe3d.c src/assets.c)
add_executable(fevm tests/fevm.c src/fe3d_vm.c src/fe3d.c src/assets.c)
add_executable(brpcheck tests/brpcheck.c src/video.c)
if(NOT MSVC)
  target_link_libraries(fightsim PRIVATE m)
  target_link_libraries(fecheck PRIVATE m)
  target_link_libraries(fevm PRIVATE m)
endif()
