<p align="center"><img src="assets/logo.png" alt="Conveer logo" width="128"></p>

# Conveer

Convert images, videos and audio straight from the Windows 11 right-click menu.

Right-click a `.png` → **Convert to ▸** → **WEBP**, and `photo.webp` appears next to the original.
Right-click a `.mkv` → **Convert to ▸** → **MP4**, and `clip.mp4` appears next to it.
Right-click a `.mp4` → **Convert to ▸** → **MP3**, and you get its soundtrack as `clip.mp3`.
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

### Formats

| | Converts from | Converts to |
|---|---|---|
| **Images** | PNG, JPG (`.jpg` `.jpeg` `.jfif`), WEBP, AVIF, GIF, BMP, TIFF (`.tif` `.tiff`), ICO | any other image format |
| **Videos** | MP4 (`.mp4` `.m4v`), MKV, WEBM, MOV, AVI, plus WMV, FLV, MPG (`.mpg` `.mpeg`), MTS (`.mts` `.m2ts`), 3GP | MP4, MKV, WEBM, MOV, AVI, an animated GIF, or any audio format (extracts the sound) |
| **Audio** | MP3, M4A, AAC, WAV, FLAC, OGG (`.ogg` `.oga`), OPUS, plus WMA, AIFF (`.aif` `.aiff`) | MP3, M4A, AAC, WAV, FLAC, OGG, OPUS |
| **Animated GIF** | GIF | MP4 or WEBM, as well as the image formats |

The submenu only lists what makes sense for the whole selection: a PNG offers every image format except PNG, images *and* videos together offer just GIF, and videos *and* audio together offer the audio formats.

### General

- **Multiple files:** select several files and convert them all at once (images and audio run up to 4 in parallel).
- **Never overwrites:** if `photo.webp` already exists you get `photo (1).webp`.
- **Quiet:** image conversions run in the background with no window. A message box appears only if something fails.
- **Progress window with Cancel** for video and audio, the same style as Explorer's copy dialog. It also appears for image batches of more than 10 files.

### Images

- **Animation kept** where the target supports it (GIF ↔ WEBP). Other targets take the first frame.
- **Transparency kept** in PNG, WEBP, GIF, TIFF, BMP and ICO. JPG and AVIF can't store it here, so transparent areas are filled with white.
- ICO output is scaled down to fit 256×256, the largest size the format allows.

### Videos

- **Fast when possible:** if the new container supports the existing video/audio codecs, the streams are copied instead of re-encoded, so changing an H.264 MKV to MP4 takes seconds and loses no quality. Streams that don't fit are re-encoded; if copying fails, Conveer re-encodes the whole file automatically.
- **Re-encoding uses** H.264 + AAC for MP4/MOV/MKV, VP9 + Opus for WEBM, and Xvid + MP3 for AVI.
- Keeps the first video track and all audio tracks. Subtitles and chapters are not copied.
- **Video → GIF** makes a 15 fps animated GIF, at most 480 px wide. Long videos make big GIFs.

### Audio

- **Encoders:** MP3 is VBR at about 190 kbps (LAME `-q:a 2`), M4A/AAC are 192 kbps AAC, OGG is Vorbis quality 5, OPUS is 128 kbps, WAV is 16-bit PCM, FLAC is lossless.
- **No needless re-encoding:** if the audio is already in the target codec (e.g. an AAC track going into M4A), it's copied as-is.
- **Tags kept** (title, artist, album...) in every format.
- **Album art kept** when converting to MP3, M4A or FLAC.
- **From a video**, the first audio track is extracted. Videos without sound give a clear "no audio track" message.
- Lossy → lossless (e.g. MP3 → FLAC) works but can't restore lost quality; it only makes the file bigger.

## Getting the context menu entry

You need **Windows 11**. Nothing else has to be installed first.

