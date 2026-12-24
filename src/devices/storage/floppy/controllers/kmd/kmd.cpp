// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/kmd/kmd.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kCylinders = 80;
constexpr int kSectors = 10;
constexpr int kSectorWords = 256;
constexpr int kSectorBytes = 2 * kSectorWords;
constexpr int kCellsPerByte = 16;
constexpr std::uint8_t kSizeCode = 2; // of 512 bytes
constexpr int kGap3 = 36;

// The drives' own times, and an estimate of how long the motors go on turning.
constexpr int kStepMilliseconds = 6;
constexpr int kSettleMilliseconds = 15;
constexpr int kMotorMilliseconds = 3000;

} // namespace

void Kmd::connect(std::span<FloppyDrive* const> drives, std::int64_t clock_hz) {
  std::copy_n(drives.begin(), kDrives, drives_.begin());
  clock_hz_ = clock_hz;
  for (FloppyDrive* unit : drives_) {
    unit->configure_timing(clock_hz);
  }
}

void Kmd::reset() {
  control_ = kDone;
  errors_ = 0;
  state_ = State::Idle;
  interrupt_ = false;
  wait_ = 0;
}

std::uint16_t Kmd::read_data() const {
  constexpr int kUnitShift = 8;
  constexpr int kHeadShift = 10;
  return static_cast<std::uint16_t>(errors_ | kReady | (unit_ << kUnitShift) | (head_ << kHeadShift));
}

void Kmd::write_control(std::uint16_t value) {
  if ((value & kReset) != 0) {
    reset();
    return;
  }
  const bool was_enabled = (control_ & kEnable) != 0;
  control_ = static_cast<std::uint16_t>((control_ & ~(kEnable | kExtension)) | (value & (kEnable | kExtension)));
  if ((value & kGo) != 0 && state_ == State::Idle) {
    command_ = (value >> 1) & 0x0F;
    control_ = static_cast<std::uint16_t>((control_ & ~(kDone | kError)) | kTransfer);
    interrupt_ = false;
    state_ = State::Address;
    if (command_ == kReadErrors) {
      control_ = static_cast<std::uint16_t>(control_ & ~kTransfer); // the last errors stay to be read
      finish();
    } else {
      errors_ = 0;
    }
    return;
  }
  if ((control_ & kEnable) == 0) {
    interrupt_ = false;
  } else if (!was_enabled && (control_ & kDone) != 0) {
    interrupt_ = true;
  }
}

void Kmd::write_data(std::uint16_t value) {
  if (state_ != State::Address) {
    return;
  }
  constexpr int kExtensionShift = 8;
  control_ = static_cast<std::uint16_t>(control_ & ~kTransfer);
  block_ = (static_cast<std::uint32_t>(control_ & kExtension) << kExtensionShift) | (value & 0xFFFEu);
  if (command_ == kLoad) {
    // the disk's first sector to address 0; the register has the drive's number
    unit_ = (value >> 1) & 3;
    head_ = 0;
    cylinder_ = 0;
    sector_ = 1;
    address_ = 0;
    words_ = kSectorWords;
    begin();
  } else if (command_ > kSeek) {
    finish(); // the parameters set are the drives' times, which are what they are
  } else if (!read_block()) {
    fail(kNoMemory);
  } else if (cylinder_ >= kCylinders) {
    fail(kCylinderError);
  } else if (sector_ < 1 || sector_ > kSectors) {
    fail(kNoSector);
  } else {
    begin();
  }
}

