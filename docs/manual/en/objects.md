# Editing objects and inspecting a map

## Check spawns and teleport destinations

Open **Map → Spawn and teleport checks** to inspect the current draft. Select **Issues only** and double-click a row to locate the entity, or choose **Go to blocking brush**. Check the trigger’s `target` against the destination’s `targetname` if the link is missing or ambiguous. F9 also warns about overlaps. The check uses a standing 32 × 32 × 72 player against static geometry. Relative teleports, moving doors, other players and plugins need in-game verification.

## Measure distance

Choose Map → Measure distance (Ctrl+Shift+D). Click corners or edges to pin both ends of the cyan line, even on one brush. Click inside two objects or Ctrl-select both before measuring to find the shortest gap. Touching or overlapping objects give 0. Click a corner and then inside another object for the shortest distance from that corner. The axis offsets use the same endpoints. Dashed boxes in 2D show point entity bounds based on FGD size, model bounds or the 10-unit marker. Click empty space to clear. Esc exits.

## Choose a skybox

The middle row runs L, B, R, F with U above R and D below it. Hover over a face to see its filename. Reset clears the filter and restores the selection you saw when you opened the browser.

In Map Properties, click **Browse skyboxes…** beside `skyname`. Search by name and check the six previews. Fix missing or unreadable files in one `gfx/env` directory and refresh the list. When all six faces are usable, click **Use skybox** and confirm Map Properties. Only the base name is stored.

For a custom sky, keep six TGA files together with a common name and the suffixes rt, lf, bk, ft, up and dn. Choose the folder, select any one face, or paste its path and press Enter. Confirm Map Properties. After a successful BSP build, the editor copies the six faces into `gfx/env` under the Mod directory configured in F2. You can leave game launch off. Conflicting files are preserved.

## Choose a sound in Object Properties

Open the properties of `ambient_generic`. Under **Class info**, choose **Sound Browser**. For other entities, select a field of type `sound` first. Click a WAV and press **Play**. For a loop, choose **Loop from start** and **Save looped copy…**. The new copy becomes the selection.

Click **Use this sound**. For `sound/ambience/wind.wav`, the field receives `ambience/wind.wav`. **OK** applies the change. Canceling leaves any saved copy on disk. Selecting a file leaves the flags unchanged. For loops, check flag 32 in [Textures and assets](materials.md).

## Select, move and copy

Click a map view and press Shift+S for the selection tool. Click an object to select it. Ctrl-click to select several solids. Drag inside the selection to move it. In a 2D view, drag a white edge handle to resize along one axis or a corner handle to resize along two. Alt+Enter opens Object Properties. Ctrl+Q clears the selection.

| Task | How |
| --- | --- |
| Copy or cut and place | Press Ctrl+C or Ctrl+X, then Ctrl+V. Move the preview to the target grid position and click. Esc cancels placement. |
| Make several copies | Ctrl+D duplicates one grid step to the right. Ctrl+Shift+V previews each copy. Offset and rotation use one decimal place. The offset arrows change the value by 1 regardless of grid size. Dashed blue lines show the original and yellow lines show the copies. Drag the 3D preview or choose XY, XZ or YZ. Click Paste to apply. Ctrl+Z undoes the batch. |
| Transform | In 2D, click a selected solid again and drag a corner dot to rotate in 1° steps. Dimensions and coordinates display rounded values. Ctrl+M opens numeric movement, rotation and scaling. Ctrl+R rotates counterclockwise by 90°. Ctrl+Shift+R rotates clockwise. |
| Group | Select several solids and press Ctrl+G. Selecting one now selects the group. Ctrl+U ungroups it. |
| Hollow or carve | Select the outside shape and press Ctrl+H to specify wall thickness. To cut an opening, overlap the wall with a cutter, select only the cutter and press Ctrl+Shift+C. |
| Delete and undo | Del removes selected objects. Ctrl+Z undoes the last change. Redo reapplies it. |

## Draw a freehand brush

