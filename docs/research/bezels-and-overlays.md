# TV and monitor bezels: what can be used

**Status:** research, 2026-10-13. The user was not happy with the Wikimedia Commons TV and monitor
photos gathered for review, and asked whether other open-source projects (front ends, launchers)
offer licence-compliant bezels or full overlays that Vitrine could adapt.

## Short answer

Yes, but only a little ready-made *artwork* is clean. The cleanest route is **code that draws the
TV or monitor**, not a picture of one: the Mega Bezel shader package is GPL-3.0-or-later, the same
licence as Vitrine, and it generates its bezel procedurally (tube shape, frame, colour, the game's
light reflected in the frame, glass). Porting that part to our SDL_GPU presenter gives a bezel we
can shape and colour per machine (a 1980s portable TV, the CPC's CTM644 and GT65 monitors) with no
third-party images at all.

## What was checked

| Source | Licence | What it has | Usable? |
|---|---|---|---|
| **Mega Bezel** (HyperspaceMadness), in libretro `slang-shaders/bezel/Mega_Bezel` | **GPL-3.0-or-later** (README: "The base Mega_Bezel package and included components licensing are GPLv3"; every source file carries the GPL-3+ header) | A generated bezel and frame, reflections of the screen in it, tube curvature, glass, shadows; layers for user images | **Yes: the base package's shader code.** Port to HLSL with a `Derived from:` header and a THIRD-PARTY-NOTICES entry. Its *community* packs (Duimon's graphics and others) have their own terms: not usable without checking each. |
| **koko-aio** (kokoko3k), `koko-aio-slang` | GPL-3.0 (GitHub) | CRT shader with a bezel (borrowed from Mega Bezel with permission), ambient light, vignette | Yes in principle (check whether -only or -or-later before porting; GPL-3.0-only code cannot come in). Useful mainly for its ambient-light idea. |
| libretro `common-overlays` | CC-BY-4.0 (GitHub) | `effects/crt-bezels/horizontal.png`: a plain black rounded-tube mask; `borders/img/tv-integer.png`: a photo of a 1970s portable TV | The CRT mask: yes, with attribution (trivial to draw ourselves anyway). The TV photo: its origin is not recorded (it reached the repo in a reorganisation commit), so not without finding its author. |
| libretro `overlay-borders` | MIT at repository level | Per-system bezels, including NyNy77's "SinclairZXSpectrum" and "AmstradCPC" | **No.** The NyNy77 collection was uploaded in 2017 by a third party from a LaunchBox forum post ("credit in the file name"), so the artist never put it under MIT; and it carries the Sinclair and Amstrad logos (trademarks). |
| The Bezel Project, Batocera `batocera-bezel` | none found / disputed | Per-system and per-game bezels | **No.** No licence file found; a bezel author has publicly complained that Batocera's set contains modified copies of his CC BY-NC-SA work without attribution. Non-commercial terms are excluded by `docs/licensing.md` anyway. |
| MAME artwork, arcade bezel packs | mostly scans of manufacturers' artwork | Cabinet bezels | No: copyrighted artwork, not ours to redistribute. |

## Recommendation

1. **Port Mega Bezel's generated bezel** into `shaders/` as a presenter mode ("TV", "Monitor"),
   GPL-3.0-or-later, `Derived from: libretro slang-shaders bezel/Mega_Bezel` (HyperspaceMadness).
   Per-machine presets set the frame colour, corner radius, tube curvature and bezel width: a
   cream or wood-effect portable TV for the Spectrum, the CTM644's dark grey for the CPC, the GT65's
   green tint.
2. **Draw the machine-specific details ourselves** (a monitor's lower chin with its controls, a TV's
   speaker grille): simple shapes in the shader or SVGs we author, so they are ours under GPL.
