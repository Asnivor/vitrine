// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/drives/hp_amigo/amigo_drive.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

// One drive of an HP disk unit as a slot. A disk is its sectors in order: for the 82901 and the 9121 270336 bytes, a
// LIF volume or the HP 150's MS-DOS. A shorter file is a disk whose end was never written. A floppy may also be an
// image with its tracks (IMD, TD0 and the like). What the machine wrote comes back as plain sectors, and a state holds
// the sectors that were written.
class AmigoDiskSlot final : public QueuedSlot<std::shared_ptr<devices::AmigoDrive::Disk>> {
public:
  using Disk = devices::AmigoDrive::Disk;

  // The files that a floppy drive takes; the first is what a written disk becomes.
  [[nodiscard]] static std::vector<std::string> floppy_extensions() {
    return {"lif", "dsk", "hpi", "img", "imd", "td0", "hfe", "scp", "mfi"};
  }

  AmigoDiskSlot(devices::AmigoDrive& unit, int drive, emu::MediaSlot slot)
      : QueuedSlot(std::move(slot)), unit_(unit), drive_(drive) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    const std::size_t whole = unit_.model().disk_bytes();
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    if (is_floppy()) {
      if (has_tracks(name)) {
        image = sectors_of(image);
      }
      // some images have all 70 tracks; the unit keeps the last four for bad ones, and a program never sees them
      constexpr std::size_t kWithSpares = 286720;
      if (image.size() == kWithSpares) {
        image.resize(whole);
      }
    }
    if (image.empty() || image.size() % kSector != 0 || image.size() > whole) {
      throw std::runtime_error(name + " is not a disk of this HP drive (sectors of 256 bytes, " +
                               std::to_string(whole) + " bytes at most)");
    }
    auto disk = std::make_shared<Disk>();
    disk->data = std::move(image);
    disk->data.resize(whole, 0xFF);
    originals_.push_back(disk->data);
    return enqueue(std::move(name), hash, std::move(disk));
  }
  void remove(std::size_t index) override {
    QueuedSlot::remove(index);
    if (index < originals_.size()) {
      originals_.erase(originals_.begin() + static_cast<std::ptrdiff_t>(index));
    }
  }

  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override {
    if (index >= queue_.entries().size() || !queue_.entries()[index].value->changed()) {
      return std::nullopt;
    }
    return emu::MediaBay::Written{queue_.entries()[index].value->data, slot_.extensions.front()};
  }
  [[nodiscard]] std::optional<bool> write_protected() const override {
    const auto* entry = queue_.current_entry();
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(bool on) override {
    auto* entry = queue_.current_entry();
    if (entry == nullptr) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
  }

  // Before the unit's own state.
  void sync_state(emu::StateArchive& archive) {
    archive.section("slot_" + slot_.id, 2, [&] {
      sync_queue(archive);
      for (std::size_t index = 0; index < queue_.entries().size(); ++index) {
        Disk& disk = *queue_.entries()[index].value;
        archive.sync("write_protected", disk.write_protected);
        sync_sectors(archive, disk, originals_[index]);
      }
      if (archive.is_reading()) {
        const auto* entry = queue_.current_entry();
        unit_.reattach(drive_, entry != nullptr ? entry->value.get() : nullptr);
      }
    });
  }

private:
  static constexpr std::size_t kSector = devices::AmigoDrive::kSectorBytes;

  [[nodiscard]] bool is_floppy() const { return unit_.model().disk_bytes() == devices::AmigoDrive::kDiskBytes; }
  [[nodiscard]] static bool has_tracks(std::string_view name) {
    std::string extension(name.substr(std::min(name.size(), name.rfind('.') + 1)));
    std::ranges::transform(extension, extension.begin(), [](char letter) {
      return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
    constexpr std::array<std::string_view, 5> kKinds{"imd", "td0", "hfe", "scp", "mfi"};
    return std::ranges::find(kKinds, extension) != kKinds.end();
  }
  // Either 35 cylinders with two sides, or 70 with one; sixteen sectors from 0.
  [[nodiscard]] static std::vector<std::uint8_t> sectors_of(std::span<const std::uint8_t> image) {
    const devices::FluxDisk disk = devices::load_pc_disk(image).disk;
    devices::DiskGeometry geometry;
    geometry.heads = disk.track(1, 1) ? 2 : 1;
    geometry.cylinders = devices::AmigoDrive::kCylinders * devices::AmigoDrive::kHeads / geometry.heads;
    geometry.sectors_per_track = devices::AmigoDrive::kSectors;
    geometry.sector_size = static_cast<int>(kSector);
    geometry.first_sector_id = 0;
    return devices::pc_sectors_from_flux(disk, geometry);
  }

  static void sync_sectors(emu::StateArchive& archive, Disk& disk, const std::vector<std::uint8_t>& original) {
    const auto each = [](const std::vector<std::uint8_t>& sectors, const auto& use) {
      for (std::size_t sector = 0; sector < sectors.size() * 8; ++sector) {
        if ((sectors[sector / 8] >> (sector % 8) & 1) != 0) {
          use(sector);
        }
      }
    };
    std::vector<std::uint8_t> bytes;
    if (archive.is_reading()) {
      each(disk.written, [&](std::size_t sector) {
        std::copy_n(original.begin() + static_cast<std::ptrdiff_t>(sector * kSector), kSector,
                    disk.data.begin() + static_cast<std::ptrdiff_t>(sector * kSector));
      });
    } else {
      each(disk.written, [&](std::size_t sector) {
        const auto from = disk.data.begin() + static_cast<std::ptrdiff_t>(sector * kSector);
        bytes.insert(bytes.end(), from, from + static_cast<std::ptrdiff_t>(kSector));
      });
    }
    archive.sync_vector("written", disk.written);
    archive.sync_vector("sectors", bytes);
    if (archive.is_reading()) {
      disk.written.resize(std::min(disk.written.size(), (disk.data.size() / kSector + 7) / 8));
      std::size_t at = 0;
      each(disk.written, [&](std::size_t sector) {
        if ((sector + 1) * kSector <= disk.data.size() && at + kSector <= bytes.size()) {
          std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), kSector,
                      disk.data.begin() + static_cast<std::ptrdiff_t>(sector * kSector));
        }
        at += kSector;
      });
    }
  }

  void changed(bool restored) override {
    auto* entry = queue_.current_entry();
    Disk* disk = entry != nullptr ? entry->value.get() : nullptr;
    if (restored) {
      unit_.reattach(drive_, disk);
    } else {
      unit_.insert(drive_, disk);
    }
  }

  devices::AmigoDrive& unit_;
  const int drive_;
  std::vector<std::vector<std::uint8_t>> originals_; // each disk as it came, for a state from before it was written
};

} // namespace vitrine::cores
