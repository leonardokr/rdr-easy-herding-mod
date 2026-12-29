#pragma once

#include <windows.h>
#include <string>
#include <unordered_map>

/**
 * Strict JSON-backed internationalization loader.
 */
class I18n {
public:
    bool load(HMODULE hModule, const std::string& locale);
    bool loadFromFile(const std::wstring& filePath);
    bool parseJson(const std::string& utf8Content);
    bool isLoaded() const { return m_loaded; }
    const std::wstring& lastError() const { return m_lastError; }
    std::wstring get(const std::string& key) const;
    static std::wstring getLangDirectory(HMODULE hModule);

private:
    std::unordered_map<std::string, std::wstring> m_strings;
    std::wstring m_lastError;
    bool m_loaded = false;
};
