# Toolbars

Hover over an icon to read its name. The Map toolbar runs across the top, the View toolbar contains the grid step and fit button, and the mapping tools run down the left. In a narrow window, click » at the end of a toolbar to reach hidden buttons.

## Map toolbar, from left to right

| Controls | Use |
| --- | --- |
| New, Open, Save As, Repeat Export | Use the paper, folder and disk icons to create, open or save a map. Repeat Export reuses the last copy directory. |
| Grid, snap and layout | Toggle 2D grid lines, world units on 3D surfaces (P), grid snapping and the UV coordinate grid. The next controls load or save the default layout. |
| Align, flip and rotate | Select multiple solids to align their edges in the active 2D view. Flip around the selection center or use the curved arrows to rotate in 90° steps. |
| Carve, hollow, merge and group | Carve subtracts the cutter. Hollow makes walls of a chosen thickness. Convex Merge fills the space between selected solids in the same entity. Group makes solids move together. Enable iG to pick an individual group member. |
| Hide, isolate and cordon | H hides selected objects, Ctrl+Shift+H shows only the selection and U restores hidden objects. The cordon sets six bounds along X, Y and Z. The F9 visible-objects option uses these display choices for the build. |
| Clipboard and box selection | Cut, copy and paste with the scissors and neighboring buttons. Center tests object centers in a box selection. 2D confirms a dragged box automatically. 3D selects while dragging the left button. |
| Partial box selection | Drag from empty space in a 2D view. A narrow box can select brushes by crossing their edges. Enable center-only selection to require the center inside the box. |
| Texture lock and axes | TL locks textures when moving or rotating, SL when scaling, and UV lock when moving vertices. Axis chooses face or world alignment for new solids. |
| Vertex editing | Convex keeps vertices on the convex boundary. Merge Faces combines coplanar faces. Weld joins coincident vertices. |
| Build and display | The play triangle opens F9. Display options show masked textures, entity transparency, target links, models in 2D, the sky and animated textures or transparency effects. |
| Helper solids | ND, HI, CL and TR filter NODRAW/NULL, HINT, CLIP and TRIGGER. Check these and the cordon if an object disappears or cannot be selected. |
| Special texture transparency | Click the overlapping panes next to α to draw CLIP, PLAYERCLIP, MONSTERCLIP, AAATRIGGER, TRIGGER, HINT, SKIP, NULL, NODRAW at 50% opacity in the 3D editor. You can still pick these faces. Click again to restore them. GAMS remembers this setting after restart. |
| Undo and navigation | Use the end arrows to undo or redo. The next button returns to the map. |

## Left mapping toolbar

| Tool | Operation |
| --- | --- |
| Select/Move, Zoom, Camera | Click to select and drag to move. With Zoom, left-click to zoom in and right-click to zoom out. Drag the camera direction in a 2D view. |
| Point Entity, Block | Choose an entity class and click the grid, or choose a solid shape, drag its outline and press Enter. |
| Texture Application Mode, Sample Face Texture, Place Decal | Sample or apply a texture in 3D. The eyedropper reads the hit face. The decal tool places a decal entity at the hit point. |
| Clip, Vertex Edit | Select a solid, draw a cut line, choose a side and press Enter. In vertex mode drag corners or edge handles. |
| Path | Click two to eight nodes in the grid. Enter creates linked path points and Esc discards the path. |

## View and optional toolbars

The View toolbar sets the snap step. The bracket keys change it one step at a time. Toggle grid lines, entity names and helper solids here. **Fit map** shows the entire map and F5 starts walk preview.

Under Window → Toolbars and Panels, enable the Transform toolbar for numeric transforms and both 90° rotations. The Object Operations toolbar groups, ungroups, hollows, carves, binds, detaches and links objects. Tool windows can be moved alongside the map.
