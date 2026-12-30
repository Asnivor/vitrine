// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Olivier Galibert, AJR
// Derived from: MAME @ db241df3f0
//               src/devices/bus/thomson/cd90_640.cpp, cd90_351.cpp and src/lib/formats/thom_dsk.cpp,
// sap_dsk.cpp Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/thomson/disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/thomson/sap.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::thomson {
namespace {
constexpr int kSide = 1, kDriveA = 2, kDriveB = 4, kSingleDensity = 0x80;
constexpr int kSectors = 16, kHeader = devices::kSapHeader, kMask = devices::kSapMask;
constexpr int kDouble = 1, kShort = 2, kTwoSides = 0x80, kDeleted = 4;

std::uint16_t checksum(std::uint16_t crc, std::uint8_t byte) { return devices::sap_checksum(crc, byte); }

// A track with other data in the sector whose data field begins at `start`, and the CRC to go with it.
std::shared_ptr<const devices::MfmTrack> with_sector_data(const devices::MfmTrack& track, int start,
                                                          const SectorWrites::Sector& data) {
  constexpr std::uint8_t kSync = 0xa1, kDataMark = 0xfb;
  std::uint16_t crc = devices::crc16::kInit;
  for (const std::uint8_t byte : {kSync, kSync, kSync, kDataMark}) {
    crc = devices::crc16::update(crc, byte);
  }
  auto cells = track.packed_cells();
  auto weak = track.weak_mask();
  int cell = start;
  bool previous = (kDataMark & 1) != 0;
  const auto put_cell = [&](bool value) {
    const auto at = static_cast<std::size_t>(cell % track.cell_count());
    const auto mask = static_cast<std::uint8_t>(1 << (at & 7));
    cells[at >> 3] = static_cast<std::uint8_t>(value ? cells[at >> 3] | mask : cells[at >> 3] & ~mask);
    if (!weak.empty()) {
      weak[at >> 3] = static_cast<std::uint8_t>(weak[at >> 3] & ~mask);
    }
    ++cell;
  };
  const auto put_byte = [&](std::uint8_t byte) {
    for (int bit = 7; bit >= 0; --bit) {
      const bool value = ((byte >> bit) & 1) != 0;
      put_cell(!previous && !value);
      put_cell(value);
      previous = value;
    }
  };
  for (const std::uint8_t byte : data) {
    put_byte(byte);
    crc = devices::crc16::update(crc, byte);
  }
  put_byte(static_cast<std::uint8_t>(crc >> 8));
  put_byte(static_cast<std::uint8_t>(crc));
  // The first cell after the CRC is a clock, which goes by the bit before it.
  const auto next = static_cast<std::size_t>((cell + 1) % track.cell_count());
  put_cell(!previous && (cells[next >> 3] & (1 << (next & 7))) == 0);
  return std::make_shared<const devices::MfmTrack>(std::move(cells), track.cell_count(), std::move(weak),
                                                   track.timing());
}
} // namespace

DiskController::DiskController() {
  // CD 90-640 ROM +$287 allows $8200 polling passes for INDEX to change.
  // Allow one revolution for spin-up before the 300 rpm measurement at +$2AD.
  for (auto& drive : drives_) {
    drive.set_profile({40, 2, 300, 200, 6, 0});
  }
  controller_.drives = {&drives_[0], &drives_[1]};
  controller_.set_1770(true);
  controller_.configure_timing(1000000);
  reset();
}

void DiskController::mount(std::size_t drive, std::shared_ptr<devices::FluxDisk> disk,
                           std::shared_ptr<SectorWrites> writes) {
  drives_[drive].disk = std::move(disk);
  custom_controller_.writes_[drive] = std::move(writes);
}

void DiskController::tick() {
  if (custom_) {
    custom_controller_.tick(drives_);
  } else {
    controller_.clock(1);
  }
}
void DiskController::reset() {
  if (custom_) {
    auto writes = std::move(custom_controller_.writes_);
    custom_controller_ = {};
    custom_controller_.writes_ = std::move(writes);
    rom_bank_ = 0;
    for (auto& drive : drives_) {
      drive.motor_on = false;
    }
    return;
  }
  controller_.reset();
  write(kControl, 0);
}