Choose the block tool, then **Primitives → Object → Freehand**. Hold the left mouse button and draw in a 2D view. The cyan stroke traces the path and a yellow outline shows its width and thickness. An open stroke makes a wall. Bring the pointer within 10 screen pixels of the start to close the outline. Choose the fill mode for a solid footprint or the wall mode for an open center. Adjust thickness and line width before pressing Enter. Esc discards the preview and Ctrl+Z undoes the whole stroke.

## Edit entity properties

Select an entity, press **Alt+Enter** and open **Flags**. The first 24 flags run down three columns of eight. Hover over a box to see its numeric value. Higher flags defined by the game or set in the map appear below. In smart mode, select an option for Render FX or Render Mode directly in its row. Turn smart mode off to edit the raw value. OK applies the changes and Cancel discards them.

Binding several brushes to one entity with **Ctrl+T** groups them automatically. Click any member to select the group.

## Create geometry and entities

Press Shift+B and choose a solid shape in New Object. Drag the outline in a 2D view. After releasing, set the thickness or drag the handles, then press Enter to create it or Esc to discard it. For a sloping cut, select a solid, press Shift+X, drag the cut line, choose a side and press Enter.

Press Shift+E, choose a point entity class and click the grid to place a light or another point entity. To turn a solid into a door or wall entity, choose a brush entity class and press Ctrl+T. Ctrl+W returns its geometry to the world. To link a button to a door, select the trigger first, add the target to the selection and press Ctrl+K.

## Inspect a map

Map → Entity Report filters by property and value. Select a result and use Go To or Properties. Model Rendering Load estimates the work needed to draw models. Measure frame rate separately. Map Properties opens the map-wide `worldspawn` fields, including the sky name. For one door or light, select it and open Object Properties.

Double-click a build error in Messages, or paste a log line or XYZ coordinates into a map view with Ctrl+V. Ctrl+Shift+G also accepts entity and solid numbers, both starting at zero. For coordinates alone, use the red cross in the four views and choose a candidate solid. If an older log refers to different geometry, open that build’s MAP snapshot.

After isolating a solid, edit it with the selection tool or press Delete. Ctrl+Z undoes the change. Restore the previous view to leave isolation. For invalid geometry that cannot be drawn, list the undrawable solids to see their MAP line numbers and source text.

## Save and reuse shapes

Select brushes and open **Object library → Save current selection…**. Give the shape a name and category. To reuse it, select it in the library, choose **Place shape** and click a 2D grid. Esc cancels placement and Ctrl+Z undoes the whole shape. **New variation** changes the top heights of supported terrain while preserving its footprint. Personal shapes are stored locally in `shape-library`. The destination map needs the WADs for their textures.

## Visibility groups, paths and reference images

- Drag a box in a 2D view and press **Ctrl+Shift+1** to add brushes and point entities to Group 1. Press **Ctrl+1** to select and show only that group, then **Ctrl+0** to restore the previous view. Slots 2–4 work the same way.
- Under **Edit → Custom visibility groups**, open **Manage groups and selection…** to assign one object to several groups. Hiding any one of them hides the object, including for builds limited to visible objects.
- Select a `path_corner` and choose **Edit → Whole path** to duplicate, reverse, split or join paths. Split breaks the link after the selected node. Join connects the end to the start of another open path.
- In **Edit → 2D reference images**, load a PNG or BMP, place its upper left corner and set the map units per pixel. At 2 units per pixel, a 500-pixel image spans 1000 units. Saving a MAP copy preserves the image and group memberships.

Choose Top (XY), Side (XZ) or Front (YZ) for each image. The saved copy includes the image, so you can reopen the map without the original PNG or BMP. Ctrl+Z undoes the change.

## Join two groups of brushes

Select the group to reshape, then Ctrl-click the group that should stay fixed. Choose **Current selection → Vertex snap**. If several edges are available, select one to preview the dashed yellow edge moving to the solid cyan edge. Click **Apply Docking**. Ctrl+Z undoes the operation. **Flip Objects** mirrors the selection along an axis. For rotation use Ctrl+R (counterclockwise) or Ctrl+Shift+R (clockwise).

