package org.wwhdrecomp.wwhd;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;

import java.io.File;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

// "Sicherung" in the game's menu (System): exports and imports saved games and figures (Transfer.java).
public class TransferActivity extends Activity {
    private static final int EXPORT = 4974, IMPORT = 4975;
    private String menu;
    private File files;

    private String tr(String de, String en) { return Texts.tr(this, menu, de, en); }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        files = getExternalFilesDir(null);
        menu = new Settings(files).get("menuLanguage", Texts.ofPhone());
        if (state == null) menu();
    }
    private AlertDialog.Builder box(String title, String text) {
        return new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle(title).setMessage(text).setCancelable(false);
    }
    private void menu() {
        box(tr("Sicherung", "Backup"), tr("Exportieren: Spielstände und Figuren in eine ZIP-Datei. Speichere vorher im Spiel.\n\n"
                + "Importieren: eine solche ZIP-Datei, Spielstände aus Cemu (Save_Header + Save_Slot_1, auch als ZIP) oder Figuren (.sky, .bin). Mehrere Dateien gehen auf einmal.",
                "Export: saved games and figures into one ZIP file. Save in the game first.\n\n"
                + "Import: such a ZIP file, saved games from Cemu (Save_Header + Save_Slot_1, also zipped) or figures (.sky, .bin). Several files at once are fine."))
            .setPositiveButton(tr("Exportieren", "Export"), (d, w) -> ask(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType("application/zip").putExtra(Intent.EXTRA_TITLE, "TrapTeam-" + new SimpleDateFormat("yyyy-MM-dd-HHmm", Locale.ROOT).format(new Date()) + ".zip"), EXPORT))
            .setNeutralButton(tr("Importieren", "Import"), (d, w) -> ask(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType("*/*").putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), IMPORT))
            .setNegativeButton(tr("Zurück", "Back"), (d, w) -> finish()).show();
    }
    @SuppressWarnings("deprecation")
    private void ask(Intent what, int request) {
        try {
            startActivityForResult(what, request);
        } catch (android.content.ActivityNotFoundException e) { done(tr("Hat nicht geklappt", "Did not work"), String.valueOf(e.getMessage())); }
    }
    private void done(String title, String text) {
        if (!isFinishing()) box(title, text).setPositiveButton("OK", (d, w) -> finish()).show();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null) { menu(); return; }
        final List<Uri> uris = new ArrayList<>();
        ClipData many = data.getClipData();
        if (many != null) for (int i = 0; i < many.getItemCount(); i++) uris.add(many.getItemAt(i).getUri());
        else if (data.getData() != null) uris.add(data.getData());
        if (uris.isEmpty()) { menu(); return; }
        new Thread(() -> {
            try {
                if (request == EXPORT) {
                    try (OutputStream out = getContentResolver().openOutputStream(uris.get(0), "wt")) { Transfer.write(files, out); }
                    runOnUiThread(() -> done(tr("Exportiert", "Exported"), tr("Spielstände und Figuren sind gesichert.", "Saved games and figures are backed up.")));
                } else {
                    Transfer.Found found = Transfer.stage(getContentResolver(), uris, files);
                    runOnUiThread(() -> confirm(found));
                }
            } catch (Exception e) {
                Log.w("wwhd", "transfer", e);
                runOnUiThread(() -> done(tr("Hat nicht geklappt", "Did not work"), String.valueOf(e.getMessage())));
            }
        }, "transfer").start();
    }

    private void confirm(Transfer.Found found) {
        if (isFinishing()) return;
        if (found.nothing()) {
            done(tr("Nichts gefunden", "Nothing found"), tr("In der Auswahl ist kein Spielstand von Trap Team und keine Figur.", "There is no Trap Team saved game and no figure in what you chose."));
            return;
        }
        StringBuilder s = new StringBuilder();
        for (int slot : found.slots) s.append(s.length() > 0 ? ", " : "").append(slot);
        String what = (found.slots.isEmpty() ? "" : tr("Spielstand ", "Saved game ") + s + "\n") + (found.figures == 0 ? "" : tr("Figuren: ", "Figures: ") + found.figures + "\n");
        box(tr("Importieren?", "Import?"), what + tr("\nWas auf denselben Plätzen liegt, wird ersetzt. Vorher legt die App eine Sicherung an. Das Spiel wird dafür beendet, nicht Gespeichertes geht verloren.",
                "\nWhat is in the same places is replaced. The app makes a backup first. The game is closed for this; anything not saved is lost."))
            .setPositiveButton(tr("Importieren und beenden", "Import and close"), (d, w) -> {
                try {
                    Transfer.confirm(files);
                } catch (Exception e) { done(tr("Hat nicht geklappt", "Did not work"), String.valueOf(e.getMessage())); return; }
                box(tr("Fertig", "Ready"), tr("Öffne das Spiel neu, dann ist alles übernommen.", "Open the game again and everything is there."))
                    .setPositiveButton("OK", (d2, w2) -> { finishAffinity(); System.exit(0); }).show();
            })
            .setNegativeButton(tr("Abbrechen", "Cancel"), (d, w) -> { Transfer.cancel(files); finish(); }).show();
    }
}
