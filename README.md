# FengoConvert

Convert images straight from the Windows 11 right-click menu.

Right-click a `.png` → **Convert to ▸** → **WEBP**, and `photo.webp` appears next to the original.
The entry lives in the new Windows 11 menu itself, not behind "Show more options".

```
photo.png  (right-click)
├── Open
├── Open with              ▸
├── Convert to             ▸  ── JPG
│                             ── WEBP
│                             ── AVIF
│                             ── GIF
│                             ── BMP
│                             ── TIFF
│                             ── ICO
└── ...
```

## Features

- **Formats:** PNG, JPG (`.jpg` `.jpeg` `.jfif`), WEBP, AVIF, GIF, BMP, TIFF (`.tif` `.tiff`), ICO. Any of them converts to any other.
- The submenu leaves out the file's own format: a PNG offers everything except PNG.
- **Multiple files:** select several images and convert them all at once (up to 4 in parallel).
- **Never overwrites:** if `photo.webp` already exists you get `photo (1).webp`.
- **No windows popping up:** conversion runs silently in the background. A message box appears only if something fails.
- **Animation kept** where the target supports it (GIF ↔ WEBP). Other targets take the first frame.
- **Transparency kept** in PNG, WEBP, GIF, TIFF, BMP and ICO. JPG and AVIF can't store it here, so transparent areas are filled with white.
- ICO output is scaled down to fit 256×256, the largest size the format allows.

## Requirements

- Windows 11 (the top-level menu entry is a Windows 11 feature)
- [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) with the **Desktop development with C++** workload and the **Windows 11 SDK**
- [FFmpeg](https://www.gyan.dev/ffmpeg/builds/), which does the actual conversion
- Python 3, only if you want to regenerate the icons

The quickest way to install the tools is with winget:

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools --override "--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.26100 --includeRecommended"
```

```powershell
winget install --id Gyan.FFmpeg
```

## Getting the context menu entry

1. **Clone and build**

   ```powershell
   git clone https://github.com/mirs002/fengoconvert.git
   cd fengoconvert
   .\build.ps1
   ```

   This produces `build\FengoConvert.exe` and `build\FengoShellExt.dll`.

2. **Install**

   ```powershell
   .\install.ps1 -RestartExplorer
   ```

   The script:
   - copies the program, the menu extension and `ffmpeg.exe` to `%LOCALAPPDATA%\Programs\FengoConvert`
   - creates a self-signed certificate called `CN=FengoConvert Dev` (first run only) and trusts it on this PC. **You'll see one admin (UAC) prompt for this.**
   - builds and signs a small package and registers it with Windows
   - restarts Explorer so the menu picks it up

   If PowerShell refuses to run the script, allow local scripts for your account once:

   ```powershell
   Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
   ```

3. **Use it:** right-click any supported image → **Convert to** → pick a format.

### Menu entry not showing?

- Make sure you right-clicked a supported file type (see Features).
- Explorer caches the menu. Sign out and back in, or run `.\install.ps1 -RestartExplorer` again.
- Check the package is registered: `Get-AppxPackage FengoConvert` should show `Status : Ok`.

### Updating

Pull the latest code, then run `.\build.ps1` and `.\install.ps1 -RestartExplorer` again. The install script removes the old version first.

### Uninstalling

```powershell
.\uninstall.ps1 -RemoveCertificate
```

This removes the package, the install folder, and (with `-RemoveCertificate`) the signing certificate. It restarts Explorer.

## Why the certificate and package?

Windows 11 only puts entries from **packaged apps** in the new top-level context menu. Plain registry entries (the classic method) end up hidden under "Show more options".

FengoConvert uses a *sparse package*: a tiny signed package that holds only a manifest. It tells Windows "the menu handler lives in this normal folder". Windows only accepts signed packages, so the install script signs it with a certificate made on your own PC and trusts that certificate locally. The certificate is only used to sign this package.

## How it works

| File | Role |
|---|---|
| [`src/shell/FengoShellExt.cpp`](src/shell/FengoShellExt.cpp) | COM `IExplorerCommand` handler that Explorer loads. It draws "Convert to" and its submenu and launches the converter. |
| [`src/app/FengoConvert.cpp`](src/app/FengoConvert.cpp) | Windowless converter: runs FFmpeg once per file with the right encoder settings. |
| [`src/shared/Formats.h`](src/shared/Formats.h) | The format table shared by both. |
| [`package/AppxManifest.xml`](package/AppxManifest.xml) | Sparse package manifest: registers the handler for each file extension. |
| [`build.ps1`](build.ps1) / [`install.ps1`](install.ps1) / [`uninstall.ps1`](uninstall.ps1) | Build, package + sign + register, remove. |
| [`tools/make_icons.py`](tools/make_icons.py) | Generates the icon and package logos. |
| [`tools/test_shellext.cpp`](tools/test_shellext.cpp) | Test harness that loads the menu DLL the way Explorer does. |

The converter can also be used from the command line:

```powershell
& "$env:LOCALAPPDATA\Programs\FengoConvert\FengoConvert.exe" --to webp "C:\path\photo.png" "C:\path\other.jpg"
```

## Adding a format

1. Add a row to `kFormats` in [`src/shared/Formats.h`](src/shared/Formats.h).
2. If FFmpeg's defaults aren't right for it, add encoder arguments in `EncoderArgs` in [`src/app/FengoConvert.cpp`](src/app/FengoConvert.cpp).
3. Add an `ItemType` line for each new input extension in [`package/AppxManifest.xml`](package/AppxManifest.xml).
4. Run `.\build.ps1` and `.\install.ps1 -RestartExplorer`.

## Testing the menu handler without Explorer

```powershell
.\build.ps1
# build the harness (from a "Developer PowerShell for VS 2022")
cl /nologo /EHsc /DUNICODE /D_UNICODE tools\test_shellext.cpp /Fe:build\test_shellext.exe /Fo:build\obj\ ole32.lib shell32.lib
.\build\test_shellext.exe "$env:LOCALAPPDATA\Programs\FengoConvert\FengoShellExt.dll" C:\path\photo.png WEBP
```

It prints the menu title, the submenu entries, and invokes the one you name.
