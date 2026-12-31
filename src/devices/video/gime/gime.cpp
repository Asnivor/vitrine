// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nathan Woods
// Derived from: MAME @ db241df3f0
//               src/mame/trs/gime.cpp (the register behaviour, the memory mapping, the interrupts and
// the timer, the RGB palette, the video modes' fetch, pixel formats and character rendering, and the timer's
// rates; Nathan Woods, from Tepolt's GIME notes, Gault's FAQ and John Kowalski's mid-frame research), with the
// RAM timing of XRoar src/mc6883.c through Vitrine's Mc6883
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#include "devices/video/gime/gime.h"

#include <algorithm>
#include <cstring>

#include "common/least.h"

namespace vitrine::devices {

namespace {

// The character generator (gime_font.inl; the README says where each half of it comes from): 128 glyphs of 8
// rows, six pixels in bits 7..2.
constexpr std::uint8_t kFont[128][8] = {
#include "devices/video/gime/gime_font.inl"
};

// A row height of &FF98's 7: the row never advances (MAME's 0xffff).
constexpr int kInfiniteRow = 0xFFFF;

// The MC6847's colours, in the order the palette's first twelve entries hold them.
enum VdgColour : std::uint8_t {
  kGreen = 0, kYellow = 1, kBlue = 2, kRed = 3, kWhite = 4, kCyan = 5, kMagenta = 6, kOrange = 7,
  kBlack = 8, kDarkGreen = 9, kDarkOrange = 10, kBrightOrange = 11
};

// The bits of PIA1's port B that the VDG-compatible modes see (&FF22's A/G, GM2-0 and CSS).
constexpr unsigned kModeAG = 0x80, kModeGM2 = 0x40, kModeGM1 = 0x20, kModeCSS = 0x08;

} // namespace

Gime::Gime(bool pal) : pal_(pal), lines_(pal ? kPalLines : kNtscLines) {
  picture_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeight, 0xFF000000u);
  colours_.assign(picture_.size(), 0);
  build_colour_tables();
}

void Gime::connect(std::uint8_t* ram, std::size_t ram_size, const std::uint8_t* rom, const std::uint8_t* cart,
                   std::size_t cart_size) {
  ram_ = ram;
  ram_mask_ = ram_size - 1;
  rom_ = const_cast<std::uint8_t*>(rom);
  cart_ = const_cast<std::uint8_t*>(cart);
  cart_size_ = cart_size;
  update_memory();
}

void Gime::reset(std::int64_t now) {
  regs_.fill(0);
  // Tepolt: every GIME register clears at reset, and the MMU starts at the last eight blocks (the ROM)
  for (int i = 0; i < 8; ++i) {
    mmu_[static_cast<std::size_t>(i)] = mmu_[static_cast<std::size_t>(i + 8)] = static_cast<std::uint8_t>(56 + i);
  }
  palette_.fill(0);
  irq_ = firq_ = interrupt_value_ = 0;
  blinking_ = false;
  timer_reload_ = 0;
  timer_at_ = kNever;
  vdg_mode_ = 0;
  sam_.reset();
  update_memory();
  lines_ = pal_ ? kPalLines : kNtscLines;
  // the first line starts with the first cycle after the reset
  scanline_ = lines_ - 1;
  hs_ = true;
  fs_ = false;
  line_start_ = now;
  hs_rise_at_ = kNever;
  hs_fall_at_ = now;
  legacy_ = false;
  video_position_ = 0;
  pitch_ = 0;
  line_in_row_ = 0;
  picture_.assign(picture_.size(), 0xFF000000u);
  colours_.assign(colours_.size(), 0);
}

// ---- memory ----

void Gime::update_memory() {
  for (int window = 0; window <= 8; ++window) {
    update_memory(window);
  }
}

