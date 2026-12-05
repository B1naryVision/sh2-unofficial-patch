# Panels Drawn in the Game's Own Style (`overlaySkin`)

**Status:** Added in v0.10.0
**Affected version:** Stronghold 2 Steam v1.5.0
**Patch type:** No game-code change. A drawing layer
(`src/core/overlaySkin.cpp`, `src/core/skinRaster.cpp`) and one palette
(`src/core/overlayTheme.h`) shared by every overlay panel

---

## What changed

The patch's panels were flat blue-grey boxes in Segoe UI, each file with its own
palette. They now use the game's own menu art and font. The art is read from the
player's install at run time, and none of it is shipped:

- **Background:** dark leather.
- **Frames:** the settings screen's copper Celtic frame, or a thin gilt edge.
- **Controls:**
  - the load/save screen's maroon buttons, gilt boxes and column strips;
  - the settings screen's tick and cross switches, slider and arrows;
  - the scrolled rule from the help pages.
- **Text:** Junius, the menus' serif, in gold and cream with a drop shadow.

There are two frame styles:

| Frame | Used by | Opacity |
| --- | --- | --- |
| `SKIN_FRAME_ORNATE`: the settings screen's border, copper corners | settings panel, lobby panel | 255, 245 |
| `SKIN_FRAME_HUD`: a thin gilt edge on leather | endgame statistics, auto-market, replay viewer | 232, 240, 232 |

The panels that take over the screen get the full frame. The ones drawn over the
battlefield get the light one and stay slightly see-through, so they hide less of
the map.

## Where the art comes from

