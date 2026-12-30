// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/mame/exidy/micropolis.cpp (the Micropolis controller's memory-mapped command, status and
//               data ports, its status bits, its sector advance and its stepping)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Micropolis controller for the Exidy Sorcerer's disk system. MAME's driver models the read side, guessing
// the sector number by advancing it on every status read; the write side (command 4 and the 270-byte data
// stream) is taken from the Sorcerer CP/M 2.2 BIOS, which writes &FF, the track, the sector, ten zeroes, the
// 256 data bytes and the checksum to &BE02. See docs/sorcerer.md.

#include "cores/sorcerer/micropolis.h"

#include "devices/storage/floppy/formats/sorcerer/sorcerer_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <span>
#include <vector>

namespace vitrine::cores::sorcerer {

namespace {
constexpr std::uint8_t kStatusReady = 0x80;   // the record under the head is complete
constexpr std::uint8_t kStatusRecord = 0x20;  // record found / not busy
constexpr std::uint8_t kStatusTrack0 = 0x08;  // the head is at track 0
constexpr std::uint8_t kStatusWriteProtect = 0x10;

constexpr int kCommandSelect = 1;
constexpr int kCommandInterruptSector = 2;
constexpr int kCommandStep = 3;
constexpr int kCommandSetWrite = 4;
constexpr int kCommandReset = 5;
} // namespace

void MicropolisController::reset() {
  drive_num_ = 0;
  track_ = 0;
  sector_ = 0;
  inv_ = 0;
  status_ = kStatusTrack0;
  buffer_.fill(0);
  data_offset_ = kRecordBytes;
  latched_sector_ = 0;
  write_mode_ = false;
  write_offset_ = 0;
  write_buffer_.fill(0);
  for (auto& d : drives_) {
    d.mechanism.motor_on = false;
    if (d.mechanism.current_cylinder() != 0) {
      d.mechanism.seek_to(0);
    }
    d.cached_disk = nullptr;
    d.cached_track = -1;
  }
}

void MicropolisController::set_disk(int drive, std::shared_ptr<devices::FluxDisk> disk) {
  if (drive < 0 || drive >= kDrives) {
    return;
  }
  auto& d = drives_[static_cast<std::size_t>(drive)];
  d.mechanism.disk = std::move(disk);
  d.cached_disk = nullptr;
  d.cached_track = -1;
  if (d.mechanism.disk == nullptr && drive == drive_num_) {
    d.mechanism.motor_on = false;
  }
}

void MicropolisController::invalidate_caches() {
  for (auto& d : drives_) {
    d.cached_disk = nullptr;
    d.cached_track = -1;
  }
}

bool MicropolisController::motor_on() const {
  for (const auto& d : drives_) {
    if (d.mechanism.motor_on) {
      return true;
    }
  }
  return false;
}

MicropolisController::Drive* MicropolisController::selected() {
  if (drive_num_ < 0 || drive_num_ >= kDrives) {
    return nullptr;
  }
  return &drives_[static_cast<std::size_t>(drive_num_)];
}

const MicropolisController::Drive* MicropolisController::selected() const {
  if (drive_num_ < 0 || drive_num_ >= kDrives) {
    return nullptr;
  }
  return &drives_[static_cast<std::size_t>(drive_num_)];
}

void MicropolisController::select_drive(int drive) {
  if (drive != drive_num_) {
    if (Drive* old = selected()) {
      old->mechanism.motor_on = false;
    }
    drive_num_ = drive;
  }
  // The command selects the drive and runs its motor, even when it is already the selected one.
  if (Drive* now = selected()) {
    now->mechanism.motor_on = true;
  }
}

void MicropolisController::ensure_track() {
  Drive* d = selected();
  if (d == nullptr || d->mechanism.disk == nullptr) {
    return;
  }
  const devices::FluxDisk* disk = d->mechanism.disk.get();
  if (d->cached_disk == disk && d->cached_track == track_) {
    return;
  }
  d->cached_disk = disk;
  d->cached_track = track_;
  for (auto& s : d->sectors) {
    s.fill(0xE5);
  }
  if (track_ < 0 || track_ >= disk->cylinders()) {
    return;
  }
  if (const auto track = disk->track(track_, 0)) {
    devices::WeakBitRng rng(0);
    for (const auto& sec : devices::fm_format::decode_sectors(*track, rng)) {
      if (sec.r < kSectors && sec.has_data) {
        std::copy_n(sec.data.begin(), std::min<std::size_t>(sec.data.size(), kDataBytes),
                    d->sectors[sec.r].begin());
      }
    }
  }
}

// Fill the 270-byte stream for the sector just read from &BE00: the header the controller puts before the data
// and the checksum CP/M and the boot stub check (the bytes after the marker added with carry).
void MicropolisController::latch_sector() {
  latched_sector_ = sector_ & (kSectors - 1);
  data_offset_ = 0;
  buffer_.fill(0);
  buffer_[0] = 0xFF;
  buffer_[1] = static_cast<std::uint8_t>(track_);
  buffer_[2] = static_cast<std::uint8_t>(latched_sector_);
  const Drive* d = selected();
  if (d != nullptr && d->mechanism.disk != nullptr) {
    ensure_track();
    std::copy_n(d->sectors[static_cast<std::size_t>(latched_sector_)].begin(), kDataBytes,
                buffer_.begin() + kDataOffset);
  } else {
    std::fill(buffer_.begin() + kDataOffset, buffer_.begin() + kDataOffset + kDataBytes, std::uint8_t{0xE5});
  }
  buffer_[kRecordBytes - 1] = devices::sorcerer_sector_checksum(buffer_);
}

std::uint8_t MicropolisController::read(int offset) {
  switch (offset & 3) {
  case 0: {
    // The sector under the head moves on: MAME's 3, then 4, so the boot and BIOS polling loops see every
    // sector. Reading &BE00 latches the sector the low nibble names.
    sector_ = (sector_ + 3 + inv_) & (kSectors - 1);
    inv_ ^= 1;
    latch_sector();
    return static_cast<std::uint8_t>((status_ & kStatusReady) | sector_);
  }
  case 1: {
    std::uint8_t v = static_cast<std::uint8_t>(status_ | (drive_num_ & 0x03));
    const Drive* d = selected();
    if (d != nullptr && d->mechanism.disk != nullptr && d->mechanism.disk->write_protected) {
      v |= kStatusWriteProtect;
    }
    return v;
  }
  default:
    if (data_offset_ < kRecordBytes) {
      return buffer_[static_cast<std::size_t>(data_offset_++)];
    }
    return 0;
  }
}

std::uint8_t MicropolisController::peek(int offset) const {
  switch (offset & 3) {
  case 0: return static_cast<std::uint8_t>((status_ & kStatusReady) | sector_);
  case 1: {
    std::uint8_t v = static_cast<std::uint8_t>(status_ | (drive_num_ & 0x03));
    const Drive* d = selected();
    if (d != nullptr && d->mechanism.disk != nullptr && d->mechanism.disk->write_protected) {
      v |= kStatusWriteProtect;
    }
    return v;
  }
  default:
    return data_offset_ < kRecordBytes ? buffer_[static_cast<std::size_t>(data_offset_)] : 0;
  }
}

void MicropolisController::write(int offset, std::uint8_t value) {
  switch (offset & 3) {
  case 0:
  case 1:
    command(value);
    break;
  default:
    write_data(value);
    break;
  }
}

void MicropolisController::command(std::uint8_t value) {
  switch ((value >> 5) & 7) {
  case kCommandSelect:
    select_drive(value & 0x03);  // bits 0-1 drive; bit 4 side, ignored by the single-sided drive
    break;
  case kCommandInterruptSector:
    break;  // not used by CP/M, and the interrupt sector is not modelled
  case kCommandStep: {
    const bool inward = (value & 0x01) != 0;
    if (inward) {
      if (track_ < kTracks - 1) {
        ++track_;
        if (Drive* d = selected()) {
          d->mechanism.step(true);
        }
      }
    } else if (track_ > 0) {
      --track_;
      if (Drive* d = selected()) {
        d->mechanism.step(false);
      }
    }
    break;
  }
  case kCommandSetWrite:
    write_mode_ = true;
    write_offset_ = 0;
    break;
  case kCommandReset:
    // MAME leaves the controller alone on command 5; the boot ROM sends it before selecting the drive.
    write_mode_ = false;
    write_offset_ = 0;
    break;
  default:
    break;
  }
  status_ = static_cast<std::uint8_t>(kStatusRecord | kStatusReady);
  if (track_ == 0) {
    status_ |= kStatusTrack0;
  }
}

void MicropolisController::write_data(std::uint8_t value) {
  if (!write_mode_ || write_offset_ >= kRecordBytes) {
    return;
  }
  write_buffer_[static_cast<std::size_t>(write_offset_++)] = value;
  if (write_offset_ >= kRecordBytes) {
    write_mode_ = false;
    commit_write();
  }
}

// CP/M's BIOS sends the whole 270-byte record (the &FF marker, track, sector, ten zeroes, data and checksum).
// The data field goes into the sector the status read named; the track and sector come from the controller.
void MicropolisController::commit_write() {
  Drive* d = selected();
  if (d == nullptr || d->mechanism.disk == nullptr || d->mechanism.disk->write_protected) {
    return;
  }
  ensure_track();
  const int sector = latched_sector_ & (kSectors - 1);
  std::copy_n(write_buffer_.begin() + kDataOffset, kDataBytes,
              d->sectors[static_cast<std::size_t>(sector)].begin());
  std::vector<devices::TrackSector> sectors;
  sectors.reserve(kSectors);
  for (int r = 0; r < kSectors; ++r) {
    devices::TrackSector s;
    s.c = static_cast<std::uint8_t>(track_);
    s.h = 0;
    s.r = static_cast<std::uint8_t>(r);
    s.n = 1;  // 256 bytes
    const auto& bytes = d->sectors[static_cast<std::size_t>(r)];
    s.data.assign(bytes.begin(), bytes.end());
    sectors.push_back(std::move(s));
  }
  auto track = devices::fm_format::build_standard_track(std::move(sectors), 21);
  d->mechanism.disk->write_track(track_, 0, std::move(track));
}

void MicropolisController::sync_state(emu::StateArchive& ar) {
  ar.section("micropolis", 1, [&] {
    ar.sync("drive", drive_num_);
    ar.sync("track", track_);
    ar.sync("sector", sector_);
    ar.sync("inv", inv_);
    ar.sync("status", status_);
    ar.sync("data_offset", data_offset_);
    ar.sync("latched_sector", latched_sector_);
    ar.sync("write_mode", write_mode_);
    ar.sync("write_offset", write_offset_);
    ar.sync_array("buffer", std::span(buffer_));
    ar.sync_array("write_buffer", std::span(write_buffer_));
  });
  for (auto& d : drives_) {
    d.mechanism.sync_state(ar);
  }
  if (ar.is_reading()) {
    invalidate_caches();
  }
}

} // namespace vitrine::cores::sorcerer
