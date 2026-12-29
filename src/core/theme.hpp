#pragma once

#include <cstdint>
#include <string>

/**
 * 32-bit ARGB color value parsed from JSON theme definitions.
 */
struct ThemeColor {
    uint8_t a = 255;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

/**
 * Complete color palette used by the Easy Herding overlay (HUD and controls menu).
 */
struct ThemePalette {
    ThemeColor panelBg;
    ThemeColor panelBorder;
    ThemeColor headerBg;
    ThemeColor headerSeparator;
    ThemeColor headerTitle;
    ThemeColor headerHotkeys;
    ThemeColor rowBg;
    ThemeColor rowBorder;
    ThemeColor rowSelectedBg;
    ThemeColor rowSelectedBorder;
    ThemeColor tabBg;
    ThemeColor tabActiveBg;
    ThemeColor tabActiveBorder;
    ThemeColor checkOnBg;
    ThemeColor checkOffBg;
    ThemeColor checkBorder;
    ThemeColor footerBg;
    ThemeColor footerBorder;
    ThemeColor textPrimary;
    ThemeColor textSecondary;
    ThemeColor textMuted;
    ThemeColor textAccent;
    ThemeColor statusOk;
    ThemeColor statusWarn;
    ThemeColor statusAlert;
};

/**
 * Strict JSON theme loader reading colors from RDR.EasyHerding\themes\<theme>.json.
 */
class Theme {
public:
    bool loadFromFile(const std::wstring& filePath);
    bool parseJson(const std::string& jsonText);
    bool isLoaded() const { return m_loaded; }
    const ThemePalette& palette() const { return m_palette; }
    const std::string& lastError() const { return m_lastError; }
    static bool parseColor(const std::string& value, ThemeColor& out);

private:
    bool m_loaded = false;
    ThemePalette m_palette{};
    std::string m_lastError;
};
