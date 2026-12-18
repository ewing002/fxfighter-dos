package org.portui;

import android.content.Context;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

/** The same language files as on the PC: lang/CODE.txt, UTF-8, "English text = > translation" (without the space). They come with the
 *  APK (assets/lang) and are copied to files/lang, where the game reads them too; a file the player imports goes to files/lang_own
 *  and wins over the one in the APK. What has no line stays English. */
public final class Lang {
    private static final Map<String, String> map = new HashMap<>();
    private Lang() { }

    public static String t(String en) { String s = en == null ? null : map.get(en); return s == null ? en : s; }

    /** Copies the files out of the APK, then the player's own over them. */
    public static void install(Context c) {
        for (String part : new String[]{"", "/game"}) {       // the launcher's texts, the game's texts
            File dir = new File(c.getFilesDir(), "lang" + part), own = new File(c.getFilesDir(), "lang_own" + part);
            dir.mkdirs();
            try {
                for (String n : c.getAssets().list("lang" + part)) if (n.endsWith(".txt")) try (InputStream i = c.getAssets().open("lang" + part + "/" + n)) { Files.write(new File(dir, n), Files.all(i)); }
                File[] l = own.listFiles();
                if (l != null) for (File f : l) if (f.isFile()) try (InputStream i = new FileInputStream(f)) { Files.write(new File(dir, f.getName()), Files.all(i)); }
            } catch (IOException ignored) { }
        }
    }

    /** The game reads files/lang/game/CODE.txt: for the language in use it is written out when it is not there yet (empty, to be filled in). */
    public static void ensureGame(Context c, String code) {
        if (code.isEmpty() || code.equals("system")) code = Locale.getDefault().getLanguage();
        if (code.equals("en") || !code.matches("[a-z]{2,3}")) return;
        File f = new File(c.getFilesDir(), "lang/game/" + code + ".txt");
        if (f.exists()) return;
        f.getParentFile().mkdirs();
        try (InputStream i = c.getAssets().open("lang_template_game.txt")) { Files.write(f, Files.all(i)); } catch (IOException ignored) { }
    }

    /** code "" or "system": the phone's language; English if there is no file for it. */
    public static void load(Context c, String code) {
        map.clear();
        if (code.isEmpty() || code.equals("system")) code = Locale.getDefault().getLanguage();
        if (code.equals("en") || !code.matches("[A-Za-z_-]{2,12}")) return;
        parse(Files.read(new File(c.getFilesDir(), "lang/" + code + ".txt")), map);
    }

    static void parse(String s, Map<String, String> to) {
        for (String l : s.replace("﻿", "").split("\n")) {
            int i = l.indexOf("=>");
            if (i < 1 || l.trim().startsWith("#")) continue;
            String a = l.substring(0, i).trim(), b = l.substring(i + 2).trim();
            if (!a.isEmpty() && !b.isEmpty() && !to.containsKey(a)) to.put(a, b);
        }
    }

    /** code -> the language's own name (its line "language"). */
    public static Map<String, String> available(Context c) {
        Map<String, String> r = new LinkedHashMap<>();
        r.put("", t("System language"));
        r.put("en", "English");
        for (String part : new String[]{"lang", "lang/game"}) {
            String[] l = new File(c.getFilesDir(), part).list();
            if (l == null) continue;
            Arrays.sort(l);
            for (String n : l) {
                if (!n.endsWith(".txt") || r.containsKey(n.substring(0, n.length() - 4))) continue;
                Map<String, String> m = new HashMap<>();
                parse(Files.read(new File(c.getFilesDir(), part + "/" + n)), m);
                String code = n.substring(0, n.length() - 4), name = m.get("language");
                r.put(code, name == null ? code : name);
            }
        }
        return r;
    }

    /** Keeps a translated file the player chose (de-launcher.txt, de-game.txt, de.txt; its first line says which of the two it is).
     *  Returns the language's code, or null if it is not a translation. */
    public static String add(Context c, String name, byte[] data) {
        java.util.regex.Matcher m = java.util.regex.Pattern.compile("^([a-z]{2,3})([^a-z].*)?$").matcher(name.toLowerCase(Locale.ROOT));
        String s = new String(data, StandardCharsets.UTF_8);
        if (!m.matches() || m.group(1).equals("xx") || !s.contains("=>")) return null;
        // the first line says which one it is: "# texts: game" or "# texts: launcher"; without it the name decides (de-game.txt)
        boolean game = s.contains("texts: game") || (!s.contains("texts: launcher") && name.toLowerCase(Locale.ROOT).contains("game"));
        File own = new File(c.getFilesDir(), game ? "lang_own/game" : "lang_own");
        own.mkdirs();
        boolean ok = Files.write(new File(own, m.group(1) + ".txt"), data);
        install(c);
        return ok ? m.group(1) : null;
    }
}
