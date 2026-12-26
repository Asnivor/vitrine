// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/xt_fixed_disk/xt_fixed_disk.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::devices {
namespace {

// The status port at 321h.
constexpr std::uint8_t kRequest = 0x01;
constexpr std::uint8_t kToComputer = 0x02;
constexpr std::uint8_t kCommandOrStatus = 0x04;
constexpr std::uint8_t kBusyBit = 0x08;
constexpr std::uint8_t kDmaRequest = 0x10;
constexpr std::uint8_t kInterruptBit = 0x20;

enum Command : std::uint8_t {
  kTestReady = 0x00,
  kRecalibrate = 0x01,
  kRequestSense = 0x03,
  kFormatDrive = 0x04,
  kVerify = 0x05,
  kFormatTrack = 0x06,
  kFormatBadTrack = 0x07,
  kRead = 0x08,
  kWrite = 0x0A,
  kSeek = 0x0B,
  kInitialize = 0x0C,
  kReadBurstLength = 0x0D,
  kReadBuffer = 0x0E,
  kWriteBuffer = 0x0F,
  kRamDiagnostic = 0xE0,
  kDriveDiagnostic = 0xE3,
  kControllerDiagnostic = 0xE4,
};

// Error codes, with the bit that says an address goes with them.
constexpr std::uint8_t kNoError = 0x00;
constexpr std::uint8_t kNotReady = 0x04;
constexpr std::uint8_t kNoSector = 0x14;
constexpr std::uint8_t kBadCommand = 0x20;
constexpr std::uint8_t kBadAddress = 0x21;
constexpr std::uint8_t kAddressValid = 0x80;

// An ST-412's: 3 ms a track with buffered steps bunched, 15 ms to settle, 3,600 rpm. A track laid out with an
// interleave of three gives the computer time to take each sector.
constexpr std::int64_t kCommandTime = 200;
constexpr std::int64_t kDataWait = 50; // assumed: from a command to asking for its data, or offering it
constexpr std::int64_t kSettleTime = 15'000;
constexpr std::int64_t kStepTime = 100;
constexpr std::int64_t kHalfTurn = 8'333;
constexpr std::int64_t kSectorTime = 3 * 16'667 / 17;
constexpr std::int64_t kTrackTime = 16'667;
constexpr std::uint8_t kFormatFill = 0x6C;
constexpr std::uint8_t kBurstLength = 11;

} // namespace

void XtFixedDisk::reset() {
  phase_ = Phase::kIdle;
  mask_ = 0;
  received_ = 0;
  interrupt_ = false;
  failed_ = false;
  pending_finish_ = false;
  pending_data_ = false;
  sense_.fill(0);
  event_ = kNever;
}

std::uint8_t XtFixedDisk::peek(int port) const {
  switch (port & 3) {
  case 1: {
    int status = interrupt_ ? kInterruptBit : 0;
    switch (phase_) {
    case Phase::kIdle:
      break;
    case Phase::kCommand:
      // A drive's shape, after the command's own six bytes, is data. The adapter's ROM of 1985 waits to see that.
      // IBM's of 1982, and the BIOSes that have its program, want no request at first.
      status |= kBusyBit | (event_ == kNever ? kRequest : 0) | (received_ < kCommandBytes ? kCommandOrStatus : 0);
      break;
    case Phase::kBusy:
      status |= kBusyBit;
      break;
    case Phase::kData:
      status |= kBusyBit | kRequest | (writing_ ? 0 : kToComputer) | ((mask_ & kDmaEnable) != 0 ? kDmaRequest : 0);
      break;
    case Phase::kStatus:
      status |= kBusyBit | kRequest | kToComputer | kCommandOrStatus;
      break;
    }
    return static_cast<std::uint8_t>(status);
  }
  case 2:
    return switches_;
  default:
    return 0xFF;
  }
}

std::uint8_t XtFixedDisk::read(int port, std::int64_t time) {
  if ((port & 3) != 0) {
    return peek(port);
  }
  if (phase_ == Phase::kStatus) {
    phase_ = Phase::kIdle;
    interrupt_ = false;
    return static_cast<std::uint8_t>((failed_ ? 0x02 : 0) | drive_ << 5);
  }
  return phase_ == Phase::kData && !writing_ ? take_data(time) : std::uint8_t{0xFF};
}

void XtFixedDisk::write(int port, std::uint8_t value, std::int64_t time) {
  switch (port & 3) {
  case 1:
    reset();
    return;
  case 2:
    if (phase_ == Phase::kCommand) {
      event_ = kNever;
    }
    phase_ = Phase::kCommand;
    received_ = 0;
    expected_ = kCommandBytes;
    return;
  case 3:
    mask_ = value & 3;
    return;
  default:
    break;
  }
  if (phase_ == Phase::kData && writing_) {
    give_data(value, time);
    return;
  }
  if (phase_ != Phase::kCommand) {
    return;
  }
  block_[static_cast<std::size_t>(received_)] = value;
  if (received_ == 0 && value == kInitialize) {
    expected_ = kCommandBytes + kParameterBytes;
  }
  if (++received_ == expected_) {
    event_ = kNever;
    phase_ = Phase::kBusy;
    execute(time);
  } else if (received_ == kCommandBytes) {
    event_ = time + kDataWait;
  }
}

