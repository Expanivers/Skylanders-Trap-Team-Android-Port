package org.wwhdrecomp.wwhd;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

// The game's files in the app's folder: files/game with code, content, meta and update/content.
class GameFiles {
    // one file of each folder the game cannot do without
    private static final String[] NEEDED = { "code/tfbGame_cafe.rpx", "content", "update/content", "meta/meta.xml" };
    static final long RESERVE = 1L << 30;  // free space to leave
    private static final String PART = ".part";    // a file that is still being copied

    static File folder(File files) { return new File(files, "game"); }

    static List<String> missing(File files) {
        List<String> missing = new ArrayList<>();
        for (String name : NEEDED) {
            File f = new File(folder(files), name);
            String[] inside = f.isDirectory() ? f.list() : null;
            boolean there = f.isDirectory() ? inside != null && inside.length > 0 : f.length() > 0;
            if (!there) missing.add(name);
        }
        // an import that was stopped: files of every folder may be there, but not all
        if (missing.isEmpty() && new File(folder(files), "import-unfinished").exists()) missing.add("import-unfinished");
        return missing;
    }

    interface Progress {
        void at(long done, long total, String name);
        boolean stopped();
    }
    static class NoGame extends Exception { }
    static class NoSpace extends Exception {
        final long need, free;
        NoSpace(long need, long free) { this.need = need; this.free = free; }
    }

    private static class Entry {
        String id, name, path;
        long size;
        boolean folder;
    }

    // Copies the game from a folder the user chose: the one with code, content, meta and update in it, or one that
    // holds it. Files that are there with the same size are kept, so a stopped copy goes on where it was.
    static void copyFrom(ContentResolver from, Uri tree, File files, Progress progress) throws Exception {
        String root = findGame(from, tree, DocumentsContract.getTreeDocumentId(tree), 2);
        if (root == null) throw new NoGame();
        List<Entry> all = new ArrayList<>();
        Map<String, Entry> top = children(from, tree, root, "");
        for (String part : new String[] { "code", "content", "meta" }) collect(from, tree, top.get(part), all, progress);
        Entry update = top.get("update");
        if (update != null) {
            Entry content = children(from, tree, update.id, "update/").get("content");
            if (content != null) collect(from, tree, content, all, progress);
        }
        File game = folder(files);
        String inside = game.getCanonicalPath() + File.separator;
        long total = 0, need = 0;
        List<Entry> copy = new ArrayList<>();
        for (Entry e : all) {
            File to = new File(game, e.path);
            if (!to.getCanonicalPath().startsWith(inside)) throw new IOException("bad file name: " + e.path);
            total += e.size;
            if (to.isFile() && to.length() == e.size) continue;
            copy.add(e);
            need += e.size;
        }
        if (!game.isDirectory() && !game.mkdirs()) throw new IOException("cannot create " + game);
        long free = game.getUsableSpace();
        if (free < need + RESERVE) throw new NoSpace(need + RESERVE, free);
        File mark = new File(game, "import-unfinished");
        new FileOutputStream(mark).close();
        long done = total - need;
        byte[] bytes = new byte[1 << 20];
        for (Entry e : copy) {
            File to = new File(game, e.path), part = new File(game, e.path + PART), dir = to.getParentFile();
            if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
            try (InputStream in = from.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, e.id));
                 FileOutputStream out = new FileOutputStream(part)) {
                if (in == null) throw new IOException("cannot read " + e.path);
                int n;
                while ((n = in.read(bytes)) != -1) {
                    if (progress.stopped()) { part.delete(); return; }
                    out.write(bytes, 0, n);
                    done += n;
                    progress.at(done, total, e.path);
                }
            }
            if (part.length() != e.size) { part.delete(); throw new IOException("only a part could be read: " + e.path); }
            if (!part.renameTo(to)) throw new IOException("cannot write " + to);
        }
        if (!mark.delete()) throw new IOException("cannot remove " + mark);
    }

    private static Map<String, Entry> children(ContentResolver from, Uri tree, String id, String path) throws IOException {
        Map<String, Entry> found = new HashMap<>();
        String[] columns = { Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_SIZE, Document.COLUMN_MIME_TYPE };
        try (Cursor c = from.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id), columns, null, null, null)) {
            if (c == null) throw new IOException("cannot list " + path);
            while (c.moveToNext()) {
                Entry e = new Entry();
                e.id = c.getString(0);
                e.name = c.getString(1);
                e.size = c.isNull(2) ? 0 : c.getLong(2);
                e.folder = Document.MIME_TYPE_DIR.equals(c.getString(3));
                e.path = path + e.name;
                found.put(e.name, e);
            }
        }
        return found;
    }

    private static String findGame(ContentResolver from, Uri tree, String id, int depth) throws IOException {
        Map<String, Entry> here = children(from, tree, id, "");
        Entry code = here.get("code");
        if (code != null && code.folder && here.containsKey("content") && children(from, tree, code.id, "").containsKey("tfbGame_cafe.rpx")) return id;
        if (depth > 0)
            for (Entry e : here.values())
                if (e.folder) {
                    String game = findGame(from, tree, e.id, depth - 1);
                    if (game != null) return game;
                }
        return null;
    }

    private static void collect(ContentResolver from, Uri tree, Entry folder, List<Entry> all, Progress progress) throws IOException {
        if (folder == null || progress.stopped()) return;
        for (Entry e : children(from, tree, folder.id, folder.path + "/").values()) {
            if (e.folder) collect(from, tree, e, all, progress);
            else all.add(e);
        }
    }
}
