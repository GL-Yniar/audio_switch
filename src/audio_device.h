#pragma once
#include <vector>
#include <string>

struct AudioDevice {
    std::wstring id;
    std::wstring name;
};

// --- Playback (speaker) devices ---
std::vector<AudioDevice> EnumeratePlaybackDevices();
std::wstring GetCurrentDefaultDeviceId();

// --- Recording (microphone) devices ---
std::vector<AudioDevice> EnumerateRecordingDevices();
std::wstring GetCurrentDefaultMicId();

// --- Switch default audio device (works for both playback and recording) ---
bool SetDefaultAudioDevice(const std::wstring& deviceId);
