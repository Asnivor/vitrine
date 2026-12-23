// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/at_fixed_disk/at_fixed_disk.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace vitrine::devices {
namespace {

enum Status : std::uint8_t {
  kBusy = 0x80,
  kReady = 0x40,
  kSeekDone = 0x10,
  kDataRequest = 0x08,
  kFailed = 0x01,
};
enum Error : std::uint8_t { kAborted = 0x04, kNotFound = 0x10 };

constexpr std::int64_t kRevolution = 16'667;
constexpr std::int64_t kCommandTime = 300; // from a command to the drive's first move
constexpr std::int64_t kShortTime = 50;    // and for one that needs no move
constexpr std::int64_t kFirstStep = 4'000; // a seek: to settle, and for each cylinder up to a full stroke
constexpr std::int64_t kStep = 40;
constexpr std::int64_t kFullStroke = 35'000;
constexpr std::int64_t kStepsHeard = 2; // cylinders to a step that is heard

constexpr std::uint8_t kLba = 0x40;
constexpr std::uint8_t kSecondDrive = 0x10;

} // namespace

void AtFixedDisk::attach(std::size_t index, DiskImage* disk) {
  Drive& unit = drives_[index];
  unit.disk = disk;
  unit.cylinder = 0;
  unit.multiple = 0;
  if (disk != nullptr) {
    unit.heads = disk->shape().heads;
    unit.sectors = disk->shape().sectors;
  }
}

void AtFixedDisk::reset() {
  error_ = 1; // the diagnosis: nothing wrong
  features_ = 0;
  count_ = 1;
  sector_ = 1;
  cylinder_low_ = cylinder_high_ = 0;
  head_ = 0;
  command_ = 0;
  phase_ = Phase::kIdle;
  data_request_ = failed_ = interrupt_ = false;
  left_ = 0;
  position_ = filled_ = 0;
  event_ = kNever;
  for (Drive& unit : drives_) {
    unit.multiple = 0;
  }
}

std::uint8_t AtFixedDisk::status() const {
  if (drive().disk == nullptr) {
    return failed_ ? kFailed : 0;
  }
  if (phase_ == Phase::kCommand || phase_ == Phase::kStoring || (phase_ == Phase::kReading && !data_request_)) {
    return kBusy;
  }
  return static_cast<std::uint8_t>(kReady | kSeekDone | (data_request_ ? kDataRequest : 0) | (failed_ ? kFailed : 0));
}

std::uint8_t AtFixedDisk::read(int reg, std::int64_t time) {
  run_to(time);
  switch (reg & 7) {
  case 1:
    return error_;
  case 2:
    return count_;
  case 3:
    return sector_;
  case 4:
    return cylinder_low_;
  case 5:
    return cylinder_high_;
  case 6:
    return head_;
  case 7:
    interrupt_ = false;
    return status();
  default:
    return static_cast<std::uint8_t>(read_data(time));
  }
}

void AtFixedDisk::write(int reg, std::uint8_t value, std::int64_t time) {
  run_to(time);
  switch (reg & 7) {
  case 0:
    write_data(value, time);
    break;
  case 1:
    features_ = value; // where write precompensation starts, on the WD1003
    break;
  case 2:
    count_ = value;
    break;
  case 3:
    sector_ = value;
    break;
  case 4:
    cylinder_low_ = value;
    break;
  case 5:
    cylinder_high_ = value;
    break;
  case 6:
    if (((head_ ^ value) & kSecondDrive) != 0) {
      failed_ = false; // that was the other's
    }
    head_ = value | 0xA0;
    break;
  case 7:
    start(value, time);
    break;
  default:
    break;
  }
}

void AtFixedDisk::write_control(std::uint8_t value) {
  if ((control_ & 0x04) != 0 && (value & 0x04) == 0) {
    reset();
  }
  control_ = value;
}

// ---- commands ----

std::int64_t AtFixedDisk::sector_time() const { return kRevolution / std::max(1, drive().disk->shape().sectors); }

std::int64_t AtFixedDisk::seek_time(int cylinder) {
  Drive& unit = drive();
  const int distance = std::abs(cylinder - unit.cylinder);
  unit.cylinder = cylinder;
  steps_ += static_cast<std::uint64_t>(distance / kStepsHeard + (distance != 0 ? 1 : 0));
  return distance == 0 ? 0 : std::min(kFirstStep + distance * kStep, kFullStroke);
}

