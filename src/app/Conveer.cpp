// Conveer.exe — converts images, videos and audio with FFmpeg.
//
//   Conveer.exe --to <format> [--list <utf16-list-file>] [file ...]
//
// Output is written next to each input ("clip.mkv" -> "clip.mp4", or "clip (1).mp4" if that
// exists). Image batches run silently; anything involving video or audio (or more than 10 files) shows
// a progress window with Cancel. A message box appears only when something fails.
//
// Video and audio conversions copy the existing streams into the new container when the target supports
// their codecs (e.g. MKV with H.264 -> MP4 takes seconds), and re-encode otherwise.

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <wininet.h>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Data.Pdf.h>

#include "../shared/Formats.h"
#include "../shared/LibreOffice.h"

namespace {

const wchar_t* kAppName = L"Conveer";

// ------------------------------------------------------------------ small helpers

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, ARRAYSIZE(buf));
    std::wstring path(buf, n);
    return path.substr(0, path.find_last_of(L'\\'));
}

bool FileExists(const std::wstring& p) {
    return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring FindFfmpeg() {
    std::wstring local = ExeDir() + L"\\ffmpeg.exe";
    if (FileExists(local)) return local;
    wchar_t buf[MAX_PATH * 4];
    if (SearchPathW(nullptr, L"ffmpeg.exe", nullptr, ARRAYSIZE(buf), buf, nullptr)) return buf;
    return {};
}

std::wstring UniqueOutputPath(const std::wstring& input, const wchar_t* ext) {
    size_t dot = input.find_last_of(L'.');
    std::wstring stem = input.substr(0, dot);
    std::wstring out = stem + ext;
    for (int i = 1; FileExists(out); ++i)
        out = stem + L" (" + std::to_wstring(i) + L")" + ext;
    return out;
}

void AppendQuoted(std::wstring& cmd, const std::wstring& arg) {
    cmd += L" \"";
    cmd += arg;
    if (!arg.empty() && arg.back() == L'\\') cmd += L'\\';
    cmd += L'"';
}

std::wstring Widen(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::wstring FileName(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? p : p.substr(s + 1);
}

bool OneOf(const std::string& value, std::initializer_list<const char*> list) {
    for (const char* v : list)
        if (value == v) return true;
    return false;
}

std::vector<std::wstring> ReadList(const std::wstring& path) {
    std::vector<std::wstring> files;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return files;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    std::wstring body(static_cast<size_t>(size.QuadPart / sizeof(wchar_t)), L'\0');
    DWORD read = 0;
    ReadFile(h, body.data(), static_cast<DWORD>(size.QuadPart), &read, nullptr);
    CloseHandle(h);
    DeleteFileW(path.c_str());
    size_t start = 0;
    while (start < body.size()) {
        size_t end = body.find(L'\n', start);
        if (end == std::wstring::npos) end = body.size();
        if (end > start) files.push_back(body.substr(start, end - start));
        start = end + 1;
    }
    return files;
}

// ------------------------------------------------------------------ running ffmpeg / LibreOffice

// Runs a hidden process, calling onLine for every line of its stdout+stderr, and returns once
// the process and every child holding its output pipe (LibreOffice's soffice.bin) are done.
// The process runs in a job object; while it runs the job is stored in *slot (under slotMutex)
// so Cancel can kill the whole process tree with TerminateJobObject.
DWORD RunProcess(const std::wstring& exe, std::wstring cmd, const std::function<void(std::string_view)>& onLine,
                 HANDLE* slot = nullptr, std::mutex* slotMutex = nullptr) {
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return GetLastError();
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    STARTUPINFOW si{ sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                             nullptr, nullptr, &si, &pi);
    CloseHandle(writePipe);
    if (!ok) {
        DWORD err = GetLastError();
        CloseHandle(readPipe);
        if (job) CloseHandle(job);
        onLine("could not start the conversion engine");
        return err ? err : 1;
    }
    if (job) AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    if (slot && job) { std::lock_guard<std::mutex> lock(*slotMutex); *slot = job; }

    std::string pending;
    char buf[4096];
    DWORD n = 0;
    while (ReadFile(readPipe, buf, sizeof(buf), &n, nullptr) && n > 0) {
        pending.append(buf, n);
        size_t start = 0, end;
        while ((end = pending.find_first_of("\r\n", start)) != std::string::npos) {
            if (end > start) onLine(std::string_view(pending).substr(start, end - start));
            start = end + 1;
        }
        pending.erase(0, start);
    }
    if (!pending.empty()) onLine(pending);
    CloseHandle(readPipe);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    if (slot) { std::lock_guard<std::mutex> lock(*slotMutex); *slot = nullptr; }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (job) CloseHandle(job);
    return code;
}

struct MediaInfo {
    double duration = 0;              // seconds, 0 if unknown
    std::string video;                // codec of the first real video stream
    std::vector<std::string> audio;   // codecs of all audio streams
    int coverIndex = -1;              // index among video streams of the album art, or -1
};

// Codec name following "Video: " / "Audio: " in ffmpeg's stream listing.
std::string CodecAfter(std::string_view line, std::string_view key) {
    size_t p = line.find(key);
    if (p == std::string_view::npos) return {};
    p += key.size();
    size_t e = line.find_first_of(" ,(", p);
    return std::string(line.substr(p, e == std::string_view::npos ? std::string_view::npos : e - p));
}

// "ffmpeg -i file" with no output prints the container/stream summary we need (no ffprobe required).
MediaInfo Probe(const std::wstring& ffmpeg, const std::wstring& in) {
    MediaInfo info;
    int videoStreams = 0;
    std::wstring cmd = L"\"" + ffmpeg + L"\" -hide_banner -nostdin -i";
    AppendQuoted(cmd, in);
    RunProcess(ffmpeg, cmd, [&](std::string_view line) {
        size_t d = line.find("Duration: ");
        if (d != std::string_view::npos) {
            int h = 0, m = 0; double s = 0;
            std::string t(line.substr(d + 10, 11));
            if (sscanf_s(t.c_str(), "%d:%d:%lf", &h, &m, &s) == 3) info.duration = h * 3600 + m * 60 + s;
        }
        if (line.find("Stream #") == std::string_view::npos) return;
        if (line.find(": Video: ") != std::string_view::npos) {
            bool cover = line.find("(attached pic)") != std::string_view::npos;
            if (cover && info.coverIndex < 0) info.coverIndex = videoStreams;
            if (!cover && info.video.empty()) info.video = CodecAfter(line, ": Video: ");
            ++videoStreams;
        } else if (line.find(": Audio: ") != std::string_view::npos) {
            info.audio.push_back(CodecAfter(line, ": Audio: "));
        }
    });
    return info;
}

// ------------------------------------------------------------------ encoder settings

// Filter that puts an image on a white background (for formats without usable alpha).
constexpr const wchar_t* kFlattenWhite =
    L"format=rgba,split[a][b];[a]drawbox=c=white@1:replace=1:t=fill[bg];[bg][b]overlay=format=auto";

// Image targets: arguments placed between the input and the output path.
std::wstring ImageArgs(const std::wstring& target) {
    if (target == L"png")
        return L"-frames:v 1 -update 1";
    if (target == L"jpg")
        return std::wstring(L"-frames:v 1 -update 1 -filter_complex \"") + kFlattenWhite +
               L",format=yuvj444p\" -q:v 2";
    if (target == L"webp")
        return L"-c:v libwebp -quality 90 -loop 0";
    if (target == L"avif")
        return std::wstring(L"-frames:v 1 -filter_complex \"") + kFlattenWhite +
               L",format=yuv420p\" -c:v libaom-av1 -still-picture 1 -crf 28 -cpu-used 6";
    if (target == L"gif")
        return L"-filter_complex \"split[a][b];[a]palettegen=reserve_transparent=1[p];"
               L"[b][p]paletteuse=alpha_threshold=128\" -loop 0";
    if (target == L"bmp")
        return L"-frames:v 1 -update 1 -pix_fmt bgra";
    if (target == L"tiff")
        return L"-frames:v 1 -update 1";
    if (target == L"ico")
        return L"-frames:v 1 -update 1 -vf \"scale='min(256,iw)':'min(256,ih)':"
               L"force_original_aspect_ratio=decrease,format=bgra\"";
    return L"";
}

// Video -> animated GIF: 15 fps, at most 480 px wide, with a generated palette.
constexpr const wchar_t* kVideoToGif =
    L"-vf \"fps=15,scale='min(480,iw)':-2:flags=lanczos,split[a][b];[a]palettegen=stats_mode=diff[p];"
    L"[b][p]paletteuse=dither=bayer:bayer_scale=4\" -loop 0";

// Even width/height, required by the 4:2:0 encoders below.
constexpr const wchar_t* kEvenSize = L"-vf \"scale=trunc(iw/2)*2:trunc(ih/2)*2\"";

struct VideoPlan {
    std::wstring args;
    bool copies = false;  // at least one stream is copied (so a re-encode retry makes sense)
};

// Video targets: copy each stream if the target container supports its codec, else re-encode.
VideoPlan VideoArgs(const std::wstring& target, const MediaInfo& info, bool allowCopy) {
    bool anyV = target == L"mkv", anyA = target == L"mkv";
    auto videoOk = [&](std::initializer_list<const char*> l) { return anyV || OneOf(info.video, l); };
    auto audioOk = [&](std::initializer_list<const char*> l) {
        for (auto& a : info.audio) if (!anyA && !OneOf(a, l)) return false;
        return true;
    };

    bool copyV = false, copyA = false;
    std::wstring encV, encA, extra;
    if (target == L"mp4" || target == L"mkv" || target == L"mov") {
        if (target == L"mov") {
            copyV = videoOk({ "h264", "hevc", "prores", "mjpeg" });
            copyA = audioOk({ "aac", "alac", "mp3", "pcm_s16le", "pcm_s24le" });
        } else {
            // (MPEG-4 Part 2 / Xvid is valid in MP4 but many players won't play it: re-encode.)
            copyV = videoOk({ "h264", "hevc", "av1" });
            copyA = audioOk({ "aac", "mp3", "ac3", "eac3" });
        }
        encV = std::wstring(L"-c:v libx264 -preset medium -crf 20 -pix_fmt yuv420p ") + kEvenSize;
        encA = L"-c:a aac -b:a 192k";
        if (target != L"mkv") extra = L" -movflags +faststart";
    } else if (target == L"webm") {
        copyV = videoOk({ "vp8", "vp9", "av1" });
        copyA = audioOk({ "opus", "vorbis" });
        encV = std::wstring(L"-c:v libvpx-vp9 -crf 32 -b:v 0 -row-mt 1 -deadline good -cpu-used 4 -pix_fmt yuv420p ") + kEvenSize;
        encA = L"-c:a libopus -b:a 128k";
    } else if (target == L"avi") {
        copyV = videoOk({ "mpeg4", "mjpeg" });
        copyA = audioOk({ "mp3", "ac3", "pcm_s16le" });
        encV = std::wstring(L"-c:v mpeg4 -q:v 3 -vtag xvid -pix_fmt yuv420p ") + kEvenSize;
        encA = L"-c:a libmp3lame -q:a 2";
    }
    copyV = copyV && allowCopy && !info.video.empty() && info.video != "gif";
    copyA = copyA && allowCopy;

    VideoPlan plan;
    plan.copies = copyV || (copyA && !info.audio.empty());
    plan.args = L"-map 0:v:0 -map 0:a? ";
    plan.args += copyV ? L"-c:v copy" : encV;
    if (copyV && info.video == "hevc" && (target == L"mp4" || target == L"mov")) plan.args += L" -tag:v hvc1";
    plan.args += L" ";
    plan.args += copyA ? L"-c:a copy" : encA;
    plan.args += extra;
    return plan;
}

// Audio targets (also used to extract the sound from a video): first audio track only.
// Copies the stream when it's already in the target codec; keeps album art in MP3/M4A/FLAC.
VideoPlan AudioArgs(const std::wstring& target, const MediaInfo& info, bool allowCopy) {
    const std::string a = info.audio.empty() ? std::string() : info.audio[0];
    bool copy = false;
    std::wstring enc;
    if (target == L"mp3")       { copy = a == "mp3";                    enc = L"-c:a libmp3lame -q:a 2"; }
    else if (target == L"m4a")  { copy = OneOf(a, { "aac", "alac" });   enc = L"-c:a aac -b:a 192k"; }
    else if (target == L"aac")  { copy = a == "aac";                    enc = L"-c:a aac -b:a 192k"; }
    else if (target == L"wav")  { copy = a.rfind("pcm_", 0) == 0;       enc = L"-c:a pcm_s16le"; }
    else if (target == L"flac") { copy = a == "flac";                   enc = L"-c:a flac"; }
    else if (target == L"ogg")  { copy = a == "vorbis";                 enc = L"-c:a libvorbis -q:a 5"; }
    else if (target == L"opus") { copy = a == "opus";                   enc = L"-c:a libopus -b:a 128k"; }
    copy = copy && allowCopy;

    VideoPlan plan;
    plan.args = L"-map 0:a:0 ";
    plan.args += copy ? L"-c:a copy" : enc;
    plan.copies = copy;
    bool coverTarget = target == L"mp3" || target == L"m4a" || target == L"flac";
    if (allowCopy && coverTarget && info.coverIndex >= 0) {
        plan.args += L" -map 0:v:" + std::to_wstring(info.coverIndex) + L" -c:v copy -disposition:v:0 attached_pic";
        plan.copies = true;   // if the art can't be stored, the retry drops it
    }
    if (target == L"mp3") plan.args += L" -id3v2_version 3";
    if (target == L"m4a") plan.args += L" -movflags +faststart";
    return plan;
}

// ------------------------------------------------------------------ the batch

struct Job {
    std::wstring input;
    int src;
};

struct Batch {
    std::wstring ffmpeg;
    std::wstring soffice;                // LibreOffice, for documents
    int target;
    std::vector<Job> jobs;

    std::mutex mu;                       // guards everything below
    std::vector<double> progress;        // 0..1 per job
    std::vector<HANDLE> running;         // job object of the running engine per worker (for Cancel)
    std::vector<std::wstring> failures;
    std::wstring current;                // file shown in the progress window
    size_t started = 0;
    std::atomic<size_t> next{ 0 };
    std::atomic<bool> cancelled{ false };
    std::atomic<unsigned> workersLeft{ 0 };
};

// Runs one ffmpeg conversion; returns exit code and the last few log lines.
DWORD Convert(Batch& b, size_t index, unsigned worker, const std::wstring& in, const std::wstring& out,
              const std::wstring& args, double duration, std::wstring& tail) {
    std::wstring cmd = L"\"" + b.ffmpeg + L"\" -hide_banner -nostdin -nostats -progress pipe:1 -y -i";
    AppendQuoted(cmd, in);
    cmd += L" " + args;
    AppendQuoted(cmd, out);

    std::vector<std::string> last;
    DWORD code = RunProcess(b.ffmpeg, cmd, [&](std::string_view line) {
        // -progress writes "key=value" lines; everything else is ffmpeg's log.
        bool progressLine = line.find('=') != std::string_view::npos && line.find(' ') == std::string_view::npos;
        if (progressLine) {
            if (duration > 0 && line.rfind("out_time_us=", 0) == 0) {
                double t = std::strtod(std::string(line.substr(12)).c_str(), nullptr) / 1e6;
                std::lock_guard<std::mutex> lock(b.mu);
                b.progress[index] = t <= 0 ? 0 : (t >= duration ? 0.99 : t / duration);
            }
            return;
        }
        last.emplace_back(line);
        if (last.size() > 3) last.erase(last.begin());
    }, &b.running[worker], &b.mu);

    tail.clear();
    for (auto& l : last) { if (!tail.empty()) tail += L"\n"; tail += Widen(l); }
    return code;
}

// ------------------------------------------------------------------ documents (LibreOffice)

// LibreOffice export filter ("ext:Filter name:options") for each document target.
std::wstring OfficeExportFilter(const std::wstring& target) {
    if (target == L"docx") return L"docx:MS Word 2007 XML";
    if (target == L"doc")  return L"doc:MS Word 97";
    if (target == L"rtf")  return L"rtf:Rich Text Format";
    if (target == L"txt")  return L"txt:Text (encoded):UTF8";
    if (target == L"html") return L"html:HTML (StarWriter):UTF8";
    if (target == L"xlsx") return L"xlsx:Calc MS Excel 2007 XML";
    if (target == L"xls")  return L"xls:MS Excel 97";
    if (target == L"csv")  return L"csv:Text - txt - csv (StarCalc):44,34,76";    // comma, quotes when needed, UTF-8
    return target;   // pdf, odt, ods: LibreOffice picks the right exporter
}

// Import filter to force, where LibreOffice would otherwise open the file in the wrong app.
std::wstring OfficeImportFilter(const std::wstring& source) {
    if (source == L"pdf")  return L"writer_pdf_import";               // as an editable Writer document
    if (source == L"html") return L"HTML (StarWriter)";               // Writer, not Writer/Web
    if (source == L"csv")  return L"Text - txt - csv (StarCalc):44,34,76,1";
    return {};
}

// A private LibreOffice profile: keeps conversions independent of (and working alongside)
// a LibreOffice window the user has open. Created on first use, which makes that run slower.
std::wstring OfficeProfileUrl() {
    wchar_t local[MAX_PATH];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) return {};
    std::wstring dir = std::wstring(local) + L"\\Conveer\\LibreOfficeProfile";
    wchar_t url[INTERNET_MAX_URL_LENGTH];
    DWORD len = ARRAYSIZE(url);
    if (FAILED(UrlCreateFromPathW(dir.c_str(), url, &len, 0))) return {};
    return url;
}

// Runs one LibreOffice conversion of `input` into `outDir`, keeping its last log lines in `last`.
DWORD RunOffice(Batch& b, unsigned worker, const std::wstring& exportFilter, const std::wstring& infilter,
                const std::wstring& input, const std::wstring& outDir, std::vector<std::string>& last) {
    std::wstring cmd = L"\"" + b.soffice + L"\" --headless --norestore --nolockcheck --nodefault --nologo";
    std::wstring profile = OfficeProfileUrl();
    if (!profile.empty()) AppendQuoted(cmd, L"-env:UserInstallation=" + profile);
    cmd += L" --convert-to";
    AppendQuoted(cmd, exportFilter);
    if (!infilter.empty()) AppendQuoted(cmd, L"--infilter=" + infilter);
    cmd += L" --outdir";
    AppendQuoted(cmd, outDir);
    AppendQuoted(cmd, input);

    last.clear();
    return RunProcess(b.soffice, cmd, [&](std::string_view line) {
        last.emplace_back(line);
        if (last.size() > 3) last.erase(last.begin());
    }, &b.running[worker], &b.mu);
}

bool ReadWholeFile(const std::wstring& path, std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < 0x7FFFFFFF;
    if (ok) {
        data.resize(static_cast<size_t>(size.QuadPart));
        DWORD n = 0;
        ok = data.empty() || (ReadFile(h, data.data(), static_cast<DWORD>(data.size()), &n, nullptr) && n == data.size());
    }
    CloseHandle(h);
    return ok;
}

bool WriteWholeFile(const std::wstring& path, const std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    bool ok = WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &n, nullptr) && n == data.size();
    CloseHandle(h);
    return ok;
}

