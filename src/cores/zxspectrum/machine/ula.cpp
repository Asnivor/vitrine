// SPDX-License-Identifier: MIT AND GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/ULA.cs and the per-model
//               Screen classes; Fuse display.c, peripherals/scld.c and libspectrum timings.c (the Timex machines),
//               GPL-2.0-or-later, Copyright (c) 1999-2016 Philip Kendall, Thomas Harte, Witold Filipczyk, Fredrick Meunier, Stuart Brady;
//               ZEsarUX ula.c and cores/core_spectrum.c (the TK90X's, TK95's and Inves's timings), GPL-3.0-or-later,
//               Copyright (C) 2013 Cesar Hernandez Bano
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/ula.h"

#include "cores/zxspectrum/machine/spectrum_base.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint32_t argb(std::uint32_t r, std::uint32_t g, std::uint32_t b) { return 0xFF000000u | (r << 16) | (g << 8) | b; }

constexpr std::array<std::uint32_t, 16> kPalette = {
    argb(0x00, 0x00, 0x00), argb(0x00, 0x00, 0xD7), argb(0xD7, 0x00, 0x00), argb(0xD7, 0x00, 0xD7),
    argb(0x00, 0xD7, 0x00), argb(0x00, 0xD7, 0xD7), argb(0xD7, 0xD7, 0x00), argb(0xD7, 0xD7, 0xD7),
    argb(0x00, 0x00, 0x00), argb(0x00, 0x00, 0xFF), argb(0xFF, 0x00, 0x00), argb(0xFF, 0x00, 0xFF),
    argb(0x00, 0xFF, 0x00), argb(0x00, 0xFF, 0xFF), argb(0xFF, 0xFF, 0x00), argb(0xFF, 0xFF, 0xFF),
};

std::uint16_t byte_address(int x, int y) {
  x >>= 2;
  const int vp = x | (y << 5);
  return static_cast<std::uint16_t>((vp & 0x181F) | ((vp & 0x0700) >> 3) | ((vp & 0x00E0) << 3));
}

std::uint16_t attribute_address(int x, int y) {
  x >>= 2;
  const int ap = x | ((y >> 3) << 5);
  return static_cast<std::uint16_t>(6144 + ap);
}

} // namespace

