// The settings page in the style of the figure menu: only what does something in this game.
// Its texts are German and English (lang.h; tr comes from figure_menu.h).
// Included by overlay.cpp only (inside its anonymous namespace), after figure_menu.h.
struct SettingsMenu {
    int page = getenv("WWHD_TEST_PAGE") ? atoi(getenv("WWHD_TEST_PAGE")) : 0;
    bool dragged = false;
    float speed = 0;
    enum Sub { kNone, kButtons, kDrivers };
    int sub = getenv("WWHD_TEST_SUBPAGE") ? atoi(getenv("WWHD_TEST_SUBPAGE")) : kNone;  // a detail page in place of the chosen one
    bool restart = false;  // to its top
    bool held_back = false;  // B was just assigned to an input: not a step back
} S;
void open_sub(int sub) { S.sub = sub; S.restart = true; }
constexpr lang::Text kPages[] = {{"Bild", "Picture"}, {"Anzeige", "Display"}, {"Steuerung", "Controls"}, {"Speichern", "Save states"}, {"Cheats", "Cheats"}, {"Spielstand", "Save game"}, {"System", "System"}};
constexpr float kRow = 66;

// one line: title and explanation on the left, the control on the right (x: where it starts)
float setting(const char* title, const char* text, float control) {
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x - 14;
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImFont* f = ImGui::GetFont();
    const float tw = w - control - 60;
    const ImVec2 ts = text ? f->CalcTextSizeA(18, FLT_MAX, tw, text) : ImVec2(0, 0);
    const float h = std::max(kRow, 40 + ts.y + 14);
    d->AddRectFilled(a, ImVec2(a.x + w, a.y + h), IM_COL32(255, 255, 255, 15), 18);
    d->AddRect(a, ImVec2(a.x + w, a.y + h), IM_COL32(255, 255, 255, 28), 18);
    d->AddText(f, 23, ImVec2(a.x + 22, text ? a.y + 11 : a.y + h / 2 - 12), kInk, title);
    if (text) d->AddText(f, 18, ImVec2(a.x + 22, a.y + 39), kSoft, text, nullptr, tw);
    ImGui::Dummy(ImVec2(w, h));
    ImGui::Dummy(ImVec2(1, 6));
    const ImVec2 next = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(a.x + w - control - 18, a.y + (h - 46) / 2));
    return next.y;
}
void setting_end(float y) {  // back to the start of the next line
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x, y));
    ImGui::Dummy(ImVec2(0, 0));
}

// a group of buttons, one of them on; returns the pressed one or -1
int choice(const char* title, const char* text, std::initializer_list<const char*> names, int on, float each = 128, unsigned enabled = ~0u) {
    const int n = (int)names.size();
    const float next = setting(title, text, n * each + (n - 1) * 8);
    int hit = -1, i = 0;
    ImGui::PushID(title);
    for (const char* name : names) {
        if (i) ImGui::SameLine(0, 8);
        ImGui::PushID(i);
        ImGui::BeginDisabled(!(enabled >> i & 1));
        if (pill("c", name, ImVec2(each, 46), i == on, IM_COL32(38, 150, 196, 255), 20) && i != on && !S.dragged) hit = i;
        ImGui::EndDisabled();
        ImGui::PopID();
        i++;
    }
    ImGui::PopID();
    setting_end(next);
    return hit;
}

// an on / off switch; true when it was changed
bool toggle(const char* title, const char* text, bool on, bool enabled = true) {
    const float next = setting(title, text, 84);
    ImGui::PushID(title);
    ImGui::BeginDisabled(!enabled);
    const ImVec2 a = ImGui::GetCursorScreenPos(), size(84, 46);
    const bool pressed = ImGui::InvisibleButton("t", size) && !S.dragged;
    ImGui::EndDisabled();
    ImDrawList* d = ImGui::GetWindowDrawList();
    float& k = *ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("k"), on ? 1.0f : 0.0f);
    k += ((on ? 1.0f : 0.0f) - k) * std::min(1.0f, ImGui::GetIO().DeltaTime * 14);
    const ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(0.32f - 0.14f * k, 0.38f + 0.30f * k, 0.48f - 0.08f * k, enabled ? 1.0f : 0.4f));
    d->AddRectFilled(ImVec2(a.x, a.y + 3), ImVec2(a.x + 84, a.y + 43), c, 20);
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) d->AddRect(ImVec2(a.x - 3, a.y), ImVec2(a.x + 87, a.y + 46), kGold, 23, 3.0f);
    d->AddCircleFilled(ImVec2(a.x + 23 + 38 * k, a.y + 23), 16, enabled ? kInk : IM_COL32(200, 200, 200, 255), 32);
    ImGui::PopID();
    setting_end(next);
    return pressed;
}

bool press(const char* title, const char* text, const char* button, float width = 200) {
    const float next = setting(title, text, width);
    ImGui::PushID(title);
    const bool hit = pill("b", button, ImVec2(width, 46), false, 0, 20) && !S.dragged;
    ImGui::PopID();
    setting_end(next);
    return hit;
}