bool AtFixedDisk::locate(std::uint64_t& sector) const {
  const Drive& unit = drive();
  if (unit.disk == nullptr) {
    return false;
  }
  if (kind_ == Kind::kIde && (head_ & kLba) != 0) {
    sector = static_cast<std::uint64_t>(head_ & 15) << 24 | static_cast<std::uint64_t>(cylinder_high_) << 16 |
             static_cast<std::uint64_t>(cylinder_low_) << 8 | sector_;
  } else {
    const int head = head_ & 15;
    if (sector_ == 0 || sector_ > unit.sectors || head >= unit.heads) {
      return false;
    }
    const std::uint64_t cylinder = static_cast<std::uint64_t>(cylinder_high_) << 8 | cylinder_low_;
    sector = (cylinder * static_cast<std::uint64_t>(unit.heads) + static_cast<std::uint64_t>(head)) *
                 static_cast<std::uint64_t>(unit.sectors) +
             sector_ - 1U;
  }
  return sector < unit.disk->sectors();
}

// The registers count on, and stay at the last sector when the command ends.
void AtFixedDisk::next_sector() {
  const Drive& unit = drive();
  if (kind_ == Kind::kIde && (head_ & kLba) != 0) {
    if (++sector_ == 0 && ++cylinder_low_ == 0 && ++cylinder_high_ == 0) {
      head_ = static_cast<std::uint8_t>((head_ & 0xF0) | ((head_ + 1) & 0x0F));
    }
    return;
  }
  if (sector_ < unit.sectors) {
    ++sector_;
    return;
  }
  sector_ = 1;
  if ((head_ & 15) + 1 < unit.heads) {
    ++head_;
    return;
  }
  head_ &= 0xF0;
  if (++cylinder_low_ == 0) {
    ++cylinder_high_;
  }
}

int AtFixedDisk::block_sectors() const {
  const bool several = command_ == 0xC4 || command_ == 0xC5;
  return several ? std::min(drive().multiple, left_) : 1;
}

void AtFixedDisk::start(std::uint8_t command, std::int64_t time) {
  command_ = command;
  interrupt_ = false;
  failed_ = false;
  error_ = 0;
  data_request_ = false;
  position_ = filled_ = 0;
  phase_ = Phase::kCommand;
  event_ = time + kShortTime;
  if (command == 0x90 || drive().disk == nullptr) {
    return; // both drives do the diagnosis, and one that isn't there does nothing
  }
  const int kind = command >> 4;
  const bool ide = kind_ == Kind::kIde;
  const bool several = ide && (command == 0xC4 || command == 0xC5) && drive().multiple != 0;
  const bool reads = (command & 0xFC) == 0x20 || (several && command == 0xC4) || (command & 0xFE) == 0x40;
  const bool writes = (command & 0xFC) == 0x30 || (several && command == 0xC5) || command == 0x50;
  if (kind == 1 || kind == 7) {
    const int target = kind == 1 ? 0 : cylinder_high_ << 8 | cylinder_low_;
    event_ = time + kCommandTime + seek_time(target);
    return;
  }
  if (!reads && !writes) {
    return;
  }
  left_ = command == 0x50 ? 1 : count_ == 0 ? 256 : count_;
  std::uint64_t sector = 0;
  if (command != 0x50 && !locate(sector)) {
    return; // which the command's end finds too
  }
  const DiskShape shape = drive().disk->shape();
  const auto track = static_cast<std::uint64_t>(shape.sectors);
  const int cylinder = static_cast<int>(sector / track / static_cast<std::uint64_t>(shape.heads));
  const std::int64_t arrived = time + kCommandTime + seek_time(cylinder);
  // The sector comes round, and is read or written once it has all gone by.
  const std::int64_t place = static_cast<std::int64_t>(sector % track) * sector_time();
  const std::int64_t turned = arrived % kRevolution;
  media_time_ = arrived + (place - turned + kRevolution) % kRevolution + sector_time();
  if (writes) {
    phase_ = Phase::kWriting; // the first block is asked for without an interrupt
    data_request_ = true;
    filled_ = static_cast<std::uint32_t>(block_sectors()) * DiskImage::kSectorBytes;
    event_ = kNever;
    return;
  }
  phase_ = Phase::kReading;
  event_ = media_time_;
}

void AtFixedDisk::finish(std::uint8_t error) {
  error_ = error;
  failed_ = error != 0;
  data_request_ = false;
  phase_ = Phase::kIdle;
  event_ = kNever;
  interrupt_ = true;
}

