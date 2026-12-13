// SPDX-License-Identifier: MIT
#include "application.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_tray.h>
#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl3.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>

#include "app/window.h"
#include "launcher/launcher.h"
#include "ui/launcher_view.h"

namespace spatula
{
#define GLCALL(CALL) do { CALL; } while (false)

static auto reportError(const char* operation) -> int
{
    SDL_Log("%s: %s", operation, SDL_GetError());
    return 1;
}

static auto isInteractionEvent(const SDL_Event& event) -> bool
{
    return
        event.type == SDL_EVENT_MOUSE_MOTION ||
        event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
        event.type == SDL_EVENT_MOUSE_BUTTON_UP ||
        event.type == SDL_EVENT_MOUSE_WHEEL ||
        event.type == SDL_EVENT_KEY_DOWN ||
        event.type == SDL_EVENT_KEY_UP ||
        event.type == SDL_EVENT_TEXT_INPUT ||
        event.type == SDL_EVENT_FINGER_DOWN ||
        event.type == SDL_EVENT_FINGER_UP ||
        event.type == SDL_EVENT_FINGER_MOTION ||
        event.type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
        event.type == SDL_EVENT_WINDOW_MOVED ||
        event.type == SDL_EVENT_WINDOW_RESIZED;
}

static auto getFrameIntervalMs(
    const Launcher& launcher,
    const WindowState& state,
    SDL_Window* window,
    const Uint64 now
) -> Uint32
{
    const auto flags = SDL_GetWindowFlags(window);

    if (
        state.m_hiddenToTray ||
        (flags & SDL_WINDOW_HIDDEN) != 0 ||
        (flags & SDL_WINDOW_MINIMIZED) != 0
    )
    {
        return 500;
    }

    if (launcher.m_runtimePhase == RuntimePhase::DOWNLOADING)
        return 34;

    if (now - state.m_lastInteractionMs < 1500)
        return 17;

    // 静止界面降低到 10 FPS，显著减少空闲CPU/GPU唤醒。
    return 100;
}

auto runApplication(int argc, char** argv) -> int
{
    // 小窗口始终由桌面合成器处理，避免触发X11 合成绕过。
    SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
    if (!SDL_Init(SDL_INIT_VIDEO))
        return reportError("SDL_Init");

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);

    Launcher launcher;
    WindowState state;
    LauncherView view;
    state.m_lastInteractionMs = SDL_GetTicks();

    const char* basePath = SDL_GetBasePath();
    initializeLauncher(launcher, basePath ? basePath : "", argc > 1 ? argv[1] : nullptr);
    const auto directory = launcher.m_config.parent_path();

    auto localeDirectory = std::filesystem::path(basePath ? basePath : "") / "../share/spatula-launcher/locales";
    if (!std::filesystem::is_regular_file(localeDirectory / "zh_CN.lang"))
        localeDirectory = std::filesystem::path(SPATULA_SOURCE_DIR) / "locales";
    g_localization.initialize(localeDirectory, directory);
    view.m_language = g_localization.getLanguage();

    constexpr int defaultWidth = 960;
    constexpr int defaultHeight = 720;
    auto* window = SDL_CreateWindow(
        g_localization.get("app.title"),
        defaultWidth,
        defaultHeight,
        SDL_WINDOW_OPENGL |
        SDL_WINDOW_RESIZABLE |
        SDL_WINDOW_HIGH_PIXEL_DENSITY |
        SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIDDEN | SDL_WINDOW_TRANSPARENT
    );

    if (!window)
        return reportError("SDL_CreateWindow");

    const auto display = SDL_GetDisplayForWindow(window);
    if (!SDL_SetWindowHitTest(window, hitTest, nullptr))
        SDL_Log("无法启用窗口拖拽: %s", SDL_GetError());

    const float density = std::max(1.0f, SDL_GetWindowPixelDensity(window));
    const float initialScale = std::max(1.0f, SDL_GetWindowDisplayScale(window) / density);
    float width = defaultWidth * initialScale;
    float height = defaultHeight * initialScale;
    SDL_Rect usable{};
    const bool hasUsableBounds = SDL_GetDisplayUsableBounds(display, &usable);
    if (hasUsableBounds)
    {
        width = std::min(width, usable.w * 0.9f);
        height = std::min(height, usable.h * 0.9f);
    }

