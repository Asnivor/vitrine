// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/xebec_s1410/xebec_s1410.h"

#include <algorithm>
#include <cstdlib>
#include <span>

namespace vitrine::devices {

namespace {

enum Command : std::uint8_t {
  kTestReady = 0x00,
  kRecalibrate = 0x01,
  kSense = 0x03,
  kFormatDrive = 0x04,
  kCheckTrack = 0x05,
  kFormatTrack = 0x06,
  kFormatBadTrack = 0x07,
  kRead = 0x08,
  kWrite = 0x0A,
  kSeek = 0x0B,
  kSetDrive = 0x0C,
  kErrorLength = 0x0D,
  kTestRam = 0xE0,
  kTestDrive = 0xE3,
  kTestController = 0xE4,
  kReadLong = 0xE5,
  kWriteLong = 0xE6
};

constexpr std::uint8_t kNotReady = 0x04;
constexpr std::uint8_t kInvalidCommand = 0x20;
constexpr std::uint8_t kIllegalAddress = 0x21;
constexpr std::uint8_t kAddressValid = 0x80;
constexpr std::uint8_t kCheck = 0x02; // of the status byte

constexpr std::uint8_t kFormatFill = 0x6C;
constexpr std::array<std::uint8_t, 8> kFirstDrive = {0, 153, 4, 0, 128, 0, 64, 11}; // until it is told another

// The drive: 3600 turns a minute, and 3 ms from track to track (Seagate's ST-412, unbuffered steps).
constexpr std::int64_t kTurnsPerSecond = 60;
constexpr std::int64_t kStepsPerSecond = 333;
constexpr std::int64_t kHandshakes = 500'000; // a second

} // namespace

void XebecS1410::reset() {
  phase_ = Phase::kFree;
  request_ = false;
  next_event_ = INT64_MAX;
  drive_ = kFirstDrive;
  sense_.fill(0);
  status_ = 0;
}

void XebecS1410::select(std::int64_t time) {
  if (phase_ == Phase::kFree) {
    enter(Phase::kCommand, static_cast<int>(command_.size()), time, second_ / kHandshakes);
  }
}

void XebecS1410::enter(Phase phase, int length, std::int64_t time, std::int64_t delay) {
  phase_ = phase;
  position_ = 0;
  length_ = length;
  request_after(time, delay);
}

void XebecS1410::request_after(std::int64_t time, std::int64_t delay) {
  request_ = false;
  next_event_ = time + delay;
}

void XebecS1410::run_to(std::int64_t time) {
  if (time >= next_event_) {
    request_ = true;
    next_event_ = INT64_MAX;
  }
}

std::uint8_t XebecS1410::data() const {
  switch (phase_) {
  case Phase::kRead:
    return buffer_[static_cast<std::size_t>(position_)];
  case Phase::kStatus:
    return status_;
  default:
    return 0;
  }
}

void XebecS1410::acknowledge(std::uint8_t value, std::int64_t time) {
  if (!request_) {
    return;
  }
  const std::int64_t handshake = second_ / kHandshakes;
  request_after(time, handshake);
  switch (phase_) {
  case Phase::kCommand:
    command_[static_cast<std::size_t>(position_++)] = value;
    if (position_ == length_) {
      execute(time);
    }
    break;
  case Phase::kWrite:
    buffer_[static_cast<std::size_t>(position_)] = value;
    [[fallthrough]];
  case Phase::kRead:
    if (++position_ == length_) {
      finish_block(time);
    }
    break;
  case Phase::kStatus:
    enter(Phase::kMessage, 1, time, handshake);
    break;
  default:
    phase_ = Phase::kFree;
    next_event_ = INT64_MAX;
    break;
  }
}

std::uint32_t XebecS1410::disk_blocks() const {
  return disk_ != nullptr ? static_cast<std::uint32_t>(disk_->sectors() * (DiskImage::kSectorBytes / sector_)) : 0;
}

bool XebecS1410::read_block() {
  const std::size_t halves = DiskImage::kSectorBytes / sector_;
  DiskImage::Sector sector{};
  if (block_ >= disk_blocks() || !disk_->read(block_ / halves, sector)) {
    return false;
  }
  std::copy_n(sector.begin() + static_cast<std::ptrdiff_t>(block_ % halves * sector_), sector_, buffer_.begin());
  return true;
}

bool XebecS1410::write_block() {
  const std::size_t halves = DiskImage::kSectorBytes / sector_;
  DiskImage::Sector sector{};
  if (block_ >= disk_blocks() || !disk_->read(block_ / halves, sector)) {
    return false;
  }
  std::copy_n(buffer_.begin(), sector_, sector.begin() + static_cast<std::ptrdiff_t>(block_ % halves * sector_));
  return disk_->write(block_ / halves, sector);
}

bool XebecS1410::format(std::uint32_t blocks) {
  buffer_.fill(kFormatFill);
  for (; blocks > 0; --blocks, ++block_) {
    if (!write_block()) {
      return false;
    }
  }
  return true;
}

std::int64_t XebecS1410::seek() {
  const int heads = std::max<int>(drive_[2], 1);
  const int cylinder = static_cast<int>(block_) / (heads * per_track_);
  const int steps = std::abs(cylinder - cylinder_);
  cylinder_ = cylinder;
  // then half a turn, which it takes on average until the sector comes by, and the sector itself
  return second_ * steps / kStepsPerSecond + second_ / (2 * kTurnsPerSecond) + second_ / (kTurnsPerSecond * per_track_);
}

void XebecS1410::finish(std::int64_t time, std::int64_t delay) {
  status_ = command_[1] & 0x20; // the drive
  enter(Phase::kStatus, 1, time, delay);
}

void XebecS1410::fail(std::uint8_t error, std::int64_t time) {
  sense_ = {error, static_cast<std::uint8_t>((command_[1] & 0x20) | (block_ >> 16 & 0x1F)),
            static_cast<std::uint8_t>(block_ >> 8), static_cast<std::uint8_t>(block_)};
  finish(time, second_ / kHandshakes);
  status_ |= kCheck;
}

void XebecS1410::execute(std::int64_t time) {
  const std::int64_t handshake = second_ / kHandshakes;
  const std::int64_t sector_time = second_ / (kTurnsPerSecond * per_track_);
  const auto operation = command_[0];
  block_ = static_cast<std::uint32_t>((command_[1] & 0x1F) << 16 | command_[2] << 8 | command_[3]);
  blocks_left_ = command_[4] != 0 ? command_[4] : 256;
  if (operation != kSense) {
    sense_.fill(0);
  }
  const bool needs_drive =
      operation < kSetDrive ? operation != kSense : operation >= kTestDrive && operation != kTestController;
  if (needs_drive && (disk_ == nullptr || (command_[1] & 0xE0) != 0)) {
    fail(kNotReady, time);
    return;
  }
  const bool addresses = operation >= kFormatDrive && operation <= kSeek;
  if ((addresses || operation == kReadLong || operation == kWriteLong) && block_ >= disk_blocks()) {
    fail(kAddressValid | kIllegalAddress, time);
    return;
  }
  switch (operation) {
  case kTestReady:
  case kTestRam:
  case kTestController:
    finish(time, handshake);
    break;
  case kRecalibrate:
    block_ = 0;
    [[fallthrough]];
  case kCheckTrack:
  case kSeek:
    finish(time, seek());
    break;
  case kTestDrive:
    finish(time, second_);
    break;
  case kSense:
    std::ranges::copy(sense_, buffer_.begin());
    blocks_left_ = 1;
    enter(Phase::kRead, static_cast<int>(sense_.size()), time, handshake);
    break;
  case kErrorLength:
    buffer_[0] = 0;
    blocks_left_ = 1;
    enter(Phase::kRead, 1, time, handshake);
    break;
  case kFormatDrive:
  case kFormatTrack:
  case kFormatBadTrack: {
    const std::int64_t delay = seek();
    block_ -= block_ % static_cast<std::uint32_t>(per_track_);
    const std::uint32_t count =
        operation == kFormatDrive ? disk_blocks() - block_ : static_cast<std::uint32_t>(per_track_);
    const std::int64_t tracks = count / static_cast<std::uint32_t>(per_track_);
    if (format(count)) {
      finish(time, delay + tracks * second_ / kTurnsPerSecond);
    } else {
      fail(kAddressValid | kIllegalAddress, time);
    }
    break;
  }
  case kReadLong:
  case kRead:
    read_block();
    std::ranges::fill(std::span(buffer_).subspan(sector_, kCheckBytes), std::uint8_t{0});
    enter(Phase::kRead, static_cast<int>(sector_ + (operation == kReadLong ? kCheckBytes : 0)), time, seek());
    break;
  case kWriteLong:
  case kWrite: // the first sector goes into the buffer while the heads move
    enter(Phase::kWrite, static_cast<int>(sector_ + (operation == kWriteLong ? kCheckBytes : 0)), time, sector_time);
    break;
  case kSetDrive:
    blocks_left_ = 1;
    enter(Phase::kWrite, static_cast<int>(drive_.size()), time, handshake);
    break;
  default:
    fail(kInvalidCommand, time);
    break;
  }
}

// The whole of a block, or of a command's other data, has gone over the bus.
void XebecS1410::finish_block(std::int64_t time) {
  const std::int64_t handshake = second_ / kHandshakes;
  const std::int64_t sector_time = second_ / (kTurnsPerSecond * per_track_);
  if (command_[0] == kSetDrive) {
    std::copy_n(buffer_.begin(), drive_.size(), drive_.begin());
    finish(time, handshake);
    return;
  }
  std::int64_t delay = sector_time;
  if (phase_ == Phase::kWrite) {
    if (!write_block()) {
      fail(kAddressValid | kIllegalAddress, time);
      return;
    }
    delay = seek();
  }
  ++block_;
  if (--blocks_left_ <= 0) {
    finish(time, phase_ == Phase::kWrite ? delay : handshake);
    return;
  }
  if (phase_ == Phase::kRead && !read_block()) {
    fail(kAddressValid | kIllegalAddress, time);
    return;
  }
  enter(phase_, length_, time, sector_time);
}

void XebecS1410::sync_state(emu::StateArchive& archive) {
  archive.section("xebec_s1410", 1, [&] {
    archive.sync("phase", phase_);
    archive.sync("request", request_);
    archive.sync("next_event", next_event_);
    archive.sync_array("command", std::span(command_));
    archive.sync_array("buffer", std::span(buffer_).first(sector_ + kCheckBytes));
    archive.sync_array("drive", std::span(drive_));
    archive.sync_array("sense", std::span(sense_));
    archive.sync("position", position_);
    archive.sync("length", length_);
    archive.sync("block", block_);
    archive.sync("blocks_left", blocks_left_);
    archive.sync("cylinder", cylinder_);
    archive.sync("status", status_);
  });
}

} // namespace vitrine::devices
