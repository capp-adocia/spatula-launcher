// SPDX-License-Identifier: MIT
#include "update_check.h"

#include <archive.h>
#include <archive_entry.h>
#include <openssl/evp.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <sys/file.h>
#include <unistd.h>

namespace spatula
{
namespace fs = std::filesystem;
using Entries = std::map<std::string, std::string>;
constexpr std::size_t g_manifestLimit = 4 * 1024 * 1024;
constexpr std::size_t g_officialListLimit = 256 * 1024 * 1024;

struct UpdatePlan
{
    std::string m_version;
    Entries m_entries;
    bool m_official{false};
};

static auto fileChecksum(const fs::path& path, const std::size_t& length) -> std::optional<std::string>
{
    std::error_code error;
    if (!fs::is_regular_file(path, error))
    {
        if (error && error != std::errc::no_such_file_or_directory && error != std::errc::not_a_directory)
            throw fs::filesystem_error("Cannot inspect update file", path, error);
        return {};
    }
    std::ifstream input(path, std::ios::binary);
    std::array<unsigned char, 64 * 1024> buffer{};
    if (length == 8)
    {
        unsigned long crc = 0;
        while (input.read(reinterpret_cast<char*>(buffer.data()), buffer.size()) || input.gcount())
            crc = crc32_z(crc, buffer.data(), static_cast<std::size_t>(input.gcount()));
        if (!input.eof() || input.bad())
            throw std::runtime_error("Cannot read " + path.string());
        char value[9]{};
        std::snprintf(value, sizeof(value), "%08lx", crc);
        return std::string(value);
    }

    if (length != 32)
        throw std::runtime_error("Unsupported update checksum length");
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> digest(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!digest || EVP_DigestInit_ex(digest.get(), EVP_md5(), nullptr) != 1)
        throw std::runtime_error("Cannot initialize update checksum");
    while (input.read(reinterpret_cast<char*>(buffer.data()), buffer.size()) || input.gcount())
        if (EVP_DigestUpdate(digest.get(), buffer.data(), static_cast<std::size_t>(input.gcount())) != 1)
            throw std::runtime_error("Cannot calculate update checksum");
    if (!input.eof() || input.bad())
        throw std::runtime_error("Cannot read " + path.string());
    std::array<unsigned char, EVP_MAX_MD_SIZE> result{};
    unsigned int resultLength = 0;
    if (EVP_DigestFinal_ex(digest.get(), result.data(), &resultLength) != 1)
        throw std::runtime_error("Cannot finish update checksum");
    constexpr char hex[] = "0123456789abcdef";
    std::string value;
    value.reserve(resultLength * 2);
    for (unsigned int index = 0; index < resultLength; ++index)
    {
        value += hex[result[index] >> 4];
        value += hex[result[index] & 15];
    }
    return value;
}

static auto resourcePath(const fs::path& root, const std::string& name) -> fs::path
{
    const fs::path relative(name);
    if (relative.empty() || relative.is_absolute() || name.find_first_of(":\\") != std::string::npos ||
        name.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid update path: " + name);
    for (const auto& part : relative)
        if (part.empty() || part == "." || part == "..")
            throw std::runtime_error("Invalid update path: " + name);
    const auto path = root / relative;
    const auto resolved = fs::weakly_canonical(path).lexically_relative(root);
    if (resolved.empty() || *resolved.begin() == "..")
        throw std::runtime_error("Update path outside " + root.string() + ": " + name);
    return path;
}

static auto parseEntries(std::istream& input) -> Entries
{
    static const std::regex pattern(
        R"entry("([^"]+)"=\{"oldCrc"="[0-9a-fA-F]{8}","newCrc"="([0-9a-fA-F]{8})","size"="[0-9]+",)entry");
    Entries entries;
    std::string line;
    while (std::getline(input, line))
    {
        if (line.size() > 4096)
            throw std::runtime_error("Update manifest entry is too long");
        if (line.starts_with("\xef\xbb\xbf"))
            line.erase(0, 3);
        const auto end = line.find_last_not_of(" \t\r");
        if (end == std::string::npos)
            continue;
        line.erase(end + 1);
        line.erase(0, line.find_first_not_of(" \t"));
        std::smatch match;
        if (!std::regex_match(line, match, pattern))
            throw std::runtime_error("Unrecognized diff.txt entry");
        auto name = match[1].str();
        std::replace(name.begin(), name.end(), '\\', '/');
        auto value = match[2].str();
        std::transform(value.begin(), value.end(), value.begin(), [](const char character) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
        });
        if (!entries.emplace(name, value).second)
            throw std::runtime_error("Duplicate update file: " + name);
    }
    return entries;
}

static auto readManifest(const fs::path& path) -> std::string
{
    const std::unique_ptr<archive, decltype(&archive_read_free)> zip(archive_read_new(), archive_read_free);
    if (!zip || archive_read_support_format_zip_seekable(zip.get()) != ARCHIVE_OK ||
        archive_read_open_filename(zip.get(), path.c_str(), 64 * 1024) != ARCHIVE_OK)
        throw std::runtime_error("Cannot open update ZIP");
    archive_entry* entry{};
    while (archive_read_next_header(zip.get(), &entry) == ARCHIVE_OK)
    {
        const char* name = archive_entry_pathname(entry);
        if (!name || std::string_view(name) != "diff.txt")
            continue;
        const auto size = archive_entry_size(entry);
        if (size < 0 || std::cmp_greater(size, g_manifestLimit))
            throw std::runtime_error("Unexpected diff.txt size");
        std::string manifest(static_cast<std::size_t>(size), '\0');
        std::size_t read = 0;
        while (read < manifest.size())
        {
            const auto count = archive_read_data(zip.get(), manifest.data() + read, manifest.size() - read);
            if (count <= 0)
                throw std::runtime_error("Cannot read diff.txt");
            read += static_cast<std::size_t>(count);
        }
        char extra{};
        if (archive_read_data(zip.get(), &extra, 1) != 0)
            throw std::runtime_error("Cannot finish reading diff.txt");
        return manifest;
    }
    throw std::runtime_error("No diff.txt in update ZIP");
}

struct TemporaryFile
{
    fs::path m_path;
    ~TemporaryFile(void)
    {
        std::error_code error;
        fs::remove(m_path, error);
    }

    TemporaryFile(const TemporaryFile&) = delete;
    auto operator=(const TemporaryFile&) -> TemporaryFile& = delete;

    explicit TemporaryFile(const fs::path& directory)
    {
        auto pattern = (directory / ".spatula-XXXXXX").string();
        const int fd = mkstemp(pattern.data());
        if (fd < 0)
            throw std::runtime_error("Cannot create a temporary update file");
        close(fd);
        m_path = std::move(pattern);
    }
};

static auto readBinaryFile(const fs::path& path) -> std::vector<unsigned char>
{
    std::error_code error;
    const auto size = fs::file_size(path, error);
    if (error || size > g_officialListLimit)
        throw std::runtime_error("Unexpected official update list size");
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("Cannot open official update list");
    std::vector<unsigned char> data(static_cast<std::size_t>(size));
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!input || input.gcount() != static_cast<std::streamsize>(data.size()))
        throw std::runtime_error("Cannot read official update list");
    return data;
}

static auto readTextFile(const fs::path& path, const std::size_t& limit) -> std::string
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("Cannot open official update list");
    std::string text(limit + 1, '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (input.gcount() > static_cast<std::streamsize>(limit))
        throw std::runtime_error("Official update list is too large");
    text.resize(static_cast<std::size_t>(input.gcount()));
    return text;
}

static auto parseOfficialChecksums(const std::vector<unsigned char>& data) -> Entries
{
    // 官方清单由12字节头和300字节定长记录组成，第二组记录保存更新后的MD5。
    Entries entries;
    if (data.size() < 12 || (data.size() - 12) % 300 != 0)
        throw std::runtime_error("Unsupported official update list format");
    for (std::size_t offset = 12; offset + 288 <= data.size(); offset += 300)
    {
        const auto* pathBegin = data.data() + offset;
        const auto* pathEnd = std::find(pathBegin, data.data() + offset + 256, 0);
        if (pathEnd == data.data() + offset + 256)
            continue;
        const auto* digest = data.data() + offset + 256;
        bool valid = true;
        for (int index = 0; index < 32; ++index)
            if (!std::isxdigit(digest[index]))
                valid = false;
        if (!valid || pathEnd == pathBegin)
            continue;
        std::string path(reinterpret_cast<const char*>(pathBegin),
            static_cast<std::size_t>(pathEnd - pathBegin));
        std::replace(path.begin(), path.end(), '\\', '/');
        const auto [entry, inserted] = entries.emplace(path,
            std::string(reinterpret_cast<const char*>(digest), 32));
        if (!inserted && entry->second != std::string(reinterpret_cast<const char*>(digest), 32))
            throw std::runtime_error("Conflicting official checksums for " + path);
    }
    return entries;
}

static auto findOfficialPlan(const fs::path& overlay) -> std::optional<UpdatePlan>
{
    const auto directory = overlay / "JKDolphinConfig";
    const auto diffPath = directory / "apollo_reslist.flist.diff";
    const auto listPath = directory / "apollo_reslist.flist";
    const bool hasDiff = fs::is_regular_file(diffPath);
    const bool hasList = fs::is_regular_file(listPath);
    if (!hasDiff && !hasList)
        return {};
    if (!hasDiff || !hasList)
        throw std::runtime_error("Official update list is incomplete");

    const auto list = readBinaryFile(listPath);
    const auto checksums = parseOfficialChecksums(list);
    const auto diff = readTextFile(diffPath, g_manifestLimit);
    Entries entries;
    std::istringstream input(diff);
    std::string line;
    while (std::getline(input, line))
    {
        if (line.size() > 4096)
            throw std::runtime_error("Official update entry is too long");
        if (line.starts_with("\xef\xbb\xbf"))
            line.erase(0, 3);
        const auto end = line.find_last_not_of(" \t\r");
        if (end == std::string::npos)
            continue;
        line.erase(end + 1);
        line.erase(0, line.find_first_not_of(" \t"));
        std::replace(line.begin(), line.end(), '\\', '/');
        const auto checksum = checksums.find(line);
        if (checksum == checksums.end())
            throw std::runtime_error("Official update list has no checksum for " + line);
        if (!entries.emplace(line, checksum->second).second)
            throw std::runtime_error("Duplicate official update file: " + line);
    }
    if (entries.empty())
        throw std::runtime_error("Official update list contains no changed resources");

    // 版本文件仅用于匹配清单，资源是否同步由差分路径逐项检查。
    const auto version = checksums.find("version.ini");
    if (version == checksums.end() || fileChecksum(overlay / "version.ini", 32) != version->second)
        throw std::runtime_error("Official update list does not match the current version.ini");
    entries.erase("version.ini");
    return UpdatePlan{ "official-resource-list", std::move(entries), true };
}

static auto findPlan(const fs::path& packages, const fs::path& overlay, const fs::path& cache,
    const std::string& versionCrc)
    -> std::optional<UpdatePlan>
{
    if (const auto official = findOfficialPlan(overlay))
        return official;
    static const std::regex packageName(
        R"(StandaloneWindows64_[0-9]+(?:\.[0-9]+){3}_[0-9]+(?:\.[0-9]+){3}__([0-9]+(?:\.[0-9]+){3})\.zip)");
    std::optional<UpdatePlan> plan;
    std::string planText;
    if (fs::is_directory(packages))
    {
        for (const auto& package : fs::directory_iterator(packages))
        {
            const auto filename = package.path().filename().string();
            std::smatch match;
            if (!std::regex_match(filename, match, packageName))
                continue;
            std::string manifest;
            Entries entries;
            try
            {
                manifest = readManifest(package.path());
                std::istringstream input(manifest);
                entries = parseEntries(input);
            }
            catch (const std::runtime_error& error)
            {
                std::fprintf(stderr, "%s: %s\n", filename.c_str(), error.what());
                continue;
            }

            // 预下载包可能已经存在，因此用磁盘上的版本文件匹配补丁的目标版本。
            const auto version = entries.find("version.ini");
            if (version == entries.end() || version->second != versionCrc)
                continue;
            if (plan && (plan->m_version != match[1].str() || plan->m_entries != entries))
                throw std::runtime_error("Multiple conflicting patch lists match version.ini");
            plan = UpdatePlan{match[1].str(), std::move(entries)};
            planText = plan->m_version + '\n' + manifest;
        }
    }

    std::string cached;
    std::ifstream input(cache, std::ios::binary);
    if (input)
    {
        cached.resize(g_manifestLimit + 128);
        input.read(cached.data(), cached.size());
        if (!input.eof() || input.bad())
            throw std::runtime_error("Cannot read cached update manifest");
        cached.resize(static_cast<std::size_t>(input.gcount()));
    }

    if (plan)
    {
        if (cached != planText)
        {
            TemporaryFile temporary(cache.parent_path());
            std::ofstream output(temporary.m_path, std::ios::binary);
            output << planText;
            output.close();
            if (!output)
                throw std::runtime_error("Cannot save update manifest");
            fs::rename(temporary.m_path, cache);
        }
        return plan;
    }

    std::istringstream saved(cached);
    std::string version;
    if (!std::getline(saved, version))
        return {};
    auto entries = parseEntries(saved);
    const auto versionEntry = entries.find("version.ini");
    if (versionEntry != entries.end() && versionEntry->second == versionCrc)
        return UpdatePlan{std::move(version), std::move(entries)};
    return {};
}

static auto copyResource(const fs::path& source, const fs::path& target, const std::string& expected,
    const fs::path& version, const std::string& versionCrc, const bool& onlyMissing) -> void
{
    fs::create_directories(target.parent_path());
    TemporaryFile temporary(target.parent_path());
    fs::copy_file(source, temporary.m_path, fs::copy_options::overwrite_existing);
    if (fileChecksum(temporary.m_path, expected.size()) != expected ||
        fileChecksum(version, versionCrc.size()) != versionCrc)
        throw std::runtime_error("Version or repair source changed while copying " + target.string());
    if (onlyMissing)
        fs::create_hard_link(temporary.m_path, target);
    else
        fs::rename(temporary.m_path, target);
}

static auto repair(const fs::path& target, const std::string& name, const std::string& expected,
    const std::vector<fs::path>& roots, const fs::path& version, const std::string& versionCrc) -> bool
{
    for (const auto& root : roots)
    {
        const auto source = resourcePath(root, name);
        if (source == target || fileChecksum(source, expected.size()) != expected)
            continue;
        copyResource(source, target, expected, version, versionCrc, false);
        return fileChecksum(target, expected.size()) == expected;
    }
    return false;
}

auto runUpdateCheck(const int& argc, char** argv) -> int
{
    if (argc < 3)
        return 1;
    try
    {
        const auto game = fs::weakly_canonical(argv[2]);
        const auto files = game / "x64/package/gamefiles";
        const auto overlay = fs::weakly_canonical(files / "VersionUpdate");
        if (!fs::is_directory(overlay))
            return 2;
        const auto closeLock = [](std::FILE* file) -> void { std::fclose(file); };
        const std::unique_ptr<std::FILE, decltype(closeLock)> lock(
            std::fopen((overlay / ".spatula-update-check.lock").c_str(), "a"), closeLock);
        if (!lock || flock(fileno(lock.get()), LOCK_EX) != 0)
            throw std::runtime_error("Cannot lock the update directory");

        const auto version = overlay / "version.ini";
        const auto versionCrc = fileChecksum(version, 8);
        if (!versionCrc)
            return 2;
        const auto plan = findPlan(files / "PufferVersionUpdate/dolphin_diff", overlay,
            overlay / "game-update-check.manifest", *versionCrc);
        if (!plan)
            return 2;

        const auto streaming = fs::weakly_canonical(game / "jkchess_hd_Data/StreamingAssets");
        std::vector<fs::path> roots{streaming};
        for (int index = 3; index < argc; ++index)
        {
            const fs::path donor(argv[index]);
            roots.push_back(fs::weakly_canonical(donor / "x64/package/gamefiles/VersionUpdate"));
            roots.push_back(fs::weakly_canonical(donor / "jkchess_hd_Data/StreamingAssets"));
        }
        std::erase(roots, overlay);
        for (const auto& [name, expected] : plan->m_entries)
            resourcePath(overlay, name);

        std::vector<std::string> remaining;
        std::size_t repaired = 0;
        std::size_t fallback = 0;
        for (const auto& [name, expected] : plan->m_entries)
        {
            const auto target = resourcePath(overlay, name);
            const auto actual = fileChecksum(target, expected.size());
            if (actual == expected)
                continue;
            if (repair(target, name, expected, roots, version, *versionCrc))
            {
                ++repaired;
                continue;
            }
            // 部分资源必须落在更新目录才能加载，同一安装的基础副本可作为回退。
            if (plan->m_official && name.starts_with("AssetBundles/Windows/") && name.ends_with(".unity3d"))
            {
                const auto source = resourcePath(streaming, name);
                const auto local = fileChecksum(source, expected.size());
                if (local && (!actual || actual == local) && fs::file_size(source) > 0)
                {
                    if (!actual)
                    {
                        copyResource(source, target, *local, version, *versionCrc, true);
                        ++repaired;
                    }
                    ++fallback;
                    continue;
                }
            }
            remaining.push_back(name);
        }
        if (fileChecksum(version, versionCrc->size()) != versionCrc)
            throw std::runtime_error("VersionUpdate/version.ini changed during the check");
        std::printf("%s | checked %zu | repaired %zu | fallback %zu | unresolved %zu\n",
            plan->m_version.c_str(), plan->m_entries.size(), repaired, fallback, remaining.size());
        for (const auto& name : remaining)
            std::puts(name.c_str());
        return remaining.empty() ? 0 : 3;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
}
