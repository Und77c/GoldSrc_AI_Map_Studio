# Compiler guide

Build → Run Map (F9) opens the build dialog for the current draft. Click **Start Build** to begin. Shift+F9 saves its options. Compiler Settings selects the stage programs. During a build, Cancel Build interrupts the job. Export Compiler Messages saves the output as a log or text file.

## Quick reference

| Task | Action |
| --- | --- |
| Build the current draft | Press F9, open Expert mode, select Standard Build, clear the visible-only and game test options, then click Start Build. Check Alt+F3 for progress and the build directory for `level.bsp`. |
| Resume with BSP or VIS | Select a successful build folder containing `manifest.json` in the same project. BSP needs the CSG intermediates including `level.p0`. VIS needs `level.bsp` and `level.prt`. |
| Reuse quality settings | In Build History, select one entry and choose **Reuse F9 Settings…**. Review VIS and LIGHT before saving. |
| Use previous commands | **Restore Complete Build Settings** restores the plan and tools. Press F9 to build today's draft. **Rerun as Recorded** starts immediately with archived inputs. |
| Find a switch | Press Ctrl+F in this guide. The tables at the end list the stages for SDHLT and HLTools. |

## Build models and terrain

Select solids, right-click and choose **Convert to MDL…**. Enter a name. You can combine solids or generate one model per solid.

- **Convert now** (default) replaces the selected solids in the draft and saves files under `models/gams/` in the project.
- **Convert when compiling the map** keeps the solids editable. Save the MAP to keep the selection marked. Use F9 in GAMS to generate models from the latest geometry and textures. Only the build copy gets model entities. Files are kept under `models/gams/` in that build.

Both modes skip NULL and NODRAW by default. The dialog compares triangle counts after skipping tool faces. Within one MDL, opaque axis-aligned boxes can lose hidden faces or keep a single exposed rectangle when UVs remain exact. New conversions also split partly hidden slopes and irregular faces on closed opaque convex solids. Only the exposed pieces are exported when the cuts and texture coordinates are exact. Uncertain areas stay intact. A hole in the middle can increase the triangle count. Compare the preview with splitting on and off. Previously marked groups retain their saved behavior. Separate models cannot hide each other’s faces. Wall and floor trimming is off by default. Enable it only for fixed decorations. Moving a model away from the wall can expose holes. Deferred conversion checks the geometry again at build time.

Ctrl+Z undoes the change to the draft. Existing files are kept. Static models cannot seal rooms or preserve collision or entity behavior. A successful BSP build copies the models into `package/models/gams/`.

For a ring, select one solid and choose the 360° ring command. Ctrl-select a second solid to connect their end faces with a bend. Adjust the direction and segment count, or the inner radius for a ring. The dashed cyan lines show the pending geometry. Press Enter in a viewport or choose Create all previews to add the solids to the draft. Ctrl+Z undoes the operation.

For mountains, cliffs or rocks, choose a shape in the block tool and drag its bounds in a 2D view. Adjust thickness and segment count (default 8), or generate another shape in place. Inspect the shaded preview and press Enter to create it. To extend terrain, select brushes from one entity, choose **Extend Along Stroke** and draw outwards from a vertical end face in the top view. Drag control points to ease tight turns. Enter or right-click creates the extension using the end face’s width and height. Esc cancels it.

## The four stages

| Stage | What it does | Normal choice |
| --- | --- | --- |
| CSG | Processes solid geometry such as walls and floors and produces intermediate files | Normal for a fresh build |
| BSP | Partitions space and writes the geometry to `level.bsp` | Normal for the first BSP |
| VIS | Calculates which areas may be visible from each part of the map | Normal, Fast for a trial, or Full for a more detailed calculation |
| LIGHT (RAD) | Calculates the lighting across surfaces | Normal or Extra sampling |

## Select tools and inputs

On 64-bit Windows, automatic selection prefers HLTools x64 and falls back to a complete SDHLT x64 toolset. On 32-bit Windows it selects SDHLT x86. Only bundled tools receive online updates.