std::uint8_t DiskController::read(int offset, bool effects) {
  if (custom_) {
    return custom_controller_.read(offset - kRegisters, effects, drives_);
  }
  if (offset == kControl) {
    return control_;
  }
  return effects ? controller_.read(offset - kRegisters) : controller_.peek(offset - kRegisters);
}

void DiskController::write(int offset, std::uint8_t value) {
  if (custom_) {
    if (offset == kControl) {
      rom_bank_ = value & 3; // CD 90-351 bank_w
    } else {
      custom_controller_.write(offset - kRegisters, value, drives_);
    }
    return;
  }
  if (offset == kControl) {
    control_ = value;
    // Drive A takes priority when both select bits are asserted (control_w).
    const int drive = (value & kDriveA) != 0 ? 0 : (value & kDriveB) != 0 ? 1 : -1;
    controller_.select(drive, value & kSide, (value & kSingleDensity) == 0);
  } else {
    controller_.write(offset - kRegisters, value);
  }
}

void DiskController::sync_state(emu::StateArchive& archive) {
  archive.sync("control", control_);
  if (custom_) {
    archive.sync("rom_bank", rom_bank_);
    custom_controller_.sync_state(archive);
  } else {
    controller_.sync_state(archive);
  }
  for (auto& drive : drives_) {
    drive.sync_state(archive);
  }
}

DiskImage::DiskImage(std::vector<std::uint8_t> bytes, bool large) : image_(std::move(bytes)) {
  if (large) {
    writes_ = std::make_shared<SectorWrites>();
  }
  if (devices::is_flux_image(image_)) {
    try {
      *disk_ = devices::load_disk_image(image_);
    } catch (const devices::DiskFormatError& error) {
      throw std::runtime_error(error.what());
    }
    image_.clear();
    return;
  }
  sap_ = devices::is_sap(image_);
  if (sap_) {
    const int flags = image_[0];
    tracks_ = (flags & kShort) != 0 ? 40 : 80;
    sides_ = (flags & kTwoSides) != 0 ? 2 : 1;
    bytes_ = (flags & kDouble) != 0 ? 256 : 128;
  } else if (image_.size() == 81920) {
    bytes_ = 128;
  } else if (large && (image_.size() == 327680 || image_.size() == 655360)) {
    tracks_ = 80;
    sides_ = image_.size() == 655360 ? 2 : 1;
  } else if (image_.size() == 327680) {
    sides_ = 2;
  }
  std::size_t offset = sap_ ? kHeader : 0;
  const int record = bytes_ + (sap_ ? 6 : 0);
  if (image_.size() != offset + static_cast<std::size_t>(tracks_ * sides_ * kSectors * record)) {
    throw std::runtime_error("Expected a Thomson FD or SAP disk with 16 sectors per track.");
  }
  for (int side = 0; side < sides_; ++side) {
    for (int track = 0; track < tracks_; ++track) {
      std::vector<devices::TrackSector> sectors;
      for (int number = 1; number <= kSectors; ++number) {
        auto& sector = sectors.emplace_back();
        sector.c = static_cast<std::uint8_t>(sap_ ? image_[offset + 2] : track);
        sector.h = static_cast<std::uint8_t>(side);
        sector.r = static_cast<std::uint8_t>(sap_ ? image_[offset + 3] : number);
        sector.n = bytes_ == 128 ? 0 : 1;
        std::uint16_t crc = 0xffff;
        if (sap_) {
          sector.deleted = (image_[offset] & kDeleted) != 0;
          for (int i = 0; i < 4; ++i) {
            crc = checksum(crc, image_[offset++]);
          }
        }
        for (int i = 0; i < bytes_; ++i) {
          const auto value = static_cast<std::uint8_t>(image_[offset++] ^ (sap_ ? kMask : 0));
          sector.data.push_back(value);
          crc = checksum(crc, value);
        }
        if (sap_) {
          sector.data_crc_error = crc != ((image_[offset] << 8) | image_[offset + 1]);
          offset += 2;
        }
      }
      // thom_dsk.cpp: the 16 sectors need a shorter gap than IBM PC disks.
      disk_->set_track(track, side,
                       bytes_ == 128 ? devices::fm_format::build_standard_track(sectors, 12, 17)
                                     : devices::mfm_format::build_standard_track(sectors, 44));
    }
  }
}

