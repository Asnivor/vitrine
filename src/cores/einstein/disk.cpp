// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/einstein/disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <string>

namespace vitrine::cores::einstein {

Disk::Disk(std::int64_t cpu_hz) {
  fdc_.drives = {&drives_[0], &drives_[1]};
  fdc_.configure_timing(cpu_hz);
  fdc_.set_1770(true);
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
  selected_ = -1;
  side_ = 0;
  fdc_.select(-1, 0, true);
  for (auto& d : drives_) {
    d.motor_on = false;
  }
}

bool Disk::read(int port, std::int64_t cycle, std::uint8_t& value) {
  if (port < 0x18 || port > 0x1B) {
    return false;
  }
  catch_up(cycle);
  value = fdc_.read(port & 3);
  return true;
}

bool Disk::write(int port, std::uint8_t value, std::int64_t cycle) {
  if (port < 0x18 || port > 0x1B) {
    return false;
  }
  catch_up(cycle);
  fdc_.write(port & 3, value);
  return true;
}

void Disk::select_drives(std::uint8_t value, std::int64_t cycle) {
  catch_up(cycle);
  int d = -1;
  for (int i = 0; i < drive_count_; ++i) {
    if ((value & (1u << i)) != 0) {
      d = i;
    }
  }
  side_ = (value >> 4) & 1;
  selected_ = d;
  fdc_.select(d, side_, true);
}

void Disk::sync_state(emu::StateArchive& ar) {
  ar.section("wd1770", 1, [&] {
    ar.sync("selected", selected_);
    ar.sync("side", side_);
    ar.sync("last", last_);
    fdc_.sync_state(ar);
    drives_[0].sync_state(ar);
    drives_[1].sync_state(ar);
  });
}

devices::FluxDisk load_einstein_disk(std::span<const std::uint8_t> data, std::string_view name) {
  (void)name;
  if (devices::is_flux_image(data)) {
    return devices::load_disk_image(data);
  }
  if (devices::is_cpc_dsk(data)) {
    return devices::flux_from_cpc_dsk(data);
  }
  // TOSEC's images are extended DSKs; a bare sector dump of the same shape is accepted too.
  constexpr std::size_t kRaw = 40u * 10u * 512u;
  if (data.size() == kRaw) {
    devices::DiskGeometry g{40, 1, 10, 512, 1, 78};
    return devices::flux_from_raw_sectors(data, g);
  }
  throw devices::DiskFormatError("Not an Einstein disk image: " + std::to_string(data.size()) +
                                 " bytes (an extended DSK is expected)");
}

std::vector<std::uint8_t> dsk_from_flux(const devices::FluxDisk& disk) { return devices::edsk_from_flux(disk); }

} // namespace vitrine::cores::einstein