Ula::Ula(SpectrumBase& machine, MachineType type, BorderType border, bool sixty_hertz)
    : machine_(machine), type_(type), border_(border) {
  switch (type) {
  case MachineType::ZX16:
  case MachineType::ZX48:
  case MachineType::DidaktikGama: // (Sinclair's own ULA)
    interrupt_start_time = 3;
    interrupt_length = 32;
    render_table_offset = 56;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'500'000;
    frame_cycle_length = 69888;
    scanline_time = 224;
    first_paper_line = 64;
    first_paper_tstate = 64;
    border_4t = true;
    border_4t_stage = 0;
    break;
  case MachineType::ZX128:
  case MachineType::ZX128Plus2:
    interrupt_start_time = 3;
    interrupt_length = 36;
    render_table_offset = 58;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'546'900;
    frame_cycle_length = 70908;
    scanline_time = 228;
    first_paper_line = 63;
    first_paper_tstate = 64;
    border_4t = true;
    border_4t_stage = 2;
    break;
  case MachineType::ZX128Plus2a:
  case MachineType::ZX128Plus3:
    interrupt_start_time = 0;
    interrupt_length = 32;
    render_table_offset = 58;
    contention_offset = 9;
    floating_bus_offset = 0;
    clock_speed = 3'546'900;
    frame_cycle_length = 70908;
    scanline_time = 228;
    first_paper_line = 63;
    first_paper_tstate = 64;
    border_4t = true;
    border_4t_stage = 2;
    // the +2A/+3 floating bus answers on ports 1, 5, 9, ... 4093
    for (int r = 1; r <= 4093; r += 4) {
      plus3_fb_ports_.push_back(static_cast<std::uint16_t>(r));
    }
    break;
  case MachineType::Pentagon128:
    interrupt_start_time = 0;
    interrupt_length = 36;
    render_table_offset = 1;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'584'000;
    frame_cycle_length = 71680;
    scanline_time = 224;
    first_paper_line = 80;
    first_paper_tstate = 68;
    border_4t = false;
    border_4t_stage = 1;
    break;
  case MachineType::Kay1024:
  case MachineType::Scorpion256:
    // The 48K's frame (224 T-states a line, 312 lines; the first pixel 14336 T-states after the
    // interrupt, as Fuse has it) at 3.5 MHz, with the 128's 36-T-state interrupt. No ULA: discrete
    // logic, like the Pentagon's, so no contention and the border changes at any T-state.
    interrupt_start_time = 3;
    interrupt_length = 36;
    render_table_offset = 56;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'500'000;
    frame_cycle_length = 69888;
    scanline_time = 224;
    first_paper_line = 64;
    first_paper_tstate = 64;
    border_4t = false;
    border_4t_stage = 0;
    break;
  case MachineType::TimexTC2048:
  case MachineType::TimexTC2068:
    // The 48K's frame, the picture 15 T-states sooner after the interrupt (Fuse's top left pixel: 14321 to the 48K's
    // 14336).
    interrupt_start_time = 3;
    interrupt_length = 32;
    render_table_offset = 71;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'500'000;
    frame_cycle_length = 69888;
    scanline_time = 224;
    first_paper_line = 64;
    first_paper_tstate = 64;
    border_4t = true;
    border_4t_stage = 1;
    pixel_scale_ = 2;
    break;
  case MachineType::TimexTS2068:
    // NTSC: the 14.112 MHz crystal over 4, 224 T-states a line and 262 lines, 60.11 Hz (the TS2068 Technical Manual);
    // the top left pixel 9169 T-states after the interrupt (Fuse).
    interrupt_start_time = 3;
    interrupt_length = 32;
    render_table_offset = 71;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'528'000;
    frame_cycle_length = 58688;
    scanline_time = 224;
    first_paper_line = 41;
    first_paper_tstate = 64;
    border_4t = true;
    border_4t_stage = 1;
    pixel_scale_ = 2;
    border_top_ = 24;
    border_bottom_ = 24;
    break;
  case MachineType::TK90X:
  case MachineType::TK95:
    // Microdigital's ULA (ZEsarUX's timings): 228 T-states a line at the published 3.58 MHz, 312 lines for the 50 Hz
    // countries and 262 for Brazil's PAL-M. The picture begins 95 T-states into line 64 or 38, and the contention with
    // it, a T-state later against the picture than Sinclair's.
    interrupt_start_time = 3;
    interrupt_length = 32;
    render_table_offset = -39;
    contention_offset = 5;
    floating_bus_offset = 1;
    clock_speed = 3'579'545;
    scanline_time = 228;
    frame_cycle_length = scanline_time * (sixty_hertz ? 262 : 312);
    first_paper_line = sixty_hertz ? 38 : 64;
    first_paper_tstate = 64;
    border_4t = true;
    border_4t_stage = 3;
    if (sixty_hertz) {
      border_top_ = 24;
      border_bottom_ = 24;
    }
    break;
  case MachineType::InvesPlus:
    // 228 T-states a line, and an interrupt where the picture begins, not in the blanking above it (ZEsarUX): the
    // frame here starts at the first of the 192 lines, and the border over them is drawn at its end.
    interrupt_start_time = 3;
    interrupt_length = 32;
    render_table_offset = 14648;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'546'900;
    frame_cycle_length = 71136;
    scanline_time = 228;
    first_paper_line = 64;
    first_paper_tstate = 64;
    border_4t = true;
    border_4t_stage = 0;
    break;
  case MachineType::DidaktikM:
  case MachineType::DidaktikKompakt:
    // The T34VG1 with its 8 MHz pixel clock and 4 MHz CPU. No source gives its frame: a television's 64 microsecond
    // line is 256 T-states, and 312 of them and the 48K's place for the picture are assumed (docs/zxspectrum.md).
    interrupt_start_time = 3;
    interrupt_length = 32;
    render_table_offset = 56;
    contention_offset = 0;
    floating_bus_offset = 1;
    clock_speed = 4'000'000;
    scanline_time = 256;
    frame_cycle_length = scanline_time * 312;
    first_paper_line = 64;
    first_paper_tstate = 64;
    border_4t = false;
    border_4t_stage = 0;
    // (as much of the line as a television shows: 52 microseconds, 416 of its pixels)
    border_left_ = 80;
    border_right_ = 80;
    break;
  case MachineType::HC85:
  case MachineType::HC90:
  case MachineType::HC91:
  case MachineType::HC2000:
  case MachineType::Cobra:
  case MachineType::HC128:
  case MachineType::Hobbit:
    // Discrete logic at the 48K's frame, without contention.
    interrupt_start_time = 3;
    interrupt_length = 32;
    render_table_offset = 56;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'500'000;
    frame_cycle_length = 69888;
    scanline_time = 224;
    first_paper_line = 64;
    first_paper_tstate = 64;
    border_4t = false;
    border_4t_stage = 0;
    own_picture_ = type_ == MachineType::Cobra;
    break;
  case MachineType::Leningrad:
    // From its drawing (docs/zxspectrum.md, "The Leningrad"): the interrupt is at the end of the picture, 120 lines
    // before the next, and is as long as a capacitor takes to charge through a resistor, some 44 T-states.
    interrupt_start_time = 3;
    interrupt_length = 44;
    render_table_offset = 60;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'500'000;
    frame_cycle_length = 69888;
    scanline_time = 224;
    first_paper_line = 120;
    first_paper_tstate = 64;
    border_4t = true;
    border_4t_stage = 0;
    break;
  case MachineType::PevmByte:
    // From the board's drawing and its two timing PROMs (docs/zxspectrum.md, "The Byte"): the interrupt comes with a
    // line's sync and lasts to the end of its blanking; the picture is 52 T-states later after it than a 48K's.
    interrupt_start_time = 3;
    interrupt_length = 33;
    render_table_offset = 56 - 52;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'500'000;
    frame_cycle_length = 69888;
    scanline_time = 224;
    first_paper_line = 64;
    first_paper_tstate = 64;
    border_4t = false;
    border_4t_stage = 0;
    break;
  case MachineType::Elwro800:
    // The picture's PROM (tv_2716.e11) has a line's 28 steps of eight T-states, and a frame's lines four at a time: the
    // interrupt with the vertical sync, 244 lines after the picture's first and for four lines, at the T-state where a
    // line of the picture begins. The PROM can't say how many lines there are; 312 is a television's.
    interrupt_start_time = 3;
    interrupt_length = 4 * 224;  // (/INT goes when the Z80 takes it: Elwro800::on_interrupt)
    render_table_offset = 56;
    contention_offset = 6;
    floating_bus_offset = 1;
    clock_speed = 3'500'000;
    frame_cycle_length = 69888;
    scanline_time = 224;
    first_paper_line = 312 - 244;
    first_paper_tstate = 64;
    border_4t = false;
    border_4t_stage = 0;
    break;
  case MachineType::Profi:
    // The Spectrum's picture has the wide one's middle (machine/profi.h), whose place after the interrupt is known.
    interrupt_start_time = 0;
    interrupt_length = 32;
    clock_speed = 3'500'000;
    scanline_time = 224;
    frame_cycle_length = scanline_time * 312;
    first_paper_line = 79;
    first_paper_tstate = 64;
    border_4t = false;
    pixel_scale_ = 2;
    own_picture_ = true;
    break;
  case MachineType::AtmTurbo1:
  case MachineType::AtmTurbo2:
  case MachineType::AtmTurbo2Plus:
    // 448 by 312 dots at 7 MHz, counted here in the 7 MHz clock whichever speed the CPU runs at. The machine draws
    // its own picture (machine/atm_turbo.h).
    interrupt_start_time = 0;
    interrupt_length = 64;
    clock_speed = 7'000'000;
    scanline_time = 448;
    frame_cycle_length = scanline_time * 312;
    first_paper_line = 64;
    first_paper_tstate = 128;
    border_4t = false;
    pixel_scale_ = 2;
    own_picture_ = true;
    break;
  }
  border_left_time = border_left_ / 2;
  border_right_time = border_right_ / 2;
  scanline_width_ = border_left_ + screen_width_ + border_right_;
  buffer_width_ = scanline_width_ * pixel_scale_;
  buffer_height_ = screen_height_ + border_top_ + border_bottom_;
  screen_.assign(static_cast<std::size_t>(buffer_width_) * buffer_height_, 0);
  switch (border_) {
  case BorderType::Full:
    out_width_ = buffer_width_;
    out_height_ = buffer_height_;
    break;
  case BorderType::Widescreen:
    out_width_ = buffer_width_;
    out_height_ = screen_height_;
    break;
  case BorderType::Medium:
    out_width_ = (screen_width_ + 48) * pixel_scale_;
    out_height_ = screen_height_ + 48;
    break;
  case BorderType::Small:
    out_width_ = (screen_width_ + 20) * pixel_scale_;
    out_height_ = screen_height_ + 20;
    break;
  case BorderType::None:
    out_width_ = screen_width_ * pixel_scale_;
    out_height_ = screen_height_;
    break;
  }
  output_.assign(static_cast<std::size_t>(out_width_) * out_height_, 0xFF000000u);
  build_render_table();
}

