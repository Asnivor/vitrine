// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/dvk/disks.h"

namespace vitrine::cores::dvk {
namespace {

constexpr devices::DiskGeometry kGeometry{80, 2, 10, 512, 1, 36};

} // namespace

KmdStation::KmdStation(devices::KmdHost& host, std::int64_t clock_hz)
    : DiskDrives(kGeometry, {"dsk", "img"}, {}),
      absent_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)},
      controller_(host) {
  const std::array<devices::FloppyDrive*, devices::Kmd::kDrives> units = {&drives_[0], &drives_[1], &absent_[0],
                                                                          &absent_[1]};
  controller_.connect(units, clock_hz);
  controller_.reset();
}

} // namespace vitrine::cores::dvk
