package org.portui;

import java.io.*;
import java.nio.charset.StandardCharsets;

public final class Files {
    private Files() { }

    public static byte[] all(InputStream i) throws IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] b = new byte[1 << 16];
        for (int k; (k = i.read(b)) > 0; ) o.write(b, 0, k);
        return o.toByteArray();
    }

    public static String read(File f) {
        try (InputStream i = new FileInputStream(f)) { return new String(all(i), StandardCharsets.UTF_8); } catch (IOException e) { return ""; }
    }

    /** Under another name first, so that an interrupted write never leaves half a file. */
    public static boolean write(File f, byte[] b) {
        File t = new File(f.getPath() + ".part");
        try (OutputStream o = new FileOutputStream(t)) { o.write(b); } catch (IOException e) { t.delete(); return false; }
        return t.renameTo(f);
    }
}
