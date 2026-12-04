#include "app/screens.h"
#include "app/ui.h"
#include "core/archive.h"
#include "core/file_utils.h"
#include "core/wav.h"
#include "platform/platform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <nlohmann/json.hpp>

namespace myvoice
{
namespace
{
constexpr int kOutputRate = 48000;
constexpr double kMaxDialogueRecordSeconds = 4.0;

void LoadProfileSample(AppContext &app)
{
    auto &d = app.dialogue;
    d.sample.reset();
    d.render.reset();
    if (d.profile)
    {
        d.sample = app.profiles->LoadProcessedSample(*d.profile);
        std::snprintf(d.text, sizeof(d.text), "%s", d.profile->previewText.c_str());
    }
}

void OpenProfile(AppContext &app, const std::string &directory)
{
    std::string error;
    auto profile = app.profiles->Load(directory, &error);
    if (!profile)
    {
        app.Notify("Cannot open character voice: " + error, ToastKind::Error);
        return;
    }
    app.audio.StopAll();
    app.dialogue.profile = std::move(*profile);
    app.settings.lastDialogueProfile = directory;
    app.SaveSettings();
    LoadProfileSample(app);
}

void UseSample(AppContext &app, const AudioBuffer &raw, const std::string &source_kind, const std::string &source_bank, const std::string &source_phoneme)
{
    auto &d = app.dialogue;
    if (raw.samples.size() < static_cast<size_t>(raw.sampleRate / 20))
    {
        app.Notify("The sample is too short. Say a short syllable like \"ba\" or \"mi\".", ToastKind::Warning);
        return;
    }
    if (d.profile)
    {
        d.profile->sourceKind = source_kind;
        d.profile->sourceVoicebank = source_bank;
        d.profile->sourcePhoneme = source_phoneme;
        if (!app.profiles->ReplaceSample(*d.profile, raw))
        {
            app.Notify("Could not save the new sample.", ToastKind::Error);
            return;
        }
        app.Notify("Sample replaced. The original recording is kept in the profile folder.", ToastKind::Success);
    }
    else
    {
        const auto presets = DialoguePresets();
        const std::string preset = presets[std::clamp(d.newPresetIndex, 0, static_cast<int>(presets.size()) - 1)].id;
        std::string error;
        auto profile = app.profiles->Create(d.newName[0] ? d.newName : "Character", raw, preset, &error);
        if (!profile)
        {
            app.Notify("Could not create the character voice: " + error, ToastKind::Error);
            return;
        }
        profile->sourceKind = source_kind;
        profile->sourceVoicebank = source_bank;
        profile->sourcePhoneme = source_phoneme;
        profile->previewText = d.text;
        app.profiles->Save(*profile);
        d.profile = std::move(*profile);
        app.settings.lastDialogueProfile = d.profile->directory;
        app.SaveSettings();
        app.Notify("Created character voice \"" + d.profile->name + "\".", ToastKind::Success);
    }
    platform::Persist();
    d.profilesDirty = true;
    LoadProfileSample(app);
}

void RenderPreview(AppContext &app)
{
    auto &d = app.dialogue;
    if (!d.profile || !d.sample)
    {
        return;
    }
    d.render = RenderDialogue(*d.sample, d.profile->settings, d.text, kOutputRate);
}

void PlayPreview(AppContext &app)
{
    auto &d = app.dialogue;
    RenderPreview(app);
    if (!d.render)
    {
        return;
    }
    app.audio.StopAll();
    d.playback = app.audio.Play(d.render->audio);
    d.playStarted = app.time;
}

void PlaySingleBlip(AppContext &app)
{
    auto &d = app.dialogue;
    if (!d.sample)
    {
        return;
    }
    app.audio.Stop(d.playback);
    d.playback = app.audio.Play(RenderBlip(*d.sample, d.profile->settings, BlipVariation{}, kOutputRate));
    d.playStarted = -1.0;
}

void MarkEdited(AppContext &app)
{
    app.dialogue.settingsDirty = true;
    app.dialogue.lastEdit = app.time;
}

bool Slider(AppContext &app, const char *label, float *value, float min, float max, const char *format, const char *help = nullptr)
{
    ImGui::SetNextItemWidth(230);
    const bool changed = ImGui::SliderFloat(label, value, min, max, format);
    if (help)
    {
        ui::HelpMarker(help);
    }
    if (changed)
    {
        MarkEdited(app);
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        PlaySingleBlip(app);
    }
    return changed;
}

bool SliderInt(AppContext &app, const char *label, int *value, int min, int max, const char *format, const char *help = nullptr)
{
    ImGui::SetNextItemWidth(230);
    const bool changed = ImGui::SliderInt(label, value, min, max, format);
    if (help)
    {
        ui::HelpMarker(help);
    }
    if (changed)
    {
        MarkEdited(app);
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        PlaySingleBlip(app);
    }
    return changed;
}

void ImportProfileBytes(AppContext &app, const std::vector<uint8_t> &bytes)
{
    std::string error;
    auto directory = app.profiles->Import(bytes, &error);
    if (!directory)
    {
        app.Notify("Import failed: " + error, ToastKind::Error);
        return;
    }
    platform::Persist();
    app.dialogue.profilesDirty = true;
    OpenProfile(app, *directory);
    app.Notify("Imported character voice.", ToastKind::Success);
}

void SaveDownload(AppContext &app, const std::string &file_name, const std::vector<uint8_t> &bytes, const char *what)
{
    const auto result = platform::OfferDownload(file_name, bytes);
    if (result.ok)
    {
        app.exportState.lastPath = result.location;
        app.Notify(std::string("Exported ") + what + " to " + result.location, ToastKind::Success);
    }
    else
    {
        app.Notify(result.error, ToastKind::Error);
    }
}

void DrawSourcePicker(AppContext &app)
{
    auto &d = app.dialogue;
    ImGui::RadioButton("Record a short sound", d.sourceMode == "record") ? (void)(d.sourceMode = "record") : (void)0;
    ImGui::SameLine();
    const bool has_bank = app.bank.has_value();
    ImGui::BeginDisabled(!has_bank);
    if (ImGui::RadioButton("Use a voicebank recording", d.sourceMode == "voicebank"))
    {
        d.sourceMode = "voicebank";
    }
    ImGui::EndDisabled();
    if (!has_bank)
    {
        ImGui::SetItemTooltip("Open a voicebank to reuse its recordings");
    }
    if (d.sourceMode == "voicebank" && has_bank)
    {
        const PhonemeEntry *current = FindEntry(app.bank->phonemeSet, d.pickPhoneme);
        ImGui::SetNextItemWidth(200);
        if (ImGui::BeginCombo("##pick", current ? current->display.c_str() : "Choose a sound"))
        {
            for (const auto &entry : app.bank->phonemeSet.entries)
            {
                if (SelectedTake(*app.bank, entry.id) && ImGui::Selectable(entry.display.c_str(), entry.id == d.pickPhoneme))
                {
                    d.pickPhoneme = entry.id;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        const SampleTake *take = d.pickPhoneme.empty() ? nullptr : SelectedTake(*app.bank, d.pickPhoneme);
        if (ui::PrimaryButton(d.profile ? "Use this sound" : "Create character voice", ImVec2(0, 0), take != nullptr))
        {
            auto raw = ReadWavFile(AbsolutePath(*app.bank, take->rawFile));
            if (raw)
            {
                UseSample(app, *raw, "voicebank", app.bank->name, d.pickPhoneme);
            }
            else
            {
                app.Notify("Cannot read that recording.", ToastKind::Error);
            }
        }
        return;
    }
    d.sourceMode = "record";
    ImGui::BeginGroup();
    if (ui::RecordButton("##dlgrec", 22.0f, d.recording, false))
    {
        if (d.recording)
        {
            app.audio.StopRecording();
            d.recording = false;
            UseSample(app, app.audio.Recorded(), "recording", "", "");
        }
        else
        {
            app.EnsureInput();
            if (app.audio.InputOpen())
            {
                app.audio.StopAll();
                app.audio.StartRecording(true);
                d.recording = true;
            }
            else
            {
                app.Notify("No microphone available. " + app.audio.LastError(), ToastKind::Error);
            }
        }
    }
    ImGui::EndGroup();
    ImGui::SameLine();
    ImGui::BeginGroup();
    if (d.recording)
    {
        ImGui::TextColored(ui::KindColor(ToastKind::Error), "Recording... %.1f s", DurationSeconds(app.audio.Recorded()));
        ui::Muted("Say one short syllable (\"ba\", \"mi\", \"oh\"), then click stop.");
    }
    else
    {
        ImGui::TextUnformatted(d.profile ? "Record a new sample" : "Record your character's sound");
        ui::Muted("One short syllable is enough. It stops by itself after 4 seconds.");
    }
    ui::LevelMeter("##dlgmeter", app.audio.InputPeakDb(), app.audio.InputRmsDb(), app.audio.InputClipping(), ImVec2(240, 10));
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::EndGroup();
}

void DrawProfilesPanel(AppContext &app, float height)
{
    auto &d = app.dialogue;
    if (d.profilesDirty)
    {
        d.profiles = app.profiles->List();
        d.profilesDirty = false;
    }
    ui::BeginCard("##profiles", ImVec2(300, height));
    ui::Heading("Character voices");
    if (ui::PrimaryButton("+ New character", ImVec2(-1, 0)))
    {
        app.audio.StopAll();
        d.profile.reset();
        d.sample.reset();
        d.render.reset();
    }
    if (ui::SecondaryButton("Import character (.zip)", ImVec2(-1, 0)))
    {
        if (platform::IsWeb())
        {
            AppContext *context = &app;
            platform::RequestImport(".zip", [context](const std::string &, std::vector<uint8_t> bytes) { ImportProfileBytes(*context, bytes); });
        }
        else
        {
            ImGui::OpenPopup("Import character voice");
        }
    }
    ImGui::SetNextWindowSize(ImVec2(620, 0));
    if (ImGui::BeginPopupModal("Import character voice", nullptr))
    {
        if (DrawFileBrowser("dlgimport", app.manager.browseDirectory, d.importPath, sizeof(d.importPath), ".zip"))
        {
            if (auto bytes = ReadBinaryFile(d.importPath))
            {
                ImportProfileBytes(app, *bytes);
            }
            else
            {
                app.Notify("Cannot read the selected file.", ToastKind::Error);
            }
            ImGui::CloseCurrentPopup();
        }
        if (ui::SecondaryButton("Cancel"))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::Separator();
    ImGui::BeginChild("##profilelist");
    std::string open_directory;
    for (const auto &summary : d.profiles)
    {
        ImGui::PushID(summary.directory.c_str());
        const bool selected = d.profile && d.profile->directory == summary.directory;
        if (ImGui::Selectable(summary.name.c_str(), selected, 0, ImVec2(0, 34)))
        {
            open_directory = summary.directory;
        }
        ImGui::SameLine(150);
        ui::Muted(summary.presetId.c_str());
        ImGui::PopID();
    }
    if (d.profiles.empty())
    {
        ui::MutedWrapped("No character voices yet. Create one with a short recording.");
    }
    ImGui::EndChild();
    ui::EndCard();
    if (!open_directory.empty())
    {
        OpenProfile(app, open_directory);
    }
}

void DrawControls(AppContext &app)
{
    auto &s = app.dialogue.profile->settings;
    if (ImGui::CollapsingHeader("Voice", ImGuiTreeNodeFlags_DefaultOpen))
    {
        Slider(app, "Pitch", &s.pitchSemitones, -24.0f, 24.0f, "%+.1f semitones");
        Slider(app, "Speed", &s.playbackSpeed, 0.25f, 4.0f, "%.2fx", "Playback speed of the sample inside each blip.");
        Slider(app, "Blip length", &s.sampleLengthMs, 15.0f, 400.0f, "%.0f ms", "How much of the sample each letter uses.");
        Slider(app, "Sample start", &s.sampleStartMs, 0.0f, 400.0f, "%.0f ms", "Skip into the sample (e.g. past the consonant).");
        Slider(app, "Attack", &s.attackMs, 0.0f, 40.0f, "%.1f ms");
        Slider(app, "Release", &s.releaseMs, 1.0f, 200.0f, "%.0f ms");
        Slider(app, "Volume", &s.volume, 0.0f, 1.0f, "%.2f");
    }
    if (ImGui::CollapsingHeader("Retro character", ImGuiTreeNodeFlags_DefaultOpen))
    {
        SliderInt(app, "Bit depth", &s.bitDepth, 2, 16, "%d bit", "Fewer bits = crunchier, 8-bit console style.");
        SliderInt(app, "Sample rate", &s.sampleRate, 2000, 48000, "%d Hz", "Lower rates add retro aliasing.");
        Slider(app, "Distortion", &s.distortion, 0.0f, 1.0f, "%.2f");
        Slider(app, "Saturation", &s.saturation, 0.0f, 1.0f, "%.2f");
        const char *carriers[] = {"Voice only", "Square wave (chiptune)", "Triangle (soft synth)"};
        int carrier = static_cast<int>(s.carrier);
        ImGui::SetNextItemWidth(230);
        if (ImGui::Combo("Synth layer", &carrier, carriers, 3))
        {
            s.carrier = static_cast<CarrierMode>(carrier);
            MarkEdited(app);
            PlaySingleBlip(app);
        }
        if (s.carrier != CarrierMode::Voice)
        {
            Slider(app, "Synth mix", &s.carrierMix, 0.0f, 1.0f, "%.2f");
        }
    }
    if (ImGui::CollapsingHeader("Filter and modulation"))
    {
        const char *modes[] = {"Off", "Low-pass", "High-pass", "Band-pass"};
        int mode = static_cast<int>(s.filterMode);
        ImGui::SetNextItemWidth(230);
        if (ImGui::Combo("Filter", &mode, modes, 4))
        {
            s.filterMode = static_cast<FilterMode>(mode);
            MarkEdited(app);
            PlaySingleBlip(app);
        }
        if (s.filterMode != FilterMode::Off)
        {
            Slider(app, "Cutoff", &s.filterHz, 100.0f, 12000.0f, "%.0f Hz");
            Slider(app, "Resonance", &s.filterQ, 0.3f, 8.0f, "%.2f");
        }
        Slider(app, "Tremolo rate", &s.tremoloHz, 0.0f, 40.0f, "%.1f Hz");
        Slider(app, "Tremolo depth", &s.tremoloDepth, 0.0f, 1.0f, "%.2f");
        Slider(app, "Ring mod rate", &s.ringHz, 0.0f, 2000.0f, "%.0f Hz", "Metallic, robotic tone.");
        Slider(app, "Ring mod depth", &s.ringDepth, 0.0f, 1.0f, "%.2f");
    }
    if (ImGui::CollapsingHeader("Text and rhythm", ImGuiTreeNodeFlags_DefaultOpen))
    {
        Slider(app, "Text speed", &s.charactersPerSecond, 5.0f, 80.0f, "%.0f letters/s");
        SliderInt(app, "Blip every", &s.charactersPerBlip, 1, 6, "%d letters");
        Slider(app, "Comma pause", &s.commaPauseMs, 0.0f, 800.0f, "%.0f ms");
        Slider(app, "Sentence pause", &s.sentencePauseMs, 0.0f, 1500.0f, "%.0f ms");
        if (ImGui::Checkbox("Punctuation blips (! and ?)", &s.punctuationBlips))
        {
            MarkEdited(app);
        }
    }
    if (ImGui::CollapsingHeader("Variation"))
    {
        Slider(app, "Random pitch", &s.randomPitchSemitones, 0.0f, 6.0f, "+/- %.1f st");
        Slider(app, "Random volume", &s.randomVolume, 0.0f, 0.6f, "%.2f");
        Slider(app, "Pan", &s.pan, -1.0f, 1.0f, "%.2f");
        Slider(app, "Random pan", &s.randomPan, 0.0f, 1.0f, "%.2f");
        if (ImGui::Checkbox("Vowels and consonants sound different", &s.vowelConsonantVariation))
        {
            MarkEdited(app);
        }
        if (s.vowelConsonantVariation)
        {
            Slider(app, "Vowel pitch", &s.vowelPitchSemitones, -6.0f, 6.0f, "%+.1f st");
            Slider(app, "Consonant pitch", &s.consonantPitchSemitones, -6.0f, 6.0f, "%+.1f st");
        }
        if (ImGui::Checkbox("Random variation (off = same letter, same sound)", &s.randomizeVariation))
        {
            MarkEdited(app);
        }
        int seed = static_cast<int>(s.seed % 100000);
        ImGui::SetNextItemWidth(230);
        if (ImGui::InputInt("Seed", &seed))
        {
            s.seed = static_cast<uint32_t>(std::max(0, seed));
            MarkEdited(app);
        }
    }
}

void DrawExports(AppContext &app)
{
    auto &d = app.dialogue;
    DialogueProfile &profile = *d.profile;
    ui::Heading("Export");
    const std::string base = SanitizeFileName(profile.name);
    if (ui::PrimaryButton("Character voice + blips + game config (.zip)", ImVec2(-1, 0)))
    {
        app.profiles->Save(profile);
        std::string error;
        auto zip = app.profiles->Export(profile, d.variationCount, &error);
        if (zip)
        {
            SaveDownload(app, base + "_dialogue_voice.zip", *zip, "character voice");
        }
        else
        {
            app.Notify("Export failed: " + error, ToastKind::Error);
        }
    }
    ImGui::SetNextItemWidth(160);
    ImGui::SliderInt("Blip variations", &d.variationCount, 1, 32);
    if (ui::SecondaryButton("Dialogue line (.wav)", ImVec2(-1, 0)) && d.sample)
    {
        RenderPreview(app);
        SaveDownload(app, base + "_line.wav", EncodeWav(d.render->audio, WavSampleFormat::Pcm16), "dialogue line");
    }
    if (ui::SecondaryButton("Single blip (.wav)", ImVec2(-1, 0)) && d.sample)
    {
        SaveDownload(app, base + "_blip.wav", EncodeWav(RenderBlip(*d.sample, profile.settings, BlipVariation{}, kOutputRate), WavSampleFormat::Pcm16), "blip");
    }
    if (ui::SecondaryButton("Blip collection (.zip of WAVs)", ImVec2(-1, 0)) && d.sample)
    {
        const auto variations = RenderVariations(*d.sample, profile.settings, d.variationCount, kOutputRate);
        std::vector<ArchiveEntry> entries;
        std::vector<std::string> names;
        for (size_t i = 0; i < variations.size(); ++i)
        {
            char name[64];
            std::snprintf(name, sizeof(name), "blip_%02zu.wav", i + 1);
            names.push_back(name);
            entries.push_back({name, EncodeWav(variations[i], WavSampleFormat::Pcm16)});
        }
        const std::string config = BuildGameDialogueConfig(profile, names);
        entries.push_back({"game_config.json", std::vector<uint8_t>(config.begin(), config.end())});
        SaveDownload(app, base + "_blips.zip", WriteZip(entries), "blip collection");
    }
}
} // namespace

void UpdateDialogue(AppContext &app, double)
{
    auto &d = app.dialogue;
    if (d.recording)
    {
        if (!app.audio.IsRecording())
        {
            d.recording = false;
        }
        else if (DurationSeconds(app.audio.Recorded()) >= kMaxDialogueRecordSeconds || app.screen != Screen::Dialogue)
        {
            app.audio.StopRecording();
            d.recording = false;
            if (app.screen == Screen::Dialogue)
            {
                UseSample(app, app.audio.Recorded(), "recording", "", "");
            }
        }
    }
    if (d.profile && d.settingsDirty && app.time - d.lastEdit > 1.0)
    {
        d.settingsDirty = false;
        d.profile->previewText = d.text;
        app.profiles->Save(*d.profile);
        platform::Persist();
    }
}

void DrawDialogue(AppContext &app)
{
    auto &d = app.dialogue;
    if (!d.profile && d.profilesDirty && !app.settings.lastDialogueProfile.empty())
    {
        const std::string last = app.settings.lastDialogueProfile;
        app.settings.lastDialogueProfile.clear();
        std::string error;
        if (auto profile = app.profiles->Load(last, &error))
        {
            d.profile = std::move(*profile);
            app.settings.lastDialogueProfile = last;
            LoadProfileSample(app);
        }
    }
    ui::Title("Retro Dialogue Studio");
    ui::MutedWrapped("Turn a short sample of your voice into RPG-style dialogue blips. Everything is generated from your own "
                     "recording - pick a style, tweak it and hear it speak your text.");
    ImGui::Dummy(ImVec2(0, 4));
    const float height = ImGui::GetContentRegionAvail().y;
    DrawProfilesPanel(app, height);
    ImGui::SameLine(0, 16);
    ImGui::BeginChild("##dlgmain", ImVec2(0, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    const auto presets = DialoguePresets();
    if (!d.profile)
    {
        ui::BeginCard("##newprofile", ImVec2(0, 0), true);
        ui::Heading("New character voice");
        ImGui::SetNextItemWidth(320);
        ImGui::InputText("Character name", d.newName, sizeof(d.newName));
        ImGui::Spacing();
        ui::Muted("Starting style (you can change everything later):");
        const float cell = (ImGui::GetContentRegionAvail().x - 3 * ImGui::GetStyle().ItemSpacing.x) / 4.0f;
        for (int i = 0; i < static_cast<int>(presets.size()); ++i)
        {
            if (i % 4 != 0)
            {
                ImGui::SameLine();
            }
            if (ImGui::Selectable(presets[i].name.c_str(), d.newPresetIndex == i, 0, ImVec2(cell, 26)))
            {
                d.newPresetIndex = i;
            }
            ImGui::SetItemTooltip("%s", presets[i].description.c_str());
        }
        ImGui::Spacing();
        DrawSourcePicker(app);
        ui::EndCard();
        ImGui::EndChild();
        return;
    }
    DialogueProfile &profile = *d.profile;
    ui::BeginCard("##dlgheader", ImVec2(0, 0));
    ui::PushFontSize(26.0f);
    ImGui::TextUnformatted(profile.name.c_str());
    ui::PopFontSize();
    ImGui::SameLine();
    ui::Muted(profile.sourceKind == "voicebank" ? ("sample from " + profile.sourceVoicebank + " / " + profile.sourcePhoneme).c_str() : "sample recorded in the studio");
    ui::Muted("Style:");
    for (int i = 0; i < static_cast<int>(presets.size()); ++i)
    {
        if (i != 0 && i % 7 != 0)
        {
            ImGui::SameLine();
        }
        const bool active = presets[i].id == profile.settings.presetId;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? ui::Accent(0.85f) : ImGui::GetStyleColorVec4(ImGuiCol_Button));
        if (ImGui::Button(presets[i].name.c_str(), ImVec2(140, 0)))
        {
            const uint32_t seed = profile.settings.seed;
            profile.settings = presets[i].settings;
            profile.settings.seed = seed;
            MarkEdited(app);
            PlayPreview(app);
        }
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("%s", presets[i].description.c_str());
    }
    ui::EndCard();

    ImGui::Spacing();
    ui::BeginCard("##dlgpreview", ImVec2(0, 0), true);
    ImGui::SetNextItemWidth(-260);
    if (ImGui::InputTextWithHint("##text", "Type a line of dialogue", d.text, sizeof(d.text)))
    {
        MarkEdited(app);
    }
    ImGui::SameLine();
    const bool playing = d.playback && app.audio.IsPlaying(d.playback) && d.playStarted >= 0.0;
    if (ui::PrimaryButton(playing ? "Stop" : "Play dialogue", ImVec2(130, 0), d.sample.has_value()))
    {
        if (playing)
        {
            app.audio.Stop(d.playback);
        }
        else
        {
            PlayPreview(app);
        }
    }
    ImGui::SameLine();
    if (ui::SecondaryButton("Blip", ImVec2(110, 0), d.sample.has_value()))
    {
        PlaySingleBlip(app);
    }
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 box_min = ImGui::GetCursorScreenPos();
    const ImVec2 box_size(ImGui::GetContentRegionAvail().x, 96);
    draw->AddRectFilled(box_min, ImVec2(box_min.x + box_size.x, box_min.y + box_size.y), IM_COL32(8, 9, 14, 255), 6.0f);
    draw->AddRect(box_min, ImVec2(box_min.x + box_size.x, box_min.y + box_size.y), IM_COL32(235, 235, 245, 255), 6.0f, 0, 3.0f);
    std::string shown = d.text;
    if (playing && d.render)
    {
        const double t = app.audio.PlaybackSeconds(d.playback);
        size_t bytes = 0;
        for (const auto &event : d.render->events)
        {
            if (event.timeSeconds <= t)
            {
                bytes = event.byteOffset;
            }
        }
        shown = shown.substr(0, std::min(bytes, shown.size()));
    }
    ImGui::SetCursorScreenPos(ImVec2(box_min.x + 18, box_min.y + 14));
    ui::PushFontSize(24.0f);
    ImGui::PushTextWrapPos(box_min.x + box_size.x - 18 - ImGui::GetWindowPos().x);
    ImGui::TextUnformatted(shown.empty() ? " " : shown.c_str());
    ImGui::PopTextWrapPos();
    ui::PopFontSize();
    ImGui::SetCursorScreenPos(ImVec2(box_min.x, box_min.y + box_size.y + 8));
    if (!d.sample)
    {
        ImGui::TextColored(ui::KindColor(ToastKind::Warning), "The sample of this character could not be loaded. Record a new one below.");
    }
    else if (d.render)
    {
        char info[64];
        std::snprintf(info, sizeof(info), "Line length %.1f s", d.render->durationSeconds);
        ui::Muted(info);
    }
    ui::EndCard();

    ImGui::Spacing();
    const float column = (ImGui::GetContentRegionAvail().x - 16) * 0.55f;
    ImGui::BeginChild("##controls", ImVec2(column, 0), ImGuiChildFlags_AutoResizeY);
    ui::BeginCard("##dlgcontrols", ImVec2(0, 0));
    ui::Heading("Sound");
    DrawControls(app);
    ui::EndCard();
    ImGui::EndChild();
    ImGui::SameLine(0, 16);
    ImGui::BeginChild("##side", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY);
    ui::BeginCard("##dlgsample", ImVec2(0, 0));
    ui::Heading("Sample");
    if (d.sample)
    {
        ui::Waveform("##dlgwave", *d.sample, ImVec2(-1, 60), ui::AccentU32(), {{profile.settings.sampleStartMs / 1000.0f, IM_COL32(245, 190, 70, 255), "start"}},
                     {{profile.settings.sampleStartMs / 1000.0f, (profile.settings.sampleStartMs + profile.settings.sampleLengthMs * profile.settings.playbackSpeed) / 1000.0f, ui::AccentU32(0.18f)}});
        if (ui::SecondaryButton("Play sample"))
        {
            app.audio.StopAll();
            app.audio.Play(*d.sample);
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Play original"))
        {
            if (auto original = app.profiles->LoadOriginalSample(profile))
            {
                app.audio.StopAll();
                app.audio.Play(*original);
            }
        }
    }
    DrawSourcePicker(app);
    ui::EndCard();
    ImGui::Spacing();
    ui::BeginCard("##dlgpresets", ImVec2(0, 0));
    ui::Heading("Saved variations");
    ImGui::SetNextItemWidth(-110);
    ImGui::InputText("##presetname", d.presetName, sizeof(d.presetName));
    ImGui::SameLine();
    if (ui::SecondaryButton("Save", ImVec2(-1, 0), d.presetName[0] != 0))
    {
        if (app.profiles->SavePreset(profile, d.presetName))
        {
            platform::Persist();
            app.Notify("Saved variation \"" + std::string(d.presetName) + "\".", ToastKind::Success);
        }
    }
    for (const auto &name : app.profiles->ListPresets(profile))
    {
        ImGui::PushID(name.c_str());
        if (ImGui::Selectable(name.c_str()))
        {
            if (auto settings = app.profiles->LoadPreset(profile, name))
            {
                profile.settings = *settings;
                MarkEdited(app);
                PlayPreview(app);
            }
        }
        ImGui::PopID();
    }
    ui::EndCard();
    ImGui::Spacing();
    ui::BeginCard("##dlgexport", ImVec2(0, 0));
    DrawExports(app);
    ImGui::Separator();
    if (ui::SecondaryButton("Duplicate character"))
    {
        std::string error;
        app.profiles->Save(profile);
        if (auto directory = app.profiles->Duplicate(profile.directory, profile.name + " copy", &error))
        {
            platform::Persist();
            d.profilesDirty = true;
            OpenProfile(app, *directory);
        }
        else
        {
            app.Notify(error, ToastKind::Error);
        }
    }
    ImGui::SameLine();
    static bool confirm_delete = false;
    if (ui::DangerButton("Delete character"))
    {
        confirm_delete = true;
    }
    ui::EndCard();
    ImGui::EndChild();
    if (ui::ConfirmModal("Delete character voice?", "Delete \"" + profile.name + "\", its samples and saved variations permanently?", &confirm_delete))
    {
        std::string error;
        app.audio.StopAll();
        if (app.profiles->Delete(profile.directory, &error))
        {
            platform::Persist();
            d.profile.reset();
            d.sample.reset();
            d.render.reset();
            app.settings.lastDialogueProfile.clear();
            app.SaveSettings();
            d.profilesDirty = true;
        }
        else
        {
            app.Notify(error, ToastKind::Error);
        }
    }
    ImGui::EndChild();
}
} // namespace myvoice
