// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) 1999-2025, NP2 developer team
// Derived from: Neko Project II kai @ 5939e0c6d5 cbus/sasiio.c
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/sasi.h"

#include "cores/pc98/clock.h"

#include <algorithm>
#include <string_view>

namespace vitrine::cores::pc98 {
namespace {

// Port 82, written.
constexpr int kReset = 0x08;
constexpr int kNoSwitches = 0x40;

// Port 82, read.
constexpr int kInterrupt = 0x01;
constexpr int kInput = 0x04;
constexpr int kCommandOrStatus = 0x08;
constexpr int kMessage = 0x10;
constexpr int kBusy = 0x20;
constexpr int kRequest = 0x80;

constexpr int kCommandBytes = 6;
constexpr int kParameterBytes = 10;
constexpr int kSenseBytes = 4;

// The drives' errors: no drive, and an address that isn't there.
constexpr int kNotReady = 0x7F;
constexpr int kBadAddress = 0x0F;

// A drive of the middle eighties: a seek, a sector at 5 Mbit/s, and the controller's own time.
constexpr std::int64_t kSeek = 25 * kMillisecond;
constexpr std::int64_t kSector = 500 * kMicrosecond;
constexpr std::int64_t kFinish = 400 * kMicrosecond;

} // namespace

void Sasi::reset() {
  phase_ = Phase::Free;
  ready_ = false;
  ending_ = false;
  interrupt_ = false;
  event_ = INT64_MAX;
  control_ = 0;
  error_ = 0;
  position_ = 0;
}

std::uint8_t Sasi::switches() const {
  // The types of drives 1 and 2, three bits each; 7 is no drive.
  const auto type = [&](std::size_t i) {
    const int type = disks_[i] != nullptr ? disks_[i]->sasi_type() : -1;
    return type < 0 ? 7 : type;
  };
  return static_cast<std::uint8_t>(type(0) << 3 | type(1));
}

bool Sasi::data_request() const {
  return ready_ && (control_ & kDmaEnable) != 0 && (phase_ == Phase::Read || phase_ == Phase::Write);
}

void Sasi::run_to(std::int64_t time) {
  if (time < event_) {
    return;
  }
  event_ = INT64_MAX;
  if (ending_) {
    ending_ = false;
    phase_ = Phase::Status;
    interrupt_ = true;
  }
  ready_ = true;
}

void Sasi::start(Phase phase, std::int64_t time) {
  phase_ = phase;
  position_ = 0;
  ready_ = false;
  event_ = time;
}

void Sasi::finish(int error, std::int64_t time) {
  error_ = static_cast<std::uint8_t>(error);
  ending_ = true;
  ready_ = false;
  event_ = time + kFinish;
}

// ---- commands ----

bool Sasi::in_range() {
  return disk() != nullptr && disk()->sector_bytes() == kSectorBytes && block_ < disk()->blocks();
}

void Sasi::execute(std::int64_t time) {
  drive_ = command_[1] >> 5 & 1;
  const auto address = static_cast<std::uint32_t>((command_[1] & 0x1F) << 16 | command_[2] << 8 | command_[3]);
  switch (command_[0]) {
  case 0x00:
    finish(disk() != nullptr ? 0 : kNotReady, time);
    break;   // test drive ready
  case 0x01: // recalibrate
    block_ = 0;
    finish(disk() != nullptr ? 0 : kNotReady, time + kSeek);
    break;
  case 0x03: // request sense
    start(Phase::Reply, time);
    reply_bytes_ = kSenseBytes;
    buffer_[0] = error_;
    buffer_[1] = static_cast<std::uint8_t>(drive_ << 5 | (block_ >> 16 & 0x1F));
    buffer_[2] = static_cast<std::uint8_t>(block_ >> 8);
    buffer_[3] = static_cast<std::uint8_t>(block_);
    error_ = 0;
    break;
  case 0x06: // format a track
    block_ = address;
    if (in_range()) {
      buffer_.fill(0xE5);
      const std::uint32_t end = std::min(block_ + static_cast<std::uint32_t>(disk()->sectors()), disk()->blocks());
      for (std::uint32_t block = block_; block < end; ++block) {
        disk()->write_block(block, buffer_);
      }
      finish(0, time + kSeek);
    } else {
      finish(kBadAddress, time);
    }
    break;
  case 0x08: // read
  case 0x0A: // write
    block_ = address;
    blocks_left_ = command_[4] == 0 ? 256 : command_[4];
    if (!in_range()) {
      finish(disk() != nullptr ? kBadAddress : kNotReady, time);
      break;
    }
    start(command_[0] == 0x08 ? Phase::Read : Phase::Write, time + kSeek);
    if (phase_ == Phase::Read) {
      disk()->read_block(block_, buffer_);
    }
    break;
  case 0x0B: // seek
    block_ = address;
    finish(0, time + kSeek);
    break;
  case 0x12: { // who it is: the FS's BIOS stops unless its drives are NEC's
    static constexpr std::string_view kName = "NEC     ";
    start(Phase::Reply, time);
    reply_bytes_ = command_[4] == 0 ? kSectorBytes : command_[4];
    buffer_.fill(0);
    std::ranges::copy(kName, buffer_.begin() + 8);
    break;
  }
  case 0xC2:
    start(Phase::Parameters, time);
    break; // the drive's shape, which it knows
  default:
    finish(0, time);
    break;
  }
}

// A sector has been through.
void Sasi::step(std::int64_t time) {
  ++block_;
  if (--blocks_left_ == 0) {
    finish(0, time);
    return;
  }
  if (!in_range()) {
    finish(kBadAddress, time);
    return;
  }
  start(phase_, time + kSector);
  if (phase_ == Phase::Read) {
    disk()->read_block(block_, buffer_);
  }
}

std::uint8_t Sasi::take_data(std::int64_t time) {
  if (phase_ != Phase::Read || !ready_) {
    return 0;
  }
  const std::uint8_t value = buffer_[static_cast<std::size_t>(position_)];
  if (++position_ == kSectorBytes) {
    step(time);
  }
  return value;
}

void Sasi::put_data(std::uint8_t value, std::int64_t time) {
  if (phase_ != Phase::Write || !ready_) {
    return;
  }
  buffer_[static_cast<std::size_t>(position_)] = value;
  if (++position_ == kSectorBytes) {
    disk()->write_block(block_, buffer_);
    step(time);
  }
}

void Sasi::terminal_count(std::int64_t time) {
  while (ready_ && position_ != 0 && phase_ == Phase::Read) {
    (void)take_data(time);
  }
  while (ready_ && position_ != 0 && phase_ == Phase::Write) {
    put_data(0, time);
  }
}

// ---- ports ----

std::uint8_t Sasi::read(int port, std::int64_t time) {
  run_to(time);
  if (port == 0x82) {
    if ((control_ & kNoSwitches) == 0) {
      return switches();
    }
    int value = interrupt_ ? kInterrupt : 0;
    interrupt_ = false;
    if (phase_ != Phase::Free) {
      value |= kBusy | (ready_ ? kRequest : 0);
    }
    switch (phase_) {
    case Phase::Command:
      value |= kCommandOrStatus;
      break;
    case Phase::Read:
    case Phase::Reply:
      value |= kInput;
      break;
    case Phase::Status:
      value |= kCommandOrStatus | kInput;
      break;
    case Phase::Message:
      value |= kMessage | kCommandOrStatus | kInput;
      break;
    default:
      break;
    }
    return static_cast<std::uint8_t>(value);
  }
  switch (phase_) {
  case Phase::Read:
    return take_data(time);
  case Phase::Reply: {
    const std::uint8_t value = buffer_[static_cast<std::size_t>(position_)];
    if (++position_ == reply_bytes_) {
      finish(0, time);
    }
    return value;
  }
  case Phase::Status:
    phase_ = Phase::Message;
    return error_ != 0 ? 0x02 : 0x00;
  case Phase::Message:
    phase_ = Phase::Free;
    ready_ = false;
    return 0;
  default:
    return 0;
  }
}

void Sasi::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  if (port == 0x82) {
    const int falling = control_ & ~value;
    control_ = value;
    if ((falling & kReset) != 0) {
      reset();
      control_ = value;
    }
    return;
  }
  switch (phase_) {
  case Phase::Free:
    if (value == 1) { // the controller's place on the bus
      start(Phase::Command, time);
      run_to(time);
    }
    break;
  case Phase::Command:
  case Phase::Parameters: {
    if (ending_) {
      break;
    }
    const int wanted = phase_ == Phase::Command ? kCommandBytes : kParameterBytes;
    command_[static_cast<std::size_t>(position_)] = value;
    if (++position_ == wanted) {
      if (phase_ == Phase::Command) {
        execute(time);
      } else {
        finish(0, time);
      }
    }
    break;
  }
  case Phase::Write:
    put_data(value, time);
    break;
  default:
    break;
  }
}

void Sasi::sync_state(emu::StateArchive& archive) {
  archive.section("sasi", 1, [&] {
    archive.sync("phase", phase_);
    archive.sync("ready", ready_);
    archive.sync("ending", ending_);
    archive.sync("interrupt", interrupt_);
    archive.sync("event", event_);
    archive.sync("control", control_);
    archive.sync_array("command", std::span(command_));
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("reply_bytes", reply_bytes_);
    archive.sync("drive", drive_);
    archive.sync("block", block_);
    archive.sync("blocks_left", blocks_left_);
    archive.sync("error", error_);
  });
}

} // namespace vitrine::cores::pc98