void Ula::build_render_table() {
  renderer_.assign(static_cast<std::size_t>(frame_cycle_length), {});
  for (int t = 0; t < frame_cycle_length; ++t) {
    int screen_t = t + render_table_offset;
    if (screen_t < 0) {
      screen_t += frame_cycle_length;
    } else if (screen_t >= frame_cycle_length) {
      screen_t -= frame_cycle_length;
    }
    calculate_render_item(t, screen_t / scanline_time, screen_t % scanline_time);
  }
  create_contention();
  contention_by_cycle_.resize(renderer_.size());
  for (std::size_t t = 0; t < renderer_.size(); ++t) {
    contention_by_cycle_[t] = renderer_[t].contention;
  }
}

void Ula::calculate_render_item(int item, int line, int pix) {
  auto& r = renderer_[static_cast<std::size_t>(item)];
  r.action = RenderAction::None;
  const int pitch = buffer_width_;
  const int scr_pix = pix - first_paper_tstate;
  if (const int lines = frame_cycle_length / scanline_time;
      line + lines < first_paper_line + screen_height_ + border_bottom_) {
    line += lines; // a Leningrad's interrupt comes before the lower border, which is then a frame's first lines
  }
  const int scr_lin = line - first_paper_line;
  if (first_paper_line - border_top_ <= line && line < first_paper_line + 192 + border_bottom_ &&
      first_paper_tstate - border_left_time <= pix && pix < first_paper_tstate + 128 + border_right_time) {
    if (first_paper_line <= line && line < first_paper_line + 192 && first_paper_tstate <= pix &&
        pix < first_paper_tstate + 128) {
      // the pixel area: fetches run ahead of the shifting (the +n are the prefetch)
      switch (scr_pix & 7) {
      case 0:
        r.action = RenderAction::Shift1AndFetchByte2;
        r.byte_address = byte_address(scr_pix + 4, scr_lin);
        break;
      case 1:
        r.action = RenderAction::Shift1AndFetchAttribute2;
        r.attribute_address = attribute_address(scr_pix + 3, scr_lin);
        r.byte_address = byte_address(scr_pix + 3, scr_lin);  // (the Timex modes fetch from the bitmap here too)
        break;
      case 2: r.action = RenderAction::Shift1; break;
      case 3: r.action = RenderAction::Shift1Last; break;
      case 4:
      case 5: r.action = RenderAction::Shift2; break;
      case 6:
        r.action = pix < first_paper_tstate + 128 - 2 ? RenderAction::Shift2AndFetchByte1 : RenderAction::Shift2;
        r.byte_address = byte_address(scr_pix + 2, scr_lin);
        break;
      case 7:
        r.action = pix < first_paper_tstate + 128 - 2 ? RenderAction::Shift2AndFetchAttribute1 : RenderAction::Shift2;
        r.attribute_address = attribute_address(scr_pix + 1, scr_lin);
        r.byte_address = byte_address(scr_pix + 1, scr_lin);
        break;
      default: break;
      }
    } else if (first_paper_line <= line && line < first_paper_line + 192 && pix == first_paper_tstate - 2) {
      r.action = RenderAction::BorderAndFetchByte1;
      r.byte_address = byte_address(scr_pix + 2, scr_lin);
    } else if (first_paper_line <= line && line < first_paper_line + 192 && pix == first_paper_tstate - 1) {
      r.action = RenderAction::BorderAndFetchAttribute1;
      r.attribute_address = attribute_address(scr_pix + 1, scr_lin);
      r.byte_address = byte_address(scr_pix + 1, scr_lin);
    } else {
      r.action = RenderAction::Border;
    }
    const int wy = line - (first_paper_line - border_top_);
    const int wx = (pix - (first_paper_tstate - border_left_time)) * 2 * pixel_scale_;
    r.line_offset = wy * pitch + wx;
  }
}

