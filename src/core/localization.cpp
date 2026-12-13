// SPDX-License-Identifier: MIT
#include "localization.h"

#include <fstream>

namespace spatula
{
Localization g_localization;

static auto loadCatalog(const std::filesystem::path& path,
    std::unordered_map<std::string, std::string>& catalog) -> void
{
    std::ifstream input(path);
    std::string line;
    while (std::getline(input, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto separator = line.find('=');
        if (separator != std::string::npos)
            catalog.insert_or_assign(line.substr(0, separator), line.substr(separator + 1));
    }
}

auto Localization::initialize(const std::filesystem::path& resourceDirectory,
    const std::filesystem::path& preferenceDirectory) -> void
{
    loadCatalog(resourceDirectory / "zh_CN.lang", m_chinese);
    loadCatalog(resourceDirectory / "en_US.lang", m_english);
    std::string language;
    std::ifstream(preferenceDirectory / "language") >> language;
    setLanguage(language == "en" ? Language::ENGLISH : Language::CHINESE);
}

auto Localization::setLanguage(const Language& language) -> void
{
    m_language = language;
}

auto Localization::getLanguage(void) const -> Language
{
    return m_language;
}

auto Localization::get(const char* key) const -> const char*
{
    if (m_language == Language::ENGLISH)
    {
        const auto translated = m_english.find(key);
        if (translated != m_english.end())
            return translated->second.c_str();
    }
    const auto entry = m_chinese.find(key);
    return entry == m_chinese.end() ? key : entry->second.c_str();
}
}
