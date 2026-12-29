# Provenance

Everything here is our own work or generated from it, except what this table names.

| What | Source | Licence |
| --- | --- | --- |
| `assets/city/*` | the city export shipped with [OpenCityBevy](https://github.com/kblood/OpenCityBevy) 0.5.82 (`opencity.city-export.v1`) | MIT |
| `assets/*` (the other folders) | copied from OpenCityBevy 0.5.82. Its own table is kept as `assets/PROVENANCE-OpenCityBevy.md`; several folders have their own `PROVENANCE.md` | as written there |
| The game rules in `src/` | a port of the Rust code of OpenCityBevy to Blood | MIT OR Apache-2.0, as there |
| `native/third_party/stb_vorbis.c` | [nothings/stb](https://github.com/nothings/stb) at `21866938dc8288aec83f31bb02e655a0d3847cd7` | MIT or public domain (see the end of the file) |

The window, graphics and sound code in `native/` is our own and links only against libraries that come with Windows.
The compiler is [Blood](https://github.com/anomalyco/blood) and is not part of this repository.
