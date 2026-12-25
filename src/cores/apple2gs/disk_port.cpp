// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/disk_port.h"

namespace vitrine::cores::apple2gs {

void DiskPort::reset(std::uint64_t time) {
  register_ = 0;
  phases_ = 0;
  hard_disks_.reset();
  iwm_.reset(time);
  route(time);
}

devices::AppleDrive35* DiskPort::current_35() {
  return drive_ != 0 && drive_ <= drives_fitted_35_ && selects_35() ? &drives35_[static_cast<std::size_t>(drive_ - 1)]
                                                                    : nullptr;
}

devices::AppleDrive525* DiskPort::current_525() {
  return drive_ != 0 && !selects_35() ? &drives525_[static_cast<std::size_t>(drive_ - 1)] : nullptr;
}

void DiskPort::route(std::uint64_t time) {
  for (int drive = 0; drive < 2; ++drive) {
    drives525_[static_cast<std::size_t>(drive)].set_enabled(!selects_35() && drive_ == drive + 1, time);
  }
  if (auto* drive = current_525()) {
    drive->set_phases(phases_);
  }
  if (auto* drive = current_35()) {
    drive->follow_phases(phases_);
  }
  if (selects_35()) {
    hard_disks_.set_phases(0, time);
  } else {
    hard_disks_.set_phases(phases_, time);
  }
}

void DiskPort::set_register(std::uint8_t value, std::uint64_t time) {
  iwm_.sync(time);
  register_ = value & (kHeadSelect | kSelect35);
  for (auto& drive : drives35_) {
    drive.set_head_select((value & kHeadSelect) != 0);
  }
  route(time);
}

bool DiskPort::take_ejected(int drive) {
  auto& flag = ejected_[static_cast<std::size_t>(drive)];
  const bool was = flag;
  flag = false;
  return was;
}

std::uint64_t DiskPort::next_flux(std::uint64_t time, std::uint64_t limit) {
  const std::uint64_t from = time - 1; // the drives look from after it
  std::uint64_t at = 0;
  bool found = false;
  if (auto* drive = current_35()) {
    found = drive->next_flux(from, limit, at);
  } else if (!selects_35() && hard_disks_.selected()) {
    found = hard_disks_.next_flux(from, limit, iwm_.fast() ? 28 : 56, at);
  } else if (auto* drive525 = current_525()) {
    found = drive525->next_flux(from, limit, at);
  }
  return found ? at : devices::IwmDrive::kNever;
}

void DiskPort::write_cell(std::uint64_t time, bool transition) {
  if (auto* drive = current_35()) {
    drive->write_bit(time, transition);
  } else if (!selects_35() && hard_disks_.selected()) {
    hard_disks_.receive_bit(transition);
  } else if (auto* drive525 = current_525()) {
    drive525->write_bit(time, transition);
  }
}

void DiskPort::end_write() {
  for (auto& drive : drives525_) {
    drive.end_write();
  }
  for (auto& drive : drives35_) {
    drive.end_write();
  }
}

bool DiskPort::sense(std::uint64_t time) {
  if (auto* drive = current_35()) {
    return drive->sense(time);
  }
  if (!selects_35() && hard_disks_.selected()) {
    return hard_disks_.acknowledge(time);
  }
  if (auto* drive = current_525()) {
    return drive->write_protected();
  }
  return true; // pulled up
}

void DiskPort::set_phases(std::uint8_t phases, std::uint64_t time) {
  if (phases == phases_) { // both connectors have the lines
    return;
  }
  phases_ = phases;
  if (auto* drive = current_35()) {
    if (drive->set_phases(phases, time)) {
      ejected_[static_cast<std::size_t>(drive_ - 1)] = true;
    }
    return;
  }
  route(time);
}

void DiskPort::enable(int drive, std::uint64_t time) {
  drive_ = drive;
  route(time);
}

void DiskPort::sync_state(emu::StateArchive& archive) {
  archive.section("Disk port", 1, [&] {
    iwm_.sync_state(archive);
    for (auto& drive : drives525_) {
      drive.sync_state(archive);
    }
    for (auto& drive : drives35_) {
      drive.sync_state(archive);
    }
    hard_disks_.sync_state(archive);
    archive.sync("Register", register_);
    archive.sync("Phases", phases_);
    archive.sync("Drive", drive_);
    archive.sync_array("Ejected", std::span(ejected_));
    if (archive.is_reading() && (drive_ < 0 || drive_ > 2)) {
      throw emu::StateError("disk port drive out of range");
    }
  });
}

} // namespace vitrine::cores::apple2gs
