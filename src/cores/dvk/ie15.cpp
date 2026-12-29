// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Sergey Svishchev
// Derived from: MAME @ db241df3f0 src/devices/machine/ie15.cpp and ie15.h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/dvk/ie15.h"

#include <algorithm>

namespace vitrine::cores::dvk {
namespace {

// The picture: 28 rows of 11 lines, of which 25 show, and 1000 dots a line, of which the last 800 do.
constexpr int kLineClocks = 200;
constexpr int kMarginClocks = 40;
constexpr int kLines = Ie15Terminal::kFrameClocks / kLineClocks;
constexpr int kFirstLine = 22;
constexpr int kGlyphHeight = 8;

// In a line of dots, over the 12 bits of its address.
constexpr std::uint16_t kAddressMask = 0x0FFF;
constexpr std::uint16_t kControls = 0x1000; // characters below a space show
constexpr std::uint16_t kBlank = 0x8000;

constexpr int kLineSpeed = 9600;
constexpr int kCharacterBits = 10;
constexpr int kCharacterClocks = Ie15Terminal::kClockHz / kLineSpeed * kCharacterBits;

constexpr int kToneHz = 2400;
constexpr int kLongBeep = Ie15Terminal::kClockHz / 1000 * 400;
constexpr int kShortBeep = Ie15Terminal::kClockHz / 1000 * 150;

constexpr std::uint8_t kOn = 0x80;
constexpr std::uint32_t kBlinkFrames = 10;

enum Port {
  kMemory = 0,
  kLineReceived = 1,
  kPointerHigh = 2,
  kPointerLow = 3,
  kPointerUp = 4,
  kPointerDown = 5,
  kLineData = 6,
  kLineReady = 8, // written, the beeper
  kKeyData = 9,
  kInterpretControls = 10,
  kKeyReady = 11,
  kSetup = 12,
  kKeypad = 13, // written: the key has been read
  kFullDuplex = 14,
  kOnLine = 15,
};
enum Flag {
  kMarginFlag = 0, // written, the picture
  kMarkerFlag = 1, // written, the cursor
  kPictureFlag = 2, // written, the beep's length
  kStatusFlag = 3,
  kLatinFlag = 4,
};

} // namespace

Ie15Terminal::Ie15Terminal(std::span<const std::uint8_t> program, std::span<const std::uint8_t> characters) {
  std::ranges::copy(program.first(kProgramSize), program_.begin());
  std::ranges::copy(characters.first(kCharactersSize), characters_.begin());
}

void Ie15Terminal::power_on() {
  memory_.fill(0);
  lines_.fill(kBlank);
  cpu_.reset();
  sent_at_ = -1;
  line_ = 0;
  line_clock_ = 0;
  beep_ = 0;
  pointer_ = 0;
  shown_ = 0;
  half_written_ = false;
  picture_ = false;
  cursor_ = false;
  short_beep_ = false;
  no_status_ = false;
  latin_ = false;
  marker_ = false;
  received_ = false;
  key_waits_ = false;
  key_ = 0;
}

void Ie15Terminal::run_to(std::int64_t clock) {
  while (clock_ < clock) {
    cpu_.step();
    ++clock_;
    if (beep_ > 0) {
      --beep_;
    }
    ++line_clock_;
    if (line_clock_ == kMarginClocks) {
      begin_line();
    } else if (line_clock_ == kLineClocks) {
      line_clock_ = 0;
      ++line_;
      if (line_ == kLines) {
        line_ = 0;
        ++frame_;
      }
    }
  }
}

// The line's characters start: where they come from is settled.
void Ie15Terminal::begin_line() {
  marker_ = (line_ + 1) % kLines % kCellHeight >= kGlyphHeight;
  const int y = line_ - kFirstLine;
  if (y < 0 || y >= kHeight) {
    return;
  }
  const bool blink = frame_ % kBlinkFrames >= kBlinkFrames / 2;
  const bool status_line = y < kCellHeight;
  const bool under = y % kCellHeight >= kGlyphHeight;
  std::uint16_t line = shown_;
  if (!picture_ || (status_line && no_status_) || (under && (!cursor_ || blink))) {
    line |= kBlank;
  }
  if (blink && no_status_) {
    line |= kControls;
  }
  lines_[static_cast<std::size_t>(y)] = line;
}

void Ie15Terminal::receive(std::uint8_t value) {
  from_line_ = value;
  received_ = true;
}

int Ie15Terminal::take_sent() {
  if (sent_at_ < 0 || clock_ < sent_at_) {
    return -1;
  }
  sent_at_ = -1;
  return to_line_;
}

void Ie15Terminal::receive_key(std::uint16_t key) {
  key_ = key;
  key_waits_ = true;
}

bool Ie15Terminal::sound() const {
  constexpr std::int64_t kHalfWave = kClockHz / (2 * kToneHz);
  return beep_ > 0 && (clock_ / kHalfWave) % 2 != 0;
}

void Ie15Terminal::move_pointer(int address) {
  pointer_ = static_cast<std::uint16_t>(address & kAddressMask);
  if (picture_) {
    shown_ = pointer_;
  }
}

std::uint8_t Ie15Terminal::input(int port) {
  switch (port) {
  case kMemory: {
    const std::uint8_t value = memory_[pointer_];
    pointer_ = static_cast<std::uint16_t>((pointer_ + 1) & kAddressMask);
    half_written_ = false;
    return value;
  }
  case kLineReceived:
    return received_ ? 0 : kOn;
  case kLineData:
    received_ = false;
    return from_line_;
  case kLineReady:
    return sent_at_ < 0 ? kOn : 0;
  case kKeyData:
    return static_cast<std::uint8_t>(key_ & 0xFF);
  case kKeyReady:
    return key_waits_ ? 0 : kOn;
  case kSetup:
    return setup_ ? kOn : 0;
  case kKeypad:
    return (key_ & kKeypadKey) != 0 ? kOn : 0;
  case kInterpretControls: // these three are switches on the keyboard
  case kFullDuplex:
  case kOnLine:
    return kOn;
  default:
    return 0xFF;
  }
}

void Ie15Terminal::output(int port, std::uint8_t value) {
  switch (port) {
  case kMemory:
    half_written_ = !half_written_;
    if (!half_written_) {
      memory_[pointer_] = value;
      pointer_ = static_cast<std::uint16_t>((pointer_ + 1) & kAddressMask);
    }
    break;
  case kPointerHigh:
    move_pointer((pointer_ & 0x00F) | (value << 4));
    break;
  case kPointerLow:
    move_pointer((pointer_ & 0xFF0) | (value >> 4));
    break;
  case kPointerUp:
    move_pointer(pointer_ + 1);
    break;
  case kPointerDown:
    move_pointer(pointer_ - 1);
    break;
  case kLineData:
    to_line_ = value;
    sent_at_ = clock_ + kCharacterClocks;
    break;
  case kLineReady:
    beep_ = short_beep_ ? kShortBeep : kLongBeep;
    break;
  case kKeypad:
    key_waits_ = false;
    break;
  default: // the line's speed is what it is
    break;
  }
}

bool Ie15Terminal::flag(int number) const {
  switch (number) {
  case kMarginFlag:
    return line_clock_ < kMarginClocks;
  case kMarkerFlag:
    return marker_;
  case kPictureFlag:
    return line_ >= kFirstLine && line_ < kFirstLine + kHeight;
  case kLatinFlag:
    return latin_;
  default:
    return false;
  }
}

void Ie15Terminal::set_flag(int number, bool on) {
  switch (number) {
  case kMarginFlag:
    picture_ = on;
    break;
  case kMarkerFlag:
    cursor_ = on;
    break;
  case kPictureFlag:
    short_beep_ = on;
    break;
  case kStatusFlag:
    no_status_ = on;
    break;
  case kLatinFlag:
    latin_ = on;
    break;
  default:
    break;
  }
}

void Ie15Terminal::draw(std::span<std::uint8_t> dots) const {
  constexpr std::size_t kOtherShapes = 0x200; // of the characters below a space
  constexpr int kGlyphWidth = 7;
  std::fill(dots.begin(), dots.end(), std::uint8_t{0});
  for (int y = 0; y < kHeight; ++y) {
    const std::uint16_t line = lines_[static_cast<std::size_t>(y)];
    if ((line & kBlank) != 0) {
      continue;
    }
    const auto row = static_cast<std::size_t>(y % kCellHeight % kGlyphHeight);
    std::uint8_t* out = dots.data() + static_cast<std::size_t>(y) * kWidth;
    for (int column = 0; column < kColumns; ++column, out += kCellWidth) {
      const std::uint8_t character = memory_[static_cast<std::size_t>((line + column) & kAddressMask)];
      std::size_t shape = std::size_t{character} * kGlyphHeight + row;
      if (character < ' ') {
        if ((line & kControls) == 0) {
          continue;
        }
        shape |= kOtherShapes;
      }
      const std::uint8_t glyph = characters_[shape];
      for (int dot = 0; dot < kGlyphWidth; ++dot) {
        out[dot] = static_cast<std::uint8_t>((glyph >> (7 - dot)) & 1);
      }
    }
  }
}

void Ie15Terminal::sync_state(emu::StateArchive& archive) {
  archive.section("ie15_terminal", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("lines", std::span(lines_));
    cpu_.sync_state(archive);
    archive.sync("clock", clock_);
    archive.sync("sent_at", sent_at_);
    archive.sync("line", line_);
    archive.sync("line_clock", line_clock_);
    archive.sync("frame", frame_);
    archive.sync("beep", beep_);
    archive.sync("pointer", pointer_);
    archive.sync("shown", shown_);
    archive.sync("half_written", half_written_);
    archive.sync("picture", picture_);
    archive.sync("cursor", cursor_);
    archive.sync("short_beep", short_beep_);
    archive.sync("no_status", no_status_);
    archive.sync("latin", latin_);
    archive.sync("marker", marker_);
    archive.sync("received", received_);
    archive.sync("from_line", from_line_);
    archive.sync("to_line", to_line_);
    archive.sync("key_waits", key_waits_);
    archive.sync("key", key_);
    archive.sync("setup", setup_);
  });
}

} // namespace vitrine::cores::dvk
