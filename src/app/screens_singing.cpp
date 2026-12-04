#include "app/screens.h"
#include "app/ui.h"
#include "core/file_utils.h"
#include "core/speech.h"
#include "core/wav.h"
#include "platform/platform.h"

#include <algorithm>
#include <cstdio>
#include <memory>

// Voice Preview: an experimental "Sing" mode (lyrics + score) and "Speak" mode (a typed sentence).
namespace myvoice
{
namespace
{
constexpr int kPreviewRate = 48000;

using SampleMap = std::map<std::string, SingingSample>;

// The take the preview uses for a phoneme: the selected take, unless it was rejected or has no
// processed audio yet.
const SampleTake *UsableTake(const PhonemeRecord &record)
{
    const SampleTake *take = SelectedTake(record);
    if (!take || take->processedFile.empty() || take->approval == TakeApproval::Rejected)
    {
        return nullptr;
    }
    return take;
}

// Phoneme ids (in recording order) that have a usable take.
std::vector<std::string> RecordedPhonemes(const Voicebank &bank)
{
    std::vector<std::string> ids;
    for (const auto &entry : bank.phonemeSet.entries)
    {
        const auto it = bank.phonemes.find(entry.id);
        if (it != bank.phonemes.end() && UsableTake(it->second))
        {
            ids.push_back(entry.id);
        }
    }
    return ids;
}

void EnsureSingingCache(AppContext &app)
{
    auto &s = app.singing;
    if (s.cacheBank != app.bank->id)
    {
        s.cache.clear();
        s.cacheBank = app.bank->id;
    }
    // Drop samples whose phoneme lost its take.
    for (auto it = s.cache.begin(); it != s.cache.end();)
    {
        const auto record = app.bank->phonemes.find(it->first);
        it = record == app.bank->phonemes.end() || !UsableTake(record->second) ? s.cache.erase(it) : std::next(it);
    }
    for (const auto &[id, record] : app.bank->phonemes)
    {
        const SampleTake *take = UsableTake(record);
        if (!take)
        {
            continue;
        }
        // Reload when another take was selected, the take was re-processed or its timing edited.
        const std::string source = take->id + "|" + take->processedAt + "|" + std::to_string(take->timing.vowelStartMs) + "|" +
                                   std::to_string(take->timing.sustainStartMs) + "|" + std::to_string(take->timing.sustainEndMs);
        auto cached = s.cache.find(id);
        if (cached != s.cache.end() && cached->second.source == source)
        {
            continue;
        }
        const std::string path = AbsolutePath(*app.bank, take->processedFile);
        app.InvalidateAudio(path);
        const AudioBuffer *audio = app.LoadAudio(path);
        if (!audio || audio->samples.empty())
        {
            s.cache.erase(id);
            continue;
        }
        SingingSample sample;
        sample.audio = *audio;
        sample.timing = take->timing;
        sample.meanPitchHz = take->meanPitchHz;
        sample.source = source;
        s.cache[id] = std::move(sample);
    }
}

// Copies the cache for a background job. Pitch tracks are computed in the job (once per sample)
// so TD-PSOLA places its grains on real pitch periods.
std::shared_ptr<SampleMap> SnapshotSamples(AppContext &app)
{
    EnsureSingingCache(app);
    return std::make_shared<SampleMap>(app.singing.cache);
}

void TrackMissingPitch(SampleMap &samples)
{
    for (auto &[id, sample] : samples)
    {
        if (sample.pitch.empty() && !sample.audio.samples.empty())
        {
            sample.pitch = TrackPitch(sample.audio);
        }
    }
}

SampleProvider ProviderFor(const std::shared_ptr<SampleMap> &samples)
{
    return [samples](const std::string &id) -> const SingingSample *
    {
        auto it = samples->find(id);
        return it == samples->end() ? nullptr : &it->second;
    };
}

// Runs on the UI thread when a render finishes: keeps the pitch tracks and plays the result.
JobQueue::Completion FinishRender(AppContext *context, std::shared_ptr<SampleMap> samples, std::shared_ptr<SingingRender> render, std::string bank_id)
{
    return [context, samples, render, bank_id]()
    {
        auto &state = context->singing;
        if (state.cacheBank == bank_id)
        {
            for (auto &[id, sample] : *samples)
            {
                auto it = state.cache.find(id);
                if (it != state.cache.end() && it->second.pitch.empty())
                {
                    it->second.pitch = sample.pitch;
                }
            }
        }
        state.render = std::move(*render);
        for (const auto &warning : state.render->warnings)
        {
            state.messages.push_back(warning);
        }
        context->audio.StopAll();
        state.playback = context->audio.Play(state.render->audio);
    };
}

void SubmitSingRender(AppContext &app)
{
    auto &s = app.singing;
    std::vector<std::string> errors;
    const auto notes = ParseScore(s.score, &errors);
    s.messages = errors;
    if (notes.empty())
    {
        s.messages.push_back("The score has no notes.");
        return;
    }
    auto samples = SnapshotSamples(app);
    const SingingSettings settings = s.settings;
    AppContext *context = &app;
    const std::string bank_id = app.bank->id;
    app.jobs.Submit("Rendering singing preview", [=]() -> JobQueue::Completion {
        TrackMissingPitch(*samples);
        auto render = std::make_shared<SingingRender>(RenderSinging(notes, settings, ProviderFor(samples), kPreviewRate));
        return FinishRender(context, samples, render, bank_id);
    });
}

void SubmitSpeakRender(AppContext &app)
{
    auto &s = app.singing;
    s.messages.clear();
    const SpeechPlan plan = PlanSpeech(s.sentence, app.bank->phonemeSet, s.speech.expressiveness);
    if (!plan.unknown.empty())
    {
        std::string letters;
        for (const auto &u : plan.unknown)
        {
            if (letters.find("'" + u + "'") == std::string::npos)
            {
                letters += (letters.empty() ? "" : ", ") + ("'" + u + "'");
            }
        }
        s.messages.push_back("Not in this voicebank's sound set, skipped: " + letters);
    }
    if (plan.syllables.empty())
    {
        s.messages.push_back("Type a sentence using the syllables of this voicebank.");
        return;
    }
    auto samples = SnapshotSamples(app);
    const SpeechSettings settings = s.speech;
    AppContext *context = &app;
    const std::string bank_id = app.bank->id;
    app.jobs.Submit("Rendering speaking preview", [=]() -> JobQueue::Completion {
        TrackMissingPitch(*samples);
        std::vector<const SingingSample *> all;
        for (const auto &[id, sample] : *samples)
        {
            all.push_back(&sample);
        }
        const float base_hz = NaturalSpeakingPitch(all);
        auto render = std::make_shared<SingingRender>(RenderSpeech(plan, settings, base_hz, ProviderFor(samples), kPreviewRate));
        return FinishRender(context, samples, render, bank_id);
    });
}

// An example sentence in the language of the phoneme set.
const char *LanguageExample(const PhonemeSet &set)
{
    if (set.language == "es")
    {
        return "ola! yo me yamo maria. i tu?";
    }
    if (set.language == "en")
    {
        return "hee! doo yoo see mee? nah, noo.";
    }
    return "konnichiwa! kore wa watashi no koe. sukoshi hayai ka na?";
}

const char *LanguageLyrics(const PhonemeSet &set)
{
    if (set.language == "es")
    {
        return "la la la sa ku ra";
    }
    if (set.language == "en")
    {
        return "lah lah lee loo";
    }
    return "sa ku ra sa ku ra";
}

// True when every syllable of the text is in the set and recorded.
bool FullyRecorded(const std::string &text, const PhonemeSet &set, const std::vector<std::string> &recorded)
{
    const SpeechPlan plan = PlanSpeech(text, set, 1.0f);
    if (!plan.unknown.empty() || plan.syllables.empty())
    {
        return false;
    }
    for (const auto &syllable : plan.syllables)
    {
        if (std::find(recorded.begin(), recorded.end(), syllable.phoneme) == recorded.end())
        {
            return false;
        }
    }
    return true;
}

// The language example when the bank can say all of it, otherwise one made of recorded sounds.
std::string ExampleFor(const Voicebank &bank, bool sentence)
{
    const std::string example = sentence ? LanguageExample(bank.phonemeSet) : LanguageLyrics(bank.phonemeSet);
    const auto recorded = RecordedPhonemes(bank);
    if (recorded.empty() || FullyRecorded(example, bank.phonemeSet, recorded))
    {
        return example;
    }
    return ExampleFromPhonemes(bank.phonemeSet, recorded, sentence, sentence ? 10 : 8);
}

// Shows how many sounds are recorded and which ones can be typed.
void DrawAvailableSounds(AppContext &app)
{
    const auto recorded = RecordedPhonemes(*app.bank);
    const size_t total = app.bank->phonemeSet.entries.size();
    if (recorded.empty())
    {
        ImGui::TextColored(ui::KindColor(ToastKind::Warning), "This voicebank has no usable recordings yet, so the preview is silent.");
        if (ui::PrimaryButton("Open the Recording Studio"))
        {
            app.Navigate(Screen::Recording);
        }
        return;
    }
    char text[96];
    std::snprintf(text, sizeof(text), "%zu of %zu sounds recorded", recorded.size(), total);
    if (ImGui::TreeNode("##available", "%s - what can I type?", text))
    {
        std::string list;
        for (const auto &id : recorded)
        {
            if (const PhonemeEntry *entry = FindEntry(app.bank->phonemeSet, id))
            {
                list += (list.empty() ? "" : "  ") + TypeableSpelling(*entry, app.bank->phonemeSet);
            }
        }
        ui::MutedWrapped(list.c_str());
        ImGui::TreePop();
    }
}

void DrawModeSwitch(AppContext &app)
{
    auto &s = app.singing;
    const ImVec2 size(140, 0);
    auto mode_button = [&](const char *label, PreviewMode mode)
    {
        const bool active = s.mode == mode;
        const bool clicked = active ? ui::PrimaryButton(label, size) : ui::SecondaryButton(label, size);
        if (clicked && !active)
        {
            s.mode = mode;
            s.messages.clear();
            s.render.reset();
            app.audio.StopAll();
        }
    };
    mode_button("Sing", PreviewMode::Sing);
    ImGui::SameLine();
    mode_button("Speak", PreviewMode::Speak);
}

void DrawSingInputs(AppContext &app)
{
    auto &s = app.singing;
    if (s.lyricsSeededFor != app.bank->id) // first visit, or another bank
    {
        std::snprintf(s.lyrics, sizeof(s.lyrics), "%s", ExampleFor(*app.bank, false).c_str());
        s.lyricsSeededFor = app.bank->id;
        s.scoreSeeded = false;
    }
    ui::BeginCard("##lyrics", ImVec2(0, 0), true);
    ui::Heading("1. Lyrics");
    ui::MutedWrapped(("Romanised syllables from " + app.bank->phonemeSet.name + ", separated by spaces.").c_str());
    DrawAvailableSounds(app);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputText("##lyrics", s.lyrics, sizeof(s.lyrics));
    ImGui::SetNextItemWidth(160);
    ImGui::SliderInt("Starting note", &s.baseNote, 48, 76, MidiToNoteName(s.baseNote).c_str());
    if (ui::PrimaryButton("Make a melody", ImVec2(-1, 0)) || !s.scoreSeeded)
    {
        s.scoreSeeded = true;
        std::vector<std::string> unknown;
        const auto phonemes = LyricsToPhonemes(s.lyrics, app.bank->phonemeSet, &unknown);
        s.messages.clear();
        for (const auto &u : unknown)
        {
            s.messages.push_back("\"" + u + "\" is not in this voicebank's sound set and was skipped.");
        }
        const std::string score = FormatScore(AutoMelody(phonemes, s.baseNote));
        std::snprintf(s.score, sizeof(s.score), "%s", score.c_str());
    }
    ui::EndCard();
    ImGui::Spacing();
    ui::BeginCard("##score", ImVec2(0, 0));
    ui::Heading("2. Score");
    ui::Muted("One note per line: lyric note beats   e.g.  ka C4 1   or  - 0 0.5 for a rest");
    ImGui::InputTextMultiline("##scoretext", s.score, sizeof(s.score), ImVec2(-1, 220));
    ui::EndCard();
}

void DrawSpeakInputs(AppContext &app)
{
    auto &s = app.singing;
    if (s.sentenceSeededFor != app.bank->id) // first visit, or another bank
    {
        std::snprintf(s.sentence, sizeof(s.sentence), "%s", ExampleFor(*app.bank, true).c_str());
        s.sentenceSeededFor = app.bank->id;
    }
    ui::BeginCard("##sentence", ImVec2(0, 0), true);
    ui::Heading("1. What should it say?");
    ui::MutedWrapped(("Type a sentence in romanised syllables from " + app.bank->phonemeSet.name +
                      " (e.g. konnichiwa). Words can be written normally; punctuation adds pauses, "
                      "'?' makes it a question and '!' sounds excited.")
                         .c_str());
    DrawAvailableSounds(app);
    ImGui::InputTextMultiline("##sentencetext", s.sentence, sizeof(s.sentence), ImVec2(-1, 120));
    if (ui::SecondaryButton("Example sentence"))
    {
        std::snprintf(s.sentence, sizeof(s.sentence), "%s", ExampleFor(*app.bank, true).c_str());
    }
    ImGui::SameLine();
    if (ui::SecondaryButton("Clear"))
    {
        s.sentence[0] = 0;
    }
    ui::EndCard();
    ImGui::Spacing();
    ui::BeginCard("##speakhow", ImVec2(0, 0));
    ui::Heading("How it speaks");
    ui::MutedWrapped("Each syllable uses your recording at a natural speaking length and your own speaking pitch. "
                     "The pitch drifts down over a phrase, statements fall at the end, questions rise. Doubled "
                     "consonants (kitte) add a short stop. Syllables that are not recorded yet are skipped.");
    ui::EndCard();
}

void DrawSingSettings(AppContext &app)
{
    auto &st = app.singing.settings;
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Tempo", &st.tempoBpm, 50.0f, 200.0f, "%.0f BPM");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderInt("Transpose", &st.transpose, -12, 12, "%+d semitones");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Vibrato depth", &st.vibratoDepthCents, 0.0f, 100.0f, "%.0f cents");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Vibrato rate", &st.vibratoRateHz, 3.0f, 8.0f, "%.1f Hz");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Vibrato delay", &st.vibratoDelayMs, 0.0f, 800.0f, "%.0f ms");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Portamento", &st.portamentoMs, 0.0f, 200.0f, "%.0f ms");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Crossfade", &st.crossfadeMs, 5.0f, 120.0f, "%.0f ms");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Volume", &st.volume, 0.0f, 1.0f, "%.2f");
}

