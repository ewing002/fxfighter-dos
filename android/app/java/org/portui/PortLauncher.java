package org.portui;

import android.app.Activity;
import android.content.*;
import android.database.Cursor;
import android.graphics.*;
import android.graphics.drawable.*;
import android.hardware.input.InputManager;
import android.net.Uri;
import android.os.*;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.view.*;
import android.webkit.WebView;
import android.widget.*;
import java.io.*;
import java.util.*;

/** The launcher of a port: the game's own picture behind, logo / status / Play on the left, the pages of the settings on the
 *  right, chosen with the buttons on the left (as in the PC launcher). Starts the game by itself after a settable time without input. A port extends this with its own settings. */
public abstract class PortLauncher extends Activity implements InputManager.InputDeviceListener {
    protected Ui ui;
    protected Ini ini;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private TextView play, status;
    private ScrollView scroll;
    private int left;                                       // seconds of the countdown, 0 = not running
    private boolean away;
    private static final int[] AUTO = {0, 3, 5, 10, 15, 20, 30, 60};
    private static final int OPEN_LANG = 1, SAVE_LAUNCHER = 2, SAVE_GAME = 3, FILES = 4, FOLDER = 5;
    private boolean busy;

    /** The game's settings file (the same key=value lines as on the PC). */
    protected File iniFile() { return new File(getFilesDir(), "walker.ini"); }
    protected abstract String title();
    protected abstract String subtitle();
    protected abstract int accent();
    protected abstract void settings();                     // calls page(name) for each page and fills it
    protected abstract Intent game(String... args);
    protected abstract void original();                     // every addition off
    protected abstract void reset();
    protected String status() { return Ui.t("Ready to play"); }
    protected boolean ready() { return true; }              // the game's files are there
    /** Is a file of this name (small letters, without folders) worth reading for import? .zip files are opened by the launcher itself. */
    protected boolean wanted(String name) { return false; }
    /** Checks the files and puts them in place; "" or what is wrong. Runs in the background. */
    protected String importFiles(List<File> files) { return ""; }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (Build.VERSION.SDK_INT >= 28) {
            WindowManager.LayoutParams p = getWindow().getAttributes();
            p.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(p);
        }
        ini = new Ini(iniFile());
        ui = new Ui(this, ini, accent());
        Lang.install(this);
        build();
        ((InputManager) getSystemService(INPUT_SERVICE)).registerInputDeviceListener(this, handler);
        if (b == null && !getIntent().getBooleanExtra("stay", false)) countdown();
    }

    @Override protected void onDestroy() {
        ((InputManager) getSystemService(INPUT_SERVICE)).unregisterInputDeviceListener(this);
        super.onDestroy();
    }
    @Override public void onInputDeviceAdded(int id) { ui.changed(); }
    @Override public void onInputDeviceRemoved(int id) { ui.changed(); }
    @Override public void onInputDeviceChanged(int id) { }

    @Override protected void onResume() {
        super.onResume();
        if (away) { away = false; ini.load(); back(); rebuild(); }      // the game's own menu changes the settings too
    }
    /** back from the game */
    protected void back() { }

    @Override protected void onPause() { stop(); super.onPause(); }
    @Override public void onWindowFocusChanged(boolean on) { super.onWindowFocusChanged(on); if (on) Ui.hideBars(getWindow()); }

    // ---------------------------------------------------------------- the screen
    protected void rebuild() { int y = scroll.getScrollY(); build(); scroll.post(() -> scroll.scrollTo(0, y)); }

    private final List<String> pageNames = new ArrayList<>();
    private final List<LinearLayout> pageViews = new ArrayList<>();
    private final List<TextView> navButtons = new ArrayList<>();
    private int sel;
    private FrameLayout panel;

    /** A page of the settings, as on the PC: a button on the left, its controls on the right. settings() calls this once for each. */
    protected LinearLayout page(String name) {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setPadding(ui.dp(6), ui.dp(6), ui.dp(6), ui.dp(10));
        pageNames.add(name);
        pageViews.add(l);
        return l;
    }

    /** Original and the manual, on the Game page */
    protected void commonButtons(LinearLayout g) {
        ui.button(g, "Original", () -> { original(); ui.changed(); status.setText(Ui.t("Original settings: every addition is switched off")); });
        ui.button(g, "Open the manual", this::manual);
    }

    private void build() {
        ui.forget();
        pageNames.clear(); pageViews.clear(); navButtons.clear();
        Lang.ensureGame(this, ini.str("language", ""));
        Lang.load(this, ini.str("language", ""));
        float high = getResources().getDisplayMetrics().heightPixels / getResources().getDisplayMetrics().density;
        LinearLayout root = new LinearLayout(this), side = new LinearLayout(this), top = new LinearLayout(this);
        Bitmap scene = picture("launcher_scene.bmp"), logo = picture("launcher_logo.bmp");
        root.setBackground(new Scene(scene));
        root.setOnApplyWindowInsetsListener((v, in) -> {
            if (Build.VERSION.SDK_INT >= 28 && in.getDisplayCutout() != null) v.setPadding(in.getDisplayCutout().getSafeInsetLeft(), 0, in.getDisplayCutout().getSafeInsetRight(), 0);
            return in;
        });
        settings();
        if (sel >= pageNames.size()) sel = 0;
        side.setOrientation(LinearLayout.VERTICAL);
        side.setPadding(ui.dp(16), ui.dp(10), ui.dp(10), ui.dp(14));
        top.setOrientation(LinearLayout.VERTICAL);
        top.setGravity(Gravity.CENTER_HORIZONTAL);
        if (logo != null) {
            ImageView i = new ImageView(this);
            i.setImageBitmap(clear(logo));
            i.setContentDescription(title());
            top.addView(i, new LinearLayout.LayoutParams(-1, ui.dp(Math.min(170, high * 0.28f))));
        } else top.addView(ui.text(title(), 30, Ui.INK));
        TextView sub = ui.text(subtitle(), 12.5f, Ui.DIM);
        sub.setGravity(Gravity.CENTER);
        top.addView(sub);
        try {
            android.content.pm.PackageInfo pi = getPackageManager().getPackageInfo(getPackageName(), 0);
            TextView v = ui.text("v" + pi.versionName + " (" + (Build.VERSION.SDK_INT >= 28 ? pi.getLongVersionCode() : pi.versionCode) + ")", 11, Ui.FAINT);
            v.setGravity(Gravity.CENTER);
            top.addView(v);
        } catch (android.content.pm.PackageManager.NameNotFoundException ignored) { }
        for (int i = 0; i < pageNames.size(); i++) {
            final int k = i;
            TextView n = ui.button(pageNames.get(i), false, () -> select(k));
            n.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            n.setPadding(ui.dp(14), ui.dp(8), ui.dp(10), ui.dp(8));
            LinearLayout.LayoutParams np = new LinearLayout.LayoutParams(-1, -2);
            np.topMargin = ui.dp(i == 0 ? 10 : 5);
            top.addView(n, np);
            navButtons.add(n);
        }
        ScrollView nav = new ScrollView(this);
        nav.setFocusable(false);
        nav.setVerticalScrollBarEnabled(false);
        nav.addView(top);
        side.addView(nav, new LinearLayout.LayoutParams(-1, 0, 1));
        status = ui.text("", 12.5f, Ui.INK);
        status.setGravity(Gravity.CENTER);
        status.setMaxLines(4);
        side.addView(status, new LinearLayout.LayoutParams(-1, -2));
        play = ui.button("Play", true, this::play);
        play.setTextSize(20);
        LinearLayout.LayoutParams pp = new LinearLayout.LayoutParams(-1, ui.dp(58));
        pp.topMargin = ui.dp(8);
        side.addView(play, pp);
        root.addView(side, new LinearLayout.LayoutParams(ui.dp(230), -1));

        panel = new FrameLayout(this);
        panel.setBackground(ui.round(Ui.GLASS, 14, 0x22FFFFFF));
        FrameLayout.LayoutParams fp = new FrameLayout.LayoutParams(-1, -1);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -1, 1);
        lp.setMargins(ui.dp(6), ui.dp(12), ui.dp(16), ui.dp(12));
        root.addView(panel, lp);
        scroll = new ScrollView(this);
        scroll.setFocusable(false);
        scroll.setVerticalScrollBarEnabled(false);
        panel.addView(scroll, fp);
        show();
        setContentView(root);
        Ui.hideBars(getWindow());
        play.requestFocus();
        ui.watch(this::refresh);
    }

    private void select(int i) { if (i != sel) { sel = i; scroll.scrollTo(0, 0); show(); } }

    private void show() {
        scroll.removeAllViews();
        if (pageViews.get(sel).getParent() != null) ((ViewGroup) pageViews.get(sel).getParent()).removeView(pageViews.get(sel));
        scroll.addView(pageViews.get(sel));
        for (int i = 0; i < navButtons.size(); i++) {
            TextView n = navButtons.get(i);
            boolean on = i == sel;
            n.setTextColor(on ? Ui.ON_ACCENT : Ui.INK);
            n.setTypeface(on ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
            n.setBackground(on ? ui.states(ui.accent, Ui.mixed(ui.accent), 10) : ui.states(0x2A000000, 0x48FFFFFF, 10));
        }
    }

    private void refresh() {
        play.setText(left > 0 ? Ui.t("Play") + " (" + left + ")" : Ui.t("Play"));
        boolean ok = ready() && !busy;
        play.setEnabled(ok);
        play.setAlpha(ok ? 1 : 0.4f);
        if (!busy) status.setText(status());
    }

    private Bitmap picture(String name) {
        File own = new File(getFilesDir(), name);                // made on the phone from the player's own files, if the port does that
        if (own.isFile()) return BitmapFactory.decodeFile(own.getPath());
        try (InputStream i = getAssets().open("data/" + name)) { return BitmapFactory.decodeStream(i); } catch (IOException e) { return null; }
    }

    /** the logo stands on black: what is dark becomes see-through */
    private static Bitmap clear(Bitmap in) {
        int w = in.getWidth(), h = in.getHeight();
        int[] p = new int[w * h];
        in.getPixels(p, 0, w, 0, 0, w, h);
        for (int i = 0; i < p.length; i++) {
            int m = Math.max(p[i] >> 16 & 255, Math.max(p[i] >> 8 & 255, p[i] & 255));
            p[i] = Math.min(255, m * 255 / 56) << 24 | p[i] & 0xFFFFFF;
        }
        return Bitmap.createBitmap(p, w, h, Bitmap.Config.ARGB_8888);
    }

    /** the game's picture over the whole screen, darker on the left where the logo is */
    private class Scene extends Drawable {
        final Bitmap b; final Paint p = new Paint(Paint.FILTER_BITMAP_FLAG);
        Scene(Bitmap x) { b = x; }
        @Override public void draw(Canvas c) {
            Rect r = getBounds();
            p.setShader(null);
            c.drawColor(0xFF0B0D16);
            if (b != null) {
                float k = Math.max(r.width() / (float) b.getWidth(), r.height() / (float) b.getHeight()), w = b.getWidth() * k, h = b.getHeight() * k;
                c.drawBitmap(b, null, new RectF(r.left, r.bottom - h, r.left + w, r.bottom), p);
            }
            p.setShader(new LinearGradient(0, 0, r.width() * 0.5f, 0, 0xC00B0D16, 0x500B0D16, Shader.TileMode.CLAMP));
            c.drawRect(r, p);
        }
        @Override public void setAlpha(int a) { }
        @Override public void setColorFilter(ColorFilter f) { }
        @Override public int getOpacity() { return PixelFormat.OPAQUE; }
    }

    // ---------------------------------------------------------------- settings every port has
    protected void languageSettings(LinearLayout c) {
        Map<String, String> l = Lang.available(this);
        String[] code = l.keySet().toArray(new String[0]), name = l.values().toArray(new String[0]);
        ui.list(c, "Language", null, name, () -> { String n = ini.str("language", ""); for (int i = 0; i < code.length; i++) if (code[i].equals(n)) return i; return 0; },
            i -> { ini.set("language", code[i]); handler.post(this::rebuild); });
        ui.note(c, "Translate it: save the two lists, write the translations after the arrows, name the files after the language (de-launcher.txt, de-game.txt) and load them here.");
        ui.button(c, "Save the launcher's texts", () -> pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("text/plain").putExtra(Intent.EXTRA_TITLE, "xx-launcher.txt"), SAVE_LAUNCHER));
        ui.button(c, "Save the game's texts", () -> pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("text/plain").putExtra(Intent.EXTRA_TITLE, "xx-game.txt"), SAVE_GAME));
        ui.button(c, "Load a translated file", () -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*"), OPEN_LANG));
    }

    protected void importSettings(LinearLayout c) {
        ui.button(c, "Import from disk images (3 x .adf or .zip)", () -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*").putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), FILES));
        ui.button(c, "Import from a folder", () -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), FOLDER));
    }

    private void pick(Intent in, int what) {
        if (busy) return;
        if (what != FOLDER) in.addCategory(Intent.CATEGORY_OPENABLE);
        try { startActivityForResult(in, what); } catch (ActivityNotFoundException e) { ui.ask(title(), e.toString(), null, null); }
    }

    protected void autostartSettings(LinearLayout c) {
        String[] n = new String[AUTO.length];
        for (int i = 0; i < n.length; i++) n[i] = i == 0 ? "Off" : AUTO[i] + " s";
        ui.list(c, "Start by itself", "After this much time without any input.", n, () -> { int v = ui.get("autostart", 10); for (int i = 0; i < AUTO.length; i++) if (AUTO[i] == v) return i; return 3; },
            i -> ui.set("autostart", AUTO[i]));
    }

    protected void resetButton(LinearLayout c) {
        ui.button(c, "Reset all settings", () -> ui.ask("Reset all settings", "Set everything back to its default, the places of the touch buttons and the controller buttons too?", "Reset", () -> { reset(); rebuild(); }));
    }

    @Override protected void onActivityResult(int req, int res, Intent in) {
        if (res != RESULT_OK || in == null || (in.getData() == null && in.getClipData() == null)) return;
        if (req == FILES || req == FOLDER) { importing(in, req == FOLDER); return; }
        Uri u = in.getData();
        try {
            if (req != OPEN_LANG) {
                try (InputStream i = getAssets().open(req == SAVE_GAME ? "lang_template_game.txt" : "lang_template.txt"); OutputStream o = getContentResolver().openOutputStream(u)) { o.write(Files.all(i)); }
                ui.ask("Language", "The texts were saved.", null, null);
                return;
            }
            byte[] d;
            try (InputStream i = getContentResolver().openInputStream(u)) { d = Files.all(i); }
            String code = Lang.add(this, nameOf(u), d);
            if (code != null) { ini.set("language", code); rebuild(); }
            ui.ask("Language", code != null ? "The translation was loaded." : "This is not a translation. The name of the file has to start with the code of the language (de-launcher.txt, de-game.txt).", null, null);
        } catch (IOException | RuntimeException e) { ui.ask("Language", e.toString(), null, null); }
    }

    private String nameOf(Uri u) {
        try (Cursor c = getContentResolver().query(u, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) { if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0); }
        return "";
    }

    // ---------------------------------------------------------------- the game's files
    private void importing(Intent in, boolean folder) {
        busy = true;
        stop();
        refresh();
        status.setText(Ui.t("Reading the files ..."));
        File tmp = new File(getCacheDir(), "import");
        new Thread(() -> {
            String m;
            try {
                tmp.mkdirs();
                clean(tmp);
                List<File> l = new ArrayList<>();
                if (folder) scan(in.getData(), DocumentsContract.getTreeDocumentId(in.getData()), 0, tmp, l);
                else if (in.getClipData() != null) for (int i = 0; i < in.getClipData().getItemCount(); i++) take(in.getClipData().getItemAt(i).getUri(), null, tmp, l);
                else take(in.getData(), null, tmp, l);
                m = importFiles(l);
            } catch (IOException | RuntimeException e) { m = e.toString(); }
            clean(tmp);
            final String msg = m;
            runOnUiThread(() -> {
                busy = false;
                if (isFinishing()) return;
                ui.changed();
                ui.ask("Game files", msg.isEmpty() ? "The game's files were imported" : msg, null, null);
            });
        }).start();
    }
    private static void clean(File dir) { File[] l = dir.listFiles(); if (l != null) for (File f : l) f.delete(); }      // only plain files are ever put there

    private void take(Uri u, String name, File tmp, List<File> l) throws IOException {
        if (name == null) name = nameOf(u);
        String n = name.toLowerCase(Locale.ROOT);
        if (!n.endsWith(".zip") && !wanted(n)) return;
        try (InputStream i = new BufferedInputStream(getContentResolver().openInputStream(u), 1 << 16)) { if (n.endsWith(".zip")) zip(i, tmp, l, 0); else keep(i, n, tmp, l); }
    }
    private void keep(InputStream i, String name, File tmp, List<File> l) throws IOException {
        if (l.size() > 400) return;
        File d = new File(tmp, l.size() + "_"), f;             // the number keeps two files of the same name apart; the importer gets the bare name after the slash
        f = new File(d.getPath() + name.replaceAll("[^a-z0-9._-]", "_"));
        try (OutputStream o = new FileOutputStream(f)) {
            byte[] b = new byte[1 << 16];
            long all = 0;
            for (int k; (k = i.read(b)) > 0 && all < 4 << 20; all += k) o.write(b, 0, k);
        }
        l.add(f);
    }
    private void zip(InputStream in, File tmp, List<File> l, int depth) throws IOException {
        java.util.zip.ZipInputStream z = new java.util.zip.ZipInputStream(in, java.nio.charset.StandardCharsets.ISO_8859_1);      // old names are not UTF-8
        for (java.util.zip.ZipEntry e; (e = z.getNextEntry()) != null; ) {
            if (e.isDirectory()) continue;
            String n = e.getName().replace('\\', '/').toLowerCase(Locale.ROOT);
            n = n.substring(n.lastIndexOf('/') + 1);
            if (n.endsWith(".zip") && depth < 2) zip(z, tmp, l, depth + 1); else if (wanted(n)) keep(z, n, tmp, l);
        }
    }
    private void scan(Uri tree, String id, int depth, File tmp, List<File> l) throws IOException {
        List<String[]> all = new ArrayList<>();
        try (Cursor c = getContentResolver().query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id), new String[]{
                DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE}, null, null, null)) {
            while (c != null && c.moveToNext()) all.add(new String[]{c.getString(0), c.getString(1), c.getString(2)});
        }
        for (String[] d : all) {
            if (d[1] == null) continue;
            if (DocumentsContract.Document.MIME_TYPE_DIR.equals(d[2])) { if (depth < 5) scan(tree, d[0], depth + 1, tmp, l); }
            else take(DocumentsContract.buildDocumentUriUsingTree(tree, d[0]), d[1], tmp, l);
        }
    }

    // ---------------------------------------------------------------- the manual, inside the app
    private void manual() {
        WebView w = new WebView(this);
        w.getSettings().setJavaScriptEnabled(true);          // the page's own language switch; it has nothing from the internet
        w.getSettings().setBlockNetworkLoads(true);
        w.setBackgroundColor(0xFF0B0D16);
        w.loadUrl("file:///android_asset/manual.html");
        Ui.Panel d = new Ui.Panel(ui, null);
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setBackground(ui.round(0xFF0B0D16, 0, 0));
        l.addView(w, new LinearLayout.LayoutParams(-1, 0, 1));
        TextView b = ui.button("Close", false, d::dismiss);
        l.addView(b, new LinearLayout.LayoutParams(-1, -2));
        d.setContentView(l);
        d.getWindow().setLayout(-1, -1);
        d.setOnDismissListener(x -> w.destroy());
        d.show();
        w.requestFocus();
    }

    // ---------------------------------------------------------------- auto start; any input stops it
    private final Runnable tick = new Runnable() {
        @Override public void run() {
            if (left <= 0) return;
            if (--left == 0) { play(); return; }
            refresh();
            handler.postDelayed(this, 1000);
        }
    };
    private void countdown() {
        left = ready() ? ui.get("autostart", 10) : 0;
        refresh();
        if (left > 0) handler.postDelayed(tick, 1000);
    }
    private void stop() {
        handler.removeCallbacks(tick);
        if (left > 0) { left = 0; refresh(); }
    }
    @Override public boolean dispatchTouchEvent(MotionEvent e) { stop(); return super.dispatchTouchEvent(e); }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (e.isFromSource(InputDevice.SOURCE_JOYSTICK) && Math.abs(e.getX()) + Math.abs(e.getY()) + Math.abs(e.getAxisValue(MotionEvent.AXIS_HAT_X)) + Math.abs(e.getAxisValue(MotionEvent.AXIS_HAT_Y)) > 0.4f) stop();
        return super.dispatchGenericMotionEvent(e);
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getAction() == KeyEvent.ACTION_DOWN) stop();
        if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_START) { if (e.getAction() == KeyEvent.ACTION_UP) play(); return true; }
        KeyEvent k = Ui.pad(e);
        return super.dispatchKeyEvent(k == null ? e : k);
    }

    private void play() { start(); }
    protected void start(String... args) {
        stop();
        if (!ready() || busy) return;
        away = true;
        startActivity(game(args));
    }
}
