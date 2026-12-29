#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <string>

Settings settings;

std::wstring settingsFolder() {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    return n > 0 && n < MAX_PATH ? std::wstring(buf) + L"\\Underlined" : L"";
}

namespace {

bool windowsUsesDark() {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

}  // namespace

// La primera vez usa el tema de Windows y el español.
void Settings::load() {
    const std::wstring file = settingsFolder() + L"\\settings.ini";
    wchar_t v[16];
    GetPrivateProfileStringW(L"ui", L"theme", L"", v, ARRAYSIZE(v), file.c_str());
    dark = *v ? lstrcmpiW(v, L"dark") == 0 : windowsUsesDark();
    GetPrivateProfileStringW(L"ui", L"language", L"es", v, ARRAYSIZE(v), file.c_str());
    english = lstrcmpiW(v, L"en") == 0;
    shuffle = GetPrivateProfileIntW(L"ui", L"shuffle", 0, file.c_str()) != 0;
    zoom = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"ui", L"zoom", 100, file.c_str())), 80, 200);
}

void Settings::save() const {
    const std::wstring dir = settingsFolder();
    if (dir.empty()) return;
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring file = dir + L"\\settings.ini";
    WritePrivateProfileStringW(L"ui", L"theme", dark ? L"dark" : L"light", file.c_str());
    WritePrivateProfileStringW(L"ui", L"language", english ? L"en" : L"es", file.c_str());
    WritePrivateProfileStringW(L"ui", L"shuffle", shuffle ? L"1" : L"0", file.c_str());
    WritePrivateProfileStringW(L"ui", L"zoom", std::to_wstring(zoom).c_str(), file.c_str());
}
