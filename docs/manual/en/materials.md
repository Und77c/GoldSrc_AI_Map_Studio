# Textures and assets

## Put a texture on a wall

1. Choose View → Load WAD Textures and select the texture packages for the map. Press F7 to show the texture panel. Choose a WAD and click a thumbnail.
2. Press Shift+T to browse a larger gallery. Filter by name, switch WADs or show only textures used by the map. Double-click to choose a texture. Esc closes the browser.
3. Press **Shift+A**. In the default **Sample Texture and Select** mode, left-click a face to sample its texture and mapping. Right-click a face to apply the current texture.
4. Ctrl-click to toggle individual faces. Shift-click selects every face on the brush. Ctrl+Shift-click toggles the entire brush. Adjust offset, scale and rotation in Surface Properties. Apply commits your changes. Cancel returns to the last applied state.

The two NULL modes act on the brush you click. **Apply NULL to Clicked Face** changes just that face. **Apply NULL to Other Faces of This Brush** leaves that face intact and changes all other faces on the same brush.

Press Shift+T, choose Add Image, then select a PNG, JPEG or BMP up to 32 megapixels. Check the preview and any changes to size, colors or transparency. Each side is rounded to a multiple of 16 within 16–512 pixels. Choose Convert and add to select the texture.

Auto-detect checks the filename prefix and transparency. You can also choose a type yourself. Regular textures use up to 256 colors. Water (`!`) reserves two colors for underwater fog color and density. Try a seamless 128 × 128 tile. Masked textures (`{`) use 255 colors plus transparency. Use a transparent PNG or select Masked texture and enable pure blue removal (RGB 0, 0, 255). After resizing, pixels with alpha below 128 disappear. The rest are opaque. The checkerboard shows cutouts.

In Surface Properties, the current-texture list shows recently applied textures first, followed by other textures used in this map. Choose a WAD to limit the list to that package.

Saving `123.map` combines imported images into `123.wad` beside the map. Ctrl+S saves your changes. GAMS backs up the MAP and the verified custom WAD separately when each changes. Other WADs and damaged packs cannot be overwritten. Keep the MAP and WAD together when moving them.

For example, put `demo.rmf` beside `art.wad`, with models under `demo/models/` and sounds under `demo/sound/`. Open the RMF, or select the enclosing directory under **View → Load Map Asset Directory**. Press Alt+F3 to see missing paths and the entities that reference them. If part of a WAD is damaged, its readable textures can still be previewed.

## Browse models, sprites and sounds

Open View → Map Asset Manager. Choose Add Directory and select a root containing `models`, `sprites` or `sound`. Filter the file list and select an item to see its available actions.

Paste an indexed file path to select it. Click Show in folder or double-click the path column to select the file in Windows Explorer. Copy path copies the selected candidate's full path. Textures point to their WAD. Open in browser expands the file tree for models, sprites and sounds. If the scan exceeds 2 GiB, files marked Path only are read when opened.

| Page under Tools → Assets and Preview | Use |
| --- | --- |
| Asset Manager | Filter project assets by directory or type and find their locations |
| Resource Browser → Model · MDL | Inspect a model and its animations |
| WAD Browser | Browse textures inside a WAD |
| Resource Browser → Sprites · SPR | View frames and animation |
| Resource Browser → Sounds · WAV | Inspect the waveform, duration, sample rate and loop point |
| Resource Browser → Skyboxes | Inspect the six faces in `gfx/env` |

Apply your game or mod directory in F2 to update all four tabs. Choose folder in Resource Browser temporarily switches folders for that window.

Before distributing the map, check which textures were embedded and which assets need to travel with it. See [Compiler guide](compiler.md).

## Set up texture lighting

Press **Shift+S**, right-click a lamp surface in 3D and choose **Texture lighting (RAD)…**. The same command is available in the F7 texture panel and in normal mode in F9. Adjust the color and brightness in the preview. All surfaces with the same texture name share these settings. Set brightness to 0 to turn off emission.

Choose **0** bounces for direct light only, **1** for quick color adjustments, or **2–8** to preview more reflections. Save writes all edited colors, brightness values and the bounce count to the project RAD file. Without a project RAD file, GAMS uses a file next to the saved MAP, such as `hall.rad` for `hall.map`. Projects sharing a RAD file also share the changes. Cancel discards the current adjustments.

Enable Normal or Extra sampling for LIGHT (RAD) in F9. The saved count takes priority over an older `-bounce` setting in Expert mode. Check the baked result after building.

## Replace textures in bulk

In Surface Properties, choose **Replace…**. By default the search matches full names on visible brushes throughout the map, ignoring case. Limit the search to selected solids or include hidden objects as needed. Use **Only mark matching objects** to check the scope first.

For example, searching for `WALL` and replacing it with `TRIM` can turn `WALL_A` into either `TRIM` (replace the entire name) or `TRIM_A` (replace matching text only). A scale factor of 2 doubles both texture scales. Ctrl+Z undoes the whole replacement.

## Sprite preview messages

Open an SPR in Object Properties or Tools → Assets and Preview → Resource Browser → Sprites. A file named `.spr` that contains an IDST v10 model opens as a model. Drag to rotate and scroll to zoom. Open a regular sprite to resume frame playback.

Extra bytes after the last frame are ignored in the preview. The original stays unchanged. Truncated data, invalid indices and invalid frame sizes still cause errors. Placement and build checks can reject files that the preview can display.

## Loop ambient sound

1. Choose Tools → Assets and Preview → Resource Browser → Sounds → **Open WAV…**, or double-click a WAV in Asset Manager. Click another file in the left pane to switch tracks.
2. Choose **Loop from start**, then **Play**. The white line follows playback. The yellow line marks where playback resumes at the end. To keep an intro, click the waveform and choose **Use playhead**, or enter a sample frame number.
3. **Loop preview** only controls playback. **Save looped copy…** writes the cue to a new WAV. It updates only the first cue, preserving any others. It leaves existing files and the map unchanged.
4. For `sound/ambience/wind_loop.wav`, set the `ambient_generic` field `message` to `ambience/wind_loop.wav`. Clear flag 32 (**Not Toggled**, called **Is NOT Looped** in some FGDs). Refresh the asset index to see the new file.

Use mono PCM WAV at 11025 or 22050 Hz with the loop starting at frame 0. The browser does not transcode, smooth the loop or simulate a mod. Check nonzero cues in the target game.

## Save As and remove imported textures

When you save 123.map, even unused imports go into 123.wad. Ctrl+S backs up a changed pack as 123.wad.bak, then 123.wad.1.bak. With one custom pack, Ctrl+Shift+S in the same folder shares that pack between both maps. Save in a new folder for an independent copy. A name collision with different content stops the merge. Choose another name such as my_tiles.wad if the destination is occupied. Ordinary or invalid WADs are protected.

In Shift+T, clear the used-only filter. Mark matching faces, replace them and cancel any pending preview that uses the texture. Remove the import, close the browser and press Ctrl+Z to undo if needed. Removing it from the list leaves the source image and saved pack intact. Older single-image packs under gams_textures require a matching local import record.
