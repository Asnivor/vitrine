# PS/2 mouse

The mouse of IBM's PS/2 and of every PC with a mouse port: three buttons, and a packet of three bytes when it has moved.

## Origin

Vitrine's own, from the commands and packets in IBM's *PS/2 Mouse Technical Reference*.

## In Vitrine

- **`Ps2Mouse`** has the commands (the rate, the resolution, the scale, streaming and remote mode, wrap mode, the status and
  the reset with its self-test) and nothing of the wire: `../i8042` times the bytes, and the machine carries them between the
  two.
- **The resolution** is kept and reported, but doesn't change how far a movement of the host's mouse goes.

`tests/ps2_mouse_tests.cpp` checks the reset, the packets, the rate, the status and a saved state.