void Ula::create_contention() {
  std::array<int, 8> pattern{};
  switch (type_) {
  case MachineType::ZX16:
  case MachineType::ZX48:
  case MachineType::ZX128:
  case MachineType::ZX128Plus2:
  case MachineType::TimexTC2048:
  case MachineType::TimexTC2068:
  case MachineType::TimexTS2068:
  case MachineType::TK90X:
  case MachineType::TK95:
  case MachineType::DidaktikGama: pattern = {6, 5, 4, 3, 2, 1, 0, 0}; break;
  case MachineType::ZX128Plus2a:
  case MachineType::ZX128Plus3: pattern = {1, 0, 7, 6, 5, 4, 3, 2}; break;
  case MachineType::Pentagon128:
  case MachineType::Kay1024:
  case MachineType::Scorpion256:
  case MachineType::InvesPlus:
  case MachineType::HC85:
  case MachineType::HC90:
  case MachineType::HC91:
  case MachineType::HC2000:
  case MachineType::Cobra:
  case MachineType::HC128:
  case MachineType::Hobbit:
  case MachineType::Leningrad:
  case MachineType::Elwro800:
  case MachineType::AtmTurbo1:
  case MachineType::AtmTurbo2:
  case MachineType::AtmTurbo2Plus:
  case MachineType::Profi: break;  // none
  case MachineType::PevmByte:
    // One T-state in eight is the processor's while the video reads, which it does on every eighth line of the border
    // too, to refresh the RAM.
    for (int t = 0; t < frame_cycle_length; ++t) {
      constexpr int kFirstWait = 51; // the first line's, after the interrupt
      constexpr int kPictureLines = 192;
      const int since = t - interrupt_start_time - kFirstWait;
      const int line = since / scanline_time;
      const int at = since % scanline_time;
      const bool read = (line >= first_paper_line && line < first_paper_line + kPictureLines) || line % 8 == 0;
      if (since >= 0 && at < 128 && read) {
        renderer_[static_cast<std::size_t>(t)].contention = static_cast<std::uint8_t>(7 - at % 8);
      }
    }
    return;
  case MachineType::DidaktikM:
  case MachineType::DidaktikKompakt:
    // The T34VG1 gives the CPU one access in each group of four T-states, all through the frame.
    for (int t = 0; t < frame_cycle_length; ++t) {
      renderer_[static_cast<std::size_t>(t)].contention = static_cast<std::uint8_t>(-t & 3);
    }
    return;
  }
  for (int t = 0; t < frame_cycle_length; ++t) {
    int shifted = t + render_table_offset + contention_offset;
    if (shifted < 0) {
      shifted += frame_cycle_length;
    }
    shifted %= frame_cycle_length;
    auto& r = renderer_[static_cast<std::size_t>(t)];
    r.contention = 0;
    const int line = shifted / scanline_time;
    const int pix = shifted % scanline_time;
    if (line < first_paper_line || line >= first_paper_line + 192) {
      continue;
    }
    const int scr_pix = pix - first_paper_tstate;
    if (scr_pix < 0 || scr_pix >= 128) {
      continue;
    }
    r.contention = static_cast<std::uint8_t>(pattern[static_cast<std::size_t>(scr_pix % 8)]);
  }
}

int Ula::fetch_phase(int t) const {
  if (type_ == MachineType::Pentagon128 || type_ == MachineType::Scorpion256 || type_ == MachineType::Kay1024 ||
      type_ == MachineType::ZX128Plus2a || type_ == MachineType::ZX128Plus3 || is_timex(type_) ||
      is_microdigital(type_) || is_didaktik_m(type_) || is_atm(type_) || type_ == MachineType::Profi || type_ == MachineType::InvesPlus ||
      type_ == MachineType::Hobbit || type_ == MachineType::Elwro800 || is_hc(type_) || type_ == MachineType::HC128 ||
      type_ == MachineType::PevmByte || type_ == MachineType::Leningrad || type_ == MachineType::Cobra) {
    return -1;
  }
  int shifted = (t + render_table_offset + contention_offset) % frame_cycle_length;
  if (shifted < 0) {
    shifted += frame_cycle_length;
  }
  const int line = shifted / scanline_time;
  const int pix = shifted % scanline_time - first_paper_tstate;
  if (line < first_paper_line || line >= first_paper_line + 192 || pix < 0 || pix >= 128) {
    return -1;
  }
  return pix & 7;  // 0 is the contention pattern's first T-state (6 delay)
}

void Ula::refresh_cycle(int t4, std::uint8_t r, int page) {
  // The fetches start two T-states into the contention group (Ferranti's timing diagram: the CPU is
  // stopped from two T-states before the first /RAS): bitmap 1 at 2, bitmap 2 at 4.
  const int phase = fetch_phase(t4);
  if (phase != 2 && phase != 4) {
    return;
  }
  catch_up();  // what is drawn so far, before the snow takes effect
  // This ULA draws a group's four fetches at phases 4-7 (its own picture timing, two T-states later
  // than the hardware's), so the effect applies to the next four fetches, within this group.
  snow_kind_ = phase == 2 ? 1 : 2;
  snow_r_ = static_cast<std::uint8_t>(r & 0x7F);
  snow_page_ = page;
  snow_until_ = t4 + 8 - phase;
}

std::uint8_t Ula::snow_read(std::uint16_t addr) const {
  const auto a = static_cast<std::uint16_t>((addr & 0xFF80) | snow_r_);
  if (snow_page_ >= 0) {
    return machine_.ram[static_cast<std::size_t>(snow_page_)][a & 0x3FFF];
  }
  return machine_.fetch_screen_memory(a);
}

std::uint32_t Ula::colour(int number) { return kPalette[static_cast<std::size_t>(number)]; }

