#include <windows.h>

#include <atomic>
#include <fstream>
#include <string>

#include "core/config.hpp"
#include "core/i18n.hpp"
#include "core/mod_context.hpp"
#include "core/rdr_natives.hpp"
#include "core/theme.hpp"
#include "herding/herd_manager.hpp"
#include "overlay/herd_overlay.hpp"

namespace {

HMODULE g_hModule = nullptr;
HANDLE g_workerThread = nullptr;
std::atomic<bool> g_stopFlag{ false };

void writeDiagnosticError(HMODULE hMod, const std::string& message) {
    std::wstring logPath = ConfigUtil::getDllDirectory(hMod) + L"\\RDR.EasyHerding.error.log";
    std::ofstream ofs(logPath, std::ios::binary | std::ios::trunc);
    if (ofs.is_open()) {
        ofs << "RDR.EasyHerding initialization error:\r\n" << message << "\r\n";
    }
}

HWND findMainGameWindow() {
    struct FindCtx {
        DWORD pid;
        HWND bestHwnd;
        LONG bestArea;
    } ctx{ GetCurrentProcessId(), nullptr, 0 };

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<FindCtx*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != c->pid || !IsWindowVisible(hwnd)) return TRUE;
        wchar_t cls[64] = {};
        GetClassNameW(hwnd, cls, 64);
        if (wcscmp(cls, L"RdrEasyHerdingOverlayClass") == 0) return TRUE;
        RECT r{};
        if (GetClientRect(hwnd, &r)) {
            LONG area = (r.right - r.left) * (r.bottom - r.top);
            if (area > c->bestArea && area > 640 * 360) {
                c->bestArea = area;
                c->bestHwnd = hwnd;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    return ctx.bestHwnd;
}

void onGameThreadTickBridge(void* userData) {
    if (g_stopFlag.load(std::memory_order_acquire) || !userData) return;
    auto* manager = static_cast<HerdManager*>(userData);
    manager->onGameThreadTick();
}

DWORD WINAPI WorkerThreadProc(LPVOID) {
    ModConfig cfg = ConfigUtil::loadConfig(g_hModule);

    I18n i18n;
    if (!i18n.loadFromFile(ConfigUtil::getLocaleFilePath(g_hModule, cfg.language))) {
        std::string narrowErr;
        for (wchar_t ch : i18n.lastError()) {
            narrowErr.push_back((ch >= 0x20 && ch <= 0x7E) ? static_cast<char>(ch) : '?');
        }
        writeDiagnosticError(g_hModule, "Locale load failed (" + cfg.language + "): " + narrowErr);
        return 0;
    }

    Theme theme;
    if (!theme.loadFromFile(ConfigUtil::getThemeFilePath(g_hModule, cfg.theme))) {
        writeDiagnosticError(g_hModule, "Theme load failed (" + cfg.theme + "): " + theme.lastError());
        return 0;
    }

    RdrNatives natives;
    for (int attempt = 0; attempt < 150 && !g_stopFlag.load(); ++attempt) {
        if (natives.init()) break;
        Sleep(200);
    }
    if (!natives.isInitialized() || g_stopFlag.load()) {
        writeDiagnosticError(g_hModule, "Failed to locate RDR1 native handlers or actor tables via .text AOB scan.");
        return 0;
    }

    HerdManager manager(natives, cfg, g_hModule);

    HerdOverlay overlay(i18n, theme);
    if (!overlay.init(g_hModule)) {
        writeDiagnosticError(g_hModule, "Failed to initialize GDI+ layered overlay window.");
        return 0;
    }

    ModSuiteContext modCtx;
    modCtx.init();

    HWND gameHwnd = nullptr;
    while (!g_stopFlag.load(std::memory_order_acquire)) {
        if (!natives.isHooked()) {
            natives.installTickHook(onGameThreadTickBridge, &manager);
        }

        if (!gameHwnd || !IsWindow(gameHwnd)) {
            gameHwnd = findMainGameWindow();
        }

        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (gameHwnd) {
            overlay.tick(manager, cfg, gameHwnd, modCtx);
        }

        Sleep(33);
    }

    modCtx.setHerdingActive(false);
    modCtx.shutdown();
    manager.requestCleanup();
    Sleep(250);
    natives.uninstallTickHook();
    overlay.shutdown();
    return 0;
}

}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_hModule = hModule;
        g_workerThread = CreateThread(nullptr, 0, WorkerThreadProc, nullptr, 0, nullptr);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_stopFlag.store(true, std::memory_order_release);
        if (g_workerThread) {
            WaitForSingleObject(g_workerThread, 1500);
            CloseHandle(g_workerThread);
            g_workerThread = nullptr;
        }
    }
    return TRUE;
}
