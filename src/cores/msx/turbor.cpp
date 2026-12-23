// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/msx/turbor.h"

#include <algorithm>
#include <climits>

namespace vitrine::cores::msx {

namespace {
constexpr std::int64_t kCpuHz = 3'579'545;
constexpr std::int64_t kCounterDivider = 14; // 255,682 Hz
constexpr std::int64_t kPcmHz = 15'750;
constexpr std::int64_t kTimerHz = 4'000'000;

constexpr std::int64_t pcm_tick(std::int64_t cycle) { return cycle * kPcmHz / kCpuHz; }
// The first cycle of a tick.
constexpr std::int64_t pcm_time(std::int64_t tick) { return (tick * kCpuHz + kPcmHz - 1) / kPcmHz; }
} // namespace

// ---- the S1990 ----

void S1990::reset(std::int64_t now) {
  registers_.fill(0);
  registers_[6] = 0x60; // the Z80, with the ROMs
  selected_ = 0;
  counter_start_ = now;
}

std::uint8_t S1990::read() const {
  if (selected_ == 5) {
    return firmware_switch ? 0x40 : 0x00;
  }
  return registers_[selected_];
}

std::uint8_t S1990::counter(int half, std::int64_t now) const {
  return static_cast<std::uint8_t>(((now - counter_start_) / kCounterDivider) >> (8 * half));
}

void S1990::sync_state(emu::StateArchive& archive) {
  archive.section("s1990", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("selected", selected_);
    archive.sync("counter_start", counter_start_);
  });
}

// ---- the PCM converter ----

void Pcm::reset(std::int64_t now, std::int64_t frame_base, devices::StereoSynth& synth) {
  data_ = 0x80;
  control_ = 0;
  pending_ = false;
  written_ = pcm_tick(now);
  convert(now, frame_base, synth);
}

void Pcm::convert(std::int64_t time, std::int64_t frame_base, devices::StereoSynth& synth) {
  output_ = data_;
  const int level = (output_ - 0x80) * gain_;
  if (level != level_) {
    const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(time - frame_base, 0));
    synth.add_delta(at, level - level_, level - level_);
    level_ = level;
  }
}

void Pcm::run_to(std::int64_t now, std::int64_t frame_base, devices::StereoSynth& synth) {
  if (pending_ && pcm_time(written_ + 1) <= now) {
    pending_ = false;
    convert(pcm_time(written_ + 1), frame_base, synth);
  }
}

void Pcm::write_data(std::uint8_t value, std::int64_t now, std::int64_t frame_base, devices::StereoSynth& synth) {
  run_to(now, frame_base, synth);
  data_ = value;
  written_ = pcm_tick(now);
  // Bit 0 of the control register: at once, or at the counter's next step, so that samples keep an even time.
  if ((control_ & 0x01) != 0) {
    pending_ = false;
    convert(now, frame_base, synth);
  } else {
    pending_ = true;
  }
}

void Pcm::write_control(std::uint8_t value, std::int64_t now, std::int64_t frame_base, devices::StereoSynth& synth) {
  run_to(now, frame_base, synth);
  control_ = value & 0x1F;
  if ((control_ & 0x01) != 0 && pending_) {
    pending_ = false;
    convert(now, frame_base, synth);
  }
}

std::uint8_t Pcm::counter(std::int64_t now) const { return static_cast<std::uint8_t>((pcm_tick(now) - written_) & 3); }

std::uint8_t Pcm::status() const {
  // The comparator (bit 7): the silent input, at the middle of the range, against the converter.
  return static_cast<std::uint8_t>(control_ | (data_ <= 0x80 ? 0x80 : 0x00));
}

void Pcm::sync_state(emu::StateArchive& archive) {
  archive.section("pcm", 1, [&] {
    archive.sync("data", data_);
    archive.sync("output", output_);
    archive.sync("control", control_);
    archive.sync("pending", pending_);
    archive.sync("written", written_);
    archive.sync("level", level_);
  });
}

// ---- Panasonic's mapper ----

void FirmwareMapper::reset() {
  banks_.fill(0);
  high_ = 0;
  control_ = 0;
}

bool FirmwareMapper::read(std::uint16_t address, std::uint8_t& value) const {
  // Bit 2 of the control register shows the bank numbers, bit 4 their ninth bits.
  if (address >= 0x7FF0 && address <= 0x7FF7 && (control_ & 0x04) != 0) {
    value = static_cast<std::uint8_t>(banks_[address & 7u]);
    return true;
  }
  if (address == 0x7FF8 && (control_ & 0x10) != 0) {
    value = high_;
    return true;
  }
  return false;
}

