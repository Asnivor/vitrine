// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/elf2/full_basic.h"

#include <algorithm>

namespace vitrine::cores {
namespace {

using devices::AsciiTerminal;

constexpr std::uint8_t kReset = 0x40; // of OUT 5
constexpr std::uint8_t kError = 0x20; // of INP 2
constexpr std::uint8_t kReady = 0x40;
constexpr std::uint8_t kNotDriven = 0x90;

constexpr AsciiTerminal::Inks kInks = {0xFF000000u, 0xFF205430u, 0xFF5CF27Au};
constexpr int kCharacterBits = 10;
constexpr int kEchoCharacters = 3; // how long the terminal's user waits: for a character to go, and its echo to come

} // namespace

FullBasic::FullBasic(std::int64_t clock_hz, std::span<const std::uint8_t> rom, emu::ControllerDefinition& controller)
    : clock_hz_(clock_hz), line_(clock_hz, kBaud), bell_(clock_hz), keyboard_(controller),
      picture_(static_cast<std::size_t>(kWidth) * kHeight, kInks[0]) {
  std::copy_n(rom.begin(), std::min(rom.size(), rom_.size()), rom_.begin());
}

void FullBasic::power_on(std::int64_t clock) {
  chip_ = {};
  chip_cycles_ = clock * devices::Mm57109::kNominalHz / clock_hz_;
  line_.power_on();
  send_after_ = clock;
  terminal_.reset();
  keyboard_.reset(true); // BASIC only knows capitals
  blink_ = 0;
}

void FullBasic::run_chip(std::int64_t clock) {
  const std::int64_t cycles = clock * devices::Mm57109::kNominalHz / clock_hz_;
  chip_.run(static_cast<int>(cycles - chip_cycles_));
  chip_cycles_ = cycles;
}

void FullBasic::write(std::uint8_t value, std::int64_t clock) {
  run_chip(clock);
  const bool reset = (value & kReset) != 0;
  chip_.set_reset(reset);
  if (!reset) {
    chip_.write(value);
  }
}

std::uint8_t FullBasic::read(std::int64_t clock) {
  run_chip(clock);
  chip_.clear_strobe();
  return static_cast<std::uint8_t>(kNotDriven | chip_.output() | (chip_.error() ? kError : 0) |
                                   (chip_.ready() ? kReady : 0));
}

bool FullBasic::flag(std::int64_t clock) {
  run_chip(clock);
  return chip_.strobed() || chip_.error();
}

// ---- the serial line ----
bool FullBasic::LineEnd::take_sent(std::uint8_t& value) {
  if (clock_ < board_.send_after_) {
    return false;
  }
  const auto character = board_.terminal_.take();
  if (character) {
    value = *character;
    board_.send_after_ = clock_ + kEchoCharacters * kCharacterBits * board_.clock_hz_ / kBaud;
  }
  return character.has_value();
}
void FullBasic::LineEnd::receive(std::uint8_t value) {
  // Netronics' own terminal clears its screen at a form feed.
  constexpr std::uint8_t kFormFeed = 0x0C;
  constexpr std::uint8_t kClear = 0x1A; // the ADM-3A's
  board_.terminal_.receive((value & 0x7F) == kFormFeed ? kClear : value);
  board_.send_after_ = std::max(board_.send_after_, clock_ + kCharacterBits * board_.clock_hz_ / kBaud);
}

void FullBasic::run_line(std::int64_t clock) {
  LineEnd end{*this, clock};
  line_.run_to(clock, &end);
}
bool FullBasic::serial_flag(std::int64_t clock) {
  run_line(clock);
  return !line_.input(clock);
}
void FullBasic::q_changed(bool level, std::int64_t clock) {
  LineEnd end{*this, clock};
  line_.set_output(!level, false, clock, &end);
}

// ---- the terminal ----
void FullBasic::sample(const emu::InputFrame& input) {
  const auto character = keyboard_.sample(input);
  if (character && *character < TerminalKeyboard::kUp) { // BASIC has no use for the arrows
    terminal_.send(*character);
  }
}

void FullBasic::end_frame(std::int64_t clock, std::int64_t frame_start, devices::StereoSynth& synth) {
  run_line(clock);
  if (terminal_.take_bell()) {
    bell_.ring(clock);
  }
  bell_.run_to(clock, frame_start, synth);
  constexpr int kBlinkFrames = 32;
  blink_ = (blink_ + 1) % kBlinkFrames;
  std::fill(picture_.begin(), picture_.end(), kInks[0]);
  terminal_.draw(picture_.data() + static_cast<std::ptrdiff_t>(kBorderY) * kWidth + kBorderX, kWidth, kInks,
                 blink_ < kBlinkFrames / 2);
}

emu::VideoView FullBasic::view(bool with_strip) const {
  const int height = with_strip ? kHeight : kTerminalHeight;
  return {picture_.data(), kWidth, height, kWidth, kWidth, height * 480 / AsciiTerminal::kHeight, 1};
}

void FullBasic::sync_state(emu::StateArchive& archive) {
  archive.section("full_basic", 1, [&] {
    chip_.sync_state(archive);
    archive.sync("chip_cycles", chip_cycles_);
    line_.sync_state(archive);
    archive.sync("send_after", send_after_);
    terminal_.sync_state(archive);
    bell_.sync_state(archive);
    keyboard_.sync_state(archive);
    archive.sync("blink", blink_);
  });
}

} // namespace vitrine::cores