// A command that moves no sectors, or can't.
void AtFixedDisk::end_command() {
  Drive& unit = drive();
  if (command_ == 0x90) {
    head_ &= 0xE0;
    finish();
    error_ = 1;
    return;
  }
  if (unit.disk == nullptr) {
    finish(kAborted);
    return;
  }
  const int kind = command_ >> 4;
  if (kind == 1 || kind == 7) {
    finish();
    return;
  }
  if (kind == 2 || kind == 3 || kind == 4) {
    finish(kNotFound);
    return;
  }
  if (command_ == 0x91) { // how many heads and sectors the system will use
    unit.heads = (head_ & 15) + 1;
    unit.sectors = std::max<int>(1, count_);
    finish();
    return;
  }
  if (kind_ == Kind::kWd1003) {
    finish(kAborted);
    return;
  }
  switch (command_) {
  case 0xEC:
    identify();
    finish();
    phase_ = Phase::kReading;
    data_request_ = true;
    left_ = 0;
    break;
  case 0xC6:
    if (count_ > kMostMultiple || (count_ & (count_ - 1)) != 0) {
      finish(kAborted);
      break;
    }
    unit.multiple = count_;
    finish();
    break;
  case 0xE5: // is it turning
  case 0x98:
    count_ = 0xFF;
    finish();
    break;
  case 0xEF:
  case 0xE0:
  case 0xE1:
  case 0xE2:
  case 0xE3:
  case 0xE7:
  case 0x94:
  case 0x95:
  case 0x96:
  case 0x97:
    finish();
    break;
  default:
    finish(kAborted);
    break;
  }
}

void AtFixedDisk::load_block(std::int64_t time) {
  if ((command_ & 0xFE) == 0x40) { // a verification keeps what it reads
    std::uint64_t sector = 0;
    if (!locate(sector)) {
      finish(kNotFound);
    } else if (--left_ == 0) {
      finish();
    } else {
      next_sector();
      media_time_ += sector_time();
      event_ = media_time_;
    }
    return;
  }
  const int sectors = block_sectors();
  for (int i = 0; i < sectors; ++i) {
    std::uint64_t sector = 0;
    const auto place = static_cast<std::size_t>(i) * DiskImage::kSectorBytes;
    if (!locate(sector) ||
        !drive().disk->read(sector, std::span(buffer_).subspan(place).first<DiskImage::kSectorBytes>())) {
      finish(kNotFound);
      return;
    }
    --left_;
    count_ = static_cast<std::uint8_t>(left_);
    if (left_ > 0) {
      next_sector();
    }
    if (i > 0) {
      media_time_ += sector_time();
    }
  }
  position_ = 0;
  filled_ = static_cast<std::uint32_t>(sectors) * DiskImage::kSectorBytes;
  data_request_ = true;
  interrupt_ = true;
  event_ = kNever;
  // The drive reads on meanwhile.
  media_time_ = std::max(media_time_ + sector_time(), time + kShortTime);
}

void AtFixedDisk::store_block(std::int64_t time) {
  const auto sectors = static_cast<int>(filled_ / DiskImage::kSectorBytes);
  for (int i = 0; i < sectors; ++i) {
    if (command_ == 0x50) {
      break; // formatting: the data is the interleave, and the sectors stay as they are
    }
    std::uint64_t sector = 0;
    const auto place = static_cast<std::size_t>(i) * DiskImage::kSectorBytes;
    if (!locate(sector) ||
        !drive().disk->write(sector,
                             std::span<const std::uint8_t>(buffer_).subspan(place).first<DiskImage::kSectorBytes>())) {
      finish(kNotFound);
      return;
    }
    --left_;
    count_ = static_cast<std::uint8_t>(left_);
    if (left_ > 0) {
      next_sector();
    }
  }
  if (left_ <= 0 || command_ == 0x50) {
    finish();
    return;
  }
  position_ = 0;
  filled_ = static_cast<std::uint32_t>(block_sectors()) * DiskImage::kSectorBytes;
  phase_ = Phase::kWriting;
  data_request_ = true;
  interrupt_ = true;
  event_ = kNever;
  media_time_ = std::max(media_time_ + sectors * sector_time(), time);
}

void AtFixedDisk::run_to(std::int64_t time) {
  while (event_ <= time) {
    const std::int64_t at = event_;
    switch (phase_) {
    case Phase::kCommand:
      end_command();
      break;
    case Phase::kReading:
      load_block(at);
      break;
    case Phase::kStoring:
      store_block(at);
      break;
    default:
      event_ = kNever;
      break;
    }
  }
}