// The languages of the European game. code: what the setting "language" holds and the game gets as the console's
// language; the last four do not exist on the console, only on the game's own language screen.
struct GameLanguage { const char* name; int code; };
constexpr GameLanguage kGameLanguages[] = {
    {"English", 1}, {"Fran\xC3\xA7""ais", 2}, {"Italiano", 4}, {"Deutsch", 3}, {"Espa\xC3\xB1ol", 5}, {"Nederlands", 10},
    {"Dansk", 12}, {"Suomi", 13}, {"Norsk", 14}, {"Svenska", 15}};
// True as soon as the port answers the game's language screen itself: then all ten can be chosen here.
constexpr bool kAnswersLanguageScreen = true;

// the language of the game: title and explanation with the buttons below them
// one of many names in rows of five; -1: nothing new chosen
int language_grid(const char* id, const char* title, const char* text, int count, int on, const char* (*name)(int)) {
    const int columns = count > 6 ? 5 : count, rows = (count + columns - 1) / columns;
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x - 14, each = (w - 44 - 8 * (columns - 1)) / columns;
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImFont* f = ImGui::GetFont();
    const float top = 39 + f->CalcTextSizeA(18, FLT_MAX, w - 44, text).y + 10, h = top + rows * 54 + 6;
    d->AddRectFilled(a, ImVec2(a.x + w, a.y + h), IM_COL32(255, 255, 255, 15), 18);
    d->AddRect(a, ImVec2(a.x + w, a.y + h), IM_COL32(255, 255, 255, 28), 18);
    d->AddText(f, 23, ImVec2(a.x + 22, a.y + 11), kInk, title);
    d->AddText(f, 18, ImVec2(a.x + 22, a.y + 39), kSoft, text, nullptr, w - 44);
    ImGui::Dummy(ImVec2(w, h));
    ImGui::Dummy(ImVec2(1, 6));
    const float next = ImGui::GetCursorScreenPos().y;
    int chosen = -1;
    ImGui::PushID(id);
    for (int i = 0; i < count; i++) {
        ImGui::SetCursorScreenPos(ImVec2(a.x + 22 + i % columns * (each + 8), a.y + top + i / columns * 54));
        ImGui::PushID(i);
        if (pill("l", name(i), ImVec2(each, 46), i == on, IM_COL32(38, 150, 196, 255), 20) && i != on && !S.dragged) chosen = i;
        ImGui::PopID();
    }
    ImGui::PopID();
    setting_end(next);
    return chosen;
}

void game_language() {
    const char* title = tr("Sprache des Spiels", "Game language");
    const char* text = kAnswersLanguageScreen ? tr("Gilt ab dem n\xC3\xA4""chsten Start.", "Applies from the next start.")
                                              : tr("Gilt ab dem n\xC3\xA4""chsten Start. Das Spiel fragt beim Start weiterhin selbst nach der Sprache; was du dort w\xC3\xA4hlst, gilt dann.",
                                                   "Applies from the next start. The game still asks for a language when it starts; what you choose there counts.");
    std::string v;
    const int now = hostui::get("language", v) && !v.empty() ? atoi(v.c_str()) : 3;  // coreinit_misc.cpp: German by default
    const int count = kAnswersLanguageScreen ? 10 : 6;
    int at = -1;
    for (int i = 0; i < count; i++) if (kGameLanguages[i].code == now) at = i;
    if (const int i = language_grid("game language", title, text, count, at, [](int k) { return kGameLanguages[k].name; }); i >= 0)
        choose_language(kGameLanguages[i].code, game_lang::kNoRegion);
}

