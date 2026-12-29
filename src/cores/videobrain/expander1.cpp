// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/videobrain/expander1.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::videobrain {
namespace {

constexpr std::uint8_t kPlaybackMotor = 0x01;
constexpr std::uint8_t kRecordMotor = 0x02;
constexpr std::uint8_t kPulseUp = 0x04;
constexpr std::uint8_t kFromTape = 0x80;
constexpr std::uint8_t kInterrupt = 0x02;
constexpr std::uint8_t kSerialIn = 0x80; // idle, with nothing plugged in

[[noreturn]] std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/,
                                                            std::string_view /*name*/) {
  throw devices::TapeFormatError("The VideoBrain's tapes are recordings: WAV or CSW.");
}

} // namespace

Expander1::Expander1(std::span<const std::uint8_t> rom, double colour_hz, std::function<void(bool)> interrupt)
    : interrupt_(std::move(interrupt)), playback_({}, no_other_tapes, access_, colour_hz / kClockDivider),
      record_({}, no_other_tapes, access_, colour_hz / kClockDivider, 2) {
  std::copy_n(rom.begin(), std::min(rom.size(), rom_.size()), rom_.begin());
}

void Expander1::attach(SlotBay& bay, emu::ControllerDefinition& controller) {
  playback_.set_slot_number(bay.attach(playback_));
  record_.set_slot_number(bay.attach(record_));
  playback_.add_buttons(controller);
  record_.add_buttons(controller);
}

void Expander1::sample(const emu::InputFrame& input) {
  playback_.sample(input);
  record_.sample(input);
}

void Expander1::power_on() {
  cpu_.scratchpad.fill(0);
  console_lines_ = 0;
  reset();
}

void Expander1::reset() {
  clear_ports();
  timer_.reset();
  cpu_.set_interrupt(false);
  cpu_.reset();
}

void Expander1::clear_ports() {
  write_port(0, 0);
  write_port(1, 0);
  port4_ = 0;
  port5_ = 0;
}

void Expander1::run_to(std::int64_t colour_clock) {
  const std::int64_t end = colour_clock / kClockDivider;
  while (clock_ < end) {
    clock_ += cpu_.step();
    timer_.run_to(clock_);
    cpu_.set_interrupt(timer_.interrupt());
  }
  access_ = clock_;
}

std::uint8_t Expander1::read_port(std::uint8_t port) {
  access_ = clock_ + cpu_.elapsed();
  switch (port) {
  case 0:
    return static_cast<std::uint8_t>(port0_ | (playback_.ear() ? kFromTape : 0));
  case 1:
    return static_cast<std::uint8_t>(port1_ | (console_lines_ & 1) | (console_lines_ >> 1 & 1) << 7);
  case 4:
    return static_cast<std::uint8_t>(port4_ | kSerialIn);
  case 5:
    return static_cast<std::uint8_t>(port5_ | kSerialIn);
  case 6:
    return devices::Mk3870Timer::read_control();
  case 7:
    return timer_.read_timer(access_);
  default:
    return 0;
  }
}

void Expander1::write_port(std::uint8_t port, std::uint8_t value) {
  access_ = clock_ + cpu_.elapsed();
  switch (port) {
  case 0:
    port0_ = value;
    playback_.motor((value & kPlaybackMotor) != 0);
    record_.motor((value & kRecordMotor) != 0);
    record_.output((value & kPulseUp) != 0);
    break;
  case 1:
    port1_ = value;
    interrupt_((value & kInterrupt) != 0);
    break;
  case 4:
    port4_ = value;
    break;
  case 5:
    port5_ = value;
    break;
  case 6:
    timer_.write_control(value, access_);
    break;
  case 7:
    timer_.write_timer(value, access_);
    break;
  default:
    break;
  }
}

emu::TapeDeckStatus::Controls Expander1::controls() const {
  Controls controls = shown().controls();
  if (&shown() == &playback_) {
    controls.record.clear(); // nothing is wired to its microphone socket
  }
  return controls;
}

void Expander1::sync_state(emu::StateArchive& archive) {
  archive.section("expander1", 1, [&] {
    cpu_.sync_state(archive);
    timer_.sync_state(archive);
    archive.sync("clock", clock_);
    archive.sync("access", access_);
    archive.sync("port0", port0_);
    archive.sync("port1", port1_);
    archive.sync("port4", port4_);
    archive.sync("port5", port5_);
    archive.sync("console_lines", console_lines_);
    playback_.sync_state(archive);
    record_.sync_state(archive);
  });
  interrupt_((port1_ & kInterrupt) != 0);
}

} // namespace vitrine::cores::videobrain