// The four words: the drive, the head and the high part of the data's address; its low part; the sector and the
// cylinder; the number of words.
bool Kmd::read_block() {
  constexpr std::uint32_t kWords = 4;
  std::array<std::uint16_t, kWords> block{};
  for (std::uint32_t index = 0; index < kWords; ++index) {
    if (!host_.kmd_read(block_ + 2 * index, block[index])) {
      return false;
    }
  }
  unit_ = block[0] & 3;
  head_ = (block[0] >> 2) & 1;
  address_ = ((block[0] & 0x3F00u) << 8) | (block[1] & 0xFFFEu);
  sector_ = block[2] & 0xFF;
  cylinder_ = block[2] >> 8;
  words_ = block[3];
  if (command_ == kReadTrack) {
    sector_ = 1;
    words_ = kSectors * kSectorWords;
  } else if (command_ == kReadId || command_ == kFormat || command_ == kSeek) {
    sector_ = 1;
    words_ = 0;
  }
  return true;
}

void Kmd::begin() {
  for (FloppyDrive* unit : drives_) {
    unit->motor_on = true;
  }
  motor_time_ = milliseconds(kMotorMilliseconds);
  state_ = State::Seek;
  wait_ = 0;
}

void Kmd::clock(int cycles) {
  for (FloppyDrive* unit : drives_) {
    unit->clock(cycles);
  }
  if (state_ != State::Idle && state_ != State::Address) {
    wait_ -= cycles;
    while (wait_ <= 0 && state_ != State::Idle) {
      next_step();
    }
  } else if (motor_time_ > 0) {
    motor_time_ -= cycles;
    if (motor_time_ <= 0) {
      for (FloppyDrive* unit : drives_) {
        unit->motor_on = false;
      }
    }
  }
}

void Kmd::next_step() {
  switch (state_) {
  case State::Seek:
    if (!drive().ready()) {
      fail(kNoIndex);
    } else if (!drive().at_speed()) {
      wait_ += milliseconds(1);
    } else if (drive().current_cylinder() != cylinder_) {
      drive().step(drive().current_cylinder() < cylinder_);
      wait_ += milliseconds(kStepMilliseconds);
      if (drive().current_cylinder() == cylinder_) {
        wait_ += milliseconds(kSettleMilliseconds);
      }
    } else if (writes() && drive().write_protected()) {
      fail(kDataError);
    } else if (command_ == kFormat) {
      state_ = State::Sector;
      wait_ += drive().cycles_per_revolution();
    } else if (words_ == 0) {
      finish();
    } else {
      state_ = State::Search;
    }
    break;
  case State::Search:
    find_sector();
    break;
  case State::Sector:
    if (command_ == kFormat) {
      format_track();
    } else {
      move_sector();
    }
    break;
  case State::Idle:
  case State::Address:
    break;
  }
}

// Waits until the sector's last byte has passed the head.
void Kmd::find_sector() {
  const auto track = drive().current_track(head_);
  if (track && track->cell_count() > 0) {
    for (const auto& found : mfm_format::decode_sector_locations(*track, weak_)) {
      if (found.sector.r != sector_ || found.sector.c != cylinder_ || !found.sector.id_crc_ok) {
        continue;
      }
      const std::int64_t revolution = drive().cycles_per_revolution();
      const std::int64_t end =
          (found.data_start_cell + kSectorBytes * kCellsPerByte) * revolution / track->cell_count();
      const std::int64_t length = std::int64_t{kSectorBytes} * kCellsPerByte * revolution / track->cell_count();
      std::int64_t wait = (end - drive().rotation_cycles()) % revolution;
      if (wait < length) {
        wait += revolution; // the head is past the sector's beginning
      }
      state_ = State::Sector;
      wait_ += static_cast<int>(wait);
      return;
    }
  }
  fail(kNoSector);
}

void Kmd::move_sector() {
  const auto track = drive().current_track(head_);
  const bool moved = track && (writes() ? write_sector(track) : read_sector(track));
  if (!moved) {
    fail(errors_ == 0 ? kNoSector : errors_);
    return;
  }
  words_ -= std::min<std::uint32_t>(words_, kSectorWords);
  address_ += kSectorBytes;
  if (words_ == 0) {
    finish();
  } else {
    next_sector();
  }
}