// --- PDF -> DOCX
// LibreOffice imports each line of PDF text as a text box and each vector drawing as a shape.
// That's fine for ordinary PDFs, but PDFs whose letters are drawn as outlines (many slide and
// design exports) contain no text, only thousands of glyph shapes, and the resulting DOCX is
// too heavy for Word or LibreOffice to open. For those, the DOCX gets one picture per page.

// Whether LibreOffice's import (a flat ODT) is a usable document: has real text and isn't
// mostly vector fragments.
bool ImportLooksUsable(const std::string& fodt, unsigned pages) {
    size_t body = fodt.find("<office:body");
    if (body == std::string::npos) return false;
    size_t textChars = 0, shapes = 0;
    for (size_t i = body; i < fodt.size();) {
        if (fodt[i] == '<') {
            static const char kBinary[] = "<office:binary-data>";
            if (fodt.compare(i, sizeof(kBinary) - 1, kBinary) == 0) {   // embedded image, not text
                size_t end = fodt.find("</office:binary-data>", i);
                if (end == std::string::npos) break;
                i = end;
            }
            for (const char* shape : { "<draw:path", "<draw:polygon", "<draw:polyline", "<draw:custom-shape",
                                       "<draw:rect", "<draw:line", "<draw:ellipse" })
                if (fodt.compare(i, std::strlen(shape), shape) == 0) ++shapes;
            size_t close = fodt.find('>', i);
            if (close == std::string::npos) break;
            i = close + 1;
            continue;
        }
        unsigned char c = static_cast<unsigned char>(fodt[i++]);
        if ((c & 0xC0) != 0x80 && !std::isspace(c)) ++textChars;   // count characters, not UTF-8 bytes
    }
    if (pages == 0) pages = 1;
    return textChars >= 20u * pages && shapes <= 400u * pages;
}