All paths are under `<game dir>\ui\`. Each file is checked for its expected size
before it is cut. A replaced or modded file therefore falls back (below) instead
of being sliced in the wrong place.

| Piece | File | Size | How it is used |
| --- | --- | --- | --- |
| Ornate frame | `settings\background_game.jpg` | 1024×768 | A compact nine-slice of the border band. Corners are 60 px. Edge samples are 64 px: top at x 480, bottom at x 100 (clear of the box along the bottom right), sides at y 352. The band stops at x 60, before the inner gold frame at x 64. The inside 26 px fade to transparent, so the band blends into the leather |
| Leather | `ingame_menus\loadsave.jpg` | 768×512 | A 384×256 crop at (180, 140), from the olive area inside the list. Mirror-tiled at the panel's scale |
| Section box, HUD frame | `ingame_menus\menu_loadsave_middle.tga` | 585×372 | 40 px corners: the outer fade, gold bevel and inner shadow. The right edge carries the list's scrollbar, so the right column is the left one mirrored. Its centre is olive at alpha 130. The HUD copy fades its inner 16 px and is drawn without the centre |
| Title plate | `ingame_menus\header.bmp` | 577×51 | Nine-slice, 14 px margins |
| Heading strip | `ingame_menus\column_title.bmp` | 319×28 | Nine-slice, 3 px margins |
| Buttons | `ingame_menus\menu_loadsave_button_{off,on,disabled}.tga` | 253×55 | Nine-slice, 8 px margins, sized from the button's height |
| Switches, boxes | `settings\toggle_{on,off,blank,blank_highlight}.bmp` | 34×35 | Tick/cross stretched; the blank one nine-sliced for value cells and the clear button |
| Arrows | `settings\scroller_{left,right}arrow.bmp` | 35×35, 34×35 | Stretched |
| Slider | `settings\slider_bar_horizontal.tga`, `slider_horizontal.bmp` | 387×23, 51×16 | Groove three-sliced (10 px ends), handle stretched |
| Divider | `general\help_spacer.png` | 562×55 | Three parts: rule, ornament (x 210..352) at its own aspect, rule |
| Font | `JUNISRG_.TTF` | — | Family `JuniusStandard` (name table, Windows/en-US) |

The kept crops come to about 1 MB of heap. They are loaded the first time any
panel paints and kept for the process.

## How it draws

Panels still paint with GDI into their 32-bit DIB (`overlayPanelBeginPaint`),
and that is still uploaded as one quad. The skin calls take that same `HDC`:

- **Finding the pixels:** each call recovers the DIB's pixels from the DC, with
  `GetCurrentObject` + `GetObject` → `DIBSECTION`, after a `GdiFlush`.
- **Compositing:** it draws the game's images straight into those pixels,
  premultiplied and bilinear-scaled.
- **No API change:** widgets and panels keep their signatures, and GDI text
  drawn afterwards lands on top of the art.

The art is composited inside the bitmap, so the whole-panel alpha still works
unchanged. The settings screen's art is opaque in any case.

Small controls (buttons, boxes, the slider) size their bevels from their own
height. Their height already comes from the font and the panel scale, so a
bevel sized this way keeps its proportions at every scale. Frames and plates
take the panel scale explicitly.

`overlayPanelFont` uses `JuniusStandard` once `AddFontResourceExW(…,
FR_PRIVATE)` has registered the file. Nothing is installed, and it disappears
with the process. Junius has a smaller x-height than Segoe UI, so it is set
12% larger (`JUNIUS_SIZE_PCT`). Every `overlayPanelText*` call draws a 1–3 px
drop shadow first, which is how the game's menus set text on leather. The
wide-string helpers (`overlayPanelTextW`, `overlayPanelDrawTextW`) replaced the
panels' direct `TextOutW`/`DrawTextW` calls so player names get it too.

## Fallback

Every piece falls back independently. A file that is missing, the wrong size or
fails to decode is drawn as a flat stand-in in the same palette: leather brown,
gold edges and maroon buttons (`THEME_FLAT_*`). Text falls back to Segoe UI.
**Layout never depends on the art.** Insets are constants (`overlaySkinFrameInset`,
`overlaySkinSectionInset`), so a fallback changes the look and never moves a
control.

## Constraints

- **Float-free, including the decoder.** The panels paint from inside the
  `EndScene` detour, a mid-function hook that may have live x87 state, and the
  images are decoded on that path the first time a panel opens. `skinRaster.cpp`
  is integer-only. stb_image's two float paths (HDR and linear light) are
  compiled out, and the JPEG decoder's colour constants fold at compile time.
  `make test` runs `skin-fpu-check`. It compiles `skinRaster.cpp` for the DLL
  and fails on any x87 or SSE mnemonic. Checked against `overlayPanel.cpp`, which
  does use floats, the same filter reports `fld`, `fstps` and so on.
- **No new imports.** The release workflow allows only ADVAPI32, GDI32, KERNEL32,
  MSVCRT, SHELL32, USER32 and WINMM, which rules out WIC (ole32) and GDI+. The
  leather exists only as JPEG or PNG, so a decoder had to be vendored:
  [stb_image](https://github.com/nothings/stb) v2.34 (public domain / MIT),
  `src/third_party/stb_image.h`, cut down to JPEG, PNG, TGA and BMP. It has no
  stdio, no SIMD, no thread-locals and no asserts: a malformed file fails the
  decode instead of aborting the game. The import table is unchanged.
  `GdiFlush`, `GetCurrentObject`, `GetObjectW`, `AddFontResourceExW` and
  `GetModuleFileNameW` all come from DLLs it already listed.
- **Wide paths.** The game directory comes from `GetModuleFileNameW` and is
  opened with `CreateFileW`, because a Steam library can sit under a non-ASCII
  user name.

## Investigation notes

- **`GetObject` reports a positive `biHeight` for a top-down DIB section.** The
  first version honoured the sign to support bottom-up bitmaps and drew every
  image upside down, with each panel's controls mirrored into the other half of
  the panel. The orientation cannot be read back, so the skin requires top-down
  bitmaps, which is what `overlayPanelBeginPaint` creates.
- **The TGAs' magenta is real alpha**, not a colour key. The load/save box's
  centre is olive at alpha 130, designed to sit over the leather of
  `loadsave.jpg`.
- **The settings backgrounds are opaque full screens.** The frame's dark edge is
  vignette, not transparency, so the band is feathered inwards rather than cut
  out.

## Testing

- `make test` builds `tests/skin-tests` under ASan/UBSan. It covers:
  - decoding, including RLE TGA and bad input;
  - exact 1:1 copies and flips;
  - premultiplied compositing;
  - clipping against a sentinel border;
  - bottom-up strides;
  - extreme scale ratios, nine-slice corners, mirror tiling, feathering and
    blending.

  With the game installed (`SH2_DIR`, or the default Steam path), it also
  decodes every file in the table above and checks its size.
- `make skin-preview` builds `tools/skin-preview/skin-preview.exe`. It paints
  sample panels with the shipped skin, widget and text code into `.bmp` files,
  so a change to the look can be judged without starting the game:

  ```bash
  tools/skin-preview/skin-preview.exe 'C:\Games\Steam\steamapps\common\Stronghold 2' "$(wslpath -w <dir>)"
  ```

- In game:
  1. Open each panel (settings, lobby, auto-market, a replay and its viewer,
     the endgame statistics) at 1080p and at a small and a large `[ui] Scale`.
  2. Confirm that clicks still land on the controls.
  3. With `ui\settings\toggle_on.bmp` renamed away, confirm the switch falls
     back and nothing moves.

## Multiplayer Compatibility

**Safe for version mismatch.** It only draws. No command is posted, no game
memory is read or written beyond the panels' own bitmaps, and the simulation is
untouched. It is not a match rule and has no effect on replays.