void Ula::end_interrupt() {
  interrupt_raised_ = false;
  machine_.cpu().FlagI = false;
}

void Ula::calc_flash_counter() {
  if (++flash_counter_ > 15) {
    flash_on = !flash_on;
    flash_counter_ = 0;
  }
}

void Ula::cycle_clock(std::int64_t total_cycles) {
  // The ULA always renders (as ZXHawk does under deterministic emulation): the frame buffer is part
  // of the state, so it must not depend on whether the host wanted a picture. It renders lazily: here
  // it only notes how far it should have got, and catch_up draws to there before anything changes
  // what it would draw (a step at a time cost a third of the machine's time).
  clock_frame_cycle_ = static_cast<int>(machine_.current_frame_cycle());
  const std::int64_t ticks = total_cycles - last_ula_tick;
  last_ula_tick = total_cycles;
  auto& cpu = machine_.cpu();
  for (std::int64_t i = 0; i < ticks; ++i) {
    ++ula_cycle_counter;
    if (interrupt_raised_) {
      if (ula_cycle_counter < interrupt_length + interrupt_start_time) {
        cpu.FlagI = (display_control & kInterruptOff) == 0;  // /INT still held low
      } else {
        cpu.FlagI = false;
        interrupt_raised_ = false;
      }
    } else if (ula_cycle_counter == frame_cycle_length + interrupt_start_time &&
               machine_.rzx_mode != SpectrumBase::RzxMode::Playing) {
      interrupt_raised_ = true;
      cpu.FlagI = (display_control & kInterruptOff) == 0;
      frame_end = true;
      ula_cycle_counter = interrupt_start_time;
      catch_up();  // (drawn with the flash as it was)
      calc_flash_counter();
    }
  }
}

void Ula::force_frame_end() {
  render_screen(frame_cycle_length);
  machine_.cpu().FlagI = true;  // (lowered as the next frame starts)
  frame_end = true;
  ula_cycle_counter = interrupt_start_time;
  calc_flash_counter();
}

// ---- ULAplus ----

void Ula::ulaplus_write(std::uint16_t port, std::uint8_t value) {
  if (port == kUlaplusRegister) {
    ulaplus_register_ = value;
    return;
  }
  switch (ulaplus_register_ >> 6) {
  case 0:  // the palette
    ulaplus_palette_[ulaplus_register_ & 0x3F] = value;
    ulaplus_refresh();
    break;
  case 1:  // the mode
    ulaplus_mode_ = value;
    ulaplus_refresh();
    break;
  default: break;  // groups 2 and 3: reserved
  }
}

std::uint8_t Ula::ulaplus_read(std::uint16_t port) const {
  if (port == kUlaplusRegister) {
    return ulaplus_register_;
  }
  switch (ulaplus_register_ >> 6) {
  case 0: return ulaplus_palette_[ulaplus_register_ & 0x3F];
  case 1: return ulaplus_mode_;
  default: return 0xFF;
  }
}

void Ula::ulaplus_restore(const std::array<std::uint8_t, 64>& palette, std::uint8_t reg, std::uint8_t mode) {
  ulaplus_palette_ = palette;
  ulaplus_register_ = reg;
  ulaplus_mode_ = mode;
  ulaplus_refresh();
}

void Ula::ulaplus_reset(bool power_on) {
  ulaplus_register_ = 0;
  ulaplus_mode_ = 0;
  if (power_on) {
    ulaplus_palette_.fill(0);
  }
  ulaplus_refresh();
}

// GGGRRRBB to 24 bits: blue's missing low bit is the OR of its two (so any blue but none ends in 1),
// and each 3-bit level fills 8 bits by repetition (hml -> hmlhmlhm). In grayscale (mode bit 1) an
// entry is an intensity.
void Ula::ulaplus_refresh() {
  const auto widen = [](std::uint32_t v3) { return (v3 << 5) | (v3 << 2) | (v3 >> 1); };
  for (std::size_t i = 0; i < ulaplus_argb_.size(); ++i) {
    const std::uint32_t v = ulaplus_palette_[i];
    if ((ulaplus_mode_ & 2) != 0) {
      ulaplus_argb_[i] = argb(v, v, v);
      continue;
    }
    const std::uint32_t g = (v >> 5) & 7;
    const std::uint32_t r = (v >> 2) & 7;
    const std::uint32_t b = ((v & 3) << 1) | ((v & 1) | ((v >> 1) & 1));
    ulaplus_argb_[i] = argb(widen(r), widen(g), widen(b));
  }
}

void Ula::process_ink_paper(std::uint8_t attr) {
  if (ulaplus_on()) {
    // FLASH and BRIGHT pick the table; nothing flashes
    const std::size_t table = static_cast<std::size_t>(attr >> 6) * 16;
    pal_ink_ = ulaplus_argb_[table + (attr & 0x07)];
    pal_paper_ = ulaplus_argb_[table + 8 + ((attr >> 3) & 0x07)];
    return;
  }
  bright_ = (attr & 0x40) >> 3;
  flash_ = (attr & 0x80) >> 7;
  ink_ = attr & 0x07;
  paper_ = (attr >> 3) & 0x07;
  pal_ink_ = kPalette[static_cast<std::size_t>(ink_ + bright_)];
  pal_paper_ = kPalette[static_cast<std::size_t>(paper_ + bright_)];
  if (flash_on && flash_ != 0) {
    std::swap(pal_ink_, pal_paper_);
  }
}

// The Timex SCLD's two fetches for a cell (display_control, in the header).
std::uint8_t Ula::timex_bitmap(const RenderCycle& item) const {
  const int file = (display_control & kDisplayAlternate) != 0 ? 0x2000 : 0;
  return machine_.fetch_screen_memory(static_cast<std::uint16_t>(item.byte_address + file));
}

