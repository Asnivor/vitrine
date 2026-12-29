// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z80ne/video.h"

#include <algorithm>

namespace vitrine::cores {

namespace {
constexpr int kPioBidirectional = 2; // the Z80 PIO's mode 2
} // namespace

void Lx388::power_on(std::int64_t now) {
  video_.fill(0x20);
  retrace_ = false;
  screen_.power_on(now);
}

std::uint16_t Lx388::vdg_data(unsigned address, unsigned /*row*/) const {
  const std::uint8_t value = video_[address % kSize];
  const bool bit6 = (value & 0x40) != 0;
  const bool bit7 = (value & 0x80) != 0;
  // Pin 32 is INV, pin 31 A/S and pin 34 INT/EXT: Table 2 of the LX388 article.
  const bool invert = bit6 && bit7;
  const bool semigraphics = !bit6 && bit7;
  return static_cast<std::uint16_t>(value | (invert ? 0x100 : 0) | (semigraphics ? 0x200 : 0) |
                                    (semigraphics ? 0x400 : 0));
}

void Lx388::sync_state(emu::StateArchive& archive, std::int64_t now) {
  archive.section("lx388", 1, [&] {
    archive.sync_array("video", std::span(video_));
    archive.sync("retrace", retrace_);
    screen_.sync_state(archive);
    if (archive.is_reading()) {
      screen_.run_to(now);
      screen_.touch(now);
    }
  });
}

void Lx529::power_on() {
  for (auto& plane : planes_) {
    plane.fill(0);
  }
  picture_.assign(static_cast<std::size_t>(kFrameWidth) * kFrameHeight, kBackground);
  crtc_.hard_reset();
  crtc_next_dot_ = 0;
  vsyncs_ = 0;
  columns40_ = false;
  beep_on_ = false;
  beep_level_ = false;
  reset();
}

void Lx529::reset() {
  for (devices::Z80Pio& pio : pio_) {
    pio.reset();
  }
  crtc_.reset();
  columns40_ = false;
  beep_on_ = false;
  beep_level_ = false;
}

void Lx529::increment_update_address() {
  const int index = crtc_.index();
  const int next = (crtc_.update_address() + 1) & 0x3FFF;
  crtc_.write_index(18);
  crtc_.write_data((next >> 8) & 0x3F);
  crtc_.write_index(19);
  crtc_.write_data(next & 0xFF);
  crtc_.write_index(index);
}

void Lx529::run_to(std::int64_t clock, devices::StereoSynth& synth, std::int64_t frame_start, int frame_cycles) {
  const std::int64_t dots = clock * kDotsPerSecond / kCpuHz;
  while (crtc_next_dot_ <= dots) {
    // Each character time: capture the CRTC's outputs, draw the cell, then advance the chip.
    crtc_character();
    crtc_next_dot_ += kDotsPerCharacter;
  }
  run_beep(clock, synth, frame_start, frame_cycles);
}

void Lx529::crtc_character() {
  const int column = crtc_.c0();
  const int raster = crtc_.ra() & 0x0F;
  const unsigned address = static_cast<unsigned>(crtc_.vma()) & (kPlaneSize - 1);
  const bool display = crtc_.disptmg();
  const bool cursor = crtc_.cudisp();
  draw_cell(column, raster, address, display, cursor);
  crtc_.clock();
}

void Lx529::draw_cell(int column, int raster, unsigned address, bool display, bool cursor) {
  // The picture is what a monitor shows after the sync pulse: the characters after HSYNC and the rows after VSYNC
  // come first. 80 columns inside 112 leaves 200 dots of border before them, and 24 rows inside 27 two rows.
  const int row_lines = std::max(1, (static_cast<int>(crtc_.reg(9)) & 0x1F) + 1);
  const int total_chars = std::max(1, static_cast<int>(crtc_.reg(0)) + 1);
  const int sync_char = static_cast<int>(crtc_.reg(2)) % total_chars;
  const int total_rows = std::max(1, static_cast<int>(crtc_.reg(4) & 0x7F) + 1);
  const int sync_row = static_cast<int>(crtc_.reg(7) & 0x7F) % total_rows;
  const int screen_col = ((column - (sync_char + 1)) % total_chars + total_chars) % total_chars;
  const int screen_row = ((static_cast<int>(crtc_.c4()) - (sync_row + 1)) % total_rows + total_rows) % total_rows;
  const int y = screen_row * row_lines + raster;
  if (y < 0 || y >= kFrameHeight) {
    return;
  }
  const int width = columns40_ ? 16 : 8;
  const int x = screen_col * width;
  if (x < 0 || x + width > kFrameWidth) {
    return;
  }
  std::uint32_t* line = picture_.data() + static_cast<std::size_t>(y) * kFrameWidth + static_cast<std::size_t>(x);
  if (!display) {
    std::fill_n(line, width, kBackground);
    return;
  }
  const std::uint8_t character = planes_[0][address];
  std::uint8_t glyph = font_[(static_cast<std::size_t>(character) << 4) | static_cast<std::size_t>(raster & 0x0F)];
  const std::uint8_t attribute = planes_[3][address];
  const bool inverse = (attribute & 0x01) == 0;
  const bool underline = (attribute & 0x02) == 0;
  const bool blink = (attribute & 0x04) == 0;
  const bool bright = (attribute & 0x08) == 0;
  const bool blink_half = ((vsyncs_ / 16) & 1ULL) == 0; // about 1.5 Hz at 48 frames a second
  if (inverse) {
    glyph = static_cast<std::uint8_t>(~glyph);
  }
  const int cursor_start = static_cast<int>(crtc_.reg(10)) & 0x1F;
  const int cursor_mode = (static_cast<int>(crtc_.reg(10)) >> 5) & 3;
  const int cursor_end = static_cast<int>(crtc_.reg(11)) & 0x1F;
  if (cursor && cursor_mode != 1 && raster >= cursor_start && raster <= cursor_end) {
    glyph = static_cast<std::uint8_t>(~glyph);
  }
  if (blink && !blink_half) {
    glyph = 0;
  }
  if (underline && raster == row_lines - 1) {
    // The underline breaks on a descender (the glyph's own bottom row has dots).
    glyph = glyph != 0 ? static_cast<std::uint8_t>(glyph | 0xFF) : static_cast<std::uint8_t>(0xFF);
    const std::uint8_t below = font_[(static_cast<std::size_t>(character) << 4) |
                                     static_cast<std::size_t>((raster + 1) & 0x0F)];
    if (below != 0) {
      glyph = 0;
    }
  }
  const std::uint32_t ink = bright ? kBright : kNormal;
  for (int dot = 0; dot < 8; ++dot) {
    const std::uint32_t colour = ((glyph >> (7 - dot)) & 1) != 0 ? ink : kBackground;
    if (columns40_) {
      line[dot * 2] = colour;
      line[dot * 2 + 1] = colour;
    } else {
      line[dot] = colour;
    }
  }
}

std::uint8_t Lx529::read(std::uint8_t port) {
  const std::uint8_t low = port & 0x0F;
  if (low < 0x0C) {
    const std::uint8_t pio = low >> 2;
    if ((low & 3) == 0 && pio_[pio].mode_a() == kPioBidirectional) {
      // Port A's pins are the video RAM's data lines (transparent addressing): the PIO reads the byte that is in
      // the plane at the update address now.
      return planes_[pio][update_address()];
    }
    return pio_[pio].read(low & 3);
  }
  if (low == 0x0C) {
    return crtc_.status_read();
  }
  if (low == 0x0D) {
    return static_cast<std::uint8_t>(crtc_.read_data() & 0xFF);
  }
  if (low == 0x0E) {
    return planes_[3][update_address()];
  }
  return 0xFF;
}

void Lx529::write(std::uint8_t port, std::uint8_t value) {
  const std::uint8_t low = port & 0x0F;
  if (low < 0x0C) {
    const std::uint8_t pio = low >> 2;
    pio_[pio].write(low & 3, value);
    return;
  }
  if (low == 0x0C) {
    crtc_.write_index(value);
    return;
  }
  if (low == 0x0D) {
    if (crtc_.index() == 31) {
      increment_update_address();
    } else {
      crtc_.write_data(value);
    }
    return;
  }
  if (low == 0x0E) {
    planes_[3][update_address()] = value;
    return;
  }
  if (low == 0x0F) {
    start_beep(value);
  }
}

void Lx529::start_beep(std::uint8_t value) {
  beep_on_ = true;
  beep_high_ = (value & 0x01) != 0;
  beep_until_ = 0; // set by the caller's clock on the next run_to
  beep_next_ = 0;
  beep_level_ = true;
}

void Lx529::run_beep(std::int64_t clock, devices::StereoSynth& synth, std::int64_t frame_start, int frame_cycles) {
  if (!beep_on_) {
    return;
  }
  if (beep_until_ == 0) {
    beep_until_ = clock + kBeepTicks; // the write's clock, set on first run after it
    beep_next_ = clock;
  }
  const std::int64_t half = beep_high_ ? (kCpuHz / 2000) : (kCpuHz / 400);
  while (beep_next_ <= clock && beep_next_ < beep_until_) {
    beep_level_ = !beep_level_;
    const auto at = static_cast<std::uint32_t>(
        std::clamp<std::int64_t>(beep_next_ - frame_start, 0, std::max(1, frame_cycles - 1)));
    const int delta = beep_level_ ? kBeepAmplitude : -kBeepAmplitude;
    synth.add_delta(at, delta, delta);
    beep_next_ += half;
  }
  if (clock >= beep_until_) {
    if (beep_level_) {
      const auto at = static_cast<std::uint32_t>(
          std::clamp<std::int64_t>(beep_until_ - frame_start, 0, std::max(1, frame_cycles - 1)));
      synth.add_delta(at, -kBeepAmplitude, -kBeepAmplitude);
    }
    beep_on_ = false;
    beep_level_ = false;
  }
}

void Lx529::sync_state(emu::StateArchive& archive) {
  archive.section("lx529", 1, [&] {
    archive.sync_array("font", std::span(font_));
    for (auto& plane : planes_) {
      archive.sync_array("plane", std::span(plane));
    }
    archive.sync("crtc_next_dot", crtc_next_dot_);
    archive.sync("vsyncs", vsyncs_);
    archive.sync("columns40", columns40_);
    archive.sync("printer", printer_);
    archive.sync("beep_on", beep_on_);
    archive.sync("beep_level", beep_level_);
    archive.sync("beep_high", beep_high_);
    archive.sync("beep_until", beep_until_);
    archive.sync("beep_next", beep_next_);
    crtc_.sync_state(archive);
    for (devices::Z80Pio& pio : pio_) {
      pio.sync_state(archive);
    }
    if (archive.is_reading()) {
      // The PIOs' callbacks are not state.
      wire_pios();
    }
  });
}

void Lx529::wire_pios() {
  for (int index = 0; index < 3; ++index) {
    devices::Z80Pio& pio = pio_[index];
    auto* self = this;
    const auto plane = static_cast<std::size_t>(index);
    pio.in_pa = [self, plane] { return self->planes_[plane][self->update_address()]; };
    pio.out_pa = [self, plane](std::uint8_t value) { self->planes_[plane][self->update_address()] = value; };
    pio.int_callback = [](bool) {};
  }
  pio_[0].in_pb = [] { return std::uint8_t{0xFF}; };
  pio_[0].out_pb = [this](std::uint8_t value) { printer_ = value; };
  pio_[1].in_pb = [this] { return keyboard_read ? keyboard_read() : std::uint8_t{0xFF}; };
  pio_[1].out_pb = [](std::uint8_t) {};
  pio_[2].in_pb = [] { return std::uint8_t{0x00}; };
  pio_[2].out_pb = [this](std::uint8_t value) { columns40_ = (value & 0x02) != 0; };
}

} // namespace vitrine::cores