std::string Base64(const std::string& in) {
    static const char kChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4 + in.size() / 57 + 1);
    for (size_t i = 0; i < in.size(); i += 3) {
        unsigned v = static_cast<unsigned char>(in[i]) << 16;
        if (i + 1 < in.size()) v |= static_cast<unsigned char>(in[i + 1]) << 8;
        if (i + 2 < in.size()) v |= static_cast<unsigned char>(in[i + 2]);
        out += kChars[(v >> 18) & 63];
        out += kChars[(v >> 12) & 63];
        out += i + 1 < in.size() ? kChars[(v >> 6) & 63] : '=';
        out += i + 2 < in.size() ? kChars[v & 63] : '=';
        if ((i / 3 + 1) % 19 == 0) out += '\n';   // 76-column lines
    }
    return out;
}

std::string Inches(double v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.4fin", v);
    return buf;
}

// Renders every page of the PDF with Windows' built-in PDF renderer and writes a flat ODT
// with one full-page picture per page. Call on an MTA thread.
bool WritePagePictureDocument(Batch& b, const std::wstring& pdf, const std::wstring& fodtPath, std::wstring& error) {
    using namespace winrt::Windows::Data::Pdf;
    using namespace winrt::Windows::Storage;
    using namespace winrt::Windows::Storage::Streams;
    std::string styles, pagesXml, autoStyles;
    std::vector<std::string> sizes;   // distinct page sizes; each gets a page style
    try {
        auto doc = PdfDocument::LoadFromFileAsync(StorageFile::GetFileFromPathAsync(pdf).get()).get();
        for (uint32_t i = 0; i < doc.PageCount(); ++i) {
            if (b.cancelled) return false;
            auto page = doc.GetPage(i);
            auto size = page.Size();   // device-independent pixels, 96 per inch
            double w = size.Width / 96.0, h = size.Height / 96.0;
            if (w <= 0 || h <= 0) continue;
            double scale = 200.0 / 96.0;   // 200 dpi, but at most 3000 pixels on the long side
            double longSide = (size.Width > size.Height ? size.Width : size.Height) * scale;
            if (longSide > 3000) scale *= 3000 / longSide;
            PdfPageRenderOptions options;
            options.DestinationWidth(static_cast<uint32_t>(size.Width * scale + 0.5));
            options.DestinationHeight(static_cast<uint32_t>(size.Height * scale + 0.5));
            InMemoryRandomAccessStream stream;
            page.RenderToStreamAsync(stream, options).get();   // PNG on a white background
            Buffer buffer(static_cast<uint32_t>(stream.Size()));
            stream.Seek(0);
            auto png = stream.ReadAsync(buffer, buffer.Capacity(), InputStreamOptions::None).get();

            std::string key = Inches(w) + "x" + Inches(h);
            size_t s = 0;
            while (s < sizes.size() && sizes[s] != key) ++s;
            if (s == sizes.size()) {
                sizes.push_back(key);
                std::string n = std::to_string(s);
                styles += "<style:page-layout style:name=\"L" + n + "\"><style:page-layout-properties fo:page-width=\"" +
                          Inches(w) + "\" fo:page-height=\"" + Inches(h) + "\" fo:margin-top=\"0in\" "
                          "fo:margin-bottom=\"0in\" fo:margin-left=\"0in\" fo:margin-right=\"0in\"/></style:page-layout>";
                autoStyles += "<style:style style:name=\"P" + n + "\" style:family=\"paragraph\" style:master-page-name=\"M" +
                              n + "\"><style:paragraph-properties fo:margin=\"0in\" fo:line-height=\"100%\"/>"
                              "<style:text-properties fo:font-size=\"1pt\"/></style:style>";
            }
            // The paragraph style switches to this page's size and starts a new page. The picture
            // is a hair smaller than the page so it never spills onto an extra blank page.
            pagesXml += "<text:p text:style-name=\"P" + std::to_string(s) + "\"><draw:frame draw:style-name=\"G\" "
                        "draw:name=\"Page " + std::to_string(i + 1) + "\" text:anchor-type=\"as-char\" svg:width=\"" +
                        Inches(w - 0.02) + "\" svg:height=\"" + Inches(h - 0.04) + "\"><draw:image><office:binary-data>" +
                        Base64(std::string(reinterpret_cast<const char*>(png.data()), png.Length())) +
                        "</office:binary-data></draw:image></draw:frame></text:p>\n";
        }
    } catch (const winrt::hresult_error& e) {
        error = L"Windows could not read this PDF: " + std::wstring(e.message());
        return false;
    }
    if (sizes.empty()) { error = L"This PDF has no pages."; return false; }

    std::string masters;
    for (size_t s = 0; s < sizes.size(); ++s)
        masters += "<style:master-page style:name=\"M" + std::to_string(s) + "\" style:page-layout-name=\"L" +
                   std::to_string(s) + "\"/>";
    std::string xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<office:document xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
        "xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" "
        "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" "
        "xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\" "
        "xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" "
        "xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\" "
        "office:version=\"1.3\" office:mimetype=\"application/vnd.oasis.opendocument.text\">\n"
        "<office:automatic-styles>" + styles + autoStyles +
        "<style:style style:name=\"G\" style:family=\"graphic\"><style:graphic-properties "
        "style:vertical-pos=\"top\" style:vertical-rel=\"line\" fo:margin=\"0in\" fo:border=\"none\" "
        "fo:padding=\"0in\"/></style:style></office:automatic-styles>\n"
        "<office:master-styles>" + masters + "</office:master-styles>\n"
        "<office:body><office:text>\n" + pagesXml + "</office:text></office:body></office:document>\n";
    if (!WriteWholeFile(fodtPath, xml)) { error = L"Could not write a temporary file."; return false; }
    return true;
}

