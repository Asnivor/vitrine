<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Twiggy drive

`TwiggyDrive`: the first Lisa's 5.25" drive (Apple's FileWare). It has two heads on opposite sides of the spindle, on
one carriage, so as one side's tracks go inwards the other's go outwards.

- **Carriage:** a four-phase stepping motor, eight steps to a track. It rests at the phase that is on, or between two. A
  pulse under 50 microseconds doesn't move it: the controller pulses phase 0 for other things.
- **Clamp:** the carriage works it. Driven past the last track, it lets the disk go.
- **Speed:** an eight-bit code, shifted in from phase 0 as the motor line rises, the lowest bit first. DC gives 217 rpm
  (22 sectors), 38 gives 318 rpm (15 sectors), in a straight line between. The motor runs while its line is high.
- **Switches,** read through SENSE by the head line and phase 0:

| Head | Phase 0 | Switch |
|---|---|---|
| side 1 | high | a disk is in |
| side 1 | low | the button is pressed |
| side 0 | high | the carriage is home |
| side 0 | low | the disk is write-protected |

Flux, angles and noise are as in [`sony35`](../sony35/README.md).

## Origin

Vitrine's own code, worked out from the controller's program (ROM 341-0138): its tables of steps, speeds and sectors,
the time that it wants of a revolution, and what it does with each switch.

## Not modelled

The time that the motor takes to change its speed, the carriage's own time to move, and the drives' differences in
speed that the program corrects.

## Tests

`tests/twiggy_tests.cpp`, tag `[twiggy]`: the carriage, the clamp and the speed; and with the local ROM, the
controller's program clamps a disk, reads both sides and lets it go.
