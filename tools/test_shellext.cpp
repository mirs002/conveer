// Drives ConveerShellExt.dll the way Explorer does: GetState -> GetTitle -> EnumSubCommands,
// then optionally invokes one subcommand.
//   test_shellext.exe <dll> [--invoke LABEL] <file> [file ...]
#include <windows.h>
#include <shobjidl_core.h>
#include <shlobj.h>
#include <cstdio>
#include <string>
#include <vector>

static const CLSID kClsid = { 0x8AA13BFC, 0x6F5B, 0x491B, { 0x87, 0xD3, 0x02, 0x83, 0xB3, 0x45, 0xF5, 0xC8 } };

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { wprintf(L"usage: test_shellext <dll> [--invoke LABEL] <file> [file ...]\n"); return 2; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    const wchar_t* invoke = nullptr;
    std::vector<PCIDLIST_ABSOLUTE> pidls;
    for (int i = 2; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--invoke") == 0 && i + 1 < argc) { invoke = argv[++i]; continue; }
        PIDLIST_ABSOLUTE pidl = nullptr;
        HRESULT hr = SHParseDisplayName(argv[i], nullptr, &pidl, 0, nullptr);
        if (FAILED(hr)) { wprintf(L"cannot open %s (0x%08lx)\n", argv[i], hr); return 1; }
        pidls.push_back(pidl);
    }
    IShellItemArray* items = nullptr;
    SHCreateShellItemArrayFromIDLists(static_cast<UINT>(pidls.size()),
                                      pidls.data(), &items);

    HMODULE dll = LoadLibraryW(argv[1]);
    if (!dll) { wprintf(L"LoadLibrary failed %lu\n", GetLastError()); return 1; }
    auto getClassObject = reinterpret_cast<HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**)>(
        GetProcAddress(dll, "DllGetClassObject"));
    IClassFactory* factory = nullptr;
    HRESULT hr = getClassObject(kClsid, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) { wprintf(L"DllGetClassObject 0x%08lx\n", hr); return 1; }
    IExplorerCommand* root = nullptr;
    hr = factory->CreateInstance(nullptr, IID_PPV_ARGS(&root));
    if (FAILED(hr)) { wprintf(L"CreateInstance 0x%08lx\n", hr); return 1; }

    EXPCMDSTATE state = 0; EXPCMDFLAGS flags = 0; PWSTR s = nullptr;
    root->GetState(items, TRUE, &state);
    root->GetFlags(&flags);
    root->GetTitle(items, &s);
    wprintf(L"root: \"%s\" state=%s\n", s, state == ECS_HIDDEN ? L"hidden" : L"enabled");
    CoTaskMemFree(s);
    if (state == ECS_HIDDEN) return 0;

    IEnumExplorerCommand* e = nullptr;
    root->EnumSubCommands(&e);
    IExplorerCommand* sub = nullptr; ULONG got = 0;
    std::wstring titles;
    while (e->Next(1, &sub, &got) == S_OK && got == 1) {
        sub->GetTitle(items, &s);
        titles += L" "; titles += s;
        if (invoke && _wcsicmp(s, invoke) == 0) {
            hr = sub->Invoke(items, nullptr);
            titles += L"(invoked 0x" + std::to_wstring(hr) + L")";
        }
        CoTaskMemFree(s);
        sub->Release();
    }
    wprintf(L"  submenu:%s\n", titles.c_str());
    e->Release(); items->Release(); root->Release(); factory->Release();
    for (auto p : pidls) CoTaskMemFree(const_cast<LPITEMIDLIST>(p));
    return 0;
}
