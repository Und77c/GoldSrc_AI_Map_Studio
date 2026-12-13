# Textures and assets

## Put a texture on a wall

1. Choose View → Load WAD Textures and select the texture packages for the map. Press F7 to show the texture panel. Choose a WAD and click a thumbnail.
2. Press Shift+T to browse a larger gallery. Filter by name, switch WADs or show only textures used by the map. Double-click to choose a texture. Esc closes the browser.
3. Press **Shift+A**. In the default **Sample Texture and Select** mode, left-click a face to sample its texture and mapping. Right-click a face to apply the current texture.
4. Ctrl-click to toggle individual faces. Shift-click selects every face on the brush. Ctrl+Shift-click toggles the entire brush. Adjust offset, scale and rotation in Surface Properties. Apply commits your changes. Cancel returns to the last applied state.

The two NULL modes act on the brush you click. **Apply NULL to Clicked Face** changes just that face. **Apply NULL to Other Faces of This Brush** leaves that face intact and changes all other faces on the same brush.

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
| Sound Browser | Inspect the WAV waveform, duration, sample rate and loop point |

Before distributing the map, check which textures were embedded and which assets need to travel with it. See [Compiler guide](compiler.md).

## Set up texture lighting

Press **Shift+S**, right-click a lamp surface in 3D and choose **Texture lighting (RAD)…**. The same command is available in the F7 texture panel and in normal mode in F9. Adjust the color and brightness in the preview. All surfaces with the same texture name share these settings. Set brightness to 0 to turn off emission.

Choose **0** bounces for direct light only, **1** for quick color adjustments, or **2–8** to preview more reflections. Save writes all edited colors, brightness values and the bounce count to the project RAD file. Without a project RAD file, GAMS uses a file next to the saved MAP, such as `hall.rad` for `hall.map`. Projects sharing a RAD file also share the changes. Cancel discards the current adjustments.

Enable Normal or Extra sampling for LIGHT (RAD) in F9. The saved count takes priority over an older `-bounce` setting in Expert mode. Check the baked result after building.

## Replace textures in bulk

In Surface Properties, choose **Replace…**. By default the search matches full names on visible brushes throughout the map, ignoring case. Limit the search to selected solids or include hidden objects as needed. Use **Only mark matching objects** to check the scope first.

For example, searching for `WALL` and replacing it with `TRIM` can turn `WALL_A` into either `TRIM` (replace the entire name) or `TRIM_A` (replace matching text only). A scale factor of 2 doubles both texture scales. Ctrl+Z undoes the whole replacement.

## Sprite preview messages

Open an SPR in Object Properties or Tools → Assets and Preview → Sprite Browser. A file named `.spr` that contains an IDST v10 model opens as a model. Drag to rotate and scroll to zoom. Open a regular sprite to resume frame playback.

Extra bytes after the last frame are ignored in the preview. The original stays unchanged. Truncated data, invalid indices and invalid frame sizes still cause errors. Placement and build checks can reject files that the preview can display.

## Loop ambient sound

1. Choose Tools → Assets and Preview → Sound Browser → **Open WAV…**, or double-click a WAV in Asset Manager. Double-click another file in the left pane to switch tracks.
2. Choose **Loop from start**, then **Play**. The white line follows playback. The yellow line marks where playback resumes at the end. To keep an intro, click the waveform and choose **Use playhead**, or enter a sample frame number.
3. **Loop preview** only controls playback. **Save looped copy…** writes the cue to a new WAV. It updates only the first cue, preserving any others. It leaves existing files and the map unchanged.
4. For `sound/ambience/wind_loop.wav`, set the `ambient_generic` field `message` to `ambience/wind_loop.wav`. Clear flag 32 (**Not Toggled**, called **Is NOT Looped** in some FGDs). Refresh the asset index to see the new file.

Use mono PCM WAV at 11025 or 22050 Hz with the loop starting at frame 0. The browser does not transcode, smooth the loop or simulate a mod. Check nonzero cues in the target game.
