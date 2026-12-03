# Textures and assets

## Put a texture on a wall

1. Choose View → Load WAD Textures and select the texture packages for the map. Press F7 to show the texture panel. Choose a WAD and click a thumbnail.
2. Press Shift+T to browse a larger gallery. Filter by name, switch WADs or show only textures used by the map. Double-click to choose a texture. Esc closes the browser.
3. Press Shift+A for the face texture tool. Right-click a face in 3D to apply the current texture. Left-click an existing face to sample its texture.
4. Shift-click a face to adjust offset, scale and rotation in Surface Properties. Apply commits the current values. Cancel returns to the last applied state.

To make a texture from an image, choose View → Import Image as Map Texture. Select a PNG, JPG or BMP and enter a texture name. GAMS creates a WAD under `gams_textures` beside the MAP. An untitled map prompts for a destination. Apply the imported texture with the face tool.

## Browse models, sprites and sounds

Open View → Map Asset Manager. Choose Add Directory and select a root containing `models`, `sprites` or `sound`. Filter the file list and select an item to see its available actions.

| Page under Tools → Assets and Preview | Use |
| --- | --- |
| Asset Manager | Filter project assets by directory or type and find their locations |
| Model Browser | Inspect an MDL model and its animations |
| WAD Browser | Browse textures inside a WAD |
| Sprite Browser | View SPR frames and animation |

Before distributing the map, check which textures were embedded and which assets need to travel with it. See [Compiler guide](compiler.md).
