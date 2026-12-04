# GoldSrc AI Map Studio

[简体中文](README.md) · **English** · [Русский](README.ru.md)　|　[Wiki · User manual](https://github.com/Und77c/GoldSrc_AI_Map_Studio/wiki/User-guide)

A Windows map editor for Half-Life and other GoldSrc games. Build levels in four views and press **F9** to compile a map with SDHLT 1.3.1 or HLTools 1.26.0.

## What’s new

- In F9 expert mode, select a command to insert the map name, a directory or a compiler option. You can also change the order of VIS and LIGHT.
- Open several maps in one window. Double-click a compiler error that includes a location to jump there in all four views.

## Download

**0.1.0-beta.7** · [Windows x64 (ZIP)](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.7/GAMS-0.1.0-beta.7-win-x64.zip) · [Windows x86 (ZIP)](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.7/GAMS-0.1.0-beta.7-win-x86.zip)

Extract the entire ZIP and run `gams.exe`. The [getting-started guide](https://github.com/Und77c/GoldSrc_AI_Map_Studio/wiki/User-guide) walks you through opening a map and compiling the sample room.

## System requirements

| Component | Requirements |
| --- | --- |
| Operating system | Tested on Windows 10 22H2 x64 (build 19045), with native x64 and with x86 under WoW64. |
| Processor | x64, or x86 with SSE2. Two cores are an estimate for small maps. |
| Memory | Allow an estimated 4 GB of system RAM for small maps. The x64 editor peaked at about 279 MiB when starting with an empty window. |
| Graphics | Hardware acceleration uses Direct3D 11 (feature level 11_0) or OpenGL 3.3. Software rendering is also available. |
| Storage | The x86 ZIP is about 91 MiB, or 210 MiB extracted. The x64 ZIP is about 100 MiB, or 233 MiB extracted. Allow extra space for maps and build output. |

Low-end hardware and native 32-bit Windows have not been tested.

## Build the editor from source

Install Git, Visual Studio 2022 with **Desktop development with C++**, the Windows SDK (including `fxc`), CMake 3.24 or later, the .NET 8 SDK, and an MSVC build of Qt 6.8.1 for your target architecture. Include the Qt Gui private headers and `windeployqt`.

Run these commands in Developer PowerShell for VS 2022. For x64, set `$qt` to your local Qt installation. For x86, change `$arch` to `x86` and point `$qt` to a 32-bit MSVC build of Qt.

```powershell
git clone https://github.com/Und77c/GoldSrc_AI_Map_Studio.git
cd GoldSrc_AI_Map_Studio
$arch = 'x64'
$qt = 'C:/Qt/6.8.1/msvc2022_64'
$platform = @{ x64 = 'x64'; x86 = 'Win32' }[$arch]
$env:RuntimeIdentifier = "win-$arch"
$out = "build_release/$arch"
cmake -S . -B $out -G "Visual Studio 17 2022" -A $platform "-DCMAKE_PREFIX_PATH=$qt" -DBUILD_TESTING=OFF
cmake --build $out --config Release --target gams
& "./$out/Release/gams.exe"
```

The map importer and MCP service built this way use the .NET 8 and ASP.NET Core 8 runtimes for the target architecture. The .NET 8 SDK for that architecture includes both.

## License

Original project code is available under the [MIT License](LICENSE). For Qt, FGD files and other third-party components and assets, see the [third-party notices](THIRD_PARTY_NOTICES.md).
