// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/advantage/disk_controller.h"

#include <algorithm>

namespace vitrine::cores::advantage {
namespace {

constexpr std::int64_t kMicrosecond = 4;
constexpr std::int64_t kSectorClocks = 20'000 * kMicrosecond; // 300 turns a minute
constexpr std::int64_t kMarkClocks = 3'000 * kMicrosecond;    // the sector mark is low this long before the next hole
constexpr std::int64_t kNumberClocks = 50 * kMicrosecond;
constexpr std::int64_t kByteClocks = 32 * kMicrosecond;
// A sector: 33 bytes of nothing, which start with the write about 100 microseconds after the hole, the sync byte, the
// sector's address, its data and their checksum.
constexpr int kPreamble = 33;
constexpr std::int64_t kSyncClocks = 100 * kMicrosecond + kPreamble * kByteClocks;
constexpr std::uint8_t kSyncByte = 0xFB;

constexpr std::uint8_t kStep = 0x10, kStepIn = 0x20, kSide = 0x40;                             // the control register
constexpr std::uint8_t kProtected = 0x10, kTrackZero = 0x20, kSectorMark = 0x40, kData = 0x80; // the status

// As North Star's DOS, CP/M and graphics system write it and look for it: the cylinder's two low bits, the side and the
// sector. (The manual says 16 times the track, and the sector.)
std::uint8_t address_byte(int cylinder, int side, int number) {
  return static_cast<std::uint8_t>((cylinder & 3) << 6 | side << 4 | number);
}
std::uint8_t add_to_checksum(std::uint8_t checksum, std::uint8_t value) {
  const int mixed = checksum ^ value;
  return static_cast<std::uint8_t>(mixed << 1 | mixed >> 7);
}

} // namespace

void DiskController::reset() {
  selected_ = -1;
  side_ = 0;
  step_ = reading_ = writing_ = false;
}

void DiskController::set_motors(bool on) {
  if (motors_ && !on) { // the control register is cleared with them
    reset();
  }
  motors_ = on;
}

void DiskController::write_control(std::uint8_t value) {
  constexpr std::uint8_t kFirst = 0x01, kSecond = 0x02;
  selected_ = (value & kFirst) != 0 ? 0 : (value & kSecond) != 0 ? 1 : -1;
  side_ = (value & kSide) != 0 ? 1 : 0;
  const bool step = (value & kStep) != 0;
  if (step_ && !step && selected_ >= 0) {
    Drive& drive = drives_[static_cast<std::size_t>(selected_)];
    const int to = std::clamp(drive.cylinder + ((value & kStepIn) != 0 ? 1 : -1), 0, kTracks - 1);
    drive.steps += to != drive.cylinder ? 1 : 0;
    drive.cylinder = to;
  }
  step_ = step;
}

devices::HardSectorDisk* DiskController::turning() const {
  if (!motors_ || selected_ < 0) {
    return nullptr;
  }
  devices::HardSectorDisk* disk = drives_[static_cast<std::size_t>(selected_)].disk.get();
  return disk != nullptr && disk->layout().sector_bytes == kSectorBytes ? disk : nullptr;
}

std::uint8_t DiskController::status(std::int64_t now) const {
  int bits = 0;
  if (selected_ >= 0) {
    const Drive& drive = drives_[static_cast<std::size_t>(selected_)];
    bits |= drive.cylinder == 0 ? kTrackZero : 0;
    bits |= drive.disk != nullptr && drive.disk->write_protected ? kProtected : 0;
  }
  if (turning() == nullptr || now % kSectorClocks < kSectorClocks - kMarkClocks) {
    bits |= kSectorMark;
  }
  if (reading_ && turning() != nullptr && now >= start_ + kSyncClocks) {
    bits |= kData;
  }
  return static_cast<std::uint8_t>(bits);
}

int DiskController::sector(std::int64_t now) const {
  constexpr int kIndex = 15; // its hole is in the middle of the last sector
  const std::int64_t at = std::max<std::int64_t>(now - kNumberClocks, 0);
  const int number = static_cast<int>(at / kSectorClocks % kSectors);
  return number == kSectors - 1 && at % kSectorClocks >= kSectorClocks / 2 ? kIndex : number;
}

void DiskController::take_place(std::int64_t now) {
  start_ = now - now % kSectorClocks;
  number_ = static_cast<int>(now / kSectorClocks % kSectors);
  cylinder_ = selected_ >= 0 ? drives_[static_cast<std::size_t>(selected_)].cylinder : 0;
  head_ = side_;
  count_ = 0;
}

void DiskController::begin_read(std::int64_t now) {
  take_place(now);
  reading_ = true;
  writing_ = false;
  synced_ = false;
}

void DiskController::begin_write(std::int64_t now) {
  const devices::HardSectorDisk* disk = turning();
  take_place(now);
  reading_ = false;
  writing_ = disk != nullptr && !disk->write_protected;
  synced_ = false;
  written_ = 0;
}

// With no disk the real machine would wait for ever, and lose its memory.
DiskController::Transfer DiskController::read_sync(std::int64_t now) {
  const devices::HardSectorDisk* disk = turning();
  if (!reading_ || disk == nullptr || !disk->has_track(cylinder_, head_)) {
    return {0xFF, now};
  }
  synced_ = true;
  count_ = 0;
  checksum_ = 0;
  return {kSyncByte, start_ + kSyncClocks + kByteClocks};
}

DiskController::Transfer DiskController::read(std::int64_t now) {
  const devices::HardSectorDisk* disk = turning();
  if (!reading_ || !synced_ || disk == nullptr) {
    return {0xFF, now};
  }
  const int at = count_++ - 1; // the address comes first
  std::uint8_t value = 0;
  if (at < 0) {
    value = address_byte(cylinder_, head_, number_);
  } else if (at < kSectorBytes) {
    value = disk->sector(cylinder_, head_, number_)[static_cast<std::size_t>(at)];
    checksum_ = add_to_checksum(checksum_, value);
  } else if (at == kSectorBytes) {
    value = checksum_;
  }
  return {value, start_ + kSyncClocks + (at + 3) * kByteClocks};
}

std::int64_t DiskController::write(std::uint8_t value, std::int64_t now) {
  if (!writing_) {
    return now;
  }
  const std::int64_t until = start_ + kSyncClocks - (kPreamble - 1 - count_) * kByteClocks;
  ++count_;
  devices::HardSectorDisk* disk = turning();
  if (!synced_) {
    synced_ = value == kSyncByte;
  } else if (disk != nullptr) {
    const int at = written_++ - 1;
    if (at >= 0 && at < kSectorBytes && disk->has_track(cylinder_, head_)) {
      disk->write_byte(cylinder_, head_, number_, at, value);
    } else if (at == kSectorBytes) {
      writing_ = false;
    }
  }
  return until;
}

void DiskController::sync_state(emu::StateArchive& archive) {
  archive.section("advantage_disks", 1, [&] {
    for (Drive& drive : drives_) {
      archive.sync("cylinder", drive.cylinder);
      archive.sync("steps", drive.steps);
      if (archive.is_reading()) {
        drive.cylinder = std::clamp(drive.cylinder, 0, kTracks - 1);
      }
    }
    archive.sync("motors", motors_);
    archive.sync("selected", selected_);
    archive.sync("side", side_);
    archive.sync("step", step_);
    archive.sync("reading", reading_);
    archive.sync("writing", writing_);
    archive.sync("start", start_);
    archive.sync("cylinder_taken", cylinder_);
    archive.sync("head", head_);
    archive.sync("number", number_);
    archive.sync("count", count_);
    archive.sync("synced", synced_);
    archive.sync("written", written_);
    archive.sync("checksum", checksum_);
    if (archive.is_reading()) {
      selected_ = std::clamp(selected_, -1, static_cast<int>(kDrives) - 1);
      side_ = std::clamp(side_, 0, 1);
      cylinder_ = std::clamp(cylinder_, 0, kTracks - 1);
      head_ = std::clamp(head_, 0, 1);
      number_ = std::clamp(number_, 0, kSectors - 1);
      count_ = std::clamp(count_, 0, 1 << 20);
      written_ = std::clamp(written_, 0, 1 << 20);
    }
  });
}

} // namespace vitrine::cores::advantage
