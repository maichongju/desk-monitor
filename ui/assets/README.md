# Generated assets

Everything here except `glyphs.h` is written by `tools/gen_assets.py` and committed, so a build does not need Python. Run `python tools/gen_assets.py` after changing the artwork, the font or the font budget.

Version 1 and version 2 stand side by side until the last version 1 page is gone.

- Version 2 fonts (`font_medium_*`, `font_semibold_*`): the nine text styles of `docs/v2-guide.md`, about 442 KB. The 320 px digits are stored at 2 bits per pixel, where they look the same as at 4 bits and take half the room. `ui/style.h` pairs each font with its letter spacing.
- Version 1 fonts (`font_light_*`, `font_regular_*`): the font budget of `docs/design.md`, about 296 KB.
- The face is Archivo (SIL Open Font License 1.1), Latin letters only; pass `--font-file` to build from another variable font.
- Icons (`icon_*`): alpha masks tinted at run time. Version 2 uses 24, 36 and 72 px (33, 74 and 295 KB); 20 px and the two single large ones are version 1's.
- Glyphs (`glyph_*`): the 11 weather glyphs of version 1. The large one is layered for animation; the hourly (48 px) and daily (36 px) ones are single images. Version 2 draws its weather pictures by code.
