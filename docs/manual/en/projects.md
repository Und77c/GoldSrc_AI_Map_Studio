# Projects, settings and tools

| Starting point | Command | What opens |
| --- | --- | --- |
| Map source | File → Open Map (Ctrl+O) | The four map views. RMF, JMF and VMF can be imported and saved as a GoldSrc MAP copy. |
| GAMS project | File → Open Project | Choose `project.gams` to load the recorded map and resource paths. Check them in Tools → Project Explorer. |
| Blank map | File → New Map (Ctrl+N) | An untitled map. Use New Project to associate an existing MAP with project files and assets. |

**Save a copy.** File → Save Map As (Ctrl+S) lets you choose a destination. Press F4 to export a numbered copy in the last export directory. On first use you will be asked for a location.

**Compile a map.** Run Map opens the same F9 dialog from File or Build. See the [Compiler guide](compiler.md) for stage and input options.

## Tools

- On the map page, press F2 for Configure GAMS. Change grid, 3D view or game settings. Apply previews the changes. OK saves and closes the dialog.
- Compiler Detection lists the tools found for the selected family and directory. Run the detection after changing a program path.
- Project Explorer shows files. Entity Studio shows map entities and their properties.
- Under Build and Inspection, choose Build Workbench to select inputs, Build Log to watch output, Build History for previous runs, BSP Inspector to read a compiled map, or QA Report to inspect diagnostics.
- Under Assets and Preview, choose Asset Manager or a dedicated model, WAD or sprite browser. See [Textures and assets](materials.md).

The toolbar on a tool page shows the page name. Back to Map or F2 returns to the same map.

## Extensions and help

Extensions → AI Map Assistant opens the side panel. Enter `/map` for local entity and solid counts or `/selection` for the selected object. Enter sends a message and Shift+Enter inserts a line break. Use + to start a conversation and History to return to a conversation or unsent draft from this session. Closing GAMS clears these conversations. Entity Suggestions opens the review window.

Help → GAMS Reference Manual (F1) reopens the last chapter you read during this session. Operation Statistics lists successful local operations such as creating paths, placing decals and exporting MAP copies.

Open Tutorial library at the top of the assistant to read mapping lessons in five languages. Search in any included language. For illustrations, choose Install HD illustrations and select the separately distributed `.gamsart` file.
