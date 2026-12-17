package org.fxfighterport.dos;

import android.app.*;
import android.content.*;
import android.database.Cursor;
import android.net.Uri;
import android.os.*;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.zip.*;

/** Indító: ugyanazok a beállítások, mint a PC-s launcherben (options.cfg), automatikus indítás visszaszámlálással, és a
 *  játékfájlok importja mappából vagy ZIP-ből, ha az APK-ban nincsenek benne. */
public class LauncherActivity extends Activity {
    private static final int ACCENT = 0xFFFF9A2E, INK = 0xFFD8E4F0, DIM = 0xFF8FA0B4;
    private static final String[] LEVELS = {"0 (easiest)", "1", "2", "3", "4", "5", "6", "7 (hardest)"},
        SPEEDS = {"* (slowest)", "**", "***", "**** (fastest)"}, HANDICAP = {"1", "2", "3", "4", "5", "6", "7", "8"},
        VOLUME = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};
    private static final int[] AUTO = {0, 3, 5, 10, 15, 20, 30, 60};

    private final Map<String, Integer> cfg = new LinkedHashMap<>();
    private final Handler handler = new Handler(Looper.getMainLooper());
    private File dir;
    private Button play;
    private TextView status;
    private int left;                                       // a visszaszámlálás másodpercei, 0 = áll
    private boolean busy, started;

    static File gameDir(Context c) {
        File d = c.getExternalFilesDir(null);               // USB-n is látszik: Android/data/org.fxfighterport.dos/files
        return d != null ? d : c.getFilesDir();
    }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        dir = gameDir(this);
        load();
        build();
        if (bundled() && !stamp().equals(read(new File(dir, "unpacked.txt")))) unpack();
        else if (b == null) countdown();
    }

    @Override protected void onResume() {
        super.onResume();
        if (started) { started = false; load(); build(); }  // a játék a saját menüjéből is írhatta
    }

    @Override protected void onPause() { stop(); super.onPause(); }

    // ---- options.cfg: az ismeretlen sorok megmaradnak
    private File cfgFile() { return new File(getFilesDir(), "options.cfg"); }

    private void load() {
        cfg.clear();
        for (String s : read(cfgFile()).split("\n")) {
            int i = s.indexOf('=');
            try { if (i > 0) cfg.put(s.substring(0, i).trim(), Integer.parseInt(s.substring(i + 1).trim())); } catch (NumberFormatException ignored) { }
        }
    }

    private void set(String k, int v) {
        cfg.put(k, v);
        StringBuilder s = new StringBuilder();
        for (Map.Entry<String, Integer> e : cfg.entrySet()) s.append(e.getKey()).append('=').append(e.getValue()).append('\n');
        write(cfgFile(), s.toString());
    }

    private int get(String k, int def) { Integer v = cfg.get(k); return v == null ? def : v; }

    // ---- felület
    private int dp(float v) { return Math.round(v * getResources().getDisplayMetrics().density); }
    private void toast(String s) { Toast.makeText(this, s, Toast.LENGTH_LONG).show(); }

    private TextView text(String s, float sp, int color) {
        TextView t = new TextView(this);
        t.setText(s); t.setTextSize(sp); t.setTextColor(color);
        return t;
    }

    private Button button(String s, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(s); b.setAllCaps(false); b.setOnClickListener(l);
        return b;
    }

    private void build() {
        LinearLayout root = new LinearLayout(this), side = new LinearLayout(this), cols = new LinearLayout(this);
        root.setBackgroundColor(0xFF0B101A);
        root.setFitsSystemWindows(true);
        side.setOrientation(LinearLayout.VERTICAL);
        side.setGravity(Gravity.CENTER_HORIZONTAL);
        side.setPadding(dp(24), dp(16), dp(16), dp(12));
        ImageView icon = new ImageView(this);
        icon.setImageResource(R.mipmap.ic_launcher);
        side.addView(icon, new LinearLayout.LayoutParams(dp(84), dp(84)));
        TextView title = text("FX Fighter", 24, INK);
        side.addView(title);
        status = text("", 13, DIM);
        status.setGravity(Gravity.CENTER);
        side.addView(status, new LinearLayout.LayoutParams(-1, 0, 1));
        play = button("Play", v -> play());
        play.setTextSize(20);
        side.addView(play, new LinearLayout.LayoutParams(-1, dp(64)));
        side.addView(button("Import game files", v -> importMenu(false)), new LinearLayout.LayoutParams(-1, -2));
        side.addView(button("Import HD textures", v -> importMenu(true)), new LinearLayout.LayoutParams(-1, -2));
        root.addView(side, new LinearLayout.LayoutParams(dp(230), -1));

        LinearLayout a = column("Game"), b = column("Port options");
        spinner(a, "CPU level", "difficulty", 4, 0, LEVELS);
        spinner(a, "Game speed", "speed", 1, 0, SPEEDS);
        spinner(a, "Handicap P1", "handicap1", 4, 1, HANDICAP);
        spinner(a, "Handicap P2", "handicap2", 4, 1, HANDICAP);
        spinner(a, "Music", "music", 6, 0, VOLUME);
        spinner(a, "Sound effects", "sfx", 9, 0, VOLUME);
        String[] auto = new String[AUTO.length];
        int now = 3;
        for (int i = 0; i < AUTO.length; i++) { auto[i] = AUTO[i] == 0 ? "Off" : AUTO[i] + " s"; if (AUTO[i] == autostart()) now = i; }
        spin(a, "Auto-start", auto, now, i -> prefs().edit().putInt("autostart", AUTO[i]).apply());
        check(a, "Win by ring-out", "ringouts", 1);
        check(a, "Auto-save statistics", "autosave_stats", 0);
        check(b, "Ring guard (stay on ring)", "ring_guard", 1);
        check(b, "Challenger (CPU)", "challenger", 1);
        check(b, "Quick continue", "quick_continue", 0);
        check(b, "Playable boss (hold Up when choosing)", "boss_playable", 0);
        check(b, "First controller is player 2", "pad_player2", 0);
        check(b, "Controller rumble", "rumble", 1);
        check(b, "Detailed model: P1", "model_detail1", 1);
        check(b, "Detailed model: P2", "model_detail2", 1);
        check(b, "Flat colours match skin", "bank_match", 1);
        check(b, "Generated skin texture", "bank_tex", 1);
        check(b, "Skin + replacements (textures/)", "tex_hd", 1);
        check(b, "Planets in software, original look", "planet_software", 0);
        cols.addView(a, new LinearLayout.LayoutParams(0, -2, 1));
        cols.addView(b, new LinearLayout.LayoutParams(0, -2, 1));
        ScrollView sc = new ScrollView(this);
        sc.addView(cols);
        root.addView(sc, new LinearLayout.LayoutParams(0, -1, 1));
        setContentView(root);
        refresh();
    }

    private LinearLayout column(String title) {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setPadding(dp(12), dp(16), dp(12), dp(16));
        TextView t = text(title, 16, ACCENT);
        t.setPadding(0, 0, 0, dp(6));
        l.addView(t);
        return l;
    }

    private interface Pick { void pick(int i); }

    private void spin(LinearLayout l, String name, String[] values, int sel, Pick p) {
        LinearLayout r = new LinearLayout(this);
        r.setGravity(Gravity.CENTER_VERTICAL);
        Spinner s = new Spinner(this);
        s.setAdapter(new ArrayAdapter<>(this, android.R.layout.simple_spinner_dropdown_item, values));
        s.setSelection(Math.max(0, Math.min(values.length - 1, sel)), false);
        s.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            boolean first = true;
            @Override public void onItemSelected(AdapterView<?> v, View w, int i, long id) { if (!first) p.pick(i); first = false; }
            @Override public void onNothingSelected(AdapterView<?> v) { }
        });
        r.addView(text(name, 15, INK), new LinearLayout.LayoutParams(0, -2, 1));
        r.addView(s, new LinearLayout.LayoutParams(dp(150), -2));
        l.addView(r, new LinearLayout.LayoutParams(-1, dp(44)));
    }

    private void spinner(LinearLayout l, String name, String key, int def, int base, String[] values) {
        spin(l, name, values, get(key, def) - base, i -> set(key, i + base));
    }

    private void check(LinearLayout l, String name, String key, int def) {
        CheckBox c = new CheckBox(this);
        c.setText(name); c.setTextSize(15); c.setTextColor(INK);
        c.setChecked(get(key, def) != 0);
        c.setOnCheckedChangeListener((v, on) -> set(key, on ? 1 : 0));
        l.addView(c, new LinearLayout.LayoutParams(-1, dp(44)));
    }

    private boolean ready() { return new File(dir, "FIGHT.EXE").isFile() && new File(dir, "FIGHT/MOVES/F1.HDR").isFile(); }

    private void refresh() {
        boolean ok = ready() && !busy;
        play.setEnabled(ok);
        play.setText(left > 0 ? "Play (" + left + ")" : "Play");
        if (busy) return;
        boolean music = new File(dir, "music/track04.ogg").isFile();
        String[] hd = new File(dir, "textures").list((d, n) -> n.toLowerCase(Locale.ROOT).matches(".*\\.(png|tga)"));
        String tex = hd != null && hd.length > 0 ? "\n" + hd.length + " HD textures" : "";
        status.setText(ok ? (music ? "Game found" : "Game found, no music (music/trackNN.ogg)") + tex
            : "Game files not found.\nImport the folder (or a ZIP) that holds FIGHT.EXE and the FIGHT folder.");
    }

    // ---- automatikus indítás; bármilyen bemenet leállítja
    private SharedPreferences prefs() { return getSharedPreferences("launcher", MODE_PRIVATE); }
    private int autostart() { return prefs().getInt("autostart", 10); }

    private final Runnable tick = () -> {
        if (left <= 0) return;
        if (--left == 0) { play(); return; }
        refresh();
        handler.postDelayed(this.tick(), 1000);
    };
    private Runnable tick() { return tick; }

    private void countdown() {
        if (!ready() || autostart() == 0) return;
        left = autostart();
        refresh();
        handler.postDelayed(tick, 1000);
    }

    private void stop() {
        handler.removeCallbacks(tick);
        if (left > 0) { left = 0; refresh(); }
    }

    @Override public boolean dispatchTouchEvent(MotionEvent e) { stop(); return super.dispatchTouchEvent(e); }
    @Override public boolean dispatchKeyEvent(KeyEvent e) { stop(); return super.dispatchKeyEvent(e); }

    private void play() {
        stop();
        if (!ready() || busy) return;
        started = true;
        startActivity(new Intent(this, GameActivity.class));
    }

    // ---- az APK-ba csomagolt játék kimásolása (assets/files.txt: méret<TAB>név soronként)
    private boolean bundled() {
        try (InputStream i = getAssets().open("files.txt")) { return true; } catch (IOException e) { return false; }
    }

    private String list() {
        try (InputStream i = getAssets().open("files.txt")) { return new String(all(i), StandardCharsets.UTF_8); } catch (IOException e) { return ""; }
    }

    private String stamp() { return Integer.toHexString(list().hashCode()); }

    private void unpack() {
        work("Copying the game files", () -> {
            String[] names = list().split("\n");
            for (int n = 0; n < names.length; n++) {
                int tab = names[n].indexOf('\t');
                if (tab < 0) continue;
                File f = new File(dir, names[n].substring(tab + 1));
                if (f.length() == Long.parseLong(names[n].substring(0, tab))) continue;
                progress("Copying the game files\n" + (n + 1) + " / " + names.length);
                try (InputStream i = getAssets().open("game/" + names[n].substring(tab + 1))) { copy(i, f); }
            }
            write(new File(dir, "unpacked.txt"), stamp());
            return "";
        });
    }

    private interface Job { String run() throws IOException; }

    private void work(String what, Job j) {
        stop();
        busy = true;
        status.setText(what);
        play.setEnabled(false);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new Thread(() -> {
            String m;
            try { m = j.run(); } catch (IOException | RuntimeException e) { m = "Failed: " + e; }
            final String msg = m;
            runOnUiThread(() -> {
                busy = false;
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                refresh();
                if (!msg.isEmpty()) toast(msg);
            });
        }).start();
    }

    private void progress(String s) { runOnUiThread(() -> status.setText(s)); }

    // ---- import
    private void importMenu(boolean textures) {
        if (busy) return;
        new AlertDialog.Builder(this).setTitle(textures ? "Import HD textures" : "Import game files").setItems(new CharSequence[]{
            textures ? "From a folder (PNG or TGA files)" : "From a folder (with FIGHT.EXE and FIGHT)", "From a ZIP file"}, (d, i) -> {
                Intent in = i == 0 ? new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE)
                    : new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*").addCategory(Intent.CATEGORY_OPENABLE);
                try { startActivityForResult(in, (textures ? 3 : 1) + i); } catch (ActivityNotFoundException e) { toast(e.toString()); }
            }).show();
    }

    @Override protected void onActivityResult(int req, int res, Intent in) {
        if (res != RESULT_OK || in == null || in.getData() == null) return;
        Uri uri = in.getData();
        final boolean tex = req > 2;
        work("Importing", () -> {
            int[] n = {0};
            if (req == 1 || req == 3) scan(uri, DocumentsContract.getTreeDocumentId(uri), "", 0, n, tex); else zip(uri, n, tex);
            if (tex) return n[0] > 0 ? "Imported " + n[0] + " textures" : "No PNG or TGA files were found there";
            return ready() ? "Imported " + n[0] + " files" : "FIGHT.EXE and the FIGHT folder were not found there";
        });
    }

    /** A fájl helye a játék mappájában, vagy null, ha nem kell. A játék fájljai nagybetűvel, a zene és a textúrák kisbetűvel. */
    private static String target(String path, boolean textures) {
        String p = "/" + path.replace('\\', '/'), u = p.toUpperCase(Locale.ROOT), l = p.toLowerCase(Locale.ROOT);
        if (u.contains("/../")) return null;
        if (textures) {                                         // bármelyik mappából; a kiexportált eredetiket (orig) kihagyja
            String b = l.substring(l.lastIndexOf('/') + 1);
            return (b.endsWith(".png") || b.endsWith(".tga")) && !l.contains("/orig/") ? "textures/" + b : null;
        }
        if (u.endsWith("/FIGHT.EXE")) return "FIGHT.EXE";
        String base = l.substring(l.lastIndexOf('/') + 1);
        if (base.matches("track\\d\\d\\.(ogg|mp3)")) return "music/" + base;
        if (l.contains("/textures/") && (base.endsWith(".png") || base.endsWith(".tga"))) return "textures/" + base;
        int i = u.lastIndexOf("/FIGHT/");                   // a külső mappa neve is lehet Fight, ezért az utolsó számít
        if (i >= 0) return u.substring(i + 1);
        return null;
    }

    private void zip(Uri uri, int[] n, boolean tex) throws IOException {
        InputStream in = new BufferedInputStream(getContentResolver().openInputStream(uri), 1 << 16);
        // a régi ZIP-ek nevei nem UTF-8-asak, ettől az alapértelmezett olvasó leállna; a kellő nevek mind ASCII-k
        try (ZipInputStream z = Build.VERSION.SDK_INT >= 24 ? new ZipInputStream(in, StandardCharsets.ISO_8859_1) : new ZipInputStream(in)) {
            for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                String t = e.isDirectory() ? null : target(e.getName(), tex);
                if (t == null) continue;
                progress("Importing\n" + t);
                copy(z, new File(dir, t));
                n[0]++;
            }
        }
    }

    private void scan(Uri tree, String id, String path, int depth, int[] n, boolean tex) throws IOException {
        List<String[]> l = new ArrayList<>();
        try (Cursor c = getContentResolver().query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id), new String[]{
                Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE}, null, null, null)) {
            while (c != null && c.moveToNext()) l.add(new String[]{c.getString(0), c.getString(1), c.getString(2)});
        }
        for (String[] d : l) {
            if (d[1] == null || d[1].contains("/") || d[1].startsWith("..")) continue;
            String p = path + "/" + d[1];
            if (Document.MIME_TYPE_DIR.equals(d[2])) { if (depth < 6) scan(tree, d[0], p, depth + 1, n, tex); continue; }
            String t = target(p, tex);
            if (t == null) continue;
            progress("Importing\n" + t);
            try (InputStream i = getContentResolver().openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, d[0]))) { copy(i, new File(dir, t)); }
            n[0]++;
        }
    }

    // ---- fájlok
    private static void copy(InputStream i, File f) throws IOException {
        File d = f.getParentFile();
        if (!d.isDirectory() && !d.mkdirs()) throw new IOException(d.getPath());
        try (OutputStream o = new FileOutputStream(f)) {
            byte[] b = new byte[1 << 16];
            for (int k; (k = i.read(b)) > 0; ) o.write(b, 0, k);
        }
    }

    private static byte[] all(InputStream i) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] b = new byte[1 << 16];
        for (int k; (k = i.read(b)) > 0; ) o.write(b, 0, k);
        return o.toByteArray();
    }

    private static String read(File f) {
        try (InputStream i = new FileInputStream(f)) { return new String(all(i), StandardCharsets.UTF_8); } catch (IOException e) { return ""; }
    }

    private void write(File f, String s) {
        try (OutputStream o = new FileOutputStream(f)) { o.write(s.getBytes(StandardCharsets.UTF_8)); } catch (IOException e) { runOnUiThread(() -> toast(e.toString())); }
    }
}
