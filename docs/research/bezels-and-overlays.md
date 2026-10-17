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
