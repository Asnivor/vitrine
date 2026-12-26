// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright 2022-2026 Daniel Balsom
// Derived from: MartyPC core/src/devices/cga @ 05c0d08 (github.com/dbalsom/martypc): the wait states' table, when a
//   mode change takes effect, the card's own sync pulses, snow, and the palettes
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/cga.h"

#include "devices/video/crtc6845/crtc6845.inl"

#include <algorithm>

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::size_t kFontBytes = 0x800;

constexpr int kVsyncLines = 3; // the card cuts the CRTC's pulse of 16 lines short

constexpr int kCursorBlinkFields = 8;
constexpr int kTextBlinkFields = 16;

// A character's memory slot comes round every 16 dots, and the logic in front of it takes its time.
constexpr std::array<int, 16> kWaitDots{14, 13, 12, 11, 10, 9, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15};

} // namespace

Cga::Cga(Output output, std::span<const std::uint8_t> font, const Variant& variant)
    : monitor_(output, variant.first_line), font_(kFontBytes), memory_(variant.memory_bytes),
      crtc_(devices::Crtc6845<Cga>::Type::Type2, *this), sync_mask_(variant.sync_dots - 1),
      character_memory_(variant.character_memory) {
  if (font.size() >= variant.font + kFontBytes) {
    std::copy_n(font.begin() + static_cast<std::ptrdiff_t>(variant.font), kFontBytes, font_.begin());
  }
  crtc_.hard_reset();
}

void Cga::reset() {
  crtc_.reset();
  mode_register_ = 0;
  mode_ = 0;
  color_register_ = 0;
  character_register_ = 0;
  mode_pending_ = false;
  update_colors();
}

int Cga::wait_dots(std::int64_t cycle_start) {
  // The request is seen at the end of T2.
  return kWaitDots[static_cast<std::size_t>((cycle_start / kDotTicks + 7) & 15)];
}

// ---- time ----

void Cga::run_to(std::int64_t time) {
  now_ = time / kDotTicks;
  while (character_start_ + character_width_ <= now_) {
    draw_to(character_width_);
    next_character();
  }
}

void Cga::next_character() {
  monitor_.advance(character_width_, line_mode());
  character_start_ += character_width_;
  drawn_ = 0;
  crtc_.clock();

  const bool hsync = crtc_.hsync();
  if (hsync && !crtc_hsync_) {
    if (mode_pending_) {
      // Between text and graphics the card's timing chain changes over in the sync pulse.
      mode_pending_ = false;
      apply_mode();
    }
    if (crtc_.vsync()) {
      ++vsync_lines_;
    }
  }
  crtc_hsync_ = hsync;
  if (crtc_.vsync() && !crtc_vsync_) {
    vsync_lines_ = 0;
  }
  crtc_vsync_ = crtc_.vsync();
  if ((character_start_ & sync_mask_) == 0) {
    update_syncs();
  }
  if ((character_start_ & 15) == 0) {
    character_width_ = text_80() ? 8 : 16;
  }
  fetch();
}

// The card passes the CRTC's sync pulses on at the start of a wide character.
void Cga::update_syncs() {
  const std::uint32_t fields = monitor_.fields();
  monitor_.set_syncs(crtc_hsync_, crtc_vsync_ && vsync_lines_ < kVsyncLines, line_mode());
  blink_ += monitor_.fields() - fields;
}

CompositeDecoder::Mode Cga::line_mode() const {
  // In 80 columns the sync pulse is so short that the burst is lost in it, unless the border has a colour or the
  // pulse is made longer.
  const int width = crtc_.reg(3) & 15;
  const bool burst_lost = !text_burst_ && text_80() && background_ == 0 && width != 0 && width < 15;
  return {(mode_ & 0x04) == 0 && !burst_lost, text_80() && !graphics()};
}

// ---- the picture ----

