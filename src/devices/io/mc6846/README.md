# Motorola MC6846

The TO7 clocks the peripheral at 1 MHz. Call tick once per E cycle. The machine maps the ROM separately.
The timer and port follow Antoine Mine's MAME src/devices/machine/mc6846.cpp (BSD-3-Clause).
The counter counts down through zero. Continuous reload, deferred reload, cascaded and single-shot
outputs are supported. External clock and gate, comparison modes, CP1 latching and CP2 handshake
are outside this model.