// PDF -> DOCX in `scratch`, leaving <stem>.docx there. Goes through a flat ODT so the import
// can be checked (see above) before writing the DOCX.
DWORD ConvertPdfToDocx(Batch& b, unsigned worker, const Job& job, const std::wstring& scratch,
                       const std::wstring& stem, std::vector<std::string>& last, std::wstring& error) {
    const std::wstring fodt = scratch + L"\\" + stem + L".fodt";
    DWORD code = RunOffice(b, worker, L"fodt:OpenDocument Text Flat XML", L"writer_pdf_import", job.input, scratch, last);
    if (code != 0 || b.cancelled) return code ? code : 1;

    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    unsigned pages = 0;
    try {
        using namespace winrt::Windows::Data::Pdf;
        using namespace winrt::Windows::Storage;
        pages = PdfDocument::LoadFromFileAsync(StorageFile::GetFileFromPathAsync(job.input).get()).get().PageCount();
    } catch (const winrt::hresult_error&) {}
    std::string imported;
    bool usable = ReadWholeFile(fodt, imported) && ImportLooksUsable(imported, pages);
    imported.clear();
    imported.shrink_to_fit();
    bool ok = usable || WritePagePictureDocument(b, job.input, fodt, error);
    winrt::uninit_apartment();
    if (!ok || b.cancelled) { DeleteFileW(fodt.c_str()); return 1; }

    code = RunOffice(b, worker, OfficeExportFilter(L"docx"), L"", fodt, scratch, last);
    DeleteFileW(fodt.c_str());
    return code;
}

