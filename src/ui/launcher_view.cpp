// SPDX-License-Identifier: MIT
#include "launcher_view.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "app/window.h"
#include "core/localization.h"
#include "launcher/launcher.h"

namespace spatula
{
static auto localizedLabel(const char* key, const char* id) -> std::string
{
    return std::string(g_localization.get(key)) + "###" + id;
}

static auto formatLocalizedText(const char* key, const char* value) -> std::string
{
    std::string label = g_localization.get(key);
    const auto placeholder = label.find("%s");
    if (placeholder != std::string::npos)
        label.replace(placeholder, 2, value);
    return label;
}

static auto statusText(const Launcher& launcher) -> std::string
{
    if (launcher.m_status.empty())
        return {};

    const std::string label = g_localization.get(launcher.m_status.c_str());
    if (launcher.m_status == "game.process_failed" || launcher.m_status == "game.process_start_failed" ||
        launcher.m_status == "runtime.setup_failed")
        return label + launcher.m_statusDetail;
    return label;
}

static auto drawWindowControls(WindowState& state, LauncherView& view, SDL_Window* window, const float& scale) -> void
{
    const float radius = 9.0f * scale;
    const float spacing = 26.0f * scale;

    const auto windowWidth = ImGui::GetWindowWidth();
    const auto centerY = 20.0f * scale;

    // 从左到右固定为黄、绿、红。
    const auto redX = windowWidth - 24.0f * scale;
    const auto greenX = redX - spacing;
    const auto yellowX = greenX - spacing;

    const auto cursor = ImGui::GetCursorPos();
    const auto origin = ImGui::GetWindowPos();
    auto* drawList = ImGui::GetWindowDrawList();

    const auto makeButton = [&](const char* id, const float& x, const ImVec4& color,
                                const int& index) -> bool
    {
        const ImVec2 center(origin.x + x, origin.y + centerY);
        ImGui::SetCursorPos(ImVec2(x - 11.0f * scale, centerY - 11.0f * scale));
        const bool pressed = ImGui::InvisibleButton(id, ImVec2(22.0f * scale, 22.0f * scale));
        const bool hovered = ImGui::IsItemHovered();
        auto& hover = view.m_buttonHover[index];
        const float step = ImGui::GetIO().DeltaTime / 0.12f;
        hover = std::clamp(hover + (hovered ? step : -step), 0.0f, 1.0f);

        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        const float size = radius + 0.6f * hover * scale;
        const float shade = 0.87f + 0.13f * hover;
        drawList->AddCircleFilled(center, size,
            ImGui::GetColorU32(ImVec4(color.x * shade, color.y * shade, color.z * shade, 1.0f)));

        if (hover > 0.0f)
        {
            const auto ink = ImGui::GetColorU32(ImVec4(0.04f, 0.05f, 0.07f, hover));
            const auto stroke = [&](const ImVec2& from, const ImVec2& to) -> void
            {
                drawList->AddLine(ImVec2(center.x + from.x * scale, center.y + from.y * scale),
                    ImVec2(center.x + to.x * scale, center.y + to.y * scale), ink, 1.6f * scale);
            };
            if (index == 2)
            {
                stroke(ImVec2(-3, -3), ImVec2(3, 3));
                stroke(ImVec2(-3, 3), ImVec2(3, -3));
            }
            else if (index == 0)
            {
                stroke(ImVec2(-4, 0), ImVec2(4, 0));
            }
            else if (index == 1)
            {
                const bool maximized = (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
                if (maximized)
                {
                    stroke(ImVec2(-1, -4), ImVec2(4, -4));
                    stroke(ImVec2(4, -4), ImVec2(4, 1));
                }
                const float offset = maximized ? 1.0f : 0.0f;
                drawList->AddRect(
                    ImVec2(center.x - (3.5f + offset) * scale, center.y - (3.5f - offset) * scale),
                    ImVec2(center.x + (3.5f - offset) * scale, center.y + (3.5f + offset) * scale),
                    ink, 0.0f, 1.4f * scale);
            }
        }
        return pressed;
    };

    if (makeButton("##window-yellow", yellowX, ImVec4(1.00f, 0.74f, 0.18f, 1.0f),
                   0))
        SDL_MinimizeWindow(window);

    if (makeButton("##window-green", greenX, ImVec4(0.18f, 0.78f, 0.35f, 1.0f), 1))
    {
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED)
            SDL_RestoreWindow(window);
        else
            SDL_MaximizeWindow(window);
    }

    if (makeButton("##window-red", redX, ImVec4(1.00f, 0.37f, 0.34f, 1.0f),
                   2))
        requestClose(state, window);
    ImGui::SetCursorPos(cursor);
}

static auto drawClosePopup(const Launcher& launcher, WindowState& state, SDL_Window* window, const float& scale) -> void
{
    if (state.m_showClosePopup)
    {
        state.m_exitOnClose = false;
        ImGui::OpenPopup(localizedLabel("dialog.close.title", "close-launcher").c_str());
        state.m_showClosePopup = false;
    }

    ImGui::SetNextWindowSize(ImVec2(360.0f * scale, 0.0f), ImGuiCond_Appearing);

    if (!ImGui::BeginPopupModal(localizedLabel("dialog.close.title", "close-launcher").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;

    ImGui::TextUnformatted(state.m_tray ? g_localization.get("dialog.close.tray") : g_localization.get("dialog.close.minimize"));
    ImGui::Spacing();
    ImGui::Checkbox(g_localization.get("dialog.close.exit"), &state.m_exitOnClose);
    ImGui::Spacing();

    if (ImGui::Button(g_localization.get("dialog.ok"), ImVec2(110.0f * scale, 0.0f)))
    {
        state.m_closePreferenceSet = true;
        savePreference(launcher, "close-behavior", state.m_exitOnClose ? "exit" : "tray");
        requestClose(state, window);

        ImGui::CloseCurrentPopup();
    }

    ImGui::SameLine();

    if (ImGui::Button(g_localization.get("dialog.cancel"), ImVec2(110.0f * scale, 0.0f)))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
}

static auto drawUninstallTab(const Launcher& launcher, LauncherView& view,
    const bool& busy, const bool& installed) -> void
{
    if (ImGui::BeginTabItem(localizedLabel("tab.uninstall", "settings-uninstall").c_str()))
    {
        ImGui::TextWrapped("%s", g_localization.get("uninstall.description"));
        ImGui::BeginDisabled(busy || !installed);
        if (ImGui::Button(g_localization.get("uninstall.game")))
            view.m_showUninstallGamePopup = true;
        ImGui::EndDisabled();
        ImGui::TextWrapped("%s", formatLocalizedText("uninstall.position", launcher.m_game.empty() ? g_localization.get("uninstall.not_found") : launcher.m_game.c_str()).c_str());
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextWrapped("%s", g_localization.get("runtime.uninstall_description"));
        ImGui::BeginDisabled(busy);
        if (ImGui::Button(g_localization.get("runtime.uninstall_button")))
            view.m_showUninstallRuntimePopup = true;
        ImGui::EndDisabled();
        const auto protonPath = launcher.m_runtimeRoot / g_protonDirectory;
        const auto steamRuntimePath = launcher.m_runtimeRoot / g_steamRuntimeDirectory;
        const auto prefixPath = launcher.m_prefix;
        ImGui::TextWrapped("%s", formatLocalizedText("runtime.path_proton", protonPath.c_str()).c_str());
        ImGui::TextWrapped("%s", formatLocalizedText("runtime.path_steam", steamRuntimePath.c_str()).c_str());
        ImGui::TextWrapped("%s", formatLocalizedText("runtime.path_prefix", prefixPath.c_str()).c_str());
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextWrapped("%s", g_localization.get("uninstall.manager"));
        ImGui::TextUnformatted("sudo apt remove spatula-launcher");
        if (ImGui::SmallButton(g_localization.get("uninstall.copy")))
            SDL_SetClipboardText("sudo apt remove spatula-launcher");
        ImGui::EndTabItem();
    }
}

static auto drawUninstallDialogs(Launcher& launcher, LauncherView& view) -> void
{
    if (view.m_showUninstallGamePopup)
    {
        ImGui::OpenPopup(localizedLabel("dialog.game_uninstall.title", "game-uninstall").c_str());
        view.m_showUninstallGamePopup = false;
    }
    if (ImGui::BeginPopupModal(localizedLabel("dialog.game_uninstall.title", "game-uninstall").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(g_localization.get("dialog.game_uninstall.body"));
        if (ImGui::Button(localizedLabel("dialog.cancel", "cancel-game-uninstall").c_str()))
            ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if (ImGui::Button(localizedLabel("dialog.uninstall", "confirm-game-uninstall").c_str()))
        {
            uninstallGame(launcher);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (view.m_showUninstallRuntimePopup)
    {
        ImGui::OpenPopup(localizedLabel("dialog.runtime_uninstall.title", "runtime-uninstall").c_str());
        view.m_showUninstallRuntimePopup = false;
    }
    if (ImGui::BeginPopupModal(localizedLabel("dialog.runtime_uninstall.title", "runtime-uninstall").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(g_localization.get("dialog.runtime_uninstall.body"));
        if (ImGui::Button(g_localization.get("dialog.cancel")))
            ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if (ImGui::Button(g_localization.get("dialog.uninstall")))
        {
            uninstallRuntime(launcher);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

static auto drawRuntimeStatus(const Launcher& launcher, const bool& dayTheme, const float& scale) -> void
{
    const char* labels[]{g_localization.get("runtime.proton"), g_localization.get("runtime.steam")};
    ImGui::Spacing();
    ImGui::Separator();

    for (int index = 0; index < 2; ++index)
    {
        const bool ready = launcher.m_runtimeReady[index];
        const auto phase = launcher.m_runtimeComponent == index
            ? launcher.m_runtimePhase : RuntimePhase::IDLE;
        const bool downloading = phase == RuntimePhase::DOWNLOADING;
        const bool working = downloading || phase == RuntimePhase::VERIFYING || phase == RuntimePhase::EXTRACTING;
        const float radius = 10.0f * scale;
        const auto position = ImGui::GetCursorScreenPos();
        const ImVec2 center(position.x + radius, position.y + std::max(radius, ImGui::GetTextLineHeight() * 0.5f));
        auto* drawList = ImGui::GetWindowDrawList();
        const auto color = ready ? IM_COL32(40, 166, 90, 255)
            : working ? IM_COL32(56, 132, 224, 255) : IM_COL32(213, 65, 65, 255);
        drawList->AddCircleFilled(center, radius, color);
        const auto stroke = [&](const float& x1, const float& y1, const float& x2, const float& y2) -> void
        {
            drawList->AddLine(ImVec2(center.x + x1 * radius / 6.0f, center.y + y1 * radius / 6.0f),
                ImVec2(center.x + x2 * radius / 6.0f, center.y + y2 * radius / 6.0f), IM_COL32_WHITE, 2.0f * scale);
        };
        if (ready)
        {
            stroke(-3, 0, -1, 2);
            stroke(-1, 2, 3, -2);
        }
        else if (working)
        {
            stroke(-2, 0, 2, 0);
        }
        else
        {
            stroke(-2, -2, 2, 2);
            stroke(-2, 2, 2, -2);
        }

        ImGui::Dummy(ImVec2(radius * 2, std::max(radius * 2, ImGui::GetTextLineHeight())));
        ImGui::SameLine();
        const char* status = ready ? g_localization.get("runtime.ready") : g_localization.get("runtime.missing");
        switch (phase)
        {
        case RuntimePhase::DOWNLOADING:
            status = launcher.m_downloadPaused ? g_localization.get("runtime.paused") : g_localization.get("runtime.downloading");
            break;
        case RuntimePhase::VERIFYING: status = g_localization.get("runtime.verifying"); break;
        case RuntimePhase::EXTRACTING: status = g_localization.get("runtime.extracting"); break;
        case RuntimePhase::FAILED: status = g_localization.get("runtime.failed"); break;
        case RuntimePhase::IDLE: break;
        }
        ImGui::TextUnformatted(labels[index]);
        ImGui::SameLine();
        const float statusWidth = ImGui::CalcTextSize(status).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
            std::max(0.0f, ImGui::GetContentRegionAvail().x - statusWidth));
        ImGui::TextUnformatted(status);

        if (working)
        {
            const auto progress = launcher.m_progress[index];
            char percentage[16]{};
            std::snprintf(percentage, sizeof(percentage), "%.2f%%", std::max(0.0f, progress) * 100.0f);
            ImGui::TextUnformatted(progress < 0 && !launcher.m_downloadPaused ? g_localization.get("runtime.connecting") : percentage);
            const float barHeight = 8.0f * scale;
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, barHeight * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
            ImGui::PushStyleColor(ImGuiCol_FrameBg,
                dayTheme ? IM_COL32(219, 229, 242, 255) : IM_COL32(44, 56, 74, 255));
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                dayTheme ? IM_COL32(42, 113, 224, 255) : IM_COL32(88, 158, 255, 255));
            ImGui::ProgressBar(std::max(0.0f, progress), ImVec2(-1.0f, barHeight), "");
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);
        }
    }
}

auto drawLauncher(Launcher& launcher, WindowState& state, LauncherView& view, SDL_Window* window, ImFont* font, const float& scale) -> void
{
    bool dialogOpen;
    bool dialogFailed;
    bool dialogSelectsGame;
    std::string selected;
    {
        const std::lock_guard<std::mutex> lock(state.m_dialogMutex);
        dialogOpen = state.m_dialogOpen;
        dialogFailed = std::exchange(state.m_dialogFailed, false);
        dialogSelectsGame = state.m_dialogSelectsGame;
        selected.swap(state.m_selected);
    }
    if (dialogFailed)
        launcher.m_status = "game.select_failed";
    if (!selected.empty())
    {
        if (dialogSelectsGame)
            setGameEntry(launcher, selected);
        else
        {
            launcher.m_installer = selected;
            view.m_tab = 0;
            launcher.m_status = "game.installer_selected";
        }
    }

    const auto* viewport = ImGui::GetMainViewport();

    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin(
        "Launcher",
        nullptr,
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus
    );

    const auto mouse = ImGui::GetMousePos();
    if (SDL_GetMouseFocus() == window)
    {
        const SDL_Point point{static_cast<int>(mouse.x - viewport->Pos.x),
                              static_cast<int>(mouse.y - viewport->Pos.y)};
        if (hitTest(window, &point, nullptr) == SDL_HITTEST_DRAGGABLE)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    // 用独立色带明确标题栏区域，避免与正文融在一起。
    auto* titleDrawList = ImGui::GetWindowDrawList();
    const auto titleOrigin = ImGui::GetWindowPos();
    const float titleHeight = 40.0f * scale;
    const float windowRounding = ImGui::GetStyle().WindowRounding;
    titleDrawList->AddRectFilled(titleOrigin, ImVec2(titleOrigin.x + ImGui::GetWindowWidth(), titleOrigin.y + titleHeight), view.m_dayTheme ? IM_COL32(220, 226, 235, 255) : IM_COL32(28, 33, 46, 255), windowRounding, ImDrawFlags_RoundCornersTop);
    titleDrawList->AddLine(ImVec2(titleOrigin.x, titleOrigin.y + titleHeight), ImVec2(titleOrigin.x + ImGui::GetWindowWidth(), titleOrigin.y + titleHeight), view.m_dayTheme ? IM_COL32(186, 196, 210, 255) : IM_COL32(59, 66, 84, 255), 1.0f * scale);
    ImGui::PushFont(font, 24.0f);
    const char* title = g_localization.get("app.title");
    const auto titleSize = ImGui::CalcTextSize(title);
    titleDrawList->AddText(
        ImVec2(titleOrigin.x + (ImGui::GetWindowWidth() - titleSize.x) * 0.5f,
            titleOrigin.y + (titleHeight - titleSize.y) * 0.5f),
        ImGui::GetColorU32(ImGuiCol_Text), title);
    ImGui::PopFont();

    drawWindowControls(state, view, window, scale);
    const float sidebar = 156.0f * scale;
    const float inset = 24.0f * scale;
    const float top = titleHeight + inset;
    const float width = ImGui::GetWindowWidth();
    const float height = ImGui::GetWindowHeight();
    const auto at = [&](const float& x, const float& y) -> ImVec2
    {
        return ImVec2(titleOrigin.x + x, titleOrigin.y + y);
    };
    titleDrawList->AddRectFilled(at(0, titleHeight), at(sidebar, height),
        view.m_dayTheme ? IM_COL32(232, 236, 243, 255) : IM_COL32(22, 27, 39, 255), windowRounding, ImDrawFlags_RoundCornersBottomLeft);
    titleDrawList->AddLine(at(sidebar, titleHeight), at(sidebar, height),
        view.m_dayTheme ? IM_COL32(199, 207, 220, 255) : IM_COL32(46, 53, 68, 255));

    const std::array tabs{localizedLabel("tab.game", "nav-game"), localizedLabel("tab.settings", "nav-settings")};
    ImGui::PushFont(font, 25.0f + view.m_fontOffset);
    for (int index = 0; index < 2; ++index)
    {
        ImGui::SetCursorPos(ImVec2(12.0f * scale, top + index * 46.0f * scale));
        const bool selectedTab = view.m_tab == index;
        ImGui::PushStyleColor(ImGuiCol_Button,
            selectedTab ? ImGui::GetStyleColorVec4(ImGuiCol_Header) : ImVec4(0, 0, 0, 0));
        if (ImGui::Button(tabs[index].c_str(), ImVec2(132.0f * scale, 38.0f * scale)))
            view.m_tab = index;
        ImGui::PopStyleColor();
    }

    ImGui::PopFont();

    const float panelLeft = sidebar + inset;
    const float panelRight = width - inset;
    const float panelBottom = height - inset;
    for (int layer = view.m_tab == 0 ? 0 : 3; layer >= 1; --layer)
    {
        const float spread = layer * scale;
        titleDrawList->AddRectFilled(at(panelLeft - spread, top + spread),
            at(panelRight + spread, panelBottom + 2 * spread),
            IM_COL32(10, 16, 26, 9), 8.0f * scale + spread);
    }
    ImGui::SetCursorPos(ImVec2(panelLeft, top));
    if (view.m_tab == 0)
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("content", ImVec2(panelRight - panelLeft, panelBottom - top),
        ImGuiChildFlags_AlwaysUseWindowPadding,
        view.m_tab == 0 ? ImGuiWindowFlags_NoBackground : ImGuiWindowFlags_None);
    if (view.m_tab == 0)
        ImGui::PopStyleVar();
    const bool busy = isBusy(launcher) || dialogOpen;
    const bool installed = !launcher.m_game.empty();
    const bool installing = !launcher.m_installer.empty();
    if (view.m_tab == 0)
    {
        constexpr auto sectionFlags = ImGuiChildFlags_AlwaysUseWindowPadding;
        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        const float sectionsHeight = ImGui::GetContentRegionAvail().y - spacing;
        // 运行环境的内容高度在绘制后取得，下一帧用它分配客户端的剩余空间。
        const float runtimeHeight = view.m_runtimeSectionHeight > 0.0f
            ? view.m_runtimeSectionHeight : 156.0f * scale;
        const float clientHeight = std::max(160.0f * scale, std::floor(sectionsHeight - runtimeHeight));
        ImGui::PushFont(font, 21.0f + view.m_fontOffset);
        ImGui::BeginChild("game-client", ImVec2(0.0f, clientHeight), sectionFlags);
        ImGui::PushFont(font, 24.0f + view.m_fontOffset);
        ImGui::TextUnformatted(g_localization.get("game.section"));
        ImGui::PopFont();
        ImGui::TextWrapped("%s", installed ? launcher.m_game.c_str() : g_localization.get("game.missing"));
        ImGui::BeginDisabled(busy);
        if (ImGui::Button(g_localization.get("game.select")))
            chooseGameExecutable(state, window);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(busy);
        if (ImGui::Button(g_localization.get("game.detect")))
        {
            refreshRuntimeStatus(launcher);
            if (!discoverInstalledGame(launcher))
                launcher.m_status = "game.status_missing";
        }
        ImGui::EndDisabled();
        ImGui::Spacing();

        if (launcher.m_process.stopping())
            ImGui::TextUnformatted(g_localization.get("game.session_stopping"));
        else if (!launcher.m_status.empty())
            ImGui::TextWrapped("%s", statusText(launcher).c_str());
        else
            ImGui::TextDisabled("%s", installed ? g_localization.get("game.ready") : g_localization.get("game.choose_installer"));
        if (!installed && installing && !busy)
        {
            ImGui::TextWrapped("%s", launcher.m_installer.filename().c_str());
            if (ImGui::SmallButton(g_localization.get("game.change_installer")))
                chooseInstaller(state, window);
        }

        ImGui::Spacing();
        const bool downloading = launcher.m_runtimePhase == RuntimePhase::DOWNLOADING;
        const bool canStop = launcher.m_process.active() && !launcher.m_process.stopping();
        const char* component = g_localization.get(
            launcher.m_runtimeComponent == 0 ? "runtime.proton" : "runtime.steam");
        std::string action = installed ? g_localization.get("game.start") : installing ? g_localization.get("game.install") : g_localization.get("game.choose_package");
        if (isBusy(launcher))
        {
            switch (launcher.m_runtimePhase)
            {
            case RuntimePhase::DOWNLOADING:
                action = formatLocalizedText(launcher.m_downloadPaused ? "action.paused" : "action.downloading", component);
                break;
            case RuntimePhase::VERIFYING: action = formatLocalizedText("action.verifying", component); break;
            case RuntimePhase::EXTRACTING: action = formatLocalizedText("action.extracting", component); break;
            default: action = statusText(launcher); break;
            }
        }
        else if (launcher.m_runtimePhase == RuntimePhase::FAILED)
            action = formatLocalizedText("action.retry", action.c_str());

        if (launcher.m_process.active())
            action = g_localization.get(canStop ? "game.stop_session" : "game.session_stopping");

        const float buttonWidth = std::max(190.0f * scale,
            ImGui::CalcTextSize(action.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f);
        const float buttonHeight = 42.0f * scale;
        const auto available = ImGui::GetContentRegionAvail();
        ImGui::SetCursorPos(ImVec2(
            ImGui::GetCursorPosX() + std::max(0.0f, available.x - buttonWidth),
            ImGui::GetCursorPosY() + std::max(0.0f, available.y - buttonHeight)));
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(181, 125, 49, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(204, 148, 64, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(152, 99, 37, 255));
        ImGui::PushStyleColor(ImGuiCol_Text, view.m_dayTheme ? IM_COL32(255, 255, 255, 255) : ImGui::GetColorU32(ImGuiCol_Text));
        ImGui::BeginDisabled(dialogOpen || (busy && !canStop && (!downloading || launcher.m_downloadCommandPending)));
        action += "###game-action";
        if (ImGui::Button(action.c_str(), ImVec2(buttonWidth, buttonHeight)))
        {
            if (canStop)
                view.m_showStopSessionPopup = true;
            else if (downloading)
                setDownloadPaused(launcher, !launcher.m_downloadPaused);
            else if (installed)
                start(launcher, launcher.m_game, false);
            else if (installing)
                start(launcher, launcher.m_installer, true);
            else
                chooseInstaller(state, window);
        }
        ImGui::EndDisabled();
        ImGui::PopStyleColor(4);
        ImGui::EndChild();

        ImGui::BeginChild("runtime-environment", ImVec2(0.0f, 0.0f),
            sectionFlags | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize);
        ImGui::PushFont(font, 24.0f + view.m_fontOffset);
        ImGui::TextUnformatted(g_localization.get("runtime.section"));
        ImGui::PopFont();
        drawRuntimeStatus(launcher, view.m_dayTheme, scale);
        ImGui::EndChild();
        view.m_runtimeSectionHeight = ImGui::GetItemRectSize().y;
        ImGui::PopFont();
    }
    else
    {
        ImGui::PushFont(font, 28.0f + view.m_fontOffset);
        ImGui::TextUnformatted(g_localization.get("tab.settings"));
        ImGui::PopFont();
        ImGui::Spacing();
        if (ImGui::BeginTabBar("settings"))
        {
            if (ImGui::BeginTabItem(localizedLabel("settings.theme", "settings-theme").c_str()))
            {
                ImGui::TextUnformatted(g_localization.get("settings.theme"));
                ImGui::SameLine();
                bool day = view.m_dayTheme;
                bool themeChanged = ImGui::Checkbox(g_localization.get("settings.day"), &day);
                ImGui::SameLine();
                bool night = !day;
                if (ImGui::Checkbox(g_localization.get("settings.night"), &night))
                {
                    day = !night;
                    themeChanged = true;
                }
                if (themeChanged)
                {
                    view.m_dayTheme = day;
                    savePreference(launcher, "theme", day ? "day" : "night");
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();
                ImGui::TextUnformatted(g_localization.get("settings.close_behavior"));
                const bool exitOnClose = state.m_closePreferenceSet && state.m_exitOnClose;
                if (ImGui::RadioButton(g_localization.get("settings.minimize_tray"), !exitOnClose))
                {
                    state.m_closePreferenceSet = true;
                    state.m_exitOnClose = false;
                    savePreference(launcher, "close-behavior", "tray");
                }
                ImGui::SameLine();
                if (ImGui::RadioButton(g_localization.get("settings.exit"), exitOnClose))
                {
                    state.m_closePreferenceSet = true;
                    state.m_exitOnClose = true;
                    savePreference(launcher, "close-behavior", "exit");
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(localizedLabel("settings.font", "settings-font").c_str()))
            {
                ImGui::TextUnformatted(g_localization.get("settings.font"));
                ImGui::TextWrapped("%s", view.m_fontName.empty() ? g_localization.get("font.default") : view.m_fontName.c_str());
                ImGui::TextUnformatted(g_localization.get("settings.font_adjust"));
                const auto adjustFont = [&](const int& delta) -> void
                {
                    view.m_fontOffset += delta;
                    savePreference(launcher, "font-offset", std::to_string(view.m_fontOffset).c_str());
                };
                ImGui::BeginDisabled(view.m_fontOffset <= g_minFontOffset);
                if (ImGui::Button("−1##font-decrease"))
                    adjustFont(-1);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::Text("%+d", view.m_fontOffset);
                ImGui::SameLine();
                ImGui::BeginDisabled(view.m_fontOffset >= g_maxFontOffset);
                if (ImGui::Button("+1##font-increase"))
                    adjustFont(1);
                ImGui::EndDisabled();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(localizedLabel("settings.language", "settings-language").c_str()))
            {
                const auto language = g_localization.getLanguage();
                if (ImGui::RadioButton(g_localization.get("language.chinese"), language == Language::CHINESE))
                    view.m_language = Language::CHINESE;
                if (ImGui::RadioButton(g_localization.get("language.english"), language == Language::ENGLISH))
                    view.m_language = Language::ENGLISH;
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(localizedLabel("settings.graphics", "settings-graphics").c_str()))
            {
                const auto selectMode = [&](const GraphicsMode& mode, const char* label, const char* value) -> void
                {
                    if (ImGui::RadioButton(g_localization.get(label), launcher.m_graphicsMode == mode))
                    {
                        launcher.m_graphicsMode = mode;
                        savePreference(launcher, "graphics-mode", value);
                    }
                };
                selectMode(GraphicsMode::AUTO, "graphics.auto", "auto");
                selectMode(GraphicsMode::DXVK, "graphics.dxvk", "dxvk");
                selectMode(GraphicsMode::WINED3D, "graphics.wined3d", "wined3d");
                ImGui::EndTabItem();
            }
            drawUninstallTab(launcher, view, busy, installed);
            ImGui::EndTabBar();
        }
    }
    ImGui::EndChild();


    const auto stopPopup = localizedLabel("game.stop_session", "session-stop");
    if (view.m_showStopSessionPopup || state.m_openExitSessionPopup)
    {
        state.m_showExitSessionPopup = state.m_openExitSessionPopup;
        state.m_openExitSessionPopup = false;
        ImGui::OpenPopup(stopPopup.c_str());
        view.m_showStopSessionPopup = false;
    }
    if (ImGui::BeginPopupModal(stopPopup.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(g_localization.get(state.m_showExitSessionPopup
            ? "dialog.session.exit" : "dialog.session.stop"));
        if (ImGui::Button(g_localization.get("dialog.cancel")))
        {
            state.m_showExitSessionPopup = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(g_localization.get("game.stop_session")))
        {
            state.m_exitAfterSession = state.m_showExitSessionPopup;
            state.m_showExitSessionPopup = false;
            launcher.m_process.stop();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    drawUninstallDialogs(launcher, view);
    drawClosePopup(launcher, state, window, scale);
    ImGui::End();
}
}
