# GF1

Advanced Gravis' UltraSound (1992) and its GF1 chip, an Ensoniq design: a sampler with memory of its own for the PC.

## Origin

Vitrine's own, from the chapter on the hardware in Gravis' *UltraSound Software Development Kit*.

## In Vitrine

- **`GravisUltrasound`** is the card: the GF1's voices and registers, a megabyte of memory, the two timers, the DMA channel
  into the memory and the latches with which a program chooses the interrupt and the channel. The machine carries the DMA
  bytes and the interrupt.
- **The voices** (14 to 32) take 8-bit and 16-bit samples, forwards, backwards and both ways, with a volume ramp each. The
  chip has no lowpass filter; it interpolates between two samples, as here. The rate is 9.8784 MHz / 16 over the number of
  voices.
- **The volume** has four bits of exponent and eight of fraction: 6 dB for each step of the exponent.
- **Time.** The voices run a few samples behind the processor at the most, so their interrupts can be that late.
- **Not modelled:** recording (it takes nothing), the MIDI socket's receiver and interrupts (what is sent to it is handed on),
  the joystick trim, the port that emulates a Sound Blaster (2x6h and up need Gravis' own program with NMIs), and the later
  revisions' mixer.

`tests/gravis_ultrasound_tests.cpp` checks the memory and its DMA, the voices' ends, the ramps, the timers, the rate and level
of the sound, and a saved state.
