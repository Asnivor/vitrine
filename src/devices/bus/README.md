# Bus

Shared buses that connect a machine to its peripherals, where the bus itself carries logic of its own (a protocol,
timing, or microcontrollers on the far side), so it is a component rather than a few port lines in a core.

- `adamnet/`: the Coleco Adam's ADAMnet: a serial network from the main board's master 6801 to the keyboard, Digital
  Data Pack, disk drive and printer, each a 6801 running its own ROM.
- `apple2/mockingboard/`: the Mockingboard, a sound card for the Apple II's slots.
- `hexbus/`: Texas Instruments' Hexbus, with the TI-99/8's chip and the one that the devices have.
- `nubus/`: NuBus, as the Macintosh II's cards see it: their declaration ROMs and byte lanes.
