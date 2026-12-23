// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/storage.h"

#include "common/hash.h"
#include "cores/atari030/clocks.h"

#include <stdexcept>
#include <utility>

namespace vitrine::cores::atari030 {

Storage::Storage()
    : chip_(kBoardClock, true), scsi_{devices::ScsiBusDisk(0, static_cast<std::uint32_t>(kMasterClock)),
                                      devices::ScsiBusDisk(1, static_cast<std::uint32_t>(kMasterClock))} {}

void Storage::begin_frame() {
  const auto accesses = scsi_[0].accesses() + scsi_[1].accesses();
  scsi_light_ = accesses != accesses_;
  accesses_ = accesses;
}

std::span<const emu::MediaSlot> Storage::slots() const {
  static const std::vector<emu::MediaSlot> kSlots = [this] {
    const auto shared = chip_.slots();
    std::vector<emu::MediaSlot> slots(shared.begin(), shared.end());
    slots[0].extensions.push_back("tos");
    slots[atarist::Disks::kFloppyDrives].label = "ACSI hard disk";
    slots[atarist::Disks::kFloppyDrives + 1].label = "Second ACSI hard disk";
    slots.push_back({"scsi_disk", "SCSI hard disk", {"hd", "img", "hdf", "ahd"}});
    slots.push_back({"scsi_disk_2", "Second SCSI hard disk", {"hd", "img", "hdf", "ahd"}});
    return slots;
  }();
  return kSlots;
}

std::size_t Storage::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (slot < kScsiSlot) {
    return chip_.add(slot, std::move(image), std::move(name));
  }
  auto& queue = images_.at(slot - kScsiSlot);
  const auto hash = fnv1a64(std::as_bytes(std::span(image)));
  std::string error;
  auto disk = devices::AtaImage::open(std::move(image), &error);
  if (!disk) {
    throw std::runtime_error(error);
  }
  const auto index = queue.add(std::move(name), hash, std::make_shared<devices::AtaImage>(std::move(*disk)));
  if (!queue.current()) {
    select(slot, index);
  }
  return index;
}

void Storage::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot < kScsiSlot) {
    chip_.select(slot, index);
    return;
  }
  auto& queue = images_.at(slot - kScsiSlot);
  queue.set_current(index);
  const auto* entry = queue.current_entry();
  scsi_[slot - kScsiSlot].attach(entry != nullptr ? entry->value.get() : nullptr);
}

void Storage::remove(std::size_t slot, std::size_t index) {
  if (slot < kScsiSlot) {
    chip_.remove(slot, index);
    return;
  }
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  images_.at(slot - kScsiSlot).remove(index);
}

std::vector<std::string> Storage::queue(std::size_t slot) const {
  return slot < kScsiSlot ? chip_.queue(slot) : images_.at(slot - kScsiSlot).names();
}

std::optional<std::size_t> Storage::current(std::size_t slot) const {
  return slot < kScsiSlot ? chip_.current(slot) : images_.at(slot - kScsiSlot).current();
}

std::optional<bool> Storage::write_protected(std::size_t slot) const {
  return slot < kScsiSlot ? chip_.write_protected(slot) : std::nullopt;
}

bool Storage::set_write_protected(std::size_t slot, bool on) {
  return slot < kScsiSlot && chip_.set_write_protected(slot, on);
}

std::optional<Storage::Written> Storage::written(std::size_t slot, std::size_t index) const {
  if (slot < kScsiSlot) {
    return chip_.written(slot, index);
  }
  const auto& entries = images_.at(slot - kScsiSlot).entries();
  if (index >= entries.size() || entries[index].value->written_sectors() == 0) {
    return std::nullopt;
  }
  const auto& name = entries[index].name;
  const auto dot = name.rfind('.');
  return Written{entries[index].value->contents(), dot == std::string::npos ? "img" : name.substr(dot + 1)};
}

void Storage::sync_state(emu::StateArchive& archive) {
  chip_.sync_state(archive);
  archive.section("SCSI disks", 1, [&] {
    for (std::size_t i = 0; i < kScsiDisks; ++i) {
      images_[i].sync_state(archive, i == 0 ? "SCSI hard disk" : "Second SCSI hard disk");
      if (archive.is_reading()) {
        select(kScsiSlot + i, images_[i].current());
      }
      for (auto& entry : images_[i].entries()) {
        entry.value->sync_state(archive);
      }
      scsi_[i].sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::atari030
