#include "app/ui.h"
#include "core/dsp.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace myvoice::ui
{
namespace
{
float accentHue = 0.78f;

ImVec4 Hsv(float h, float s, float v, float a = 1.0f)
{
    ImVec4 c;
    ImGui::ColorConvertHSVtoRGB(h, s, v, c.x, c.y, c.z);
    c.w = a;
    return c;
}

bool StyledButton(const char *label, ImVec2 size, bool enabled, ImVec4 base, ImVec4 hover, ImVec4 active, ImVec4 text)
{
    if (!enabled)
    {
        ImGui::BeginDisabled();
    }
    ImGui::PushStyleColor(ImGuiCol_Button, base);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, active);
    ImGui::PushStyleColor(ImGuiCol_Text, text);
    const bool clicked = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    if (!enabled)
    {
        ImGui::EndDisabled();
    }
    return clicked && enabled;
}
} // namespace

void ApplyTheme(float accent_hue, float scale)
{
    accentHue = accent_hue;
    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);
    style.WindowRounding = 10.0f;
    style.ChildRounding = 12.0f;
    style.FrameRounding = 8.0f;
    style.PopupRounding = 10.0f;
    style.GrabRounding = 8.0f;
    style.TabRounding = 8.0f;
    style.ScrollbarRounding = 8.0f;
    style.WindowPadding = ImVec2(18, 16);
    style.FramePadding = ImVec2(12, 7);
    style.ItemSpacing = ImVec2(10, 9);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.ScrollbarSize = 12.0f;
    style.GrabMinSize = 12.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.PopupBorderSize = 1.0f;
    style.SeparatorTextBorderSize = 1.0f;

    ImVec4 *c = style.Colors;
    const ImVec4 bg(0.067f, 0.071f, 0.090f, 1.0f);
    const ImVec4 panel(0.102f, 0.110f, 0.137f, 1.0f);
    const ImVec4 frame(0.145f, 0.153f, 0.188f, 1.0f);
    const ImVec4 frame_hover(0.188f, 0.196f, 0.243f, 1.0f);
    c[ImGuiCol_Text] = ImVec4(0.92f, 0.93f, 0.96f, 1.0f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.52f, 0.60f, 1.0f);
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.125f, 0.155f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(1.0f, 1.0f, 1.0f, 0.06f);
    c[ImGuiCol_FrameBg] = frame;
    c[ImGuiCol_FrameBgHovered] = frame_hover;
    c[ImGuiCol_FrameBgActive] = Hsv(accent_hue, 0.35f, 0.35f);
    c[ImGuiCol_TitleBg] = panel;
    c[ImGuiCol_TitleBgActive] = panel;
    c[ImGuiCol_MenuBarBg] = panel;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.10f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1, 1, 1, 0.18f);
    c[ImGuiCol_ScrollbarGrabActive] = Hsv(accent_hue, 0.5f, 0.8f);
    c[ImGuiCol_CheckMark] = Hsv(accent_hue, 0.55f, 1.0f);
    c[ImGuiCol_SliderGrab] = Hsv(accent_hue, 0.55f, 0.95f);
    c[ImGuiCol_SliderGrabActive] = Hsv(accent_hue, 0.45f, 1.0f);
    c[ImGuiCol_Button] = frame;
    c[ImGuiCol_ButtonHovered] = frame_hover;
    c[ImGuiCol_ButtonActive] = Hsv(accent_hue, 0.4f, 0.45f);
    c[ImGuiCol_Header] = Hsv(accent_hue, 0.45f, 0.30f, 0.8f);
    c[ImGuiCol_HeaderHovered] = Hsv(accent_hue, 0.45f, 0.38f, 0.9f);
    c[ImGuiCol_HeaderActive] = Hsv(accent_hue, 0.45f, 0.45f, 1.0f);
    c[ImGuiCol_Separator] = ImVec4(1, 1, 1, 0.07f);
    c[ImGuiCol_Tab] = frame;
    c[ImGuiCol_TabHovered] = Hsv(accent_hue, 0.45f, 0.45f);
    c[ImGuiCol_TabSelected] = Hsv(accent_hue, 0.5f, 0.40f);
    c[ImGuiCol_PlotHistogram] = Hsv(accent_hue, 0.55f, 0.95f);
    c[ImGuiCol_TableHeaderBg] = frame;
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
    c[ImGuiCol_TextSelectedBg] = Hsv(accent_hue, 0.5f, 0.6f, 0.45f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.55f);
    c[ImGuiCol_NavCursor] = Hsv(accent_hue, 0.5f, 1.0f);
    style.ScaleAllSizes(scale);
    ImGui::GetStyle() = style;
}

