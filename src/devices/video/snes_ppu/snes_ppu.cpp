// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/ppu/{ppu,main,io}.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/snes_ppu/snes_ppu.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kVersion1 = 1;
constexpr std::uint8_t kVersion2 = 3;
constexpr int kLastLine = 240; // beyond this neither chip does anything
constexpr unsigned kDotBits = 15;
constexpr std::uint16_t kColorMask = 0x7FFF;

constexpr bool bit(unsigned value, unsigned number) { return (value >> number & 1U) != 0; }
constexpr std::uint8_t low(unsigned value) { return static_cast<std::uint8_t>(value); }
constexpr std::uint8_t high(unsigned value) { return static_cast<std::uint8_t>(value >> 8); }
constexpr std::uint16_t word(unsigned value) { return static_cast<std::uint16_t>(value); }

// The brightness is nearly nothing at 0, and then a sixteenth more each.
constexpr std::array<std::array<std::uint8_t, 32>, 16> make_levels() {
  constexpr int kMost = 64 * 31;
  std::array<std::array<std::uint8_t, 32>, 16> levels{};
  for (std::size_t brightness = 0; brightness < levels.size(); ++brightness) {
    const int quarters = brightness == 0 ? 1 : static_cast<int>(brightness + 1) * 4; // of a sixteenth
    for (std::size_t value = 0; value < levels[brightness].size(); ++value) {
      levels[brightness][value] =
          static_cast<std::uint8_t>((static_cast<int>(value) * quarters * 255 + kMost / 2) / kMost);
    }
  }
  return levels;
}
constexpr auto kLevels = make_levels();

std::uint32_t screen_color(std::uint32_t dot) {
  const auto& levels = kLevels[dot >> kDotBits & 15];
  return 0xFF000000U | std::uint32_t{levels[dot & 31]} << 16 | std::uint32_t{levels[dot >> 5 & 31]} << 8 |
         levels[dot >> 10 & 31];
}

} // namespace

SnesPpu::SnesPpu(bool pal) : pal_(pal), beam_(pal), dots_(std::size_t{2} * kRows * kDots) { power_on(); }

// The memories have something in them at first that isn't the same in every console; ours always has the same.
void SnesPpu::power_on() {
  constexpr unsigned kStripe = 0x0010;
  for (std::size_t at = 0; at < memory_.size(); ++at) {
    memory_[at] = (at & kStripe) != 0 ? 0xFFFF : 0x0000;
  }
  colors_ = {};
  objects_ = {};
  layers_ = {};
  windows_ = {};
  window_left_ = window_right_ = {};
  color_mask_ = {};
  object_size_ = object_gap_ = 0;
  object_characters_ = 0;
  object_interlaced_ = false;
  object_on_ = {};
  direct_colors_ = add_sub_ = halved_ = subtracted_ = false;
  added_ = {};
  fixed_ = {};
  pseudo_half_dots_ = false;
  mosaic_size_ = 1;
  mosaic_line_ = 0;
  std::ranges::fill(dots_, 0U);
  wide_ = {};
  reset();
}

void SnesPpu::reset() {
  beam_.reset();
  brightness_ = 0;
  blank_ = true;
  mode_ = 0;
  third_first_ = false;
  video_address_ = video_latch_ = 0;
  video_step_ = 1;
  video_mapping_ = 0;
  video_step_high_ = true;
  color_address_ = color_latch_ = color_shown_ = 0;
  color_second_ = false;
  object_base_ = object_address_ = 0;
  object_rotation_ = false;
  object_latch_ = object_shown_ = first_object_ = line_first_object_ = 0;
  too_many_objects_ = too_many_tiles_ = false;
  object_lines_ = {};
  object_line_ = 0;
  object_dots_ = {};
  scroll_latch1_ = scroll_latch2_ = turned_latch_ = 0;
  turned_across_ = turned_down_ = 0;
  turned_a_ = turned_b_ = turned_c_ = turned_d_ = turned_x_ = turned_y_ = 0;
  turned_mirrored_ = turned_upside_down_ = false;
  turned_outside_ = 0;
  interlace_ = overscan_ = extra_layer_ = false;
  shown_interlaced_ = shown_overscan_ = false;
  held_dot_ = held_line_ = 0;
  held_ = held_dot_second_ = held_line_second_ = false;
  bus1_ = bus2_ = 0xFF;
  set_mode();
  begin_line();
}

// ---- the line's course ----

