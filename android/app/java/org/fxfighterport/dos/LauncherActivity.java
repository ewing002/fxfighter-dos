package org.fxfighterport.dos;

import android.content.*;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.zip.*;
import org.portui.*;

/** Az FX Fighter indítója a közös portui alapon: ugyanazok a beállítások, mint a PC-s launcherben (src/launcher.c), ugyanabban a
 *  fájlban (options.cfg, a játék is ezt olvassa), a játékfájlok és a HD textúrák importja mappából vagy ZIP-ből, ha az APK-ban
 *  nincsenek benne, a benchmark és a beállítások hozzáigazítása a cél-FPS-hez. */
public class LauncherActivity extends PortLauncher {
    static final int ACCENT = 0xFF78C85A;
    private static final int[] TARGET = {30, 45, 60, 90, 120};
    private static final String[] TUNE = {"Every detail on", "Floor texture off", "Flat shading", "Fighter textures off", "Background off"};
    private static final int GAME_FOLDER = 11, GAME_ZIP = 12, TEX_FOLDER = 13, TEX_ZIP = 14;
    private File dir;
    private String work = "", bench = "", benchBefore;
    private boolean tuning, exporting;

    static File gameDir(Context c) {
        File d = c.getExternalFilesDir(null);               // USB-n is látszik: Android/data/org.fxfighterport.dos/files
        return d != null ? d : c.getFilesDir();
    }

    @Override protected File iniFile() { return new File(getFilesDir(), "options.cfg"); }
    @Override protected String title() { return "Open Fighter"; }
    @Override protected String subtitle() { return "DOS fighting game - native Android port"; }
    @Override protected int accent() { return ACCENT; }
    @Override protected Intent game(String... args) { return new Intent(this, GameActivity.class).putExtra("args", args); }

    @Override protected void onCreate(android.os.Bundle b) {
        dir = gameDir(this);
        super.onCreate(b);
        if (bundled() && !stamp().equals(Files.read(new File(dir, "unpacked.txt")))) unpack();
    }

    @Override protected boolean ready() {
        return work.isEmpty() && new File(dir, "FIGHT.EXE").isFile() && new File(dir, "FIGHT/MOVES/F1.HDR").isFile();
    }

    @Override protected String status() {
        if (!work.isEmpty()) return Ui.t(work);
        if (!ready()) return Ui.t("The game's files are missing: import them on the Game files page");
        return Ui.t("Ready to play") + (bench.isEmpty() ? "" : "\n\n" + Ui.t("Last benchmark") + ":\n" + bench);
    }