void Gime::update_memory(int window) {
  const bool mmu_enabled = (regs_[0] & 0x40) != 0;
  int w = window;
  std::uint32_t offset = 0;
  bool force_ram = false;
  bool enable_mmu = mmu_enabled;
  if (w == 8) {
    // &FE00-&FEFF is the eighth window with its last page (MC3, &FF90 bit 3: RAM there, the constant vectors)
    w = 7;
    offset = 0x1E00;
    force_ram = (regs_[0] & 0x08) != 0;
    enable_mmu = enable_mmu && !force_ram;
  }
  int block;
  if (enable_mmu) {
    const int task = w + ((regs_[1] & 0x01) != 0 ? 8 : 0);  // TR, &FF91 bit 0: the second set of eight
    block = mmu_[static_cast<std::size_t>(task)];
  } else {
    block = w + 56;  // MMUEN clear: the window numbers behave as the SAM's last eight blocks
  }
  std::uint8_t* memory = nullptr;
  bool read_only = false;
  if (((block & 0x3F) >= 0x3C) && !sam_.map_type() && !force_ram) {
    // &FF90's MC1-0 pick the ROM map: 3 puts the cartridge in the ROM's place, 0 and 1 only in the vector block
    const std::uint8_t rom_mode = regs_[0] & 0x03;
    if (rom_mode == 3 || (rom_mode < 2 && (block & 0x3F) >= 0x3E)) {
      if (cart_ != nullptr && cart_size_ != 0) {
        memory = cart_ + (((w & 3) ^ 2) * 0x2000) % cart_size_;
      }
    } else {
      memory = rom_ + (w & 3) * 0x2000;
    }
    read_only = true;
  } else {
    memory = &ram_[(static_cast<std::uint32_t>(block) * 0x2000) & ram_mask_];
  }
  if (memory != nullptr) {
    read_bank_[static_cast<std::size_t>(window)] = memory + offset;
    write_bank_[static_cast<std::size_t>(window)] = read_only ? dummy_.data() : memory + offset;
  } else {
    read_bank_[static_cast<std::size_t>(window)] = dummy_.data();
    write_bank_[static_cast<std::size_t>(window)] = dummy_.data();
  }
}

std::uint8_t* Gime::read_pointer(std::uint16_t address) const {
  if (address >= 0xFF00) {
    return nullptr;
  }
  const int window = address < 0xFE00 ? (address >> 13) : 8;
  const unsigned offset = address < 0xFE00 ? (address & 0x1FFF) : (address & 0xFF);
  return read_bank_[static_cast<std::size_t>(window)] + offset;
}

std::uint8_t* Gime::write_pointer(std::uint16_t address) const {
  if (address >= 0xFF00) {
    return nullptr;
  }
  const int window = address < 0xFE00 ? (address >> 13) : 8;
  const unsigned offset = address < 0xFE00 ? (address & 0x1FFF) : (address & 0xFF);
  return write_bank_[static_cast<std::size_t>(window)] + offset;
}

int Gime::mem_cycle(bool rnw, std::uint16_t address) {
  // the SAM-compatible half: the CPU's rate, and the registers at &FFC0-&FFDF (a write this cycle latches there)
  const bool ty_before = sam_.map_type();
  const int ticks = sam_.mem_cycle(rnw, address);
  if (sam_.map_type() != ty_before) {
    update_memory();
  }
  return ticks;
}

// ---- the registers ----

std::uint8_t Gime::peek_register(int offset) const {
  switch (offset & 0xF0) {
  case 0x00: return offset == 0x02 ? irq_ : offset == 0x03 ? firq_ : regs_[static_cast<std::size_t>(offset & 0x0F)];
  case 0x10: return mmu_[static_cast<std::size_t>(offset & 0x0F)];
  case 0x20: return palette_[static_cast<std::size_t>(offset & 0x0F)];
  default: return 0xFF;
  }
}

std::uint8_t Gime::read(int offset, std::uint8_t floating_bus) {
  switch (offset & 0xF0) {
  case 0x00:
    // only the two interrupt registers read back; the rest float (MAME's bug 05135)
    switch (offset & 0x0F) {
    case 0x02: {
      const std::uint8_t value = irq_;
      set_irq(0);  // reading acknowledges every enabled source
      return value;
    }
    case 0x03: {
      const std::uint8_t value = firq_;
      set_firq(0);
      return value;
    }
    default: return floating_bus;
    }
  case 0x10:
    // the MMU's registers read back with the floating bus's top two bits (MAME's bug 05135)
    return static_cast<std::uint8_t>((mmu_[static_cast<std::size_t>(offset & 0x0F)] & 0x3F) | (floating_bus & 0xC0));
  case 0x20:
    // the palette's: POKE &HFFB1,255 then PEEK gives 127, because the top two bits float
    return static_cast<std::uint8_t>(palette_[static_cast<std::size_t>(offset & 0x0F)] | (floating_bus & 0xC0));
  default: return floating_bus;
  }
}

