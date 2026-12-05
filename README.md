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

## Getting the context menu entry

You need **Windows 11**. Nothing else has to be installed first.

1. Download `FengoConvert-<version>.zip` from the [latest release](https://github.com/mirs002/fengoconvert/releases/latest).
2. Extract the whole zip somewhere (don't run it from inside the zip).
3. Double-click **`Install.cmd`**.
   - If FFmpeg (the engine that does the conversion) isn't installed, it offers to install it with winget. Press Enter to accept.
   - Windows asks for admin permission **once**, to trust the FengoConvert package certificate.
   - Explorer restarts so the new entry shows up.
4. Right-click any supported image → **Convert to** → pick a format.

If Windows shows *"Windows protected your PC"* when you open `Install.cmd`, click **More info → Run anyway**.

The program is installed to `%LOCALAPPDATA%\Programs\FengoConvert`. You can delete the extracted folder afterwards.

### Menu entry not showing?

- Make sure you right-clicked a supported file type (see Features).
- Explorer caches the menu. Sign out and back in, or run `Install.cmd` again.
- Check the package is registered: `Get-AppxPackage FengoConvert` in PowerShell should show `Status : Ok`.

### Updating

Download the new release and run its `Install.cmd`. It replaces the old version.

### Uninstalling

Double-click **`Uninstall.cmd`** in the release folder. It removes the menu entry, the program folder and the certificate (one admin prompt). FFmpeg is left installed. Remove it with `winget uninstall Gyan.FFmpeg` if you don't need it.

## Why the certificate and package?

Windows 11 only puts entries from **packaged apps** in the new top-level context menu. Plain registry entries (the classic method) end up hidden under "Show more options".

FengoConvert uses a *sparse package*: a tiny signed package that holds only a manifest. It tells Windows "the menu handler lives in this normal folder". Windows only installs signed packages, and this one is self-signed, so the installer adds its certificate (`FengoConvert.cer`, public part only) to your PC's *Trusted People* store. That lets Windows install packages signed with it; it isn't used for anything else, and `Uninstall.cmd` removes it.

## Building from source

### Requirements

- [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) with the **Desktop development with C++** workload and the **Windows 11 SDK**
- [FFmpeg](https://www.gyan.dev/ffmpeg/builds/)
- Python 3, only if you want to regenerate the icons

With winget:

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools --override "--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.26100 --includeRecommended"
```

```powershell
winget install --id Gyan.FFmpeg
```

### Build and install

```powershell
git clone https://github.com/mirs002/fengoconvert.git
cd fengoconvert
.\install.ps1
```

`install.ps1` runs `package.ps1`, which builds everything, signs the package and stages an install folder in `build\dist\FengoConvert`. It then runs that folder's `setup.ps1`, the same installer that ships in the release zip.

The first run creates a self-signed certificate `CN=FengoConvert Dev` in your user certificate store and uses it to sign the package. Its private key never leaves your PC.

If PowerShell refuses to run the scripts, allow local scripts for your account once:

```powershell
Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
```

To remove a developer install, run `.\uninstall.ps1` (add `-RemoveCertificate` to delete the signing certificate too).

### Making a release

```powershell
.\package.ps1 -Zip -Version 1.1.0
```

This bumps the version in `package\AppxManifest.xml`, builds, signs, and writes `build\dist\FengoConvert-1.1.0.zip`. Commit the version change, then publish the zip:

```powershell
gh release create v1.1.0 build\dist\FengoConvert-1.1.0.zip --title "FengoConvert 1.1.0" --generate-notes
```

Sign every release with the **same certificate**, so people who installed an earlier version don't get a second trust prompt. It lives in `Cert:\CurrentUser\My` on the machine that made the first release. To move it, export it with its private key: `certmgr.msc` → Personal → Certificates → *FengoConvert Dev* → All Tasks → Export.

## How it works

| File | Role |
|---|---|
| [`src/shell/FengoShellExt.cpp`](src/shell/FengoShellExt.cpp) | COM `IExplorerCommand` handler that Explorer loads. It draws "Convert to" and its submenu and launches the converter. |
| [`src/app/FengoConvert.cpp`](src/app/FengoConvert.cpp) | Windowless converter: runs FFmpeg once per file with the right encoder settings. |
| [`src/shared/Formats.h`](src/shared/Formats.h) | The format table shared by both. |
| [`package/AppxManifest.xml`](package/AppxManifest.xml) | Sparse package manifest: registers the handler for each file extension. |
| [`installer/`](installer) | What ships in the release zip next to the binaries: `setup.ps1` (install/uninstall), `Install.cmd`, `Uninstall.cmd`, `README.txt`. |
| [`build.ps1`](build.ps1) | Compiles the DLL and exe. |
| [`package.ps1`](package.ps1) | Build + sign the package + stage `build\dist\FengoConvert` (and the zip with `-Zip`). |
| [`install.ps1`](install.ps1) / [`uninstall.ps1`](uninstall.ps1) | Developer install (package + run `setup.ps1`) and removal. |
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
4. Run `.\install.ps1`.

## Testing the menu handler without Explorer

```powershell
.\build.ps1
# build the harness (from a "Developer PowerShell for VS 2022")
cl /nologo /EHsc /DUNICODE /D_UNICODE tools\test_shellext.cpp /Fe:build\test_shellext.exe /Fo:build\obj\ ole32.lib shell32.lib
.\build\test_shellext.exe "$env:LOCALAPPDATA\Programs\FengoConvert\FengoShellExt.dll" C:\path\photo.png WEBP
```

It prints the menu title, the submenu entries, and invokes the one you name.
