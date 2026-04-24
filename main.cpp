// ============================================================
// AudioSwitch - Switch default audio device via global hotkey
// F2: Switch speaker  |  F1: Switch microphone
// Build: CMake + Visual Studio 2022+
// ============================================================

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <strsafe.h>
#include <objbase.h>
#include <string>

// Modules
#include "src/com_ptr.h"
#include "src/logger.h"
#include "src/audio_device.h"
#include "src/autostart.h"

// ============================================================
// Hotkey definitions
// ============================================================
static const int  HOTKEY_ID      = 1;
static const int  HOTKEY_MOD     = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;
static const UINT HOTKEY_KEY     = VK_F2;   // Speaker switch
static const int  MIC_HOTKEY_ID  = 2;
static const UINT MIC_HOTKEY_KEY = VK_F1;   // Microphone switch

// ============================================================
// Global state (window, tray icon, current device names)
// ============================================================
static HINSTANCE        g_hInst    = nullptr;
static HWND             g_hWnd     = nullptr;
static NOTIFYICONDATAW  g_nid      = {};
static UINT             g_uTaskbarCreatedMsg = 0;
static std::wstring g_currentDeviceName;
static std::wstring g_currentMicName;

// ============================================================
// Helpers
// ============================================================
static std::wstring GetLastErrorMessage()
{
    DWORD err = GetLastError();
    if (err == 0) return L"";
    LPWSTR buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM,
                   nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                   (LPWSTR)&buf, 0, nullptr);
    std::wstring msg(buf ? buf : L"Unknown error");
    LocalFree(buf);
    return msg;
}

static void ShowNotification(const std::wstring& title, const std::wstring& msg)
{
    g_nid.uFlags = NIF_INFO;
    StringCchCopyW(g_nid.szInfoTitle, ARRAYSIZE(g_nid.szInfoTitle), title.c_str());
    StringCchCopyW(g_nid.szInfo,     ARRAYSIZE(g_nid.szInfo),      msg.c_str());
    g_nid.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

// ============================================================
// Cycle to next playback / recording device
// ============================================================
static void CycleToNextDevice()
{
    auto devices = EnumeratePlaybackDevices();
    if (devices.empty()) {
        ShowNotification(L"AudioSwitch", L"No audio devices found");
        return;
    }
    auto currentId = GetCurrentDefaultDeviceId();

    size_t currentIndex = (size_t)-1;
    for (size_t i = 0; i < devices.size(); i++) {
        if (devices[i].id == currentId) { currentIndex = i; break; }
    }

    size_t nextIndex = (currentIndex + 1) % devices.size();
    auto& nextDevice = devices[nextIndex];

    if (SetDefaultAudioDevice(nextDevice.id)) {
        g_currentDeviceName = nextDevice.name;
        ShowNotification(L"AudioSwitch", L"Speaker: " + nextDevice.name);
    } else {
        ShowNotification(L"AudioSwitch",
            L"Failed to switch device (see audioswitch.log for details)");
    }
}

static void CycleToNextMicrophone()
{
    auto devices = EnumerateRecordingDevices();
    if (devices.empty()) {
        ShowNotification(L"AudioSwitch", L"No microphone devices found");
        return;
    }
    auto currentId = GetCurrentDefaultMicId();

    size_t currentIndex = (size_t)-1;
    for (size_t i = 0; i < devices.size(); i++) {
        if (devices[i].id == currentId) { currentIndex = i; break; }
    }

    size_t nextIndex = (currentIndex + 1) % devices.size();
    auto& nextDevice = devices[nextIndex];

    if (SetDefaultAudioDevice(nextDevice.id)) {
        g_currentMicName = nextDevice.name;
        ShowNotification(L"AudioSwitch", L"Mic: " + nextDevice.name);
    } else {
        ShowNotification(L"AudioSwitch",
            L"Failed to switch mic (see audioswitch.log for details)");
    }
}

// ============================================================
// Window procedure
// ============================================================
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_HOTKEY:
        if (wParam == HOTKEY_ID) CycleToNextDevice();
        else if (wParam == MIC_HOTKEY_ID) CycleToNextMicrophone();
        break;

    case WM_APP + 1:
        if (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);

            HMENU hMenu = CreatePopupMenu();
            AppendMenuW(hMenu, MF_STRING, 101, L"Switch Speaker (Ctrl+Alt+F2)");
            AppendMenuW(hMenu, MF_STRING, 104, L"Switch Mic (Ctrl+Alt+F1)");
            AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hMenu, MF_STRING | (AutoStartRef() ? MF_CHECKED : 0), 103, L"&Auto-start");
            AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(hMenu, MF_STRING, 102, L"E&xit");

            TrackPopupMenu(hMenu, TPM_BOTTOMALIGN | TPM_RIGHTALIGN,
                           pt.x, pt.y, 0, hwnd, NULL);
            PostMessage(hwnd, WM_NULL, 0, 0);
            DestroyMenu(hMenu);
        }
        break;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case 101: CycleToNextDevice(); break;
        case 104: CycleToNextMicrophone(); break;
        case 103: SetAutoStart(!AutoStartRef()); break;
        case 102: PostMessage(hwnd, WM_CLOSE, 0, 0); break;
        }
        break;

    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
        break;

    default:
        if (msg == g_uTaskbarCreatedMsg)
            Shell_NotifyIconW(NIM_ADD, &g_nid);
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return 0;
}

