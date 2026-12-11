// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mtx/sdx.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace vitrine::cores::mtx {

Sdx::Sdx(std::int64_t cpu_hz) {
  fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
  fdc_.configure_timing(cpu_hz);
  for (auto& d : drives_) {
    d.configure_timing(cpu_hz);
  }
  fdc_.reset();
}

void Sdx::catch_up(std::int64_t cycle) {
  auto delta = cycle - last_;
  last_ = cycle;
  while (delta > 0) {
    const int step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
    fdc_.clock(step);
    delta -= step;
  }
}

void Sdx::reset(std::int64_t cycle) {
  catch_up(cycle);
  fdc_.reset();
  control_ = 0;
  for (auto& d : drives_) {
    d.motor_on = false;
  }
}

bool Sdx::read(int port, std::int64_t cycle, std::uint8_t& value) {
  if (port < 0x10 || port > 0x14) {
    return false;
  }
  catch_up(cycle);
  switch (port) {
  case 0x10: value = fdc_.read_status(); break;
  case 0x11: value = fdc_.read_track(); break;
  case 0x12: value = fdc_.read_sector(); break;
  case 0x13: value = fdc_.read_data(); break;
  default: {
    // the links: head-load solenoid fitted (0), double-sided (0), 80-track (0), one drive or two
    std::uint8_t v = drive_count_ == 1 ? 0x08 : 0x00;
    const auto& d = drives_[static_cast<std::size_t>(control_ & 1)];
    if (d.disk != nullptr) {
      v |= 0x20;
    }
    if (fdc_.int_request()) {
      v |= 0x40;
    }
    if (fdc_.data_request()) {
      v |= 0x80;
    }
    value = v;
    break;
  }
  }
  return true;
}

bool Sdx::write(int port, std::uint8_t value, std::int64_t cycle) {
  if (port < 0x10 || port > 0x14) {
    return false;
  }
  catch_up(cycle);
  switch (port) {
  case 0x10: fdc_.write_command(value); break;
  case 0x11: fdc_.write_track(value); break;
  case 0x12: fdc_.write_sector(value); break;
  case 0x13: fdc_.write_data(value); break;
  default: {
    control_ = value;
    const int d = value & 1;
    // (selecting a drive starts its motor: the motor bits are left to the drive, as MEMU does)
    fdc_.set_system(d, (value >> 1) & 1, (value & 0x10) != 0);
    drives_[static_cast<std::size_t>(d ^ 1)].motor_on = false;
    break;
  }
  }
  return true;
}

void Sdx::sync_state(emu::StateArchive& ar) {
  ar.section("sdx", 1, [&] {
    ar.sync("control", control_);
    ar.sync("last", last_);
    fdc_.sync_state(ar);
    drives_[0].sync_state(ar);
    drives_[1].sync_state(ar);
  });
}

devices::FluxDisk load_mtx_disk(std::span<const std::uint8_t> data, std::string_view name) {
  if (devices::is_cpc_dsk(data)) {
    return devices::flux_from_cpc_dsk(data);
  }
  constexpr std::size_t kTrack = 16 * 256;
  devices::DiskGeometry g{80, 2, 16, 256, 1, 54};
  switch (data.size()) {
  case 160 * kTrack: break;                    // type 07: 80 x 2 (640K)
  case 80 * kTrack: g.cylinders = 40; break;   // type 03: 40 x 2 (320K)
  case 40 * kTrack: g = {40, 1, 16, 256, 1, 54}; break;
  default: {
    std::string ext;
    if (const auto dot = name.find_last_of('.'); dot != std::string_view::npos) {
      for (const char c : name.substr(dot + 1)) {
        ext += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      }
    }
    throw devices::DiskFormatError("Not an MTX disk image: " + std::to_string(data.size()) +
                                   " bytes (a .mfloppy is 640K or 320K)" + (ext.empty() ? "" : ", ." + ext));
  }
  }
  return devices::flux_from_raw_sectors(data, g);
}

std::vector<std::uint8_t> mfloppy_from_flux(const devices::FluxDisk& disk) { return devices::trd_from_flux(disk); }

} // namespace vitrine::cores::mtx
