// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a src/mc6847/mc6847.c and src/mc6847/mc6847.h (XRoar, a Dragon/Tandy CoCo emulator,
// GPL-3.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A class template over its host (no
// delegates or event queue: the host runs the VDG's two line events), savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <limits>

namespace vitrine::devices {

// The MC6847's colours: its outputs' combinations (README.md gives their voltages).
enum class Vdg6847Colour : std::uint8_t {
  Green, Yellow, Blue, Red, White, Cyan, Magenta, Orange, Black, DarkGreen, DarkOrange, BrightOrange
};
inline constexpr int kVdgColours = 12;

// Who made the chip: Motorola, or AMI, whose S68047 has another 256-dot mode and other colours (README.md).
enum class VdgKind : std::uint8_t { Mc6847, S68047 };
// The S68047's colours. The first eight are its two sets of four. What two-colour pictures and text are made of has
// numbers of its own, because a machine may give the chip's black a tint by its CSS line.
enum class S68047Colour : std::uint8_t {
  Green, Yellow, Cyan, Red, Blue, CyanBlue, Magenta, Orange, Black, DotGreen, DotCyanBlue, GroundGreen, GroundCyanBlue
};
inline constexpr int kS68047Colours = 13;

// Timing, in quarters of the VDG's clock (14.31818 MHz ticks, half-pixels), relative to HS's falling edge.
namespace vdg {
inline constexpr int tFP = 34, tWHS = 64, tBP = 70, tHBNK = tFP + tWHS + tBP, tLB = 120, tAV = 512, tRB = 112;
inline constexpr int tAVB = tLB + tAV + tRB;
inline constexpr int kHsRisingEdge = tWHS;
inline constexpr int kLeftBorderStart = tWHS + tBP;
inline constexpr int kActiveLineStart = kLeftBorderStart + tLB;
inline constexpr int kRightBorderStart = kActiveLineStart + tAV;
inline constexpr int kRightBorderEnd = kRightBorderStart + tRB;
inline constexpr int kLineDuration = tHBNK + tAVB;  // 912
inline constexpr int kTopBorderStart = 13;
inline constexpr int kActiveAreaStart = kTopBorderStart + 25;  // 38
inline constexpr int kActiveAreaEnd = kActiveAreaStart + 192;  // 230
inline constexpr int kFrameDuration = 262;
} // namespace vdg

// Motorola's MC6847 Video Display Generator (README.md): the 32-column text and semigraphics modes (SG4 and SG6,
// with SG8/12/24 coming from the SAM's addressing), the colour and resolution graphics modes, the
// border colours, CSS, a mode change mid-byte taking effect at once and mid-line where the chip changes it, and
// its NTSC line structure (262 lines of 228 clocks). The data bus's extra lines (INT/EXT, A/S, INV) are the
// machine's wiring: the host fetches each byte with them.
//
// Host provides:
//   void vdg_hs(bool level);                      // HS changed (the host's time is the event's)
//   void vdg_fs(bool level);
//   void vdg_fetch(int nbytes, std::uint16_t* dest);  // the next bytes: bits 0-7 data, 8 INV, 9 A/S, 10 INT/EXT;
//                                                     // 11 the byte has a CSS of its own, 12 that CSS
//   void vdg_render_line(unsigned burst, const std::uint8_t* colours);  // a whole line of kLineDuration
//
// A machine whose CSS pin comes from the byte fetched declares `static constexpr bool kFetchesCss = true;` in its host,
// and gives CSS with each byte, in bit 11 (the APF M-1000).
template <class Host, VdgKind kKind = VdgKind::Mc6847>
class Mc6847 {
public:
  // AMI's divides the colour clock by 227.5 for a line, where Motorola's takes 228.
  static constexpr int kLineTicks = vdg::kLineDuration - (kKind == VdgKind::S68047 ? 2 : 0);
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  explicit Mc6847(Host& host) : host_(host) { reset(0); }

  // The text row (0-11): external circuitry in reality, clocked by HS and cleared at the frame's top.
  unsigned row = 0;

  void reset(std::int64_t now) {
    pixel_data_.fill(0);
    beam_pos_ = vdg::kLeftBorderStart;
    scanline_ = 0;
    row = 0;
    scanline_start_ = now;
    hs_fall_at_ = now + kLineTicks;
    hs_rise_at_ = kNever;
    paused_ = false;
    set_mode(0, now);
    vram_index_ = 0;
    vram_bit_ = 0;
    lborder_remaining_ = vdg::tLB;
    vram_remaining_ = is_32byte_ ? 32 : 16;
    rborder_remaining_ = vdg::tRB;
  }

