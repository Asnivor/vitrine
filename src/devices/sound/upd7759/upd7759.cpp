// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Mike Balfour, Howie Cohen, Olivier Galibert, Aaron Giles
// Derived from: MAME @ db241df3f0 src/devices/sound/upd7759.cpp (the states, their lengths and the ADPCM tables)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/upd7759/upd7759.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace vitrine::devices {
namespace {

// What a nibble adds, by the step: its low three bits here, and bit 3 is the sign.
constexpr std::array<std::array<int, 8>, 16> kSteps{{
    {0, 0, 1, 2, 3, 5, 7, 10},
    {0, 1, 2, 3, 4, 6, 8, 13},
    {0, 1, 2, 4, 5, 7, 10, 15},
    {0, 1, 3, 4, 6, 9, 13, 19},
    {0, 2, 3, 5, 8, 11, 15, 23},
    {0, 2, 4, 7, 10, 14, 19, 29},
    {0, 3, 5, 8, 12, 16, 22, 33},
    {1, 4, 7, 10, 15, 20, 29, 43},
    {1, 4, 8, 13, 18, 25, 35, 53},
    {1, 6, 10, 16, 22, 31, 43, 64},
    {2, 7, 12, 19, 27, 37, 51, 76},
    {2, 9, 16, 24, 34, 46, 64, 96},
    {3, 11, 19, 29, 41, 57, 79, 117},
    {4, 13, 24, 36, 50, 69, 96, 143},
    {4, 16, 29, 44, 62, 85, 118, 175},
    {6, 20, 36, 54, 76, 104, 144, 214},
}};

// How the nibble moves the step.
constexpr std::array<int, 8> kStepChanges{-1, -1, 0, 0, 1, 2, 2, 3};
constexpr int kLastStep = 15;

constexpr int kRequestClocks = 21; // how long /DRQ is low
constexpr int kStartClocks = 70;
constexpr int kHeaderClocks = 36;
constexpr int kSilenceClocks = 1024;
constexpr int kSampleClocks = 4;
constexpr int kBlockNibbles = 256;
constexpr std::uint8_t kSlaveMessage = 0x10; // any that the first byte, FF, allows
constexpr int kNever = 1 << 30;
constexpr int kOutputScale = 90; // MAME's mix of the Sega AI: 128 a step at 70%

} // namespace

void Upd7759::reset() {
  state_ = State::Idle;
  after_request_ = State::Idle;
  clocks_left_ = 0;
  clocks_after_request_ = 0;
  slave_ = false;
  slave_pin_ = false;
  request_edge_ = false;
  written_ = 0;
  message_ = 0;
  last_message_ = 0;
  header_ = 0;
  header_seen_ = false;
  rate_ = 0;
  nibbles_left_ = 0;
  repeats_ = 0;
  offset_ = 0;
  repeat_offset_ = 0;
  data_ = 0;
  step_ = 0;
  sample_ = 0;
  phase_ = 0;
}

std::uint8_t Upd7759::rom_byte(std::uint32_t offset) const {
  if (rom_.empty()) {
    return 0;
  }
  const std::size_t address = static_cast<std::size_t>(bank_) * kBankBytes + offset % kBankBytes;
  return rom_[address % rom_.size()];
}

std::uint8_t Upd7759::next_byte() {
  const std::uint8_t value = fetch(offset_);
  ++offset_;
  return value;
}

void Upd7759::write(std::uint8_t value) {
  written_ = value;
  if (state_ == State::Idle && !slave_pin_) {
    slave_ = false;
    state_ = State::Start;
    clocks_left_ = 0;
    phase_ = 0;
  }
}

void Upd7759::set_slave(bool slave) {
  const bool changed = slave != slave_pin_;
  slave_pin_ = slave;
  if (!changed || state_ != State::Idle) {
    return;
  }
  slave_ = slave;
  if (slave) {
    state_ = State::Start;
    clocks_left_ = 0;
    phase_ = 0;
  }
}

int Upd7759::ticks_to_event() const {
  if (state_ == State::Idle) {
    return kNever;
  }
  const std::int64_t needed = static_cast<std::int64_t>(clocks_left_) * ticks_per_second_ - phase_;
  return static_cast<int>(std::max<std::int64_t>((needed + kClockHz - 1) / kClockHz, 0));
}

void Upd7759::run_to(int time, StereoSynth& synth) {
  while (state_ != State::Idle) {
    const int ticks = ticks_to_event();
    if (time_ + ticks > time) {
      phase_ += static_cast<std::int64_t>(time - time_) * kClockHz;
      break;
    }
    time_ += ticks;
    phase_ += static_cast<std::int64_t>(ticks) * kClockHz - static_cast<std::int64_t>(clocks_left_) * ticks_per_second_;
    advance_state();
    output(time_, synth);
  }
  time_ = time;
}

void Upd7759::end_frame(int time, StereoSynth& synth) {
  run_to(time, synth);
  output(std::max(time - 1, 0), synth);
  time_ = 0;
}

// It is silent when it has nothing to say.
void Upd7759::output(int time, StereoSynth& synth) {
  const int sample = state_ == State::Idle ? 0 : sample_;
  const int wanted = std::clamp(sample * kOutputScale * volume_ / 100, -32767, 32767);
  synth.add_delta(static_cast<std::uint32_t>(time), wanted - level_, wanted - level_);
  level_ = wanted;
}