void Gime::write(int offset, std::uint8_t data, std::int64_t now) {
  switch (offset & 0xF0) {
  case 0x00: write_register(offset & 0x0F, data, now); break;
  case 0x10: write_mmu(offset & 0x0F, data); break;
  case 0x20: write_palette(offset & 0x0F, static_cast<std::uint8_t>(data & 0x3F)); break;
  default: break;  // &FFC0-&FFDF: the SAM's, latched by mem_cycle() for this cycle
  }
}

void Gime::write_register(int offset, std::uint8_t data, std::int64_t now) {
  const auto index = static_cast<std::size_t>(offset);
  const std::uint8_t changed = static_cast<std::uint8_t>(regs_[index] ^ data);
  regs_[index] = data;
  switch (offset) {
  case 0x00:
    // $FF90 initialization register 0: COCO (7, the CoCo 1/2's video), MMUEN (6), IEN (5), FEN (4), MC3 (3,
    // constant RAM at &FE00), MC2 (2, the spare chip select), MC1-0 (0-1, the ROM map)
    if ((changed & 0x4B) != 0) {
      update_memory();
    }
    break;
  case 0x01:
    // $FF91 initialization register 1: TINS (5: the timer's 279 ns rate) and TR (0: the MMU's second task set)
    if ((changed & 0x01) != 0) {
      update_memory();
    }
    if ((changed & 0x20) != 0) {
      reset_timer(now);  // the reload value is the one already there
    }
    break;
  case 0x02:
    // $FF92 the IRQ sources enabled: TMR (5), HBORD (4), VBORD (3), EI2 (2), EI1 (1), EI0 (0). Writing it also
    // acknowledges, because disabling a source clears its pending flag (Glen Hewlett's finding, as MAME has it).
    set_irq(static_cast<std::uint8_t>(irq_ & data));
    if (timer_reload_ == 0 && (changed & kInterruptTimer) != 0) {
      set_interrupt(kInterruptTimer, true);
      set_interrupt(kInterruptTimer, false);
    }
    break;
  case 0x03:
    // $FF93 the same for FIRQ
    set_firq(static_cast<std::uint8_t>(firq_ & data));
    if (timer_reload_ == 0 && (changed & kInterruptTimer) != 0) {
      set_interrupt(kInterruptTimer, true);
      set_interrupt(kInterruptTimer, false);
    }
    break;
  case 0x04:
    // $FF94 the timer's reload, high four bits: writing it starts the timer with the low byte it has
    reset_timer(now);
    break;
  case 0x05:
    // $FF95 the low eight bits (taken at the next reload)
    break;
  case 0x08:
    // $FF98 the video mode: BP (7, graphics), BPI (5, the composite phase), MOCH (4, monochrome composite), H50
    // (3, a 50 Hz machine), LPR (0-2, lines a row)
    break;
  case 0x09:
    // $FF99 the resolution: LPF (5-6, lines a field), HRES (2-4, bytes a row), CRES (0-1, bits a pixel; bit 0
    // also turns the text attributes on)
    break;
  case 0x0A:
    // $FF9A the border colour (six bits, a colour rather than a palette entry)
    break;
  case 0x0C:
    // $FF9C the vertical scroll (0-3)
    break;
  case 0x0F:
    // $FF9F HVEN (7, the horizontal virtual screen) and the horizontal offset (0-6)
    break;
  default:
    // $FF9B (the 2-8 MB upgrade) and $FF9D-$FF9E (the screen's start) are read when they are used
    break;
  }
}

void Gime::write_mmu(int offset, std::uint8_t data) {
  const auto index = static_cast<std::size_t>(offset);
  if (mmu_[index] != data) {
    mmu_[index] = data;
    update_memory(offset & 0x07);
  }
}