void page_picture() {
    static const float scales[] = {1.0f, 2.0f, 3.0f, 4.0f};  // the game draws 1024x576; whole factors only (set_res_scale)
    int at = 0;
    for (int i = 0; i < 4; i++) if (std::fabs(hostui::res_scale() - scales[i]) < 0.01f) at = i;
    if (int i = choice(tr("Aufl\xC3\xB6sung", "Resolution"), tr("Wie scharf das Spiel gezeichnet wird. H\xC3\xB6her braucht mehr Akku; bei Rucklern eine Stufe zur\xC3\xBC""ckgehen.",
                          "How sharp the game is drawn. Higher uses more battery; if it stutters, go one step down."),
                       {"576p", "1152p", "1728p", "2304p"}, at); i >= 0)
        post_changed([i] { hostui::set_res_scale(scales[i]); });
    if (toggle(tr("Kluges Hochskalieren", "Smart upscaling"), tr("Mit 576p spart das am meisten Akku: klein gezeichnet, scharf vergr\xC3\xB6\xC3\x9F""ert. Wirkt nur unter der Display-Aufl\xC3\xB6sung.",
                  "With 576p this saves the most battery: drawn small, enlarged sharply. Only works below the display resolution."), hostui::smart_upscale()))
        post_changed([v = !hostui::smart_upscale()] { hostui::set_smart_upscale(v); });
    if (int i = choice(tr("Bilder pro Sekunde", "Frames per second"), swap60::note(), {"30", "60"}, swap60::on() ? 1 : 0, 128, swap60::available() ? 3u : 1u); i >= 0)
        hostui::post([i] { swap60::set(i == 1); hostui::set("swap60", i ? "1" : "0"); });
    if (toggle(tr("Gleichm\xC3\xA4\xC3\x9Fige Bildfolge", "Even frame pacing"), tr("Jedes Bild bleibt gleich lange stehen. Beseitigt Mikroruckler auf 90- und 120-Hz-Displays.",
                  "Every frame stays up equally long. Removes micro-stutter on 90 and 120 Hz displays."), render::even_pacing()))
        hostui::post([v = !render::even_pacing()] { render::set_even_pacing(v); hostui::set("evenPacing", v ? "1" : "0"); });
    if (toggle(tr("Kantengl\xC3\xA4ttung (FXAA)", "Anti-aliasing (FXAA)"), tr("Gl\xC3\xA4ttet Treppen an Kanten, das Bild wird etwas weicher.", "Smooths jagged edges; the picture gets slightly softer."), render::fxaa(), render::feature_available(render::kFeatureFXAA)))
        post_changed([v = !render::fxaa()] { render::set_fxaa(v); });
    if (toggle(tr("Scharfe Texturen in der Ferne", "Sharp textures at a distance"), tr("16-fache anisotrope Filterung f\xC3\xBCr B\xC3\xB6""den und W\xC3\xA4nde.", "16x anisotropic filtering for floors and walls."), render::aniso(), render::feature_available(render::kFeatureAniso)))
        post_changed([v = !render::aniso()] { render::set_aniso(v); });
}

void page_display() {
    // the English name too, for whoever ended up in a language they cannot read
    const std::string menu = std::string(tr("Men\xC3\xBCsprache", "Menu language")) + (lang::get() == lang::kEnglish ? "" : " / Menu language");
    if (const int i = language_grid("menu language", menu.c_str(), tr("Die Sprache dieser Men\xC3\xBCs.", "The language of these menus."), lang::kCount, lang::get(),
                                    [](int k) { return lang::name((lang::Id)k); }); i >= 0)
        lang::save((lang::Id)i);
    game_language();
    if (int i = choice(tr("Bildformat", "Picture format"), tr("Original: 16:9 mit R\xC3\xA4ndern. Gestreckt: f\xC3\xBCllt das ganze Display, das Bild wird etwas breiter.",
                          "Original: 16:9 with borders. Stretched: fills the whole display, the picture gets a little wider."),
                       {tr("Original", "Original"), tr("Gestreckt", "Stretched")}, gfx::picture_stretched() ? 1 : 0, 150); i >= 0)
        hostui::post([i] { gfx::set_picture_stretched(i == 1); hostui::set("stretch", i ? "1" : "0"); });
    // display_modes.h: 1 picture-in-picture, 2 automatic, 3 off, 4 GamePad only
    static const int modes[] = {3, 1, 2, 4};
    int at = 0;
    for (int i = 0; i < 4; i++) if (hostui::drc_mode() == modes[i]) at = i;
    if (int i = choice(tr("GamePad-Bild", "GamePad screen"), tr("Der zweite Bildschirm der Wii U. Auto: erscheint nur, wenn sich dort viel \xC3\xA4ndert.",
                          "The Wii U's second screen. Auto: only appears when a lot changes on it."),
                       {tr("Aus", "Off"), tr("Klein", "Small"), "Auto", tr("Nur dieses", "Only this")}, at); i >= 0)
        hostui::post([m = modes[i]] { hostui::set_drc_mode(m); });
    if (hostui::drc_mode() == 1 || hostui::drc_mode() == 2) {
        if (int i = choice(tr("Ecke des GamePad-Bilds", "GamePad screen corner"), nullptr, {tr("Oben links", "Top left"), tr("Oben rechts", "Top right"), tr("Unten links", "Bottom left"),
                            tr("Unten rechts", "Bottom right")}, hostui::pip_corner(), 138); i >= 0)
            hostui::post([i] { hostui::set_pip_corner(i); });
        static const float sizes[] = {0.20f, 0.25f, 0.33f, 0.40f};
        int s = 1;
        for (int i = 0; i < 4; i++) if (std::fabs(hostui::pip_size() - sizes[i]) < 0.02f) s = i;
        if (int i = choice(tr("Gr\xC3\xB6\xC3\x9F""e des GamePad-Bilds", "GamePad screen size"), nullptr, {tr("Klein", "Small"), tr("Mittel", "Medium"), tr("Gro\xC3\x9F", "Large"), tr("Riesig", "Huge")}, s); i >= 0)
            hostui::post([v = sizes[i]] { hostui::set_pip_size(v); });
        static const float op[] = {1.0f, 0.7f, 0.5f};
        int o = hostui::pip_opacity() > 0.85f ? 0 : hostui::pip_opacity() > 0.6f ? 1 : 2;
        if (int i = choice(tr("Deckkraft des GamePad-Bilds", "GamePad screen opacity"), nullptr, {tr("100 %", "100%"), tr("70 %", "70%"), tr("50 %", "50%")}, o); i >= 0)
            hostui::post([v = op[i]] { hostui::set_pip_opacity(v); });
    }
    if (hostui::scale_filter_available())
        if (int i = choice(tr("Skalierung", "Scaling"), tr("Wie das Bild auf die Displaygr\xC3\xB6\xC3\x9F""e gebracht wird.", "How the picture is fitted to the display."), {tr("Weich", "Smooth"), tr("Scharf", "Sharp")}, std::min(hostui::scale_filter(), 1), 150); i >= 0)
            hostui::post([i] { hostui::set_scale_filter(i); });
    if (toggle(tr("FPS-Anzeige", "FPS display"), tr("Zeigt Bilder pro Sekunde, Temperatur und Auslastung oben links.", "Shows frames per second, temperature and load at the top left."), perf_shown())) set_perf_shown(!perf_shown());
}

