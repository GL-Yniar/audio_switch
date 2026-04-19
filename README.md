# AudioSwitch

Windows 全局快捷键切换默认音频输出设备。纯 C++ 开发，基于 Windows Core Audio API 的 `IPolicyConfigVista` 未公开 COM 接口。

## 功能特性

| 功能 | 说明 |
|------|------|
| **全局快捷键** | `Ctrl + Alt + F2` 循环切换所有播放设备 |
| **系统托盘** | 最小化到托盘，右键菜单操作 |
| **气泡通知** | 切换时显示目标设备名称 |
| **开机自启动** | 右键菜单可开关（写入注册表 `HKCU\...\Run`） |
| **无控制台窗口** | 纯后台运行，零干扰 |
| **Explorer 恢复** | 资源管理器重启后自动重建托盘图标 |

## 兼容性

- **Windows 10 / 11 / 24H2**（已实测通过）
- 依赖 COM 接口 `IPolicyConfigVista`（`{294935CE-F637-4E7C-A41B-AB255460B862}`），无需管理员权限

## 构建

```bash
# 配置（首次或修改 CMakeLists.txt 后执行）
cmake --preset default

# 构建
cmake --build --preset default
```

构建产物：`build/Release/AudioSwitch.exe`

### 环境要求

- Windows 10/11
- Visual Studio 2026（含 WinSDK 10.0.22621）
- CMake 4.0+

## 使用方式

1. 运行 `AudioSwitch.exe`
2. 程序最小化到系统托盘
3. 按 **Ctrl + Alt + F2** 切换到下一个播放设备
4. 右键托盘图标：
   - **Switch Device (Ctrl+Alt+F2)** — 手动切换
   - **Auto-start** — 开关机自启（✅ = 已启用）
   - **Exit** — 退出程序

## 技术架构

```
┌─────────────────────────────────────┐
│           AudioSwitch.exe            │
├─────────────────────────────────────┤
│  GUI 层                             │
│  ├── RegisterHotKey → WM_HOTKEY     │
│  ├── 隐藏消息窗口 (HWND_MESSAGE)    │
│  └── Shell_NotifyIconW (托盘)       │
├─────────────────────────────────────┤
│  核心切换逻辑                       │
│  ┌───────────────────────────────┐  │
│  │ Strategy 1: COM (主方案)      │  │
│  │ CoCreateInstance(             │  │
│  │   CLSID: {294935CE...}        │  │
│  │   IID:   {568b9108...}        │  │
│  │ )→ SetDefaultEndpoint()       │  │
│  └───────────────────────────────┘  │
│  ┌───────────────────────────────┐  │
│  │ Strategy 2: PowerShell (备选) │  │
│  │ 内联 C# COM Interop 调用      │  │
│  └───────────────────────────────┘  │
├─────────────────────────────────────┤
│  辅助                               │
│  ├── IMMDeviceEnumerator (枚举设备) │
│  ├── 注册表 HKCU\...\Run (自启动)   │
│  └── audioswitch.log (调试日志)     │
└─────────────────────────────────────┘
```

### 关键接口

| 接口 | GUID | 来源 |
|------|------|------|
| **IPolicyConfigVista** (IID) | `{568b9108-44bf-40b4-9006-86afe5b5a620}` | EreTIk PolicyConfig.h |
| **CPolicyConfigVistaClient** (CLSID) | `{294935CE-F637-4E7C-A41B-AB255460B862}` | 同上 |

> 注意：这些是未公开的 Windows COM 接口，GUID 来自逆向工程社区验证。网上大量流传的 GUID 是错误的（会导致 E_NOINTERFACE 或 CLASSNOTREG）。

### 日志

程序在 exe 同目录生成 `audioswitch.log`，每次启动清空。包含：
- OS 版本信息
- COM 调用结果（HRESULT）
- 自启动状态变更
- 设备切换记录

## 自定义快捷键

编辑 `main.cpp` 中的常量：

```cpp
static const int HOTKEY_MOD  = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;
static const UINT HOTKEY_KEY = VK_F2;  // 改为你想要的键
```

可用修饰键：`MOD_ALT` / `MOD_CONTROL` / `MOD_SHIFT` / `MOD_WIN`
可用按键：`VK_F1`~`VK_F12`、`'A'`~`'Z'`、`VK_0`~`VK_9` 等

## License

MIT
