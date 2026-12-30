# latex — Unicode math for text views

`latex.render` renders one TeX math **body**, without delimiters. It uses the
existing `math.tex` parser and symbol tables. There is no font, FFI, process,
filesystem, or Markdown dependency. The result is plain text; escape it before
inserting it into markup. Delimiters and prose are the caller's responsibility.

```blood
let source = r"x^2 + y_1 = \alpha"
let label = latex.render(source) ?? source  // x² + y₁ = α
```

This is a compact, linear view, not typesetting. `\frac{a+b}{c}` becomes
`(a + b)/c`, `\sqrt{x}` becomes `√x`, and `x^{abc}` becomes `x^(abc)`
when a complete Unicode script alphabet isn't available. Matrix columns use
commas and rows use semicolons. Font and color styling are not reproduced.

`None` means keep the source, e.g. on parse errors, unsupported structures
such as overlays, or budget exhaustion (4096 input bytes, parser depth 32,
2048 nodes, 256 matrix cells). No user-defined macros or document commands.
