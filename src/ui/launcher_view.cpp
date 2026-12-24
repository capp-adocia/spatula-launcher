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
    if ((launcher.m_status == "game.update_failed" || launcher.m_status == "game.update_unresolved") &&
        !launcher.m_statusDetail.empty())
        return label + "\n" + launcher.m_statusDetail;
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

static auto drawStepIcon(const StepState& state, const ImVec2& center, const float& radius,
    const bool& paused, const float& scale) -> void
{
    auto* draw = ImGui::GetWindowDrawList();
    constexpr auto gray = IM_COL32(136, 147, 162, 255);
    constexpr auto yellow = IM_COL32(222, 166, 42, 255);
    if (state == StepState::WAITING)
    {
        draw->AddCircle(center, radius, gray, 24, 1.6f * scale);
        return;
    }
    const auto stroke = [&](const float& x1, const float& y1, const float& x2, const float& y2) -> void
    {
        draw->AddLine(ImVec2(center.x + x1 * radius / 6.0f, center.y + y1 * radius / 6.0f),
            ImVec2(center.x + x2 * radius / 6.0f, center.y + y2 * radius / 6.0f), IM_COL32_WHITE, 2.0f * scale);
    };
    if (state == StepState::ACTIVE)
    {
        if (paused)
        {
            draw->AddCircleFilled(center, radius, yellow, 24);
            stroke(-1.4f, -2, -1.4f, 2);
            stroke(1.4f, -2, 1.4f, 2);
            return;
        }
        const float angle = static_cast<float>(ImGui::GetTime() * 5.0);
        draw->AddCircle(center, radius, IM_COL32(136, 147, 162, 90), 24, 1.6f * scale);
        draw->PathArcTo(center, radius, angle, angle + 4.6f, 24);
        draw->PathStroke(yellow, 0, 2.5f * scale);
        return;
    }
    draw->AddCircleFilled(center, radius,
        state == StepState::COMPLETE ? IM_COL32(40, 166, 90, 255) : IM_COL32(213, 65, 65, 255), 24);
    if (state == StepState::COMPLETE)
    {
        stroke(-3, 0, -1, 2);
        stroke(-1, 2, 3, -2);
    }
    else
    {
        stroke(-2, -2, 2, 2);
        stroke(-2, 2, 2, -2);
    }
}

static auto downloadTime(const double& seconds) -> std::string
{
    if (seconds < 0.0 || !std::isfinite(seconds))
        return "—";
    const auto rounded = static_cast<long long>(std::ceil(std::min(seconds, 3599999.0)));
    char value[32]{};
    std::snprintf(value, sizeof(value), "%02lld:%02lld:%02lld", rounded / 3600, rounded / 60 % 60, rounded % 60);
    return value;
}

static auto drawRightAlignedText(const char* text, const float& width) -> void
{
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - width));
    ImGui::TextWrapped("%s", text);
}

