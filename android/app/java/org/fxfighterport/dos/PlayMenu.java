package org.fxfighterport.dos;

import android.view.*;
import java.io.File;
import java.util.*;
import org.portui.*;

/** A lenyíló menü játék közben: FPS, hangerő, érintőgombok, a gombok áthelyezése, vissza / kilépés. A harc áll mögötte (szünet),
 *  minden változás azonnal látszik. A játék beállításait a játék maga menti (main.c port_setting); az érintőgombokéit a TouchPad. */
class PlayMenu extends Ui.Panel {
    static boolean left;                                    // a meccsből kilépett: a szünetet nem kell visszaadni

    static PlayMenu open(GameActivity a, boolean fight) {
        Ini ini = new Ini(new File(a.getFilesDir(), "options.cfg"));
        Lang.load(a, ini.str("language", ""));
        Map<String, Integer> now = new HashMap<>();
        Set<String> game = new HashSet<>(Arrays.asList("fps", "music", "sfx"));
        Ui ui = new Ui(a, new Ui.Store() {
            @Override public int get(String k, int d) { Integer v = now.get(k); return v == null ? ini.get(k, d) : v; }
            @Override public String str(String k, String d) { return ini.str(k, d); }
            @Override public void set(String k, String v) {
                int x = Integer.parseInt(v);
                now.put(k, x);
                if (game.contains(k)) GameActivity.nativeSetting(k, x);      // a játék alkalmazza és menti
                else new Ini(new File(a.getFilesDir(), "options.cfg")).set(k, v);   // az érintőgombokéit itt
                if (a.pad != null) a.pad.reload();
            }
        }, LauncherActivity.ACCENT);
        return new PlayMenu(a, ui, fight);
    }

    private PlayMenu(GameActivity a, Ui ui, boolean fight) {
        super(ui, null);
        LauncherActivity.displaySettings(ui, body, false);
        LauncherActivity.soundSettings(ui, body);
        LauncherActivity.touchSettings(ui, body, false);
        ui.button(body, "Move and resize the buttons", () -> { dismiss(); if (a.pad != null) a.pad.edit(true); });
        ui.button(body, "Back to the game", this::dismiss);
        if (fight) ui.button(body, "Leave the match", () -> { left = true; dismiss(); GameActivity.tap(KeyEvent.KEYCODE_ESCAPE); });
        ui.button(body, "Quit to the launcher", () -> { left = true; dismiss(); a.finish(); });
        place(Gravity.TOP | Gravity.END, ui.dp(390), 0, ui.dp(8));
    }

    @Override public void show() {
        super.show();
        scroll.setTranslationY(-scroll.getResources().getDisplayMetrics().heightPixels * 0.4f);      // a gombtól lefelé nyílik
        scroll.setAlpha(0);
        scroll.animate().translationY(0).alpha(1).setDuration(160).start();
    }
}
