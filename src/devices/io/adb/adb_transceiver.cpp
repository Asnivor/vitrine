// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0
//               src/mame/apple/macadb.cpp (as of MAME 0.200: the states and the shifting), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/io/adb/adb_transceiver.h"

namespace vitrine::devices {
namespace {

// Times in microseconds. The bus's are its specification's (Guide to the Macintosh Family Hardware, "Apple Desktop
// Bus"): a bit cell of 100, an attention pulse of 800 and its sync of 65, a stop bit and up to 260 of turning round.
// The low half of a clock is short: the VIA says that it is finished at the eighth fall, and the computer turns it
// round for the answer soon after, so the byte must have been taken and the clock be high again by then.
constexpr std::int32_t kClockLow = 40;
constexpr std::int32_t kClockHigh = 160;
constexpr std::int32_t kCommandTime = 800 + 65 + 8 * 100 + 100;
constexpr std::int32_t kDataTime = 200 + 18 * 100;
constexpr std::int32_t kNoAnswer = 260;
constexpr std::int32_t kResetPulse = 3000;
constexpr std::int32_t kPollTime = 11000;

constexpr int kListen = 2;
constexpr int kTalk = 3;
constexpr std::uint8_t kBits = 8;
constexpr bool is_talk(std::uint8_t command) { return ((command >> 2) & 3) == kTalk; }

} // namespace

void AdbTransceiver::reset() {
  phase_ = 0;
  state_ = kIdle;
  shift_ = Shift::kNone;
  half_bits_ = 0;
  command_ = 0;
  last_talk_ = 0;
  size_ = 0;
  position_ = 0;
  listening_ = false;
  service_ = false;
  wanted_ = false;
  wait_ = 0;
  bus_ = 0;
  poll_ = kPollTime;
  clock_ = true;
  data_ = true;
  interrupt_ = false;
}

AdbDevice* AdbTransceiver::find(int address) const {
  for (AdbDevice* device : devices_) {
    if (device != nullptr && device->address() == address) {
      return device;
    }
  }
  return nullptr;
}

bool AdbTransceiver::others_request(const AdbDevice* asked) const {
  for (const AdbDevice* device : devices_) {
    if (device != nullptr && device != asked && device->service_request()) {
      return true;
    }
  }
  return false;
}

void AdbTransceiver::start_shift(Shift direction, std::uint8_t byte) {
  shift_ = direction;
  shift_byte_ = byte;
  half_bits_ = 2 * kBits;
  wait_ = kClockHigh;
}

void AdbTransceiver::set_state(std::uint8_t state) {
  if (state == state_) {
    return;
  }
  state_ = state;
  switch (state) {
  case kCommand:
    interrupt_ = false;
    wanted_ = false;
    listening_ = false;
    start_shift(Shift::kFromComputer, 0);
    break;
  case kEven:
  case kOdd:
    if (listening_) {
      start_shift(Shift::kFromComputer, 0);
    } else {
      wanted_ = true;
    }
    break;
  default:
    interrupt_ = false;
    wanted_ = false;
    listening_ = false;
    poll_ = kPollTime;
    if (is_talk(command_) && size_ != 0 && position_ == 0) { // an answer not fetched comes as a poll's does
      start_shift(Shift::kToComputer, command_);
      wait_ += bus_;
    }
    break;
  }
}

void AdbTransceiver::run_command() {
  AdbDevice* const device = find(command_ >> 4);
  position_ = 0;
  size_ = 0;
  service_ = false;
  bus_ = kCommandTime;
  switch ((command_ >> 2) & 3) {
  case kTalk: {
    last_talk_ = command_;
    const auto reply = device != nullptr ? device->talk(command_ & 3) : std::nullopt;
    if (reply) {
      buffer_ = *reply;
      size_ = static_cast<std::uint8_t>(buffer_.size());
    }
    bus_ += reply ? kDataTime : kNoAnswer;
    service_ = others_request(device);
    break;
  }
  case kListen: listening_ = true; break;
  default:
    if ((command_ & 0x0f) == 0) {
      for (AdbDevice* each : devices_) {
        if (each != nullptr) {
          each->reset();
        }
      }
      bus_ = kResetPulse;
    } else if ((command_ & 0x0f) == 1 && device != nullptr) {
      device->flush();
    }
    break;
  }
}

void AdbTransceiver::shifted() {
  const Shift direction = shift_;
  shift_ = Shift::kNone;
  if (direction != Shift::kFromComputer) {
    return;
  }
  if (state_ == kCommand) {
    command_ = shift_byte_;
    run_command();
  } else if (listening_ && position_ < buffer_.size()) {
    buffer_[position_] = shift_byte_;
    ++position_;
    if (position_ == buffer_.size()) {
      if (AdbDevice* const device = find(command_ >> 4)) {
        device->listen(command_ & 3, buffer_);
      }
      bus_ = kDataTime;
    }
  }
}

// The next byte of the answer; past its end a 0, with /INT low. /INT is low with the second byte too if another device
// asked for service.
void AdbTransceiver::send_next() {
  wanted_ = false;
  std::uint8_t byte = 0;
  if (position_ < size_) {
    byte = buffer_[position_];
    ++position_;
    interrupt_ = service_ && position_ == size_;
  } else {
    const bool second = size_ == 0 && position_ == 1;
    byte = second ? 0xff : 0;
    interrupt_ = !second || service_;
    ++position_;
  }
  start_shift(Shift::kToComputer, byte);
}

// While nothing is asked of it, it repeats the last Talk; when that is answered, or another device asks for service,
// it sends a byte that nobody asked for, and the computer then takes the answer as if it had sent the command.
void AdbTransceiver::poll() {
  poll_ = kPollTime;
  if (last_talk_ == 0) {
    return;
  }
  command_ = last_talk_;
  run_command();
  if (size_ != 0 || service_) {
    interrupt_ = size_ == 0;
    start_shift(Shift::kToComputer, command_);
    wait_ += bus_;
  }
}

void AdbTransceiver::step() {
  if (bus_ > 0) {
    --bus_;
  }
  if (half_bits_ != 0) {
    if (--wait_ > 0) {
      return;
    }
    if (half_bits_ % 2 == 0) {
      if (shift_ == Shift::kToComputer) {
        data_ = (shift_byte_ & 0x80) != 0;
        shift_byte_ = static_cast<std::uint8_t>(shift_byte_ << 1);
      } else {
        data_ = true;
      }
      clock_ = false;
      wait_ = kClockLow;
    } else {
      if (shift_ == Shift::kFromComputer) {
        shift_byte_ = static_cast<std::uint8_t>((shift_byte_ << 1) | (data_in_ ? 1 : 0));
      }
      clock_ = true;
      wait_ = kClockHigh;
    }
    if (--half_bits_ == 0) {
      shifted();
    }
    return;
  }
  if (bus_ > 0) {
    return;
  }
  if (wanted_) {
    send_next();
  } else if (state_ == kIdle && --poll_ <= 0) {
    poll();
  }
}

void AdbTransceiver::advance(int clocks, int frequency, bool data) {
  constexpr std::int64_t kMicroseconds = 1000000;
  data_in_ = data;
  phase_ += clocks * kMicroseconds;
  while (phase_ >= frequency) {
    phase_ -= frequency;
    step();
  }
}

void AdbTransceiver::sync_state(emu::StateArchive& archive) {
  archive.section("AdbTransceiver", 1, [&] {
    archive.sync("Phase", phase_);
    archive.sync("State", state_);
    archive.sync("Shift", shift_);
    archive.sync("ShiftByte", shift_byte_);
    archive.sync("HalfBits", half_bits_);
    archive.sync("Command", command_);
    archive.sync("LastTalk", last_talk_);
    archive.sync_array("Buffer", std::span(buffer_));
    archive.sync("Size", size_);
    archive.sync("Position", position_);
    archive.sync("Listening", listening_);
    archive.sync("Service", service_);
    archive.sync("Wanted", wanted_);
    archive.sync("Wait", wait_);
    archive.sync("Bus", bus_);
    archive.sync("Poll", poll_);
    archive.sync("Clock", clock_);
    archive.sync("Data", data_);
    archive.sync("DataIn", data_in_);
    archive.sync("Interrupt", interrupt_);
    for (AdbDevice* device : devices_) {
      if (device != nullptr) {
        device->sync_state(archive);
      }
    }
  });
}

} // namespace vitrine::devices
