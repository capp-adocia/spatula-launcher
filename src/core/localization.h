// SPDX-License-Identifier: MIT
#ifndef LOCALIZATION_H
#define LOCALIZATION_H

#include <filesystem>
#include <string>
#include <unordered_map>

namespace spatula
{
enum class Language
{
    CHINESE,
    ENGLISH
};

class Localization final
{
public:
    auto initialize(const std::filesystem::path& resourceDirectory,
        const std::filesystem::path& preferenceDirectory) -> void;
    auto setLanguage(const Language& language) -> void;
    auto getLanguage(void) const -> Language;
    auto get(const char* key) const -> const char*;

private:
    std::unordered_map<std::string, std::string> m_chinese;
    std::unordered_map<std::string, std::string> m_english;
    Language m_language{ Language::CHINESE };
};

extern Localization g_localization;
}
#endif