devices::FluxDisk DiskImage::with_sector_writes() const {
  auto disk = *disk_;
  devices::WeakBitRng rng;
  for (int side = 0; side < disk.sides(); ++side) {
    for (int track = 0; track < disk.cylinders(); ++track) {
      const auto original = disk.track(track, side);
      if (!original) {
        continue;
      }
      auto changed = original;
      for (const auto& location : devices::mfm_format::decode_sector_locations(*original, rng)) {
        const auto* data = writes_->get(SectorWrites::index(track, side, location.sector.r));
        if (data != nullptr && location.sector.has_data && location.sector.n == 1) {
          changed = with_sector_data(*changed, location.data_start_cell, *data);
        }
      }
      if (changed != original) {
        disk.write_track(track, side, std::move(changed));
      }
    }
  }
  return disk;
}

std::optional<emu::MediaBay::Written> DiskImage::written(std::string_view name) const {
  const bool sectors_changed = writes_ && writes_->changed();
  if (!disk_->has_writes() && !sectors_changed) {
    return std::nullopt;
  }
  if (disk_->captured) {
    return devices::written_capture(sectors_changed ? with_sector_writes() : *disk_, name);
  }
  return emu::MediaBay::Written{save(), sap_ ? "sap" : "fd"};
}

std::vector<std::uint8_t> DiskImage::save() const {
  auto bytes = image_;
  devices::WeakBitRng rng;
  std::size_t offset = sap_ ? kHeader : 0;
  for (int side = 0; side < sides_; ++side) {
    for (int track = 0; track < tracks_; ++track) {
      const auto flux = disk_->track(track, side);
      const auto sectors = bytes_ == 128 ? devices::fm_format::decode_sectors(*flux, rng)
                                         : devices::mfm_format::decode_sectors(*flux, rng);
      for (int number = 1; number <= kSectors; ++number) {
        const int id = sap_ ? bytes[offset + 3] : number;
        const auto* overlay = writes_ ? writes_->get(SectorWrites::index(track, side, id)) : nullptr;
        if (overlay != nullptr && bytes_ == SectorWrites::kSize) {
          std::uint16_t crc = 0xffff;
          if (sap_) {
            bytes[offset] &= ~kDeleted;
            for (int i = 0; i < 4; ++i) {
              crc = checksum(crc, bytes[offset++]);
            }
          }
          for (auto value : *overlay) {
            bytes[offset++] = static_cast<std::uint8_t>(value ^ (sap_ ? kMask : 0));
            crc = checksum(crc, value);
          }
          if (sap_) {
            bytes[offset++] = static_cast<std::uint8_t>(crc >> 8);
            bytes[offset++] = static_cast<std::uint8_t>(crc);
          }
          continue;
        }
        const auto sector = std::find_if(sectors.begin(), sectors.end(), [&](const auto& entry) {
          return entry.r == id && entry.has_data && entry.data.size() == static_cast<std::size_t>(bytes_);
        });
        if (sector == sectors.end() || !sector->data_crc_ok) {
          offset += bytes_ + (sap_ ? 6 : 0);
          continue;
        }
        std::uint16_t crc = 0xffff;
        if (sap_) {
          bytes[offset] = static_cast<std::uint8_t>((bytes[offset] & ~kDeleted) | (sector->deleted ? kDeleted : 0));
          for (int i = 0; i < 4; ++i) {
            crc = checksum(crc, bytes[offset++]);
          }
        }
        for (auto value : sector->data) {
          bytes[offset++] = static_cast<std::uint8_t>(value ^ (sap_ ? kMask : 0));
          crc = checksum(crc, value);
        }
        if (sap_) {
          bytes[offset++] = static_cast<std::uint8_t>(crc >> 8);
          bytes[offset++] = static_cast<std::uint8_t>(crc);
        }
      }
    }
  }
  return bytes;
}
} // namespace vitrine::cores::thomson
