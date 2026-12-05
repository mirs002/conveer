// Conveer Windows 11 context menu handler.
//
// Explorer creates RootCommand (registered in package/AppxManifest.xml) for supported
// file types. It shows "Convert to" with a submenu of target formats; picking one
// launches Conveer.exe (installed next to this DLL) with the selected files.

#include <windows.h>
#include <shobjidl_core.h>
#include <shlwapi.h>
#include <wrl/module.h>
#include <wrl/implements.h>
#include <wrl/client.h>
#include <new>
#include <string>
#include <vector>

#include "../shared/Formats.h"
#include "../shared/LibreOffice.h"

using namespace Microsoft::WRL;

namespace {

HMODULE g_module = nullptr;

std::wstring ModuleDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(g_module, buf, ARRAYSIZE(buf));
    std::wstring path(buf, n);
    size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? path : path.substr(0, slash);
}

std::vector<std::wstring> GetPaths(IShellItemArray* items) {
    std::vector<std::wstring> paths;
    DWORD count = 0;
    if (!items || FAILED(items->GetCount(&count))) return paths;
    for (DWORD i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        if (FAILED(items->GetItemAt(i, &item))) continue;
        PWSTR p = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
            paths.emplace_back(p);
            CoTaskMemFree(p);
        }
    }
    return paths;
}

void AppendQuoted(std::wstring& cmd, const std::wstring& arg) {
    // Paths can't contain quotes, but a trailing backslash before the closing quote must be doubled.
    cmd += L" \"";
    cmd += arg;
    if (!arg.empty() && arg.back() == L'\\') cmd += L'\\';
    cmd += L'"';
}