void page_controls() {
    static const float op[] = {0.35f, 0.65f, 1.0f, 1.5f};
    int at = 2;
    for (int i = 0; i < 4; i++) if (std::fabs(touch_pad::opacity() - op[i]) < 0.05f) at = i;
    if (int i = choice(tr("Touch-Tasten", "Touch buttons"), tr("Wie deutlich die Tasten auf dem Display zu sehen sind.", "How visible the on-screen buttons are."), {tr("Zart", "Faint"), tr("Leicht", "Light"), tr("Normal", "Normal"), tr("Kr\xC3\xA4""ftig", "Strong")}, at); i >= 0) {
        touch_pad::set_opacity(op[i]);
        char v[16];
        snprintf(v, sizeof v, "%g", op[i]);
        hostui::set("touchOpacity", v);
    }
    static const float sz[] = {0.85f, 1.0f, 1.15f};
    int s = touch_pad::size() < 0.92f ? 0 : touch_pad::size() < 1.07f ? 1 : 2;
    if (int i = choice(tr("Gr\xC3\xB6\xC3\x9F""e der Touch-Tasten", "Touch button size"), nullptr, {tr("Klein", "Small"), tr("Normal", "Normal"), tr("Gro\xC3\x9F", "Large")}, s); i >= 0) {
        touch_pad::set_size(sz[i]);
        char v[16];
        snprintf(v, sizeof v, "%g", sz[i]);
        hostui::set("touchSize", v);
    }
    if (toggle(tr("Dialoge automatisch \xC3\xBC""berspringen", "Skip dialogue automatically"), tr("Gespr\xC3\xA4""che und Zwischenszenen enden nach drei Sekunden von selbst. Aus: ein Knopf zum \xC3\x9C""berspringen erscheint.",
                  "Conversations and cutscenes end by themselves after three seconds. Off: a skip button appears."),
               dialog_skip::auto_skip())) {
        const bool v = !dialog_skip::auto_skip();
        dialog_skip::set_auto_skip(v);
        hostui::set("autoSkip", v ? "1" : "0");
    }
    if (press(tr("Controller-Belegung", "Controller mapping"), tr("Tasten eines Bluetooth- oder USB-Controllers \xC3\xA4ndern.",
                                                "Change the buttons of a Bluetooth or USB controller."), tr("\xC3\x96""ffnen", "Open"))) {
        open_sub(SettingsMenu::kButtons);
    }
}

// the game's inputs with the controller button of each
struct InputName { int action; lang::Text name; };
constexpr InputName kInputs[] = {
    {input_map::kA, {"A \xE2\x80\x93 best\xC3\xA4tigen, springen", "A \xE2\x80\x93 confirm, jump"}},
    {input_map::kB, {"B", "B"}}, {input_map::kX, {"X", "X"}}, {input_map::kY, {"Y", "Y"}},
    {input_map::kL, {"L", "L"}}, {input_map::kR, {"R", "R"}}, {input_map::kZL, {"ZL", "ZL"}}, {input_map::kZR, {"ZR", "ZR"}},
    {input_map::kPlus, {"Plus \xE2\x80\x93 Pause", "Plus \xE2\x80\x93 pause"}}, {input_map::kMinus, {"Minus", "Minus"}},
    {input_map::kDUp, {"Steuerkreuz oben", "D-pad up"}}, {input_map::kDDown, {"Steuerkreuz unten", "D-pad down"}},
    {input_map::kDLeft, {"Steuerkreuz links", "D-pad left"}}, {input_map::kDRight, {"Steuerkreuz rechts", "D-pad right"}},
    {input_map::kLUp, {"Linker Stick oben", "Left stick up"}}, {input_map::kLDown, {"Linker Stick unten", "Left stick down"}},
    {input_map::kLLeft, {"Linker Stick links", "Left stick left"}}, {input_map::kLRight, {"Linker Stick rechts", "Left stick right"}},
    {input_map::kRUp, {"Rechter Stick oben", "Right stick up"}}, {input_map::kRDown, {"Rechter Stick unten", "Right stick down"}},
    {input_map::kRLeft, {"Rechter Stick links", "Right stick left"}}, {input_map::kRRight, {"Rechter Stick rechts", "Right stick right"}},
    {input_map::kStickLClick, {"Linken Stick dr\xC3\xBC""cken", "Press the left stick"}},
    {input_map::kStickRClick, {"Rechten Stick dr\xC3\xBC""cken", "Press the right stick"}}};