// ---- data ----

std::uint16_t AtFixedDisk::read_data(std::int64_t time) {
  run_to(time);
  if (phase_ != Phase::kReading || !data_request_) {
    return 0xFFFF;
  }
  const auto value = static_cast<std::uint16_t>(buffer_[position_] | buffer_[position_ + 1] << 8);
  position_ += 2;
  if (position_ >= filled_) {
    data_request_ = false;
    if (left_ > 0) {
      event_ = std::max(media_time_, time + kShortTime);
    } else {
      phase_ = Phase::kIdle;
    }
  }
  return value;
}

void AtFixedDisk::write_data(std::uint16_t value, std::int64_t time) {
  run_to(time);
  if (phase_ != Phase::kWriting || !data_request_) {
    return;
  }
  buffer_[position_] = static_cast<std::uint8_t>(value);
  buffer_[position_ + 1] = static_cast<std::uint8_t>(value >> 8);
  position_ += 2;
  if (position_ >= filled_) {
    data_request_ = false;
    phase_ = Phase::kStoring;
    event_ = std::max(media_time_, time + kShortTime);
  }
}

// IDENTIFY DRIVE.
void AtFixedDisk::identify() {
  buffer_.fill(0);
  const Drive& unit = drive();
  const DiskShape shape = unit.disk->shape();
  const auto word = [this](std::size_t index, std::uint32_t value) {
    buffer_[index * 2] = static_cast<std::uint8_t>(value);
    buffer_[index * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  const auto text = [this](std::size_t index, std::size_t bytes, std::string_view value) {
    for (std::size_t i = 0; i < bytes; ++i) {
      buffer_[index * 2 + (i ^ 1)] = static_cast<std::uint8_t>(i < value.size() ? value[i] : ' ');
    }
  };
  const auto total = static_cast<std::uint32_t>(std::min<std::uint64_t>(unit.disk->sectors(), 0x0FFFFFFF));
  word(0, 0x0040); // a fixed drive
  word(1, static_cast<std::uint32_t>(std::min(shape.cylinders, 16383)));
  word(3, static_cast<std::uint32_t>(shape.heads));
  word(6, static_cast<std::uint32_t>(shape.sectors));
  text(10, 20, "1");
  word(20, 3);  // a buffer that works both ways
  word(21, 64); // sectors
  text(23, 8, "1.0");
  text(27, 40, "VITRINE HARD DISK");
  word(47, kMostMultiple);
  word(49, 0x0200); // it takes logical block addresses
  word(51, 0x0200);
  word(53, 1);
  const std::uint32_t track = static_cast<std::uint32_t>(unit.heads) * static_cast<std::uint32_t>(unit.sectors);
  const std::uint32_t cylinders = std::min<std::uint32_t>(total / std::max(1U, track), 65535);
  word(54, cylinders);
  word(55, static_cast<std::uint32_t>(unit.heads));
  word(56, static_cast<std::uint32_t>(unit.sectors));
  word(57, cylinders * track);
  word(58, cylinders * track >> 16);
  word(59, unit.multiple != 0 ? 0x100U | static_cast<std::uint32_t>(unit.multiple) : 0);
  word(60, total);
  word(61, total >> 16);
  position_ = 0;
  filled_ = DiskImage::kSectorBytes;
}

void AtFixedDisk::sync_state(emu::StateArchive& archive) {
  archive.section("AtFixedDisk", 1, [&] {
    for (Drive& unit : drives_) {
      archive.sync("heads", unit.heads);
      archive.sync("sectors", unit.sectors);
      archive.sync("cylinder", unit.cylinder);
      archive.sync("multiple", unit.multiple);
    }
    archive.sync("error", error_);
    archive.sync("features", features_);
    archive.sync("count", count_);
    archive.sync("sector", sector_);
    archive.sync("cylinder_low", cylinder_low_);
    archive.sync("cylinder_high", cylinder_high_);
    archive.sync("head", head_);
    archive.sync("control", control_);
    archive.sync("command", command_);
    archive.sync("phase", phase_);
    archive.sync("data_request", data_request_);
    archive.sync("failed", failed_);
    archive.sync("interrupt", interrupt_);
    archive.sync("left", left_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("filled", filled_);
    archive.sync("event", event_);
    archive.sync("media_time", media_time_);
    archive.sync("steps", steps_);
  });
}

} // namespace vitrine::devices
