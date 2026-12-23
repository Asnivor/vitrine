// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/lisa/storage.h"

#include "common/hash.h"

#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::lisa {
namespace {

constexpr int kLightLines = 1500;  // about a fifteenth of a second

std::shared_ptr<devices::SonyDisk> media_of(const std::shared_ptr<devices::MacDisk>& disk) {
  return {disk, &disk->disk};
}

} // namespace

Storage::Storage(int clock, Fittings fittings)
    : drive_(fittings.drive, devices::LisaDiskController::kDriveClock),
      controller_(fittings.board, std::move(fittings.rom), std::move(fittings.sequencer),
                  static_cast<std::uint32_t>(clock)),
      profile_(static_cast<std::uint32_t>(clock)) {
  slots_.push_back({"drive_a", "Disk drive", {"dc42", "image", "moof", "dsk", "img"}});
  slots_.push_back(
      {"hard_disk", fittings.hard_disk_inside ? "Hard disk" : "ProFile", {"profile", "dc42", "image", "img"}});
  controller_.connect(&drive_);
}

void Storage::tick(std::uint64_t now) {
  controller_.run_to(now);
  if (drive_.take_ejected()) {
    disks_.set_current(std::nullopt);
  }
  if (profile_.accesses() != last_accesses_) {
    last_accesses_ = profile_.accesses();
    hard_disk_light_ = kLightLines;
  } else if (hard_disk_light_ > 0) {
    --hard_disk_light_;
  }
}

bool Storage::light_on() const { return drive_.motor_on() || hard_disk_light_ > 0; }

std::size_t Storage::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  std::size_t index = 0;
  if (slot == kHardDiskSlot) {
    index = hard_disks_.add(std::move(name), hash, std::make_shared<devices::ProfileImage>(std::move(image)));
  } else {
    if (devices::ProfileImage::recognise(image, image.size())) {
      throw std::runtime_error("This is a hard disk's image. Put it in the hard disk's slot.");
    }
    auto disk = std::make_shared<devices::MacDisk>(devices::load_mac_disk(image));
    if (disk->disk.double_sided && drive_.model() == devices::Sony35Drive::Model::k400K) {
      throw std::runtime_error("This is an 800K disk, and this Lisa has a 400K drive.");
    }
    index = disks_.add(std::move(name), hash, std::move(disk));
  }
  if (!current(slot)) {
    select(slot, index);
  }
  return index;
}

void Storage::insert(std::size_t slot, std::uint64_t drive_time) {
  if (slot == kHardDiskSlot) {
    const auto* entry = hard_disks_.current_entry();
    profile_.attach(entry != nullptr ? entry->value : nullptr);
    return;
  }
  const auto* entry = disks_.current_entry();
  drive_.insert(entry != nullptr ? media_of(entry->value) : nullptr, drive_time);
}

void Storage::change_disk(std::size_t slot) {
  if (slot == kFloppySlot) {
    controller_.sync_drive();
  }
  insert(slot, controller_.drive_time());
}

void Storage::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot == kHardDiskSlot) {
    hard_disks_.set_current(index);
  } else {
    disks_.set_current(index);
  }
  change_disk(slot);
}

void Storage::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  if (slot == kHardDiskSlot) {
    hard_disks_.remove(index);
  } else {
    disks_.remove(index);
  }
}

std::vector<std::string> Storage::queue(std::size_t slot) const {
  return slot == kHardDiskSlot ? hard_disks_.names() : disks_.names();
}

std::optional<std::size_t> Storage::current(std::size_t slot) const {
  return slot == kHardDiskSlot ? hard_disks_.current() : disks_.current();
}

std::optional<bool> Storage::write_protected(std::size_t slot) const {
  if (slot == kFloppySlot && drive_.disk()) {
    return drive_.disk()->write_protected;
  }
  return std::nullopt;
}

bool Storage::set_write_protected(std::size_t slot, bool on) {
  if (slot != kFloppySlot || !drive_.disk()) {
    return false;
  }
  controller_.sync_drive();
  drive_.disk()->write_protected = on;
  return true;
}

std::optional<Storage::Written> Storage::written(std::size_t slot, std::size_t index) const {
  if (slot == kHardDiskSlot) {
    if (index < hard_disks_.size() && hard_disks_.entries()[index].value->has_writes()) {
      const auto& disk = *hard_disks_.entries()[index].value;
      return Written{disk.contents(), disk.format() == devices::ProfileFormat::kDiskCopy ? "dc42" : "profile"};
    }
    return std::nullopt;
  }
  if (index < disks_.size() && disks_.entries()[index].value->disk.has_writes()) {
    auto image = devices::write_mac_disk(*disks_.entries()[index].value);
    return Written{std::move(image.bytes), std::move(image.extension)};
  }
  return std::nullopt;
}

std::vector<Storage::Drive> Storage::drives() const {
  return {{"3.5inch", drive_.motor_on(), drive_.disk() != nullptr, drive_.steps_taken(), 3}};
}

void Storage::sync_state(emu::StateArchive& archive) {
  archive.section("LisaStorage", 1, [&] {
    disks_.sync_state(archive, slots_[kFloppySlot].label);
    hard_disks_.sync_state(archive, slots_[kHardDiskSlot].label);
    if (archive.is_reading()) {
      insert(kFloppySlot, 0);
      insert(kHardDiskSlot, 0);
    }
    for (auto& entry : disks_.entries()) {
      archive.sync("Protected", entry.value->disk.write_protected);
      entry.value->disk.sync_writes(archive);
    }
    for (auto& entry : hard_disks_.entries()) {
      entry.value->sync_writes(archive);
    }
    drive_.sync_state(archive);
    controller_.sync_state(archive);
    profile_.sync_state(archive);
  });
}

} // namespace vitrine::cores::lisa
