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

// A disk's surface, which keeps its image alive.
std::shared_ptr<devices::SonyDisk> surface(const std::shared_ptr<devices::MacDisk>& disk) {
  return {disk, &disk->disk};
}
std::shared_ptr<devices::TwiggyDisk> surface(const std::shared_ptr<devices::TwiggyImage>& disk) {
  return {disk, &disk->disk};
}

} // namespace

Storage::Storage(int clock, Fittings fittings)
    : floppies_(fittings.board == devices::LisaDiskController::Board::kTwiggy ? kMostFloppies : 1),
      drive_(fittings.drive, devices::LisaDiskController::kDriveClock),
      twiggy_{devices::TwiggyDrive(devices::LisaDiskController::kDriveClock),
              devices::TwiggyDrive(devices::LisaDiskController::kDriveClock)},
      controller_(fittings.board, std::move(fittings.rom), std::move(fittings.sequencer),
                  static_cast<std::uint32_t>(clock)),
      profile_(static_cast<std::uint32_t>(clock)) {
  if (has_twiggy()) {
    slots_.push_back({"drive_a", "Disk drive 1", {"dc42", "image"}});
    slots_.push_back({"drive_b", "Disk drive 2", {"dc42", "image"}});
    for (int number = 0; number < devices::LisaDiskController::kTwiggyDrives; ++number) {
      controller_.connect(number, &twiggy_[static_cast<std::size_t>(number)]);
    }
  } else {
    slots_.push_back({"drive_a", "Disk drive", {"dc42", "image", "moof", "dsk", "img"}});
    controller_.connect(&drive_);
  }
  slots_.push_back(
      {"hard_disk", fittings.hard_disk_inside ? "Hard disk" : "ProFile", {"profile", "dc42", "image", "img"}});
}

void Storage::tick(std::uint64_t now) {
  controller_.run_to(now);
  if (drive_.take_ejected()) {
    disks_[0].set_current(std::nullopt);
  }
  for (std::size_t number = 0; number < twiggy_.size(); ++number) {
    if (twiggy_[number].take_ejected()) {
      disks_[number].set_current(std::nullopt);
    }
  }
  if (profile_.accesses() != last_accesses_) {
    last_accesses_ = profile_.accesses();
    hard_disk_light_ = kLightLines;
  } else if (hard_disk_light_ > 0) {
    --hard_disk_light_;
  }
}

bool Storage::light_on() const {
  return drive_.motor_on() || twiggy_[0].motor_on() || twiggy_[1].motor_on() || hard_disk_light_ > 0;
}

Storage::Disk Storage::read_disk(const std::vector<std::uint8_t>& image) const {
  if (devices::ProfileImage::recognise(image, image.size())) {
    throw std::runtime_error("This is a hard disk's image. Put it in the hard disk's slot.");
  }
  if (has_twiggy()) {
    return {nullptr, std::make_shared<devices::TwiggyImage>(devices::load_twiggy_image(image))};
  }
  if (devices::is_twiggy_image(image, image.size())) {
    throw std::runtime_error("This is a disk for the Lisa 1's 5.25-inch drives. Choose the Lisa 1 for it.");
  }
  auto disk = std::make_shared<devices::MacDisk>(devices::load_mac_disk(image));
  if (disk->disk.double_sided && drive_.model() == devices::Sony35Drive::Model::k400K) {
    throw std::runtime_error("This is an 800K disk, and this Lisa has a 400K drive.");
  }
  return {std::move(disk), nullptr};
}

std::size_t Storage::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  std::size_t index = 0;
  if (is_hard_disk(slot)) {
    index = hard_disks_.add(std::move(name), hash, std::make_shared<devices::ProfileImage>(std::move(image)));
  } else {
    index = disks_[slot].add(std::move(name), hash, read_disk(image));
  }
  if (!current(slot)) {
    select(slot, index);
  }
  return index;
}

void Storage::insert(std::size_t slot, std::uint64_t drive_time) {
  if (is_hard_disk(slot)) {
    const auto* entry = hard_disks_.current_entry();
    profile_.attach(entry != nullptr ? entry->value : nullptr);
    return;
  }
  const auto* entry = disks_[slot].current_entry();
  if (has_twiggy()) {
    twiggy_[slot].insert(entry != nullptr ? surface(entry->value.twiggy) : nullptr, drive_time);
  } else {
    drive_.insert(entry != nullptr ? surface(entry->value.sony) : nullptr, drive_time);
  }
}

