/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SFDTool Copyright (C) 2026 Ryan Crepa
 */
#include "language_service.h"

#include <algorithm>
#include <cctype>
#include <clocale>
#include <cstdlib>
#include <cstring>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#include <stdlib.h>
#endif

namespace sfd {
namespace {

std::string to_lower_ascii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

// Strip encoding/modifier suffixes and normalise '-' to '_'.
std::string clean_locale(std::string value) {
    value = to_lower_ascii(std::move(value));
    const std::size_t encoding = value.find_first_of(".@");
    if (encoding != std::string::npos) {
        value.erase(encoding);
    }
    std::replace(value.begin(), value.end(), '-', '_');
    return value;
}

std::string map_locale_to_supported(const std::string& raw) {
    const std::string value = clean_locale(raw);
    if (value.empty()) {
        return std::string();
    }
    if (value == "c" || value == "posix") {
        return "en_US";
    }
    if (value.rfind("zh", 0) == 0) {
        if (value.find("tw") != std::string::npos ||
            value.find("hk") != std::string::npos ||
            value.find("mo") != std::string::npos ||
            value.find("hant") != std::string::npos) {
            return "zh_TW";
        }
        return "zh_CN";
    }
    if (value.rfind("ja", 0) == 0) return "ja_JP";
    if (value.rfind("ko", 0) == 0) return "ko_KR";
    if (value.rfind("es", 0) == 0) return "es_ES";
    if (value.rfind("fr", 0) == 0) return "fr_FR";
    if (value.rfind("de", 0) == 0) return "de_DE";
    if (value.rfind("ru", 0) == 0) return "ru_RU";
    if (value.rfind("pt", 0) == 0) {
        return value.find("br") != std::string::npos ? "pt_BR" : "pt_PT";
    }
    if (value.rfind("en", 0) == 0) return "en_US";
    return std::string();
}

std::string detect_from_environment() {
    // GNU gettext priority: LANGUAGE, LC_ALL, LC_MESSAGES, LANG.
    const char* language = std::getenv("LANGUAGE");
    if (language && *language) {
        std::string list(language);
        std::size_t start = 0;
        while (start <= list.size()) {
            const std::size_t end = list.find(':', start);
            const std::string item = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
            const std::string mapped = map_locale_to_supported(item);
            if (!mapped.empty()) {
                return mapped;
            }
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
    }
    const char* names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    for (const char* name : names) {
        const char* value = std::getenv(name);
        if (!value || !*value) {
            continue;
        }
        const std::string mapped = map_locale_to_supported(value);
        if (!mapped.empty()) {
            return mapped;
        }
    }
    return std::string();
}

#if defined(__APPLE__)
std::string detect_from_macos_preferences() {
    // GUI applications launched from Finder often do not inherit LANG.
    FILE* pipe = popen("defaults read -g AppleLanguages 2>/dev/null", "r");
    if (!pipe) {
        return std::string();
    }
    std::string output;
    char buffer[512];
    while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }
    pclose(pipe);

    // Output looks like: ( "zh-Hans-CN", "en-US" )
    std::size_t position = 0;
    while ((position = output.find('"', position)) != std::string::npos) {
        const std::size_t end = output.find('"', position + 1);
        if (end == std::string::npos) {
            break;
        }
        const std::string item = output.substr(position + 1, end - position - 1);
        const std::string mapped = map_locale_to_supported(item);
        if (!mapped.empty()) {
            return mapped;
        }
        position = end + 1;
    }
    return std::string();
}
#endif

} // namespace

const std::vector<LanguageInfo>& supported_languages() {
    static const std::vector<LanguageInfo> languages = {
        {"en_US", "English", "English"},
        {"zh_CN", "简体中文", "Simplified Chinese"},
        {"zh_TW", "繁體中文", "Traditional Chinese"},
        {"ja_JP", "日本語", "Japanese"},
        {"ko_KR", "한국어", "Korean"},
        {"es_ES", "Español", "Spanish"},
        {"fr_FR", "Français", "French"},
        {"de_DE", "Deutsch", "German"},
        {"ru_RU", "Русский", "Russian"},
        {"pt_BR", "Português (Brasil)", "Brazilian Portuguese"},
        {"pt_PT", "Português (Portugal)", "European Portuguese"},
    };
    return languages;
}

bool is_supported_language(const std::string& code) {
    if (code.empty() || code == "auto") {
        return false;
    }
    for (const auto& language : supported_languages()) {
        if (language.code == code) {
            return true;
        }
    }
    return false;
}

std::string normalize_language_code(const std::string& code) {
    if (code.empty() || code == "auto") {
        return "auto";
    }
    const std::string mapped = map_locale_to_supported(code);
    if (!mapped.empty() && is_supported_language(mapped)) {
        return mapped;
    }
    return std::string();
}

std::string detect_system_language() {
    std::string detected = detect_from_environment();
    if (!detected.empty()) {
        return detected;
    }
#if defined(__APPLE__)
    detected = detect_from_macos_preferences();
    if (!detected.empty()) {
        return detected;
    }
#endif
#ifdef _WIN32
    // Windows does not normally export LANG/LC_ALL, so ask the user's default
    // locale directly.
    LCID lcid = GetUserDefaultLCID();
    wchar_t language_buf[32] = {0};
    wchar_t country_buf[32] = {0};
    if (GetLocaleInfoW(lcid, LOCALE_SISO639LANGNAME, language_buf,
                       static_cast<int>(sizeof(language_buf) / sizeof(language_buf[0]))) > 0) {
        char language[32] = {0};
        WideCharToMultiByte(CP_ACP, 0, language_buf, -1, language, sizeof(language), nullptr, nullptr);
        std::string tag(language);
        if (GetLocaleInfoW(lcid, LOCALE_SISO3166CTRYNAME, country_buf,
                           static_cast<int>(sizeof(country_buf) / sizeof(country_buf[0]))) > 0) {
            char country[32] = {0};
            WideCharToMultiByte(CP_ACP, 0, country_buf, -1, country, sizeof(country), nullptr, nullptr);
            tag += "_";
            tag += country;
        }
        const std::string mapped = map_locale_to_supported(tag);
        if (!mapped.empty()) {
            return mapped;
        }
    }
#endif
    return "en_US";
}

std::string resolve_ui_language(const std::string& configured) {
    const std::string normalized = normalize_language_code(configured);
    if (!normalized.empty() && normalized != "auto") {
        return normalized;
    }
    return detect_system_language();
}

std::string language_native_name(const std::string& code) {
    if (code == "auto") {
        return code;
    }
    const std::string normalized = normalize_language_code(code);
    const std::string lookup = normalized.empty() ? code : normalized;
    for (const auto& language : supported_languages()) {
        if (language.code == lookup) {
            return language.native_name;
        }
    }
    return code;
}

void apply_ui_language(const std::string& configured) {
    const std::string effective = resolve_ui_language(configured);

#ifdef _WIN32
    _putenv_s("LANGUAGE", effective.c_str());
    // Existing Windows builds used a plain locale name (zh_CN / en_US).
    const char* candidates[] = {effective.c_str(), "C.UTF-8", "en_US.UTF-8", ""};
    for (const char* candidate : candidates) {
        if (setlocale(LC_ALL, candidate) != nullptr) {
            break;
        }
    }
#else
    setenv("LANGUAGE", effective.c_str(), 1);
    // Let the C runtime pick a non-C locale from the environment. GNU gettext
    // only honours LANGUAGE when the active locale is not C/POSIX.
    if (setlocale(LC_ALL, "") == nullptr) {
        setlocale(LC_ALL, "C");
    }
    const char* current = setlocale(LC_MESSAGES, nullptr);
    if (current && (std::strcmp(current, "C") == 0 || std::strcmp(current, "POSIX") == 0)) {
        const char* fallbacks[] = {"C.UTF-8", "en_US.UTF-8", "en_US.utf8"};
        for (const char* fallback : fallbacks) {
            if (setlocale(LC_MESSAGES, fallback) != nullptr) {
                break;
            }
        }
    }
#endif
}

} // namespace sfd
