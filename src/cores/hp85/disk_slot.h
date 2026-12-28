// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/drives/hp_amigo/amigo_drive.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::hp85 {

// One drive of the HP 82901 disk unit as a slot. A disk is its sectors in order, 270336 bytes: a LIF volume as the
// Series 80 writes it. A shorter file is a disk whose end was never written. What the machine wrote comes back in the
// same form, and a state holds a changed disk whole.
class DiskSlot final : public QueuedSlot<std::shared_ptr<devices::AmigoDrive::Disk>> {
public:
  using Disk = devices::AmigoDrive::Disk;

  DiskSlot(devices::AmigoDrive& unit, int drive, const std::string& number)
      : QueuedSlot(emu::MediaSlot{"disk" + number, "Disk drive " + number, {"lif", "dsk", "hpi"}}), unit_(unit),
        drive_(drive) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override {
    constexpr std::size_t kSector = devices::AmigoDrive::kSectorBytes;
    // some images have all 35 cylinders; the unit keeps the last two for bad tracks, and a program never sees them
    constexpr std::size_t kWithSpares = 286720;
    if (image.size() == kWithSpares) {
      image.resize(devices::AmigoDrive::kDiskBytes);
    }
    if (image.empty() || image.size() % kSector != 0 || image.size() > devices::AmigoDrive::kDiskBytes) {
      throw std::runtime_error(name + " is not a disk of the HP 82901 (sectors of 256 bytes, 270336 bytes at most)");
    }
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    auto disk = std::make_shared<Disk>();
    disk->data = std::move(image);
    disk->data.resize(devices::AmigoDrive::kDiskBytes, 0xFF);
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
    if (index >= queue_.entries().size() || !queue_.entries()[index].value->changed) {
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
    archive.section("slot_" + slot_.id, 1, [&] {
      sync_queue(archive);
      for (std::size_t index = 0; index < queue_.entries().size(); ++index) {
        Disk& disk = *queue_.entries()[index].value;
        const bool was_changed = disk.changed;
        archive.sync("changed", disk.changed);
        archive.sync("write_protected", disk.write_protected);
        std::vector<std::uint8_t> none;
        archive.sync_vector("disk", disk.changed ? disk.data : none);
        if (archive.is_reading()) {
          if (disk.data.size() != devices::AmigoDrive::kDiskBytes || (was_changed && !disk.changed)) {
            disk.data = originals_[index];
          }
        }
      }
      if (archive.is_reading()) {
        const auto* entry = queue_.current_entry();
        unit_.reattach(drive_, entry != nullptr ? entry->value.get() : nullptr);
      }
    });
  }

private:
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

} // namespace vitrine::cores::hp85