std::uint8_t Ula::timex_attribute(const RenderCycle& item) const {
  if ((display_control & kDisplayColour8x1) != 0) {
    return machine_.fetch_screen_memory(static_cast<std::uint16_t>(item.byte_address + 0x2000));
  }
  const int file = (display_control & kDisplayAlternate) != 0 ? 0x2000 : 0;
  return machine_.fetch_screen_memory(static_cast<std::uint16_t>(item.attribute_address + file));
}

// The Timex picture, two pixels for each of the Spectrum's: a T-state draws four.
void Ula::render_timex(int to_cycle) {
  const bool wide = (display_control & kDisplay512) != 0;
  const int wide_ink = (display_control >> 3) & 0x07;
  const std::uint32_t wide_ink_argb = kPalette[static_cast<std::size_t>(8 + wide_ink)];
  const std::uint32_t wide_paper_argb = kPalette[static_cast<std::size_t>(8 + (wide_ink ^ 0x07))];
  const bool plus_palette = ulaplus_on();
  const auto border = [&](int offset) {
    const std::uint32_t colour = wide           ? wide_paper_argb
                                 : plus_palette ? ulaplus_argb_[8 + static_cast<std::size_t>(fetch_border_ & 7)]
                                                : kPalette[static_cast<std::size_t>(fetch_border_)];
    std::fill_n(screen_.begin() + offset, 4, colour);
  };
  // `phase` is the T-state within the cell (0-3), `bitmap` its bitmap byte as fetched, `attribute` the second fetch
  const auto cell = [&](int offset, int phase, std::uint8_t bitmap, std::uint8_t attribute) {
    auto* pixel = screen_.data() + offset;
    if (wide) {
      const int bits = ((bitmap << 8) | attribute) >> (12 - 4 * phase);
      for (int i = 0; i < 4; ++i) {
        pixel[i] = (bits & (0x08 >> i)) != 0 ? wide_ink_argb : wide_paper_argb;
      }
      return;
    }
    const int bits = bitmap >> (6 - 2 * phase);
    pixel[0] = pixel[1] = (bits & 0x02) != 0 ? pal_ink_ : pal_paper_;
    pixel[2] = pixel[3] = (bits & 0x01) != 0 ? pal_ink_ : pal_paper_;
  };
  for (int t = last_tstate; t < to_cycle; ++t) {
    if ((t & 3) == border_4t_stage) {
      fetch_border_ = border_color;
    }
    const auto& item = renderer_[static_cast<std::size_t>(t)];
    const int offset = item.line_offset;
    switch (item.action) {
    case RenderAction::None: break;
    case RenderAction::Border: border(offset); break;
    case RenderAction::BorderAndFetchByte1:
      border(offset);
      fetch_b1_ = timex_bitmap(item);
      break;
    case RenderAction::BorderAndFetchAttribute1:
      border(offset);
      fetch_a1_ = timex_attribute(item);
      process_ink_paper(fetch_a1_);
      break;
    case RenderAction::Shift1AndFetchByte2:
      cell(offset, 0, fetch_b1_, fetch_a1_);
      fetch_b2_ = timex_bitmap(item);
      break;
    case RenderAction::Shift1AndFetchAttribute2:
      cell(offset, 1, fetch_b1_, fetch_a1_);
      fetch_a2_ = timex_attribute(item);
      break;
    case RenderAction::Shift1: cell(offset, 2, fetch_b1_, fetch_a1_); break;
    case RenderAction::Shift1Last:
      cell(offset, 3, fetch_b1_, fetch_a1_);
      process_ink_paper(fetch_a2_);
      timex_cell_t_ = t + 1;
      break;
    case RenderAction::Shift2:
    case RenderAction::Shift2Last: cell(offset, t - timex_cell_t_, fetch_b2_, fetch_a2_); break;
    case RenderAction::Shift2AndFetchByte1:
      cell(offset, t - timex_cell_t_, fetch_b2_, fetch_a2_);
      fetch_b1_ = timex_bitmap(item);
      break;
    case RenderAction::Shift2AndFetchAttribute1:
      cell(offset, t - timex_cell_t_, fetch_b2_, fetch_a2_);
      fetch_a1_ = timex_attribute(item);
      process_ink_paper(fetch_a1_);
      break;
    }
  }
  last_tstate = to_cycle;
}

