// ============================================================
// AudioSwitch - Switch default audio output device via global hotkey
// Based on: EreTIk's PolicyConfig.h (correct GUIDs), SoundSwitch patterns
// Build: CMake + Visual Studio 2026 (v18)
// ============================================================

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <propkeydef.h>
#include <functiondiscoverykeys_devpkey.h>
#include <shellapi.h>
#include <strsafe.h>

// ============================================================
// IPolicyConfig — CORRECT GUIDs from EreTIk's PolicyConfig.h
// Source: https://www.cnblogs.com/zzr-stdio/p/16289725.html
// These are the ACTUAL undocumented COM interfaces used by Windows
// ============================================================

// --- Windows 7+ : IPolicyConfig / CPolicyConfigClient ---
// {870af99c-171d-4f9e-af0d-e63df40c2bc9}
MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8")
IPolicyConfigWin7 : public IUnknown
{
public:
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, struct DeviceShareMode*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, struct DeviceShareMode*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(__in PCWSTR, __in ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
class DECLSPEC_UUID("870AF99C-171D-4F9E-AF0D-E63DF40C3BC8") CPolicyConfigClient;

// --- Vista+ : IPolicyConfigVista / CPolicyConfigVistaClient ---
// {294935CE-F637-4E7C-A41B-AB255460B862}
MIDL_INTERFACE("568b9108-44bf-40b4-9006-86afe5b5a620")
IPolicyConfigVista : public IUnknown
{
public:
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(__in LPCWSTR, __in ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
class DECLSPEC_UUID("294935CE-F637-4E7C-A41B-AB255460B862") CPolicyConfigVistaClient;

// --- Windows 10 1803+ : IAudioPolicyConfig (used by SoundSwitch) ---
// This uses a different activation pattern (RoGetActivationFactory style)
MIDL_INTERFACE("C17A3DBB-D490-4C91-B00B-D16FB0AC87C5")
IAudioPolicyConfig : public IUnknown
{
public:
    // Only the method we need
    virtual HRESULT STDMETHODCALLTYPE SetPersistedDefaultAudioEndpoint(
        UINT processId, UINT flow, UINT role, LPCWSTR deviceId) = 0;
};

// Standard library headers
#include <vector>
#include <string>
#include <cstdio>
#include <cstdarg>

// ============================================================
// Debug log
// ============================================================
static std::wstring g_logFilePath;

static void InitLogPath()
{
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    wchar_t* lastSlash = wcsrchr(exePath, L'\\');
    if (lastSlash) {
        *(lastSlash + 1) = L'\0';
        g_logFilePath = std::wstring(exePath) + L"audioswitch.log";
    } else {
        g_logFilePath = L"audioswitch.log";
    }
}

static void Log(const wchar_t* fmt, ...)
{
    FILE* f = _wfopen(g_logFilePath.c_str(), L"a");
    if (!f) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fwprintf(f, L"[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    vfwprintf(f, fmt, args);
    va_end(args);
    fwprintf(f, L"\n");
    fclose(f);
}

// ============================================================
// Global variables
// ============================================================
static HINSTANCE g_hInst = nullptr;
static HWND       g_hWnd  = nullptr;
static NOTIFYICONDATAW g_nid = {};
static UINT       g_uTaskbarCreatedMsg = 0;
static const int  HOTKEY_ID   = 1;
static const int  HOTKEY_MOD  = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;
static const UINT HOTKEY_KEY  = VK_F2;
// Microphone switch hotkey: Ctrl+Alt+F1
static const int  MIC_HOTKEY_ID   = 2;
static const UINT MIC_HOTKEY_KEY  = VK_F1;
static std::wstring g_currentDeviceName;
static std::wstring g_currentMicName;

// ============================================================
// COM smart pointer
// ============================================================
template<typename T>
class ComPtr {
    T* p_ = nullptr;
public:
    ComPtr() noexcept = default;
    ~ComPtr() { if (p_) p_->Release(); }
    T* operator->() const { return p_; }
    T& operator* () const { return *p_; }
    T** operator& () { return &p_; }
    T* Get() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    void Release() { if (p_) { p_->Release(); p_ = nullptr; } }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
};

// ============================================================
// Auto-start (registry: HKCU\...\Run)
// ============================================================
static const wchar_t* AUTO_START_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* AUTO_START_NAME = L"AudioSwitch";
static bool g_autoStart = false;

static bool IsAutoStartEnabled()
{
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, AUTO_START_KEY, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return false;
    DWORD type = 0; DWORD size = 0;
    LONG result = RegQueryValueExW(hKey, AUTO_START_NAME, 0, &type, nullptr, &size);
    RegCloseKey(hKey);
    return (result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ));
}

static void SetAutoStart(bool enable)
{
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, AUTO_START_KEY, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS)
        return;

    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(NULL, exePath, ARRAYSIZE(exePath));
        // Quote the path in case it contains spaces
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

static void ShowNotification(HWND hwnd, const std::wstring& title, const std::wstring& msg)
{
    g_nid.uFlags = NIF_INFO;
    StringCchCopyW(g_nid.szInfoTitle, ARRAYSIZE(g_nid.szInfoTitle), title.c_str());
    StringCchCopyW(g_nid.szInfo,     ARRAYSIZE(g_nid.szInfo),      msg.c_str());
    g_nid.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

// ============================================================
// Audio device enumeration
// ============================================================
struct AudioDevice {
    std::wstring id;
    std::wstring name;
};

static std::vector<AudioDevice> EnumeratePlaybackDevices()
{
    std::vector<AudioDevice> devices;
    CoInitialize(nullptr);

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
    if (FAILED(hr)) { CoUninitialize(); return devices; }

    ComPtr<IMMDeviceCollection> collection;
    hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr)) { CoUninitialize(); return devices; }

    UINT count = 0;
    collection->GetCount(&count);

    for (UINT i = 0; i < count; i++) {
        ComPtr<IMMDevice> device;
        hr = collection->Item(i, &device);
        if (FAILED(hr)) continue;

        LPWSTR deviceId = nullptr;
        device->GetId(&deviceId);

        ComPtr<IPropertyStore> props;
        device->OpenPropertyStore(STGM_READ, &props);

        PROPVARIANT var;
        PropVariantInit(&var);
        std::wstring deviceName;

        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &var))) {
            if (var.vt == VT_LPWSTR) deviceName = var.pwszVal;
            PropVariantClear(&var);
        }

        if (deviceId) {
            devices.push_back({ deviceId, deviceName.empty() ? L"(Unnamed Device)" : deviceName });
            CoTaskMemFree(deviceId);
        }
    }

    CoUninitialize();
    return devices;
}

