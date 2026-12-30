// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/disk_unit.h"

#include "cores/shared/disk_station.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/exeldos/exeldos.h"

#include <cstddef>
#include <span>
#include <string_view>
#include <utility>

namespace vitrine::cores::exl100 {
namespace {

// The ports: 0141 writes the chip's register that the control latch names. A read of 0142 fetches that register, and
// 0143 gives what was fetched: the ROM always reads the one and then the other.
constexpr std::uint16_t kWritePort = 0x0141, kFetchPort = 0x0142;

// The control latch at 0140. All its bits are clear after a reset, which puts in the unit's ROM and RAM.
constexpr std::uint8_t kRegister = 0x03, kDriveA = 0x04, kDriveB = 0x08, kRomOut = 0x10, kDosRamOut = 0x20,
                       kCartridgeIn = 0x40, kSecondSide = 0x80;
// Reading 0140 gives the chip's interrupt line.
constexpr std::uint8_t kInterrupt = 0x08;

constexpr std::uint16_t kLowRam = 0x0200, kLowRamEnd = 0x8000, kRom = 0x8000, kRomEnd = 0xA000;
// 2 KB of the ROM stay in whatever the latch says: the routines that switch the pages are there.
constexpr std::uint16_t kFixedRom = 0xC800, kFixedRomEnd = 0xD000, kFixedRomOffset = 0x0800;
constexpr std::uint16_t kDosRam = 0xD000, kDosRamEnd = 0xF000;

using devices::ExelDos;

FluxStationSetup disk_setup(std::int64_t clock_hz) {
  FluxStationSetup setup;
  setup.clock_hz = clock_hz;
  setup.extensions = {"fd", "td0"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view /*name*/) {
    if (image.size() == ExelDos::kSide || image.size() == 2 * ExelDos::kSide) {
      return devices::flux_from_raw_sectors(image, devices::exeldos_geometry(static_cast<int>(image.size() / ExelDos::kSide)));
    }
    return devices::load_disk_image(image);
  };
  setup.written_as = "fd";
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy35; };
  setup.save = [](const devices::FluxDisk& disk, std::string_view /*name*/) {
    const devices::DiskGeometry g = devices::exeldos_geometry(disk.sides() > 1 ? 2 : 1);
    return std::optional(
        devices::checked_disk(disk, raw_from_flux(disk, g), "fd", [&](std::span<const std::uint8_t> image) {
          return devices::flux_from_raw_sectors(image, g);
        }));
  };
  return setup;
}

} // namespace

DiskUnit::DiskUnit(std::vector<std::uint8_t> rom, std::int64_t clock_hz)
    : rom_(std::move(rom)), station_(disk_setup(clock_hz)) {
  station_.controller().set_1770(true);
  station_.controller().set_external_motor(false); // its MO turns them
}

void DiskUnit::power_on() { ram_.fill(0); }

void DiskUnit::reset() {
  station_.controller().reset();
  station_.catch_up(0);
  latch_ = 0;
  write_port(kControl, 0, 0);
}

std::uint8_t DiskUnit::read_port(std::uint16_t address, std::int64_t now) {
  station_.catch_up(now);
  devices::Wd1772& chip = station_.controller();
  if (address == kControl) {
    return chip.intrq() ? kInterrupt : 0;
  }
  if (address == kFetchPort) {
    latch_ = chip.read(control_ & kRegister);
  }
  return latch_;
}

void DiskUnit::write_port(std::uint16_t address, std::uint8_t value, std::int64_t now) {
  station_.catch_up(now);
  devices::Wd1772& chip = station_.controller();
  if (address == kWritePort) {
    chip.write(control_ & kRegister, value);
  }
  if (address != kControl) {
    return;
  }
  control_ = value;
  const int drive = (value & kDriveA) != 0 ? 0 : (value & kDriveB) != 0 ? 1 : -1;
  chip.select(drive, (value & kSecondSide) != 0 ? 1 : 0);
}

bool DiskUnit::data_request(std::int64_t now) {
  station_.catch_up(now);
  return station_.controller().drq();
}

std::optional<std::size_t> DiskUnit::ram_offset(std::uint16_t address, bool page) const {
  if (address >= kLowRam && address < kLowRamEnd && (control_ & kCartridgeIn) == 0 && !page) {
    return address;
  }
  if (address >= kDosRam && address < kDosRamEnd && (control_ & kDosRamOut) == 0) {
    return std::size_t{kLowRamEnd} + (address - kDosRam);
  }
  return std::nullopt;
}

std::optional<std::uint8_t> DiskUnit::read(std::uint16_t address, bool page) const {
  if (const auto offset = ram_offset(address, page)) {
    return ram_[*offset];
  }
  if (address >= kRom && address < kRomEnd && (control_ & kRomOut) == 0) {
    return rom_[address - kRom];
  }
  if (address >= kFixedRom && address < kFixedRomEnd) {
    return rom_[address - kFixedRom + kFixedRomOffset];
  }
  return std::nullopt;
}

bool DiskUnit::write(std::uint16_t address, std::uint8_t value, bool page) {
  const auto offset = ram_offset(address, page);
  if (offset) {
    ram_[*offset] = value;
  }
  return offset.has_value();
}

void DiskUnit::sync_state(emu::StateArchive& archive) {
  archive.section("exeldisk", 1, [&] {
    station_.sync_state(archive);
    archive.sync_array("ram", std::span(ram_));
    archive.sync("control", control_);
    archive.sync("latch", latch_);
  });
}

} // namespace vitrine::cores::exl100