void Gime::write_palette(int offset, std::uint8_t data) {
  const auto index = static_cast<std::size_t>(offset);
  palette_[index] = data;
}

// The 64 colours a palette register can hold, as the picture shows them: the lines hold colour values (a palette
// register's contents), never palette indices, so these tables are indexed by the colour itself.
void Gime::build_colour_tables() {
  for (int colour = 0; colour < 64; ++colour) {
    // four levels a channel (the CM-8 monitor's), two bits each: R1 G1 B1 R0 G0 B0
    const unsigned red = ((colour >> 4) & 2) | ((colour >> 2) & 1);
    const unsigned green = ((colour >> 3) & 2) | ((colour >> 1) & 1);
    const unsigned blue = ((colour >> 2) & 2) | (colour & 1);
    rgb_[static_cast<std::size_t>(colour)] =
        0xFF000000u | (red * 0x55u << 16) | (green * 0x55u << 8) | (blue * 0x55u);
    // the composite decode's luma and colour differences, from the same levels
    const float r = static_cast<float>(red) / 3.0f;
    const float g = static_cast<float>(green) / 3.0f;
    const float b = static_cast<float>(blue) / 3.0f;
    const float y = 0.299f * r + 0.587f * g + 0.114f * b;
    ybr_[static_cast<std::size_t>(colour)] = {y, b - y, r - y};
  }
}

// ---- interrupts and the timer ----

void Gime::set_interrupt(std::uint8_t source, bool level) {
  const std::uint8_t old = interrupt_value_;
  if (level) {
    interrupt_value_ = static_cast<std::uint8_t>(interrupt_value_ | source);
  } else {
    interrupt_value_ = static_cast<std::uint8_t>(interrupt_value_ & ~source);
  }
  if (!level || (old & source) != 0) {
    return;  // only a rising edge latches a pending flag
  }
  if ((regs_[2] & source) != 0) {
    set_irq(static_cast<std::uint8_t>(irq_ | source));
  }
  if ((regs_[3] & source) != 0) {
    set_firq(static_cast<std::uint8_t>(firq_ | source));
  }
}

int Gime::timer_period() const {
  // TINS clear: the 63.5 us clock (the master clock over 8, over 228, over 2); set: the 279 ns one (over 8, over
  // 2). In dot-clock ticks, half the master clock, that is 912 and 4 ticks a count.
  return (regs_[1] & 0x20) != 0 ? 4 * timer_reload_ : 912 * timer_reload_;
}

void Gime::reset_timer(std::int64_t now) {
  timer_reload_ = ((regs_[4] & 0x0F) << 8) | regs_[5];
  if (timer_reload_ == 0) {
    timer_at_ = kNever;  // a reload of zero stops the timer
    return;
  }
  // the 1986 GIME reloads with the value plus two (the 1987 revision with the value plus one: MAME's
  // GIME_TYPE_1987, which the CoCo 3's own chip is not)
  timer_reload_ += 2;
  timer_at_ = now + timer_period();
}

// ---- the chip's events ----

std::int64_t Gime::next_event() const { return least(hs_rise_at_, hs_fall_at_, timer_at_); }

Gime::Event Gime::run_event(std::int64_t at) {
  if (hs_rise_at_ == at) {
    hs_rise_at_ = kNever;
    hs_ = true;
    set_interrupt(kInterruptHbord, true);  // the horizontal border interrupt
    return Event::HsRise;
  }
  if (hs_fall_at_ == at) {
    // the line ends and the next begins: HS low, then its pixels
    set_interrupt(kInterruptHbord, false);
    hs_ = false;
    line_start_ = at;
    hs_rise_at_ = at + kHsRiseOffset;
    hs_fall_at_ = at + kLineTicks;
    scanline_ = (scanline_ + 1) % lines_;
    Event event = Event::LineStart;
    if (scanline_ == 0) {
      new_frame();
      if (!fs_) {
        fs_ = true;
        event = Event::FieldSync;
      }
    } else if (scanline_ == kFieldSyncLine) {
      fs_ = false;
      set_interrupt(kInterruptVbord, true);  // the vertical border interrupt, at the field sync
      set_interrupt(kInterruptVbord, false);
    }
    record_line();
    return event;
  }
  if (timer_at_ == at) {
    timer_at_ = kNever;
    reset_timer(at);
    blinking_ = !blinking_;
    set_interrupt(kInterruptTimer, true);
    set_interrupt(kInterruptTimer, false);
    return Event::Timer;
  }
  return Event::None;
}

