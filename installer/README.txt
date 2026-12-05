Conveer
============

Adds "Convert to" to the Windows 11 right-click menu for images
(PNG, JPG, WEBP, AVIF, GIF, BMP, TIFF, ICO) and videos
(MP4, MKV, WEBM, MOV, AVI, and from WMV, FLV, MPG, MTS, 3GP).

INSTALL
  1. Extract this whole folder somewhere (don't run it from inside the zip).
  2. Double-click Install.cmd.
     - If FFmpeg isn't installed, it offers to install it with winget.
     - Windows asks for admin permission once, to trust the
       Conveer package certificate.
  3. Right-click an image or video -> Convert to -> pick a format.

  If Windows shows "Windows protected your PC", click "More info" -> "Run anyway".
  If the menu entry doesn't appear right away, sign out and back in.

UNINSTALL
  Double-click Uninstall.cmd.

Files are installed to %LOCALAPPDATA%\Programs\Conveer.
Source code: https://github.com/mirs002/conveer
