// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/devices/bus/apricot/expansion/winchester.cpp (the board's ports and buffer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/apricot/winchester.h"

#include <algorithm>
#include <cstdlib>
#include <span>

namespace vitrine::cores::apricot {
namespace {

constexpr int kSectors = 16; // on a track
constexpr std::size_t kSectorBytes = devices::DiskImage::kSectorBytes;
constexpr std::int64_t kMillisecond = 5000;
constexpr std::int64_t kSectorTime = kMillisecond * 1000 / 60 / kSectors;

// The WD1010's registers.
constexpr std::size_t kCount = 2;
constexpr std::size_t kSector = 3;
constexpr std::size_t kCylinderLow = 4;
constexpr std::size_t kCylinderHigh = 5;

// Its commands, by their top four bits.
constexpr int kRestore = 1;
constexpr int kRead = 2;
constexpr int kWrite = 3;
constexpr int kScan = 4;
constexpr int kFormat = 5;
constexpr int kSeek = 7;
constexpr int kLateInterrupt = 0x08; // of a read
constexpr int kMultiple = 0x04;

constexpr std::uint8_t kAborted = 0x04;
constexpr std::uint8_t kNotFound = 0x10;

} // namespace

void Winchester::attach(devices::DiskImage* disk) {
  reattach(disk);
  at_cylinder_ = 0;
}

void Winchester::reattach(devices::DiskImage* disk) {
  disk_ = disk;
  measure();
}

// The disk's own label says how many heads it has, as a power of two; the ROM takes it for four before it has read it.
void Winchester::measure() {
  constexpr std::size_t kHeadsAt = 0x5D;
  heads_ = 4;
  cylinders_ = 0;
  if (disk_ == nullptr) {
    return;
  }
  std::array<std::uint8_t, kSectorBytes> label{};
  if (disk_->read(0, label) && label[kHeadsAt] >= 3 && label[kHeadsAt] <= 5) {
    heads_ = 1 << (label[kHeadsAt] - 2);
  }
  cylinders_ = static_cast<int>(std::min<std::uint64_t>(
      disk_->sectors() / (static_cast<std::uint64_t>(heads_) * static_cast<std::uint64_t>(kSectors)), 2048));
}

void Winchester::reset() {
  registers_ = {};
  error_ = 0;
  command_ = 0;
  stage_ = Stage::kIdle;
  event_ = kNever;
  data_request_ = false;
  interrupt_ = false;
  position_ = 0;
  processor_has_buffer_ = true;
  buffer_ready_ = false;
  clear_line_ = false;
  drive_ = 0;
  head_ = 0;
}

std::uint8_t Winchester::status() const {
  constexpr int kError = 0x01;
  constexpr int kDataRequest = 0x08;
  constexpr int kSeekDone = 0x10;
  constexpr int kReady = 0x40;
  constexpr int kBusy = 0x80;
  int value = selected() ? kReady | kSeekDone : 0;
  value |= data_request_ ? kDataRequest : 0;
  value |= error_ != 0 ? kError : 0;
  value |= busy() ? kBusy : 0;
  return static_cast<std::uint8_t>(value);
}

std::uint8_t Winchester::read(int port) {
  constexpr int kBufferPort = 0x1F0;
  if (port == kBufferPort) {
    if (!processor_has_buffer_) {
      return 0xFF;
    }
    const std::uint8_t value = buffer_[position_];
    position_ = static_cast<std::uint16_t>(std::min<std::size_t>(position_ + std::size_t{1}, kBufferBytes - 1));
    return value;
  }
  if (port >= 0x100) {
    return interrupt_ ? 1 : 0;
  }
  switch (port >> 1 & 7) {
  case 0: return 0xFF;
  case 1: return error_;
  case 7: interrupt_ = false; return status();
  default: return registers_[static_cast<std::size_t>(port >> 1 & 7)];
  }
}

void Winchester::write(int port, std::uint8_t value) {
  constexpr int kBufferPort = 0x1F0;
  if (port == kBufferPort) {
    if (processor_has_buffer_) {
      buffer_[position_] = value;
      position_ = static_cast<std::uint16_t>(std::min<std::size_t>(position_ + std::size_t{1}, kBufferBytes - 1));
    }
    return;
  }
  const int reg = port >> 1 & 7;
  if (port >= 0x100) {
    set_line(reg, (value & 1) != 0);
  } else if (!busy()) {
    if (reg == 7) {
      command(value);
    } else {
      registers_[static_cast<std::size_t>(reg)] = value;
    }
  }
}

void Winchester::set_line(int line, bool high) {
  const auto with = [high](std::uint8_t value, int bit) {
    return static_cast<std::uint8_t>(high ? value | 1 << bit : value & ~(1 << bit));
  };
  switch (line) {
  case 3: drive_ = with(drive_, 0); break;
  case 4:
    buffer_ready_ = high;
    if (high && stage_ == Stage::kWaiting) {
      data_request_ = false;
      stage_ = Stage::kSector;
      event_ = now_ + kSectorTime;
    }
    break;
  case 5:
    if (clear_line_ && !high) {
      position_ = 0;
    }
    clear_line_ = high;
    break;
  case 6: processor_has_buffer_ = !high; break;
  case 7: drive_ = with(drive_, 1); break;
  default: head_ = with(head_, line); break;
  }
}

void Winchester::command(std::uint8_t value) {
  command_ = value;
  error_ = 0;
  interrupt_ = false;
  data_request_ = false;
  if (!selected()) {
    finish(kAborted);
    return;
  }
  const int kind = value >> 4;
  if (kind == kWrite || kind == kFormat) {
    at_cylinder_ = cylinder();
    if (buffer_ready_) {
      stage_ = Stage::kSector;
      event_ = now_ + kSectorTime;
    } else {
      stage_ = Stage::kWaiting;
      data_request_ = true;
      event_ = kNever;
    }
    return;
  }
  if (kind != kRestore && kind != kRead && kind != kScan && kind != kSeek) {
    finish(kAborted);
    return;
  }
  const int target = kind == kRestore ? 0 : kind == kScan ? at_cylinder_ : cylinder();
  const int distance = std::abs(target - at_cylinder_);
  at_cylinder_ = target;
  constexpr std::int64_t kSettle = 3 * kMillisecond;
  stage_ = Stage::kMoving;
  event_ = now_ + (distance == 0 ? kSectorTime : kSettle + distance * kMillisecond / 8);
}

void Winchester::run_to(std::int64_t now) {
  now_ = now;
  if (now < event_) {
    return;
  }
  if (stage_ == Stage::kSector) {
    do_sector();
    return;
  }
  switch (command_ >> 4) {
  case kRead:
    stage_ = Stage::kSector;
    event_ = now_ + kSectorTime;
    break;
  case kScan:
    // The first sector to come by; its number is any of the track's.
    registers_[kCylinderLow] = static_cast<std::uint8_t>(at_cylinder_ & 0xFF);
    registers_[kCylinderHigh] = static_cast<std::uint8_t>(at_cylinder_ >> 8);
    registers_[kSector] = 0;
    finish(at_cylinder_ < cylinders_ && head_ < heads_ ? std::uint8_t{0} : kNotFound);
    break;
  default: finish(0); break;
  }
}

bool Winchester::locate(int sector, std::uint64_t& position) const {
  if (sector >= kSectors || head_ >= heads_ || cylinder() >= cylinders_) {
    return false;
  }
  position = static_cast<std::uint64_t>((cylinder() * heads_ + head_) * kSectors + sector);
  return true;
}

void Winchester::do_sector() {
  std::uint64_t position = 0;
  if (command_ >> 4 == kFormat) {
    // The buffer has the order of the sectors, which an image has no place for. They come out filled.
    std::array<std::uint8_t, kSectorBytes> blank;
    blank.fill(0xE5);
    for (int sector = 0; sector < kSectors; ++sector) {
      if (!locate(sector, position) || !disk_->write(position, blank)) {
        finish(kNotFound);
        return;
      }
    }
    finish(0);
    return;
  }

  if (!locate(registers_[kSector], position)) {
    finish(kNotFound);
    return;
  }
  const std::size_t start = std::min<std::size_t>(position_, kBufferBytes - kSectorBytes);
  const std::span<std::uint8_t, kSectorBytes> data(&buffer_[start], kSectorBytes);
  if (command_ >> 4 == kRead) {
    static_cast<void>(disk_->read(position, data));
  } else {
    static_cast<void>(disk_->write(position, data));
  }
  position_ = static_cast<std::uint16_t>(std::min(start + kSectorBytes, kBufferBytes - 1));
  next_sector();
}

void Winchester::next_sector() {
  const bool reading = command_ >> 4 == kRead;
  if (reading) {
    data_request_ = true;
    interrupt_ = interrupt_ || (command_ & kLateInterrupt) == 0;
  }
  if ((command_ & kMultiple) == 0) {
    finish(0);
    return;
  }
  ++registers_[kSector];
  --registers_[kCount];
  if (registers_[kCount] == 0) {
    finish(0);
    return;
  }
  event_ = now_ + kSectorTime;
}

void Winchester::finish(std::uint8_t error) {
  error_ = error;
  stage_ = Stage::kIdle;
  event_ = kNever;
  interrupt_ = true;
}

void Winchester::sync_state(emu::StateArchive& archive) {
  archive.section("winchester", 1, [&] {
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("position", position_);
    archive.sync("processor_has_buffer", processor_has_buffer_);
    archive.sync("buffer_ready", buffer_ready_);
    archive.sync("clear_line", clear_line_);
    archive.sync("drive", drive_);
    archive.sync("head", head_);
    archive.sync_array("registers", std::span(registers_));
    archive.sync("error", error_);
    archive.sync("command", command_);
    archive.sync("stage", stage_);
    archive.sync("data_request", data_request_);
    archive.sync("interrupt", interrupt_);
    archive.sync("at_cylinder", at_cylinder_);
    archive.sync("now", now_);
    archive.sync("event", event_);
    archive.sync("heads", heads_);
    archive.sync("cylinders", cylinders_);
    if (archive.is_reading()) {
      position_ = static_cast<std::uint16_t>(position_ & (kBufferBytes - 1));
      if (disk_ == nullptr) {
        stage_ = Stage::kIdle;
        event_ = kNever;
      }
    }
  });
}

} // namespace vitrine::cores::apricot
