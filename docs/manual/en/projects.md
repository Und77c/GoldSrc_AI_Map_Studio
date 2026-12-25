# Projects, settings and tools

| Starting point | Command | What opens |
| --- | --- | --- |
| Map source | File → Open Map (Ctrl+O) | The four map views. RMF, JMF and VMF can be imported and saved as a GoldSrc MAP copy. |
| GAMS project | File → Open Project | Choose `project.gams` to load the recorded map and resource paths. Check them in Tools → Resource Browser → Project Files. |
| Blank map | File → New Map (Ctrl+N) | An untitled map. Use New Project to associate an existing MAP with project files and assets. |

Ctrl+S saves the current MAP after backing it up as `123.map.bak`. Further backups are numbered. New and imported maps ask for a path the first time. Ctrl+Shift+S saves as a new MAP and switches to it. F4 exports a numbered copy.

Under **F2 → Miscellaneous → Backup**, choose how many MAP and WAD backups to keep. Each original file keeps its own history. The default is five backups per file. Set 0 for unlimited backups. After a successful update GAMS removes the oldest backups it recorded. Manual and untracked files are kept. This setting is independent of autosave.

An unchanged MAP needs no new backup. If the backup fails or the file changed outside GAMS, saving stops and the draft stays open. To restore an older copy, copy the desired backup to a new .map file before opening it. The numbered suffix can be reused. Each limit takes effect on the next successful backup of that file. Modified backups are preserved and locked files are retried later.

**Compile a map.** Run Map opens the same F9 dialog from File or Build. See the [Compiler guide](compiler.md) for stage and input options.

## Tools

- On the map page, press F2 for Configure GAMS. Change grid, 3D view or game settings. Apply saves the settings and keeps the dialog open. OK saves and closes the dialog.
- Open Compiler Settings and run detection before saving a new path.
- Entity Manager combines the entity report and Batch Edit. Use the report to locate an entity before editing it.
- Under Build and Inspection, open Build History to review runs or expand Build input. Use Alt+F3 for output and QA Report for diagnostics, BSP data, entities and assets.
- Resource Browser groups models, sprites, sounds, skyboxes, Asset Index, Project Files and WAD Textures. Shift+T also shows WAD textures for the current map. See [Textures and assets](materials.md).

Tools open in separate windows alongside the map. Choose the same tool to bring it forward, or press F2 in its window to close it and return to the map.

In Entity Manager → Batch Edit, open **Review Changes**. Added, Modified and Deleted describe differences between the draft and the original file. **Field of a new entity** identifies a field on a newly created entity. Closing the table leaves the draft unchanged.

## Extensions and help

Extensions → MCP server lets you start the local service or copy the stdio configuration.

Help → GAMS Reference Manual (F1) reopens the last chapter you read during this session.

Choose The303 or TWHL from Help to open the site in your default browser.

Help → System information shows local hardware. Use Help → Feedback → Diagnostic feedback or the unexpected exit dialog to review, copy or export a report. Device details are opt-in. Mainland China reports are sent manually and kept for about 30 days. Other regions open a GitHub draft. Its URL enters browser history and posted issues are public. Omit private details. Closing the window does not submit anything.