## Copy or save linked MAP entities

With the Select tool, right-click an entity in a 2D or 3D MAP view. Choose **Copy entire chain**, press Ctrl+V in the destination MAP and click the grid to place the group. Copies get new names and keep their internal links. Choose **Save to entity library…** to save the selection or expand it to the entire chain. Check the preview and enter a name.

## Check definitions and copy from a BSP

Right-click an entity or its name in the 3D view, or a row in the report, and choose **Entity Graph…**. The entity you clicked appears in the center, with inputs on the left and outputs on the right. Other selected entities stay selected. If the entity has no links, use the toolbar to open the overview.

Right-click an entity or its name in the 3D view, or a row in the report, and choose **Entity Properties…**. The report expands and keeps the rest of your selection. Click a field to read or copy its full value below the table. Double-click a reference to inspect the linked entity. You can inspect worldspawn in the report. The BSP stays read-only.

Select classname or a property to see the FGD that declares it, including inherited fields from an @include. The first matching definition wins. Hover over its filename for the full path. A custom key can have no definition.

Open the receiving MAP, then use Ctrl+O to open a GoldSrc BSP v30 in a read-only tab. F11 switches full screen. A still view without animation can show 0 FPS. Select linked entities together and press Ctrl+C. Return to the MAP and use Ctrl+V for the original coordinates or Ctrl+Shift+V for an offset. Ctrl+Z undoes the group. Point entities need a valid origin. Recovered brushes may lose splits and textures. Check names, links and assets before saving.

Right-click an entity in the BSP viewport or entity report and choose **Copy entire chain to MAP**. This includes upstream and downstream entities, even when filtered out of the report. Ctrl+click to select multiple chains, then right-click a selected entity. Shared entities are copied once. Switch to the MAP and press Ctrl+V to paste at the original coordinates. Ctrl+C still copies only the selection.

In the BSP view or entity report, right-click an entity and choose **Save to entity library…**. Right-click a member of a multi-selection to keep the group. You can save the whole chain without opening the graph. Right-drag to turn. Set **Display options → Flight speed** for WASD and Q/E. The range is 16 to 4096 map units per second, with a default of 320. Hold Shift for 3.75 times the selected speed.

To save a reusable set directly from the BSP graph, select one or more cards and press Ctrl+Shift+S. Choose **All connected entities** to include the entire chain in both directions. Check the list and preview, enter a name and save. Open **My sets** in the MAP entity library to place it. Saving leaves the BSP and clipboard unchanged.

Select an entity to see its direct links through walls. Blue arrows come from upstream entities, gold arrows lead downstream, and green arrows go both ways. Click a name or center square to follow a link. Open the entity graph on the BSP toolbar. Ctrl+click cards and press Ctrl+C to copy the selection, or copy the entire chain to include indirect links. If any entity cannot be recovered safely, the clipboard stays unchanged.

## Timers and sound

The full KZ timer uses 245 entities. Export the default assets and load gams_kz.wad for the buttons. SPR mode also needs sprites/gams/0.spr through 9.spr. Keep the same prefix for separate parts. The default inputs are kz_start, kz_stop and kz_reset. For env_sound, the circle and sphere show the effect range. Check that radius is positive.

## Move a group or extend a stroke

Select only the moving objects. In vertex alignment, pick the blue source circle, preview the green target square and check the X, Y and Z displacement before clicking. Esc cancels. To extend brushes from one entity, draw an open stroke outward from a vertical end face in the top view. Double-click the dashed line to insert points. Enter confirms after validation. Moving a point cancels a pending confirmation. Long strokes split at 2,048 brushes per section. Ctrl+Z undoes the entire stroke.

The five road controls leave the ends fixed. Offset and height range from −128 to 128, width from 50% to 150%. On a river, greater depth lowers the bed. Set the dimensions and controls before adjusting the white points, as rebuilding clears these local edits.
