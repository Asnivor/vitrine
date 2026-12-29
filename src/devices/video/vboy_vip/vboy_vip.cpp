// SPDX-License-Identifier: GPL-3.0-or-later AND GPL-2.0-or-later
// Copyright (C) Mednafen Team
// Derived from: beetle-vb-libretro @ 3d8052cfee mednafen/vb/vip.c (how long the drawing takes, when the pending
// interrupts come)
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/video/vboy_vip/vboy_vip.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::devices {
namespace {

// ---- time, in clocks of 20 MHz ----
constexpr int kEyeClocks = 100'000;                          // 5 ms
constexpr std::array<int, 2> kEyeStarts = {60'000, 260'000}; // 3 and 13 ms
constexpr int kClockFalls = 200'000;
constexpr int kEmptyRow = 2'000; // of eight lines
constexpr int kDrawnRow = 4'480;
constexpr int kRowSignal = 1'120; // 56 microseconds

// ---- memory, in halfwords ----
constexpr std::size_t kCharacterBlock = 0x3000;  // the first of four
constexpr std::size_t kCharacterStride = 0x4000; // from one to the next
constexpr std::size_t kWorldMemory = 0x10000;
constexpr std::size_t kWorldAttributes = 0x1EC00;
constexpr std::size_t kColumnTables = 0x1EE00;
constexpr std::size_t kObjects = 0x1F000;
constexpr int kFirstColumn = 175; // of a table's 256, for the leftmost columns: the middle 96 are used

// ---- interrupts ----
constexpr unsigned kMirrorsUnsteady = 0x0001;
constexpr unsigned kLeftShown = 0x0002;
constexpr unsigned kRightShown = 0x0004;
constexpr unsigned kGameFrame = 0x0008;
constexpr unsigned kFrameStarts = 0x0010;
constexpr unsigned kRowReached = 0x2000;
constexpr unsigned kDrawn = 0x4000;
constexpr unsigned kTooSlow = 0x8000;
constexpr unsigned kInterrupts = 0xE01F;

// ---- the display's control ----
constexpr unsigned kResets = 0x0001; // in the drawing's as well
constexpr unsigned kShows = 0x0002;
constexpr unsigned kSteady = 0x0040;
constexpr unsigned kFrameClock = 0x0080;
constexpr unsigned kSynchronous = 0x0200;
constexpr unsigned kDisplayBits = 0x0702;

constexpr unsigned kDraws = 0x0002;
constexpr unsigned kVersion = 2;

// ---- a world's first halfword ----
constexpr unsigned kLeftOn = 0x8000;
constexpr unsigned kRightOn = 0x4000;
constexpr unsigned kLastWorld = 0x0040;
constexpr unsigned kOverplane = 0x0080;

// ---- a character in a map or an object ----
constexpr unsigned kMirrored = 0x2000;
constexpr unsigned kUpsideDown = 0x1000;
constexpr unsigned kCharacter = 0x07FF;

constexpr int kMapCharacters = 64; // each way

[[nodiscard]] constexpr int extend(unsigned value, unsigned bits) {
  const unsigned sign = 1U << (bits - 1);
  return static_cast<int>((value & ((sign << 1) - 1)) ^ sign) - static_cast<int>(sign);
}

[[nodiscard]] constexpr int group_time(std::size_t eye, int group) {
  constexpr int kGroupsAcross = VboyVip::kWidth / 4;
  return kEyeStarts[eye] + kEyeClocks / kGroupsAcross * group + kEyeClocks % kGroupsAcross * group / kGroupsAcross;
}

} // namespace

struct VboyVip::World {
  enum class Kind : std::uint8_t { Normal, Shifted, Affine, Objects };

  explicit World(std::span<const std::uint16_t, kWorldHalfwords> from)
      : head(from[0]), kind(static_cast<Kind>(head >> 12 & 3)), x(extend(from[1], 10)), parallax(extend(from[2], 10)),
        y(extend(from[3], 16)), source_x(extend(from[4], 13)), source_parallax(extend(from[5], 15)),
        source_y(extend(from[6], 13)), parameters(from[9]), overplane(from[10]) {
    constexpr int kLeast = 8; // lines of a world that isn't affine
    constexpr unsigned kMostMaps = 3;
    height = extend(from[8], 16) + 1;
    if (kind == Kind::Affine) {
      width = static_cast<int>(from[7] & 0x3FFU) + 1;
    } else {
      width = extend(from[7], 13) + 1;
      height = height > 0 ? std::max(height, kLeast) : 0;
    }
    wide = head >> 10 & 3;
    high = head >> 8 & 3;
    maps_across = std::min(wide, kMostMaps - high); // more than eight maps repeat across
    first_map = head & 15U & ~((1U << (maps_across + high)) - 1);
  }
  [[nodiscard]] bool on(std::size_t eye) const { return (head & (eye == 0 ? kLeftOn : kRightOn)) != 0; }
  [[nodiscard]] int left(std::size_t eye) const { return eye == 0 ? x - parallax : x + parallax; }

  unsigned head;
  Kind kind;
  int x, parallax, y;
  int source_x, source_parallax, source_y;
  unsigned parameters, overplane;
  int width = 0, height = 0;
  unsigned wide = 0, high = 0; // powers of two, in maps
  unsigned maps_across = 0, first_map = 0;
};

void VboyVip::power_on() {
  memory_.fill(0);
  for (auto& picture : shown_) {
    picture.fill(0);
  }
  brightness_.fill(0);
  object_ends_.fill(0);
  palettes_.fill(0);
  rest_ = frame_repeat_ = compared_row_ = 0;
  background_ = next_background_ = 0;
  clock_ = 0;
  game_frame_ = 0;
  drawn_buffer_ = 0;
  reset();
}

void VboyVip::reset() {
  pending_ = enabled_ = 0;
  display_control_ = kShows; // Space Squash waits for frames before it has asked for any
  shows_ = draws_ = drawing_ = too_slow_ = false;
  next_group_ = kGroups * 2;
  row_ = row_ends_ = row_started_ = 0;
}

// ---- the program's side ----
std::uint16_t VboyVip::read(std::uint32_t address) const {
  constexpr std::uint32_t kMemoryEnd = 0x40000, kRegisters = 0x5E000, kRegistersEnd = 0x60000, kCharacters = 0x78000;
  address &= 0x7FFFE;
  if (address < kMemoryEnd) {
    return memory_[address >> 1];
  }
  if (address >= kCharacters) {
    const std::uint32_t place = (address - kCharacters) >> 1;
    return memory_[kCharacterBlock + (place >> 12) * kCharacterStride + (place & 0xFFF)];
  }
  return address >= kRegisters && address < kRegistersEnd ? read_register(address & 0x7E) : std::uint16_t{0};
}

void VboyVip::write(std::uint32_t address, std::uint16_t value, std::uint16_t mask) {
  constexpr std::uint32_t kMemoryEnd = 0x40000, kRegisters = 0x5E000, kRegistersEnd = 0x60000, kCharacters = 0x78000;
  address &= 0x7FFFE;
  std::size_t place = address >> 1;
  if (address >= kCharacters) {
    const std::uint32_t offset = (address - kCharacters) >> 1;
    place = kCharacterBlock + (offset >> 12) * kCharacterStride + (offset & 0xFFF);
  } else if (address >= kMemoryEnd) {
    if (address >= kRegisters && address < kRegistersEnd) {
      write_register(address & 0x7E, value);
    }
    return;
  }
  memory_[place] = static_cast<std::uint16_t>((memory_[place] & ~mask) | (value & mask));
}

std::uint16_t VboyVip::display_status() const {
  unsigned status = (display_control_ & kDisplayBits) | kSteady | (clock_ < kClockFalls ? kFrameClock : 0);
  for (std::size_t eye = 0; eye < kEyeStarts.size(); ++eye) {
    if (shows_ && clock_ >= kEyeStarts[eye] && clock_ < kEyeStarts[eye] + kEyeClocks) {
      status |= 4U << eye << (drawn_buffer_ == 0 ? 2 : 0);
    }
  }
  return static_cast<std::uint16_t>(status);
}

std::uint16_t VboyVip::drawing_status() const {
  unsigned status = (draws_ ? kDraws : 0) | (too_slow_ ? 0x10U : 0);
  if (drawing_) {
    status |= 4U << drawn_buffer_ | static_cast<unsigned>(row_) << 8 | (row_started_ < kRowSignal ? 0x8000U : 0);
  }
  return static_cast<std::uint16_t>(status);
}

std::uint16_t VboyVip::read_register(std::uint32_t address) const {
  switch (address) {
  case 0x00:
    return pending_;
  case 0x02:
    return enabled_;
  case 0x20:
    return display_status();
  case 0x24:
  case 0x26:
  case 0x28:
    return brightness_[(address - 0x24) >> 1];
  case 0x2A:
    return rest_;
  case 0x2E:
    return frame_repeat_;
  case 0x30: // where the display begins in both tables
    return static_cast<std::uint16_t>(kFirstColumn << 8 | kFirstColumn);
  case 0x40:
    return drawing_status();
  case 0x44:
    return kVersion;
  case 0x48:
  case 0x4A:
  case 0x4C:
  case 0x4E:
    return object_ends_[(address - 0x48) >> 1];
  case 0x70:
    return next_background_;
  default:
    return address >= 0x60 && address < 0x70 ? palettes_[(address - 0x60) >> 1] : std::uint16_t{0};
  }
}

void VboyVip::write_register(std::uint32_t address, std::uint16_t value) {
  constexpr unsigned kDisplays = kTooSlow | kFrameStarts | kGameFrame | kRightShown | kLeftShown | kMirrorsUnsteady;
  constexpr unsigned kDrawing = kTooSlow | kDrawn | kRowReached;
  const auto forget = [this](unsigned interrupts) {
    pending_ = static_cast<std::uint16_t>(pending_ & ~interrupts);
    enabled_ = static_cast<std::uint16_t>(enabled_ & ~interrupts);
  };
  switch (address) {
  case 0x02:
    enabled_ = static_cast<std::uint16_t>(value & kInterrupts);
    break;
  case 0x04:
    pending_ = static_cast<std::uint16_t>(pending_ & ~value);
    break;
  case 0x22:
    display_control_ = static_cast<std::uint16_t>(value & kDisplayBits);
    if ((value & kResets) != 0) {
      shows_ = false;
      forget(kDisplays);
    }
    break;
  case 0x24:
  case 0x26:
  case 0x28:
    brightness_[(address - 0x24) >> 1] = value & 0xFF;
    break;
  case 0x2A:
    rest_ = value & 0xFF;
    break;
  case 0x2E:
    frame_repeat_ = value & 15;
    break;
  case 0x42:
    compared_row_ = value >> 8 & 31;
    draws_ = (value & kDraws) != 0;
    if ((value & kResets) != 0) {
      draws_ = drawing_ = too_slow_ = false;
      forget(kDrawing);
    }
    break;
  case 0x48:
  case 0x4A:
  case 0x4C:
  case 0x4E:
    object_ends_[(address - 0x48) >> 1] = value & 0x3FF;
    break;
  case 0x70:
    next_background_ = value & 3;
    break;
  default:
    if (address >= 0x60 && address < 0x70) {
      palettes_[(address - 0x60) >> 1] = value & 0xFC;
    }
    break;
  }
}

// ---- time ----
int VboyVip::clocks_to_event() const {
  int next = kFrameClocks - clock_;
  if (clock_ < kClockFalls) {
    next = kClockFalls - clock_;
  }
  if (next_group_ < 2 * kGroups) {
    next = std::min(next, group_time(next_group_ >= kGroups ? 1 : 0, next_group_ % kGroups) - clock_);
  }
  for (const int start : kEyeStarts) {
    if (clock_ < start + kEyeClocks) {
      next = std::min(next, start + kEyeClocks - clock_);
    }
  }
  if (drawing_) {
    next = std::min(next, row_ends_);
    if (row_started_ < kRowSignal) {
      next = std::min(next, kRowSignal - row_started_);
    }
  }
  return std::max(next, 1);
}

void VboyVip::advance(int clocks) {
  while (clocks > 0) {
    const int part = std::min(clocks, clocks_to_event());
    clocks -= part;
    clock_ += part;
    if (drawing_) {
      row_ends_ -= part;
      row_started_ += part;
    }
    handle_event();
  }
}

void VboyVip::handle_event() {
  while (next_group_ < 2 * kGroups) {
    const std::size_t eye = next_group_ >= kGroups ? 1 : 0;
    const int group = next_group_ % kGroups;
    if (clock_ < group_time(eye, group)) {
      break;
    }
    show_group(eye, group);
    ++next_group_;
  }
  if (shows_) {
    if (clock_ == kEyeStarts[0] + kEyeClocks) {
      ask(kLeftShown);
    } else if (clock_ == kEyeStarts[1] + kEyeClocks) {
      ask(kRightShown);
    }
  }
  if (drawing_ && row_ends_ <= 0) {
    end_row();
  }
  if (clock_ >= kFrameClocks) {
    clock_ = 0;
    begin_frame();
  }
}

void VboyVip::begin_frame() {
  shows_ = (display_control_ & kShows) != 0 && (display_control_ & kSynchronous) != 0;
  next_group_ = 0;
  if ((display_control_ & kShows) != 0) {
    ask(kFrameStarts);
  }
  if (game_frame_ < frame_repeat_) {
    ++game_frame_;
    return;
  }
  game_frame_ = 0;
  ask(kGameFrame);
  if (drawing_) {
    too_slow_ = true;
    ask(kTooSlow);
  } else if (draws_) {
    drawn_buffer_ ^= 1;
    drawing_ = true;
    too_slow_ = false;
    row_ = 0;
    begin_row();
  }
}

// ---- drawing ----
// All of a row is drawn as it begins: what the program changes on seeing its number counts for the next.
void VboyVip::begin_row() {
  row_started_ = 0;
  if (row_ == compared_row_) {
    ask(kRowReached);
  }
  std::array<Block, 2> blocks;
  for (Block& block : blocks) {
    for (auto& line : block) {
      line.fill(static_cast<std::uint8_t>(background_));
    }
  }
  background_ = next_background_;
  row_ends_ = draw_worlds(blocks) ? kDrawnRow : kEmptyRow;
  store(blocks[0], 0);
  store(blocks[1], 1);
}

void VboyVip::end_row() {
  if (++row_ < kRows) {
    begin_row();
    return;
  }
  drawing_ = false;
  too_slow_ = false;
  ask(kDrawn);
}

void VboyVip::store(const Block& block, std::size_t eye) {
  constexpr std::size_t kColumn = 32; // halfwords
  const std::size_t start = eye * 0x8000 + drawn_buffer_ * std::size_t{0x4000} + static_cast<std::size_t>(row_);
  for (std::size_t x = 0; x < kWidth; ++x) {
    unsigned dots = 0;
    for (std::size_t line = block.size(); line-- > 0;) {
      dots = dots << 2 | block[line][x];
    }
    memory_[start + x * kColumn] = static_cast<std::uint16_t>(dots);
  }
}

// Whether there was any world.
bool VboyVip::draw_worlds(std::array<Block, 2>& blocks) {
  unsigned group = 3;
  bool any = false;
  for (std::size_t index = 32; index-- > 0;) {
    const std::span words(memory_);
    const World world(words.subspan(kWorldAttributes + index * kWorldHalfwords).first<kWorldHalfwords>());
    if ((world.head & kLastWorld) != 0) {
      break;
    }
    if (!world.on(0) && !world.on(1)) {
      continue;
    }
    any = true;
    if (world.kind == World::Kind::Objects) {
      draw_objects(group, blocks);
      group = (group - 1) & 3;
      continue;
    }
    for (std::size_t eye = 0; eye < blocks.size(); ++eye) {
      if (world.on(eye)) {
        draw_background(world, eye, blocks[eye]);
      }
    }
  }
  return any;
}

void VboyVip::draw_background(const World& world, std::size_t eye, Block& block) const {
  for (int index = 0; index < 8; ++index) {
    const int line = row_ * 8 + index - world.y;
    if (line < 0 || line >= world.height) {
      continue;
    }
    const std::span dots(block[static_cast<std::size_t>(index)]);
    if (world.kind == World::Kind::Affine) {
      draw_affine_line(world, eye, line, dots);
    } else {
      draw_line(world, eye, line, dots);
    }
  }
}

std::uint16_t VboyVip::cell(const World& world, int column, int row) const {
  const int columns = kMapCharacters << world.wide;
  const int rows = kMapCharacters << world.high;
  if ((world.head & kOverplane) != 0 && (column < 0 || column >= columns || row < 0 || row >= rows)) {
    return memory_[kWorldMemory + world.overplane];
  }
  const auto across = static_cast<unsigned>(column) & static_cast<unsigned>(columns - 1);
  const auto down = static_cast<unsigned>(row) & static_cast<unsigned>(rows - 1);
  const unsigned map = world.first_map + (down / kMapCharacters << world.maps_across) +
                       (across / kMapCharacters & ((1U << world.maps_across) - 1));
  const unsigned place =
      map * kMapCharacters * kMapCharacters + down % kMapCharacters * kMapCharacters + across % kMapCharacters;
  return memory_[kWorldMemory + (place & 0xFFFF)];
}

std::uint16_t VboyVip::character_line(unsigned character, unsigned line) const {
  constexpr unsigned kInBlock = 512;
  return memory_[kCharacterBlock + character / kInBlock * kCharacterStride + character % kInBlock * 8 + line];
}

void VboyVip::draw_line(const World& world, std::size_t eye, int line, std::span<std::uint8_t, kWidth> dots) const {
  const bool right = eye != 0;
  int source = world.source_x + (right ? world.source_parallax : -world.source_parallax);
  if (world.kind == World::Kind::Shifted) {
    // The right eye's entry is found by setting a bit, not by adding.
    const unsigned entry = (world.parameters + static_cast<unsigned>(line) * 2) | (right ? 1U : 0U);
    source += extend(memory_[kWorldMemory + (entry & 0xFFFF)], 13);
  }
  const int source_line = world.source_y + line;
  const int start = world.left(eye);
  const int end = std::min(start + world.width, kWidth);
  int x = std::max(start, 0);
  source += x - start;
  while (x < end) {
    const unsigned entry = cell(world, source >> 3, source_line >> 3);
    const unsigned in_line = static_cast<unsigned>(source_line) & 7;
    const unsigned bits = character_line(entry & kCharacter, (entry & kUpsideDown) != 0 ? 7 - in_line : in_line);
    const unsigned palette = palettes_[entry >> 14];
    for (int column = source & 7; column < 8 && x < end; ++column, ++x, ++source) {
      const int place = (entry & kMirrored) != 0 ? 7 - column : column;
      const unsigned dot = bits >> (place * 2) & 3;
      if (dot != 0) {
        dots[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(palette >> (dot * 2) & 3);
      }
    }
  }
}

void VboyVip::draw_affine_line(const World& world, std::size_t eye, int line,
                               std::span<std::uint8_t, kWidth> dots) const {
  constexpr int kFraction = 9;
  const unsigned entry = world.parameters + static_cast<unsigned>(line) * 8;
  const auto parameter = [&](unsigned which) { return extend(memory_[kWorldMemory + ((entry | which) & 0xFFFF)], 16); };
  const int parallax = parameter(1);
  const int step_x = parameter(3);
  const int step_y = parameter(4);
  const int start = world.left(eye);
  const int end = std::min(start + world.width, kWidth);
  int x = std::max(start, 0);
  // Towards one eye only, whichever way it goes.
  const int ahead = x - start + ((parallax < 0) == (eye == 0) ? std::abs(parallax) : 0);
  std::int64_t source_x = std::int64_t{parameter(0)} * 64 + std::int64_t{step_x} * ahead;
  std::int64_t source_y = std::int64_t{parameter(2)} * 64 + std::int64_t{step_y} * ahead;
  for (; x < end; ++x, source_x += step_x, source_y += step_y) {
    const int column = static_cast<int>(source_x >> kFraction);
    const int row = static_cast<int>(source_y >> kFraction);
    const unsigned character = cell(world, column >> 3, row >> 3);
    const unsigned from_top = static_cast<unsigned>(row) & 7;
    const unsigned in_line = (character & kUpsideDown) != 0 ? 7 - from_top : from_top;
    const int place = (character & kMirrored) != 0 ? 7 - (column & 7) : column & 7;
    const unsigned dot = static_cast<unsigned>(character_line(character & kCharacter, in_line)) >> (place * 2) & 3;
    if (dot != 0) {
      dots[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(palettes_[character >> 14] >> (dot * 2) & 3);
    }
  }
}

// From the group's last object down to its first, which comes out on top.
void VboyVip::draw_objects(unsigned group, std::array<Block, 2>& blocks) const {
  constexpr unsigned kObjectsMask = 0x3FF;
  constexpr int kOffPicture = 224; // lines from here on are above the picture
  const unsigned first = group == 0 ? 0 : (object_ends_[group - 1] + 1U) & kObjectsMask;
  const int top = row_ * 8;
  for (unsigned index = object_ends_[group];; index = (index - 1) & kObjectsMask) {
    const std::span<const std::uint16_t> object = std::span(memory_).subspan(kObjects + std::size_t{index} * 4, 4);
    int y = object[2] & 0xFF;
    if (y > kOffPicture) {
      y -= 0x100;
    }
    if (y < top + 8 && y + 8 > top) {
      const unsigned look = object[3];
      const unsigned palette = palettes_[4 + (look >> 14)];
      const int parallax = extend(object[1], 14);
      for (std::size_t eye = 0; eye < blocks.size(); ++eye) {
        if ((object[1] & (eye == 0 ? kLeftOn : kRightOn)) == 0) {
          continue;
        }
        const int x = extend(object[0], 10) + (eye == 0 ? -parallax : parallax);
        for (int line = std::max(y, top); line < std::min(y, top) + 8; ++line) {
          const auto in_line = static_cast<unsigned>(line - y);
          const unsigned bits = character_line(look & kCharacter, (look & kUpsideDown) != 0 ? 7 - in_line : in_line);
          auto& dots = blocks[eye][static_cast<std::size_t>(line - top)];
          for (int column = 0; column < 8; ++column) {
            const int at = x + column;
            const unsigned dot = bits >> (((look & kMirrored) != 0 ? 7 - column : column) * 2) & 3;
            if (dot != 0 && at >= 0 && at < kWidth) {
              dots[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(palette >> (dot * 2) & 3);
            }
          }
        }
      }
    }
    if (index == first) {
      break;
    }
  }
}

// ---- the display: four columns of the picture that isn't being drawn, with the light of their entry ----
void VboyVip::show_group(std::size_t eye, int group) {
  constexpr std::size_t kColumn = 32;
  constexpr int kLengthUnits = 40; // 200 ns in the 5 ns of the brightness
  std::array<std::uint8_t, 4> light{};
  if (shows_) {
    const unsigned entry = memory_[kColumnTables + eye * 0x100 + static_cast<std::size_t>(kFirstColumn - group)];
    const int allowed = static_cast<int>((entry & 0xFF) + 1) * kLengthUnits;
    const int pulses = static_cast<int>(entry >> 8) + 1;
    const std::array<int, 4> lengths = {0, brightness_[0], brightness_[1],
                                        brightness_[0] + brightness_[1] + brightness_[2]};
    for (std::size_t dot = 0; dot < light.size(); ++dot) {
      const int length = lengths[dot];
      const int cycle = length + rest_;
      const int whole = cycle == 0 ? 0 : std::min(pulses, allowed / cycle);
      const int last = whole < pulses ? std::min(length, allowed - whole * cycle) : 0;
      light[dot] = static_cast<std::uint8_t>(std::min(whole * length + last, kBrightest));
    }
  }
  const std::size_t buffer = drawn_buffer_ ^ 1U;
  for (std::size_t x = static_cast<std::size_t>(group) * 4; x < static_cast<std::size_t>(group) * 4 + 4; ++x) {
    const std::size_t column = eye * 0x8000 + buffer * 0x4000 + x * kColumn;
    for (std::size_t y = 0; y < kHeight; ++y) {
      shown_[eye][y * kWidth + x] = light[memory_[column + y / 8] >> (y % 8 * 2) & 3];
    }
  }
}

void VboyVip::sync_state(emu::StateArchive& archive) {
  archive.section("vboy_vip", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("shown_left", std::span(shown_[0]));
    archive.sync_array("shown_right", std::span(shown_[1]));
    archive.sync("pending", pending_);
    archive.sync("enabled", enabled_);
    archive.sync("display_control", display_control_);
    archive.sync_array("brightness", std::span(brightness_));
    archive.sync("rest", rest_);
    archive.sync("frame_repeat", frame_repeat_);
    archive.sync("draws", draws_);
    archive.sync("compared_row", compared_row_);
    archive.sync_array("object_ends", std::span(object_ends_));
    archive.sync_array("palettes", std::span(palettes_));
    archive.sync("background", background_);
    archive.sync("next_background", next_background_);
    archive.sync("clock", clock_);
    archive.sync("shows", shows_);
    archive.sync("next_group", next_group_);
    archive.sync("game_frame", game_frame_);
    archive.sync("drawn_buffer", drawn_buffer_);
    archive.sync("drawing", drawing_);
    archive.sync("too_slow", too_slow_);
    archive.sync("row", row_);
    archive.sync("row_ends", row_ends_);
    archive.sync("row_started", row_started_);
  });
  // A damaged state must not reach outside the memory.
  clock_ = std::clamp(clock_, 0, kFrameClocks - 1);
  next_group_ = std::clamp(next_group_, 0, 2 * kGroups);
  row_ = std::clamp(row_, 0, kRows - 1);
  drawn_buffer_ &= 1;
  background_ &= 3;
  for (std::uint16_t& end : object_ends_) {
    end &= 0x3FF;
  }
}

} // namespace vitrine::devices
