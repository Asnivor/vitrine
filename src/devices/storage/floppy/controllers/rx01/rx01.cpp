// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/rx01/rx01.h"

#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kTracks = 77;
constexpr int kCellsPerByte = 16;
constexpr int kGap3 = 20;

// DEC's times for the drive, and an estimate of the controller's own for a byte.
constexpr int kStepMicroseconds = 6000;
constexpr int kSettleMicroseconds = 25000;
constexpr int kByteMicroseconds = 18;

} // namespace

void Rx01::connect(std::span<FloppyDrive* const> drives, std::int64_t clock_hz) {
  std::copy_n(drives.begin(), kDrives, drives_.begin());
  clock_hz_ = clock_hz;
  for (FloppyDrive* unit : drives_) {
    unit->configure_timing(clock_hz);
    unit->motor_on = true; // the disks turn as long as there is power
  }
}

// The heads go home and the first drive's first sector is read. Here that takes no time.
void Rx01::reset() {
  control_ = kDone;
  state_ = State::Idle;
  interrupt_ = false;
  status_ = kInitialised;
  error_ = 0;
  data_ = status_;
  wait_ = 0;
  for (FloppyDrive* unit : drives_) {
    unit->seek_to(0);
  }
}

std::uint8_t Rx01::read_data() {
  const std::uint8_t value = data_;
  if (state_ == State::Empty && (control_ & kTransfer) != 0) {
    control_ = static_cast<std::uint16_t>(control_ & ~kTransfer);
    ++position_;
    wait_ = microseconds(kByteMicroseconds);
  }
  return value;
}

void Rx01::write_control(std::uint16_t value) {
  const bool enable = (value & kEnable) != 0;
  const bool was_enabled = (control_ & kEnable) != 0;
  if ((value & kInitialise) != 0) {
    reset();
  }
  control_ = static_cast<std::uint16_t>((control_ & ~kEnable) | (enable ? kEnable : 0));
  if ((value & (kGo | kInitialise)) == kGo && state_ == State::Idle) {
    command_ = (value >> 1) & 7;
    unit_ = (value & kUnit) != 0 ? 1 : 0;
    begin();
    return;
  }
  if (!enable) {
    interrupt_ = false;
  } else if (!was_enabled && (control_ & kDone) != 0) {
    interrupt_ = true;
  }
}

void Rx01::begin() {
  control_ = static_cast<std::uint16_t>(control_ & ~(kDone | kTransfer | kError));
  interrupt_ = false;
  position_ = 0;
  wait_ = microseconds(kByteMicroseconds);
  if (command_ != kReadError) {
    status_ = 0;
    error_ = 0;
  }
  switch (command_) {
  case kFillBuffer:
    state_ = State::Fill;
    break;
  case kEmptyBuffer:
    state_ = State::Empty;
    break;
  case kWriteSector:
  case kReadSector:
  case kWriteDeleted:
    state_ = State::SectorNumber;
    break;
  default:
    state_ = State::Status;
    if (command_ == kReadStatus) {
      wait_ = drive().cycles_per_revolution(); // it looks for the index
    }
    break;
  }
}

void Rx01::write_data(std::uint8_t value) {
  if ((control_ & kTransfer) == 0) {
    return;
  }
  switch (state_) {
  case State::Fill:
    buffer_[position_] = value;
    ++position_;
    break;
  case State::SectorNumber:
    sector_ = value & 037;
    state_ = State::TrackNumber;
    break;
  case State::TrackNumber:
    track_ = value & 0177;
    state_ = State::Seek;
    break;
  default:
    return;
  }
  control_ = static_cast<std::uint16_t>(control_ & ~kTransfer);
  wait_ = microseconds(kByteMicroseconds);
}

void Rx01::clock(int cycles) {
  for (FloppyDrive* unit : drives_) {
    unit->clock(cycles);
  }
  if (state_ == State::Idle || (control_ & kTransfer) != 0) {
    return;
  }
  wait_ -= cycles;
  while (wait_ <= 0 && state_ != State::Idle && (control_ & kTransfer) == 0) {
    next_step();
  }
}

void Rx01::request() {
  control_ |= kTransfer;
  wait_ = 0;
}

