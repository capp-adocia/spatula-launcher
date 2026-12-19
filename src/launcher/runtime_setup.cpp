// SPDX-License-Identifier: MIT
#include "runtime_setup.h"

#include <curl/curl.h>
#include <openssl/evp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <regex>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <netinet/in.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace spatula
{
namespace fs = std::filesystem;

struct RuntimePackage
{
    const char* m_directory;
    const char* m_extractedDirectory;
    const char* m_partial;
    const char* m_url;
    const char* m_digest;
    curl_off_t m_size;
};

static constexpr RuntimePackage g_packages[]{
    { g_protonDirectory, g_protonDirectory, "GE-Proton11-10-x86_64.tar.gz.part",
        "https://github.com/GloriousEggroll/proton-ge-custom/releases/download/GE-Proton11-10/GE-Proton11-10-x86_64.tar.gz",
        "389d15b55dc30e5e7e4779eaa1c6195365a0055fb590db170505707aa95b3518c4c65e3888cfec2aea7be1ce218309557370724d2275520a7e76360a55bdfe95", 0 },
    { g_steamRuntimeDirectory, "SteamLinuxRuntime_4", "SteamLinuxRuntime_4.tar.xz.4.0.20261209.273066.part",
        "https://repo.steampowered.com/steamrt4/images/4.0.20261209.273066/SteamLinuxRuntime_4.tar.xz",
        "137c4bbb3527de425518e404b9b188c88f07886fecc29504134f29e7f28ee0ef", 175324116 }
};

auto runtimeReady(const fs::path& root, const int& component) -> bool
{
    const auto directory = root / g_packages[component].m_directory;
    const auto executable = directory / (component == 0 ? "proton" : "umu");
    std::error_code error;
    if (!fs::is_regular_file(executable, error) || access(executable.c_str(), X_OK) != 0)
        return false;
    if (component == 0)
        return true;
    if (!fs::is_regular_file(directory / ".installed.ok", error))
        return false;
    using Iterator = fs::directory_iterator;
    for (auto entry = Iterator(directory, error); !error && entry != Iterator{}; entry.increment(error))
        if (entry->path().filename().string().starts_with("steamrt4_platform_") && entry->is_directory(error))
            return true;
    return false;
}

struct DownloadContext
{
    using Clock = std::chrono::steady_clock;
    const std::stop_token& m_stop;
    const std::atomic_bool& m_pauseRequested;
    std::mutex& m_mutex;
    RuntimeProgress& m_progress;
    curl_off_t m_offset;
    Clock::time_point m_started{};
    Clock::time_point m_sampled{};
    curl_off_t m_sampleBytes{};
    double m_elapsed{};
    double m_speed{};
    curl_off_t m_packageSize{};
};

static auto updateProgress(void* data, curl_off_t total, curl_off_t received, curl_off_t, curl_off_t) -> int
{
    auto& context = *static_cast<DownloadContext*>(data);
    if (context.m_stop.stop_requested() || context.m_pauseRequested)
        return 1;
    const auto now = DownloadContext::Clock::now();
    const auto interval = std::chrono::duration<double>(now - context.m_sampled).count();
    if (interval >= 0.5)
    {
        const auto speed = static_cast<double>(received - context.m_sampleBytes) / interval;
        context.m_speed = speed > 0.0 && context.m_speed > 0.0 ? context.m_speed * 0.65 + speed * 0.35
            : std::max(0.0, speed);
        context.m_sampled = now;
        context.m_sampleBytes = received;
    }
    const auto fullSize = static_cast<double>(total > 0 ? total + context.m_offset : context.m_packageSize);
    const auto downloaded = static_cast<double>(received) + context.m_offset;
    const std::lock_guard lock(context.m_mutex);
    auto& stats = context.m_progress.m_download;
    stats.m_elapsedSeconds = context.m_elapsed + std::chrono::duration<double>(now - context.m_started).count();
    stats.m_bytesPerSecond = context.m_speed;
    stats.m_remainingSeconds = fullSize > 0.0 && context.m_speed > 0.0
        ? std::max(0.0, fullSize - downloaded) / context.m_speed : -1.0;
    if (fullSize > 0.0)
        context.m_progress.m_fraction = static_cast<float>(
            std::clamp(downloaded / fullSize, 0.0, 1.0));
    return 0;
}

static auto writeDownload(char* data, std::size_t size, std::size_t count, void* output) -> std::size_t
{
    return std::fwrite(data, 1, size * count, static_cast<std::FILE*>(output));
}

static auto downloadOnce(const RuntimePackage& package, const fs::path& partial, DownloadContext& context) -> CURLcode
{
    std::error_code error;
    const auto size = fs::file_size(partial, error);
    if (error && error != std::errc::no_such_file_or_directory)
        throw fs::filesystem_error("Read download size", partial, error);
    context.m_offset = error ? 0 : static_cast<curl_off_t>(size);
    if (package.m_size > 0 && context.m_offset >= package.m_size)
        return CURLE_OK;

    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
    const auto closeFile = [](std::FILE* file) -> void { std::fclose(file); };
    std::unique_ptr<std::FILE, decltype(closeFile)> output(std::fopen(partial.c_str(), "ab"), closeFile);
    if (!curl || !output)
        throw std::runtime_error("Could not open download");

    curl_easy_setopt(curl.get(), CURLOPT_URL, package.m_url);
    curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
    // Ubuntu 22.04的libcurl 7.81通过位掩码限制下载和重定向协议。
#if LIBCURL_VERSION_NUM >= 0x075500
    const auto protocolStatus = curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "https");
    const auto redirectStatus = curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    const auto protocolStatus = curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
    const auto redirectStatus = curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
    if (protocolStatus != CURLE_OK)
        return protocolStatus;
    if (redirectStatus != CURLE_OK)
        return redirectStatus;
    curl_easy_setopt(curl.get(), CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl.get(), CURLOPT_RESUME_FROM_LARGE, context.m_offset);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, writeDownload);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, output.get());
    curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, updateProgress);
    curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, &context);

    // 续传时重新采样速度，累计本次任务的下载耗时，暂停时间不计入。
    context.m_started = context.m_sampled = DownloadContext::Clock::now();
    context.m_sampleBytes = 0;
    context.m_speed = 0.0;
    context.m_packageSize = package.m_size;
    const auto result = curl_easy_perform(curl.get());
    context.m_elapsed += std::chrono::duration<double>(DownloadContext::Clock::now() - context.m_started).count();
    {
        const std::lock_guard lock(context.m_mutex);
        context.m_progress.m_download = {0.0, context.m_elapsed, -1.0};
    }
    long responseCode = 0;
    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &responseCode);
    if (responseCode == 416 && context.m_offset > 0)
        return CURLE_OK;
    if (std::fflush(output.get()) != 0)
        return CURLE_WRITE_ERROR;
    return result;
}

