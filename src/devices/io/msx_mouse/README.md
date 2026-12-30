# MSX mouse

The mouse of the MSX (Philips's SBC 3810, Sony's MOS-1 and the like), on a joystick port.

## Origin

Vitrine's own, from the way MSX programs read it.

## In Vitrine

- **`MsxMouse`** gives a half byte at each change of the port's pin 8: the horizontal count's upper and lower half, then the
  vertical's. Both counts are taken when the first half byte is asked for. A movement right or down counts down, which
  programs then subtract. Its two buttons are the port's triggers.
- **A program that stops halfway** finds the mouse at the first half byte again after 1.5 ms. That time is an estimate.
- **Not modelled:** the mouse's joystick mode (chosen by holding a button at power-on) and the trackball, which has a
  protocol of its own.

`tests/msx_mouse_tests.cpp` checks the counts, the buttons and the restart.