void Ula::render_screen(int to_cycle) {
  if (to_cycle > frame_cycle_length) {
    to_cycle = frame_cycle_length;
  }
  if (is_timex(type_)) {
    render_timex(to_cycle);
    return;
  }
  if (own_picture_) {
    if (to_cycle > last_tstate) {
      machine_.draw_picture({screen_.data(), buffer_width_, buffer_height_, border_left_, border_top_}, last_tstate,
                            to_cycle);
    }
    last_tstate = to_cycle;
    return;
  }
  auto px = [&](int off, std::uint32_t c) { screen_[static_cast<std::size_t>(off)] = c; };
  // the border's colour, looked up again only when the latched border changes (the palette and ULA+
  // only change by port writes, which catch up first)
  const bool plus_palette = ulaplus_on();
  const auto border_of = [&](int b) {
    return plus_palette ? ulaplus_argb_[8 + static_cast<std::size_t>(b & 7)] : kPalette[static_cast<std::size_t>(b)];
  };
  int border_for = fetch_border_;
  std::uint32_t border = border_of(border_for);
  for (int t = last_tstate; t < to_cycle; ++t) {
    if (border_flash_ != kNoFlash) [[unlikely]] {
      if (border_flash_ == kFlashShown) {
        fetch_border_ = border_color;
        border_flash_ = kNoFlash;
      } else if ((t & 3) == border_4t_stage) {
        fetch_border_ = border_flash_;
        border_flash_ = kFlashShown;
      }
    } else if (!border_4t || (t & 3) == border_4t_stage) {
      fetch_border_ = border_color;
    }
    const auto& item = renderer_[static_cast<std::size_t>(t)];
    if (snow_kind_ != 0 && t >= snow_until_) {
      snow_kind_ = 0;
    }
    if (fetch_border_ != border_for) {
      border_for = fetch_border_;
      border = border_of(border_for);
    }
    switch (item.action) {
    case RenderAction::None: break;
    case RenderAction::Border:
      px(item.line_offset, border);
      px(item.line_offset + 1, border);
      break;
    case RenderAction::BorderAndFetchByte1:
      px(item.line_offset, border);
      px(item.line_offset + 1, border);
      fetch_b1_ = snow_kind_ == 1 ? snow_read(item.byte_address) : machine_.fetch_screen_memory(item.byte_address);
      last_b1_ = fetch_b1_;
      break;
    case RenderAction::BorderAndFetchAttribute1:
      px(item.line_offset, border);
      px(item.line_offset + 1, border);
      fetch_a1_ = snow_kind_ == 1 ? snow_read(item.attribute_address) : machine_.fetch_screen_memory(item.attribute_address);
      last_a1_ = fetch_a1_;
      process_ink_paper(fetch_a1_);
      break;
    case RenderAction::Shift1AndFetchByte2:
      px(item.line_offset, (fetch_b1_ & 0x80) != 0 ? pal_ink_ : pal_paper_);
      px(item.line_offset + 1, (fetch_b1_ & 0x40) != 0 ? pal_ink_ : pal_paper_);
      fetch_b1_ = static_cast<std::uint8_t>(fetch_b1_ << 2);
      fetch_b2_ = snow_kind_ != 0 ? last_b1_ : machine_.fetch_screen_memory(item.byte_address);  // (snow: pair 1 again)
      break;
    case RenderAction::Shift1AndFetchAttribute2:
      px(item.line_offset, (fetch_b1_ & 0x80) != 0 ? pal_ink_ : pal_paper_);
      px(item.line_offset + 1, (fetch_b1_ & 0x40) != 0 ? pal_ink_ : pal_paper_);
      fetch_b1_ = static_cast<std::uint8_t>(fetch_b1_ << 2);
      fetch_a2_ = snow_kind_ != 0 ? last_a1_ : machine_.fetch_screen_memory(item.attribute_address);
      snow_kind_ = 0;
      break;
    case RenderAction::Shift1:
      px(item.line_offset, (fetch_b1_ & 0x80) != 0 ? pal_ink_ : pal_paper_);
      px(item.line_offset + 1, (fetch_b1_ & 0x40) != 0 ? pal_ink_ : pal_paper_);
      fetch_b1_ = static_cast<std::uint8_t>(fetch_b1_ << 2);
      break;
    case RenderAction::Shift1Last:
      px(item.line_offset, (fetch_b1_ & 0x80) != 0 ? pal_ink_ : pal_paper_);
      px(item.line_offset + 1, (fetch_b1_ & 0x40) != 0 ? pal_ink_ : pal_paper_);
      fetch_b1_ = static_cast<std::uint8_t>(fetch_b1_ << 2);
      process_ink_paper(fetch_a2_);
      break;
    case RenderAction::Shift2:
    case RenderAction::Shift2Last:
      px(item.line_offset, (fetch_b2_ & 0x80) != 0 ? pal_ink_ : pal_paper_);
      px(item.line_offset + 1, (fetch_b2_ & 0x40) != 0 ? pal_ink_ : pal_paper_);
      fetch_b2_ = static_cast<std::uint8_t>(fetch_b2_ << 2);
      break;
    case RenderAction::Shift2AndFetchByte1:
      px(item.line_offset, (fetch_b2_ & 0x80) != 0 ? pal_ink_ : pal_paper_);
      px(item.line_offset + 1, (fetch_b2_ & 0x40) != 0 ? pal_ink_ : pal_paper_);
      fetch_b2_ = static_cast<std::uint8_t>(fetch_b2_ << 2);
      fetch_b1_ = snow_kind_ == 1 ? snow_read(item.byte_address) : machine_.fetch_screen_memory(item.byte_address);
      last_b1_ = fetch_b1_;
      break;
    case RenderAction::Shift2AndFetchAttribute1:
      px(item.line_offset, (fetch_b2_ & 0x80) != 0 ? pal_ink_ : pal_paper_);
      px(item.line_offset + 1, (fetch_b2_ & 0x40) != 0 ? pal_ink_ : pal_paper_);
      fetch_b2_ = static_cast<std::uint8_t>(fetch_b2_ << 2);
      fetch_a1_ = snow_kind_ == 1 ? snow_read(item.attribute_address) : machine_.fetch_screen_memory(item.attribute_address);
      last_a1_ = fetch_a1_;
      process_ink_paper(fetch_a1_);
      break;
    }
  }
  last_tstate = to_cycle;
}

