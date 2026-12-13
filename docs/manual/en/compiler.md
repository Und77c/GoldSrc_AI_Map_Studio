# Compiler guide

Build → Run Map (F9) opens the build dialog for the current draft. Click **Start Build** to begin. Shift+F9 saves its options. Compiler Settings selects the stage programs. During a build, Cancel Build interrupts the job. Export Compiler Messages saves the output as a log or text file.

## Build models and terrain

Open **Tools → Map2Prop**. Select your local `map2prop.exe` and the Sven Co-op SDK’s `studiomdl.exe`, enable Map2Prop and apply. GAMS loads `map2prop.fgd` from the tool directory, or you can select it yourself. Assign the brushes to `func_map2prop` and set `outname` to a name such as `fan`. Run CSG and BSP with F9. The resulting `package.zip` contains `models/map2prop/fan.mdl`. The converted copy is in `map2prop/level.map` in the build directory. The original brushes remain editable. After a CSG-only run, select its build directory to resume with BSP.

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

To install SDHLT or HLTools, open **Help → Check for Updates** and choose **Install and use**. GAMS verifies the official Windows ZIP and tests all four stages before switching the current profile. Later versions of this managed toolset install automatically while automatic compiler updates are enabled in the update window. You can still select your own local tools below.

To switch to a compiler version already extracted on your computer, open **Compiler Settings → Update Compilers…**. Choose the family and the folder containing the executables, then click **Detect Compilers**. Review the version and path for each stage, click **Use this toolset**, then **Apply** or **OK** in Settings. This switches all four stages in the current game profile, including any with individually configured programs.

On the map page press F2 → Game Configuration → Compilers, or open Compiler Settings in F9. In advanced toolchain settings, choose the main family and its program directory.

| Installed programs | Family |
| --- | --- |
| hlcsg, hlbsp, hlvis, hlrad | ZHLT or VHLT, according to the installed version. VHLT also recognizes names ending in `_x64`. |
| Names starting with sdhl | SDHLT |
| qcsg, qbsp2, vis, qrad | Valve SDK |
| One hltools program for all stages | HLTools (unified CLI) |
| Four gams_mock programs | Synthetic test compiler |

VIS and RAD can use their own families. Fill in a stage executable to override its family directory. Save, then go to Tools → Compiler Detection and run detection to check paths, versions and supported arguments.

F9 compiles the current draft including in-memory changes. Enable the visible-objects option for local checks and clear it for the whole map. In Tools → Build and Inspection → Build Workbench, choose a disk MAP, the current draft or the selected history snapshot. The snapshot archives the MAP, WADs and optional RAD input. Set QA or release output, thread count and timeout per stage. Zero threads uses the compiler default.

## Normal mode and partial builds

To repeat an old build, select one entry in Build History and choose Rerun as Recorded. This restores settings and reads archived inputs. Packaging uses the archived sounds, models, sprites, separate model textures and numbered animation groups. The new entry links back to its original. To apply historical settings to today's map, restore the complete build settings and use F9 or the workbench to select the input.

For a fresh build, set CSG and BSP to Normal. Structure Only skips VIS and LIGHT. Quick Check uses Fast VIS and Normal LIGHT. Standard Build uses Normal for both. Choose Start Build to run the stages. Shift+F9 saves the options separately.

To relight a map, skip CSG, BSP and VIS in F9 and enable LIGHT, or choose standalone RAD in the workbench. Select an earlier successful build directory from the same project containing a BSP and `manifest.json`. A CSG+BSP build is sufficient. If VIS ran, existing visibility is retained. GAMS checks inputs, earlier tools, arguments and outputs, then writes the relit map in a new directory. After moving walls or changing WADs, start again with CSG and BSP.

For a point-entity property change, choose Update Entities Only for CSG, skip BSP and select a previous BSP build. The tool must support `-onlyents`. World geometry, brush entities, WADs and RAD must match the previous build.

## SDHLT and HLTools parameters

In F9 or Shift+F9, select a stage in normal mode or a command row in expert mode. The parameter list follows the toolset assigned to that stage. Choose a switch, set its value and click **Add parameter**. Paths with spaces are quoted automatically. You can add `-wadinclude` or `-waddir` more than once.