void Cga::fetch() {
  if (graphics() && !text_80()) {
    const auto address = static_cast<std::size_t>(((crtc_.vma() & 0x2FFF) | (crtc_.ra() & 1) << 12) << 1) & (memory_.size() - 1);
    character_ = memory_[address];
    attribute_ = memory_[address + 1];
    snow_ = false;
    return;
  }
  const auto address = static_cast<std::size_t>((crtc_.vma() & 0x3FFF) << 1) & (memory_.size() - 1);
  if (snow_ && snows_ && text_80() && (character_start_ & 8) != 0) {
    character_ = snow_character_;
    attribute_ = snow_attribute_;
  } else {
    character_ = memory_[address];
    attribute_ = memory_[address + 1];
  }
  snow_ = false;
}

// Draws the character on the beam as far as `dot`.
void Cga::draw_to(int dot) {
  const int from = drawn_;
  drawn_ = std::max(drawn_, dot);
  std::uint8_t* line = monitor_.beam();
  if (dot <= from || line == nullptr) {
    return;
  }
  if (!crtc_.disptmg()) {
    // The pulses blank the beam.
    const std::uint8_t color = monitor_.blanked() ? std::uint8_t{0} : overscan_;
    std::fill(line + from, line + dot, color);
  } else if (text_80() || !graphics()) {
    draw_text(from, dot, line);
  } else {
    draw_graphics(from, dot, line);
  }
}

void Cga::draw_text(int from, int to, std::uint8_t* line) const {
  if (!enabled()) {
    std::fill(line + from, line + to, std::uint8_t{0});
    return;
  }
  const bool blinking = (mode_ & 0x20) != 0;
  const auto foreground = static_cast<std::uint8_t>(attribute_ & 15);
  const auto background = static_cast<std::uint8_t>(attribute_ >> 4 & (blinking ? 7 : 15));
  std::uint8_t row = font_[static_cast<std::size_t>(character_ * 8 + (crtc_.ra() & 7))];
  const bool cursor = crtc_.cudisp();
  if (blinking && (attribute_ & 0x80) != 0 && !cursor && (blink_ / kTextBlinkFields & 1) != 0) {
    row = 0;
  }
  if (cursor && (blink_ / kCursorBlinkFields & 1) == 0) {
    row = 0xFF;
  }
  const int shift = character_width_ == 16 ? 1 : 0;
  for (int x = from; x < to; ++x) {
    line[x] = (row >> (7 - (x >> shift)) & 1) != 0 ? foreground : background;
  }
}

void Cga::draw_graphics(int from, int to, std::uint8_t* line) const {
  const int word = character_ << 8 | attribute_;
  if (high_resolution()) {
    for (int x = from; x < to; ++x) {
      line[x] = enabled() && (word >> (15 - x) & 1) != 0 ? background_ : std::uint8_t{0};
    }
    return;
  }
  for (int x = from; x < to; ++x) {
    line[x] = enabled() ? palette_[static_cast<std::size_t>(word >> (14 - (x & ~1)) & 3)] : background_;
  }
}

// ---- registers ----

void Cga::apply_mode() {
  mode_ = mode_register_;
  update_colors();
}

void Cga::update_colors() {
  background_ = color_register_ & 15;
  overscan_ = high_resolution() && graphics() ? std::uint8_t{0} : background_;
  const int bright = (color_register_ & 0x10) >> 1;
  palette_[0] = background_;
  if ((mode_ & 0x04) != 0) {
    palette_[1] = static_cast<std::uint8_t>(3 | bright);
    palette_[2] = static_cast<std::uint8_t>(4 | bright);
    palette_[3] = static_cast<std::uint8_t>(7 | bright);
  } else {
    const int blue = (color_register_ & 0x20) != 0 ? 1 : 0;
    palette_[1] = static_cast<std::uint8_t>(2 | blue | bright);
    palette_[2] = static_cast<std::uint8_t>(4 | blue | bright);
    palette_[3] = static_cast<std::uint8_t>(6 | blue | bright);
  }
}

