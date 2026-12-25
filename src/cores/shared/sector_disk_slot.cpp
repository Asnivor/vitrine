// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/sector_disk_slot.h"

#include "common/hash.h"
#include "devices/storage/floppy/formats/disk_formats.h"

#include <bit>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {

std::size_t SectorDiskSlot::add(std::vector<std::uint8_t> image, std::string name) {
  std::shared_ptr<devices::HardSectorDisk> disk;
  try {
    disk = std::make_shared<devices::HardSectorDisk>(read_(image));
  } catch (const devices::DiskFormatError& error) {
    throw std::runtime_error(error.what());
  }
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  return enqueue(std::move(name), hash, std::move(disk));
}

std::optional<emu::MediaBay::Written> SectorDiskSlot::written(std::size_t index) const {
  if (index >= queue_.entries().size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  return emu::MediaBay::Written{write_(*queue_.entries()[index].value), slot_.extensions.front()};
}

std::optional<bool> SectorDiskSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool SectorDiskSlot::set_write_protected(bool on) {
  auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

std::optional<emu::DiskInfo::Report> SectorDiskSlot::report(const std::string& layout, int first_sector,
                                                            int sector_bytes) const {
  const auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return std::nullopt;
  }
  constexpr int kSmallestSector = 128; // the size code 0
  const devices::HardSectorDisk::Layout& disk = entry->value->layout();
  emu::DiskInfo::Report report;
  report.name = entry->name;
  report.cylinders = disk.cylinders;
  report.sides = disk.sides;
  report.layout = layout;
  report.boot_sector = true;
  for (int cylinder = 0; cylinder < report.cylinders; ++cylinder) {
    for (int side = 0; side < report.sides; ++side) {
      emu::DiskInfo::Track track;
      track.cylinder = cylinder;
      track.side = side;
      track.present = true;
      for (int number = 0; number < disk.sectors; ++number) {
        emu::DiskInfo::Sector sector;
        sector.c = static_cast<std::uint8_t>(cylinder);
        sector.h = static_cast<std::uint8_t>(side);
        sector.r = static_cast<std::uint8_t>(first_sector + number);
        sector.n = static_cast<std::uint8_t>(std::countr_zero(static_cast<unsigned>(sector_bytes / kSmallestSector)));
        sector.bytes = sector_bytes;
        track.sectors.push_back(sector);
      }
      report.tracks.push_back(std::move(track));
    }
  }
  return report;
}

void SectorDiskSlot::changed(bool /*restored*/) {
  const auto* entry = queue_.current_entry();
  drive_ = entry != nullptr ? entry->value : nullptr;
}

void SectorDiskSlot::sync_state(emu::StateArchive& archive) {
  archive.section("slot_" + slot_.id, 1, [&] {
    sync_queue(archive);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
  });
}

} // namespace vitrine::cores
