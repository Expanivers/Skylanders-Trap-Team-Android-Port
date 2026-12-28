package org.wwhdrecomp.wwhd;

import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.IOException;
import java.util.Map;
import java.util.TreeMap;

// config/wwhd/settings.ini, the file the game reads its options from (gfx/vulkan/overlay_sdl.cpp): key=value lines.
// Only for use while the game does not run.
class Settings {
    private final File file;
    private final Map<String, String> values = new TreeMap<>();

    Settings(File files) {
        file = new File(files, "config/wwhd/settings.ini");
        try (BufferedReader in = new BufferedReader(new FileReader(file))) {
            String line;
            while ((line = in.readLine()) != null) {
                int eq = line.indexOf('=');
                if (eq > 0 && line.charAt(0) != '#') values.put(line.substring(0, eq), line.substring(eq + 1));
            }
        } catch (IOException e) { /* none yet */ }
    }

    String get(String key, String otherwise) {
        String v = values.get(key);
        return v == null || v.isEmpty() ? otherwise : v;
    }

    void put(String key, String value) { values.put(key, value); }

    // choices made on pages that no longer exist
    void dropOld() {
        values.keySet().removeIf(k -> k.equals("proController") || k.equals("language_region") || k.startsWith("mod.")
            || k.startsWith("gyro") || k.startsWith("fps") || k.equals("interpFps"));
    }

    void save() throws IOException {
        File folder = file.getParentFile();
        if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("cannot create " + folder);
        File next = new File(folder, "settings.ini.new");
        try (BufferedWriter out = new BufferedWriter(new FileWriter(next))) {
            out.write("# Skylanders Trap Team settings\n");
            for (Map.Entry<String, String> e : values.entrySet()) out.write(e.getKey() + "=" + e.getValue() + "\n");
        }
        if (!next.renameTo(file)) throw new IOException("cannot write " + file);
    }
}
