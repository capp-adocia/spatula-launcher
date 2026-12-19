// SPDX-License-Identifier: MIT
#ifndef LAUNCHER_VIEW_H
#define LAUNCHER_VIEW_H

struct SDL_Window;
struct ImFont;

#include <array>
#include "core/localization.h"
#include <string>

namespace spatula
{
struct Launcher;
struct WindowState;

inline constexpr int g_minFontOffset = -3;
inline constexpr int g_maxFontOffset = 6;

struct LauncherView
{
    std::array<float, 3> m_buttonHover{};
    int m_tab{0};
    bool m_runtimeExpanded{ false };
    int m_runtimeTreeComponent{ -1 };
    bool m_runtimeTreeFailed{ false };
    bool m_showStopSessionPopup{ false };
    bool m_showUninstallRuntimePopup{false};
    bool m_showUninstallGamePopup{false};
    bool m_dayTheme{true};
    int m_fontOffset{ 0 };
    Language m_language{ Language::CHINESE };
    std::string m_fontName;
};

auto drawLauncher(Launcher& launcher, WindowState& state, LauncherView& view,
    SDL_Window* window, ImFont* font, const float& scale) -> void;
}
#endif
