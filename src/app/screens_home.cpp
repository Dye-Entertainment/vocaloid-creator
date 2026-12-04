#include "app/screens.h"
#include "app/ui.h"
#include "core/file_utils.h"
#include "platform/platform.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace myvoice
{
namespace
{
bool MenuCard(const char *id, const char *title, const char *description, ImVec2 size, bool primary = false)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##card", size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 end(pos.x + size.x, pos.y + size.y);
    if (primary)
    {
        draw->AddRectFilledMultiColor(pos, end, ui::AccentU32(1.0f, hovered ? 0.62f : 0.52f), ui::AccentU32(1.0f, hovered ? 0.48f : 0.40f), ui::AccentU32(1.0f, 0.30f), ui::AccentU32(1.0f, 0.36f));
        draw->AddRect(pos, end, IM_COL32(255, 255, 255, 40), 14.0f);
    }
    else
    {
        draw->AddRectFilled(pos, end, hovered ? IM_COL32(36, 38, 48, 255) : IM_COL32(26, 28, 35, 255), 14.0f);
        draw->AddRect(pos, end, hovered ? ui::AccentU32(0.6f) : IM_COL32(255, 255, 255, 16), 14.0f, 0, 1.5f);
    }
    ImGui::PushFont(nullptr, 20.0f);
    draw->AddText(ImVec2(pos.x + 20, pos.y + 18), IM_COL32(255, 255, 255, 255), title);
    ImGui::PopFont();
    ImGui::PushClipRect(pos, end, true);
    draw->AddText(nullptr, 0.0f, ImVec2(pos.x + 20, pos.y + 50), primary ? IM_COL32(235, 230, 255, 220) : IM_COL32(160, 163, 180, 255), description, nullptr, size.x - 40);
    ImGui::PopClipRect();
    ImGui::PopID();
    return clicked;
}
} // namespace

void DrawHome(AppContext &app)
{
    ui::Title("Create your own singing voice");
    ui::MutedWrapped("MyVoice guides you through recording every sound your voicebank needs, cleans the recordings automatically "
                     "and turns them into a structured voicebank - plus retro RPG dialogue voices made from your own voice. "
                     "Everything stays on this device.");
    ImGui::Dummy(ImVec2(0, 10));

    const float avail = ImGui::GetContentRegionAvail().x;
    const float gap = 16.0f;
    const int columns = avail > 1000 ? 3 : 2;
    const float card_width = (avail - gap * (columns - 1)) / columns;
    const ImVec2 size(card_width, 118);
    int index = 0;
    auto next = [&]()
    {
        if (++index % columns != 0)
        {
            ImGui::SameLine(0, gap);
        }
        else
        {
            ImGui::Dummy(ImVec2(0, gap - ImGui::GetStyle().ItemSpacing.y));
        }
    };
    if (MenuCard("create", "Create New Voicebank", "A step-by-step wizard: name your voice, pick a language and microphone, then record.", size, true))
    {
        app.wizard = WizardState{};
        app.Navigate(Screen::Wizard);
    }
    next();
    if (MenuCard("open", "Open Existing Voicebank", app.bank ? ("Continue with \"" + app.bank->name + "\" or pick another one.").c_str() : "Continue a voicebank you started earlier. Progress is saved automatically.", size))
    {
        if (app.bank)
        {
            const int next_index = NextIncompleteIndex(*app.bank, 0);
            app.Navigate(next_index >= 0 ? Screen::Recording : Screen::Editor);
        }
        else
        {
            app.Navigate(Screen::Manager);
        }
    }
    next();
    if (MenuCard("manager", "Voicebank Manager", "Rename, duplicate, delete, import and export voicebanks and see their completion.", size))
    {
        app.manager.dirty = true;
        app.Navigate(Screen::Manager);
    }
    next();
    if (MenuCard("dialogue", "Retro Dialogue Studio", "Turn a short vocal sample into RPG text-box voices with 13 presets and live preview.", size))
    {
        app.Navigate(Screen::Dialogue);
    }
    next();
    if (MenuCard("settings", "Settings", "Microphone, speakers, recording behaviour and appearance.", size))
    {
        app.Navigate(Screen::Settings);
    }
    next();
    if (MenuCard("about", "About", "What MyVoice does, how your data is handled and what is still experimental.", size))
    {
        app.Navigate(Screen::About);
    }
    ImGui::Dummy(ImVec2(0, 18));

    ui::Heading("Recent voicebanks");
    bool any = false;
    std::string open_directory;
    for (const auto &directory : app.settings.recentVoicebanks)
    {
        if (!FileExists(JoinPath(directory, "voicebank.json")))
        {
            continue;
        }
        any = true;
        ImGui::PushID(directory.c_str());
        const std::string name = std::filesystem::path(directory).filename().string();
        const bool is_open = app.bank && app.bank->directory == directory;
        if (ImGui::Selectable(("##recent" + name).c_str(), is_open, 0, ImVec2(0, 26)))
        {
            open_directory = directory;
        }
        ImGui::SameLine(12);
        ImGui::TextUnformatted(is_open ? (app.bank->name + "   (open)").c_str() : name.c_str());
        ImGui::PopID();
    }
    if (!any)
    {
        ui::Muted("Nothing yet. Create your first voicebank to get started.");
    }
    if (!open_directory.empty() && app.OpenBank(open_directory))
    {
        app.Notify("Opened " + app.bank->name, ToastKind::Success);
        app.Navigate(NextIncompleteIndex(*app.bank, 0) >= 0 ? Screen::Recording : Screen::Editor);
    }

    if (app.settings.firstRun)
    {
        ImGui::Dummy(ImVec2(0, 14));
        if (ui::BeginCard("##firstrun", ImVec2(0, 0), true))
        {
            ui::Heading("First time here?");
            ImGui::TextWrapped("1. Create a voicebank.  2. Allow microphone access.  3. Read each sound out loud when it appears - "
                               "MyVoice checks the level, noise and pronunciation for you and moves on automatically. "
                               "You can stop at any time and continue later.");
            if (ui::SecondaryButton("Got it"))
            {
                app.settings.firstRun = false;
                app.SaveSettings();
            }
        }
        ui::EndCard();
    }
}