void page_buttons() {
    input_map::Mapping m = input_map::current();
    using input_map::FaceLayout;
    const FaceLayout fl = input_map::face_layout(m);
    if (int i = choice(tr("A, B, X und Y", "A, B, X and Y"), tr("Nach Position: wie auf der Wii U, A liegt rechts. Nach Beschriftung: A ist die Taste, auf der A steht.",
                          "By position: as on the Wii U, A is on the right. By label: A is the button marked A."),
                       {tr("Nach Position", "By position"), tr("Nach Beschriftung", "By label")}, fl == FaceLayout::kPosition ? 0 : fl == FaceLayout::kLabels ? 1 : -1, 190); i >= 0) {
        input_map::apply_face_layout(m, i ? FaceLayout::kLabels : FaceLayout::kPosition);
        input_map::set_current(m);
    }
    static const float zones[] = {0.0f, 0.1f, 0.2f, 0.3f};
    int z = -1;
    for (int i = 0; i < 4; i++) if (std::fabs(m.deadzone - zones[i]) < 0.03f) z = i;
    if (int i = choice(tr("Totzone der Sticks", "Stick dead zone"), tr("H\xC3\xB6her stellen, wenn die Figur von selbst l\xC3\xA4uft.", "Raise it if the figure walks by itself."),
                       {tr("Aus", "Off"), "10 %", "20 %", "30 %"}, z, 110); i >= 0) {
        m.deadzone = zones[i];
        input_map::set_current(m);
    }
    if (toggle(tr("Vibration", "Vibration"), nullptr, rumble::enabled(), input::has_rumble())) {
        const bool v = !rumble::enabled();
        rumble::set_enabled(v);
        hostui::set("rumble", v ? "1" : "0");
    }
    for (const InputName& in : kInputs) {
        const bool waiting = U.cap_action == in.action;
        const bool twice = m.pad[in.action] != input_map::kPadNone && input_map::pad_users(m, m.pad[in.action], in.action).size() > 0;
        const float next = setting(tr(in.name), waiting ? tr("Jetzt die Taste am Controller dr\xC3\xBC""cken ...", "Press the button on the controller now ...")
                                                        : twice ? tr("Diese Taste ist doppelt belegt.", "This button is used twice.") : nullptr, 250);
        ImGui::PushID(in.action);
        const char* now = waiting ? "..." : m.pad[in.action] == input_map::kPadNone ? tr("Nicht belegt", "Not assigned") : input_map::pad_label(m.pad[in.action]);
        if (pill("b", now, ImVec2(250, 46), waiting, IM_COL32(196, 128, 24, 255), 20) && !S.dragged && U.cap_action < 0) start_capture(in.action, kColPad);
        ImGui::PopID();
        setting_end(next);
    }
    if (press(tr("Zur\xC3\xBC""cksetzen", "Reset"), tr("Stellt die urspr\xC3\xBCngliche Belegung wieder her.", "Brings back the original mapping."), tr("Zur\xC3\xBC""cksetzen", "Reset")))
        input_map::set_current(input_map::Mapping::defaults());
}