void SnesPpu::run(int clocks) {
  prepare();
  for (; clocks > 0; clocks -= 2) {
    if (const int idle = idle_clocks(clocks); idle > 0) {
      beam_.skip(idle);
      clocks -= idle;
      if (clocks <= 0) {
        return;
      }
    }
    if (const int together = clocks_together(clocks); together > 0) {
      run_together(together);
      beam_.skip(together);
      clocks -= together - 2;
      continue;
    }
    if (beam_.line() <= kLastLine) {
      cycle();
    }
    if (beam_.tick()) {
      begin_line();
    }
  }
}

// The registers stay as they are during a run.
void SnesPpu::prepare() {
  used_layers_ = 0;
  for (std::size_t layer = 0; layer < kLayers; ++layer) {
    if (layers_[layer].depth != Depth::None) {
      used_layers_ = layer + 1;
    }
  }
  for (std::size_t layer = used_layers_; layer < kLayers; ++layer) {
    layers_[layer].out = {};
  }
  uses_windows_ = false;
  for (std::size_t layer = 0; layer <= kObjectLayer; ++layer) {
    uses_windows_ = uses_windows_ || windows_[layer].hides[kMain] || windows_[layer].hides[kSub];
  }
}

// Outside the picture nothing happens until the line's end, and behind its dots only the objects are fetched.
int SnesPpu::idle_clocks(int most) const {
  const int clock = beam_.clock();
  int until = clock;
  if (beam_.line() > kLastLine || (clock >= kFirstFetch && fetch_clock_ < clock)) {
    until = clock + beam_.clocks_left() - 2;
  } else if (clock >= kFirstFetch) {
    until = std::min(fetch_clock_, clock + beam_.clocks_left() - 2);
  }
  return std::min(until - clock, most);
}

void SnesPpu::begin_line() {
  const int line = beam_.line();
  if (line == SnesBeam::kInterlaceLine) {
    beam_.set_interlaced(shown_interlaced_);
  }
  if (line > kLastLine) {
    return;
  }
  if (line == 0) {
    shown_interlaced_ = interlace_;
    shown_overscan_ = overscan_;
    too_many_objects_ = too_many_tiles_ = false;
  }
  step_mosaic();
  for (Layer& layer : layers_) {
    layer.mosaic_left = mosaic_size_;
    layer.mosaic_dot = 0;
    layer.at = 0;
    layer.dot = static_cast<std::uint8_t>((layer.across & 7) << (half_dots() ? 1 : 0));
    layer.offset_across = layer.offset_down = 0;
  }
  begin_object_line();
  window_begun_ = window_ended_ = {};

  // The first half dot of a line has nothing under it.
  dot_color_[kMain] = dot_color_[kSub] = color(0);
  dot_on_ = {};
  sub_empty_ = true;
  dot_adds_sub_ = dot_halved_ = false;
}

void SnesPpu::cycle() {
  constexpr int kLastDot = 1078;
  const int clock = beam_.clock();
  if (clock >= kFirstFetch) {
    if (clock == fetch_clock_) {
      fetch_objects();
    }
    return;
  }
  const bool on_dot = (clock & 3) == 0;
  if ((clock & 7) == 0 && clock <= kLastFind) {
    find_object(static_cast<unsigned>(clock >> 3));
  }
  if (beam_.line() == 0) {
    return;
  }
  if (on_dot && clock <= kLastLayerFetch) {
    fetch_layers(clock >> 2 & 7, clock);
  }
  if (clock < kFirstDot || clock > kLastDot) {
    return;
  }
  if (clock == kFirstDot) {
    begin_dots();
  }
  if (!on_dot || half_dots()) {
    run_dot(on_dot, (clock - kFirstDot) >> 2);
  }
}

