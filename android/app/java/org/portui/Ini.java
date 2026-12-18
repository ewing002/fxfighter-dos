package org.portui;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.util.*;

/** The game's settings file, key=value lines as on the PC. Lines this program does not know are kept. */
public class Ini implements Ui.Store {
    private final File file;
    private final List<String> lines = new ArrayList<>();

    public Ini(File f) { file = f; load(); }

    public void load() {
        lines.clear();
        for (String s : Files.read(file).split("\n")) if (!s.trim().isEmpty()) lines.add(s.trim());
    }

    private int find(String k) {
        for (int i = 0; i < lines.size(); i++) if (lines.get(i).startsWith(k + "=")) return i;
        return -1;
    }

    @Override public String str(String k, String def) { int i = find(k); return i < 0 ? def : lines.get(i).substring(k.length() + 1); }

    @Override public int get(String k, int def) {
        try { return Integer.parseInt(str(k, "").trim()); } catch (NumberFormatException e) { return def; }
    }

    @Override public void set(String k, String v) {
        int i = find(k);
        if (i >= 0) lines.set(i, k + "=" + v); else lines.add(k + "=" + v);
        save();
    }

    /** Everything back to the defaults; only the keys named here stay. */
    public void reset(String... keep) {
        List<String> l = new ArrayList<>();
        for (String k : keep) { int i = find(k); if (i >= 0) l.add(lines.get(i)); }
        lines.clear();
        lines.addAll(l);
        save();
    }

    private void save() {
        StringBuilder s = new StringBuilder();
        for (String l : lines) s.append(l).append('\n');
        Files.write(file, s.toString().getBytes(StandardCharsets.UTF_8));
    }
}