bool XtFixedDisk::address_sector(std::uint64_t& sector) const {
  const DiskImage* disk = disks_[drive_];
  if (disk == nullptr) {
    return false;
  }
  const DiskShape shape = disk->shape();
  if (cylinder_ >= shape.cylinders || head_ >= shape.heads || sector_ >= shape.sectors) {
    return false;
  }
  sector = static_cast<std::uint64_t>((cylinder_ * shape.heads + head_) * shape.sectors + sector_);
  return true;
}

// From where the arm is to the command's cylinder.
std::int64_t XtFixedDisk::seek_time() {
  const int distance = std::abs(cylinder_ - arm_[drive_]);
  arm_[drive_] = cylinder_;
  steps_taken_ += static_cast<std::uint64_t>(distance);
  return distance == 0 ? 0 : kSettleTime + distance * kStepTime;
}

void XtFixedDisk::execute(std::int64_t time) {
  const std::uint8_t command = block_[0];
  drive_ = block_[1] >> 5 & 1;
  if (command == kRequestSense) {
    std::copy(sense_.begin(), sense_.end(), buffer_.begin());
    failed_ = false;
    writing_ = false;
    to_disk_ = false;
    sectors_left_ = 0;
    offer_bytes(static_cast<int>(sense_.size()), time);
    return;
  }
  failed_ = false;
  sense_.fill(0);
  const bool addressed = (command >= kFormatDrive && command <= kSeek);
  if (addressed) {
    head_ = block_[1] & 0x1F;
    sector_ = block_[2] & 0x3F;
    cylinder_ = (block_[2] & 0xC0) << 2 | block_[3];
    sectors_left_ = block_[4] == 0 ? 256 : block_[4];
  }
  if ((addressed || command == kTestReady || command == kRecalibrate || command == kDriveDiagnostic) &&
      disks_[drive_] == nullptr) {
    finish(kNotReady, false);
    finish_at(time + kCommandTime);
    return;
  }
  switch (command) {
  case kTestReady:
  case kRamDiagnostic:
  case kControllerDiagnostic:
  case kDriveDiagnostic:
    finish_at(time + kCommandTime);
    break;
  case kInitialize:
    finish_at(time + kCommandTime);
    break;
  case kRecalibrate:
    cylinder_ = 0;
    finish_at(time + kCommandTime + seek_time());
    break;
  case kSeek:
    finish_at(time + kCommandTime + seek_time());
    break;
  case kVerify: {
    const std::int64_t arrives = time + kCommandTime + seek_time() + kHalfTurn;
    const int count = sectors_left_;
    for (; sectors_left_ > 0; --sectors_left_) {
      std::uint64_t sector = 0;
      if (!address_sector(sector)) {
        finish(kNoSector, true);
        break;
      }
      if (sectors_left_ > 1) {
        next_sector();
      }
    }
    finish_at(arrives + count * kSectorTime);
    break;
  }
  case kFormatDrive:
  case kFormatTrack:
  case kFormatBadTrack: {
    const DiskShape shape = disks_[drive_]->shape();
    const int tracks = command == kFormatDrive ? (shape.cylinders - cylinder_) * shape.heads - head_ : 1;
    const std::int64_t arrives = time + kCommandTime + seek_time();
    format(tracks);
    finish_at(arrives + std::int64_t{tracks} * 2 * kTrackTime);
    break;
  }
  case kRead:
  case kWrite:
    writing_ = command == kWrite;
    to_disk_ = true;
    begin_transfer(time);
    break;
  case kReadBurstLength:
    buffer_[0] = kBurstLength;
    writing_ = false;
    to_disk_ = false;
    sectors_left_ = 0;
    offer_bytes(1, time);
    break;
  case kReadBuffer:
  case kWriteBuffer:
    writing_ = command == kWriteBuffer;
    to_disk_ = false;
    sectors_left_ = 0;
    offer_bytes(static_cast<int>(buffer_.size()), time);
    break;
  default:
    finish(kBadCommand, false);
    finish_at(time + kCommandTime);
    break;
  }
}

void XtFixedDisk::format(int tracks) {
  DiskImage::Sector blank{};
  blank.fill(kFormatFill);
  for (int track = 0; track < tracks; ++track) {
    for (sector_ = 0; sector_ < disks_[drive_]->shape().sectors; ++sector_) {
      std::uint64_t sector = 0;
      if (!address_sector(sector) || !disks_[drive_]->write(sector, blank)) {
        finish(kBadAddress, true);
        return;
      }
    }
    if (++head_ >= disks_[drive_]->shape().heads) {
      head_ = 0;
      ++cylinder_;
    }
  }
  sector_ = 0;
}

