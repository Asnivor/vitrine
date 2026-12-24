// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What is where on the card, how the picture is laid out and how the line's speed is chosen are as MAME's dvk_ksm.cpp
// has them (BSD-3-Clause, Sergey Svishchev).

#include "cores/dvk/terminal.h"

#include <algorithm>

namespace vitrine::cores::dvk {
namespace {

constexpr int kKeyboardRequest = 1; // of the 8259's inputs
constexpr int kLineRequest = 3;

constexpr std::size_t kLineBytes = 128;
constexpr int kLines = 48; // the picture's memory is a ring of them
constexpr std::size_t kLeftMargin = 0x30;
constexpr std::size_t kUnder = 0x2000; // from what is under the characters to the characters
constexpr std::size_t kStatusLine = 0x38B0;
constexpr int kGlyphLines = 8;
constexpr int kGlyphDots = 7;

} // namespace

Terminal::Terminal(std::span<const std::uint8_t> program, std::span<const std::uint8_t> characters) {
  std::copy_n(program.begin(), kProgramSize, program_.begin());
  std::copy_n(characters.begin(), kCharactersSize, characters_.begin());
}

void Terminal::power_on() {
  ram_.fill(0);
  picture_.fill(0);
  cpu_.reset();
  ports_.reset();
  interrupts_.reset();
  line_.reset();
  keyboard_.reset();
}

void Terminal::run_to(std::int64_t clock) {
  while (clock_ < clock) {
    interrupts_.set_request(kKeyboardRequest, keyboard_.receive_ready());
    interrupts_.set_request(kLineRequest, line_.receive_ready());
    cpu_.set_interrupt(interrupts_.interrupt());
    const int states = static_cast<int>(cpu_.step());
    clock_ += states;
    run_line(states);
  }
}

// The line's clock, 16 for each bit. The two outputs of the keyboard's 8251 and two of the 8255 choose it.
int Terminal::line_clock() const {
  constexpr int kClocksPerBit = 16;
  constexpr int kSpeedShift = 5;
  const bool upper = (keyboard_.command() & devices::I8251::kDataTerminalReady) != 0;
  const bool lower = (keyboard_.command() & devices::I8251::kRequestToSend) != 0;
  const int speed = (ports_.port_c_latch() >> kSpeedShift) & 3;
  if (upper && !lower) {
    return (speed == 2 ? 9600 : 4800) * kClocksPerBit;
  }
  if (lower && !upper) {
    return (2400 >> speed) * kClocksPerBit;
  }
  return 0;
}

void Terminal::run_line(int states) {
  line_fraction_ += std::int64_t{states} * line_clock();
  line_time_ += line_fraction_ / kClockHz;
  line_fraction_ %= kClockHz;
  line_.run_to(line_time_);
}

std::uint8_t Terminal::peek(std::uint16_t address) const {
  if (address < kProgramSize) {
    return program_[address];
  }
  if (address >= 0x2000 && address < 0x2800) {
    return ram_[address % kRamSize];
  }
  return address >= 0xC000 ? picture_[address % kPictureSize] : 0xFF;
}

void Terminal::write(std::uint16_t address, std::uint8_t value) {
  if (address >= 0x2000 && address < 0x2800) {
    ram_[address % kRamSize] = value;
  } else if (address >= 0xC000) {
    picture_[address % kPictureSize] = value;
  }
}

std::uint8_t Terminal::input(std::uint8_t port) {
  switch (port) {
  case 0x5E:
  case 0x5F:
    return interrupts_.read(port & 1);
  case 0x6E:
    return keyboard_.read_data();
  case 0x6F:
    return keyboard_.status();
  case 0x76:
    return line_.read_data();
  case 0x77:
    return line_.status();
  case 0x78:
  case 0x79:
  case 0x7A:
  case 0x7B:
    return static_cast<std::uint8_t>(ports_.read(port & 3));
  default:
    return 0xFF;
  }
}

void Terminal::output(std::uint8_t port, std::uint8_t value) {
  switch (port) {
  case 0x5E:
  case 0x5F:
    interrupts_.write(port & 1, value);
    break;
  case 0x6E:
    keyboard_.write_data(value);
    break;
  case 0x6F:
    keyboard_.write_control(value);
    break;
  case 0x76:
    line_.write_data(value);
    break;
  case 0x77:
    line_.write_control(value);
    break;
  case 0x78:
  case 0x79:
  case 0x7A:
  case 0x7B:
    ports_.write(port & 3, value);
    break;
  default:
    break;
  }
}

void Terminal::draw(std::span<std::uint8_t> dots, int pitch, std::uint64_t frame) const {
  constexpr std::uint64_t kBlinkFrames = 10; // MAME's guess
  const bool dark = frame % kBlinkFrames >= kBlinkFrames / 2;
  const int first_line = ports_.port_a_bus();
  for (int y = 0; y < kHeight; ++y) {
    const int row = y / kCellHeight;
    const int scan = y % kCellHeight;
    const std::size_t line = static_cast<std::size_t>((first_line + row - 1 + kLines) % kLines);
    std::size_t at = row == 0 ? kStatusLine : kUnder + kLeftMargin + line * kLineBytes;
    const bool under = scan >= kGlyphLines; // the cursor's lines
    at -= under ? kUnder : 0;
    std::uint8_t* out = dots.data() + static_cast<std::ptrdiff_t>(y) * pitch;
    for (int column = 0; column < kColumns; ++column) {
      const std::uint8_t character = picture_[(at + static_cast<std::size_t>(column)) % kPictureSize];
      const auto glyph_line = static_cast<std::size_t>(scan % kGlyphLines);
      int glyph = characters_[static_cast<std::size_t>(character) * kGlyphLines + glyph_line];
      const bool control = character < 0x20; // a control character shown, which blinks the other way
      if (under ? dark : control && !dark) {
        glyph = 0;
      }
      for (int dot = 0; dot < kCellWidth; ++dot) {
        *out++ = dot < kGlyphDots ? static_cast<std::uint8_t>((glyph >> (kGlyphDots - 1 - dot)) & 1) : std::uint8_t{0};
      }
    }
  }
}

void Terminal::sync_state(emu::StateArchive& archive) {
  archive.section("ksm", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("picture", std::span(picture_));
    archive.sync("clock", clock_);
    archive.sync("line_time", line_time_);
    archive.sync("line_fraction", line_fraction_);
    cpu_.sync_state(archive);
    ports_.sync_state(archive);
    interrupts_.sync_state(archive);
    line_.sync_state(archive);
    keyboard_.sync_state(archive);
  });
}

} // namespace vitrine::cores::dvk