void FirmwareMapper::set(std::size_t window, std::uint8_t value) {
  const int high = (control_ & 0x10) != 0 ? (high_ >> window) & 1 : 0;
  banks_[window] = static_cast<std::uint16_t>((high << 8) | value);
}

bool FirmwareMapper::write(std::uint16_t address, std::uint8_t value) {
  if (address >= 0x6000 && address <= 0x7C00 && (address & 0x3FF) == 0) {
    // The windows' registers, those of windows 5 and 6 the other way round.
    static constexpr std::array<std::uint8_t, 8> kWindow = {0, 1, 2, 3, 4, 6, 5, 7};
    set(kWindow[(address >> 10) & 7u], value);
    return true;
  }
  if (address != 0x7FF8 && address != 0x7FF9) {
    return false;
  }
  (address == 0x7FF8 ? high_ : control_) = value;
  for (std::size_t window = 0; window < banks_.size(); ++window) {
    set(window, static_cast<std::uint8_t>(banks_[window]));
  }
  return true;
}

void FirmwareMapper::sync_state(emu::StateArchive& archive) {
  archive.section("firmware_mapper", 1, [&] {
    archive.sync_array("banks", std::span(banks_));
    archive.sync("high", high_);
    archive.sync("control", control_);
  });
}

// ---- the FS-A1GT's MIDI ----

void MidiInterface::reset(std::int64_t now) {
  usart_.reset();
  timer_.reset();
  for (int channel = 0; channel < 3; ++channel) {
    timer_.gate(channel, true);
  }
  timer_latch_ = false;
  clock_ = now * kTimerHz / kCpuHz;
}

void MidiInterface::keep_sent() {
  if (const int byte = usart_.take_sent(); byte >= 0 && sent_.size() < kRoom) {
    const auto time = static_cast<std::uint64_t>(clock_ / (kTimerHz / 1'000'000));
    sent_.push_back({time, static_cast<std::uint8_t>(byte)});
  }
}

void MidiInterface::run_to(std::int64_t now) {
  // In steps shorter than a character, so that none is missed.
  static constexpr std::int64_t kStep = 1000;
  const std::int64_t target = now * kTimerHz / kCpuHz;
  while (clock_ < target) {
    const int clocks = static_cast<int>(std::min(kStep, target - clock_));
    clock_ += clocks;
    usart_clock_ += timer_.clock(0, clocks);
    usart_.run_to(usart_clock_);
    keep_sent();
    if (const int ticks = timer_.clock(2, clocks); ticks > 0) {
      timer_latch_ = true;
      timer_.clock(1, ticks);
    }
  }
}

std::int64_t MidiInterface::next_event() const {
  const int clocks = timer_.clocks_to_change(2);
  if (clocks == INT_MAX) {
    return INT64_MAX;
  }
  return ((clock_ + std::max(clocks, 1)) * kCpuHz + kTimerHz - 1) / kTimerHz;
}

bool MidiInterface::interrupt() const {
  const int command = usart_.command();
  return (timer_latch_ && (command & devices::I8251::kDataTerminalReady) != 0) ||
         (usart_.receive_ready() && (command & devices::I8251::kRequestToSend) != 0);
}

std::uint8_t MidiInterface::read(int port, std::int64_t now) {
  run_to(now);
  switch (port) {
  case 0xE8:
    return usart_.read_data();
  case 0xE9:
    usart_.set_data_set_ready(timer_latch_ && (usart_.command() & devices::I8251::kDataTerminalReady) != 0);
    return usart_.status();
  case 0xEC:
  case 0xED:
  case 0xEE:
  case 0xEF:
    return timer_.read(port & 3);
  default:
    return 0xFF;
  }
}

void MidiInterface::write(int port, std::uint8_t value, std::int64_t now) {
  run_to(now);
  switch (port) {
  case 0xE8:
    usart_.write_data(value);
    break;
  case 0xE9:
    usart_.write_control(value);
    break;
  case 0xEA:
    timer_latch_ = false;
    break;
  case 0xEC:
  case 0xED:
  case 0xEE:
  case 0xEF:
    timer_.write(port & 3, value);
    break;
  default:
    break;
  }
}

void MidiInterface::sync_state(emu::StateArchive& archive) {
  archive.section("midi", 1, [&] {
    usart_.sync_state(archive);
    timer_.sync_state(archive);
    archive.sync("timer_latch", timer_latch_);
    archive.sync("clock", clock_);
    archive.sync("usart_clock", usart_clock_);
  });
}

} // namespace vitrine::cores::msx