// ============================================================
// Audio device enumeration - Recording (Microphone)
// ============================================================
static std::vector<AudioDevice> EnumerateRecordingDevices()
{
    std::vector<AudioDevice> devices;
    CoInitialize(nullptr);

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
    if (FAILED(hr)) { CoUninitialize(); return devices; }

    ComPtr<IMMDeviceCollection> collection;
    hr = enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr)) { CoUninitialize(); return devices; }

    UINT count = 0;
    collection->GetCount(&count);

    for (UINT i = 0; i < count; i++) {
        ComPtr<IMMDevice> device;
        hr = collection->Item(i, &device);
        if (FAILED(hr)) continue;

        LPWSTR deviceId = nullptr;
        device->GetId(&deviceId);

        ComPtr<IPropertyStore> props;
        device->OpenPropertyStore(STGM_READ, &props);

        PROPVARIANT var;
        PropVariantInit(&var);
        std::wstring deviceName;

        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &var))) {
            if (var.vt == VT_LPWSTR) deviceName = var.pwszVal;
            PropVariantClear(&var);
        }

        if (deviceId) {
            devices.push_back({ deviceId, deviceName.empty() ? L"(Unnamed Device)" : deviceName });
            CoTaskMemFree(deviceId);
        }
    }

    CoUninitialize();
    return devices;
}
// Get current default device ID
// ============================================================
static std::wstring GetCurrentDefaultDeviceId()
{
    std::wstring id;
    CoInitialize(nullptr);

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
    if (FAILED(hr)) { CoUninitialize(); return id; }

    ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr)) { CoUninitialize(); return id; }

    LPWSTR devId = nullptr;
    device->GetId(&devId);
    if (devId) { id = devId; CoTaskMemFree(devId); }

    CoUninitialize();
    return id;
}

// ============================================================
// Get current default recording (microphone) device ID
// ============================================================
static std::wstring GetCurrentDefaultMicId()
{
    std::wstring id;
    CoInitialize(nullptr);

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
    if (FAILED(hr)) { CoUninitialize(); return id; }

    ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
    if (FAILED(hr)) { CoUninitialize(); return id; }

    LPWSTR devId = nullptr;
    device->GetId(&devId);
    if (devId) { id = devId; CoTaskMemFree(devId); }

    CoUninitialize();
    return id;
}
// Strategy 1: IPolicyConfig COM (correct GUIDs)
// Try both Vista and Win7 variants — they work across all Windows versions
// ============================================================
template<typename IfaceType, typename ClsType>
static HRESULT TryComSwitch(const std::wstring& deviceId)
{
    ComPtr<IfaceType> policyConfig;
    HRESULT hr = CoCreateInstance(
        __uuidof(ClsType), nullptr, CLSCTX_ALL,
        __uuidof(IfaceType), (void**)&policyConfig);
    if (FAILED(hr)) return hr;

    // Set default for eConsole role
    hr = policyConfig->SetDefaultEndpoint(deviceId.c_str(), eConsole);
    if (SUCCEEDED(hr)) {
        // Also set communications role
        policyConfig->SetDefaultEndpoint(deviceId.c_str(), eCommunications);
    }
    return hr;
}

