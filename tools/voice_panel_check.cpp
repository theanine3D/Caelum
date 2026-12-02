// Voice Chat settings UI check (pso_ep3_caelum_voice_chat.md): real RmlUi launcher document and overlay document,
// isolated INI, no game, disc or server.  Usage: pso_voice_panel_check <launcher assets> <new private ini>
//   Options > Audio has "Voice Chat Settings..."; it opens the shared panel in a modal window; the user's defaults
//   (voice on, sending off, push to talk); toggles and steps save to [voice]; navigation stays inside the window and
//   Back closes it; Controller Setup has the "Voice Chat" input (default V, player 1 only); Spanish translation;
//   the overlay document has the Voice Chat button (top left), its panel container and Back button.
#include "../caelum/gfx/pso_launcher.cpp"
#include <cmath>
#include <cstring>
#include <stdexcept>

static unsigned checks;
static void check(bool ok, const char* message) {
  ++checks;
  if (!ok) throw std::runtime_error(message);
}
static void pump() {
  for (int i = 0; i < 3; ++i) { aurora_update(); SDL_Delay(5); }
  aurora::rmlui::get_context()->Update();
}
static std::string text_of(const char* id) {
  auto* e = L.doc->GetElementById(id);
  return e ? e->GetInnerRML() : std::string("<missing>");
}