void page_drivers() {
#ifdef __ANDROID__
    using namespace gfxvk;
    auto act = [](auto fn) { hostui::post([fn] { try { fn(); } catch (const std::exception& e) { LOG("[vulkan driver] %s", e.what()); } }); };
    setting_end(setting(tr("Nur bei Grafikfehlern n\xC3\xB6tig", "Only needed for graphics errors"),
                        tr("Der Treiber des Handys ist normalerweise der richtige. \xC3\x84nderungen gelten ab dem n\xC3\xA4""chsten Start.",
                           "The phone's own driver is normally the right one. Changes apply from the next start."), 0));
    const std::string selected = drivers::selection();
    if (int i = choice(tr("Treiber des Handys", "The phone's driver"), nullptr, {tr("Verwenden", "Use")}, selected.empty() ? 0 : -1, 190); i >= 0)
        act([] { drivers::select(""); });
    for (const auto& driver : drivers::installed()) {
        const std::string title = driver.name + " " + driver.version, id = driver.id;
        const float next = setting(title.c_str(), nullptr, 388);
        ImGui::PushID(id.c_str());
        if (pill("use", tr("Verwenden", "Use"), ImVec2(190, 46), selected == id, IM_COL32(38, 150, 196, 255), 20) && selected != id && !S.dragged) act([id] { drivers::select(id); });
        ImGui::SameLine(0, 8);
        if (pill("remove", tr("Entfernen", "Remove"), ImVec2(190, 46), false, 0, 20) && !S.dragged) act([id] { drivers::remove(id); });
        ImGui::PopID();
        setting_end(next);
    }
    const std::string news = drivers::message();
    if (press(tr("Anderen Treiber installieren", "Install another driver"), news.empty() ? tr("Eine ZIP-Datei mit einem Adreno-Treiber.", "A ZIP file with an Adreno driver.") : news.c_str(), tr("ZIP w\xC3\xA4hlen", "Choose ZIP")))
        act([] { drivers::request_install(); });
#endif
}

// save states (hle/swap_state.h)
void page_states() {
    setting_end(setting(tr("Schnellspeichern", "Save states"),
                        tr("Merkt sich genau diesen Moment, auch \xC3\xBC""ber einen Neustart hinweg. Laden \xC3\xB6""ffnet das Level und setzt auch "
                           "Gold und Fortschritt auf den Moment zur\xC3\xBC""ck. Ein Platz braucht rund 200 MB.",
                           "Keeps exactly this moment, even after a restart. Loading opens the level and also sets "
                           "gold and progress back to that moment. A slot takes about 200 MB."), 0));
    const int minutes[] = {0, 5, 10, 15, 30};
    int on = -1;
    for (int i = 0; i < 5; i++) if (minutes[i] == swap_state::auto_minutes()) on = i;
    if (const int i = choice(tr("Automatisch speichern", "Save automatically"),
                             tr("Alle so vielen Spielminuten, auf einen eigenen Platz. Das Spiel steht dabei kurz still.",
                                "Every so many minutes of play, in a slot of its own. The game stops for a moment."),
                             {tr("Aus", "Off"), "5", "10", "15", "30"}, on, 84); i >= 0) {
        swap_state::set_auto_minutes(minutes[i]);
        hostui::set("autoState", std::to_string(minutes[i]));
    }
    if (swap_slot_loaded() &&
        press(tr("Direkt in die Akademie", "Straight to the academy"),
              tr("\xC3\x9C""berspringt das Tutorial und bringt dich mit diesem Spielstand in die Skylander-Akademie.", "Skips the tutorial and takes this save game to Skylanders Academy."),
              tr("Los", "Go"), 150)) {
        swap_go_to_town();
        set_open(false);
    }
    const bool busy = swap_state::busy();
    for (int slot = 1; slot <= swap_state::kAuto; slot++) {
        const swap_state::Info i = swap_state::info(slot);
        const std::string text = !i.used ? tr("Leer", "Empty") : i.when + (i.usable ? "" : tr(" \xE2\x80\x93 aus einer anderen Version, nicht mehr ladbar", " \xE2\x80\x93 from another version, can no longer be loaded"));
        const bool by_itself = slot == swap_state::kAuto;
        if (by_itself && !i.used && !swap_state::auto_minutes()) continue;
        const std::string title = by_itself ? tr("Automatisch", "Automatic") : tr("Platz ", "Slot ") + std::to_string(slot);
        const float next = setting(title.c_str(), text.c_str(), by_itself ? 170 : 348);
        ImGui::PushID(slot);
        bool save = false;
        if (!by_itself) {
            ImGui::BeginDisabled(busy || !swap_state::supported());
            save = pill("s", tr("Speichern", "Save"), ImVec2(170, 46), false, 0, 20) && !S.dragged;
            ImGui::EndDisabled();
            ImGui::SameLine(0, 8);
        }
        ImGui::BeginDisabled(busy || !i.usable);
        const bool load = pill("l", tr("Laden", "Load"), ImVec2(170, 46), i.usable, IM_COL32(38, 150, 196, 255), 20) && !S.dragged;
        ImGui::EndDisabled();
        ImGui::PopID();
        setting_end(next);
        if (save) swap_state::save(slot);
        if (load) swap_state::load(slot);
        if (save || load) set_open(false);  // the result appears as a message over the game
    }
}

