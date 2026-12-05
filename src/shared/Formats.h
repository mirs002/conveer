// Shared format table used by both the shell extension and the converter app.
// To add a format: add a row here, add its extension(s) to package/AppxManifest.xml,
// and (if needed) give it encoder arguments in src/app/FengoConvert.cpp.
#pragma once
#include <cwchar>
#include <cwctype>
#include <string>

namespace fengo {

struct Format {
    const wchar_t* id;          // used on the converter's command line: --to <id>
    const wchar_t* label;       // shown in the "Convert to" submenu
    const wchar_t* outExt;      // extension written for this target
    const wchar_t* inExts[4];   // extensions recognised as this format (nullptr-terminated)
};

inline constexpr Format kFormats[] = {
    { L"png",  L"PNG",  L".png",  { L".png" } },
    { L"jpg",  L"JPG",  L".jpg",  { L".jpg", L".jpeg", L".jfif" } },
    { L"webp", L"WEBP", L".webp", { L".webp" } },
    { L"avif", L"AVIF", L".avif", { L".avif" } },
    { L"gif",  L"GIF",  L".gif",  { L".gif" } },
    { L"bmp",  L"BMP",  L".bmp",  { L".bmp" } },
    { L"tiff", L"TIFF", L".tiff", { L".tif", L".tiff" } },
    { L"ico",  L"ICO",  L".ico",  { L".ico" } },
};

inline constexpr int kFormatCount = static_cast<int>(sizeof(kFormats) / sizeof(kFormats[0]));

// Index of the format whose input extensions include the path's extension, or -1.
inline int FormatFromPath(const std::wstring& path) {
    size_t dot = path.find_last_of(L'.');
    size_t slash = path.find_last_of(L"\\/");
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return -1;
    const wchar_t* ext = path.c_str() + dot;
    for (int i = 0; i < kFormatCount; ++i)
        for (const wchar_t* e : kFormats[i].inExts)
            if (e && _wcsicmp(e, ext) == 0) return i;
    return -1;
}

inline int FormatFromId(const wchar_t* id) {
    for (int i = 0; i < kFormatCount; ++i)
        if (_wcsicmp(kFormats[i].id, id) == 0) return i;
    return -1;
}

} // namespace fengo
