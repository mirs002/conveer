// Shared format table used by both the shell extension and the converter app.
// To add a format: add a row here, add its extension(s) to package/AppxManifest.xml,
// and (if needed) give it encoder settings in src/app/Conveer.cpp.
#pragma once
#include <cwchar>
#include <cwctype>
#include <string>

namespace conveer {

enum class Kind { Image, Video, Audio, Document, Sheet };

struct Format {
    const wchar_t* id;          // used on the converter's command line: --to <id>
    const wchar_t* label;       // shown in the "Convert to" submenu
    const wchar_t* outExt;      // extension written for this target (nullptr: input only)
    Kind kind;
    const wchar_t* inExts[4];   // extensions recognised as this format (nullptr-terminated)
};

inline constexpr Format kFormats[] = {
    // Images
    { L"png",  L"PNG",  L".png",  Kind::Image, { L".png" } },
    { L"jpg",  L"JPG",  L".jpg",  Kind::Image, { L".jpg", L".jpeg", L".jfif" } },
    { L"webp", L"WEBP", L".webp", Kind::Image, { L".webp" } },
    { L"avif", L"AVIF", L".avif", Kind::Image, { L".avif" } },
    { L"gif",  L"GIF",  L".gif",  Kind::Image, { L".gif" } },
    { L"bmp",  L"BMP",  L".bmp",  Kind::Image, { L".bmp" } },
    { L"tiff", L"TIFF", L".tiff", Kind::Image, { L".tif", L".tiff" } },
    { L"ico",  L"ICO",  L".ico",  Kind::Image, { L".ico" } },
    // Videos
    { L"mp4",  L"MP4",  L".mp4",  Kind::Video, { L".mp4", L".m4v" } },
    { L"mkv",  L"MKV",  L".mkv",  Kind::Video, { L".mkv" } },
    { L"webm", L"WEBM", L".webm", Kind::Video, { L".webm" } },
    { L"mov",  L"MOV",  L".mov",  Kind::Video, { L".mov" } },
    { L"avi",  L"AVI",  L".avi",  Kind::Video, { L".avi" } },
    // Video inputs only (no "Convert to" target)
    { L"wmv",  L"WMV",  nullptr,  Kind::Video, { L".wmv" } },
    { L"flv",  L"FLV",  nullptr,  Kind::Video, { L".flv" } },
    { L"mpg",  L"MPG",  nullptr,  Kind::Video, { L".mpg", L".mpeg" } },
    { L"mts",  L"MTS",  nullptr,  Kind::Video, { L".mts", L".m2ts" } },
    { L"3gp",  L"3GP",  nullptr,  Kind::Video, { L".3gp" } },
    // Audio
    { L"mp3",  L"MP3",  L".mp3",  Kind::Audio, { L".mp3" } },
    { L"m4a",  L"M4A",  L".m4a",  Kind::Audio, { L".m4a" } },
    { L"aac",  L"AAC",  L".aac",  Kind::Audio, { L".aac" } },
    { L"wav",  L"WAV",  L".wav",  Kind::Audio, { L".wav" } },
    { L"flac", L"FLAC", L".flac", Kind::Audio, { L".flac" } },
    { L"ogg",  L"OGG",  L".ogg",  Kind::Audio, { L".ogg", L".oga" } },
    { L"opus", L"OPUS", L".opus", Kind::Audio, { L".opus" } },
    // Audio inputs only
    { L"wma",  L"WMA",  nullptr,  Kind::Audio, { L".wma" } },
    { L"aiff", L"AIFF", nullptr,  Kind::Audio, { L".aif", L".aiff" } },
    // Text documents (converted by LibreOffice)
    { L"pdf",  L"PDF",  L".pdf",  Kind::Document, { L".pdf" } },
    { L"docx", L"DOCX", L".docx", Kind::Document, { L".docx" } },
    { L"doc",  L"DOC",  L".doc",  Kind::Document, { L".doc" } },
    { L"odt",  L"ODT",  L".odt",  Kind::Document, { L".odt" } },
    { L"rtf",  L"RTF",  L".rtf",  Kind::Document, { L".rtf" } },
    { L"txt",  L"TXT",  L".txt",  Kind::Document, { L".txt" } },
    { L"html", L"HTML", L".html", Kind::Document, { L".html", L".htm" } },
    // Spreadsheets (converted by LibreOffice)
    { L"xlsx", L"XLSX", L".xlsx", Kind::Sheet, { L".xlsx" } },
    { L"xls",  L"XLS",  L".xls",  Kind::Sheet, { L".xls" } },
    { L"ods",  L"ODS",  L".ods",  Kind::Sheet, { L".ods" } },
    { L"csv",  L"CSV",  L".csv",  Kind::Sheet, { L".csv" } },
};

inline constexpr int kFormatCount = static_cast<int>(sizeof(kFormats) / sizeof(kFormats[0]));

inline bool Is(int f, const wchar_t* id) { return _wcsicmp(kFormats[f].id, id) == 0; }
inline bool IsGif(int f) { return Is(f, L"gif"); }

// Documents and spreadsheets need LibreOffice.
inline bool IsOffice(int f) {
    return kFormats[f].kind == Kind::Document || kFormats[f].kind == Kind::Sheet;
}

// Whether a file of format `src` can be converted to format `dst`.
//   same kind -> any other format of that kind (PDF is a text document),
//   video -> GIF (animated) or any audio format (extracts the sound),
//   GIF -> MP4/WEBM (animated GIF to video),
//   spreadsheet -> PDF, and PDF -> DOCX only.
inline bool CanConvert(int src, int dst) {
    if (src < 0 || dst < 0 || src == dst || !kFormats[dst].outExt) return false;
    Kind s = kFormats[src].kind, d = kFormats[dst].kind;
    if (Is(src, L"pdf")) return Is(dst, L"docx");
    if (s == Kind::Sheet && Is(dst, L"pdf")) return true;
    if (s == d) return true;
    if (s == Kind::Video) return IsGif(dst) || d == Kind::Audio;
    if (s == Kind::Image) return IsGif(src) && (Is(dst, L"mp4") || Is(dst, L"webm"));
    return false;
}

// True when src -> dst involves audio or video: needs probing and can take a while.
inline bool IsTimed(int src, int dst) {
    auto timed = [](int f) { return kFormats[f].kind == Kind::Video || kFormats[f].kind == Kind::Audio; };
    return timed(src) || timed(dst);
}

// True when src -> dst involves video (FFmpeg uses all cores, so run these one at a time).
inline bool InvolvesVideo(int src, int dst) {
    return kFormats[src].kind == Kind::Video || kFormats[dst].kind == Kind::Video;
}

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

} // namespace conveer