  // ---- the line events, run by the host ----
  [[nodiscard]] std::int64_t next_event() const { return hs_rise_at_ < hs_fall_at_ ? hs_rise_at_ : hs_fall_at_; }
  // Runs the event due at `next_event()` (the host's clock at that time).
  void run_event(std::int64_t at) {
    if (hs_rise_at_ <= hs_fall_at_ && hs_rise_at_ == at) {
      hs_rise_at_ = kNever;
      host_.vdg_hs(true);
    } else if (hs_fall_at_ == at) {
      do_hs_fall(at);
    }
  }

  // External circuitry (a PAL machine's) stops the VDG to insert lines, then starts it again.
  void pause() {
    hs_fall_at_ = hs_rise_at_ = kNever;
    paused_ = true;
  }
  void unpause(std::int64_t now) {
    scanline_start_ = now;
    hs_rise_at_ = now + vdg::kHsRisingEdge;
    hs_fall_at_ = now + kLineTicks;
    paused_ = false;
  }
  [[nodiscard]] bool paused() const { return paused_; }

  // Renders the line so far (before something that changes the display: a mode, the SAM's base).
  void update(std::int64_t now) {
    if (scanline_ >= vdg::kActiveAreaStart && scanline_ < vdg::kActiveAreaEnd) {
      render_scanline(now);
    }
  }

  // The mode inputs: bit 7 A/G, 6-4 GM2-GM0, 3 CSS.
  void set_mode(unsigned mode, std::int64_t now) {
    update(now);
    GM_ = (mode >> 4) & 7;
    GM0_ = (GM_ & 1) != 0;
    CSS_ = (mode & 0x08) != 0;
    const bool new_nA_G = (mode & 0x80) != 0;
    static constexpr std::array<unsigned, 8> kLpr = {3, 3, 3, 2, 2, 1, 1, 1};
    nLPR_ = new_nA_G ? kLpr[GM_] : 12;
    if (!new_nA_G) {
      // alphanumerics/semigraphics: from graphics, the row presets and the rest of the byte renders as graphics
      if (nA_G_) {
        row = 0;
        render_mode_ = RenderMode::RG;
        if (nA_S_) {
          vram_g_data_ = 0x3F;
          fg_colour_ = text_colour(false);
          bg_colour_ = ground_colour(false);
        } else {
          fg_colour_ = text_colour(CSSb_);
          bg_colour_ = ground_colour(CSSb_);
        }
      }
      border_colour_ = border(false);
    } else {
      if (!nA_G_) {
        border_colour_ = border(true);
        fg_colour_ = dot_colour(CSSb_);
        bg_colour_ = space_colour(CSSb_);
      }
      render_mode_ = GM0_ ? RenderMode::RG : RenderMode::CG;
    }
    nA_G_ = new_nA_G;
    is_32byte_ = !nA_G_ || !(GM_ == 0 || (GM0_ && GM_ != 7)) || (kKind == VdgKind::S68047 && GM_ == 5);
  }
  [[nodiscard]] unsigned scanline() const { return scanline_; }

  // Shows inverse text the other way round (XRoar's option; cosmetic).
  void set_inverted_text(bool on) { inverted_text_ = on; }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Mc6847", 1, [&] {
      ar.sync("row", row);
      ar.sync("GM", GM_);
      ar.sync("nA_S", nA_S_);
      ar.sync("nA_G", nA_G_);
      ar.sync("EXT", EXT_);
      ar.sync("CSS", CSS_);
      ar.sync("CSSa", CSSa_);
      ar.sync("CSSb", CSSb_);
      ar.sync("hs_fall_at", hs_fall_at_);
      ar.sync("hs_rise_at", hs_rise_at_);
      ar.sync("scanline_start", scanline_start_);
      ar.sync("beam_pos", beam_pos_);
      ar.sync("scanline", scanline_);
      ar.sync("paused", paused_);
      ar.sync("vram_g_data", vram_g_data_);
      ar.sync("vram_sg_data", vram_sg_data_);
      ar.sync("is_32byte", is_32byte_);
      ar.sync("GM0", GM0_);
      ar.sync("nLPR", nLPR_);
      ar.sync("s_fg", s_fg_colour_);
      ar.sync("s_bg", s_bg_colour_);
      ar.sync("fg", fg_colour_);
      ar.sync("bg", bg_colour_);
      ar.sync("cg", cg_colours_);
      ar.sync("border", border_colour_);
      ar.sync("vram_bit", vram_bit_);
      ar.sync("render_mode", render_mode_);
      ar.sync("burst", burst_);
      ar.sync_array("vram", std::span(vram_));
      ar.sync("vram_index", vram_index_);
      ar.sync("vram_nbytes", vram_nbytes_);
      ar.sync("lborder", lborder_remaining_);
      ar.sync("vram_remaining", vram_remaining_);
      ar.sync("rborder", rborder_remaining_);
      ar.sync_array("pixels", std::span(pixel_data_));
      ar.sync("border_only", have_border_only_);
    });
  }

