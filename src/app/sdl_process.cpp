// SPDX-License-Identifier: MIT
#include "launcher/process.h"
#include "launcher/runtime_setup.h"

#include <SDL3/SDL.h>
#include <vulkan/vulkan_core.h>

#include <algorithm>
#include <charconv>
#include <csignal>
#include <fstream>
#include <iterator>
#include <string_view>
#include <type_traits>
#include <vector>
#include <sys/syscall.h>
#include <unistd.h>

namespace spatula
{
static auto hasHardwareVulkan(void) -> bool
{
    // 动态探测，让没有Vulkan加载器的系统也能打开启动器。
    std::unique_ptr<SDL_SharedObject, decltype(&SDL_UnloadObject)> loader(
        SDL_LoadObject("libvulkan.so.1"), SDL_UnloadObject);
    if (!loader)
        return false;

    const auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        SDL_LoadFunction(loader.get(), "vkGetInstanceProcAddr"));
    if (!getProc)
        return false;

    const auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(getProc(nullptr, "vkCreateInstance"));
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    VkInstance instance{};
    if (!createInstance || createInstance(&info, nullptr, &instance) != VK_SUCCESS)
        return false;

    const auto destroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(getProc(instance, "vkDestroyInstance"));
    const auto destroy = [destroyInstance](VkInstance value) -> void { destroyInstance(value, nullptr); };
    const std::unique_ptr<std::remove_pointer_t<VkInstance>, decltype(destroy)> instanceGuard(instance, destroy);

    const auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
        getProc(instance, "vkEnumeratePhysicalDevices"));
    const auto getProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
        getProc(instance, "vkGetPhysicalDeviceProperties"));
    uint32_t count = 0;
    if (!enumerate || !getProperties || enumerate(instance, &count, nullptr) != VK_SUCCESS || count == 0)
        return false;

    std::vector<VkPhysicalDevice> devices(count);
    if (enumerate(instance, &count, devices.data()) != VK_SUCCESS)
        return false;
    devices.resize(count);
    for (const auto device : devices)
    {
        VkPhysicalDeviceProperties properties{};
        getProperties(device, &properties);
        if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ||
            properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ||
            properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU)
            return true;
    }
    return false;
}

namespace fs = std::filesystem;

struct SessionProcess
{
    pid_t m_pid;
    std::string m_image;
};

static auto readProcessFile(const fs::path& path) -> std::string
{
    try
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }
    catch (const std::ios_base::failure&)
    {
        // 进程可能在扫描期间退出。
        return {};
    }
}

static auto hasEnvironmentEntry(const std::string& environment, const std::string& entry) -> bool
{
    for (std::size_t start = 0; start < environment.size();)
    {
        const auto end = environment.find('\0', start);
        if (std::string_view(environment).substr(start, end - start) == entry)
            return true;
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return false;
}

static auto sessionProcesses(const std::string& tag) -> std::vector<SessionProcess>
{
    std::vector<SessionProcess> result;
    std::error_code error;
    for (auto it = fs::directory_iterator("/proc", error); !error && it != fs::directory_iterator{}; it.increment(error))
    {
        const auto directory = it->path();
        const auto name = directory.filename().string();
        pid_t pid{};
        const auto parsed = std::from_chars(name.data(), name.data() + name.size(), pid);
        if (parsed.ec != std::errc{} || parsed.ptr != name.data() + name.size() || pid <= 0)
            continue;

        const auto environment = readProcessFile(directory / "environ");
        if (!hasEnvironmentEntry(environment, tag))
            continue;

        auto image = readProcessFile(directory / "cmdline");
        image.erase(std::find(image.begin(), image.end(), '\0'), image.end());
        image.erase(0, image.find_last_of("/\\") + 1);
        result.push_back({pid, std::move(image)});
    }
    return result;
}

static auto signalSessionProcess(const SessionProcess& process, const std::string& tag, const int& signal) -> bool
{
    // pidfd将信号绑定到原进程，避免PID复用时误伤其他进程。
    const auto fd = static_cast<int>(syscall(SYS_pidfd_open, process.m_pid, 0));
    if (fd < 0)
        return false;
    const auto environment = readProcessFile(fs::path("/proc") / std::to_string(process.m_pid) / "environ");
    const bool sent = hasEnvironmentEntry(environment, tag) &&
        syscall(SYS_pidfd_send_signal, fd, signal, nullptr, 0) == 0;
    close(fd);
    return sent;
}

struct Process::Handles
{
    SDL_Process* m_process{ nullptr };
    SDL_IOStream* m_output{ nullptr };
    std::string m_executable;
    std::string m_tag;
    Uint64 m_nextCheck{};
    Uint64 m_stopRequestedAt{};
    int m_exitCode{};
    bool m_exitReceived{};
    bool m_sawExecutable{};
    bool m_canAutoStop{};
    bool m_autoStopping{};
};

Process::Process(void) : m_handles(std::make_unique<Handles>()) {}

Process::~Process(void)
{
    reset();
}

auto Process::start(const std::filesystem::path& umu, const std::filesystem::path& executable,
    const std::filesystem::path& runtimeRoot, const GraphicsMode& graphicsMode, const bool& canAutoStop,
    std::string& error) -> bool
{
    if (active())
        return false;

    const char* args[]{ umu.c_str(), executable.c_str(), nullptr };
    const auto prefix = runtimeRoot / "prefix";
    const auto proton = runtimeRoot / g_protonDirectory;
    std::string session;
    std::ifstream("/proc/sys/kernel/random/uuid") >> session;
    if (session.empty())
    {
        error = "Could not create a Wine session identifier";
        return false;
    }
    const auto workingDirectory = executable.parent_path();
    const auto properties = SDL_CreateProperties();
    auto* environment = SDL_CreateEnvironment(true);
    // 终端显式指定的后端用于单次诊断，优先于已保存的图形设置。
    const char* useWineD3D = SDL_getenv("PROTON_USE_WINED3D");
    if (!useWineD3D || !*useWineD3D)
        useWineD3D = graphicsMode == GraphicsMode::WINED3D ||
            (graphicsMode == GraphicsMode::AUTO && !hasHardwareVulkan()) ? "1" : "0";

    SDL_Log("Proton graphics: PROTON_USE_WINED3D=%s", useWineD3D);

    if (properties && environment &&
        SDL_SetEnvironmentVariable(environment, "SPATULA_SESSION_ID", session.c_str(), true) &&
        SDL_SetEnvironmentVariable(environment, "PROTON_USE_WINED3D", useWineD3D, true) &&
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
    {
        m_handles->m_output = SDL_GetProcessOutput(m_handles->m_process);
        m_handles->m_canAutoStop = canAutoStop;
        m_handles->m_executable = executable.filename().string();
        m_handles->m_tag = "SPATULA_SESSION_ID=" + session;
    }
    return active();
}

auto Process::startUpdateCheck(const fs::path& game,
    const fs::path& donor, const fs::path& legacyDonor, std::string& error) -> bool
{
    if (active())
        return false;

    const char* args[]{ "/proc/self/exe", "--check-game-update", game.c_str(), donor.c_str(), legacyDonor.c_str(), nullptr };
    const auto properties = SDL_CreateProperties();
    if (properties && SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args) &&
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true))
        m_handles->m_process = SDL_CreateProcessWithProperties(properties);
    if (active())
        m_handles->m_output = SDL_GetProcessOutput(m_handles->m_process);
    else
        error = SDL_GetError();
    SDL_DestroyProperties(properties);
    return active();
}

