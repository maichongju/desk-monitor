# Generated assets

Everything here except `glyphs.h` is written by `tools/gen_assets.py` and committed, so a build does not need Python. Run `python tools/gen_assets.py` after changing the artwork, the font or the font budget.

- Fonts (`font_*.c`, `.bin`): the font budget of `docs/design.md` (206 px Home clock, 112 and 56 light, 30, 24 and 20 regular), about 231 KB in total. The face is Archivo (SIL Open Font License 1.1, as in the mockups), Latin glyphs only; pass `--font-file` to build from another variable font.
- Icons (`icon_*`): 20 and 24 px alpha masks tinted at run time.
- Glyphs (`glyph_*`): the 11 weather glyphs, style A. The large one is layered for animation; the hourly (48 px) and daily (36 px) ones are single images.
