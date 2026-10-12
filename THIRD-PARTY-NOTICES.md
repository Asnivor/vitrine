# Third-party notices

Vitrine is licensed under GPL-3.0-or-later (see `LICENSE`). It incorporates, links or ships the
components listed below, each under its own licence. See `docs/licensing.md` for the policy.

## Vendored source (in this repository)

| Component | Upstream | Licence | Files in Vitrine |
|---|---|---|---|
| BizHawk / AIHawk (C# source, ported to C++) | AIHawk `src/` (BizHawk fork) | MIT, `Copyright (c) BizHawk team` (`licenses/BizHawk-MIT.txt`) | `src/host/audio_rate_controller.*` (SoundOutputProvider), `src/host/rewind/rewinder.*` (ZwinderBuffer design), `src/host/movie/input_log.*` (Bk2MnemonicLookup, Bk2 log format), `src/host/movie/movie_session.*` (MovieSession behaviour). ZXHawk/CPCHawk code is the user's own work. |
| RmlUi SDL3 platform layer and SDL_GPU renderer | RmlUi 6.3, `Backends/` (github.com/mikke89/RmlUi, tag `6.3`) | MIT (`external/rmlui_sdl_gpu/LICENSE.txt`) | `external/rmlui_sdl_gpu/**` |

## Shipped data files (not compiled into the program)

| Component | Upstream | Licence | Files in Vitrine |
|---|---|---|---|
| Inter typeface (Regular, Medium, SemiBold, Bold, Display Bold) | Inter 4.1 (github.com/rsms/inter, release `v4.1`) | SIL Open Font License 1.1 (`ui/fonts/inter/OFL.txt`) | `ui/fonts/inter/*.ttf` |

## Libraries linked via vcpkg (`vcpkg.json`)

| Component | Licence | Used for |
|---|---|---|
| SDL3 | zlib | window, input, audio, GPU (GUI) |
| SDL3_image | zlib | UI image loading (GUI) |
| libpng | libpng licence | PNG decoding, via SDL3_image (GUI) |
| zlib | zlib | compression, via libpng/FreeType (GUI) |
| RmlUi | MIT | user interface (GUI) |
| FreeType | FreeType License (FTL) | font rendering, via RmlUi (GUI) |
| bzip2, Brotli | bzip2 licence, MIT | via FreeType (GUI) |
| robin-hood-hashing, itlib | MIT | via RmlUi (GUI) |
| nlohmann/json | MIT | settings JSON, run records |
| Catch2 | BSL-1.0 | tests only, not distributed |
