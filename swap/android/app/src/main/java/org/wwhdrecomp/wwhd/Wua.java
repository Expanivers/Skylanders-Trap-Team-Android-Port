package org.wwhdrecomp.wwhd;

import android.content.ContentResolver;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

import java.io.File;
import java.io.IOException;

// The game from a Cemu archive (.wua): unpacked into files/game by libwua.so (android/jni/wua_jni.cpp).
class Wua {
    static class OtherGame extends Exception { OtherGame(String titles) { super(titles); } }
    static class NoUpdate extends Exception { }

    private static native String extract(int fd, String game, long reserve, GameFiles.Progress progress);

    static void extract(ContentResolver from, Uri file, File files, GameFiles.Progress progress) throws Exception {
        System.loadLibrary("wua");
        String r;
        try (ParcelFileDescriptor fd = from.openFileDescriptor(file, "r")) {
            if (fd == null) throw new IOException("cannot read the file");
            r = extract(fd.getFd(), GameFiles.folder(files).getPath(), GameFiles.RESERVE, progress);
        }
        if (r.isEmpty() || r.equals("stopped")) return;
        if (r.startsWith("other:")) throw new OtherGame(r.substring(6));
        if (r.startsWith("noupdate:")) throw new NoUpdate();
        if (r.startsWith("space:")) {
            String[] v = r.split(":");
            throw new GameFiles.NoSpace(Long.parseLong(v[1]), Long.parseLong(v[2]));
        }
        throw new IOException(r.startsWith("error:") ? r.substring(6) : r);
    }
}
