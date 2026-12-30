#pragma once

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <string>

/**
 * Corner anchor position for the compact herding HUD overlay.
 */
enum class OverlayAnchor {
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight
};

/**
 * Runtime configuration loaded from and persisted to RDR.EasyHerding.ini.
 */
struct ModConfig {
    bool enabled = true;
    bool guideToObjective = true;
    bool keepHerdTight = true;
    bool preventStampede = true;
    bool immortalHerd = true;
    bool showHudWhenHerding = true;

    std::string language = "en_US";
    std::string theme = "neutral";

    float followRadiusMeters = 10.0f;
    float teleportPullMeters = 22.0f;

    int menuKey = VK_F7;
    int regroupKey = 0;

    OverlayAnchor anchor = OverlayAnchor::TopRight;
    float scale = 1.0f;
    int marginX = 24;
    int marginY = 24;
};

/**
 * Utilities for locating, reading, creating, and saving RDR.EasyHerding.ini.
 */
namespace ConfigUtil {

inline std::wstring getDllDirectory(HMODULE hMod) {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(hMod, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L".";
    std::wstring path(buf, n);
    size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : path.substr(0, pos);
}

inline std::wstring getIniPath(HMODULE hMod) {
    return getDllDirectory(hMod) + L"\\RDR.EasyHerding.ini";
}

inline std::wstring getLocaleFilePath(HMODULE hMod, const std::string& langCode) {
    std::wstring wcode(langCode.begin(), langCode.end());
    return getDllDirectory(hMod) + L"\\RDR.EasyHerding\\lang\\" + wcode + L".json";
}

inline std::wstring getThemeFilePath(HMODULE hMod, const std::string& themeName) {
    std::wstring wname(themeName.begin(), themeName.end());
    return getDllDirectory(hMod) + L"\\RDR.EasyHerding\\themes\\" + wname + L".json";
}

inline std::string toLowerTrim(const std::string& in) {
    size_t a = 0;
    while (a < in.size() && std::isspace(static_cast<unsigned char>(in[a]))) a++;
    size_t b = in.size();
    while (b > a && std::isspace(static_cast<unsigned char>(in[b - 1]))) b--;
    std::string out = in.substr(a, b - a);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

inline std::string sanitizeName(const std::string& in, const char* fallback) {
    std::string out;
    for (char c : in) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') {
            out.push_back(c);
        }
    }
    return out.empty() ? std::string(fallback) : out;
}

inline int parseVkCode(const std::wstring& s, int fallback) {
    if (s.empty()) return fallback;
    try {
        int v = std::stoi(s, nullptr, 0);
        return (v >= 0x08 && v <= 0xFE) ? v : fallback;
    } catch (...) {
        return fallback;
    }
}

inline void writeDefaultIniIfMissing(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return;

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs.is_open()) return;
    ofs << "; RDR.EasyHerding - Red Dead Redemption (PC) Cattle Herding Assist & Anti-Stampede\r\n"
        << ";\r\n"
        << "; Hotkeys use Windows Virtual-Key codes (hex or decimal):\r\n"
        << ";   F7 = 0x76 (118) - Universal Context Menu (opens Easy Herding while herding)\r\n"
        << ";   RegroupKey = 0 (disabled by default; use the F7 menu button, or set e.g. 0x78 for F9)\r\n"
        << ";\r\n"
        << "[General]\r\n"
        << "Enabled=1\r\n"
        << "GuideToObjective=1\r\n"
        << "KeepHerdTight=1\r\n"
        << "PreventStampede=1\r\n"
        << "ImmortalHerd=1\r\n"
        << "ShowHudWhenHerding=1\r\n"
        << "Language=en_US\r\n"
        << "Theme=neutral\r\n"
        << "\r\n"
        << "[Herding]\r\n"
        << "FollowRadiusMeters=10.0\r\n"
        << "TeleportPullMeters=22.0\r\n"
        << "\r\n"
        << "[Hotkeys]\r\n"
        << "MenuKey=0x76\r\n"
        << "RegroupKey=0\r\n"
        << "\r\n"
        << "[Overlay]\r\n"
        << "Anchor=top-right\r\n"
        << "Scale=1.0\r\n"
        << "MarginX=24\r\n"
        << "MarginY=24\r\n";
}

