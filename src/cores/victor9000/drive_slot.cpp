// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/victor9000/drive_slot.h"

#include "common/hash.h"
#include "devices/storage/floppy/formats/a2r/a2r.h"

#include <span>
#include <utility>

namespace vitrine::cores::victor9000 {

DriveSlot::DriveSlot(const char* id, const char* label, FloppyBoard::Drive& drive, int clock_hz)
    : QueuedSlot({id, label, {"img", "a2r"}}), drive_(drive), clock_hz_(clock_hz) {}

void DriveSlot::run_to(std::int64_t now) {
  now_ = now;
  if (now >= arrival_) {
    load();
  }
}

std::size_t DriveSlot::add(std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  auto disk = std::make_shared<devices::VictorDisk>(devices::is_a2r(image) ? devices::VictorDisk::from_flux(image)
                                                                           : devices::VictorDisk::from_sectors(image));
  return enqueue(std::move(name), hash, std::move(disk));
}

void DriveSlot::load() {
  arrival_ = kNever;
  const auto* entry = queue_.current_entry();
  drive_.disk = entry != nullptr ? entry->value : nullptr;
}

void DriveSlot::changed(bool restored) {
  // A disk put in place of another leaves the door open for as long as a hand takes, so that the machine sees it.
  if (!restored && drive_.disk != nullptr && queue_.current_entry() != nullptr) {
    drive_.disk = nullptr;
    arrival_ = now_ + clock_hz_ / 2;
  } else {
    load();
  }
}

std::optional<emu::MediaBay::Written> DriveSlot::written(std::size_t index) const {
  if (index >= queue_.size() || !queue_.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  devices::VictorDisk::Sectors sectors = queue_.entries()[index].value->sectors();
  if (!sectors.complete) {
    return emu::MediaBay::Written{{}, "img", false, "some of its sectors can't be read, and an image can't say so"};
  }
  return emu::MediaBay::Written{std::move(sectors.image), "img", false, ""};
}

std::optional<bool> DriveSlot::write_protected() const {
  const auto* entry = queue_.current_entry();
  return entry != nullptr ? std::optional(entry->value->write_protected) : std::nullopt;
}

bool DriveSlot::set_write_protected(bool on) {
  const auto* entry = queue_.current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

void DriveSlot::sync_state(emu::StateArchive& archive) {
  archive.section("drive_" + slot_.id, 1, [&] {
    sync_queue(archive);
    archive.sync("now", now_);
    archive.sync("arrival", arrival_);
    for (auto& entry : queue_.entries()) {
      entry.value->sync_writes(archive);
    }
    if (archive.is_reading()) {
      const auto* entry = queue_.current_entry();
      drive_.disk = entry != nullptr && arrival_ == kNever ? entry->value : nullptr;
    }
  });
}

} // namespace vitrine::cores::victor9000