1. Download `Conveer-<version>.zip` from the [latest release](https://github.com/mirs002/conveer/releases/latest).
2. Extract the whole zip somewhere (don't run it from inside the zip).
3. Double-click **`Install.cmd`**.
   - If FFmpeg (the engine that does the conversion) isn't installed, it offers to install it with winget. Press Enter to accept.
   - Windows asks for admin permission **once**, to trust the Conveer package certificate.
   - Explorer restarts so the new entry shows up.
4. Right-click any supported image, video or audio file → **Convert to** → pick a format.

If Windows shows *"Windows protected your PC"* when you open `Install.cmd`, click **More info → Run anyway**.

The program is installed to `%LOCALAPPDATA%\Programs\Conveer`. You can delete the extracted folder afterwards.

### Menu entry not showing?

- Make sure you right-clicked a supported file type (see Features).
- Explorer caches the menu. Sign out and back in, or run `Install.cmd` again.
- Check the package is registered: `Get-AppxPackage Conveer` in PowerShell should show `Status : Ok`.

### Updating

Download the new release and run its `Install.cmd`. It replaces the old version.

### Uninstalling

Double-click **`Uninstall.cmd`** in the release folder. It removes the menu entry, the program folder and the certificate (one admin prompt). FFmpeg is left installed. Remove it with `winget uninstall Gyan.FFmpeg` if you don't need it.

## Why the certificate and package?

Windows 11 only puts entries from **packaged apps** in the new top-level context menu. Plain registry entries (the classic method) end up hidden under "Show more options".

Conveer uses a *sparse package*: a tiny signed package that holds only a manifest. It tells Windows "the menu handler lives in this normal folder". Windows only installs signed packages, and this one is self-signed, so the installer adds its certificate (`Conveer.cer`, public part only) to your PC's *Trusted People* store. That lets Windows install packages signed with it; it isn't used for anything else, and `Uninstall.cmd` removes it.

## Building from source

### Requirements

- [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) with the **Desktop development with C++** workload and the **Windows 11 SDK**
- [FFmpeg](https://www.gyan.dev/ffmpeg/builds/)

With winget:

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools --override "--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.26100 --includeRecommended"
```

```powershell
winget install --id Gyan.FFmpeg
```

### Build and install

```powershell
git clone https://github.com/mirs002/conveer.git
cd conveer
.\install.ps1
```

`install.ps1` runs `package.ps1`, which builds everything, signs the package and stages an install folder in `build\dist\Conveer`. It then runs that folder's `setup.ps1`, the same installer that ships in the release zip.

The first run creates a self-signed certificate `CN=Conveer Dev` in your user certificate store and uses it to sign the package. Its private key never leaves your PC.

If PowerShell refuses to run the scripts, allow local scripts for your account once:

```powershell
Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
```

To remove a developer install, run `.\uninstall.ps1` (add `-RemoveCertificate` to delete the signing certificate too).

### Making a release

```powershell
.\package.ps1 -Zip -Version 1.1.0
```

This bumps the version in `package\AppxManifest.xml`, builds, signs, and writes `build\dist\Conveer-1.1.0.zip`. Commit the version change, then publish the zip:

```powershell
gh release create v1.1.0 build\dist\Conveer-1.1.0.zip --title "Conveer 1.1.0" --generate-notes
```

Sign every release with the **same certificate**, so people who installed an earlier version don't get a second trust prompt. It lives in `Cert:\CurrentUser\My` on the machine that made the first release. To move it, export it with its private key: `certmgr.msc` → Personal → Certificates → *Conveer Dev* → All Tasks → Export.

## How it works

| File | Role |
|---|---|
| [`src/shell/ConveerShellExt.cpp`](src/shell/ConveerShellExt.cpp) | COM `IExplorerCommand` handler that Explorer loads. It draws "Convert to" and its submenu and launches the converter. |
| [`src/app/Conveer.cpp`](src/app/Conveer.cpp) | Converter: runs FFmpeg once per file (stream copy or re-encode for video), with a progress window for long jobs. |
| [`src/shared/Formats.h`](src/shared/Formats.h) | The format table shared by both. |
| [`package/AppxManifest.xml`](package/AppxManifest.xml) | Sparse package manifest: registers the handler for each file extension. |
| [`installer/`](installer) | What ships in the release zip next to the binaries: `setup.ps1` (install/uninstall), `Install.cmd`, `Uninstall.cmd`, `README.txt`. |
| [`build.ps1`](build.ps1) | Compiles the DLL and exe. |
| [`package.ps1`](package.ps1) | Build + sign the package + stage `build\dist\Conveer` (and the zip with `-Zip`). |
| [`install.ps1`](install.ps1) / [`uninstall.ps1`](uninstall.ps1) | Developer install (package + run `setup.ps1`) and removal. |
| [`tools/make_icons.ps1`](tools/make_icons.ps1) | Generates the app icon and package logos from [`assets/logo.png`](assets/logo.png). Run it after changing the logo. |
| [`tools/test_shellext.cpp`](tools/test_shellext.cpp) | Test harness that loads the menu DLL the way Explorer does. |

The converter can also be used from the command line:

```powershell
& "$env:LOCALAPPDATA\Programs\Conveer\Conveer.exe" --to webp "C:\path\photo.png" "C:\path\other.jpg"
```

## Adding a format

1. Add a row to `kFormats` in [`src/shared/Formats.h`](src/shared/Formats.h).
2. If FFmpeg's defaults aren't right for it, add encoder settings in `ImageArgs` or `VideoArgs` in [`src/app/Conveer.cpp`](src/app/Conveer.cpp).
3. Add an `ItemType` line for each new input extension in [`package/AppxManifest.xml`](package/AppxManifest.xml).
4. Run `.\install.ps1`.

## Testing the menu handler without Explorer

```powershell
.\build.ps1
# build the harness (from a "Developer PowerShell for VS 2022")
cl /nologo /EHsc /DUNICODE /D_UNICODE tools\test_shellext.cpp /Fe:build\test_shellext.exe /Fo:build\obj\ ole32.lib shell32.lib
.\build\test_shellext.exe "$env:LOCALAPPDATA\Programs\Conveer\ConveerShellExt.dll" --invoke WEBP C:\path\photo.png
```

It prints whether the menu shows and its submenu for that selection (pass several files to test a mixed selection), and invokes the entry named by `--invoke`.
