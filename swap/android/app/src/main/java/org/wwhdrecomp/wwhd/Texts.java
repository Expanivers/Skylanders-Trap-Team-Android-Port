package org.wwhdrecomp.wwhd;

import android.content.Context;
import android.util.Log;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

// The app's own texts in the languages of the game: German and English are in the code, the others in
// swap/translations (assets), which the game's menus use too (runtime/src/overlay/lang.cpp).
class Texts {
    static final String[] CODES = { "de", "en", "fr", "it", "es", "nl", "da", "fi", "no", "sv" };
    static final String[] NAMES = { "Deutsch", "English", "Français", "Italiano", "Español", "Nederlands", "Dansk", "Suomi", "Norsk", "Svenska" };

    private static String loaded = "";
    private static Map<String, String> texts = new HashMap<>();

    static String ofPhone() {
        String l = Locale.getDefault().getLanguage();
        if (l.equals("nb") || l.equals("nn")) return "no";
        for (String code : CODES) if (code.equals(l)) return l;
        return "en";
    }

    static synchronized String tr(Context context, String code, String de, String en) {
        if (code.equals("de")) return de;
        if (code.equals("en")) return en;
        if (!loaded.equals(code)) {
            texts = new HashMap<>();
            loaded = code;
            int column = 0;
            for (int i = 2; i < CODES.length; i++) if (CODES[i].equals(code)) column = i - 1;
            for (String file : new String[] { "texts1.txt", "texts2.txt" })
                try (BufferedReader r = new BufferedReader(new InputStreamReader(context.getAssets().open(file), StandardCharsets.UTF_8))) {
                    for (String line; (line = r.readLine()) != null; ) {
                        String[] cells = line.replace("\\n", "\n").split("\\|", -1);
                        if (column > 0 && cells.length > column) texts.put(cells[0], cells[column]);
                    }
                } catch (IOException e) { Log.w("wwhd", file, e); }
        }
        String t = texts.get(en);
        return t == null ? en : t;
    }
}