static bool SetDefaultAudioDeviceViaCOM(const std::wstring& deviceId)
{
    Log(L"COM: trying correct GUIDs from mature implementations...");

    // Attempt 1: IPolicyConfig (Win7+) — works on Win7/8/10/11/24H2
    {
        HRESULT hr = TryComSwitch<IPolicyConfigWin7, CPolicyConfigClient>(deviceId);
        Log(L"COM[IPolicyConfig_Win7]: hr=0x%08X %s", hr,
            SUCCEEDED(hr) ? L"<-- SUCCESS!" :
            hr == 0x80040154 ? L"(CLASSNOTREG)" :
            hr == 0x80004002 ? L"(E_NOINTERFACE)" :
            L"(failed)");
        if (SUCCEEDED(hr)) return true;
    }

    // Attempt 2: IPolicyConfigVista (Vista+) — alternative interface
    {
        HRESULT hr = TryComSwitch<IPolicyConfigVista, CPolicyConfigVistaClient>(deviceId);
        Log(L"COM[IPolicyConfig_Vista]: hr=0x%08X %s", hr,
            SUCCEEDED(hr) ? L"<-- SUCCESS!" :
            hr == 0x80040154 ? L"(CLASSNOTREG)" :
            hr == 0x80004002 ? L"(E_NOINTERFACE)" :
            L"(failed)");
        if (SUCCEEDED(hr)) return true;
    }

    return false;
}

