// SPDX-License-Identifier: MIT
#include "launcher.h"

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <utility>

namespace spatula
{
auto gameStepState(const Launcher& launcher, const GameStep& step) -> StepState
{
    const auto state = launcher.m_steps[static_cast<std::size_t>(step)];
    if (step == GameStep::RUNTIME && (state == StepState::WAITING || state == StepState::COMPLETE) &&
        (!launcher.m_game.empty() || state == StepState::COMPLETE))
        return launcher.m_runtimeReady[0] && launcher.m_runtimeReady[1] ? StepState::COMPLETE : StepState::WAITING;
    return state;
}

auto setGameStep(Launcher& launcher, const GameStep& step, const StepState& state) -> void
{
    launcher.m_steps[static_cast<std::size_t>(step)] = state;
}

auto refreshRuntimeStatus(Launcher& launcher) -> void
{
    for (int index = 0; index < 2; ++index)
        launcher.m_runtimeReady[index] = runtimeReady(launcher.m_runtimeRoot, index);
}

auto isBusy(const Launcher& launcher) -> bool
{
    return launcher.m_runtimeSetup.active() || launcher.m_process.active();
}

static auto resetRuntimePhase(Launcher& launcher) -> void
{
    launcher.m_runtimeComponent = -1;
    launcher.m_runtimePhase = RuntimePhase::IDLE;
    launcher.m_downloadPaused = false;
    launcher.m_downloadCommandPending = false;
    launcher.m_download = {};
}

static auto isExecutableFile(const std::filesystem::path& path) -> bool;

auto setInstaller(Launcher& launcher, const std::filesystem::path& path) -> void
{
    launcher.m_statusDetail.clear();
    if (!isExecutableFile(path))
    {
        launcher.m_steps = {};
        if (!isExecutableFile(launcher.m_installer))
            launcher.m_installer.clear();
        setGameStep(launcher, GameStep::PACKAGE,
            launcher.m_installer.empty() ? StepState::FAILED : StepState::COMPLETE);
        launcher.m_status = "game.installer_invalid";
        return;
    }
    launcher.m_installer = path;
    launcher.m_steps = {};
    setGameStep(launcher, GameStep::PACKAGE, StepState::COMPLETE);
    launcher.m_status = "game.installer_selected";
}

auto start(Launcher& launcher, const std::filesystem::path& path, const bool& install,
    const bool& uninstall) -> void
{
    if (isBusy(launcher))
        return;

    launcher.m_statusDetail.clear();
    if (!uninstall)
    {
        if (install)
        {
            launcher.m_steps = {};
            setGameStep(launcher, GameStep::PACKAGE, StepState::COMPLETE);
        }
        setGameStep(launcher, GameStep::RUNTIME, StepState::WAITING);
        setGameStep(launcher, GameStep::UPDATE, StepState::WAITING);
        setGameStep(launcher, GameStep::SESSION, StepState::WAITING);
    }
    std::error_code error;
    const auto exe = std::filesystem::absolute(path, error);

    if (error || !isExecutableFile(exe))
    {
        launcher.m_status = install ? "game.installer_invalid" : "game.executable_invalid";
        if (install)
            launcher.m_installer.clear();
        if (!uninstall)
            setGameStep(launcher, install ? GameStep::PACKAGE : GameStep::SESSION, StepState::FAILED);
        return;
    }

    launcher.m_installMode = install;
    launcher.m_uninstalling = uninstall;
    launcher.m_progress = {-1.0f, -1.0f};
    resetRuntimePhase(launcher);
    launcher.m_pendingExecutable = exe;
    launcher.m_status = "game.prepare";
    if (!uninstall)
        setGameStep(launcher, GameStep::RUNTIME, StepState::ACTIVE);
    try
    {
        launcher.m_runtimeSetup.start(launcher.m_runtimeRoot, launcher.m_aria2);
    }
    catch (const std::system_error& failure)
    {
        launcher.m_pendingExecutable.clear();
        launcher.m_status = "runtime.setup_failed";
        launcher.m_statusDetail = failure.what();
        if (!uninstall)
            setGameStep(launcher, GameStep::RUNTIME, StepState::FAILED);
        launcher.m_installMode = false;
        launcher.m_uninstalling = false;
    }
}

auto setDownloadPaused(Launcher& launcher, const bool& paused) -> void
{
    if (launcher.m_runtimePhase != RuntimePhase::DOWNLOADING || launcher.m_downloadCommandPending)
        return;

    launcher.m_runtimeSetup.setPaused(paused);
    launcher.m_downloadCommandPending = true;
}

static auto isExecutableFile(const std::filesystem::path& path) -> bool
{
    std::error_code error;
    auto extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](const unsigned char value) -> char { return static_cast<char>(std::tolower(value)); });
    return extension == ".exe" && std::filesystem::is_regular_file(path, error);
}

