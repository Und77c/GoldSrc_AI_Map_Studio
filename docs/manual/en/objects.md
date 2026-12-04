# Editing objects and inspecting a map

Click a map view and press Shift+S for the selection tool. Click an object to select it. Ctrl-click to select several solids. Drag inside the selection to move it. In a 2D view, drag a white edge handle to resize along one axis or a corner handle to resize along two. Alt+Enter opens Object Properties. Ctrl+Q clears the selection.

| Task | How |
| --- | --- |
| Copy or cut and place | Press Ctrl+C or Ctrl+X, then Ctrl+V. Move the preview to the target grid position and click. Esc cancels placement. |
| Make several copies | Ctrl+D duplicates one grid step to the right. Ctrl+Shift+V opens Paste Special for a count, offset and rotation per copy. |
| Transform | Ctrl+M opens numeric movement, rotation and scaling. Ctrl+R rotates counterclockwise by 90°. Ctrl+Shift+R rotates clockwise. |
| Group | Select several solids and press Ctrl+G. Selecting one now selects the group. Ctrl+U ungroups it. |
| Hollow or carve | Select the outside shape and press Ctrl+H to specify wall thickness. To cut an opening, overlap the wall with a cutter, select only the cutter and press Ctrl+Shift+C. |
| Delete and undo | Del removes selected objects. Ctrl+Z undoes the last change. Redo reapplies it. |

## Draw a freehand brush

Choose the block tool, then **Basic geometry → Freehand**. Hold the left mouse button and draw in a 2D view. The blue stroke traces the path and a yellow outline shows its width and thickness. An open stroke makes a wall. Bring the pointer within 10 screen pixels of the start to close the outline. Choose the fill mode for a solid footprint or the wall mode for an open center. Adjust thickness and line width before pressing Enter. Esc discards the preview and Ctrl+Z undoes the whole stroke.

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