void Upd7759::decode(int nibble) {
  const auto magnitude = static_cast<std::size_t>(nibble & 7);
  const int change = kSteps[static_cast<std::size_t>(step_)][magnitude];
  sample_ += (nibble & 8) != 0 ? -change : change;
  step_ = std::clamp(step_ + kStepChanges[magnitude], 0, kLastStep);
}

// Every byte of a message is asked for, though the chip reads its own ROM when it stands alone, and three of the first
// six aren't used.
void Upd7759::advance_state() {
  bool request = false;
  switch (state_) {
  case State::Idle: return;
  case State::DropRequest:
    request_edge_ = slave_;
    clocks_left_ = clocks_after_request_;
    state_ = after_request_;
    return;
  case State::Start:
    message_ = slave_ ? kSlaveMessage : written_;
    clocks_left_ = kStartClocks;
    state_ = State::FirstRequest;
    break;
  case State::FirstRequest:
    request = true;
    clocks_left_ = 44;
    state_ = State::LastSample;
    break;
  case State::LastSample:
    last_message_ = fetch(0);
    request = true;
    clocks_left_ = 28;
    state_ = message_ > last_message_ ? State::Idle : State::Dummy1;
    break;
  case State::Dummy1:
    request = true;
    clocks_left_ = 32;
    state_ = State::AddressHigh;
    break;
  case State::AddressHigh:
    // The address counts words.
    offset_ = static_cast<std::uint32_t>(fetch(message_ * 2U + 5U)) << 9;
    request = true;
    clocks_left_ = 44;
    state_ = State::AddressLow;
    break;
  case State::AddressLow:
    offset_ |= static_cast<std::uint32_t>(fetch(message_ * 2U + 6U)) << 1;
    request = true;
    clocks_left_ = 36;
    state_ = State::Dummy2;
    break;
  case State::Dummy2:
    ++offset_;
    header_seen_ = false;
    request = true;
    clocks_left_ = 36;
    state_ = State::BlockHeader;
    break;
  case State::BlockHeader:
    read_header();
    request = true;
    break;
  case State::NibbleCount:
    nibbles_left_ = next_byte() + 1;
    request = true;
    clocks_left_ = kHeaderClocks;
    state_ = State::HighNibble;
    break;
  case State::HighNibble:
    data_ = next_byte();
    decode(data_ >> 4);
    request = true;
    clocks_left_ = rate_ * kSampleClocks;
    --nibbles_left_;
    state_ = nibbles_left_ == 0 ? State::BlockHeader : State::LowNibble;
    break;
  case State::LowNibble:
    decode(data_ & 15);
    clocks_left_ = rate_ * kSampleClocks;
    --nibbles_left_;
    state_ = nibbles_left_ == 0 ? State::BlockHeader : State::HighNibble;
    break;
  }
  if (request) {
    after_request_ = state_;
    // A fast sample is over sooner than the pulse.
    clocks_after_request_ = std::max(clocks_left_ - kRequestClocks, 0);
    state_ = State::DropRequest;
    clocks_left_ = kRequestClocks;
  }
}

void Upd7759::read_header() {
  if (repeats_ != 0) {
    --repeats_;
    offset_ = repeat_offset_;
  }
  header_ = next_byte();
  const int low = header_ & 0x3F;
  switch (header_ >> 6) {
  case 0: // silence, or the end
    clocks_left_ = kSilenceClocks * (low + 1);
    state_ = header_ == 0 && header_seen_ ? State::Idle : State::BlockHeader;
    sample_ = 0;
    step_ = 0;
    break;
  case 1:
    rate_ = low + 1;
    nibbles_left_ = kBlockNibbles;
    clocks_left_ = kHeaderClocks;
    state_ = State::HighNibble;
    break;
  case 2:
    rate_ = low + 1;
    clocks_left_ = kHeaderClocks;
    state_ = State::NibbleCount;
    break;
  default:
    repeats_ = (header_ & 7) + 1;
    repeat_offset_ = offset_;
    clocks_left_ = kHeaderClocks;
    state_ = State::BlockHeader;
    break;
  }
  header_seen_ = header_seen_ || header_ != 0;
}

void Upd7759::sync_state(emu::StateArchive& archive) {
  archive.section("upd7759", 1, [&] {
    archive.sync("time", time_);
    archive.sync("phase", phase_);
    archive.sync("level", level_);
    archive.sync("bank", bank_);
    archive.sync("state", state_);
    archive.sync("after_request", after_request_);
    archive.sync("clocks_left", clocks_left_);
    archive.sync("clocks_after_request", clocks_after_request_);
    archive.sync("slave", slave_);
    archive.sync("slave_pin", slave_pin_);
    archive.sync("request_edge", request_edge_);
    archive.sync("written", written_);
    archive.sync("message", message_);
    archive.sync("last_message", last_message_);
    archive.sync("header", header_);
    archive.sync("header_seen", header_seen_);
    archive.sync("rate", rate_);
    archive.sync("nibbles_left", nibbles_left_);
    archive.sync("repeats", repeats_);
    archive.sync("offset", offset_);
    archive.sync("repeat_offset", repeat_offset_);
    archive.sync("data", data_);
    archive.sync("step", step_);
    archive.sync("sample", sample_);
  });
}

} // namespace vitrine::devices
