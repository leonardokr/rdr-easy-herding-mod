#include "overlay/herd_overlay.hpp"
#include "core/draw_primitives.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

constexpr wchar_t kOverlayClassName[] = L"RdrEasyHerdingOverlayClass";
constexpr int kMenuRowCount = 7;
constexpr float kRadiusPresets[4] = { 8.0f, 10.0f, 12.0f, 16.0f };

LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int findNearestRadiusPreset(float radius) {
    int best = 1;
    float bestDiff = 1e9f;
    for (int i = 0; i < 4; ++i) {
        float d = std::fabs(kRadiusPresets[i] - radius);
        if (d < bestDiff) {
            bestDiff = d;
            best = i;
        }
    }
    return best;
}

std::wstring formatMeters(float meters, const std::wstring& unit) {
    wchar_t buf[32] = {};
    int rounded = static_cast<int>(std::lround(meters));
    swprintf_s(buf, L"%d%ls", rounded, unit.c_str());
    return buf;
}

}

HerdOverlay::HerdOverlay(const I18n& i18n, const Theme& theme)
    : m_i18n(i18n), m_theme(theme) {}

HerdOverlay::~HerdOverlay() {
    shutdown();
}

bool HerdOverlay::init(HINSTANCE hInst) {
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&m_gdiplusToken, &input, nullptr) != Gdiplus::Ok) {
        return false;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kOverlayClassName;
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kOverlayClassName,
        L"RDR Easy Herding",
        WS_POPUP,
        0, 0, 1, 1,
        nullptr, nullptr, hInst, nullptr);

    return m_hwnd != nullptr;
}

void HerdOverlay::shutdown() {
    hideOverlay();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    if (m_gdiplusToken) {
        Gdiplus::GdiplusShutdown(m_gdiplusToken);
        m_gdiplusToken = 0;
    }
}

bool HerdOverlay::isKeyPressedEdge(int vk) {
    if (vk < 0 || vk >= 256) return false;
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool wasDown = m_prevKeyState[vk] != 0;
    m_prevKeyState[vk] = down ? 1 : 0;
    if (down && !wasDown) {
        m_keyRepeatMs[vk] = GetTickCount64() + 340;
        return true;
    }
    return false;
}

bool HerdOverlay::isKeyRepeatable(int vk) {
    if (vk < 0 || vk >= 256) return false;
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool wasDown = m_prevKeyState[vk] != 0;
    m_prevKeyState[vk] = down ? 1 : 0;
    uint64_t now = GetTickCount64();
    if (down && !wasDown) {
        m_keyRepeatMs[vk] = now + 340;
        return true;
    }
    if (down && now >= m_keyRepeatMs[vk]) {
        m_keyRepeatMs[vk] = now + 90;
        return true;
    }
    return false;
}

void HerdOverlay::hideOverlay() {
    if (m_visible && m_hwnd) {
        ShowWindow(m_hwnd, SW_HIDE);
        m_visible = false;
        m_lastRenderHash = 0;
    }
}

void HerdOverlay::handleMenuInput(HerdManager& manager, ModConfig& cfg, bool& dirty) {
    if (isKeyPressedEdge(VK_ESCAPE)) {
        m_menuOpen = false;
        m_lastRenderHash = 0;
        return;
    }

    if (isKeyRepeatable(VK_UP)) {
        m_selectedRow = (m_selectedRow + kMenuRowCount - 1) % kMenuRowCount;
        dirty = true;
    }
    if (isKeyRepeatable(VK_DOWN)) {
        m_selectedRow = (m_selectedRow + 1) % kMenuRowCount;
        dirty = true;
    }

    bool leftHit = isKeyPressedEdge(VK_LEFT);
    bool rightHit = isKeyPressedEdge(VK_RIGHT);
    bool activateHit = isKeyPressedEdge(VK_SPACE) || isKeyPressedEdge(VK_RETURN);

    if (m_selectedRow == 5 && (leftHit || rightHit || activateHit)) {
        int idx = findNearestRadiusPreset(cfg.followRadiusMeters);
        if (leftHit) {
            idx = (idx + 3) % 4;
        } else {
            idx = (idx + 1) % 4;
        }
        cfg.followRadiusMeters = kRadiusPresets[idx];
        cfg.teleportPullMeters = std::max(cfg.followRadiusMeters + 12.0f, 20.0f);
        manager.updateSettings(cfg);
        dirty = true;
        return;
    }

    if (!activateHit) return;

    switch (m_selectedRow) {
        case 0:
            cfg.guideToObjective = !cfg.guideToObjective;
            manager.updateSettings(cfg);
            dirty = true;
            break;
        case 1:
            cfg.keepHerdTight = !cfg.keepHerdTight;
            manager.updateSettings(cfg);
            dirty = true;
            break;
        case 2:
            cfg.preventStampede = !cfg.preventStampede;
            manager.updateSettings(cfg);
            dirty = true;
            break;
        case 3:
            cfg.immortalHerd = !cfg.immortalHerd;
            manager.updateSettings(cfg);
            dirty = true;
            break;
        case 4:
            cfg.showHudWhenHerding = !cfg.showHudWhenHerding;
            manager.updateSettings(cfg);
            dirty = true;
            break;
        case 6:
            manager.requestRegroupNow();
            dirty = true;
            break;
        default:
            break;
    }
}

