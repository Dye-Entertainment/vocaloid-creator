#include "app/screens.h"
#include "app/ui.h"
#include "core/dsp.h"
#include "platform/platform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace myvoice
{
namespace
{
const PhonemeEntry *CurrentEntry(AppContext &app)
{
    if (!app.bank || app.bank->phonemeSet.entries.empty())
    {
        return nullptr;
    }
    auto &r = app.recording;
    r.entryIndex = std::clamp(r.entryIndex, 0, static_cast<int>(app.bank->phonemeSet.entries.size()) - 1);
    return &app.bank->phonemeSet.entries[r.entryIndex];
}

void SetPhase(RecordingState &r, RecordPhase phase)
{
    r.phase = phase;
    r.phaseTime = 0.0;
}

void SetMessage(RecordingState &r, const std::string &text, ToastKind kind)
{
    r.message = text;
    r.messageKind = kind;
}

void Arm(AppContext &app)
{
    auto &r = app.recording;
    app.EnsureInput();
    app.audio.StopAll();
    r.prepared.reset();
    r.vad.Reset();
    r.vadActive = false;
    r.voiceSeenAt = -1.0;
    r.silenceSince = -1.0;
    r.rearmAt = -1.0;
    if (app.settings.autoRecordMode)
    {
        SetPhase(r, RecordPhase::WaitingForVoice);
        SetMessage(r, "Listening - start speaking whenever you are ready.", ToastKind::Info);
    }
    else if (app.settings.countdownSeconds > 0.0f)
    {
        SetPhase(r, RecordPhase::Countdown);
        SetMessage(r, "Get ready...", ToastKind::Info);
    }
    else
    {
        app.audio.StartRecording(false);
        SetPhase(r, RecordPhase::Recording);
        SetMessage(r, "Recording - say the sound now.", ToastKind::Info);
    }
}

void GoTo(AppContext &app, int index)
{
    auto &r = app.recording;
    if (app.audio.IsRecording())
    {
        app.audio.StopRecording();
    }
    r.entryIndex = index;
    r.rearmAt = -1.0;
    r.prepared.reset();
    SetPhase(r, RecordPhase::Idle);
    SetMessage(r, "", ToastKind::Info);
}

void Accept(AppContext &app, bool manual, const std::string &note = {});

// Saves a good take without waiting for the user; otherwise explains why it needs a decision
// (and retries by itself in hands-free mode when the take was unusable).
void HandleFinishedTake(AppContext &app)
{
    auto &r = app.recording;
    const QualityReport &report = r.prepared->processing.after;
    if (!app.settings.autoSaveTakes)
    {
        SetMessage(r, SummarizeReport(report), report.verdict == Verdict::Accepted ? ToastKind::Success : report.verdict == Verdict::NeedsReview ? ToastKind::Warning : ToastKind::Error);
        return;
    }
    AutoSavePolicy policy;
    policy.minQualityPercent = app.settings.autoSaveMinQuality;
    policy.minPronunciationPercent = app.settings.autoSaveMinPronunciation;
    const AutoSaveDecision decision = DecideAutoSave(report, policy);
    if (decision.save)
    {
        Accept(app, false, decision.reason);
        return;
    }
    if (report.verdict == Verdict::Rejected && app.settings.autoRecordMode)
    {
        SetMessage(r, decision.reason + " Listening again in a moment - or press Keep anyway.", ToastKind::Error);
        r.rearmAt = app.time + 2.5;
        return;
    }
    const std::string next_step = report.verdict == Verdict::Rejected ? " Retry, or press Keep anyway if it sounds right." : " Listen back, then accept or retry.";
    SetMessage(r, decision.reason + next_step, report.verdict == Verdict::Rejected ? ToastKind::Error : ToastKind::Warning);
}

void FinishTake(AppContext &app)
{
    auto &r = app.recording;
    app.audio.StopRecording();
    AudioBuffer raw = app.audio.Recorded();
    if (DurationSeconds(raw) < 0.2)
    {
        SetPhase(r, RecordPhase::Idle);
        SetMessage(r, "That was too short to use. Press Record and try again.", ToastKind::Warning);
        return;
    }
    const PhonemeEntry *entry = CurrentEntry(app);
    if (!entry)
    {
        return;
    }
    SetPhase(r, RecordPhase::Processing);
    SetMessage(r, "Analysing and cleaning your take...", ToastKind::Info);
    const PhonemeEntry entry_copy = *entry;
    const PhonemeSet set_copy = app.bank->phonemeSet;
    const ProcessingSettings settings = app.bank->processing;
    const int rate = app.bank->sampleRate;
    const std::string bank_id = app.bank->id;
    AppContext *context = &app;
    app.jobs.Submit("Analysing and cleaning " + entry->display, [=, raw = std::move(raw)]() -> JobQueue::Completion {
        auto prepared = std::make_shared<PreparedTake>(PrepareTake(raw, entry_copy, set_copy, settings, rate));
        return [context, prepared, bank_id]()
        {
            auto &state = context->recording;
            if (!context->bank || context->bank->id != bank_id || state.phase != RecordPhase::Processing)
            {
                return;
            }
            state.prepared = std::move(*prepared);
            SetPhase(state, RecordPhase::Review);
            HandleFinishedTake(*context);
        };
    });
}

void Accept(AppContext &app, bool manual, const std::string &note)
{
    auto &r = app.recording;
    r.rearmAt = -1.0;
    if (!r.prepared || !app.bank)
    {
        return;
    }
    const std::string phoneme = r.prepared->phonemeId;
    const CommitResult commit = CommitTake(*app.bank, *r.prepared, app.audio.InputName());
    if (!commit.ok)
    {
        app.Notify("Could not save the take: " + commit.error, ToastKind::Error);
        return;
    }
    if (manual || r.prepared->processing.after.verdict != Verdict::Accepted)
    {
        ApproveTake(*app.bank, phoneme, commit.takeId, true);
    }
    app.SaveBank();
    app.singing.cache.erase(phoneme);
    r.prepared.reset();
    const int next = NextIncompleteIndex(*app.bank, r.entryIndex + 1);
    if (next < 0)
    {
        SetPhase(r, RecordPhase::Idle);
        SetMessage(r, "Every sound is recorded and approved. Your voicebank is complete!", ToastKind::Success);
        app.Notify("Voicebank complete! Try the Voice Preview or export it.", ToastKind::Success);
        return;
    }
    if (app.settings.autoAdvance)
    {
        r.entryIndex = next;
    }
    SetPhase(r, RecordPhase::Idle);
    const std::string accepted = note.empty() ? "Recording accepted." : note;
    SetMessage(r, accepted + (app.settings.autoAdvance ? " Next sound:" : ""), ToastKind::Success);
    if (app.settings.autoRecordMode && app.settings.autoAdvance)
    {
        r.rearmAt = app.time + 1.2;
    }
}

void Retry(AppContext &app)
{
    app.recording.prepared.reset();
    if (app.settings.autoRecordMode)
    {
        Arm(app);
    }
    else
    {
        SetPhase(app.recording, RecordPhase::Idle);
        SetMessage(app.recording, "Let's try that again. Press Record when ready.", ToastKind::Info);
    }
}

const char *StatusLabel(PhonemeStatus status)
{
    switch (status)
    {
    case PhonemeStatus::Approved:
        return "Approved";
    case PhonemeStatus::NeedsReview:
        return "Needs review";
    case PhonemeStatus::Missing:
        return "Not recorded";
    }
    return "";
}

ImU32 StatusColor(PhonemeStatus status)
{
    switch (status)
    {
    case PhonemeStatus::Approved:
        return IM_COL32(70, 205, 140, 255);
    case PhonemeStatus::NeedsReview:
        return IM_COL32(245, 190, 70, 255);
    case PhonemeStatus::Missing:
        return IM_COL32(90, 92, 108, 255);
    }
    return 0;
}

void DrawSoundList(AppContext &app, float height)
{
    auto &r = app.recording;
    ui::BeginCard("##soundlist", ImVec2(0, height));
    ui::Heading("All sounds");
    ui::Muted("Click any sound to (re)record it.");
    ImGui::Separator();
    std::string group;
    ImGui::BeginChild("##soundscroll", ImVec2(0, 0), ImGuiChildFlags_None);
    const auto &entries = app.bank->phonemeSet.entries;
    const float cell = 64.0f;
    const int per_row = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + 6) / (cell + 6)));
    int in_row = 0;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const auto &entry = entries[i];
        if (entry.group != group)
        {
            group = entry.group;
            in_row = 0;
            ImGui::Dummy(ImVec2(0, 2));
            ui::Muted(group.c_str());
        }
        if (in_row > 0)
        {
            ImGui::SameLine(0, 6);
        }
        const PhonemeStatus status = StatusOf(*app.bank, entry.id);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::InvisibleButton("##sound", ImVec2(cell, 34)))
        {
            GoTo(app, static_cast<int>(i));
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetItemTooltip("%s - %s", entry.display.c_str(), StatusLabel(status));
        }
        ImGui::PopID();
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const bool current = static_cast<int>(i) == r.entryIndex;
        draw->AddRectFilled(p, ImVec2(p.x + cell, p.y + 34), current ? ui::AccentU32(0.35f) : IM_COL32(32, 34, 43, 255), 8.0f);
        if (current)
        {
            draw->AddRect(p, ImVec2(p.x + cell, p.y + 34), ui::AccentU32(), 8.0f, 0, 1.5f);
        }
        draw->AddCircleFilled(ImVec2(p.x + 10, p.y + 17), 4.0f, StatusColor(status));
        const ImVec2 ts = ImGui::CalcTextSize(entry.display.c_str());
        draw->AddText(ImVec2(p.x + 18 + (cell - 18 - ts.x) * 0.5f, p.y + 17 - ts.y * 0.5f), IM_COL32(235, 236, 245, 255), entry.display.c_str());
        if (++in_row >= per_row)
        {
            in_row = 0;
        }
    }
    ImGui::EndChild();
    ui::EndCard();
}