HRESULT LaunchConverter(int target, const std::vector<std::wstring>& files) {
    std::wstring exe = ModuleDir() + L"\\Conveer.exe";
    std::wstring cmd;
    AppendQuoted(cmd, exe);
    cmd += L" --to ";
    cmd += conveer::kFormats[target].id;

    size_t total = cmd.size();
    for (auto& f : files) total += f.size() + 3;

    if (total < 30000) {
        for (auto& f : files) AppendQuoted(cmd, f);
    } else {
        // Too many files for one command line: hand them over in a UTF-16 list file.
        wchar_t tempDir[MAX_PATH], listPath[MAX_PATH];
        if (!GetTempPathW(MAX_PATH, tempDir) || !GetTempFileNameW(tempDir, L"cvr", 0, listPath))
            return HRESULT_FROM_WIN32(GetLastError());
        HANDLE h = CreateFileW(listPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (h == INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());
        std::wstring body;
        for (auto& f : files) { body += f; body += L'\n'; }
        DWORD written = 0;
        WriteFile(h, body.data(), static_cast<DWORD>(body.size() * sizeof(wchar_t)), &written, nullptr);
        CloseHandle(h);
        cmd += L" --list";
        AppendQuoted(cmd, listPath);
    }

    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return HRESULT_FROM_WIN32(GetLastError());
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return S_OK;
}

// Defaults shared by the root and sub commands.
template <typename Derived>
class CommandBase : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IExplorerCommand> {
public:
    IFACEMETHODIMP GetIcon(IShellItemArray*, PWSTR* icon) override { *icon = nullptr; return E_NOTIMPL; }
    IFACEMETHODIMP GetToolTip(IShellItemArray*, PWSTR* tip) override { *tip = nullptr; return E_NOTIMPL; }
    IFACEMETHODIMP GetCanonicalName(GUID* guid) override { *guid = GUID_NULL; return S_OK; }
    IFACEMETHODIMP GetState(IShellItemArray*, BOOL, EXPCMDSTATE* state) override { *state = ECS_ENABLED; return S_OK; }
    IFACEMETHODIMP Invoke(IShellItemArray*, IBindCtx*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetFlags(EXPCMDFLAGS* flags) override { *flags = ECF_DEFAULT; return S_OK; }
    IFACEMETHODIMP EnumSubCommands(IEnumExplorerCommand** e) override { *e = nullptr; return E_NOTIMPL; }
};

class ConvertToCommand final : public CommandBase<ConvertToCommand> {
public:
    explicit ConvertToCommand(int target) : m_target(target) {}

    IFACEMETHODIMP GetTitle(IShellItemArray*, PWSTR* name) override {
        return SHStrDupW(conveer::kFormats[m_target].label, name);
    }

    IFACEMETHODIMP Invoke(IShellItemArray* items, IBindCtx*) override {
        std::vector<std::wstring> files;
        for (auto& p : GetPaths(items)) {
            int src = conveer::FormatFromPath(p);
            if (conveer::CanConvert(src, m_target)) files.push_back(std::move(p));
        }
        if (files.empty()) return S_OK;
        return LaunchConverter(m_target, files);
    }

private:
    int m_target;
};

class SubCommandEnum final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IEnumExplorerCommand> {
public:
    explicit SubCommandEnum(std::vector<ComPtr<IExplorerCommand>> cmds) : m_cmds(std::move(cmds)) {}

    IFACEMETHODIMP Next(ULONG count, IExplorerCommand** out, ULONG* fetched) override {
        ULONG n = 0;
        while (n < count && m_pos < m_cmds.size()) {
            m_cmds[m_pos++].CopyTo(&out[n]);
            ++n;
        }
        if (fetched) *fetched = n;
        return n == count ? S_OK : S_FALSE;
    }
    IFACEMETHODIMP Skip(ULONG count) override {
        m_pos = (m_pos + count > m_cmds.size()) ? m_cmds.size() : m_pos + count;
        return m_pos < m_cmds.size() ? S_OK : S_FALSE;
    }
    IFACEMETHODIMP Reset() override { m_pos = 0; return S_OK; }
    IFACEMETHODIMP Clone(IEnumExplorerCommand** out) override { *out = nullptr; return E_NOTIMPL; }

private:
    std::vector<ComPtr<IExplorerCommand>> m_cmds;
    size_t m_pos = 0;
};

} // namespace

// Must match the Clsid in package/AppxManifest.xml.
class __declspec(uuid("8AA13BFC-6F5B-491B-87D3-0283B345F5C8")) RootCommand final
    : public CommandBase<RootCommand> {
public:
    IFACEMETHODIMP GetTitle(IShellItemArray*, PWSTR* name) override {
        return SHStrDupW(L"Convert to", name);
    }

    IFACEMETHODIMP GetIcon(IShellItemArray*, PWSTR* icon) override {
        std::wstring path = ModuleDir() + L"\\Conveer.exe,0";
        return SHStrDupW(path.c_str(), icon);
    }

    // EnumSubCommands doesn't receive the selection, so remember what GetState saw.
    // Offers each target that every selected (supported) file can be converted to,
    // or already is. E.g. images + videos together only offer GIF.
    IFACEMETHODIMP GetState(IShellItemArray* items, BOOL, EXPCMDSTATE* state) override {
        bool present[conveer::kFormatCount] = {};
        int officeState = -1;   // documents need LibreOffice; look it up only if one is selected
        for (auto& p : GetPaths(items)) {
            int f = conveer::FormatFromPath(p);
            if (f < 0) continue;
            if (conveer::IsOffice(f)) {
                if (officeState < 0) officeState = conveer::FindLibreOffice().empty() ? 0 : 1;
                if (officeState == 0) continue;   // treated like an unsupported file
            }
            present[f] = true;
        }
        m_targets.clear();
        for (int t = 0; t < conveer::kFormatCount; ++t) {
            bool ok = true, someoneConverts = false;
            for (int s = 0; s < conveer::kFormatCount && ok; ++s) {
                if (!present[s] || s == t) continue;
                if (conveer::CanConvert(s, t)) someoneConverts = true;
                else ok = false;
            }
            if (ok && someoneConverts) m_targets.push_back(t);
        }
        *state = m_targets.empty() ? ECS_HIDDEN : ECS_ENABLED;
        return S_OK;
    }

    IFACEMETHODIMP GetFlags(EXPCMDFLAGS* flags) override {
        *flags = ECF_HASSUBCOMMANDS;
        return S_OK;
    }

    IFACEMETHODIMP EnumSubCommands(IEnumExplorerCommand** out) override {
        *out = nullptr;
        std::vector<ComPtr<IExplorerCommand>> cmds;
        for (int i : m_targets) {
            auto cmd = Make<ConvertToCommand>(i);
            if (!cmd) return E_OUTOFMEMORY;
            cmds.push_back(cmd);
        }
        auto e = Make<SubCommandEnum>(std::move(cmds));
        if (!e) return E_OUTOFMEMORY;
        return e.CopyTo(out);
    }

private:
    std::vector<int> m_targets;
};

CoCreatableClass(RootCommand)

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** ppv) {
    return Module<InProc>::GetModule().GetClassObject(clsid, iid, ppv);
}

STDAPI DllCanUnloadNow() {
    return Module<InProc>::GetModule().GetObjectCount() == 0 ? S_OK : S_FALSE;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
