// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/altair/disk_drives.h"

#include "devices/storage/floppy/formats/imsai_dsk/imsai_dsk.h"
#include "devices/storage/floppy/formats/mits_dsk/mits_dsk.h"

namespace vitrine::cores::altair {
namespace {

constexpr int kStepMilliseconds = 10;

} // namespace

DiskDrives::DiskDrives(Model model, devices::ImsaiFif::Memory memory)
    : is_mits_(model == Model::Altair8800), imsai_(std::move(memory)),
      slots_(make_slots(*this, std::make_index_sequence<kDrives>{})) {}

SectorDiskSlot DiskDrives::make_slot(std::size_t index) {
  constexpr std::array<const char*, kDrives> kIds = {"disk1", "disk2", "disk3", "disk4"};
  constexpr std::array<const char*, kDrives> kLabels = {"Disk drive 0 (A)", "Disk drive 1 (B)", "Disk drive 2 (C)",
                                                        "Disk drive 3 (D)"};
  const emu::MediaSlot slot{kIds[index], kLabels[index], {"dsk"}};
  return is_mits_ ? SectorDiskSlot(slot, mits_.drive(index).disk, devices::read_mits_dsk, devices::write_mits_dsk)
                  : SectorDiskSlot(slot, imsai_.drive(index).disk, devices::read_imsai_dsk, devices::write_imsai_dsk);
}

void DiskDrives::attach(SlotBay& bay) {
  for (SectorDiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

void DiskDrives::reset() {
  mits_.reset();
  imsai_.reset();
}

std::vector<emu::DriveActivity::Drive> DiskDrives::drives() const {
  std::vector<Drive> list;
  for (std::size_t index = 0; index < slots_.size(); ++index) {
    Drive shown;
    shown.kind = "5.25inch"; // the nearest there are recordings of
    shown.disk = has_disk(index);
    shown.motor = shown.disk; // an 8-inch drive's runs from the mains, all the time
    shown.steps = is_mits_ ? mits_.drive(index).steps : imsai_.drive(index).steps;
    shown.step_ms = kStepMilliseconds;
    list.push_back(shown);
  }
  return list;
}

emu::DiskInfo::Live DiskDrives::disk_live(int drive) const {
  const auto index = static_cast<std::size_t>(drive);
  return {is_mits_ ? mits_.drive(index).cylinder : imsai_.drive(index).cylinder, has_disk(index)};
}

std::optional<emu::DiskInfo::Report> DiskDrives::disk_report(int drive) const {
  constexpr int kDataBytes = 128; // of the 137 a sector of MITS' has
  return slots_[static_cast<std::size_t>(drive)].report(
      is_mits_ ? "32 hard sectors of 137 bytes" : "26 sectors of 128 bytes", is_mits_ ? 0 : 1, kDataBytes);
}

void DiskDrives::sync_state(emu::StateArchive& archive) {
  archive.section("disk_drives", 1, [&] {
    for (SectorDiskSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    if (is_mits_) {
      mits_.sync_state(archive);
    } else {
      imsai_.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::altair
