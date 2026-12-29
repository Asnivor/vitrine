// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88va_sgp.cpp (the command list and the transfers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/sgp.h"

#include "cores/pc88va/clock.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace vitrine::cores::pc88va {
namespace {

// A guess: two of the processor's clocks for each word read or written.
constexpr std::int64_t kWordTicks = 2 * kProcessorTicks;

// Port 504.
constexpr int kInterruptEnable = 0x04;
constexpr int kAbort = 0x02;

enum Command {
  kEnd = 1,
  kNothing,
  kSetWork,
  kSetSource,
  kSetTarget,
  kSetColour,
  kCopy,
  kCopyPattern,
  kLine,
  kClear,
  kScanRight,
  kScanLeft,
};

// A list without an end stops here.
constexpr int kMostCommands = 4096;

// The bits of a transfer's mode.
constexpr int kLeftwards = 0x0400;
constexpr int kUpwards = 0x0800;

constexpr std::array<int, 4> kDepths{1, 4, 8, 16};

int operate(int operation, int source, int there) {
  switch (operation & 15) {
  case 0x0:
    return 0;
  case 0x1:
    return source & there;
  case 0x2:
    return ~source & there;
  case 0x3:
    return there;
  case 0x4:
    return source & ~there;
  case 0x5:
    return source;
  case 0x6:
    return source ^ there;
  case 0x7:
    return source | there;
  case 0x8:
    return ~(source | there);
  case 0x9:
    return ~(source ^ there);
  case 0xA:
    return ~source;
  case 0xB:
    return ~source | there;
  case 0xC:
    return ~there;
  case 0xD:
    return source | ~there;
  case 0xE:
    return ~(source & there);
  default:
    return 0xFFFF;
  }
}

int depth_bits(int depth) { return kDepths[static_cast<std::size_t>(depth)]; }

} // namespace

void Sgp::reset() {
  list_ = 0;
  control_ = 0;
  work_ = 0;
  colour_ = 0;
  source_ = {};
  target_ = {};
  duration_ = 0;
  busy_until_ = INT64_MAX;
  interrupt_ = false;
}

// ---- its memory ----

const std::uint8_t* Sgp::at(std::uint32_t address) const {
  address &= 0x3FFFFF;
  if (address < memory_.ram.size()) {
    return &memory_.ram[address];
  }
  const auto inside = [&](std::uint32_t base, std::span<const std::uint8_t> bytes) {
    return address >= base && address - base < bytes.size() ? &bytes[address - base] : nullptr;
  };
  if (address >= 0x200000) {
    return inside(0x200000, memory_.graphics);
  }
  if (address >= 0x180000) {
    return inside(0x180000, memory_.text);
  }
  return address >= 0x150000 ? inside(0x150000, memory_.user_characters) : inside(0x100000, memory_.font);
}

std::uint8_t* Sgp::writable_at(std::uint32_t address) {
  address &= 0x3FFFFF;
  const auto inside = [&](std::uint32_t base, std::span<std::uint8_t> bytes) {
    return address >= base && address - base < bytes.size() ? &bytes[address - base] : nullptr;
  };
  if (address >= 0x200000) {
    return inside(0x200000, memory_.graphics);
  }
  if (address >= 0x180000) {
    return inside(0x180000, memory_.text);
  }
  return address >= 0x150000 ? inside(0x150000, memory_.user_characters) : inside(0, memory_.ram);
}

std::uint8_t Sgp::read_byte(std::uint32_t address) const {
  const std::uint8_t* byte = at(address);
  return byte != nullptr ? *byte : std::uint8_t{0xFF};
}

std::uint16_t Sgp::read_word(std::uint32_t address) const {
  return static_cast<std::uint16_t>(read_byte(address) | read_byte(address + 1) << 8);
}

void Sgp::write_byte(std::uint32_t address, std::uint8_t value) {
  if (std::uint8_t* byte = writable_at(address); byte != nullptr) {
    *byte = value;
  }
}

// ---- dots ----

int Sgp::read_dot(const Block& block, std::uint32_t row, int dot) const {
  // A dot's number may be negative in a transfer to the left: the shift rounds down.
  switch (block.depth) {
  case 0:
    return read_byte(row + static_cast<std::uint32_t>(dot >> 3)) >> (~dot & 7) & 1;
  case 1:
    return read_byte(row + static_cast<std::uint32_t>(dot >> 1)) >> ((~dot & 1) * 4) & 15;
  case 2:
    return read_byte(row + static_cast<std::uint32_t>(dot));
  default:
    return read_word(row + static_cast<std::uint32_t>(dot * 2));
  }
}

