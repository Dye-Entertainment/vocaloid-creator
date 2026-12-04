#include "app/studio_application.h"
#include "app/screens.h"
#include "app/ui.h"
#include "core/file_utils.h"
#include "graphics/graphics_api.h"
#include "opengl/graphics/graphics_api.h"
#include "platform/platform.h"
#include "sdl/window/window_backend.h"
#include "sdl/window/window_manager_backend.h"
#include "utils/logger.h"
#include "window/window_manager.h"

#include <SDL3/SDL.h>
#include <glad/glad.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <cstdlib>
#include <chrono>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#endif

#ifndef MYVOICE_RESOURCE_DIR
#define MYVOICE_RESOURCE_DIR "resources"
#endif

namespace myvoice
{
namespace
{
#ifdef __EMSCRIPTEN__
void FrameCallback(void *application)
{
    static_cast<StudioApplication *>(application)->Frame();
}

EM_JS(void, NotifyPageReady, (), {
    if (typeof Module.onMyVoiceReady === 'function')
    {
        Module.onMyVoiceReady();
    }
});
#endif

double NowSeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct NavItem
{
    Screen screen;
    const char *label;
    const char *hint;
};

const NavItem NAV_ITEMS[] = {
    {Screen::Home, "Home", "Start page"},
    {Screen::Manager, "Voicebank Studio", "Create, open and manage voicebanks"},
    {Screen::Recording, "Recording Studio", "Guided phoneme recording"},
    {Screen::Processing, "Audio Processing", "Cleanup settings, raw vs processed"},
    {Screen::Editor, "Voicebank Editor", "Takes, timing and approval"},
    {Screen::Singing, "Voice Preview", "Experimental: sing a melody or speak a sentence"},
    {Screen::Dialogue, "Retro Dialogue Studio", "RPG text sounds from your voice"},
    {Screen::Export, "Export", "Voicebank and sound exports"},
    {Screen::Settings, "Settings", "Audio devices and preferences"},
};
} // namespace

Bool StudioApplication::Initialize(const core::WindowInfo &window_info)
{
#ifdef __EMSCRIPTEN__
    SDL_SetHint(SDL_HINT_EMSCRIPTEN_KEYBOARD_ELEMENT, "#canvas");
#endif
    graphics::IGraphicsAPI::CreateInstance(new graphics::opengl::GraphicsAPI());
    ::window::Manager::CreateInstance(new ::window::Manager(new sdl::window::WindowManagerBackend()));
    if (!::window::Manager::GetInstance()->Initialize())
    {
        LOGERROR("MyVoice: failed to initialize the window manager");
        return false;
    }
    const auto handle = ::window::Manager::GetInstance()->CreateWindow(window_info.windowName, window_info.windowSize.x, window_info.windowSize.y);
    if (!handle.has_value())
    {
        LOGERROR("MyVoice: failed to create the main window");
        return false;
    }
    window = handle.value();
    const auto &engine_window = ::window::Manager::GetInstance()->GetWindow(window.value());
    auto *backend = static_cast<sdl::window::WindowBackend *>(engine_window.backend);
    sdlWindow = backend->sdlWindow;
    SDL_SetWindowResizable(sdlWindow, true);
    SDL_SetWindowMinimumSize(sdlWindow, 960, 640);

#ifdef __EMSCRIPTEN__
    if (!gladLoadGLES2Loader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress)))