// What the eight fetches of a character's time are for, by the mode.
void SnesPpu::fetch_layers(int step, int clock) {
  enum class Fetch : std::uint8_t { Name, Characters, Second, Offset };
  struct Slot {
    Fetch fetch;
    std::uint8_t layer; // or the offsets' row
    std::uint8_t plane;
  };
  constexpr Fetch kName = Fetch::Name;
  constexpr Fetch kDots8 = Fetch::Characters;
  constexpr Fetch kNext8 = Fetch::Second; // of a character of sixteen half dots
  constexpr Fetch kOffset = Fetch::Offset;
  static constexpr std::array<std::array<Slot, 8>, 7> kSlots = {{
      {{{kName, 3, 0},
        {kName, 2, 0},
        {kName, 1, 0},
        {kName, 0, 0},
        {kDots8, 3, 0},
        {kDots8, 2, 0},
        {kDots8, 1, 0},
        {kDots8, 0, 0}}},
      {{{kName, 2, 0},
        {kName, 1, 0},
        {kName, 0, 0},
        {kDots8, 2, 0},
        {kDots8, 1, 0},
        {kDots8, 1, 1},
        {kDots8, 0, 0},
        {kDots8, 0, 1}}},
      {{{kName, 1, 0},
        {kName, 0, 0},
        {kOffset, 0, 0},
        {kOffset, 8, 0},
        {kDots8, 1, 0},
        {kDots8, 1, 1},
        {kDots8, 0, 0},
        {kDots8, 0, 1}}},
      {{{kName, 1, 0},
        {kName, 0, 0},
        {kDots8, 1, 0},
        {kDots8, 1, 1},
        {kDots8, 0, 0},
        {kDots8, 0, 1},
        {kDots8, 0, 2},
        {kDots8, 0, 3}}},
      {{{kName, 1, 0},
        {kName, 0, 0},
        {kOffset, 0, 0},
        {kDots8, 1, 0},
        {kDots8, 0, 0},
        {kDots8, 0, 1},
        {kDots8, 0, 2},
        {kDots8, 0, 3}}},
      {{{kName, 1, 0},
        {kName, 0, 0},
        {kDots8, 1, 0},
        {kNext8, 1, 0},
        {kDots8, 0, 0},
        {kDots8, 0, 1},
        {kNext8, 0, 0},
        {kNext8, 0, 1}}},
      {{{kName, 1, 0},
        {kName, 0, 0},
        {kOffset, 0, 0},
        {kOffset, 8, 0},
        {kDots8, 0, 0},
        {kDots8, 0, 1},
        {kNext8, 0, 0},
        {kNext8, 0, 1}}},
  }};
  constexpr std::uint8_t kTurnedMode = 7;
  if (mode_ == kTurnedMode) {
    return; // reads as it draws
  }
  const Slot& slot = kSlots[mode_][static_cast<std::size_t>(step)];
  switch (slot.fetch) {
  case Fetch::Name:
    fetch_name(slot.layer, clock);
    break;
  case Fetch::Offset:
    fetch_offset(slot.layer, clock);
    break;
  case Fetch::Characters:
  case Fetch::Second:
    fetch_characters(slot.layer, slot.plane, clock, slot.fetch == Fetch::Second);
    break;
  }
}

// ---- the picture ----

SnesPpu::Picture SnesPpu::picture() {
  const int rows = shown_overscan_ ? kRows : kShortRows;
  const int fields = shown_interlaced_ ? 2 : 1;
  const int height = rows * fields;
  const bool wide = std::ranges::any_of(wide_, [](std::uint8_t row) { return row != 0; });
  const int width = wide ? kDots : kDots / 2;
  pixels_.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  for (int y = 0; y < height; ++y) {
    const std::uint32_t* const from = dots_.data() + static_cast<std::ptrdiff_t>(y / fields * 2 + y % fields) * kDots;
    std::uint32_t* const to = pixels_.data() + static_cast<std::ptrdiff_t>(y) * width;
    for (int x = 0; x < width; ++x) {
      to[x] = screen_color(from[wide ? x : x * 2]);
    }
  }
  return {pixels_.data(), width, height, fields == 2};
}

// ---- the registers ----

void SnesPpu::latch_place() {
  held_dot_ = static_cast<std::uint16_t>(beam_.dot());
  held_line_ = static_cast<std::uint16_t>(beam_.line());
  held_ = true;
}

std::uint16_t SnesPpu::video_address() const {
  const unsigned address = video_address_;
  switch (video_mapping_) {
  case 1:
    return word((address & 0xFF00) | (address & 0x1F) << 3 | (address >> 5 & 7));
  case 2:
    return word((address & 0xFE00) | (address & 0x3F) << 3 | (address >> 6 & 7));
  case 3:
    return word((address & 0xFC00) | (address & 0x7F) << 3 | (address >> 7 & 7));
  default:
    return word(address);
  }
}
std::uint16_t SnesPpu::read_video() const {
  return drawing() ? std::uint16_t{0} : memory_[video_address() % kVideoWords];
}
void SnesPpu::write_video(bool upper, std::uint8_t value) {
  if (drawing()) {
    return;
  }
  std::uint16_t& at = memory_[video_address() % kVideoWords];
  at = upper ? word((at & 0x00FFU) | unsigned{value} << 8) : word((at & 0xFF00U) | value);
}

