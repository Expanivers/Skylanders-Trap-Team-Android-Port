package org.wwhdrecomp.wwhd;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.text.TextUtils;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.util.List;
import java.util.Locale;
import java.util.function.IntConsumer;

// The setup of the first start, before the game runs, so that every choice counts from its first picture on.
// In the style of the game's own menus (runtime/src/overlay/settings_menu.h). It writes config/wwhd/settings.ini.
public class SetupActivity extends Activity {
    private static final int LANGUAGE = 0, FILES = 1, PICTURE = 2, CONTROLS = 3, READY = 4, STEPS = 5;
    private static final int INK = 0xFFFFFFFF, SOFT = 0xFFB2C6E0, BLUE = 0xFF2696C4, GREEN = 0xFF2EA65C, GOLD = 0xFFFFCE54;
    private static final int CHOOSE_FOLDER = 4973, CHOOSE_WUA = 4976;

    private static final String[] GAME_CODES = { "3", "1", "2", "4", "5", "10", "12", "13", "14", "15" };  // settings_menu.h

    // the copy of the game files goes on when the activity is made anew
    private static class Copy {
        volatile boolean running, stop;
        volatile long done, total;
        volatile String name = "";
        volatile Exception problem;
    }
    private static final Copy copy = new Copy();
    private static SetupActivity shown;

    private Settings settings;
    private File files;
    private String menu;  // the language of the texts
    private int step;
    private LinearLayout side, page;
    private TextView title, text, back, next;
    private ScrollView scroll;
    private ProgressBar bar;
    private TextView barText;

