// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/sharp/x68k_hdc.cpp (the registers and the commands the X68000 uses)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/sasi.h"

#include "cores/x68000/video.h"

namespace vitrine::cores::x68000 {
namespace {

enum Command : std::uint8_t {
  kTestReady = 0x00,
  kRezero = 0x01,
  kRequestSense = 0x03,
  kFormat = 0x04,
  kFormatTrack = 0x06,
  kRead = 0x08,
  kWrite = 0x0A,
  kSeek = 0x0B,
  kSpecify = 0xC2
};

constexpr std::uint8_t kCheck = 0x02;
constexpr std::uint8_t kNotReady = 0x04;
constexpr std::uint8_t kInvalidCommand = 0x20;
constexpr std::uint8_t kIllegalAddress = 0x21;
constexpr int kTrackBlocks = 33;

constexpr std::int64_t kHandshake = kTicksPerSecond / 1'000'000;
// An average access of the drives of the time, much shortened: the real ones took 80 ms.
constexpr std::int64_t kAccess = kTicksPerSecond / 1000 * 5;

} // namespace

void Sasi::reset() {
  phase_ = Phase::Free;
  request_ = false;
  next_event_ = INT64_MAX;
  sense_.fill(0);
  status_ = 0;
}

std::uint32_t Sasi::block() const {
  return static_cast<std::uint32_t>((command_[1] & 0x1F) << 16 | command_[2] << 8 | command_[3]);
}

bool Sasi::data_request() const { return request_ && (phase_ == Phase::DataIn || phase_ == Phase::DataOut); }

bool Sasi::interrupt() const { return request_ && phase_ == Phase::Status; }

void Sasi::next(std::int64_t time, std::int64_t delay) {
  request_ = false;
  next_event_ = time + delay;
}

void Sasi::run_to(std::int64_t time) {
  if (time >= next_event_) {
    request_ = true;
    next_event_ = INT64_MAX;
  }
}

void Sasi::finish(std::uint8_t status, std::int64_t time) {
  status_ = status;
  phase_ = Phase::Status;
  next(time, kHandshake);
}

std::uint8_t Sasi::read(int reg, std::int64_t time, HardDiskImage* disk) {
  if (reg == 1) {
    // Message, command or status, to the computer, busy, request.
    const bool control = phase_ == Phase::Command || phase_ == Phase::Status || phase_ == Phase::Message;
    const bool inward = phase_ == Phase::DataIn || phase_ == Phase::Status || phase_ == Phase::Message;
    return static_cast<std::uint8_t>((phase_ == Phase::Message ? 0x10 : 0) | (control ? 0x08 : 0) |
                                     (inward ? 0x04 : 0) | (busy() ? 0x02 : 0) | (request_ ? 0x01 : 0));
  }
  if (reg != 0 || !request_) {
    return 0xFF;
  }
  switch (phase_) {
  case Phase::DataIn: {
    const std::uint8_t value = buffer_[static_cast<std::size_t>(position_++)];
    if (position_ < length_) {
      next(time, kHandshake);
    } else if (--blocks_left_ > 0) {
      ++block_;
      position_ = 0;
      if (disk == nullptr || !disk->read(block_, buffer_)) {
        sense_[0] = kIllegalAddress;
        finish(kCheck, time);
      } else {
        next(time, kHandshake);
      }
    } else {
      finish(0, time);
    }
    return value;
  }
  case Phase::Status:
    phase_ = Phase::Message;
    next(time, kHandshake);
    return status_;
  case Phase::Message:
    phase_ = Phase::Free;
    request_ = false;
    return 0;
  default: return 0xFF;
  }
}

void Sasi::write(int reg, std::uint8_t value, std::int64_t time, HardDiskImage* disk) {
  if (reg == 2) {
    reset();
    return;
  }
  if (reg == 3) {
    // Selecting an ID nobody has leaves the bus free.
    if (phase_ == Phase::Free && (value & 1) != 0 && disk != nullptr) {
      phase_ = Phase::Selection;
    }
    return;
  }
  if (reg == 1) {
    if (phase_ == Phase::Selection) {
      phase_ = Phase::Command;
      position_ = 0;
      next(time, kHandshake);
    }
    return;
  }
  if (!request_) {
    return;
  }
  if (phase_ == Phase::Command) {
    command_[static_cast<std::size_t>(position_++)] = value;
    if (position_ < static_cast<int>(command_.size())) {
      next(time, kHandshake);
    } else {
      execute(time, disk);
    }
    return;
  }
  if (phase_ != Phase::DataOut) {
    return;
  }
  buffer_[static_cast<std::size_t>(position_++)] = value;
  if (position_ < length_) {
    next(time, kHandshake);
    return;
  }
  if (command_[0] == kWrite && (disk == nullptr || !disk->write(block_, buffer_))) {
    sense_[0] = kIllegalAddress;
    finish(kCheck, time);
    return;
  }
  position_ = 0;
  ++block_;
  if (--blocks_left_ > 0) {
    next(time, kHandshake);
  } else {
    finish(0, time);
  }
}

void Sasi::execute(std::int64_t time, HardDiskImage* disk) {
  position_ = 0;
  length_ = static_cast<int>(HardDiskImage::kPiece);
  block_ = block();
  blocks_left_ = command_[4] == 0 ? 256 : command_[4];
  if (command_[0] != kRequestSense) {
    sense_.fill(0);
  }
  if ((command_[1] >> 5) != 0 || disk == nullptr) {
    if (command_[0] != kRequestSense) {
      sense_[0] = kNotReady;
      finish(kCheck, time);
      return;
    }
  }
  switch (command_[0]) {
  case kTestReady:
  case kRezero:
  case kSeek: finish(0, time + kAccess); break;
  case kRequestSense:
    std::copy(sense_.begin(), sense_.end(), buffer_.begin());
    length_ = static_cast<int>(sense_.size());
    blocks_left_ = 1;
    phase_ = Phase::DataIn;
    next(time, kHandshake);
    break;
  case kFormat:
  case kFormatTrack: {
    buffer_.fill(0);
    const int count = command_[0] == kFormatTrack ? kTrackBlocks : static_cast<int>(disk->size() / HardDiskImage::kPiece);
    for (int i = 0; i < count; ++i) {
      if (!disk->write(block_ + static_cast<std::uint32_t>(i), buffer_)) {
        break;
      }
    }
    finish(0, time + kAccess);
    break;
  }
  case kRead:
    if (!disk->read(block_, buffer_)) {
      sense_[0] = kIllegalAddress;
      finish(kCheck, time);
      break;
    }
    phase_ = Phase::DataIn;
    next(time, kAccess);
    break;
  case kWrite:
    phase_ = Phase::DataOut;
    next(time, kAccess);
    break;
  case kSpecify:
    // Ten bytes of drive geometry, which an image doesn't need.
    phase_ = Phase::DataOut;
    length_ = 10;
    blocks_left_ = 1;
    next(time, kHandshake);
    break;
  default:
    sense_[0] = kInvalidCommand;
    finish(kCheck, time);
    break;
  }
}

void Sasi::sync_state(emu::StateArchive& archive) {
  archive.section("sasi", 1, [&] {
    archive.sync("phase", phase_);
    archive.sync("request", request_);
    archive.sync("next_event", next_event_);
    archive.sync_array("command", std::span(command_));
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync_array("sense", std::span(sense_));
    archive.sync("position", position_);
    archive.sync("length", length_);
    archive.sync("block", block_);
    archive.sync("blocks_left", blocks_left_);
    archive.sync("status", status_);
  });
}

} // namespace vitrine::cores::x68000
