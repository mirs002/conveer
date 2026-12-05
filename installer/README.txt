Conveer
============

Adds "Convert to" to the Windows 11 right-click menu for images
(PNG, JPG, WEBP, AVIF, GIF, BMP, TIFF, ICO), videos
(MP4, MKV, WEBM, MOV, AVI, and from WMV, FLV, MPG, MTS, 3GP) and audio
(MP3, M4A, AAC, WAV, FLAC, OGG, OPUS, and from WMA, AIFF).
Videos can also be turned into audio (e.g. MP4 -> MP3).

With LibreOffice installed (optional, free) it also converts documents
(DOCX, DOC, ODT, RTF, TXT, HTML -> PDF and each other), spreadsheets
(XLSX, XLS, ODS, CSV -> PDF and each other) and PDF -> DOCX.

INSTALL
  1. Extract this whole folder somewhere (don't run it from inside the zip).
  2. Double-click Install.cmd.
     - If FFmpeg isn't installed, it offers to install it with winget.
     - It offers to install LibreOffice for document support (optional).
     - Windows asks for admin permission once, to trust the
       Conveer package certificate.
  3. Right-click a supported file -> Convert to -> pick a format.

  If Windows shows "Windows protected your PC", click "More info" -> "Run anyway".
  If the menu entry doesn't appear right away, sign out and back in.

UNINSTALL
  Double-click Uninstall.cmd.

Files are installed to %LOCALAPPDATA%\Programs\Conveer.
Source code: https://github.com/mirs002/conveer