// Converts in a scratch folder (LibreOffice names the output itself and would overwrite),
// then moves the result to `out`. Extra files (e.g. images of an HTML export) go next to it.
DWORD ConvertOffice(Batch& b, unsigned worker, const Job& job, const std::wstring& out, std::wstring& tail) {
    const std::wstring target = conveer::kFormats[b.target].id;
    const std::wstring source = conveer::kFormats[job.src].id;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring scratch = std::wstring(tmp) + L"Conveer-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(worker);
    CreateDirectoryW(scratch.c_str(), nullptr);
    std::wstring stem = FileName(job.input);
    stem = stem.substr(0, stem.find_last_of(L'.'));

    std::vector<std::string> last;
    std::wstring error;
    DWORD code = (source == L"pdf" && target == L"docx")
        ? ConvertPdfToDocx(b, worker, job, scratch, stem, last, error)
        : RunOffice(b, worker, OfficeExportFilter(target), OfficeImportFilter(source), job.input, scratch, last);

    // Move what LibreOffice produced. Its main output is <input stem><target ext>.
    std::wstring produced = scratch + L"\\" + stem + conveer::kFormats[b.target].outExt;
    std::wstring outDir = out.substr(0, out.find_last_of(L'\\'));
    bool moved = !b.cancelled && FileExists(produced) &&
                 MoveFileExW(produced.c_str(), out.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((scratch + L"\\*").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring extra = scratch + L"\\" + fd.cFileName;
            if (moved) MoveFileExW(extra.c_str(), (outDir + L"\\" + fd.cFileName).c_str(), MOVEFILE_COPY_ALLOWED);
            DeleteFileW(extra.c_str());   // no-op if it was moved
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    RemoveDirectoryW(scratch.c_str());

    if (moved) return 0;
    tail = error;
    if (!tail.empty()) return code ? code : 1;
    for (auto& l : last) { if (!tail.empty()) tail += L"\n"; tail += Widen(l); }
    if (tail.empty() || code == 0) tail = L"LibreOffice could not convert this file. It may be damaged or password-protected.";
    return code ? code : 1;
}

// ------------------------------------------------------------------ workers

void Worker(Batch& b, unsigned worker) {
    const conveer::Format& fmt = conveer::kFormats[b.target];
    for (size_t i; !b.cancelled && (i = b.next++) < b.jobs.size();) {
        const Job& job = b.jobs[i];
        std::wstring out;
        {
            // Pick the name and reserve it so parallel workers never collide.
            std::lock_guard<std::mutex> lock(b.mu);
            out = UniqueOutputPath(job.input, fmt.outExt);
            HANDLE h = CreateFileW(out.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            ++b.started;
            b.current = FileName(job.input) + L"  (" + std::to_wstring(b.started) + L" of " +
                        std::to_wstring(b.jobs.size()) + L")";
        }

        std::wstring tail;
        DWORD code;
        if (conveer::IsOffice(job.src)) {
            code = ConvertOffice(b, worker, job, out, tail);
        } else if (!conveer::IsTimed(job.src, b.target)) {
            code = Convert(b, i, worker, job.input, out, ImageArgs(fmt.id), 0, tail);
        } else {
            MediaInfo info = Probe(b.ffmpeg, job.input);
            auto planFor = fmt.kind == conveer::Kind::Audio ? AudioArgs : VideoArgs;
            if (fmt.kind == conveer::Kind::Image) {   // video -> GIF
                code = Convert(b, i, worker, job.input, out, kVideoToGif, info.duration, tail);
            } else if (fmt.kind == conveer::Kind::Audio && info.audio.empty()) {
                code = 1;
                tail = L"This file has no audio track.";
            } else {
                VideoPlan plan = planFor(fmt.id, info, true);
                code = Convert(b, i, worker, job.input, out, plan.args, info.duration, tail);
                if (code != 0 && plan.copies && !b.cancelled) {
                    // Copying streams failed (odd timestamps, unusual codec flags...): re-encode instead.
                    { std::lock_guard<std::mutex> lock(b.mu); b.progress[i] = 0; }
                    code = Convert(b, i, worker, job.input, out, planFor(fmt.id, info, false).args,
                                   info.duration, tail);
                }
            }
        }

        std::lock_guard<std::mutex> lock(b.mu);
        b.progress[i] = 1;
        if (code == 0 && !b.cancelled) {
            SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, out.c_str(), nullptr);
        } else {
            DeleteFileW(out.c_str());
            if (!b.cancelled) {
                std::wstring msg = FileName(job.input) + L":\n" + (tail.empty() ? L"unknown error" : tail);
                if (msg.size() > 400) msg = msg.substr(0, 400) + L"...";
                b.failures.push_back(msg);
            }
        }
    }
    --b.workersLeft;
}

void PumpMessages() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

std::wstring UsageText() {
    std::wstring ids;
    for (auto& f : conveer::kFormats)
        if (f.outExt) { if (!ids.empty()) ids += L"|"; ids += f.id; }
    return L"Usage: Conveer.exe --to <" + ids + L"> <files...>";
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int target = -1;
    std::vector<std::wstring> files;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--to" && i + 1 < argc) target = conveer::FormatFromId(argv[++i]);
        else if (a == L"--list" && i + 1 < argc) {
            auto listed = ReadList(argv[++i]);
            files.insert(files.end(), listed.begin(), listed.end());
        } else files.push_back(a);
    }
    LocalFree(argv);

    if (target < 0 || !conveer::kFormats[target].outExt || files.empty()) {
        MessageBoxW(nullptr, UsageText().c_str(), kAppName, MB_ICONINFORMATION);
        return 2;
    }

    Batch b;
    b.target = target;
    bool anyVideo = false, anyTimed = false, anyOffice = false, anyMedia = false;
    for (auto& f : files) {
        int src = conveer::FormatFromPath(f);
        if (!conveer::CanConvert(src, target)) continue;
        b.jobs.push_back({ f, src });
        anyVideo = anyVideo || conveer::InvolvesVideo(src, target);
        anyTimed = anyTimed || conveer::IsTimed(src, target);
        anyOffice = anyOffice || conveer::IsOffice(src);
        anyMedia = anyMedia || !conveer::IsOffice(src);
    }
    if (b.jobs.empty()) return 0;
    b.progress.assign(b.jobs.size(), 0.0);

    if (anyMedia) {
        b.ffmpeg = FindFfmpeg();
        if (b.ffmpeg.empty()) {
            MessageBoxW(nullptr, L"ffmpeg.exe was not found next to Conveer.exe or on PATH.", kAppName, MB_ICONERROR);
            return 3;
        }
    }
    if (anyOffice) {
        b.soffice = conveer::FindLibreOffice();
        if (b.soffice.empty()) {
            MessageBoxW(nullptr, L"Converting documents needs LibreOffice, which isn't installed.\n\n"
                                 L"Install it from https://www.libreoffice.org or with:\nwinget install TheDocumentFoundation.LibreOffice",
                        kAppName, MB_ICONERROR);
            return 3;
        }
    }

    // FFmpeg already uses every core for video, and LibreOffice shares one profile, so those run
    // one at a time; images and audio run 4 at once.
    unsigned threads = (anyVideo || anyOffice) ? 1 : std::thread::hardware_concurrency();
    threads = threads == 0 ? 2 : (threads > 4 ? 4 : threads);
    if (threads > b.jobs.size()) threads = static_cast<unsigned>(b.jobs.size());
    b.running.assign(threads, nullptr);
    b.workersLeft = threads;

    // Progress window (Explorer's own copy-style dialog) for anything that may take a while.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IProgressDialog* dlg = nullptr;
    if (anyTimed || anyOffice || b.jobs.size() > 10) {
        if (SUCCEEDED(CoCreateInstance(CLSID_ProgressDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
            std::wstring line1 = L"Converting to " + std::wstring(conveer::kFormats[target].label);
            dlg->SetTitle(kAppName);
            dlg->SetLine(1, line1.c_str(), FALSE, nullptr);
            dlg->StartProgressDialog(nullptr, nullptr, PROGDLG_NORMAL | PROGDLG_AUTOTIME, nullptr);
        }
    }

    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) pool.emplace_back(Worker, std::ref(b), t);

    while (b.workersLeft > 0) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 150, QS_ALLINPUT);
        PumpMessages();
        if (!dlg) continue;
        double sum = 0;
        std::wstring current;
        {
            std::lock_guard<std::mutex> lock(b.mu);
            for (double p : b.progress) sum += p;
            current = b.current;
        }
        dlg->SetLine(2, current.c_str(), FALSE, nullptr);
        dlg->SetProgress64(static_cast<ULONGLONG>(sum * 1000), b.jobs.size() * 1000ULL);
        if (!b.cancelled && dlg->HasUserCancelled()) {
            b.cancelled = true;
            dlg->SetLine(2, L"Cancelling...", FALSE, nullptr);
            std::lock_guard<std::mutex> lock(b.mu);
            for (HANDLE h : b.running)
                if (h) TerminateJobObject(h, 1);
        }
    }
    for (auto& t : pool) t.join();
    if (dlg) { dlg->StopProgressDialog(); dlg->Release(); }

    if (!b.failures.empty()) {
        std::wstring text = std::to_wstring(b.failures.size()) + L" of " + std::to_wstring(b.jobs.size()) +
                            L" file(s) could not be converted to " + conveer::kFormats[target].label + L":\n\n";
        for (size_t i = 0; i < b.failures.size() && i < 8; ++i) text += b.failures[i] + L"\n\n";
        if (b.failures.size() > 8) text += L"...and " + std::to_wstring(b.failures.size() - 8) + L" more.";
        MessageBoxW(nullptr, text.c_str(), kAppName, MB_ICONWARNING);
        CoUninitialize();
        return 1;
    }
    CoUninitialize();
    return b.cancelled ? 4 : 0;
}
