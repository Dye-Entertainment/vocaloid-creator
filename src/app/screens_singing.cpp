#include "app/screens.h"
#include "app/ui.h"
#include "core/file_utils.h"
#include "core/wav.h"
#include "platform/platform.h"

#include <cstdio>
#include <memory>

namespace myvoice
{
namespace
{
constexpr int kSingingRate = 48000;

void EnsureSingingCache(AppContext &app)
{
    auto &s = app.singing;
    if (s.cacheBank != app.bank->id)
    {
        s.cache.clear();
        s.cacheBank = app.bank->id;
    }
    for (const auto &[id, record] : app.bank->phonemes)
    {
        if (s.cache.count(id))
        {
            continue;
        }
        const SampleTake *take = SelectedTake(record);
        if (!take || take->processedFile.empty())
        {
            continue;
        }
        const AudioBuffer *audio = app.LoadAudio(AbsolutePath(*app.bank, take->processedFile));
        if (!audio)
        {
            continue;
        }
        SingingSample sample;
        sample.audio = *audio;
        sample.timing = take->timing;
        s.cache[id] = std::move(sample);
    }
}

void SubmitRender(AppContext &app)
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
    EnsureSingingCache(app);
    auto samples = std::make_shared<std::map<std::string, SingingSample>>(s.cache);
    const SingingSettings settings = s.settings;
    AppContext *context = &app;
    app.jobs.Submit("Rendering singing preview", [=]() -> JobQueue::Completion {
        auto render = std::make_shared<SingingRender>(RenderSinging(notes, settings, [samples](const std::string &id) -> const SingingSample *
        {
            auto it = samples->find(id);
            return it == samples->end() ? nullptr : &it->second;
        }, kSingingRate));
        return [context, render]()
        {
            auto &state = context->singing;
            state.render = std::move(*render);
            for (const auto &warning : state.render->warnings)
            {
                state.messages.push_back(warning);
            }
            context->audio.StopAll();
            state.playback = context->audio.Play(state.render->audio);
        };
    });
}
} // namespace

void DrawSinging(AppContext &app)
{
    if (!app.bank)
    {
        DrawNoVoicebank(app, "Singing Preview");
        return;
    }
    auto &s = app.singing;
    ui::Title("Singing Preview");
    ImGui::SameLine();
    ui::Pill("EXPERIMENTAL", ToastKind::Warning);
    ui::MutedWrapped("A rough preview of how your voicebank could sing. It stretches and re-pitches your spoken recordings, so "
                     "expect a robotic sound - this is not the final synthesis engine. It is useful to spot samples with bad "
                     "timing or noise. Only approved or selected takes are used.");
    ImGui::Dummy(ImVec2(0, 6));
    const float half = (ImGui::GetContentRegionAvail().x - 16) * 0.5f;
    ImGui::BeginChild("##singleft", ImVec2(half, 0), ImGuiChildFlags_AutoResizeY);
    ui::BeginCard("##lyrics", ImVec2(0, 0), true);
    ui::Heading("1. Lyrics");
    ui::MutedWrapped(("Romanised syllables from " + app.bank->phonemeSet.name + ", separated by spaces.").c_str());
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
    ImGui::EndChild();
    ImGui::SameLine(0, 16);
    ImGui::BeginChild("##singright", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY);
    ui::BeginCard("##singsettings", ImVec2(0, 0));
    ui::Heading("3. Expression");
    auto &st = s.settings;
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
    ImGui::Spacing();
    if (ui::PrimaryButton("Render and play", ImVec2(-1, 38), s.score[0] != 0 && !app.jobs.Busy()))
    {
        SubmitRender(app);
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
            const auto result = platform::OfferDownload(SanitizeFileName(app.bank->name) + "_singing_preview.wav", EncodeWav(s.render->audio, WavSampleFormat::Pcm16));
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
