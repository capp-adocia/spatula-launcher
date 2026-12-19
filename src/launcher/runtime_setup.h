// SPDX-License-Identifier: MIT
#ifndef RUNTIME_SETUP_H
#define RUNTIME_SETUP_H

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace spatula
{
inline constexpr char g_protonDirectory[] = "GE-Proton11-10-x86_64";
inline constexpr char g_steamRuntimeDirectory[] = "umu/steamrt4";

enum class RuntimePhase
{
    IDLE,
    DOWNLOADING,
    VERIFYING,
    EXTRACTING,
    FAILED
};

struct DownloadStats
{
    double m_bytesPerSecond{};
    double m_elapsedSeconds{};
    double m_remainingSeconds{ -1.0 };
};

struct RuntimeProgress
{
    int m_component{ -1 };
    RuntimePhase m_phase{ RuntimePhase::IDLE };
    float m_fraction{ -1.0f };
    DownloadStats m_download;
    bool m_paused{ false };
    bool m_done{ false };
    std::string m_error;
};

class RuntimeSetup final
{
public:
    RuntimeSetup(void) = default;
    ~RuntimeSetup(void);
    RuntimeSetup(const RuntimeSetup&) = delete;
    auto operator=(const RuntimeSetup&) -> RuntimeSetup& = delete;

    auto start(const std::filesystem::path& root, const std::filesystem::path& aria2) -> void;
    auto setPaused(const bool& paused) -> void;
    auto snapshot(void) -> RuntimeProgress;
    auto active(void) const -> bool;
    auto stop(void) -> void;

private:
    auto prepare(const std::stop_token& stop, const std::filesystem::path& root,
        const std::filesystem::path& aria2) -> void;

    std::mutex m_mutex;
    RuntimeProgress m_progress;
    std::atomic_bool m_pauseRequested{ false };
    std::jthread m_worker;
};

auto runtimeReady(const std::filesystem::path& root, const int& component) -> bool;
}
#endif