void Sgp::write_dot(const Block& block, std::uint32_t row, int dot, int value) {
  switch (block.depth) {
  case 0:
  case 1: {
    const bool nibble = block.depth == 1;
    const std::uint32_t address = row + static_cast<std::uint32_t>(nibble ? dot >> 1 : dot >> 3);
    const int shift = nibble ? (~dot & 1) * 4 : ~dot & 7;
    const int mask = (nibble ? 15 : 1) << shift;
    write_byte(address, static_cast<std::uint8_t>((read_byte(address) & ~mask) | (value << shift & mask)));
    break;
  }
  case 2:
    write_byte(row + static_cast<std::uint32_t>(dot), static_cast<std::uint8_t>(value));
    break;
  default: {
    const std::uint32_t address = row + static_cast<std::uint32_t>(dot * 2);
    write_byte(address, static_cast<std::uint8_t>(value));
    write_byte(address + 1, static_cast<std::uint8_t>(value >> 8));
    break;
  }
  }
}

void Sgp::draw_dot(int mode, const Block& block, std::uint32_t row, int dot, int source, bool shown) {
  const int there = read_dot(block, row, dot);
  bool drawn = false;
  switch (mode >> 8 & 3) {
  case 0:
    drawn = true;
    break;
  case 1:
    drawn = shown;
    break;
  case 2:
    drawn = there == 0;
    break;
  default: // not documented; Famista uses it and expects nothing
    break;
  }
  if (drawn) {
    write_dot(block, row, dot, operate(mode, source, there));
  }
}

// ---- commands ----

void Sgp::charge(std::int64_t words) { duration_ += words * kWordTicks; }

Sgp::Block Sgp::read_block(std::uint32_t address) const {
  Block block;
  const int format = read_word(address);
  block.depth = format & 3;
  block.first_dot = format >> 4 & 15;
  block.width = read_word(address + 2) & 0xFFF;
  block.height = read_word(address + 4) & 0xFFF;
  const int pitch = read_word(address + 6) & 0xFFFE;
  // R-Type's negative pitches are one word more than they should be (MAME).
  block.pitch = pitch >= 0x8000 ? pitch - 0x10000 + 2 : pitch;
  block.address = (read_word(address + 8) & 0xFFFEU) | static_cast<std::uint32_t>(read_word(address + 10)) << 16;
  return block;
}

void Sgp::copy(int mode, bool repeat) {
  // A plain copy takes its size from the source.
  const int width = repeat ? target_.width : source_.width;
  const int height = repeat ? target_.height : source_.height;
  const bool expands = source_.depth == 0 && target_.depth != 0;
  if ((source_.depth != target_.depth && !expands) || source_.width == 0 || source_.height == 0) {
    return;
  }
  const int across = (mode & kLeftwards) != 0 ? -1 : 1;
  const int down = (mode & kUpwards) != 0 ? -1 : 1;
  for (int y = 0; y < height; ++y) {
    const int source_y = y % source_.height;
    const std::uint32_t from = source_.address + static_cast<std::uint32_t>(down * source_y * source_.pitch);
    const std::uint32_t to = target_.address + static_cast<std::uint32_t>(down * y * target_.pitch);
    int source_x = 0;
    for (int x = 0; x < width; ++x) {
      const int value = read_dot(source_, from, source_.first_dot + across * source_x);
      draw_dot(mode, target_, to, target_.first_dot + across * x, expands && value != 0 ? colour_ : value, value != 0);
      ++source_x;
      if (source_x == source_.width) {
        source_x = 0;
      }
    }
  }
  const std::int64_t read = std::int64_t{width} * depth_bits(source_.depth) / 16 + 1;
  const std::int64_t written = std::int64_t{width} * depth_bits(target_.depth) / 16 + 1;
  charge(height * (read + 2 * written));
}

// The parameters are a transfer's mode and a block like SET DESTINATION's, whose corners the line joins. In what way the
// source block shapes the line isn't known: it is drawn solid, in the colour of SET COLOR.
void Sgp::line(int mode, const Block& target) {
  const int across = (mode & kLeftwards) != 0 ? -1 : 1;
  const int down = (mode & kUpwards) != 0 ? -1 : 1;
  const int width = std::max(target.width - 1, 0);
  const int height = std::max(target.height - 1, 0);
  int x = 0;
  int y = 0;
  int error = width - height;
  for (int step = 0; step <= std::max(width, height); ++step) {
    const std::uint32_t row = target.address + static_cast<std::uint32_t>(down * y * target.pitch);
    draw_dot(mode, target, row, target.first_dot + across * x, colour_, true);
    const int twice = 2 * error;
    if (twice > -height) {
      error -= height;
      ++x;
    }
    if (twice < width) {
      error += width;
      ++y;
    }
  }
  charge(2 * (std::max(width, height) + 1));
}