static auto drawRuntimeTree(Launcher& launcher, LauncherView& view, const StepState& state,
    const char* label, const float& scale) -> void
{
    const int component = launcher.m_runtimeComponent;
    const bool failed = state == StepState::FAILED;
    if ((state == StepState::ACTIVE && component >= 0 && component != view.m_runtimeTreeComponent) ||
        (failed && !view.m_runtimeTreeFailed))
        view.m_runtimeExpanded = true;
    else if (state == StepState::COMPLETE && view.m_runtimeTreeComponent >= 0)
        view.m_runtimeExpanded = false;
    view.m_runtimeTreeComponent = state == StepState::ACTIVE ? component : -1;
    view.m_runtimeTreeFailed = failed;

    ImGui::SetNextItemOpen(view.m_runtimeExpanded);
    view.m_runtimeExpanded = ImGui::TreeNodeEx("##runtime-tree",
        ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", g_localization.get(label));

    const bool downloading = launcher.m_runtimePhase == RuntimePhase::DOWNLOADING;
    const std::array components{"runtime.proton", "runtime.steam"};
    if (!view.m_runtimeExpanded)
    {
        if (state == StepState::ACTIVE && component >= 0)
        {
            char progress[24]{};
            const char* name = g_localization.get(components[component]);
            const float available = ImGui::GetContentRegionAvail().x;
            ImGui::TextDisabled("%s", name);
            if (downloading && launcher.m_progress[component] >= 0.0f)
            {
                std::snprintf(progress, sizeof(progress), "%.2f%%", launcher.m_progress[component] * 100.0f);
                const float width = ImGui::CalcTextSize(progress).x;
                if (ImGui::CalcTextSize(name).x + ImGui::GetStyle().ItemSpacing.x + width <= available)
                    ImGui::SameLine();
                drawRightAlignedText(progress, width);
            }
        }
        return;
    }

    ImGui::Indent(12.0f * scale);
    for (int index = 0; index < static_cast<int>(components.size()); ++index)
    {
        const bool active = state == StepState::ACTIVE && index == component;
        const bool ready = launcher.m_runtimeReady[index];
        const char* status = ready ? "runtime.ready" : "flow.pending";
        if (failed && index == component)
            status = "runtime.failed";
        if (active)
        {
            switch (launcher.m_runtimePhase)
            {
            case RuntimePhase::DOWNLOADING:
                status = launcher.m_downloadPaused ? "runtime.paused" : "runtime.downloading";
                break;
            case RuntimePhase::VERIFYING: status = "runtime.verifying"; break;
            case RuntimePhase::EXTRACTING: status = "runtime.extracting"; break;
            default: status = "flow.pending"; break;
            }
        }
        char percentage[24]{};
        const float progress = launcher.m_progress[index];
        if (active && downloading && progress >= 0.0f)
            std::snprintf(percentage, sizeof(percentage), " (%.2f%%)", progress * 100.0f);
        const std::string details = std::string(g_localization.get(status)) + percentage;
        const char* name = g_localization.get(components[index]);
        const float available = ImGui::GetContentRegionAvail().x;
        const float width = ImGui::CalcTextSize(details.c_str()).x;
        ImGui::TextWrapped("%s", name);
        if (ImGui::CalcTextSize(name).x + ImGui::GetStyle().ItemSpacing.x + width <= available)
            ImGui::SameLine();
        drawRightAlignedText(details.c_str(), width);
        if (active && downloading)
        {
            const float height = 4.0f * scale;
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, height * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, IM_COL32(222, 166, 42, 255));
            ImGui::ProgressBar(progress < 0.0f && !launcher.m_downloadPaused
                ? -static_cast<float>(ImGui::GetTime()) : std::clamp(progress, 0.0f, 1.0f),
                ImVec2(-1.0f, height), "");
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);

            const auto& stats = launcher.m_download;
            const auto secondsLeft = launcher.m_downloadPaused ? -1.0 : stats.m_remainingSeconds;
            const double speed = launcher.m_downloadPaused ? 0.0 : stats.m_bytesPerSecond;
            char rate[32]{};
            std::snprintf(rate, sizeof(rate), "%.2f %s", speed >= 1048576.0 ? speed / 1048576.0 : speed / 1024.0,
                speed >= 1048576.0 ? "MiB/s" : "KiB/s");
            const auto elapsed = formatLocalizedText("flow.elapsed", downloadTime(stats.m_elapsedSeconds).c_str());
            const auto remaining = formatLocalizedText("flow.remaining", downloadTime(secondsLeft).c_str());
            const auto metrics = std::string(rate) + "    " + elapsed + "    " + remaining;
            const float metricsWidth = ImGui::CalcTextSize(metrics.c_str()).x;
            if (metricsWidth <= ImGui::GetContentRegionAvail().x)
                drawRightAlignedText(metrics.c_str(), metricsWidth);
            else
                for (const char* metric : {static_cast<const char*>(rate), elapsed.c_str(), remaining.c_str()})
                    drawRightAlignedText(metric, ImGui::CalcTextSize(metric).x);
        }
        ImGui::Spacing();
    }
    ImGui::Unindent(12.0f * scale);
}

