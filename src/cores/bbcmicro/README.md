# BBC Micro

The Model B, A and B+, the Master 128 and the Master Compact. `docs/bbcmicro.md` covers the plan, the
models, the ROMs, the tests and the open items.

## Where it comes from

Vitrine's own core. Its structure follows b2 by Tom Seddon (github.com/tom-seddon/b2, GPL-3.0), whose
model is measured on the real machines:
- `src/beeb/src/BBCMicro_Update.inl`: the 2 MHz cycle, and the 1 MHz bus's stretched cycles;
- `BBCMicro.cpp` and `type.cpp`: the memory map, paging, shadow RAM and the SHEILA map;
- `VideoULA.cpp`: the Video ULA.

Each file names what it took. The 6502 Second Processor is `second_processor.*`; Torch's Z80
Communicator is `torch_card.*`, ported from MAME's `tube_zep100.cpp` (BSD-3). The shared chips are in `src/devices/`:
- the 6502 (`cpu/m6502`);
- the 6522 VIAs (`io/via6522`);
- the 6845, type 0 (`video/crtc6845`);
- the SAA5050 (`video/saa5050`);
- the SN76489 (`sound/sn76489`);
- Hybrid's Music 5000 synthesiser (`sound/htmusic`), its bus decoding as MAME's `m5000.cpp` has it (BSD-3);
- the TMS5220 and TMS6100 of Acorn's speech system (`sound/tms5220`, `sound/tms6100`), wired as MAME's `bbcb.cpp` has
  it (BSD-3);
- the uPD7002 (`io/upd7002`);
- the CRT monitor with the Microvitec Cub's profile (`video/crt_monitor`).

## Files

- `machine.{h,cpp}`: the machine.
  - The 2 MHz cycle: the CPU (held by BREAK, or stretched to the 1 MHz bus), the video, the VIAs'
    half-cycles, the keyboard's auto-scan and the addressable latch, the sound.
  - Paging (ROMSEL, ACCCON, ANDY, HAZEL, the shadow screen seen by the MOS's VDU code).
  - The memory-mapped I/O.
- `video_ula.{h,cpp}`: the Video ULA.
- `keyboard.{h,cpp}`: the matrix positions of every key and the on-screen keyboard's layout.
- `bbc_micro.cpp`: the core: settings, controller, firmware, services.
