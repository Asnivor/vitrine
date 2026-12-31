// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Technical information from "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System
// (CC BY-NC-ND): facts only, cited by section (ACCC n.n); none of its text is reproduced.
// Timing from bread80's oscilloscope traces (bread80.com, "Understanding the Amstrad CPC video RAM and
// Gate Array subsystem").

#include "cores/amstradcpc/machine.h"

namespace vitrine::cores::cpc {

namespace {

// The 27 colours (32 hardware numbers), as measured percentages of full drive (grimware.org's table,
// with black at hardware 20 as the firmware manual's Appendix V has it), indexed by hardware number.
struct Colour {
  int hardware;
  double r, g, b;
};
constexpr std::array<Colour, 32> kColours = {{
    {0x14, 0.0, 0.9615, 0.4808},      {0x04, 0.0, 0.9615, 41.8269},     {0x15, 4.8077, 0.9615, 95.6731},
    {0x1C, 42.3077, 0.9615, 0.4808},  {0x18, 41.3462, 0.9615, 40.8654}, {0x1D, 42.3077, 0.9615, 94.7115},
    {0x0C, 95.1923, 1.9231, 2.4038},  {0x05, 94.2308, 0.9615, 40.8654}, {0x0D, 95.1923, 0.9615, 95.6731},
    {0x16, 0.9615, 47.1154, 0.4808},  {0x06, 0.0, 47.1154, 40.8654},    {0x17, 4.8077, 48.0769, 95.6731},
    {0x1E, 43.2692, 48.0769, 0.4808}, {0x00, 43.2692, 49.0385, 41.8269}, {0x1F, 43.2692, 48.0769, 96.6346},
    {0x0E, 95.1923, 49.0385, 5.2885}, {0x07, 95.1923, 49.0385, 41.8269}, {0x0F, 98.0769, 50.0, 97.5962},
    {0x12, 0.9615, 94.2308, 0.4808},  {0x02, 0.0, 95.1923, 41.8269},    {0x13, 5.7692, 95.1923, 94.7115},
    {0x1A, 44.2308, 96.1538, 1.4423}, {0x19, 44.2308, 95.1923, 41.8269}, {0x1B, 44.2308, 95.1923, 95.6731},
    {0x0A, 95.1923, 95.1923, 5.2885}, {0x03, 95.1923, 95.1923, 42.7885}, {0x0B, 100.0, 95.1923, 97.5962},
    {0x01, 43.2692, 48.0769, 42.7885}, {0x08, 95.1923, 0.9615, 40.8654}, {0x09, 95.1923, 95.1923, 41.8269},
    {0x10, 0.0, 0.9615, 40.8654},     {0x11, 0.9615, 95.1923, 41.8269},
}};

std::array<std::uint32_t, 32> make_palette() {
  std::array<std::uint32_t, 32> p{};
  for (const auto& c : kColours) {
    const auto r = static_cast<std::uint32_t>(c.r * 255 / 100);
    const auto g = static_cast<std::uint32_t>(c.g * 255 / 100);
    const auto b = static_cast<std::uint32_t>(c.b * 255 / 100);
    p[static_cast<std::size_t>(c.hardware)] = 0xFF000000u | (r << 16) | (g << 8) | b;
  }
  return p;
}

const std::array<std::uint32_t, 32> kPalette = make_palette();

// How far, in pixels, the C-HSYNC sent to the monitor lags the microsecond count that frames it (ACCC
// 14.4: it begins one or two pixels before the 3rd microsecond; its durations for R3 = 2-5 put both
// edges six pixels late, and a cut by the CRTC's HSYNC end is not).
constexpr int kCHsyncLagPixels = 6;

// The pen a screen mode gives one pixel of a video byte.
constexpr int decode_pen(int mode, std::uint8_t d, int pix) {
  switch (mode) {
  case 0:  // 4 bits a pixel, two pixels: bits 7,3,5,1 then 6,2,4,0
    return pix < 4 ? ((d & 0x80) >> 7) | ((d & 0x08) >> 2) | ((d & 0x20) >> 3) | ((d & 0x02) << 2)
                   : ((d & 0x40) >> 6) | ((d & 0x04) >> 1) | ((d & 0x10) >> 2) | ((d & 0x01) << 3);
  case 1:  // 2 bits a pixel, four pixels
    switch (pix >> 1) {
    case 0: return ((d & 0x80) >> 7) | ((d & 0x08) >> 2);
    case 1: return ((d & 0x40) >> 6) | ((d & 0x04) >> 1);
    case 2: return ((d & 0x20) >> 5) | (d & 0x02);
    default: return ((d & 0x10) >> 4) | ((d & 0x01) << 1);
    }
  case 2: return (d >> (7 - pix)) & 1;  // 1 bit a pixel
  default:  // mode 3: mode 0's width with mode 1's two bits
    return pix < 4 ? ((d & 0x80) >> 7) | ((d & 0x08) >> 2) : ((d & 0x40) >> 6) | ((d & 0x04) >> 1);
  }
}

// The eight pens of a byte in each mode.
constexpr auto kPens = [] {
  std::array<std::array<std::array<std::uint8_t, 8>, 256>, 4> table{};
  for (int mode = 0; mode < 4; ++mode) {
    for (int data = 0; data < 256; ++data) {
      for (int pix = 0; pix < 8; ++pix) {
        table[static_cast<std::size_t>(mode)][static_cast<std::size_t>(data)][static_cast<std::size_t>(pix)] =
            static_cast<std::uint8_t>(decode_pen(mode, static_cast<std::uint8_t>(data), pix));
      }
    }
  }
  return table;
}();

} // namespace

GateArray::GateArray(Machine& m, GateArrayType type) : m_(m), type_(type), palette_(kPalette) {
  refresh_pen_argb();
  // reset() runs once the machine has its CRTC (Machine's constructor)
}

void GateArray::refresh_pen_argb() {
  for (std::size_t i = 0; i < pen_argb_.size(); ++i) {
    pen_argb_[i] = palette_[static_cast<std::size_t>(colour_registers_[i])];
  }
}

// The KC compact's palette register is fed by a ROM the ink's whole byte (&40 and the hardware colour) addresses:
// blue in its bits 0-1, red in 2-3, green in 4-5. Both bits of a pair reach the output through equal resistors
// (R27 to R32 of the circuit diagram's sheet 3), so either alone is half drive: 27 colours.
void GateArray::set_colour_rom(std::span<const std::uint8_t> rom) {
  const auto level = [](int pair) -> std::uint32_t { return pair == 0 ? 0x00u : pair == 3 ? 0xFFu : 0x80u; };
  for (std::size_t i = 0; i < palette_.size(); ++i) {
    const std::size_t at = 0x40 + i;
    const int byte = at < rom.size() ? rom[at] : 0;
    palette_[i] = 0xFF000000u | (level((byte >> 2) & 3) << 16) | (level((byte >> 4) & 3) << 8) | level(byte & 3);
  }
  refresh_pen_argb();
}

// The KC compact's mode register is copied to the shift clock's selector by HSYNC's rising edge (D20). Mode 3 has no
// clock at all: the shift register holds what the mode before it left there.
void GateArray::latch_kc_mode() {
  const auto next = static_cast<std::uint8_t>(rmr_ & 0x03);
  if (next == 3 && screen_mode_ != 3) {
    constexpr std::array<int, 3> kLastShift = {1, 3, 7};  // by a byte's last pixel
    const int byte = video_data_buffer_[static_cast<std::size_t>(video_data_pntr_)];
    stopped_shift_ = static_cast<std::uint8_t>(byte << kLastShift[screen_mode_]);
  }
  screen_mode_ = next;
}

void GateArray::set_plus_pen_colour(int entry, std::uint32_t argb) {
  if (entry < static_cast<int>(pen_argb_.size())) {
    pen_argb_[static_cast<std::size_t>(entry)] = argb;
  } else if (entry < 32) {
    sprite_argb_[static_cast<std::size_t>(entry - 16)] = argb;  // sprite colour n (1-15) is entry 16 + n
  }
}

// PENR: a pen 0-15, or (bit 4) the border.
void GateArray::set_penr(int v) {
  penr_ = static_cast<std::uint8_t>(v);
  current_pen_ = (v & 0x10) != 0 ? 16 : v & 0x0F;
}

// INKR: the selected pen's hardware colour. A Plus has no CPC palette of its own: the ink lands in the
// ASIC's palette registers as a 12-bit colour, readable there, and that is what is shown.
void GateArray::set_inkr(int v) {
  inkr_ = static_cast<std::uint8_t>(v);
  colour_registers_[static_cast<std::size_t>(current_pen_)] = v & 0x1F;
  if (aleste_logic()) {
    pen_argb_[static_cast<std::size_t>(current_pen_)] = m_.aleste_->colour(inkr_);
  } else if (m_.asic_) {
    m_.asic_->write_cpc_ink(current_pen_, colour_registers_[static_cast<std::size_t>(current_pen_)]);
  } else {
    pen_argb_[static_cast<std::size_t>(current_pen_)] = palette_[static_cast<std::size_t>(v & 0x1F)];
  }
}

// RMR: the upper and lower ROM enables (active low), the interrupt counter's reset, the mode.
void GateArray::set_rmr(int v) {
  rmr_ = static_cast<std::uint8_t>(v);
  m_.upper_rom_paged_ = (v & 0x08) == 0;
  m_.lower_rom_paged_ = (v & 0x04) == 0;
  m_.repage();
  if (kc_logic()) {
    if ((v & 0x10) != 0) {
      m_.kc_->write_counter_reset();
      refresh_interrupt();
    }
    return;
  }
  if (aleste_logic()) {
    // the mode register feeds the pixels' multiplexers directly, and its bits 4 and 5 are keyboard lamps
    screen_mode_ = static_cast<std::uint8_t>(v & 0x03);
    return;
  }
  // From the HSYNC's 3rd microsecond to the end of HSYNC-GA the Gate Array follows the register, so a
  // write landing in that window still changes this line (ACCC 9.3.1).
  if ((ga_hsync_ || asic_mode_tail_ > 0) && h06_ >= mode_latch_start() && h06_ < mode_latch_start() + 4) {
    screen_mode_ = static_cast<std::uint8_t>(v & 0x03);
  }
  if ((v & 0x10) != 0) {
    r52_ = 0;
    // On a Plus the same write also clears a pending raster interrupt, PRI's and R52's (Kevin Thacker's
    // pritest on a 6128 Plus). On a classic CPC nothing has measured it: the R52 request stays.
    if (pri_request_ || (m_.asic_ && r52_request_)) {
      pri_request_ = false;
      if (m_.asic_) {
        r52_request_ = false;
      }
      refresh_interrupt();
    }
  }
}

// R52, the 6-bit interrupt counter: it steps once an HSYNC and asks for an interrupt as it wraps at 52,
// which reaches the CPU a microsecond after the HSYNC ends (ACCC 27.6.1).
void GateArray::set_r52(int v) {
  r52_ = v & 0x3F;
  if (r52_ > 51) {
    r52_ = 0;
  }
  if (r52_ == 0) {
    r52_wrap_pending_ = true;
    ++interrupts_per_frame;
  }
}

// V26 counts HSYNCs from the start of VSYNC: two in, the Gate Array sends C-VSYNC and resynchronises
// R52 (an interrupt only if bit 5 of R52 is set, ACCC 27.3.2), four later the C-VSYNC ends, and at 26
// its own VSYNC period is over.
void GateArray::set_v26(int v) {
  v26_ = v & 0x3F;
  if (v26_ == 2) {
    c_vsync_ = true;
    if (!kc_logic()) {
      if ((r52_ & 0x20) != 0) {
        raise_r52_request();
        ++interrupts_per_frame;
      }
      r52_ = 0;  // unconditional, and straight to the counter: no wrap, no second interrupt
    }
  }
  if (v26_ == 6) {
    c_vsync_ = false;
  }
  if (v26_ == 26) {
    c_vsync_black_ = false;
    ga_vsync_ = false;
  }
}

// H06 counts the microseconds of an HSYNC: C-HSYNC from the 3rd, the mode latched from the 3rd (the 4th
// on CRTC 3 and 4), C-HSYNC off at the 6th.
void GateArray::set_h06(int v) {
  h06_ = v & 0xFF;
  // the Aleste's faster characters: the same part of the line (its 1.8 to 6 us)
  const int first = high_resolution_ ? 3 : 2;
  const int last = high_resolution_ ? 10 : 6;
  if (h06_ == first) {
    c_hsync_ = true;
    c_hsync_lead_ = kCHsyncLagPixels;
  }
  if (h06_ == mode_latch_start() && !kc_logic()) {
    screen_mode_ = static_cast<std::uint8_t>(rmr_ & 0x03);
  }
  if (h06_ == last) {
    c_hsync_ = false;
    c_hsync_tail_ = kCHsyncLagPixels;
  }
}

bool GateArray::next_monitor_hsync() {
  if (c_hsync_) {
    if (c_hsync_lead_ > 0) {
      --c_hsync_lead_;
      return false;
    }
    return true;
  }
  if (c_hsync_tail_ > 0) {
    --c_hsync_tail_;
    return true;
  }
  return false;
}

void GateArray::iorqa() {
  if (kc_logic()) {
    m_.kc_->acknowledge();
    refresh_interrupt();
    return;
  }
  Asic* asic = m_.asic_.get();
  const bool raster = pri_line() != 0 ? pri_request_ : r52_request_;
  // the Z80 reads the IM 2 vector after this, so it is taken now, while the source is known
  if (asic != nullptr) {
    asic->latch_interrupt_vector(raster);
  }
  if (raster || asic == nullptr) {
    r52_ &= ~(1 << 5);
    r52_request_ = false;
    pri_request_ = false;
    if (asic != nullptr) {
      asic->raster_acknowledged();
    }
  } else {
    asic->acknowledge_dma();  // not a raster interrupt: a DMA channel's
  }
  refresh_interrupt();
}

int GateArray::pri_line() const { return m_.asic_ ? m_.asic_->pri() : 0; }

// INT from whichever raster source is in charge: R52 on a CPC; on a Plus a non-zero PRI takes over
// (R52 runs on underneath and comes back with PRI 0), and the DMA channels add theirs.
void GateArray::refresh_interrupt() {
  if (kc_logic()) {
    const bool requested = m_.kc_->requested();
    if (requested && !m_.cpu.FlagI) {
      ++interrupts_per_frame;
    }
    m_.cpu.FlagI = requested;
    return;
  }
  const bool raster = pri_line() != 0 ? pri_request_ : r52_request_;
  m_.cpu.FlagI = raster || (m_.asic_ && m_.asic_->dma_interrupt_pending());
}

// PRI fires on the line it names: C4 in bits 7-3 (six bits of C4 compared, nine bits in all, so no line
// from row 32 down can match) and C9 in bits 2-0.
void GateArray::check_pri() {
  const int pri = pri_line();
  if (pri != 0 && (((m_.crtc.c4() & 0x3F) << 3) | (m_.crtc.c9() & 0x07)) == pri) {
    pri_request_ = true;
    refresh_interrupt();
  }
}

void GateArray::crtc_hsync_on() {
  check_pri();
  if (m_.asic_) {
    m_.asic_->on_hsync_start();  // the Plus's DMA sound runs once a line, from HSYNC
  }
  set_h06(0);
  ga_hsync_ = true;
  c_hsync_black_ = true;
  if (kc_logic()) {
    latch_kc_mode();
    m_.kc_->hsync_rises();
  }
}

// The HSYNC's last microsecond: R52 steps here (ACCC 27.2), a microsecond late on CRTC 3 and 4.
void GateArray::crtc_hsync_final_character() {
  if (kc_logic()) {
    return;  // the KC compact's CIO counts the pulse's end
  }
  if (asic_hsync_late()) {
    late_final_character_ = 16;
    return;
  }
  step_r52_in_final_character();
}

// On CRTC 3 and 4 the HSYNC reaches the Gate Array's counters a microsecond late (ACCC 9.3, 14.7.2;
// Shaker BR's interrupt tables).
bool GateArray::asic_hsync_late() const {
  const int t = m_.crtc.crtc_type();
  return t == 3 || t == 4;
}

void GateArray::step_r52_in_final_character() {
  if (r52_stepped_this_pulse_) {
    return;
  }
  r52_stepped_this_pulse_ = true;
  set_r52(r52_ + 1);
}

// The R52 request at the HSYNC's falling edge: a Gate Array clock later on the discrete CRTCs (Shaker
// DI: the HSYNC goes off at 0/16 MHz on 3 and 4, 1-2/16 MHz on the others).
void GateArray::raise_r52_request() {
  if (asic_hsync_late()) {
    r52_request_ = true;
    refresh_interrupt();
    return;
  }
  edge_delay_ = 1;
}

void GateArray::crtc_hsync_off() {
  ga_hsync_ = false;
  // C-HSYNC off at once: the CRTC's HSYNC end cuts the pulse without the lag (ACCC 14.4)
  c_hsync_ = false;
  c_hsync_lead_ = 0;
  c_hsync_tail_ = 0;
  c_hsync_black_ = false;
  if (aleste_logic()) {
    m_.aleste_->hsync_falls();
    second_colours_ = m_.aleste_->second_colours();
  }
  if (ga_vsync_) {
    set_v26(v26_ + 1);  // the C-VSYNC window, on every type (ACCC 16.2.2)
  }
  if (asic_hsync_late()) {
    late_hsync_off_ = 16;
    asic_mode_tail_ = 16;
    return;
  }
  hsync_off_counting();
}

void GateArray::hsync_off_counting() {
  if (kc_logic()) {
    m_.kc_->hsync_falls(m_.crtc.vsync());
    refresh_interrupt();
    return;
  }
  // a pulse cut short by an R3 write never reached its last microsecond: R52 steps here instead
  if (!r52_stepped_this_pulse_) {
    set_r52(r52_ + 1);
  }
  r52_stepped_this_pulse_ = false;
  if (r52_wrap_pending_) {
    r52_wrap_pending_ = false;
    raise_r52_request();
  }
}

// The rising edge of the CRTC's VSYNC: the frame boundary.
void GateArray::crtc_vsync_on() {
  set_v26(0);
  ga_vsync_ = true;
  c_vsync_black_ = true;
  frame_end = true;
  last_ga_frame_clocks = ga_clock_counter;
  last_frame_monitor_vsync_clocks = monitor_vsync_clocks_;
  monitor_vsync_clocks_ = 0;
}

int GateArray::crtc_split_address(int c4, int c9) { return m_.asic_ ? m_.asic_->split_address_for(c4, c9) : -1; }
bool GateArray::crtc_has_split() const { return m_.asic_ != nullptr; }

void GateArray::step_cpu() {
  m_.apply_deferred_crtc_write();
  m_.cpu.ExecuteOne();
  if (kc_logic() && m_.kc_->cio.clocked_counters()) {
    m_.kc_->tick();
    refresh_interrupt();
  }
}

void GateArray::aleste_port_written() {
  high_resolution_wanted_ = m_.aleste_->high_resolution();
  blanked_ = !m_.aleste_->picture_on();
}

// The Aleste's own screen modes, on its 13.333 MHz crystal: twice the characters for each CPU clock, each two bytes and
// eight pixels, and /WAIT let go twice as often. Two characters here to a turn of the counter.
void GateArray::clock_high_resolution() {
  switch (xtal_) {
  case 0:
  case 8:
    output_high_resolution();
    m_.cpu.FlagW = false;
    m_.crtc.set_clk(false);
    m_.crtc.clock();
    m_.aleste_->cursor(m_.crtc.cudisp());
    step_cpu();
    break;
  case 1:
  case 9: {
    // V1113 (D38) puts the CRTC's MA10 where the CPC's modes have MA12
    const int ma = m_.crtc.vma();
    const int address = ((ma & 0x2000) << 2) | ((ma & 0x0400) << 4) | ((m_.crtc.ra() & 7) << 11) | ((ma & 0x03FF) << 1);
    latch_video_byte(m_.fetch_screen_memory(static_cast<std::uint16_t>(address)));
    latch_video_byte(m_.fetch_screen_memory(static_cast<std::uint16_t>(address | 1)));
    break;
  }
  case 4:
  case 12:
    m_.cpu.FlagW = true;
    step_cpu();
    break;
  case 7:
  case 15:
    if (ga_hsync_) {
      set_h06(h06_ + 1);
    }
    break;
  default: break;
  }
}

// The two shift registers and the multiplexers after them (D50 to D53). Mode 1 shifts at every pixel, mode 3 at every
// other one; modes 0 and 2, which nothing uses here, would show the first part of each byte.
void GateArray::output_high_resolution() {
  const bool vsync = monitor_vsync();
  if (vsync) {
    monitor_vsync_clocks_ += 8;
  }
  const auto second = static_cast<std::size_t>(video_data_pntr_);
  const auto first = static_cast<std::size_t>((video_data_pntr_ - 1) & 0x3F);
  const bool border = !m_.crtc.disptmg();
  for (int pix = 0; pix < 8; ++pix) {
    std::uint32_t colour = 0xFF000000u;
    if (!c_vsync_black_ && !c_hsync_black_ && !blanked_) {
      int pen = 16;
      if (!border) {
        const std::uint8_t data = video_data_buffer_[pix < 4 ? first : second];
        const int in_byte = pix & 3;
        switch (screen_mode_) {
        case 0: pen = decode_pen(0, data, 0); break;
        case 1: pen = decode_pen(1, data, in_byte * 2) | (second_colours_ ? 4 : 0); break;
        case 2: pen = decode_pen(2, data, in_byte) | (second_colours_ ? 2 : 0); break;
        default: pen = decode_pen(0, data, in_byte < 2 ? 0 : 4); break;
        }
      }
      colour = pen_argb_[static_cast<std::size_t>(pen)];
    }
    scaled_pixel(colour, vsync);
  }
}

// The monitor model's line is 1024 of its pixels whatever the machine's clock: a line here has 864, 27 for every 32,
// each monitor pixel given the colours that cross it in proportion.
void GateArray::scaled_pixel(std::uint32_t colour, bool vsync) {
  constexpr int kPixelParts = 32;
  constexpr int kMonitorParts = 27;
  std::uint32_t mixed = colour;
  if (scaled_fill_ > 0 && scaled_colour_ != colour) {
    const auto old_parts = static_cast<std::uint32_t>(scaled_fill_);
    const auto new_parts = static_cast<std::uint32_t>(kMonitorParts - scaled_fill_);
    const auto mix = [&](int shift) {
      const std::uint32_t sum = ((scaled_colour_ >> shift) & 0xFF) * old_parts + ((colour >> shift) & 0xFF) * new_parts;
      return (sum / kMonitorParts) << shift;
    };
    mixed = 0xFF000000u | mix(16) | mix(8) | mix(0);
  }
  put_pixel(mixed, vsync);
  int left = kPixelParts - (kMonitorParts - scaled_fill_);
  if (left >= kMonitorParts) {
    put_pixel(colour, vsync);
    left -= kMonitorParts;
  }
  scaled_fill_ = left;
  scaled_colour_ = colour;
}

void GateArray::put_pixel(std::uint32_t colour, bool vsync) {
  auto& crt = m_.monitor;
  crt.video_clock(colour, next_monitor_hsync(), vsync, m_.render);
  if (crt.light_gun_strobe) {
    crt.light_gun_strobe = false;
    m_.light_sensed();
  }
}

// The Aleste's pixels in the CPC's modes: the timer's band has the second set of colours, and mode 3 is 16 colours,
// clocked twice as fast as mode 0 and so past the end of the byte (the shift registers fill with ones).
int GateArray::aleste_pen(std::uint8_t data, int pix) const {
  switch (screen_mode_) {
  case 1: return decode_pen(1, data, pix) | (second_colours_ ? 4 : 0);
  case 2: return decode_pen(2, data, pix) | (second_colours_ ? 2 : 0);
  case 3: {
    const int shifts = pix / 2;
    return decode_pen(0, static_cast<std::uint8_t>((data << shifts) | ((1 << shifts) - 1)), 0);
  }
  default: return decode_pen(0, data, pix);
  }
}

// One 16 MHz clock. The phases follow bread80's traces and ACCC 16.2.2: the CRTC is clocked at phase 0,
// the CPU on 0, 4, 8 and 12 with READY low from 4 to the next 0, video bytes latched at 1 and 11, and
// eight pixels put out at 0 and at 8.
void GateArray::clock_events() {
  ++ga_clock_counter;
  if (late_final_character_ > 0 && --late_final_character_ == 0) {
    step_r52_in_final_character();
  }
  if (late_hsync_off_ > 0 && --late_hsync_off_ == 0) {
    hsync_off_counting();
  }
  if (asic_mode_tail_ > 0) {
    --asic_mode_tail_;
  }
  if (edge_delay_ > 0 && --edge_delay_ == 0) {
    r52_request_ = true;
    refresh_interrupt();
  }

  if (xtal_ == 0) {
    high_resolution_ = high_resolution_wanted_;
  }
  if (high_resolution_) {
    clock_high_resolution();
    xtal_ = (xtal_ + 1) & 0x0F;
    return;
  }

  switch (xtal_) {
  case 15:
    if (ga_hsync_) {
      set_h06(h06_ + 1);
    } else if (asic_mode_tail_ > 0) {
      // the ASIC's HSYNC ends a microsecond late at the mode latch too
      h06_ = (h06_ + 1) & 0xFF;
      if (h06_ == mode_latch_start()) {
        screen_mode_ = static_cast<std::uint8_t>(rmr_ & 0x03);
      }
    }
    break;
  case 0: {
    output_byte(8);
    m_.cpu.FlagW = false;  // READY high
    m_.crtc.set_clk(false);
    const bool hsync_before = m_.crtc.hsync();
    const int c0_before = m_.crtc.c0();
    m_.crtc.clock();
    if (hsync_before && m_.crtc.c0() == 0 && c0_before != 0 && m_.asic_) {
      // an HSYNC carried over the start of a line raises PRI there and then (Arnold, confirmed)
      check_pri();
    }
    if (aleste_logic()) {
      m_.aleste_->cursor(m_.crtc.cudisp());
    }
    step_cpu();
    break;
  }
  case 1: latch_video_byte(m_.fetch_screen_memory(m_.crtc.ma_address())); break;
  case 4:
    m_.cpu.FlagW = true;  // READY low: the Z80's /WAIT
    step_cpu();
    break;
  case 8:
    output_byte(0);
    step_cpu();
    break;
  case 11:
    m_.crtc.set_clk(true);
    latch_video_byte(m_.fetch_screen_memory(m_.crtc.ma_address()));
    break;
  case 12: step_cpu(); break;
  default: break;
  }
  xtal_ = (xtal_ + 1) & 0x0F;
}

// The vertical part of the composite sync: on CRTC 3 and 4 the CRTC's VSYNC must also be active for the
// ASIC to send it (ACCC 16.2.2); the discrete chips' Gate Array carries on alone.
bool GateArray::monitor_vsync() const { return c_vsync_ && (!asic_hsync_late() || m_.crtc.vsync()); }

// Eight pixels: the character's first byte at phase 8 (pixels 0-7), its second at phase 0 of the next
// (8-15), both before the CRTC is clocked, so C0, C4 and C9 still describe the character being drawn.
void GateArray::output_byte(int first_pixel) {
  Asic* asic = m_.asic_.get();
  // pixels are decoded for a frame that will be shown, and wherever a light gun looks (its sensor sees
  // the same picture whether or not the frame is drawn)
  const bool decode = m_.render || m_.monitor.light_gun_near();
  const bool sprite_area = asic != nullptr && m_.crtc.disptmg() && decode;
  const int sprite_x = (m_.crtc.c0() << 4) + first_pixel;
  const int sprite_line = ((m_.crtc.c4() & 0x3F) << 3) | (m_.crtc.c9() & 0x07);
  // the Plus's soft scroll: SSCR bit 7 makes the first displayed character border; the low four bits
  // delay the decoded picture (Arnold's asic.c and render5.c)
  if (first_pixel == 0) {
    first_display_char_ = m_.crtc.disptmg() && !last_char_displayed_;
    last_char_displayed_ = m_.crtc.disptmg();
  }
  const bool extended_border = asic != nullptr && asic->border_extended() && first_display_char_;
  const bool vsync = monitor_vsync();
  if (vsync) {
    monitor_vsync_clocks_ += 8;
  }
  const int scroll = asic != nullptr ? asic->horizontal_soft_scroll() : 0;

  std::array<std::uint32_t, 8> dots{};
  if (!decode) {
    output_dots(dots, vsync, false);
    return;
  }

  const std::uint8_t data = video_data_buffer_[static_cast<std::size_t>(video_data_pntr_)];
  const bool black = c_vsync_black_ || c_hsync_black_ || blanked_;
  const bool border = !m_.crtc.disptmg() || extended_border || (first_pixel == 8 && m_.crtc.border_on_second_byte());
  if (asic == nullptr) {
    if (black || border) {
      dots.fill(black ? 0xFF000000u : pen_argb_[16]);
    } else if (kc_logic() && screen_mode_ == 3) { // the stopped shift register, its second line masked as in mode 2
      dots.fill(pen_argb_[static_cast<std::size_t>(decode_pen(0, stopped_shift_, 0) & 0x0D)]);
    } else if (aleste_logic()) {
      for (int pix = 0; pix < 8; ++pix) {
        dots[static_cast<std::size_t>(pix)] = pen_argb_[static_cast<std::size_t>(aleste_pen(data, pix))];
      }
    } else {
      const auto& pens = kPens[screen_mode_ & 3][data];
      for (std::size_t pix = 0; pix < dots.size(); ++pix) {
        dots[pix] = pen_argb_[pens[pix]];
      }
    }
    output_dots(dots, vsync, m_.render);
    return;
  }

  // with an ASIC every pixel is decoded into a delay line the soft scroll reads back from
  const auto& pens = kPens[screen_mode_ & 3][data];
  const bool sprite_changes = asic->sprite_changes_pending();
  for (int pix = 0; pix < 8; ++pix) {
    if (sprite_changes) {
      asic->apply_sprite_changes(ga_clock_counter + pix);
    }
    pen_delay_[static_cast<std::size_t>(pen_delay_pos_ & 31)] = pens[static_cast<std::size_t>(pix)];
    const int pen = pen_delay_[static_cast<std::size_t>((pen_delay_pos_ - scroll) & 31)];
    ++pen_delay_pos_;
    std::uint32_t& colour = dots[static_cast<std::size_t>(pix)];
    if (black) {
      colour = 0xFF000000u;
    } else if (border) {
      colour = pen_argb_[16];
    } else {
      colour = pen_argb_[static_cast<std::size_t>(pen)];
      if (sprite_area && asic->sprites_active()) {
        if (const int s = asic->sprite_pixel(sprite_x + pix, sprite_line); s != 0) {
          colour = sprite_argb_[static_cast<std::size_t>(s)];
        }
      }
    }
  }
  output_dots(dots, vsync, m_.render);
}

// Eight dots to the monitor: together, unless its horizontal sync changes among them or a light gun looks on.
void GateArray::output_dots(const std::array<std::uint32_t, 8>& dots, bool vsync, bool render) {
  auto& crt = m_.monitor;
  if (!crt.light_gun_aimed() && (c_hsync_ ? c_hsync_lead_ : c_hsync_tail_) <= 0) {
    crt.video_dots(dots.data(), static_cast<int>(dots.size()), c_hsync_, vsync, render);
    return;
  }
  for (const std::uint32_t colour : dots) {
    crt.video_clock(colour, next_monitor_hsync(), vsync, render);
    if (crt.light_gun_strobe) {
      crt.light_gun_strobe = false; // the sensor has just risen: the gun decides whether it reaches the CRTC
      m_.light_sensed();
    }
  }
}

// OUT to the Gate Array (A15 low, A14 high): bits 7-6 pick PENR, INKR, RMR (or, with bit 5 and the ASIC
// unlocked, RMR2), or the PAL's RAM configuration (11, not the Gate Array's).
void GateArray::write_port(std::uint16_t port, int value) {
  const int upper = port >> 8;
  if ((upper & 0x80) != 0 || (upper & 0x40) == 0) {
    return;
  }
  switch ((value >> 6) & 3) {
  case 0: set_penr(value); break;
  case 1: set_inkr(value); break;
  case 2:
    if ((value & 0x20) != 0 && gate_array_unlocked) {
      if (m_.asic_) {
        m_.asic_->on_rmr2_written(static_cast<std::uint8_t>(value));
      }
    } else {
      set_rmr(value);
    }
    break;
  default: break;
  }
}

// Power-on and RESET. RMR 0 pages both ROMs in (the Z80 starts at 0 in the OS ROM); the pens and colour
// registers are undefined on hardware and zeroed here, so every boot is the same.
void GateArray::reset() {
  penr_ = 0;
  inkr_ = 0;
  set_rmr(0);
  if (!kc_logic()) {
    colour_registers_ = {};  // (the KC compact's are a RAM that no reset reaches)
  }
  refresh_pen_argb();
  current_pen_ = 0;
  screen_mode_ = 0;
  stopped_shift_ = 0;
  r52_ = 0;
  v26_ = 0;
  r52_request_ = false;
  pri_request_ = false;
  r52_wrap_pending_ = false;
  r52_stepped_this_pulse_ = false;
  edge_delay_ = 0;
  late_final_character_ = 0;
  late_hsync_off_ = 0;
  asic_mode_tail_ = 0;
  h06_ = 0;
  ga_vsync_ = ga_hsync_ = c_vsync_ = c_hsync_ = false;
  c_hsync_lead_ = c_hsync_tail_ = 0;
  c_vsync_black_ = c_hsync_black_ = false;
  xtal_ = 0;
  ga_clock_counter = 0;
  last_ga_frame_clocks = 0;
  frame_end = false;
  interrupts_per_frame = 0;
  interrupts_last_frame = 0;
}

void GateArray::sync_state(emu::StateArchive& ar) {
  ar.section("GateArray", 1, [&] {
    ar.sync("penr", penr_);
    ar.sync("inkr", inkr_);
    ar.sync("rmr", rmr_);
    ar.sync("r52_request", r52_request_);
    ar.sync("pri_request", pri_request_);
    ar.sync("r52_wrap_pending", r52_wrap_pending_);
    ar.sync("r52_stepped_this_pulse", r52_stepped_this_pulse_);
    ar.sync("edge_delay", edge_delay_);
    ar.sync("late_final_character", late_final_character_);
    ar.sync("late_hsync_off", late_hsync_off_);
    ar.sync("asic_mode_tail", asic_mode_tail_);
    ar.sync("monitor_vsync_clocks", monitor_vsync_clocks_);
    ar.sync_array("colour_registers", std::span(colour_registers_));
    ar.sync_array("pen_argb", std::span(pen_argb_));
    ar.sync_array("sprite_argb", std::span(sprite_argb_));
    ar.sync("current_pen", current_pen_);
    ar.sync("screen_mode", screen_mode_);
    ar.sync("v26", v26_);
    ar.sync("h06", h06_);
    ar.sync("r52", r52_);
    ar.sync("c_hsync", c_hsync_);
    ar.sync("c_hsync_lead", c_hsync_lead_);
    ar.sync("c_hsync_tail", c_hsync_tail_);
    ar.sync("c_hsync_black", c_hsync_black_);
    ar.sync("c_vsync", c_vsync_);
    ar.sync("c_vsync_black", c_vsync_black_);
    ar.sync("xtal", xtal_);
    ar.sync_array("video_data_buffer", std::span(video_data_buffer_));
    ar.sync("video_data_pntr", video_data_pntr_);
    ar.sync("ga_vsync", ga_vsync_);
    ar.sync("ga_hsync", ga_hsync_);
    ar.sync("ga_clock_counter", ga_clock_counter);
    ar.sync("last_ga_frame_clocks", last_ga_frame_clocks);
    ar.sync("first_display_char", first_display_char_);
    ar.sync("last_char_displayed", last_char_displayed_);
    ar.sync_array("pen_delay", std::span(pen_delay_));
    ar.sync("pen_delay_pos", pen_delay_pos_);
    ar.sync("gate_array_unlocked", gate_array_unlocked);
    ar.sync("interrupts_per_frame", interrupts_per_frame);
    ar.sync("interrupts_last_frame", interrupts_last_frame);
    if (kc_logic()) {
      ar.sync("stopped_shift", stopped_shift_);
    }
    if (aleste_logic()) {
      ar.sync("high_resolution_wanted", high_resolution_wanted_);
      ar.sync("high_resolution", high_resolution_);
      ar.sync("blanked", blanked_);
      ar.sync("second_colours", second_colours_);
      ar.sync("scaled_fill", scaled_fill_);
      ar.sync("scaled_colour", scaled_colour_);
    }
  });
}

} // namespace vitrine::cores::cpc