void Rx01::next_step() {
  switch (state_) {
  case State::Fill:
    if (position_ == kSectorBytes) {
      finish();
    } else {
      request();
    }
    break;
  case State::Empty:
    if (position_ == kSectorBytes) {
      finish();
    } else {
      data_ = buffer_[position_];
      request();
    }
    break;
  case State::SectorNumber:
  case State::TrackNumber:
    request();
    break;
  case State::Seek:
    seek();
    break;
  case State::Search:
    find_sector();
    break;
  case State::Sector:
    if (command_ == kReadSector) {
      read_sector();
    } else {
      write_sector();
    }
    break;
  case State::Status:
    if (command_ == kReadStatus && drive().ready() && drive().at_speed()) {
      status_ |= kReady;
    }
    finish();
    if (command_ == kReadError) {
      data_ = error_;
    }
    break;
  case State::Idle:
    break;
  }
}

void Rx01::seek() {
  if (track_ >= kTracks) {
    fail(kNoSuchTrack);
    return;
  }
  if (!drive().ready()) {
    wait_ += drive().cycles_per_revolution();
    state_ = State::Search; // which finds nothing
    return;
  }
  const int cylinder = drive().current_cylinder();
  if (cylinder == track_) {
    state_ = State::Search;
    return;
  }
  drive().step(cylinder < track_);
  wait_ += microseconds(kStepMicroseconds);
  if (drive().current_cylinder() == track_) {
    wait_ += microseconds(kSettleMicroseconds);
  }
}

// Waits until the sector's last byte has passed the head.
void Rx01::find_sector() {
  if (!drive().ready()) {
    fail(kNoSignal);
    return;
  }
  if (!drive().at_speed()) {
    wait_ += drive().cycles_per_revolution();
    return;
  }
  const auto track = drive().current_track(0);
  if (track && track->cell_count() > 0) {
    for (const auto& found : mfm_format::decode_sector_locations(*track, weak_)) {
      if (found.sector.r != sector_ || found.sector.c != track_ || !found.sector.id_crc_ok) {
        continue;
      }
      constexpr std::int64_t kSectorCells = std::int64_t{kSectorBytes} * kCellsPerByte;
      const std::int64_t revolution = drive().cycles_per_revolution();
      const std::int64_t end = (found.data_start_cell + kSectorCells) * revolution / track->cell_count();
      const std::int64_t length = kSectorCells * revolution / track->cell_count();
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

void Rx01::read_sector() {
  const auto track = drive().current_track(0);
  if (track) {
    for (const auto& sector : mfm_format::decode_sectors(*track, weak_)) {
      if (sector.r != sector_ || sector.c != track_ || !sector.has_data || sector.data.size() < kSectorBytes) {
        continue;
      }
      std::copy_n(sector.data.begin(), kSectorBytes, buffer_.begin());
      if (sector.deleted) {
        status_ |= kDeleted;
      }
      if (sector.data_crc_ok) {
        finish();
      } else {
        status_ |= kCheckError;
        fail(kBadData);
      }
      return;
    }
  }
  fail(kNoSector);
}

void Rx01::write_sector() {
  const auto track = drive().current_track(0);
  if (track && !drive().write_protected()) {
    auto sectors = mfm_format::to_track_sectors(*track, weak_);
    for (auto& sector : sectors) {
      if (sector.r != sector_ || sector.c != track_) {
        continue;
      }
      sector.data.assign(buffer_.begin(), buffer_.end());
      sector.data_crc_error = false;
      sector.deleted = command_ == kWriteDeleted;
      drive().write_track(0, mfm_format::build_standard_track(sectors, kGap3));
      if (sector.deleted) {
        status_ |= kDeleted;
      }
      finish();
      return;
    }
  }
  fail(kNoSector);
}

void Rx01::fail(std::uint8_t code) {
  error_ = code;
  control_ |= kError;
  finish();
}

void Rx01::finish() {
  state_ = State::Idle;
  wait_ = 0;
  data_ = status_;
  control_ |= kDone;
  if ((control_ & kEnable) != 0) {
    interrupt_ = true;
  }
}

void Rx01::sync_state(emu::StateArchive& archive) {
  archive.section("rx01", 1, [&] {
    archive.sync("control", control_);
    archive.sync("state", state_);
    archive.sync("command", command_);
    archive.sync("unit", unit_);
    archive.sync("interrupt", interrupt_);
    archive.sync("data", data_);
    archive.sync("status", status_);
    archive.sync("error", error_);
    archive.sync("sector", sector_);
    archive.sync("track", track_);
    archive.sync("position", position_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("wait", wait_);
    std::uint64_t seed = weak_.state();
    archive.sync("weak", seed);
    weak_.set_state(seed);
  });
}

} // namespace vitrine::devices