| Stage | SDHLT | HLTools |
| --- | --- | --- |
| Any | `-threads` sets the stage’s thread count. | `-threads` accepts 1–256. |
| CSG | `-worldextent` sets the width of world geometry. | `-noskyclip` and `-noclip` control collision hulls. `-nolightopt` preserves named light targets. |
| BSP | `-nohull3` skips the hull for crouching and small pushable objects. | `-leakonly` stops after a leak check. `-noinsidefill` retains enclosed areas without entities. |
| VIS | `-nofixprt` skips the portal file rewrite for J.A.C.K. | `-nofull` selects normal visibility. |
| LIGHT | Add `-ao` to enable ambient occlusion, then try `-aogain 1.25`. | `-gpu` accelerates part of the calculation with Vulkan. `-bounce 3` sets three bounces. |

`-onlyents`, VIS `-fast`, SDHLT VIS `-full` and RAD `-extra` set the stage mode. RAD `-fast` goes into its extra arguments. `-lights` uses the project RAD file. Save the options or start a build to keep changes. GAMS checks the actual command with the selected compiler. [SDHLT options](https://github.com/seedee/SDHLT/blob/v1.3.1/README.md#compile-parameters) · [HLTools options](https://github.com/speedrun-16/hltools#csg)

## Expert mode and profiles

Select a command in the lower list and edit its arguments above. For example, adding `-threads 2` to VIS immediately shows `$vis_exe -threads 2 "$bspdir/$file"`. In **Parameters**, choose **Map input** to place the input at the end. GAMS supplies it automatically if omitted. The other menu entries insert a variable at the cursor or replace the selected text. In the build directory, `$file` expands to `level`, `$file.$ext` to `level.map`, and `$path` and `$bspdir` both refer to that directory.

Clear a checkbox to skip a stage for this build. **Delete** removes its row. **New** restores the stage with its saved arguments or adds a file-copy command for the selected stage.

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

In Compiler Settings, select SDHLT or HLTools, click **Use bundled toolset** and apply the change. GAMS looks in `compiler-toolsets/sdhlt` or `compiler-toolsets/hltools` beside the application. An explicit executable path for a stage still takes priority. If CSG finds a required `sdhlt.wad` missing from the map’s WAD list, it can add the located file to the build copy without changing the source MAP.

For SDHLT ambient occlusion, add `-ao` before tuning the effect. Use `-aoscale` for range, `-aolevel` for sampling, `-aoopacity` for strength and `-aocolor` for the RGB tint. Use `-aostats` to log statistics. In HLTools 1.26.0, VIS recognizes `-maxdistance` but does not enforce the distance limit.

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

Open a BSP in **BSP Inspector** or finish a BSP build, then open **QA Report**. The top 10 leaves are ranked by distinct world faces referenced by their potentially visible set (PVS). Ties use ascending leaf number. Missing or incomplete VIS data makes the ranking unavailable. PVS counts ignore camera direction. Measure actual frame rate separately.

## Spawn points and face geometry

- A spawn origin inside a solid world leaf is reported with its class, coordinates, leaf number and `CONTENTS_SOLID = -2`. Check full player clearance separately.
- `bsp.face_geometry` identifies zero-area or off-plane faces by number and texture. For off-plane vertices it reports the greatest perpendicular distance in map units.
- `bsp.t_junction` gives the face with the long edge and the point where a neighboring vertex meets it. Split the edge at that point, rebuild and recheck.

## Light samples and style slots

The top 10 lit faces are ranked by RGB samples. A 4 × 2 grid with two styles contributes 16 samples. The full-slot table lists the zero-based BSP face number, texture and all four light style IDs in slot order. ID 0 is valid. A full table entry alone cannot establish overflow. A separate warning includes the RAD message and line in `build.log` when RAD explicitly reports an overflow. HTML and JSON retain the results.

## Compare world faces by texture

Select two builds and choose **Compare world faces by texture…**. Changes are sorted by B − A, largest increase first, then by name for ties. Names differing only in case are combined. Faces without a texture name appear separately. Doors and other submodels are excluded. This comparison works without VIS.