void Sgp::clear(std::uint32_t address, std::uint32_t words) {
  // Nothing is larger than its memory.
  words = std::min(words, 0x200000U);
  for (std::uint32_t i = 0; i < words; ++i) {
    write_byte(address + i * 2, static_cast<std::uint8_t>(colour_));
    write_byte(address + i * 2 + 1, static_cast<std::uint8_t>(colour_ >> 8));
  }
  charge(words);
}

// Looks for the colour along the destination's first row, and makes the block end where it is.
void Sgp::scan(bool left) {
  const int across = left ? -1 : 1;
  const int mask = (1 << depth_bits(target_.depth)) - 1;
  int x = 0;
  while (x < target_.width) {
    if (read_dot(target_, target_.address, target_.first_dot + across * x) == (colour_ & mask)) {
      target_.width = x;
      break;
    }
    ++x;
  }
  charge(x * depth_bits(target_.depth) / 16 + 1);
}

void Sgp::start() {
  std::uint32_t at = list_ & 0x3FFFFE;
  duration_ = 0;
  for (int count = 0; count < kMostCommands; ++count) {
    const int command = read_word(at);
    at += 2;
    charge(1);
    switch (command) {
    case kEnd:
      return;
    case kSetWork:
      work_ = read_word(at) | static_cast<std::uint32_t>(read_word(at + 2)) << 16;
      at += 4;
      break;
    case kSetSource:
      source_ = read_block(at);
      at += 12;
      break;
    case kSetTarget:
      target_ = read_block(at);
      at += 12;
      break;
    case kSetColour:
      colour_ = read_word(at);
      at += 2;
      break;
    case kCopy:
    case kCopyPattern:
      copy(read_word(at), command == kCopyPattern);
      at += 2;
      break;
    case kLine:
      line(read_word(at), read_block(at + 2));
      at += 14;
      break;
    case kClear:
      clear((read_word(at) & 0xFFFEU) | static_cast<std::uint32_t>(read_word(at + 2)) << 16,
            read_word(at + 4) | static_cast<std::uint32_t>(read_word(at + 6)) << 16);
      at += 8;
      break;
    case kScanRight:
    case kScanLeft:
      scan(command == kScanLeft);
      break;
    case kNothing:
    default:
      break;
    }
  }
}

// ---- registers ----

std::uint8_t Sgp::read(int reg) const {
  return reg == 6 && busy_until_ != INT64_MAX ? std::uint8_t{1} : std::uint8_t{0};
}

void Sgp::write(int reg, std::uint8_t value, std::int64_t time) {
  switch (reg) {
  case 0:
  case 1:
  case 2:
  case 3:
    list_ = (list_ & ~(0xFFU << (reg * 8))) | static_cast<std::uint32_t>(value) << (reg * 8);
    break;
  case 4:
    control_ = value;
    if ((value & kInterruptEnable) == 0) {
      interrupt_ = false;
    }
    if ((value & kAbort) != 0) {
      busy_until_ = INT64_MAX;
    }
    break;
  case 6:
    if ((value & 1) != 0) {
      interrupt_ = false;
      start();
      busy_until_ = time + duration_;
    }
    break;
  default:
    break;
  }
}

void Sgp::run_to(std::int64_t time) {
  if (time >= busy_until_) {
    busy_until_ = INT64_MAX;
    interrupt_ = (control_ & kInterruptEnable) != 0;
  }
}

void Sgp::sync_state(emu::StateArchive& archive) {
  archive.section("sgp", 1, [&] {
    archive.sync("list", list_);
    archive.sync("control", control_);
    archive.sync("work", work_);
    archive.sync("colour", colour_);
    for (Block* block : {&source_, &target_}) {
      archive.sync("first_dot", block->first_dot);
      archive.sync("depth", block->depth);
      archive.sync("width", block->width);
      archive.sync("height", block->height);
      archive.sync("pitch", block->pitch);
      archive.sync("address", block->address);
    }
    archive.sync("duration", duration_);
    archive.sync("busy_until", busy_until_);
    archive.sync("interrupt", interrupt_);
  });
}

} // namespace vitrine::cores::pc88va
