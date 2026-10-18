# Drive sounds

Recordings of disk drive mechanisms, played by the GUI's drive sounds (the machine's menu ›
Devices › "Drive sounds"). They are mixed into what you hear only, never into the emulated machine, its movies
or recorded videos. Each folder is one mechanism, named by the `kind` a core reports through
`emu::DriveActivity` (`3inch`, `3.5inch`, `5.25inch`); a mechanism without its own folder uses `3inch`.

| File | What |
|---|---|
| `motor_start.wav` | the motor spinning up |
| `motor_loop.wav` | the motor running (a seamless loop) |
| `motor_stop.wav` | the motor spinning down |
| `step.wav` | one step of the head (a seek plays it once per track, at the drive's step rate) |

All are 48 kHz, 16-bit mono.

## Source and licence

`3inch/` was cut from **"CPC6128 loading Turbo Esprit from floppy disk"** by **Morn**, on
Wikimedia Commons:
https://commons.wikimedia.org/wiki/File:CPC6128_loading_Turbo_Esprit_from_floppy_disk.flac
(an Amstrad CPC 6128's 3-inch drive: the same mechanism as the ZX Spectrum +3's).

`3.5inch/` was cut from **"Amiga 2000 loading Lotus Turbo Challenge 2 from floppy disk"** by
**Morn**, on Wikimedia Commons:
https://commons.wikimedia.org/wiki/File:Amiga_2000_loading_Lotus_Turbo_Challenge_2_from_floppy_disk.flac
(an Amiga 2000's 3.5-inch drive). It plays for the Pentagon's drive and the +3's 3.5" option. The
recording has no spin-down (it fades out), so `motor_stop.wav` is the running motor slowed by a third
and faded over 0.6 s. `tools/generators/cut_drive_sounds_35.py` makes the set from the recording.

`5.25inch/` is synthesised, not recorded: no freely licensed recording of a working 5.25-inch drive
could be found. `tools/generators/synth_drive_sounds_525.py` builds it from the mechanism (a direct-drive
spindle at 300 rpm, the head-load solenoid, the stepper), with its spectra and decays matched to
measurements of a TEAC FD-55GFR in **"Sights & Sounds of a 5.25 Floppy Drive"** by **MausolfB** on
YouTube (https://www.youtube.com/watch?v=_HFfrdFnRKI): the motor's tones and noise floor, its
spin-up and braking, and the step's spectrum and decay. That recording was analysed only; none of its
audio is in these files. It plays for the BBC Micro's drives (the Master Compact's is 3.5").
`5.25inch/` is Vitrine's own work, under the program's licence (GPL-3.0-or-later).

Licence of `3inch/` and `3.5inch/`: **Creative Commons Attribution-ShareAlike 4.0 International** (CC BY-SA 4.0),
https://creativecommons.org/licenses/by-sa/4.0/. These excerpts are adapted from the recordings
(cut, joined into a loop, faded, slowed) and are shared under the same licence. They are data files
shipped alongside Vitrine, not part of its GPL-licensed program code.
