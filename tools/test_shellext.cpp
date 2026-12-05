// Drives ConveerShellExt.dll the way Explorer does: GetState -> GetTitle -> EnumSubCommands,
// then optionally invokes one subcommand.
//   test_shellext.exe <dll> <file> [subcommand-label-to-invoke]
#include <windows.h>
#include <shobjidl_core.h>
#include <shlobj.h>
#include <cstdio>
#include <string>

static const CLSID kClsid = { 0x8AA13BFC, 0x6F5B, 0x491B, { 0x87, 0xD3, 0x02, 0x83, 0xB3, 0x45, 0xF5, 0xC8 } };

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { wprintf(L"usage: test_shellext <dll> <file> [invoke-label]\n"); return 2; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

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

    IShellItem* item = nullptr;
    hr = SHCreateItemFromParsingName(argv[2], nullptr, IID_PPV_ARGS(&item));
    if (FAILED(hr)) { wprintf(L"SHCreateItemFromParsingName 0x%08lx\n", hr); return 1; }
    IShellItemArray* items = nullptr;
    SHCreateShellItemArrayFromShellItem(item, IID_PPV_ARGS(&items));
    item->Release();

    EXPCMDSTATE state = 0; EXPCMDFLAGS flags = 0; PWSTR s = nullptr;
    root->GetState(items, TRUE, &state);
    root->GetFlags(&flags);
    root->GetTitle(items, &s);
    wprintf(L"root: \"%s\" state=%s hasSubcommands=%d\n", s, state == ECS_HIDDEN ? L"hidden" : L"enabled",
            (flags & ECF_HASSUBCOMMANDS) != 0);
    CoTaskMemFree(s);
    if (SUCCEEDED(root->GetIcon(items, &s))) { wprintf(L"icon: %s\n", s); CoTaskMemFree(s); }
    if (state == ECS_HIDDEN) return 0;

    IEnumExplorerCommand* e = nullptr;
    root->EnumSubCommands(&e);
    IExplorerCommand* sub = nullptr; ULONG got = 0;
    while (e->Next(1, &sub, &got) == S_OK && got == 1) {
        sub->GetTitle(items, &s);
        wprintf(L"  > %s\n", s);
        if (argc > 3 && _wcsicmp(s, argv[3]) == 0) {
            hr = sub->Invoke(items, nullptr);
            wprintf(L"    invoked: 0x%08lx\n", hr);
        }
        CoTaskMemFree(s);
        sub->Release();
    }
    e->Release(); items->Release(); root->Release(); factory->Release();
    return 0;
}