ImVec4 Accent(float alpha, float value)
{
    return Hsv(accentHue, 0.58f, value, alpha);
}

ImU32 AccentU32(float alpha, float value)
{
    return ImGui::ColorConvertFloat4ToU32(Accent(alpha, value));
}

ImVec4 KindColor(ToastKind kind)
{
    switch (kind)
    {
    case ToastKind::Success:
        return ImVec4(0.30f, 0.82f, 0.55f, 1.0f);
    case ToastKind::Warning:
        return ImVec4(0.98f, 0.73f, 0.28f, 1.0f);
    case ToastKind::Error:
        return ImVec4(0.96f, 0.36f, 0.40f, 1.0f);
    case ToastKind::Info:
        break;
    }
    return Accent(1.0f, 1.0f);
}

ImVec4 TextMuted()
{
    return ImVec4(0.60f, 0.62f, 0.70f, 1.0f);
}

void PushFontSize(float size)
{
    ImGui::PushFont(nullptr, size);
}

void PopFontSize()
{
    ImGui::PopFont();
}

bool PrimaryButton(const char *label, ImVec2 size, bool enabled)
{
    return StyledButton(label, size, enabled, Accent(1.0f, 0.72f), Accent(1.0f, 0.82f), Accent(1.0f, 0.62f), ImVec4(1, 1, 1, 1));
}

bool SecondaryButton(const char *label, ImVec2 size, bool enabled)
{
    const auto &c = ImGui::GetStyle().Colors;
    return StyledButton(label, size, enabled, c[ImGuiCol_Button], c[ImGuiCol_ButtonHovered], c[ImGuiCol_ButtonActive], c[ImGuiCol_Text]);
}

bool DangerButton(const char *label, ImVec2 size, bool enabled)
{
    return StyledButton(label, size, enabled, ImVec4(0.55f, 0.16f, 0.20f, 1.0f), ImVec4(0.70f, 0.22f, 0.26f, 1.0f), ImVec4(0.45f, 0.12f, 0.16f, 1.0f), ImVec4(1, 1, 1, 1));
}

bool RecordButton(const char *id, float radius, bool active, bool armed)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size(radius * 2.0f, radius * 2.0f);
    const bool clicked = ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 center(pos.x + radius, pos.y + radius);
    const float t = static_cast<float>(ImGui::GetTime());
    if (active || armed)
    {
        const float pulse = 0.5f + 0.5f * std::sin(t * (active ? 6.0f : 3.0f));
        draw->AddCircleFilled(center, radius * (1.0f + 0.08f * pulse), IM_COL32(230, 60, 80, static_cast<int>(40 + 50 * pulse)), 48);
    }
    draw->AddCircleFilled(center, radius * 0.92f, hovered ? IM_COL32(52, 54, 66, 255) : IM_COL32(40, 42, 52, 255), 48);
    draw->AddCircle(center, radius * 0.92f, IM_COL32(255, 255, 255, 30), 48, 2.0f);
    if (active)
    {
        const float s = radius * 0.32f;
        draw->AddRectFilled(ImVec2(center.x - s, center.y - s), ImVec2(center.x + s, center.y + s), IM_COL32(240, 70, 90, 255), 4.0f);
    }
    else
    {
        draw->AddCircleFilled(center, radius * 0.42f, armed ? IM_COL32(255, 140, 90, 255) : IM_COL32(235, 64, 84, 255), 48);
    }
    return clicked;
}

