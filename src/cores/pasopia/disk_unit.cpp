// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ports are those that the ROMs use (T-BASIC's at &16A5, the Pasopia 7's BIOS at &61CC and after).

#include "cores/pasopia/disk_unit.h"

#include "devices/storage/floppy/formats/disk_formats.h"

namespace vitrine::cores::pasopia {
namespace {

enum Port { kTerminalCountOff = 0, kTerminalCount = 2, kStatus = 4, kData = 5, kControl = 6 };

constexpr std::uint8_t kMotor = 0x40;     // written to the control port
constexpr std::uint8_t kReset = 0x80;
constexpr std::uint8_t kInterrupt = 0x80; // read from it

constexpr devices::DiskGeometry kGeometry{35, 2, 16, 256, 1, 54};

} // namespace

// A 5.25" drive, 6 ms a step. Disks formatted to 40 tracks turn up, so it goes past the 35 it was sold with.
DiskUnit::DiskUnit(std::int64_t clock_hz)
    : station_({kGeometry,
                {"img", "d88", "dsk", "d77", "imd", "td0", "hfe"},
                devices::FloppyDriveProfile::kFloppy525Pc360,
                6},
               clock_hz) {}

void DiskUnit::reset(std::int64_t now) {
  station_.reset(now);
  in_reset_ = false;
}

std::uint8_t DiskUnit::read(int port, std::int64_t now) {
  auto& controller = station_.controller();
  station_.catch_up(now);
  switch (port) {
  case kStatus:
    return in_reset_ ? std::uint8_t{0} : controller.read_status();
  case kData:
    return controller.read_data();
  case kControl:
    return controller.int_pending() ? kInterrupt : std::uint8_t{0};
  default:
    return 0xFF;
  }
}

void DiskUnit::write(int port, std::uint8_t value, std::int64_t now) {
  auto& controller = station_.controller();
  station_.catch_up(now);
  switch (port) {
  case kTerminalCount:
    controller.terminal_count();
    break;
  case kData:
    if (!in_reset_) {
      controller.write_data(value);
    }
    break;
  case kControl:
    in_reset_ = (value & kReset) != 0;
    if (in_reset_) {
      controller.reset();
    }
    station_.set_motors((value & kMotor) != 0);
    break;
  case kTerminalCountOff:
  default:
    break;
  }
}

void DiskUnit::sync_state(emu::StateArchive& archive) {
  archive.section("disk_unit", 2, [&] {
    archive.sync("in_reset", in_reset_);
    station_.sync_state(archive);
  });
}

} // namespace vitrine::cores::pasopia
