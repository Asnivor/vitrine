// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert, Nigel Barnes
// Derived from: MAME @ db241df3f0 src/lib/formats/camplynx_dsk.cpp (the .ldf layout) and the disk wiring of
//               src/mame/camputers/camplynx.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/lynx/disk.h"

#include "devices/storage/floppy/controllers/wd1772/wd1793_states.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"

#include <algorithm>
#include <string>

namespace vitrine::cores::lynx {

Disk::Disk(std::int64_t cpu_hz) {
  fdc_.set_1793(true);
  fdc_.set_drive_ready(true);
  fdc_.set_type1_commit_us(32);
  fdc_.set_external_motor(true);
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.configure_timing(cpu_hz);
  fdc_.reset();
}

void Disk::catch_up(std::int64_t cycle) {
  auto delta = cycle - last_;
  last_ = cycle;
  while (delta > 0) {
    const auto step = std::min<std::int64_t>(delta, 100'000);
    fdc_.clock(static_cast<int>(step));
    delta -= step;
  }
}

void Disk::reset(std::int64_t cycle) {
  catch_up(cycle);
  fdc_.reset();
  control_ = 0;
  selected_ = -1;
  side_ = 0;
  fdc_.select(-1, 0, true); // no drive selected
  for (auto& d : drives_) {
    d.motor_on = false;
  }
}

bool Disk::read(int port, std::int64_t cycle, std::uint8_t& value) {
  const int reg = port & 3;
  catch_up(cycle);
  switch (reg) {
  case 0:
    value = fdc_.read(0);
    return true;
  case 1:
    value = fdc_.read(1);
    return true;
  case 2:
    value = fdc_.read(2);
    return true;
  default:
    value = fdc_.read(3);
    return true;
  }
}

bool Disk::write(int port, std::uint8_t value, std::int64_t cycle) {
  const int reg = port & 3;
  catch_up(cycle);
  switch (reg) {
  case 0:
    fdc_.write(0, value);
    return true;
  case 1:
    fdc_.write(1, value);
    return true;
  case 2:
    fdc_.write(2, value);
    return true;
  default:
    fdc_.write(3, value);
    return true;
  }
}

void Disk::control(std::uint8_t value, std::int64_t cycle) {
  catch_up(cycle);
  control_ = value;
  // d0,d1: the drive (2 and 3 select nothing); d2: the side; d3: /MOTOR (low runs it, as MAME's mon_w).
  const int d = value & 3;
  selected_ = d < drive_count_ ? d : -1;
  side_ = (value >> 2) & 1;
  const bool motor = (value & 0x08) == 0;
  for (auto& drive : drives_) {
    drive.motor_on = motor;
  }
  if (selected_ >= 0) {
    fdc_.select(selected_, side_, true);
    drives_[static_cast<std::size_t>(selected_)].motor_on = motor;
  } else {
    fdc_.select(-1, 0, true); // no drive
  }
}

void Disk::sync_state(emu::StateArchive& ar) {
  ar.section("fd1793", 2, [&] {
    ar.sync("selected", selected_);
    ar.sync("side", side_);
    ar.sync("control", control_);
    ar.sync("last", last_);
    const bool current = ar.section_version() >= 2;
    devices::sync_1793_state(fdc_, ar, current);
    if (!current) {
      fdc_.select(selected_, side_, true);
    }
    for (auto& d : drives_) {
      d.sync_state(ar);
    }
  });
}

devices::FluxDisk load_ldf(std::span<const std::uint8_t> data) {
  if (devices::is_flux_image(data)) {
    return devices::load_disk_image(data);
  }
  // 200K: 40 cylinders, one side; 800K: 80 cylinders, two sides. Both are 10 x 512-byte sectors a track, each
  // cylinder's sides together (MAME's camplynx_dsk.cpp).
  constexpr std::size_t kTrack = 10u * 512u;
  const auto tracks = data.size() / kTrack;
  if (data.size() % kTrack != 0 || (tracks != 40 && tracks != 80 && tracks != 160)) {
    throw devices::DiskFormatError("Not a Camputers Lynx disk image: " + std::to_string(data.size()) +
                                   " bytes (40 or 160 tracks of ten 512-byte sectors are expected)");
  }
  const int cylinders = tracks == 40 ? 40 : 80;
  const int sides = tracks == 160 ? 2 : 1;
  return devices::flux_from_raw_sectors(data, devices::DiskGeometry{cylinders, sides, 10, 512, 1, 22});
}

devices::WrittenDisk written_ldf(const devices::FluxDisk& disk) {
  const int sides = disk.sides() > 1 ? 2 : 1;
  const devices::DiskGeometry geometry{sides == 1 && disk.cylinders() <= 42 ? 40 : 80, sides, 10, 512, 1, 22};
  return devices::checked_disk(disk, devices::pc_sectors_from_flux(disk, geometry), "ldf", load_ldf);
}

} // namespace vitrine::cores::lynx
