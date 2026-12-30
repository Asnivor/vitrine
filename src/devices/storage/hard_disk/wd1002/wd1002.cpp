// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/wd1002/wd1002.h"

#include <cstdlib>
#include <span>

namespace vitrine::devices {
namespace {

enum Status : std::uint8_t {
  kBusy = 0x80,
  kReady = 0x40,
  kSeekDone = 0x10,
  kDataRequest = 0x08,
  kInProgress = 0x02, // a WD1010 alone: also while it waits for the buffer
  kFailed = 0x01,
};
enum Error : std::uint8_t {
  kNotFound = 0x10, // no sector with that number
  kAborted = 0x04,  // no such command, or the drive isn't ready
};

// The commands' high four bits.
constexpr int kRestore = 0x1;
constexpr int kRead = 0x2;
constexpr int kWrite = 0x3;
constexpr int kScanId = 0x4;
constexpr int kFormat = 0x5;
constexpr int kSeek = 0x7;
constexpr std::uint8_t kMultiple = 0x04; // reads and writes: as many sectors as the count says

// A 10 MB drive of 1983: 3600 rpm, a step motor that takes its steps in one burst.
constexpr std::int64_t kRevolution = 16'667;
constexpr std::int64_t kCommandTime = 100;
constexpr std::int64_t kSettle = 5'000;
constexpr std::int64_t kStep = 800;
constexpr std::int64_t kFullStroke = 205'000;

// From "buffer ready" to the end of a read, which starts the buffer from its beginning again: the Rainbow's ROM looks
// at a sector's first byte 15 us after it, and reads the sector from 26 us on.
constexpr std::int64_t kEnding = 20;

constexpr std::uint8_t kFormatFiller = 0xE5;

} // namespace

Wd1002::Wd1002(int first_sector) : first_sector_(first_sector) { reset(); }

void Wd1002::reattach(DiskImage* disk) {
  disk_ = disk;
  if (disk != nullptr) {
    shape_ = disk->shape();
  }
}

void Wd1002::attach(DiskImage* disk) {
  reattach(disk);
  phase_ = Phase::kIdle;
  data_request_ = false;
  event_ = kNever;
}

void Wd1002::reset() {
  position_ = 0;
  error_ = 0;
  precompensation_ = 0;
  count_ = 0;
  sector_ = 0;
  cylinder_low_ = 0;
  cylinder_high_ = 0;
  size_drive_head_ = 0;
  command_ = 0;
  phase_ = Phase::kIdle;
  data_request_ = false;
  failed_ = false;
  interrupt_ = false;
  ending_ = false;
  event_ = kNever;
}

std::uint8_t Wd1002::status() const {
  std::uint8_t value = 0;
  if (disk_ != nullptr) {
    value |= kReady | kSeekDone;
  }
  if (phase_ == Phase::kWorking) {
    value |= kBusy;
  }
  if (data_request_) {
    value |= kDataRequest;
  }
  if (by_hand_ && (data_request_ || ending_ || phase_ != Phase::kIdle)) {
    value |= kInProgress;
  }
  if (failed_) {
    value |= kFailed;
  }
  return value;
}

std::uint8_t Wd1002::peek(int port) const {
  switch (port & 7) {
  case 0: return buffer_[position_];
  case 1: return error_;
  case 2: return count_;
  case 3: return sector_;
  case 4: return cylinder_low_;
  case 5: return cylinder_high_;
  case 6: return size_drive_head_;
  default: return status();
  }
}

std::uint8_t Wd1002::read(int port, std::int64_t time) {
  run_to(time);
  const auto value = peek(port);
  if ((port & 7) != 0) {
    if ((port & 7) == 7) {
      interrupt_ = false;
    }
    return value;
  }
  position_ = (position_ + 1) % DiskImage::kSectorBytes;
  if (!by_hand_ && position_ == 0 && data_request_ && phase_ == Phase::kIdle) {
    data_request_ = false;
    if ((command_ >> 4) == kRead && (command_ & kMultiple) != 0 && count_ != 0) {
      phase_ = Phase::kWorking; // on to the next one
      event_ = time + sector_time();
    }
  }
  return value;
}

void Wd1002::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  switch (port & 7) {
  case 0:
    buffer_[position_] = value;
    position_ = (position_ + 1) % DiskImage::kSectorBytes;
    if (!by_hand_ && position_ == 0 && phase_ == Phase::kFilling) {
      begin_writing(time);
    }
    break;
  case 1: precompensation_ = value; break;
  case 2: count_ = value; break;
  case 3: sector_ = value; break;
  case 4: cylinder_low_ = value; break;
  case 5: cylinder_high_ = value; break;
  case 6: size_drive_head_ = value; break;
  default: start(value, time); break;
  }
}

void Wd1002::begin_writing(std::int64_t time) {
  data_request_ = false;
  phase_ = Phase::kWorking;
  event_ = time + kCommandTime + seek_time(cylinder()) + kRevolution / 2 + sector_time();
  if ((command_ >> 4) == kFormat) {
    event_ += kRevolution;
  }
}

void Wd1002::buffer_ready(std::int64_t time) {
  run_to(time);
  if (phase_ == Phase::kFilling) {
    position_ = 0;
    begin_writing(time);
  } else if (data_request_) { // a read ends when the buffer is empty again
    data_request_ = false;
    ending_ = true;
    event_ = time + kEnding;
  }
}

