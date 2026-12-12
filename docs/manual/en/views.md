# Views, walking and window layouts

View → Show Entire Map fits the map in view. Select an object and press Ctrl+E to center it in 2D or Ctrl+3 to center it in 3D. If group 3 or 4 exists, its shortcut takes priority over Ctrl+3 or Ctrl+4 in the viewport. Use the View or Window menu for the original command. Click the map window to continue editing while a tool is open.

In 2D, drag with the middle mouse button or hold Space and drag with the left button to pan. Scroll to zoom. Click the view name or choose Window → Current View Type to switch between top (XY), side (XZ), front (YZ) and perspective views. Perspective supports wireframe, solid, textured and shaded textured display.

F5 starts a walk through the current draft. Use WASD to move, the mouse to look, Space to jump, Ctrl to crouch, E to use a button and Esc to return. Change these bindings in Configure GAMS → 3D View. See [Textures and assets](materials.md) for WAD and image commands.

Press **Tab** to pause and open the controls. Choose a map spawn or enter the player’s center coordinates (X, Y, Z), yaw and pitch. The center of a standing player is usually 36 units above the floor. Choose **Set Spawn and Teleport** to go there immediately. Press **R** to return there later or choose **Restore Default Spawn** to reset it.

Use **1–5** to choose a checkpoint slot. **K** overwrites that slot. **L** restores the saved position, viewing direction and movement mode, and resets velocity. Doors, lights and other mechanisms keep their current state. Checkpoints and the custom spawn remain available after you leave F5 and edit the map. They are cleared when you switch documents or close the current one. Nothing is written to the map.

Press **V** to switch between walking and free flight. In flight, WASD moves relative to the camera, Space ascends, Ctrl descends and Shift slows you down. Set the speed in the Tab panel. You can pass through walls while the simulation is paused. Move into open space before pressing V again, or press R to return to spawn. If a custom movement key overrides a shortcut, use the corresponding panel button.

| Task | How |
| --- | --- |
| Restore the map window | Click Restore at the right end of the menu bar to put all four views in one window. Drag its title bar to move it or its border to resize it. Double-click the title bar to maximize it. After minimizing the view, use Window → Maximize / Restore Map Window to show it again. |
| Open several maps | Press Ctrl+O and select multiple files. Each map opens in its own child window inside the same application window. Use Window → Open maps to switch. F9 compiles the draft in that window. |
| Enlarge one view | Click it and press Shift+Z. Press again to restore. Drag splitters to resize views. Ctrl+4 makes all four equal. |
| Add a view | New Window uses the current projection. New Independent View lets you choose one. The windows show the same map and can be tiled, cascaded or closed individually. |
| Switch windows | Ctrl+Tab moves forward and Ctrl+Shift+Tab moves back. Switch to Window also lists open views by name. |
| Toggle full screen | F11 toggles the entire application. Shift+Z enlarges one view. |
| Restore a panel | Open Window → Toolbars and Panels. F6 toggles objects, F7 textures, F8 display filters and Alt+F3 compiler messages. |
| Save a layout | Save as Default Layout stores the arrangement. Load it on demand or enable loading when a map opens. Restore Initial Four-View Layout resets the arrangement. |

To inspect a wall up close, select it, press Ctrl+3, click the perspective view and press Shift+Z. Press Shift+Z again to return.
