# tui.gpu

Renders a `terminal.Grid` directly onto a desktop `ui.View` without a PTY or ANSI escape-sequence round trip, and maps native window pointer/key events back to `terminal.Event`.

## Features

- `frame.blood` — `Options`, `Metrics`, `measure`, `paint` (theme-aware grid underlays, connected box-drawing strokes, batched horizontal rules, exact-cluster icon textures, and physical pixel metrics).
- `input.blood` — `Pointer`, key/modifier/mouse translation from `ui.KeyIn` and `ui.PointerIn` to `terminal.Event`.

## Check & test

```sh
blood check pkg/tui/gpu/
blood test pkg/tui/gpu/
```
