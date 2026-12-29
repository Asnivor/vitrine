// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:68bit
// Derived from: MAME @ db241df3f0 src/devices/bus/ss50/dc5.cpp (the drive register), commit
// 5f4e3730d9dc978730a53e6369312b931c250390. Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C)
// 2026 Vitrine contributors

#include "cores/swtpc/disk_card.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flex_dsk/flex_dsk.h"

#include <span>
#include <string_view>

namespace vitrine::cores::swtpc {
namespace {

FluxStationSetup disk_setup(std::int64_t clock_hz) {
  FluxStationSetup setup;
  setup.clock_hz = clock_hz;
  setup.extensions = {"dsk"};
  setup.written_as = "flex";
  setup.load = [](std::span<const std::uint8_t> image, std::string_view) {
    const auto geometry = devices::flex_geometry(image);
    if (geometry && geometry->eight_inch()) {
      throw devices::DiskFormatError("this is an 8-inch disk: the drives here are of 5.25 inches");
    }
    return devices::flux_from_flex(image);
  };
  setup.profile = [](const devices::FluxDisk*) { return devices::FloppyDriveProfile::kFloppy525Pc360; };
  return setup;
}

} // namespace

DiskCard::DiskCard(std::int64_t clock_hz, bool dc4)
    : disks_(disk_setup(clock_hz)), dc4_(dc4) {}

void DiskCard::reset(std::int64_t now) {
  disks_.controller().reset();
  select(0, now);
  for (int index = 0; index < FluxStation::kDrives; ++index) {
    disks_.drive(index).motor_on = true; // the card's timer isn't modelled: they turn
  }
}

void DiskCard::select(std::uint8_t value, std::int64_t now) {
  constexpr int kSide = 0x40;
  constexpr int kNoDrive = 0x80;
  drive_register_ = value;
  disks_.catch_up(now);
  const int drive = value & 3;
  const bool none = drive >= FluxStation::kDrives || (dc4_ && (value & kNoDrive) != 0);
  disks_.controller().select(none ? -1 : drive, (value & kSide) != 0 ? 1 : 0, double_density_);
}

std::uint8_t DiskCard::lines(std::int64_t now) {
  disks_.catch_up(now);
  const devices::Wd1772& controller = disks_.controller();
  return static_cast<std::uint8_t>((controller.drq() ? 0x80 : 0) | (controller.intrq() ? 0x40 : 0));
}

std::uint8_t DiskCard::read(int address, std::int64_t now) {
  disks_.catch_up(now);
  return disks_.controller().read(address);
}
void DiskCard::write(int address, std::uint8_t value, std::int64_t now) {
  constexpr int kSideOutput = 0x02; // of a command that reads or writes
  if (dc4_ && address == 0 && (value & 0x80) != 0 && (value & 0xF0) != 0xD0) {
    double_density_ = (value & kSideOutput) != 0;
    value = static_cast<std::uint8_t>(value & ~kSideOutput);
    select(drive_register_, now);
  }
  disks_.catch_up(now);
  disks_.controller().write(address, value);
}

} // namespace vitrine::cores::swtpc
