// SPDX-License-Identifier: MIT
#include "window.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/localization.h"

namespace spatula
{
struct IconPoint
{
    float m_x;
    float m_y;
};

static auto fillIconPolygon(SDL_Surface* surface, const std::vector<IconPoint>& points,
    const Uint32& color) -> void
{
    std::vector<float> intersections;
    intersections.reserve(points.size());
    for (int y = 0; y < surface->h; ++y)
    {
        intersections.clear();
        const float scanline = y + 0.5f;
        for (std::size_t index = 0; index < points.size(); ++index)
        {
            const auto& first = points[index];
            const auto& second = points[(index + 1) % points.size()];
            if ((first.m_y <= scanline && second.m_y > scanline) ||
                (second.m_y <= scanline && first.m_y > scanline))
                intersections.push_back(first.m_x +
                    (scanline - first.m_y) * (second.m_x - first.m_x) / (second.m_y - first.m_y));
        }
        std::ranges::sort(intersections);
        for (std::size_t index = 0; index + 1 < intersections.size(); index += 2)
        {
            const int left = std::max(0, static_cast<int>(std::ceil(intersections[index])));
            const int right = std::min(surface->w, static_cast<int>(std::ceil(intersections[index + 1])));
            if (right > left)
            {
                const SDL_Rect scan{ left, y, right - left, 1 };
                SDL_FillSurfaceRect(surface, &scan, color);
            }
        }
    }
}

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
    auto* icon = SDL_CreateSurface(32, 32, SDL_PIXELFORMAT_RGBA32);
    if (icon)
    {
        SDL_FillSurfaceRect(icon, nullptr, SDL_MapSurfaceRGBA(icon, 0, 0, 0, 0));
        const auto outline = SDL_MapSurfaceRGBA(icon, 93, 55, 31, 255);
        const auto gold = SDL_MapSurfaceRGBA(icon, 236, 180, 78, 255);
        const auto highlight = SDL_MapSurfaceRGBA(icon, 255, 224, 153, 255);
        const std::vector<IconPoint> handle{
            {13, 13}, {19, 13}, {19, 25}, {22, 29}, {21, 31}, {11, 31}, {10, 29}, {13, 25}
        };
        const std::vector<IconPoint> blade{
            {7, 3}, {25, 3}, {28, 6}, {27, 11}, {23, 15}, {18, 18}, {14, 18}, {9, 15}, {5, 11}, {4, 6}
        };
        const std::vector<IconPoint> bladeHighlight{
            {9, 5}, {23, 5}, {25, 7}, {24, 10}, {21, 13}, {18, 15}, {14, 15}, {11, 13}, {8, 10}, {7, 7}
        };

        // 铲面朝上、手柄朝下，避免小尺寸下看起来像倒置的工具。
        fillIconPolygon(icon, handle, outline);
        const std::vector<IconPoint> innerHandle{
            {14, 14}, {18, 14}, {18, 26}, {20, 29}, {19, 30}, {13, 30}, {12, 29}, {14, 26}
        };
        fillIconPolygon(icon, innerHandle, gold);
        fillIconPolygon(icon, blade, outline);
        fillIconPolygon(icon, bladeHighlight, gold);
        const SDL_Rect glint{14, 6, 2, 7};
        SDL_FillSurfaceRect(icon, &glint, highlight);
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
