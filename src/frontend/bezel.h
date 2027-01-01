// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/types.h"
#include "frontend/fit.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::frontend {

// The TV or monitor drawn around the picture (View > Bezel): the case, the deep surround of the
// tube and the controls below it, drawn by bezel.frag.hlsl with the lettering laid over by the UI.
// Each model is measured from photographs of the real one (docs/research/bezels-and-overlays.md);
// nothing here comes from anyone's artwork. Window-only: never in video dumps or the emulation.
// Header-only data and arithmetic so the layout is unit-tested directly.

// A shape on the case, in units of the case (0..1 across, 0..1 down).
struct BezelShape {
  enum Kind : std::uint32_t {
    Plate = 0,       // a flat panel a shade lighter or darker than the case, its colour given
    Panel = 1,       // a recessed panel
    Button = 2,      // a small raised square button
    Socket = 3,      // a round dark socket
    Knob = 4,        // a round knob with a highlight
    Stripes = 5,     // a red, green and blue stripe badge
    Groove = 6,      // a thin moulded line
    Light = 7,       // a small indicator lamp (lit while the machine runs), its colour given (0: red)
    RoundButton = 8, // a round push button, its colour given (0: a shade darker than the case)
    Cut = 9,         // no case here: what is behind it shows
    Taper = 10,      // the whole case is this wide at the shape's top, and as wide as ever at its foot
    Pill = 11,       // a raised button with round ends, its colour given
    Raised = 12,     // a plate that stands out, its upper edge lit and its lower one in shade
    Crest = 13,      // a plate whose lower corners are cut off at a slant
  };
  float x0, y0, x1, y1;
  Kind kind;
  std::uint32_t color;  // 0xRRGGBB, for Plate (0: the case's own, shaded)
};

// A word printed on the case, placed by the UI over the drawn case.
// Where the real one has its maker's name or emblem, ours says VITRINE; the name of the model stays.
struct BezelLabel {
  enum Style : std::uint8_t {
    Small = 0,     // small print (control names)
    Logo = 1,      // a name in bold
    LogoBoxed = 2, // a name in an outlined box
    TvLogo = 3,    // the TV's VITRINE: the logo's wordmark (Inter Display Bold, widely tracked)
    MonitorLogo = 4,       // the monitors' lettering: tall condensed capitals, solid (Anton)
    MonitorLogoOutline = 5, // the same, drawn in outline as on the CTM644's badge
    Plate = 6,     // a model plate's print: bold, a little tracked (Inter Bold)
    Badge = 7,     // a maker's badge: heavy display letters with a faint printed shadow (Inter Display Bold)
  };
  const char* text;
  float x, y;     // its left edge (or centre, if centred) and middle, in case units
  float size;     // letter height, in case heights
  std::uint32_t color;  // the letters' colour (in outline: their fill, the badge's colour)
  Style style;
  bool centred;
};

// The tube behind the bezel, for the CRT picture style: its phosphor mask and how fine it is.
struct BezelTube {
  enum Mask : std::uint8_t {
    None = 0,      // no mask drawn
    Slot = 1,      // in-line guns behind a slot mask: RGB stripes broken into staggered slots
    Aperture = 2,  // an aperture grille: unbroken RGB stripes
    Dot = 3,       // a delta-gun shadow mask: RGB dots in triangles
    Lcd = 4,       // no tube but a liquid crystal panel: flat, without a beam's lines
  };
  Mask mask = None;
  float triads_across = 0;  // phosphor triads across the picture
  float strength = 0.0f;    // how far the mask shades the picture (0 to 1; its mean light is kept)
  emu::LcdDots dots = emu::LcdDots::None; // of a panel: what is between its dots
};

struct BezelModel {
  const char* id;
  const char* label;
  // The case around the screen: in screen widths (left, right) and screen heights (top, bottom).
  float left, right, top, bottom;
  // The surround: the recess's outer edge, inset from the case, in case units.
  float recess_x, recess_top, recess_bottom;
  float case_radius;  // in case heights
  float tube_radius;  // in screen heights
  std::uint32_t body;    // the case's plastic
  std::uint32_t recess;  // the surround's walls
  std::span<const BezelShape> shapes;
  std::span<const BezelLabel> labels;
  // The surround's outer corners, in screen heights; negative: 1.6 times the tube's (a deep, rounded
  // surround). The 1702's black surround is near square.
  float recess_radius = -1.0f;
  // Its tube: what its service manual says where it is known (docs/research/commodore-monitors.md; the
  // CTM644's in docs/amstradcpc.md), else a TV-grade 14" tube's (an estimate, noted at the model). A
  // monochrome tube has no mask.
  BezelTube tube{};
  // The surround's right edge, inset from the case's, in case units; negative: as recess_x. A set with its
  // controls in a column beside the tube (a portable TV, the Apple Monitor II) has more case on that side.
  float recess_right = -1.0f;
  // A case that folds between two screens: where its hinge crosses the picture, down it or (side by side) across it.
  // The case is drawn there too. 0: none.
  float hinge = 0.0f;
  bool side_by_side = false;
};

// How much of the picture's height (or width) a hinge takes: the gap that the core leaves between the two screens.
inline constexpr float kBezelHinge = 0.0245f;
inline constexpr float kBezelHingeBeside = 0.0162f;
inline constexpr std::size_t kMaxBezelShapes = 40; // bezel.frag.hlsl's MAX_SHAPES

// Where the case and the screen go in a window area.
struct BezelLayout {
  Rect device;  // the whole case
  Rect screen;  // the picture, inside it
};

// How a bezel is fitted (View > Bezel fit).
enum class BezelFit {
  Picture,  // the picture as large as it can be with a band of the surround round it; the rest of the
            // case runs off the window's edges where there is no room for it
  Chin,     // as Picture, but with the whole of the case below the picture (its controls and name)
  Case,     // the whole case in the window, the picture as large as that allows
};

// The band of surround kept round the picture when the picture comes first, in picture heights.
inline constexpr float kBezelPictureFrame = 0.045f;

// The case fitted into `room` around a picture of the core's virtual size, the picture an integer
// multiple of its size if `integer_scaling` and one fits (except for BezelFit::Chin). On an axis
// with room for the whole case the case is centred; on one without, the picture is.
[[nodiscard]] constexpr BezelLayout fit_bezel(const BezelModel& m, int virtual_w, int virtual_h, Rect room,
                                              bool integer_scaling, BezelFit fit = BezelFit::Picture) {
  const float across = 1.0f + m.left + m.right;
  const float down = 1.0f + m.top + m.bottom;
  int box_w = 0;
  int box_h = 0;
  if (fit == BezelFit::Case) {
    box_w = static_cast<int>(static_cast<float>(room.w) / across);
    box_h = static_cast<int>(static_cast<float>(room.h) / down);
  } else {
    // the picture plus its band on every side (or, with the chin, everything below it) within the room
    const float below = fit == BezelFit::Chin ? m.bottom : kBezelPictureFrame;
    box_h = static_cast<int>(static_cast<float>(room.h) / (1.0f + kBezelPictureFrame + below));
    box_w = room.w - static_cast<int>(2.0f * kBezelPictureFrame * static_cast<float>(box_h));
  }
  // Picture and chin scales smoothly: kept to whole multiples, it mostly came out the same size as
  // the whole case (the next multiple up rarely leaves room for the chin).
  const Rect pic = fit_picture(virtual_w, virtual_h, box_w, box_h, integer_scaling && fit != BezelFit::Chin);
  if (pic.w <= 0 || pic.h <= 0) {
    return {};
  }
  const int dw = static_cast<int>(static_cast<float>(pic.w) * across + 0.5f);
  const int dh = static_cast<int>(static_cast<float>(pic.h) * down + 0.5f);
  const int left = static_cast<int>(static_cast<float>(pic.w) * m.left + 0.5f);
  const int top = static_cast<int>(static_cast<float>(pic.h) * m.top + 0.5f);
  const int dx = dw <= room.w ? room.x + (room.w - dw) / 2 : room.x + (room.w - pic.w) / 2 - left;
  int dy = dh <= room.h ? room.y + (room.h - dh) / 2 : room.y + (room.h - pic.h) / 2 - top;
  if (fit == BezelFit::Chin && dh > room.h) {
    dy = room.y + room.h - dh;  // the case's foot on the window's bottom edge: all of the chin shows
  }
  const Rect device{dx, dy, dw, dh};
  return {device, {dx + left, dy + top, pic.w, pic.h}};
}

// ---- the models -------------------------------------------------------------------------------

