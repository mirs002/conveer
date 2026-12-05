FengoConvert
============

Adds "Convert to" to the Windows 11 right-click menu for images
(PNG, JPG, WEBP, AVIF, GIF, BMP, TIFF, ICO).

INSTALL
  1. Extract this whole folder somewhere (don't run it from inside the zip).
  2. Double-click Install.cmd.
     - If FFmpeg isn't installed, it offers to install it with winget.
     - Windows asks for admin permission once, to trust the
       FengoConvert package certificate.
  3. Right-click an image -> Convert to -> pick a format.

  If Windows shows "Windows protected your PC", click "More info" -> "Run anyway".
  If the menu entry doesn't appear right away, sign out and back in.

UNINSTALL
  Double-click Uninstall.cmd.

Files are installed to %LOCALAPPDATA%\Programs\FengoConvert.
Source code: https://github.com/mirs002/fengoconvert
