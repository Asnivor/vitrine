// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/heathkit/h17_drives.h"

#include "devices/storage/floppy/formats/h8d/h8d.h"

#include <cstddef>

namespace vitrine::cores::heathkit {
namespace {

constexpr int kStepMilliseconds = 20; // the Wangco drive's

} // namespace

H17Drives::H17Drives()
    : slots_{SectorDiskSlot({"disk1", "Disk drive SY0 (A)", {"h8d"}}, controller_.drive(0).disk, devices::read_h8d,
                            devices::write_h8d),
             SectorDiskSlot({"disk2", "Disk drive SY1 (B)", {"h8d"}}, controller_.drive(1).disk, devices::read_h8d,
                            devices::write_h8d),
             SectorDiskSlot({"disk3", "Disk drive SY2 (C)", {"h8d"}}, controller_.drive(2).disk, devices::read_h8d,
                            devices::write_h8d)} {}

void H17Drives::attach(SlotBay& bay) {
  for (SectorDiskSlot& slot : slots_) {
    bay.attach(slot);
  }
}

std::vector<emu::DriveActivity::Drive> H17Drives::drives() const {
  std::vector<Drive> list;
  for (std::size_t index = 0; index < slots_.size(); ++index) {
    const auto& drive = controller_.drive(index);
    Drive shown;
    shown.kind = "5.25inch";
    shown.motor = controller_.motor();
    shown.disk = drive.disk != nullptr;
    shown.steps = drive.steps;
    shown.step_ms = kStepMilliseconds;
    list.push_back(shown);
  }
  return list;
}

emu::DiskInfo::Live H17Drives::disk_live(int drive) const {
  return {controller_.drive(static_cast<std::size_t>(drive)).cylinder, controller_.motor()};
}

std::optional<emu::DiskInfo::Report> H17Drives::disk_report(int drive) const {
  return slots_[static_cast<std::size_t>(drive)].report("10 hard sectors of 256 bytes", 0,
                                                        static_cast<int>(devices::kH8dSectorSize));
}

void H17Drives::sync_state(emu::StateArchive& archive) {
  archive.section("h17_drives", 1, [&] {
    for (SectorDiskSlot& slot : slots_) {
      slot.sync_state(archive);
    }
    controller_.sync_state(archive);
  });
}

} // namespace vitrine::cores::heathkit
