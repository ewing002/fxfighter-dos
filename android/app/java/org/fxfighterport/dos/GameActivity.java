package org.fxfighterport.dos;

import android.app.AlertDialog;
import android.os.*;
import android.view.*;
import java.io.*;
import java.util.*;
import org.libsdl.app.SDLActivity;

/** Az SDL a játékot (libmain.so) a saját szálán futtatja; az érintőgombok a képe fölött vannak. */
public class GameActivity extends SDLActivity {
    private TouchPad pad;
    private AlertDialog menu;
    private final Handler handler = new Handler(Looper.getMainLooper());

    /** Az 1. játékos gombjai: bal, jobb, fel, le, ütés, rúgás (bit 0..5). */
    static native void nativeTouch(int bits);
    /** bit 0: meccs folyik; bit 1: a torna a neveket kéri (betűbillentyűzet kell); bit 2: a meccs szünetel. */
    static native int nativeState();

    static void touch(int bits) { if (!mBrokenLibraries) nativeTouch(bits); }

    static void tap(int keycode) {
        if (mBrokenLibraries) return;
        onNativeKeyDown(keycode);
        onNativeKeyUp(keycode);
    }

    @Override protected String[] getLibraries() { return new String[]{"SDL2", "main"}; }

    /** A játék mappája; teszthez a mappa args.txt fájljának sorai is (kapcsolók és FX_NÉV=érték). */
    @Override protected String[] getArguments() {
        File dir = LauncherActivity.gameDir(this);
        List<String> a = new ArrayList<>(Collections.singletonList(dir.getPath()));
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
        pad = new TouchPad(this);
        addContentView(pad, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        handler.postDelayed(poll, 500);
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
            if (!isFinishing() && (nativeState() & 1) != 0) escape();      // visszatéréskor a szünet menüje fogad
        }
        super.onPause();
    }

    @Override protected void onDestroy() {
        handler.removeCallbacks(poll);
        super.onDestroy();
        System.exit(0);                                     // a saját folyamata: a következő indítás tisztán induljon
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK) {      // az SDL felülete elnyelné
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) escape();
            return true;
        }
        if (pad != null && e.getAction() == KeyEvent.ACTION_DOWN && e.isFromSource(InputDevice.SOURCE_GAMEPAD)) pad.setControls(false);
        return super.dispatchKeyEvent(e);
    }

    @Override public void onBackPressed() { escape(); }

    /** Esc: a menükben egy lépés vissza; meccs közben szünet és kérdés. */
    void escape() {
        if (mBrokenLibraries) return;
        if ((nativeState() & 1) == 0) { tap(KeyEvent.KEYCODE_ESCAPE); return; }
        if (menu != null && menu.isShowing()) return;
        pad.releaseAll();
        if ((nativeState() & 4) == 0) tap(KeyEvent.KEYCODE_BREAK);     // Pause
        final boolean[] left = {false};
        menu = new AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert).setTitle("Paused")
            .setItems(new CharSequence[]{"Continue", "Leave the match", "Exit game"}, (d, i) -> {
                if (i == 1) { left[0] = true; tap(KeyEvent.KEYCODE_ESCAPE); }
                if (i == 2) { left[0] = true; finishAndRemoveTask(); }
            }).create();
        menu.setOnDismissListener(d -> { if (!left[0]) tap(KeyEvent.KEYCODE_BREAK); });
        menu.show();
    }
}
