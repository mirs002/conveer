// Locates LibreOffice, which converts documents and spreadsheets. Include after <windows.h>.
#pragma once
#include <string>

namespace conveer {

// Full path of soffice.com (the console launcher, which waits for the conversion to finish),
// or an empty string if LibreOffice isn't installed.
inline std::wstring FindLibreOffice() {
    auto check = [](std::wstring programDir) -> std::wstring {
        if (programDir.empty()) return {};
        if (programDir.back() != L'\\') programDir += L'\\';
        std::wstring exe = programDir + L"soffice.com";
        return GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES ? exe : std::wstring();
    };
    // The installer records its program folder here.
    for (HKEY root : { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER }) {
        wchar_t buf[MAX_PATH * 2];
        DWORD size = sizeof(buf);
        if (RegGetValueW(root, L"SOFTWARE\\LibreOffice\\UNO\\InstallPath", nullptr, RRF_RT_REG_SZ,
                         nullptr, buf, &size) == ERROR_SUCCESS) {
            std::wstring found = check(buf);
            if (!found.empty()) return found;
        }
    }
    wchar_t pf[MAX_PATH];
    for (const wchar_t* var : { L"ProgramFiles", L"ProgramW6432", L"ProgramFiles(x86)" }) {
        DWORD n = GetEnvironmentVariableW(var, pf, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) continue;
        std::wstring found = check(std::wstring(pf) + L"\\LibreOffice\\program");
        if (!found.empty()) return found;
    }
    return {};
}

} // namespace conveer