void Ula::read_floating_bus(int tstate, int& result, std::uint16_t port) const {
  tstate += floating_bus_offset;
  const int n = static_cast<int>(renderer_.size());
  if (tstate >= n) {
    tstate -= n;
  }
  if (tstate < 0) {
    tstate += n;
  }
  const auto& item = renderer_[static_cast<std::size_t>(tstate)];
  const bool is_byte = item.action == RenderAction::BorderAndFetchByte1 || item.action == RenderAction::Shift1AndFetchByte2 ||
                       item.action == RenderAction::Shift2AndFetchByte1;
  const bool is_attr = item.action == RenderAction::BorderAndFetchAttribute1 ||
                       item.action == RenderAction::Shift1AndFetchAttribute2 ||
                       item.action == RenderAction::Shift2AndFetchAttribute1;
  switch (type_) {
  case MachineType::ZX16:
  case MachineType::ZX48:
  case MachineType::ZX128:
  case MachineType::ZX128Plus2:
  case MachineType::TK90X:
  case MachineType::TK95:
  case MachineType::DidaktikGama:
    if (is_byte) {
      result = machine_.fetch_screen_memory(item.byte_address);
    } else if (is_attr) {
      result = machine_.fetch_screen_memory(item.attribute_address);
    }
    break;
  case MachineType::ZX128Plus2a:
  case MachineType::ZX128Plus3: {
    // http://sky.relative-path.com/zx/floating_bus.html - only on some ports, always with bit 0 set
    if (machine_.paging_disabled) {
      result = 0xFF;
      break;
    }
    if (port == 0 || (port & 3) != 1 || port > 4093) {
      result = 0xFF;
      break;
    }
    if (is_byte) {
      result = machine_.fetch_screen_memory(item.byte_address) | 0x01;
    } else if (is_attr) {
      result = machine_.fetch_screen_memory(item.attribute_address) | 0x01;
    } else {
      result = machine_.last_contended_read_byte | 0x01;
    }
    break;
  }
  case MachineType::TimexTC2048:
  case MachineType::TimexTC2068:
  case MachineType::TimexTS2068: break;  // none
  case MachineType::InvesPlus: break;  // nor here: the bus floats high
  case MachineType::Pentagon128:
  case MachineType::Kay1024:
  case MachineType::Scorpion256: break;  // ZXHawk gives none: the port reads &FF
  case MachineType::DidaktikM:
  case MachineType::DidaktikKompakt:
  case MachineType::PevmByte:
  case MachineType::HC85:
  case MachineType::HC90:
  case MachineType::HC91:
  case MachineType::HC2000:
  case MachineType::Cobra:
  case MachineType::HC128:
  case MachineType::Hobbit:
  case MachineType::Leningrad:
  case MachineType::Elwro800:
  case MachineType::AtmTurbo1:
  case MachineType::AtmTurbo2:
  case MachineType::AtmTurbo2Plus:
  case MachineType::Profi: break;  // (the ATM's port &FF is its own: AtmTurbo)
  }
}

std::vector<std::uint32_t> Ula::cropped() const {
  const int left = (buffer_width_ - out_width_) / 2;
  const int top = border_ == BorderType::Widescreen ? border_top_ : (buffer_height_ - out_height_) / 2;
  std::vector<std::uint32_t> raw(static_cast<std::size_t>(out_width_) * out_height_);
  for (int y = 0; y < out_height_; ++y) {
    const auto* src = screen_.data() + static_cast<std::size_t>(top + y) * buffer_width_ + left;
    std::copy_n(src, out_width_, raw.data() + static_cast<std::size_t>(y) * out_width_);
  }
  return raw;
}

void Ula::produce_output(bool blend) {
  auto raw = cropped();
  if (blend && previous_.size() == raw.size()) {
    for (std::size_t i = 0; i < raw.size(); ++i) {
      const std::uint32_t c = raw[i], p = previous_[i];
      const std::uint32_t r = ((((c >> 16) & 0xFF) + ((p >> 16) & 0xFF)) >> 1) & 0xFF;
      const std::uint32_t g = ((((c >> 8) & 0xFF) + ((p >> 8) & 0xFF)) >> 1) & 0xFF;
      const std::uint32_t b = (((c & 0xFF) + (p & 0xFF)) >> 1) & 0xFF;
      output_[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
  } else {
    output_ = raw;
  }
  previous_ = std::move(raw);
}

void Ula::sync_state(emu::StateArchive& ar) {
  ar.section("ULA", 3, [&] {
    ar.sync_array("screen", std::span(screen_));
    ar.sync("border_color", border_color);
    ar.sync("last_tstate", last_tstate);
    ar.sync("flash_on", flash_on);
    ar.sync("flash_counter", flash_counter_);  // ZXHawk leaves this out, so FLASH phase drifted after a load
    if (ar.section_version() >= 2) {  // ULAplus
      ar.sync("ulaplus_register", ulaplus_register_);
      ar.sync("ulaplus_mode", ulaplus_mode_);
      ar.sync_array("ulaplus_palette", std::span(ulaplus_palette_));
      if (ar.is_reading()) {
        ulaplus_refresh();
      }
    }
    ar.sync("fetch_b1", fetch_b1_);
    ar.sync("fetch_a1", fetch_a1_);
    ar.sync("fetch_b2", fetch_b2_);
    ar.sync("fetch_a2", fetch_a2_);
    ar.sync("ink", ink_);
    ar.sync("paper", paper_);
    ar.sync("fetch_border", fetch_border_);
    ar.sync("bright", bright_);
    ar.sync("flash", flash_);
    ar.sync("pal_paper", pal_paper_);
    ar.sync("pal_ink", pal_ink_);
    ar.sync("last_ula_tick", last_ula_tick);
    ar.sync("ula_cycle_counter", ula_cycle_counter);
    ar.sync("frame_end", frame_end);
    ar.sync("interrupt_raised", interrupt_raised_);
    if (ar.section_version() >= 3) {  // snow
      ar.sync("snow_kind", snow_kind_);
      ar.sync("snow_r", snow_r_);
      ar.sync("snow_page", snow_page_);
      ar.sync("snow_until", snow_until_);
      ar.sync("last_b1", last_b1_);
      ar.sync("last_a1", last_a1_);
    }
    if (type_ == MachineType::InvesPlus) {
      ar.sync("border_flash", border_flash_);
    }
  });
  if (ar.is_reading()) {
    // At a frame boundary the screen holds the last completed frame, which is what the next frame
    // blends with: the same as on the timeline the state came from.
    previous_ = cropped();
  }
}

} // namespace vitrine::cores::zx
