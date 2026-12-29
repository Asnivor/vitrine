// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/devices/bus/nasbus/floppy.cpp (the ports, their bits and the motors' ten seconds)
//               and src/lib/formats/nascom_dsk.cpp (the images' sizes and gaps)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nascom/disks.h"

#include "cores/shared/disk_station.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/floppy/formats/nas_dos/nas_dos.h"

#include <bit>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace vitrine::cores::nascom {
namespace {

// The latch at &E4
constexpr std::uint8_t kAnyDrive = 0x0F, kSide = 0x10, kMotor = 0x20, kSingleDensity = 0x40;
// What reading it says besides: these are low for drives with two heads
constexpr std::uint8_t kOneHead01 = 0x20, kOneHead23 = 0x80;
// The signals at &E5
constexpr std::uint8_t kInterrupt = 0x01, kNotReady = 0x02, kDataRequest = 0x80;

constexpr int kDrives = 4;
constexpr int kMotorSeconds = 10;

FluxStationSetup disk_setup(std::int64_t clock_hz) {
  FluxStationSetup setup;
  setup.clock_hz = clock_hz;
  setup.extensions = {"dsk", "img", "td0", "imd"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view name) {
    constexpr std::size_t kNasDosSide = devices::NasDos::kSide;
    if (image.size() == kNasDosSide || image.size() == 2 * kNasDosSide) {
      return devices::flux_from_raw_sectors(image, devices::nas_dos_geometry(static_cast<int>(image.size() / kNasDosSide)));
    }
    return devices::load_cpm_disk(image, name, "nascom", "nascom-ds");
  };
  setup.drives = kDrives;
  setup.written_as = "dsk";
  setup.profile = [](const devices::FluxDisk* /*disk*/) {
    constexpr int kSpinUp = 250;
    devices::FloppyDriveProfile profile = devices::FloppyDriveProfile::kFloppy525;
    profile.spin_up_ms = kSpinUp;
    return profile;
  };
  setup.save = [](const devices::FluxDisk& disk, std::string_view name) {
    const devices::DiskGeometry geometry = devices::nas_dos_geometry(disk.sides() > 1 ? 2 : 1);
    if (disk.cylinders() == geometry.cylinders) {
      auto raw = raw_from_flux(disk, geometry);
      return std::optional(devices::checked_disk(disk, std::move(raw), "dsk", [&](std::span<const std::uint8_t> image) {
        return devices::flux_from_raw_sectors(image, geometry);
      }));
    }
    return devices::write_cpm_disk(disk, name, "nascom", "dsk img");
  };
  return setup;
}

} // namespace

DiskController::DiskController(std::int64_t clock_hz)
    : station_(disk_setup(clock_hz)), motor_time_(clock_hz * kMotorSeconds) {
  station_.controller().set_1793(true);
  station_.controller().set_external_motor(true);
}

void DiskController::reset(std::int64_t now) {
  station_.catch_up(now);
  station_.controller().reset();
}

void DiskController::turn_motors(std::int64_t now) {
  const bool on = (select_ & kAnyDrive) != 0 && (select_ & kMotor) != 0 && now < motors_off_at_;
  for (int index = 0; index < kDrives; ++index) {
    station_.drive(index).motor_on = on;
  }
}

std::uint8_t DiskController::read(int port, std::int64_t now) {
  turn_motors(now);
  station_.catch_up(now);
  devices::Wd1772& chip = station_.controller();
  if (port == kSelectPort) {
    // Which a user's drives were was a matter of links. Here they suit the disks that are in them: CP/M, which asks as
    // it starts, can't read a one-sided disk as half of a two-sided one.
    const auto one_sided = [&](int drive) { return station_.disk(drive) != nullptr && station_.disk(drive)->sides() < 2; };
    const int one_head = (one_sided(0) || one_sided(1) ? kOneHead01 : 0) | (one_sided(2) || one_sided(3) ? kOneHead23 : 0);
    return static_cast<std::uint8_t>((select_ & ~(kOneHead01 | kOneHead23)) | one_head);
  }
  if (port == kStatusPort) {
    const int drive = chip.selected_drive();
    const bool ready = drive >= 0 && station_.drive(drive).ready();
    return static_cast<std::uint8_t>((chip.intrq() ? kInterrupt : 0) | (ready ? 0 : kNotReady) |
                                     (chip.drq() ? kDataRequest : 0));
  }
  return chip.read(port & 3);
}

void DiskController::write(int port, std::uint8_t value, std::int64_t now) {
  station_.catch_up(now);
  devices::Wd1772& chip = station_.controller();
  if (port < kSelectPort) {
    chip.write(port & 3, value);
    return;
  }
  if (port == kSelectPort) {
    select_ = value;
    const int drive = (value & kAnyDrive) != 0 ? std::countr_zero(value) : -1;
    chip.select(drive, (value & kSide) != 0 ? 1 : 0, (value & kSingleDensity) == 0);
    motors_off_at_ = now + motor_time_;
    turn_motors(now);
  }
}

void DiskController::sync_state(emu::StateArchive& archive) {
  archive.section("nascom_disks", 1, [&] {
    station_.sync_state(archive);
    archive.sync("select", select_);
    archive.sync("motors_off_at", motors_off_at_);
  });
}

} // namespace vitrine::cores::nascom