void HerdOverlay::tick(HerdManager& manager, ModConfig& cfg, HWND gameHwnd, ModSuiteContext& modCtx) {
    if (!m_hwnd || !gameHwnd || !IsWindow(gameHwnd)) return;

    HerdSnapshot snap = manager.getSnapshot();
    modCtx.setHerdingActive(snap.herdActive);

    HWND fg = GetForegroundWindow();
    bool gameFocused = (fg == gameHwnd || fg == m_hwnd);
    if (!gameFocused) {
        hideOverlay();
        return;
    }

    bool sharedF7 = (cfg.menuKey == VK_F7);
    bool canToggleMenu = !sharedF7 || (!modCtx.isGamblingActive() && (snap.herdActive || m_menuOpen));

    if (canToggleMenu) {
        if (isKeyPressedEdge(cfg.menuKey)) {
            m_menuOpen = !m_menuOpen;
            m_lastRenderHash = 0;
        }
    } else if (cfg.menuKey >= 0 && cfg.menuKey < 256) {
        m_prevKeyState[cfg.menuKey] = ((GetAsyncKeyState(cfg.menuKey) & 0x8000) != 0) ? 1 : 0;
    }

    if (cfg.regroupKey > 0 && snap.herdActive && isKeyPressedEdge(cfg.regroupKey)) {
        manager.requestRegroupNow();
        m_lastRenderHash = 0;
    }

    if (m_menuOpen) {
        bool dirty = false;
        handleMenuInput(manager, cfg, dirty);
        if (m_menuOpen) {
            if (dirty) m_lastRenderHash = 0;
            renderMenu(snap, cfg, gameHwnd);
            return;
        }
    }

    if (!cfg.enabled || !cfg.showHudWhenHerding || !snap.herdActive || snap.gamePaused) {
        hideOverlay();
        return;
    }

    renderHud(snap, cfg, gameHwnd);
}