int main(int argc, char** argv) {
  try {
    if (argc != 3 || std::filesystem::exists(argv[2])) return 2;
    const std::string assets = argv[1], ini = argv[2];
    _putenv_s("PSO_LAUNCHER_DIR", assets.c_str());
    pso_cfg_load(ini.c_str());
    pso_cfg_save();
    static unsigned char ram[24 * 1024 * 1024];
    check(pso_gfx_init(ram, sizeof ram, "Caelum private Voice Chat panel check") != 0, "GFX init");
    pso_launcher_window_prefs(ini.c_str());   // registers the INI with the voice engine (pso_voice_set_host)
    L = Launcher();
    L.dir = assets;
    L.ini = ini;
    check(load_font(assets), "font");
    auto* ctx = aurora::rmlui::get_context();
    L.doc = ctx->LoadDocument(assets + "/launcher.rml");
    check(L.doc != nullptr, "launcher document");
    build_option_rows();
    bind_page_events();
    L.doc->Show();
    show_page(Page::Options);
    show_tab(2);
    refresh_options();
    pump();

    // Options > Audio: the button and its note
    size_t row = g_opts.size();
    for (size_t i = 0; i < g_opts.size(); ++i)
      if (g_opts[i].kind == OK::VoiceSettings) row = i;
    check(row < g_opts.size() && g_opts[row].tab == 2, "Audio tab has a Voice Chat Settings row");
    const std::string button = "o-" + std::to_string(row);
    check(text_of(button.c_str()) == "Voice Chat Settings...", "button text");
    check(L.doc->GetElementById(button.c_str())->IsVisible(true), "button visible on the Audio tab");
    check(L.doc->GetElementById("voice-modal")->IsClassSet("hidden"), "window closed at first");

    // open it: user-decided defaults (2026-11-16): voice chat on, sending off, push to talk
    option_click(button, []() {});
    pump();
    check(L.voice_open && !L.doc->GetElementById("voice-modal")->IsClassSet("hidden"), "button opens the window");
    check(text_of("vc-enabled") == "On", "voice chat on by default");
    check(text_of("vc-send") == "Off", "sending off by default (listen only)");
    check(text_of("vc-mode") == "Push to talk", "push to talk by default");
    check(L.doc->GetElementById("vc-vvol-dec") && L.doc->GetElementById("vc-in") && L.doc->GetElementById("vc-out") &&
              L.doc->GetElementById("vc-test") && L.doc->GetElementById("vc-fade") && L.doc->GetElementById("vc-relay"),
          "every setting has its control");
    check(text_of("voice-panel").find("You are not in a room with voice chat right now.") != std::string::npos,
          "offline status in plain words");
    pump();
    {
      auto* panel = L.doc->GetElementById("voice-panel");
      Rml::ElementList notes;
      panel->QuerySelectorAll(notes, ".vc-note");
      std::printf("launcher widths: panel %.0f, first note %.0f\n", panel->GetClientWidth(),
                  notes.empty() ? -1.f : notes[0]->GetClientWidth());
      check(panel->GetClientWidth() > 300, "launcher panel is wide");
      check(!notes.empty() && notes[0]->GetClientWidth() > 300, "launcher notes are wide enough to read");
      // two columns side by side: people on the left, settings on the right, both visible at once
      Rml::ElementList people, settings;
      panel->QuerySelectorAll(people, ".vc-people");
      panel->QuerySelectorAll(settings, ".vc-settings");
      check(people.size() == 1 && settings.size() == 1, "people and settings columns");
      std::printf("launcher columns: people x=%.0f w=%.0f, settings x=%.0f w=%.0f, top %.0f / %.0f\n",
                  people[0]->GetAbsoluteLeft(), people[0]->GetClientWidth(), settings[0]->GetAbsoluteLeft(),
                  settings[0]->GetClientWidth(), people[0]->GetAbsoluteTop(), settings[0]->GetAbsoluteTop());
      check(people[0]->GetAbsoluteLeft() < settings[0]->GetAbsoluteLeft(), "people column on the left");
      check(std::fabs(people[0]->GetAbsoluteTop() - settings[0]->GetAbsoluteTop()) < 2, "columns side by side, not stacked");
      check(people[0]->GetClientWidth() > 300 && settings[0]->GetClientWidth() > 500, "both columns wide enough");
      check(L.doc->GetElementById("voice-box")->GetClientWidth() > 0.8f * ctx->GetDimensions().x, "window uses most of the screen width");
    }

    // clicks change and save the settings
    check(voice_click("vc-send"), "panel click handled");
    pump();
    check(text_of("vc-send") == "On" && pso_voice_get("send") == 1, "Send my voice turns on");
    check(pso_cfg_get("voice.send", "") == std::string("1"), "saved as voice.send=1");
    voice_click("vc-mode");
    pump();
    check(text_of("vc-mode") == "Open mic" && pso_cfg_get("voice.mode", "") == std::string("open"), "Open mic saved");
    check(text_of("voice-panel").find("press the Voice Chat button once") != std::string::npos, "mode explanation follows the mode");
    voice_click("vc-vvol-dec");
    voice_click("vc-vvol-dec");
    pump();
    check(pso_voice_get("voice_volume") == 80, "voice volume steps by 10 percent");
    for (int i = 0; i < 30; ++i) voice_click("vc-mvol-inc");
    check(pso_voice_get("mic_volume") == 200, "microphone volume stops at 200 percent");
    voice_click("vc-enabled");
    check(pso_voice_get("enabled") == 0 && pso_cfg_get("voice.enabled", "") == std::string("0"), "voice chat can be turned off");
    voice_click("vc-enabled");
    voice_click("vc-mode");   // back to push to talk
    // people list names from the game (2026-11-18): Japanese (Shift-JIS) names arrive readable, not as "?"
    {
      const float listener[6] = {0, 0, 0, 1, 0, 0};
      const unsigned slots[2] = {3, 5};
      const float xyz[6] = {};
      char names[48] = {};
      std::memcpy(names, "\tJ\x83\x65\x83\x58\x83\x67", 8);   // テスト
      std::memcpy(names + 24, "\tER\xE9mi", 6);              // Rémi
      pso_voice_set_positions(listener, slots, xyz, names, 2, 1);
      char out[64];
      pso_voice_slot_name(3, out, sizeof out);
      check(std::string(out) == "\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88", "Japanese name shown in Japanese");
      pso_voice_slot_name(5, out, sizeof out);
      check(std::string(out) == "R\xC3\xA9mi", "accented name kept");
      pso_voice_set_positions(nullptr, nullptr, nullptr, nullptr, 0, 0);
    }
    // Remove echo (2026-11-18): on by default, explained for speaker users, saved as voice.echo_cancel
    pump();
    check(text_of("vc-echo") == "On" && pso_voice_get("echo_cancel") == 1, "Remove echo on by default");
    check(text_of("voice-panel").find("If you use speakers instead of a headset") != std::string::npos,
          "Remove echo explained in plain words");
    voice_click("vc-echo");
    pump();
    check(text_of("vc-echo") == "Off" && pso_cfg_get("voice.echo_cancel", "") == std::string("0"), "Remove echo can be turned off and is saved");
    voice_click("vc-echo");
    check(pso_voice_get("echo_cancel") == 1 && pso_cfg_get("voice.echo_cancel", "") == std::string("1"), "Remove echo back on");

    // the window is modal: navigation stays inside, Back closes it
    for (auto* e : nav_list()) {
      bool inside = false;
      for (auto* p = e; p; p = p->GetParentNode()) inside |= p->GetId() == "voice-box";
      check(inside, "navigation stays inside the Voice Chat window");
    }
    check(!nav_list().empty(), "the window has focusable controls");
    nav_back();
    pump();
    check(!L.voice_open && L.doc->GetElementById("voice-modal")->IsClassSet("hidden"), "Back closes the window");

    // every scrolling list of the launcher stays wide when its content overflows (an unstyled RmlUi scrollbar once took a
    // list's whole width: the Mods page and this window went one letter per line)
    for (auto [page, list] : {std::pair{Page::Mods, "mods-list"}, std::pair{Page::Options, "opt-scroll"},
                              std::pair{Page::Servers, "favorites-list"}, std::pair{Page::Controls, "control-list"}}) {
      show_page(page);
      auto* e = L.doc->GetElementById(list);
      check(e != nullptr, "scrolling list exists");
      const Rml::String saved = e->GetInnerRML();
      std::string rows;
      for (int i = 0; i < 40; ++i)
        rows += "<div class=\"opt-note\">An overflowing row with a long name to test wrapping, number " + std::to_string(i) + "</div>";
      e->SetInnerRML(rows);
      pump();
      const float w = e->GetFirstChild() ? e->GetFirstChild()->GetClientWidth() : 0.f;
      std::printf("scrolling list %s: row width %.0f\n", list, w);
      check(w > 300, "an overflowing list keeps its rows wide");
      e->SetInnerRML(saved);
    }
    show_page(Page::Options);
    show_tab(2);
    refresh_options();

    // Spanish
    i18n::set_language("es");
    option_click(button, []() {});
    pump();
    check(text_of("voice-title") == "Chat de voz", "window title translated");
    check(text_of("voice-panel").find("Enviar mi voz") != std::string::npos, "labels translated");
    check(text_of("voice-panel").find("Quitar el eco") != std::string::npos &&
              text_of("voice-panel").find("Si usas altavoces") != std::string::npos,
          "Remove echo translated");
    for (const char* lang : {"de", "fr", "ja"}) {   // every language has both the label and its explanation
      i18n::set_language(lang);
      pump();
      const std::string t = text_of("voice-panel");
      check(t.find("If you use speakers") == std::string::npos && t.find("Remove echo") == std::string::npos,
            "Remove echo translated (de/fr/ja)");
    }
    i18n::set_language("es");
    voice_click("btn-voice-close");
    i18n::set_language("en");

    // Controller Setup: "Voice Chat" (default V), player 1 only
    check(std::string(kInputs[kVoiceInput].name) == "VOICE" && std::string(kInputs[kVoiceInput].label) == "Voice Chat",
          "Voice Chat input exists");
    L.player = 0;
    check(current_key(kVoiceInput) == SDL_SCANCODE_V, "default key V");
    check(pso_voice_key_scancode() == SDL_SCANCODE_V, "the renderer reads the same key");
    pso_cfg_set_int("input.key.VOICE", SDL_SCANCODE_B);
    check(pso_voice_key_scancode() == SDL_SCANCODE_B, "a rebound key reaches the renderer");
    pso_cfg_set_int("input.key.VOICE", SDL_SCANCODE_LCTRL);
    check(pso_voice_key_scancode() == SDL_SCANCODE_V, "reserved keys are refused");
    show_page(Page::Controls);
    refresh_controls();
    pump();
    check(L.doc->GetElementById(("row-" + std::to_string(kVoiceInput)).c_str()) != nullptr, "player 1 lists Voice Chat");
    L.player = 1;
    L.doc->GetElementById("control-list")->SetInnerRML("");
    refresh_controls();
    check(L.doc->GetElementById(("row-" + std::to_string(kVoiceInput)).c_str()) == nullptr, "player 2 has no Voice Chat input");

    // the overlay document: the button at the top left, the panel container and its Back button
    auto* overlay = ctx->LoadDocument(assets + "/overlay.rml");
    check(overlay != nullptr, "overlay document");
    for (const char* id : {"ov-voice", "ov-voice-box", "ov-voice-panel", "ov-voice-back"})
      check(overlay->GetElementById(id) != nullptr, "overlay has the Voice Chat elements");
    overlay->Show();
    pump();
    // menu layout (user 2026-11-16): Voice Chat right below Return to Game, Servers at the top left, no Reset
    auto* resume = overlay->GetElementById("ov-resume");
    auto* vb = overlay->GetElementById("ov-voice");
    check(vb->GetParentNode() == resume->GetParentNode() && resume->GetNextSibling() == vb, "Voice Chat sits right below Return to Game");
    check(vb->GetAbsoluteTop() > resume->GetAbsoluteTop() && std::fabs(vb->GetAbsoluteLeft() - resume->GetAbsoluteLeft()) < 2,
          "Voice Chat is laid out under Return to Game");
    // user 2026-11-17: Servers moved into Options > Misc
    check(!overlay->GetElementById("ov-servers"), "no Servers button in the in-game menu itself");
    check(!overlay->GetElementById("ov-reset") && !overlay->GetElementById("ov-confirm"), "Reset is gone from the menu");
    overlay->GetElementById("ov-voice-panel")->SetInnerRML(voice_panel::rml());
    check(overlay->GetElementById("vc-send") != nullptr, "the same panel builds inside the overlay");
    // the panel as the overlay shows it (main menu hidden): real layout widths, not a one-character column
    overlay->GetElementById("ov-main")->SetClass("hidden", true);
    overlay->GetElementById("ov-voice-box")->SetClass("hidden", false);
    overlay->GetElementById("box")->SetClass("voice", true);   // as set_items does while Voice Chat is open
    const auto menu_shade = overlay->GetComputedValues().background_color().alpha;
    overlay->SetClass("voice", true);
    pump();
    pump();
    {  // user 2026-11-16: bright game scenes showed through and made the panel text hard to read
      const auto shade = overlay->GetComputedValues().background_color().alpha;
      std::printf("overlay backdrop alpha: menu %d, voice chat %d\n", int(menu_shade), int(shade));
      check(shade >= 217 && shade <= 230, "Voice Chat backdrop is 85-90%% opaque");
      check(menu_shade < shade, "the plain menu keeps its lighter backdrop");
    }
    {  // user 2026-11-16: the panel used only ~75% of the height with an empty band above it
      const float h = ctx->GetDimensions().y;
      auto* box = overlay->GetElementById("ov-voice-box");
      auto* back = overlay->GetElementById("ov-voice-back");
      auto* panel = overlay->GetElementById("ov-voice-panel");
      const float top = box->GetAbsoluteTop(), bottom = back->GetAbsoluteTop() + back->GetOffsetHeight();
      std::printf("overlay height: screen %.0f, box top %.0f, panel %.0f tall, Back bottom %.0f\n", h, top,
                  panel->GetClientHeight(), bottom);
      check(top < 0.12f * h, "overlay voice window starts near the top of the screen");
      check(panel->GetClientHeight() > 0.7f * h, "overlay voice panel uses most of the screen height");
      check(bottom > 0.88f * h && bottom <= h, "overlay Back button sits near the bottom, still on screen");
    }
    auto width = [&](const char* id) { auto* e = overlay->GetElementById(id); return e ? e->GetClientWidth() : -1.f; };
    Rml::ElementList labels;
    overlay->GetElementById("ov-voice-panel")->QuerySelectorAll(labels, ".vc-label");
    std::printf("overlay widths: box %.0f, panel %.0f, first label %.0f, vc-send %.0f\n", width("ov-voice-box"),
                width("ov-voice-panel"), labels.empty() ? -1.f : labels[0]->GetClientWidth(), width("vc-send"));
    check(width("ov-voice-panel") > 600, "overlay panel is wide");
    check(!labels.empty() && labels[0]->GetClientWidth() > 150, "overlay labels are wide enough to read");
    check(width("vc-send") > 50, "overlay buttons are wide enough to read");
    Rml::ElementList onotes;
    overlay->GetElementById("ov-voice-panel")->QuerySelectorAll(onotes, ".vc-settings .vc-note");
    check(!onotes.empty() && onotes[0]->GetClientWidth() > 500, "overlay notes are wide enough to read");
    Rml::ElementList opeople, osettings;
    overlay->GetElementById("ov-voice-panel")->QuerySelectorAll(opeople, ".vc-people");
    overlay->GetElementById("ov-voice-panel")->QuerySelectorAll(osettings, ".vc-settings");
    check(opeople.size() == 1 && osettings.size() == 1, "overlay has both columns");
    std::printf("overlay columns: people x=%.0f w=%.0f, settings x=%.0f w=%.0f\n", opeople[0]->GetAbsoluteLeft(),
                opeople[0]->GetClientWidth(), osettings[0]->GetAbsoluteLeft(), osettings[0]->GetClientWidth());
    check(opeople[0]->GetAbsoluteLeft() < osettings[0]->GetAbsoluteLeft() &&
              std::fabs(opeople[0]->GetAbsoluteTop() - osettings[0]->GetAbsoluteTop()) < 2,
          "overlay columns side by side, people on the left");
    check(overlay->GetElementById("ov-voice-box")->GetClientWidth() > 0.8f * ctx->GetDimensions().x,
          "overlay window uses most of the screen width");

    // user 2026-11-17: Options > Misc ends with Servers...; inside the game Save and Cancel return to the in-game menu
    // (Cancel used to show the launcher's main page), in the launcher to Options > Misc
    _putenv_s("PSO_INI_PATH", ini.c_str());
    auto misc_servers = [&]() -> Rml::Element* {
      L.doc->GetElementById("tab-btn-misc")->Click();pump();
      Rml::ElementList buttons;
      L.doc->GetElementById("tab-misc")->QuerySelectorAll(buttons, "button.obtn");
      return buttons.empty() ? nullptr : buttons.back();
    };
    for (const char* leave : {"btn-servers-cancel", "btn-servers-back"}) {
      check(overlay_options_open(assets.c_str()) == 1, "in-game Options opens");
      check(L.doc->IsClassSet("ingame-options") && L.doc->GetComputedValues().background_color().alpha >= 217,
            "in-game Options backdrop is at least 85% opaque");
      Rml::Element* button = misc_servers();
      check(button && button->GetInnerRML() == "Servers...", "the last button of Options > Misc is Servers...");
      button->Click();pump();
      check(L.overlay && L.page == Page::Servers && L.doc->GetElementById("page-servers")->IsVisible(true), "it shows the Servers page");
      check(L.doc->GetElementById("opt-dns") != nullptr, "with the server address field");
      L.doc->GetElementById(leave)->Click();pump();
      check(L.done, std::string(leave) == "btn-servers-cancel" ? "Cancel on the in-game Servers page returns to the in-game menu"
                                                                 : "Save on the in-game Servers page returns to the in-game menu");
      overlay_options_frame(0);   /* the overlay closes the finished page */
    }
    // the launcher: Options > Misc > Servers..., then Cancel / Save return to Options > Misc (not the main page)
    for (const char* leave : {"btn-servers-cancel", "btn-servers-back"}) {
      L = Launcher();L.dir = assets;L.ini = ini;
      L.doc = ctx->LoadDocument(assets + "/launcher.rml");
      build_option_rows();bind_page_events();L.doc->Show();
      options_snapshot();show_page(Page::Options);show_tab(0);refresh_options();pump();
      check(!L.doc->IsClassSet("ingame-options"), "the launcher keeps its own background");
      Rml::Element* button = misc_servers();
      check(button && button->GetInnerRML() == "Servers...", "the launcher's Options > Misc has Servers... too");
      button->Click();pump();
      check(L.page == Page::Servers, "the launcher shows the Servers page");
      L.doc->GetElementById(leave)->Click();pump();
      check(!L.done && L.page == Page::Options && L.doc->GetElementById("tab-misc")->IsVisible(true),
            "leaving Servers returns to Options > Misc in the launcher");
      L.doc->Close();L.doc = nullptr;pump();
    }

    std::printf("PASS: %u Voice Chat panel checks\n", checks);
    pso_gfx_shutdown();
    return 0;
  } catch (const std::exception& e) {
    std::printf("FAIL after %u checks: %s\n", checks, e.what());
    return 1;
  }
}
