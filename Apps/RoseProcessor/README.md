# RoseProcessor (Tactility app)

A small native SDK app that edits Markdown as a rendered WYSIWYG document. Headings, bold,
italic, lists, quotes, code and links are drawn with the **Gfx** library into an off-screen
canvas; LVGL owns the window, toolbar, file dialogs and the on-screen keyboard. Raw Markdown
markers are never shown while editing.

Documents live in `/sdcard/documents` and use `.md` files.

## Features

- The title bar holds the formatting glyphs: `H¹` cycles H1/H2/H3, `B` toggles bold, `/I`
  toggles italic, `•` cycles bullet/numbered lists. The overflow menu has New, Open, Save,
  Save as, plus Quote, Code and Link. Unsaved changes are confirmed before discarding.
- Formatting applies to the current line/block; press Enter to insert the next block.
- Caret keys behave like a normal `lv_textarea`: Left/Right cross block boundaries and
  Backspace/Delete join blocks, so editing flows as one continuous document.
- Tap a line in the document to edit it. The caret is drawn by Gfx.
- Bold uses Gfx's `FONT_DISPLAY` face; italic uses `TextStyle::oblique`, a glyph shear added to
  the vendored Gfx library, so no extra bitmap fonts are needed.
- Colours: headings (amber/cyan), quotes (dimmed + bar), code (cyan on a dark panel), links
  (green + underline).
- Markdown round trip: `#`/`##`/`###`, `-`, `1.`, `>`, fenced code, `**bold**`, `*italic*`,
  `` ``mono`` `` and `[text](url)`.

## Layout

```
Apps/RoseProcessor/
  Libraries/Gfx/            # vendored from TactilityApps; Apache-2.0, licenses in Licenses/
  manifest.properties
  CMakeLists.txt / icon*.svg
  main/
    CMakeLists.txt
    Source/
      WordProcessor.cpp     # app lifecycle, toolbar, dialogs, input
      Document.h/.cpp       # block model + Markdown parse/serialize
      CanvasView.h/.cpp     # Gfx rendering into the LVGL canvas
      SpellCheck.h/.cpp     # on-device spell checking
      SystemFont.h/.cpp     # cached system font metrics
```

The app keeps the document as a list of blocks in memory. `Document` converts that list to and
from Markdown. `CanvasView` lays out each block with Gfx word wrapping into an off-screen
`PixelBuffer`, then blits it into the `lv_canvas` buffer while holding the LVGL lock — the same
lock-and-blit pattern the Terminal renderer uses, so LVGL never flushes a half-drawn frame.

## Fonts and the font cache

Gfx is a direct-to-display renderer outside LVGL, so it does **not** use Tactility's integrated
font cache. That cache holds binfont glyphs for the system text/icon fonts, keyed by size and
bpp, and is consumed by LVGL; an external SDK app can't reach that internal glyph data.

Gfx instead draws from its own bundled 1bpp bitmap faces (`FONT_5X7`, `FONT_8X8`, `FONT_8X16`,
`FONT_DISPLAY`) through `gfx::Surface`, using integer `TextStyle::scale` for size. It also needs
formatting the cached fonts don't provide: the bold display face, RGB565 colours per run, and the
new oblique shear for italic.

To keep sizes consistent with the rest of the UI, the app derives the Gfx scale from
`lvgl_get_text_font_height(FONT_SIZE_DEFAULT)`. Body text is then visually the same size as the
cached system font without ever using it directly.

## Build

The app targets SDK `0.11.0-dev`. From the repository root, with ESP-IDF v6.1 exported:

```sh
export TACTILITY_SDK_PATH="$HOME/.tactility"
./tt app build --path Apps/RoseProcessor
```

The package is `Apps/RoseProcessor/build/com.oneill.roseprocessor.app` and supports
`m5stack-tab5` (`esp32p4`) and `lilygo-t-watch-ultra` (`esp32s3`).

## Install

```sh
./tt app install Apps/RoseProcessor/build/com.oneill.roseprocessor.app --host <device-ip-or-host>
```

Or push the package to the SD card and install it from the Files app. It appears in the launcher
as **RoseProcessor**.