#else
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress)))
#endif
    {
        LOGERROR("MyVoice: failed to load OpenGL functions");
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui_ImplSDL3_InitForOpenGL(sdlWindow, backend->renderContext);
#ifdef __EMSCRIPTEN__
    ImGui_ImplOpenGL3_Init("#version 300 es");
#else
    ImGui_ImplOpenGL3_Init("#version 330 core");
#endif
    const std::string font_path = std::string(MYVOICE_RESOURCE_DIR) + "/fonts/Roboto-Medium.ttf";
    ImFontConfig font_config;
    font_config.OversampleH = 2;
    if (!FileExists(font_path) || !io.Fonts->AddFontFromFileTTF(font_path.c_str(), 17.0f, &font_config))
    {
        LOGWARNING("MyVoice: %s not found, using the built-in font", font_path.c_str());
        io.Fonts->AddFontDefault();
    }
    ImGui::GetStyle().FontSizeBase = 17.0f;
    ui::ApplyTheme(app.settings.accentHue, 1.0f);
    imguiReady = true;

    ::window::Manager::GetInstance()->AddWindowMessageListener(
        [this](const ::window::WindowMessage message)
        {
            if (message.windowBackendName != "sdl")
            {
                return;
            }
            const auto *event = static_cast<const SDL_Event *>(message.backendData);
            ImGui_ImplSDL3_ProcessEvent(event);
            if (event->type == SDL_EVENT_QUIT || event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            {
                Quit();
            }
        }
    );

    if (!app.audio.Initialize())
    {
        app.Notify(app.audio.LastError(), ToastKind::Error);
    }
#ifndef __EMSCRIPTEN__
    app.audio.OpenOutput("");
#endif
    platform::InitPersistence();
    lastFrameTime = NowSeconds();
#ifdef __EMSCRIPTEN__
    NotifyPageReady();
#endif
    return true;
}

void StudioApplication::InitializeStorage()
{
    app.dataRoot = platform::DataRoot();
    EnsureDirectory(app.dataRoot);
    if (auto text = ReadTextFile(SettingsPath(app)))
    {
        app.settings = SettingsFromJson(*text);
    }
    else if (auto backup = ReadTextFile(SettingsPath(app) + ".bak"))
    {
        app.settings = SettingsFromJson(*backup);
    }
    ui::ApplyTheme(app.settings.accentHue, 1.0f);
    app.banks = std::make_unique<VoicebankStore>(JoinPath(app.dataRoot, "Voicebanks"));
    app.profiles = std::make_unique<DialogueProfileStore>(JoinPath(app.dataRoot, "DialogueProfiles"));
    const std::string custom_sets = JoinPath(app.dataRoot, "PhonemeSets");
    EnsureDirectory(custom_sets);
    app.phonemeSets = LoadPhonemeSets({std::string(MYVOICE_RESOURCE_DIR) + "/phonemes", custom_sets});
    app.storageReady = true;
    if (!app.settings.lastVoicebank.empty() && FileExists(app.settings.lastVoicebank))
    {
        app.OpenBank(app.settings.lastVoicebank);
    }
    if (!app.settings.outputDevice.empty())
    {
        app.audio.OpenOutput(app.settings.outputDevice);
    }
    app.audio.SetMonitoring(app.settings.monitorInput);
#ifndef __EMSCRIPTEN__
    if (const char *start = std::getenv("MYVOICE_START_SCREEN"))
    {
        for (int i = 0; i <= static_cast<int>(Screen::About); ++i)
        {
            if (std::string(ui::ScreenName(static_cast<Screen>(i))) == start)
            {
                app.screen = static_cast<Screen>(i);
            }
        }
    }
#endif
}

void StudioApplication::Update()
{
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop_arg(&FrameCallback, this, 0, 1);
#else
    while (canKeepRunning)
    {
        Frame();
    }
#endif
}

void StudioApplication::SyncCanvasSize()
{
#ifdef __EMSCRIPTEN__
    double css_width = 0.0;
    double css_height = 0.0;
    emscripten_get_element_css_size("#canvas", &css_width, &css_height);
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(sdlWindow, &width, &height);
    const int wanted_width = std::max(320, static_cast<int>(css_width));
    const int wanted_height = std::max(240, static_cast<int>(css_height));
    if (wanted_width != width || wanted_height != height)
    {
        SDL_SetWindowSize(sdlWindow, wanted_width, wanted_height);
    }
#endif
}

void StudioApplication::Frame()
{
    canKeepRunning &= ::window::Manager::GetInstance()->Update();
    const double now = NowSeconds();
    const double delta = std::clamp(now - lastFrameTime, 0.0, 0.25);
    lastFrameTime = now;
    app.time += delta;
    SyncCanvasSize();
    platform::Update(delta);
    if (!app.storageReady && platform::PersistenceReady())
    {
        InitializeStorage();
        if (platform::PersistenceDegraded())
        {
            app.Notify("Browser storage is not available (private window or storage blocked). Your work will not be kept after closing this tab - export it to keep it.", ToastKind::Warning);
        }
    }
    app.audio.Update(delta);
    app.jobs.Poll();
    if (app.storageReady)
    {
        UpdateRecording(app, delta);
        UpdateDialogue(app, delta);
    }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    DrawLayout();
    ImGui::Render();

    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(sdlWindow, &width, &height);
    glViewport(0, 0, std::max(width, 1), std::max(height, 1));
    glClearColor(0.067f, 0.071f, 0.090f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    ::window::Manager::GetInstance()->SwapBuffers();
}

void StudioApplication::DrawLayout()
{
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    if (!app.storageReady)
    {
        const ImVec2 size = ImGui::GetContentRegionAvail();
        ImGui::SetCursorPos(ImVec2(size.x * 0.5f - 120, size.y * 0.5f - 20));
        ui::Heading("Loading your studio...");
        ImGui::End();
        return;
    }
    DrawSidebar();
    ImGui::SameLine(0, 0);
    DrawContent();
    ImGui::End();
    ui::DrawToasts(app);
    ui::BusyOverlay(app);
}

void StudioApplication::DrawSidebar()
{
    const float width = 250.0f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.086f, 0.090f, 0.114f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 18));
    ImGui::BeginChild("##sidebar", ImVec2(width, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float r = 15.0f;
        draw->AddCircleFilled(ImVec2(p.x + r, p.y + r), r, ui::AccentU32(1.0f, 0.85f), 32);
        for (int i = 0; i < 5; ++i)
        {
            const float h = (i == 2 ? 14.0f : i % 2 ? 10.0f : 6.0f);
            const float x = p.x + r - 8.0f + i * 4.0f;
            draw->AddLine(ImVec2(x, p.y + r - h * 0.5f), ImVec2(x, p.y + r + h * 0.5f), IM_COL32(255, 255, 255, 235), 2.0f);
        }
        ImGui::Dummy(ImVec2(r * 2.0f, r * 2.0f));
        ImGui::SameLine();
        ImGui::BeginGroup();
        ui::PushFontSize(22.0f);
        ImGui::TextUnformatted("MyVoice");
        ui::PopFontSize();
        ui::Muted("Vocaloid Creator Studio");
        ImGui::EndGroup();
    }
    ImGui::Dummy(ImVec2(0, 10));
    for (const auto &item : NAV_ITEMS)
    {
        const bool selected = app.screen == item.screen || (item.screen == Screen::Manager && app.screen == Screen::Wizard) || (item.screen == Screen::Home && app.screen == Screen::About);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));
        ImGui::PushID(item.label);
        if (ImGui::Selectable("##nav", selected, ImGuiSelectableFlags_None, ImVec2(0, 34)))
        {
            app.Navigate(item.screen);
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetItemTooltip("%s", item.hint);
        }
        ImGui::PopID();
        ImGui::PopStyleVar();
        if (selected)
        {
            draw->AddRectFilled(ImVec2(p.x - 14, p.y + 6), ImVec2(p.x - 10, p.y + 28), ui::AccentU32(), 2.0f);
        }
        draw->AddCircleFilled(ImVec2(p.x + 10, p.y + 17), 3.5f, selected ? ui::AccentU32() : IM_COL32(255, 255, 255, 60));
        draw->AddText(ImVec2(p.x + 24, p.y + 17 - ImGui::GetFontSize() * 0.5f), selected ? IM_COL32(255, 255, 255, 255) : IM_COL32(200, 202, 215, 255), item.label);
    }

    const float bottom_height = 170.0f;
    const float available = ImGui::GetContentRegionAvail().y;
    if (available > bottom_height)
    {
        ImGui::Dummy(ImVec2(0, available - bottom_height));
    }
    ImGui::Separator();
    if (app.bank)
    {
        ui::Muted("Open voicebank");
        ImGui::TextUnformatted(app.bank->name.c_str());
        const Completion completion = ComputeCompletion(*app.bank);
        char overlay[64];
        std::snprintf(overlay, sizeof(overlay), "%d / %d approved", completion.approved, completion.total);
        ui::Progress(completion.Fraction(), ImVec2(-1, 6));
        ui::Muted(overlay);
    }
    else
    {
        ui::Muted("No voicebank open");
        if (ui::SecondaryButton("Create voicebank", ImVec2(-1, 0)))
        {
            app.wizard = WizardState{};
            app.Navigate(Screen::Wizard);
        }
    }
    ImGui::Dummy(ImVec2(0, 4));
    {
        const bool open = app.audio.InputOpen();
        const bool lost = app.audio.InputLost();
        const ImU32 dot = !open ? IM_COL32(120, 120, 135, 255) : lost || app.audio.InputStalled() ? IM_COL32(240, 80, 90, 255) : IM_COL32(70, 205, 140, 255);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        draw->AddCircleFilled(ImVec2(p.x + 5, p.y + ImGui::GetFontSize() * 0.5f), 4.0f, dot);
        ImGui::Dummy(ImVec2(12, ImGui::GetFontSize()));
        ImGui::SameLine();
        if (!open)
        {
            ui::Muted("Microphone off");
        }
        else if (lost)
        {
            ImGui::TextColored(ui::KindColor(ToastKind::Error), "Microphone disconnected");
        }
        else if (app.audio.InputStalled())
        {
            ImGui::TextColored(ui::KindColor(ToastKind::Warning), "Waiting for microphone");
        }
        else
        {
            const std::string name = app.audio.InputName().empty() ? "Microphone on" : app.audio.InputName();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 200);
            ImGui::TextUnformatted(name.substr(0, 40).c_str());
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void StudioApplication::DrawContent()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28, 22));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild("##content", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);
    {
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        const float w = ImGui::GetWindowWidth();
        draw->AddRectFilledMultiColor(p, ImVec2(p.x + w, p.y + 180), ui::AccentU32(0.10f, 0.6f), ui::AccentU32(0.02f, 0.6f), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));
    }
    switch (app.screen)
    {
    case Screen::Home:
        DrawHome(app);
        break;
    case Screen::Wizard:
        DrawWizard(app);
        break;
    case Screen::Manager:
        DrawManager(app);
        break;
    case Screen::Recording:
        DrawRecording(app);
        break;
    case Screen::Processing:
        DrawProcessing(app);
        break;
    case Screen::Editor:
        DrawEditor(app);
        break;
    case Screen::Singing:
        DrawSinging(app);
        break;
    case Screen::Dialogue:
        DrawDialogue(app);
        break;
    case Screen::Export:
        DrawExport(app);
        break;
    case Screen::Settings:
        DrawSettings(app);
        break;
    case Screen::About:
        DrawAbout(app);
        break;
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void StudioApplication::Destroy()
{
    if (app.storageReady)
    {
        if (app.bank)
        {
            app.SaveBank();
        }
        app.SaveSettings();
    }
    app.audio.Shutdown();
    if (imguiReady)
    {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        imguiReady = false;
    }
}
} // namespace myvoice
