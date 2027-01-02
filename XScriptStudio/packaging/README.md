# Packaging XScript Studio

The version number comes from `src/Version.h`.

Publisher/author: Cycrow. Licence: MIT (`LICENSE`), shown by the Windows installer and installed with the program.

## Windows installer (NSIS)
1. Build the **Release x64** configuration in Visual Studio (the post-build step runs `windeployqt` and copies `config`, `xml`, `data`, `include` and `locale`). Put anything else you want shipped in the same folder (`XScriptCompiler.exe`, `tools\spktool.exe`, ...).
2. Install NSIS 3.x, then run `packaging\windows\build-installer.bat [folder-with-XScriptStudio.exe]`
   (or `makensis /DVERSION=1.0 /DSRCDIR=<folder> XScriptStudio.nsi`).
3. Result: `XScriptStudio-<version>-setup.exe`. It installs to `Program Files\XScript Studio`, adds Start menu (and optional desktop) shortcuts, opens `.xsproj` files with Studio, registers in Apps & features, runs the Visual C++ runtime installer if `windeployqt` left one, and upgrades in place. `/S` installs silently; the uninstaller is `uninstall.exe /S`.

## Linux
Configure Studio on its own (`cmake -S XScriptStudio -B build-studio -DCMAKE_BUILD_TYPE=Release`), build, then:

* **.deb / .tar.gz**: `cd build-studio && cpack` (`-G RPM` for an rpm, needs rpmbuild). Packages install to `/opt/xscript-studio` and link `xscript-studio`, the menu entry, the icon and the `.xsproj` file type (`integration/integration.sh`; run it yourself with `install` or `remove`, add `--user` for a per-user install, when unpacking the tar.gz).
* **AppImage**: `packaging/linux/make-appimage.sh build-studio` (needs `linuxdeploy` and its Qt plugin, and `qmake6`).
* **Plain install**: `cmake --install build-studio --prefix /opt/xscript-studio`. Studio finds its `config`, `xml`, `data`, `include` and `locale` folders next to the program, so install it as one folder.
