#include "autostart.h"
#include "logger.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>

static const wchar_t* AUTO_START_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* AUTO_START_NAME = L"AudioSwitch";
bool g_autoStart = false;

bool IsAutoStartEnabled()
{
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, AUTO_START_KEY, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return false;
    DWORD type = 0; DWORD size = 0;
    LONG result = RegQueryValueExW(hKey, AUTO_START_NAME, 0, &type, nullptr, &size);
    RegCloseKey(hKey);
    return (result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ));
}

void SetAutoStart(bool enable)
{
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, AUTO_START_KEY, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS)
        return;

    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(NULL, exePath, ARRAYSIZE(exePath));
        std::wstring value = L"\"" + std::wstring(exePath) + L"\"";
        RegSetValueExW(hKey, AUTO_START_NAME, 0, REG_SZ,
                       (const BYTE*)value.c_str(),
                       (DWORD)((value.size() + 1) * sizeof(wchar_t)));
        Log(L"Auto-start: ENABLED (%s)", exePath);
    } else {
        RegDeleteValueW(hKey, AUTO_START_NAME);
        Log(L"Auto-start: DISABLED");
    }
    RegCloseKey(hKey);
    g_autoStart = enable;
}

bool& AutoStartRef() { return g_autoStart; }
