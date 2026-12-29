// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/cdislavehle.cpp, Copyright (c) Ryan Holtz

#include "cores/cdi/slave.h"

#include <algorithm>

namespace vitrine::cores::cdi {

namespace {

// The channels.
constexpr std::size_t kPointer = 0;
constexpr std::size_t kDisplay = 1;
constexpr std::size_t kSound = 2;
constexpr std::size_t kQuestions = 3;

constexpr std::uint8_t kDiscStatus = 0xB0;
constexpr std::uint8_t kDiscBase = 0xB1;
constexpr std::uint8_t kPlacePointer = 0xC0; // and all above it
constexpr std::uint8_t kPointerMoved = 0xF7;

} // namespace

void Slave::reset() {
  answers_ = {};
  interrupt_ = false;
  interrupt_left_ = 0;
  x_ = 0;
  y_ = 0;
  buttons_ = 0;
  has_told_ = false;
  forget_command();
}

void Slave::forget_command() {
  command_ = {};
  received_ = 0;
  wanted_ = 0;
}

void Slave::run(int cycles) {
  if (interrupt_left_ > 0) {
    interrupt_left_ -= cycles;
    if (interrupt_left_ <= 0) {
      interrupt_left_ = 0;
      interrupt_ = true;
    }
  }
}

void Slave::answer(std::size_t channel, std::initializer_list<std::uint8_t> bytes, std::uint8_t command,
                   std::optional<int> delay) {
  Answer& out = answers_[channel];
  out = {};
  std::ranges::copy(bytes, out.bytes.begin());
  out.left = static_cast<std::uint8_t>(bytes.size());
  out.command = command;
  interrupt_left_ = delay.value_or(0);
}

void Slave::poll(int right, int down, unsigned buttons) {
  constexpr int kRight = 767;
  constexpr int kBottom = 559;
  if (has_told_ && right == 0 && down == 0 && buttons == buttons_) {
    return;
  }
  has_told_ = true;
  buttons_ = static_cast<std::uint8_t>(buttons);
  x_ = std::clamp(x_ + right, 0, kRight);
  y_ = std::clamp(y_ + down, 0, kBottom);
  const unsigned lines = 1U | (buttons & 3U) << 1;
  answer(kPointer,
         {static_cast<std::uint8_t>(x_ >> 7 | static_cast<int>(lines << 3)), static_cast<std::uint8_t>(x_ & 0x7F),
          static_cast<std::uint8_t>(y_ >> 7), static_cast<std::uint8_t>(y_ & 0x7F)},
         kPointerMoved, std::nullopt);
  interrupt_ = true;
}

std::uint8_t Slave::peek(std::size_t channel) const {
  const Answer& answer = answers_[channel];
  return answer.left != 0 ? answer.bytes[answer.at] : std::uint8_t{0xFF};
}

std::uint8_t Slave::read(std::size_t channel) {
  const std::uint8_t value = peek(channel);
  Answer& answer = answers_[channel];
  if (answer.left == 0) {
    return value;
  }
  constexpr std::array<std::uint8_t, 6> kWithInterrupt = {kDiscStatus, kDiscBase, 0xF0, 0xF3, 0xF4, kPointerMoved};
  if (answer.at == 0 && std::ranges::find(kWithInterrupt, answer.command) != kWithInterrupt.end()) {
    interrupt_ = false;
  }
  ++answer.at;
  if (--answer.left == 0) {
    answer = {};
  }
  return value;
}

Slave::Request Slave::write(std::size_t channel, std::uint8_t value) {
  if (channel == kDisplay && received_ == 0) {
    forget_command();
    return Request::None;
  }
  command_[received_] = value;
  received_ = static_cast<std::uint8_t>((received_ + 1) % kLongest);
  switch (channel) {
  case kPointer:
    place_pointer();
    return Request::None;
  case kDisplay:
    if (received_ == wanted_ || received_ == 0) {
      forget_command(); // sixteen signs' segments, which are not shown
    }
    return Request::None;
  case kSound:
    return sound_command();
  default:
    ask();
    return Request::None;
  }
}

void Slave::place_pointer() {
  constexpr std::uint8_t kBytes = 3;
  if (command_[0] < kPlacePointer) {
    if (received_ == 1) {
      received_ = 0;
    }
    return;
  }
  if (received_ == kBytes) {
    x_ = (command_[1] & 0x70) << 3 | (command_[2] & 0x7F);
    y_ = (command_[1] & 0x0F) << 6 | (command_[0] & 0x3F);
    forget_command();
  }
}

Slave::Request Slave::sound_command() {
  const std::uint8_t command = command_[0];
  if (received_ != 1) {
    if (received_ != wanted_ && received_ != 0) {
      return Request::None;
    }
    if (command >= 0xC0 && command < 0xD0) {
      received_ = 0;
      wanted_ = 0;
      return Request::Attenuate;
    }
    forget_command();
    return Request::None;
  }
  switch (command) {
  case 0x82:
    received_ = 0;
    return Request::Mute;
  case 0x83:
    received_ = 0;
    return Request::Unmute;
  case 0x8A:
    received_ = 0;
    return Request::Reset;
  case 0xF0: // for the display; its bytes follow on the display's channel
    wanted_ = kLongest;
    return Request::None;
  default:
    if (command >= 0xC0 && command < 0xD0) {
      wanted_ = 5;
    } else {
      forget_command();
    }
    return Request::None;
  }
}

std::array<std::uint8_t, 4> Slave::attenuation() const {
  // In steps of a decibel.
  constexpr std::array<std::uint8_t, 45> kLevels = {
      0xFF, 0xE4, 0xCB, 0xB5, 0xA2, 0x90, 0x80, 0x72, 0x66, 0x5B, 0x51, 0x48, 0x40, 0x39, 0x33,
      0x2E, 0x29, 0x24, 0x20, 0x1D, 0x1A, 0x17, 0x14, 0x12, 0x10, 0x0E, 0x0D, 0x0B, 0x0A, 0x09,
      0x08, 0x07, 0x06, 0x06, 0x05, 0x05, 0x04, 0x04, 0x03, 0x03, 0x03, 0x02, 0x02, 0x02, 0x02};
  std::array<std::uint8_t, 4> levels{};
  for (std::size_t way = 0; way < levels.size(); ++way) {
    const std::uint8_t step = command_[way + 1];
    levels[way] = step < kLevels.size() ? kLevels[step] : std::uint8_t{0};
  }
  return levels;
}

void Slave::ask() {
  const int soon = clock_hz_ / 10'000;
  const std::uint8_t question = command_[0];
  if (received_ != 1) {
    if (received_ == wanted_ || received_ == 0) {
      if (question == kDiscStatus) {
        answer(kQuestions, {kDiscStatus, 0, static_cast<std::uint8_t>(disc_), 0x15}, kDiscStatus, clock_hz_ / 4);
      }
      forget_command();
    }
    return;
  }
  switch (question) {
  case 0x80: // two whose meaning isn't known
  case 0x81:
  case kDiscStatus:
  case kDiscBase:
    wanted_ = 4;
    return;
  case 0xF0: // its program's version
    answer(kSound, {question, 0x20, 0x20}, question, soon);
    break;
  case 0xF3: // the kind of the pointing device: one that tells how far it moved
    answer(kSound, {question, 1}, question, soon);
    break;
  case 0xF4: // whether the service plug is in
    answer(kSound, {question, 0}, question, soon);
    break;
  case 0xF6: // the television's standard, without an interrupt
    answer(kSound, {question, static_cast<std::uint8_t>(is_ntsc_ ? 1 : 2)}, question, std::nullopt);
    break;
  default:
    break;
  }
  forget_command();
}

void Slave::sync_state(emu::StateArchive& archive) {
  archive.section("cdi_slave", 1, [&] {
    for (Answer& answer : answers_) {
      archive.sync_array("bytes", std::span(answer.bytes));
      archive.sync("at", answer.at);
      archive.sync("left", answer.left);
      archive.sync("command", answer.command);
    }
    archive.sync("interrupt", interrupt_);
    archive.sync("interrupt_left", interrupt_left_);
    archive.sync_array("command", std::span(command_));
    archive.sync("received", received_);
    archive.sync("wanted", wanted_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("buttons", buttons_);
    archive.sync("has_told", has_told_);
  });
}

} // namespace vitrine::cores::cdi