namespace bezel_detail {

// A portable colour TV of the mid-80s, as a Spectrum was usually plugged into (after a Matsui):
// black, square, a deep surround; a strip of channel buttons and a row of knobs below. The maker's
// name is Vitrine's, lettered as the original's: a red dot, then wide heavy capitals.
inline constexpr BezelShape kTvShapes[] = {
    {0.03f, 0.8737f, 0.97f, 0.877f, BezelShape::Groove, 0},
    {0.10f, 0.902f, 0.111f, 0.9118f, BezelShape::Light, 0},  // the dot before the name
    {0.592f, 0.9013f, 0.611f, 0.9178f, BezelShape::Button, 0},  // VR and channels 7..1
    {0.621f, 0.9013f, 0.640f, 0.9178f, BezelShape::Button, 0},
    {0.650f, 0.9013f, 0.669f, 0.9178f, BezelShape::Button, 0},
    {0.679f, 0.9013f, 0.698f, 0.9178f, BezelShape::Button, 0},
    {0.708f, 0.9013f, 0.727f, 0.9178f, BezelShape::Button, 0},
    {0.737f, 0.9013f, 0.756f, 0.9178f, BezelShape::Button, 0},
    {0.766f, 0.9013f, 0.785f, 0.9178f, BezelShape::Button, 0},
    {0.795f, 0.9013f, 0.814f, 0.9178f, BezelShape::Button, 0},
    {0.866f, 0.8987f, 0.935f, 0.9184f, BezelShape::Stripes, 0},
    {0.03f, 0.927f, 0.97f, 0.9303f, BezelShape::Groove, 0},
    {0.147f, 0.9507f, 0.163f, 0.977f, BezelShape::Button, 0},  // on/off rocker
    {0.225f, 0.9526f, 0.247f, 0.975f, BezelShape::Knob, 0},  // volume, brightness, contrast, colour
    {0.290f, 0.9526f, 0.312f, 0.975f, BezelShape::Knob, 0},
    {0.355f, 0.9526f, 0.377f, 0.975f, BezelShape::Knob, 0},
    {0.420f, 0.9526f, 0.442f, 0.975f, BezelShape::Knob, 0},
    {0.49f, 0.9493f, 0.95f, 0.977f, BezelShape::Panel, 0},  // the flap
};
inline constexpr BezelLabel kTvLabels[] = {
    {"VITRINE", 0.118f, 0.9092f, 0.0182f, 0xEDEDED, BezelLabel::TvLogo, false},
    {"DIRECT TUNING CHANNEL SELECTION", 0.275f, 0.9099f, 0.0082f, 0xB8B8B8, BezelLabel::Small, false},
    {"VR", 0.6015f, 0.8888f, 0.0082f, 0xB8B8B8, BezelLabel::Small, true},
    {"7", 0.6305f, 0.8888f, 0.0082f, 0xB8B8B8, BezelLabel::Small, true},
    {"6", 0.6595f, 0.8888f, 0.0082f, 0xB8B8B8, BezelLabel::Small, true},
    {"5", 0.6885f, 0.8888f, 0.0082f, 0xB8B8B8, BezelLabel::Small, true},
    {"4", 0.7175f, 0.8888f, 0.0082f, 0xB8B8B8, BezelLabel::Small, true},
    {"3", 0.7465f, 0.8888f, 0.0082f, 0xB8B8B8, BezelLabel::Small, true},
    {"2", 0.7755f, 0.8888f, 0.0082f, 0xB8B8B8, BezelLabel::Small, true},
    {"1", 0.8045f, 0.8888f, 0.0082f, 0xB8B8B8, BezelLabel::Small, true},
    {"ON  OFF", 0.155f, 0.9408f, 0.0072f, 0xB8B8B8, BezelLabel::Small, true},
    {"VOLUME", 0.236f, 0.9408f, 0.0072f, 0xB8B8B8, BezelLabel::Small, true},
    {"BRIGHTNESS", 0.301f, 0.9408f, 0.0072f, 0xB8B8B8, BezelLabel::Small, true},
    {"CONTRAST", 0.366f, 0.9408f, 0.0072f, 0xB8B8B8, BezelLabel::Small, true},
    {"COLOUR", 0.431f, 0.9408f, 0.0072f, 0xB8B8B8, BezelLabel::Small, true},
};

// The Vectrex (GCE, and MB in Europe), from Evan-Amos's straight-on photograph (Wikimedia Commons,
// "GCE-Vectrex-Bare-FL.jpg"): black, a cap along the top with the name (VITRINE here), a deep surround that an overlay
// lies in, and below it the bay of the controller with the loudspeaker's grille, the reset button and the volume.
inline constexpr BezelShape kVectrexShapes[] = {
    {0.000f, 0.000f, 0.035f, 0.050f, BezelShape::Cut, 0}, // beside the cap, and beside the narrower foot
    {0.962f, 0.000f, 1.000f, 0.050f, BezelShape::Cut, 0},
    {0.000f, 0.772f, 0.042f, 1.000f, BezelShape::Cut, 0},
    {0.970f, 0.772f, 1.000f, 1.000f, BezelShape::Cut, 0},
    {0.085f, 0.021f, 0.930f, 0.045f, BezelShape::Plate, 0x0C0C0D},
    {0.140f, 0.0325f, 0.400f, 0.0345f, BezelShape::Plate, 0x8A2A28},
    {0.600f, 0.0325f, 0.860f, 0.0345f, BezelShape::Plate, 0x8A2A28},
    {0.035f, 0.051f, 0.962f, 0.054f, BezelShape::Groove, 0},
    {0.042f, 0.766f, 0.970f, 0.772f, BezelShape::Groove, 0},
    {0.090f, 0.782f, 0.915f, 0.985f, BezelShape::Panel, 0},
    {0.450f, 0.776f, 0.550f, 0.794f, BezelShape::Plate, 0x2A2A2C}, // the controller's catch
    {0.125f, 0.800f, 0.300f, 0.808f, BezelShape::Groove, 0},       // the loudspeaker
    {0.125f, 0.820f, 0.300f, 0.828f, BezelShape::Groove, 0},
    {0.125f, 0.840f, 0.360f, 0.848f, BezelShape::Groove, 0},
    {0.125f, 0.860f, 0.360f, 0.868f, BezelShape::Groove, 0},
    {0.125f, 0.880f, 0.360f, 0.888f, BezelShape::Groove, 0},
    {0.125f, 0.900f, 0.300f, 0.908f, BezelShape::Groove, 0},
    {0.125f, 0.920f, 0.300f, 0.928f, BezelShape::Groove, 0},
    {0.525f, 0.838f, 0.615f, 0.876f, BezelShape::Plate, 0x1C1C1E}, // the controllers' sockets
    {0.765f, 0.838f, 0.855f, 0.876f, BezelShape::Plate, 0x1C1C1E},
    {0.530f, 0.906f, 0.604f, 0.960f, BezelShape::Knob, 0},
    {0.640f, 0.906f, 0.714f, 0.960f, BezelShape::Knob, 0},
};
inline constexpr BezelLabel kVectrexLabels[] = {
    {"VITRINE", 0.500f, 0.033f, 0.0150f, 0x3F86C4, BezelLabel::TvLogo, true},
    {"RESET", 0.567f, 0.896f, 0.0070f, 0x9A9A9C, BezelLabel::Small, true},
    {"OFF/ON", 0.677f, 0.896f, 0.0070f, 0x9A9A9C, BezelLabel::Small, true},
    {"VOLUME", 0.770f, 0.933f, 0.0070f, 0x9A9A9C, BezelLabel::Small, true},
};

// Amstrad CTM644: the CPC's colour monitor. Charcoal, a deep stepped surround, a chin with the
// badge, the model plate, the 12 V socket, a long panel and the power button. The badge carries
// VITRINE in the style of the original's lettering (tall condensed capitals in outline).
inline constexpr BezelShape kCtm644Shapes[] = {
    {0.02f, 0.874f, 0.98f, 0.878f, BezelShape::Groove, 0},
    {0.03f, 0.913f, 0.267f, 0.964f, BezelShape::Plate, 0x3E4954},       // the badge plate
    {0.29f, 0.920f, 0.387f, 0.950f, BezelShape::Plate, 0x24282C},       // the model plate
    {0.410f, 0.918f, 0.426f, 0.938f, BezelShape::Socket, 0},             // 12 V DC
    {0.547f, 0.898f, 0.933f, 0.970f, BezelShape::Panel, 0},
    {0.950f, 0.928f, 0.972f, 0.952f, BezelShape::Button, 0},             // power
};
inline constexpr BezelLabel kCtm644Labels[] = {
    {"VITRINE", 0.148f, 0.939f, 0.030f, 0x3E4954, BezelLabel::MonitorLogoOutline, true},  // filled as the plate
    {"CTM 644", 0.338f, 0.930f, 0.012f, 0xC8C8C8, BezelLabel::Small, true},
    {"Colour Monitor", 0.338f, 0.943f, 0.0065f, 0xC8C8C8, BezelLabel::Small, true},
    {"12V DC", 0.418f, 0.951f, 0.0065f, 0xC8C8C8, BezelLabel::Small, true},
    {"power", 0.961f, 0.915f, 0.009f, 0xE0E0E0, BezelLabel::Small, true},
};

// Amstrad GT65: the green-screen monitor. Charcoal, a shallower surround, the badge in the middle
// of the chin and its controls' names along it.
inline constexpr BezelShape kGt65Shapes[] = {
    {0.03f, 0.872f, 0.97f, 0.876f, BezelShape::Groove, 0},
    {0.445f, 0.838f, 0.555f, 0.864f, BezelShape::Plate, 0x3A3F45},      // the badge
    {0.095f, 0.905f, 0.125f, 0.935f, BezelShape::Socket, 0},             // 12 V DC
    {0.80f, 0.905f, 0.86f, 0.935f, BezelShape::Button, 0},               // power
};
inline constexpr BezelLabel kGt65Labels[] = {
    {"GT65 MONITOR", 0.05f, 0.888f, 0.010f, 0xC8C8C8, BezelLabel::Small, false},
    {"VITRINE", 0.5f, 0.851f, 0.019f, 0xF2F2F2, BezelLabel::MonitorLogo, true},
    {"12V DC", 0.11f, 0.955f, 0.008f, 0xC8C8C8, BezelLabel::Small, true},
    {"BRIGHTNESS", 0.34f, 0.93f, 0.008f, 0xC8C8C8, BezelLabel::Small, true},
    {"CONTRAST", 0.47f, 0.93f, 0.008f, 0xC8C8C8, BezelLabel::Small, true},
    {"V. HOLD", 0.59f, 0.93f, 0.008f, 0xC8C8C8, BezelLabel::Small, true},
    {"POWER", 0.83f, 0.885f, 0.008f, 0xC8C8C8, BezelLabel::Small, true},
};

// The white monitor of the Plus range (464 Plus, 6128 Plus, GX4000): putty grey, a thin even
// bezel, the badge on the lower lip and a push button at the right.
inline constexpr BezelShape kPlusShapes[] = {
    {0.40f, 0.915f, 0.60f, 0.958f, BezelShape::Plate, 0xE9E6DF},       // the badge
    {0.815f, 0.905f, 0.865f, 0.945f, BezelShape::Button, 0},             // power
    {0.03f, 0.975f, 0.97f, 0.979f, BezelShape::Groove, 0},
};
inline constexpr BezelLabel kPlusLabels[] = {
    {"VITRINE", 0.5f, 0.9365f, 0.026f, 0x3A3A3A, BezelLabel::MonitorLogo, true},
};

// A white portable colour TV of the early 90s, as a SAM Coupé was plugged into through SCART (the
// user's reference photo, a Philips portable): a white case with softly rounded corners and a deep
// surround; below the tube a recessed control strip with a large round power button, three small
// round buttons (menu, -, +), the maker's badge (VITRINE here) at the centre, a dark sensor window
// and the headphone socket.
inline constexpr BezelShape kWhiteTvShapes[] = {
    {0.17f, 0.838f, 0.90f, 0.985f, BezelShape::Panel, 0},              // the control strip
    {0.445f, 0.858f, 0.575f, 0.889f, BezelShape::Plate, 0xDCDAD5},     // the badge
    {0.735f, 0.858f, 0.792f, 0.890f, BezelShape::Plate, 0x1E1E20},     // the sensor window
    {0.805f, 0.866f, 0.817f, 0.882f, BezelShape::Light, 0},            // standby lamp
    {0.833f, 0.861f, 0.855f, 0.887f, BezelShape::Socket, 0},           // headphones
    {0.215f, 0.912f, 0.262f, 0.973f, BezelShape::RoundButton, 0x8E8E92},  // power
    {0.300f, 0.927f, 0.322f, 0.955f, BezelShape::RoundButton, 0x9A9A9E},  // (programme)
    {0.360f, 0.927f, 0.382f, 0.955f, BezelShape::RoundButton, 0x9A9A9E},  // menu
    {0.420f, 0.927f, 0.442f, 0.955f, BezelShape::RoundButton, 0x9A9A9E},  // -
    {0.480f, 0.927f, 0.502f, 0.955f, BezelShape::RoundButton, 0x9A9A9E},  // +
};
inline constexpr BezelLabel kWhiteTvLabels[] = {
    {"VITRINE", 0.51f, 0.8735f, 0.0150f, 0xA4A29D, BezelLabel::TvLogo, true},
    {"MENU", 0.371f, 0.968f, 0.0068f, 0x8C8A86, BezelLabel::Small, true},
    {"-", 0.431f, 0.968f, 0.0080f, 0x8C8A86, BezelLabel::Small, true},
    {"+", 0.491f, 0.968f, 0.0080f, 0x8C8A86, BezelLabel::Small, true},
};

// Microvitec Cub (1431), the school BBC's monitor, from the user's photograph of one on a BBC
// (docs/bbcmicro.md §10): a charcoal case with a deep, softly squared surround and a well-rounded tube,
// a thin grey lip below the tube, the CUB badge at the left of the chin (its letters blue, red and
// green; VITRINE above them where the maker's name is) and a small red push button at the right.
inline constexpr BezelShape kCubShapes[] = {
    {0.17f, 0.925f, 0.83f, 0.931f, BezelShape::Plate, 0x5E5E62},   // the lip below the tube
    {0.170f, 0.940f, 0.287f, 0.988f, BezelShape::Plate, 0x1B1B1D},  // the badge
    {0.792f, 0.952f, 0.816f, 0.982f, BezelShape::Plate, 0xC42127},  // the push button
    {0.03f, 0.991f, 0.97f, 0.994f, BezelShape::Groove, 0},
};
inline constexpr BezelLabel kCubLabels[] = {
    {"VITRINE", 0.2285f, 0.9505f, 0.0052f, 0xB8B8BC, BezelLabel::Small, true},
    {"C", 0.2075f, 0.9705f, 0.0225f, 0x2F6FE0, BezelLabel::MonitorLogo, true},
    {"U", 0.2285f, 0.9705f, 0.0225f, 0xE0282E, BezelLabel::MonitorLogo, true},
    {"B", 0.2495f, 0.9705f, 0.0225f, 0x2FB04E, BezelLabel::MonitorLogo, true},
};

// Commodore 1702 (and the 1701, the same JVC case), the C64's own monitor, measured from a straight-on
// photograph (Gona.eu, Wikimedia Commons; docs/research/commodore-monitors.md): a beige case round a black
// stepped surround; on the chin the grey badge with its five colour stripes and the black power-lamp box,
// the model plate and the power button; below, the long flap and the front VIDEO and AUDIO jacks. The
// badge's maker's name is VITRINE, lettered lower case as the original's.
inline constexpr BezelShape kC1702Shapes[] = {
    {0.02f, 0.823f, 0.98f, 0.827f, BezelShape::Groove, 0},
    {0.340f, 0.828f, 0.648f, 0.876f, BezelShape::Plate, 0x8C8882},  // the badge
    {0.517f, 0.8320f, 0.577f, 0.8404f, BezelShape::Plate, 0xE03A2F},  // the stripes: red, orange,
    {0.517f, 0.8404f, 0.577f, 0.8488f, BezelShape::Plate, 0xF0962A},  // yellow, green, blue
    {0.517f, 0.8488f, 0.577f, 0.8572f, BezelShape::Plate, 0xF2D33A},
    {0.517f, 0.8572f, 0.577f, 0.8656f, BezelShape::Plate, 0x47A84B},
    {0.517f, 0.8656f, 0.577f, 0.8740f, BezelShape::Plate, 0x2A8ED6},
    {0.579f, 0.829f, 0.621f, 0.875f, BezelShape::Plate, 0x1C1C1C},   // the power-lamp box
    {0.593f, 0.837f, 0.607f, 0.845f, BezelShape::Light, 0},
    {0.745f, 0.840f, 0.908f, 0.879f, BezelShape::Plate, 0xD9D3C7},   // the model plate
    {0.923f, 0.846f, 0.966f, 0.876f, BezelShape::Button, 0},          // power
    {0.01f, 0.882f, 0.99f, 0.886f, BezelShape::Groove, 0},
    {0.011f, 0.900f, 0.825f, 0.985f, BezelShape::Panel, 0},           // the flap
    {0.827f, 0.906f, 0.991f, 0.985f, BezelShape::Panel, 0},           // the jacks
    {0.844f, 0.917f, 0.881f, 0.957f, BezelShape::Socket, 0},          // VIDEO
    {0.893f, 0.917f, 0.930f, 0.957f, BezelShape::Socket, 0},          // AUDIO
};
inline constexpr BezelLabel kC1702Labels[] = {
    {"vitrine", 0.432f, 0.852f, 0.024f, 0xF4F4F4, BezelLabel::Badge, true},
    {"POWER", 0.600f, 0.866f, 0.0060f, 0xD0D0D0, BezelLabel::Plate, true},
    {"VIDEO MONITOR", 0.826f, 0.851f, 0.0105f, 0x1E1E1E, BezelLabel::Plate, true},
    {"MODEL 1702", 0.826f, 0.869f, 0.0105f, 0x1E1E1E, BezelLabel::Plate, true},
    {"POWER", 0.945f, 0.893f, 0.0078f, 0x343434, BezelLabel::Plate, true},
    {"VIDEO", 0.862f, 0.970f, 0.0078f, 0x343434, BezelLabel::Plate, true},
    {"AUDIO", 0.911f, 0.970f, 0.0078f, 0x343434, BezelLabel::Plate, true},
};
inline constexpr BezelLabel kC1701Labels[] = {
    {"vitrine", 0.432f, 0.852f, 0.024f, 0xF4F4F4, BezelLabel::Badge, true},
    {"POWER", 0.600f, 0.866f, 0.0060f, 0xD0D0D0, BezelLabel::Plate, true},
    {"VIDEO MONITOR", 0.826f, 0.851f, 0.0105f, 0x1E1E1E, BezelLabel::Plate, true},
    {"MODEL 1701", 0.826f, 0.869f, 0.0105f, 0x1E1E1E, BezelLabel::Plate, true},
    {"POWER", 0.945f, 0.893f, 0.0078f, 0x343434, BezelLabel::Plate, true},
    {"VIDEO", 0.862f, 0.970f, 0.0078f, 0x343434, BezelLabel::Plate, true},
    {"AUDIO", 0.911f, 0.970f, 0.0078f, 0x343434, BezelLabel::Plate, true},
};

// Commodore 1084S (and the 1084 before it), measured from a straight-on photograph of a 1084
// (Gestumblindi, Wikimedia Commons): an off-white case with a wide sloped surround of the same plastic;
// on the chin the model plate at the left, the flap over the controls with the maker's badge (VITRINE
// here, in the badge's blue), and the power push button with its lamp at the right.
inline constexpr BezelShape kC1084sShapes[] = {
    {0.02f, 0.866f, 0.98f, 0.870f, BezelShape::Groove, 0},
    {0.022f, 0.912f, 0.135f, 0.945f, BezelShape::Plate, 0xE9E7E1},   // the model plate
    {0.318f, 0.885f, 0.808f, 0.994f, BezelShape::Plate, 0xD9D6CE},   // the flap, flush
    {0.812f, 0.903f, 0.887f, 0.994f, BezelShape::Plate, 0xDDDAD3},   // the power button
    {0.840f, 0.923f, 0.859f, 0.932f, BezelShape::Light, 0},
};
inline constexpr BezelLabel kC1084sLabels[] = {
    {"1084S", 0.0785f, 0.9285f, 0.022f, 0x3C7FC0, BezelLabel::Badge, true},
    {"Vitrine", 0.474f, 0.940f, 0.024f, 0x1F4E9A, BezelLabel::Badge, true},
    {"POWER", 0.850f, 0.962f, 0.0080f, 0x333333, BezelLabel::Plate, true},
};

// A black-and-white portable TV of the early 80s, as a ZX80 or ZX81 was usually plugged into (after the
// cream Ferguson in a photograph of a ZX81 set-up, Wikimedia Commons): a cream case, a black rim round a
// well-rounded tube, and the controls in a column at the right: the maker's badge (VITRINE here), a small
// knob above it, the speaker grille and the big tuning knob. A monochrome tube: no mask.
inline constexpr BezelShape kBwTvShapes[] = {
    {0.795f, 0.035f, 0.799f, 0.965f, BezelShape::Groove, 0},          // the column's edge
    {0.866f, 0.040f, 0.904f, 0.098f, BezelShape::Knob, 0},            // brightness
    {0.818f, 0.125f, 0.952f, 0.170f, BezelShape::Plate, 0xF3F0E6},    // the badge
    {0.835f, 0.230f, 0.935f, 0.236f, BezelShape::Groove, 0},          // the speaker grille
    {0.835f, 0.262f, 0.935f, 0.268f, BezelShape::Groove, 0},
    {0.835f, 0.294f, 0.935f, 0.300f, BezelShape::Groove, 0},
    {0.835f, 0.326f, 0.935f, 0.332f, BezelShape::Groove, 0},
    {0.835f, 0.358f, 0.935f, 0.364f, BezelShape::Groove, 0},
    {0.835f, 0.390f, 0.935f, 0.396f, BezelShape::Groove, 0},
    {0.835f, 0.422f, 0.935f, 0.428f, BezelShape::Groove, 0},
    {0.835f, 0.454f, 0.935f, 0.460f, BezelShape::Groove, 0},
    {0.835f, 0.486f, 0.935f, 0.492f, BezelShape::Groove, 0},
    {0.835f, 0.518f, 0.935f, 0.524f, BezelShape::Groove, 0},
    {0.835f, 0.550f, 0.935f, 0.556f, BezelShape::Groove, 0},
    {0.835f, 0.582f, 0.935f, 0.588f, BezelShape::Groove, 0},
    {0.835f, 0.614f, 0.935f, 0.620f, BezelShape::Groove, 0},
    {0.830f, 0.690f, 0.940f, 0.856f, BezelShape::Knob, 0},            // tuning
    {0.03f, 0.955f, 0.97f, 0.959f, BezelShape::Groove, 0},
};
inline constexpr BezelLabel kBwTvLabels[] = {
    {"VITRINE", 0.885f, 0.1475f, 0.020f, 0x3A3833, BezelLabel::Plate, true},
    {"TUNING", 0.885f, 0.885f, 0.012f, 0x8C8473, BezelLabel::Small, true},
};

// The Apple Monitor II (A2M2010, 1983), the green screen of the II+ and IIe, measured from a photograph
// (Wikimedia Commons, "Apple Monitor II.jpg"): a beige case, a wide stepped surround of the same plastic,
// the controls in a narrow column at the right with the badge at its foot (six bands of colour here, no
// logo) and the power lamp in the corner. A monochrome P31 tube: no mask.
inline constexpr BezelShape kAppleMonitorIIShapes[] = {
    {0.905f, 0.030f, 0.908f, 0.950f, BezelShape::Groove, 0},          // the column's edge
    {0.926f, 0.070f, 0.964f, 0.116f, BezelShape::RoundButton, 0xCFC1A0},  // contrast
    {0.926f, 0.440f, 0.964f, 0.486f, BezelShape::RoundButton, 0xCFC1A0},  // brightness
    {0.929f, 0.8620f, 0.961f, 0.8690f, BezelShape::Plate, 0x61BB46},  // the badge: six bands
    {0.929f, 0.8690f, 0.961f, 0.8760f, BezelShape::Plate, 0xFDB827},
    {0.929f, 0.8760f, 0.961f, 0.8830f, BezelShape::Plate, 0xF5821F},
    {0.929f, 0.8830f, 0.961f, 0.8900f, BezelShape::Plate, 0xE03A3E},
    {0.929f, 0.8900f, 0.961f, 0.8970f, BezelShape::Plate, 0x963D97},
    {0.929f, 0.8970f, 0.961f, 0.9040f, BezelShape::Plate, 0x009DDC},
    {0.024f, 0.022f, 0.044f, 0.046f, BezelShape::Light, 0x3FD25A},    // power, green
    {0.02f, 0.952f, 0.98f, 0.956f, BezelShape::Groove, 0},
};

// The Apple Monitor IIc (A2M4090, 1984), the IIc's own, in the Snow White design, from a photograph
// (Wikimedia Commons, "Apple Monitor IIc.jpg"): an off-white case with rounded corners, a thin even bezel
// with a deeper lip below, the badge (six bands of colour here) at the lower left and the power mark at the right.
inline constexpr BezelShape kAppleMonitorIIcShapes[] = {
    {0.100f, 0.8720f, 0.150f, 0.8820f, BezelShape::Plate, 0x61BB46},  // the badge: six bands
    {0.100f, 0.8820f, 0.150f, 0.8920f, BezelShape::Plate, 0xFDB827},
    {0.100f, 0.8920f, 0.150f, 0.9020f, BezelShape::Plate, 0xF5821F},
    {0.100f, 0.9020f, 0.150f, 0.9120f, BezelShape::Plate, 0xE03A3E},
    {0.100f, 0.9120f, 0.150f, 0.9220f, BezelShape::Plate, 0x963D97},
    {0.100f, 0.9220f, 0.150f, 0.9320f, BezelShape::Plate, 0x009DDC},
    {0.902f, 0.850f, 0.909f, 0.905f, BezelShape::Plate, 0x55524C},    // the power mark
    {0.03f, 0.975f, 0.97f, 0.979f, BezelShape::Groove, 0},
};

// The AppleColor Composite Monitor IIe (A2M6021, 1984), Apple's colour monitor for the IIe and IIc, from a
// photograph (Wikimedia Commons, "AppleColor Composite Monitor IIe.png"): an off-white case, a deep stepped
// surround, and below it a separate lighter strip with the controls' flap and its catch at the right and
// the badge (six bands of colour here) beneath. A 13" composite colour tube.
inline constexpr BezelShape kAppleColorShapes[] = {
    {0.03f, 0.852f, 0.97f, 0.935f, BezelShape::Plate, 0xD9D5CB},    // the control strip
    {0.04f, 0.862f, 0.84f, 0.925f, BezelShape::Panel, 0},           // the flap
    {0.862f, 0.872f, 0.918f, 0.896f, BezelShape::Button, 0},        // its catch
    {0.905f, 0.9480f, 0.935f, 0.9542f, BezelShape::Plate, 0x61BB46},  // the badge: six bands
    {0.905f, 0.9542f, 0.935f, 0.9603f, BezelShape::Plate, 0xFDB827},
    {0.905f, 0.9603f, 0.935f, 0.9665f, BezelShape::Plate, 0xF5821F},
    {0.905f, 0.9665f, 0.935f, 0.9727f, BezelShape::Plate, 0xE03A3E},
    {0.905f, 0.9727f, 0.935f, 0.9788f, BezelShape::Plate, 0x963D97},
    {0.905f, 0.9788f, 0.935f, 0.9850f, BezelShape::Plate, 0x009DDC},
};

// The AppleColor RGB Monitor of the Apple IIGS (A2M6014), measured from a photograph of one on its machine (Wikimedia
// Commons, "Apple Museum (Prague) Apple IIGS Woz (1986).jpg"): a platinum case with rounded corners and an even border,
// a light stepped surround, and at the bottom nothing but the badge (six bands of colour here) and a slanting green
// power lamp. A 12" tube.
inline constexpr BezelShape kAppleRgbShapes[] = {
    {0.131f, 0.9200f, 0.163f, 0.9267f, BezelShape::Plate, 0x61BB46},  // the badge
    {0.131f, 0.9267f, 0.163f, 0.9333f, BezelShape::Plate, 0xFDB827},
    {0.131f, 0.9333f, 0.163f, 0.9400f, BezelShape::Plate, 0xF5821F},
    {0.131f, 0.9400f, 0.163f, 0.9467f, BezelShape::Plate, 0xE03A3E},
    {0.131f, 0.9467f, 0.163f, 0.9533f, BezelShape::Plate, 0x963D97},
    {0.131f, 0.9533f, 0.163f, 0.9600f, BezelShape::Plate, 0x009DDC},
    {0.854f, 0.9170f, 0.864f, 0.9590f, BezelShape::Light, 0x3FD25A},  // the power lamp
};

// A Philips colour monitor of the CM8833 kind, as Philips' MSX computers were sold with in Europe (after a
// photograph of a Philips MSX2 set-up at Play Expo 2013, Wikimedia Commons): an anthracite case with softly
// rounded corners, a fairly thin surround, and a chin with the maker's badge (VITRINE here) at the left, the
// model name, the flap over the controls and the power button with its lamp at the right. Its tube is the
// 1084S's kind (0.42 mm).
inline constexpr BezelShape kCm8833Shapes[] = {
    {0.02f, 0.858f, 0.98f, 0.862f, BezelShape::Groove, 0},
    {0.36f, 0.885f, 0.80f, 0.965f, BezelShape::Panel, 0},           // the flap
    {0.845f, 0.900f, 0.905f, 0.950f, BezelShape::Button, 0},        // power
    {0.925f, 0.917f, 0.940f, 0.933f, BezelShape::Light, 0x3FD25A},  // its lamp
};
// The Atari monitors: the CM8833's panel shapes stand in for their cases (an approximation).
inline constexpr BezelLabel kSc1224Labels[] = {
    {"VITRINE", 0.155f, 0.912f, 0.024f, 0x383A40, BezelLabel::Badge, true},
    {"SC1224", 0.155f, 0.945f, 0.0105f, 0x444440, BezelLabel::Small, true},
};
inline constexpr BezelLabel kCz603dLabels[] = {
    {"VITRINE", 0.155f, 0.912f, 0.024f, 0xD8D8D8, BezelLabel::Badge, true},
    {"CZ-603D", 0.155f, 0.945f, 0.0105f, 0xA8A8A8, BezelLabel::Small, true},
};
inline constexpr BezelLabel kPcKd854Labels[] = {
    {"VITRINE", 0.155f, 0.912f, 0.024f, 0x4A4842, BezelLabel::Badge, true},
    {"PC-KD854", 0.155f, 0.945f, 0.0105f, 0x4A4842, BezelLabel::Small, true},
};
inline constexpr BezelLabel kSm124Labels[] = {
    {"VITRINE", 0.155f, 0.912f, 0.024f, 0x383A40, BezelLabel::Badge, true},
    {"SM124", 0.155f, 0.945f, 0.0105f, 0x444440, BezelLabel::Small, true},
};
inline constexpr BezelLabel kAkf12Labels[] = {
    {"VITRINE", 0.155f, 0.912f, 0.024f, 0x274C39, BezelLabel::Badge, true},
    {"AKF 12", 0.155f, 0.945f, 0.0105f, 0x444440, BezelLabel::Small, true},
};

// IBM's displays for the PC, the 5151 (monochrome) and 5153 (colour), which share a front: a pale case with a square
// surround set to its left, and beside it a column with the badge at the top and two knobs below the middle (after
// photographs of both on Wikimedia Commons).
inline constexpr BezelShape kIbmDisplayShapes[] = {
    {0.8850f, 0.130f, 0.9550f, 0.215f, BezelShape::Plate, 0x55564F}, // the badge
    {0.8960f, 0.600f, 0.9440f, 0.660f, BezelShape::Knob, 0x1C1B1A},  // brightness
    {0.8960f, 0.690f, 0.9440f, 0.750f, BezelShape::Knob, 0x1C1B1A},  // contrast
};
// Digital's VR201, the 12" monochrome monitor of the VT220 and the Rainbow, measured from a photograph on Wikimedia
// Commons (that of `ui/models/rainbow`): an even warm grey frame with rounded corners, a sloping surround, and only the
// badge at the lower left. Its controls are at the back.
inline constexpr BezelShape kVr201Shapes[] = {
    {0.120f, 0.892f, 0.262f, 0.936f, BezelShape::Plate, 0x8E96A4}, // the badge
};
inline constexpr BezelLabel kVr201Labels[] = {
    {"VITRINE", 0.191f, 0.914f, 0.0200f, 0xE8EAEE, BezelLabel::Plate, true},
};
inline constexpr BezelLabel kIbm5151Labels[] = {
    {"VITRINE", 0.920f, 0.160f, 0.0125f, 0xE4E1D6, BezelLabel::Plate, true},
    {"5151", 0.920f, 0.190f, 0.0110f, 0xC9C6BB, BezelLabel::Small, true},
};
inline constexpr BezelLabel kIbm5153Labels[] = {
    {"VITRINE", 0.920f, 0.160f, 0.0125f, 0xE4E1D6, BezelLabel::Plate, true},
    {"5153", 0.920f, 0.190f, 0.0110f, 0xC9C6BB, BezelLabel::Small, true},
};
inline constexpr BezelLabel kIbm5154Labels[] = {
    {"VITRINE", 0.920f, 0.160f, 0.0125f, 0xE4E1D6, BezelLabel::Plate, true},
    {"5154", 0.920f, 0.190f, 0.0110f, 0xC9C6BB, BezelLabel::Small, true},
};
inline constexpr BezelLabel kVga14Labels[] = {
    {"VITRINE", 0.155f, 0.912f, 0.024f, 0x4A4A44, BezelLabel::Badge, true},
    {"VGA", 0.155f, 0.945f, 0.0105f, 0x66665E, BezelLabel::Small, true},
};

inline constexpr BezelLabel kCm8833Labels[] = {
    {"VITRINE", 0.155f, 0.912f, 0.024f, 0xE6E6E6, BezelLabel::Badge, true},
    {"CM 8833", 0.155f, 0.945f, 0.0105f, 0xA8A8AC, BezelLabel::Small, true},
    {"POWER", 0.875f, 0.972f, 0.0072f, 0xA8A8AC, BezelLabel::Small, true},
};

// A silver-and-black colour TV of the mid-80s with a monitor input, as an Atari 8-bit was often plugged into
// (after the set in a photograph of an Atari 800 XL, Wikimedia Commons: "Atari 800 XL home computer with
// monitor and tape program recorder XC12.jpg"): a thin brushed-silver frame round a wide, near-square black
// surround and a rounded tube; below, a grey control strip with four knobs, the band switch, the tuning
// sliders and the power button, and a black tuner panel with the channel and volume buttons, a sensor
// window and the red channel display.
inline constexpr BezelShape kSilverTvShapes[] = {
    {0.052f, 0.905f, 0.971f, 0.990f, BezelShape::Plate, 0x5C5E62},   // the control strip
    {0.530f, 0.912f, 0.930f, 0.985f, BezelShape::Plate, 0x151517},   // the tuner's black panel
    {0.1476f, 0.923f, 0.1704f, 0.951f, BezelShape::Knob, 0},  // volume, brightness, colour, contrast
    {0.1896f, 0.923f, 0.2124f, 0.951f, BezelShape::Knob, 0},
    {0.2326f, 0.923f, 0.2554f, 0.951f, BezelShape::Knob, 0},
    {0.2746f, 0.923f, 0.2974f, 0.951f, BezelShape::Knob, 0},
    {0.3326f, 0.923f, 0.3554f, 0.951f, BezelShape::Knob, 0},  // the band switch
    {0.371f, 0.925f, 0.383f, 0.965f, BezelShape::Button, 0},  // fine tuning and tuning, - and +
    {0.400f, 0.925f, 0.412f, 0.965f, BezelShape::Button, 0},
    {0.432f, 0.925f, 0.444f, 0.965f, BezelShape::Button, 0},
    {0.462f, 0.925f, 0.474f, 0.965f, BezelShape::Button, 0},
    {0.493f, 0.930f, 0.505f, 0.947f, BezelShape::Button, 0},         // power
    {0.647f, 0.935f, 0.677f, 0.968f, BezelShape::Button, 0},  // channel and volume, down and up
    {0.683f, 0.935f, 0.713f, 0.968f, BezelShape::Button, 0},
    {0.716f, 0.935f, 0.746f, 0.968f, BezelShape::Button, 0},
    {0.751f, 0.935f, 0.781f, 0.968f, BezelShape::Button, 0},
    {0.800f, 0.940f, 0.845f, 0.965f, BezelShape::Plate, 0x2A2A2C},   // the sensor window
    {0.862f, 0.934f, 0.922f, 0.969f, BezelShape::Plate, 0x240A08},   // the channel display
};
inline constexpr BezelLabel kSilverTvLabels[] = {
    {"VITRINE", 0.060f, 0.889f, 0.011f, 0x2A2B2E, BezelLabel::Plate, false},
    {"FINE TUNING", 0.392f, 0.978f, 0.0062f, 0xD6D6D6, BezelLabel::Small, true},
    {"TUNING", 0.453f, 0.978f, 0.0062f, 0xD6D6D6, BezelLabel::Small, true},
    {"1 — 32", 0.680f, 0.924f, 0.0062f, 0xC8C8C8, BezelLabel::Small, true},
    {"01", 0.892f, 0.952f, 0.020f, 0xFF4A2A, BezelLabel::MonitorLogo, true},
};

// The Commodore PET 2001's hood (1977), from a photograph (Wikimedia Commons, "Commodore PET 2001.jpg"): a white
// hood round a slate-blue surround and a small, well-rounded 9" tube; below it, as on the machine, the black
// strip across the base with the maker's badge (VITRINE here), PET, "2001 Series" and "personal computer".
// A white P4 tube: no mask.
inline constexpr BezelShape kPet2001Shapes[] = {
    {0.02f, 0.735f, 0.98f, 0.739f, BezelShape::Groove, 0},          // the hood's foot on the base
    {0.03f, 0.790f, 0.97f, 0.935f, BezelShape::Plate, 0x18191D},    // the badge strip
};
inline constexpr BezelLabel kPet2001Labels[] = {
    {"vitrine", 0.17f, 0.862f, 0.030f, 0xF2F2F2, BezelLabel::Badge, true},
    {"PET", 0.52f, 0.848f, 0.050f, 0xF2F2F2, BezelLabel::MonitorLogo, true},
    {"2001 Series", 0.52f, 0.903f, 0.016f, 0x5D93E0, BezelLabel::Plate, true},
    {"personal", 0.83f, 0.846f, 0.020f, 0xF2F2F2, BezelLabel::Plate, true},
    {"computer", 0.83f, 0.882f, 0.020f, 0xF2F2F2, BezelLabel::Plate, true},
};

// The CBM hood of the later PETs (the 12" "fat" machines: 4000, 8000 and the 8096/8296), from a photograph of an
// 8032 (Wikimedia Commons, "Cbm-8032-anlage-crop.jpg"): a cream angular hood round a dark navy surround and a
// large tube; below it the black strip across the base with the badge (VITRINE here), CBM and the model. A
// green P39 tube: no mask.
inline constexpr BezelShape kCbmShapes[] = {
    {0.02f, 0.735f, 0.98f, 0.739f, BezelShape::Groove, 0},          // the hood's foot on the base
    {0.04f, 0.795f, 0.96f, 0.905f, BezelShape::Plate, 0x16171B},    // the badge strip
};
inline constexpr BezelLabel kCbmLabels[] = {
    {"vitrine", 0.17f, 0.851f, 0.030f, 0xF2F2F2, BezelLabel::Badge, true},
    {"CBM", 0.50f, 0.849f, 0.042f, 0xF2F2F2, BezelLabel::MonitorLogo, true},
};
inline constexpr BezelLabel kCbm8032Labels[] = {
    {"vitrine", 0.17f, 0.851f, 0.030f, 0xF2F2F2, BezelLabel::Badge, true},
    {"CBM", 0.50f, 0.849f, 0.042f, 0xF2F2F2, BezelLabel::MonitorLogo, true},
    {"Model 8032", 0.84f, 0.851f, 0.014f, 0xD8D8D8, BezelLabel::Plate, true},
};

// The Amstrad PCW's monitor unit (1985), from a photograph of a PCW8256 (Wikimedia Commons, "Amstrad PCW.jpg"):
// an off-white case, a thin stepped surround round a 12" green tube, the badge below the tube, and at the right
// a column with the vertical 3" drive and its eject button above, and below it the model plate (the 8256 and
// 9512) or the second drive (the 8512). A monochrome tube: no mask (green, or paper-white on the 9512).
#define VITRINE_PCW_COLUMN                                                                                              \
  {0.765f, 0.040f, 0.769f, 0.960f, BezelShape::Groove, 0},        /* the column's edge */                            \
  {0.800f, 0.130f, 0.880f, 0.550f, BezelShape::Plate, 0x2A2A2D},  /* the drive's face */                             \
  {0.833f, 0.160f, 0.847f, 0.520f, BezelShape::Groove, 0},        /* its slot */                                     \
  {0.808f, 0.570f, 0.872f, 0.605f, BezelShape::Button, 0},        /* eject */                                        \
  {0.360f, 0.905f, 0.460f, 0.945f, BezelShape::Plate, 0xD6D2C7}   /* the badge */
inline constexpr BezelShape kPcwShapes[] = {
    VITRINE_PCW_COLUMN,
    {0.800f, 0.640f, 0.880f, 0.920f, BezelShape::Plate, 0x2E3034},  // the model plate
};
inline constexpr BezelShape kPcw8512Shapes[] = {
    VITRINE_PCW_COLUMN,
    {0.800f, 0.640f, 0.880f, 0.900f, BezelShape::Plate, 0x2A2A2D},  // the second drive
    {0.833f, 0.660f, 0.847f, 0.870f, BezelShape::Groove, 0},
    {0.808f, 0.915f, 0.872f, 0.950f, BezelShape::Button, 0},
};
#undef VITRINE_PCW_COLUMN
inline constexpr BezelLabel kPcw8256Labels[] = {
    {"VITRINE", 0.410f, 0.925f, 0.016f, 0x3A3A3A, BezelLabel::Plate, true},
    {"PCW8256", 0.840f, 0.700f, 0.014f, 0x9FD6A0, BezelLabel::Plate, true},
    {"Monitor", 0.840f, 0.735f, 0.011f, 0xD8D8D8, BezelLabel::Small, true},
    {"POWER", 0.840f, 0.870f, 0.011f, 0xD8D8D8, BezelLabel::Small, true},
};
inline constexpr BezelLabel kPcw8512Labels[] = {
    {"VITRINE", 0.410f, 0.925f, 0.016f, 0x3A3A3A, BezelLabel::Plate, true},
};
inline constexpr BezelLabel kPcw9512Labels[] = {
    {"VITRINE", 0.410f, 0.925f, 0.016f, 0x3A3A3A, BezelLabel::Plate, true},
    {"PCW9512", 0.840f, 0.700f, 0.014f, 0xE8E8E8, BezelLabel::Plate, true},
    {"Monitor", 0.840f, 0.735f, 0.011f, 0xD8D8D8, BezelLabel::Small, true},
    {"POWER", 0.840f, 0.870f, 0.011f, 0xD8D8D8, BezelLabel::Small, true},
};

// The Atari STacy's lid (1989), measured from "Atari Stacy2.jpg" (Wikimedia Commons): the panel in its bevel, and beside
// it the trackball's window, the knobs, the drives' and battery's lamps and the loudspeaker's louvres.
inline constexpr BezelShape kStacyShapes[] = {
    {0.8050f, 0.1340f, 0.9740f, 0.4350f, BezelShape::Panel, 0},
    {0.8650f, 0.1850f, 0.9170f, 0.2850f, BezelShape::Socket, 0},
    {0.7980f, 0.4780f, 0.9610f, 0.7220f, BezelShape::Plate, 0x303236},
    {0.8100f, 0.5130f, 0.8470f, 0.5830f, BezelShape::Knob, 0},
    {0.8620f, 0.5130f, 0.8990f, 0.5830f, BezelShape::Knob, 0},
    {0.9130f, 0.5130f, 0.9500f, 0.5830f, BezelShape::Knob, 0},
    {0.8290f, 0.6680f, 0.8430f, 0.6760f, BezelShape::Plate, 0x4A3A38},
    {0.8610f, 0.6680f, 0.8750f, 0.6760f, BezelShape::Plate, 0x4A3A38},
    {0.9080f, 0.6680f, 0.9220f, 0.6760f, BezelShape::Light, 0xD8A030},
    {0.7930f, 0.7800f, 0.9640f, 0.7850f, BezelShape::Groove, 0},
    {0.7930f, 0.8080f, 0.9640f, 0.8130f, BezelShape::Groove, 0},
    {0.7930f, 0.8360f, 0.9640f, 0.8410f, BezelShape::Groove, 0},
    {0.7930f, 0.8640f, 0.9640f, 0.8690f, BezelShape::Groove, 0},
    {0.7930f, 0.8920f, 0.9640f, 0.8970f, BezelShape::Groove, 0},
    {0.7930f, 0.9200f, 0.9640f, 0.9250f, BezelShape::Groove, 0},
    {0.7930f, 0.9480f, 0.9640f, 0.9530f, BezelShape::Groove, 0},
};
inline constexpr BezelLabel kStacyLabels[] = {
    {"Volume", 0.8285f, 0.6050f, 0.0140f, 0xC9C7C0, BezelLabel::Small, true},
    {"Brightness", 0.8805f, 0.6050f, 0.0140f, 0xC9C7C0, BezelLabel::Small, true},
    {"Contrast", 0.9315f, 0.6050f, 0.0140f, 0xC9C7C0, BezelLabel::Small, true},
    {"1", 0.8360f, 0.6970f, 0.0140f, 0xC9C7C0, BezelLabel::Small, true},
    {"2", 0.8680f, 0.6970f, 0.0140f, 0xC9C7C0, BezelLabel::Small, true},
    {"Battery", 0.9150f, 0.6970f, 0.0140f, 0xC9C7C0, BezelLabel::Small, true},
    {"VITRINE", 0.8895f, 0.3700f, 0.0300f, 0x8A8E96, BezelLabel::Plate, true},
};

// The compact Macintosh's own face (1984), from photographs of a 128K and a 512K (Wikimedia Commons, "Macintosh 128k
// transparency.png" and "Mac-512k-snF6448HFM0001E.jpg"): a tall case with its 9" tube high in it, the 3.5" drive's
// slot with its thumb cut-out at the right below, the small square badge at the lower left, and the narrower foot
// with the keyboard's socket. The Plus has its name beside the badge. A white P4 tube: no mask.
#define VITRINE_MACINTOSH_FACE                                                                                         \
  {0.800f, 0.628f, 0.910f, 0.678f, BezelShape::Panel, 0},         /* the thumb's cut-out */                            \
  {0.560f, 0.652f, 0.905f, 0.664f, BezelShape::Plate, 0x1C1B19},  /* the slot */                                       \
  {0.935f, 0.655f, 0.943f, 0.661f, BezelShape::Socket, 0},        /* the emergency eject hole */                       \
  {0.020f, 0.868f, 0.980f, 0.872f, BezelShape::Groove, 0},        /* the foot */                                       \
  {0.840f, 0.905f, 0.885f, 0.942f, BezelShape::Plate, 0x1C1B19}   /* the keyboard's socket */
inline constexpr BezelShape kMacintoshShapes[] = {
    VITRINE_MACINTOSH_FACE,
    {0.120f, 0.745f, 0.300f, 0.785f, BezelShape::Panel, 0},  // the badge
};
inline constexpr BezelShape kMacintoshPlusShapes[] = {VITRINE_MACINTOSH_FACE};
#undef VITRINE_MACINTOSH_FACE
// The SE, from "Macintosh SE cropped.jpg" (Wikimedia Commons): its two drives' slots at the right, each in one of the
// raised bars that run across the face, the badge and the name below them, and the ribbed foot.
inline constexpr BezelShape kMacintoshSeShapes[] = {
    {0.045f, 0.640f, 0.955f, 0.644f, BezelShape::Groove, 0},
    {0.045f, 0.675f, 0.955f, 0.679f, BezelShape::Groove, 0},
    {0.045f, 0.710f, 0.955f, 0.714f, BezelShape::Groove, 0},
    {0.045f, 0.745f, 0.955f, 0.749f, BezelShape::Groove, 0},
    {0.045f, 0.780f, 0.955f, 0.784f, BezelShape::Groove, 0},
    {0.460f, 0.620f, 0.870f, 0.634f, BezelShape::Plate, 0x1C1B19},  // the upper drive
    {0.460f, 0.758f, 0.870f, 0.772f, BezelShape::Plate, 0x1C1B19},  // the lower drive
    {0.905f, 0.624f, 0.913f, 0.630f, BezelShape::Socket, 0},        // their emergency eject holes
    {0.905f, 0.762f, 0.913f, 0.768f, BezelShape::Socket, 0},
    {0.020f, 0.880f, 0.980f, 0.884f, BezelShape::Groove, 0},        // the foot
};
inline constexpr BezelLabel kMacintoshSeLabels[] = {
    {"VITRINE", 0.110f, 0.830f, 0.014f, 0x4A4843, BezelLabel::Plate, true},
    {"Macintosh SE", 0.860f, 0.830f, 0.013f, 0x4A4843, BezelLabel::Small, true},
};
// The Classic, from "Mac Classic.jpg" (Wikimedia Commons): one drive in a shallow step across the face, the badge and the
// name below it. The photograph's keyboard hides the foot, whose height is an estimate.
inline constexpr BezelShape kMacintoshClassicShapes[] = {
    {0.010f, 0.728f, 0.990f, 0.732f, BezelShape::Groove, 0},
    {0.010f, 0.752f, 0.990f, 0.756f, BezelShape::Groove, 0},
    {0.490f, 0.733f, 0.878f, 0.751f, BezelShape::Plate, 0x1C1B19}, // the drive
    {0.899f, 0.739f, 0.907f, 0.745f, BezelShape::Socket, 0},       // its emergency eject hole
    {0.020f, 0.896f, 0.980f, 0.900f, BezelShape::Groove, 0},       // the foot
};
inline constexpr BezelLabel kMacintoshClassicLabels[] = {
    {"VITRINE", 0.130f, 0.828f, 0.014f, 0x4A4843, BezelLabel::Plate, true},
    {"Macintosh Classic", 0.330f, 0.828f, 0.014f, 0x4A4843, BezelLabel::Small, true},
};
inline constexpr BezelLabel kMacintoshLabels[] = {
    {"VITRINE", 0.210f, 0.765f, 0.014f, 0x55503F, BezelLabel::Plate, true},
};
inline constexpr BezelLabel kMacintoshPlusLabels[] = {
    {"VITRINE", 0.120f, 0.660f, 0.014f, 0x4A4843, BezelLabel::Plate, false},
    {"Macintosh Plus", 0.270f, 0.660f, 0.013f, 0x4A4843, BezelLabel::Small, false},
};

// The Macintosh Portable's lid, from "Apple Macintosh portable in Nexon Computer Museum.jpg" (Wikimedia Commons): the
// carrying handle along the top, a square hollow either side of the panel, the badge at the lower left and the name at
// the lower right.
inline constexpr BezelShape kMacPortableShapes[] = {
    {0.0000f, 0.0480f, 1.0000f, 0.0530f, BezelShape::Groove, 0},   // the handle
    {0.0200f, 0.1130f, 0.9800f, 0.1190f, BezelShape::Groove, 0},   // the lid's own edge, below it
    {0.0640f, 0.2900f, 0.1580f, 0.5000f, BezelShape::Panel, 0},    // the hollows
    {0.8440f, 0.2900f, 0.9380f, 0.5000f, BezelShape::Panel, 0},
};
inline constexpr BezelLabel kMacPortableLabels[] = {
    {"VITRINE", 0.1300f, 0.8550f, 0.0230f, 0x4A4843, BezelLabel::Plate, true},
    {"Macintosh Portable", 0.8770f, 0.8550f, 0.0230f, 0x4A4843, BezelLabel::Small, true},
};
// The PowerBook 100's lid, from "Powerbook 100 pose.jpg" (Wikimedia Commons), its slant taken out by the panel's
// corners: the latch at the top, the name at the lower left, the contrast and brightness knobs at the lower right.
inline constexpr BezelShape kPowerBook100Shapes[] = {
    {0.0100f, 0.0230f, 0.9900f, 0.0280f, BezelShape::Groove, 0},   // the lip
    {0.4220f, 0.0000f, 0.5920f, 0.0230f, BezelShape::Plate, 0x55555A}, // the latch
    {0.7350f, 0.8930f, 0.7970f, 0.9850f, BezelShape::Knob, 0},
    {0.8100f, 0.8930f, 0.8720f, 0.9850f, BezelShape::Knob, 0},
};
inline constexpr BezelLabel kPowerBook100Labels[] = {
    {"VITRINE", 0.1720f, 0.9130f, 0.0230f, 0xE4E4E2, BezelLabel::Plate, false},
    {"PowerBook 100", 0.1720f, 0.9430f, 0.0190f, 0xE4E4E2, BezelLabel::Small, false},
};

// The Lisa 2 and the Macintosh XL, from "Macintosh XL 1.jpg" and "Apple Lisa 2 (15903980608).jpg" (Wikimedia Commons):
// the tube at the left of a wide face, in a surround of the case's own plastic; at the right the louvres, the drive's
// slot with its thumb cut-out, and the badge.
inline constexpr BezelShape kLisaShapes[] = {
    {0.622f, 0.105f, 0.985f, 0.112f, BezelShape::Groove, 0},
    {0.622f, 0.143f, 0.985f, 0.150f, BezelShape::Groove, 0},
    {0.622f, 0.181f, 0.985f, 0.188f, BezelShape::Groove, 0},
    {0.622f, 0.219f, 0.985f, 0.226f, BezelShape::Groove, 0},
    {0.622f, 0.257f, 0.985f, 0.264f, BezelShape::Groove, 0},
    {0.622f, 0.295f, 0.985f, 0.302f, BezelShape::Groove, 0},
    {0.622f, 0.333f, 0.985f, 0.340f, BezelShape::Groove, 0},
    {0.622f, 0.371f, 0.985f, 0.378f, BezelShape::Groove, 0},
    {0.622f, 0.409f, 0.985f, 0.416f, BezelShape::Groove, 0},
    {0.622f, 0.447f, 0.985f, 0.454f, BezelShape::Groove, 0},
    {0.622f, 0.485f, 0.985f, 0.492f, BezelShape::Groove, 0},
    {0.622f, 0.523f, 0.985f, 0.530f, BezelShape::Groove, 0},
    {0.008f, 0.135f, 0.034f, 0.142f, BezelShape::Groove, 0},
    {0.008f, 0.210f, 0.034f, 0.217f, BezelShape::Groove, 0},
    {0.008f, 0.285f, 0.034f, 0.292f, BezelShape::Groove, 0},
    {0.008f, 0.360f, 0.034f, 0.367f, BezelShape::Groove, 0},
    {0.008f, 0.435f, 0.034f, 0.442f, BezelShape::Groove, 0},
    {0.008f, 0.510f, 0.034f, 0.517f, BezelShape::Groove, 0},
    {0.880f, 0.700f, 0.932f, 0.780f, BezelShape::Panel, 0},           // the thumb cut-out
    {0.735f, 0.732f, 0.926f, 0.746f, BezelShape::Plate, 0x1C1B19},    // the drive
};
inline constexpr BezelLabel kLisaLabels[] = {
    {"VITRINE", 0.880f, 0.900f, 0.022f, 0x5A5340, BezelLabel::Plate, true},
};

// The Cambridge Z88's lid (1988), measured from a photograph of one from above (Wikimedia Commons, "Cambridge Z88
// (1988) (24493869868).jpg"): black plastic, the display let into it, and on the silver strip below the display the
// keys PipeDream uses.
inline constexpr BezelShape kZ88Shapes[] = {
    {0.063f, 0.511f, 0.937f, 0.708f, BezelShape::Plate, 0xA9AEB1},
    {0.1905f, 0.522f, 0.1913f, 0.697f, BezelShape::Plate, 0x3A3D40},
    {0.3195f, 0.522f, 0.3203f, 0.697f, BezelShape::Plate, 0x3A3D40},
    {0.4405f, 0.522f, 0.4413f, 0.697f, BezelShape::Plate, 0x3A3D40},
    {0.5625f, 0.522f, 0.5633f, 0.697f, BezelShape::Plate, 0x3A3D40},
    {0.6885f, 0.522f, 0.6893f, 0.697f, BezelShape::Plate, 0x3A3D40},
    {0.8095f, 0.522f, 0.8103f, 0.697f, BezelShape::Plate, 0x3A3D40},
    {0.0f, 0.722f, 1.0f, 0.934f, BezelShape::Plate, 0x2A2B2D}, // the coarse band above the hinge
};
inline constexpr BezelLabel kZ88Labels[] = {
    {"Z88", 0.092f, 0.128f, 0.050f, 0xE4E6E8, BezelLabel::Small, false},
    {"ON/OFF: both SHIFT keys", 0.0700f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Insert character", 0.0700f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ U", 0.1654f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Insert reference", 0.0700f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ K", 0.1654f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Insert/overtype", 0.0700f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ V", 0.1654f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Insert row", 0.0700f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ N", 0.1654f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Delete last character", 0.1950f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"DEL", 0.2894f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Delete character", 0.1950f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ G", 0.2894f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Delete to end of line", 0.1950f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ D", 0.2894f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Delete word", 0.1950f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ T", 0.2894f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Delete row", 0.1950f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ Y", 0.2894f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Escape (abort)", 0.3240f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"ESC", 0.4154f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Delete character", 0.3240f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"SHIFT DEL", 0.3782f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Mark", 0.3240f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ Z", 0.4154f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Clear marks", 0.3240f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ Q", 0.4154f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Delete row", 0.3240f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ DEL", 0.4030f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Edit expression", 0.4450f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ X", 0.5354f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Column width", 0.4450f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ W", 0.5354f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Reformat paragraph", 0.4450f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ R", 0.5354f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Swap case", 0.4450f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ S", 0.5354f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Next option", 0.4450f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ J", 0.5354f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Options", 0.5670f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ O", 0.6584f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Recalculate", 0.5670f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ A", 0.6584f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Set margin", 0.5670f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ H", 0.6584f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Margin left", 0.5670f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"□ ←", 0.6584f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Margin right", 0.5670f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"□ →", 0.6584f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Previous word", 0.6930f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"SHIFT ←", 0.7586f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Next word", 0.6930f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"SHIFT →", 0.7586f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Screen up", 0.6930f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"SHIFT ↑", 0.7586f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Screen down", 0.6930f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"SHIFT ↓", 0.7586f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Previous column", 0.6930f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"SHIFT TAB", 0.7462f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Beginning of line", 0.8140f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ ←", 0.9064f, 0.5390f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"End of line", 0.8140f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ →", 0.9064f, 0.5745f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Top of column", 0.8140f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ ↑", 0.9064f, 0.6100f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Bottom of column", 0.8140f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"◇ ↓", 0.9064f, 0.6455f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"Next column", 0.8140f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
    {"TAB", 0.9064f, 0.6810f, 0.0165f, 0x1E2022, BezelLabel::Small, false},
};

// The Epson PX-8's lid (1984), measured from a photograph of one from the front (Wikimedia Commons, "Epson PX 8.jpg"): cream
// plastic, a black window with a scale of the columns, and a brushed strip with the slider for the angle of view.
inline constexpr BezelShape kPx8Shapes[] = {
    {0.0650f, 0.7855f, 0.9486f, 0.9600f, BezelShape::Plate, 0x4A4543},
    {0.1680f, 0.8580f, 0.2800f, 0.9270f, BezelShape::Plate, 0xA79F92},
    {0.2250f, 0.8580f, 0.2800f, 0.9270f, BezelShape::Plate, 0xCFC8BA},
};
inline constexpr BezelLabel kPx8Labels[] = {
    {"VITRINE", 0.0697f, 0.1020f, 0.0560f, 0x1C1B1A, BezelLabel::Logo, false},
    {"VIEW ANGLE", 0.3030f, 0.8980f, 0.0300f, 0xC8C4BC, BezelLabel::Small, false},
    {"PX-8", 0.8060f, 0.8750f, 0.0620f, 0xE0DCD4, BezelLabel::Small, false},
    {"1", 0.0937f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
    {"10", 0.1870f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
    {"20", 0.2907f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
    {"30", 0.3943f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
    {"40", 0.4980f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
    {"50", 0.6016f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
    {"60", 0.7053f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
    {"70", 0.8089f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
    {"80", 0.9126f, 0.7160f, 0.0230f, 0x9A9C98, BezelLabel::Small, true},
};

// The Canon X-07's upper part (1983), measured from a photograph of one from above (Wikimedia Commons, "Canon X-07.jpg"):
// grey plastic, a black panel with the display, the loudspeaker and the cursor pad, and the row of function keys.
inline constexpr BezelShape kX07Shapes[] = {
    {0.0214f, 0.1311f, 0.9822f, 0.8111f, BezelShape::Plate, 0x202325},
    {0.5710f, 0.5444f, 0.7031f, 0.6933f, BezelShape::Plate, 0xB9B8B3},
    {0.5710f, 0.5733f, 0.7031f, 0.5800f, BezelShape::Plate, 0x3A3A38},
    {0.5710f, 0.6022f, 0.7031f, 0.6089f, BezelShape::Plate, 0x3A3A38},
    {0.5710f, 0.6311f, 0.7031f, 0.6378f, BezelShape::Plate, 0x3A3A38},
    {0.5710f, 0.6622f, 0.7031f, 0.6689f, BezelShape::Plate, 0x3A3A38},
    {0.7966f, 0.1889f, 0.8837f, 0.3156f, BezelShape::Plate, 0xDEDAD2},
    {0.7595f, 0.3044f, 0.7994f, 0.5733f, BezelShape::Plate, 0xDEDAD2},
    {0.8144f, 0.3600f, 0.8665f, 0.5200f, BezelShape::Plate, 0xDEDAD2},
    {0.8815f, 0.3044f, 0.9215f, 0.5733f, BezelShape::Plate, 0xDEDAD2},
    {0.7987f, 0.5667f, 0.8851f, 0.6911f, BezelShape::Plate, 0xDEDAD2},
    {0.1021f, 0.8267f, 0.4868f, 0.9400f, BezelShape::Plate, 0x2E2F31},
    {0.1242f, 0.8867f, 0.1513f, 1.0000f, BezelShape::Plate, 0x6B93C4},
    {0.2020f, 0.8867f, 0.2291f, 1.0000f, BezelShape::Plate, 0x6B93C4},
    {0.2805f, 0.8867f, 0.3076f, 1.0000f, BezelShape::Plate, 0x6B93C4},
    {0.3583f, 0.8867f, 0.3854f, 1.0000f, BezelShape::Plate, 0x6B93C4},
    {0.4368f, 0.8867f, 0.4640f, 1.0000f, BezelShape::Plate, 0x6B93C4},
    {0.5432f, 0.8711f, 0.5703f, 0.9956f, BezelShape::Plate, 0xDEDAD2},
    {0.6210f, 0.8711f, 0.6481f, 0.9956f, BezelShape::Plate, 0xDEDAD2},
    {0.6995f, 0.8711f, 0.7266f, 0.9956f, BezelShape::Plate, 0xDEDAD2},
    {0.8016f, 0.8711f, 0.8287f, 0.9956f, BezelShape::Plate, 0xDEDAD2},
    {0.8801f, 0.8667f, 0.9065f, 0.9911f, BezelShape::Plate, 0xF07F1E},
};
inline constexpr BezelLabel kX07Labels[] = {
    {"Vitrine", 0.6360f, 0.2711f, 0.0500f, 0xD5D8DA, BezelLabel::Badge, true},
    {"X-07", 0.6374f, 0.4089f, 0.0900f, 0xD5D8DA, BezelLabel::Logo, true},
    {"HAND HELD COMPUTER", 0.6360f, 0.4867f, 0.0260f, 0xD5D8DA, BezelLabel::Small, true},
    {"F1", 0.1385f, 0.8578f, 0.0300f, 0xE6E6E4, BezelLabel::Plate, true},
    {"F2", 0.2163f, 0.8578f, 0.0300f, 0xE6E6E4, BezelLabel::Plate, true},
    {"F3", 0.2941f, 0.8578f, 0.0300f, 0xE6E6E4, BezelLabel::Plate, true},
    {"F4", 0.3704f, 0.8578f, 0.0300f, 0xE6E6E4, BezelLabel::Plate, true},
    {"F5", 0.4497f, 0.8578f, 0.0300f, 0xE6E6E4, BezelLabel::Plate, true},
    {"INS", 0.5567f, 0.8400f, 0.0300f, 0x3A3A3A, BezelLabel::Plate, true},
    {"DEL", 0.6345f, 0.8400f, 0.0300f, 0x3A3A3A, BezelLabel::Plate, true},
    {"HOME/CLR", 0.7138f, 0.8400f, 0.0300f, 0x3A3A3A, BezelLabel::Plate, true},
    {"OFF", 0.8137f, 0.8400f, 0.0300f, 0x3A3A3A, BezelLabel::Plate, true},
    {"ON/BREAK", 0.8936f, 0.8400f, 0.0300f, 0x3A3A3A, BezelLabel::Plate, true},
    {"1", 0.0985f, 0.7400f, 0.0200f, 0xD5D8DA, BezelLabel::Small, true},
    {"5", 0.1777f, 0.7400f, 0.0200f, 0xD5D8DA, BezelLabel::Small, true},
    {"10", 0.2784f, 0.7400f, 0.0200f, 0xD5D8DA, BezelLabel::Small, true},
    {"15", 0.3804f, 0.7400f, 0.0200f, 0xD5D8DA, BezelLabel::Small, true},
    {"20", 0.4811f, 0.7400f, 0.0200f, 0xD5D8DA, BezelLabel::Small, true},
};

// The Epson PX-4's display (1985), measured from a photograph of one from the front (Wikimedia Commons, "Epson PX-4 (HC-40,
// HX-40) (1985) (24493874268).jpg"): a black window with two scales, of 40 columns and of the 16 for Japanese characters.
inline constexpr BezelShape kPx4Shapes[] = {
    {0.0720f, 0.1510f, 0.9280f, 0.3000f, BezelShape::Plate, 0x18191A},
};
inline constexpr BezelLabel kPx4Labels[] = {
    {"VITRINE", 0.1190f, 0.0980f, 0.0530f, 0x1C1B1A, BezelLabel::Logo, false},
    {"1", 0.1518f, 0.7920f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
    {"10", 0.3130f, 0.7920f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
    {"20", 0.4946f, 0.7920f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
    {"30", 0.6762f, 0.7920f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
    {"40", 0.8591f, 0.7920f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
    {"1", 0.1924f, 0.2260f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
    {"5", 0.3767f, 0.2260f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
    {"10", 0.6098f, 0.2260f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
    {"15", 0.8428f, 0.2260f, 0.0260f, 0x9A9C98, BezelLabel::Small, true},
};

// The Amstrad NC100's case above its keys (1992), measured from a photograph of one from above (Wikimedia Commons,
// "Amstrad nc100.jpg"): dark grey plastic, a black window with a slanted corner round the LCD and the list of what Function
// and Control do with the top row, the loudspeaker's slots and the On/Off button.
inline constexpr BezelShape kNc100Shapes[] = {
    {0.0764f, 0.2364f, 0.9308f, 0.8537f, BezelShape::Plate, 0x18191B},
    {0.0791f, 0.0713f, 0.4796f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.4796f, 0.0823f, 0.4876f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.4875f, 0.0988f, 0.4916f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.4914f, 0.1098f, 0.4955f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.4954f, 0.1209f, 0.4995f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.4993f, 0.1319f, 0.5034f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5033f, 0.1429f, 0.5074f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5072f, 0.1539f, 0.5113f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5112f, 0.1649f, 0.5153f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5152f, 0.1759f, 0.5192f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5191f, 0.1869f, 0.5232f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5231f, 0.1979f, 0.5271f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5270f, 0.2090f, 0.5311f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5310f, 0.2200f, 0.5350f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.5349f, 0.2310f, 0.5390f, 0.2383f, BezelShape::Plate, 0x18191B},
    {0.7694f, 0.0563f, 0.8498f, 0.0638f, BezelShape::Plate, 0x141518},
    {0.7694f, 0.0844f, 0.8498f, 0.0919f, BezelShape::Plate, 0x141518},
    {0.7694f, 0.1126f, 0.8498f, 0.1201f, BezelShape::Plate, 0x141518},
    {0.7694f, 0.1407f, 0.8498f, 0.1482f, BezelShape::Plate, 0x141518},
    {0.7694f, 0.1689f, 0.8498f, 0.1764f, BezelShape::Plate, 0x141518},
    {0.7694f, 0.1970f, 0.8498f, 0.2045f, BezelShape::Plate, 0x141518},
    {0.8900f, 0.0713f, 0.9256f, 0.1670f, BezelShape::Plate, 0x101113},
    {0.9058f, 0.0863f, 0.9091f, 0.1220f, BezelShape::Plate, 0xD8DADC},
};
inline constexpr BezelLabel kNc100Labels[] = {
    {"Vitrine", 0.1324f, 0.2120f, 0.0720f, 0x5AA0DC, BezelLabel::Logo, false},
    {"Notepad", 0.2576f, 0.2326f, 0.0420f, 0xD8DADC, BezelLabel::Small, false},
    {"COMPUTER NC100", 0.3353f, 0.2326f, 0.0240f, 0xD8DADC, BezelLabel::Small, false},
    {"User friendly", 0.7945f, 0.3021f, 0.0320f, 0x5AA0DC, BezelLabel::Small, false},
    {"Function", 0.0784f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Control", 0.0784f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"1", 0.1337f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Spell text", 0.1337f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Spell word", 0.1337f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"2", 0.1912f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Documents", 0.1912f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Insert line", 0.1912f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"3", 0.2487f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Configure", 0.2487f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Delete line", 0.2487f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"4", 0.3063f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Codes on/off", 0.3063f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Insert on/off", 0.3063f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"5", 0.3638f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Find", 0.3638f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Find previous", 0.3638f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"6", 0.4213f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Replace", 0.4213f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Find next", 0.4213f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"7", 0.4788f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Layout", 0.4788f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Bold", 0.4788f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"8", 0.5363f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Status", 0.5363f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Underline", 0.5363f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"9", 0.5938f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Mark block", 0.5938f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Page back", 0.5938f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"0", 0.6513f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Copy block", 0.6513f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Page forward", 0.6513f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"-", 0.7088f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Move block", 0.7088f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Italic", 0.7088f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"=", 0.7663f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Word count", 0.7663f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Centre", 0.7663f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"Del→", 0.8238f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Delete block", 0.8238f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Delete end", 0.8238f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"←Del", 0.8814f, 0.7486f, 0.0300f, 0xD6D6D6, BezelLabel::Small, false},
    {"Delete text", 0.8814f, 0.7936f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Delete start", 0.8814f, 0.8293f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
};

// The Amstrad NC200's lid (1993), measured from a photograph (Wikimedia Commons, "Amstrad NC200 front view.jpg").
inline constexpr BezelShape kNc200Shapes[] = {
    {0.0750f, 0.8420f, 0.9130f, 0.9800f, BezelShape::Plate, 0x17181A},
};
inline constexpr BezelLabel kNc200Labels[] = {
    {"Vitrine", 0.5000f, 0.1150f, 0.0400f, 0x3A3530, BezelLabel::Logo, true},
    {"Function", 0.0860f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Control", 0.0860f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"1", 0.1340f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Spell text", 0.1340f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Spell word", 0.1340f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"2", 0.1891f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Documents", 0.1891f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Insert line", 0.1891f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"3", 0.2442f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Configure", 0.2442f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Delete line", 0.2442f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"4", 0.2993f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Codes on/off", 0.2993f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Insert on/off", 0.2993f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"5", 0.3544f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Find", 0.3544f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Find previous", 0.3544f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"6", 0.4095f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Replace", 0.4095f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Find next", 0.4095f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"7", 0.4646f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Layout", 0.4646f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Bold", 0.4646f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"8", 0.5197f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Status", 0.5197f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Underline", 0.5197f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"9", 0.5748f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Mark block", 0.5748f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Page back", 0.5748f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"0", 0.6299f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Copy block", 0.6299f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Page forward", 0.6299f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"-", 0.6850f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Move block", 0.6850f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Italic", 0.6850f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"=", 0.7401f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Word count", 0.7401f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Centre", 0.7401f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"Del→", 0.7952f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Delete block", 0.7952f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Delete end", 0.7952f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
    {"←Del", 0.8503f, 0.8680f, 0.0280f, 0xD6D6D6, BezelLabel::Small, false},
    {"Delete text", 0.8503f, 0.9120f, 0.0240f, 0xE8D24A, BezelLabel::Small, false},
    {"Delete start", 0.8503f, 0.9550f, 0.0240f, 0xD6D6D6, BezelLabel::Small, false},
};

// The TRS-80 Model 100's case above its keys (1983), measured from a photograph of one from above (Wikimedia Commons,
// "Radio Shack TRS-80 Model 100.jpg"): beige plastic, the LCD deep in a black frame with the numbers of the function keys
// under it, and at the right the plate and the low-battery lamp. The Tandy 102's has another plate.
inline constexpr BezelShape kModel100Shapes[] = {
    {0.846f, 0.214f, 0.955f, 0.652f, BezelShape::Plate, 0x17181A},
    {0.850f, 0.226f, 0.951f, 0.640f, BezelShape::Plate, 0xB9BBBE},
    {0.854f, 0.236f, 0.947f, 0.368f, BezelShape::Plate, 0x1B1C1F},
    {0.854f, 0.460f, 0.947f, 0.628f, BezelShape::Plate, 0x1B1C1F},
    {0.867f, 0.740f, 0.878f, 0.776f, BezelShape::RoundButton, 0x5A1A1C},
};
inline constexpr BezelLabel kModel100Labels[] = {
    {"= 1 =", 0.1683f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 2 =", 0.2492f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 3 =", 0.3301f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 4 =", 0.4110f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 5 =", 0.4919f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 6 =", 0.5728f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 7 =", 0.6537f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 8 =", 0.7346f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"VITRINE", 0.9005f, 0.302f, 0.046f, 0xF0F0EE, BezelLabel::Plate, true},
    {"TRS-80", 0.9005f, 0.416f, 0.030f, 0x1B1C1F, BezelLabel::Plate, true},
    {"MODEL 100", 0.9005f, 0.500f, 0.027f, 0xF0F0EE, BezelLabel::Plate, true},
    {"PORTABLE", 0.9005f, 0.544f, 0.027f, 0xF0F0EE, BezelLabel::Plate, true},
    {"COMPUTER", 0.9005f, 0.588f, 0.027f, 0xF0F0EE, BezelLabel::Plate, true},
};
inline constexpr BezelShape kTandy102Shapes[] = {
    {0.853f, 0.214f, 0.955f, 0.560f, BezelShape::Plate, 0xA08F70},
    {0.856f, 0.224f, 0.952f, 0.550f, BezelShape::Plate, 0x2B2C2B},
    {0.872f, 0.640f, 0.883f, 0.676f, BezelShape::RoundButton, 0x5A1A1C},
};
inline constexpr BezelLabel kTandy102Labels[] = {
    {"= 1 =", 0.1683f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 2 =", 0.2492f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 3 =", 0.3301f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 4 =", 0.4110f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 5 =", 0.4919f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 6 =", 0.5728f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 7 =", 0.6537f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"= 8 =", 0.7346f, 0.8340f, 0.0190f, 0xD8D6CC, BezelLabel::Small, true},
    {"VITRINE", 0.904f, 0.292f, 0.042f, 0xC0AE8A, BezelLabel::Plate, true},
    {"102", 0.904f, 0.362f, 0.046f, 0xC0AE8A, BezelLabel::Plate, true},
    {"PORTABLE", 0.904f, 0.448f, 0.026f, 0xC0AE8A, BezelLabel::Plate, true},
    {"COMPUTER", 0.904f, 0.494f, 0.026f, 0xC0AE8A, BezelLabel::Plate, true},
};

// The Epson HX-20's case above its keys (1982), measured from a photograph (Wikimedia Commons, "2023-01-23 Epson
// HX-20.jpg") straightened to a view from above: the printer at the left, the LCD in its grey frame on a champagne plate,
// the loudspeaker's holes under it (rows here), and the microcassette drive.
inline constexpr BezelShape kHx20Shapes[] = {
    {0.0055f, 0.7383f, 0.3497f, 0.7447f, BezelShape::Groove, 0},
    {0.0055f, 0.3809f, 0.3497f, 0.3872f, BezelShape::Groove, 0},
    {0.3483f, 0.0000f, 0.3503f, 0.7426f, BezelShape::Groove, 0},
    {0.7690f, 0.0000f, 0.7710f, 1.0000f, BezelShape::Groove, 0},
    {0.7710f, 0.7426f, 1.0000f, 0.7489f, BezelShape::Groove, 0},
    {0.7710f, 0.0957f, 1.0000f, 0.1021f, BezelShape::Groove, 0},
    {0.3676f, 0.1000f, 0.7517f, 0.7404f, BezelShape::Plate, 0xC6BAAE},
    {0.0621f, 0.3021f, 0.2828f, 0.3745f, BezelShape::Plate, 0xA5A29B},
    {0.0621f, 0.4106f, 0.2841f, 0.5787f, BezelShape::Plate, 0x1E1D1B},
    {0.0703f, 0.4255f, 0.2759f, 0.5319f, BezelShape::Plate, 0xE4E1D6},
    {0.7890f, 0.3617f, 0.9890f, 0.7404f, BezelShape::Panel, 0},
    {0.8110f, 0.4426f, 0.9669f, 0.6213f, BezelShape::Plate, 0xE6E6E2},
    {0.8276f, 0.4723f, 0.9448f, 0.6000f, BezelShape::Plate, 0x232326},
    {0.8297f, 0.4787f, 0.8669f, 0.5936f, BezelShape::Socket, 0},
    {0.9055f, 0.4787f, 0.9428f, 0.5936f, BezelShape::Socket, 0},
    {0.0207f, 0.9000f, 0.0724f, 0.9447f, BezelShape::Plate, 0x1B1A19},
    {0.1510f, 0.9000f, 0.2048f, 0.9489f, BezelShape::Plate, 0x1B1A19},
    {0.5490f, 0.8085f, 0.7255f, 0.8213f, BezelShape::Plate, 0x4A4743},
    {0.5490f, 0.8415f, 0.7255f, 0.8543f, BezelShape::Plate, 0x4A4743},
    {0.5490f, 0.8745f, 0.7255f, 0.8872f, BezelShape::Plate, 0x4A4743},
    {0.5490f, 0.9074f, 0.7255f, 0.9202f, BezelShape::Plate, 0x4A4743},
    {0.5490f, 0.9404f, 0.7255f, 0.9532f, BezelShape::Plate, 0x4A4743},
    {0.8931f, 0.9085f, 0.9034f, 0.9404f, BezelShape::RoundButton, 0x5A1A1C},
};
inline constexpr BezelLabel kHx20Labels[] = {
    {"VITRINE", 0.4055f, 0.0511f, 0.0468f, 0x2A2A2C, BezelLabel::Badge, true},
    {"HX-20", 0.7138f, 0.0574f, 0.0426f, 0x2A2A2C, BezelLabel::Plate, true},
    {"PRINTER", 0.0483f, 0.8511f, 0.0213f, 0x2A2A2C, BezelLabel::Small, true},
    {"OFF   ON", 0.0469f, 0.8787f, 0.0213f, 0x2A2A2C, BezelLabel::Small, true},
    {"PAPER", 0.1786f, 0.8511f, 0.0213f, 0x2A2A2C, BezelLabel::Small, true},
    {"FEED", 0.1786f, 0.8787f, 0.0213f, 0x2A2A2C, BezelLabel::Small, true},
    {"PUSH", 0.0241f, 0.4766f, 0.0191f, 0x6E6B66, BezelLabel::Small, true},
    {"MICRO CASSETTE DRIVE", 0.8552f, 0.8362f, 0.0277f, 0x2A2A2C, BezelLabel::Small, true},
    {"REC", 0.9193f, 0.9255f, 0.0234f, 0x2A2A2C, BezelLabel::Small, true},
};

// The Olivetti M10's lid (1983), measured from a photograph (Wikimedia Commons, "Olivetti M10 in museum.jpg"): olive,
// under a clear cover, with the numbers of the function keys under the display.
inline constexpr BezelShape kOlivettiM10Shapes[] = {
    {0.004f, 0.012f, 0.996f, 0.016f, BezelShape::Groove, 0},
    {0.914f, 0.770f, 0.924f, 0.800f, BezelShape::RoundButton, 0x3A1214},
};
inline constexpr BezelLabel kOlivettiM10Labels[] = {
    {"F1", 0.1910f, 0.8620f, 0.0220f, 0xE4E6D4, BezelLabel::Small, true},
    {"F2", 0.2807f, 0.8620f, 0.0220f, 0xE4E6D4, BezelLabel::Small, true},
    {"F3", 0.3704f, 0.8620f, 0.0220f, 0xE4E6D4, BezelLabel::Small, true},
    {"F4", 0.4601f, 0.8620f, 0.0220f, 0xE4E6D4, BezelLabel::Small, true},
    {"F5", 0.5498f, 0.8620f, 0.0220f, 0xE4E6D4, BezelLabel::Small, true},
    {"F6", 0.6395f, 0.8620f, 0.0220f, 0xE4E6D4, BezelLabel::Small, true},
    {"F7", 0.7292f, 0.8620f, 0.0220f, 0xE4E6D4, BezelLabel::Small, true},
    {"F8", 0.8189f, 0.8620f, 0.0220f, 0xE4E6D4, BezelLabel::Small, true},
    {"VITRINE", 0.9130f, 0.2620f, 0.0620f, 0xEEF0E2, BezelLabel::Plate, true},
    {"M10", 0.9130f, 0.3450f, 0.0500f, 0xEEF0E2, BezelLabel::Plate, true},
    {"BATTERY LOW", 0.9190f, 0.8500f, 0.0200f, 0xE4E6D4, BezelLabel::Small, true},
};

// The NEC PC-8201's top half (1983), measured from a photograph (Wikimedia Commons, "NEC PC-8201A -- top.jpg"):
// off-white, the display in a green frame, and the function keys under it.
inline constexpr BezelShape kPc8201Shapes[] = {
    {0.0025f, 0.1137f, 0.0911f, 0.1206f, BezelShape::Groove, 0},
    {0.8454f, 0.1137f, 0.9967f, 0.1206f, BezelShape::Groove, 0},
    {0.0025f, 0.7262f, 0.0911f, 0.7332f, BezelShape::Groove, 0},
    {0.8454f, 0.7262f, 0.9983f, 0.7332f, BezelShape::Groove, 0},
    {0.0702f, 0.9049f, 0.1236f, 0.9675f, BezelShape::Plate, 0x8C8279},
    {0.1520f, 0.9049f, 0.2306f, 0.9675f, BezelShape::Plate, 0x8C8279},
    {0.2456f, 0.9049f, 0.3241f, 0.9675f, BezelShape::Plate, 0x8C8279},
    {0.3392f, 0.9049f, 0.4177f, 0.9675f, BezelShape::Plate, 0x8C8279},
    {0.4336f, 0.9049f, 0.5121f, 0.9675f, BezelShape::Plate, 0x8C8279},
    {0.5255f, 0.9049f, 0.6048f, 0.9675f, BezelShape::Plate, 0x8C8279},
    {0.8747f, 0.6265f, 0.8981f, 0.6520f, BezelShape::Plate, 0x4A2030},
};
inline constexpr BezelLabel kPc8201Labels[] = {
    {"STOP", 0.0986f, 0.8724f, 0.0220f, 0x3A3835, BezelLabel::Small, true},
    {"f·1", 0.1921f, 0.8724f, 0.0220f, 0x3A3835, BezelLabel::Small, true},
    {"f·2", 0.2857f, 0.8724f, 0.0220f, 0x3A3835, BezelLabel::Small, true},
    {"f·3", 0.3784f, 0.8724f, 0.0220f, 0x3A3835, BezelLabel::Small, true},
    {"f·4", 0.4720f, 0.8724f, 0.0220f, 0x3A3835, BezelLabel::Small, true},
    {"f·5", 0.5647f, 0.8724f, 0.0220f, 0x3A3835, BezelLabel::Small, true},
    {"VITRINE", 0.9181f, 0.1833f, 0.0460f, 0x2A2927, BezelLabel::Plate, true},
    {"PC-8201", 0.9181f, 0.2506f, 0.0360f, 0x2A2927, BezelLabel::Plate, true},
    {"LOW BATTERY", 0.9156f, 0.6984f, 0.0220f, 0x3A3835, BezelLabel::Small, true},
};

// The Tandy 200's lid (1984), measured from a photograph (Wikimedia Commons, "Tandy 102 and 200.jpg"): the larger LCD in a
// grey-green frame, and the two rubber feet that meet the case when it is closed.
inline constexpr BezelShape kTandy200Shapes[] = {
    {0.008f, 0.014f, 0.030f, 0.056f, BezelShape::RoundButton, 0x9A958E},
    {0.970f, 0.014f, 0.992f, 0.056f, BezelShape::RoundButton, 0x9A958E},
    {0.030f, 0.066f, 0.970f, 0.070f, BezelShape::Groove, 0},
    {0.030f, 0.950f, 0.970f, 0.954f, BezelShape::Groove, 0},
};
inline constexpr BezelLabel kTandy200Labels[] = {
    {"= 1 =", 0.2088f, 0.8830f, 0.0130f, 0xC9C8B8, BezelLabel::Small, true},
    {"= 2 =", 0.2916f, 0.8830f, 0.0130f, 0xC9C8B8, BezelLabel::Small, true},
    {"= 3 =", 0.3744f, 0.8830f, 0.0130f, 0xC9C8B8, BezelLabel::Small, true},
    {"= 4 =", 0.4573f, 0.8830f, 0.0130f, 0xC9C8B8, BezelLabel::Small, true},
    {"= 5 =", 0.5401f, 0.8830f, 0.0130f, 0xC9C8B8, BezelLabel::Small, true},
    {"= 6 =", 0.6229f, 0.8830f, 0.0130f, 0xC9C8B8, BezelLabel::Small, true},
    {"= 7 =", 0.7057f, 0.8830f, 0.0130f, 0xC9C8B8, BezelLabel::Small, true},
    {"= 8 =", 0.7885f, 0.8830f, 0.0130f, 0xC9C8B8, BezelLabel::Small, true},
};

// Tatung's colour monitor, as sold beside the Einstein, from a photograph (Wikimedia Commons, "Tatung RGB
// monitor.jpg"): a dark brown-black case, a deep stepped black surround, and on the chin the badge (VITRINE
// here) at the right, "RGB Monitor" lettered in red at the lower left, the flap and the power button.
inline constexpr BezelShape kTatungShapes[] = {
    {0.02f, 0.862f, 0.98f, 0.866f, BezelShape::Groove, 0},
    {0.30f, 0.905f, 0.72f, 0.965f, BezelShape::Panel, 0},             // the flap
    {0.80f, 0.912f, 0.86f, 0.952f, BezelShape::Button, 0},            // power
    {0.88f, 0.925f, 0.894f, 0.939f, BezelShape::Light, 0},
};
inline constexpr BezelLabel kTatungLabels[] = {
    {"VITRINE", 0.84f, 0.885f, 0.014f, 0xDADADA, BezelLabel::Plate, true},
    {"RGB Monitor", 0.13f, 0.950f, 0.013f, 0xD8452F, BezelLabel::Plate, true},
};

// Tandy's CM-8, the CoCo 3's own colour monitor (a light grey case, a dark surround, the badge on the chin): drawn
// from photographs of the CM-8 beside a CoCo 3, on the Cub's monitor case shape.
inline constexpr BezelLabel kCm8Labels[] = {
    {"VITRINE", 0.10f, 0.940f, 0.013f, 0x54565A, BezelLabel::Plate, true},
    {"CM-8", 0.80f, 0.940f, 0.014f, 0x54565A, BezelLabel::Plate, true},
};

// ---- The Amiga's monitors (backlog item 20), each measured from a straight-on photograph in the Big Book of Amiga
// Hardware (bigbookofamigahardware.com, Monitors), used only to measure from. Commodore's badge reads VITRINE, as on
// the 1084S; the model numbers stay.

// The 1080, the Amiga 1000's monitor (1985): a warm beige case with a deep surround of the same plastic, the logo
// on the chin at the left, a small power button at the right and a lip along the bottom.
inline constexpr BezelShape kC1080Shapes[] = {
    {0.03f, 0.935f, 0.97f, 0.939f, BezelShape::Groove, 0},
    {0.880f, 0.858f, 0.930f, 0.892f, BezelShape::Button, 0},
    {0.905f, 0.900f, 0.918f, 0.908f, BezelShape::Light, 0},
    {0.020f, 0.950f, 0.085f, 0.975f, BezelShape::Button, 0}, // the power switch under the lip
};
inline constexpr BezelLabel kC1080Labels[] = {
    {"Vitrine", 0.235f, 0.880f, 0.030f, 0x5A5550, BezelLabel::Badge, true},
};

// The Daewoo case Commodore used from about 1990 for the 1084S-D, the 1085S and the 1083S: an off-white case with a
// light grey surround, a silver plate with the maker and model at the chin's left, a small lamp at its right, and a
// ledge below with the controls (a switch and four small round buttons) behind a recessed strip.
inline constexpr BezelShape kDaewooShapes[] = {
    {0.083f, 0.813f, 0.263f, 0.854f, BezelShape::Plate, 0xC9CDD2},   // the badge plate
    {0.855f, 0.842f, 0.868f, 0.850f, BezelShape::Light, 0},
    {0.015f, 0.862f, 0.985f, 0.866f, BezelShape::Groove, 0},         // the ledge
    {0.097f, 0.905f, 0.903f, 0.972f, BezelShape::Panel, 0},          // the controls' recess
    {0.342f, 0.912f, 0.372f, 0.935f, BezelShape::Button, 0},         // the switch
    {0.488f, 0.913f, 0.512f, 0.938f, BezelShape::RoundButton, 0xC4C4C0},
    {0.556f, 0.913f, 0.580f, 0.938f, BezelShape::RoundButton, 0xC4C4C0},
    {0.624f, 0.913f, 0.648f, 0.938f, BezelShape::RoundButton, 0xC4C4C0},
    {0.693f, 0.913f, 0.717f, 0.938f, BezelShape::RoundButton, 0xC4C4C0},
};
inline constexpr BezelLabel kC1084sdLabels[] = {
    {"Vitrine 1084S", 0.173f, 0.826f, 0.019f, 0x2C3E66, BezelLabel::Plate, true},
    {"VIDEO MONITOR", 0.173f, 0.845f, 0.0085f, 0x2C3E66, BezelLabel::Small, true},
};
inline constexpr BezelLabel kC1085sLabels[] = {
    {"Vitrine 1085S", 0.173f, 0.826f, 0.019f, 0x2C3E66, BezelLabel::Plate, true},
    {"VIDEO MONITOR", 0.173f, 0.845f, 0.0085f, 0x2C3E66, BezelLabel::Small, true},
};
inline constexpr BezelLabel kC1083sLabels[] = {
    {"Vitrine 1083S", 0.173f, 0.826f, 0.019f, 0x2C3E66, BezelLabel::Plate, true},
    {"VIDEO MONITOR", 0.173f, 0.845f, 0.0085f, 0x2C3E66, BezelLabel::Small, true},
};

// The 1081 (1986, Philips-built like the first 1084): the 1084's case, its plate reading the model.
inline constexpr BezelLabel kC1081Labels[] = {
    {"1081", 0.0785f, 0.9285f, 0.022f, 0x3C7FC0, BezelLabel::Badge, true},
    {"Vitrine", 0.474f, 0.940f, 0.024f, 0x1F4E9A, BezelLabel::Badge, true},
    {"POWER", 0.850f, 0.962f, 0.0080f, 0x333333, BezelLabel::Plate, true},
};

// The 1950 and 1960 multiscan monitors (the A3000's): a tall off-white case with a grey surround, the silver plate at
// the chin's left, the scan-mode lamps and the round power button with its lamp at the right, and a small door over
// the controls at the bottom right.
inline constexpr BezelShape kC1950Shapes[] = {
    {0.103f, 0.894f, 0.287f, 0.936f, BezelShape::Plate, 0xC9CDD2},   // the badge plate
    {0.640f, 0.930f, 0.650f, 0.938f, BezelShape::Light, 0x3B7BE6},   // the scan-mode lamps
    {0.665f, 0.930f, 0.675f, 0.938f, BezelShape::Light, 0xE0A020},
    {0.690f, 0.930f, 0.700f, 0.938f, BezelShape::Light, 0x3FD25A},
    {0.715f, 0.930f, 0.725f, 0.938f, BezelShape::Light, 0},
    {0.812f, 0.915f, 0.840f, 0.945f, BezelShape::RoundButton, 0},    // power
    {0.858f, 0.927f, 0.874f, 0.933f, BezelShape::Light, 0x3FD25A},
    {0.015f, 0.951f, 0.985f, 0.955f, BezelShape::Groove, 0},
    {0.788f, 0.956f, 0.865f, 0.987f, BezelShape::Plate, 0xCDC7B7},          // the controls' door
};
inline constexpr BezelLabel kC1950Labels[] = {
    {"Vitrine 1950", 0.195f, 0.915f, 0.019f, 0x2C3E66, BezelLabel::Plate, true},
};
inline constexpr BezelLabel kC1960Labels[] = {
    {"Vitrine 1960", 0.195f, 0.915f, 0.019f, 0x2C3E66, BezelLabel::Plate, true},
};

// The 1942 (the A1200's and A4000's dual-scan monitor, 1993): a white case with a putty surround, the maker and model
// printed on the surround's bottom left, and a ledge with a row of small push buttons along the bottom.
inline constexpr BezelShape kC1942Shapes[] = {
    {0.020f, 0.880f, 0.980f, 0.884f, BezelShape::Groove, 0},
    {0.300f, 0.912f, 0.330f, 0.935f, BezelShape::Button, 0},
    {0.360f, 0.912f, 0.390f, 0.935f, BezelShape::Button, 0},
    {0.420f, 0.912f, 0.450f, 0.935f, BezelShape::Button, 0},
    {0.480f, 0.912f, 0.510f, 0.935f, BezelShape::Button, 0},
    {0.540f, 0.912f, 0.570f, 0.935f, BezelShape::Button, 0},
    {0.840f, 0.905f, 0.880f, 0.940f, BezelShape::Button, 0},          // power
    {0.900f, 0.918f, 0.914f, 0.926f, BezelShape::Light, 0x3FD25A},
};
inline constexpr BezelLabel kC1942Labels[] = {
    {"Vitrine", 0.140f, 0.835f, 0.016f, 0x2C3E66, BezelLabel::Plate, true},
    {"1942", 0.140f, 0.855f, 0.011f, 0x2C3E66, BezelLabel::Plate, true},
};

// The Osborne 1's face (1981), from photographs of an open one (Wikimedia Commons, "Osborne 1 open.jpg"): a dark brown
// panel with its 5" tube in the middle, a drive and a pocket for disks at either side, and the sockets, the knobs and
// the badge below. A monochrome tube: no mask.
inline constexpr BezelShape kOsborne1Shapes[] = {
    {0.035f, 0.120f, 0.365f, 0.470f, BezelShape::Plate, 0x2F2823}, // drive A
    {0.055f, 0.285f, 0.345f, 0.305f, BezelShape::Groove, 0},
    {0.155f, 0.190f, 0.245f, 0.345f, BezelShape::Plate, 0x3B332C}, // its latch
    {0.085f, 0.410f, 0.093f, 0.424f, BezelShape::Light, 0},
    {0.660f, 0.120f, 0.965f, 0.470f, BezelShape::Plate, 0x2F2823}, // drive B
    {0.680f, 0.285f, 0.945f, 0.305f, BezelShape::Groove, 0},
    {0.765f, 0.190f, 0.855f, 0.345f, BezelShape::Plate, 0x3B332C},
    {0.705f, 0.410f, 0.713f, 0.424f, BezelShape::Light, 0},
    {0.045f, 0.520f, 0.355f, 0.650f, BezelShape::Plate, 0x16120F}, // the pockets for disks
    {0.670f, 0.520f, 0.955f, 0.650f, BezelShape::Plate, 0x16120F},
    {0.400f, 0.060f, 0.625f, 0.140f, BezelShape::Panel, 0}, // the air holes
    {0.050f, 0.690f, 0.350f, 0.755f, BezelShape::Panel, 0},
    {0.700f, 0.690f, 0.950f, 0.755f, BezelShape::Panel, 0},
    {0.085f, 0.820f, 0.125f, 0.860f, BezelShape::Socket, 0}, // the modem, the RS-232 and the IEEE-488
    {0.170f, 0.820f, 0.255f, 0.860f, BezelShape::Socket, 0},
    {0.290f, 0.820f, 0.375f, 0.860f, BezelShape::Socket, 0},
    {0.405f, 0.820f, 0.515f, 0.860f, BezelShape::Socket, 0},             // the keyboard
    {0.612f, 0.690f, 0.638f, 0.745f, BezelShape::RoundButton, 0x1E1915}, // brightness and contrast
    {0.652f, 0.690f, 0.678f, 0.745f, BezelShape::RoundButton, 0x1E1915},
    {0.740f, 0.815f, 0.815f, 0.860f, BezelShape::Plate, 0x1E1915}, // the plug of the monitor's socket
    {0.850f, 0.815f, 0.872f, 0.862f, BezelShape::RoundButton, 0x1E1915}, // reset
    {0.900f, 0.820f, 0.935f, 0.860f, BezelShape::Socket, 0},
};
inline constexpr BezelLabel kOsborne1Labels[] = {
    {"VITRINE", 0.590f, 0.845f, 0.030f, 0xE6DFD0, BezelLabel::Badge, true},
    {"COMPUTER CORPORATION", 0.590f, 0.880f, 0.009f, 0xE6DFD0, BezelLabel::Small, true},
    {"MODEM", 0.105f, 0.895f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
    {"SERIAL RS232", 0.212f, 0.895f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
    {"IEEE-488", 0.332f, 0.895f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
    {"KEYBOARD", 0.460f, 0.895f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
    {"BRT", 0.625f, 0.772f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
    {"CONTR", 0.665f, 0.772f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
    {"EXT. VIDEO", 0.777f, 0.895f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
    {"RESET", 0.861f, 0.895f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
    {"BATT", 0.917f, 0.895f, 0.011f, 0xD8D0C2, BezelLabel::Small, true},
};

// The Osborne Executive's front, from a photograph (Wikimedia Commons, "Osborne-Executive--Museum-Enter-6094719.jpg"):
// dark blue plastic, two drives of half height at the left over a pocket for disks, the 7" amber tube in the middle, the
// air holes and the name at the right, and the sockets along the bottom. A monochrome tube: no mask.
inline constexpr BezelShape kOsborneExecutiveShapes[] = {
    {0.070f, 0.110f, 0.360f, 0.395f, BezelShape::Plate, 0x1B1B1F}, // drive A
    {0.085f, 0.215f, 0.348f, 0.232f, BezelShape::Groove, 0},
    {0.172f, 0.180f, 0.257f, 0.320f, BezelShape::Plate, 0x29292E}, // its latch
    {0.114f, 0.308f, 0.121f, 0.326f, BezelShape::Light, 0},
    {0.070f, 0.405f, 0.360f, 0.625f, BezelShape::Plate, 0x1B1B1F}, // drive B
    {0.085f, 0.460f, 0.348f, 0.477f, BezelShape::Groove, 0},
    {0.172f, 0.430f, 0.257f, 0.570f, BezelShape::Plate, 0x29292E},
    {0.114f, 0.545f, 0.121f, 0.563f, BezelShape::Light, 0},
    {0.070f, 0.655f, 0.360f, 0.785f, BezelShape::Plate, 0x101014}, // the pocket for disks
    {0.742f, 0.105f, 0.943f, 0.560f, BezelShape::Panel, 0},        // the air holes
    {0.755f, 0.680f, 0.872f, 0.692f, BezelShape::Plate, 0xB3402E}, // the stripe under the name
    {0.900f, 0.570f, 0.937f, 0.695f, BezelShape::Plate, 0x17171B}, // reset
    {0.603f, 0.840f, 0.630f, 0.915f, BezelShape::RoundButton, 0x1E212C}, // brightness and contrast
    {0.658f, 0.840f, 0.685f, 0.915f, BezelShape::RoundButton, 0x1E212C},
    {0.090f, 0.880f, 0.190f, 0.935f, BezelShape::Socket, 0}, // the modem, the printer, the IEEE-488 and the keyboard
    {0.215f, 0.880f, 0.315f, 0.935f, BezelShape::Socket, 0},
    {0.340f, 0.880f, 0.440f, 0.935f, BezelShape::Socket, 0},
    {0.465f, 0.880f, 0.525f, 0.935f, BezelShape::Socket, 0},
    {0.720f, 0.880f, 0.785f, 0.935f, BezelShape::Plate, 0x17171B},
    {0.905f, 0.880f, 0.930f, 0.935f, BezelShape::Socket, 0}, // the external monitor's
};
inline constexpr BezelLabel kOsborneExecutiveLabels[] = {
    {"EXECUTIVE", 0.814f, 0.630f, 0.034f, 0xD8DAE0, BezelLabel::Badge, true},
    {"BRT", 0.616f, 0.815f, 0.011f, 0x9CA0AE, BezelLabel::Small, true},
    {"CONTR", 0.671f, 0.815f, 0.011f, 0x9CA0AE, BezelLabel::Small, true},
};

// The Kaypros' face, from photographs (Wikimedia Commons, "Kaypro II.jpg", "Kaypro 2.jpg" and
// "Kaypro 10 (17361923385).jpg"): a grey steel case with its 9" green tube at the left in a deep black surround and
// the drives at the right: two of full height on the II and 4, two of half height on the 2X, and one upright on the 10
// beside its hard disk. A monochrome tube: no mask.
inline constexpr BezelShape kKayproIiShapes[] = {
    {0.585f, 0.130f, 0.972f, 0.900f, BezelShape::Plate, 0x232325}, // the black panel
    {0.690f, 0.150f, 0.955f, 0.500f, BezelShape::Plate, 0x2B2B2D}, // drive A
    {0.705f, 0.292f, 0.940f, 0.310f, BezelShape::Groove, 0},
    {0.785f, 0.185f, 0.860f, 0.340f, BezelShape::Plate, 0x353538},
    {0.750f, 0.420f, 0.757f, 0.432f, BezelShape::Light, 0},
    {0.690f, 0.530f, 0.955f, 0.880f, BezelShape::Plate, 0x2B2B2D}, // drive B
    {0.705f, 0.672f, 0.940f, 0.690f, BezelShape::Groove, 0},
    {0.785f, 0.565f, 0.860f, 0.720f, BezelShape::Plate, 0x353538},
    {0.750f, 0.800f, 0.757f, 0.812f, BezelShape::Light, 0},
    {0.628f, 0.494f, 0.635f, 0.506f, BezelShape::Light, 0}, // power
};
inline constexpr BezelLabel kKayproIiLabels[] = {
    {"DRIVE A", 0.632f, 0.310f, 0.016f, 0xE8E8E8, BezelLabel::Plate, true},
    {"POWER", 0.632f, 0.540f, 0.016f, 0xE8E8E8, BezelLabel::Plate, true},
    {"DRIVE B", 0.632f, 0.690f, 0.016f, 0xE8E8E8, BezelLabel::Plate, true},
};
inline constexpr BezelShape kKaypro2xShapes[] = {
    {0.585f, 0.130f, 0.972f, 0.900f, BezelShape::Plate, 0x232325},
    {0.690f, 0.230f, 0.955f, 0.415f, BezelShape::Plate, 0x2B2B2D}, // drive A
    {0.705f, 0.285f, 0.940f, 0.303f, BezelShape::Groove, 0},
    {0.785f, 0.262f, 0.860f, 0.345f, BezelShape::Plate, 0x353538},
    {0.700f, 0.250f, 0.735f, 0.268f, BezelShape::Plate, 0x8C7A3C}, // PUSH
    {0.690f, 0.605f, 0.955f, 0.790f, BezelShape::Plate, 0x2B2B2D}, // drive B
    {0.705f, 0.660f, 0.940f, 0.678f, BezelShape::Groove, 0},
    {0.785f, 0.637f, 0.860f, 0.720f, BezelShape::Plate, 0x353538},
    {0.700f, 0.625f, 0.735f, 0.643f, BezelShape::Plate, 0x8C7A3C},
    {0.628f, 0.494f, 0.635f, 0.506f, BezelShape::Light, 0},
};
inline constexpr BezelLabel kKaypro2xLabels[] = {
    {"A", 0.632f, 0.320f, 0.018f, 0xE8E8E8, BezelLabel::Plate, true},
    {"POWER", 0.632f, 0.540f, 0.016f, 0xE8E8E8, BezelLabel::Plate, true},
    {"B", 0.632f, 0.700f, 0.018f, 0xE8E8E8, BezelLabel::Plate, true},
};
inline constexpr BezelShape kKaypro10Shapes[] = {
    {0.600f, 0.230f, 0.970f, 0.234f, BezelShape::Plate, 0xB4B6BC}, // the panel's white lines
    {0.600f, 0.330f, 0.970f, 0.334f, BezelShape::Plate, 0xB4B6BC},
    {0.600f, 0.430f, 0.970f, 0.434f, BezelShape::Plate, 0xB4B6BC},
    {0.600f, 0.530f, 0.970f, 0.534f, BezelShape::Plate, 0xB4B6BC},
    {0.600f, 0.630f, 0.970f, 0.634f, BezelShape::Plate, 0xB4B6BC},
    {0.600f, 0.730f, 0.970f, 0.734f, BezelShape::Plate, 0xB4B6BC},
    {0.600f, 0.830f, 0.970f, 0.834f, BezelShape::Plate, 0xB4B6BC},
    {0.850f, 0.200f, 0.930f, 0.890f, BezelShape::Plate, 0x2B2B2D}, // the drive
    {0.886f, 0.220f, 0.894f, 0.870f, BezelShape::Groove, 0},
    {0.868f, 0.460f, 0.911f, 0.650f, BezelShape::Plate, 0x353538},
    {0.914f, 0.780f, 0.920f, 0.792f, BezelShape::Light, 0},
    {0.670f, 0.150f, 0.677f, 0.162f, BezelShape::Light, 0},
    {0.770f, 0.150f, 0.777f, 0.162f, BezelShape::Light, 0},
};
inline constexpr BezelLabel kKaypro10Labels[] = {
    {"POWER", 0.673f, 0.195f, 0.014f, 0xD8DADF, BezelLabel::Plate, true},
    {"10 MB READY", 0.773f, 0.195f, 0.014f, 0xD8DADF, BezelLabel::Plate, true},
};

// Epson's monitor for the QX-10, from a photograph (Wikimedia Commons, "Epson QX10 Sep1983.jpg"): a narrow cream frame
// with a black surround, the badge on the surround's lower edge. A monochrome tube: no mask.
inline constexpr BezelShape kQx10MonitorShapes[] = {
    {0.020f, 0.968f, 0.980f, 0.972f, BezelShape::Groove, 0},
};
inline constexpr BezelLabel kQx10MonitorLabels[] = {
    {"VITRINE", 0.500f, 0.918f, 0.012f, 0xD8D8D8, BezelLabel::Plate, true},
};

} // namespace bezel_detail

inline constexpr BezelModel kBezelModels[] = {
    {"tv",
     "Portable colour TV",
     0.17f,
     0.175f,
     0.215f,
     0.305f,
     0.053f,
     0.0461f,
     0.8553f,
     0.021f,
     0.035f,
     0x1C1C1D,
     0x121213,
     bezel_detail::kTvShapes,
     bezel_detail::kTvLabels,
     -1.0f,
     {BezelTube::Slot, 360.0f, 0.3f}}, // a 14" TV's in-line tube, about 0.7 mm (an estimate)
    {"ctm644",
     "Amstrad CTM644 colour monitor",
     0.167f,
     0.185f,
     0.205f,
     0.325f,
     0.063f,
     0.043f,
     0.858f,
     0.015f,
     0.03f,
     0x2E3236,
     0x232629,
     bezel_detail::kCtm644Shapes,
     bezel_detail::kCtm644Labels,
     -1.0f,
     {BezelTube::Slot, 385.0f,
      0.3f}}, // its 14" P22 tube ("3701B22-TC20" in the parts list), a TV-grade slot mask: about 0.65 mm (estimate)
    {"gt65", "Amstrad GT65 green-screen monitor", 0.067f, 0.089f, 0.197f, 0.293f, 0.035f, 0.10f, 0.828f, 0.02f, 0.03f,
     0x2A2C2F, 0x202225, bezel_detail::kGt65Shapes, bezel_detail::kGt65Labels},
    {"whitetv",
     "White portable colour TV",
     0.13f,
     0.13f,
     0.17f,
     0.30f,
     0.045f,
     0.048f,
     0.815f,
     0.035f,
     0.05f,
     0xE6E4DF,
     0xCFCCC5,
     bezel_detail::kWhiteTvShapes,
     bezel_detail::kWhiteTvLabels,
     -1.0f,
     {BezelTube::Slot, 360.0f, 0.3f}}, // as the black portable's (an estimate)
    {"cub",
     "Microvitec Cub colour monitor",
     0.15f,
     0.166f,
     0.187f,
     0.15f,
     0.028f,
     0.045f,
     0.918f,
     0.02f,
     0.07f,
     0x2D2D30,
     0x19191B,
     bezel_detail::kCubShapes,
     bezel_detail::kCubLabels,
     -1.0f,
     {BezelTube::Slot, 385.0f, 0.3f}}, // the 1431's standard-resolution 14" tube (an estimate)
    {"plus",
     "Amstrad Plus monitor (white)",
     0.107f,
     0.094f,
     0.158f,
     0.18f,
     0.06f,
     0.07f,
     0.905f,
     0.02f,
     0.03f,
     0xD8D3C7,
     0xC4BEB1,
     bezel_detail::kPlusShapes,
     bezel_detail::kPlusLabels,
     -1.0f,
     {BezelTube::Slot, 385.0f, 0.3f}}, // a 14" TV-grade tube, as the CTM644's (an estimate)
    {"c1702",
     "Commodore 1702 colour monitor",
     0.177f,
     0.162f,
     0.197f,
     0.474f,
     0.020f,
     0.013f,
     0.812f,
     0.008f,
     0.045f,
     0xC2B8A9,
     0x1E1D1B,
     bezel_detail::kC1702Shapes,
     bezel_detail::kC1702Labels,
     0.015f,
     {BezelTube::Slot, 400.0f, 0.3f}}, // a 13" in-line TV-grade tube (about 0.64 mm)
    {"c1701",
     "Commodore 1701 colour monitor",
     0.177f,
     0.162f,
     0.197f,
     0.474f,
     0.020f,
     0.013f,
     0.812f,
     0.008f,
     0.045f,
     0xC2B8A9,
     0x1E1D1B,
     bezel_detail::kC1702Shapes,
     bezel_detail::kC1701Labels,
     0.015f,
     {BezelTube::Slot, 400.0f, 0.3f}},
    {"c1084s",
     "Commodore 1084S colour monitor",
     0.149f,
     0.146f,
     0.2125f,
     0.3125f,
     0.079f,
     0.115f,
     0.818f,
     0.012f,
     0.05f,
     0xD5D1C7,
     0xCFCBC2,
     bezel_detail::kC1084sShapes,
     bezel_detail::kC1084sLabels,
     0.03f,
     {BezelTube::Slot, 555.0f, 0.3f}}, // 0.42 mm across the 1084-D's 233 mm picture
    {"c1080",
     "Commodore 1080 colour monitor",
     0.19f,
     0.19f,
     0.26f,
     0.32f,
     0.07f,
     0.09f,
     0.82f,
     0.015f,
     0.05f,
     0xD9D2C0,
     0xE0DACA,
     bezel_detail::kC1080Shapes,
     bezel_detail::kC1080Labels,
     0.03f,
     {BezelTube::Slot, 400.0f, 0.3f}}, // a 13" in-line tube, as the 1702's (an estimate)
    {"c1081",
     "Commodore 1081 colour monitor",
     0.149f,
     0.146f,
     0.2125f,
     0.3125f,
     0.079f,
     0.115f,
     0.818f,
     0.012f,
     0.05f,
     0xD5D1C7,
     0xCFCBC2,
     bezel_detail::kC1084sShapes,
     bezel_detail::kC1081Labels,
     0.03f,
     {BezelTube::Slot, 555.0f, 0.3f}}, // the Philips 1084's tube
    {"c1084sd",
     "Commodore 1084S-D colour monitor",
     0.147f,
     0.144f,
     0.21f,
     0.42f,
     0.066f,
     0.086f,
     0.785f,
     0.010f,
     0.04f,
     0xD9D4C6,
     0xA9AAA6,
     bezel_detail::kDaewooShapes,
     bezel_detail::kC1084sdLabels,
     0.02f,
     {BezelTube::Slot, 555.0f, 0.3f}}, // the 1084-D's 0.41-0.42 mm tube
    {"c1085s",
     "Commodore 1085S colour monitor",
     0.147f,
     0.144f,
     0.21f,
     0.42f,
     0.066f,
     0.086f,
     0.785f,
     0.010f,
     0.04f,
     0xD9D4C6,
     0xA9AAA6,
     bezel_detail::kDaewooShapes,
     bezel_detail::kC1085sLabels,
     0.02f,
     {BezelTube::Slot, 555.0f, 0.3f}},
    {"c1083s",
     "Commodore 1083S colour monitor",
     0.147f,
     0.144f,
     0.21f,
     0.42f,
     0.066f,
     0.086f,
     0.785f,
     0.010f,
     0.04f,
     0xD9D4C6,
     0xA9AAA6,
     bezel_detail::kDaewooShapes,
     bezel_detail::kC1083sLabels,
     0.02f,
     {BezelTube::Slot, 555.0f, 0.3f}},
    {"c1942",
     "Commodore 1942 dual-scan monitor",
     0.13f,
     0.13f,
     0.17f,
     0.30f,
     0.05f,
     0.06f,
     0.80f,
     0.012f,
     0.03f,
     0xECE9E3,
     0xCBC6BA,
     bezel_detail::kC1942Shapes,
     bezel_detail::kC1942Labels,
     0.02f,
     {BezelTube::Dot, 560.0f, 0.3f}}, // a 14" 0.39 mm dot-pitch VGA tube (an estimate)
    {"c1950",
     "Commodore 1950 multiscan monitor",
     0.174f,
     0.167f,
     0.248f,
     0.277f,
     0.085f,
     0.099f,
     0.86f,
     0.012f,
     0.03f,
     0xD8D2C2,
     0xAAA9A4,
     bezel_detail::kC1950Shapes,
     bezel_detail::kC1950Labels,
     0.02f,
     {BezelTube::Dot, 700.0f, 0.3f}}, // a 14" 0.31 mm multiscan tube (an estimate)
    {"c1960",
     "Commodore 1960 multiscan monitor",
     0.174f,
     0.167f,
     0.248f,
     0.277f,
     0.085f,
     0.099f,
     0.86f,
     0.012f,
     0.03f,
     0xD8D2C2,
     0xAAA9A4,
     bezel_detail::kC1950Shapes,
     bezel_detail::kC1960Labels,
     0.02f,
     {BezelTube::Dot, 790.0f, 0.3f}}, // its 0.28 mm tube (an estimate)
    {"bwtv",
     "Black-and-white portable TV",
     0.12f,
     0.40f,
     0.16f,
     0.18f,
     0.045f,
     0.075f,
     0.915f,
     0.03f,
     0.07f,
     0xE2D9C1,
     0x2A2824,
     bezel_detail::kBwTvShapes,
     bezel_detail::kBwTvLabels,
     -1.0f,
     {},
     0.228f},
    {"applemonitor2",
     "Apple Monitor II",
     0.23f,
     0.27f,
     0.30f,
     0.38f,
     0.12f,
     0.11f,
     0.88f,
     0.015f,
     0.06f,
     0xDCCFAF,
     0xB9AC8C,
     bezel_detail::kAppleMonitorIIShapes,
     {},
     0.02f,
     {},
     0.13f},
    {"applemonitor2c",
     "Apple Monitor IIc",
     0.17f,
     0.14f,
     0.16f,
     0.30f,
     0.085f,
     0.065f,
     0.835f,
     0.06f,
     0.04f,
     0xE8E5DD,
     0xC4C0B7,
     bezel_detail::kAppleMonitorIIcShapes,
     {},
     0.02f,
     {},
     0.067f},
    {"applecolor",
     "AppleColor Composite Monitor IIe",
     0.18f,
     0.18f,
     0.22f,
     0.40f,
     0.07f,
     0.05f,
     0.82f,
     0.012f,
     0.05f,
     0xE6E3DA,
     0xCAC6BC,
     bezel_detail::kAppleColorShapes,
     {},
     0.02f,
     {BezelTube::Slot, 400.0f, 0.3f}}, // a 13" composite colour tube, TV-grade (an estimate)
    {"applergb",
     "AppleColor RGB Monitor",
     0.186f,
     0.184f,
     0.244f,
     0.228f,
     0.097f,
     0.128f,
     0.88f,
     0.04f,
     0.035f,
     0xD9D7D0,
     0xC6C4BD,
     bezel_detail::kAppleRgbShapes,
     {},
     0.02f,
     {BezelTube::Slot, 600.0f, 0.3f}}, // a 12" analogue RGB tube of 0.4 mm pitch (an estimate)
    // Approximate the Acorn colour monitor with the Philips tube and lower controls.
    {"akf12",
     "Acorn AKF12 colour monitor",
     0.12f,
     0.12f,
     0.14f,
     0.28f,
     0.05f,
     0.05f,
     0.83f,
     0.03f,
     0.05f,
     0xDFDCD1,
     0xBDBBAF,
     bezel_detail::kCm8833Shapes,
     bezel_detail::kAkf12Labels,
     -1.0f,
     {BezelTube::Slot, 555.0f, 0.3f}},
    {"cm8833",
     "Philips CM8833 colour monitor",
     0.12f,
     0.12f,
     0.14f,
     0.28f,
     0.05f,
     0.05f,
     0.83f,
     0.03f,
     0.05f,
     0x3A3B3E,
     0x2A2B2E,
     bezel_detail::kCm8833Shapes,
     bezel_detail::kCm8833Labels,
     -1.0f,
     {BezelTube::Slot, 555.0f, 0.3f}}, // the 1084S's 0.42 mm tube
    {"sc1224",
     "Atari SC1224 colour monitor",
     0.12f,
     0.12f,
     0.14f,
     0.28f,
     0.05f,
     0.05f,
     0.83f,
     0.03f,
     0.05f,
     0xCFCECA,
     0xACACA8,
     bezel_detail::kCm8833Shapes,
     bezel_detail::kSc1224Labels,
     -1.0f,
     {BezelTube::Slot, 555.0f, 0.3f}}, // a 12" colour tube (an estimate)
    {"sm124", "Atari SM124 monochrome monitor", 0.15f, 0.15f, 0.16f, 0.28f, 0.05f, 0.05f, 0.83f, 0.03f, 0.05f, 0xCFCECA,
     0xACACA8, bezel_detail::kCm8833Shapes, bezel_detail::kSm124Labels, -1.0f},
    // Approximate Sharp's X68000 display with the Philips case, in its near-black.
    {"cz603d",
     "Sharp CZ-603D colour display",
     0.12f,
     0.12f,
     0.14f,
     0.28f,
     0.05f,
     0.05f,
     0.83f,
     0.03f,
     0.05f,
     0x2A2A2C,
     0x161617,
     bezel_detail::kCm8833Shapes,
     bezel_detail::kCz603dLabels,
     -1.0f,
     {BezelTube::Slot, 690.0f, 0.3f}}, // a 15" tube of 0.39 mm pitch (an estimate)
    // NEC's own 14" display for the PC-9801, drawn with the Philips case in NEC's warm grey.
    {"pckd854",
     "NEC PC-KD854 colour display",
     0.12f,
     0.12f,
     0.14f,
     0.28f,
     0.05f,
     0.05f,
     0.83f,
     0.03f,
     0.05f,
     0xD8D3C5,
     0xA9A598,
     bezel_detail::kCm8833Shapes,
     bezel_detail::kPcKd854Labels,
     -1.0f,
     {BezelTube::Slot, 600.0f, 0.3f}}, // a 14" tube of about 0.4 mm pitch (an estimate)
    {"vr201", "Digital VR201 monochrome monitor", 0.13f, 0.13f, 0.19f, 0.27f, 0.075f, 0.085f, 0.855f, 0.05f, 0.05f,
     0xD8D0B4, 0xB3AC94, bezel_detail::kVr201Shapes, bezel_detail::kVr201Labels, 0.07f},
    {"ibm5151",
     "IBM 5151 monochrome display",
     0.12f,
     0.29f,
     0.15f,
     0.15f,
     0.045f,
     0.055f,
     0.945f,
     0.03f,
     0.05f,
     0xD9D4C6,
     0x9A968A,
     bezel_detail::kIbmDisplayShapes,
     bezel_detail::kIbm5151Labels,
     0.03f,
     {},
     0.150f},
    {"ibm5153",
     "IBM 5153 colour display",
     0.12f,
     0.29f,
     0.15f,
     0.15f,
     0.045f,
     0.055f,
     0.945f,
     0.03f,
     0.05f,
     0xD9D4C6,
     0x9A968A,
     bezel_detail::kIbmDisplayShapes,
     bezel_detail::kIbm5153Labels,
     0.03f,
     {BezelTube::Dot, 580.0f, 0.3f},
     0.150f}, // a 13" tube of 0.43 mm pitch
    {"ibm5154",
     "IBM 5154 enhanced colour display",
     0.12f,
     0.29f,
     0.15f,
     0.15f,
     0.045f,
     0.055f,
     0.945f,
     0.03f,
     0.05f,
     0xD9D4C6,
     0x9A968A,
     bezel_detail::kIbmDisplayShapes,
     bezel_detail::kIbm5154Labels,
     0.03f,
     {BezelTube::Dot, 800.0f, 0.3f},
     0.150f}, // the 5153's case, with a tube of 0.31 mm pitch
    // A clone's monitor, approximated with the Philips case in beige.
    {"vga14",
     "14-inch VGA monitor",
     0.12f,
     0.12f,
     0.14f,
     0.28f,
     0.05f,
     0.05f,
     0.83f,
     0.03f,
     0.05f,
     0xDEDACB,
     0xBAB6A8,
     bezel_detail::kCm8833Shapes,
     bezel_detail::kVga14Labels,
     -1.0f,
     {BezelTube::Dot, 800.0f, 0.3f}}, // a tube of 0.31 mm pitch (an estimate)
    {"silvertv",
     "Silver colour TV",
     0.147f,
     0.147f,
     0.158f,
     0.254f,
     0.029f,
     0.063f,
     0.873f,
     0.008f,
     0.06f,
     0x8F9195,
     0x101012,
     bezel_detail::kSilverTvShapes,
     bezel_detail::kSilverTvLabels,
     0.01f,
     {BezelTube::Slot, 360.0f, 0.3f}}, // a 14" TV's in-line tube (an estimate)
    {"pet2001", "Commodore PET 2001", 0.22f, 0.22f, 0.13f, 0.62f, 0.026f, 0.02f, 0.70f, 0.012f, 0.10f, 0xE6E4DE,
     0x3D5C88, bezel_detail::kPet2001Shapes, bezel_detail::kPet2001Labels, 0.02f},
    {"cbm", "Commodore CBM (40 columns)", 0.17f, 0.17f, 0.20f, 0.65f, 0.03f, 0.03f, 0.70f, 0.010f, 0.08f, 0xDAD5C7,
     0x1A1F3A, bezel_detail::kCbmShapes, bezel_detail::kCbmLabels, 0.02f},
    {"cbm8032", "Commodore CBM 8032", 0.17f, 0.17f, 0.20f, 0.65f, 0.03f, 0.03f, 0.70f, 0.010f, 0.08f, 0xDAD5C7,
     0x1A1F3A, bezel_detail::kCbmShapes, bezel_detail::kCbm8032Labels, 0.02f},
    {"pcw8256",
     "Amstrad PCW8256 monitor",
     0.12f,
     0.40f,
     0.17f,
     0.20f,
     0.055f,
     0.09f,
     0.89f,
     0.02f,
     0.05f,
     0xE6E3D9,
     0xC9C5BA,
     bezel_detail::kPcwShapes,
     bezel_detail::kPcw8256Labels,
     0.015f,
     {},
     0.243f},
    {"pcw8512",
     "Amstrad PCW8512 monitor",
     0.12f,
     0.40f,
     0.17f,
     0.20f,
     0.055f,
     0.09f,
     0.89f,
     0.02f,
     0.05f,
     0xE6E3D9,
     0xC9C5BA,
     bezel_detail::kPcw8512Shapes,
     bezel_detail::kPcw8512Labels,
     0.015f,
     {},
     0.243f},
    {"pcw9512",
     "Amstrad PCW9512 monitor",
     0.12f,
     0.40f,
     0.17f,
     0.20f,
     0.055f,
     0.09f,
     0.89f,
     0.02f,
     0.05f,
     0xE6E3D9,
     0xC9C5BA,
     bezel_detail::kPcwShapes,
     bezel_detail::kPcw9512Labels,
     0.015f,
     {},
     0.243f},
    {"macintosh", "Apple Macintosh", 0.19f, 0.19f, 0.43f, 1.36f, 0.110f, 0.110f, 0.540f, 0.012f, 0.05f, 0xD8CDAE,
     0x1D1C1A, bezel_detail::kMacintoshShapes, bezel_detail::kMacintoshLabels, 0.07f},
    {"macplus", "Apple Macintosh Plus", 0.19f, 0.19f, 0.43f, 1.36f, 0.110f, 0.110f, 0.540f, 0.012f, 0.05f, 0xD2CEC4,
     0x1D1C1A, bezel_detail::kMacintoshPlusShapes, bezel_detail::kMacintoshPlusLabels, 0.07f},
    {"macse", "Apple Macintosh SE", 0.19f, 0.19f, 0.43f, 1.36f, 0.110f, 0.110f, 0.540f, 0.012f, 0.05f, 0xD2CEC4,
     0x1D1C1A, bezel_detail::kMacintoshSeShapes, bezel_detail::kMacintoshSeLabels, 0.07f},
    {"macclassic", "Apple Macintosh Classic", 0.19f, 0.19f, 0.42f, 1.24f, 0.127f, 0.136f, 0.559f, 0.012f, 0.05f,
     0xD2CEC4, 0x1D1C1A, bezel_detail::kMacintoshClassicShapes, bezel_detail::kMacintoshClassicLabels, 0.07f},
    {"macportable",
     "Apple Macintosh Portable",
     0.40f,
     0.395f,
     0.36f,
     0.27f,
     0.218f,
     0.208f,
     0.847f,
     0.02f,
     0.01f,
     0xD6D0C2,
     0xA39E92,
     bezel_detail::kMacPortableShapes,
     bezel_detail::kMacPortableLabels,
     0.02f,
     {BezelTube::Lcd},
     0.213f},
    {"powerbook100",
     "Apple PowerBook 100",
     0.203f,
     0.211f,
     0.18f,
     0.34f,
     0.1315f,
     0.116f,
     0.781f,
     0.02f,
     0.01f,
     0x6B6B70,
     0x4C4C51,
     bezel_detail::kPowerBook100Shapes,
     bezel_detail::kPowerBook100Labels,
     0.02f,
     {BezelTube::Lcd},
     0.1326f},
    {"lisa",
     "Apple Lisa 2",
     0.157f,
     0.810f,
     0.170f,
     0.190f,
     0.052f,
     0.085f,
     0.940f,
     0.030f,
     0.05f,
     0xD6CFB6,
     0xB5AD93,
     bezel_detail::kLisaShapes,
     bezel_detail::kLisaLabels,
     0.07f,
     {},
     0.390f},
    {"cm8",
     "Tandy CM-8 colour monitor",
     0.145f,
     0.155f,
     0.185f,
     0.21f,
     0.030f,
     0.048f,
     0.905f,
     0.02f,
     0.06f,
     0xD5D1C6,
     0x232326,
     bezel_detail::kCubShapes,
     bezel_detail::kCm8Labels,
     -1.0f,
     {BezelTube::Slot, 385.0f, 0.3f}}, // a 14" colour monitor's tube, as the Cub's (an estimate)
    {"z88",
     "Cambridge Z88",
     0.085f,
     0.085f,
     0.71f,
     1.68f,
     0.066f,
     0.185f,
     0.511f,
     0.06f,
     0.0f,
     0x1D1E20,
     0x0D0D0E,
     bezel_detail::kZ88Shapes,
     bezel_detail::kZ88Labels,
     0.02f,
     {BezelTube::Lcd}},
    {"x07",
     "Canon X-07",
     0.2115f,
     1.238f,
     0.546f,
     0.773f,
     0.0807f,
     0.222f,
     0.693f,
     0.03f,
     0.0f,
     0xBDBDBB,
     0x4A5254,
     bezel_detail::kX07Shapes,
     bezel_detail::kX07Labels,
     0.02f,
     {BezelTube::Lcd},
     0.491f},
    {"px4",
     "Epson PX-4",
     0.171f,
     0.142f,
     0.520f,
     0.474f,
     0.072f,
     0.240f,
     0.838f,
     0.03f,
     0.0f,
     0xE0DED6,
     0x18191A,
     bezel_detail::kPx4Shapes,
     bezel_detail::kPx4Labels,
     0.02f,
     {BezelTube::Lcd},
     0.065f},
    {"px8",
     "Epson PX-8",
     0.085f,
     0.076f,
     0.625f,
     0.742f,
     0.049f,
     0.165f,
     0.7525f,
     0.04f,
     0.0f,
     0xD8D0BE,
     0x18191A,
     bezel_detail::kPx8Shapes,
     bezel_detail::kPx8Labels,
     0.02f,
     {BezelTube::Lcd},
     0.046f},
    {"nc100",
     "Amstrad NC100",
     0.177f,
     0.168f,
     1.184f,
     0.879f,
     0.127f,
     0.373f,
     0.726f,
     0.05f,
     0.0f,
     0x44464D,
     0x0E0F10,
     bezel_detail::kNc100Shapes,
     bezel_detail::kNc100Labels,
     0.01f,
     {BezelTube::Lcd},
     0.1205f},
    {"nc200",
     "Amstrad NC200",
     0.190f,
     0.190f,
     0.390f,
     0.310f,
     0.105f,
     0.165f,
     0.835f,
     0.05f,
     0.0f,
     0x26272A,
     0x101113,
     bezel_detail::kNc200Shapes,
     bezel_detail::kNc200Labels,
     0.02f,
     {BezelTube::Lcd}},
    {"m100",
     "TRS-80 Model 100",
     0.203f,
     0.3245f,
     0.302f,
     0.298f,
     0.0876f,
     0.136f,
     0.857f,
     0.05f,
     0.0f,
     0xD9D6C9,
     0x151517,
     bezel_detail::kModel100Shapes,
     bezel_detail::kModel100Labels,
     0.02f,
     {BezelTube::Lcd},
     0.1676f},
    {"t102",
     "Tandy 102",
     0.203f,
     0.3245f,
     0.302f,
     0.298f,
     0.0876f,
     0.136f,
     0.857f,
     0.05f,
     0.0f,
     0xD9D6C9,
     0x151517,
     bezel_detail::kTandy102Shapes,
     bezel_detail::kTandy102Labels,
     0.02f,
     {BezelTube::Lcd},
     0.1676f},
    {"m10",
     "Olivetti M10",
     0.280f,
     0.2825f,
     0.420f,
     0.413f,
     0.1590f,
     0.185f,
     0.825f,
     0.03f,
     0.0f,
     0x9DA083,
     0x5A6052,
     bezel_detail::kOlivettiM10Shapes,
     bezel_detail::kOlivettiM10Labels,
     0.02f,
     {BezelTube::Lcd},
     0.1650f},
    {"pc8201",
     "NEC PC-8201",
     0.203f,
     0.2986f,
     0.330f,
     0.594f,
     0.0910f,
     0.118f,
     0.7285f,
     0.02f,
     0.0f,
     0xDAD6C8,
     0x5F7565,
     bezel_detail::kPc8201Shapes,
     bezel_detail::kPc8201Labels,
     0.01f,
     {BezelTube::Lcd},
     0.1546f},
    {"t200",
     "Tandy 200",
     0.243f,
     0.25f,
     0.24f,
     0.19f,
     0.059f,
     0.139f,
     0.899f,
     0.03f,
     0.0f,
     0xD8D5CC,
     0x5C5D52,
     bezel_detail::kTandy200Shapes,
     bezel_detail::kTandy200Labels,
     0.01f,
     {BezelTube::Lcd},
     0.075f},
    {"hx20",
     "Epson HX-20",
     1.331f,
     0.957f,
     0.833f,
     1.572f,
     0.3724f,
     0.1745f,
     0.6043f,
     0.03f,
     0.0f,
     0xB9B5AD,
     0x8C8886,
     bezel_detail::kHx20Shapes,
     bezel_detail::kHx20Labels,
     0.02f,
     {BezelTube::Lcd},
     0.2497f},
    {"stacy",
     "Atari STacy",
     0.18f,
     0.475f,
     0.20f,
     0.17f,
     0.063f,
     0.096f,
     0.960f,
     0.02f,
     0.01f,
     0x3C3E42,
     0x565556,
     bezel_detail::kStacyShapes,
     bezel_detail::kStacyLabels,
     0.02f,
     {BezelTube::Lcd},
     0.244f},
    {"tatung",
     "Tatung colour monitor",
     0.12f,
     0.12f,
     0.12f,
     0.30f,
     0.045f,
     0.045f,
     0.84f,
     0.015f,
     0.05f,
     0x262322,
     0x151312,
     bezel_detail::kTatungShapes,
     bezel_detail::kTatungLabels,
     -1.0f,
     {BezelTube::Slot, 400.0f, 0.3f}}, // a 14" colour monitor's tube (an estimate)
    {"osborne1",
     "Osborne 1",
     1.90f,
     1.75f,
     0.65f,
     1.30f,
     0.392f,
     0.190f,
     0.590f,
     0.020f,
     0.06f,
     0x423930,
     0x1D1815,
     bezel_detail::kOsborne1Shapes,
     bezel_detail::kOsborne1Labels,
     0.04f,
     {},
     0.361f},
    {"osborneexec",
     "Osborne Executive",
     1.68f,
     1.19f,
     0.27f,
     0.50f,
     0.425f,
     0.120f,
     0.745f,
     0.020f,
     0.06f,
     0x2B2F3E,
     0x181A24,
     bezel_detail::kOsborneExecutiveShapes,
     bezel_detail::kOsborneExecutiveLabels,
     0.04f,
     {},
     0.297f},
    {"kaypro2",
     "Kaypro II and 4",
     0.13f,
     1.08f,
     0.36f,
     0.30f,
     0.020f,
     0.130f,
     0.900f,
     0.015f,
     0.08f,
     0x9FA3A3,
     0x1A1A1C,
     bezel_detail::kKayproIiShapes,
     bezel_detail::kKayproIiLabels,
     0.03f,
     {},
     0.425f},
    {"kaypro10",
     "Kaypro 10",
     0.13f,
     1.08f,
     0.36f,
     0.30f,
     0.020f,
     0.130f,
     0.900f,
     0.015f,
     0.08f,
     0x5B5E68,
     0x1A1A1C,
     bezel_detail::kKaypro10Shapes,
     bezel_detail::kKaypro10Labels,
     0.03f,
     {},
     0.425f},
    {"kaypro2x",
     "Kaypro 2X",
     0.13f,
     1.08f,
     0.36f,
     0.30f,
     0.020f,
     0.130f,
     0.900f,
     0.015f,
     0.08f,
     0x9FA3A3,
     0x1A1A1C,
     bezel_detail::kKaypro2xShapes,
     bezel_detail::kKaypro2xLabels,
     0.03f,
     {},
     0.425f},
    {"qx10", "Epson QX-10 monitor", 0.13f, 0.13f, 0.15f, 0.19f, 0.045f, 0.055f, 0.945f, 0.02f, 0.05f, 0xDDD6C6,
     0x1C1B1A, bezel_detail::kQx10MonitorShapes, bezel_detail::kQx10MonitorLabels, 0.03f},
    // Olivetti's 12" monochrome one, from a photograph (Wikimedia Commons, "Olivetti, personal computer desktop M20,
    // 1982 (fond. natale cappellaro).jpg"): plain grey-brown, without a name or a control on its front.
    {"m20",
     "Olivetti M20 monitor",
     0.15f,
     0.15f,
     0.24f,
     0.16f,
     0.098f,
     0.150f,
     0.907f,
     0.025f,
     0.05f,
     0x8B7D74,
     0x3A3230,
     {},
     {},
     0.05f},
    // (No mask: its phosphor is one even coat.)
    {"vectrex", "Vectrex", 0.271f, 0.270f, 0.189f, 0.514f, 0.060f, 0.075f, 0.745f, 0.025f, 0.035f, 0x303033, 0x56565A,
     bezel_detail::kVectrexShapes, bezel_detail::kVectrexLabels, 0.05f},
};

[[nodiscard]] constexpr const BezelModel* find_bezel(std::string_view id) {
  for (const auto& m : kBezelModels) {
    if (id == m.id) {
      return &m;
    }
  }
  return nullptr;
}

} // namespace vitrine::frontend