// While the picture is drawn, the memories are where that needs them, whatever is asked for.
bool SnesPpu::showing_colors() const {
  constexpr int kFirst = 88;
  constexpr int kEnd = 1096;
  return drawing() && beam_.line() > 0 && beam_.clock() >= kFirst && beam_.clock() < kEnd;
}
std::size_t SnesPpu::object_address(unsigned address) const {
  constexpr unsigned kUpperPart = 0x200;
  constexpr unsigned kUpperMask = 0x1F;
  if ((address & kUpperPart) != 0) {
    return kUpperPart | (drawing() ? object_shown_ >> 2U : address & kUpperMask);
  }
  return drawing() ? unsigned{object_shown_} << 2 | (address & 1) : address & (kUpperPart - 1);
}
void SnesPpu::write_object(std::uint8_t value) {
  constexpr unsigned kAddressMask = 0x3FF;
  const unsigned address = object_address_;
  object_address_ = word((address + 1) & kAddressMask);
  if (!bit(address, 0)) {
    object_latch_ = value;
  }
  if (bit(address, 9)) {
    objects_[object_address(address)] = value;
  } else if (bit(address, 0)) {
    objects_[object_address(address & ~1U)] = object_latch_;
    objects_[object_address(address)] = value;
  }
  set_first_object();
}

std::uint32_t SnesPpu::product() const {
  return static_cast<std::uint32_t>(static_cast<std::int16_t>(turned_a_) * static_cast<std::int8_t>(high(turned_b_)));
}

std::uint8_t SnesPpu::read(unsigned number, std::uint8_t open, bool latched) {
  constexpr unsigned kFirstProduct = 0x34;
  const auto put = [](std::uint8_t& bus, unsigned mask, unsigned value) {
    bus = static_cast<std::uint8_t>((bus & ~mask) | (value & mask));
    return bus;
  };
  switch (number) {
  case 0x04:
  case 0x05:
  case 0x06:
  case 0x08:
  case 0x09:
  case 0x0A:
  case 0x14:
  case 0x15:
  case 0x16:
  case 0x18:
  case 0x19:
  case 0x1A:
  case 0x24:
  case 0x25:
  case 0x26:
  case 0x28:
  case 0x29:
  case 0x2A:
    return bus1_;
  case 0x34:
  case 0x35:
  case 0x36:
    bus1_ = static_cast<std::uint8_t>(product() >> (number - kFirstProduct) * 8);
    return bus1_;
  case 0x37:
    if (latched) {
      latch_place();
    }
    return open;
  case 0x38:
    bus1_ = objects_[object_address(object_address_)];
    object_address_ = word((object_address_ + 1U) & 0x3FF);
    set_first_object();
    return bus1_;
  case 0x39:
  case 0x3A: {
    const bool upper = number == 0x3A;
    bus1_ = upper ? high(video_latch_) : low(video_latch_);
    if (video_step_high_ == upper) {
      video_latch_ = read_video();
      video_address_ = word(unsigned{video_address_} + video_step_);
    }
    return bus1_;
  }
  case 0x3B: {
    const std::uint16_t value = colors_[showing_colors() ? color_shown_ : color_address_];
    color_second_ = !color_second_;
    if (color_second_) {
      return put(bus2_, 0xFF, low(value));
    }
    ++color_address_;
    return put(bus2_, 0x7F, high(value));
  }
  case 0x3C:
    held_dot_second_ = !held_dot_second_;
    return held_dot_second_ ? put(bus2_, 0xFF, low(held_dot_)) : put(bus2_, 0x01, high(held_dot_));
  case 0x3D:
    held_line_second_ = !held_line_second_;
    return held_line_second_ ? put(bus2_, 0xFF, low(held_line_)) : put(bus2_, 0x01, high(held_line_));
  case 0x3E:
    return put(bus1_, 0xEF, kVersion1 | (too_many_objects_ ? 0x40U : 0U) | (too_many_tiles_ ? 0x80U : 0U));
  case 0x3F: {
    held_dot_second_ = held_line_second_ = false;
    const bool held = !latched || held_;
    if (latched) {
      held_ = false;
    }
    return put(bus2_, 0xDF, kVersion2 | (pal_ ? 0x10U : 0U) | (held ? 0x40U : 0U) | (beam_.field() ? 0x80U : 0U));
  }
  default:
    return open;
  }
}

