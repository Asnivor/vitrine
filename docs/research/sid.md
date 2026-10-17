# The SID (MOS 6581 / 8580): which implementation, and modelling the chips' differences

Status: **research, 2026-10-17**, for the planned C64 core (and the SAM Coupé's Quazar SID
interface, later). The user's brief:
- accuracy and fidelity first;
- different SID revisions sounded different, so look into modelling them.

## 1. Recommendation

**Build on libresidfp (reSIDfp).** It is GPL-2.0-or-later, so compatible.
- Port it into `devices/sound/sid/` with its notices and `Derived from:` lines.
- Expose its per-chip parameters as the C64's settings.

**Why not write our own, as for the SAA 1099:**
- The SAA's behaviour is small and documented.
- The SID's sound is in its analogue parts: the 6581's nonlinear filter, the DAC's nonlinearity and
  the combined waveforms' pull-downs. reSIDfp fits these to measurements of real chips, two decades
  of work by Dag Lem, Antti Lankila and Leandro Nini. A rewrite would have to redo that fitting to
  match it.
- Vitrine's own work is the integration:
  - cycle-locked to the C64's clock;
  - deterministic, with its state in savestates;
  - mixed into the machine's sound at 48 kHz;
  - the chip choices, as settings.

## 2. The implementations

| Implementation | Licence | Accuracy | Notes |
|---|---|---|---|
| **libresidfp / reSIDfp** (Lankila, Nini; github.com/libsidplayfp/libresidfp) | GPL-2.0-or-later (headers); © Dag Lem 2000-11, Antti Lankila 2007-10, Leandro Nini 2010-26 | The reference in software today | A fork of reSID 0.16 with reSID 1.0's work merged. It models the 6581's filter distortion, DAC nonlinearity, DC drift, oscillator leak and combined waveforms (parametrised, fitted to real-chip samplings: Kevtris's, then libsidplayfp's Monte-Carlo fits in `combined-waveforms`), with two-step resampling. Used by sidplayfp, VICE (as reSIDfp), jsidplay2. Still being refined: 1.2.3 refitted the 6581's combined waveforms. Cloned locally in `tests/data/local/c64/ref/libresidfp` |
| **reSID 1.0** (Dag Lem; VICE's `resid`, mirrored at github.com/libsidplayfp/resid) | GPL-2.0-or-later | Good | The original cycle-exact SID, used by VICE and MAME. 1.0 added a transistor-level 6581 filter; its 8580 filter needed later adjustments (libsidplayfp issue 45) |
| MAME `mos6581` | GPL-2.0+ (wraps reSID) | As reSID | A wrapper |
| jsSID, cRSID (Hermit) | Check | Light | Simple players, not aiming at analogue accuracy |
| FPGA SIDs (FPGASID, ARMSID, SwinSID, Kevtris's) | Closed or unclear | Varies | Not usable as code. Kevtris's die analysis and samplings fed reSIDfp |

## 3. How the revisions differ

| Chip | What changed | What it does to the sound |
|---|---|---|
| 6581 R1 | First production | 6581 family: nonlinear filter |
| 6581 R2 | Filter cutoff limited to 11 bits; the MSB still on the die but forced on | A different cutoff range |
| 6581 R3 | Input-pin protection only; the filter section unchanged | As R2's filter (die photos: R3 and R4 match in the filter area) |
| 6581 R4 / R4AR | No die change from R3 visible; R4AR a silicon grade change | The filter still differs (attributed to the material). R4AR reported with a different resonance profile |
| 8580 R5 (and 6582) | Filter re-engineered: near ideal and linear; 9 V to 5 V | Cleaner, brighter; consistent between chips; higher resonance; combined waveforms louder (the upper bit selectors have double resistance); digi playback through the volume register near silent |

**The biggest variable is the 6581's filter, chip to chip within one revision:**
- Its cutoff curve is a sigmoid on a log scale, and it varies widely with manufacturing tolerance.
- The external filter capacitors (wide tolerance) add more variation.
- An emulator's 6581 curve is one measured chip: reSID's came from a 6581 R4AR; "enigma R3 4885" is
  another widely used curve.
- The 8580's cutoff is a straight line and consistent.

**Sources:**
- Wikipedia (MOS Technology 6581, reSID);
- retronn.de's die shots of Commodore chips;
- Lemon64 and Mod Wiggler discussions;
- Stone Oakvalley's notes;
- libresidfp's README and `combined-waveforms`.

The R4AR resonance claim is anecdotal: treat it as such.

## 4. What reSIDfp lets us model (its API)

- **`setChipModel`:** 6581 or 8580.
- **`setFilter6581Curve(0..1)`:** the cutoff curve from dark to bright (default 0.5).
  **`setFilter6581Range(0..1)`:** offset and range. Between them, one chip's filter: a "chip" slider
  rather than a revision name.
- **`setFilter8580Curve(0..1)`.**
- **`setCombinedWaveforms`:** weak, average or strong. **`enableStrongPS`** (6581).
- **`set6581caps`:** the filter capacitors' type.
- **`setDacLeakage`, `setOffset6581`, `setDCBRes`:** the 6581's DAC leakage, wave offset and the
  output DC blocker.

**Proposal for the C64 core:**
- Sync settings, since they change the sound, which is the emulation's output, and movies and
  longplays should reproduce it:
  - the chip (6581 / 8580);
  - **presets named for real chips** where a measured curve exists (e.g. the R4AR reSID used,
    "enigma R3 4885");
  - and the raw curve, range and combined-waveform strength for anyone matching their own C64.
- The C64C's 8580 and the breadbin's 6581 are the defaults per model. A second SID (stereo SID
  cartridges, SAM's Quazar) is a separate chip with its own settings.

## 5. Checking it

**Reference recordings:** Stone Oakvalley's Authentic SID Collection (6581-8580.com) records HVSC's
tunes on real C64s, by chip:
- a 6581 R4;
- a 6581 R3 (first labelled R2: its date code 2383 makes it an R3);
- a 6581 R2 (added 2015);
- a CSG 8580 R5.

Comparing Vitrine's render of a tune with the recording of the same chip (spectra, envelopes,
filter sweeps), as `saa_compare` did for the SAA, shows how close a preset gets. **SOASC states no
licence:** use its recordings locally, as references only.

libresidfp's own unit tests (`tests/`: DAC, envelope, filter model, waveform generator) come over
with the port.

## 6. Integration notes

- **Clock:** reSIDfp clocks at the C64's clock (985 248 Hz PAL, 1 022 727 Hz NTSC) and resamples
  internally. Vitrine's StereoSynth takes band-limited steps, and the SID's output changes nearly
  every cycle, so its own resampled output is mixed into the frame's samples rather than fed as
  steps.
- **Determinism:** reSIDfp uses floating point in its filter models. Check that its output is
  identical on MSVC, GCC and Clang (the golden-digest rule). Movies need it.
  - A difference across platforms means fixing the arithmetic, e.g. fixed tables computed once,
    not computed at run time per platform.
  - `FilterModelConfig6581` is a process-wide singleton: two SIDs with different ranges need care.
- **State:** every register, oscillator, envelope, filter integrator and the resampler's history go
  into the savestate.
- **Licences:** GPL-2.0-or-later is fine. THIRD-PARTY-NOTICES gets a row, and files keep their
  notices with a `Derived from: libresidfp src/...` line.

## Sources

- [libresidfp](https://github.com/libsidplayfp/libresidfp)
- [combined-waveforms](https://github.com/libsidplayfp/combined-waveforms)
- [libsidplayfp news](https://sourceforge.net/p/sidplay-residfp/news/)
- [reSID mirror](https://github.com/libsidplayfp/resid)
- [libsidplayfp issue 45 (reSID 1.0's new filter)](https://github.com/libsidplayfp/libsidplayfp/issues/45)
- [Wikipedia: reSID](https://en.wikipedia.org/wiki/ReSID)
- [Wikipedia: MOS Technology 6581](https://en.wikipedia.org/wiki/MOS_Technology_6581)
- [Die shots of Commodore chips](https://retronn.de/imports/commodore_chips.html)
- [Lemon64: which 6581 revision is best](https://www.lemon64.com/forum/viewtopic.php?t=44238)
- [SOASC: "The R2 is not R2"](https://www.6581-8580.com/post.php?id=000029082015233100)
