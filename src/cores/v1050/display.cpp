// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/visual/v1050_v.cpp and v1050.cpp (BSD-3-Clause, copyright-holders Curt Coder)

#include "cores/v1050/display.h"

#include <algorithm>

namespace vitrine::cores::v1050 {

namespace {

// The attribute port. The lower two bits go into the memory beside a byte as it is written, and the others are the
// whole screen's.
enum Attribute : std::uint8_t {
  kBit0 = 0x01,
  kBit1 = 0x02,
  kStore = 0x04,
  kReversed = 0x10,
  kBlank = 0x20,
  kBold = 0x40,
  kBlinkOn = 0x80,
};
constexpr std::size_t kCharacters = 0x2000; // the memory below is the 6502's own

} // namespace

Display::Display(std::vector<std::uint8_t> rom, cpm::MonoScreen& screen) : rom_(std::move(rom)), screen_(screen) {}

void Display::reset() {
  handshake_.reset();
  registers_.fill(0);
  register_ = attribute_ = 0;
  interrupt_ = frame_ = call_ = false;
  start_frame();
  cpu_.reset();
}

void Display::start_frame() {
  constexpr int kNominalLine = 100;
  constexpr int kNominalLines = 320;
  const int line = registers_[0] + 1;
  const int lines = ((registers_[4] & 0x7F) + 1) * rows_lines() + (registers_[5] & 0x1F);
  const bool set_up = line > 80 && lines >= kHeight;
  const int sync_lines = (registers_[3] >> 4) != 0 ? registers_[3] >> 4 : 16;
  length_ = set_up ? line * lines : kNominalLine * kNominalLines;
  sync_end_ = (set_up ? line : kNominalLine) * sync_lines;
  position_ = 0;
}

void Display::run_to(std::int64_t characters) {
  while (clock_ < characters) {
    if (++position_ >= length_) {
      start_frame();
      frame_ = true;
      interrupt_ = true;
    }
    if (position_ == sync_end_) {
      interrupt_ = false;
    }
    if ((++clock_ & 1) == 0) {
      cpu_.set_irq(interrupt_);
      cpu_.tick();
    }
  }
}

std::uint8_t Display::read(std::uint16_t address) {
  if (address < kMemory) {
    if (address >= kCharacters) {
      attribute_ = static_cast<std::uint8_t>((attribute_ & ~(kBit0 | kBit1)) | shades_[address]);
    }
    return memory_[address];
  }
  if (address >= 0xE000) {
    return rom_[address - 0xE000];
  }
  switch (address) {
  case 0x8001:
    return register_ >= 12 && register_ < 18 ? registers_[register_] : 0x00;
  case 0x9000:
  case 0x9001:
  case 0x9002:
  case 0x9003:
    return handshake_.read(address & 3);
  case 0xA000:
    return attribute_;
  default:
    return 0xFF;
  }
}

void Display::write(std::uint16_t address, std::uint8_t value) {
  if (address < kMemory) {
    memory_[address] = value;
    if (address >= kCharacters && (attribute_ & kStore) != 0) {
      shades_[address] = attribute_ & (kBit0 | kBit1);
    }
    return;
  }
  switch (address) {
  case 0x8000:
    register_ = value & 0x1F;
    break;
  case 0x8001:
    if (register_ < 16) {
      registers_[register_] = value;
    }
    break;
  case 0x9000:
  case 0x9001:
  case 0x9002:
  case 0x9003:
    handshake_.write(address & 3, value);
    break;
  case 0xA000:
    attribute_ = value;
    break;
  case 0xB000:
    call_ = true;
    break;
  case 0xC000:
    interrupt_ = false;
    break;
  default:
    break;
  }
}

void Display::draw() {
  for (int y = 0; y < kHeight; ++y) {
    draw_line(y);
  }
}

// Four lines lie 8K apart, and the controller's address goes on from one row of four to the next.
void Display::draw_line(int y) {
  std::uint32_t* out = screen_.line(y);
  const int height = rows_lines();
  const int row = y / height;
  const int columns = std::min<int>(registers_[1], kWidth / 8);
  const bool shown = row < (registers_[6] & 0x7F) && (attribute_ & kBlank) == 0;
  const int start = (registers_[12] << 8 | registers_[13]) + row * registers_[1];
  for (int column = 0; column < kWidth / 8; ++column) {
    std::uint8_t dots = 0;
    auto on = cpm::MonoScreen::kDark;
    auto off = cpm::MonoScreen::kDark;
    if (shown && column < columns) {
      const auto at = static_cast<std::size_t>((((y % height) & 3) + 1) << 13 | ((start + column) & 0x1FFF)) % kMemory;
      const bool reversed = (attribute_ & kReversed) != 0;
      dots = memory_[at];
      off = reversed ? cpm::MonoScreen::kDim : cpm::MonoScreen::kDark;
      if ((shades_[at] & kBit1) != 0 && (attribute_ & kBlinkOn) == 0) {
        on = off;
      } else if ((attribute_ & kBold) != 0 && (shades_[at] & kBit0) != 0) {
        on = cpm::MonoScreen::kBright;
      } else {
        on = reversed ? cpm::MonoScreen::kDark : cpm::MonoScreen::kDim;
      }
    }
    for (int dot = 7; dot >= 0; --dot) {
      *out++ = screen_.ink((dots >> dot & 1) != 0 ? on : off);
    }
  }
}

void Display::sync_state(emu::StateArchive& archive) {
  archive.section("display", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("shades", std::span(shades_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync("register", register_);
    archive.sync("attribute", attribute_);
    archive.sync("interrupt", interrupt_);
    archive.sync("frame", frame_);
    archive.sync("call", call_);
    archive.sync("clock", clock_);
    archive.sync("position", position_);
    archive.sync("sync_end", sync_end_);
    archive.sync("length", length_);
    handshake_.sync_state(archive);
    cpu_.sync_state(archive);
  });
}

} // namespace vitrine::cores::v1050