static auto isGameEntry(const std::filesystem::path& path) -> bool
{
    return path.filename().string().find("金铲铲之战") != std::string::npos &&
        isExecutableFile(path);
}

static auto rememberGame(Launcher& launcher, const std::filesystem::path& path) -> void
{
    if (launcher.m_game != path && !launcher.m_installMode)
        launcher.m_steps = {};
    launcher.m_game = path;
    launcher.m_status = "game.ready";
    std::error_code error;
    std::filesystem::create_directories(launcher.m_config.parent_path(), error);
    const auto temporary = launcher.m_config.string() + ".tmp";
    std::ofstream output(temporary);
    output << std::quoted(path.string()) << '\n';
    output.close();
    if (output)
        std::filesystem::rename(temporary, launcher.m_config, error);
    if (!output || error)
        launcher.m_status = "game.entry_save_failed";
}

auto setGameEntry(Launcher& launcher, const std::filesystem::path& path) -> bool
{
    launcher.m_statusDetail.clear();
    std::error_code error;
    const auto executable = std::filesystem::absolute(path, error);
    if (error || !isExecutableFile(executable))
    {
        launcher.m_status = "game.executable_invalid";
        return false;
    }

    launcher.m_steps = {};
    rememberGame(launcher, executable);
    return true;
}