auto Process::read(char* buffer, const std::size_t& size) -> std::size_t
{
    return m_handles->m_output ? SDL_ReadIO(m_handles->m_output, buffer, size) : 0;
}

auto Process::poll(int& exitCode) -> bool
{
    if (!active())
        return false;

    auto& session = *m_handles;
    session.m_exitReceived = SDL_WaitProcess(session.m_process, false, &session.m_exitCode);
    if (session.m_tag.empty())
    {
        if (stopping() && !session.m_exitReceived)
            SDL_KillProcess(session.m_process, SDL_GetTicks() - session.m_stopRequestedAt >= 3000);
        exitCode = session.m_exitCode;
        return session.m_exitReceived;
    }
    const auto now = SDL_GetTicks();
    if (now < session.m_nextCheck)
        return false;
    session.m_nextCheck = now + 500;

    const auto processes = sessionProcesses(session.m_tag);
    if (session.m_exitReceived && processes.empty())
    {
        exitCode = stopping() ? 0 : session.m_exitCode;
        return true;
    }

    if (session.m_canAutoStop && !stopping())
    {
        const bool clientRunning = std::any_of(processes.begin(), processes.end(),
            [&](const SessionProcess& process) -> bool { return process.m_image == session.m_executable; });
        if (session.m_sawExecutable && !clientRunning)
        {
            session.m_autoStopping = true;
            stop();
        }
        session.m_sawExecutable |= clientRunning;
    }

    if (stopping())
    {
        const auto signal = SDL_GetTicks() - session.m_stopRequestedAt >= 3000 ? SIGKILL : SIGTERM;
        for (const auto& process : processes)
            signalSessionProcess(process, session.m_tag, signal);
        if (!session.m_exitReceived)
            SDL_KillProcess(session.m_process, signal == SIGKILL);
    }

    return false;
}

auto Process::active(void) const -> bool
{
    return m_handles->m_process != nullptr;
}

auto Process::sawExecutable(void) const -> bool
{
    return m_handles->m_sawExecutable;
}

auto Process::stop(void) -> void
{
    if (active() && !stopping())
    {
        m_handles->m_stopRequestedAt = std::max<Uint64>(1, SDL_GetTicks());
        m_handles->m_nextCheck = 0;
    }
}

auto Process::stopping(void) const -> bool
{
    return m_handles->m_stopRequestedAt != 0;
}

auto Process::stoppedByUser(void) const -> bool
{
    return stopping() && !m_handles->m_autoStopping;
}

auto Process::reset(void) -> void
{
    if (active())
        SDL_DestroyProcess(m_handles->m_process);
    *m_handles = {};
}
}