void HerdOverlay::renderHud(const HerdSnapshot& snap, const ModConfig& cfg, HWND gameHwnd) {
    using namespace Gdiplus;
    const ThemePalette& pal = m_theme.palette();

    uint64_t nowMs = GetTickCount64();
    bool showToast = (snap.lastRegroupToastMs > 0 && nowMs - snap.lastRegroupToastMs < 2500);
    bool protectedOn = (cfg.guideToObjective || cfg.keepHerdTight || cfg.preventStampede || cfg.immortalHerd);

    uint64_t h = 0x51A7E101ULL;
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(snap.totalCattle));
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(snap.activeCattle));
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(snap.deliveredCattle));
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(snap.stragglerCount));
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(std::lround(snap.maxSpreadMeters)));
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(std::lround(snap.leaderDistMeters)));
    DrawPrimitives::hashMix(h, snap.hasObjective ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, snap.objectiveIsWaypoint ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(std::lround(snap.objectiveDistMeters)));
    DrawPrimitives::hashMix(h, cfg.guideToObjective ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, protectedOn ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, showToast ? 1ULL : 0ULL);
    if (m_visible && h == m_lastRenderHash) return;
    m_lastRenderHash = h;

    float s = cfg.scale;
    float pad = 12.0f * s;
    float headerH = 30.0f * s;
    float statusH = 24.0f * s;
    float gridRowH = 22.0f * s;
    float objRowH = snap.hasObjective ? gridRowH : 0.0f;
    float toastH = showToast ? (24.0f * s) : 0.0f;

    int w = static_cast<int>(std::lround(284.0f * s));
    int panelHeight = static_cast<int>(std::lround(headerH + pad * 0.7f + statusH + gridRowH * 2.0f + objRowH + toastH + pad));

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -panelHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HBITMAP hbm = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);
    if (!hbm) return;

    HDC memDc = CreateCompatibleDC(nullptr);
    HGDIOBJ oldObj = SelectObject(memDc, hbm);

    {
        Graphics g(memDc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.Clear(Color(0, 0, 0, 0));

        DrawPrimitives::drawPanelFrame(
            g,
            static_cast<float>(w),
            static_cast<float>(panelHeight),
            headerH,
            pad,
            s,
            pal,
            m_i18n.get("app.title"),
            m_i18n.get("hud.hotkeys"));

        FontFamily uiFam(L"Segoe UI");
        Font boldFont(&uiFam, 11.5f * s, FontStyleBold, UnitPixel);
        Font regFont(&uiFam, 11.0f * s, FontStyleRegular, UnitPixel);
        Font smallFont(&uiFam, 10.5f * s, FontStyleBold, UnitPixel);

        StringFormat sfLeft;
        sfLeft.SetAlignment(StringAlignmentNear);
        sfLeft.SetLineAlignment(StringAlignmentCenter);
        sfLeft.SetFormatFlags(StringFormatFlagsNoWrap);

        StringFormat sfRight;
        sfRight.SetAlignment(StringAlignmentFar);
        sfRight.SetLineAlignment(StringAlignmentCenter);
        sfRight.SetFormatFlags(StringFormatFlagsNoWrap);

        float y = headerH + pad * 0.5f;

        Color dotCol = DrawPrimitives::toGdiColor(
            snap.stragglerCount > 0 ? pal.statusAlert : (protectedOn ? pal.statusOk : pal.statusWarn));
        DrawPrimitives::drawStatusDot(g, pad + 5.0f * s, y + statusH * 0.5f, 4.5f * s, dotCol);

        SolidBrush priBr(DrawPrimitives::toGdiColor(pal.textPrimary));
        SolidBrush secBr(DrawPrimitives::toGdiColor(pal.textSecondary));
        SolidBrush mutBr(DrawPrimitives::toGdiColor(pal.textMuted));
        SolidBrush accBr(DrawPrimitives::toGdiColor(pal.textAccent));
        SolidBrush okBr(DrawPrimitives::toGdiColor(pal.statusOk));
        SolidBrush alertBr(DrawPrimitives::toGdiColor(pal.statusAlert));

        std::wstring statusText = m_i18n.get("hud.herd_active") + L" \u2022 " +
            m_i18n.get(protectedOn ? "hud.status_protected" : "hud.status_watching");
        RectF stRc(pad + 15.0f * s, y, w - pad * 2.0f - 15.0f * s, statusH);
        g.DrawString(statusText.c_str(), -1, &boldFont, stRc, &sfLeft, &priBr);
        y += statusH + 2.0f * s;

        float colW = (w - pad * 2.0f - 10.0f * s) * 0.5f;
        float col2X = pad + colW + 10.0f * s;
        std::wstring unitM = m_i18n.get("unit.meters");

        auto drawStatCell = [&](float cx, float cy, const std::wstring& label, const std::wstring& val, Brush* valBr) {
            RectF lRc(cx, cy, colW * 0.65f, gridRowH);
            RectF vRc(cx + colW * 0.55f, cy, colW * 0.45f, gridRowH);
            g.DrawString(label.c_str(), -1, &regFont, lRc, &sfLeft, &mutBr);
            g.DrawString(val.c_str(), -1, &boldFont, vRc, &sfRight, valBr);
        };

        drawStatCell(pad, y, m_i18n.get("hud.cattle_count"), std::to_wstring(snap.totalCattle), &priBr);
        drawStatCell(col2X, y, m_i18n.get("hud.delivered"), std::to_wstring(snap.deliveredCattle), &okBr);
        y += gridRowH;

        drawStatCell(
            pad, y,
            m_i18n.get("hud.stragglers"),
            std::to_wstring(snap.stragglerCount),
            snap.stragglerCount > 0 ? static_cast<Brush*>(&alertBr) : static_cast<Brush*>(&okBr));
        drawStatCell(
            col2X, y,
            m_i18n.get("hud.max_spread"),
            formatMeters(snap.maxSpreadMeters, unitM),
            snap.maxSpreadMeters > cfg.followRadiusMeters ? static_cast<Brush*>(&accBr) : static_cast<Brush*>(&secBr));
        y += gridRowH;

        if (snap.hasObjective) {
            std::wstring objLbl = m_i18n.get(snap.objectiveIsWaypoint ? "hud.waypoint" : "hud.objective");
            drawStatCell(
                pad, y,
                objLbl,
                formatMeters(snap.objectiveDistMeters, unitM),
                cfg.guideToObjective ? static_cast<Brush*>(&accBr) : static_cast<Brush*>(&secBr));
            drawStatCell(
                col2X, y,
                m_i18n.get("hud.leader_dist"),
                formatMeters(snap.leaderDistMeters, unitM),
                &secBr);
            y += gridRowH;
        }

        if (showToast) {
            y += 3.0f * s;
            SolidBrush toastBg(Color(210, 22, 74, 44));
            g.FillRectangle(&toastBg, pad, y, w - pad * 2.0f, 20.0f * s);
            RectF tRc(pad + 6.0f * s, y, w - pad * 2.0f - 12.0f * s, 20.0f * s);
            g.DrawString(m_i18n.get("hud.regrouped_toast").c_str(), -1, &smallFont, tRc, &sfLeft, &okBr);
        }
    }

    SelectObject(memDc, oldObj);
    DeleteDC(memDc);

    commitBitmapToWindow(hbm, w, panelHeight, gameHwnd, false, cfg);
    DeleteObject(hbm);
}

