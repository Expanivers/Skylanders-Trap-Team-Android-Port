// The page "Spielstand" of the settings: the progress of the loaded save slot (hle/progress_cheat.h).
// Included by overlay.cpp only (inside its anonymous namespace), after figure_editor.h (stepper).
struct ProgressMenu {
    std::string group;      // the open group; empty: the list of groups
    bool confirm = false;   // "everything to 100 %" was pressed once
    std::string confirm_group;  // the same for "all" / "none" of the open group
    bool confirm_value = false;
    bool top = false;       // scroll to the start
    double read = 0, seen = 0;
    progress_cheat::Status status;
    std::vector<progress_cheat::Group> groups;
} P;

void progress_changed() { P.read = 0; }

// a question with yes and no below the text; 1 yes, 0 no, -1 not answered yet
int progress_question(const char* title, const char* text, const char* yes) {
    const float next = setting(title, text, 190 + 8 + 150);
    ImGui::PushID("question");
    int answer = -1;
    if (pill("yes", yes, ImVec2(190, 46), true, IM_COL32(200, 84, 60, 255), 20) && !S.dragged) answer = 1;
    ImGui::SameLine(0, 8);
    if (pill("no", tr("Abbrechen", "Cancel"), ImVec2(150, 46), false, 0, 20) && !S.dragged) answer = 0;
    ImGui::PopID();
    setting_end(next);
    return answer;
}

const char* progress_name(const progress_cheat::Group& g) { return g.label.en ? tr(g.label) : g.name.c_str(); }

// how much of a group is there, "12 of 20 complete"
std::string progress_count(const progress_cheat::Group& g) {
    int full = 0, all = 0;
    const auto count = [&](const progress_cheat::Group& one) {
        all += (int)one.items.size();
        for (const progress_cheat::Item& i : one.items) full += i.value >= i.max;
    };
    if (g.folder) { for (const progress_cheat::Group& c : P.groups) if (c.parent == g.id) count(c); }
    else count(g);
    return std::to_string(full) + tr(" von ", " of ") + std::to_string(all) + tr(" vollst\xC3\xA4ndig", " complete");
}

// the groups that are listed in this one ("": the first page)
void progress_list(const std::string& parent) {
    for (const progress_cheat::Group& g : P.groups) {
        if (g.parent != parent) continue;
        std::string text = progress_count(g);
        if (g.locked && g.items.size() > 1) {
            text = std::to_string(g.items[0].value) + " / " + std::to_string(g.items[0].max) + tr(". Ergibt sich aus den Sternen.", ". Follows from the stars.");
        } else if (g.items.size() == 1 && g.items[0].choices) {
            text = tr(g.items[0].choices[std::clamp(g.items[0].value, 0, g.items[0].max)]);
        }
        ImGui::PushID(g.id.c_str());
        if (press(progress_name(g), text.c_str(), g.locked ? tr("Ansehen", "View") : tr("Bearbeiten", "Edit"), 170)) {
            P.group = g.id;
            P.confirm = false;
            P.confirm_group.clear();
            P.top = true;
        }
        ImGui::PopID();
    }
}

