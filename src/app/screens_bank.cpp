#include "app/screens.h"
#include "app/ui.h"
#include "core/archive.h"
#include "core/file_utils.h"
#include "core/wav.h"
#include "platform/platform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <nlohmann/json.hpp>

namespace fs = std::filesystem;

namespace myvoice
{
namespace
{
void ImportBytes(AppContext &app, const std::vector<uint8_t> &bytes)
{
    std::string error;
    auto directory = app.banks->Import(bytes, &error);
    if (!directory)
    {
        app.Notify("Import failed: " + error, ToastKind::Error);
        return;
    }
    platform::Persist();
    app.manager.dirty = true;
    if (app.OpenBank(*directory))
    {
        app.Notify("Imported voicebank \"" + app.bank->name + "\".", ToastKind::Success);
    }
}

std::string ShortDate(const std::string &iso)
{
    if (iso.size() >= 16)
    {
        return iso.substr(0, 10) + " " + iso.substr(11, 5);
    }
    return iso;
}

void SelectEditorDefaults(AppContext &app)
{
    auto &e = app.editor;
    if (!app.bank)
    {
        return;
    }
    if (e.phonemeId.empty() || !FindEntry(app.bank->phonemeSet, e.phonemeId))
    {
        const auto &entries = app.bank->phonemeSet.entries;
        for (const auto &entry : entries)
        {
            if (SelectedTake(*app.bank, entry.id))
            {
                e.phonemeId = entry.id;
                break;
            }
        }
        if (e.phonemeId.empty() && !entries.empty())
        {
            const int index = std::clamp(app.recording.entryIndex, 0, static_cast<int>(entries.size()) - 1);
            e.phonemeId = entries[index].id;
        }
    }
    auto it = app.bank->phonemes.find(e.phonemeId);
    if (it != app.bank->phonemes.end())
    {
        if (!FindTake(it->second, e.takeId))
        {
            const SampleTake *take = SelectedTake(it->second);
            e.takeId = take ? take->id : "";
        }
    }
    else
    {
        e.takeId.clear();
    }
}

void PhonemeList(AppContext &app, std::string &selected, float height, char *search, size_t search_size)
{
    ui::BeginCard("##phonemelist", ImVec2(250, height));
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", "Search sounds", search, search_size);
    ImGui::BeginChild("##plist");
    for (const auto &entry : app.bank->phonemeSet.entries)
    {
        if (search[0] && entry.display.find(search) == std::string::npos && entry.id.find(search) == std::string::npos)
        {
            continue;
        }
        const PhonemeStatus status = StatusOf(*app.bank, entry.id);
        const ImVec4 color = status == PhonemeStatus::Approved ? ui::KindColor(ToastKind::Success) : status == PhonemeStatus::NeedsReview ? ui::KindColor(ToastKind::Warning) : ui::TextMuted();
        const auto it = app.bank->phonemes.find(entry.id);
        const size_t takes = it == app.bank->phonemes.end() ? 0 : it->second.takes.size();
        char label[128];
        std::snprintf(label, sizeof(label), "%s##%s", entry.display.c_str(), entry.id.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        if (ImGui::Selectable(label, selected == entry.id))
        {
            selected = entry.id;
        }
        ImGui::PopStyleColor();
        if (takes > 0)
        {
            ImGui::SameLine(160);
            ui::Muted((std::to_string(takes) + (takes == 1 ? " take" : " takes")).c_str());
        }
    }
    ImGui::EndChild();
    ui::EndCard();
}

void SubmitReprocess(AppContext &app, const std::string &phoneme_id, const std::string &take_id, const ProcessingSettings &settings, bool quiet)
{
    if (!app.bank)
    {
        return;
    }
    const PhonemeEntry *entry = FindEntry(app.bank->phonemeSet, phoneme_id);
    auto it = app.bank->phonemes.find(phoneme_id);
    if (!entry || it == app.bank->phonemes.end())
    {
        return;
    }
    const SampleTake *take = FindTake(it->second, take_id);
    if (!take)
    {
        return;
    }
    const std::string raw_path = AbsolutePath(*app.bank, take->rawFile);
    const PhonemeEntry entry_copy = *entry;
    const PhonemeSet set_copy = app.bank->phonemeSet;
    const int rate = app.bank->sampleRate;
    const std::string bank_id = app.bank->id;
    AppContext *context = &app;
    app.jobs.Submit("Reprocessing " + entry->display, [=]() -> JobQueue::Completion {
        std::string error;
        auto raw = ReadWavFile(raw_path, &error);
        if (!raw)
        {
            return [context, error]() { context->Notify("Cannot read the raw take: " + error, ToastKind::Error); };
        }
        auto prepared = std::make_shared<PreparedTake>(PrepareTake(*raw, entry_copy, set_copy, settings, rate));
        prepared->takeId = take_id;
        return [context, prepared, bank_id, quiet]()
        {
            if (!context->bank || context->bank->id != bank_id)
            {
                return;
            }
            const CommitResult result = CommitReprocess(*context->bank, *prepared);
            if (!result.ok)
            {
                context->Notify("Reprocessing failed: " + result.error, ToastKind::Error);
                return;
            }
            const SampleTake *take = FindTake(context->bank->phonemes[prepared->phonemeId], prepared->takeId);
            if (take)
            {
                context->InvalidateAudio(AbsolutePath(*context->bank, take->processedFile));
            }
            context->singing.cache.erase(prepared->phonemeId);
            context->SaveBank();
            if (!quiet)
            {
                context->Notify("Reprocessed from the original recording.", ToastKind::Success);
            }
        };
    });
}

void SliderRow(const char *label, bool *enabled, float *value, float min, float max, const char *format, const char *help)
{
    ImGui::PushID(label);
    if (enabled)
    {
        ImGui::Checkbox("##on", enabled);
        ImGui::SameLine();
    }
    ImGui::BeginDisabled(enabled && !*enabled);
    ImGui::SetNextItemWidth(180);
    ImGui::SliderFloat(label, value, min, max, format);
    ImGui::EndDisabled();
    if (help)
    {
        ui::HelpMarker(help);
    }
    ImGui::PopID();
}
} // namespace

bool DrawFileBrowser(const char *id, std::string &directory, char *path, size_t path_size, const char *extension)
{
    bool chosen = false;
    ImGui::PushID(id);
    if (directory.empty())
    {
        directory = platform::DownloadsDirectory();
        std::error_code ec;
        if (!fs::is_directory(directory, ec))
        {
            directory = platform::HomeDirectory();
        }
    }
    ImGui::TextWrapped("Folder: %s", directory.c_str());
    if (ui::SecondaryButton("Up"))
    {
        directory = fs::path(directory).parent_path().string();
    }
    ImGui::SameLine();
    if (ui::SecondaryButton("Home"))
    {
        directory = platform::HomeDirectory();
    }
    ImGui::BeginChild("##files", ImVec2(0, 180), ImGuiChildFlags_Borders);
    std::error_code ec;
    std::vector<fs::directory_entry> items;
    for (const auto &item : fs::directory_iterator(directory, fs::directory_options::skip_permission_denied, ec))
    {
        const std::string name = item.path().filename().string();
        if (name.empty() || name[0] == '.')
        {
            continue;
        }
        if (item.is_directory(ec) || item.path().extension() == extension)
        {
            items.push_back(item);
        }
    }
    std::sort(items.begin(), items.end(), [](const auto &a, const auto &b)
    {
        std::error_code e;
        if (a.is_directory(e) != b.is_directory(e))
        {
            return a.is_directory(e);
        }
        return a.path().filename() < b.path().filename();
    });
    std::string navigate;
    for (const auto &item : items)
    {
        const bool is_dir = item.is_directory(ec);
        const std::string label = (is_dir ? "[folder] " : "") + item.path().filename().string();
        if (ImGui::Selectable(label.c_str(), std::string(path) == item.path().string(), ImGuiSelectableFlags_AllowDoubleClick))
        {
            if (is_dir)
            {
                navigate = item.path().string();
            }
            else
            {
                std::snprintf(path, path_size, "%s", item.path().string().c_str());
                if (ImGui::IsMouseDoubleClicked(0))
                {
                    chosen = true;
                }
            }
        }
    }
    ImGui::EndChild();
    if (!navigate.empty())
    {
        directory = navigate;
    }
    ImGui::SetNextItemWidth(-140);
    ImGui::InputTextWithHint("##path", "File path", path, path_size);
    ImGui::SameLine();
    if (ui::PrimaryButton("Import", ImVec2(120, 0), path[0] != 0))
    {
        chosen = true;
    }
    ImGui::PopID();
    return chosen;
}

void StartImportVoicebank(AppContext &app, const char *desktop_path)
{
    if (platform::IsWeb())
    {
        AppContext *context = &app;
        platform::RequestImport(".zip", [context](const std::string &, std::vector<uint8_t> bytes) { ImportBytes(*context, bytes); });
        return;
    }
    auto bytes = ReadBinaryFile(desktop_path ? desktop_path : "");
    if (!bytes)
    {
        app.Notify("Cannot read the selected file.", ToastKind::Error);
        return;
    }
    ImportBytes(app, *bytes);
}

void ExportVoicebank(AppContext &app)
{
    if (!app.bank)
    {
        return;
    }
    app.SaveBank();
    std::string error;
    auto zip = app.banks->Export(*app.bank, &error);
    if (!zip)
    {
        app.Notify("Export failed: " + error, ToastKind::Error);
        return;
    }
    const auto result = platform::OfferDownload(SanitizeFileName(app.bank->name) + "_voicebank.zip", *zip);
    if (result.ok)
    {
        app.exportState.lastPath = result.location;
        app.Notify("Exported voicebank to " + result.location, ToastKind::Success);
    }
    else
    {
        app.Notify(result.error, ToastKind::Error);
    }
}

void DrawManager(AppContext &app)
{
    auto &m = app.manager;
    if (m.dirty)
    {
        m.banks = app.banks->List();
        m.dirty = false;
    }
    ui::Title("Voicebank Studio");
    ui::Muted("All your voicebanks. Progress is saved automatically after every take.");
    ImGui::Dummy(ImVec2(0, 6));
    if (ui::PrimaryButton("+ Create new voicebank", ImVec2(230, 38)))
    {
        app.wizard = WizardState{};
        app.Navigate(Screen::Wizard);
    }
    ImGui::SameLine();
    static bool show_import = false;
    if (ui::SecondaryButton("Import voicebank (.zip)", ImVec2(220, 38)))
    {
        if (platform::IsWeb())
        {
            StartImportVoicebank(app, nullptr);
        }
        else
        {
            show_import = !show_import;
        }
    }
    ImGui::SameLine();
    if (ui::SecondaryButton("Refresh", ImVec2(110, 38)))
    {
        m.dirty = true;
    }
    if (show_import && !platform::IsWeb())
    {
        ui::BeginCard("##importcard", ImVec2(0, 0));
        ui::Heading("Import a MyVoice voicebank ZIP");
        if (DrawFileBrowser("vbimport", m.browseDirectory, m.importPath, sizeof(m.importPath), ".zip"))
        {
            StartImportVoicebank(app, m.importPath);
            show_import = false;
        }
        ui::EndCard();
    }
    ImGui::Dummy(ImVec2(0, 6));
    if (m.banks.empty())
    {
        ui::BeginCard("##empty", ImVec2(0, 0));
        ui::Heading("No voicebanks yet");
        ui::MutedWrapped("Create your first voicebank - the wizard explains everything - or import one exported from MyVoice.");
        ui::EndCard();
        return;
    }
    std::string open_directory;
    if (ImGui::BeginTable("##banks", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX | ImGuiTableFlags_ScrollY, ImVec2(0, ImGui::GetContentRegionAvail().y)))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Voicebank", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Language", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Completion", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("Modified", ImGuiTableColumnFlags_WidthFixed, 140);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 90);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 330);
        ImGui::TableHeadersRow();
        for (const auto &bank : m.banks)
        {
            ImGui::PushID(bank.directory.c_str());
            ImGui::TableNextRow(0, 46);
            ImGui::TableNextColumn();
            const bool is_open = app.bank && app.bank->directory == bank.directory;
            ImGui::TextUnformatted(bank.name.c_str());
            if (!bank.creator.empty())
            {
                ui::Muted(("by " + bank.creator).c_str());
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(bank.language.c_str());
            ui::Muted(bank.phonemeSetName.c_str());
            ImGui::TableNextColumn();
            char overlay[48];
            std::snprintf(overlay, sizeof(overlay), "%d/%d  (%d%%)", bank.completion.approved, bank.completion.total, static_cast<int>(bank.completion.Fraction() * 100));
            ui::Progress(bank.completion.Fraction(), ImVec2(-1, 6));
            ui::Muted(overlay);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ShortDate(bank.modifiedAt).c_str());
            ImGui::TableNextColumn();
            if (is_open)
            {
                ui::Pill("Open", ToastKind::Success);
            }
            if (bank.recovered)
            {
                ui::Pill("Recovered", ToastKind::Warning);
            }
            ImGui::TableNextColumn();
            if (ui::PrimaryButton("Open"))
            {
                open_directory = bank.directory;
            }
            ImGui::SameLine();
            if (ui::SecondaryButton("Rename"))
            {
                m.renameTarget = bank.directory;
                std::snprintf(m.renameBuffer, sizeof(m.renameBuffer), "%s", bank.name.c_str());
            }
            ImGui::SameLine();
            if (ui::SecondaryButton("Duplicate"))
            {
                m.duplicateTarget = bank.directory;
                std::snprintf(m.duplicateBuffer, sizeof(m.duplicateBuffer), "%s copy", bank.name.c_str());
            }
            ImGui::SameLine();
            if (ui::DangerButton("Delete"))
            {
                m.deleteTarget = bank.directory;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!open_directory.empty() && app.OpenBank(open_directory))
    {
        app.Notify("Opened " + app.bank->name, ToastKind::Success);
        app.Navigate(NextIncompleteIndex(*app.bank, 0) >= 0 ? Screen::Recording : Screen::Editor);
    }

    if (!m.renameTarget.empty())
    {
        ImGui::OpenPopup("Rename voicebank");
    }
    if (ImGui::BeginPopupModal("Rename voicebank", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::SetNextItemWidth(360);
        ImGui::InputText("##rename", m.renameBuffer, sizeof(m.renameBuffer));
        if (ui::PrimaryButton("Rename", ImVec2(120, 0), m.renameBuffer[0] != 0))
        {
            std::string error;
            const bool was_open = app.bank && app.bank->directory == m.renameTarget;
            std::optional<std::string> result;
            if (was_open)
            {
                result = app.banks->Rename(*app.bank, m.renameBuffer, &error);
                if (result)
                {
                    PushRecent(app.settings, *result);
                }
            }
            else
            {
                result = app.banks->RenameDirectory(m.renameTarget, m.renameBuffer, &error);
            }
            if (result)
            {
                auto &recent = app.settings.recentVoicebanks;
                std::replace(recent.begin(), recent.end(), m.renameTarget, *result);
                if (app.settings.lastVoicebank == m.renameTarget)
                {
                    app.settings.lastVoicebank = *result;
                }
                app.SaveSettings();
                platform::Persist();
                app.Notify("Renamed.", ToastKind::Success);
            }
            else
            {
                app.Notify(error, ToastKind::Error);
            }
            m.renameTarget.clear();
            m.dirty = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Cancel", ImVec2(100, 0)))
        {
            m.renameTarget.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (!m.duplicateTarget.empty())
    {
        ImGui::OpenPopup("Duplicate voicebank");
    }
    if (ImGui::BeginPopupModal("Duplicate voicebank", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ui::Muted("Name of the copy:");
        ImGui::SetNextItemWidth(360);
        ImGui::InputText("##dup", m.duplicateBuffer, sizeof(m.duplicateBuffer));
        if (ui::PrimaryButton("Duplicate", ImVec2(120, 0), m.duplicateBuffer[0] != 0))
        {
            std::string error;
            if (app.bank && app.bank->directory == m.duplicateTarget)
            {
                app.SaveBank();
            }
            if (app.banks->Duplicate(m.duplicateTarget, m.duplicateBuffer, &error))
            {
                platform::Persist();
                app.Notify("Duplicated.", ToastKind::Success);
            }
            else
            {
                app.Notify(error, ToastKind::Error);
            }
            m.duplicateTarget.clear();
            m.dirty = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Cancel", ImVec2(100, 0)))
        {
            m.duplicateTarget.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    bool confirm_open = !m.deleteTarget.empty();
    std::string delete_name = fs::path(m.deleteTarget).filename().string();
    for (const auto &bank : m.banks)
    {
        if (bank.directory == m.deleteTarget)
        {
            delete_name = bank.name;
        }
    }
    if (ui::ConfirmModal("Delete voicebank?", "Delete \"" + delete_name + "\" and all of its recordings permanently? This cannot be undone. Export it first if you want a backup.", &confirm_open))
    {
        std::string error;
        if (app.bank && app.bank->directory == m.deleteTarget)
        {
            app.CloseBank();
        }
        if (app.banks->Delete(m.deleteTarget, &error))
        {
            auto &recent = app.settings.recentVoicebanks;
            recent.erase(std::remove(recent.begin(), recent.end(), m.deleteTarget), recent.end());
            if (app.settings.lastVoicebank == m.deleteTarget)
            {
                app.settings.lastVoicebank.clear();
            }
            app.SaveSettings();
            platform::Persist();
            app.Notify("Voicebank deleted.", ToastKind::Info);
        }
        else
        {
            app.Notify(error, ToastKind::Error);
        }
        m.dirty = true;
    }
    if (!confirm_open)
    {
        m.deleteTarget.clear();
    }
}

void DrawEditor(AppContext &app)
{
    if (!app.bank)
    {
        DrawNoVoicebank(app, "Voicebank Editor");
        return;
    }
    auto &e = app.editor;
    SelectEditorDefaults(app);
    ui::Title("Voicebank Editor");
    ui::Muted("Review takes, choose which take is used, approve them and fine-tune the synthesis timing.");
    ImGui::Dummy(ImVec2(0, 4));
    const float height = ImGui::GetContentRegionAvail().y;
    const std::string before = e.phonemeId;
    PhonemeList(app, e.phonemeId, height, e.search, sizeof(e.search));
    if (before != e.phonemeId)
    {
        e.takeId.clear();
        SelectEditorDefaults(app);
    }
    ImGui::SameLine(0, 16);
    ImGui::BeginChild("##editormain", ImVec2(0, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    const PhonemeEntry *entry = FindEntry(app.bank->phonemeSet, e.phonemeId);
    if (!entry)
    {
        ImGui::EndChild();
        return;
    }
    auto it = app.bank->phonemes.find(entry->id);
    ui::BeginCard("##phonemeinfo", ImVec2(0, 0));
    ui::PushFontSize(40.0f);
    ImGui::TextUnformatted(entry->display.c_str());
    ui::PopFontSize();
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::Text("%s  -  consonant '%s' (%s), vowel '%s'", entry->group.c_str(), entry->consonant.c_str(), ToString(entry->consonantClass), entry->vowel.c_str());
    ui::Muted(entry->guide.c_str());
    ImGui::EndGroup();
    if (ui::PrimaryButton(it == app.bank->phonemes.end() || it->second.takes.empty() ? "Record this sound" : "Record another take"))
    {
        for (size_t i = 0; i < app.bank->phonemeSet.entries.size(); ++i)
        {
            if (app.bank->phonemeSet.entries[i].id == entry->id)
            {
                app.recording.entryIndex = static_cast<int>(i);
            }
        }
        app.recording.phase = RecordPhase::Idle;
        app.recording.prepared.reset();
        app.Navigate(Screen::Recording);
    }
    ui::EndCard();
    if (it == app.bank->phonemes.end() || it->second.takes.empty())
    {
        ImGui::Spacing();
        ui::Muted("No takes recorded for this sound yet.");
        ImGui::EndChild();
        return;
    }
    PhonemeRecord &record = it->second;

    ImGui::Spacing();
    ui::Heading("Takes");
    std::string delete_take;
    if (ImGui::BeginTable("##takes", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH))
    {
        ImGui::TableSetupColumn("Use", ImGuiTableColumnFlags_WidthFixed, 36);
        ImGui::TableSetupColumn("Take", ImGuiTableColumnFlags_WidthFixed, 44);
        ImGui::TableSetupColumn("Recorded", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("Quality", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Pitch", ImGuiTableColumnFlags_WidthStretch, 0.7f);
        ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 250);
        ImGui::TableHeadersRow();
        for (auto &take : record.takes)
        {
            ImGui::PushID(take.id.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::RadioButton("##use", record.selectedTake == take.id))
            {
                record.selectedTake = take.id;
                app.singing.cache.erase(record.phonemeId);
                app.SaveBank();
            }
            ImGui::SetItemTooltip("Use this take for synthesis and exports");
            ImGui::TableNextColumn();
            if (ImGui::Selectable(("#" + std::to_string(take.variation)).c_str(), e.takeId == take.id, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
            {
                e.takeId = take.id;
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ShortDate(take.recordedAt).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%d/100", take.qualityScore);
            ImGui::TableNextColumn();
            const bool approved = take.approval == TakeApproval::AutoApproved || take.approval == TakeApproval::ManuallyApproved;
            ImGui::TextColored(approved ? ui::KindColor(ToastKind::Success) : take.approval == TakeApproval::Rejected ? ui::KindColor(ToastKind::Error) : ui::KindColor(ToastKind::Warning), "%s",
                               take.approval == TakeApproval::AutoApproved ? "Auto-approved" : take.approval == TakeApproval::ManuallyApproved ? "Approved" : take.approval == TakeApproval::Rejected ? "Rejected" : "Needs review");
            ImGui::TableNextColumn();
            ImGui::Text("%.0f Hz", take.meanPitchHz);
            ImGui::TableNextColumn();
            if (!approved && ui::SecondaryButton("Approve"))
            {
                ApproveTake(*app.bank, record.phonemeId, take.id, true);
                app.SaveBank();
            }
            else if (approved && ui::SecondaryButton("Reject"))
            {
                ApproveTake(*app.bank, record.phonemeId, take.id, false);
                app.SaveBank();
            }
            ImGui::SameLine();
            if (ui::SecondaryButton("Reprocess"))
            {
                SubmitReprocess(app, record.phonemeId, take.id, app.bank->processing, false);
            }
            ImGui::SameLine();
            if (ui::DangerButton("Delete"))
            {
                delete_take = take.id;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!delete_take.empty())
    {
        e.takeId = delete_take;
        e.confirmDeleteTake = true;
    }
    if (ui::ConfirmModal("Delete take?", "Delete this take (raw and processed audio)? This cannot be undone.", &e.confirmDeleteTake))
    {
        DeleteTake(*app.bank, record.phonemeId, e.takeId);
        app.singing.cache.erase(record.phonemeId);
        e.takeId.clear();
        app.SaveBank();
        SelectEditorDefaults(app);
        ImGui::EndChild();
        return;
    }

    SampleTake *take = FindTake(record, e.takeId);
    if (!take)
    {
        ImGui::EndChild();
        return;
    }
    ImGui::Spacing();
    ui::BeginCard("##takedetail", ImVec2(0, 0));
    ui::Heading(("Take #" + std::to_string(take->variation) + " - timing").c_str());
    ui::MutedWrapped("Drag the markers to adjust where the sound starts, where the vowel begins, the stable (loopable) vowel region used to sustain long notes, and where the sound ends.");
    const AudioBuffer *processed = take->processedFile.empty() ? nullptr : app.LoadAudio(AbsolutePath(*app.bank, take->processedFile));
    if (processed)
    {
        SampleTiming &t = take->timing;
        std::vector<ui::WaveformMarker> markers{
            {t.offsetMs / 1000.0f, IM_COL32(120, 200, 255, 255), "start"},
            {t.vowelStartMs / 1000.0f, IM_COL32(245, 190, 70, 255), "vowel"},
            {t.sustainStartMs / 1000.0f, ui::AccentU32(), "sustain"},
            {t.sustainEndMs / 1000.0f, ui::AccentU32(), "sustain end"},
            {t.endMs / 1000.0f, IM_COL32(240, 90, 100, 255), "end"},
        };
        std::vector<ui::WaveformRegion> regions{{t.offsetMs / 1000.0f, t.vowelStartMs / 1000.0f, IM_COL32(245, 190, 70, 35)}, {t.sustainStartMs / 1000.0f, t.sustainEndMs / 1000.0f, ui::AccentU32(0.16f)}};
        float dragged = 0.0f;
        const float playhead = e.playback && app.audio.IsPlaying(e.playback) ? static_cast<float>(app.audio.PlaybackSeconds(e.playback)) : -1.0f;
        const int marker = ui::Waveform("##timing", *processed, ImVec2(-1, 150), ui::AccentU32(), markers, regions, playhead, true, &dragged);
        if (marker >= 0)
        {
            const float ms = dragged * 1000.0f;
            float *fields[] = {&t.offsetMs, &t.vowelStartMs, &t.sustainStartMs, &t.sustainEndMs, &t.endMs};
            *fields[marker] = ms;
            t.offsetMs = std::min(t.offsetMs, t.vowelStartMs);
            t.sustainStartMs = std::max(t.sustainStartMs, t.vowelStartMs);
            t.sustainEndMs = std::max(t.sustainEndMs, t.sustainStartMs + 5.0f);
            t.endMs = std::max(t.endMs, t.sustainEndMs);
            t.consonantEndMs = std::max(t.consonantEndMs, t.vowelStartMs);
            t.manual = true;
            app.singing.cache.erase(record.phonemeId);
        }
        if (ImGui::IsItemDeactivated())
        {
            app.SaveBank();
        }
        ImGui::Text("start %.0f ms   vowel %.0f ms   sustain %.0f-%.0f ms   end %.0f ms   overlap %.0f ms%s", t.offsetMs, t.vowelStartMs, t.sustainStartMs, t.sustainEndMs, t.endMs, t.overlapMs, t.manual ? "   (edited)" : "");
        if (ui::SecondaryButton("Play processed"))
        {
            app.audio.StopAll();
            e.playback = app.audio.Play(*processed);
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Play raw"))
        {
            if (const AudioBuffer *raw = app.LoadAudio(AbsolutePath(*app.bank, take->rawFile)))
            {
                app.audio.StopAll();
                app.audio.Play(*raw);
            }
        }
        ImGui::SameLine();
        if (ui::SecondaryButton("Play sustain loop"))
        {
            AudioBuffer loop;
            loop.sampleRate = processed->sampleRate;
            const size_t a = static_cast<size_t>(t.sustainStartMs / 1000.0f * processed->sampleRate);
            const size_t b = std::min(processed->samples.size(), static_cast<size_t>(t.sustainEndMs / 1000.0f * processed->sampleRate));
            for (int repeat = 0; repeat < 4 && a < b; ++repeat)
            {
                loop.samples.insert(loop.samples.end(), processed->samples.begin() + a, processed->samples.begin() + b);
            }
            app.audio.StopAll();
            app.audio.Play(loop);
        }
        ImGui::SameLine();
        if (t.manual && ui::SecondaryButton("Reset timing"))
        {
            t = EstimateTiming(*processed, entry);
            app.singing.cache.erase(record.phonemeId);
            app.SaveBank();
        }
    }
    else
    {
        ImGui::TextColored(ui::KindColor(ToastKind::Warning), "This take has no processed audio yet.");
        if (ui::PrimaryButton("Process now"))
        {
            SubmitReprocess(app, record.phonemeId, take->id, app.bank->processing, false);
        }
    }
    ImGui::Separator();
    ImGui::TextWrapped("Sample rate %d Hz (raw %d Hz)   duration %.2f s   peak %.1f dBFS   loudness %.1f LUFS   noise floor %.0f dBFS   SNR %.0f dB", take->sampleRate, take->rawSampleRate, take->durationSeconds, take->peakDb, take->loudnessLufs, take->noiseFloorDb, take->snrDb);
    ImGui::Text("Pronunciation confidence %d%%   processing preset: %s", static_cast<int>(std::lround(take->pronunciationConfidence * 100)), take->processing.preset.c_str());
    for (const auto &issue : take->issues)
    {
        ImGui::BulletText("%s", issue.c_str());
    }
    if (!take->notes.empty())
    {
        ImGui::TextColored(ui::KindColor(ToastKind::Warning), "%s", take->notes.c_str());
    }
    ui::MutedWrapped(("Files: " + take->rawFile + "  |  " + take->processedFile).c_str());
    if (ui::SecondaryButton("Compare in Audio Processing"))
    {
        app.processing.phonemeId = record.phonemeId;
        app.processing.takeId = take->id;
        app.processing.preview.reset();
        app.Navigate(Screen::Processing);
    }
    ui::EndCard();
    ImGui::EndChild();
}

void DrawProcessing(AppContext &app)
{
    if (!app.bank)
    {
        DrawNoVoicebank(app, "Audio Processing");
        return;
    }
    auto &p = app.processing;
    if (!p.settingsLoaded)
    {
        p.settings = app.bank->processing;
        p.settingsLoaded = true;
    }
    if (p.phonemeId.empty() || !app.bank->phonemes.count(p.phonemeId))
    {
        for (const auto &entry : app.bank->phonemeSet.entries)
        {
            if (const SampleTake *take = SelectedTake(*app.bank, entry.id))
            {
                p.phonemeId = entry.id;
                p.takeId = take->id;
                break;
            }
        }
    }
    ui::Title("Audio Processing");
    ui::MutedWrapped("Every take is cleaned automatically. Here you can see exactly what happens, compare the original with the "
                     "processed version and change the settings. Processing always starts again from the untouched original.");
    ImGui::Dummy(ImVec2(0, 4));
    if (p.phonemeId.empty())
    {
        ui::Muted("Record at least one sound to compare processing.");
        return;
    }
    const float left_width = 430.0f;
    const float height = ImGui::GetContentRegionAvail().y;
    ui::BeginCard("##procsettings", ImVec2(left_width, height));
    ui::Heading("Settings");
    const auto presets = ProcessingPresets();
    std::string preset_name = "Custom";
    for (const auto &preset : presets)
    {
        if (preset.id == p.settings.preset)
        {
            preset_name = preset.name;
        }
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##preset", preset_name.c_str()))
    {
        for (const auto &preset : presets)
        {
            if (ImGui::Selectable(preset.name.c_str(), preset.id == p.settings.preset))
            {
                p.settings = preset.settings;
                p.preview.reset();
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetItemTooltip("%s", preset.description.c_str());
            }
        }
        ImGui::EndCombo();
    }
    ProcessingSettings before = p.settings;
    auto &s = p.settings;
    ImGui::Checkbox("Adaptive (let analysis decide strengths)", &s.adaptive);
    ImGui::Checkbox("Remove DC offset", &s.removeDc);
    SliderRow("High-pass (rumble)", &s.highPass, &s.highPassHz, 20.0f, 200.0f, "%.0f Hz", "Removes low rumble, desk bumps and breath pops below this frequency.");
    SliderRow("Low-pass (hiss)", &s.lowPass, &s.lowPassHz, 6000.0f, 20000.0f, "%.0f Hz", "Optional: removes very high hiss.");
    SliderRow("Noise reduction", &s.noiseReduction, &s.noiseReductionDb, 0.0f, 30.0f, "%.0f dB", "Spectral noise reduction learnt from the quiet parts of each take.");
    SliderRow("Click/pop repair", &s.declick, &s.declickSensitivity, 0.3f, 3.0f, "sensitivity %.1f", nullptr);
    SliderRow("Silence trim threshold", &s.trimSilence, &s.trimThresholdDb, -60.0f, -20.0f, "%.0f dB", "Silence quieter than this (relative to the loudest part) is trimmed.");
    SliderRow("Loudness target", &s.loudnessNormalize, &s.targetLufs, -30.0f, -12.0f, "%.0f LUFS", "Makes every sample equally loud.");
    SliderRow("Peak ceiling", &s.peakLimit, &s.peakCeilingDb, -6.0f, -0.1f, "%.1f dBFS", "Headroom kept below digital full scale.");
    SliderRow("Compression threshold", &s.compression, &s.compressorThresholdDb, -40.0f, -6.0f, "%.0f dB", "Optional gentle compression for uneven takes.");
    SliderRow("De-esser frequency", &s.deEss, &s.deEssHz, 4000.0f, 10000.0f, "%.0f Hz", "Optional: tames sharp 's' and 'sh' sounds.");
    SliderRow("Fade out", &s.fades, &s.fadeOutMs, 2.0f, 80.0f, "%.0f ms", nullptr);
    if (nlohmann::json(before) != nlohmann::json(s))
    {
        if (s.preset != "custom" && nlohmann::json(PresetSettings(s.preset)) != nlohmann::json(s))
        {
            s.preset = "custom";
        }
        p.preview.reset();
    }
    ImGui::Spacing();
    if (ui::SecondaryButton("Make default for this voicebank", ImVec2(-1, 0)))
    {
        app.bank->processing = s;
        app.SaveBank();
        app.Notify("New takes will use these settings.", ToastKind::Success);
    }
    if (ui::PrimaryButton("Apply to this take", ImVec2(-1, 0)))
    {
        SubmitReprocess(app, p.phonemeId, p.takeId, s, false);
        p.preview.reset();
    }
    if (ui::SecondaryButton("Apply to every take in the voicebank", ImVec2(-1, 0)))
    {
        app.bank->processing = s;
        int count = 0;
        for (const auto &[id, record] : app.bank->phonemes)
        {
            for (const auto &take : record.takes)
            {
                SubmitReprocess(app, id, take.id, s, true);
                ++count;
            }
        }
        app.SaveBank();
        app.Notify("Reprocessing " + std::to_string(count) + " takes in the background.", ToastKind::Info);
        p.preview.reset();
    }
    ui::EndCard();
    ImGui::SameLine(0, 16);
    ImGui::BeginChild("##procmain", ImVec2(0, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    {
        ImGui::SetNextItemWidth(220);
        const PhonemeEntry *current = FindEntry(app.bank->phonemeSet, p.phonemeId);
        if (ImGui::BeginCombo("Sound", current ? current->display.c_str() : p.phonemeId.c_str()))
        {
            for (const auto &entry : app.bank->phonemeSet.entries)
            {
                const SampleTake *take = SelectedTake(*app.bank, entry.id);
                if (take && ImGui::Selectable(entry.display.c_str(), entry.id == p.phonemeId))
                {
                    p.phonemeId = entry.id;
                    p.takeId = take->id;
                    p.preview.reset();
                }
            }
            ImGui::EndCombo();
        }
        auto it = app.bank->phonemes.find(p.phonemeId);
        SampleTake *take = it == app.bank->phonemes.end() ? nullptr : FindTake(it->second, p.takeId);
        if (!take && it != app.bank->phonemes.end())
        {
            take = SelectedTake(it->second);
            if (take)
            {
                p.takeId = take->id;
            }
        }
        if (!take)
        {
            ImGui::EndChild();
            return;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(140);
        if (ImGui::BeginCombo("Take", ("#" + std::to_string(take->variation)).c_str()))
        {
            for (const auto &t : it->second.takes)
            {
                if (ImGui::Selectable(("#" + std::to_string(t.variation)).c_str(), t.id == p.takeId))
                {
                    p.takeId = t.id;
                    p.preview.reset();
                }
            }
            ImGui::EndCombo();
        }
        const AudioBuffer *raw = app.LoadAudio(AbsolutePath(*app.bank, take->rawFile));
        const std::string key = p.phonemeId + "/" + p.takeId;
        if (raw && (!p.preview || p.previewKey != key) && !app.jobs.Busy())
        {
            const PhonemeEntry entry_copy = *FindEntry(app.bank->phonemeSet, p.phonemeId);
            const PhonemeSet set_copy = app.bank->phonemeSet;
            const AudioBuffer raw_copy = *raw;
            const ProcessingSettings settings = s;
            const int rate = app.bank->sampleRate;
            AppContext *context = &app;
            p.previewKey = key;
            p.preview = PreparedTake{};
            p.preview->raw = raw_copy;
            p.preview->processing.audio.samples.clear();
            app.jobs.Submit("Previewing processing", [=]() -> JobQueue::Completion {
                auto prepared = std::make_shared<PreparedTake>(PrepareTake(raw_copy, entry_copy, set_copy, settings, rate));
                return [context, prepared, key]()
                {
                    if (context->processing.previewKey == key && context->processing.preview)
                    {
                        context->processing.preview = std::move(*prepared);
                    }
                };
            });
        }
        if (raw)
        {
            ui::BeginCard("##rawcard", ImVec2(0, 0));
            ui::Heading("Original (raw)");
            ui::Waveform("##rawwave", *raw, ImVec2(-1, 110), IM_COL32(150, 160, 185, 255));
            if (ui::SecondaryButton("Play original"))
            {
                app.audio.StopAll();
                p.playback = app.audio.Play(*raw);
            }
            if (p.preview && !p.preview->processing.audio.samples.empty())
            {
                const auto &before_report = p.preview->processing.before;
                ImGui::TextWrapped("peak %.1f dB   loudness %.1f LUFS   noise floor %.0f dB   SNR %.0f dB   clipped samples %d", before_report.peakDb, before_report.loudnessLufs, before_report.noiseFloorDb, before_report.snrDb, before_report.clippedSamples);
            }
            ui::EndCard();
        }
        ImGui::Spacing();
        ui::BeginCard("##proccard", ImVec2(0, 0), true);
        ui::Heading("Processed (preview with the settings on the left)");
        if (p.preview && !p.preview->processing.audio.samples.empty())
        {
            const auto &result = p.preview->processing;
            ui::Waveform("##procwave", result.audio, ImVec2(-1, 110), ui::AccentU32());
            if (ui::PrimaryButton("Play processed"))
            {
                app.audio.StopAll();
                p.playback = app.audio.Play(result.audio);
            }
            ImGui::TextWrapped("peak %.1f dB   loudness %.1f LUFS   noise floor %.0f dB   score %d", result.after.peakDb, result.after.loudnessLufs, result.after.noiseFloorDb, result.after.score);
            ImGui::Spacing();
            ui::Muted("Steps applied:");
            for (const auto &step : result.steps)
            {
                ImGui::BulletText("%s", step.c_str());
            }
            for (const auto &issue : result.after.issues)
            {
                ImGui::TextColored(ui::KindColor(issue.severity == IssueSeverity::Error ? ToastKind::Error : issue.severity == IssueSeverity::Warning ? ToastKind::Warning : ToastKind::Info), "%s", issue.message.c_str());
            }
        }
        else
        {
            ui::Muted("Processing preview...");
        }
        ui::EndCard();
        if (!take->processedFile.empty())
        {
            if (const AudioBuffer *saved = app.LoadAudio(AbsolutePath(*app.bank, take->processedFile)))
            {
                ImGui::Spacing();
                ui::BeginCard("##savedcard", ImVec2(0, 0));
                ui::Heading(("Currently saved processed take (" + take->processing.preset + ")").c_str());
                ui::Waveform("##savedwave", *saved, ImVec2(-1, 80), IM_COL32(120, 200, 160, 255));
                if (ui::SecondaryButton("Play saved"))
                {
                    app.audio.StopAll();
                    app.audio.Play(*saved);
                }
                ui::EndCard();
            }
        }
    }
    ImGui::EndChild();
}

void DrawExport(AppContext &app)
{
    ui::Title("Export");
    ui::MutedWrapped("Exports are files you save yourself - nothing is uploaded anywhere.");
    ImGui::Dummy(ImVec2(0, 6));
    const float half = (ImGui::GetContentRegionAvail().x - 16) * 0.5f;
    ui::BeginCard("##exportvb", ImVec2(half, 0), true);
    ui::Heading("Voicebank");
    if (!app.bank)
    {
        ui::Muted("Open a voicebank to export it.");
    }
    else
    {
        const Completion completion = ComputeCompletion(*app.bank);
        ImGui::Text("%s  -  %d/%d sounds approved", app.bank->name.c_str(), completion.approved, completion.total);
        ImGui::Spacing();
        if (ui::PrimaryButton("Export complete voicebank (.zip)", ImVec2(-1, 38)))
        {
            ExportVoicebank(app);
        }
        ui::MutedWrapped("Contains voicebank.json, raw and processed recordings, per-take metadata with pitch contours, and an "
                         "UTAU-compatible oto.ini + character.txt next to the processed samples. Re-import it in MyVoice on any device.");
        ImGui::Spacing();
        if (ui::SecondaryButton("Export processed samples only (.zip of WAVs)", ImVec2(-1, 0)))
        {
            std::vector<ArchiveEntry> entries;
            for (const auto &entry : app.bank->phonemeSet.entries)
            {
                const SampleTake *take = SelectedTake(*app.bank, entry.id);
                if (!take || take->processedFile.empty())
                {
                    continue;
                }
                if (auto bytes = ReadBinaryFile(AbsolutePath(*app.bank, take->processedFile)))
                {
                    entries.push_back({entry.id + ".wav", std::move(*bytes)});
                }
            }
            if (entries.empty())
            {
                app.Notify("There are no processed samples yet.", ToastKind::Warning);
            }
            else
            {
                const std::string oto = [&]
                {
                    Voicebank copy = *app.bank;
                    for (auto &[id, record] : copy.phonemes)
                    {
                        for (auto &take : record.takes)
                        {
                            take.processedFile = id + ".wav";
                        }
                    }
                    return BuildOtoIni(copy);
                }();
                entries.push_back({"oto.ini", std::vector<uint8_t>(oto.begin(), oto.end())});
                const auto result = platform::OfferDownload(SanitizeFileName(app.bank->name) + "_samples.zip", WriteZip(entries));
                if (result.ok)
                {
                    app.exportState.lastPath = result.location;
                    app.Notify("Exported " + std::to_string(entries.size() - 1) + " samples to " + result.location, ToastKind::Success);
                }
            }
        }
        if (ui::SecondaryButton("Export oto.ini only", ImVec2(-1, 0)))
        {
            const std::string oto = BuildOtoIni(*app.bank);
            const auto result = platform::OfferDownload("oto.ini", std::vector<uint8_t>(oto.begin(), oto.end()));
            if (result.ok)
            {
                app.exportState.lastPath = result.location;
                app.Notify("Saved " + result.location, ToastKind::Success);
            }
        }
    }
    ui::EndCard();
    ImGui::SameLine(0, 16);
    ui::BeginCard("##importvb", ImVec2(half, 0));
    ui::Heading("Import");
    ui::MutedWrapped("Import a voicebank ZIP exported from MyVoice (desktop or browser).");
    if (platform::IsWeb())
    {
        if (ui::PrimaryButton("Choose voicebank ZIP...", ImVec2(-1, 36)))
        {
            StartImportVoicebank(app, nullptr);
        }
    }
    else if (DrawFileBrowser("exportimport", app.manager.browseDirectory, app.exportState.importPath, sizeof(app.exportState.importPath), ".zip"))
    {
        StartImportVoicebank(app, app.exportState.importPath);
    }
    ImGui::Spacing();
    ui::Heading("Dialogue sounds");
    ui::MutedWrapped("Character voices, single blips and sample collections are exported from the Retro Dialogue Studio.");
    if (ui::SecondaryButton("Open Retro Dialogue Studio"))
    {
        app.Navigate(Screen::Dialogue);
    }
    ui::EndCard();
    if (!app.exportState.lastPath.empty())
    {
        ImGui::Spacing();
        ImGui::Text("Last export: %s", app.exportState.lastPath.c_str());
        if (!platform::IsWeb())
        {
            ImGui::SameLine();
            if (ui::SecondaryButton("Show in folder"))
            {
                platform::OpenFolder(fs::path(app.exportState.lastPath).parent_path().string());
            }
        }
    }
}
} // namespace myvoice