    @Override protected void settings() {
        bench = lastBench();
        LinearLayout d = page("Display");
        displaySettings(ui, d, true);
        ui.toggle(d, "SCREEN WIDE", "The original's letterboxed view.", "wide_screen", 0, null);
        ui.toggle(d, "Wide: fill the window", "Addition: picture instead of the black bars.", "wide_fill", 1, () -> ui.get("wide_screen", 0) != 0);
        ui.toggle(d, "Player 1: detailed model", "Off: the low-polygon model (the original's DETAIL LOW).", "model_detail1", 1, null);
        ui.toggle(d, "Player 2: detailed model", null, "model_detail2", 1, null);
        ui.toggle(d, "Player 1: textures", "The original's DETAIL LEVELS.", "detail1", 1, null);
        ui.toggle(d, "Player 1: smooth shading", null, "detail2", 1, null);
        ui.toggle(d, "Player 2: textures", null, "detail3", 1, null);
        ui.toggle(d, "Player 2: smooth shading", null, "detail4", 1, null);
        ui.toggle(d, "Floor texture", null, "detail5", 1, null);
        ui.choice(d, "Floor detail", null, "detail6", 2, new String[]{"Low", "Medium", "High"}, new int[]{0, 1, 2}, null);
        ui.toggle(d, "Background", null, "detail7", 1, null);
        ui.toggle(d, "Flat colours match the skin", "Addition: the hands and chest get the colour of the texture.", "bank_match", 1, null);
        ui.toggle(d, "Skin texture", "Addition: textured skin on the flat parts.", "bank_tex", 1, null);

        LinearLayout s = page("Sound");
        soundSettings(ui, s);
        ui.note(s, "The music is the CD's audio tracks: music/track02.ogg ... next to the game.");

        LinearLayout t = page("Touch controls");
        touchSettings(ui, t, true);
        ui.button(t, "Move and resize the buttons", () -> start("--touch-edit"));

        LinearLayout c = page("Controller");
        TextView who = ui.note(c, "");
        ui.watch(() -> { String n = Ui.controllerName(); who.setText(n.isEmpty() ? Ui.t("No controller found (it can be connected at any time)") : Ui.t("Connected") + ": " + n); });
        ui.padButton(c, "Punch", "pad_punch", "x,y,leftshoulder,lefttrigger");
        ui.padButton(c, "Kick", "pad_kick", "a,b,rightshoulder,righttrigger");
        ui.padButton(c, "Pause", "pad_pause", "start");
        ui.padButton(c, "Back (Esc)", "pad_back", "back");
        ui.note(c, "Tap, then press the button. Hold your finger on it: one more button for the same action.");
        ui.toggle(c, "Rumble", "The controller shakes when the fighter is hit.", "rumble", 1, null);
        ui.toggle(c, "First controller is player 2", "Player 1 uses the touch buttons, the first controller plays player 2.", "pad_player2", 0, null);
        ui.note(c, "Moving: d-pad or left stick. In the menus A / X chooses, B goes back. The menu in the game: the Select (Back) button.");

        LinearLayout f = page("Fight");
        ui.choice(f, "CPU level", "How strong the computer opponent is (the original's BOUT OPTIONS).", "difficulty", 4, new String[]{"0", "1", "2", "3", "4", "5", "6", "7"}, new int[]{0, 1, 2, 3, 4, 5, 6, 7}, null);
        ui.choice(f, "Game speed", "The original's four speeds.", "speed", 1, new String[]{"Slowest", "Normal", "Fast", "Fastest"}, new int[]{0, 1, 2, 3}, null);
        ui.choice(f, "Rounds", null, "rounds", 3, new String[]{"1", "3", "5", "7"}, new int[]{1, 3, 5, 7}, null);
        ui.choice(f, "Round time", null, "round_time", 60, new String[]{"30 s", "60 s", "90 s", "No limit"}, new int[]{30, 60, 90, -1}, null);
        String[] hc = {"1", "2", "3", "4", "5", "6", "7", "8"};
        int[] hv = {1, 2, 3, 4, 5, 6, 7, 8};
        ui.choice(f, "Handicap: player 1", "Higher: stronger hits.", "handicap1", 4, hc, hv, null);
        ui.choice(f, "Handicap: player 2", null, "handicap2", 4, hc, hv, null);
        ui.toggle(f, "Ring-outs", "Falling out of the ring loses the round.", "ringouts", 1, null);
        ui.toggle(f, "Save the statistics", "The original's AUTOSAVE STATS.", "autosave_stats", 0, null);
        ui.toggle(f, "Ring guard", "Addition: your own moves do not take you out of the ring (a hit still can).", "ring_guard", 1, null);
        ui.slider(f, "Input buffer", "Addition: a punch or kick pressed a little early still counts (fight ticks, 0 = original).", "input_buffer", 4, 0, 12, 1, "", null);
        ui.toggle(f, "Challenger", "Addition: player 2 can join a one-player game with Start.", "challenger", 1, null);
        ui.toggle(f, "Quick continue", "Addition: continue goes straight back to the fight.", "quick_continue", 0, null);
        ui.toggle(f, "Playable boss", "Addition: hold Up on the select screen and press punch or kick.", "boss_playable", 0, null);
        ui.toggle(f, "Planets as in the original", "Off (addition): the planets drawn in 3D at the screen's resolution.", "planet_software", 0, null);

        LinearLayout g = page("Game");
        ui.toggle(g, "HD textures", "Addition: the skin sheets and your own pictures from the textures folder.", "tex_hd", 1, null);
        TextView tn = ui.note(g, "");
        ui.watch(() -> { int n = textureCount(); tn.setText(n == 0 ? Ui.t("No HD textures yet (textures folder)") : Ui.t("HD textures in the textures folder") + ": " + n); });
        ui.button(g, "Export the textures", () -> { exporting = true; start("--export-textures"); });
        ui.button(g, "Import HD textures", () -> importMenu(true));
        ui.note(g, "Exported: Android/data/org.fxfighterport.dos/files/textures_dump (originals: orig). Edit them and import them (.png or .tga, any size up to 8192).");
        autostartSettings(g);
        String[] fps = new String[TARGET.length];
        for (int i = 0; i < fps.length; i++) fps[i] = TARGET[i] + " FPS";
        ui.list(g, "Target FPS", "What the button below aims at. The fight itself runs at 48 ticks per second; more is smoother.", fps,
            () -> { for (int i = 0; i < TARGET.length; i++) if (TARGET[i] == ui.get("targetfps", 60)) return i; return 2; }, i -> ui.set("targetfps", TARGET[i]));
        ui.button(g, "Tune the settings to it", () -> { tuning = true; new File(getFilesDir(), "tune.txt").delete(); start("--tune", "" + ui.get("targetfps", 60)); });
        commonButtons(g);
        ui.button(g, "Run benchmark", () -> { benchBefore = lastBench() + size(); start("--benchmark"); });
        resetButton(g);

        languageSettings(page("Language"));
        ui.note(pageLast(), "The game's own menus and captions are pictures in the original data, they stay English.");

        LinearLayout fl = page("Game files");
        TextView have = ui.note(fl, "");
        ui.watch(() -> have.setText(Ui.t(ready() ? (new File(dir, "music/track04.ogg").isFile() ? "The game's files are here, it can be played." : "The game's files are here; no music (music/trackNN.ogg).")
            : "The game's files are not here yet. Import the folder or the .zip that holds FIGHT.EXE and the FIGHT folder (from your own CD).")));
        ui.button(fl, "Import from a folder", () -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), GAME_FOLDER));
        ui.button(fl, "Import from a .zip file", () -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*").addCategory(Intent.CATEGORY_OPENABLE), GAME_ZIP));
        ui.note(fl, "Nothing of the game is included; your files are only read. Ripped CD tracks (trackNN.ogg) become the music.");
    }

    private LinearLayout lastPage;
    @Override protected LinearLayout page(String name) { return lastPage = super.page(name); }
    private LinearLayout pageLast() { return lastPage; }

    /** A játékbeli menü (PlayMenu) is ezeket mutatja. */
    static void displaySettings(Ui ui, LinearLayout d, boolean hints) {
        ui.toggle(d, "Show FPS", hints ? "Frames per second in the corner." : null, "fps", 0, null);
    }
    static void soundSettings(Ui ui, LinearLayout s) {
        ui.slider(s, "Music", null, "music", 6, 0, 10, 1, "", null);
        ui.slider(s, "Sound effects", null, "sfx", 9, 0, 10, 1, "", null);
    }
    static void touchSettings(Ui ui, LinearLayout t, boolean hints) {
        ui.choice(t, "Touch buttons", hints ? "Automatic: they disappear while a controller is used. Off: only the menu button stays." : null,
            "touchshow", 1, new String[]{"Off", "Automatic", "Always"}, new int[]{0, 1, 2}, null);
        ui.slider(t, "Visibility of the buttons", null, "touchalpha", 80, 20, 100, 5, "%", () -> ui.get("touchshow", 1) != 0);
    }

    @Override protected void original() {
        String[] k = {"fps", "wide_fill", "bank_match", "bank_tex", "tex_hd", "boss_playable", "planet_software", "ring_guard", "input_buffer", "challenger", "quick_continue"};
        int[] v = {0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0};
        for (int i = 0; i < k.length; i++) ui.set(k[i], v[i]);
    }
    @Override protected void reset() { ini.reset("language"); }

    private int textureCount() {
        String[] hd = new File(dir, "textures").list((x, n) -> n.toLowerCase(Locale.ROOT).matches(".*\\.(png|tga)"));
        return hd == null ? 0 : hd.length;
    }

    // ---- benchmark, hangolás, kimentés: a játék írja a files mappába (main.c bench_frame), visszatéréskor itt jelenik meg
    private String lastBench() { String[] l = Files.read(new File(getFilesDir(), "benchmark.txt")).trim().split("\n"); return l[l.length - 1].trim(); }
    private long size() { return new File(getFilesDir(), "benchmark.txt").length(); }
    @Override protected void back() {
        if (exporting) {
            exporting = false;
            String[] l = new File(dir, "textures_dump").list();
            ui.ask("Export the textures", l != null && l.length > 0 ? Ui.t("The textures were exported (textures_dump folder)") : Ui.t("Nothing was exported."), null, null);
            return;
        }
        if (tuning) {
            tuning = false;
            String[] r = Files.read(new File(getFilesDir(), "tune.txt")).trim().split(" ");
            int v = r.length < 4 ? -1 : Integer.parseInt(r[2]);
            ui.ask("Tune the settings to it", v < 0 || v >= TUNE.length ? Ui.t("The benchmark was stopped before its end.")
                : Ui.t(r[0].equals("1") ? "Set" : "The target cannot be reached; the fastest is set") + ": " + Ui.t(TUNE[v]) + " (" + r[3] + " FPS)", null, null);
            return;
        }
        if (benchBefore == null) return;
        boolean done = !benchBefore.equals(lastBench() + size());
        benchBefore = null;
        ui.ask("Run benchmark", done ? lastBench() : Ui.t("The benchmark was stopped before its end."), null, null);
    }

    // ---- az APK-ba csomagolt játék kimásolása (assets/files.txt: méret<TAB>név soronként)
    private boolean bundled() { try (InputStream i = getAssets().open("files.txt")) { return true; } catch (IOException e) { return false; } }
    private String list() { try (InputStream i = getAssets().open("files.txt")) { return new String(Files.all(i), StandardCharsets.UTF_8); } catch (IOException e) { return ""; } }
    private String stamp() { return Integer.toHexString(list().hashCode()); }

    private void unpack() {
        job("Copying the game files ...", () -> {
            String[] names = list().split("\n");
            for (int n = 0; n < names.length; n++) {
                int tab = names[n].indexOf('\t');
                if (tab < 0) continue;
                File f = new File(dir, names[n].substring(tab + 1));
                if (f.length() == Long.parseLong(names[n].substring(0, tab))) continue;
                progress(Ui.t("Copying the game files ...") + "\n" + (n + 1) + " / " + names.length);
                try (InputStream i = getAssets().open("game/" + names[n].substring(tab + 1))) { copy(i, f); }
            }
            Files.write(new File(dir, "unpacked.txt"), stamp().getBytes(StandardCharsets.UTF_8));
            return "";
        });
    }

    private interface Job { String run() throws IOException; }

    private void job(String what, Job j) {
        work = what;
        ui.changed();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new Thread(() -> {
            String m;
            try { m = j.run(); } catch (IOException | RuntimeException e) { m = e.toString(); }
            final String msg = m;
            runOnUiThread(() -> {
                work = "";
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                if (isFinishing()) return;
                ui.changed();
                if (!msg.isEmpty()) ui.ask("Game files", msg, null, null);
            });
        }).start();
    }

    private void progress(String s) { runOnUiThread(() -> { work = s; ui.changed(); }); }

    // ---- import: a játék fájljai (FIGHT.EXE, FIGHT, music) vagy HD textúrák, mappából vagy ZIP-ből
    private void importMenu(boolean textures) {
        ui.choose(textures ? "Import HD textures" : "Import the game's files", new String[]{"From a folder", "From a .zip file"}, 0,
            i -> pick(i == 0 ? new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE) : new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*").addCategory(Intent.CATEGORY_OPENABLE),
                (textures ? TEX_FOLDER : GAME_FOLDER) + i));
    }

    private void pick(Intent in, int what) {
        if (!work.isEmpty()) return;
        try { startActivityForResult(in, what); } catch (ActivityNotFoundException e) { ui.ask(title(), e.toString(), null, null); }
    }

    @Override protected void onActivityResult(int req, int res, Intent in) {
        if (req < GAME_FOLDER) { super.onActivityResult(req, res, in); return; }
        if (res != RESULT_OK || in == null || in.getData() == null) return;
        Uri uri = in.getData();
        final boolean tex = req >= TEX_FOLDER;
        job("Importing ...", () -> {
            int[] n = {0};
            if (req == GAME_FOLDER || req == TEX_FOLDER) scan(uri, DocumentsContract.getTreeDocumentId(uri), "", 0, n, tex); else zip(uri, n, tex);
            if (tex) return n[0] > 0 ? Ui.t("HD textures in the textures folder") + ": " + n[0] : Ui.t("No PNG or TGA files were found there.");
            return new File(dir, "FIGHT.EXE").isFile() && new File(dir, "FIGHT/MOVES/F1.HDR").isFile() ? Ui.t("The game's files were imported")
                : Ui.t("No FX Fighter files were found in what you chose (FIGHT.EXE and the FIGHT folder are needed).");
        });
    }

    /** A fájl helye a játék mappájában, vagy null, ha nem kell. A játék fájljai nagybetűvel, a zene és a textúrák kisbetűvel. */
    private static String target(String path, boolean textures) {
        String p = "/" + path.replace('\\', '/'), u = p.toUpperCase(Locale.ROOT), l = p.toLowerCase(Locale.ROOT);
        if (u.contains("/../")) return null;
        String base = l.substring(l.lastIndexOf('/') + 1);
        if (textures) return (base.endsWith(".png") || base.endsWith(".tga")) && !l.contains("/orig/") ? "textures/" + base : null;   // a kiexportált eredetiket kihagyja
        if (u.endsWith("/FIGHT.EXE")) return "FIGHT.EXE";
        if (base.matches("track\\d\\d\\.(ogg|mp3)")) return "music/" + base;
        java.util.regex.Matcher m = java.util.regex.Pattern.compile("(\\d\\d)\\D.*\\.ogg").matcher(base);      // a CD-rip sávjai: "04 Fx Fighter.ogg"
        if (m.matches() && Integer.parseInt(m.group(1)) >= 2) return "music/track" + m.group(1) + ".ogg";
        if (l.contains("/textures/") && (base.endsWith(".png") || base.endsWith(".tga"))) return "textures/" + base;
        int i = u.lastIndexOf("/FIGHT/");                   // a külső mappa neve is lehet Fight, ezért az utolsó számít
        return i >= 0 ? u.substring(i + 1) : null;
    }

    private void zip(Uri uri, int[] n, boolean tex) throws IOException {
        InputStream in = new BufferedInputStream(getContentResolver().openInputStream(uri), 1 << 16);
        try (ZipInputStream z = new ZipInputStream(in, StandardCharsets.ISO_8859_1)) {       // a régi ZIP-ek nevei nem UTF-8-asak
            for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                String t = e.isDirectory() ? null : target(e.getName(), tex);
                if (t == null) continue;
                progress(Ui.t("Importing ...") + "\n" + t);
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
            progress(Ui.t("Importing ...") + "\n" + t);
            try (InputStream i = getContentResolver().openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, d[0]))) { copy(i, new File(dir, t)); }
            n[0]++;
        }
    }

    private static void copy(InputStream i, File f) throws IOException {
        File d = f.getParentFile();
        if (!d.isDirectory() && !d.mkdirs()) throw new IOException(d.getPath());
        try (OutputStream o = new FileOutputStream(f)) {
            byte[] b = new byte[1 << 16];
            for (int k; (k = i.read(b)) > 0; ) o.write(b, 0, k);
        }
    }
}
