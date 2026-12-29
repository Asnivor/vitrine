# Sound

Shared sound hardware. Every source adds its level changes, as band-limited steps, to one
`StereoSynth` per machine, clocked in that machine's own clock (CPU T-states). Mixing in the step
domain is exact, and the frame's sample count is exactly what the machine's clock and frame length
give at 48 kHz, so there is no per-source resampling or sample-count reconciliation.

This differs from BizHawk, where each source renders its own buffer and a mixer truncates or pads
them to a fixed count each frame. The beeper uses the same synth as the AY here, rather than
blip_buf: a flat response to about 17 kHz, without blip_buf's built-in treble roll-off.

| Folder | What | Origin |
|---|---|---|
| `synth/` | `BandLimitedSynth` (48-tap windowed-sinc band-limited steps), `StereoSynth` (two of them plus the output DC blocker) | BizHawk `Sound/BandLimitedSynth.cs`; the DC blocker from `Sound/AY391x.cs` (MIT) |
| `beeper/` | `OneBitBeeper`: a one-bit speaker line (the Spectrum beeper, the tape's EAR signal) | BizHawk `Sound/OneBitBeeper.cs` (MIT) |
| `ay3891x/` | `Ay3891x`: AY-3-8910/8912/8913 and YM2149 | BizHawk `Sound/AY391x.cs` (MIT), itself based on Unreal Speccy's sndchip (SMT, public domain); the YM's DAC levels from ayumi (MIT) |
| `asc/` | `AppleSoundChip`: the Apple Sound Chip (the Macintosh II, SE/30 and LC) | MAME `asc.cpp` (BSD-3); see its README |
| `awacs/` | `Awacs`: the Power Macintoshes' and the Pippin's converter | MAME `awacs_macrisc.cpp` (BSD-3); see its README |
| `easc/` | `EnhancedSoundChip`: the Enhanced Apple Sound Chip (the Macintosh Quadra 700) | MAME `asc.cpp` (BSD-3); see its README |
| `saa1099/` | `Saa1099`: the Philips SAA 1099 (the SAM Coupé) | see its README |
| `es5503/` | `Es5503`: the Ensoniq 5503 DOC (the Apple IIGS) | MAME `es5503.cpp` (BSD-3); see its README |
| `sn76489/` | `Sn76489`: the TI SN76489AN (the BBC Micro) | see its README |
| `pssj/` | `PssjDac`: the converter of Tandy's PSSJ (the Tandy 1000 TL and SL) | Vitrine's own, from Tandy's manual; see its README |
| `gf1/` | `GravisUltrasound`: the GF1 and the Gravis UltraSound round it | Vitrine's own, from Gravis' SDK; see its README |
| `rp2a03/` | `Rp2a03Sound`: the sound of Ricoh's 2A03 and 2A07 (the Famicom and NES) | Vitrine's own; see its README |
| `rp2c33/` | `Rp2c33Sound`: the voice of the Famicom's Disk System | MAME (BSD-3-Clause); see its README |
| `vrc6/` | `Vrc6`: Konami's VRC6 (Famicom cartridges) | Vitrine's own; see its README |
| `vrc7/` | `Vrc7`: Konami's VRC7, a Yamaha FM chip (a Famicom cartridge) | ymfm (BSD-3); see its README |
| `n163/` | `N163`: Namco's 163 (Famicom cartridges) | Vitrine's own; see its README |
| `sp0256/` | `Sp0256`: the SP0256-AL2 speech chip | see its README |
| `sn76477/` | `Sn76477`: the TI SN76477 complex sound generator (the Micronique Hector) | MAME `sn76477.cpp` (BSD-3); see its README |
| `astrocade_io/` | `AstrocadeSound`: the Bally Astrocade's I/O chip | MAME `astrocde.cpp` (BSD-3); see its README |
| `pcd3311/` | `Pcd3311`: Philips's telephone and music tone generator (the Psion Series 3) | MAME `pcd3311.cpp` (BSD-3); see its README |
| `upd7759/` | `Upd7759`: the NEC uPD7759 ADPCM speech chip (the Sega AI Computer) | MAME `upd7759.cpp` (BSD-3); see its README |
| `htmusic/` | `HtMusic`: Hybrid's Music 500/5000 synthesiser DSP (the BBC Micro) | MAME `m5000.cpp` (BSD-3); see its README |
| `tms5220/` | `Tms5220`: the TI TMS5220 speech processor (the BBC Micro's speech system) | MAME `tms5220.cpp` (BSD-3); see its README |
| `tms6100/` | `Tms6100`: the TI TMS6100 speech ROM's serial interface (the BBC's PHROM) | MAME `tms6100.cpp` (BSD-3); see its README |
| `sc01a/` | `Sc01a`: Votrax's SC-01-A phoneme speech chip (Tiger's K-2-8 of 1981) | MAME `votrax.cpp` (BSD-3); see its README |
| `ymz263/` | `Ymz263`: Yamaha's YMZ263B, samples, timers and MIDI (the Copera, the AdLib Gold) | 86Box `snd_ymz263b.c`, `snd_adlibgold.c` (GPL-2.0-or-later); see its README |
| `ym7128/` | `Ym7128`: Yamaha's YM7128 surround processor (the Copera) | 86Box `snd_ym7128.c` (GPL-2.0-or-later); see its README |
| `music/` | The jukebox's music files: AY, SID, VGM and the tracker modules, with the modules' players | Vitrine's own, and ZXTune (LGPL-3.0); see its README |
| `reverb/` | `Freeverb`: a listening reverb for the jukebox, never in a state | Freeverb by Jezar (public domain), rewritten |
| `ym2413/` | `Ym2413`: the Yamaha YM2413 (OPLL) FM synthesiser (the MSX turbo R) | ymfm (BSD-3); see its README |
| `sound_blaster/` | `SoundBlaster`: the DSP, converters and mixer of Creative's 1.5, 2.0, Pro and 16 | Vitrine's own, from Creative's programming guide |
| `ymopl/` | `YmOpl`: the Yamaha YM3812 (OPL2) and YMF262 (OPL3) FM synthesisers (sound cards for the PC) | ymfm (BSD-3); see its README |
| `ym2151/` | `Ym2151`: the Yamaha YM2151 (OPM) FM synthesiser (the X68000) | ymfm (BSD-3); see its README |
| `ym2612/` | `Ym2612`: the Yamaha YM2612 (OPN2) and YM3438 FM synthesisers (the FM Towns) | ymfm (BSD-3); see its README |
| `xa_adpcm/` | `XaAdpcm`: the packed sound of CD-i and CD-ROM XA discs | MAME `cdicdic.cpp` (BSD-3); see its README |
| `dspp/` | `Dspp`: the 3DO's sound processor, in its Clio chip | MAME `dspp.cpp` (BSD-3); see its README |
| `sega315_5641/` | `Sega315_5641`: the Sega Pico's voice, a uPD7759 with a queue | MAME `315-5641.cpp` (BSD-3); see its README |
| `rf5c68/` | `Rf5c68`: the Ricoh RF5C68 PCM sound source (the FM Towns) | MAME `rf5c68.cpp` (BSD-3); see its README |
| `msm6258/` | `Msm6258`: the OKI MSM6258 ADPCM voice chip (the X68000) | MAME `okim6258.cpp` (BSD-3); see its README |
| `msm5205/` | `Msm5205`: the OKI MSM5205 ADPCM voice chip (the RM Nimbus) | Vitrine's own, from Oki's data sheet; see its README |
| `msm6295/` | `Msm6295`: Oki's MSM6295, four ADPCM voices from a ROM (the CPS Changer) | Vitrine's own, from Oki's data sheet; see its README |
| `qsound/` | `QSound`: Capcom's QSound chip, sixteen voices with places and an echo (the CPS Changer) | MAME (BSD-3); see its README |
| `vboy_vsu/` | `VboyVsu`: the Virtual Boy's sound, five wave voices and noise | Vitrine's own, from measurements by others; see its README |
| `upd937/` | `Upd937`: NEC's uPD937, the 32 voices of Casio's small keyboards (the Loopy) | Gloopy (GPL-3.0); see its README |
| `um6619/` | `Um6619Sampler`: the Super A'Can's sixteen voices and their timer | Funacan (GPL-3.0-or-later); see its README |
| `t6w28/` | Toshiba T6W28: an SN76489's voices, with a loudness for each side (Neo Geo Pocket) |
| `cdp1863/` | RCA CDP1863 tone generator |

The synth's kernel is a precomputed table (`synth/band_limited_synth_kernel.inc`, from
`tools/generators/synth_kernel.py`), so the output is bit-identical on every platform, and all the
state that affects later output is saved in savestates (`tests/sound_tests.cpp` checks both).