struct Aria2Process
{
    pid_t m_pid{ -1 };
    int m_port{};
    std::string m_secret;
    std::string m_gid;

    ~Aria2Process(void)
    {
        if (m_pid > 0)
        {
            rpc("aria2.forceShutdown", "[\"token:" + m_secret + "\"]");
            wait();
            if (m_pid > 0)
            {
                int status = 0;
                const auto result = waitpid(m_pid, &status, WNOHANG);
                if (result == 0)
                {
                    kill(m_pid, SIGKILL);
                    waitpid(m_pid, nullptr, 0);
                }
                m_pid = -1;
            }
        }
    }

    auto wait(void) -> void
    {
        if (m_pid <= 0)
            return;
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            const auto result = waitpid(m_pid, nullptr, WNOHANG);
            if (result == m_pid || (result < 0 && errno == ECHILD))
            {
                m_pid = -1;
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    auto rpc(const std::string& method, const std::string& params) const -> std::string
    {
        const std::string body = "{\"jsonrpc\":\"2.0\",\"id\":\"spatula\",\"method\":\"" +
            method + "\",\"params\":" + params + "}";
        std::string response;
        std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
        if (!curl)
            return {};
        curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl.get(), CURLOPT_URL, ("http://127.0.0.1:" + std::to_string(m_port) + "/jsonrpc").c_str());
        curl_easy_setopt(curl.get(), CURLOPT_PROXY, "");
        curl_easy_setopt(curl.get(), CURLOPT_NOPROXY, "*");
        curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
        curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, +[](char* data, size_t size, size_t count, void* output) -> size_t
        {
            static_cast<std::string*>(output)->append(data, size * count);
            return size * count;
        });
        curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
        curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT_MS, 500L);
        curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT_MS, 1500L);
        curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
        curl_easy_perform(curl.get());
        curl_slist_free_all(headers);
        return response;
    }

    auto status(const std::vector<std::string>& fields) const -> std::string
    {
        std::string requested = "[";
        for (const auto& field : fields)
        {
            if (requested.size() > 1)
                requested += ',';
            requested += "\"";
            requested += field;
            requested += "\"";
        }
        requested += ']';
        return rpc("aria2.tellStatus", "[\"token:" + m_secret + "\",\"" + m_gid + "\"," + requested + "]");
    }
};