std::int64_t Wd1002::sector_time() const { return kRevolution / std::max(shape_.sectors, 1); }

std::int64_t Wd1002::seek_time(int target) {
  const int distance = std::abs(target - at_cylinder_);
  at_cylinder_ = target;
  steps_ += static_cast<std::uint64_t>(distance);
  if (distance == 0) {
    return 0;
  }
  const std::int64_t time = kSettle + distance * kStep;
  return time < kFullStroke ? time : kFullStroke;
}

bool Wd1002::locate(std::uint64_t& sector) const {
  const int place = int{sector_} - first_sector_;
  if (disk_ == nullptr || place < 0 || place >= shape_.sectors || head() >= shape_.heads ||
      cylinder() >= shape_.cylinders) {
    return false;
  }
  const int track = cylinder() * shape_.heads + head();
  sector = static_cast<std::uint64_t>(track) * static_cast<std::uint64_t>(shape_.sectors) +
           static_cast<std::uint64_t>(place);
  return sector < disk_->sectors();
}

void Wd1002::start(std::uint8_t command, std::int64_t time) {
  if (phase_ == Phase::kWorking) {
    return;
  }
  command_ = command;
  position_ = 0;
  error_ = 0;
  failed_ = false;
  data_request_ = false;
  interrupt_ = false;
  ending_ = false;
  event_ = kNever;
  const int kind = command >> 4;
  if (disk_ == nullptr) {
    finish(kAborted);
    return;
  }
  switch (kind) {
  case kWrite:
  case kFormat:
    phase_ = Phase::kFilling;
    data_request_ = true;
    interrupt_ = true;
    return;
  case kRestore:
    event_ = time + kCommandTime + seek_time(0);
    break;
  case kSeek:
  case kScanId:
    event_ = time + kCommandTime + seek_time(kind == kSeek ? cylinder() : at_cylinder_);
    break;
  case kRead:
    event_ = time + kCommandTime + seek_time(cylinder()) + kRevolution / 2 + sector_time();
    break;
  default:
    finish(kAborted);
    return;
  }
  phase_ = Phase::kWorking;
}

void Wd1002::finish(std::uint8_t error) {
  error_ = error;
  failed_ = error != 0;
  interrupt_ = true;
  phase_ = Phase::kIdle;
  event_ = kNever;
}

void Wd1002::run_to(std::int64_t time) {
  while (event_ <= time) {
    work();
  }
}

// What the drive was moving for is under its head.
void Wd1002::work() {
  if (ending_) {
    constexpr int kInterruptAtEnd = 0x08; // in a read's command
    ending_ = false;
    event_ = kNever;
    position_ = 0;
    interrupt_ = interrupt_ || (command_ & kInterruptAtEnd) != 0;
    return;
  }
  const int kind = command_ >> 4;
  std::uint64_t sector = 0;
  switch (kind) {
  case kRead:
  case kWrite:
    if (!locate(sector)) {
      finish(kNotFound);
      return;
    }
    if (kind == kRead) {
      if (!disk_->read(sector, buffer_)) {
        finish(kNotFound);
        return;
      }
    } else if (!disk_->write(sector, buffer_)) {
      finish(kNotFound);
      return;
    }
    finish_sector();
    return;
  case kFormat:
    format_track();
    finish(0);
    return;
  case kScanId:
    sector_ = static_cast<std::uint8_t>(first_sector_);
    cylinder_low_ = static_cast<std::uint8_t>(at_cylinder_);
    cylinder_high_ = static_cast<std::uint8_t>(at_cylinder_ >> 8);
    finish(0);
    return;
  default: finish(0); return;
  }
}

void Wd1002::finish_sector() {
  const bool reading = (command_ >> 4) == kRead;
  finish(0);
  position_ = 0;
  data_request_ = reading;
  if ((command_ & kMultiple) == 0) {
    return;
  }
  --count_;
  ++sector_;
  if (!reading && count_ != 0) {
    phase_ = Phase::kFilling;
    data_request_ = true;
  }
}

// The buffer has two bytes for each sector as it comes to pass the head: 80h if it is to be marked bad, and its number.
// The data becomes E5h.
void Wd1002::format_track() {
  DiskImage::Sector blank;
  blank.fill(kFormatFiller);
  const auto requested = sector_;
  for (int i = 0; i < shape_.sectors; ++i) {
    sector_ = static_cast<std::uint8_t>(first_sector_ + i);
    std::uint64_t sector = 0;
    if (locate(sector)) {
      disk_->write(sector, blank);
    }
  }
  sector_ = requested;
}

void Wd1002::sync_state(emu::StateArchive& archive) {
  archive.section("Wd1002", 1, [&] {
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("error", error_);
    archive.sync("precompensation", precompensation_);
    archive.sync("count", count_);
    archive.sync("sector", sector_);
    archive.sync("cylinder_low", cylinder_low_);
    archive.sync("cylinder_high", cylinder_high_);
    archive.sync("size_drive_head", size_drive_head_);
    archive.sync("command", command_);
    archive.sync("phase", phase_);
    archive.sync("data_request", data_request_);
    archive.sync("failed", failed_);
    archive.sync("at_cylinder", at_cylinder_);
    archive.sync("event", event_);
    archive.sync("steps", steps_);
    if (by_hand_) {
      archive.sync("interrupt", interrupt_);
      archive.sync("ending", ending_);
    }
  });
}

} // namespace vitrine::devices