bool Kmd::read_sector(const FluxDisk::Track& track) {
  for (const auto& sector : mfm_format::decode_sectors(*track, weak_)) {
    if (sector.r != sector_ || sector.c != cylinder_ || !sector.has_data || sector.data.size() < kSectorBytes) {
      continue;
    }
    const auto count = std::min<std::uint32_t>(words_, kSectorWords);
    for (std::uint32_t word = 0; word < count; ++word) {
      const auto value = static_cast<std::uint16_t>(sector.data[2 * word] | (sector.data[2 * word + 1] << 8));
      if (!host_.kmd_write(address_ + 2 * word, value)) {
        errors_ |= kNoMemory;
        return false;
      }
    }
    if (sector.deleted) {
      errors_ |= kMarked;
    }
    if (!sector.data_crc_ok) {
      errors_ |= kDataError;
      return false;
    }
    return true;
  }
  return false;
}

bool Kmd::write_sector(const FluxDisk::Track& track) {
  auto sectors = mfm_format::to_track_sectors(*track, weak_);
  for (auto& sector : sectors) {
    if (sector.r != sector_ || sector.c != cylinder_) {
      continue;
    }
    // what the program doesn't fill is zeros
    sector.data.assign(kSectorBytes, 0);
    const auto count = std::min<std::uint32_t>(words_, kSectorWords);
    for (std::uint32_t word = 0; word < count; ++word) {
      std::uint16_t value = 0;
      if (!host_.kmd_read(address_ + 2 * word, value)) {
        errors_ |= kNoMemory;
        return false;
      }
      sector.data[2 * word] = static_cast<std::uint8_t>(value & 0xFF);
      sector.data[2 * word + 1] = static_cast<std::uint8_t>(value >> 8);
    }
    sector.data_crc_error = false;
    sector.deleted = command_ == kWriteMarked;
    drive().write_track(head_, mfm_format::build_standard_track(sectors, kGap3));
    return true;
  }
  return false;
}

void Kmd::format_track() {
  std::vector<TrackSector> sectors;
  for (int number = 1; number <= kSectors; ++number) {
    TrackSector sector;
    sector.c = static_cast<std::uint8_t>(cylinder_);
    sector.h = static_cast<std::uint8_t>(head_);
    sector.r = static_cast<std::uint8_t>(number);
    sector.n = kSizeCode;
    sector.data.assign(kSectorBytes, 0);
    sectors.push_back(std::move(sector));
  }
  drive().write_track(head_, mfm_format::build_standard_track(sectors, kGap3));
  finish();
}

// The transfer goes on over the other side and the next cylinders.
void Kmd::next_sector() {
  state_ = State::Search;
  if (sector_ < kSectors) {
    ++sector_;
    return;
  }
  sector_ = 1;
  head_ ^= 1;
  if (head_ == 0) {
    ++cylinder_;
    state_ = State::Seek;
    if (cylinder_ >= kCylinders) {
      fail(kCylinderError);
    }
  }
}

void Kmd::fail(std::uint16_t error) {
  errors_ |= error;
  control_ |= kError;
  finish();
}

void Kmd::finish() {
  state_ = State::Idle;
  wait_ = 0;
  motor_time_ = milliseconds(kMotorMilliseconds);
  control_ |= kDone;
  if ((control_ & kEnable) != 0) {
    interrupt_ = true;
  }
}

void Kmd::sync_state(emu::StateArchive& archive) {
  archive.section("kmd", 1, [&] {
    archive.sync("control", control_);
    archive.sync("errors", errors_);
    archive.sync("state", state_);
    archive.sync("command", command_);
    archive.sync("interrupt", interrupt_);
    archive.sync("block", block_);
    archive.sync("unit", unit_);
    archive.sync("head", head_);
    archive.sync("cylinder", cylinder_);
    archive.sync("sector", sector_);
    archive.sync("address", address_);
    archive.sync("words", words_);
    archive.sync("wait", wait_);
    archive.sync("motor_time", motor_time_);
    std::uint64_t seed = weak_.state();
    archive.sync("weak", seed);
    weak_.set_state(seed);
  });
}

} // namespace vitrine::devices
