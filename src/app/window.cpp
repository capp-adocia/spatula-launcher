// SPDX-License-Identifier: MIT
#include "window.h"

#include <algorithm>

#include "core/localization.h"

namespace spatula
{
auto selectFile(void* userdata, const char* const* files, int) -> void
{
    auto& state = *static_cast<WindowState*>(userdata);
    const std::lock_guard<std::mutex> lock(state.m_dialogMutex);

    if (!files)
        state.m_dialogFailed = true;
    else if (files[0])
        state.m_selected = files[0];

    state.m_dialogOpen = false;
}

static auto chooseExecutable(WindowState& state, SDL_Window* window, const bool& selectsGame) -> void
{
    {
        const std::lock_guard<std::mutex> lock(state.m_dialogMutex);
        state.m_dialogOpen = true;
        state.m_dialogSelectsGame = selectsGame;
    }
    static const SDL_DialogFileFilter filters[]{{"Windows EXE", "exe"}};
    SDL_ShowOpenFileDialog(selectFile, &state, window, filters, 1, nullptr, false);
}

auto chooseInstaller(WindowState& state, SDL_Window* window) -> void
{
    chooseExecutable(state, window, false);
}

auto chooseGameExecutable(WindowState& state, SDL_Window* window) -> void
{
    chooseExecutable(state, window, true);
}

auto showFromTray(void* userdata, SDL_TrayEntry*) -> void
{
    auto& context = *static_cast<TrayContext*>(userdata);

    SDL_ShowWindow(context.m_window);
    SDL_RestoreWindow(context.m_window);
    SDL_RaiseWindow(context.m_window);

    context.m_state->m_hiddenToTray = false;
    context.m_state->m_lastInteractionMs = SDL_GetTicks();
}

auto exitFromTray(void* userdata, SDL_TrayEntry*) -> void
{
    auto& context = *static_cast<TrayContext*>(userdata);
    context.m_state->m_exitRequested = true;
}

auto initializeTray(WindowState& state, SDL_Window* window, TrayContext& context) -> void
{
    auto* icon = SDL_CreateSurface(24, 24, SDL_PIXELFORMAT_RGBA32);
    if (icon)
    {
        const SDL_Rect handle{10, 3, 4, 11};
        const SDL_Rect blade{5, 13, 14, 8};
        const auto gold = SDL_MapSurfaceRGBA(icon, 236, 180, 78, 255);
        SDL_FillSurfaceRect(icon, nullptr, SDL_MapSurfaceRGBA(icon, 0, 0, 0, 0));
        SDL_FillSurfaceRect(icon, &handle, gold);
        SDL_FillSurfaceRect(icon, &blade, gold);
    }
    state.m_tray = SDL_CreateTray(icon, g_localization.get("app.title"));
    SDL_DestroySurface(icon);

    if (!state.m_tray)
    {
        SDL_Log("无法创建系统托盘: %s", SDL_GetError());
        return;
    }

    context.m_state = &state;
    context.m_window = window;

    auto* menu = SDL_CreateTrayMenu(state.m_tray);
    auto* showEntry = menu ? SDL_InsertTrayEntryAt(menu, -1, g_localization.get("tray.show"), SDL_TRAYENTRY_BUTTON) : nullptr;
    auto* exitEntry = menu ? SDL_InsertTrayEntryAt(menu, -1, g_localization.get("tray.exit"), SDL_TRAYENTRY_BUTTON) : nullptr;
    if (!showEntry || !exitEntry)
    {
        SDL_DestroyTray(state.m_tray);
        state.m_tray = nullptr;
        return;
    }

    context.m_showEntry = showEntry;
    context.m_exitEntry = exitEntry;
    SDL_SetTrayEntryCallback(showEntry, showFromTray, &context);
    SDL_SetTrayEntryCallback(exitEntry, exitFromTray, &context);
}

auto updateTrayLanguage(const WindowState& state, const TrayContext& context) -> void
{
    if (!state.m_tray)
        return;
    SDL_SetTrayTooltip(state.m_tray, g_localization.get("app.title"));
    SDL_SetTrayEntryLabel(context.m_showEntry, g_localization.get("tray.show"));
    SDL_SetTrayEntryLabel(context.m_exitEntry, g_localization.get("tray.exit"));
}

auto minimizeToTray(WindowState& state, SDL_Window* window) -> void
{
    if (state.m_tray && SDL_HideWindow(window))
        state.m_hiddenToTray = true;
    else
        SDL_MinimizeWindow(window);
}

auto requestClose(WindowState& state, SDL_Window* window) -> void
{
    if (!state.m_closePreferenceSet)
        state.m_showClosePopup = true;
    else if (state.m_exitOnClose)
        state.m_exitRequested = true;
    else
        minimizeToTray(state, window);
}

auto getWindowUiScale(SDL_Window* window, const int& width, const int& height) -> float
{
    const float density = SDL_GetWindowPixelDensity(window);
    const float displayScale = SDL_GetWindowDisplayScale(window);
    // ImGui使用窗口坐标，渲染后端会再转换成物理像素。
    const float dpiScale = density > 0.0f && displayScale > 0.0f ? displayScale / density : 1.0f;
    const float fitScale = std::min(width / 640.0f, height / 360.0f);
    return std::max(0.1f, std::min(dpiScale, fitScale));
}

auto hitTest(SDL_Window* window, const SDL_Point* point, void*) -> SDL_HitTestResult
{
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    const float scale = getWindowUiScale(window, width, height);
    const int edge = std::max(5, static_cast<int>(6 * scale));
    const bool left = point->x < edge;
    const bool right = point->x >= width - edge;
    if (point->y < edge)
        return left ? SDL_HITTEST_RESIZE_TOPLEFT :
            right ? SDL_HITTEST_RESIZE_TOPRIGHT : SDL_HITTEST_RESIZE_TOP;
    if (point->y >= height - edge)
        return left ? SDL_HITTEST_RESIZE_BOTTOMLEFT :
            right ? SDL_HITTEST_RESIZE_BOTTOMRIGHT : SDL_HITTEST_RESIZE_BOTTOM;
    if (left)
        return SDL_HITTEST_RESIZE_LEFT;
    if (right)
        return SDL_HITTEST_RESIZE_RIGHT;
    if (point->y < 40 * scale && point->x < width - 94 * scale)
        return SDL_HITTEST_DRAGGABLE;
    return SDL_HITTEST_NORMAL;
}
}