    private String tr(String de, String en) { return Texts.tr(this, menu, de, en); }
    private int dp(float v) { return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics())); }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        files = getExternalFilesDir(null);
        GameFiles.folder(files).mkdirs();  // so that it shows up for copying over USB
        settings = new Settings(files);
        settings.put("menuLanguage", settings.get("menuLanguage", Texts.ofPhone()));
        settings.put("language", settings.get("language", languageOfPhone()));
        if (state != null) {
            step = state.getInt("step");
            for (String key : state.getStringArray("keys")) settings.put(key, state.getString("v." + key));
        }
        menu = settings.get("menuLanguage", "en");
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setDecorFitsSystemWindows(false);
        build();
        show(step);
    }

    private static final String[] CHOICES = { "menuLanguage", "language", "resScale", "swap60", "stretch", "touchSize", "touchOpacity", "autoSkip" };
    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putInt("step", step);
        java.util.ArrayList<String> keys = new java.util.ArrayList<>();
        for (String key : CHOICES) {
            String v = settings.get(key, "");
            if (v.isEmpty()) continue;
            keys.add(key);
            state.putString("v." + key, v);
        }
        state.putStringArray("keys", keys.toArray(new String[0]));
    }

    private static String languageOfPhone() {
        switch (Locale.getDefault().getLanguage()) {
            case "de": return "3";
            case "fr": return "2";
            case "it": return "4";
            case "es": return "5";
            case "nl": return "10";
            case "da": return "12";
            case "fi": return "13";
            case "nb": case "nn": case "no": return "14";
            case "sv": return "15";
            default: return "1";
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        shown = this;
        if (step == FILES) show(step);  // the files may have been copied over USB meanwhile
        else fullscreen();
    }
    @Override
    protected void onDestroy() {
        if (shown == this) shown = null;
        super.onDestroy();
    }
    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) fullscreen();
    }
    private void fullscreen() {
        WindowInsetsController c = getWindow().getInsetsController();
        if (c == null) return;
        c.hide(WindowInsets.Type.systemBars());
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }
    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (step > 0) show(step - 1);
        else super.onBackPressed();
    }

    // ---- the frame: steps on the left, the page on the right, the buttons below it
    private void build() {
        LinearLayout all = new LinearLayout(this);
        all.setPadding(dp(28), dp(14), dp(28), dp(14));
        all.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[] { 0xFF061634, 0xFF140E3A, 0xFF083052 }));
        side = new LinearLayout(this);
        side.setOrientation(LinearLayout.VERTICAL);
        side.setPadding(dp(10), dp(8), dp(10), dp(8));
        side.setBackground(round(0x10FFFFFF, 0x22FFFFFF, 18));
        all.addView(side, new LinearLayout.LayoutParams(dp(170), ViewGroup.LayoutParams.MATCH_PARENT));

        LinearLayout right = new LinearLayout(this);
        right.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams rp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1);
        rp.leftMargin = dp(20);
        all.addView(right, rp);
        title = words("", 24, INK, true);
        text = words("", 14, SOFT, false);
        right.addView(title);
        right.addView(text);
        page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        scroll = new ScrollView(this);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.addView(page);
        LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1);
        sp.topMargin = dp(8);
        sp.bottomMargin = dp(8);
        right.addView(scroll, sp);
        LinearLayout buttons = new LinearLayout(this);
        back = pill("", false, 0, () -> show(step - 1));
        next = pill("", true, GREEN, this::forward);
        buttons.addView(back, new LinearLayout.LayoutParams(dp(130), dp(44)));
        buttons.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1));
        buttons.addView(next, new LinearLayout.LayoutParams(dp(190), dp(44)));
        right.addView(buttons);
        setContentView(all);
    }

    private GradientDrawable round(int fill, int line, float radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setStroke(dp(1), line);
        d.setCornerRadius(dp(radius));
        return d;
    }
    private TextView words(String s, float size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_DIP, size);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }
    private void look(TextView t, boolean on, int accent) {
        t.setSelected(on);
        GradientDrawable plain = round(on ? accent : 0x18FFFFFF, on ? 0xAAFFFFFF : 0x2EFFFFFF, 22);
        t.setBackground(plain);
        t.setTextColor(on ? INK : 0xFFDEEAF8);
        t.setOnFocusChangeListener((v, focus) -> plain.setStroke(dp(focus ? 3 : 1), focus ? GOLD : on ? 0xAAFFFFFF : 0x2EFFFFFF));
    }
    private TextView pill(String s, boolean on, int accent, Runnable press) {
        TextView t = words(s, 15, INK, on);
        t.setGravity(Gravity.CENTER);
        t.setSingleLine(true);
        t.setEllipsize(TextUtils.TruncateAt.END);
        t.setPadding(dp(10), 0, dp(10), 0);
        t.setFocusable(true);
        t.setClickable(true);
        look(t, on, accent);
        t.setOnClickListener(v -> press.run());
        return t;
    }

    // a card with a title, an explanation and rows of buttons, one of them on
    private void choice(String name, String note, String[] names, int on, int columns, IntConsumer chosen) {
        LinearLayout card = card(name, note);
        LinearLayout row = null;
        for (int i = 0; i < names.length; i++) {
            if (i % columns == 0) {
                row = new LinearLayout(this);
                LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(42));
                p.topMargin = dp(8);
                card.addView(row, p);
            }
            final int at = i;
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1);
            if (i % columns > 0) p.leftMargin = dp(8);
            row.addView(pill(names[i], i == on, BLUE, () -> { chosen.accept(at); redraw(); }), p);
        }
    }
    private LinearLayout card(String name, String note) {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(16), dp(10), dp(16), dp(12));
        card.setBackground(round(0x10FFFFFF, 0x1EFFFFFF, 14));
        card.addView(words(name, 17, INK, true));
        if (note != null) card.addView(words(note, 13, SOFT, false));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        p.bottomMargin = dp(8);
        page.addView(card, p);
        return card;
    }

    private void redraw() {
        int y = scroll.getScrollY();
        show(step);
        scroll.post(() -> scroll.scrollTo(0, y));
    }

    private void show(int to) {
        step = to;
        page.removeAllViews();
        bar = null;
        scroll.scrollTo(0, 0);
        fullscreen();
        String[] steps = { tr("Sprache", "Language"), tr("Spieldaten", "Game files"), tr("Bild", "Picture"), tr("Steuerung", "Controls"), tr("Fertig", "Ready") };
        side.removeAllViews();
        TextView head = words(tr("Einrichtung", "Setup"), 18, INK, true);
        head.setPadding(dp(6), dp(2), 0, dp(6));
        side.addView(head);
        for (int i = 0; i < STEPS; i++) {
            TextView t = words((i < step ? "✓  " : (i + 1) + "  ") + steps[i], 15, i == step ? INK : i < step ? 0xFF7FD6A0 : SOFT, i == step);
            t.setGravity(Gravity.CENTER_VERTICAL);
            t.setPadding(dp(14), 0, dp(8), 0);
            if (i == step) t.setBackground(round(BLUE, 0xAAFFFFFF, 20));
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(40));
            p.topMargin = dp(5);
            side.addView(t, p);
        }
        back.setText(tr("Zurück", "Back"));
        back.setVisibility(step > 0 ? View.VISIBLE : View.INVISIBLE);
        next.setText(step == READY ? tr("Spiel starten", "Start the game") : tr("Weiter", "Next"));
        boolean go = step != FILES && step != READY || !copy.running && GameFiles.missing(files).isEmpty();
        next.setEnabled(go);
        next.setAlpha(go ? 1f : 0.4f);
        switch (step) {
            case LANGUAGE: language(); break;
            case FILES: gameFiles(); break;
            case PICTURE: picture(); break;
            case CONTROLS: controls(); break;
            default: ready();
        }
    }

    private void head(String name, String note) {
        title.setText(name);
        text.setText(note);
    }
    private static int find(String[] values, String v) {
        for (int i = 0; i < values.length; i++) if (values[i].equals(v)) return i;
        return -1;
    }
    private void setting(String name, String note, String[] names, String key, String otherwise, String... values) {
        choice(name, note, names, find(values, settings.get(key, otherwise)), names.length > 5 ? 5 : names.length, i -> settings.put(key, values[i]));
    }

    private void language() {
        head(tr("Willkommen!", "Welcome!"), tr("In fünf kurzen Schritten ist alles eingerichtet. Du kannst später alles in den Einstellungen ändern.",
            "Five short steps and everything is set up. You can change all of it later in the settings."));
        choice(tr("Menüsprache", "Menu language") + (menu.equals("en") ? "" : " / Menu language"), null, Texts.NAMES, find(Texts.CODES, menu), 5, i -> {
            menu = Texts.CODES[i];
            settings.put("menuLanguage", menu);
        });
        setting(tr("Sprache des Spiels", "Game language"), tr("Stimmen und Texte im Spiel.", "Voices and texts in the game."), Texts.NAMES, "language", "1", GAME_CODES);
    }

    private void gameFiles() {
        List<String> missing = GameFiles.missing(files);
        if (copy.running) {
            head(tr("Spieldaten werden kopiert", "Copying the game files"), tr("Das dauert ein paar Minuten. Lass die App bitte offen.", "This takes a few minutes. Please keep the app open."));
            LinearLayout card = card(tr("Fortschritt", "Progress"), null);
            bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
            bar.setMax(1000);
            card.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(26)));
            barText = words("", 13, SOFT, false);
            card.addView(barText);
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(dp(170), dp(42));
            p.topMargin = dp(10);
            card.addView(pill(tr("Anhalten", "Stop"), false, 0, () -> copy.stop = true), p);
            progress();
            return;
        }
        if (missing.isEmpty()) {
            head(tr("Spieldaten", "Game files"), tr("Alles da, hier ist nichts zu tun.", "Everything is there, nothing to do here."));
            card(tr("✓  Spiel gefunden", "✓  Game found"), GameFiles.folder(files).getPath());
            return;
        }
        head(tr("Spieldaten", "Game files"), tr("Die App braucht die Dateien deiner eigenen Wii-U-Kopie (EU, mit Update): die Ordner code, content, meta und update.",
            "The app needs the files of your own Wii U copy (EU, with the update): the folders code, content, meta and update."));
        LinearLayout wua = card(tr("Aus einer .wua-Datei von Cemu", "From a .wua file of Cemu"),
            tr("Wähle die Datei aus, die App entpackt sie selbst. Sie muss die EU-Version mit Update (v16) enthalten. Braucht zusätzlich etwa 15 GB, danach kannst du die .wua löschen.",
               "Choose the file and the app unpacks it. It has to hold the EU version with the update (v16). Takes about 15 GB more; you can delete the .wua afterwards."));
        LinearLayout.LayoutParams wp = new LinearLayout.LayoutParams(dp(220), dp(44));
        wp.topMargin = dp(10);
        wua.addView(pill(tr(".wua-Datei wählen", "Choose .wua file"), true, BLUE, this::chooseWua), wp);
        if (copy.problem != null) wua.addView(words(problem(copy.problem), 14, GOLD, false));
        LinearLayout card = card(tr("Aus einem Ordner", "From a folder"),
            tr("Vom Handy oder USB-Stick: Wähle den Ordner, in dem code, content, meta und update liegen. Die App kopiert ihn zu sich, das braucht etwa 15 GB.",
               "On the phone or a USB drive: choose the folder that holds code, content, meta and update. The app copies it, which takes about 15 GB."));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(dp(220), dp(44));
        p.topMargin = dp(10);
        card.addView(pill(tr("Ordner wählen", "Choose folder"), true, BLUE, this::chooseFolder), p);
        StringBuilder names = new StringBuilder();
        boolean stopped = false;
        for (String m : missing) {
            if (m.equals("import-unfinished")) stopped = true;
            else names.append(names.length() > 0 ? ", " : "").append(m);
        }
        card(tr("Vom PC", "From a computer"), tr("Oder kopiere die Ordner per USB hierher:\n", "Or copy the folders here over USB:\n") + GameFiles.folder(files)
            + (stopped ? tr("\n\nDas letzte Kopieren wurde nicht fertig. Wähle Datei oder Ordner noch einmal, dann geht es dort weiter.",
                            "\n\nThe last copy did not finish. Choose the file or folder again and it goes on from there.")
                       : tr("\n\nEs fehlt noch: ", "\n\nStill missing: ") + names));
    }
    private String problem(Exception e) {
        if (e instanceof GameFiles.NoGame) return tr("In diesem Ordner ist kein Trap Team. Er muss die Ordner code und content enthalten.",
            "There is no Trap Team in this folder. It has to hold the folders code and content.");
        if (e instanceof Wua.OtherGame) return tr("In dieser Datei ist nicht die EU-Version von Trap Team. Gefunden: ", "This file does not hold the EU version of Trap Team. Found: ") + e.getMessage();
        if (e instanceof Wua.NoUpdate) return tr("In dieser Datei fehlt das Update v16. Pack in Cemu Spiel und Update zusammen in eine .wua.",
            "The update v16 is missing in this file. Let Cemu pack the game and its update into one .wua.");
        if (e instanceof GameFiles.NoSpace) {
            GameFiles.NoSpace s = (GameFiles.NoSpace) e;
            return String.format(Locale.getDefault(), tr("Zu wenig Speicher: %.1f GB nötig, %.1f GB frei.", "Not enough space: %.1f GB needed, %.1f GB free."), s.need / 1e9, s.free / 1e9);
        }
        return tr("Das Kopieren hat nicht geklappt: ", "Copying did not work: ") + e.getMessage();
    }
    @SuppressWarnings("deprecation")
    private void chooseFolder() {
        try {
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), CHOOSE_FOLDER);
        } catch (android.content.ActivityNotFoundException e) {
            copy.problem = e;
            redraw();
        }
    }
    @SuppressWarnings("deprecation")
    private void chooseWua() {
        try {
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), CHOOSE_WUA);
        } catch (android.content.ActivityNotFoundException e) {
            copy.problem = e;
            redraw();
        }
    }
    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if ((request != CHOOSE_FOLDER && request != CHOOSE_WUA) || result != RESULT_OK || data == null || data.getData() == null || copy.running) return;
        final Uri tree = data.getData();
        final android.content.ContentResolver from = getApplicationContext().getContentResolver();
        final File to = files;
        copy.running = true;
        copy.stop = false;
        copy.problem = null;
        copy.done = copy.total = 0;
        copy.name = "";
        new Thread(() -> {
            try {
                GameFiles.Progress progress = new GameFiles.Progress() {
                    public void at(long done, long total, String name) { copy.total = total; copy.done = done; copy.name = name; }
                    public boolean stopped() { return copy.stop; }
                };
                if (request == CHOOSE_WUA) Wua.extract(from, tree, to, progress);
                else GameFiles.copyFrom(from, tree, to, progress);
            } catch (Exception e) {
                Log.w("wwhd", "import", e);
                copy.problem = e;
            }
            copy.running = false;
        }, "import").start();
        show(FILES);
    }
    private void progress() {
        if (bar == null || shown != this) return;
        if (!copy.running) { if (step == FILES) show(FILES); return; }
        long total = copy.total, done = copy.done;
        bar.setIndeterminate(total == 0);
        if (total > 0) bar.setProgress((int) (done * 1000 / total));
        barText.setText(total == 0 ? tr("Dateien werden gesucht ...", "Looking for the files ...")
            : String.format(Locale.getDefault(), tr("%.1f von %.1f GB  –  %s", "%.1f of %.1f GB  –  %s"), done / 1e9, total / 1e9, copy.name));
        final ProgressBar mine = bar;
        bar.postDelayed(() -> { if (bar == mine) progress(); }, 300);
    }

    private void picture() {
        head(tr("Bild", "Picture"), tr("Wähle ein Profil oder stelle es selbst ein.", "Choose a profile or set it yourself."));
        final String[] scales = { "1", "2", "2" }, sixty = { "0", "0", "1" };
        int on = -1;
        for (int i = 0; i < 3; i++) if (scales[i].equals(settings.get("resScale", "1")) && sixty[i].equals(settings.get("swap60", "0"))) on = i;
        choice(tr("Profil", "Profile"), tr("Akku schonen: 576p, 30 Bilder. Ausgewogen: 1152p, 30 Bilder. Beste Qualität: 1152p, 60 Bilder.",
                "Save battery: 576p, 30 fps. Balanced: 1152p, 30 fps. Best quality: 1152p, 60 fps."),
            new String[] { tr("Akku schonen", "Save battery"), tr("Ausgewogen", "Balanced"), tr("Beste Qualität", "Best quality") }, on, 3, i -> {
                settings.put("resScale", scales[i]);
                settings.put("swap60", sixty[i]);
            });
        setting(tr("Auflösung", "Resolution"), tr("Höher ist schärfer, braucht aber mehr Akku.", "Higher is sharper but uses more battery."),
            new String[] { "576p", "1152p", "1728p", "2304p" }, "resScale", "1", "1", "2", "3", "4");
        setting(tr("Bilder pro Sekunde", "Frames per second"), tr("30 ist das Original, 60 ist flüssiger.", "30 is the original, 60 is smoother."), new String[] { "30", "60" }, "swap60", "0", "0", "1");
        setting(tr("Bildformat", "Picture format"), tr("Original: 16:9 mit Rändern. Gestreckt: füllt das ganze Display.", "Original: 16:9 with borders. Stretched: fills the whole display."),
            new String[] { tr("Original", "Original"), tr("Gestreckt", "Stretched") }, "stretch", "0", "0", "1");
    }

    private void controls() {
        head(tr("Steuerung", "Controls"), tr("Ein Bluetooth- oder USB-Controller geht auch, einfach verbinden.", "A Bluetooth or USB controller works too, just connect it."));
        setting(tr("Größe der Touch-Tasten", "Touch button size"), null, new String[] { tr("Klein", "Small"), tr("Normal", "Normal"), tr("Groß", "Large") }, "touchSize", "1", "0.85", "1", "1.15");
        setting(tr("Deckkraft der Touch-Tasten", "Touch button visibility"), null,
            new String[] { tr("Zart", "Faint"), tr("Leicht", "Light"), tr("Normal", "Normal"), tr("Kräftig", "Strong") }, "touchOpacity", "1", "0.35", "0.65", "1", "1.5");
        setting(tr("Dialoge automatisch überspringen", "Skip dialogue automatically"), tr("Aus: ein Knopf zum Überspringen erscheint.", "Off: a skip button appears."),
            new String[] { tr("Aus", "Off"), tr("An", "On") }, "autoSkip", "0", "0", "1");
    }

    private void ready() {
        head(tr("Alles bereit!", "All set!"), tr("Gut zu wissen:", "Good to know:"));
        card(tr("Skylander wechseln", "Change Skylanders"), tr("Tippe oben links auf das runde Bild deiner Figur.", "Tap the round picture of your figure at the top left."));
        card(tr("Einstellungen", "Settings"), tr("Tippe oben links auf „Menu“: Bild, Steuerung, Speicherstände, Cheats und Spielstand.", "Tap “Menu” at the top left: picture, controls, save states, cheats and save game."));
        card(tr("Mit Controller", "With a controller"), tr("Minus eine halbe Sekunde halten öffnet die Figuren.", "Hold Minus for half a second to open the figures."));
        if (!GameFiles.missing(files).isEmpty())
            card(tr("Die Spieldaten fehlen noch", "The game files are still missing"), tr("Geh zurück zu Schritt 2.", "Go back to step 2."));
    }

    private void forward() {
        if (step < READY) { show(step + 1); return; }
        settings.dropOld();
        settings.put("setupDone", "1");
        try {
            settings.save();
        } catch (java.io.IOException e) {
            Log.w("wwhd", "setup", e);
            text.setText(tr("Die Einstellungen konnten nicht gespeichert werden: ", "The settings could not be saved: ") + e.getMessage());
            return;
        }
        startActivity(new Intent(this, WwhdActivity.class));
        finish();
    }
}
