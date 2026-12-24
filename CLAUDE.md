# Working in this repository

- Version 2 of the UI is built on the `v2` branch. Read `docs/v2-guide.md` before touching `ui/`, a mockup or an asset; it wins over `docs/design.md` for anything visible.
- `docs/architecture.md` sets the layers: `ui/` (LVGL), `core/` (portable, tested, no LVGL), `platform/`.
- Build and test commands are in `simulator/README.md`. Run the tests before calling work done.
- The approved design is the Graphite mockup, kept outside this repository. Never add mockup files here. A new or changed screen is approved as a mockup before it is built.
- Never commit secrets, and never mention paths or files outside this repository.