void SnesPpu::write_across(std::size_t layer, std::uint8_t value) {
  layers_[layer].across = word(unsigned{value} << 8 | (scroll_latch1_ & ~7U) | (scroll_latch2_ & 7U));
  scroll_latch1_ = scroll_latch2_ = value;
}
void SnesPpu::write_down(std::size_t layer, std::uint8_t value) {
  layers_[layer].down = word(unsigned{value} << 8 | scroll_latch1_);
  scroll_latch1_ = value;
}
void SnesPpu::write_turned(std::uint16_t& value, std::uint8_t byte) {
  value = word(unsigned{byte} << 8 | turned_latch_);
  turned_latch_ = byte;
}
void SnesPpu::set_window_select(std::size_t first, std::uint8_t value) {
  for (Window* const window : {&windows_[first], &windows_[first + 1]}) {
    window->inverted = {bit(value, 0), bit(value, 2)};
    window->enabled = {bit(value, 1), bit(value, 3)};
    value >>= 4;
  }
}

void SnesPpu::write(unsigned number, std::uint8_t value) {
  switch (number) {
  case 0x00:
    if (blank_ && beam_.line() == end_line()) {
      reset_object_address();
    }
    brightness_ = value & 0x0F;
    blank_ = bit(value, 7);
    break;
  case 0x01:
    object_characters_ = word((value & 7U) << 13);
    object_gap_ = value >> 3 & 3;
    object_size_ = value >> 5;
    break;
  case 0x02:
    object_base_ = word((object_base_ & 0x200U) | unsigned{value} << 1);
    reset_object_address();
    break;
  case 0x03:
    object_base_ = word((object_base_ & 0x1FFU) | (value & 1U) << 9);
    object_rotation_ = bit(value, 7);
    reset_object_address();
    break;
  case 0x04:
    write_object(value);
    break;
  case 0x05:
    mode_ = value & 7;
    third_first_ = bit(value, 3);
    for (unsigned layer = 0; layer < kLayers; ++layer) {
      layers_[layer].large = bit(value, 4 + layer);
    }
    set_mode();
    break;
  case 0x06: {
    const bool before = any_mosaic();
    for (unsigned layer = 0; layer < kLayers; ++layer) {
      layers_[layer].mosaic = bit(value, layer);
    }
    mosaic_size_ = static_cast<std::uint8_t>((value >> 4) + 1);
    if (!before && any_mosaic()) {
      mosaic_line_ = static_cast<std::uint8_t>(mosaic_size_ + 1);
    }
    break;
  }
  case 0x07:
  case 0x08:
  case 0x09:
  case 0x0A: {
    Layer& layer = layers_[number - 0x07];
    layer.size = value & 3;
    layer.map = word((value & 0xFCU) << 8);
    break;
  }
  case 0x0B:
  case 0x0C: {
    const std::size_t first = std::size_t{number - 0x0B} * 2;
    layers_[first].characters = word((value & 0x0FU) << 12);
    layers_[first + 1].characters = word((value & 0xF0U) << 8);
    break;
  }
  case 0x0D:
    write_turned(turned_across_, value);
    write_across(0, value);
    break;
  case 0x0E:
    write_turned(turned_down_, value);
    write_down(0, value);
    break;
  case 0x0F:
  case 0x11:
  case 0x13:
    write_across((number - 0x0D) / 2, value);
    break;
  case 0x10:
  case 0x12:
  case 0x14:
    write_down((number - 0x0E) / 2, value);
    break;
  case 0x15: {
    constexpr std::array<std::uint8_t, 4> kSteps = {1, 32, 128, 128};
    video_step_ = kSteps[value & 3];
    video_mapping_ = value >> 2 & 3;
    video_step_high_ = bit(value, 7);
    break;
  }
  case 0x16:
    video_address_ = word((video_address_ & 0xFF00U) | value);
    video_latch_ = read_video();
    break;
  case 0x17:
    video_address_ = word((video_address_ & 0x00FFU) | unsigned{value} << 8);
    video_latch_ = read_video();
    break;
  case 0x18:
  case 0x19: {
    const bool upper = number == 0x19;
    write_video(upper, value);
    if (video_step_high_ == upper) {
      video_address_ = word(unsigned{video_address_} + video_step_);
    }
    break;
  }
  case 0x1A:
    turned_mirrored_ = bit(value, 0);
    turned_upside_down_ = bit(value, 1);
    turned_outside_ = value >> 6;
    break;
  case 0x1B:
    write_turned(turned_a_, value);
    break;
  case 0x1C:
    write_turned(turned_b_, value);
    break;
  case 0x1D:
    write_turned(turned_c_, value);
    break;
  case 0x1E:
    write_turned(turned_d_, value);
    break;
  case 0x1F:
    write_turned(turned_x_, value);
    break;
  case 0x20:
    write_turned(turned_y_, value);
    break;
  case 0x21:
    color_address_ = value;
    color_second_ = false;
    break;
  case 0x22:
    color_second_ = !color_second_;
    if (color_second_) {
      color_latch_ = value;
    } else {
      colors_[showing_colors() ? color_shown_ : color_address_] = word((value & 0x7FU) << 8 | color_latch_);
      ++color_address_;
    }
    break;
  case 0x23:
  case 0x24:
  case 0x25:
    set_window_select(std::size_t{number - 0x23} * 2, value);
    break;
  case 0x26:
  case 0x28:
    window_left_[(number - 0x26) / 2] = value;
    break;
  case 0x27:
  case 0x29:
    window_right_[(number - 0x27) / 2] = value;
    break;
  case 0x2A:
    for (std::size_t layer = 0; layer < kLayers; ++layer) {
      windows_[layer].logic = value >> layer * 2 & 3;
    }
    break;
  case 0x2B:
    windows_[kObjectLayer].logic = value & 3;
    windows_[kColorWindow].logic = value >> 2 & 3;
    break;
  case 0x2C:
  case 0x2D: {
    const Screen screen = number == 0x2C ? kMain : kSub;
    for (unsigned layer = 0; layer < kLayers; ++layer) {
      layers_[layer].shown[screen] = bit(value, layer);
    }
    object_on_[screen] = bit(value, 4);
    break;
  }
  case 0x2E:
  case 0x2F:
    for (unsigned layer = 0; layer <= kObjectLayer; ++layer) {
      windows_[layer].hides[number == 0x2E ? kMain : kSub] = bit(value, layer);
    }
    break;
  case 0x30:
    direct_colors_ = bit(value, 0);
    add_sub_ = bit(value, 1);
    color_mask_[kSub] = value >> 4 & 3;
    color_mask_[kMain] = value >> 6;
    break;
  case 0x31:
    for (unsigned layer = 0; layer < added_.size(); ++layer) {
      added_[layer] = bit(value, layer);
    }
    halved_ = bit(value, 6);
    subtracted_ = bit(value, 7);
    break;
  case 0x32:
    for (unsigned part = 0; part < fixed_.size(); ++part) {
      if (bit(value, 5 + part)) {
        fixed_[part] = value & 0x1F;
      }
    }
    break;
  case 0x33:
    interlace_ = bit(value, 0);
    object_interlaced_ = bit(value, 1);
    overscan_ = bit(value, 2);
    pseudo_half_dots_ = bit(value, 3);
    extra_layer_ = bit(value, 6);
    set_mode();
    break;
  default:
    break;
  }
}