void page_cheats() {
    if (toggle(tr("Unsterblich", "Invincible"), tr("Deine Skylander verlieren keine Energie mehr. Gegner bleiben normal.",
                  "Your Skylanders lose no more health. Enemies stay as they are."), life_cheat::invincible())) {
        const bool v = !life_cheat::invincible();
        life_cheat::set_invincible(v);
        hostui::set("cheatLife", v ? "1" : "0");
    }
    const int revived = life_cheat::revived();
    static bool asked = false;
    const std::string result = !asked || revived == -2 ? tr("Ersch\xC3\xB6""pfte Skylander sind in diesem Level sofort wieder einsatzbereit.",
                                                         "Exhausted Skylanders can be used again in this level right away.")
                             : revived == -1 ? tr("Geht nur im Spiel, mit einer Figur auf dem Portal.", "Only works in the game, with a figure on the portal.")
                             : revived == 0 ? tr("Es war keiner ersch\xC3\xB6""pft.", "None was exhausted.")
                             : std::to_string(revived) + tr(" wiederbelebt.", " revived.");
    if (press(tr("Alle Skylander wiederbeleben", "Revive all Skylanders"), result.c_str(), tr("Beleben", "Revive"))) {
        life_cheat::revive_all();
        asked = true;
    }
    if (toggle(tr("Elementtore immer offen", "Elemental gates always open"), tr("Jeder Skylander kann jedes Elementtor \xC3\xB6""ffnen, egal welches Element er hat.",
                  "Any Skylander can open any elemental gate, whatever its element."), gate_cheat::enabled())) {
        const bool v = !gate_cheat::enabled();
        gate_cheat::set_enabled(v);
        hostui::set("cheatGates", v ? "1" : "0");
    }
    if (toggle(tr("Schurken-Zeit l\xC3\xA4uft nie ab", "Villain time never runs out"),
               tr("Den Schurken aus der Falle kannst du spielen, so lange du willst.", "Play the villain from your trap for as long as you like."), villain_cheat::time_enabled())) {
        const bool v = !villain_cheat::time_enabled();
        villain_cheat::set_time_enabled(v);
        hostui::set("cheatVillainTime", v ? "1" : "0");
    }
    if (toggle(tr("Passende Falle springt ein", "The right trap steps in"),
               tr("F\xC3\xA4ngst du einen Schurken, kommt eine Falle seines Elements auf das Portal, danach wieder deine.",
                  "When you capture a villain, a trap of its element comes onto the portal, afterwards yours comes back."), villain_cheat::trap_enabled())) {
        const bool v = !villain_cheat::trap_enabled();
        villain_cheat::set_trap_enabled(v);
        hostui::set("cheatVillainTrap", v ? "1" : "0");
    }
    if (toggle(tr("Schurke f\xC3\xBCr Quests springt ein", "The villain for a quest steps in"),
               tr("Stehst du bei jemandem, der einen bestimmten Schurken braucht, kommt seine Falle auf das Portal, danach wieder deine. Er muss schon gefangen sein.",
                  "When you stand near someone who needs a certain villain, his trap comes onto the portal, afterwards yours comes back. He must have been caught before."), villain_cheat::quest_enabled())) {
        const bool v = !villain_cheat::quest_enabled();
        villain_cheat::set_quest_enabled(v);
        hostui::set("cheatVillainQuest", v ? "1" : "0");
    }
    if (press(tr("Skylander bearbeiten", "Edit Skylander"), tr("Hut, Gold, Level und F\xC3\xA4higkeiten der Figur auf dem Portal \xC3\xA4ndern.",
                                                 "Change the hat, gold, level and abilities of the figure on the portal."), "Editor")) {
        g_view = kViewFigures;
        F.editor = true;
        U.just_opened = true;
    }
}

void page_system() {
    if (toggle(tr("Schnellstart", "Quick start"), tr("\xC3\x9C""berspringt Logos und Videos beim Start.", "Skips the logos and films at the start."),
               quick_start::enabled())) {
        const bool v = !quick_start::enabled();
        quick_start::set_enabled(v);
        hostui::set("quickStart", v ? "1" : "0");
    }
#ifdef WWHD_HAS_VULKAN
    const int mode = gfxvk::present_mode_offered(gfxvk::present_mode()) ? gfxvk::present_mode() : gfxvk::kPresentFifo;
    if (int i = choice(tr("Bildausgabe", "Picture output"), tr("VSync ist am ruhigsten. Schnell verk\xC3\xBCrzt die Verz\xC3\xB6gerung bei der Eingabe.",
                          "VSync is the smoothest. Fast shortens the input delay."), {"VSync", tr("Schnell", "Fast")}, std::min(mode, 1), 150,
                       gfxvk::present_mode_offered(1) ? 3u : 1u); i >= 0)
        post_changed([i] { gfxvk::set_present_mode(i); });
#endif
#ifdef __ANDROID__
    if (press(tr("Grafiktreiber", "Graphics driver"), (tr("Aktiv: ", "Active: ") + gfxvk::drivers::active_name()).c_str(), tr("Verwalten", "Manage"))) {
        open_sub(SettingsMenu::kDrivers);
    }
#endif
#ifdef __ANDROID__
    if (press(tr("Sicherung", "Backup"), tr("Spielstand und Figuren exportieren oder importieren, auch aus Cemu.",
                                            "Export or import saved games and figures, also from Cemu."), tr("\xC3\x96""ffnen", "Open"))) {
        ::swap_open_transfer();
    }
    static bool again = false;
    if (press(tr("Einrichtung", "Setup"), again ? tr("Startet, sobald du das Spiel das n\xC3\xA4""chste Mal \xC3\xB6""ffnest.", "Starts the next time you open the game.")
                                              : tr("Die Einrichtung vom ersten Start noch einmal durchgehen.", "Go through the setup of the first start again."), tr("Wiederholen", "Repeat"))) {
        hostui::set("setupDone", "0");
        again = true;
    }
#endif
    setting_end(setting("Skylanders Trap Team", tr("Privater Port deiner eigenen Wii-U-Kopie. Bitte nicht weitergeben.",
                                                    "Private port of your own Wii U copy. Please do not share it."), 0));
}

