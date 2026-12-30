#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <cstdint>

#include "core/config.hpp"
#include "core/i18n.hpp"
#include "core/mod_context.hpp"
#include "core/theme.hpp"
#include "herding/herd_manager.hpp"

/**
 * Layered GDI+ overlay rendering both the compact auto-shown herding status HUD
 * and the interactive keyboard-driven herding controls menu (F8).
 */
class HerdOverlay {
public:
    HerdOverlay(const I18n& i18n, const Theme& theme);
    ~HerdOverlay();

    HerdOverlay(const HerdOverlay&) = delete;
    HerdOverlay& operator=(const HerdOverlay&) = delete;

    bool init(HINSTANCE hInst);
    void shutdown();

    /**
     * Polls F8/F9 hotkeys and menu navigation keys, updating the layered window on state change.
     */
    void tick(HerdManager& manager, ModConfig& cfg, HWND gameHwnd, ModSuiteContext& modCtx);

private:
    bool isKeyPressedEdge(int vk);
    bool isKeyRepeatable(int vk);
    void handleMenuInput(HerdManager& manager, ModConfig& cfg, bool& dirty);

    void hideOverlay();
    void renderHud(const HerdSnapshot& snap, const ModConfig& cfg, HWND gameHwnd);
    void renderMenu(const HerdSnapshot& snap, const ModConfig& cfg, HWND gameHwnd);
    void commitBitmapToWindow(HBITMAP hbm, int w, int h, HWND gameHwnd, bool centerOnGame, const ModConfig& cfg);

    const I18n& m_i18n;
    const Theme& m_theme;

    ULONG_PTR m_gdiplusToken = 0;
    HWND m_hwnd = nullptr;
    bool m_visible = false;
    bool m_menuOpen = false;
    int m_selectedRow = 0;

    uint64_t m_lastRenderHash = 0;
    uint8_t m_prevKeyState[256] = {};
    uint64_t m_keyRepeatMs[256] = {};
};