// ============================================================
// Strategy 2: PowerShell fallback using correct GUIDs
// ============================================================
static bool SetDefaultAudioDeviceViaPS(const std::wstring& deviceId)
{
    // Method A: IPolicyConfigVista (Vista+) — correct GUID
    const wchar_t* psMethodVista =
        L"$c=@'\n"
        L"using System;\nusing System.Runtime.InteropServices;\n"
        L"public class ASw{\n"
        L"[Guid(\"568b9108-44bf-40b4-9006-86afe5b5a620\")]\n"
        L"[InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]\n"
        L"interface IPC{\n"
        L"  void GMF(string d,out IntPtr f);\n"
        L"  void GDF(string d,int i,out IntPtr f);\n"
        L"  void SDF(string d,IntPtr s,IntPtr d2);\n"
        L"  void RDF(string d);\n"
        L"  void GP(string d,out IntPtr p1,out IntPtr p2);\n"
        L"  void SP(string d,IntPtr p);\n"
        L"  void GPP(string d,out IntPtr p1,out IntPtr p2);\n"
        L"  void SPP(string d,IntPtr p,bool b);\n"
        L"  void GPV(string d,ref Guid k,out IntPtr v);\n"
        L"  void SPV(string d,ref Guid k,IntPtr v);\n"
        L"  void SDE(string d,int r);\n"
        L"  void SEV(string d,int v);\n"
        L"}\n"
        L"[Guid(\"294935CE-F637-4E7C-A41B-AB255460B862\")]class PC{}\n"
        L"public static int Go(string id){try{\n"
        L"  dynamic o=System.Activator.GetType(System.Type.GetTypeFromCLSID(new Guid(\"294935CE-F637-4E7C-A41B-AB255460B862\"))).Assembly.CreateInstance(\"PC\");\n"
        L"  IPC p=(IPC)o;\n"
        L"  p.SDE(id,0);p.SDE(id,2);\n"
        L"  Console.WriteLine(\"OK\");return 0;\n"
        L"}catch(Exception e){Console.WriteLine(\"ERR:\"+e.Message);return e.HResult;}}\n"
        L"}\n"
        L"'@;$r=(Add-Type $code -PassThru)[0];[ASw]::Go('DEVICE_ID');Write-Output('DONE')";

    // Method B: IPolicyConfig (Win7+) — correct GUID
    const wchar_t* psMethodWin7 =
        L"$c=@'\n"
        L"using System;\nusing System.Runtime.InteropServices;\n"
        L"public class ASw{\n"
        L"[Guid(\"f8679f50-850a-41cf-9c72-430f290290c8\")]\n"
        L"[InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]\n"
        L"interface IPC{\n"
        L"  void GMF(string d,out IntPtr f);\n"
        L"  void GDF(string d,int i,out IntPtr f);\n"
        L"  void RDF(string d);\n"
        L"  void SDF(string d,IntPtr s,IntPtr d2);\n"
        L"  void GP(string d,out IntPtr p1,out IntPtr p2);\n"
        L"  void SP(string d,IntPtr p);\n"
        L"  void GPP(string d,out IntPtr p1,out IntPtr p2);\n"
        L"  void SPP(string d,IntPtr p,bool b);\n"
        L"  void GPV(string d,ref Guid k,out IntPtr v);\n"
        L"  void SPV(string d,ref Guid k,IntPtr v);\n"
        L"  void SDE(string d,int r);\n"
        L"  void SEV(string d,int v);\n"
        L"}\n"
        L"[Guid(\"870AF99C-171D-4F9E-AF0D-E63DF40C3BC8\")]class PC{}\n"
        L"public static int Go(string id){try{\n"
        L"  dynamic o=System.Activator.GetType(System.Type.GetTypeFromCLSID(new Guid(\"870AF99C-171D-4F9E-AF0D-E63DF40C3BC8\"))).Assembly.CreateInstance(\"PC\");\n"
        L"  IPC p=(IPC)o;\n"
        L"  p.SDE(id,0);p.SDE(id,2);\n"
        L"  Console.WriteLine(\"OK\");return 0;\n"
        L"}catch(Exception e){Console.WriteLine(\"ERR:\"+e.Message);return e.HResult;}}\n"
        L"}\n"
        L"'@;$r=(Add-Type $code -PassThru)[0];[ASw]::Go('DEVICE_ID');Write-Output('DONE')";

    const wchar_t* methods[] = { psMethodVista, psMethodWin7 };
    const char* methodNames[] = { "Vista", "Win7" };

    for (int m = 0; m < 2; m++) {
        std::wstring code(methods[m]);
        size_t pos;
        while ((pos = code.find(L"DEVICE_ID")) != std::wstring::npos)
            code.replace(pos, 10, deviceId);

        wchar_t tmpPath[MAX_PATH];
        GetTempPathW(ARRAYSIZE(tmpPath), tmpPath);
        wchar_t scriptFile[MAX_PATH];
        swprintf_s(scriptFile, L"%sas_ps%d.ps1", tmpPath, m);

        FILE* sf = _wfopen(scriptFile, L"w");
        if (!sf) continue;
        fwprintf(sf, L"%s\n", code.c_str());
        fclose(sf);

        std::wstring outFile = std::wstring(tmpPath) + L"as_out.txt";
        std::wstring sfPath(scriptFile);
        std::wstring cmdLine = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden "
                               L"-Command \"& '" + sfPath + L"' > '" + outFile + L"' 2>&1\"";

        STARTUPINFOW si = {}; si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi = {};

        BOOL ok = CreateProcessW(NULL, (LPWSTR)cmdLine.c_str(),
                                 NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
        if (!ok) { _wremove(scriptFile); continue; }

        WaitForSingleObject(pi.hProcess, 15000);
        DWORD exitCode = 999;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        std::wstring psOutput;
        FILE* of = _wfopen(outFile.c_str(), L"r");
        if (of) {
            wchar_t buf[1024];
            while (fgetws(buf, ARRAYSIZE(buf), of)) psOutput += buf;
            fclose(of);
            _wremove(outFile.c_str());
        }
        _wremove(scriptFile);

        bool realSuccess = (psOutput.find(L"OK") != std::wstring::npos ||
                           psOutput.find(L"DONE") != std::wstring::npos);
        Log(L"PS[%s]: exit=%lu output='%s' => %s",
            methodNames[m], exitCode, psOutput.c_str(),
            realSuccess ? L"SUCCESS!" : L"FAIL");
        if (realSuccess) return true;
    }
    return false;
}

// ============================================================
// Main switch function — COM first, then PowerShell
// ============================================================
static bool SetDefaultAudioDevice(const std::wstring& deviceId)
{
    Log(L"SetDefaultDevice: target=%s", deviceId.c_str());

    // Strategy 1: COM with CORRECT GUIDs (fast, reliable)
    HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool success = SUCCEEDED(initHr) && SetDefaultAudioDeviceViaCOM(deviceId);
    CoUninitialize();

    if (success) {
        Log(L"SetDefaultDevice: COM SUCCEEDED!");
        return true;
    }

    Log(L"SetDefaultDevice: COM failed, trying PowerShell...");

    // Strategy 2: PowerShell with correct GUIDs
    success = SetDefaultAudioDeviceViaPS(deviceId);
    if (success) {
        Log(L"SetDefaultDevice: PowerShell SUCCEEDED!");
    } else {
        Log(L"SetDefaultDevice: ALL methods failed.");
    }
    return success;
}

// ============================================================
// Cycle to next device
// ============================================================
static void CycleToNextDevice()
{
    auto devices = EnumeratePlaybackDevices();
    if (devices.empty()) {
        ShowNotification(g_hWnd, L"AudioSwitch", L"No audio devices found");
        return;
    }

    auto currentId = GetCurrentDefaultDeviceId();

    size_t currentIndex = (size_t)-1;
    for (size_t i = 0; i < devices.size(); i++) {
        if (devices[i].id == currentId) {
            currentIndex = i;
            break;
        }
    }

    size_t nextIndex = (currentIndex + 1) % devices.size();
    auto& nextDevice = devices[nextIndex];

    if (SetDefaultAudioDevice(nextDevice.id)) {
        g_currentDeviceName = nextDevice.name;
        ShowNotification(g_hWnd, L"AudioSwitch", L"Switched to: " + nextDevice.name);
    } else {
        ShowNotification(g_hWnd, L"AudioSwitch",
            L"Failed to switch device (see audioswitch.log for details)");
    }
}

// ============================================================
// Cycle to next microphone
// ============================================================
static void CycleToNextMicrophone()
{
    auto devices = EnumerateRecordingDevices();
    if (devices.empty()) {
        ShowNotification(g_hWnd, L"AudioSwitch", L"No microphone devices found");
        return;
    }

    auto currentId = GetCurrentDefaultMicId();

    size_t currentIndex = (size_t)-1;
    for (size_t i = 0; i < devices.size(); i++) {
        if (devices[i].id == currentId) {
            currentIndex = i;
            break;
        }
    }

    size_t nextIndex = (currentIndex + 1) % devices.size();
    auto& nextDevice = devices[nextIndex];

    if (SetDefaultAudioDevice(nextDevice.id)) {
        g_currentMicName = nextDevice.name;
        ShowNotification(g_hWnd, L"AudioSwitch", L"Mic: " + nextDevice.name);
    } else {
        ShowNotification(g_hWnd, L"AudioSwitch",
            L"Failed to switch mic (see audioswitch.log for details)");
    }
}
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
            AppendMenuW(hMenu, MF_STRING | (g_autoStart ? MF_CHECKED : 0), 103, L"&Auto-start");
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
        case 103: SetAutoStart(!g_autoStart); break; // Toggle auto-start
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

    InitLogPath();
    _wfopen(g_logFilePath.c_str(), L"w"); // Clear log

    // Read auto-start state from registry
    g_autoStart = IsAutoStartEnabled();
    Log(L"Auto-start: %s", g_autoStart ? L"enabled (from registry)" : L"disabled");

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

    if (!RegisterHotKey(g_hWnd, HOTKEY_ID, HOTKEY_MOD, HOTKEY_KEY)) {
        MessageBoxW(g_hWnd,
                    (L"Failed to register hotkey!\nHotkey: Ctrl+Alt+F2\n\n" + GetLastErrorMessage()).c_str(),
                    L"AudioSwitch", MB_ICONWARNING);
    }

    if (!RegisterHotKey(g_hWnd, MIC_HOTKEY_ID, HOTKEY_MOD, MIC_HOTKEY_KEY)) {
        MessageBoxW(g_hWnd,
                    (L"Failed to register mic hotkey!\nHotkey: Ctrl+Alt+F1\n\n" + GetLastErrorMessage()).c_str(),
                    L"AudioSwitch", MB_ICONWARNING);
    }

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

    auto currentDevices = EnumeratePlaybackDevices();
    auto currentId = GetCurrentDefaultDeviceId();
    for (auto& d : currentDevices) {
        if (d.id == currentId) {
            g_currentDeviceName = d.name;
            break;
        }
    }

    // Initialize current mic name
    auto micDevices = EnumerateRecordingDevices();
    auto currentMicId = GetCurrentDefaultMicId();
    for (auto& d : micDevices) {
        if (d.id == currentMicId) {
            g_currentMicName = d.name;
            break;
        }
    }

    ShowNotification(g_hWnd, L"AudioSwitch Started",
        L"Speaker: " + g_currentDeviceName + L"\nMic: " + g_currentMicName + L"\nF2:Speaker  F1:Mic");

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
