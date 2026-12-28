package org.wwhdrecomp.wwhd;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.List;
import java.util.Locale;
import java.util.TreeSet;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

// Saved games and figures as one ZIP, and back. An import is only put down here (save/import-ready): the native code
// takes it over at the next start, before the game reads its saves (runtime/src/hle/save_import.cpp).
class Transfer {
    private static final int SLOT_SIZE = 1004, HEADER_SIZE = 380, FIGURE_SIZE = 1024;
    private static final String MARK = "trapteam-backup.txt";

    static class Found {
        final TreeSet<Integer> slots = new TreeSet<>();
        int figures;
        boolean own;
        boolean nothing() { return slots.isEmpty() && figures == 0; }
    }

    static void write(File files, OutputStream to) throws IOException {
        File save = new File(files, "save");
        try (ZipOutputStream zip = new ZipOutputStream(to)) {
            zip.putNextEntry(new ZipEntry(MARK));
            zip.write("Skylanders Trap Team: saved games (user) and figures (portal)\n".getBytes("UTF-8"));
            zip.closeEntry();
            int n = 0;
            for (String folder : new String[] { "user", "portal" }) {
                File[] list = new File(save, folder).listFiles();
                if (list == null) continue;
                for (File f : list) {
                    String name = f.getName();
                    if (!f.isFile() || !(name.startsWith("Save_") || name.endsWith(".sky") || name.equals("active.txt"))) continue;
                    zip.putNextEntry(new ZipEntry(folder + "/" + name));
                    try (InputStream in = new FileInputStream(f)) { copy(in, zip); }
                    zip.closeEntry();
                    n++;
                }
            }
            if (n == 0) throw new IOException("no saves");
        }
    }

    // a ZIP (ours, or a Cemu save folder), single save files, single figures; anything else is passed over
    static Found stage(ContentResolver from, List<Uri> uris, File files) throws IOException {
        File save = new File(files, "save"), dir = new File(save, "import"), ready = new File(save, "import-ready");
        delete(dir);
        delete(ready);
        Found found = new Found();
        for (Uri uri : uris) {
            try (InputStream raw = from.openInputStream(uri)) {
                if (raw == null) throw new IOException("cannot read " + uri.getLastPathSegment());
                BufferedInputStream in = new BufferedInputStream(raw);
                in.mark(4);
                boolean zip = in.read() == 'P' && in.read() == 'K';
                in.reset();
                if (!zip) { take(name(from, uri), read(in), dir, found); continue; }
                ZipInputStream z = new ZipInputStream(in);
                int entries = 0;
                for (ZipEntry e; (e = z.getNextEntry()) != null && entries < 20000; entries++) {
                    if (e.isDirectory()) continue;
                    String path = e.getName().replace('\\', '/');
                    take(path.substring(path.lastIndexOf('/') + 1), read(z), dir, found);
                }
            }
        }
        if (found.nothing()) { delete(dir); return found; }
        if (found.own) write(new File(dir, "own"), new byte[0]);
        return found;
    }
    static void confirm(File files) throws IOException {
        File save = new File(files, "save");
        if (!new File(save, "import").renameTo(new File(save, "import-ready"))) throw new IOException("cannot write " + save);
    }
    static void cancel(File files) { delete(new File(files, "save/import")); }

    private static void take(String name, byte[] data, File dir, Found found) throws IOException {
        if (name.equals(MARK)) { found.own = true; return; }
        if (data == null) return;  // too large for either
        String low = name.toLowerCase(Locale.ROOT);
        if (name.matches("Save_Slot_[1-4]") && data.length == SLOT_SIZE) {
            write(new File(dir, "user/" + name), data);
            found.slots.add(name.charAt(10) - '0');
        } else if (name.equals("Save_Header") && data.length == HEADER_SIZE) {
            write(new File(dir, "user/" + name), data);
        } else if (low.matches(".*\\.(sky|bin|dump|dmp)") && data.length == FIGURE_SIZE) {
            // the native code finds out which figure it is
            write(new File(dir, "portal/" + String.format(Locale.ROOT, "%04d.sky", found.figures++)), data);
        } else if (name.equals("active.txt")) {
            write(new File(dir, "portal/active.txt"), data);
        }
    }

    private static String name(ContentResolver from, Uri uri) {
        try (Cursor c = from.query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0)) return c.getString(0);
        }
        String s = uri.getLastPathSegment();
        return s == null ? "" : s.substring(s.lastIndexOf('/') + 1);
    }
    private static byte[] read(InputStream in) throws IOException {  // null: more than a saved game has
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] b = new byte[16384];
        for (int n; (n = in.read(b)) != -1; ) {
            if (out.size() + n > 65536) return null;
            out.write(b, 0, n);
        }
        return out.toByteArray();
    }
    private static void write(File f, byte[] data) throws IOException {
        File dir = f.getParentFile();
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        try (FileOutputStream out = new FileOutputStream(f)) { out.write(data); }
    }
    private static void copy(InputStream in, OutputStream out) throws IOException {
        byte[] b = new byte[16384];
        for (int n; (n = in.read(b)) != -1; ) out.write(b, 0, n);
    }
    private static void delete(File f) {  // only below save/import*
        File[] list = f.listFiles();
        if (list != null) for (File e : list) delete(e);
        f.delete();
    }
}
