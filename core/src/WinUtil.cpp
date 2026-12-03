//
// Created by superhuap on 2026/11/18.
// Adapted from Universal-Dear-ImGui-Hook (MIT), src/windows/platform.cpp,
// src/windows/dxgi.cpp and src/windows/input.cpp.
//

#include "core/WinUtil.h"

#include <vector>

namespace
{

    struct WindowSearch
    {
        DWORD process;
        long width;
        long height;
        HWND best;
        long bestArea;
        HWND sized;
    };

    BOOL CALLBACK EnumWindowsProc(HWND window, LPARAM param)
    {
        auto* search = reinterpret_cast<WindowSearch*>(param);
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process != search->process || !IsWindowVisible(window) || GetWindow(window, GW_OWNER))
            return TRUE;
        RECT rect{};
        GetClientRect(window, &rect);
        if (search->width && rect.right == search->width && rect.bottom == search->height && !search->sized)
            search->sized = window;
        long area = (rect.right - rect.left) * (rect.bottom - rect.top);
        if (area > search->bestArea)
        {
            search->best = window;
            search->bestArea = area;
        }
        return TRUE;
    }

} // namespace

namespace Core
{

    HWND CreateHiddenWindow()
    {
        return CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    }

    HWND FindProcessWindow(uint32_t width, uint32_t height)
    {
        WindowSearch search{GetCurrentProcessId(), static_cast<long>(width), static_cast<long>(height), nullptr, -1,
                            nullptr};
        HWND foreground = GetForegroundWindow();
        DWORD process = 0;
        bool ownForeground =
            foreground && GetWindowThreadProcessId(foreground, &process) && process == search.process;
        RECT client{};
        if (ownForeground &&
            (!width || (GetClientRect(foreground, &client) && client.right == search.width &&
                        client.bottom == search.height)))
            return foreground;
        EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&search));
        if (search.sized)
            return search.sized;
        return ownForeground ? foreground : search.best;
    }

    float SdrWhiteNits(HWND window)
    {
        // DISPLAYCONFIG_SDR_WHITE_LEVEL, missing from older SDKs: 1000 is 80 nits.
        struct SdrWhiteLevel
        {
            DISPLAYCONFIG_DEVICE_INFO_HEADER header;
            ULONG level;
        };
        constexpr auto kGetSdrWhiteLevel = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(11);
        // Read again every 2 seconds, since the player may change it in the
        // display settings.
        static ULONGLONG checked = 0;
        static float nits = 80.0f;
        const ULONGLONG now = GetTickCount64();
        if (checked && now - checked < 2000)
            return nits;
        checked = now;

        MONITORINFOEXW monitor{};
        monitor.cbSize = sizeof(monitor);
        UINT32 pathCount = 0;
        UINT32 modeCount = 0;
        if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor) ||
            GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
            return nits;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) !=
            ERROR_SUCCESS)
            return nits;
        for (UINT32 i = 0; i < pathCount; ++i)
        {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), paths[i].sourceInfo.adapterId,
                             paths[i].sourceInfo.id};
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
                wcscmp(source.viewGdiDeviceName, monitor.szDevice) != 0)
                continue;
            SdrWhiteLevel white{};
            white.header = {kGetSdrWhiteLevel, sizeof(white), paths[i].targetInfo.adapterId, paths[i].targetInfo.id};
            if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS && white.level)
                nits = white.level * 80.0f / 1000.0f;
            break;
        }
        return nits;
    }

} // namespace Core