// What the mode makes of the layers: how many bits a dot has, and who comes before whom.
void SnesPpu::set_mode() {
  struct Order {
    std::array<Depth, kLayers> depths;
    std::array<std::array<std::uint8_t, 2>, kLayers> layers;
    std::array<std::uint8_t, 4> objects;
  };
  constexpr Depth k2 = Depth::Two;
  constexpr Depth k4 = Depth::Four;
  constexpr Depth k8 = Depth::Eight;
  constexpr Depth kTurned = Depth::Turned;
  constexpr Depth kNone = Depth::None;
  constexpr std::size_t kThirdFirst = 8; // mode 1, with the third layer before all
  constexpr std::size_t kTwoTurned = 9;  // mode 7 with two layers
  constexpr std::array<std::array<std::uint8_t, 2>, kLayers> kUsual = {{{3, 7}, {1, 5}, {0, 0}, {0, 0}}};
  static constexpr std::array<Order, 10> kOrders = {{
      {{k2, k2, k2, k2}, {{{8, 11}, {7, 10}, {2, 5}, {1, 4}}}, {3, 6, 9, 12}},
      {{k4, k4, k2, kNone}, {{{6, 9}, {5, 8}, {1, 3}, {0, 0}}}, {2, 4, 7, 10}},
      {{k4, k4, kNone, kNone}, kUsual, {2, 4, 6, 8}},
      {{k8, k4, kNone, kNone}, kUsual, {2, 4, 6, 8}},
      {{k8, k2, kNone, kNone}, kUsual, {2, 4, 6, 8}},
      {{k4, k2, kNone, kNone}, kUsual, {2, 4, 6, 8}},
      {{k4, kNone, kNone, kNone}, {{{2, 5}, {0, 0}, {0, 0}, {0, 0}}}, {1, 3, 4, 6}},
      {{kTurned, kNone, kNone, kNone}, {{{2, 2}, {0, 0}, {0, 0}, {0, 0}}}, {1, 3, 4, 5}},
      {{k4, k4, k2, kNone}, {{{5, 8}, {4, 7}, {1, 10}, {0, 0}}}, {2, 3, 6, 9}},
      {{kTurned, kTurned, kNone, kNone}, {{{3, 3}, {1, 5}, {0, 0}, {0, 0}}}, {2, 4, 6, 7}},
  }};
  std::size_t index = mode_;
  if (mode_ == 1 && third_first_) {
    index = kThirdFirst;
  } else if (mode_ == 7 && extra_layer_) {
    index = kTwoTurned;
  }
  const Order& order = kOrders[index];
  for (std::size_t layer = 0; layer < kLayers; ++layer) {
    layers_[layer].depth = order.depths[layer];
    layers_[layer].priorities = order.layers[layer];
  }
  object_priorities_ = order.objects;
}