void DrawMicrophoneSelector(AppContext &app, float width)
{
    const auto &devices = app.audio.CaptureDevices();
    std::string current = app.settings.inputDevice.empty() ? "System default" : app.settings.inputDevice;
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo("##microphone", current.c_str()))
    {
        if (ImGui::Selectable("System default", app.settings.inputDevice.empty()))
        {
            app.settings.inputDevice.clear();
            app.SaveSettings();
            app.audio.OpenInput("");
        }
        for (const auto &device : devices)
        {
            const std::string label = device.name + (device.isDefault ? "  (default)" : "");
            if (ImGui::Selectable(label.c_str(), device.name == app.settings.inputDevice))
            {
                app.settings.inputDevice = device.name;
                app.SaveSettings();
                if (!app.audio.OpenInput(device.name))
                {
                    app.Notify(app.audio.LastError(), ToastKind::Error);
                }
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ui::SecondaryButton("Refresh"))
    {
        app.audio.RefreshDevices();
    }
    if (platform::IsWeb())
    {
        ui::MutedWrapped("In the browser the microphone is chosen in the browser's permission prompt / site settings.");
    }
}

void DrawSettings(AppContext &app)
{
    ui::Title("Settings");
    ui::Muted("Changes are saved immediately.");
    ImGui::Dummy(ImVec2(0, 8));
    const float half = (ImGui::GetContentRegionAvail().x - 16) * 0.5f;

    ui::BeginCard("##audio", ImVec2(half, 0));
    ui::Heading("Audio devices");
    ImGui::TextUnformatted("Microphone");
    app.EnsureInput();
    DrawMicrophoneSelector(app, half - 140);
    ui::LevelMeter("##settingsmeter", app.audio.InputPeakDb(), app.audio.InputRmsDb(), app.audio.InputClipping(), ImVec2(-1, 16));
    if (app.audio.InputStalled())
    {
        ImGui::TextColored(ui::KindColor(ToastKind::Warning), "No audio is arriving from the microphone. Check permissions and mute switches.");
    }
    if (!platform::IsWeb())
    {
        ImGui::TextUnformatted("Speakers / headphones");
        const auto &outputs = app.audio.PlaybackDevices();
        ImGui::SetNextItemWidth(half - 40);
        if (ImGui::BeginCombo("##output", app.settings.outputDevice.empty() ? "System default" : app.settings.outputDevice.c_str()))
        {
            if (ImGui::Selectable("System default", app.settings.outputDevice.empty()))
            {
                app.settings.outputDevice.clear();
                app.audio.OpenOutput("");
                app.SaveSettings();
            }
            for (const auto &device : outputs)
            {
                if (ImGui::Selectable(device.name.c_str(), device.name == app.settings.outputDevice))
                {
                    app.settings.outputDevice = device.name;
                    app.audio.OpenOutput(device.name);
                    app.SaveSettings();
                }
            }
            ImGui::EndCombo();
        }
    }
    if (ImGui::Checkbox("Hear yourself while recording (monitoring)", &app.settings.monitorInput))
    {
        app.audio.SetMonitoring(app.settings.monitorInput);
        app.SaveSettings();
    }
    ui::HelpMarker("Use headphones when monitoring, otherwise the speakers feed back into the microphone.");
    ui::EndCard();

    ImGui::SameLine(0, 16);
    ui::BeginCard("##recording", ImVec2(half, 0));
    ui::Heading("Recording");
    bool changed = false;
    changed |= ImGui::Checkbox("Hands-free mode (voice starts and stops recording)", &app.settings.autoRecordMode);
    changed |= ImGui::Checkbox("Move to the next sound after a good take", &app.settings.autoAdvance);
    changed |= ImGui::Checkbox("Show pronunciation guides", &app.settings.showPronunciationTips);
    ImGui::SetNextItemWidth(220);
    changed |= ImGui::SliderFloat("Maximum take length", &app.settings.maxRecordSeconds, 2.0f, 15.0f, "%.0f s");
    ImGui::SetNextItemWidth(220);
    changed |= ImGui::SliderFloat("Countdown before recording", &app.settings.countdownSeconds, 0.0f, 3.0f, "%.0f s");
    ImGui::TextUnformatted("Default quality for new voicebanks");
    const auto presets = QualityPresets();
    for (const auto &preset : presets)
    {
        if (ImGui::RadioButton(preset.name.c_str(), app.settings.defaultQuality == preset.id))
        {
            app.settings.defaultQuality = preset.id;
            changed = true;
        }
    }
    ImGui::TextUnformatted("Default processing preset");
    ImGui::SetNextItemWidth(half - 40);
    const auto processing = ProcessingPresets();
    std::string current;
    for (const auto &p : processing)
    {
        if (p.id == app.settings.processingPreset)
        {
            current = p.name;
        }
    }
    if (ImGui::BeginCombo("##procpreset", current.c_str()))
    {
        for (const auto &p : processing)
        {
            if (ImGui::Selectable(p.name.c_str(), p.id == app.settings.processingPreset))
            {
                app.settings.processingPreset = p.id;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    if (changed)
    {
        app.SaveSettings();
    }
    ui::EndCard();

    ImGui::Dummy(ImVec2(0, 8));
    ui::BeginCard("##appearance", ImVec2(half, 0));
    ui::Heading("Appearance");
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("Accent colour", &app.settings.accentHue, 0.0f, 1.0f, ""))
    {
        ui::ApplyTheme(app.settings.accentHue, 1.0f);
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        app.SaveSettings();
    }
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("Interface size", &app.settings.uiScale, 0.8f, 1.6f, "%.2fx"))
    {
        ImGui::GetStyle().FontScaleMain = app.settings.uiScale;
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        app.SaveSettings();
    }
    ui::EndCard();
    ImGui::SameLine(0, 16);
    ui::BeginCard("##storage", ImVec2(half, 0));
    ui::Heading("Storage");
    ImGui::TextWrapped("Data folder: %s", app.dataRoot.c_str());
    if (platform::IsWeb())
    {
        ui::MutedWrapped("Browser storage (IndexedDB) on this device only. Clearing site data removes your voicebanks - export them to keep a backup.");
    }
    else if (ui::SecondaryButton("Open data folder"))
    {
        platform::OpenFolder(app.dataRoot);
    }
    ImGui::TextWrapped("Custom recording lists: put JSON files into %s/PhonemeSets (see docs/phoneme_sets.md).", app.dataRoot.c_str());
    ui::EndCard();
}

void DrawAbout(AppContext &app)
{
    (void)app;
    ui::Title("About MyVoice");
    ui::Muted("Vocaloid Creator Studio - built on the EvoEngine game engine");
    ImGui::Dummy(ImVec2(0, 8));
    ui::BeginCard("##about", ImVec2(0, 0));
    ImGui::TextWrapped("MyVoice turns your own voice into a structured, singing-ready voicebank. It guides you through every "
                       "sound, checks each take (level, noise, clipping, cut-offs, pitch and a heuristic pronunciation check), "
                       "cleans it with a non-destructive processing chain and stores both the raw and the processed audio "
                       "together with timing (UTAU oto.ini compatible), pitch contours and quality metadata.");
    ImGui::Spacing();
    ui::Heading("Privacy");
    ImGui::TextWrapped("All recording and processing happens locally on this device. MyVoice never uploads recordings or "
                       "voicebanks; there is no account and no server. Exports are files you save yourself.");
    ImGui::Spacing();
    ui::Heading("What is experimental");
    ImGui::TextWrapped("The Voice Preview is a simple concatenative preview (TD-PSOLA pitch shifting and vowel looping). Its Speak mode "
                       "joins your syllables with a basic intonation model; it is not a text-to-speech engine. "
                       "Spoken syllables alone cannot produce natural singing; a real singing synthesizer needs singing-specific "
                       "recordings and acoustic modelling. The voicebank format already stores what such an engine needs. "
                       "The pronunciation check is a heuristic based on formants and consonant onsets, not speech recognition - "
                       "you can always approve a take manually.");
    ImGui::Spacing();
    ui::Heading("Credits");
    ImGui::TextWrapped("EvoEngine (window, OpenGL context, audio backend), miniaudio, Dear ImGui, SDL3, nlohmann/json, Roboto font (Apache 2.0).");
    ui::EndCard();
}

void DrawWizard(AppContext &app)
{
    WizardState &w = app.wizard;
    if (!w.initialized)
    {
        w.initialized = true;
        for (size_t i = 0; i < app.phonemeSets.size(); ++i)
        {
            if (app.phonemeSets[i].id == app.settings.defaultPhonemeSet)
            {
                w.phonemeSetIndex = static_cast<int>(i);
            }
        }
        const auto quality = QualityPresets();
        for (size_t i = 0; i < quality.size(); ++i)
        {
            if (quality[i].id == app.settings.defaultQuality)
            {
                w.qualityIndex = static_cast<int>(i);
            }
        }
    }
    static const char *STEPS[] = {"Welcome", "Your voice", "Language", "Microphone", "Quality", "Ready"};
    const int step_count = 6;
    ui::Title("New voicebank");
    ImGui::Dummy(ImVec2(0, 4));
    {
        const float avail = ImGui::GetContentRegionAvail().x;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const float step_width = avail / step_count;
        for (int i = 0; i < step_count; ++i)
        {
            const ImVec2 c(p.x + step_width * (i + 0.5f), p.y + 14);
            if (i + 1 < step_count)
            {
                draw->AddLine(ImVec2(c.x + 14, c.y), ImVec2(c.x + step_width - 14, c.y), i < w.step ? ui::AccentU32() : IM_COL32(255, 255, 255, 30), 2.0f);
            }
            draw->AddCircleFilled(c, 12, i <= w.step ? ui::AccentU32(1.0f, i == w.step ? 1.0f : 0.7f) : IM_COL32(40, 42, 52, 255), 32);
            char number[4];
            std::snprintf(number, sizeof(number), "%d", i + 1);
            const ImVec2 ts = ImGui::CalcTextSize(number);
            draw->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 255), number);
            const ImVec2 ls = ImGui::CalcTextSize(STEPS[i]);
            draw->AddText(ImVec2(c.x - ls.x * 0.5f, c.y + 18), i == w.step ? IM_COL32(255, 255, 255, 255) : IM_COL32(150, 152, 168, 255), STEPS[i]);
        }
        ImGui::Dummy(ImVec2(avail, 56));
    }

    const float card_height = std::max(320.0f, ImGui::GetContentRegionAvail().y - 70.0f);
    ui::BeginCard("##wizardcard", ImVec2(0, card_height));
    switch (w.step)
    {
    case 0:
        ui::Heading("Welcome! Here is what will happen");
        ImGui::Spacing();
        ImGui::TextWrapped("1.  You give your voicebank a name and choose a language. That decides which sounds you will record.");
        ImGui::TextWrapped("2.  You pick your microphone and check that MyVoice can hear you.");
        ImGui::TextWrapped("3.  The Recording Studio shows one sound at a time (like \"KA\"), with a guide on how to say it.");
        ImGui::TextWrapped("4.  Each take is checked automatically for volume, noise, clipping, cut-offs and pronunciation, then cleaned.");
        ImGui::TextWrapped("5.  Good takes are saved and you move straight to the next sound. Redo any sound whenever you like.");
        ImGui::Spacing();
        ui::MutedWrapped("Tips: record in a quiet room, keep about a hand's width between you and the microphone, and speak "
                         "at a relaxed, steady pitch. A basic Japanese bank takes about 15 minutes. Everything is saved as you go.");
        break;
    case 1:
        ui::Heading("Name your voicebank");
        ImGui::SetNextItemWidth(420);
        ImGui::InputTextWithHint("Voicebank name", "e.g. Aoi Soft", w.name, sizeof(w.name));
        ImGui::SetNextItemWidth(420);
        ImGui::InputTextWithHint("Creator (optional)", "Your name or handle", w.creator, sizeof(w.creator));
        ImGui::TextUnformatted("Voice description (optional)");
        ImGui::InputTextMultiline("##desc", w.description, sizeof(w.description), ImVec2(560, 110));
        ui::MutedWrapped("Describe the character of the voice, e.g. \"soft, airy alto\". It is stored in the voicebank metadata.");
        break;
    case 2:
    {
        ui::Heading("Language and recording list");
        ui::MutedWrapped("The recording list decides which sounds you will be asked to say. Japanese CV is the classic starting point "
                         "for Vocaloid-style banks. Other languages need their own lists; you can add custom lists as JSON files.");
        ImGui::Spacing();
        for (size_t i = 0; i < app.phonemeSets.size(); ++i)
        {
            const auto &set = app.phonemeSets[i];
            ImGui::PushID(static_cast<int>(i));
            char label[256];
            std::snprintf(label, sizeof(label), "%s  -  %s  (%zu sounds)", set.languageName.c_str(), set.name.c_str(), set.entries.size());
            if (ImGui::RadioButton(label, w.phonemeSetIndex == static_cast<int>(i)))
            {
                w.phonemeSetIndex = static_cast<int>(i);
            }
            ImGui::Indent(28);
            ui::MutedWrapped(set.description.c_str());
            ImGui::Unindent(28);
            ImGui::PopID();
        }
        break;
    }
    case 3:
    {
        ui::Heading("Microphone check");
        app.EnsureInput();
        DrawMicrophoneSelector(app, 420);
        ImGui::Spacing();
        ImGui::TextUnformatted("Say \"aaah\" at your normal volume:");
        ui::LevelMeter("##wizmeter", app.audio.InputPeakDb(), app.audio.InputRmsDb(), app.audio.InputClipping(), ImVec2(-1, 20));
        ui::Scope("##wizscope", app.audio.ScopeMin(), app.audio.ScopeMax(), ImVec2(-1, 90), ui::AccentU32());
        const float peak = app.audio.InputPeakDb();
        if (app.audio.InputLost())
        {
            ImGui::TextColored(ui::KindColor(ToastKind::Error), "%s", app.audio.LastError().c_str());
        }
        else if (!app.audio.InputEverReceived())
        {
            ImGui::TextColored(ui::KindColor(ToastKind::Warning), platform::IsWeb() ? "Waiting for microphone permission - please allow access in your browser." : "Waiting for audio from the microphone...");
        }
        else if (app.audio.InputClipping())
        {
            ImGui::TextColored(ui::KindColor(ToastKind::Error), "Too loud - move back a little or lower the input gain.");
        }
        else if (peak > -30.0f)
        {
            ImGui::TextColored(ui::KindColor(ToastKind::Success), "Sounds good! MyVoice can hear you clearly.");
            w.micTested = true;
        }
        else if (peak > -50.0f)
        {
            ImGui::TextColored(ui::KindColor(ToastKind::Warning), "A bit quiet - speak up or move closer.");
        }
        else
        {
            ui::Muted("Microphone is on. Make a sound to test it.");
        }
        break;
    }
    case 4:
    {
        ui::Heading("Recording quality");
        ui::MutedWrapped("The default works for everyone. Higher settings use more disk space.");
        const auto presets = QualityPresets();
        for (size_t i = 0; i < presets.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::RadioButton(presets[i].name.c_str(), w.qualityIndex == static_cast<int>(i)))
            {
                w.qualityIndex = static_cast<int>(i);
            }
            ImGui::Indent(28);
            ui::Muted(presets[i].description.c_str());
            ImGui::Unindent(28);
            ImGui::PopID();
        }
        ImGui::Spacing();
        ui::MutedWrapped("Raw takes are always kept untouched (32-bit float) next to the cleaned versions, so you can re-process later.");
        break;
    }
    case 5:
    {
        ui::Heading("Ready to record");
        const auto &set = app.phonemeSets[std::clamp(w.phonemeSetIndex, 0, static_cast<int>(app.phonemeSets.size()) - 1)];
        const auto presets = QualityPresets();
        ImGui::Text("Name: %s", w.name);
        if (w.creator[0])
        {
            ImGui::Text("Creator: %s", w.creator);
        }
        ImGui::Text("Recording list: %s (%zu sounds)", set.name.c_str(), set.entries.size());
        ImGui::Text("Microphone: %s", app.settings.inputDevice.empty() ? "System default" : app.settings.inputDevice.c_str());
        ImGui::Text("Quality: %s", presets[w.qualityIndex].name.c_str());
        ImGui::Spacing();
        ui::MutedWrapped("Clicking Create makes the voicebank folder, its metadata and the recording database, then opens the "
                         "Recording Studio on the first sound.");
        if (!w.error.empty())
        {
            ImGui::TextColored(ui::KindColor(ToastKind::Error), "%s", w.error.c_str());
        }
        break;
    }
    default:
        break;
    }
    ui::EndCard();

    ImGui::Dummy(ImVec2(0, 6));
    if (w.step > 0 && ui::SecondaryButton("Back", ImVec2(120, 38)))
    {
        --w.step;
    }
    if (w.step == 0 && ui::SecondaryButton("Cancel", ImVec2(120, 38)))
    {
        app.Navigate(Screen::Home);
    }
    ImGui::SameLine();
    const bool can_continue = w.step != 1 || std::strlen(w.name) > 0;
    if (w.step < step_count - 1)
    {
        if (ui::PrimaryButton(w.step == 3 && !w.micTested ? "Skip test" : "Continue", ImVec2(160, 38), can_continue))
        {
            ++w.step;
        }
        if (w.step == 1 && !can_continue)
        {
            ImGui::SameLine();
            ui::Muted("Enter a name to continue");
        }
    }
    else if (ui::PrimaryButton("Create voicebank", ImVec2(200, 38)))
    {
        NewVoicebankInfo info;
        info.name = w.name;
        info.creator = w.creator;
        info.description = w.description;
        info.inputDevice = app.settings.inputDevice;
        info.qualityPreset = QualityPresets()[w.qualityIndex].id;
        info.phonemeSet = app.phonemeSets[std::clamp(w.phonemeSetIndex, 0, static_cast<int>(app.phonemeSets.size()) - 1)];
        info.processing = PresetSettings(app.settings.processingPreset);
        std::string error;
        auto bank = app.banks->Create(info, &error);
        if (!bank)
        {
            w.error = error;
        }
        else
        {
            platform::Persist();
            app.OpenBank(bank->directory);
            app.manager.dirty = true;
            app.Notify("Voicebank \"" + std::string(w.name) + "\" created. Let's record!", ToastKind::Success);
            app.Navigate(Screen::Recording);
        }
    }
}
} // namespace myvoice
