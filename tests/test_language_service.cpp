/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SFDTool Copyright (C) 2026 Ryan Crepa
 *
 * Tests for UI language resolution helpers.
 */
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include "language_service.h"

#include <set>
#include <string>

TEST_CASE("supported languages include the common UI languages")
{
    std::set<std::string> codes;
    for (const auto& language : sfd::supported_languages()) {
        codes.insert(language.code);
    }

    CHECK(codes.count("en_US") == 1);
    CHECK(codes.count("zh_CN") == 1);
    CHECK(codes.count("zh_TW") == 1);
    CHECK(codes.count("ja_JP") == 1);
    CHECK(codes.count("ko_KR") == 1);
    CHECK(codes.count("es_ES") == 1);
    CHECK(codes.count("fr_FR") == 1);
    CHECK(codes.count("de_DE") == 1);
    CHECK(codes.count("ru_RU") == 1);
    CHECK(codes.count("pt_BR") == 1);
    CHECK(codes.count("pt_PT") == 1);
}

TEST_CASE("locale aliases normalize to shipped language codes")
{
    CHECK(sfd::normalize_language_code("auto") == "auto");
    CHECK(sfd::normalize_language_code("") == "auto");
    CHECK(sfd::normalize_language_code("zh") == "zh_CN");
    CHECK(sfd::normalize_language_code("zh-CN") == "zh_CN");
    CHECK(sfd::normalize_language_code("zh_Hans_CN") == "zh_CN");
    CHECK(sfd::normalize_language_code("zh-Hant") == "zh_TW");
    CHECK(sfd::normalize_language_code("zh-HK") == "zh_TW");
    CHECK(sfd::normalize_language_code("ja_JP.UTF-8") == "ja_JP");
    CHECK(sfd::normalize_language_code("pt") == "pt_PT");
    CHECK(sfd::normalize_language_code("pt_PT") == "pt_PT");
    CHECK(sfd::normalize_language_code("pt_BR") == "pt_BR");
    CHECK(sfd::normalize_language_code("en_GB") == "en_US");
    CHECK(sfd::normalize_language_code("xx_YY") == "");
}

TEST_CASE("unsupported configuration falls back to a supported detected language")
{
    const std::string resolved = sfd::resolve_ui_language("xx_YY");
    CHECK(sfd::is_supported_language(resolved));
    CHECK(sfd::resolve_ui_language("") == sfd::resolve_ui_language("auto"));
}

TEST_CASE("native language names are available")
{
    CHECK(sfd::language_native_name("zh_CN") == "简体中文");
    CHECK(sfd::language_native_name("zh_TW") == "繁體中文");
    CHECK(sfd::language_native_name("ja_JP") == "日本語");
    CHECK(sfd::language_native_name("en_US") == "English");
    CHECK(sfd::language_native_name("unknown") == "unknown");
}