void HerdOverlay::renderMenu(const HerdSnapshot& snap, const ModConfig& cfg, HWND gameHwnd) {
    using namespace Gdiplus;
    const ThemePalette& pal = m_theme.palette();

    uint64_t h = 0x9E001234ULL;
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(m_selectedRow));
    DrawPrimitives::hashMix(h, cfg.guideToObjective ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, cfg.keepHerdTight ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, cfg.preventStampede ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, cfg.immortalHerd ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, cfg.showHudWhenHerding ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(std::lround(cfg.followRadiusMeters * 10.0f)));
    DrawPrimitives::hashMix(h, snap.herdActive ? 1ULL : 0ULL);
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(snap.totalCattle));
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(snap.deliveredCattle));
    DrawPrimitives::hashMix(h, static_cast<uint64_t>(snap.stragglerCount));
    if (m_visible && h == m_lastRenderHash) return;
    m_lastRenderHash = h;

    float s = cfg.scale;
    float pad = 14.0f * s;
    float headerH = 34.0f * s;
    float statusBarH = 26.0f * s;
    float rowH = 44.0f * s;
    float rowGap = 6.0f * s;
    float footerH = 28.0f * s;

    int w = static_cast<int>(std::lround(460.0f * s));
    int panelHeight = static_cast<int>(std::lround(
        headerH + pad * 0.7f + statusBarH + pad * 0.6f +
        kMenuRowCount * rowH + (kMenuRowCount - 1) * rowGap +
        pad * 0.8f + footerH));

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -panelHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HBITMAP hbm = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);
    if (!hbm) return;

    HDC memDc = CreateCompatibleDC(nullptr);
    HGDIOBJ oldObj = SelectObject(memDc, hbm);

    {
        Graphics g(memDc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.Clear(Color(0, 0, 0, 0));

        DrawPrimitives::drawPanelFrame(
            g,
            static_cast<float>(w),
            static_cast<float>(panelHeight),
            headerH,
            pad,
            s,
            pal,
            m_i18n.get("menu.title"),
            m_i18n.get("menu.hotkeys"));

        FontFamily uiFam(L"Segoe UI");
        Font rowTitleFont(&uiFam, 12.5f * s, FontStyleBold, UnitPixel);
        Font rowDescFont(&uiFam, 10.5f * s, FontStyleRegular, UnitPixel);
        Font statusFont(&uiFam, 11.0f * s, FontStyleBold, UnitPixel);
        Font footerFont(&uiFam, 10.0f * s, FontStyleRegular, UnitPixel);

        StringFormat sfLeft;
        sfLeft.SetAlignment(StringAlignmentNear);
        sfLeft.SetLineAlignment(StringAlignmentCenter);
        sfLeft.SetFormatFlags(StringFormatFlagsNoWrap);
        sfLeft.SetTrimming(StringTrimmingEllipsisCharacter);

        StringFormat sfRight;
        sfRight.SetAlignment(StringAlignmentFar);
        sfRight.SetLineAlignment(StringAlignmentCenter);
        sfRight.SetFormatFlags(StringFormatFlagsNoWrap);

        SolidBrush priBr(DrawPrimitives::toGdiColor(pal.textPrimary));
        SolidBrush mutBr(DrawPrimitives::toGdiColor(pal.textMuted));
        SolidBrush accBr(DrawPrimitives::toGdiColor(pal.textAccent));
        SolidBrush okBr(DrawPrimitives::toGdiColor(pal.statusOk));

        float y = headerH + pad * 0.65f;

        SolidBrush stBg(DrawPrimitives::toGdiColor(pal.rowBg));
        Pen stPen(DrawPrimitives::toGdiColor(pal.rowBorder), 1.0f);
        g.FillRectangle(&stBg, pad, y, w - pad * 2.0f, statusBarH);
        g.DrawRectangle(&stPen, pad, y, w - pad * 2.0f, statusBarH);

        Color dotCol = DrawPrimitives::toGdiColor(snap.herdActive ? pal.statusOk : pal.textMuted);
        DrawPrimitives::drawStatusDot(g, pad + 12.0f * s, y + statusBarH * 0.5f, 4.5f * s, dotCol);

        std::wstring stMsg;
        if (snap.herdActive) {
            stMsg = m_i18n.get("menu.status.active_herd") + L" \u2022 " +
                m_i18n.get("hud.cattle_count") + L": " + std::to_wstring(snap.totalCattle) +
                L"  |  " + m_i18n.get("hud.delivered") + L": " + std::to_wstring(snap.deliveredCattle) +
                L"  |  " + m_i18n.get("hud.stragglers") + L": " + std::to_wstring(snap.stragglerCount);
        } else {
            stMsg = m_i18n.get("menu.status.no_herd");
        }
        RectF stRc(pad + 24.0f * s, y, w - pad * 2.0f - 32.0f * s, statusBarH);
        g.DrawString(stMsg.c_str(), -1, &statusFont, stRc, &sfLeft, snap.herdActive ? &okBr : &mutBr);

        y += statusBarH + pad * 0.6f;

        struct RowSpec {
            const char* titleKey;
            const char* descKey;
            bool isCheckbox;
            bool checked;
        };

        const RowSpec rows[kMenuRowCount] = {
            { "menu.opt.guide_objective",  "menu.opt.guide_objective_desc",  true,  cfg.guideToObjective },
            { "menu.opt.keep_tight",       "menu.opt.keep_tight_desc",       true,  cfg.keepHerdTight },
            { "menu.opt.prevent_stampede", "menu.opt.prevent_stampede_desc", true,  cfg.preventStampede },
            { "menu.opt.immortal_herd",    "menu.opt.immortal_herd_desc",    true,  cfg.immortalHerd },
            { "menu.opt.show_hud",         "menu.opt.show_hud_desc",         true,  cfg.showHudWhenHerding },
            { "menu.opt.follow_radius",    "menu.opt.follow_radius_desc",    false, false },
            { "menu.opt.regroup_now",      "menu.opt.regroup_now_desc",      false, false },
        };

        std::wstring unitM = m_i18n.get("unit.meters");

        for (int i = 0; i < kMenuRowCount; ++i) {
            bool sel = (i == m_selectedRow);
            SolidBrush rBg(DrawPrimitives::toGdiColor(sel ? pal.rowSelectedBg : pal.rowBg));
            Pen rPen(DrawPrimitives::toGdiColor(sel ? pal.rowSelectedBorder : pal.rowBorder), sel ? 1.5f * s : 1.0f);

            float rx = pad;
            float rw = w - pad * 2.0f;
            g.FillRectangle(&rBg, rx, y, rw, rowH);
            g.DrawRectangle(&rPen, rx, y, rw, rowH);

            float textX = rx + 12.0f * s;
            float textW = rw - 24.0f * s;

            if (rows[i].isCheckbox) {
                float cbSz = 16.0f * s;
                DrawPrimitives::drawCheckbox(
                    g,
                    rx + 12.0f * s,
                    y + (rowH - cbSz) * 0.5f,
                    cbSz,
                    rows[i].checked,
                    pal);
                textX = rx + 38.0f * s;
                textW = rw - 50.0f * s;
            }

            RectF tRc(textX, y + 4.0f * s, textW, 20.0f * s);
            RectF dRc(textX, y + 23.0f * s, textW, 16.0f * s);

            Brush* titleBrush = (i == 6) ? static_cast<Brush*>(&accBr) : static_cast<Brush*>(&priBr);
            g.DrawString(m_i18n.get(rows[i].titleKey).c_str(), -1, &rowTitleFont, tRc, &sfLeft, titleBrush);
            g.DrawString(m_i18n.get(rows[i].descKey).c_str(), -1, &rowDescFont, dRc, &sfLeft, &mutBr);

            if (i == 5) {
                std::wstring valStr = L"\u25C0  " + formatMeters(cfg.followRadiusMeters, unitM) + L"  \u25B6";
                RectF vRc(rx + rw - 110.0f * s, y + 4.0f * s, 98.0f * s, 20.0f * s);
                g.DrawString(valStr.c_str(), -1, &rowTitleFont, vRc, &sfRight, &accBr);
            }

            y += rowH + rowGap;
        }

        float footY = static_cast<float>(panelHeight) - footerH;
        SolidBrush fBg(DrawPrimitives::toGdiColor(pal.footerBg));
        Pen fPen(DrawPrimitives::toGdiColor(pal.footerBorder), 1.0f);
        g.FillRectangle(&fBg, 0.0f, footY, static_cast<float>(w), footerH);
        g.DrawLine(&fPen, 0.0f, footY, static_cast<float>(w), footY);

        StringFormat sfCenter;
        sfCenter.SetAlignment(StringAlignmentCenter);
        sfCenter.SetLineAlignment(StringAlignmentCenter);
        sfCenter.SetFormatFlags(StringFormatFlagsNoWrap);

        RectF fRc(pad, footY, w - pad * 2.0f, footerH);
        g.DrawString(m_i18n.get("menu.footer").c_str(), -1, &footerFont, fRc, &sfCenter, &mutBr);
    }

    SelectObject(memDc, oldObj);
    DeleteDC(memDc);

    commitBitmapToWindow(hbm, w, panelHeight, gameHwnd, true, cfg);
    DeleteObject(hbm);
}

