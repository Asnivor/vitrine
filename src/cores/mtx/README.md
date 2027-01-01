# Memotech MTX core

The Memotech MTX500, MTX512 and RS128 (core id `mtx`). The design, the research and the status are in
[`docs/mtx.md`](../../../docs/mtx.md).

- `mtx.cpp`: the machine: the Z80 (IM 2 through the CTC), the memory map (port 0), the ports, the TMS9929A,
  the SN76489A, the keyboard and joysticks, the tape, the parallel and RS128 serial printers, and the services.
- `mtx_tape.*`: the cassette signal as the ROM writes it, a .MTX file played as a stream (MEMU's way: a
  record begins each time the motor starts), and native .MTX write-back.
- `keyboard.*`: the keyboard matrix and the on-screen keyboard's layout.
- `tests/mtx_tests.cpp`: the models boot (local ROMs), BASIC, determinism and states, tapes.

The shared devices it brought: `src/devices/io/z80ctc` and `src/devices/video/tms9918`.

Vitrine's own code. MEMU (public domain) and MAME's mtx driver (BSD-3-Clause) were read for the behaviour; see
`THIRD-PARTY-NOTICES.md`.