static auto drawGameStep(Launcher& launcher, LauncherView& view, const GameStep& step, const char* label,
    const bool& installFlow, const bool& installed, const float& scale, float& previousIconBottom) -> bool
{
    auto state = gameStepState(launcher, step);
    const auto update = gameStepState(launcher, GameStep::UPDATE);
    // 初次安装后的首次启动继续显示安装流程，预检结果归到运行步骤。
    if (step == GameStep::SESSION && installFlow && state == StepState::WAITING &&
        (update == StepState::ACTIVE || update == StepState::FAILED))
        state = update;
    const bool stopping = launcher.m_process.stopping();
    const float rowHeight = std::max(ImGui::GetTextLineHeight(), 22.0f * scale);
    const float radius = 9.0f * scale;
    const auto position = ImGui::GetCursorScreenPos();
    const ImVec2 center(position.x + radius, position.y + rowHeight * 0.5f);
    if (previousIconBottom > 0.0f)
        ImGui::GetWindowDrawList()->AddLine(ImVec2(center.x, previousIconBottom),
            ImVec2(center.x, center.y - radius - 3.0f * scale), IM_COL32(136, 147, 162, 100), scale);
    previousIconBottom = center.y + radius + 3.0f * scale;
    drawStepIcon(state, center, radius,
        step == GameStep::RUNTIME && launcher.m_downloadPaused, scale);
    ImGui::Dummy(ImVec2(radius * 2.0f, rowHeight));
    ImGui::SameLine();
    ImGui::BeginGroup();
    if (step == GameStep::UPDATE && state == StepState::ACTIVE && !stopping)
        label = "game.checking_update";
    if (step == GameStep::SESSION)
    {
        if (state == StepState::ACTIVE && launcher.m_status == "game.running")
            label = "game.running";
        else if (state == StepState::ACTIVE && launcher.m_status == "game.launching")
            label = "game.launching";
        else if (state == StepState::COMPLETE)
            label = "game.exited";
    }
    if (step == GameStep::RUNTIME)
        drawRuntimeTree(launcher, view, state, label, scale);
    else if (state == StepState::WAITING)
        ImGui::TextDisabled("%s", g_localization.get(label));
    else
        ImGui::TextUnformatted(g_localization.get(label));

    bool statusShown = false;
    if (state == StepState::FAILED)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.88f, 0.29f, 0.29f, 1.0f));
        ImGui::TextWrapped("%s", statusText(launcher).c_str());
        ImGui::PopStyleColor();
        statusShown = true;
    }
    else if (step == GameStep::PACKAGE && !launcher.m_installer.empty())
    {
        ImGui::TextWrapped("%s", launcher.m_installer.filename().c_str());
    }
    else if (step == GameStep::RUNTIME && installed && state == StepState::WAITING)
    {
        ImGui::TextDisabled("%s", g_localization.get("flow.runtime_missing"));
    }
    else if (state == StepState::ACTIVE && step != GameStep::UPDATE && step != GameStep::PACKAGE && step != GameStep::RUNTIME)
    {
        if (stopping || step != GameStep::SESSION || launcher.m_checkingUpdate)
            ImGui::TextWrapped("%s", stopping ? g_localization.get(step == GameStep::INSTALL
                ? "game.install_stopping" : "game.session_stopping") : statusText(launcher).c_str());
        statusShown = true;
    }
    else if (step == GameStep::UPDATE && state == StepState::ACTIVE && stopping)
    {
        ImGui::TextUnformatted(g_localization.get("game.session_stopping"));
        statusShown = true;
    }
    ImGui::EndGroup();
    ImGui::Spacing();
    return statusShown;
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
    {
        launcher.m_status = "game.select_failed";
        launcher.m_statusDetail.clear();
        if (!dialogSelectsGame)
        {
            if (launcher.m_installer.empty())
                setGameStep(launcher, GameStep::PACKAGE, StepState::FAILED);
            else
                setGameStep(launcher, GameStep::PACKAGE, StepState::COMPLETE);
        }
    }
    else if (!selected.empty())
    {
        if (dialogSelectsGame)
            setGameEntry(launcher, selected);
        else
        {
            setInstaller(launcher, selected);
            view.m_tab = 0;
        }
    }
    else if (!dialogOpen && gameStepState(launcher, GameStep::PACKAGE) == StepState::ACTIVE)
    {
        setGameStep(launcher, GameStep::PACKAGE,
            launcher.m_installer.empty() ? StepState::WAITING : StepState::COMPLETE);
        if (launcher.m_status == "game.select_failed" || launcher.m_status == "game.installer_invalid")
            launcher.m_status.clear();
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
        const bool installFlow = !installed || gameStepState(launcher, GameStep::INSTALL) == StepState::COMPLETE;
        const auto selectInstaller = [&]() -> void
        {
            setGameStep(launcher, GameStep::PACKAGE, StepState::ACTIVE);
            chooseInstaller(state, window);
        };
        ImGui::PushFont(font, 21.0f + view.m_fontOffset);
        ImGui::BeginChild("game-client", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PushFont(font, 24.0f + view.m_fontOffset);
        ImGui::TextUnformatted(g_localization.get("game.section"));
        ImGui::PopFont();
        if (installed)
            ImGui::TextWrapped("%s", launcher.m_game.c_str());
        ImGui::BeginDisabled(busy);
        if (ImGui::Button(g_localization.get("game.select")))
            chooseGameExecutable(state, window);
        ImGui::SameLine();
        if (ImGui::Button(g_localization.get("game.detect")))
        {
            launcher.m_steps = {};
            if (installing)
                setGameStep(launcher, GameStep::PACKAGE, StepState::COMPLETE);
            refreshRuntimeStatus(launcher);
            if (!discoverInstalledGame(launcher))
                launcher.m_status = "game.status_missing";
        }
        if (!installed && installing)
        {
            ImGui::SameLine();
            if (ImGui::Button(g_localization.get("game.change_installer")))
                selectInstaller();
        }
        ImGui::EndDisabled();
        ImGui::Spacing();

        bool statusShown = false;
        float previousIconBottom = 0.0f;
        const auto draw = [&](const GameStep& step, const char* label) -> void
        {
            statusShown |= drawGameStep(launcher, view, step, label, installFlow, installed, scale, previousIconBottom);
        };
        if (installFlow)
        {
            draw(GameStep::PACKAGE, "game.choose_package");
            draw(GameStep::RUNTIME, "flow.install_runtime");
            draw(GameStep::INSTALL, "flow.install_game");
        }
        else
        {
            draw(GameStep::RUNTIME, "flow.check_runtime");
            draw(GameStep::UPDATE, "flow.check_update");
        }
        draw(GameStep::SESSION, "flow.waiting_to_run");

        if (!busy && installed && launcher.m_status == "game.update_unresolved" &&
            launcher.m_pendingExecutable == launcher.m_game &&
            ImGui::Button(g_localization.get("game.update_continue")))
            continueAfterUpdateWarning(launcher);

        if (!statusShown && !isBusy(launcher) && !dialogOpen && !launcher.m_status.empty() &&
            launcher.m_status != "game.ready" && launcher.m_status != "game.installer_selected" &&
            launcher.m_status != "game.exited")
            ImGui::TextWrapped("%s", statusText(launcher).c_str());

        const bool downloading = launcher.m_runtimePhase == RuntimePhase::DOWNLOADING;
        const bool canStop = launcher.m_process.active() && !launcher.m_process.stopping() &&
            !launcher.m_checkingUpdate;
        std::string action = g_localization.get(installed ? "game.start" : installing ? "game.install" : "game.choose_package");
        if (launcher.m_process.active())
            action = g_localization.get(launcher.m_checkingUpdate ? "game.checking_update" : launcher.m_installMode
                ? (canStop ? "game.stop_install" : "game.install_stopping")
                : (canStop ? "game.stop_session" : "game.session_stopping"));
        else if (downloading)
            action = g_localization.get(launcher.m_downloadPaused ? "flow.resume_download" : "flow.pause_download");
        else if (isBusy(launcher))
            action = g_localization.get("game.prepare");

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
                selectInstaller();
        }
        ImGui::EndDisabled();
        ImGui::PopStyleColor(4);
        ImGui::EndChild();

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


    const char* stopAction = launcher.m_installMode ? "game.stop_install" : "game.stop_session";
    const auto stopPopup = localizedLabel(stopAction, "session-stop");
    if (view.m_showStopSessionPopup || state.m_openExitSessionPopup)
    {
        state.m_showExitSessionPopup = state.m_openExitSessionPopup;
        state.m_openExitSessionPopup = false;
        ImGui::OpenPopup(stopPopup.c_str());
        view.m_showStopSessionPopup = false;
    }
    ImGui::SetNextWindowSize(ImVec2(360.0f * scale, 0.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal(stopPopup.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextWrapped("%s", g_localization.get(launcher.m_installMode ? "dialog.install.stop" :
            state.m_showExitSessionPopup ? "dialog.session.exit" : "dialog.session.stop"));
        if (ImGui::Button(g_localization.get("dialog.cancel")))
        {
            state.m_showExitSessionPopup = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(g_localization.get(stopAction)))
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