void DrawReview(AppContext &app)
{
    auto &r = app.recording;
    if (!r.prepared)
    {
        return;
    }
    const auto &result = r.prepared->processing;
    const QualityReport &report = result.after;
    ImGui::Spacing();
    ui::ScoreBadge(report.score, report.verdict);
    ImGui::SameLine();
    if (report.pronunciation.evaluated)
    {
        char text[64];
        std::snprintf(text, sizeof(text), "Pronunciation %d%%", static_cast<int>(std::lround(report.pronunciation.confidence * 100)));
        ui::Pill(text, report.pronunciation.confidence >= 0.6f ? ToastKind::Success : report.pronunciation.confidence >= 0.4f ? ToastKind::Warning : ToastKind::Error);
        ImGui::SameLine();
    }
    char stats[160];
    std::snprintf(stats, sizeof(stats), "%.2f s   peak %.1f dB   noise %.0f dB   pitch %.0f Hz", DurationSeconds(result.audio), result.before.peakDb, result.before.noiseFloorDb, report.meanPitchHz);
    ui::Muted(stats);

    const bool processed = r.showProcessed;
    const AudioBuffer &shown = processed ? result.audio : r.prepared->raw;
    const float playhead = r.playback && app.audio.IsPlaying(r.playback) && r.playbackProcessed == processed ? static_cast<float>(app.audio.PlaybackSeconds(r.playback)) : -1.0f;
    std::vector<ui::WaveformRegion> regions;
    std::vector<ui::WaveformMarker> markers;
    if (processed)
    {
        const SampleTiming &t = result.timing;
        regions.push_back({t.offsetMs / 1000.0f, t.vowelStartMs / 1000.0f, IM_COL32(245, 190, 70, 40)});
        regions.push_back({t.sustainStartMs / 1000.0f, t.sustainEndMs / 1000.0f, ui::AccentU32(0.18f)});
        markers.push_back({t.vowelStartMs / 1000.0f, IM_COL32(245, 190, 70, 200), "vowel"});
    }
    ui::Waveform("##review", shown, ImVec2(-1, 110), processed ? ui::AccentU32() : IM_COL32(150, 160, 185, 255), markers, regions, playhead);
    if (ImGui::RadioButton("Processed", r.showProcessed))
    {
        r.showProcessed = true;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Raw (original)", !r.showProcessed))
    {
        r.showProcessed = false;
    }
    ImGui::SameLine(0, 24);
    if (ui::SecondaryButton("Play processed") || (ImGui::IsKeyPressed(ImGuiKey_P) && !ImGui::GetIO().WantTextInput))
    {
        app.audio.StopAll();
        r.playback = app.audio.Play(result.audio);
        r.playbackProcessed = true;
        r.showProcessed = true;
    }
    ImGui::SameLine();
    if (ui::SecondaryButton("Play raw"))
    {
        app.audio.StopAll();
        r.playback = app.audio.Play(r.prepared->raw);
        r.playbackProcessed = false;
        r.showProcessed = false;
    }

    for (const auto &issue : report.issues)
    {
        const ToastKind kind = issue.severity == IssueSeverity::Error ? ToastKind::Error : issue.severity == IssueSeverity::Warning ? ToastKind::Warning : ToastKind::Info;
        ImGui::PushStyleColor(ImGuiCol_Text, ui::KindColor(kind));
        ImGui::Bullet();
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextWrapped("%s", issue.message.c_str());
    }
    if (report.pronunciation.evaluated && ImGui::TreeNode("Why this pronunciation score?"))
    {
        ImGui::TextWrapped("%s", report.pronunciation.explanation.c_str());
        ImGui::TreePop();
    }
    if (ImGui::TreeNode("What the automatic cleanup did"))
    {
        for (const auto &step : result.steps)
        {
            ImGui::BulletText("%s", step.c_str());
        }
        ImGui::TreePop();
    }
    ImGui::Spacing();
    const bool typing = ImGui::GetIO().WantTextInput;
    if (report.verdict == Verdict::Rejected)
    {
        if (ui::PrimaryButton("Retry", ImVec2(150, 40)) || (!typing && ImGui::IsKeyPressed(ImGuiKey_R)))
        {
            Retry(app);
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Keep anyway", ImVec2(150, 40)))
        {
            Accept(app, true);
        }
        ImGui::SetItemTooltip("Save this take and approve it manually. Use this when you listened and it sounds right.");
    }
    else
    {
        if (ui::PrimaryButton(report.verdict == Verdict::Accepted ? "Accept" : "Sounds right - accept", ImVec2(200, 40)) || (!typing && ImGui::IsKeyPressed(ImGuiKey_Enter)))
        {
            Accept(app, report.verdict != Verdict::Accepted);
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Retry", ImVec2(120, 40)) || (!typing && ImGui::IsKeyPressed(ImGuiKey_R)))
        {
            Retry(app);
        }
    }
}
} // namespace

void UpdateRecording(AppContext &app, double delta_seconds)
{
    auto &r = app.recording;
    r.phaseTime += delta_seconds;
    if (!app.audio.inputListener)
    {
        app.audio.inputListener = [&app](const float *samples, size_t count, int rate)
        {
            app.recording.vadActive = app.recording.vad.Process(samples, count, rate);
        };
    }
    if (!app.bank)
    {
        return;
    }
    switch (r.phase)
    {
    case RecordPhase::Idle:
    case RecordPhase::Review:
        if (r.rearmAt > 0.0 && app.time >= r.rearmAt && app.screen == Screen::Recording)
        {
            r.rearmAt = -1.0;
            Arm(app);
        }
        break;
    case RecordPhase::Countdown:
        if (r.phaseTime >= app.settings.countdownSeconds)
        {
            app.audio.StartRecording(false);
            SetPhase(r, RecordPhase::Recording);
            SetMessage(r, "Recording - say the sound now.", ToastKind::Info);
        }
        break;
    case RecordPhase::WaitingForVoice:
        if (r.vadActive)
        {
            app.audio.StartRecording(true);
            r.voiceSeenAt = app.time;
            SetPhase(r, RecordPhase::Recording);
            SetMessage(r, "Recording - keep going...", ToastKind::Info);
        }
        else if (r.phaseTime > 20.0)
        {
            SetPhase(r, RecordPhase::Idle);
            SetMessage(r, "No voice was heard. Check the microphone level and press Record to try again.", ToastKind::Warning);
        }
        break;
    case RecordPhase::Recording:
    {
        const double length = DurationSeconds(app.audio.Recorded());
        if (r.vadActive)
        {
            if (r.voiceSeenAt < 0.0)
            {
                r.voiceSeenAt = app.time;
            }
            r.silenceSince = -1.0;
        }
        else if (r.voiceSeenAt >= 0.0 && r.silenceSince < 0.0)
        {
            r.silenceSince = app.time;
        }
        const bool spoke_long_enough = r.voiceSeenAt >= 0.0 && (r.silenceSince > 0.0 ? r.silenceSince : app.time) - r.voiceSeenAt > 0.25;
        const double stop_after = app.settings.autoRecordMode ? 0.6 : 1.2;
        if (spoke_long_enough && r.silenceSince > 0.0 && app.time - r.silenceSince > stop_after)
        {
            FinishTake(app);
        }
        else if (length >= app.settings.maxRecordSeconds)
        {
            FinishTake(app);
        }
        if (app.audio.InputLost())
        {
            app.audio.StopRecording();
            SetPhase(r, RecordPhase::Idle);
            SetMessage(r, "The microphone was disconnected. Reconnect it and press Record again.", ToastKind::Error);
        }
        break;
    }
    case RecordPhase::Processing:
        break;
    }
}

void DrawNoVoicebank(AppContext &app, const char *what)
{
    ui::Title(what);
    ImGui::Dummy(ImVec2(0, 8));
    ui::BeginCard("##novb", ImVec2(560, 0));
    ui::Heading("No voicebank is open");
    ui::MutedWrapped("Create a new voicebank or open an existing one first.");
    if (ui::PrimaryButton("Create new voicebank", ImVec2(220, 36)))
    {
        app.wizard = WizardState{};
        app.Navigate(Screen::Wizard);
    }
    ImGui::SameLine();
    if (ui::SecondaryButton("Open voicebank", ImVec2(180, 36)))
    {
        app.manager.dirty = true;
        app.Navigate(Screen::Manager);
    }
    ui::EndCard();
}

void DrawRecording(AppContext &app)
{
    if (!app.bank)
    {
        DrawNoVoicebank(app, "Recording Studio");
        return;
    }
    auto &r = app.recording;
    app.EnsureInput();
    const PhonemeEntry *entry = CurrentEntry(app);
    if (!entry)
    {
        ui::Title("Recording Studio");
        ui::Muted("This voicebank's recording list is empty.");
        return;
    }
    const Completion completion = ComputeCompletion(*app.bank);
    const bool typing = ImGui::GetIO().WantTextInput;

    ui::Title("Recording Studio");
    {
        char text[160];
        std::snprintf(text, sizeof(text), "%s   -   %d of %d sounds approved   -   %d to review", app.bank->name.c_str(), completion.approved, completion.total, completion.needsReview);
        ui::Muted(text);
        ui::Progress(completion.Fraction(), ImVec2(-1, 8));
    }
    ImGui::Dummy(ImVec2(0, 6));

    const float avail_x = ImGui::GetContentRegionAvail().x;
    const float list_width = std::clamp(avail_x * 0.30f, 260.0f, 420.0f);
    const float main_width = avail_x - list_width - 16;
    const float height = ImGui::GetContentRegionAvail().y;

    ImGui::BeginChild("##recmain", ImVec2(main_width, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    {
        const PhonemeStatus status = StatusOf(*app.bank, entry->id);
        ui::BeginCard("##prompt", ImVec2(0, 0), r.phase == RecordPhase::Recording || r.phase == RecordPhase::WaitingForVoice);
        char counter[96];
        std::snprintf(counter, sizeof(counter), "Sound %d of %zu  -  %s", r.entryIndex + 1, app.bank->phonemeSet.entries.size(), entry->group.c_str());
        ui::Muted(counter);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 120);
        ui::Pill(StatusLabel(status), status == PhonemeStatus::Approved ? ToastKind::Success : status == PhonemeStatus::NeedsReview ? ToastKind::Warning : ToastKind::Info);
        ui::PushFontSize(96.0f);
        const float text_width = ImGui::CalcTextSize(entry->display.c_str()).x;
        ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - text_width) * 0.5f + ImGui::GetStyle().WindowPadding.x);
        ImGui::TextColored(ImVec4(1, 1, 1, 1), "%s", entry->display.c_str());
        ui::PopFontSize();
        if (app.settings.showPronunciationTips)
        {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(entry->guide.c_str());
            ImGui::PopTextWrapPos();
            if (!entry->example.empty())
            {
                ui::Muted(("Sounds like: " + entry->example).c_str());
            }
            ui::Muted(entry->kind == PhonemeKind::Vowel || entry->kind == PhonemeKind::ConsonantVowel ? "Say it at a relaxed, steady pitch and hold the vowel for about one second." : "Hold the sound for about one second.");
        }
        ImGui::Spacing();
        if (ui::SecondaryButton("< Previous") || (!typing && ImGui::IsKeyPressed(ImGuiKey_LeftArrow)))
        {
            GoTo(app, std::max(0, r.entryIndex - 1));
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Next >") || (!typing && ImGui::IsKeyPressed(ImGuiKey_RightArrow)))
        {
            GoTo(app, std::min(static_cast<int>(app.bank->phonemeSet.entries.size()) - 1, r.entryIndex + 1));
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Next unfinished"))
        {
            const int next = NextIncompleteIndex(*app.bank, r.entryIndex + 1);
            if (next >= 0)
            {
                GoTo(app, next);
            }
        }
        if (const SampleTake *existing = SelectedTake(*app.bank, entry->id))
        {
            ImGui::SameLine();
            if (ui::SecondaryButton("Play saved take"))
            {
                if (const AudioBuffer *audio = app.LoadAudio(AbsolutePath(*app.bank, existing->processedFile)))
                {
                    app.audio.StopAll();
                    app.audio.Play(*audio);
                }
            }
        }
        ui::EndCard();

        ImGui::Dummy(ImVec2(0, 4));
        ui::BeginCard("##controls", ImVec2(0, 0));
        const bool recording = r.phase == RecordPhase::Recording;
        const bool armed = r.phase == RecordPhase::WaitingForVoice || r.phase == RecordPhase::Countdown;
        const float radius = 38.0f;
        ImGui::BeginGroup();
        if (ui::RecordButton("##record", radius, recording, armed) || (!typing && ImGui::IsKeyPressed(ImGuiKey_Space)))
        {
            if (recording)
            {
                FinishTake(app);
            }
            else if (armed)
            {
                SetPhase(r, RecordPhase::Idle);
                SetMessage(r, "Stopped listening.", ToastKind::Info);
            }
            else if (r.phase != RecordPhase::Processing)
            {
                if (app.audio.InputLost())
                {
                    app.audio.OpenInput(app.settings.inputDevice);
                }
                Arm(app);
            }
        }
        ImGui::EndGroup();
        ImGui::SameLine(0, 20);
        ImGui::BeginGroup();
        {
            const char *headline = "Press the red button (or Space) and say the sound";
            if (r.phase == RecordPhase::Recording)
            {
                headline = "Recording...";
            }
            else if (r.phase == RecordPhase::WaitingForVoice)
            {
                headline = "Listening for your voice...";
            }
            else if (r.phase == RecordPhase::Countdown)
            {
                headline = "Get ready...";
            }
            else if (r.phase == RecordPhase::Processing)
            {
                headline = "Checking your take...";
            }
            else if (r.phase == RecordPhase::Review)
            {
                headline = "Listen and decide";
            }
            else if (app.settings.autoRecordMode)
            {
                headline = "Press the button (or Space) to start hands-free recording";
            }
            ui::Heading(headline);
            if (r.phase == RecordPhase::Recording)
            {
                char text[64];
                std::snprintf(text, sizeof(text), "%.1f s  (stops automatically after you finish)", DurationSeconds(app.audio.Recorded()));
                ImGui::TextColored(ui::KindColor(ToastKind::Error), "%s", text);
            }
            else if (r.phase == RecordPhase::Countdown)
            {
                ImGui::Text("%.0f", std::ceil(app.settings.countdownSeconds - r.phaseTime));
            }
            else if (!r.message.empty())
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ui::KindColor(r.messageKind));
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextUnformatted(r.message.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
            }
            if (ImGui::Checkbox("Hands-free", &app.settings.autoRecordMode))
            {
                app.SaveSettings();
            }
            ImGui::SetItemTooltip("Recording starts when you speak and stops when you finish. With auto-save, good takes are saved and "
                                  "the next sound starts by itself; unusable takes are retried.");
            ImGui::SameLine();
            if (ImGui::Checkbox("Auto-advance", &app.settings.autoAdvance))
            {
                app.SaveSettings();
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Auto-save good takes", &app.settings.autoSaveTakes))
            {
                app.SaveSettings();
            }
            ImGui::SetItemTooltip("Takes that reach the quality and pronunciation thresholds are saved without pressing Accept. "
                                  "Anything below them waits for you to listen and decide.");
            if (app.settings.autoSaveTakes)
            {
                ImGui::SetNextItemWidth(170);
                ImGui::SliderInt("Min. quality", &app.settings.autoSaveMinQuality, 50, 100, "%d%%");
                if (ImGui::IsItemDeactivatedAfterEdit())
                {
                    app.SaveSettings();
                }
                ImGui::SameLine(0, 16);
                ImGui::SetNextItemWidth(170);
                ImGui::SliderInt("Min. pronunciation", &app.settings.autoSaveMinPronunciation, 0, 100, "%d%%");
                if (ImGui::IsItemDeactivatedAfterEdit())
                {
                    app.SaveSettings();
                }
            }
        }
        ImGui::EndGroup();

        ImGui::Spacing();
        ui::Scope("##livescope", app.audio.ScopeMin(), app.audio.ScopeMax(), ImVec2(-1, 84), recording ? IM_COL32(240, 80, 100, 255) : ui::AccentU32());
        ui::LevelMeter("##meter", app.audio.InputPeakDb(), app.audio.InputRmsDb(), app.audio.InputClipping(), ImVec2(-1, 14));
        {
            const char *mic_state;
            ToastKind kind = ToastKind::Success;
            if (app.audio.InputLost())
            {
                mic_state = "Microphone disconnected - reconnect it or choose another one in Settings.";
                kind = ToastKind::Error;
            }
            else if (!app.audio.InputEverReceived())
            {
                mic_state = platform::IsWeb() ? "Waiting for microphone permission. Click 'Allow' in your browser." : "Waiting for the microphone...";
                kind = ToastKind::Warning;
            }
            else if (app.audio.InputStalled())
            {
                mic_state = "No audio is arriving from the microphone.";
                kind = ToastKind::Error;
            }
            else if (app.audio.InputClipping())
            {
                mic_state = "Too loud! Move back or lower the input gain.";
                kind = ToastKind::Error;
            }
            else if (app.audio.InputPeakDb() > -45.0f)
            {
                mic_state = "Microphone is working.";
            }
            else
            {
                mic_state = "Microphone is on (quiet).";
                kind = ToastKind::Info;
            }
            ImGui::TextColored(ui::KindColor(kind), "%s", mic_state);
            ImGui::SameLine();
            char vad[64];
            std::snprintf(vad, sizeof(vad), "   room noise %.0f dB%s", r.vad.NoiseFloorDb(), r.vadActive ? "   - voice detected" : "");
            ui::Muted(vad);
        }
        DrawReview(app);
        ui::EndCard();

        if (completion.approved == completion.total && completion.total > 0 && r.phase == RecordPhase::Idle)
        {
            ImGui::Dummy(ImVec2(0, 4));
            ui::BeginCard("##complete", ImVec2(0, 0), true);
            ui::Heading("Your voicebank is complete!");
            ui::MutedWrapped("All sounds are recorded and approved. You can fine-tune timing in the editor, hear an experimental singing or speaking preview, or export the bank.");
            if (ui::PrimaryButton("Open editor"))
            {
                app.Navigate(Screen::Editor);
            }
            ImGui::SameLine();
            if (ui::SecondaryButton("Voice preview"))
            {
                app.Navigate(Screen::Singing);
            }
            ImGui::SameLine();
            if (ui::SecondaryButton("Export"))
            {
                app.Navigate(Screen::Export);
            }
            ui::EndCard();
        }
        ui::Muted("Keys: Space record/stop  -  Enter accept  -  R retry  -  P play  -  Left/Right previous/next");
    }
    ImGui::EndChild();
    ImGui::SameLine(0, 16);
    DrawSoundList(app, height);
}
} // namespace myvoice
