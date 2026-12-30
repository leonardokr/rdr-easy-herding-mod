#pragma once

#include <windows.h>
#include <cstdint>
#include <string>

/**
 * Shared per-process coordination state allowing RDR.EasyGambling, RDR.EasyHerding,
 * and RDR.AnimalTracker to share the universal F7 hotkey without overlapping.
 */
class ModSuiteContext {
public:
    ModSuiteContext() = default;
    ~ModSuiteContext() { shutdown(); }

    ModSuiteContext(const ModSuiteContext&) = delete;
    ModSuiteContext& operator=(const ModSuiteContext&) = delete;

    bool init() {
        if (m_view) return true;
        std::wstring name = L"Local\\RDR_ModSuite_Ctx_" + std::to_wstring(GetCurrentProcessId());
        m_mapping = CreateFileMappingW(
            INVALID_HANDLE_VALUE,
            nullptr,
            PAGE_READWRITE,
            0,
            sizeof(SharedBlock),
            name.c_str());
        if (!m_mapping) return false;

        m_view = static_cast<SharedBlock*>(MapViewOfFile(m_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedBlock)));
        if (!m_view) {
            CloseHandle(m_mapping);
            m_mapping = nullptr;
            return false;
        }
        return true;
    }

    void shutdown() {
        if (m_view) {
            UnmapViewOfFile(m_view);
            m_view = nullptr;
        }
        if (m_mapping) {
            CloseHandle(m_mapping);
            m_mapping = nullptr;
        }
    }

    void setGamblingActive(bool active) {
        if (m_view) {
            InterlockedExchange(&m_view->gamblingActive, active ? 1L : 0L);
        }
    }

    void setHerdingActive(bool active) {
        if (m_view) {
            InterlockedExchange(&m_view->herdingActive, active ? 1L : 0L);
        }
    }

    bool isGamblingActive() const {
        if (!m_view) return false;
        return InterlockedCompareExchange(&m_view->gamblingActive, 0L, 0L) != 0L;
    }

    bool isHerdingActive() const {
        if (!m_view) return false;
        return InterlockedCompareExchange(&m_view->herdingActive, 0L, 0L) != 0L;
    }

private:
    struct SharedBlock {
        volatile LONG gamblingActive;
        volatile LONG herdingActive;
    };

    HANDLE m_mapping = nullptr;
    SharedBlock* m_view = nullptr;
};