bool BeginCard(const char *id, ImVec2 size, bool highlighted)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
    ImGui::PushStyleColor(ImGuiCol_Border, highlighted ? Accent(0.55f) : ImVec4(1, 1, 1, 0.06f));
    const bool open = ImGui::BeginChild(id, size, ImGuiChildFlags_Borders | (size.y <= 0.0f ? ImGuiChildFlags_AutoResizeY : 0), ImGuiWindowFlags_None);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetWindowPos();
    const ImVec2 p1(p0.x + ImGui::GetWindowWidth(), p0.y + std::min(ImGui::GetWindowHeight(), 120.0f));
    draw->AddRectFilledMultiColor(p0, p1, IM_COL32(255, 255, 255, 8), IM_COL32(255, 255, 255, 4), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0));
    return open;
}

void EndCard()
{
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void Title(const char *text)
{
    PushFontSize(ImGui::GetStyle().FontSizeBase * 1.75f);
    ImGui::TextUnformatted(text);
    PopFontSize();
}

void Heading(const char *text)
{
    PushFontSize(ImGui::GetStyle().FontSizeBase * 1.2f);
    ImGui::TextUnformatted(text);
    PopFontSize();
}

void Muted(const char *text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, TextMuted());
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

void MutedWrapped(const char *text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, TextMuted());
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void Pill(const char *text, ToastKind kind)
{
    const ImVec4 color = KindColor(kind);
    const ImVec2 text_size = ImGui::CalcTextSize(text);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 padding(8, 3);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(pos, ImVec2(pos.x + text_size.x + padding.x * 2, pos.y + text_size.y + padding.y * 2), ImGui::ColorConvertFloat4ToU32(ImVec4(color.x, color.y, color.z, 0.18f)), 20.0f);
    draw->AddText(ImVec2(pos.x + padding.x, pos.y + padding.y), ImGui::ColorConvertFloat4ToU32(color), text);
    ImGui::Dummy(ImVec2(text_size.x + padding.x * 2, text_size.y + padding.y * 2));
}

void HelpMarker(const char *text)
{
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip())
    {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

int Waveform(const char *id, const AudioBuffer &audio, ImVec2 size, ImU32 color, const std::vector<WaveformMarker> &markers, const std::vector<WaveformRegion> &regions, float playhead_seconds, bool drag_markers, float *dragged_seconds)
{
    if (size.x <= 0.0f)
    {
        size.x = ImGui::GetContentRegionAvail().x;
    }
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 end(pos.x + size.x, pos.y + size.y);
    draw->AddRectFilled(pos, end, IM_COL32(14, 15, 20, 255), 8.0f);
    const float mid = pos.y + size.y * 0.5f;
    draw->AddLine(ImVec2(pos.x, mid), ImVec2(end.x, mid), IM_COL32(255, 255, 255, 18));
    const double duration = DurationSeconds(audio);
    if (audio.samples.empty() || duration <= 0.0)
    {
        draw->AddText(ImVec2(pos.x + 12, mid - ImGui::GetFontSize() * 0.5f), IM_COL32(150, 150, 170, 255), "No audio");
        return -1;
    }
    auto x_of = [&](float seconds) { return pos.x + static_cast<float>(seconds / duration) * size.x; };
    for (const auto &region : regions)
    {
        draw->AddRectFilled(ImVec2(x_of(region.startSeconds), pos.y), ImVec2(x_of(region.endSeconds), end.y), region.color);
    }
    const int columns = std::max(1, static_cast<int>(size.x));
    const size_t count = audio.samples.size();
    const float half = size.y * 0.46f;
    const ImU32 fill = (color & 0x00FFFFFF) | (static_cast<ImU32>(150) << 24);
    for (int x = 0; x < columns; ++x)
    {
        const size_t a = static_cast<size_t>(static_cast<double>(x) / columns * count);
        const size_t b = std::max(a + 1, static_cast<size_t>(static_cast<double>(x + 1) / columns * count));
        float lo = 0.0f;
        float hi = 0.0f;
        double sum = 0.0;
        for (size_t i = a; i < std::min(b, count); ++i)
        {
            lo = std::min(lo, audio.samples[i]);
            hi = std::max(hi, audio.samples[i]);
            sum += audio.samples[i] * audio.samples[i];
        }
        const float rms = static_cast<float>(std::sqrt(sum / std::max<size_t>(1, b - a)));
        const float px = pos.x + x;
        draw->AddLine(ImVec2(px, mid - hi * half), ImVec2(px, mid - lo * half + 1.0f), fill);
        draw->AddLine(ImVec2(px, mid - rms * half), ImVec2(px, mid + rms * half + 1.0f), color);
    }
    int dragging = -1;
    for (size_t i = 0; i < markers.size(); ++i)
    {
        const float x = x_of(markers[i].seconds);
        draw->AddLine(ImVec2(x, pos.y), ImVec2(x, end.y), markers[i].color, 2.0f);
        if (markers[i].label)
        {
            draw->AddText(ImVec2(x + 3, pos.y + 2 + (i % 3) * ImGui::GetFontSize()), markers[i].color, markers[i].label);
        }
    }
    if (drag_markers && ImGui::IsItemActive() && dragged_seconds)
    {
        static int active_marker = -1;
        if (ImGui::IsItemActivated())
        {
            active_marker = -1;
            float best = 12.0f;
            const float mouse = ImGui::GetIO().MouseClickedPos[0].x;
            for (size_t i = 0; i < markers.size(); ++i)
            {
                const float d = std::fabs(x_of(markers[i].seconds) - mouse);
                if (d < best)
                {
                    best = d;
                    active_marker = static_cast<int>(i);
                }
            }
        }
        if (active_marker >= 0)
        {
            const float mouse_x = std::clamp(ImGui::GetIO().MousePos.x, pos.x, end.x);
            *dragged_seconds = static_cast<float>((mouse_x - pos.x) / size.x * duration);
            dragging = active_marker;
        }
    }
    if (playhead_seconds >= 0.0f)
    {
        const float x = x_of(playhead_seconds);
        draw->AddLine(ImVec2(x, pos.y), ImVec2(x, end.y), IM_COL32(255, 255, 255, 200), 1.5f);
    }
    return dragging;
}

void Scope(const char *id, const std::vector<float> &mins, const std::vector<float> &maxs, ImVec2 size, ImU32 color)
{
    if (size.x <= 0.0f)
    {
        size.x = ImGui::GetContentRegionAvail().x;
    }
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 end(pos.x + size.x, pos.y + size.y);
    draw->AddRectFilled(pos, end, IM_COL32(14, 15, 20, 255), 8.0f);
    const float mid = pos.y + size.y * 0.5f;
    draw->AddLine(ImVec2(pos.x, mid), ImVec2(end.x, mid), IM_COL32(255, 255, 255, 18));
    const size_t n = std::min(mins.size(), maxs.size());
    if (n == 0)
    {
        return;
    }
    const float half = size.y * 0.46f;
    const float step = size.x / n;
    for (size_t i = 0; i < n; ++i)
    {
        // Display gain so quiet speech is still visible; the meter shows true levels.
        const float lo = std::max(-1.0f, mins[i] * 2.0f);
        const float hi = std::min(1.0f, maxs[i] * 2.0f);
        const float x = pos.x + i * step;
        const float age = static_cast<float>(i) / n;
        const ImU32 c = (color & 0x00FFFFFF) | (static_cast<ImU32>(60 + 195 * age) << 24);
        draw->AddRectFilled(ImVec2(x, mid - hi * half), ImVec2(x + std::max(1.0f, step - 0.5f), mid - lo * half + 1.0f), c);
    }
}

void LevelMeter(const char *id, float peak_db, float rms_db, bool clipping, ImVec2 size)
{
    if (size.x <= 0.0f)
    {
        size.x = ImGui::GetContentRegionAvail().x;
    }
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 end(pos.x + size.x, pos.y + size.y);
    draw->AddRectFilled(pos, end, IM_COL32(14, 15, 20, 255), size.y * 0.5f);
    const float min_db = -60.0f;
    auto x_of = [&](float db) { return pos.x + std::clamp((db - min_db) / -min_db, 0.0f, 1.0f) * size.x; };
    const float rms_x = x_of(rms_db);
    const float green_end = x_of(-18.0f);
    const float yellow_end = x_of(-6.0f);
    const ImU32 green = IM_COL32(70, 205, 140, 255);
    const ImU32 yellow = IM_COL32(245, 200, 70, 255);
    const ImU32 red = IM_COL32(240, 80, 90, 255);
    const float inset = 3.0f;
    const float y0 = pos.y + inset;
    const float y1 = end.y - inset;
    if (rms_x > pos.x)
    {
        draw->AddRectFilledMultiColor(ImVec2(pos.x + inset, y0), ImVec2(std::min(rms_x, green_end), y1), IM_COL32(40, 150, 110, 255), green, green, IM_COL32(40, 150, 110, 255));
        if (rms_x > green_end)
        {
            draw->AddRectFilledMultiColor(ImVec2(green_end, y0), ImVec2(std::min(rms_x, yellow_end), y1), green, yellow, yellow, green);
        }
        if (rms_x > yellow_end)
        {
            draw->AddRectFilledMultiColor(ImVec2(yellow_end, y0), ImVec2(rms_x, y1), yellow, red, red, yellow);
        }
    }
    const float peak_x = x_of(peak_db);
    draw->AddLine(ImVec2(peak_x, y0), ImVec2(peak_x, y1), peak_db > -6.0f ? red : IM_COL32(255, 255, 255, 220), 2.0f);
    for (float db : {-48.0f, -36.0f, -24.0f, -18.0f, -12.0f, -6.0f, -3.0f})
    {
        const float x = x_of(db);
        draw->AddLine(ImVec2(x, end.y - 4), ImVec2(x, end.y), IM_COL32(255, 255, 255, 50));
    }
    if (clipping)
    {
        draw->AddRectFilled(ImVec2(end.x - 46, pos.y), end, red, size.y * 0.5f);
        draw->AddText(ImVec2(end.x - 40, pos.y + (size.y - ImGui::GetFontSize()) * 0.5f), IM_COL32(255, 255, 255, 255), "CLIP");
    }
}

void Progress(float fraction, ImVec2 size, const char *overlay)
{
    if (size.x <= 0.0f)
    {
        size.x = ImGui::GetContentRegionAvail().x;
    }
    if (size.y <= 0.0f)
    {
        size.y = 8.0f;
    }
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 end(pos.x + size.x, pos.y + size.y);
    draw->AddRectFilled(pos, end, IM_COL32(255, 255, 255, 18), size.y * 0.5f);
    const float f = std::clamp(fraction, 0.0f, 1.0f);
    if (f > 0.0f)
    {
        draw->AddRectFilledMultiColor(pos, ImVec2(pos.x + std::max(size.y, size.x * f), end.y), AccentU32(1.0f, 0.75f), AccentU32(1.0f, 1.0f), AccentU32(1.0f, 1.0f), AccentU32(1.0f, 0.75f));
    }
    if (overlay)
    {
        const ImVec2 text = ImGui::CalcTextSize(overlay);
        if (size.y >= text.y)
        {
            draw->AddText(ImVec2(pos.x + (size.x - text.x) * 0.5f, pos.y + (size.y - text.y) * 0.5f), IM_COL32(255, 255, 255, 230), overlay);
        }
    }
}

void ScoreBadge(int score, Verdict verdict)
{
    char text[48];
    std::snprintf(text, sizeof(text), "%s  %d/100", verdict == Verdict::Accepted ? "Good" : verdict == Verdict::NeedsReview ? "Review" : "Retry", score);
    Pill(text, verdict == Verdict::Accepted ? ToastKind::Success : verdict == Verdict::NeedsReview ? ToastKind::Warning : ToastKind::Error);
}

bool ConfirmModal(const char *title, const std::string &message, bool *open, const char *confirm_label)
{
    bool confirmed = false;
    if (*open && !ImGui::IsPopupOpen(title))
    {
        ImGui::OpenPopup(title);
    }
    ImGui::SetNextWindowSize(ImVec2(440, 0), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize))
    {
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::Spacing();
        if (DangerButton(confirm_label, ImVec2(140, 0)))
        {
            confirmed = true;
            *open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (SecondaryButton("Cancel", ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            *open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    return confirmed;
}

void DrawToasts(AppContext &app)
{
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    float y = viewport->WorkPos.y + viewport->WorkSize.y - 20.0f;
    app.toasts.erase(std::remove_if(app.toasts.begin(), app.toasts.end(), [&](const Toast &t) { return app.time - t.createdAt > (t.kind == ToastKind::Error ? 9.0 : 5.0); }), app.toasts.end());
    int index = 0;
    for (auto it = app.toasts.rbegin(); it != app.toasts.rend(); ++it, ++index)
    {
        const float width = std::min(460.0f, viewport->WorkSize.x - 40.0f);
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 20.0f, y), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
        ImGui::SetNextWindowSize(ImVec2(width, 0));
        const double age = app.time - it->createdAt;
        ImGui::SetNextWindowBgAlpha(static_cast<float>(std::min(1.0, age * 6.0)) * 0.96f);
        char name[32];
        std::snprintf(name, sizeof(name), "##toast%d", index);
        ImGui::PushStyleColor(ImGuiCol_Border, KindColor(it->kind));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PushStyleColor(ImGuiCol_Text, KindColor(it->kind));
        ImGui::TextUnformatted(it->kind == ToastKind::Success ? "Done" : it->kind == ToastKind::Warning ? "Attention" : it->kind == ToastKind::Error ? "Problem" : "Info");
        ImGui::PopStyleColor();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(it->text.c_str());
        ImGui::PopTextWrapPos();
        y -= ImGui::GetWindowHeight() + 8.0f;
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
}

void BusyOverlay(AppContext &app)
{
    if (!app.jobs.Busy())
    {
        return;
    }
    const std::string label = app.jobs.CurrentLabel();
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + 18.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::Begin("##busy", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    const float t = static_cast<float>(ImGui::GetTime());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float r = ImGui::GetFontSize() * 0.45f;
    ImDrawList *draw = ImGui::GetWindowDrawList();
    draw->PathArcTo(ImVec2(p.x + r, p.y + ImGui::GetFontSize() * 0.5f), r, t * 6.0f, t * 6.0f + 4.2f, 24);
    draw->PathStroke(AccentU32(), 0, 2.5f);
    ImGui::Dummy(ImVec2(r * 2.0f, ImGui::GetFontSize()));
    ImGui::SameLine();
    ImGui::Text("%s", label.empty() ? "Working..." : label.c_str());
    ImGui::End();
}

const char *ScreenName(Screen screen)
{
    switch (screen)
    {
    case Screen::Home:
        return "Home";
    case Screen::Wizard:
        return "New Voicebank";
    case Screen::Manager:
        return "Voicebank Studio";
    case Screen::Recording:
        return "Recording Studio";
    case Screen::Processing:
        return "Audio Processing";
    case Screen::Editor:
        return "Voicebank Editor";
    case Screen::Singing:
        return "Singing Preview";
    case Screen::Dialogue:
        return "Retro Dialogue Studio";
    case Screen::Export:
        return "Export";
    case Screen::Settings:
        return "Settings";
    case Screen::About:
        return "About";
    }
    return "";
}
} // namespace myvoice::ui