Open **Compiler Settings → Update compilers online…** or **Help → Check for Updates**. Choose SDHLT or HLTools (x64 only). If the download stalls, choose **Download manually on GitHub**. Keep the window open and save the indicated ZIP to Downloads, or choose **Select downloaded ZIP…** for another location. GAMS checks the size, SHA-256, version and all four stages before switching the bundled default. A fallback version is labelled when GitHub cannot confirm the latest release.

Custom paths stay in place. Choose **Install and use** in the Help update window to switch the current profile. Changing families resets individual stage overrides. You can turn off subsequent automatic updates in the same window.

Open **Advanced toolset settings** to see CSG, BSP, VIS and LIGHT (RAD) together. Paste an executable path or browse with the button beside each field. Clear a path to use the main toolset. Return to the main page to check the programs. Click Apply or OK to save.

On the map page press F2 → Game Configuration → Compilers, or open Compiler Settings in F9. In advanced settings, select a program for each stage you wish to override.

| Installed programs | Family |
| --- | --- |
| hlcsg, hlbsp, hlvis, hlrad | ZHLT or VHLT, according to the installed version. VHLT also recognizes names ending in `_x64`. |
| Names starting with sdhl | SDHLT |
| qcsg, qbsp2, vis, qrad | Valve SDK |
| One hltools program for all stages | HLTools (unified CLI) |

Each of CSG, BSP, VIS and RAD can use its own toolset. Fill in a stage executable to override its family directory. Run detection in Compiler Settings before saving to check paths, versions and supported arguments.

F9 compiles the current draft including in-memory changes. Expert mode also lets you set the output type, thread count and timeout per stage. Enable the visible-objects option for local checks and clear it for the whole map. In Tools → Build and Inspection → Build History → Build input, choose a disk MAP, the current draft or the selected history snapshot. The snapshot archives the MAP, WADs and optional RAD input. Set QA or release output, thread count and timeout per stage. Zero threads uses the compiler default.

## Normal mode and partial builds

To repeat an old build, select one entry in Build History and choose Rerun as Recorded. This restores settings and reads archived inputs. Packaging uses the archived sounds, models, sprites, separate model textures and numbered animation groups. The new entry links back to its original. To apply historical settings to today's map, restore the complete build settings and use F9 or Build History → Build input to select the input.

For a fresh build, set CSG and BSP to Normal. Structure Only skips VIS and LIGHT. Quick Check uses Fast VIS and Normal LIGHT. Standard Build uses Normal for both. Choose Start Build to run the stages. Shift+F9 saves the options separately.

To relight a map, skip CSG, BSP and VIS in F9 and enable LIGHT, or choose standalone RAD in Build History → Build input. Select an earlier successful build directory from the same project containing a BSP and `manifest.json`. A CSG+BSP build is sufficient. If VIS ran, existing visibility is retained. GAMS checks inputs, earlier tools, arguments and outputs, then writes the relit map in a new directory. After moving walls or changing WADs, start again with CSG and BSP.

For a point-entity property change, choose Update Entities Only for CSG, skip BSP and select a previous BSP build. The tool must support `-onlyents`. World geometry, brush entities, WADs and RAD must match the previous build.

## SDHLT and HLTools parameters

F9 and Shift+F9 read the version and help of each stage separately. Mix SDHLT, VHLT, ZHLT and HLTools as needed. Hover over the version to see the program path. Reopen the dialog or return from compiler settings to refresh. If detection fails, enter arguments manually. The tables are references for SDHLT 1.3.1 and HLTools 1.27.0.

In F9 or Shift+F9, select a stage in normal mode or a command row in expert mode. The parameter list follows the toolset assigned to that stage. In normal mode, choose a switch, set its value and click **Add parameter**. In expert mode, click a name below the command to read its description. Check the box to enable it. Edits to a checked parameter immediately update the command. Incomplete color or number groups keep the previous value. For repeatable paths, use **Add parameter** for each additional entry. Uncheck to remove the argument or reset the stage mode to normal. Edit repeated entries individually in Extra Arguments. Items without boxes are for reference. Paths with spaces are quoted automatically. You can add `-wadinclude` or `-waddir` more than once.