void DrawSpeakSettings(AppContext &app)
{
    auto &st = app.singing.speech;
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Speed", &st.speed, 0.5f, 2.0f, "%.2fx");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Pitch", &st.pitchSemitones, -12.0f, 12.0f, "%+.0f semitones");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Expressiveness", &st.expressiveness, 0.0f, 2.0f, st.expressiveness < 0.05f ? "monotone" : "%.2f");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Pauses", &st.pauseScale, 0.0f, 2.5f, "%.2fx");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Crossfade", &st.crossfadeMs, 5.0f, 60.0f, "%.0f ms");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Volume", &st.volume, 0.0f, 1.0f, "%.2f");
    if (ui::SecondaryButton("Reset"))
    {
        st = SpeechSettings{};
    }
}
} // namespace

void DrawSinging(AppContext &app)
{
    if (!app.bank)
    {
        DrawNoVoicebank(app, "Voice Preview");
        return;
    }
    auto &s = app.singing;
    const bool speak = s.mode == PreviewMode::Speak;
    ui::Title("Voice Preview");
    ImGui::SameLine();
    ui::Pill("EXPERIMENTAL", ToastKind::Warning);
    ui::MutedWrapped("A rough preview of how your voicebank could sing or speak. It joins, stretches and re-pitches your "
                     "recordings, so expect a robotic sound - this is not the final synthesis engine. It is useful to spot "
                     "samples with bad timing or noise. Only approved or selected takes are used.");
    ImGui::Dummy(ImVec2(0, 4));
    DrawModeSwitch(app);
    ImGui::Dummy(ImVec2(0, 6));
    const float half = (ImGui::GetContentRegionAvail().x - 16) * 0.5f;
    ImGui::BeginChild("##singleft", ImVec2(half, 0), ImGuiChildFlags_AutoResizeY);
    if (speak)
    {
        DrawSpeakInputs(app);
    }
    else
    {
        DrawSingInputs(app);
    }
    ImGui::EndChild();
    ImGui::SameLine(0, 16);
    ImGui::BeginChild("##singright", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY);
    ui::BeginCard("##singsettings", ImVec2(0, 0));
    ui::Heading(speak ? "2. Voice" : "3. Expression");
    if (speak)
    {
        DrawSpeakSettings(app);
    }
    else
    {
        DrawSingSettings(app);
    }
    ImGui::Spacing();
    const bool has_input = speak ? s.sentence[0] != 0 : s.score[0] != 0;
    if (ui::PrimaryButton(speak ? "Speak" : "Render and play", ImVec2(-1, 38), has_input && !app.jobs.Busy()))
    {
        if (speak)
        {
            SubmitSpeakRender(app);
        }
        else
        {
            SubmitSingRender(app);
        }
    }
    if (s.render)
    {
        const bool playing = s.playback && app.audio.IsPlaying(s.playback);
        const float playhead = playing ? static_cast<float>(app.audio.PlaybackSeconds(s.playback)) : -1.0f;
        std::vector<ui::WaveformMarker> markers;
        for (float start : s.render->noteStartSeconds)
        {
            markers.push_back({start, IM_COL32(255, 255, 255, 60), nullptr});
        }
        ui::Waveform("##singwave", s.render->audio, ImVec2(-1, 90), ui::AccentU32(), markers, {}, playhead);
        if (ui::SecondaryButton(playing ? "Stop" : "Play again"))
        {
            if (playing)
            {
                app.audio.Stop(s.playback);
            }
            else
            {
                app.audio.StopAll();
                s.playback = app.audio.Play(s.render->audio);
            }
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Save as WAV"))
        {
            const std::string suffix = speak ? "_speaking_preview.wav" : "_singing_preview.wav";
            const auto result = platform::OfferDownload(SanitizeFileName(app.bank->name) + suffix, EncodeWav(s.render->audio, WavSampleFormat::Pcm16));
            if (result.ok)
            {
                app.Notify("Saved " + result.location, ToastKind::Success);
            }
            else
            {
                app.Notify(result.error, ToastKind::Error);
            }
        }
    }
    for (const auto &message : s.messages)
    {
        ImGui::TextColored(ui::KindColor(ToastKind::Warning), "%s", message.c_str());
    }
    ui::EndCard();
    ImGui::EndChild();
}
} // namespace myvoice