inline ModConfig loadConfig(HMODULE hMod) {
    ModConfig cfg;
    std::wstring path = getIniPath(hMod);
    writeDefaultIniIfMissing(path);

    cfg.enabled = GetPrivateProfileIntW(L"General", L"Enabled", 1, path.c_str()) != 0;
    cfg.guideToObjective = GetPrivateProfileIntW(L"General", L"GuideToObjective", 1, path.c_str()) != 0;
    cfg.keepHerdTight = GetPrivateProfileIntW(L"General", L"KeepHerdTight", 1, path.c_str()) != 0;
    cfg.preventStampede = GetPrivateProfileIntW(L"General", L"PreventStampede", 1, path.c_str()) != 0;
    cfg.immortalHerd = GetPrivateProfileIntW(L"General", L"ImmortalHerd", 1, path.c_str()) != 0;
    cfg.showHudWhenHerding = GetPrivateProfileIntW(L"General", L"ShowHudWhenHerding", 1, path.c_str()) != 0;

    wchar_t buf[512] = {};
    auto readNarrow = [&](const wchar_t* sec, const wchar_t* key, const wchar_t* def) -> std::string {
        GetPrivateProfileStringW(sec, key, def, buf, 512, path.c_str());
        std::string out;
        for (size_t i = 0; buf[i] != L'\0'; ++i) {
            wchar_t ch = buf[i];
            if (ch >= 0x20 && ch <= 0x7E) out.push_back(static_cast<char>(ch));
        }
        return out;
    };

    cfg.language = sanitizeName(readNarrow(L"General", L"Language", L"en_US"), "en_US");
    cfg.theme = sanitizeName(readNarrow(L"General", L"Theme", L"neutral"), "neutral");

    try {
        cfg.followRadiusMeters = std::clamp(std::stof(readNarrow(L"Herding", L"FollowRadiusMeters", L"10.0")), 5.0f, 30.0f);
    } catch (...) {
        cfg.followRadiusMeters = 10.0f;
    }
    try {
        cfg.teleportPullMeters = std::clamp(std::stof(readNarrow(L"Herding", L"TeleportPullMeters", L"22.0")), 12.0f, 60.0f);
    } catch (...) {
        cfg.teleportPullMeters = 22.0f;
    }
    if (cfg.teleportPullMeters < cfg.followRadiusMeters + 4.0f) {
        cfg.teleportPullMeters = cfg.followRadiusMeters + 4.0f;
    }

    GetPrivateProfileStringW(L"Hotkeys", L"MenuKey", L"0x76", buf, 64, path.c_str());
    cfg.menuKey = parseVkCode(buf, VK_F7);
    GetPrivateProfileStringW(L"Hotkeys", L"RegroupKey", L"0", buf, 64, path.c_str());
    cfg.regroupKey = (std::wcscmp(buf, L"0") == 0) ? 0 : parseVkCode(buf, 0);

    std::string anchorStr = toLowerTrim(readNarrow(L"Overlay", L"Anchor", L"top-right"));
    if (anchorStr == "top-left") cfg.anchor = OverlayAnchor::TopLeft;
    else if (anchorStr == "bottom-left") cfg.anchor = OverlayAnchor::BottomLeft;
    else if (anchorStr == "bottom-right") cfg.anchor = OverlayAnchor::BottomRight;
    else cfg.anchor = OverlayAnchor::TopRight;

    try {
        cfg.scale = std::clamp(std::stof(readNarrow(L"Overlay", L"Scale", L"1.0")), 0.6f, 2.0f);
    } catch (...) {
        cfg.scale = 1.0f;
    }
    cfg.marginX = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Overlay", L"MarginX", 24, path.c_str())), 0, 500);
    cfg.marginY = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Overlay", L"MarginY", 24, path.c_str())), 0, 500);

    return cfg;
}

inline void saveRuntimeSettings(HMODULE hMod, const ModConfig& cfg) {
    std::wstring path = getIniPath(hMod);
    WritePrivateProfileStringW(L"General", L"GuideToObjective", cfg.guideToObjective ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"General", L"KeepHerdTight", cfg.keepHerdTight ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"General", L"PreventStampede", cfg.preventStampede ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"General", L"ImmortalHerd", cfg.immortalHerd ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"General", L"ShowHudWhenHerding", cfg.showHudWhenHerding ? L"1" : L"0", path.c_str());

    wchar_t numBuf[32] = {};
    swprintf_s(numBuf, L"%.1f", cfg.followRadiusMeters);
    WritePrivateProfileStringW(L"Herding", L"FollowRadiusMeters", numBuf, path.c_str());

    swprintf_s(numBuf, L"%.1f", cfg.teleportPullMeters);
    WritePrivateProfileStringW(L"Herding", L"TeleportPullMeters", numBuf, path.c_str());
}

}
