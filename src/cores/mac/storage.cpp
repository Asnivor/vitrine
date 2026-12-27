// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mac/storage.h"

#include "common/hash.h"

#include <stdexcept>

namespace vitrine::cores::mac {
namespace {

constexpr int kHardDiskId = 0;
constexpr std::uint32_t kFastScsiClock = 25000000;
constexpr int kLightLines = 1500;  // about a fifteenth of a second

} // namespace

Storage::Storage(int clock, const Fittings& fittings)
    : scale_(static_cast<std::uint64_t>(fittings.iwm_scale)),
      drive_count_(fittings.second_drive ? 2 : 1),
      first_place_(fittings.outside_only ? 1 : 0),
      has_scsi_(fittings.scsi),
      drives_{devices::Sony35Drive(fittings.drives, static_cast<std::uint32_t>(clock * fittings.iwm_scale)),
              devices::Sony35Drive(fittings.drives, static_cast<std::uint32_t>(clock * fittings.iwm_scale))},
      hard_disk_(kHardDiskId, static_cast<std::uint32_t>(clock)) {
  const std::vector<std::string> floppies = {"dc42", "image", "moof", "a2r", "dsk", "img"};
  if (fittings.drives == devices::Sony35Drive::Model::kSuperDrive) {
    swim_.emplace();
  }
  slots_.push_back({"drive_a", fittings.outside_only ? "Disk drive" : "Internal drive", floppies});
  if (fittings.second_drive) {
    slots_.push_back({"drive_b", fittings.both_inside ? "Second internal drive" : "External drive", floppies});
  }
  if (fittings.scsi) {
    slots_.push_back({"hard_disk", "Hard disk", {"hda", "img"}});
    if (fittings.fast_scsi) {
      fast_scsi_.emplace(static_cast<std::uint32_t>(clock), kFastScsiClock);
      fast_scsi_->connect(kHardDiskId, &hard_disk_);
    } else {
      scsi_.connect(kHardDiskId, &hard_disk_);
    }
  }
  for (std::size_t i = 0; i < drive_count_; ++i) {
    connect(i, &drives_[i], 0);
  }
}

void Storage::connect(std::size_t index, devices::IwmDrive* drive, std::uint64_t now) {
  if (swim_) {
    swim_->connect(static_cast<int>(index + first_place_), drive, now);
  } else {
    iwm_.connect(static_cast<int>(index + first_place_), drive, now);
  }
}

void Storage::sync_controller(std::uint64_t now) {
  if (swim_) {
    swim_->sync(now);
  } else {
    iwm_.sync(now);
  }
}

void Storage::reset(std::uint64_t now) {
  if (swim_) {
    swim_->reset(now * scale_);
  } else {
    iwm_.reset(now * scale_);
  }
  scsi_.reset(now);
  if (fast_scsi_) {
    fast_scsi_->reset(now);
  }
}

void Storage::tick(std::uint64_t now) {
  now_ = now;
  sync_controller(now * scale_);
  for (std::size_t i = 0; i < drive_count_; ++i) {
    if (drives_[i].take_ejected()) {
      queues_[i].set_current(std::nullopt);
    }
  }
  if (has_scsi_) {
    if (fast_scsi_) {
      fast_scsi_->advance(now);
    } else {
      scsi_.advance(now);
    }
    if (hard_disk_.accesses() != last_accesses_) {
      last_accesses_ = hard_disk_.accesses();
      hard_disk_light_ = kLightLines;
    } else if (hard_disk_light_ > 0) {
      --hard_disk_light_;
    }
  }
}

std::uint8_t Storage::iwm_read(int address, std::uint64_t now) {
  return swim_ ? swim_->read(address, now * scale_) : iwm_.read(address, now * scale_);
}

void Storage::iwm_write(int address, std::uint8_t value, std::uint64_t now) {
  if (swim_) {
    swim_->write(address, value, now * scale_);
  } else {
    iwm_.write(address, value, now * scale_);
  }
}

void Storage::set_head_select(bool high, std::uint64_t now) {
  sync_controller(now * scale_);
  for (auto& drive : drives_) {
    drive.set_select(high);
  }
}

void Storage::set_inside(bool inside, std::uint64_t now) {
  sync_controller(now * scale_);
  for (std::size_t i = 0; i < drive_count_; ++i) {
    connect(i, inside ? &drives_[i] : nullptr, now * scale_);
  }
}

void Storage::set_first(bool on, std::uint64_t now) {
  sync_controller(now * scale_);
  connect(0, on ? &drives_[0] : nullptr, now * scale_);
}

void Storage::set_speed(std::uint32_t milli_rpm, std::uint64_t now) {
  sync_controller(now * scale_);
  for (auto& drive : drives_) {
    drive.set_speed(milli_rpm, now * scale_);
  }
}

bool Storage::light_on() const {
  return drives_[0].motor_on() || drives_[1].motor_on() || hard_disk_light_ > 0;
}

std::size_t Storage::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
  if (is_hard_disk(slot)) {
    if (!has_scsi_) {
      throw std::runtime_error("This Macintosh has no SCSI port for a hard disk.");
    }
    std::string error;
    auto opened = devices::AtaImage::open(std::move(image), &error);
    if (!opened) {
      throw std::runtime_error("Not a hard disk image: " + error);
    }
    const auto index = hard_disks_.add(std::move(name), hash, std::make_shared<devices::AtaImage>(std::move(*opened)));
    if (!hard_disks_.current()) {
      select(slot, index);
    }
    return index;
  }
  auto disk = std::make_shared<devices::MacDisk>(devices::load_mac_disk(image, swim_.has_value()));
  if (disk->disk.double_sided && drives_[0].model() == devices::Sony35Drive::Model::k400K) {
    throw std::runtime_error(
        "This is an 800K disk, and this Macintosh has 400K drives. Choose the 512Ke, the Plus or a later one.");
  }
  const auto index = queues_.at(slot).add(std::move(name), hash, std::move(disk));
  if (!queues_[slot].current()) {
    select(slot, index);
  }
  return index;
}