// ---- video ----

void Gime::set_vdg_mode(unsigned mode) { vdg_mode_ = mode; }

int Gime::lines_per_row() const {
  if (legacy_) {
    if ((vdg_mode_ & kModeAG) != 0) {
      // the VDG's text rows' heights by the SAM's V mode
      static constexpr std::array<int, 8> kGraphics = {3, 3, 3, 2, 2, 1, 1, 1};
      return kGraphics[static_cast<std::size_t>(sam_.vmode() & 7)];
    }
    // the CoCo 3 keeps the alpha rows' heights in &FF9C
    static constexpr std::array<int, 16> kAlpha = {11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 4, 3, 2, 1, 12};
    return kAlpha[static_cast<std::size_t>(regs_[0x0C] & 0x0F)];
  }
  switch (regs_[0x08] & 0x07) {
  case 0x00:
  case 0x01: return 1;
  case 0x02: return 2;
  case 0x03: return 8;
  case 0x04: return 9;
  case 0x05: return 10;
  case 0x06: return 11;
  default: return kInfiniteRow;
  }
}

std::uint32_t Gime::video_base() const {
  if (legacy_) {
    // the SAM's display base, with the low bits &FF9D and &FF9E are allowed to add in this mode
    return sam_.display_base() + ((static_cast<std::uint32_t>(regs_[0x0E] & 0x3F) << 3) |
                                  (static_cast<std::uint32_t>(regs_[0x0D] & 0xE0) << 11));
  }
  // the GIME's own start address, a byte address in bits 3-18 of &FF9D/&FF9E (latched at the frame's top)
  return (static_cast<std::uint32_t>(regs_[0x0E]) << 3) | (static_cast<std::uint32_t>(regs_[0x0D]) << 11);
}

std::uint8_t Gime::border_colour() const {
  if (!legacy_) {
    return static_cast<std::uint8_t>(regs_[0x0A] & 0x3F);  // a colour, not a palette entry
  }
  // the VDG's border: the CSS colour in graphics, black in text (the ROM sets these palette entries to match)
  if ((vdg_mode_ & kModeAG) != 0) {
    return (vdg_mode_ & kModeCSS) != 0 ? 0x3F : 0x12;
  }
  if ((vdg_mode_ & kModeGM2) != 0 && (vdg_mode_ & kModeGM1) == 0) {
    return (vdg_mode_ & kModeCSS) != 0 ? 0x26 : 0x12;
  }
  return 0x00;
}

std::uint8_t Gime::glyph(int character, int row) const {
  if (row < 0 || row > 7) {
    return 0;
  }
  return kFont[static_cast<std::size_t>(character & 0x7F)][static_cast<std::size_t>(row)];
}

void Gime::put_pixels(int x, int count, std::uint8_t colour) {
  const int first = std::max(x, 0);
  const int last = std::min(x + count, kPictureWidth);
  for (int i = first; i < last; ++i) {
    line_[static_cast<std::size_t>(i)] = colour;
  }
}

void Gime::new_frame() {
  // the frame's latches: the video mode's own or the SAM's, the start address, the vertical scroll
  legacy_ = legacy_video();
  video_position_ = video_base();
  pitch_ = 0;
  line_in_row_ = legacy_ ? 0 : (regs_[0x0C] & 0x0F);
  const int lpr = lines_per_row();
  if (lpr != kInfiniteRow && line_in_row_ >= lpr) {
    line_in_row_ = 0;
  }
}

void Gime::advance_row() {
  if (pitch_ == 0) {
    return;
  }
  const int lpr = lines_per_row();
  if (lpr == kInfiniteRow) {
    return;  // a row of infinite height never advances
  }
  if (++line_in_row_ >= lpr) {
    line_in_row_ = 0;
    video_position_ += static_cast<std::uint32_t>(pitch_);
  }
}

