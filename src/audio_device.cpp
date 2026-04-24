#include "audio_device.h"
#include "com_ptr.h"
#include "policy_config.h"
#include "logger.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <propkeydef.h>
#include <functiondiscoverykeys_devpkey.h>
#include <cstdio>

// ============================================================
// Internal helper: enumerate audio endpoints by data flow direction
// ============================================================
static std::vector<AudioDevice> EnumerateDevices(EDataFlow flow)
{
    std::vector<AudioDevice> devices;
    CoInitialize(nullptr);

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
    if (FAILED(hr)) { CoUninitialize(); return devices; }

    ComPtr<IMMDeviceCollection> collection;
    hr = enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &collection);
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
// Public: enumerate playback / recording devices
// ============================================================
std::vector<AudioDevice> EnumeratePlaybackDevices()
{
    return EnumerateDevices(eRender);
}

std::vector<AudioDevice> EnumerateRecordingDevices()
{
    return EnumerateDevices(eCapture);
}

// ============================================================
// Public: get current default device ID
// ============================================================
std::wstring GetCurrentDefaultDeviceId()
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

std::wstring GetCurrentDefaultMicId()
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

// ============================================================
// Strategy 1: IPolicyConfig COM — try both Vista and Win7 variants
// ============================================================
template<typename IfaceType, typename ClsType>
static HRESULT TryComSwitch(const std::wstring& deviceId)
{
    ComPtr<IfaceType> policyConfig;
    HRESULT hr = CoCreateInstance(
        __uuidof(ClsType), nullptr, CLSCTX_ALL,
        __uuidof(IfaceType), (void**)&policyConfig);
    if (FAILED(hr)) return hr;

    hr = policyConfig->SetDefaultEndpoint(deviceId.c_str(), eConsole);
    if (SUCCEEDED(hr)) {
        policyConfig->SetDefaultEndpoint(deviceId.c_str(), eCommunications);
    }
    return hr;
}

static bool SetDefaultAudioDeviceViaCOM(const std::wstring& deviceId)
{
    Log(L"COM: trying correct GUIDs from mature implementations...");

    // Attempt 1: IPolicyConfig (Win7+)
    {
        HRESULT hr = TryComSwitch<IPolicyConfigWin7, CPolicyConfigClient>(deviceId);
        Log(L"COM[IPolicyConfig_Win7]: hr=0x%08X %s", hr,
            SUCCEEDED(hr) ? L"<-- SUCCESS!" :
            hr == 0x80040154 ? L"(CLASSNOTREG)" :
            hr == 0x80004002 ? L"(E_NOINTERFACE)" :
            L"(failed)");
        if (SUCCEEDED(hr)) return true;
    }

    // Attempt 2: IPolicyConfigVista (Vista+)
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
// Public: main switch function — COM first, then PowerShell
// ============================================================
bool SetDefaultAudioDevice(const std::wstring& deviceId)
{
    Log(L"SetDefaultDevice: target=%s", deviceId.c_str());

    HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool success = SUCCEEDED(initHr) && SetDefaultAudioDeviceViaCOM(deviceId);
    CoUninitialize();

    if (success) {
        Log(L"SetDefaultDevice: COM SUCCEEDED!");
        return true;
    }

    Log(L"SetDefaultDevice: COM failed, trying PowerShell...");
    success = SetDefaultAudioDeviceViaPS(deviceId);
    if (success) {
        Log(L"SetDefaultDevice: PowerShell SUCCEEDED!");
    } else {
        Log(L"SetDefaultDevice: ALL methods failed.");
    }
    return success;
}
