package org.fxfighterport.dos;

import android.os.*;
import android.view.*;
import java.io.*;
import java.util.*;
import org.libsdl.app.SDLActivity;
import org.portui.Ui;

/** Az SDL a játékot (libmain.so) a saját szálán futtatja; az érintőgombok a képe fölött vannak. Jobb felül a kis menügomb (vagy a
 *  kontroller Select / Back gombja, vagy a telefon Vissza gombja harc közben) nyitja a lenyíló menüt (PlayMenu); amíg nyitva van, a harc áll. */
public class GameActivity extends SDLActivity {
    TouchPad pad;
    private PlayMenu menu;
    private final Handler handler = new Handler(Looper.getMainLooper());

    /** Az 1. játékos gombjai: bal, jobb, fel, le, ütés, rúgás (bit 0..5). */
    static native void nativeTouch(int bits);
    /** bit 0: meccs folyik; bit 1: a torna a neveket kéri (betűbillentyűzet kell); bit 2: a meccs szünetel. */
    static native int nativeState();
    /** a lenyíló menü változásai a játéknak (android.c -> main.c port_setting) */
    static native void nativeSetting(String key, int value);

    static void touch(int bits) { if (!mBrokenLibraries) nativeTouch(bits); }

    static void tap(int keycode) {
        if (mBrokenLibraries) return;
        onNativeKeyDown(keycode);
        onNativeKeyUp(keycode);
    }

    @Override protected String[] getLibraries() { return new String[]{"SDL2", "main"}; }

    /** A játék mappája, az indító kapcsolói (--benchmark ...), teszthez a mappa args.txt fájljának sorai is (kapcsolók és FX_NÉV=érték). */
    @Override protected String[] getArguments() {
        File dir = LauncherActivity.gameDir(this);
        List<String> a = new ArrayList<>(Collections.singletonList(dir.getPath()));
        String[] x = getIntent().getStringArrayExtra("args");
        if (x != null) for (String s : x) if (!s.equals("--touch-edit")) a.add(s);
        File f = new File(dir, "args.txt");
        if (f.isFile())
            try (BufferedReader r = new BufferedReader(new FileReader(f))) {
                for (String s; (s = r.readLine()) != null; ) if (!s.trim().isEmpty()) a.add(s.trim());
            } catch (IOException ignored) { }
        return a.toArray(new String[0]);
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mBrokenLibraries) return;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        pad = new TouchPad(this);
        addContentView(pad, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        String[] x = getIntent().getStringArrayExtra("args");
        if (x != null && Arrays.asList(x).contains("--touch-edit")) handler.postDelayed(() -> pad.edit(true), 600);
        handler.postDelayed(poll, 500);
        Ui.hideBars(getWindow());
    }

    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) Ui.hideBars(getWindow());
    }

    private final Runnable poll = new Runnable() {
        boolean want;
        @Override public void run() {
            if (isFinishing() || pad == null) return;
            boolean k = (nativeState() & 2) != 0;
            if (k != want) { want = k; pad.setKeyboard(k); }
            handler.postDelayed(this, 150);
        }
    };

    @Override protected void onPause() {
        if (pad != null) {
            pad.releaseAll();
            if (!isFinishing() && menu == null && (nativeState() & 1) != 0) openMenu();     // visszatéréskor a menü fogad, a harc áll
        }
        super.onPause();
    }

    @Override protected void onDestroy() {
        handler.removeCallbacks(poll);
        if (menu != null) menu.dismiss();
        super.onDestroy();
        System.exit(0);                                     // a saját folyamata: a következő indítás tisztán induljon
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK) {      // az SDL felülete elnyelné
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) escape();
            return true;
        }
        if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_SELECT && (nativeState() & 1) != 0) {   // kontroller: a menü
            if (e.getAction() == KeyEvent.ACTION_UP) openMenu();
            return true;
        }
        if (pad != null && e.getAction() == KeyEvent.ACTION_DOWN && e.isFromSource(InputDevice.SOURCE_GAMEPAD)) pad.setControls(false);
        return super.dispatchKeyEvent(e);
    }

    @Override public void onBackPressed() { escape(); }

    /** Esc: a menükben egy lépés vissza; meccs közben a lenyíló menü. */
    void escape() {
        if (mBrokenLibraries) return;
        if ((nativeState() & 1) == 0) { tap(KeyEvent.KEYCODE_ESCAPE); return; }
        openMenu();
    }

    /** A kis menügomb jobb felül (TouchPad), a kontroller Select gombja, a Vissza gomb: a lenyíló menü; harc közben szünet alatt. */
    void openMenu() {
        if (isFinishing() || menu != null || mBrokenLibraries) return;
        if (pad != null) pad.releaseAll();
        boolean fight = (nativeState() & 1) != 0;
        boolean paused = fight && (nativeState() & 4) == 0;
        if (paused) tap(KeyEvent.KEYCODE_BREAK);            // Pause: a harc áll, amíg a menü nyitva van
        menu = PlayMenu.open(this, fight);
        menu.setOnDismissListener(d -> {
            menu = null;
            if (pad != null) pad.reload();
            if (paused && !isFinishing() && !PlayMenu.left) tap(KeyEvent.KEYCODE_BREAK);
            PlayMenu.left = false;
            Ui.hideBars(getWindow());
        });
        menu.show();
    }

    /** Szöveg a játék képére (FPS, üzenetek) a rendszer betűtípusával, Robotóval: {szélesség, magasság, ARGB pontok ...}. A játék száláról hívva (android.c). */
    public int[] renderText(String s, int size) {
        android.graphics.Paint p = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG | android.graphics.Paint.SUBPIXEL_TEXT_FLAG);
        p.setTypeface(android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.NORMAL));
        p.setTextSize(size);
        p.setColor(0xFFFFFFFF);
        android.graphics.Paint.FontMetrics m = p.getFontMetrics();
        int w = (int) Math.ceil(p.measureText(s)) + 4, h = (int) Math.ceil(m.descent - m.ascent) + 4;
        android.graphics.Bitmap b = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888);
        new android.graphics.Canvas(b).drawText(s, 2, 2 - m.ascent, p);
        int[] r = new int[2 + w * h];
        r[0] = w; r[1] = h;
        b.getPixels(r, 2, w, 0, 0, w, h);
        b.recycle();
        return r;
    }
}