private:
  enum class RenderMode : std::uint8_t { SG, CG, RG };
  static constexpr std::uint8_t colour(Vdg6847Colour c) { return static_cast<std::uint8_t>(c); }
  static constexpr std::uint8_t ami(S68047Colour c) { return static_cast<std::uint8_t>(c); }

  // Text, what it stands on, and the same for pictures of two colours.
  static constexpr std::uint8_t text_colour(bool css) {
    if constexpr (kKind == VdgKind::S68047) {
      return ami(css ? S68047Colour::DotCyanBlue : S68047Colour::DotGreen);
    } else {
      return colour(css ? Vdg6847Colour::BrightOrange : Vdg6847Colour::Green);
    }
  }
  static constexpr std::uint8_t ground_colour(bool css) {
    if constexpr (kKind == VdgKind::S68047) {
      return ami(css ? S68047Colour::GroundCyanBlue : S68047Colour::GroundGreen);
    } else {
      return colour(css ? Vdg6847Colour::DarkOrange : Vdg6847Colour::DarkGreen);
    }
  }
  static constexpr std::uint8_t dot_colour(bool css) {
    return kKind == VdgKind::S68047 ? text_colour(css) : colour(css ? Vdg6847Colour::White : Vdg6847Colour::Green);
  }
  static constexpr std::uint8_t space_colour(bool css) {
    return kKind == VdgKind::S68047 ? ground_colour(css) : colour(css ? Vdg6847Colour::Black : Vdg6847Colour::DarkGreen);
  }
  [[nodiscard]] std::uint8_t border(bool graphics) const {
    if constexpr (kKind == VdgKind::S68047) {
      return graphics ? dot_colour(CSSb_) : ground_colour(CSS_);
    } else {
      return graphics ? cg_colours_ : colour(Vdg6847Colour::Black);
    }
  }

  void do_hs_fall(std::int64_t at) {
    // finish the line before
    if (scanline_ < vdg::kActiveAreaStart || scanline_ >= vdg::kActiveAreaEnd) {
      if (!have_border_only_) {
        std::memset(pixel_data_.data() + vdg::kLeftBorderStart, border_colour_, vdg::tAVB);
        have_border_only_ = true;
      }
    } else {
      have_border_only_ = false;
      render_scanline(at);
      ++row;
      if (row > 11) {
        row = 0;
      }
      beam_pos_ = vdg::kLeftBorderStart;
    }
    host_.vdg_render_line(burst_, pixel_data_.data());

    scanline_start_ = at;
    hs_rise_at_ = scanline_start_ + vdg::kHsRisingEdge;
    hs_fall_at_ = scanline_start_ + kLineTicks;
    scanline_ = (scanline_ + 1) % vdg::kFrameDuration;

    host_.vdg_hs(false);

    vram_nbytes_ = 0;
    vram_index_ = 0;
    vram_bit_ = 0;
    lborder_remaining_ = vdg::tLB;
    vram_remaining_ = is_32byte_ ? 32 : 16;
    rborder_remaining_ = vdg::tRB;
    burst_ = !(nA_G_ && CSSa_ && GM0_) ? 1u : 0u;

    if (scanline_ == vdg::kActiveAreaStart) {
      row = 0;
    }
    if (scanline_ == vdg::kActiveAreaEnd) {
      host_.vdg_fs(false);
    }
    if (scanline_ == 0) {
      host_.vdg_fs(true);
    }
    if (paused_) {
      hs_rise_at_ = hs_fall_at_ = kNever;
    }
  }

  void render_scanline(std::int64_t now) {
    // queue the video data up to this point in the line
    const auto beam_to = static_cast<unsigned>(now - scanline_start_);
    if (is_32byte_ && beam_to >= vdg::tHBNK + 16) {
      unsigned nbytes = (beam_to - vdg::tHBNK) >> 4;
      if (nbytes > 42) nbytes = 42;
      if (nbytes > vram_nbytes_) {
        host_.vdg_fetch(static_cast<int>(nbytes - vram_nbytes_), vram_.data() + vram_nbytes_);
        vram_nbytes_ = nbytes;
      }
    } else if (!is_32byte_ && beam_to >= vdg::tHBNK + 32) {
      unsigned nbytes = (beam_to - vdg::tHBNK) >> 5;
      if (nbytes > 22) nbytes = 22;
      if (nbytes > vram_nbytes_) {
        host_.vdg_fetch(static_cast<int>(nbytes - vram_nbytes_), vram_.data() + vram_nbytes_);
        vram_nbytes_ = nbytes;
      }
    }
    if (beam_to < static_cast<unsigned>(vdg::kLeftBorderStart) || beam_pos_ >= beam_to) {
      return;
    }
    std::uint8_t* pixel = pixel_data_.data() + beam_pos_;

    // the left border, in whole pixels
    while (lborder_remaining_ > 0) {
      *pixel++ = border_colour_;
      *pixel++ = border_colour_;
      beam_pos_ += 2;
      if ((beam_pos_ & 15) == 0) {
        CSSa_ = CSS_;
      }
      lborder_remaining_ -= 2;
      if (beam_pos_ >= beam_to) return;
    }

    // the active area
    while (vram_remaining_ > 0) {
      if (vram_bit_ == 0) {
        // a byte boundary: new data, CSS shifted in, the byte's flags
        const std::uint16_t vdata = vram_[vram_index_++];
        vram_g_data_ = static_cast<std::uint8_t>(vdata & 0xFF);
        vram_bit_ = 8;
        nA_S_ = (vdata & 0x200) != 0;
        EXT_ = (vdata & 0x400) != 0;
        if constexpr (requires { requires Host::kFetchesCss; }) {
          CSS_ = CSSa_ = (vdata & 0x800) != 0;
        }
        CSSb_ = CSSa_;
        CSSa_ = CSS_;
        if ((vdata & 0x800) != 0) {
          CSSb_ = (vdata & 0x1000) != 0;
        }
        cg_colours_ = !CSSb_ ? colour(Vdg6847Colour::Green) : colour(Vdg6847Colour::White);
        if (!nA_G_ && !nA_S_) {
          const bool inv = (vdata & 0x100) != 0;
          if (!EXT_) {
            vram_g_data_ = kFont[(vram_g_data_ & 0x3F) * 12 + row];
          }
          if (inv != inverted_text_) {
            vram_g_data_ = static_cast<std::uint8_t>(~vram_g_data_);
          }
        }
        if (!nA_G_ && nA_S_) {
          vram_sg_data_ = vram_g_data_;
          if (!EXT_) {  // SG4: 2x2 blocks, the colour in bits 4-6
            if (row < 6) vram_sg_data_ = static_cast<std::uint8_t>(vram_sg_data_ >> 2);
            s_fg_colour_ = static_cast<std::uint8_t>((vram_g_data_ >> 4) & 7);
          } else {  // SG6: 2x3 blocks, the colour from bits 6-7 and CSS
            if (row < 4) {
              vram_sg_data_ = static_cast<std::uint8_t>(vram_sg_data_ >> 4);
            } else if (row < 8) {
              vram_sg_data_ = static_cast<std::uint8_t>(vram_sg_data_ >> 2);
            }
            s_fg_colour_ = static_cast<std::uint8_t>(cg_colours_ + ((vram_g_data_ >> 6) & 3));
          }
          s_bg_colour_ = colour(Vdg6847Colour::Black);
          vram_sg_data_ = static_cast<std::uint8_t>(((vram_sg_data_ & 2) != 0 ? 0xF0 : 0) | ((vram_sg_data_ & 1) != 0 ? 0x0F : 0));
        }
        if (!nA_G_) {
          render_mode_ = !nA_S_ ? RenderMode::RG : RenderMode::SG;
          fg_colour_ = text_colour(CSSb_);
          bg_colour_ = ground_colour(CSSb_);
        } else {
          render_mode_ = GM0_ ? RenderMode::RG : RenderMode::CG;
          fg_colour_ = dot_colour(CSSb_);
          bg_colour_ = space_colour(CSSb_);
        }
      }

      // two bits of data at a time (a switch to semigraphics happens only at a byte boundary)
      std::uint8_t c0, c1;
      switch (render_mode_) {
      case RenderMode::SG:
      default:
        c0 = (vram_sg_data_ & 0x80) != 0 ? s_fg_colour_ : s_bg_colour_;
        c1 = (vram_sg_data_ & 0x40) != 0 ? s_fg_colour_ : s_bg_colour_;
        break;
      case RenderMode::CG:
        c0 = c1 = static_cast<std::uint8_t>(cg_colours_ + ((vram_g_data_ & 0xC0) >> 6));
        break;
      case RenderMode::RG:
        c0 = (vram_g_data_ & 0x80) != 0 ? fg_colour_ : bg_colour_;
        c1 = (vram_g_data_ & 0x40) != 0 ? fg_colour_ : bg_colour_;
        break;
      }
      if (is_32byte_) {
        *pixel++ = c0;
        *pixel++ = c0;
        *pixel++ = c1;
        *pixel++ = c1;
        beam_pos_ += 4;
      } else {
        for (int i = 0; i < 4; ++i) *pixel++ = c0;
        for (int i = 0; i < 4; ++i) *pixel++ = c1;
        beam_pos_ += 8;
      }
      vram_bit_ -= 2;
      if (vram_bit_ == 0) {
        --vram_remaining_;
      }
      vram_g_data_ = static_cast<std::uint8_t>(vram_g_data_ << 2);
      vram_sg_data_ = static_cast<std::uint8_t>(vram_sg_data_ << 2);
      if (beam_pos_ >= beam_to) return;
    }

    // the right border
    while (rborder_remaining_ > 0) {
      if (beam_pos_ == static_cast<unsigned>(vdg::kRightBorderStart)) {
        CSSb_ = CSSa_;
      }
      border_colour_ = border(nA_G_);
      *pixel++ = border_colour_;
      *pixel++ = border_colour_;
      beam_pos_ += 2;
      if ((beam_pos_ & 15) == 0) {
        CSSa_ = CSS_;
      }
      rborder_remaining_ -= 2;
      if (beam_pos_ >= beam_to) return;
    }

    // a switch to 32 bytes a line mid-line may leave the line short
    while (beam_pos_ < static_cast<unsigned>(vdg::kRightBorderEnd)) {
      *pixel++ = colour(Vdg6847Colour::Black);
      *pixel++ = colour(Vdg6847Colour::Black);
      beam_pos_ += 2;
    }
  }

  static constexpr std::uint8_t kFont[768] = {
#include "devices/video/mc6847/mc6847_font.inl"
  };

  Host& host_;
  // the control lines
  unsigned GM_ = 0;
  bool nA_S_ = false, nA_G_ = false, EXT_ = false, CSS_ = false, CSSa_ = false, CSSb_ = false;
  bool inverted_text_ = false;
  // timing
  std::int64_t hs_fall_at_ = kNever, hs_rise_at_ = kNever, scanline_start_ = 0;
  unsigned beam_pos_ = vdg::kLeftBorderStart;
  unsigned scanline_ = 0;
  bool paused_ = false;
  // data
  std::uint8_t vram_g_data_ = 0, vram_sg_data_ = 0;
  bool is_32byte_ = true, GM0_ = false;
  unsigned nLPR_ = 12;
  std::uint8_t s_fg_colour_ = 0, s_bg_colour_ = 0, fg_colour_ = 0, bg_colour_ = 0, cg_colours_ = 0, border_colour_ = 0;
  int vram_bit_ = 0;
  RenderMode render_mode_ = RenderMode::RG;
  bool have_border_only_ = false;
  // a line's colours (8 more than a line: a mid-line switch from 16 to 32 bytes overruns)
  std::array<std::uint8_t, vdg::kLineDuration + 8> pixel_data_{};
  unsigned burst_ = 1;
  std::array<std::uint16_t, 42> vram_{};
  unsigned vram_index_ = 0, vram_nbytes_ = 0;
  unsigned lborder_remaining_ = vdg::tLB, vram_remaining_ = 32, rborder_remaining_ = vdg::tRB;
};

} // namespace vitrine::devices
