// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z80ne/video.h"

#include <algorithm>

namespace vitrine::cores {

namespace {

constexpr int kDummyRegister = 31;
constexpr std::uint8_t kUpdateReady = 0x80; // of the SY6545's status

// RAM 3's bits.
constexpr unsigned kSteady = 0x01;
constexpr unsigned kNotReversed = 0x02;
constexpr unsigned kNotUnderlined = 0x04;
constexpr unsigned kNormalBrightness = 0x08;
constexpr unsigned kText = 0x10;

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
  picture_.assign(static_cast<std::size_t>(kPictureWidth) * kPictureHeight, kBackground);
  crtc_.hard_reset();
  crtc_next_dot_ = 0;
  vsyncs_ = 0;
  to_ram_.fill(0xFF);
  from_ram_.fill(0xFF);
  reset();
}

void Lx529::reset() {
  for (devices::Z80Pio& pio : pio_) {
    pio.reset();
  }
  crtc_.reset();
  writing_ = false;
  move_waits_ = false;
  columns40_ = false;
  beep_on_ = false;
  beep_level_ = false;
}

// The move waits for the blanking, when the display doesn't need the RAMs.
void Lx529::access_dummy_register() { move_waits_ = true; }

void Lx529::move_word() {
  move_waits_ = false;
  const auto address = static_cast<std::size_t>(crtc_.update_address()) % kPlaneSize;
  for (std::size_t ram = 0; ram < planes_.size(); ++ram) {
    if (writing_) {
      planes_[ram][address] = to_ram_[ram];
    } else {
      from_ram_[ram] = planes_[ram][address];
    }
  }
  writing_ = false;

  const int index = crtc_.index();
  const int next = crtc_.update_address() + 1;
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
    crtc_next_dot_ += columns40_ ? 2 * kDotsPerCharacter : kDotsPerCharacter;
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
  if (move_waits_ && !display) {
    move_word();
  }
  crtc_.clock();
}

// The eight dots of a character's line, the leftmost in bit 7.
std::uint8_t Lx529::pixels(unsigned address, int raster) const {
  if ((planes_[3][address] & kText) != 0) {
    return font_[(static_cast<std::size_t>(planes_[0][address]) << 4) | static_cast<std::size_t>(raster)];
  }
  const auto pair = static_cast<unsigned>(raster) >> 1; // of lines, one row of points
  if (pair > 5) {
    return 0xFF; // no RAM drives the bus
  }
  const unsigned points = planes_[pair >> 1][address] >> ((pair & 1) * 4);
  std::uint8_t dots = 0;
  for (unsigned point = 0; point < 4; ++point) {
    if (((points >> point) & 1) != 0) {
      dots = static_cast<std::uint8_t>(dots | (0xC0u >> (point * 2)));
    }
  }
  return dots;
}

void Lx529::draw_cell(int column, int raster, unsigned address, bool display, bool cursor) {
  // Placed from the sync pulses, as a monitor does.
  const int row_lines = (static_cast<int>(crtc_.reg(9)) & 0x1F) + 1;
  const int total_chars = static_cast<int>(crtc_.reg(0)) + 1;
  const int sync_char = static_cast<int>(crtc_.reg(2)) % total_chars;
  const int total_rows = static_cast<int>(crtc_.reg(4) & 0x7F) + 1;
  const int sync_row = static_cast<int>(crtc_.reg(7) & 0x7F) % total_rows;
  const int screen_column = (column - (sync_char + 1) + total_chars) % total_chars;
  const int screen_row = (static_cast<int>(crtc_.c4()) - (sync_row + 1) + total_rows) % total_rows;
  const int y = screen_row * row_lines + raster - kFirstLine;
  const int dot_width = columns40_ ? 2 : 1;
  const int left = screen_column * kDotsPerCharacter * dot_width - kFirstDot;
  if (y < 0 || y >= kPictureHeight || left < 0 || left + kDotsPerCharacter * dot_width > kPictureWidth) {
    return;
  }
  std::uint32_t* line = picture_.data() + static_cast<std::size_t>(y) * kPictureWidth + left;
  if (!display) {
    std::fill_n(line, kDotsPerCharacter * dot_width, kBackground);
    return;
  }

  const unsigned attributes = planes_[3][address];
  const bool blink_phase = ((vsyncs_ / 16) & 1) != 0; // about 1.5 Hz: the frames divided by 32
  const std::uint8_t dots = pixels(address, raster);
  // The underline is on a character's eleventh line, unless a descender is there (the board looks at four dots).
  const bool underline = (attributes & kNotUnderlined) == 0 && raster == 10 && (dots & 0x5A) == 0;
  const bool reverse = (attributes & kNotReversed) == 0;
  const bool inverted = (reverse != underline) != (cursor && blink_phase);
  const bool blanked = (attributes & kSteady) == 0 && !blink_phase;
  const unsigned shown = (blanked ? 0u : dots) ^ (inverted ? 0xFFu : 0u);
  const std::uint32_t ink = (attributes & kNormalBrightness) != 0 ? kNormal : kBright;
  for (int dot = 0; dot < kDotsPerCharacter; ++dot) {
    std::fill_n(line + dot * dot_width, dot_width, ((shown >> (7 - dot)) & 1) != 0 ? ink : kBackground);
  }
}

std::uint8_t Lx529::read(std::uint8_t port) {
  const int low = port & 0x0F;
  switch (low) {
  case 0x0C: {
    const unsigned status = crtc_.status_read();
    return static_cast<std::uint8_t>(move_waits_ ? status & ~unsigned{kUpdateReady} : status | kUpdateReady);
  }
  case 0x0D:
    if (crtc_.index() == kDummyRegister) {
      access_dummy_register();
      return 0xFF;
    }
    return static_cast<std::uint8_t>(crtc_.read_data() & 0xFF);
  case 0x0E:
    return static_cast<std::uint8_t>(from_ram_[3] | 0xE0); // five bits wide
  case 0x0F:
    ring();
    return 0xFF;
  default:
    break;
  }
  if (low == 0) {
    writing_ = false;
  }
  if ((low & 3) == 0) {
    return from_ram_[static_cast<std::size_t>(low) >> 2]; // strobed into the PIO's port A by the move
  }
  return pio_[low >> 2].read(low & 3);
}

void Lx529::write(std::uint8_t port, std::uint8_t value) {
  const int low = port & 0x0F;
  switch (low) {
  case 0x0C:
    crtc_.write_index(value);
    return;
  case 0x0D:
    if (crtc_.index() == kDummyRegister) {
      access_dummy_register();
    } else {
      crtc_.write_data(value);
    }
    return;
  case 0x0E:
    to_ram_[3] = value;
    return;
  case 0x0F:
    ring();
    return;
  default:
    break;
  }
  if (low == 0) {
    writing_ = true;
  }
  if ((low & 3) == 0) {
    to_ram_[static_cast<std::size_t>(low) >> 2] = value;
  }
  pio_[low >> 2].write(low & 3, value);
  if (low == 1) { // the PIO tells the printer of each byte itself
    printer.data(printer_);
    printer.strobe(true);
    printer.strobe(false);
  }
}

// The one-shot isn't started again while it runs.
void Lx529::ring() {
  if (!beep_on_) {
    beep_on_ = true;
    beep_until_ = 0; // timed from the next run_to
  }
}

void Lx529::run_beep(std::int64_t clock, devices::StereoSynth& synth, std::int64_t frame_start, int frame_cycles) {
  if (!beep_on_) {
    return;
  }
  if (beep_until_ == 0) {
    beep_until_ = clock + kBeepTicks;
    beep_next_ = clock;
  }
  const auto step = [&](std::int64_t at, bool level) {
    if (level == beep_level_) {
      return;
    }
    beep_level_ = level;
    const auto offset = static_cast<std::uint32_t>(std::clamp<std::int64_t>(at - frame_start, 0, frame_cycles - 1));
    const int delta = level ? kBeepAmplitude : -kBeepAmplitude;
    synth.add_delta(offset, delta, delta);
  };
  while (beep_next_ <= clock && beep_next_ < beep_until_) {
    step(beep_next_, !beep_level_);
    beep_next_ += kBeepHalf;
  }
  if (clock >= beep_until_) {
    step(beep_until_, false);
    beep_on_ = false;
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
    printer.sync_state(archive);
    archive.sync_array("to_ram", std::span(to_ram_));
    archive.sync_array("from_ram", std::span(from_ram_));
    archive.sync("writing", writing_);
    archive.sync("move_waits", move_waits_);
    archive.sync("beep_on", beep_on_);
    archive.sync("beep_level", beep_level_);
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
  for (devices::Z80Pio& pio : pio_) {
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