3. Keep **user-supplied overlays** possible: a folder in `userdata/` where people put their own
   PNG bezels (RetroArch's `.cfg` overlay format is simple to read), never shipped by us.

## What was built (2026-10-13)

Vitrine draws its own bezels; no third-party code or artwork went in. `frontend/bezel.h` holds each
model as numbers measured from the user's photographs (the case's proportions around the screen,
the surround, the colours, and the chin's details as shapes and lettering), and
`shaders/bezel.frag.hlsl` draws the case with signed distances: the plastic with a faint sheen and
a lit top rim, the surround's walls shaded as lit from above with the screen's own light glowing
on them, dark glass in the tube's corners, and the plates, panels, buttons, sockets, knobs, grooves,
stripes and lamp. It is drawn over the picture, transparent where the tube is. The lettering
("AMSTRAD", "Vitrine", control names) is laid over by the HUD (`Ui::set_bezel_text`). View > Bezel:
the machine's own (the portable TV for the Spectrum, the CTM644 for the CPC) or Off. A machine with
several (the CPC's CTM644, GT65 and Plus monitor) will offer the choice in its own menu (decision 10).
Window only: never in recorded video. Mega Bezel's ideas (a generated bezel, reflections) were the
inspiration; none of its code was used, so nothing needs a notice.

Still to do: a typeface closer to Amstrad's logo (an OFL condensed bold), the GT65's green phosphor
on the picture (with the CPC core), and the tube's curvature matched to the CRT picture style.

## Machine-specific sets for the newer cores (2026-12-13)

The cores added after the first round fell back on the portable colour TV. The user asked for sets of their own;
each is drawn from scratch in `frontend/bezel.h` from a reference photograph (used only to measure):

| Bezel | For | Reference | What it has |
|---|---|---|---|
| `bwtv`: black-and-white portable TV | ZX80, ZX81 (always: their picture is black and white) | "Sinclair ZX81 Setup.jpg" (Wikimedia Commons): a cream Ferguson portable | Cream case, black rim round a rounded tube, the controls in a column at the right (a small knob, the VITRINE badge, the speaker grille, the tuning knob). A monochrome tube: no mask. |
| `applemonitor2`: Apple Monitor II (A2M2010) | Apple II, II+, IIe and enhanced IIe on a monochrome setting (green, amber, white) | "Apple Monitor II.jpg" (Wikimedia Commons) | Beige case, a wide stepped surround, a narrow control column at the right with two controls and the badge at its foot (six bands of colour, no logo), the green power lamp in the corner. |
| `applemonitor2c`: Apple Monitor IIc (A2M4090) | Apple IIc on a monochrome setting | "Apple Monitor IIc.jpg" (Wikimedia Commons) | Snow White off-white case with rounded corners, a thin bezel with a deeper lip, the badge at the lower left and the power mark at the right. |

| `applecolor`: AppleColor Composite Monitor IIe (A2M6021) | Apple II family in colour with the "Apple monitor" display setting | "AppleColor Composite Monitor IIe.png" (Wikimedia Commons) | Off-white case, a deep stepped surround, a lighter control strip below with the flap and its catch, the badge beneath. |
| `applergb`: AppleColor RGB Monitor (A2M6014) | Apple IIGS | "Apple Museum (Prague) Apple IIGS Woz (1986).jpg" (Wikimedia Commons) | Platinum case with rounded corners and an even border, a light stepped surround, the badge (six bands of colour, no logo) at the lower left and the slanting green power lamp at the right. |
| `cm8833`: Philips colour monitor (CM8833 kind) | MSX with the "Philips monitor" display setting | "Philips MSX2 computer at Play Expo 2013 (1).JPG" (Wikimedia Commons) | Anthracite case, a thin surround, the VITRINE badge and model at the left of the chin, the flap, the power button and lamp. |

The other cores were checked against the rule the user set (the TV stays only where it fits the period and no
monitor was sold for the machine or usually used with it): the ZX Spectrum, MTX, Oric, Dragon/CoCo and SAM Coupé
keep a TV (none had a monitor of its own in common use); the Atari 8-bit computers have no Atari monitor, so
their Monitor setting draws the Commodore 1702, the one Atari owners used; the CPC, C64, VIC-20, BBC Micro and
Electron already had theirs. An Apple II in NTSC colour keeps the colour TV on Automatic, as most were. The C16/Plus/4's 1702 and 1084S settings, which drew
no case, now draw those monitors. To allow a column of controls beside the tube, `BezelModel` gained `recess_right`
(the surround's right edge when it differs from the left), and a lamp now takes a colour (the Monitor II's is
green; 0 keeps the red one).

The Atari 8-bit computers now default to `silvertv`, a silver-and-black colour TV with a monitor input after the set
in a photograph of an 800 XL ("Atari 800 XL home computer with monitor and tape program recorder XC12.jpg", Wikimedia
Commons): a thin brushed-silver frame, a wide near-square black surround, a grey control strip with knobs, band
switch, tuning sliders and power button, and a black tuner panel with the channel buttons and red display. Their
Monitor setting keeps the 1702.

### Ahead of the cores being built (2026-12-13)

Drawn now, wired to each core when it is merged; `--bezel <id>`
previews any of them round a running machine:

| Core | Bezel | Reference | Notes |
|---|---|---|---|
| Commodore PET 2001 | `pet2001` | "Commodore PET 2001.jpg" (Commons) | The white hood round the slate-blue surround and the small 9" tube, with the base's black badge strip (vitrine, PET, 2001 Series, personal computer). White P4 tube, no mask. |
| PET 2001N/3000/4000 (40 columns) | `cbm` | "Cbm-8032-anlage-crop.jpg" (Commons) | The 12" CBM hood: cream, angular, navy surround; the badge strip (vitrine, CBM). Green tube, no mask. |
| CBM 8032, 8096, 8296 | `cbm8032` | as above | The same with "Model 8032". |
| Amstrad PCW8256 / 8512 / 9512 | `pcw8256`, `pcw8512`, `pcw9512` | "Amstrad PCW.jpg" (Commons) | The off-white monitor unit with the vertical 3" drive in the right-hand column, the model plate below it (8256, 9512) or the second drive (8512). Green tube (paper-white on the 9512), no mask. |
| Apple Macintosh, Macintosh Plus, Macintosh SE | `macintosh`, `macplus`, `macse` | "Macintosh 128k transparency.png", "Mac-512k-snF6448HFM0001E.jpg", "Apple Macintosh Plus white background (cropped).jpg", "Macintosh SE cropped.jpg" (Commons) | The machine's own face: the 9" tube high in a tall case, the drive's slot and thumb cut-out below it, the foot with the keyboard's socket; beige, the Plus in platinum with its name, and the SE with two slots among its raised bars. |
| Apple Lisa 2, Macintosh XL | `lisa` | "Macintosh XL 1.jpg", "Apple Lisa 2 (15903980608).jpg" (Commons) | The machine's own face, nearly twice as wide as its 12" tube: the surround in the case's own plastic at the left, louvres and the disk drive's slot at the right. |
| Tatung Einstein | `tatung` | "Tatung RGB monitor.jpg" (Commons) | Tatung's dark colour monitor: deep black surround, VITRINE badge at the right of the chin, "RGB Monitor" in red, flap and power button. (The Einstein in "Tatung Einstein computer at Play Expo 2013.JPG" sits under a Ferguson, not a Tatung.) |
| Commodore 128 | `c1084s` (Automatic), `c1702` | existing | The 1084S was sold for the C128's 80 columns (as the 1902, of which no free photograph was found); the 1702 for 40 columns. |
| Acorn Atom | `bwtv` | existing | Sold for a black-and-white TV. |
| Sord M5, Enterprise 64/128 | `tv` | existing | No monitor of their own; TVs of the period. |

## The user's references (2026-10-13)

Photos the user supplied as design references (not to be copied or shipped; the bezels are drawn
from scratch to match):

| Model | For | What to reproduce |
|---|---|---|
| **Amstrad CTM644** colour monitor | CPC 464, 664, 6128 | Charcoal-grey case, almost square; a deep stepped surround (outer frame, a recessed second frame, then the tube); a separate chin strip below with the AMSTRAD badge on a lighter grey plate at the left, the model plate and 12V DC socket centre-left, a long recessed panel to the right and a small square power button far right with "power" above it. |
| **Amstrad GT65** green-screen monitor | CPC 464, 664, 6128 | The same family in charcoal, more compact; a shallower surround; the chin carries "GT65 MONITOR" at the left, the Amstrad badge centred, small brightness / contrast / vertical-sync labels, a power switch at the right. Phosphor green screen. |
| **Amstrad white monitor** (MM12 / CM14 family) | 464 Plus, 6128 Plus, GX4000 | Light warm-grey ("putty") case; a thin even bezel around a near-square tube; a raised lower lip with the red-slashed AMSTRAD badge centred and a small push button at the right. |
| **White portable colour TV** (after a 1990s Philips portable, the user's photo, 2026-10-17) | SAM Coupé | White case, softly rounded, deep square-ish surround; a recessed rounded tube; a control strip below with a large round power button, three small round buttons (menu, -, +), a centre badge reading **Vitrine**, a dark sensor window and a headphone socket. The SAM had no monitor of its own: it was used with a TV through SCART. |
| **Matsui portable colour TV** | ZX Spectrum | Black case with a deep square surround; a chin with the maker name (to be **Vitrine**), "direct tuning channel selection", a row of seven channel buttons plus VR with small indicators above them, a red/green/blue stripe badge at the right; below it a lower strip with an on/off rocker and volume, brightness, contrast and colour knobs. |

**Logos:** the Amstrad monitors keep the AMSTRAD logo (decided by the user: it is the hardware
being emulated); the TV's maker name becomes "Vitrine" in a similar typeface. Each logo is a
separate asset so it can be swapped.

## Sources

- Mega Bezel package README and headers: <https://github.com/libretro/slang-shaders/tree/master/bezel/Mega_Bezel>
- libretro `common-overlays` (CC-BY-4.0): <https://github.com/libretro/common-overlays>
- libretro `overlay-borders` (MIT): <https://github.com/libretro/overlay-borders> (NyNy77 collection commit, 2017-05-10)
- koko-aio: <https://github.com/kokoko3k/koko-aio-slang>
- Bezel attribution dispute: <https://forums.libretro.com/t/duimon-hsm-mega-bezel-graphics-and-presets-feedback-and-updates/28146/2031>
- Batocera decorations: <https://wiki.batocera.org/decoration>

## The LCD games and the Vectrex (2027-01-01)

Each LCD game's bezel is its own case (`frontend/handheld_bezels.cpp`): thirteen shapes that the makers used again and again, in each game's
colours. Nintendo's and Elektronika's were measured from the photographs of our model cards (`ui/models/README.md`), the others, and
the exact places of screens and buttons, from pictures of the real games. Only proportions and colours were taken. The scenes and
characters printed on the cases are left out; the title stands in our own lettering. VITRINE stands where the
maker's or the series' name was, as on the other bezels.

- Folding games: the core draws the two screens closer together than they were, so the case has a narrower hinge.
- The Vectrex is from Evan-Amos's photograph (public domain).
- Without one, as nobody here has seen the case: Bassmate Computer, Treasure Island, Clever Chicken, Shuttle Voyage, Thief in Garden,
  Space Rescue, Electronic Number Muncher, Altair, Superkubiki, Uchitel' arifmetiki, Razvedchiki kosmosa, Kosmicheskiy most, Vinni-Pukh
  and the R-Zone.
- The shader got what these cases need: parts cut away, a case that tapers, plates that stand out, and a hinge across the picture.