std::uint8_t Cga::peek_port(int port) const {
  if (port < 8) {
    return (port & 1) != 0 ? crtc_.reg(crtc_.index()) : std::uint8_t{0xFF};
  }
  if (port == 0x0A) {
    return static_cast<std::uint8_t>(0xF0 | (crtc_vsync_ ? 8 : 0) | (light_pen_level_ ? 0 : 4) |
                                     (light_pen_latched_ ? 2 : 0) | (crtc_.disptmg() ? 0 : 1));
  }
  if (character_memory_ && (port == 0x08 || port == 0x0F)) { // the BIOS puts the mode back after it loads characters
    return port == 0x08 ? mode_register_ : character_register_;
  }
  return 0xFF;
}

std::uint8_t Cga::read_port(int port) {
  if (port < 8 && (port & 1) != 0) {
    return static_cast<std::uint8_t>(crtc_.read_data());
  }
  if (port == 0x0B) {
    light_pen_latched_ = false;
  } else if (port == 0x0C && !light_pen_latched_) {
    light_pen_latched_ = true;
    crtc_.light_pen_strobe();
  }
  return peek_port(port);
}

void Cga::write_port(int port, std::uint8_t value) {
  if (port < 8) {
    if ((port & 1) != 0) {
      crtc_.write_data(value);
    } else {
      crtc_.write_index(value);
    }
    return;
  }
  if (port == 0x08 || port == 0x09) {
    draw_to(static_cast<int>(now_ - character_start_)); // the rest of this character has the new colours
  }
  switch (port) {
  case 0x08: {
    const auto shows_graphics = [](int mode) { return (mode & 3) == 2; };
    const bool changes = shows_graphics(mode_register_) != shows_graphics(value);
    mode_register_ = value;
    if (changes) {
      mode_pending_ = true;
    } else {
      apply_mode();
    }
    break;
  }
  case 0x09:
    color_register_ = value;
    update_colors();
    break;
  case 0x0F:
    character_register_ = character_memory_ ? value : std::uint8_t{0};
    break;
  case 0x0B:
    light_pen_latched_ = false;
    break;
  case 0x0C:
    if (!light_pen_latched_) {
      light_pen_latched_ = true;
      crtc_.light_pen_strobe();
    }
    break;
  default:
    break;
  }
}

void Cga::set_light_pen(bool level) { light_pen_level_ = level; }

// ---- memory ----

std::uint8_t Cga::read_memory(std::uint32_t address, std::int64_t time) {
  run_to(time);
  if (characters_open()) {
    return peek_memory(address);
  }
  const std::uint8_t value = memory_[address & (memory_.size() - 1)];
  if ((time / kDotTicks & 8) == 0) {
    snow_ = true;
    snow_character_ = value;
    snow_attribute_ = value ^ 0xAA;
  }
  return value;
}

void Cga::write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  run_to(time);
  if (characters_open()) {
    font_[address & (font_.size() - 1)] = value;
    return;
  }
  std::uint8_t& cell = memory_[address & (memory_.size() - 1)];
  snow_ = true;
  snow_character_ = cell;
  snow_attribute_ = value;
  cell = value;
}

void Cga::sync_state(emu::StateArchive& archive) {
  archive.section("CGA", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    crtc_.sync_state(archive);
    archive.sync("mode_register", mode_register_);
    archive.sync("mode", mode_);
    archive.sync("color_register", color_register_);
    archive.sync("mode_pending", mode_pending_);
    archive.sync("light_pen_latched", light_pen_latched_);
    archive.sync("light_pen_level", light_pen_level_);
    archive.sync("now", now_);
    archive.sync("character_start", character_start_);
    archive.sync("character_width", character_width_);
    archive.sync("drawn", drawn_);
    archive.sync("character", character_);
    archive.sync("attribute", attribute_);
    archive.sync("snow", snow_);
    archive.sync("snow_character", snow_character_);
    archive.sync("snow_attribute", snow_attribute_);
    archive.sync("vsync_lines", vsync_lines_);
    archive.sync("crtc_hsync", crtc_hsync_);
    archive.sync("crtc_vsync", crtc_vsync_);
    archive.sync("blink", blink_);
    monitor_.sync_state(archive);
    if (character_memory_) {
      archive.sync_array("characters", std::span(font_));
      archive.sync("character_register", character_register_);
    }
  });
  if (archive.is_reading()) {
    update_colors();
  }
}

} // namespace vitrine::cores::ibmpc
