// SPDX-License-Identifier: MIT
#ifndef PROCESS_H
#define PROCESS_H

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>

namespace spatula
{
enum class GraphicsMode
{
    AUTO,
    DXVK,
    WINED3D
};

class Process final
{
public:
    Process(void);
    ~Process(void);
    Process(const Process&) = delete;
    auto operator=(const Process&) -> Process& = delete;

    auto start(const std::filesystem::path& umu, const std::filesystem::path& executable,
        const std::filesystem::path& runtimeRoot, const GraphicsMode& graphicsMode, const bool& canAutoStop,
        std::string& error) -> bool;
    auto startUpdateCheck(const std::filesystem::path& game,
        const std::filesystem::path& donor, const std::filesystem::path& legacyDonor,
        std::string& error) -> bool;
    auto read(char* buffer, const std::size_t& size) -> std::size_t;
    auto poll(int& exitCode) -> bool;
    auto active(void) const -> bool;
    auto sawExecutable(void) const -> bool;
    auto stop(void) -> void;
    auto stopping(void) const -> bool;
    auto stoppedByUser(void) const -> bool;
    auto reset(void) -> void;

private:
    struct Handles;
    std::unique_ptr<Handles> m_handles;
};
}
#endif
