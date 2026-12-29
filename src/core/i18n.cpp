#include "core/i18n.hpp"
#include "core/json_flat.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {

std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

bool isValidLocaleName(const std::string& locale) {
    if (locale.empty()) return false;
    for (char c : locale) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

}

std::wstring I18n::getLangDirectory(HMODULE hModule) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(hModule, path, MAX_PATH);
    std::filesystem::path p(path);
    std::filesystem::path folder = p.parent_path() / p.stem() / L"lang";
    return folder.wstring();
}

bool I18n::parseJson(const std::string& utf8Content) {
    m_strings.clear();
    m_loaded = false;
    m_lastError.clear();

    std::unordered_map<std::string, std::string> raw;
    std::string err;
    if (!JsonFlat::parseObject(utf8Content, raw, err)) {
        m_lastError = utf8ToWide(err);
        return false;
    }

    for (const auto& [k, v] : raw) {
        m_strings[k] = utf8ToWide(v);
    }
    m_loaded = true;
    return true;
}

bool I18n::loadFromFile(const std::wstring& filePath) {
    m_strings.clear();
    m_loaded = false;
    m_lastError.clear();

    std::ifstream in(filePath, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        m_lastError = L"Locale file not found: " + filePath;
        return false;
    }

    std::ostringstream ss;
    ss << in.rdbuf();
    if (!parseJson(ss.str())) {
        m_lastError = filePath + L" - " + m_lastError;
        return false;
    }
    return true;
}

bool I18n::load(HMODULE hModule, const std::string& locale) {
    m_strings.clear();
    m_loaded = false;
    m_lastError.clear();

    if (!isValidLocaleName(locale)) {
        m_lastError = L"Invalid Language value in INI: '" + utf8ToWide(locale) + L"'.";
        return false;
    }

    std::filesystem::path target = std::filesystem::path(getLangDirectory(hModule))
                                 / (utf8ToWide(locale) + L".json");
    return loadFromFile(target.wstring());
}

std::wstring I18n::get(const std::string& key) const {
    auto it = m_strings.find(key);
    if (it != m_strings.end()) {
        return it->second;
    }
    return L"[MISSING: " + utf8ToWide(key) + L"]";
}