// ============================================================
// Entry point
// ============================================================
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int)
{
    g_hInst = hInst;
    g_uTaskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    LogInit();
    // Clear log on startup
    {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(NULL, exePath, MAX_PATH);
        wchar_t* lastSlash = wcsrchr(exePath, L'\\');
        std::wstring logPath = lastSlash
            ? (std::wstring(exePath, lastSlash - exePath + 1) + L"audioswitch.log")
            : L"audioswitch.log";
        _wfopen(logPath.c_str(), L"w");
    }

    AutoStartRef() = IsAutoStartEnabled();
    Log(L"Auto-start: %s", AutoStartRef() ? L"enabled (from registry)" : L"disabled");
    Log(L"=== AudioSwitch Starting ===");
    {
        OSVERSIONINFOEXW osvi = {};
        osvi.dwOSVersionInfoSize = sizeof(osvi);
        GetVersionExW((LPOSVERSIONINFOW)&osvi);
        Log(L"OS: %d.%d build=%d", osvi.dwMajorVersion, osvi.dwMinorVersion, osvi.dwBuildNumber);
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.lpszClassName = L"AudioSwitchHiddenWnd";
    RegisterClassExW(&wc);

    g_hWnd = CreateWindowExW(0, L"AudioSwitchHiddenWnd", L"AudioSwitch",
                             WS_POPUP, 0, 0, 0, 0, HWND_MESSAGE, NULL, hInst, NULL);
    if (!g_hWnd) {
        MessageBoxW(NULL, L"Failed to create window", L"AudioSwitch", MB_ICONERROR);
        return 1;
    }

    // Register hotkeys
    if (!RegisterHotKey(g_hWnd, HOTKEY_ID, HOTKEY_MOD, HOTKEY_KEY)) {
        MessageBoxW(g_hWnd,
                    (L"Failed to register hotkey!\nCtrl+Alt+F2\n\n" + GetLastErrorMessage()).c_str(),
                    L"AudioSwitch", MB_ICONWARNING);
    }
    if (!RegisterHotKey(g_hWnd, MIC_HOTKEY_ID, HOTKEY_MOD, MIC_HOTKEY_KEY)) {
        MessageBoxW(g_hWnd,
                    (L"Failed to register mic hotkey!\nCtrl+Alt+F1\n\n" + GetLastErrorMessage()).c_str(),
                    L"AudioSwitch", MB_ICONWARNING);
    }

    // Setup tray icon
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize           = sizeof(g_nid);
    g_nid.hWnd             = g_hWnd;
    g_nid.uID              = 1;
    g_nid.uFlags           = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_APP + 1;
    g_nid.hIcon            = LoadIcon(NULL, IDI_APPLICATION);
    StringCchCopyW(g_nid.szTip, ARRAYSIZE(g_nid.szTip),
                   L"AudioSwitch - F2:Speaker  F1:Mic");
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    // Initialize current device names
    {
        auto devices = EnumeratePlaybackDevices();
        auto id = GetCurrentDefaultDeviceId();
        for (auto& d : devices) { if (d.id == id) { g_currentDeviceName = d.name; break; } }
    }
    {
        auto devices = EnumerateRecordingDevices();
        auto id = GetCurrentDefaultMicId();
        for (auto& d : devices) { if (d.id == id) { g_currentMicName = d.name; break; } }
    }

    ShowNotification(L"AudioSwitch Started",
        L"Speaker: " + g_currentDeviceName + L"\nMic: " + g_currentMicName + L"\nF2:Speaker  F1:Mic");

    // Message loop
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    UnregisterHotKey(g_hWnd, HOTKEY_ID);
    UnregisterHotKey(g_hWnd, MIC_HOTKEY_ID);
    CoUninitialize();
    return (int)msg.wParam;
}
