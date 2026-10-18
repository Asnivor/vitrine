# Commodore's monitors for the C64: research for the monitor models and bezels

The C64's picture is the monitor's as much as the VIC-II's (docs/c64.md §3.7). This note records the
service manuals read, what each monitor's circuit means for the picture, and the photographs the bezels
are measured from.

**Service manuals:** zimmers.net (`pub/cbm/schematics/monitors/`), kept locally in
`tests/data/local/c64/monitors/`. They are Commodore's copyright, so they stay local, as the Ferranti
archive does.

## The monitors

| Monitor | Years, maker | Standard | Tube | Inputs | Notes |
|---|---|---|---|---|---|
| **1701** | 1983–84, JVC (built on JVC's CM-141 chassis) | NTSC (a PAL version for Europe) | 13", in-line gun (370ES822 or 370FV822) | Chroma and luma (rear), composite and audio (front) | The first C64 monitor. Its case is the 1702's |
| **1702** | 1984–86, JVC; a "T" variant has a Toshiba tube and yoke | NTSC (PAL versions sold in Europe) | 13", in-line gun | Chroma and luma (rear), composite and audio (front) | The C64's own monitor, the iconic look. **Bezel built** |
| **1802** | 1986, Daewoo (CM-120 chassis) | NTSC | 13" | Separated video, composite | Smoked surround, knobs on the chin. No straight-on free photograph yet |
| **1084 / 1084S** | 1986–1990s, Philips (the "P" models) and Daewoo (the "D" models) | PAL (and NTSC versions) | 14" 90°, slot mask 0.42 mm (Philips M34EAQ10X); 13V 90° in-line, 0.41–0.42 mm (Daewoo) | RGB (analogue/TTL), chroma and luma, CVBS, stereo audio (the S) | The C64C and Amiga monitor. **Bezel built** |
| **1901** | 1986, Thomson (CM 3651/3663 chassis) | PAL / RGB | 14" 90° | Luma (FBAS), PAL chroma, TTL RGB (D-9), audio | European. TEA2017 timebase, TDA3506 video processor. No free photograph found |
| **CM8833** | Philips | PAL / RGB | 14" | As the 1084S-P (its twin) | No free photograph on Commons |

## What the manuals say about the picture

**1701/1702** (service manual 314004-001, 1985; it describes the 1701, which "applies to the 1702 also"):
- **The chips:** an **HA11401** video amplifier and sync separator, an **HA11247** chroma decoder
  (bandpass, ACC, colour killer, the 3.58 MHz oscillator, tint, demodulation) and an **HA11244** line
  and field oscillator.
- **The luma path:**
  - a **3.58 MHz chroma trap** on the composite input only (the source of composite's softness and
    dot crawl);
  - a luma **delay line** (DL201), so the luma lines up with the slower chroma;
  - **aperture compensation:** two differentiating networks the manual calls "mainly preshooting" and
    "mainly overshooting". That is the 1702's crisp edges with a bright halo.
- **The controls:** colour, tint, brightness, contrast, volume, V hold and H hold; sub-tint,
  sub-contrast and colour-sync trims inside.
- **The inputs:** "Chrominance, luminance, composite video and audio" (1 V p-p, 75 Ω).

**1084S-P1** (314688-01):
- **The tube:** a 14" M34EAQ10X, 90°, 25 kV, a **slot mask** with a 0.42 mm triplet pitch.
- **The bandwidth:** **8 MHz**.
- **The timing:** line 15,625 Hz ± 60 Hz; field 50 Hz, pulling in 47–62.5 Hz.
- **The inputs:** RGB analogue/TTL, chroma (0.35 V rms) and luma/CVBS (0.35 V rms); a switch picks
  RGB or CVBS/luma-chroma. A **"GREEN"** switch turns the picture monochrome green.

**1084-D** (Daewoo):
- **The tube:** 13V 90° in-line, 0.41/0.42 mm dot pitch, grey face; the picture 233 × 180 mm.
- **The video bandwidth, by input:** digital RGBI 15 MHz, analogue RGB 10 MHz, **composite 4.4 MHz**,
  **separated video (luma and chroma) 5.2 MHz**.

**1901** (technical manual):
- **The chassis:** Thomson's CM 3651/3663, with a TEA2017 timebase and a TDA3506 video processor.
- **The decoder:** PAL decoding in a plug-in module (the block diagram shows its NTSC twin).
- **The tube:** 14", 90°.
- **The inputs:** luma (FBAS) 1 V, PAL chroma 1 V, TTL RGB on a D-9.

## What this means for the picture model

In order of what shows most:
1. **Chroma bandwidth.** The colour is about 1 MHz wide against the VIC's 8 MHz dots, so a colour edge
   smears over several pixels. This is the C64's characteristic colour bleed, on every monitor.
2. **Separated luma and chroma against composite.** The 1701/1702 and 1084S take both at the rear:
   - **luma/chroma (the C64's own cable):** the luma is near full bandwidth (5.2 MHz on the 1084-D).
     It is sharp;
   - **composite (the front jack on the 1702):** the luma passes a chroma trap (3.58 MHz NTSC, 4.43 MHz
     PAL), so 1-pixel detail softens. Chroma left in the luma crawls over fine patterns (dot crawl), and
     luma detail near the subcarrier is decoded as false colour (cross-colour).
3. **PAL's delay line** (the 1084S, 1901 and PAL 1702): each line's chroma is averaged with the line
   before. That cancels the PAL VIC-II's odd/even hue errors (Tobias's measurements in `vic2_palette`
   give each line's own), and blends colour vertically. That vertical blend is what PAL C64
   colour-mixing tricks rely on. NTSC has no delay line: the hue follows the decoder's tint.
4. **The 1702's aperture compensation:** edge peaking, a preshoot and overshoot round sharp luma
   edges.
5. **The tube:**
   - the 1084S-P's slot mask (0.42 mm) against the 1702's in-line tube; 13" against 14";
   - the 1084S's GREEN switch.

The VIC's dot clock relates exactly to the subcarrier, so a composite signal can be built
deterministically, sample by sample:
- **NTSC:** 8.18 MHz dots, 3.579545 MHz subcarrier: the subcarrier is **7/16** of the dot clock.
- **PAL:** 7.88 MHz dots, 4.43361875 MHz subcarrier: **9/16**.

## The bezels

Each bezel is measured from a photograph, and none of the photographs' pixels are shipped. The maker's
name on each is VITRINE, as on the Spectrum's, CPC's and BBC's bezels.

| Bezel | Photograph | Author | Licence |
|---|---|---|---|
| `c1702`, `c1701` | [Commodore 1702 (made by JVC) front.jpg](https://commons.wikimedia.org/wiki/File:Commodore_1702_(made_by_JVC)_front.jpg) | Gona.eu | CC BY-SA 3.0 |
| `c1084s` | [Commodore1084 first version front.jpg](https://commons.wikimedia.org/wiki/File:Commodore1084_first_version_front.jpg), its [controls](https://commons.wikimedia.org/wiki/File:Commodore1084_first_version_front_controls.jpg); the 1084S's front is the same ([Commodore 128D-IMG 1726.jpg](https://commons.wikimedia.org/wiki/File:Commodore_128D-IMG_1726.jpg), Rama & Musée Bolo, CC BY-SA 2.0 fr) | Gestumblindi | CC BY-SA 4.0 |

**Other photographs found, for later:**
- an 1802 at an angle ([Commodore 1802 with 1541 Floppy Disc Drive](https://commons.wikimedia.org/wiki/File:Commodore_1802_with_1541_Floppy_Disc_Drive_(53996919687).jpg),
  Ethan Long, CC BY-SA 2.0);
- the later 1084S-D ([Commodore-monitor hg.jpg](https://commons.wikimedia.org/wiki/File:Commodore-monitor_hg.jpg),
  Hannes Grobe, CC BY 3.0);
- the 1084S badge ([detail](https://commons.wikimedia.org/wiki/File:Commodore_1084S_video_monitor_badge_detail_(T_Cont%C3%A9).jpg),
  Thomas Conté, CC BY-SA 2.0).

Commons has no photograph of the CM8833 or the 1901.

**The 1702's measurements**, in case units of a 1382 × 1295 pixel case:
- the tube face: 0.177 and 0.162 screen widths in from the case's sides, 0.197 screen heights below
  its top, 0.474 above its foot;
- the black surround: near square (its corner radius 0.015 screen heights, set per model:
  `BezelModel::recess_radius`).
- the chin, top to bottom:
  - the grey badge with the five colour stripes (red, orange, yellow, green, blue), the black
    power-lamp box, the model plate and the power button;
  - a groove;
  - the long flap and the jack panel (VIDEO, AUDIO).

**The 1084's:**
- the tube face: 0.149 and 0.146 screen widths in from the sides, 0.2125 below the top, 0.3125 above
  the foot;
- the sloped surround: the case's own plastic, from 0.079 of the case's width in;
- on the chin: the model plate at the left, the badge on the flush flap over the controls (H. centring,
  brightness, contrast, colour, sharpness, volume, CVBS/RGB), and the power button with its lamp.

## Status (2026-10-18)

- **Done:**
  - the C64's "Monitor or TV" setting (Automatic, 1702, 1701, 1084S, TV); Automatic gives a breadbin
    the 1702 and a C64C the 1084S;
  - the `c1702`, `c1701` and `c1084s` bezels.
- **Done: the signal path** (`devices/video/tv_decoder`, the C64's "Signal" setting: Automatic, Luma
  and chroma, Composite, Clean). Each pixel goes in as the VIC-II revision's measured signal (PAL's odd
  and even lines each their own), and the decoder applies, by monitor:
  - the chroma bandwidth (1 MHz, 0.8 through a TV);
  - luma/chroma, or a real composite signal (the subcarrier at 7/16 or 9/16 of the dot clock,
    synchronous demodulation, the trap);
  - PAL's delay line;
  - the 1702's aperture compensation (0.3), the 1084S's SHARPNESS at mid (0.1).

  Automatic takes luma and chroma for a monitor (the C64's own cable) and composite for a TV.
- **Done: the timebases** (`devices/video/crt_monitor`, `Profile::c1702()`, `c1084s()`, `tv()`): the C64's
  picture is drawn by each monitor's line and field timebases from the VIC-II's composite sync (VIC-II Kawari's
  timings). The 1702 has an AFC line loop with H-Hold and a triggered field with V-Hold, both settings. The
  1084S has the TDA2579's gated line loop and counting divider. Each monitor centres the standard's active
  picture, so the C64's picture lands where its sync puts it. The 1702's ranges and every overscan are
  estimates (see the device's README).
- **Next:**
  - the tubes: the 1084S-P's slot mask, the 1702's in-line tube, and the 1084S's GREEN switch;
  - measured bandwidths in place of the estimates. The 1702's luma path and both chroma bandwidths are
    estimates; the 1084-D's 5.2 MHz is from its manual.
- **Later:**
  - the 1802's bezel, from a straight-on photograph;
  - the 1901 and CM8833, when photographs are found.