// ---- a state ----

void SnesPpu::sync_state(emu::StateArchive& archive) {
  const auto pixel = [&archive](Pixel& value) {
    archive.sync("priority", value.priority);
    archive.sync("color", value.color);
    archive.sync("group", value.group);
  };
  archive.section("snes_ppu", 1, [&] {
    beam_.sync_state(archive);
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("colors", std::span(colors_));
    archive.sync_array("objects", std::span(objects_));
    for (Layer& layer : layers_) {
      archive.sync("size", layer.size);
      archive.sync("map", layer.map);
      archive.sync("characters", layer.characters);
      archive.sync("large", layer.large);
      archive.sync_array("shown", std::span(layer.shown));
      archive.sync("across", layer.across);
      archive.sync("down", layer.down);
      archive.sync("mosaic", layer.mosaic);
      archive.sync("mosaic_left", layer.mosaic_left);
      archive.sync("mosaic_dot", layer.mosaic_dot);
      pixel(layer.mosaic_pixel);
      archive.sync("offset_across", layer.offset_across);
      archive.sync("offset_down", layer.offset_down);
      archive.sync("at", layer.at);
      archive.sync("dot", layer.dot);
      for (Tile& tile : layer.tiles) {
        archive.sync("address", tile.address);
        archive.sync("color", tile.color);
        archive.sync("group", tile.group);
        archive.sync("priority", tile.priority);
        archive.sync("mirrored", tile.mirrored);
        archive.sync("dots", tile.dots);
      }
      for (Pixel& out : layer.out) {
        pixel(out);
      }
    }
    for (ObjectLine& line : object_lines_) {
      archive.sync("objects", line.objects);
      archive.sync("tiles", line.tiles);
      archive.sync_array("found", std::span(line.found));
      for (ObjectTile& tile : line.fetched) {
        archive.sync("x", tile.x);
        archive.sync("priority", tile.priority);
        archive.sync("color", tile.color);
        archive.sync("mirrored", tile.mirrored);
        archive.sync("data", tile.data);
      }
    }
    archive.sync("brightness", brightness_);
    archive.sync("blank", blank_);
    archive.sync("mode", mode_);
    archive.sync("third_first", third_first_);
    archive.sync("mosaic_size", mosaic_size_);
    archive.sync("mosaic_line", mosaic_line_);
    archive.sync("video_address", video_address_);
    archive.sync("video_step", video_step_);
    archive.sync("video_mapping", video_mapping_);
    archive.sync("video_step_high", video_step_high_);
    archive.sync("video_latch", video_latch_);
    archive.sync("color_address", color_address_);
    archive.sync("color_second", color_second_);
    archive.sync("color_latch", color_latch_);
    archive.sync("color_shown", color_shown_);
    archive.sync("object_base", object_base_);
    archive.sync("object_address", object_address_);
    archive.sync("object_rotation", object_rotation_);
    archive.sync("object_latch", object_latch_);
    archive.sync("object_shown", object_shown_);
    archive.sync("object_size", object_size_);
    archive.sync("object_gap", object_gap_);
    archive.sync("object_characters", object_characters_);
    archive.sync("object_interlaced", object_interlaced_);
    archive.sync_array("object_on", std::span(object_on_));
    archive.sync("first_object", first_object_);
    archive.sync("too_many_objects", too_many_objects_);
    archive.sync("too_many_tiles", too_many_tiles_);
    archive.sync("line_first_object", line_first_object_);
    archive.sync("object_line", object_line_);
    archive.sync("fetch_object", fetch_object_);
    archive.sync("fetch_column", fetch_column_);
    archive.sync("fetch_second", fetch_second_);
    archive.sync("fetch_clock", fetch_clock_);
    archive.sync("scroll_latch1", scroll_latch1_);
    archive.sync("scroll_latch2", scroll_latch2_);
    archive.sync("turned_latch", turned_latch_);
    archive.sync("turned_across", turned_across_);
    archive.sync("turned_down", turned_down_);
    archive.sync("turned_a", turned_a_);
    archive.sync("turned_b", turned_b_);
    archive.sync("turned_c", turned_c_);
    archive.sync("turned_d", turned_d_);
    archive.sync("turned_x", turned_x_);
    archive.sync("turned_y", turned_y_);
    archive.sync("turned_mirrored", turned_mirrored_);
    archive.sync("turned_upside_down", turned_upside_down_);
    archive.sync("turned_outside", turned_outside_);
    for (Window& window : windows_) {
      archive.sync_array("enabled", std::span(window.enabled));
      archive.sync_array("inverted", std::span(window.inverted));
      archive.sync("logic", window.logic);
      archive.sync_array("hides", std::span(window.hides));
    }
    archive.sync_array("window_left", std::span(window_left_));
    archive.sync_array("window_right", std::span(window_right_));
    archive.sync_array("window_begun", std::span(window_begun_));
    archive.sync_array("window_ended", std::span(window_ended_));
    archive.sync_array("color_mask", std::span(color_mask_));
    archive.sync("direct_colors", direct_colors_);
    archive.sync("add_sub", add_sub_);
    archive.sync_array("added", std::span(added_));
    archive.sync("halved", halved_);
    archive.sync("subtracted", subtracted_);
    archive.sync_array("fixed", std::span(fixed_));
    archive.sync_array("dot_color", std::span(dot_color_));
    archive.sync_array("dot_on", std::span(dot_on_));
    archive.sync("sub_empty", sub_empty_);
    archive.sync("dot_adds_sub", dot_adds_sub_);
    archive.sync("dot_halved", dot_halved_);
    archive.sync("interlace", interlace_);
    archive.sync("overscan", overscan_);
    archive.sync("pseudo_half_dots", pseudo_half_dots_);
    archive.sync("extra_layer", extra_layer_);
    archive.sync("shown_interlaced", shown_interlaced_);
    archive.sync("shown_overscan", shown_overscan_);
    archive.sync("held_dot", held_dot_);
    archive.sync("held_line", held_line_);
    archive.sync("held", held_);
    archive.sync("held_dot_second", held_dot_second_);
    archive.sync("held_line_second", held_line_second_);
    archive.sync("bus1", bus1_);
    archive.sync("bus2", bus2_);
    archive.sync_array("wide", std::span(wide_));
    archive.sync_array("dots", std::span(dots_));
  });
  if (!archive.is_reading()) {
    return;
  }
  mode_ &= 7;
  object_size_ &= 7;
  object_shown_ &= 0x7F;
  object_line_ &= 1;
  for (Layer& layer : layers_) {
    layer.at = std::min(layer.at, static_cast<std::uint8_t>(layer.tiles.size() - 1));
  }
  for (ObjectLine& line : object_lines_) {
    line.objects = std::clamp(line.objects, 0, kMostObjects + 1);
    line.tiles = std::clamp(line.tiles, 0, kMostObjects * 8);
    for (std::uint8_t& found : line.found) {
      found &= 0x7F;
    }
  }
  fetch_object_ = std::clamp(fetch_object_, -1, kMostObjects - 1);
  for (std::uint16_t& entry : colors_) {
    entry &= kColorMask;
  }
  set_mode();
  draw_objects();
}

} // namespace vitrine::devices
