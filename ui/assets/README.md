# Generated assets

Everything here except this file is written by `tools/gen_assets.py` and committed, so a build does not need Python. Run `python tools/gen_assets.py` after changing the artwork, the font or the font budget.

- Fonts (`font_medium_*`, `font_semibold_*`): the nine text styles of `docs/v2-guide.md`, about 442 KB. The 320 px digits are stored at 2 bits per pixel, where they look the same as at 4 bits and take half the room. `ui/style.h` pairs each font with its letter spacing.
- The face is Archivo (SIL Open Font License 1.1), Latin letters only; pass `--font-file` to build from another variable font.
- Icons (`icon_*`): alpha masks tinted at run time, at 24, 36 and 72 px (about 233 KB).

Weather pictures are not images: `ui/weather_picture.c` draws them.
