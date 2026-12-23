// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/storage.h"

#include "common/hash.h"
#include "cores/atari030/clocks.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine::cores::falcon030 {
namespace {
using atari030::kBoardClock;
using atari030::kMasterClock;

template <class From, class To>
void turn(const From& from, To& to) {
  for (std::size_t i = 0; i < from.size(); i += 2) {
    const auto first = from[i];
    to[i] = from[i + 1];
    to[i + 1] = first;
  }
}
} // namespace

bool IdeImage::in_drive_order(const devices::AtaImage& image) {
  std::array<std::uint8_t, kSector> sector{};
  if (!image.read(0, sector)) {
    return false;
  }
  if (sector[0x1fe] == 0xaa && sector[0x1ff] == 0x55) {
    return true;
  }
  // the first partition's flags and type: a byte, then three letters
  constexpr std::size_t kType = 0x1c6;
  const std::array<char, 3> type = {static_cast<char>(sector[kType]), static_cast<char>(sector[kType + 3]),
                                    static_cast<char>(sector[kType + 2])};
  constexpr std::string_view kTypes[] = {"GEM", "BGM", "XGM", "LNX", "RAW", "F32", "UNX", "MIX", "SWP"};
  return std::ranges::find(kTypes, std::string_view(type.data(), type.size())) != std::end(kTypes);
}

void IdeImage::attach(devices::AtaImage* image) {
  image_ = image;
  turned_ = image != nullptr && !in_drive_order(*image);
}

void IdeImage::read_sector(std::uint32_t block, std::span<std::uint8_t, kSector> data) {
  std::array<std::uint8_t, kSector> sector{};
  if (!image_->read(block, sector)) {
    std::ranges::fill(data, std::uint8_t{0});
    return;
  }
  if (turned_) {
    turn(sector, data);
  } else {
    std::ranges::copy(sector, data.begin());
  }
}

void IdeImage::write_sector(std::uint32_t block, std::span<const std::uint8_t, kSector> data) {
  if (!turned_) {
    (void)image_->write(block, data);
    return;
  }
  std::array<std::uint8_t, kSector> sector{};
  turn(data, sector);
  (void)image_->write(block, sector);
}

Storage::Storage()
    : chip_(kBoardClock, true), ide_(kMasterClock), scsi_{devices::ScsiBusDisk(0, static_cast<std::uint32_t>(kMasterClock)),
                                                    devices::ScsiBusDisk(1, static_cast<std::uint32_t>(kMasterClock))} {
}

void Storage::begin_frame() {
  const auto accesses = scsi_[0].accesses() + scsi_[1].accesses();
  scsi_light_ = accesses != accesses_;
  accesses_ = accesses;
}

std::span<const emu::MediaSlot> Storage::slots() const {
  static const std::vector<emu::MediaSlot> kSlots = [this] {
    const auto shared = chip_.slots();
    std::vector<emu::MediaSlot> slots(shared.begin(), shared.begin() + kDrives);
    slots[0].extensions.push_back("tos");
    slots.push_back(shared[atarist::Disks::kCartridgeSlot]);
    slots.push_back({"ide_disk", "IDE hard disk", {"hd", "img", "hdf", "ide"}});
    slots.push_back({"ide_disk_2", "Second IDE hard disk", {"hd", "img", "hdf", "ide"}});
    slots.push_back({"scsi_disk", "SCSI hard disk", {"hd", "img", "hdf", "ahd"}});
    slots.push_back({"scsi_disk_2", "Second SCSI hard disk", {"hd", "img", "hdf", "ahd"}});
    return slots;
  }();
  return kSlots;
}

// Puts a drive's image on its cable.
void Storage::connect(std::size_t disk) {
  const auto* entry = images_[disk].current_entry();
  auto* image = entry != nullptr ? entry->value.get() : nullptr;
  if (disk >= kIdeDisks) {
    scsi_[disk - kIdeDisks].attach(image);
    return;
  }
  ide_images_[disk].attach(image);
  ide_.connect_disk(static_cast<int>(disk), image != nullptr ? &ide_images_[disk] : nullptr);
}

std::size_t Storage::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (slot < kFirstHardDisk) {
    return chip_.add(chip_slot(slot), std::move(image), std::move(name));
  }
  auto& queue = images_.at(slot - kFirstHardDisk);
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
  if (slot < kFirstHardDisk) {
    chip_.select(chip_slot(slot), index);
    return;
  }
  images_.at(slot - kFirstHardDisk).set_current(index);
  connect(slot - kFirstHardDisk);
}

void Storage::remove(std::size_t slot, std::size_t index) {
  if (slot < kFirstHardDisk) {
    chip_.remove(chip_slot(slot), index);
    return;
  }
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  images_.at(slot - kFirstHardDisk).remove(index);
}

std::vector<std::string> Storage::queue(std::size_t slot) const {
  return slot < kFirstHardDisk ? chip_.queue(chip_slot(slot)) : images_.at(slot - kFirstHardDisk).names();
}

std::optional<std::size_t> Storage::current(std::size_t slot) const {
  return slot < kFirstHardDisk ? chip_.current(chip_slot(slot)) : images_.at(slot - kFirstHardDisk).current();
}

std::optional<bool> Storage::write_protected(std::size_t slot) const {
  return slot < kFirstHardDisk ? chip_.write_protected(chip_slot(slot)) : std::nullopt;
}

bool Storage::set_write_protected(std::size_t slot, bool on) {
  return slot < kFirstHardDisk && chip_.set_write_protected(chip_slot(slot), on);
}

std::optional<Storage::Written> Storage::written(std::size_t slot, std::size_t index) const {
  if (slot < kFirstHardDisk) {
    return chip_.written(chip_slot(slot), index);
  }
  const auto& entries = images_.at(slot - kFirstHardDisk).entries();
  if (index >= entries.size() || entries[index].value->written_sectors() == 0) {
    return std::nullopt;
  }
  const auto& name = entries[index].name;
  const auto dot = name.rfind('.');
  return Written{entries[index].value->contents(), dot == std::string::npos ? "img" : name.substr(dot + 1)};
}

void Storage::sync_state(emu::StateArchive& archive) {
  chip_.sync_state(archive);
  archive.section("Falcon hard disks", 1, [&] {
    static constexpr std::array<const char*, kHardDisks> kNames = {"IDE hard disk", "Second IDE hard disk",
                                                                   "SCSI hard disk", "Second SCSI hard disk"};
    for (std::size_t i = 0; i < kHardDisks; ++i) {
      images_[i].sync_state(archive, kNames[i]);
      if (archive.is_reading()) {
        connect(i);
      }
      for (auto& entry : images_[i].entries()) {
        entry.value->sync_state(archive);
      }
    }
    ide_.sync_state(archive);
    for (auto& disk : scsi_) {
      disk.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::falcon030