void progress_group(const progress_cheat::Group& g) {
    const float next = setting(progress_name(g), nullptr, 150);
    const bool back = pill("back", tr("Zur\xC3\xBC""ck", "Back"), ImVec2(150, 46), true, IM_COL32(38, 150, 196, 255), 20) && !S.dragged;
    setting_end(next);
    if (back) { P.group = g.parent; P.confirm_group.clear(); P.top = true; return; }

    if (!g.locked && g.all) {
        if (P.confirm_group == g.id) {
            const int answer = progress_question(P.confirm_value ? tr("Wirklich alles hier?", "Really everything here?") : tr("Wirklich alles hier zur\xC3\xBC""cksetzen?", "Really reset everything here?"),
                                                 tr("Vorher wird eine Sicherungskopie angelegt.", "A backup copy is made first."), tr("Ja", "Yes"));
            if (answer == 1) { progress_cheat::set_group(g.id, P.confirm_value); progress_changed(); }
            if (answer >= 0) P.confirm_group.clear();
        } else if (int i = choice(tr("Alle zusammen", "All at once"), nullptr, {tr("Alles", "All"), tr("Nichts", "None")}, -1, 128); i >= 0) {
            P.confirm_group = g.id;
            P.confirm_value = i == 0;
        }
    }
    if (g.folder) { progress_list(g.id); return; }
    for (const progress_cheat::Item& i : g.items) {
        ImGui::PushID(i.id);
        const char* title = i.label.en ? tr(i.label) : i.name.c_str();
        const char* note = i.note.empty() ? nullptr : i.note.c_str();
        int v = -1;
        if (g.locked) {
            setting_end(setting(title, (std::to_string(i.value) + " / " + std::to_string(i.max)).c_str(), 0));
        } else if (i.choices && i.max == 2) {
            v = choice(title, note, {tr(i.choices[0]), tr(i.choices[1]), tr(i.choices[2])}, i.value, 128);
        } else if (i.choices && i.max == 3) {
            v = choice(title, note, {tr(i.choices[0]), tr(i.choices[1]), tr(i.choices[2]), tr(i.choices[3])}, i.value, 128);
        } else if (i.max == 1) {
            if (toggle(title, note, i.value != 0)) v = !i.value;
        } else if (i.max == 2) {
            v = choice(title, note, {"0", "1", "2"}, i.value, 60);
        } else if (i.max == 3) {
            v = choice(title, note, {"0", "1", "2", "3"}, i.value, 60);
        } else if (i.max == 4) {
            v = choice(title, note, {"0", "1", "2", "3", "4"}, i.value, 60);
        } else {
            const std::string text = std::to_string(i.value) + " / " + std::to_string(i.max);
            v = stepper(title, text.c_str(), i.value, i.step, i.leap, 0, i.max);
            if (v == i.value) v = -1;
        }
        if (v >= 0) { progress_cheat::set(g.id, i.id, v); progress_changed(); }
        ImGui::PopID();
    }
    if (g.items.empty()) setting_end(setting(tr("Hier gibt es nichts.", "There is nothing here."), nullptr, 0));
}

void page_progress() {
    progress_cheat::request(true);
    const double t = now_s();
    static const char* test = getenv("WWHD_TEST_PROGRESS_GROUP");  // debug: this group is open
    if (P.seen && t - P.seen > 0.5) { P.group.clear(); P.confirm = false; P.confirm_group.clear(); }  // the page was left
    P.seen = t;
    if (t - P.read > 0.25 || t < P.read) {
        P.status = progress_cheat::status();
        P.groups = progress_cheat::groups();
        P.read = t;
    }
    if (test && P.status.valid) { P.group = test; test = nullptr; }
    if (P.top) { ImGui::SetScrollY(0); P.top = false; }
    if (!P.status.valid) {
        P.group.clear();
        P.confirm = false;
        setting_end(setting(tr("Kein Spielstand geladen", "No save game loaded"), nullptr, 0));
        return;
    }
    for (const progress_cheat::Group& g : P.groups)
        if (g.id == P.group) { progress_group(g); return; }
    P.group.clear();

    const progress_cheat::Status& s = P.status;
    char line[160];
    snprintf(line, sizeof line, tr("%d von %d Kapiteln, %d %% geschafft, %d Portalmeister-Sterne", "%d of %d chapters, %d%% complete, %d portal master stars"),
             s.levels_done, s.levels, s.percent, s.stars);
    const std::string message = progress_cheat::message();
    setting_end(setting(tr("Dein Spielstand", "Your save game"), (line + (message.empty() ? "" : "\n" + message)).c_str(), 0));

    if (P.confirm) {
        const int answer = progress_question(tr("Wirklich alles auf 100 %?", "Really everything to 100%?"),
                                             tr("Das \xC3\xA4ndert den ganzen Spielstand. Vorher wird er nach backup-before-100 im Speicherordner kopiert; klappt das nicht, passiert nichts. "
                                                "Lade ihn danach im Hauptmen\xC3\xBC neu. Zur\xC3\xBC""ck: Spiel beenden und den Ordner user aus der Kopie wieder in den Speicherordner legen.",
                                                "This changes the whole save game. It is copied to backup-before-100 in the save folder first; if that fails, nothing happens. "
                                                "Load it again from the main menu afterwards. To go back: quit the game and put the folder user from the copy back into the save folder."),
                                             tr("Ja, alles", "Yes, all"));
        if (answer == 1) { progress_cheat::complete_all(); progress_changed(); }
        if (answer >= 0) P.confirm = false;
    } else if (press(tr("Alles auf 100 %", "Everything to 100%"),
                     tr("Kapitel, Sterne, Schurken, Quests, H\xC3\xBCte, Schmuckst\xC3\xBC""cke, Arenen und Kaos-Modus. Figuren, Fallen und Gold bleiben, wie sie sind.",
                        "Chapters, stars, villains, quests, hats, trinkets, arenas and Kaos mode. Figures, traps and gold stay as they are."), tr("100 % \xE2\x80\xA6", "100% \xE2\x80\xA6"))) {
        P.confirm = true;
    }
    progress_list("");
}
