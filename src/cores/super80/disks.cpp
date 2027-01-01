// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0 src/mame/ausnz/super80.cpp and super80_m.cpp (the board's ports and their bits)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/super80/disks.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <bit>
#include <span>
#include <string_view>

namespace vitrine::cores::super80 {
namespace {

// The latch at &3F
constexpr std::uint8_t kTwoMegahertz = 0x02, kDrives = 0x3C, kSide = 0x40, kSingleDensity = 0x80;
constexpr int kFirstDrive = 2; // bit
// The signals at &3E
constexpr std::uint8_t kInterrupt = 0x01, kDataRequest = 0x02, kMotor = 0x04, kUnused = 0xF8;

FluxStationSetup disk_setup(std::int64_t clock_hz, int drive_count) {
  FluxStationSetup setup;
  setup.clock_hz = clock_hz;
  setup.drives = drive_count;
  setup.extensions = {"imd", "dsk", "td0"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view /*name*/) { return devices::load_disk_image(image); };
  setup.written_as = "dsk";
  setup.profile = [](const devices::FluxDisk* /*disk*/) { return devices::FloppyDriveProfile::kFloppy525; };
  return setup;
}

} // namespace

DiskBoard::DiskBoard(std::int64_t clock_hz, int drive_count)
    : station_(disk_setup(clock_hz, drive_count)), drive_count_(drive_count) {
  station_.controller().set_1793(true);
  station_.controller().set_external_motor(true);
}

void DiskBoard::reset(std::int64_t now) {
  station_.catch_up(now);
  station_.controller().reset();
  dma_.reset();
  write(kSelectPort, 0, now);
}

std::uint8_t DiskBoard::read(int port, std::int64_t now) {
  if (port == kDmaPort) {
    return dma_.read();
  }
  station_.catch_up(now);
  devices::Wd1772& chip = station_.controller();
  if (port == kSignalsPort) {
    return static_cast<std::uint8_t>(kUnused | (chip.intrq() ? kInterrupt : 0) | (chip.drq() ? kDataRequest : 0) |
                                     ((select_ & kDrives) != 0 ? kMotor : 0));
  }
  return chip.read(port & 3);
}

void DiskBoard::write(int port, std::uint8_t value, std::int64_t now) {
  if (port == kDmaPort) {
    dma_.write(value);
    return;
  }
  station_.catch_up(now);
  devices::Wd1772& chip = station_.controller();
  if (port != kSelectPort) {
    chip.write(port & 3, value);
    return;
  }
  select_ = value;
  const int named = std::countr_zero(static_cast<unsigned>(value & kDrives));
  const bool fitted = named >= kFirstDrive && named < kFirstDrive + drive_count_;
  chip.select(fitted ? named - kFirstDrive : -1, (value & kSide) != 0 ? 1 : 0, (value & kSingleDensity) == 0);
  chip.set_high_density((value & kTwoMegahertz) != 0);
  for (int drive = 0; drive < drive_count_; ++drive) {
    station_.drive(drive).motor_on = (value & kDrives) != 0;
  }
}

bool DiskBoard::dma_due(std::int64_t now) {
  if (!dma_.enabled()) {
    return false;
  }
  station_.catch_up(now);
  return dma_.ready(station_.controller().drq());
}

void DiskBoard::sync_state(emu::StateArchive& archive) {
  archive.section("super80_disks", 1, [&] {
    station_.sync_state(archive);
    dma_.sync_state(archive);
    archive.sync("select", select_);
  });
}

} // namespace vitrine::cores::super80
