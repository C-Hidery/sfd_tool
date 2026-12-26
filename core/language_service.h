/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SFDTool Copyright (C) 2026 Ryan Crepa
 */
#pragma once

#include <string>
#include <vector>

namespace sfd {

struct LanguageInfo {
    std::string code;         // gettext locale name, e.g. "zh_CN"
    std::string native_name;  // shown in the language selector, e.g. "简体中文"
    std::string english_name; // for logs / documentation
};

// Languages the application ships translations for, in menu order.
// English is the source language (msgid), so it has no .po/.mo catalogue.
const std::vector<LanguageInfo>& supported_languages();

// True when `code` is one of the shipped language codes (not "auto").
bool is_supported_language(const std::string& code);

// Normalise a locale/config value to a shipped language code.
// Returns "auto" for empty/"auto", and an empty string for an unsupported value.
std::string normalize_language_code(const std::string& code);

// Detect the best shipped language from the current system locale.
// Never returns an empty string; falls back to English.
std::string detect_system_language();

// Resolve "auto"/empty to the detected system language, otherwise normalise the
// configured value. Always returns a shipped language code.
std::string resolve_ui_language(const std::string& configured);

// Native display name for a shipped language code. Returns the code itself when
// unknown.
std::string language_native_name(const std::string& code);

// Configure gettext/C runtime locale for the current UI language. Should be
// called once at startup (and again before rebuilding the GUI in place).
void apply_ui_language(const std::string& configured);

} // namespace sfd