void settings_page() {
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 ds = io.DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ds, ImGuiCond_Always);
    if (U.just_opened) {
        ImGui::SetNextWindowFocus();
        U.just_opened = false;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    const bool shown = ImGui::Begin("##settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                                               ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(3);
    bool close = false;
    if (shown) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilledMultiColor(ImVec2(0, 0), ds, IM_COL32(6, 22, 52, 232), IM_COL32(20, 14, 58, 232), IM_COL32(8, 48, 82, 222), IM_COL32(4, 32, 66, 222));
        const float side = std::max(28.0f, ds.x * 0.028f), left = 270, x0 = side, x1 = ds.x - side, gx = x0 + left + 26;
        const char* title = S.sub == SettingsMenu::kButtons ? tr("Controller-Belegung", "Controller mapping")
                          : S.sub == SettingsMenu::kDrivers ? tr("Grafiktreiber", "Graphics driver") : tr("Einstellungen", "Settings");
        label(d, ImVec2(x0 + 4, 18), ImVec2(x0 + 520, 74), 38, kInk, title, 0);
        if (S.sub) {
            ImGui::SetCursorScreenPos(ImVec2(x1 - 610, 20));
            if (pill("back", tr("Zur\xC3\xBC""ck", "Back"), ImVec2(210, 52), false)) open_sub(SettingsMenu::kNone);
        }
        ImGui::SetCursorScreenPos(ImVec2(x1 - 390, 20));
        if (pill("figures", "Skylander", ImVec2(190, 52), false)) { g_view = kViewFigures; U.just_opened = true; }
        ImGui::SetCursorScreenPos(ImVec2(x1 - 186, 20));
        close = pill("done", tr("Fertig", "Done"), ImVec2(186, 52), true, IM_COL32(46, 166, 92, 255), 24);

        const ImVec2 a(x0, 92), b(x0 + left, ds.y - 24);
        d->AddRectFilled(a, b, IM_COL32(255, 255, 255, 16), 26);
        d->AddRect(a, b, IM_COL32(255, 255, 255, 34), 26);
        const int count = IM_ARRAYSIZE(kPages);
        int page = S.page;
        if (U.cap_action < 0 && controller_pressed(input_map::kPadLB)) page = (page + count - 1) % count;
        if (U.cap_action < 0 && controller_pressed(input_map::kPadRB)) page = (page + 1) % count;
        for (int i = 0; i < count; i++) {
            ImGui::SetCursorScreenPos(ImVec2(a.x + 16, a.y + 18 + i * 68));
            ImGui::PushID(i);
            if (pill("page", tr(kPages[i]), ImVec2(left - 32, 58), S.page == i)) { page = i; if (S.sub) open_sub(SettingsMenu::kNone); }
            ImGui::PopID();
        }
        const bool changed = page != S.page || S.restart;
        S.restart = false;
        if (page != S.page) S.sub = SettingsMenu::kNone;
        S.page = page;

        ImGui::SetCursorScreenPos(ImVec2(gx, 92));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, 0);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 3));
        if (ImGui::BeginChild("page", ImVec2(x1 - gx, ds.y - 92 - 24), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground)) {
            finger_scroll(S.dragged, S.speed, changed);
            if (S.sub == SettingsMenu::kButtons) page_buttons();
            else if (S.sub == SettingsMenu::kDrivers) page_drivers();
            else switch (S.page) {
            case 0: page_picture(); break;
            case 1: page_display(); break;
            case 2: page_controls(); break;
            case 3: page_states(); break;
            case 4: page_cheats(); break;
            case 5: page_progress(); break;
            default: page_system(); break;
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
    }
    ImGui::End();
    if (U.cap_action >= 0) S.held_back = true;
    else if (!controller_down(input_map::kPadB) && !controller_pressed(input_map::kPadB)) S.held_back = false;
    if (controller_pressed(input_map::kPadB) && !g_pad_b_used && !S.held_back) {
        if (S.sub) open_sub(SettingsMenu::kNone);
        else close = true;
    }
    g_pad_b_used = false;
    if (close) {
        U.cap_action = -1;
        S.sub = SettingsMenu::kNone;
        set_open(false);
    }
}