void Gime::record_line() {
  const int picture_y = scanline_ - kFirstVisibleLine;
  line_.fill(border_colour());
  // the body: 192 lines (the default and every legacy mode), 200 or 225 by &FF99's LPF
  int top = kTopBorder;
  int body = kBodyLines;
  switch (regs_[0x09] & 0x60) {
  case 0x20: top = 23; body = 200; break;
  case 0x60: top = 8; body = 225; break;
  default: break;  // 0x40: the "infinite" field, which no software uses: the 192-line body is kept
  }
  if (scanline_ >= top && scanline_ < top + body) {
    if (legacy_) {
      record_body_legacy();
    } else {
      record_body_native();
    }
  }
  if (picture_y < 0 || picture_y >= kPictureHeight) {
    return;
  }
  const auto row = static_cast<std::size_t>(picture_y) * kPictureWidth;
  std::memcpy(colours_.data() + row, line_.data(), kPictureWidth);
  if (render_) {
    std::uint32_t* pixels = picture_.data() + row;
    for (int x = 0; x < kPictureWidth; ++x) {
      pixels[x] = rgb_[static_cast<std::size_t>(line_[static_cast<std::size_t>(x)] & 0x3F)];
    }
  }
}

void Gime::record_body_native() {
  const std::uint8_t ff98 = regs_[0x08];
  const std::uint8_t ff99 = regs_[0x09];
  const bool graphics = (ff98 & 0x80) != 0;
  const bool wide = (ff99 & 0x04) != 0;
  const int left = wide ? kWideBorder : kNarrowBorder;
  const int width = wide ? 640 : 512;
  const int hres = (ff99 >> 2) & 0x07;
  const std::uint8_t horizontal_offset = regs_[0x0F];
  const unsigned base_offset = static_cast<unsigned>(horizontal_offset & 0x7F) * 2;

  std::array<std::uint8_t, 160> data{};
  std::array<std::uint8_t, 160> attributes{};
  int count = 0;
  int xscale = 1;
  int bits_per_pixel = 1;
  bool with_attributes = false;
  if (graphics) {
    static constexpr std::array<int, 8> kBytesPerRow = {16, 20, 32, 40, 64, 80, 128, 160};
    count = kBytesPerRow[static_cast<std::size_t>(hres)];
    const int cres = ff99 & 0x03;
    bits_per_pixel = cres == 0 ? 1 : cres == 1 ? 2 : 4;
    xscale = width / (count * (8 / bits_per_pixel));
  } else {
    static constexpr std::array<int, 8> kColumnsPerRow = {32, 40, 32, 40, 64, 80, 64, 80};
    count = kColumnsPerRow[static_cast<std::size_t>(hres)];
    with_attributes = (ff99 & 0x01) != 0;
    xscale = width / (count * 8);
  }
  unsigned offset = 0;
  for (int i = 0; i < count; ++i) {
    data[static_cast<std::size_t>(i)] = read_ram(video_position_ + ((base_offset + offset) & 0xFF));
    if (with_attributes) {
      attributes[static_cast<std::size_t>(i)] =
          read_ram(video_position_ + ((base_offset + offset + 1) & 0xFF));
    }
    offset += with_attributes ? 2u : 1u;
  }
  // the horizontal virtual screen: &FF9F bit 7 makes each row a whole 256 bytes
  pitch_ = (horizontal_offset & 0x80) != 0 ? 256 : static_cast<int>(offset);

  if (graphics) {
    const int pixels_per_byte = 8 / bits_per_pixel;
    const int mask = (1 << bits_per_pixel) - 1;
    for (int i = 0; i < count; ++i) {
      const int byte = data[static_cast<std::size_t>(i)];
      for (int p = 0; p < pixels_per_byte; ++p) {
        const int shift = 8 - bits_per_pixel * (p + 1);
        const auto colour = palette_[static_cast<std::size_t>((byte >> shift) & mask)];
        put_pixels(left + (i * pixels_per_byte + p) * xscale, xscale, colour);
      }
    }
  } else {
    // the underline's row for this row height (SockMaster: 8 or 9 lines light the bottom line, 10 or 11 the
    // second from the bottom, and 3 lines the seventh)
    int underline_line = -1;
    switch (ff98 & 0x07) {
    case 0x03: underline_line = 7; break;
    case 0x04:
    case 0x05: underline_line = 8; break;
    case 0x06: underline_line = 9; break;
    default: break;
    }
    for (int i = 0; i < count; ++i) {
      std::uint8_t character = data[static_cast<std::size_t>(i)];
      std::uint8_t attribute = with_attributes ? attributes[static_cast<std::size_t>(i)] : 0x80;
      if (with_attributes && (attribute & 0x80) != 0) {
        // the blink attribute: the character is blanked in half of the timer's periods
        if (blinking_) {
          character = 0x20;
          attribute = static_cast<std::uint8_t>(attribute & ~0x40);
        }
        attribute = static_cast<std::uint8_t>(attribute & ~0x80);
      }
      const auto background = palette_[static_cast<std::size_t>(with_attributes ? (attribute & 0x07) : 0)];
      const auto foreground = palette_[static_cast<std::size_t>(with_attributes ? 8 + ((attribute >> 3) & 0x07) : 1)];
      const bool underlined = with_attributes && (attribute & 0x40) != 0;
      const std::uint8_t bits = glyph(character, line_in_row_);
      for (int j = 0; j < 8; ++j) {
        const bool lit = (underlined && line_in_row_ == underline_line) || ((bits >> (7 - j)) & 1) != 0;
        put_pixels(left + (i * 8 + j) * xscale, xscale, lit ? foreground : background);
      }
    }
  }
  advance_row();
}