auto discoverInstalledGame(Launcher& launcher) -> bool
{
    for (const auto& root : {launcher.m_prefix / "drive_c", launcher.m_localGameDirectory})
    {
        std::filesystem::path candidate;
        std::error_code error;
        std::filesystem::recursive_directory_iterator entry(root,
            std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::recursive_directory_iterator end;
        for (; !error && entry != end; entry.increment(error))
        {
            if (!isGameEntry(entry->path()))
                continue;
            if (entry->path() == launcher.m_game)
            {
                candidate = entry->path();
                break;
            }
            if (candidate.empty() || entry->path() > candidate)
                candidate = entry->path();
        }
        if (!candidate.empty())
        {
            rememberGame(launcher, candidate);
            return true;
        }
    }
    if (!isExecutableFile(launcher.m_game))
    {
        launcher.m_game.clear();
        return false;
    }
    rememberGame(launcher, launcher.m_game);
    return true;
}

static auto launchPendingGame(Launcher& launcher) -> void
{
    const auto executable = std::exchange(launcher.m_pendingExecutable, {});
    if (launcher.m_process.start(launcher.m_umu, executable, launcher.m_runtimeRoot,
            launcher.m_graphicsMode, !launcher.m_installMode && !launcher.m_uninstalling, launcher.m_statusDetail))
    {
        launcher.m_status = launcher.m_uninstalling ? "game.uninstalling" :
            launcher.m_installMode ? "game.installing" :
            "game.launching";
        if (!launcher.m_uninstalling)
            setGameStep(launcher, launcher.m_installMode ? GameStep::INSTALL : GameStep::SESSION, StepState::ACTIVE);
        return;
    }
    launcher.m_status = "game.process_start_failed";
    if (!launcher.m_uninstalling)
        setGameStep(launcher, launcher.m_installMode ? GameStep::INSTALL : GameStep::SESSION, StepState::FAILED);
    launcher.m_installMode = false;
    launcher.m_uninstalling = false;
}

auto continueAfterUpdateWarning(Launcher& launcher) -> void
{
    if (isBusy(launcher) || launcher.m_status != "game.update_unresolved" ||
        launcher.m_pendingExecutable.empty() || launcher.m_pendingExecutable != launcher.m_game)
        return;

    launcher.m_statusDetail.clear();
    setGameStep(launcher, GameStep::UPDATE, StepState::WAITING);
    launchPendingGame(launcher);
}

static auto findGameDirectory(const std::filesystem::path& executable) -> std::filesystem::path
{
    auto directory = executable.parent_path();
    while (!directory.empty())
    {
        std::error_code error;
        for (const auto& candidate : {directory, directory / "Game"})
            if (std::filesystem::is_directory(candidate / "x64/package/gamefiles", error))
                return candidate;
        if (directory == directory.root_path())
            break;
        directory = directory.parent_path();
    }
    return {};
}

static auto resetAfterGameExit(Launcher& launcher) -> void
{
    setGameStep(launcher, GameStep::RUNTIME, StepState::WAITING);
    setGameStep(launcher, GameStep::UPDATE, StepState::WAITING);
    setGameStep(launcher, GameStep::SESSION, StepState::WAITING);
    setGameStep(launcher, GameStep::INSTALL, StepState::WAITING);
}

auto pollProcess(Launcher& launcher) -> void
{
    if (launcher.m_runtimeSetup.active())
    {
        const auto progress = launcher.m_runtimeSetup.snapshot();
        if (launcher.m_runtimeComponent != progress.m_component || launcher.m_runtimePhase != progress.m_phase ||
            launcher.m_downloadPaused != progress.m_paused)
            launcher.m_downloadCommandPending = false;
        if (launcher.m_runtimeComponent != progress.m_component || progress.m_done)
            refreshRuntimeStatus(launcher);
        launcher.m_runtimeComponent = progress.m_component;
        launcher.m_runtimePhase = progress.m_phase;
        launcher.m_downloadPaused = progress.m_paused;
        launcher.m_download = progress.m_download;
        if (progress.m_component >= 0)
            launcher.m_progress[progress.m_component] = progress.m_fraction;
        if (!progress.m_done)
            return;

        launcher.m_runtimeSetup.stop();
        if (!progress.m_error.empty())
        {
            launcher.m_status = "runtime.setup_failed";
            launcher.m_statusDetail = progress.m_error;
            launcher.m_pendingExecutable.clear();
            if (!launcher.m_uninstalling)
                setGameStep(launcher, GameStep::RUNTIME, StepState::FAILED);
            launcher.m_installMode = false;
            launcher.m_uninstalling = false;
            return;
        }

        resetRuntimePhase(launcher);
        if (!launcher.m_uninstalling)
            setGameStep(launcher, GameStep::RUNTIME, StepState::COMPLETE);
        if (!launcher.m_installMode && !launcher.m_uninstalling)
        {
            const auto game = findGameDirectory(launcher.m_pendingExecutable);
            if (!game.empty())
            {
                const auto gamePath = "runtime/prefix/drive_c/Program Files/jkchess/Game";
                launcher.m_checkingUpdate = launcher.m_process.startUpdateCheck(game,
                    launcher.m_dataDirectory / "spatula-launcher" / gamePath,
                    launcher.m_dataDirectory / "jkchess-launcher" / gamePath, launcher.m_statusDetail);
                launcher.m_status = launcher.m_checkingUpdate ? "game.checking_update" : "game.update_failed";
                setGameStep(launcher, GameStep::UPDATE, launcher.m_checkingUpdate ? StepState::ACTIVE : StepState::FAILED);
                if (!launcher.m_checkingUpdate)
                    launcher.m_pendingExecutable.clear();
                return;
            }
            setGameStep(launcher, GameStep::UPDATE, StepState::COMPLETE);
            launchPendingGame(launcher);
            return;
        }
        launchPendingGame(launcher);
        return;
    }

    if (!launcher.m_process.active())
        return;

    std::array<char, 4096> buffer{};
    for (int batch = 0; batch < 256; ++batch)
    {
        const auto count = launcher.m_process.read(buffer.data(), buffer.size());
        if (count == 0)
            break;
        std::fwrite(buffer.data(), 1, count, stdout);
        if (launcher.m_checkingUpdate && launcher.m_statusDetail.size() < 4096)
            launcher.m_statusDetail.append(buffer.data(), std::min(count, 4096 - launcher.m_statusDetail.size()));
    }
    std::fflush(stdout);

    int exitCode = 0;
    if (!launcher.m_process.poll(exitCode))
    {
        if (!launcher.m_installMode && !launcher.m_uninstalling && !launcher.m_checkingUpdate &&
            launcher.m_process.sawExecutable() && !launcher.m_process.stopping())
        {
            launcher.m_status = "game.running";
        }
        return;
    }
    const bool stopped = launcher.m_process.stoppedByUser();
    launcher.m_process.reset();
    if (std::exchange(launcher.m_checkingUpdate, false))
    {
        if (!stopped && (exitCode == 0 || exitCode == 2))
        {
            setGameStep(launcher, GameStep::UPDATE, StepState::COMPLETE);
            launcher.m_statusDetail.clear();
            launchPendingGame(launcher);
        }
        else
        {
            launcher.m_status = stopped ? "game.session_stopped" :
                exitCode == 3 ? "game.update_unresolved" : "game.update_failed";
            setGameStep(launcher, GameStep::UPDATE, stopped ? StepState::WAITING : StepState::FAILED);
            if (stopped || exitCode != 3)
                launcher.m_pendingExecutable.clear();
        }
        return;
    }
    refreshRuntimeStatus(launcher);
    if (stopped)
    {
        launcher.m_status = "game.session_stopped";
        if (launcher.m_installMode)
        {
            // 安装中断时，安装器可能已经写出了尚不能运行的客户端。
            setGameStep(launcher, GameStep::INSTALL, StepState::WAITING);
            launcher.m_installMode = false;
            launcher.m_status = "game.install_cancelled";
        }
        else if (!std::exchange(launcher.m_uninstalling, false))
        {
            resetAfterGameExit(launcher);
        }
        launcher.m_statusDetail.clear();
        return;
    }
    launcher.m_status = exitCode == 0
        ? "game.exited"
        : "game.process_failed";
    launcher.m_statusDetail = exitCode == 0 ? "" : std::to_string(exitCode);
    if (std::exchange(launcher.m_uninstalling, false))
    {
        if (isExecutableFile(launcher.m_game))
        {
            launcher.m_status = exitCode == 0 ? "game.remains" : "game.uninstall_failed";
            return;
        }

        launcher.m_game.clear();
        launcher.m_steps = {};
        if (!launcher.m_installer.empty())
            setGameStep(launcher, GameStep::PACKAGE, StepState::COMPLETE);
        std::error_code error;
        std::filesystem::remove(launcher.m_config, error);
        launcher.m_status = error ? "game.removed_entry_failed" : "game.uninstalled";
        return;
    }
    if (launcher.m_installMode)
    {
        const bool found = exitCode == 0 && discoverInstalledGame(launcher);
        launcher.m_installMode = false;
        setGameStep(launcher, GameStep::INSTALL, exitCode == 0 && found ? StepState::COMPLETE : StepState::FAILED);
        if (exitCode == 0 && !found)
            launcher.m_status = "game.install_not_found";
        else if (exitCode == 0 && launcher.m_status != "game.entry_save_failed")
            launcher.m_status = "game.install_complete";
        return;
    }
    if (exitCode == 0)
        resetAfterGameExit(launcher);
    else
        setGameStep(launcher, GameStep::SESSION, StepState::FAILED);
}

auto savePreference(const Launcher& launcher, const char* name, const char* value) -> void
{
    const auto directory = launcher.m_config.parent_path();
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    std::ofstream output(directory / name);
    output << value;
    output.close();
    if (!output)
        std::fprintf(stderr, "无法保存启动器设置: %s\n", name);
}

auto uninstallGame(Launcher& launcher) -> void
{
    if (isBusy(launcher))
        return;

    const auto uninstaller = launcher.m_game.parent_path() / "uninstall.exe";
    std::error_code error;
    if (isExecutableFile(launcher.m_game) && std::filesystem::is_regular_file(uninstaller, error))
    {
        start(launcher, uninstaller, false, true);
    }
    else
        launcher.m_status = "game.uninstaller_missing";
}

auto uninstallRuntime(Launcher& launcher) -> void
{
    if (isBusy(launcher))
        return;

    std::error_code error;
    std::filesystem::remove_all(launcher.m_runtimeRoot / g_protonDirectory, error);
    if (!error)
        std::filesystem::remove_all(launcher.m_runtimeRoot / g_steamRuntimeDirectory, error);
    if (!error)
    {
        using Iterator = std::filesystem::directory_iterator;
        auto entry = Iterator(launcher.m_runtimeRoot, error);
        if (error == std::errc::no_such_file_or_directory)
            error.clear();

        for (; !error && entry != Iterator{}; entry.increment(error))
        {
            const auto name = entry->path().filename().string();
            if (name.ends_with(".part") || name.starts_with(".proton-extract.") ||
                name.starts_with(".spatula-extract.") || name.starts_with(".runtime-extract.") || name.starts_with(".steamrt4-backup.") ||
                name == "proton-install.lock" || name == "runtime-install.lock")
                std::filesystem::remove_all(entry->path(), error);
            if (error)
                break;
        }
    }
    resetRuntimePhase(launcher);
    refreshRuntimeStatus(launcher);
    setGameStep(launcher, GameStep::RUNTIME, StepState::WAITING);
    launcher.m_status = error ? "runtime.cleanup_failed" : "runtime.cleaned";
}

auto initializeLauncher(Launcher& launcher, const std::filesystem::path& executableDirectory,
    const char* argument) -> void
{
    const char* home = std::getenv("HOME");
    const std::filesystem::path homeDirectory(home ? home : "");
    const char* xdgData = std::getenv("XDG_DATA_HOME");
    const auto data = xdgData && std::filesystem::path(xdgData).is_absolute()
        ? std::filesystem::path(xdgData) : homeDirectory / ".local/share";

    const auto binaryDirectory = executableDirectory.lexically_normal().filename().empty()
        ? executableDirectory.parent_path() : executableDirectory;
    const auto installedUmu = binaryDirectory / "../lib/spatula-launcher/umu/umu-run";
    const auto dataDirectory = data / "spatula-launcher";
    launcher.m_dataDirectory = data;
    launcher.m_runtimeRoot = dataDirectory / "runtime";
    const auto legacyRuntime = data / "jkchess-launcher/runtime";
    if (!std::filesystem::exists(launcher.m_runtimeRoot) && std::filesystem::is_directory(legacyRuntime))
        launcher.m_runtimeRoot = legacyRuntime;
    launcher.m_umu = std::filesystem::is_regular_file(installedUmu)
        ? installedUmu.lexically_normal() : std::filesystem::path(SPATULA_SOURCE_DIR) / "tools/umu/umu-run";
    const auto installedAria2 = binaryDirectory / "../lib/spatula-launcher/aria2c";
    launcher.m_aria2 = std::filesystem::is_regular_file(installedAria2)
        ? installedAria2.lexically_normal() : std::filesystem::path(SPATULA_ARIA2_PATH);

    const auto developmentRuntime = std::filesystem::path(SPATULA_SOURCE_DIR) / "runtime";
    const auto developmentUmu = developmentRuntime / "umu/umu-run";
    // 开发环境复用完整的一套运行时，避免混用不同目录的前缀和运行时文件。
    if (std::filesystem::is_directory(developmentRuntime / "prefix") &&
        runtimeReady(developmentRuntime, 0) &&
        std::filesystem::is_regular_file(developmentUmu) && access(developmentUmu.c_str(), X_OK) == 0)
    {
        launcher.m_runtimeRoot = developmentRuntime;
        launcher.m_umu = developmentUmu;
    }

    launcher.m_prefix = launcher.m_runtimeRoot / "prefix";
    refreshRuntimeStatus(launcher);
    launcher.m_localGameDirectory = homeDirectory / "App/jkchess";
    launcher.m_config = dataDirectory / "game-entry";
    const auto legacyConfig = data / "jkchess-online";
    if (!std::filesystem::exists(launcher.m_config.parent_path()) &&
        std::filesystem::is_directory(legacyConfig))
        launcher.m_config = legacyConfig / "game-entry";
    std::ifstream graphicsConfig(launcher.m_config.parent_path() / "graphics-mode");
    std::string graphicsMode;
    graphicsConfig >> graphicsMode;
    if (graphicsMode == "dxvk")
        launcher.m_graphicsMode = GraphicsMode::DXVK;
    else if (graphicsMode == "wined3d")
        launcher.m_graphicsMode = GraphicsMode::WINED3D;

    std::string saved;
    std::ifstream config(launcher.m_config);
    if (argument && isGameEntry(argument))
        launcher.m_game = std::filesystem::absolute(argument);
    else if (config >> std::quoted(saved); isExecutableFile(saved))
        launcher.m_game = saved;
    else
        discoverInstalledGame(launcher);

    if (argument && !isGameEntry(argument))
        setInstaller(launcher, std::filesystem::absolute(argument));
}
}
