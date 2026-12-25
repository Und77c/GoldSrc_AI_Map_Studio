# Getting started with GAMS

To upgrade from Beta 21 or later to Beta 26, open Help → Check for updates. Save your maps before restarting to install the update.

A GoldSrc map starts as a MAP file containing geometry and entities. The compiler turns it into a BSP for the game. If you already have a BSP, press Ctrl+O and choose BSP Data in the read-only view. For checks, use Tools → Build and Inspection → QA Report → Open BSP…

**Portable edition.** Extract the release ZIP and run `gams.exe`. Choose Load Map (Ctrl+O) or New Map (Ctrl+N). You can also drop one or more MAP files onto the welcome screen, a viewport, the tab bar or the executable icon. Dropping an open map again selects its tab and keeps your edits. Press F1 for the built-in manual. The sample room below comes with the source tree and the mock compilers come with a test build.

**Recent maps** shows up to 10 maps. Click a row to open the map. Check the folder below the name to tell files apart. New maps appear after their first save. Click × to remove an entry and keep the file on disk. Closing the last map returns you to the welcome screen and refreshes the list.

## Find a command

Press **F2 → General → Appearance → Language** on the map page. Choose 简体中文, English, Русский, 日本語 or 한국어. Open pages and this manual switch immediately and keep the current chapter. Text wraps to the window width. Choose **Apply** or **OK** to save, or **Cancel** to return to the last saved language.

Press F1 to open this offline manual. Use Ctrl+F to search for a menu item, tool name or shortcut. Click a result or press Enter to jump to the matching paragraph or table row. Clear the search field to hide the results.

When the chapter tabs do not fit, use the chapter list below the search box.

| Menu | Chapter | Common tasks |
| --- | --- | --- |
| File | [Projects and tools](projects.md) | Open a map or project, save a copy, repeat an export |
| Edit | [Editing objects](objects.md) | Select, copy, transform, group and undo |
| Map | [Editing objects](objects.md) | Find entities, inspect model load, change map properties |
| View | [Views and windows](views.md) · [Textures and assets](materials.md) | Center the selection, walk through a draft, load textures and import images |
| Build | [Compiler guide](compiler.md) | Compile, set options, cancel a build or export messages |
| Tools | [Projects and tools](projects.md) · [Textures and assets](materials.md) | Configure GAMS, inspect builds and browse assets |
| Extensions | [Projects and tools](projects.md) | Connect an MCP client |
| Window | [Views and windows](views.md) | Arrange views, restore panels and save layouts |
| Help | [Projects and tools](projects.md) | Open the reference manual (F1) |

For help with an icon, see [Toolbars](toolbars.md). For keyboard commands, see [Keyboard shortcuts](shortcuts.md).

## Try the sample room

1. Launch `Start-GAMS.cmd`. Choose File → Open Project and load `tests/fixtures/room/project.gams`. The MAP describes the room and the WAD contains its textures.
2. On the map page, press F2. Under Game Configuration → Compilers, open the advanced toolchain settings. Select **Synthetic test compiler** and the folder containing the four mock programs, including `gams_mock_csg.exe`. Confirm the settings.
3. Press F9. In normal mode set CSG, BSP, VIS and LIGHT to Normal, clear **Compile only visible objects** and click **Start Build**. The message panel shows each stage.
4. Open Tools → Build and Inspection → Build History. Select the new entry. A successful build contains `level.bsp`. If a stage failed, open its log and look for the first error.

Use Resource Browser → Project Files to check source files and Compiler Settings to check installed tools. Build input in Build History lets you choose a file on disk, the current draft or an archived snapshot. In Build History, Ctrl-click two entries to compare them, or double-click one to open its report. Click the map to keep editing, or press F2 in the tool window to close it.

## Find a build or a report

Use Resource Browser → Project Files to check the MAP and its assets. Run detection in Compiler Settings to check local tools. In Build History → Build input, choose the file on disk, the current draft or a saved snapshot. In build history, hold Ctrl and select two entries to compare them. Double-click one to read its inspection report. F1 reopens this manual.
