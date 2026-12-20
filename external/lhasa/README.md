# lhasa

Simon Howard's lhasa 0.4.0 (https://github.com/fragglet/lhasa, tag v0.4.0): the `lib/` folder only, unchanged
(`public/` holds its public headers). ISC licence: `LICENSE`, also `licenses/lhasa-ISC.txt`. The Amiga core unpacks
WHDLoad packs (`.lha`, `.lzh`) with it, in memory (`src/cores/amiga/whdload.cpp`).

`bit_stream_reader.c`, `lh_new_decoder.c`, `pma_common.c` and `tree_decode.c` are included by other sources, not built
on their own (see `external/CMakeLists.txt`).
