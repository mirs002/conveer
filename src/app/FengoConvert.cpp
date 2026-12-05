// FengoConvert.exe — converts image files with FFmpeg.
//
//   FengoConvert.exe --to <format> [--list <utf16-list-file>] [file ...]
//
// Output is written next to each input ("photo.png" -> "photo.webp", or "photo (1).webp"
// if that exists). Runs without a window; shows a message box only when something fails.

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../shared/Formats.h"

namespace {

const wchar_t* kAppName = L"FengoConvert";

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

// Filter that puts the image on a white background (for formats without usable alpha).
constexpr const wchar_t* kFlattenWhite =
    L"format=rgba,split[a][b];[a]drawbox=c=white@1:replace=1:t=fill[bg];[bg][b]overlay=format=auto";

// Encoder arguments placed between the input and the output path.
std::wstring EncoderArgs(const std::wstring& target) {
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

// Runs ffmpeg hidden; returns exit code and collects stderr into `log`.
DWORD RunHidden(const std::wstring& exe, std::wstring cmd, std::string& log) {
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return GetLastError();
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{ sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nullptr;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                             nullptr, nullptr, &si, &pi);
    CloseHandle(writePipe);
    if (!ok) {
        DWORD err = GetLastError();
        CloseHandle(readPipe);
        log = "could not start ffmpeg";
        return err ? err : 1;
    }
    char buf[4096];
    DWORD n = 0;
    while (ReadFile(readPipe, buf, sizeof(buf), &n, nullptr) && n > 0)
        if (log.size() < 8192) log.append(buf, n);
    CloseHandle(readPipe);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

std::wstring Widen(const std::string& s) {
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

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int target = -1;
    std::vector<std::wstring> files;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--to" && i + 1 < argc) target = fengo::FormatFromId(argv[++i]);
        else if (a == L"--list" && i + 1 < argc) {
            auto listed = ReadList(argv[++i]);
            files.insert(files.end(), listed.begin(), listed.end());
        } else files.push_back(a);
    }
    LocalFree(argv);

    if (target < 0 || files.empty()) {
        MessageBoxW(nullptr, L"Usage: FengoConvert.exe --to <png|jpg|webp|avif|gif|bmp|tiff|ico> <files...>",
                    kAppName, MB_ICONINFORMATION);
        return 2;
    }

    std::wstring ffmpeg = FindFfmpeg();
    if (ffmpeg.empty()) {
        MessageBoxW(nullptr, L"ffmpeg.exe was not found next to FengoConvert.exe or on PATH.",
                    kAppName, MB_ICONERROR);
        return 3;
    }

    const fengo::Format& fmt = fengo::kFormats[target];
    const std::wstring encoder = EncoderArgs(fmt.id);

    std::mutex mu;
    std::vector<std::wstring> failures;
    std::atomic<size_t> next{ 0 };

    auto worker = [&] {
        for (size_t i; (i = next++) < files.size();) {
            const std::wstring& in = files[i];
            if (fengo::FormatFromPath(in) < 0) continue;

            std::wstring out;
            {
                // Pick the name and reserve it so parallel workers never collide.
                std::lock_guard<std::mutex> lock(mu);
                out = UniqueOutputPath(in, fmt.outExt);
                HANDLE h = CreateFileW(out.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
                if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            }

            std::wstring cmd = L"\"" + ffmpeg + L"\"";
            cmd += L" -hide_banner -loglevel error -nostdin -y -i";
            AppendQuoted(cmd, in);
            cmd += L" " + encoder;
            AppendQuoted(cmd, out);

            std::string log;
            DWORD code = RunHidden(ffmpeg, cmd, log);
            if (code == 0) {
                SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, out.c_str(), nullptr);
            } else {
                DeleteFileW(out.c_str());
                std::wstring msg = FileName(in) + L": " + Widen(log);
                while (!msg.empty() && (msg.back() == L'\n' || msg.back() == L'\r')) msg.pop_back();
                if (msg.size() > 300) msg = msg.substr(0, 300) + L"...";
                std::lock_guard<std::mutex> lock(mu);
                failures.push_back(msg);
            }
        }
    };

    unsigned threads = std::thread::hardware_concurrency();
    threads = threads == 0 ? 2 : (threads > 4 ? 4 : threads);
    if (threads > files.size()) threads = static_cast<unsigned>(files.size());
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) pool.emplace_back(worker);
    for (auto& t : pool) t.join();

    if (!failures.empty()) {
        std::wstring text = std::to_wstring(failures.size()) + L" of " + std::to_wstring(files.size()) +
                            L" file(s) could not be converted to " + fmt.label + L":\n\n";
        for (size_t i = 0; i < failures.size() && i < 10; ++i) text += failures[i] + L"\n\n";
        if (failures.size() > 10) text += L"...and " + std::to_wstring(failures.size() - 10) + L" more.";
        MessageBoxW(nullptr, text.c_str(), kAppName, MB_ICONWARNING);
        return 1;
    }
    return 0;
}