| Stage | SDHLT | HLTools |
| --- | --- | --- |
| Any | `-threads` sets the stage’s thread count. | `-threads` accepts 1–256. |
| CSG | `-worldextent` sets the width of world geometry. | `-noskyclip` and `-noclip` control collision hulls. `-nolightopt` preserves named light targets. |
| BSP | `-nohull3` skips the hull for crouching and small pushable objects. | `-leakonly` stops after a leak check. `-noinsidefill` retains enclosed areas without entities. |
| VIS | `-nofixprt` skips the portal file rewrite for J.A.C.K. | `-nofull` selects normal visibility. |
| LIGHT | Add `-ao` to enable ambient occlusion, then try `-aogain 1.25`. | `-gpu` accelerates part of the calculation with Vulkan. `-bounce 3` sets three bounces. |

`-onlyents`, VIS `-fast`, SDHLT VIS `-full` and RAD `-extra` set the stage mode. RAD `-fast` goes into its extra arguments. `-lights` uses the project RAD file. Save the options or start a build to keep changes. GAMS checks the actual command with the selected compiler. [SDHLT options](https://github.com/seedee/SDHLT/blob/v1.3.1/README.md#compile-parameters) · [HLTools options](https://github.com/speedrun-16/hltools#csg)

## Expert mode and profiles

Select a command in the list. Set its mode above the list and edit its arguments below. For example, adding `-threads 2` to VIS immediately shows `$vis_exe -threads 2 "$bspdir/$file"`. In **Insert variable**, choose **Map input** to place the input at the end. GAMS supplies it automatically if omitted. The other menu entries insert a variable at the cursor or replace the selected text. In the build directory, `$file` expands to `level`, `$file.$ext` to `level.map`, and `$path` and `$bspdir` both refer to that directory.

Clear a checkbox to skip a stage for this build. **Delete** removes its row. **New** restores the stage with its saved arguments. Use **Copy Files** next to the file check to keep a copy. Select **Save current combination** to enter a new profile name.

In F9, open Expert Mode and choose a stage. Its checkbox enables it. Move Up and Move Down can swap VIS and LIGHT.

1. To keep a pre-lighting BSP, put BSP before VIS and LIGHT. Select BSP and choose `$file.bsp` for the file check. `$file` stands for the temporary map name `level`. File Exists accepts an earlier file. Created or Updated requires the stage to create it or change its contents, for example when checking a standalone LIGHT pass.
2. Under Copy Files → New, enter `before-light.bsp` as the copy name. Copying happens after the file check passes. In Build History, open the export directory and look under `BSP`.
3. Select VIS and enter `-threads 2` in Extra Arguments to override its thread count alone. Quote argument values containing spaces.
4. In Edit Profiles, copy and name the current settings and use the selected profile. To update an existing custom profile, select it and choose Update from Current F9 Settings. Save Options in Shift+F9 stores the changes.

## Results and troubleshooting

Alt+F3 shows or hides messages. Break cancels a job and Ctrl+Shift+P exports its messages. Each run has a separate `build_qa/<build-id>` or `build_release/<build-id>` directory. Read `build.log` for output, `manifest.json` for inputs, commands and artifacts, and `qa.json` or `qa.html` for checks.

| Symptom | What to check |
| --- | --- |
| Missing WAD, model or sprite before build | Check the reference and asset roots. Put a missing companion such as `actorT.mdl` next to the main model. |
| Unsupported argument | Check the detected stage program, expert arguments, Fast VIS and Extra lighting options. |
| Previous build cannot be reused | Select a successful build from the same project and input. If none matches, start a fresh build. |
| Expected output missing after a stage | Open the stage log in Build History. A normal CSG run can check `$file.p0`; check `$file.bsp` after BSP generation. |

Enable automatic texture embedding and asset packaging in F9. Once the build produces a BSP, distribute `package.zip` from the build directory. Extract it with its directory structure intact. For example, the ZIP contains the map at `maps/level.bsp` and a referenced sound at `sound/ambience/fan.wav`. The manifest lists every entry under `package_files`.

## Use bundled tools

Use **Restore automatic selection** to clear all overrides and return to the bundled toolset. GAMS first checks the installed update, then looks in `compiler-toolsets/sdhlt` or `compiler-toolsets/hltools` beside the application. An explicit executable path for a stage still takes priority. If CSG finds a required `sdhlt.wad` missing from the map’s WAD list, it can add the located file to the build copy without changing the source MAP.

For SDHLT ambient occlusion, add `-ao` before tuning the effect. Use `-aoscale` for range, `-aolevel` for sampling, `-aoopacity` for strength and `-aocolor` for the RGB tint. Use `-aostats` to log statistics. In HLTools 1.27.0, VIS recognizes `-maxdistance` but does not enforce the distance limit.

## Compile generated terrain in layers

If BSP reports `Ambiguous leafnode content`, check whether the upper terrain is needed to seal the map or block visibility. If so, leave layering off. Otherwise, use VHLT in Normal mode for both CSG and BSP, then enable **Compile generated terrain in layers (VHLT)** in F9. On supported flat-bottom terrain the bottom 4 units remain world geometry. The rest becomes solid `func_detail` geometry in the build copy. The draft and source MAP stay unchanged. BSP still checks for leaks.

## Test a build in the game

The optional **Launch game to test the map after a successful build** setting in F9 is remembered. Check the game executable and mod directory before starting a build. After a successful BSP build, GAMS copies the test map to the mod’s `maps` directory and required assets to their game-relative paths, then launches the game. This option is unavailable for a normal CSG-only run.

The test files remain in the mod directory. The map name starts with `gams_` followed by the first 20 characters of the BSP hash. Identical files can be reused. If a file with the same name has different contents, GAMS reports a conflict and leaves the existing file untouched.

## Check errors before compiling

A brush entity without any brushes, such as an empty `func_door`, must be fixed before CSG can start. Use the reported MAP line to locate the entity. GAMS also checks target references and property names against the active FGD. For example, compare `west_gtae` with the intended `west_gate`, or `speeed` with `speed`. Unresolved static targets and unknown properties produce warnings. Check custom mod fields before changing them.

See [Textures and assets](materials.md) for texture lighting, saved bounce counts and bulk texture replacement.

Before CSG runs, check the **QA Report** for missing files, broken quotes or braces, collinear points and duplicate planes. A Valve 220 texture axis must be nonzero and its projection onto the face must not vanish or coincide with the other axis. Double-click a finding to locate the brush. For leaks, inspect the route in `level.lin` when available. A suspected opening found before BSP runs is an estimate. Recheck after closing it.

## ORIGIN brushes and small brushes

F9 flags a brush covered entirely in `ORIGIN` if it belongs to `worldspawn`. Use the entity number, brush number and MAP line to find it. For a rotating door, bind the hinge brush and door to the same `func_door_rotating` entity. The center of the ORIGIN brush becomes the pivot. Remove unused markers and rebuild.

**Small brush warning threshold (cubic units)** defaults to 8. Only closed convex brushes strictly below the threshold trigger a warning. A 2 × 2 × 2 cube passes, but half that cube has volume 4 and triggers a warning. The report gives the volume and MAP line. The build continues. Set the threshold to 0 to disable this check.

For marked carve fragments, a full SDHLT or HLTools build at the default threshold can retry at higher precision if both **Repair carve seams (experimental)** and **Compatible hulls (CSG smallest)** are enabled. The retry uses a temporary copy. A retry for small brushes or plane deviations alone keeps the original collision hulls. A BSP leaf conflict requires rebuilding them. Recheck slopes, corners, narrow passages and water edges.

## Compare BSPs at one viewpoint

In Tools → Build and Inspection → Build History, Ctrl-click two builds. Choose **Compare BSPs at one viewpoint…**, enter eye coordinates such as `-80 0 48`, optionally enter a target and click **Compare**. Each BSP resolves the coordinates independently. A is the earlier build, or the first listed if timestamps are missing or equal. Negative B − A means a decrease. Invalid targets leave the viewpoint counts available. A difference requires valid counts on both sides.

## Leaves with the most candidate world faces

In **QA Report**, open a BSP or review the result of a completed build. The top 10 leaves are ranked by distinct world faces referenced by their potentially visible set (PVS). Ties use ascending leaf number. Missing or incomplete VIS data makes the ranking unavailable. PVS counts ignore camera direction. Measure actual frame rate separately.

## Spawn points and face geometry

- A spawn origin inside a solid world leaf is reported with its class, coordinates, leaf number and `CONTENTS_SOLID = -2`. Check full player clearance separately.
- `bsp.face_geometry` identifies zero-area or off-plane faces by number and texture. For off-plane vertices it reports the greatest perpendicular distance in map units.
- `bsp.t_junction` gives the face with the long edge and the point where a neighboring vertex meets it. Split the edge at that point, rebuild and recheck.

## Light samples and style slots

The top 10 lit faces are ranked by RGB samples. A 4 × 2 grid with two styles contributes 16 samples. The full-slot table lists the zero-based BSP face number, texture and all four light style IDs in slot order. ID 0 is valid. A full table entry alone cannot establish overflow. A separate warning includes the RAD message and line in `build.log` when RAD explicitly reports an overflow. HTML and JSON retain the results.

## Compare world faces by texture

Select two builds and choose **Compare world faces by texture…**. Changes are sorted by B − A, largest increase first, then by name for ties. Names differing only in case are combined. Faces without a texture name appear separately. Doors and other submodels are excluded. This comparison works without VIS.

## Compiler option lookup

Press Ctrl+F to find a switch. Each toolset column lists the stages in the F9 picker. ALL means all four stages. A dash means there is no entry here. For example, `-scale` changes geometry in CSG and brightness in RAD.

Two entries are for reference only. The project supplies the RAD file for `-lights`, and HLTools 1.27.0 has no working distance limit for `-maxdistance`. Check your selected programs and build log for actual support.

### General options

| Option | SDHLT | HLTools | Purpose |
| --- | --- | --- | --- |
| `-chart` | ALL | — | Print BSP statistics. |
| `-console` | ALL | — | Set to 0 to hide the compiler console window. |
| `-dev` | ALL | — | Set the debug message level. |
| `-estimate` | ALL | — | Show estimated build time in the progress output. |
| `-high` | ALL | — | Run the compiler at high priority. |
| `-lang` | ALL | — | Specify the compiler language file. |
| `-lightdata` | ALL | RAD | Set the lighting data limit in KB. |
| `-low` | ALL | — | Run the compiler at low priority. |
| `-noestimate` | ALL | — | Hide time estimates in the progress output. |
| `-noinfo` | ALL | — | Hide the tool settings summary. |
| `-nolog` | ALL | — | Disable the compiler’s own log file. |
| `-texdata` | ALL | RAD | Set the texture data limit in KB. |
| `-threads` | ALL | ALL | Set the number of worker threads for this stage, from 1 to 256. |
| `-verbose` | ALL | — | Show detailed compiler messages. |

### CSG

| Option | SDHLT | HLTools | Purpose |
| --- | --- | --- | --- |
| `-brushunion` | CSG | CSG | Set the overlap ratio that triggers a brush warning. |
| `-clipeconomy` | CSG | — | Optimize clipnodes. |
| `-cliptype` | CSG | CSG | Choose the algorithm for generating collision hulls. |
| `-hullfile` | CSG | CSG | Use custom hull dimensions. Relative paths start in the MAP file’s directory. |
| `-noclip` | CSG | CSG | Skip collision hull generation. |
| `-nolightopt` | CSG | CSG | Preserve the target names of named lights. |
| `-nonullifytrigger` | CSG | — | Keep AAATRIGGER faces on triggers. |
| `-nonulltex` | CSG | — | Keep faces with the NULL texture. |
| `-noresetlog` | CSG | — | Append to the existing log file. |
| `-noskyclip` | CSG | CSG | Skip extra collision geometry for sky brushes. |
| `-notextconvert` | CSG | — | Preserve the original text encoding of game_text. |
| `-nowadautodetect` | CSG | CSG | Keep unused WAD entries. The effect depends on the tool and texture mode. |
| `-nowadtextures` | CSG | — | Embed the textures used by the map in the BSP. |
| `-nullfile` | CSG | CSG | Read the list of items to convert to NULL. |
| `-nullifytrigger` | — | CSG | GAMS adds this flag once by default to replace AAATRIGGER faces with NULL. |
| `-onlyents` | CSG | CSG | Set CSG to Update entities only. |
| `-scale` | CSG | CSG | Scale the map geometry uniformly. |
| `-skyclip` | CSG | — | Enable extra collision geometry for sky brushes. |
| `-tiny` | CSG | — | Discard brush faces smaller than this area. |
| `-viewsurface` | CSG | — | Write debug data for inspecting brush faces. |
| `-wadautodetect` | CSG | — | Enable automatic WAD detection. |
| `-wadcfgfile` | CSG | CSG | Use the specified WAD configuration file. |
| `-wadconfig` | CSG | CSG | Select a group in the WAD configuration file. |
| `-wadinclude` | CSG | CSG | Embed textures from WADs matching the specified name in the BSP. |
| `-wadtextures` | — | CSG | Keep references to external WADs. |
| `-worldextent` | — | CSG | Set the extent of world geometry. |
| `-worldextent` | CSG | — | Set the total width of the world. The default of 65536 extends 32768 units on either side of the origin. |

### BSP

| Option | SDHLT | HLTools | Purpose |
| --- | --- | --- | --- |
| `-allleaks` | — | BSP | Report all detected leaks. |
| `-client` | BSP RAD | — | Specify the worker client ID for builds with NetVIS support. |
| `-leakonly` | BSP | BSP | Stop after checking for leaks. |
| `-maxnodesize` | BSP | BSP | Set the maximum portal node size before splitting. |
| `-nobrink` | BSP | BSP | Disable collision edge corrections. |
| `-noclip` | BSP | BSP | Skip collision hull processing. |
| `-noclipnodemerge` | BSP | BSP | Disable merging of duplicate clipnodes. |
| `-nofill` | BSP | BSP | Skip filling the space outside the map. |
| `-nohull2` | BSP | BSP | Skip hull 2, used by large monsters and other large objects. |
| `-nohull3` | BSP | — | Skip collision hull 3. This affects crouching players and small pushable objects. |
| `-noinsidefill` | BSP | BSP | Skip filling empty enclosed spaces. |
| `-nonulltex` | BSP | BSP | Keep NULL faces. |
| `-noopt` | BSP | BSP | Keep unused planes and texture mapping records in the BSP. |
| `-notjunc` | BSP | BSP | Disable T-junction processing. |
| `-subdivide` | BSP | BSP | Set the surface subdivision size. |
| `-viewportal` | BSP | — | Write portal boundaries to a debug point file. |

### VIS

| Option | SDHLT | HLTools | Purpose |
| --- | --- | --- | --- |
| `-connect` | VIS | — | Connect to a NetVIS host. Requires NetVIS support. |
| `-fast` | VIS | VIS | Set VIS to Fast. |
| `-full` | VIS | — | Set VIS to Full. |
| `-maxdistance` | — | VIS | HLTools 1.27.0 recognizes this switch but does not yet enforce the distance limit. |
| `-maxdistance` | VIS | — | Limit the distance used to calculate visibility. |
| `-nofixprt` | VIS | VIS | Skip rewriting the portal file for J.A.C.K. |
| `-nofull` | — | VIS | Use normal visibility calculations. Also set VIS to Normal. |
| `-port` | VIS | — | Specify the NetVIS port. |
| `-rate` | VIS | — | Set how often NetVIS updates its status. |
| `-server` | VIS | — | Run as a NetVIS host. Requires NetVIS support. |

### RAD

| Option | SDHLT | HLTools | Purpose |
| --- | --- | --- | --- |
| `-ambient` | RAD | RAD | Set global ambient light. Each component is typically between 0 and 1. |
| `-ao` | RAD | RAD | Bake ambient occlusion to darken corners and recesses. |
| `-aoambient` | — | RAD | Set how much occlusion affects ambient light. |
| `-aobias` | — | RAD | Offset ray origins along the surface normal to reduce seam artifacts. |
| `-aobounce` | — | RAD | Set how much occlusion affects bounced light. |
| `-aocolor` | RAD | — | Set the occlusion tint in red, green, blue order. The default is 0 0 0. |
| `-aodebug` | — | RAD | Write occlusion values to lightmaps for inspection. |
| `-aodirect` | — | RAD | Set how much occlusion affects direct light. |
| `-aodist` | — | RAD | Set the ambient occlusion range. |
| `-aofalloff` | — | RAD | Choose how ambient occlusion fades with distance. |
| `-aoflat` | — | RAD | Disable multiple occlusion bounces based on reflectivity. |
| `-aogain` | RAD | — | Adjust ambient occlusion falloff. Values below 1 spread shading out. Values above 1 concentrate it in corners. |
| `-aolevel` | RAD | — | Set the ambient occlusion sampling level. The default is 3. Higher levels take longer to compile. |
| `-aominweight` | RAD | — | Skip occlusion rays below this weight. Use 0 to keep all rays. |
| `-aomode` | RAD | — | Set the occlusion blend mode. 0 is normal, 1 additive. |
| `-aoopacity` | RAD | — | Set occlusion strength. The default is 1. Set to 0 to hide the effect. |
| `-aorays` | — | RAD | Set the number of rays per ambient occlusion sample. |
| `-aoscale` | RAD | — | Set the ambient occlusion range. Higher values extend shadows farther. |
| `-aostats` | RAD | — | Write ambient occlusion statistics to the build log. |
| `-aostrength` | — | RAD | Set the overall ambient occlusion strength. |
| `-aostudio` | RAD | — | Set model occlusion tracing. 0 uses entity settings, 1 is fast, 2 normal and 3 detailed. |
| `-blockopaque` | RAD | RAD | Control whether opaque entities block light. 0 disables blocking, 1 enables it. |
| `-blur` | RAD | RAD | Set the amount of lightmap blur. |
| `-blurclamp` | RAD | — | Reduce light bleeding into shadow edges during blurring. Use 0 for the original filter. |
| `-bounce` | RAD | RAD | Set the number of light bounces. Use 0 for direct lighting only. |
| `-chop` | RAD | RAD | Set the patch size for regular textures. |
| `-circus` | RAD | RAD | Mark unlit areas with debug colors. |
| `-colourgamma` | RAD | RAD | Set gamma separately for each RGB channel. |
| `-colourjitter` | RAD | RAD | Add independent noise to each RGB channel. |
| `-colourscale` | RAD | RAD | Set a brightness multiplier for each RGB channel. |
| `-compress` | RAD | RAD | Choose the compression format for single-channel light transfer data. |
| `-coring` | RAD | RAD | Discard light below this threshold. |
| `-customshadowwithbounce` | RAD | RAD | Include custom shadows in light bounce calculations. |
| `-depth` | RAD | RAD | Set how far light penetrates translucent materials. |
| `-dlight` | RAD | RAD | Set the direct light threshold. |
| `-drawedge` | RAD | RAD | Export the positions of smoothed edges. |
| `-drawlerp` | RAD | RAD | Show debug information for bounced light interpolation. |
| `-drawnudge` | RAD | RAD | Mark samples moved to avoid obstacles. |
| `-drawoverload` | RAD | RAD | Mark fully lit areas. |
| `-drawpatch` | RAD | RAD | Export lighting patch positions. |
| `-drawsample` | RAD | RAD | Export light samples inside the specified sphere. |
| `-dscale` | RAD | RAD | Set the direct light multiplier. |
| `-dump` | RAD | RAD | Export debugging data for lighting patches. |
| `-dumpgather` | — | RAD | Export light samples for each face. |
| `-extra` | RAD | RAD | Enable extra sampling in RAD. |
| `-fade` | RAD | RAD | Set global light falloff. Higher values shorten the range. |
| `-fast` | RAD | RAD | Calculate lighting in fast mode. |
| `-gamma` | RAD | RAD | Set lightmap gamma. |
| `-gpu` | — | RAD | Calculate part of the lighting on a Vulkan GPU. The CPU handles unsupported operations. |
| `-incremental` | RAD | RAD | Reuse or retain the light bounce transfer cache. |
| `-jitter` | RAD | RAD | Set the components of lighting jitter. |
| `-lightradius` | — | RAD | Set the default radius for lights without an explicit radius. |
| `-lights` | RAD | RAD | Use the project’s RAD lighting file. GAMS includes it in the build snapshot. |
| `-limiter` | RAD | RAD | Set the brightness clipping threshold. |
| `-minlight` | RAD | RAD | Set the minimum surface brightness. |
| `-nobleedfix` | RAD | RAD | Disable the correction that reduces light leaks. |
| `-nochart` | — | RAD | Hide BSP statistics. |
| `-noemitterrange` | RAD | RAD | Disable range correction for emissive textures. |
| `-nolerp` | RAD | RAD | Disable interpolation of bounced light samples. |
| `-noopaque` | — | RAD | Disable shadows cast by opaque entities. |
| `-nopaque` | RAD | — | Disable shadows cast by opaque entities. |
| `-noskyfix` | RAD | RAD | Disable skylight correction. |
| `-nospread` | RAD | RAD | Disable angular spread of sunlight. |
| `-nostudioshadow` | RAD | RAD | Disable model shadow tracing. Some HLTools versions require this explicit switch to ignore model shadows. |
| `-nosubdivide` | RAD | RAD | Disable lighting patch subdivision. |
| `-notexscale` | RAD | RAD | Keep patch size independent of texture scale. |
| `-notextures` | RAD | RAD | Ignore texture colors when calculating bounced light. |
| `-pcf` | RAD | — | Smooth shadow edges. 1 disables extra samples. Higher values increase build time. |
| `-pre25` | RAD | RAD | Use the light clipping threshold from before the Half-Life 25th Anniversary Update. |
| `-rgbcompress` | RAD | RAD | Choose the compression format for RGB light transfer data. |
| `-rgbtransfers` | RAD | RAD | Calculate light transfer per color channel. |
| `-scale` | RAD | RAD | Set the overall light intensity multiplier. |
| `-sky` | RAD | RAD | Set the diffuse skylight multiplier. |
| `-smooth` | RAD | RAD | Set the lighting smoothing angle between faces. |
| `-smooth2` | RAD | RAD | Set the lighting smoothing angle across different textures. |
| `-softsamples` | — | RAD | Set the number of rays per soft shadow sample. |
| `-softsky` | RAD | RAD | Soften skylight. 0 disables it, 1 enables it. |
| `-texchop` | RAD | RAD | Set the patch size for emissive textures. |
| `-texlightgap` | RAD | RAD | Set the distance threshold between emissive textures and lit faces. |
| `-texreflectgamma` | RAD | RAD | Set the gamma for texture reflectivity. |
| `-texreflectscale` | RAD | RAD | Set the reflectivity of white textures. |
| `-vismatrix` | RAD | RAD | Choose how to store the lighting visibility matrix. |
| `-waddir` | RAD | RAD | Add a WAD search directory. |