    int windowWidth = std::max(1, static_cast<int>(std::lround(width)));
    int windowHeight = std::max(1, static_cast<int>(std::lround(height)));
    const int minimumWidth = std::min(windowWidth, 640);
    const int minimumHeight = std::min(windowHeight, 360);
    int savedWidth = 0;
    int savedHeight = 0;
    if ((std::ifstream(directory / "window-size") >> savedWidth >> savedHeight) &&
        savedWidth > 0 && savedHeight > 0)
    {
        const int maximumWidth = hasUsableBounds ? std::max(minimumWidth, usable.w) : 16384;
        const int maximumHeight = hasUsableBounds ? std::max(minimumHeight, usable.h) : 16384;
        windowWidth = std::clamp(savedWidth, minimumWidth, maximumWidth);
        windowHeight = std::clamp(savedHeight, minimumHeight, maximumHeight);
    }
    SDL_SetWindowMinimumSize(window, minimumWidth, minimumHeight);
    SDL_SetWindowSize(window, windowWidth, windowHeight);
    if (hasUsableBounds)
        SDL_SetWindowPosition(window, usable.x + (usable.w - windowWidth) / 2,
            usable.y + (usable.h - windowHeight) / 2);
    else
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(display),
            SDL_WINDOWPOS_CENTERED_DISPLAY(display));

    const auto context = SDL_GL_CreateContext(window);

    if (!context)
        return reportError("SDL_GL_CreateContext");

    SDL_GL_SetSwapInterval(1);

    ImGui::CreateContext();

    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    ImGui::StyleColorsDark();

    auto& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(24.0f, 20.0f);
    style.ItemSpacing = ImVec2(10.0f, 10.0f);
    style.FramePadding = ImVec2(10.0f, 7.0f);
    style.WindowRounding = 8.0f;
    style.FrameRounding = 5.0f;
    style.ChildRounding = 8.0f;
    style.TabRounding = 5.0f;
    style.PopupRounding = 8.0f;
    style.GrabRounding = 5.0f;
    style.ScrollbarRounding = 5.0f;
    style.SelectableTextAlign = ImVec2(0.5f, 0.5f);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.065f, 0.078f, 0.105f, 1.0f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0.04f, 0.047f, 0.065f, 1.0f);
    style.Colors[ImGuiCol_PlotHistogram] = ImVec4(0.65f, 0.47f, 0.21f, 1.0f);

    const auto applyTheme = [&style](const bool& day) -> void
    {
        if (!day)
        {
            ImGui::StyleColorsDark(&style);
            style.Colors[ImGuiCol_WindowBg] = ImVec4(0.065f, 0.078f, 0.105f, 1.0f);
            style.Colors[ImGuiCol_ChildBg] = ImVec4(0.04f, 0.047f, 0.065f, 1.0f);
            style.Colors[ImGuiCol_PlotHistogram] = ImVec4(0.65f, 0.47f, 0.21f, 1.0f);
            return;
        }

        ImGui::StyleColorsLight(&style);
        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.94f, 0.95f, 0.97f, 1.0f);
        style.Colors[ImGuiCol_ChildBg] = ImVec4(0.98f, 0.98f, 0.99f, 1.0f);
        style.Colors[ImGuiCol_Header] = ImVec4(0.85f, 0.88f, 0.92f, 1.0f);
        style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.78f, 0.82f, 0.88f, 1.0f);
        style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.70f, 0.76f, 0.84f, 1.0f);
        style.Colors[ImGuiCol_Button] = ImVec4(0.87f, 0.89f, 0.92f, 1.0f);
        style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.79f, 0.83f, 0.89f, 1.0f);
        style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.72f, 0.77f, 0.85f, 1.0f);
        style.Colors[ImGuiCol_PlotHistogram] = ImVec4(0.72f, 0.49f, 0.18f, 1.0f);
    };
    const ImGuiStyle baseStyle = style;

    const char* fontPath = std::getenv("SPATULA_FONT");

    if (!fontPath)
        fontPath = "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc";

    ImFont* font = nullptr;
    if (std::filesystem::is_regular_file(fontPath))
        font = io.Fonts->AddFontFromFileTTF(fontPath, 21.0f);

    ImGui_ImplSDL3_InitForOpenGL(window, context);

    if (!ImGui_ImplOpenGL3_Init("#version 330"))
        return reportError("ImGui OpenGL initialization");

    std::string theme;
    std::ifstream(directory / "theme") >> theme;
    view.m_dayTheme = theme != "night";
    std::string closeBehavior;
    std::ifstream(directory / "close-behavior") >> closeBehavior;
    state.m_exitOnClose = closeBehavior == "exit";
    state.m_closePreferenceSet = state.m_exitOnClose || closeBehavior == "tray";
    int savedOffset = 0;
    if (!(std::ifstream(directory / "font-offset") >> savedOffset))
    {
        int legacySize = 20;
        if (std::ifstream(directory / "font-size") >> legacySize)
            savedOffset = std::clamp(legacySize, 14, 26) - 20;
    }
    view.m_fontOffset = std::clamp(savedOffset, g_minFontOffset, g_maxFontOffset);
    if (font)
        view.m_fontName = std::getenv("SPATULA_FONT") ? font->GetDebugName() : "Noto Sans CJK SC";
    TrayContext trayContext;
    initializeTray(state, window, trayContext);
    SDL_ShowWindow(window);

    Uint64 resizedAt = 0;
    const auto saveWindowSize = [&]() -> void
    {
        const auto size = std::to_string(windowWidth) + " " + std::to_string(windowHeight);
        savePreference(launcher, "window-size", size.c_str());
        resizedAt = 0;
    };

    Uint64 runtimeCheckedAt = SDL_GetTicks();
    while (true)
    {
        const auto frameStart = SDL_GetTicks();

        SDL_UpdateTrays();

        SDL_Event event;

        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);

            if (isInteractionEvent(event))
                state.m_lastInteractionMs = SDL_GetTicks();

            if (event.type == SDL_EVENT_WINDOW_RESIZED && event.window.data1 > 0 && event.window.data2 > 0 &&
                !(SDL_GetWindowFlags(window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_FULLSCREEN)) &&
                (event.window.data1 != windowWidth || event.window.data2 != windowHeight))
            {
                windowWidth = event.window.data1;
                windowHeight = event.window.data2;
                resizedAt = SDL_GetTicks();
            }

            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
                requestClose(state, window);

            if (event.type == SDL_EVENT_QUIT)
                state.m_exitRequested = true;

            if (event.type == SDL_EVENT_WINDOW_RESTORED)
                state.m_hiddenToTray = false;
        }

        // 拖动期间合并尺寸变动，停下后再写入用户配置。
        if (resizedAt && SDL_GetTicks() - resizedAt >= 300)
            saveWindowSize();

        pollProcess(launcher);
        if (!isBusy(launcher) && frameStart - runtimeCheckedAt >= 1000)
        {
            refreshRuntimeStatus(launcher);
            runtimeCheckedAt = frameStart;
        }

        {
            const std::lock_guard<std::mutex> lock(state.m_dialogMutex);
            if (state.m_exitRequested && state.m_dialogOpen)
                state.m_exitRequested = false;
            if (state.m_exitRequested && launcher.m_process.active())
            {
                state.m_exitRequested = false;
                state.m_openExitSessionPopup = true;
                SDL_ShowWindow(window);
                SDL_RestoreWindow(window);
                state.m_hiddenToTray = false;
            }
            if (state.m_exitAfterSession && !launcher.m_process.active())
                state.m_exitRequested = true;
        }
        if (state.m_exitRequested)
            break;

        const auto flags = SDL_GetWindowFlags(window);
        const bool hidden =
            state.m_hiddenToTray ||
            (flags & SDL_WINDOW_HIDDEN) != 0 ||
            (flags & SDL_WINDOW_MINIMIZED) != 0;

        // 窗口不可见时不提交OpenGL帧，只保留低频事件、托盘与进程检查。
        if (!hidden)
        {
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            const auto size = ImGui::GetIO().DisplaySize;
            const float scale = getWindowUiScale(window, static_cast<int>(size.x), static_cast<int>(size.y));
            style = baseStyle;
            applyTheme(view.m_dayTheme);
            style.ScaleAllSizes(scale);
            style.FontSizeBase = 21.0f + view.m_fontOffset;
            style.FontScaleMain = scale;
            ImGui::NewFrame();

            drawLauncher(launcher, state, view, window, font, scale);

            ImGui::Render();

            int width = 0;
            int height = 0;
            SDL_GetWindowSizeInPixels(window, &width, &height);

            GLCALL(glViewport(0, 0, width, height));
            // 圆角之外保留零Alpha，由桌面合成器显示下方内容。
            GLCALL(glClearColor(0.0f, 0.0f, 0.0f, 0.0f));
            GLCALL(glClear(GL_COLOR_BUFFER_BIT));

            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            SDL_GL_SwapWindow(window);

            if (view.m_language != g_localization.getLanguage())
            {
                g_localization.setLanguage(view.m_language);
                savePreference(launcher, "language", view.m_language == Language::ENGLISH ? "en" : "zh");
                SDL_SetWindowTitle(window, g_localization.get("app.title"));
                updateTrayLanguage(state, trayContext);
            }
        }

        const auto frameEnd = SDL_GetTicks();
        const auto interval = getFrameIntervalMs(launcher, state, window, frameEnd);
        const auto elapsed = frameEnd - frameStart;

        if (elapsed < interval)
            SDL_Delay(static_cast<Uint32>(interval - elapsed));
    }

    if (resizedAt)
        saveWindowSize();
    launcher.m_runtimeSetup.stop();
    launcher.m_process.reset();
    if (state.m_tray)
        SDL_DestroyTray(state.m_tray);

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
}
