# IQ 151, Ondra, Juku and A 5105: progress

Working document of branch `cl/easta`; removed in its last commit.

**Taken unchanged from other branches:** `src/cores/shared/flux_station.*` (cl/z80eu), `src/devices/cpu/i8080/*` with the
8259's acknowledge (cl/ussr2).

**Done:** research for the IQ 151; its tape texts, disk image reader; `shared/upd765_station`.

**Next:** the IQ 151's machine, then the Ondra's first stage, then the first build.

**Every slot's file types** go into the media tool in the same change (`tests/unit/media/slot_tests.cpp`).

## Paused 2026-12-23 (until the coordinator writes)

The IQ 151's machine (`src/cores/iq151/`: keyboard, video, timing, `iq151.cpp`) is written but registered nowhere and never
compiled.

Next step:
1. Move `src/cores/iq151/text_tape.{h,cpp}` to `src/devices/storage/tape/formats/iq151_tape/` (the media tool must read it
   too), and add a reader of the Intel hex in such a text, for the tape's file list. README and tests with it.
2. Register the core: CMake (shared `flux_station`, `upd765_station`; `iqd`; `iq151_tape`; `vitrine_iq151`),
   `registry.cpp`, tests, `formats.cpp` (iqd; hex, mon, txt, bas), `machine_tapes.cpp`, `recognise.cpp`, `loading.cpp`,
   `monitors.cpp`, `ui.cpp`, `theme.rcss`, documents, notices, card.
3. The Ondra's first stage, then the first request for a build.
