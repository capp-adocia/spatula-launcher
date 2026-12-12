#include "launcher/process.h"
#include "launcher/runtime_setup.h"

#include <SDL3/SDL.h>

namespace spatula
{
struct Process::Handles
{
    SDL_Process* m_process{ nullptr };
    SDL_IOStream* m_output{ nullptr };
};

Process::Process(void) : m_handles(std::make_unique<Handles>()) {}

Process::~Process(void)
{
    reset();
}

auto Process::start(const std::filesystem::path& umu, const std::filesystem::path& executable,
    const std::filesystem::path& runtimeRoot, std::string& error) -> bool
{
    if (active())
        return false;

    const char* args[]{ umu.c_str(), executable.c_str(), nullptr };
    const auto prefix = runtimeRoot / "prefix";
    const auto proton = runtimeRoot / g_protonDirectory;
    const auto workingDirectory = executable.parent_path();
    const auto properties = SDL_CreateProperties();
    auto* environment = SDL_CreateEnvironment(true);
    if (properties && environment &&
        SDL_SetEnvironmentVariable(environment, "UMU_FOLDERS_PATH", runtimeRoot.c_str(), true) &&
        SDL_SetEnvironmentVariable(environment, "UMU_RUNTIME_UPDATE", "0", true) &&
        SDL_SetEnvironmentVariable(environment, "PROTONPATH", proton.c_str(), true) &&
        SDL_SetEnvironmentVariable(environment, "WINEPREFIX", prefix.c_str(), true) &&
        SDL_SetStringProperty(properties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, workingDirectory.c_str()) &&
        SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment) &&
        SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args) &&
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true))
    {
        m_handles->m_process = SDL_CreateProcessWithProperties(properties);
    }
    if (!active())
        error = SDL_GetError();
    SDL_DestroyEnvironment(environment);
    SDL_DestroyProperties(properties);
    if (active())
        m_handles->m_output = SDL_GetProcessOutput(m_handles->m_process);
    return active();
}

auto Process::read(char* buffer, const std::size_t& size) -> std::size_t
{
    return m_handles->m_output ? SDL_ReadIO(m_handles->m_output, buffer, size) : 0;
}

auto Process::poll(int& exitCode) -> bool
{
    return active() && SDL_WaitProcess(m_handles->m_process, false, &exitCode);
}

auto Process::active(void) const -> bool
{
    return m_handles->m_process != nullptr;
}

auto Process::reset(void) -> void
{
    if (active())
        SDL_DestroyProcess(m_handles->m_process);
    *m_handles = {};
}
}