// The computer fills the buffer before the first sector is written; a read waits for it to come round.
void XtFixedDisk::begin_transfer(std::int64_t time) {
  if (writing_) {
    offer_bytes(static_cast<int>(buffer_.size()), time);
    return;
  }
  phase_ = Phase::kBusy;
  event_ = time + kCommandTime + seek_time() + kHalfTurn;
}

void XtFixedDisk::offer_bytes(int count, std::int64_t time) {
  phase_ = Phase::kBusy;
  length_ = count;
  pending_data_ = true;
  event_ = time + kDataWait;
}

void XtFixedDisk::send_bytes(int count) {
  phase_ = Phase::kData;
  position_ = 0;
  length_ = count;
}

void XtFixedDisk::next_sector() {
  const DiskShape shape = disks_[drive_]->shape();
  if (++sector_ < shape.sectors) {
    return;
  }
  sector_ = 0;
  if (++head_ < shape.heads) {
    return;
  }
  head_ = 0;
  ++cylinder_;
}

void XtFixedDisk::run_to(std::int64_t time) {
  if (time < event_) {
    return;
  }
  event_ = kNever;
  if (phase_ == Phase::kCommand) {
    return; // the parameters may come
  }
  if (pending_data_) {
    pending_data_ = false;
    send_bytes(length_);
    return;
  }
  if (pending_finish_) {
    pending_finish_ = false;
    phase_ = Phase::kStatus;
    interrupt_ = true;
    return;
  }
  // A sector has come round.
  std::uint64_t sector = 0;
  if (!address_sector(sector)) {
    finish(kNoSector, true);
    finish_at(time);
    run_to(time);
    return;
  }
  if (writing_) {
    (void)disks_[drive_]->write(sector, buffer_);
    finish_sector(time);
    return;
  }
  (void)disks_[drive_]->read(sector, buffer_);
  send_bytes(static_cast<int>(buffer_.size()));
}

// One sector is done with: the next, or the end.
void XtFixedDisk::finish_sector(std::int64_t time) {
  if (--sectors_left_ <= 0) {
    finish_at(time);
    return;
  }
  next_sector();
  if (writing_) {
    send_bytes(static_cast<int>(buffer_.size()));
    return;
  }
  phase_ = Phase::kBusy;
  event_ = time + seek_time() + kSectorTime;
}

std::uint8_t XtFixedDisk::take_data(std::int64_t time) {
  const std::uint8_t value = buffer_[static_cast<std::size_t>(position_)];
  if (++position_ == length_) {
    if (to_disk_) {
      finish_sector(time);
    } else {
      finish_at(time);
    }
  }
  return value;
}

void XtFixedDisk::give_data(std::uint8_t value, std::int64_t time) {
  buffer_[static_cast<std::size_t>(position_)] = value;
  if (++position_ == length_) {
    if (to_disk_) {
      phase_ = Phase::kBusy;
      event_ = time + seek_time() + kSectorTime;
    } else {
      finish_at(time);
    }
  }
}

void XtFixedDisk::finish(std::uint8_t error, bool with_address) {
  failed_ = error != kNoError;
  sense_[0] = static_cast<std::uint8_t>(error | (with_address ? kAddressValid : 0));
  sense_[1] = static_cast<std::uint8_t>(drive_ << 5 | static_cast<std::size_t>(head_));
  sense_[2] = static_cast<std::uint8_t>((cylinder_ >> 2 & 0xC0) | sector_);
  sense_[3] = static_cast<std::uint8_t>(cylinder_);
}

void XtFixedDisk::finish_at(std::int64_t time) {
  phase_ = Phase::kBusy;
  pending_finish_ = true;
  event_ = time;
}

void XtFixedDisk::sync_state(emu::StateArchive& archive) {
  archive.section("XtFixedDisk", 2, [&] {
    archive.sync("mask", mask_);
    archive.sync("phase", phase_);
    archive.sync_array("block", std::span(block_));
    archive.sync("received", received_);
    archive.sync("expected", expected_);
    auto drive = static_cast<std::uint8_t>(drive_);
    archive.sync("drive", drive);
    drive_ = drive & 1;
    archive.sync("cylinder", cylinder_);
    archive.sync("head", head_);
    archive.sync("sector", sector_);
    archive.sync("sectors_left", sectors_left_);
    archive.sync_array("arm", std::span(arm_));
    archive.sync("writing", writing_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("length", length_);
    archive.sync("to_disk", to_disk_);
    archive.sync_array("sense", std::span(sense_));
    archive.sync("failed", failed_);
    archive.sync("pending_finish", pending_finish_);
    archive.sync("pending_data", pending_data_);
    archive.sync("interrupt", interrupt_);
    archive.sync("event", event_);
  });
}

} // namespace vitrine::devices