void Gime::record_body_legacy() {
  // the CoCo 1 and 2's video as the GIME makes it: 16 bytes a row when the SAM's V0 is set (the CoCo's 64x64
  // mode), 32 otherwise, in the MC6847's modes from PIA1's port B
  const unsigned mode = vdg_mode_;
  const bool sixteen = (sam_.vmode() & 0x01) != 0;
  const int count = sixteen ? 16 : 32;
  const int pixel = sixteen ? 4 : 2;  // the picture's pixels a VDG pixel takes
  const bool css = (mode & kModeCSS) != 0;
  std::array<std::uint8_t, 32> data{};
  for (int i = 0; i < count; ++i) {
    data[static_cast<std::size_t>(i)] = read_ram(video_position_ + static_cast<std::uint32_t>(i));
  }
  pitch_ = count;
  int x = kNarrowBorder;
  if ((mode & kModeAG) == 0) {
    // alpha and semigraphics: the byte's bit 7 picks semigraphics; otherwise bit 6 is the VDG's INV, as the CoCo
    // 1 and 2 wire it (MAME's coco_vdg): &40-&7F, BASIC's normal text, dark on the bright field, &00-&3F light on dark
    // The CoCo 3 takes the VDG's text colours from palette registers 12-15, not the VDG's own: a lit dot 13 (15
    // with CSS), an unlit one 12 (14) (Super Extended Basic Unravelled II, figure 13); the ROM's defaults
    // (IM.PALET at &E678) make them green and black, so BASIC's text is black on green as on the CoCo 2.
    const std::uint8_t foreground = css ? 15 : 13;
    const std::uint8_t background = css ? 14 : 12;
    for (int i = 0; i < count; ++i) {
      const std::uint8_t byte = data[static_cast<std::size_t>(i)];
      if ((byte & 0x80) != 0) {
        // SG4: a two-by-two block a bit, its colour in bits 4-6 (the GIME has no EXT line, so never SG6)
        const std::uint8_t blocks = static_cast<std::uint8_t>(line_in_row_ < 6 ? byte >> 2 : byte);
        const auto block_colour = palette_[static_cast<std::size_t>((byte >> 4) & 0x07)];
        const auto blank = palette_[css ? 14 : 12];  // (the text's unlit colour)
        put_pixels(x, pixel * 2, (blocks & 0x02) != 0 ? block_colour : blank);
        put_pixels(x + pixel * 2, pixel * 2, (blocks & 0x01) != 0 ? block_colour : blank);
      } else {
        // the character generator's 12-row cell: its glyph's eight rows are the middle of it; INV (bit 6) inverts it
        // the VDG's 64 characters by their six-bit codes: &00-&1F '@' to the arrows, &20-&3F space to '?' (the
        // font holds them at their ASCII places)
        const int code = byte & 0x3F;
        std::uint8_t bits = glyph(code < 0x20 ? code + 0x40 : code, line_in_row_ - 3);
        if ((byte & 0x40) != 0) {
          bits = static_cast<std::uint8_t>(~bits);
        }
        for (int j = 0; j < 8; ++j) {
          const bool lit = ((bits >> (7 - j)) & 1) != 0;
          put_pixels(x + j * pixel, pixel, palette_[lit ? foreground : background]);
        }
      }
      x += pixel * 8;
    }
  } else {
    const unsigned gm = (mode >> 4) & 0x07;
    if ((gm & 0x01) != 0) {
      // resolution graphics: palette registers 9 (lit) and 8, or 11 and 10 with CSS (Unravelled II, figure 13;
      // green on black, or white on black, with the ROM's defaults)
      const auto foreground = palette_[css ? 11 : 9];
      const auto background = palette_[css ? 10 : 8];
      for (int i = 0; i < count; ++i) {
        std::uint8_t byte = data[static_cast<std::size_t>(i)];
        if (!sixteen) {
          // in a 32-byte row the shifter shows bits 6, 4, 2 and 0 twice instead of all eight
          byte = static_cast<std::uint8_t>((byte & 0x55) | ((byte & 0x55) << 1));
        }
        for (int bit = 0; bit < 8; ++bit) {
          const bool lit = ((byte >> (7 - bit)) & 1) != 0;
          put_pixels(x, pixel, lit ? foreground : background);
          x += pixel;
        }
      }
    } else {
      // colour graphics: a two-bit colour a sample from the palette's first or second four entries
      const std::uint8_t base = css ? kWhite : kGreen;
      for (int i = 0; i < count; ++i) {
        const std::uint8_t byte = data[static_cast<std::size_t>(i)];
        if (sixteen) {
          // a 16-byte four-colour row shifts a bit a sample, so each bit is a colour (MAME's overlapping path)
          for (int bit = 0; bit < 8; ++bit) {
            const auto colour = palette_[static_cast<std::size_t>(base + (((byte << bit) >> 6) & 0x03))];
            put_pixels(x, pixel, colour);
            x += pixel;
          }
        } else {
          for (int pair = 0; pair < 4; ++pair) {
            const auto colour = palette_[static_cast<std::size_t>(base + ((byte >> (6 - pair * 2)) & 0x03))];
            put_pixels(x, pixel * 2, colour);
            x += pixel * 2;
          }
        }
      }
    }
  }
  advance_row();
}

// ---- state ----

void Gime::sync_state(emu::StateArchive& ar) {
  ar.section("Gime", 1, [&] {
    ar.sync_array("registers", std::span(regs_));
    ar.sync_array("mmu", std::span(mmu_));
    ar.sync_array("palette", std::span(palette_));
    ar.sync("irq", irq_);
    ar.sync("firq", firq_);
    ar.sync("interrupt_value", interrupt_value_);
    ar.sync("blinking", blinking_);
    ar.sync("timer_reload", timer_reload_);
    ar.sync("timer_at", timer_at_);
    ar.sync("vdg_mode", vdg_mode_);
    sam_.sync_state(ar);
    ar.sync("scanline", scanline_);
    ar.sync("hs", hs_);
    ar.sync("fs", fs_);
    ar.sync("line_start", line_start_);
    ar.sync("hs_rise_at", hs_rise_at_);
    ar.sync("hs_fall_at", hs_fall_at_);
    ar.sync("legacy", legacy_);
    ar.sync("video_position", video_position_);
    ar.sync("pitch", pitch_);
    ar.sync("line_in_row", line_in_row_);
    if (ar.is_reading()) {
      update_memory();
    }
  });
}

} // namespace vitrine::devices