void Storage::insert(std::size_t slot) {
  if (is_hard_disk(slot)) {
    const auto* entry = hard_disks_.current_entry();
    hard_disk_.attach(entry != nullptr ? entry->value.get() : nullptr);
    return;
  }
  const auto* entry = queues_[slot].current_entry();
  sync_controller(now_ * scale_);
  drives_[slot].insert(
      entry != nullptr ? std::shared_ptr<devices::SonyDisk>(entry->value, &entry->value->disk) : nullptr,
      now_ * scale_);
}

void Storage::select(std::size_t slot, std::optional<std::size_t> index) {
  if (is_hard_disk(slot)) {
    hard_disks_.set_current(index);
  } else {
    queues_.at(slot).set_current(index);
  }
  insert(slot);
}

void Storage::remove(std::size_t slot, std::size_t index) {
  if (current(slot) == index) {
    select(slot, std::nullopt);
  }
  if (is_hard_disk(slot)) {
    hard_disks_.remove(index);
  } else {
    queues_.at(slot).remove(index);
  }
}

std::vector<std::string> Storage::queue(std::size_t slot) const {
  return is_hard_disk(slot) ? hard_disks_.names() : queues_.at(slot).names();
}

std::optional<std::size_t> Storage::current(std::size_t slot) const {
  return is_hard_disk(slot) ? hard_disks_.current() : queues_.at(slot).current();
}

std::optional<bool> Storage::write_protected(std::size_t slot) const {
  if (slot < drive_count_ && drives_[slot].disk()) {
    return drives_[slot].disk()->write_protected;
  }
  return std::nullopt;
}

bool Storage::set_write_protected(std::size_t slot, bool on) {
  if (slot >= drive_count_ || !drives_[slot].disk()) {
    return false;
  }
  sync_controller(now_ * scale_);
  drives_[slot].disk()->write_protected = on;
  return true;
}

std::optional<Storage::Written> Storage::written(std::size_t slot, std::size_t index) const {
  if (is_hard_disk(slot)) {
    if (index < hard_disks_.size() && hard_disks_.entries()[index].value->written_sectors() > 0) {
      return Written{hard_disks_.entries()[index].value->contents(), "hda"};
    }
    return std::nullopt;
  }
  const auto& queue = queues_.at(slot);
  if (index < queue.size() && queue.entries()[index].value->disk.has_writes()) {
    auto image = devices::write_mac_disk(*queue.entries()[index].value);
    return Written{std::move(image.bytes), std::move(image.extension)};
  }
  return std::nullopt;
}

std::vector<Storage::Drive> Storage::drives() const {
  std::vector<Drive> result;
  for (std::size_t i = 0; i < drive_count_; ++i) {
    const auto& drive = drives_[i];
    result.push_back(
        {"3.5inch", drive.motor_on(), drive.disk() != nullptr, drive.steps_taken(), 3, 0, drive.cylinder()});
  }
  return result;
}

void Storage::sync_state(emu::StateArchive& archive) {
  archive.section("MacStorage", 1, [&] {
    archive.sync("Now", now_);
    for (std::size_t i = 0; i < drive_count_; ++i) {
      queues_[i].sync_state(archive, slots_[i].label);
      if (archive.is_reading()) {
        const auto* entry = queues_[i].current_entry();
        drives_[i].insert(
            entry != nullptr ? std::shared_ptr<devices::SonyDisk>(entry->value, &entry->value->disk) : nullptr, 0);
      }
      for (auto& entry : queues_[i].entries()) {
        archive.sync("Protected", entry.value->disk.write_protected);
        entry.value->disk.sync_writes(archive);
      }
      drives_[i].sync_state(archive);
    }
    if (swim_) {
      swim_->sync_state(archive);
    } else {
      iwm_.sync_state(archive);
    }
    if (has_scsi_) {
      hard_disks_.sync_state(archive, "Hard disk");
      if (archive.is_reading()) {
        insert(drive_count_);
      }
      for (auto& entry : hard_disks_.entries()) {
        entry.value->sync_state(archive);
      }
      hard_disk_.sync_state(archive);
      if (fast_scsi_) {
        fast_scsi_->sync_state(archive);
      } else {
        scsi_.sync_state(archive);
      }
    }
  });
}

} // namespace vitrine::cores::mac
