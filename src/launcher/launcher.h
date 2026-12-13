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
struct Launcher
{
    std::filesystem::path m_game;
    std::filesystem::path m_installer;
    std::filesystem::path m_prefix;
    std::filesystem::path m_runtimeRoot;
    std::filesystem::path m_localGameDirectory;
    std::filesystem::path m_config;
    std::filesystem::path m_umu;
    std::filesystem::path m_pendingExecutable;
    std::string m_status;
    std::string m_statusDetail;
    int m_runtimeComponent{ -1 };
    RuntimePhase m_runtimePhase{ RuntimePhase::IDLE };
    std::array<float, 2> m_progress{-1.0f, -1.0f};
    std::array<bool, 2> m_runtimeReady{};
    bool m_downloadPaused{ false };
    bool m_downloadCommandPending{ false };
    bool m_installMode{false};
    bool m_uninstalling{false};
    GraphicsMode m_graphicsMode{ GraphicsMode::AUTO };
    Process m_process;
    RuntimeSetup m_runtimeSetup;
};

auto initializeLauncher(Launcher& launcher, const std::filesystem::path& executableDirectory,
    const char* argument) -> void;
auto isBusy(const Launcher& launcher) -> bool;
auto setGameEntry(Launcher& launcher, const std::filesystem::path& path) -> bool;
auto discoverInstalledGame(Launcher& launcher) -> bool;
auto start(Launcher& launcher, const std::filesystem::path& path, const bool& install) -> void;
auto setDownloadPaused(Launcher& launcher, const bool& paused) -> void;
auto refreshRuntimeStatus(Launcher& launcher) -> void;
auto pollProcess(Launcher& launcher) -> void;
auto uninstallGame(Launcher& launcher) -> void;
auto uninstallRuntime(Launcher& launcher) -> void;
auto savePreference(const Launcher& launcher, const char* name, const char* value) -> void;
}
#endif
