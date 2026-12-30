# tui.gpu

Renders a `terminal.Grid` directly onto a desktop `ui.View` without a PTY or ANSI escape-sequence round trip, and maps native window pointer/key events back to `terminal.Event`.

## Features

- `frame.blood` — `Options`, `Metrics`, `measure`, `paint` (theme-aware grid underlays, connected box-drawing strokes, batched horizontal rules, exact-cluster icon textures, and physical pixel metrics).
- `input.blood` — `Pointer`, key/modifier/mouse translation from `ui.KeyIn` and `ui.PointerIn` to `terminal.Event`.

## Font fallback and emoji

`draw` sends the original grapheme to `ui` at the grid's cell position. The next
cell never depends on the fallback font's advance. `draw_with_icons` is only
needed for application artwork, not for standard emoji.

- Linux uses Fontconfig, HarfBuzz and FreeType. Install a bitmap color font
  such as Noto Color Emoji (`fc-match emoji`). The WebGPU renderer allocates its
  RGBA atlas on the first color glyph (512², growing to at most 2048²), separately
  from the text mask. Only newly populated rows are uploaded between resizes.
- Windows uses DirectWrite's solid COLRv0 palette layers (including Segoe UI
  Emoji). COLRv1-only gradients, SVG and embedded bitmap artwork aren't rendered
  in color; an outline is used when the font supplies one.
- macOS uses the existing CoreText color path and Apple Color Emoji.

Coverage depends on installed fonts and their supported sequences. No fonts are
downloaded. Glyphs without a supported color representation use normal text fallback.

## Check & test

```sh
blood check pkg/tui/gpu/
blood test pkg/tui/gpu/
```
