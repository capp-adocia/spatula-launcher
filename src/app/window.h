// SPDX-License-Identifier: MIT
#ifndef WINDOW_H
#define WINDOW_H

#include <SDL3/SDL.h>
#include <SDL3/SDL_tray.h>
#include <mutex>
#include <string>

namespace spatula
{

struct WindowState
{
    std::mutex m_dialogMutex;
    std::string m_selected;
    SDL_Tray* m_tray{nullptr};
    Uint64 m_lastInteractionMs{0};
    bool m_dialogOpen{false};
    bool m_dialogSelectsGame{ false };
    bool m_showClosePopup{false};
    bool m_exitOnClose{false};
    bool m_closePreferenceSet{false};
    bool m_exitRequested{false};
    bool m_openExitSessionPopup{ false };
    bool m_showExitSessionPopup{ false };
    bool m_exitAfterSession{ false };
    bool m_hiddenToTray{false};
    bool m_dialogFailed{false};
};

struct TrayContext
{
    WindowState* m_state{ nullptr };
    SDL_Window* m_window{ nullptr };
    SDL_TrayEntry* m_showEntry{ nullptr };
    SDL_TrayEntry* m_exitEntry{ nullptr };
};

auto initializeTray(WindowState& state, SDL_Window* window, TrayContext& context) -> void;
auto updateTrayLanguage(const WindowState& state, const TrayContext& context) -> void;
auto requestClose(WindowState& state, SDL_Window* window) -> void;
auto getWindowUiScale(SDL_Window* window, const int& width, const int& height) -> float;
auto hitTest(SDL_Window* window, const SDL_Point* point, void*) -> SDL_HitTestResult;
auto chooseInstaller(WindowState& state, SDL_Window* window) -> void;
auto chooseGameExecutable(WindowState& state, SDL_Window* window) -> void;
}
#endif
