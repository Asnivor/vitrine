<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The user's screen artwork

- `artwork_files.*`: finds each game's file in the folder, by the user's choice, its name or its layout, and says how.
- `artwork_pack.*`: copies what was found into another folder, without the pictures that Vitrine doesn't show.

The rules and the reasons are in [docs/screen-artwork.md](../../../docs/screen-artwork.md). Tests:
`tests/unit/host/artwork_files_tests.cpp` (`[artwork-files]`).
