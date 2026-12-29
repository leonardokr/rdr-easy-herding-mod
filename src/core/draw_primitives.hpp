#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <cstdint>
#include <string>

#include "core/theme.hpp"

/**
 * Shared GDI+ drawing and state hashing primitives for the Easy Herding overlay.
 */
namespace DrawPrimitives {

inline Gdiplus::Color toGdiColor(const ThemeColor& c) {
    return Gdiplus::Color(c.a, c.r, c.g, c.b);
}

inline void hashMix(uint64_t& h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
}

void drawPanelFrame(
    Gdiplus::Graphics& g,
    float panelW,
    float panelH,
    float headerH,
    float pad,
    float scale,
    const ThemePalette& pal,
    const std::wstring& title,
    const std::wstring& hotkeysText);

void drawStatusDot(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float radius,
    const Gdiplus::Color& fillCol);

void drawCheckbox(
    Gdiplus::Graphics& g,
    float x,
    float y,
    float size,
    bool checked,
    const ThemePalette& pal);

}
