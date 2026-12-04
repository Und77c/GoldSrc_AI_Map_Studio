# Textures and assets

## Put a texture on a wall

1. Choose View → Load WAD Textures and select the texture packages for the map. Press F7 to show the texture panel. Choose a WAD and click a thumbnail.
2. Press Shift+T to browse a larger gallery. Filter by name, switch WADs or show only textures used by the map. Double-click to choose a texture. Esc closes the browser.
3. Press Shift+A for the face texture tool. Right-click a face in 3D to apply the current texture. Left-click an existing face to sample its texture.
4. Shift-click a face to adjust offset, scale and rotation in Surface Properties. Apply commits the current values. Cancel returns to the last applied state.

Press Shift+T, choose Add Image, then select a PNG, JPEG or BMP up to 32 megapixels. Check the output dimensions and choose Convert and add. Each side is rounded to a multiple of 16 within 16–512 pixels. The WAD supports 256 colors, including one reserved for transparency when needed. The browser selects the new texture.

In Surface Properties, the current-texture list shows recently applied textures first, followed by other textures used in this map. Choose a WAD to limit the list to that package. Imported images are stored in a WAD under `gams_textures` in the selected directory.

For example, put `demo.rmf` beside `art.wad`, with models under `demo/models/` and sounds under `demo/sound/`. Open the RMF, or select the enclosing directory under **View → Load Map Asset Directory**. Press Alt+F3 to see missing paths and the entities that reference them. If part of a WAD is damaged, its readable textures can still be previewed.

## Browse models, sprites and sounds

Open View → Map Asset Manager. Choose Add Directory and select a root containing `models`, `sprites` or `sound`. Filter the file list and select an item to see its available actions.

| Page under Tools → Assets and Preview | Use |
| --- | --- |
| Asset Manager | Filter project assets by directory or type and find their locations |
| Model Browser | Inspect an MDL model and its animations |
| WAD Browser | Browse textures inside a WAD |
| Sprite Browser | View SPR frames and animation |

Before distributing the map, check which textures were embedded and which assets need to travel with it. See [Compiler guide](compiler.md).
