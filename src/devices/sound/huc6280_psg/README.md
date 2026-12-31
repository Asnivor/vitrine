<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HuC6280 sound generator

Six wavetable channels for the PC Engine. Written from Hudson's CMOS Programmable
Sound Generator Manual, especially P8-6 through P8-10. R9 reset holds the second
channel at sample zero. It can be audible during modulation as the manual notes.
The noise feedback taps follow the hardware model in MAME c6280.cpp. Noise NF=0
is undefined in the manual and uses one oscillator tick here.

A wave of frequency 1 to 3 repeats at 37 kHz or more, which nobody hears and 48 kHz
cannot carry. Games leave unused channels there. Such a channel puts out its wave's
average and turns without its steps being drawn one by one, up to 3.6 million a second.

Use master-clock timestamps and the machine's StereoSynth. Save the six channel
states, global registers and time alongside the synth. Tests cover wave and
noise timing, stereo attenuation, DDA and LFO. Absolute analogue gain, noise
phase and enable-edge behaviour have not been measured on hardware.