static auto chooseRpcPort(void) -> int
{
    const int socketFd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (socketFd < 0)
        throw std::system_error(errno, std::generic_category(), "socket");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    const bool bound = bind(socketFd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
    socklen_t length = sizeof(address);
    const bool read = bound && getsockname(socketFd, reinterpret_cast<sockaddr*>(&address), &length) == 0;
    const int error = errno;
    close(socketFd);
    if (!read)
        throw std::system_error(error, std::generic_category(), "select aria2 RPC port");
    return ntohs(address.sin_port);
}

static auto readDownloadStats(const std::string& response, const char* name) -> double
{
    const std::regex pattern(std::string("\"") + name +
        "\"\\s*:\\s*\"?([0-9]+)\"?");
    std::smatch match;
    if (!std::regex_search(response, match, pattern))
        return 0.0;
    return std::stod(match[1].str());
}

static auto readDownloadText(const std::string& response, const char* name) -> std::string
{
    const std::regex pattern(std::string("\"") + name +
        "\"\\s*:\\s*\"([^\"]*)\"");
    std::smatch match;
    return std::regex_search(response, match, pattern) ? match[1].str() : std::string{};
}

static auto downloadWithAria2(const RuntimePackage& package, const fs::path& partial,
    DownloadContext& context, const fs::path& aria2Path) -> CURLcode
{
    std::error_code error;
    if (!fs::is_regular_file(aria2Path, error) || access(aria2Path.c_str(), X_OK) != 0)
        return CURLE_FAILED_INIT;

    Aria2Process process;
    process.m_port = chooseRpcPort();
    std::ifstream uuid("/proc/sys/kernel/random/uuid");
    uuid >> process.m_secret;
    if (process.m_secret.empty())
        throw std::runtime_error("Could not create aria2 RPC secret");

    const int nullFd = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (nullFd < 0)
        throw std::system_error(errno, std::generic_category(), "open /dev/null");
    posix_spawn_file_actions_t actions;
    int spawnError = posix_spawn_file_actions_init(&actions);
    if (spawnError != 0)
    {
        close(nullFd);
        throw std::system_error(spawnError, std::generic_category(), "prepare aria2");
    }
    posix_spawn_file_actions_adddup2(&actions, nullFd, STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, nullFd, STDERR_FILENO);

    std::vector<std::string> values{
        aria2Path.string(), "--enable-rpc=true", "--rpc-listen-all=false",
        "--rpc-listen-port=" + std::to_string(process.m_port), "--rpc-secret=" + process.m_secret,
        "--quiet=true", "--console-log-level=error", "--summary-interval=0",
        "--max-connection-per-server=8", "--split=8", "--min-split-size=16M",
        "--file-allocation=none", "--continue=true", "--auto-save-interval=1",
        "--auto-file-renaming=false", "--allow-overwrite=false", "--max-tries=5", "--retry-wait=2",
        "--connect-timeout=15", "--timeout=30", "--dir=" + partial.parent_path().string(),
        "--out=" + partial.filename().string(), package.m_url
    };
    std::vector<char*> arguments;
    for (auto& value : values)
        arguments.push_back(value.data());
    arguments.push_back(nullptr);
    spawnError = posix_spawn(&process.m_pid, aria2Path.c_str(), &actions, nullptr, arguments.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(nullFd);
    if (spawnError != 0)
        throw std::system_error(spawnError, std::generic_category(), "start aria2");

    const auto started = DownloadContext::Clock::now();
    auto lastTick = started;
    auto elapsed = 0.0;
    auto lastPaused = false;
    bool pauseCommandSent = false;
    const auto rpcDeadline = started + std::chrono::seconds(20);
    for (;;)
    {
        if (context.m_stop.stop_requested())
        {
            process.rpc("aria2.forceShutdown", "[\"token:" + process.m_secret + "\"]");
            process.wait();
            return CURLE_ABORTED_BY_CALLBACK;
        }
        if (context.m_pauseRequested != pauseCommandSent && !process.m_gid.empty())
        {
            process.rpc(context.m_pauseRequested ? "aria2.pause" : "aria2.unpause",
                "[\"token:" + process.m_secret + "\",\"" + process.m_gid + "\"]");
            pauseCommandSent = context.m_pauseRequested;
        }

        std::string response;
        if (process.m_gid.empty())
        {
            response = process.rpc("aria2.tellActive",
                "[\"token:" + process.m_secret + "\",[\"gid\",\"status\",\"totalLength\",\"completedLength\",\"downloadSpeed\"]]");
            static const std::regex gidPattern(R"re("gid"\s*:\s*"([0-9a-f]+)")re");
            std::smatch match;
            if (std::regex_search(response, match, gidPattern))
                process.m_gid = match[1].str();
        }
        else
            response = process.status({"status", "totalLength", "completedLength", "downloadSpeed", "errorCode", "errorMessage"});

        if (!process.m_gid.empty() && !response.empty())
        {
            const auto status = readDownloadText(response, "status");
            const auto total = readDownloadStats(response, "totalLength");
            const auto completed = readDownloadStats(response, "completedLength");
            const auto speed = readDownloadStats(response, "downloadSpeed");
            const auto now = DownloadContext::Clock::now();
            const bool paused = status == "paused" || context.m_pauseRequested;
            if (!lastPaused && !paused)
                elapsed += std::chrono::duration<double>(now - lastTick).count();
            lastTick = now;
            lastPaused = paused;
            {
                const std::lock_guard lock(context.m_mutex);
                context.m_progress.m_paused = paused;
                context.m_progress.m_fraction = total > 0.0
                    ? static_cast<float>(std::clamp(completed / total, 0.0, 1.0)) : -1.0f;
                context.m_progress.m_download.m_elapsedSeconds = elapsed;
                context.m_progress.m_download.m_bytesPerSecond = paused ? 0.0 : speed;
                context.m_progress.m_download.m_remainingSeconds = total > completed && speed > 0.0
                    ? (total - completed) / speed : -1.0;
            }
            if (status == "complete")
            {
                process.rpc("aria2.shutdown", "[\"token:" + process.m_secret + "\"]");
                process.wait();
                return CURLE_OK;
            }
            if (status == "error" || status == "removed")
                throw std::runtime_error(readDownloadText(response, "errorMessage").empty()
                    ? "aria2 download failed" : readDownloadText(response, "errorMessage"));
        }
        else
        {
            int childStatus = 0;
            const auto child = waitpid(process.m_pid, &childStatus, WNOHANG);
            if (child == process.m_pid)
            {
                process.m_pid = -1;
                if (WIFEXITED(childStatus) && WEXITSTATUS(childStatus) == 0 && fs::is_regular_file(partial))
                    return CURLE_OK;
                throw std::runtime_error("aria2 stopped before the download was registered");
            }
            if (child < 0 && errno != EINTR)
                throw std::system_error(errno, std::generic_category(), "wait for aria2");
            if (DownloadContext::Clock::now() >= rpcDeadline)
                throw std::runtime_error("aria2 local RPC stopped responding");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

static auto verifyArchive(const fs::path& path, const RuntimePackage& package, const std::stop_token& stop) -> bool
{
    std::ifstream input(path, std::ios::binary);
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> digest(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    const auto* algorithm = package.m_size == 0 ? EVP_sha512() : EVP_sha256();
    if (!input || !digest || EVP_DigestInit_ex(digest.get(), algorithm, nullptr) != 1)
        throw std::runtime_error("Could not initialize archive verification");

    std::array<char, 64 * 1024> buffer{};
    while (!stop.stop_requested() && input)
    {
        input.read(buffer.data(), buffer.size());
        if (EVP_DigestUpdate(digest.get(), buffer.data(), static_cast<std::size_t>(input.gcount())) != 1)
            throw std::runtime_error("Could not calculate archive checksum");
    }
    if (stop.stop_requested())
        return false;
    if (!input.eof() || input.bad())
        throw std::runtime_error("Could not read archive");

    std::array<unsigned char, EVP_MAX_MD_SIZE> result{};
    unsigned int length = 0;
    if (EVP_DigestFinal_ex(digest.get(), result.data(), &length) != 1)
        throw std::runtime_error("Could not finalize archive checksum");
    constexpr char hex[] = "0123456789abcdef";
    std::string actual;
    actual.reserve(length * 2);
    for (unsigned int i = 0; i < length; ++i)
    {
        actual += hex[result[i] >> 4];
        actual += hex[result[i] & 15];
    }
    return actual == package.m_digest;
}

static auto extractArchive(const fs::path& archive, const fs::path& directory, const std::stop_token& stop) -> void
{
    const char* args[]{ "tar", "--extract", "--file", archive.c_str(), "--directory",
        directory.c_str(), "--no-same-owner", nullptr };
    pid_t child{};
    const int error = posix_spawnp(&child, "tar", nullptr, nullptr, const_cast<char* const*>(args), environ);
    if (error != 0)
        throw std::system_error(error, std::generic_category(), "tar");
    for (;;)
    {
        int status = 0;
        const auto result = waitpid(child, &status, WNOHANG);
        if (result == child)
        {
            if (!stop.stop_requested() && (!WIFEXITED(status) || WEXITSTATUS(status) != 0))
                throw std::runtime_error("tar failed to extract archive");
            return;
        }
        if (result < 0 && errno != EINTR)
            throw std::system_error(errno, std::generic_category(), "waitpid");
        if (stop.stop_requested())
            kill(child, SIGKILL);
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
}

struct TemporaryDirectory
{
    fs::path m_path;
    ~TemporaryDirectory(void)
    {
        std::error_code error;
        fs::remove_all(m_path, error);
    }
};

struct RuntimeLock
{
    int m_fd{ -1 };
    ~RuntimeLock(void)
    {
        if (m_fd >= 0)
            close(m_fd);
    }
};

RuntimeSetup::~RuntimeSetup(void)
{
    stop();
}

auto RuntimeSetup::active(void) const -> bool
{
    return m_worker.joinable();
}

auto RuntimeSetup::start(const fs::path& root, const fs::path& aria2) -> void
{
    m_progress = {};
    m_pauseRequested = false;
    m_worker = std::jthread([this, root, aria2](const std::stop_token& stop) -> void
    {
        prepare(stop, root, aria2);
    });
}

auto RuntimeSetup::stop(void) -> void
{
    if (m_worker.joinable())
    {
        m_worker.request_stop();
        m_worker.join();
    }
}

auto RuntimeSetup::setPaused(const bool& paused) -> void
{
    m_pauseRequested = paused;
}

auto RuntimeSetup::snapshot(void) -> RuntimeProgress
{
    const std::lock_guard lock(m_mutex);
    return m_progress;
}

auto RuntimeSetup::prepare(const std::stop_token& stop, const fs::path& root, const fs::path& aria2) -> void
{
    const auto update = [&](const RuntimePhase& phase, const float& fraction) -> void
    {
        const std::lock_guard lock(m_mutex);
        m_progress.m_phase = phase;
        m_progress.m_fraction = fraction;
    };
    try
    {
        fs::create_directories(root / "umu");
        RuntimeLock lock{ open((root / ".spatula-runtime.lock").c_str(), O_CREAT | O_CLOEXEC | O_RDWR, 0600) };
        if (lock.m_fd < 0 || flock(lock.m_fd, LOCK_EX | LOCK_NB) != 0)
            throw std::runtime_error("Runtime directory is busy or inaccessible");
        static const auto curlStatus = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (curlStatus != CURLE_OK)
            throw std::runtime_error(curl_easy_strerror(curlStatus));

        for (int index = 0; index < 2 && !stop.stop_requested(); ++index)
        {
            if (runtimeReady(root, index))
                continue;
            {
                const std::lock_guard guard(m_mutex);
                m_progress.m_component = index;
                m_progress.m_phase = RuntimePhase::DOWNLOADING;
                m_progress.m_fraction = -1.0f;
                m_progress.m_download = {};
            }
            const auto& package = g_packages[index];
            const auto partial = root / package.m_partial;
            DownloadContext download{ stop, m_pauseRequested, m_mutex, m_progress, 0 };
            int attempts = 0;
            for (;;)
            {
                const auto result = index == 0
                    ? downloadWithAria2(package, partial, download, aria2)
                    : downloadOnce(package, partial, download);
                if (stop.stop_requested())
                    return;
                if (result == CURLE_OK)
                    break;
                if (m_pauseRequested)
                {
                    {
                        const std::lock_guard guard(m_mutex);
                        m_progress.m_paused = true;
                    }
                    while (m_pauseRequested && !stop.stop_requested())
                        std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    {
                        const std::lock_guard guard(m_mutex);
                        m_progress.m_paused = false;
                    }
                    if (stop.stop_requested())
                        return;
                    continue;
                }
                if (++attempts == 3 || result == CURLE_WRITE_ERROR || result == CURLE_RANGE_ERROR)
                    throw std::runtime_error(curl_easy_strerror(result));
            }

            update(RuntimePhase::VERIFYING, 1.0f);
            if (!verifyArchive(partial, package, stop))
            {
                if (!stop.stop_requested())
                {
                    fs::remove(partial);
                    throw std::runtime_error("Archive checksum mismatch");
                }
                return;
            }

            update(RuntimePhase::EXTRACTING, 1.0f);
            auto pattern = (root / ".spatula-extract.XXXXXX").string();
            if (!mkdtemp(pattern.data()))
                throw std::system_error(errno, std::generic_category(), "mkdtemp");
            const TemporaryDirectory temporary{ pattern };
            extractArchive(partial, temporary.m_path, stop);
            if (stop.stop_requested())
                return;
            const auto extracted = temporary.m_path / package.m_extractedDirectory;
            if (index == 0)
            {
                if (access((extracted / "proton").c_str(), X_OK) != 0)
                    throw std::runtime_error("Proton executable is missing");
            }
            else
            {
                if (access((extracted / "_v2-entry-point").c_str(), X_OK) != 0 ||
                    !fs::is_directory(extracted / "steamrt4_platform_4.0.20261209.273066"))
                    throw std::runtime_error("Steam Runtime files are missing");
                fs::create_symlink("_v2-entry-point", extracted / "umu");
                std::ofstream marker(extracted / ".installed.ok");
                marker << "ok\n";
                marker.close();
                if (!marker)
                    throw std::runtime_error("Could not write Steam Runtime marker");
            }

            const auto destination = root / package.m_directory;
            const auto previous = temporary.m_path / "previous";
            if (fs::exists(fs::symlink_status(destination)))
                fs::rename(destination, previous);
            try
            {
                fs::rename(extracted, destination);
            }
            catch (...)
            {
                if (fs::exists(fs::symlink_status(previous)))
                    fs::rename(previous, destination);
                throw;
            }
            std::error_code error;
            fs::remove(partial, error);
        }
    }
    catch (const std::exception& error)
    {
        const std::lock_guard lock(m_mutex);
        m_progress.m_phase = RuntimePhase::FAILED;
        m_progress.m_error = error.what();
    }
    const std::lock_guard lock(m_mutex);
    m_progress.m_done = true;
}
}