void HerdOverlay::commitBitmapToWindow(HBITMAP hbm, int w, int h, HWND gameHwnd, bool centerOnGame, const ModConfig& cfg) {
    RECT rc{};
    if (!GetClientRect(gameHwnd, &rc)) return;
    POINT tl{ rc.left, rc.top };
    POINT br{ rc.right, rc.bottom };
    ClientToScreen(gameHwnd, &tl);
    ClientToScreen(gameHwnd, &br);

    int gameW = br.x - tl.x;
    int gameH = br.y - tl.y;

    int x = tl.x + cfg.marginX;
    int y = tl.y + cfg.marginY;

    if (centerOnGame) {
        x = tl.x + (gameW - w) / 2;
        y = tl.y + (gameH - h) / 2;
    } else {
        switch (cfg.anchor) {
            case OverlayAnchor::TopLeft:
                x = tl.x + cfg.marginX;
                y = tl.y + cfg.marginY;
                break;
            case OverlayAnchor::TopRight:
                x = br.x - w - cfg.marginX;
                y = tl.y + cfg.marginY;
                break;
            case OverlayAnchor::BottomLeft:
                x = tl.x + cfg.marginX;
                y = br.y - h - cfg.marginY;
                break;
            case OverlayAnchor::BottomRight:
                x = br.x - w - cfg.marginX;
                y = br.y - h - cfg.marginY;
                break;
        }
    }

    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    HGDIOBJ oldObj = SelectObject(memDc, hbm);

    POINT ptSrc{ 0, 0 };
    POINT ptDst{ x, y };
    SIZE sz{ w, h };
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(m_hwnd, screenDc, &ptDst, &sz, memDc, &ptSrc, 0, &bf, ULW_ALPHA);

    SelectObject(memDc, oldObj);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);

    if (!m_visible) {
        ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        m_visible = true;
    }
    SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
