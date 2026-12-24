// SPDX-License-Identifier: MIT
#ifndef LAUNCHER_H
#define LAUNCHER_H

#include "process.h"
#include "runtime_setup.h"

#include <array>
#include <filesystem>
#include <string>

namespace spatula
{
enum class GameStep { PACKAGE, RUNTIME, INSTALL, UPDATE, SESSION, COUNT };
enum class StepState { WAITING, ACTIVE, COMPLETE, FAILED };

struct Launcher
{
    std::array<StepState, static_cast<std::size_t>(GameStep::COUNT)> m_steps{};
    std::filesystem::path m_game;
    std::filesystem::path m_installer;
    std::filesystem::path m_prefix;
    std::filesystem::path m_runtimeRoot;
    std::filesystem::path m_localGameDirectory;
    std::filesystem::path m_config;
    std::filesystem::path m_umu;
    std::filesystem::path m_aria2;
    std::filesystem::path m_dataDirectory;
    std::filesystem::path m_pendingExecutable;
    std::string m_status;
    std::string m_statusDetail;
    int m_runtimeComponent{ -1 };
    RuntimePhase m_runtimePhase{ RuntimePhase::IDLE };
    std::array<float, 2> m_progress{-1.0f, -1.0f};
    DownloadStats m_download;
    std::array<bool, 2> m_runtimeReady{};
    bool m_downloadPaused{ false };
    bool m_downloadCommandPending{ false };
    bool m_installMode{false};
    bool m_uninstalling{false};
    bool m_checkingUpdate{false};
    GraphicsMode m_graphicsMode{ GraphicsMode::AUTO };
    Process m_process;
    RuntimeSetup m_runtimeSetup;
};

auto initializeLauncher(Launcher& launcher, const std::filesystem::path& executableDirectory,
    const char* argument) -> void;
auto isBusy(const Launcher& launcher) -> bool;
auto setGameEntry(Launcher& launcher, const std::filesystem::path& path) -> bool;
auto discoverInstalledGame(Launcher& launcher) -> bool;
auto gameStepState(const Launcher& launcher, const GameStep& step) -> StepState;
auto setGameStep(Launcher& launcher, const GameStep& step, const StepState& state) -> void;
auto setInstaller(Launcher& launcher, const std::filesystem::path& path) -> void;
auto start(Launcher& launcher, const std::filesystem::path& path, const bool& install,
    const bool& uninstall = false) -> void;
auto setDownloadPaused(Launcher& launcher, const bool& paused) -> void;
auto refreshRuntimeStatus(Launcher& launcher) -> void;
auto pollProcess(Launcher& launcher) -> void;
auto continueAfterUpdateWarning(Launcher& launcher) -> void;
auto uninstallGame(Launcher& launcher) -> void;
auto uninstallRuntime(Launcher& launcher) -> void;
auto savePreference(const Launcher& launcher, const char* name, const char* value) -> void;
}
#endif
