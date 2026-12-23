<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Sound Blaster

`SoundBlaster`: the digital half of Creative's cards, that is the DSP, its converters and the mixer. The FM chip is
`../ymopl`, and the 1.5's two square-wave chips are `../saa1099`.

| Model | DSP | What it adds |
|---|---|---|
| 1.5 | 1.05 | samples of 8 bits, one block at a time; packed samples of 4, 2.6 and 2 bits |
| 2.0 | 2.01 | automatic blocks, high speed (up to 44 kHz) |
| Pro 2 | 3.02 | stereo at high speed, the mixer |
| 16 | 4.05 | 16 bits, rates in hertz, a DMA channel for words, its interrupt and channels set through the mixer |

- The host gives times in its own clock, asks `byte_request()` and `word_request()` for its DMA controllers and moves the
  data. Each sample goes into the machine's `StereoSynth` as a step.
- Recording works and hears silence. MIDI out by the DSP's command is passed on (`take_midi`).
- The mixer starts with its levels at the top, the disc's included, where the card's own set-up program puts them.

Not there: the 16's tone controls, gains and signal processor, the DMA test by which some of Creative's own programs
recognise the card (command E2h), and the filters after the converters.

Vitrine's own, written from Creative's *Sound Blaster Series Hardware Programming Guide*. How packed samples unfold is from
the MultimediaWiki's description of the format.
