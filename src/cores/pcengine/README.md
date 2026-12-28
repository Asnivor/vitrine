<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PC Engine

The console connects a HuC6280 to a HuCard, work RAM, video and controllers.
`pcengine.cpp` owns master-clock scheduling, the register map, model settings,
debug services and state. `hucard.cpp` normalises dumps and decodes ROM and
battery boards. `us_cards.h` contains hashes measured from the US collection.

See [the hardware notes](../../../docs/pcengine.md) for references, verification
and limitations. Run the [pcengine] and [huc6280] tests and the diagnostic
HuCard in tests/roms/pcengine. No system ROM is required for a HuCard.

The CD slot accepts CHD, ISO and bundled cue sheets. The System Card runs
on the same HuC6280 as a game card. `cd_unit.cpp` connects the NEC SCSI
target to the CPU, battery RAM, sample RAM and MSM5205. `arcade_card.h`
implements the extra 2 MB through four address generators and a shifter.
Use [pcecd] for the interface and [neccd] for the drive.