void Storage::change_disk(std::size_t slot) {
  if (!is_hard_disk(slot)) {
    controller_.sync_drive();
  }
  insert(slot, controller_.drive_time());
}

void Storage::select(std::size_t slot, std::optional<std::size_t> index) {
  if (is_hard_disk(slot)) {
    hard_disks_.set_current(index);
  } else {
    disks_[slot].set_current(index);
  }
  change_disk(slot);
}

void Storage::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  if (is_hard_disk(slot)) {
    hard_disks_.remove(index);
  } else {
    disks_[slot].remove(index);
  }
}

std::vector<std::string> Storage::queue(std::size_t slot) const {
  return is_hard_disk(slot) ? hard_disks_.names() : disks_[slot].names();
}

std::optional<std::size_t> Storage::current(std::size_t slot) const {
  return is_hard_disk(slot) ? hard_disks_.current() : disks_[slot].current();
}

std::optional<bool> Storage::write_protected(std::size_t slot) const {
  if (is_hard_disk(slot)) {
    return std::nullopt;
  }
  const auto* entry = disks_[slot].current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value.write_protected()) : std::nullopt;
}

bool Storage::set_write_protected(std::size_t slot, bool on) {
  if (is_hard_disk(slot) || disks_[slot].current_entry() == nullptr) {
    return false;
  }
  controller_.sync_drive();
  disks_[slot].current_entry()->value.write_protected() = on;
  return true;
}

std::optional<Storage::Written> Storage::written(std::size_t slot, std::size_t index) const {
  if (is_hard_disk(slot)) {
    if (index < hard_disks_.size() && hard_disks_.entries()[index].value->has_writes()) {
      const auto& disk = *hard_disks_.entries()[index].value;
      return Written{disk.contents(), disk.format() == devices::ProfileFormat::kDiskCopy ? "dc42" : "profile"};
    }
    return std::nullopt;
  }
  if (index >= disks_[slot].size()) {
    return std::nullopt;
  }
  const Disk& disk = disks_[slot].entries()[index].value;
  if (disk.twiggy && disk.twiggy->disk.has_writes()) {
    return Written{devices::write_twiggy_image(*disk.twiggy), "dc42"};
  }
  if (disk.sony && disk.sony->disk.has_writes()) {
    auto image = devices::write_mac_disk(*disk.sony);
    return Written{std::move(image.bytes), std::move(image.extension)};
  }
  return std::nullopt;
}

std::vector<Storage::Drive> Storage::drives() const {
  if (!has_twiggy()) {
    return {{"3.5inch", drive_.motor_on(), drive_.disk() != nullptr, drive_.steps_taken(), 3, 0, drive_.cylinder()}};
  }
  std::vector<Drive> result;
  for (const devices::TwiggyDrive& drive : twiggy_) {
    result.push_back({"5.25inch", drive.motor_on(), drive.disk() != nullptr, drive.steps_taken(), 3});
  }
  return result;
}

void Storage::sync_state(emu::StateArchive& archive) {
  archive.section("LisaStorage", 1, [&] {
    for (std::size_t slot = 0; slot < floppies_; ++slot) {
      disks_[slot].sync_state(archive, slots_[slot].label);
    }
    hard_disks_.sync_state(archive, slots_[floppies_].label);
    if (archive.is_reading()) {
      for (std::size_t slot = 0; slot < slots_.size(); ++slot) {
        insert(slot, 0);
      }
    }
    for (std::size_t slot = 0; slot < floppies_; ++slot) {
      for (auto& entry : disks_[slot].entries()) {
        archive.sync("Protected", entry.value.write_protected());
        if (entry.value.twiggy) {
          entry.value.twiggy->disk.sync_writes(archive);
        } else {
          entry.value.sony->disk.sync_writes(archive);
        }
      }
    }
    for (auto& entry : hard_disks_.entries()) {
      entry.value->sync_writes(archive);
    }
    if (has_twiggy()) {
      for (devices::TwiggyDrive& drive : twiggy_) {
        drive.sync_state(archive);
      }
    } else {
      drive_.sync_state(archive);
    }
    controller_.sync_state(archive);
    profile_.sync_state(archive);
  });
}

} // namespace vitrine::cores::lisa
