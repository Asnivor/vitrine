# Cambridge Z88

Clive Sinclair's notebook computer of 1988. What the core does, how it was checked and what is open is in
[`docs/z88.md`](../../../docs/z88.md).

| File | Contents |
|---|---|
| `z88.h/.cpp` | The machine: memory as Blink maps it, the cards, the batteries' memory, settings and the factory |
| `blink.h/.cpp` | The gate array: banks, clock, interrupts, snooze and coma, loudspeaker, EPROM pulses, serial port |
| `lcd.h/.cpp` | The 640 x 64 display as Blink draws it from its screen file and four fonts |
| `card.h/.cpp` | A card: RAM, an EPROM that takes programming pulses, or flash memory |
| `card_slot.h/.cpp` | A slot for cards that come as files, which keep what is written to them |
| `imp_export.h/.cpp` | A computer on the serial port that sends a file to the Imp-Export popdown |
| `keyboard.h/.cpp`, `legends.h/.cpp` | The 64 keys, and what they say in each country |
| `tests/` | `[z88]`; those marked `[local]` need the firmware |

It is our own code, written from the Z88 Developers' Notes (version 3.2). The other countries' key legends are MAME's
(GPL-2.0-or-later). The flash cards' chips are [`devices/nvram/i28f008sa`](../../devices/nvram/i28f008sa/README.md) and
[`devices/nvram/am29f040`](../../devices/nvram/am29f040/README.md).
