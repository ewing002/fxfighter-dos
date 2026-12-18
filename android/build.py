"""Androidos build Gradle nélkül: CMake + NDK -> libSDL2.so, libmain.so; javac, d8, aapt2 -> APK, a debug kulccsal aláírva.
Használat:  py -I android/build.py            a saját játékfájlokkal egybecsomagolva (jogvédett adat: csak saját használatra!)
            py -I android/build.py --nodata   játékfájlok nélkül (közzétehető; az indító importálja őket)
A verziószám egy helyen: android/app/AndroidManifest.xml (versionName / versionCode), a PC-n a VERSION a src/launcher.c-ben.
Környezet: ANDROID_SDK, ANDROID_NDK, SDL2_SRC (2.30.x forrás), JDK, GAME (FIGHT.EXE, FIGHT, music), WORK, OUT."""
import glob, os, shutil, subprocess, sys, zipfile
A = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.dirname(A)
env = os.environ.get
NODATA = '--nodata' in sys.argv
SDK = env('ANDROID_SDK', 'C:/Android')
NDK = env('ANDROID_NDK', SDK + '/ndk/27.2.12479018')
SDL = env('SDL2_SRC', 'D:/ai/workdir/tristan/SDL2')
JDK = env('JDK') or sorted(glob.glob('C:/Program Files/Eclipse Adoptium/jdk-17*'))[-1]
GAME = env('GAME', 'D:/ai/compiled/Fx Fighter')
WORK = env('WORK', 'D:/ai/workdir/Fx Fighter/android')
OUT = env('OUT', 'D:/ai/compiled/Fx Fighter Android/FXFighter%s.apk' % ('-nodata' if NODATA else ''))
BT, JAR = SDK + '/build-tools/36.0.0', sorted(glob.glob(SDK + '/platforms/android-3*/android.jar'))[0]
os.environ['JAVA_HOME'] = JDK
os.environ['PATH'] = os.pathsep.join(['C:/msys64/clang64/bin', 'C:/msys64/mingw64/bin', JDK + '/bin', os.environ['PATH']])


def run(*a):
    subprocess.check_call([str(x) for x in a])


# ---- natív kód
libs = []
for abi in ('arm64-v8a', 'armeabi-v7a'):
    b = f'{WORK}/native/{abi}'
    if not os.path.exists(b + '/build.ninja'):
        run('cmake', '-S', PORT, '-B', b, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
            f'-DCMAKE_TOOLCHAIN_FILE={NDK}/build/cmake/android.toolchain.cmake', f'-DANDROID_ABI={abi}',
            '-DANDROID_PLATFORM=android-24', '-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON',
            '-DCMAKE_POLICY_VERSION_MINIMUM=3.5', f'-DSDL2_SRC={SDL}')
    run('cmake', '--build', b)
    for so in (b + '/libmain.so', b + '/sdl2/libSDL2.so'):
        if not os.path.exists(so): so = b + '/' + os.path.basename(so)
        dst = f'{WORK}/native/{abi}-stripped/{os.path.basename(so)}'
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        run(f'{NDK}/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-strip.exe', '--strip-unneeded', '-o', dst, so)
        libs.append((dst, f'lib/{abi}/{os.path.basename(so)}'))

# ---- Java, erőforrások
W = WORK + '/apk'
shutil.rmtree(W, ignore_errors=True)
os.makedirs(W + '/classes')
os.makedirs(W + '/gen')
RES = A + '/app/res'
subprocess.check_call([sys.executable, '-I', PORT + '/tools/make_art.py', 'android', RES])
run(BT + '/aapt2.exe', 'compile', '--dir', RES, '-o', W + '/res.zip')
run(BT + '/aapt2.exe', 'link', '-I', JAR, '--manifest', A + '/app/AndroidManifest.xml', '--java', W + '/gen',
    '-o', W + '/base.apk', W + '/res.zip')
java = [f for d in (SDL + '/android-project/app/src/main/java', A + '/app/java', W + '/gen')
        for f in glob.glob(d + '/**/*.java', recursive=True)]
run(JDK + '/bin/javac.exe', '-nowarn', '-encoding', 'UTF-8', '-source', '8', '-target', '8', '-Xlint:-options', '-bootclasspath',
    JAR, '-classpath', JAR + ';' + BT + '/core-lambda-stubs.jar', '-d', W + '/classes', *java)
run(JDK + '/bin/jar.exe', 'cf', W + '/app.jar', '-C', W + '/classes', '.')
run(BT + '/d8.bat', '--release', '--min-api', '24', '--lib', JAR, '--output', W, W + '/app.jar')

# ---- csomag (files.txt: méret<TAB>név; az indító ezeket másolja ki az első induláskor)
with zipfile.ZipFile(W + '/base.apk', 'a', zipfile.ZIP_DEFLATED) as z:
    z.write(W + '/classes.dex', 'classes.dex')
    for src, name in libs: z.write(src, name)
    z.write(SDL + '/LICENSE.txt', 'assets/SDL2-LICENSE.txt')
    # a nyelvek, a fordítói sablonok és a leírás
    for d, _, fs in os.walk(PORT + '/lang'):
        for f in fs:
            if f.endswith('.txt'): z.write(os.path.join(d, f), 'assets/' + os.path.relpath(os.path.join(d, f), PORT).replace(os.sep, '/'))
    subprocess.check_call([sys.executable, '-I', PORT + '/tools/lang_templates.py', W])
    z.write(W + '/lang_template.txt', 'assets/lang_template.txt')
    z.write(W + '/lang_template_game.txt', 'assets/lang_template_game.txt')
    if os.path.exists(PORT + '/docs/manual.html'): z.write(PORT + '/docs/manual.html', 'assets/manual.html')
    z.write(PORT + '/assets/launcher_scene.bmp', 'assets/data/launcher_scene.bmp')       # saját rajzolású háttér (tools/make_art.py)
    if not NODATA:
        names = [(GAME + '/FIGHT.EXE', 'FIGHT.EXE')]
        for d, _, fs in os.walk(GAME + '/FIGHT'):
            for f in fs:
                p = os.path.join(d, f)
                names.append((p, os.path.relpath(p, GAME).replace(os.sep, '/').upper()))
        names += [(p, 'music/' + os.path.basename(p).lower()) for p in glob.glob(GAME + '/music/track*.ogg')]
        names.sort(key=lambda t: t[1])
        for p, n in names: z.write(p, 'assets/game/' + n, zipfile.ZIP_STORED if n.endswith('.ogg') else zipfile.ZIP_DEFLATED)
        z.writestr('assets/files.txt', ''.join(f'{os.path.getsize(p)}\t{n}\n' for p, n in names))
os.makedirs(os.path.dirname(OUT), exist_ok=True)
run(BT + '/zipalign.exe', '-f', '-P', '16', '4', W + '/base.apk', W + '/aligned.apk')
run(BT + '/apksigner.bat', 'sign', '--ks', os.path.expanduser('~/.android/debug.keystore'), '--ks-pass', 'pass:android',
    '--v4-signing-enabled', 'false', '--out', OUT, W + '/aligned.apk')
print(OUT, os.path.getsize(OUT), 'bytes')
