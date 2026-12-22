# GoldSrc AI Map Studio

**Beta 24 Fix 2** restores missing shortcuts, WAD backup instructions and build steps in the manuals. Tutorial titles and entity examples now preserve the original field names and scope. Beta 24 improves Vulkan wireframe and vertex editing for large selections. The x64 package includes HLTools 1.27.0. The 32-bit package uses SDHLT.

[简体中文](README.md) · **English** · [Русский](README.ru.md)　|　[Wiki · User manual](https://github.com/Und77c/GoldSrc_AI_Map_Studio/wiki/User-guide) · [Download](#download)

Create maps for Half-Life, CS 1.6 and other GoldSrc games on Windows. Edit in four views. Press **F5** to walk through the map. Press **F9** to choose build settings, then click **Start Build**.

[![GAMS showing the Relay Hall sample in a textured perspective view alongside top, side and front views](docs/media/overview/editor.png)](docs/media/overview/editor.png)

Change the language under **F2 → General → Appearance → Language**. Open the [manual](docs/manual/en/getting-started.md) with **F1** and search with **Ctrl+F**. Press **Ctrl+Shift+D** to measure distances. [Keyboard shortcuts](docs/manual/en/shortcuts.md)

**Beta 22** · Convert selected solids to MDL now or at build time. The dialog can remove hidden faces, split partly covered slopes and preview the triangle count. Beta 21 users can update from Help. For older versions, extract the ZIP to a new folder.

**beta.20** · Vulkan draws dense 3D wireframes faster. F5 walking checks nearby groups of solids and keeps the speed display in sync with movement. Open a BSP v30 file with Ctrl+O and press F5 to fly through it.

## What’s new

- [Join two groups of brushes](docs/manual/en/objects.md#join-two-groups-of-brushes). Select the group to reshape, then Ctrl-click the group to keep fixed. Choose **Current selection → Vertex snap**, check the highlighted edge and click **Apply Docking**. Ctrl+Z undoes the whole operation.
- Check spawn points and teleport destinations for obstructions before building. See [map checks](docs/manual/en/objects.md) and the [compiler guide](docs/manual/en/compiler.md).
- In F9 expert mode, select a command to insert the map name, a directory or a compiler option. You can also change the order of VIS and LIGHT.
- Open several maps in one window. Double-click a compiler error that includes a location to jump there in all four views.

## Download

**0.1.0-beta.24-fix.2** · [Windows x64 (ZIP)](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.24-fix.2/GAMS-0.1.0-beta.24-fix.2-win-x64.zip) · [Windows x86 (32-bit ZIP)](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.24-fix.2/GAMS-0.1.0-beta.24-fix.2-win-x86.zip)

The x64 ZIP includes SDHLT and HLTools. The x86 ZIP includes SDHLT. Extract the entire ZIP and run `gams.exe`. The [getting-started guide](https://github.com/Und77c/GoldSrc_AI_Map_Studio/wiki/User-guide) walks you through opening a map. The sample room comes with the source code.

## Compiler settings

Press **F9** to choose which stages to run. In expert mode, enter `-threads 2` for VIS and watch the command line update below.

| SDHLT · Normal mode | HLTools · Expert mode |
| --- | --- |
| [![SDHLT compile stages and the RAD ambient occlusion distance setting](docs/media/overview/sdhlt-settings.png)](docs/media/overview/sdhlt-settings.png) | [![HLTools expert mode with the VIS command and its thread count selected](docs/media/overview/edit-command.gif)](docs/media/overview/edit-command.gif) |

[View the HLTools expert mode screenshot](docs/media/overview/hltools-expert.png)

## Feature demos

| Draw a brush | Walk through a map |
| --- | --- |
| [![Draw a brush](docs/media/overview/draw-brush.gif)](docs/media/overview/draw-brush.gif) | [![Walk through a map](docs/media/overview/walk-preview.gif)](docs/media/overview/walk-preview.gif) |
| Drag out an eight-sided column in the top view and press Enter to create the solid. | Press F5 and walk toward the stairs inside the editor. |

| Switch between maps | Locate a compile error |
| --- | --- |
| [![Switch between maps](docs/media/overview/switch-maps.gif)](docs/media/overview/switch-maps.gif) | [![Locate a compile error](docs/media/overview/locate-brush.gif)](docs/media/overview/locate-brush.gif) |
| Switch between two map windows, then maximize the active map. | Double-click an error in a sample log to locate and remove the faulty brush. |

| Browse WAD textures | Preview an MDL animation |
| --- | --- |
| [![Browse WAD textures](docs/media/overview/wad-textures.gif)](docs/media/overview/wad-textures.gif) | [![Preview an MDL animation](docs/media/overview/mdl-animation.gif)](docs/media/overview/mdl-animation.gif) |
| Select entries to inspect their texture previews and palettes. | Scrub the frame slider to inspect the fan’s spin sequence. |

## System requirements

| Component | Requirements |
| --- | --- |
| Operating system | Tested on Windows 10 22H2 x64 (build 19045), with native x64 and with x86 under WoW64. |
| Processor | x64, or x86 with SSE2. Two cores are an estimate for small maps. |
| Memory | Allow an estimated 4 GB of system RAM for small maps. The x64 editor peaked at about 279 MiB when starting with an empty window. |
| Graphics | MAP views, F5 walkthroughs and the BSP viewer use Vulkan 1.1. The editor ignores saved renderer choices from older versions. |
| Storage | The x86 ZIP is 94.7 MiB, or 217.5 MiB extracted. The x64 ZIP is 75.7 MiB, or 177.2 MiB extracted. Allow extra space for maps and build output. |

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
