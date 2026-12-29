#include "core/theme.hpp"
#include "core/json_flat.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace {

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool parseHexByte(const std::string& s, size_t off, uint8_t& out) {
    int hi = hexNibble(s[off]);
    int lo = hexNibble(s[off + 1]);
    if (hi < 0 || lo < 0) return false;
    out = static_cast<uint8_t>((hi << 4) | lo);
    return true;
}

std::string trimStr(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

bool parseInt255(const std::string& token, uint8_t& out) {
    std::string t = trimStr(token);
    if (t.empty()) return false;
    for (char c : t) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    try {
        int val = std::stoi(t);
        if (val < 0 || val > 255) return false;
        out = static_cast<uint8_t>(val);
        return true;
    } catch (...) {
        return false;
    }
}

bool parseAlphaChannel(const std::string& token, uint8_t& out) {
    std::string t = trimStr(token);
    if (t.empty()) return false;
    if (t.find('.') != std::string::npos) {
        try {
            double v = std::stod(t);
            if (v < 0.0 || v > 1.0) return false;
            out = static_cast<uint8_t>(std::lround(v * 255.0));
            return true;
        } catch (...) {
            return false;
        }
    }
    return parseInt255(t, out);
}

}

bool Theme::parseColor(const std::string& raw, ThemeColor& out) {
    std::string s = trimStr(raw);
    if (s.empty()) return false;

    if (s[0] == '#') {
        if (s.size() == 7) {
            out.a = 255;
            return parseHexByte(s, 1, out.r) && parseHexByte(s, 3, out.g) && parseHexByte(s, 5, out.b);
        }
        if (s.size() == 9) {
            return parseHexByte(s, 1, out.a) && parseHexByte(s, 3, out.r) && parseHexByte(s, 5, out.g) && parseHexByte(s, 7, out.b);
        }
        return false;
    }

    std::string lower = s;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    bool isRgb = lower.rfind("rgb(", 0) == 0 && lower.back() == ')';
    bool isRgba = lower.rfind("rgba(", 0) == 0 && lower.back() == ')';
    if (!isRgb && !isRgba) return false;

    size_t start = isRgba ? 5 : 4;
    std::string inner = s.substr(start, s.size() - start - 1);
    std::stringstream ss(inner);
    std::string parts[4];
    int count = 0;
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (count >= 4) return false;
        parts[count++] = item;
    }
    if (isRgb && count != 3) return false;
    if (isRgba && count != 4) return false;

    if (!parseInt255(parts[0], out.r) || !parseInt255(parts[1], out.g) || !parseInt255(parts[2], out.b)) {
        return false;
    }
    if (isRgba) {
        return parseAlphaChannel(parts[3], out.a);
    }
    out.a = 255;
    return true;
}

bool Theme::parseJson(const std::string& jsonText) {
    m_loaded = false;
    m_lastError.clear();

    std::unordered_map<std::string, std::string> rawMap;
    std::string parseErr;
    if (!JsonFlat::parseObject(jsonText, rawMap, parseErr)) {
        m_lastError = parseErr;
        return false;
    }

    ThemePalette pal{};
    struct KeyBind {
        const char* key;
        ThemeColor* target;
    };
    const KeyBind kBindings[] = {
        { "panel.bg", &pal.panelBg },
        { "panel.border", &pal.panelBorder },
        { "header.bg", &pal.headerBg },
        { "header.separator", &pal.headerSeparator },
        { "header.title", &pal.headerTitle },
        { "header.hotkeys", &pal.headerHotkeys },
        { "row.bg", &pal.rowBg },
        { "row.border", &pal.rowBorder },
        { "row.selected.bg", &pal.rowSelectedBg },
        { "row.selected.border", &pal.rowSelectedBorder },
        { "tab.bg", &pal.tabBg },
        { "tab.active.bg", &pal.tabActiveBg },
        { "tab.active.border", &pal.tabActiveBorder },
        { "check.on.bg", &pal.checkOnBg },
        { "check.off.bg", &pal.checkOffBg },
        { "check.border", &pal.checkBorder },
        { "footer.bg", &pal.footerBg },
        { "footer.border", &pal.footerBorder },
        { "text.primary", &pal.textPrimary },
        { "text.secondary", &pal.textSecondary },
        { "text.muted", &pal.textMuted },
        { "text.accent", &pal.textAccent },
        { "status.ok", &pal.statusOk },
        { "status.warn", &pal.statusWarn },
        { "status.alert", &pal.statusAlert },
    };

    for (const auto& kb : kBindings) {
        auto it = rawMap.find(kb.key);
        if (it == rawMap.end()) {
            m_lastError = std::string("Missing required theme key: ") + kb.key;
            return false;
        }
        if (!parseColor(it->second, *kb.target)) {
            m_lastError = std::string("Invalid color for theme key '") + kb.key + "': " + it->second;
            return false;
        }
    }

    m_palette = pal;
    m_loaded = true;
    return true;
}

bool Theme::loadFromFile(const std::wstring& filePath) {
    m_loaded = false;
    m_lastError.clear();

    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) {
        m_lastError = "Failed to open theme file.";
        return false;
    }

    std::ostringstream oss;
    oss << ifs.rdbuf();
    return parseJson(oss.str());
}
