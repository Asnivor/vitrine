// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mtx/sdx.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace vitrine::cores::mtx {

Sdx::Sdx(std::int64_t cpu_hz, Wiring wiring) : wiring_(wiring) {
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
  // (the FDCX1's DMA takes each byte as the 1791 offers it: in steps of 16 cycles while it may, a byte's time
  // being 128 at double density)
  const bool dma = wiring_ == Wiring::Fdcx1 && (control_ & 0x20) != 0;
  while (delta > 0) {
    const int step = static_cast<int>(std::min<std::int64_t>(delta, dma && fdc_.active() ? 16 : 100'000));
    fdc_.clock(step);
    delta -= step;
    if (dma) {
      service_dma();
    }
  }
}

void Sdx::service_dma() {
  if (!fdc_.data_request() || dma_read_ == nullptr) {
    return;
  }
  if ((control_ & 0x40) != 0) {
    fdc_.write_data(dma_read_(dma_context_, dma_));
  } else {
    dma_write_(dma_context_, dma_, fdc_.read_data());
  }
  ++dma_;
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
  if (wiring_ == Wiring::Fdcx1) {
    if (port < 0x40 || port > 0x47) {
      return false;
    }
    catch_up(cycle);
    return read_fdcx1(port, value);
  }
  if (port < 0x10 || port > 0x14) {
    return false;
  }
  catch_up(cycle);
  switch (port) {
  case 0x10:
    value = fdc_.read_status();
    break;
  case 0x11:
    value = fdc_.read_track();
    break;
  case 0x12:
    value = fdc_.read_sector();
    break;
  case 0x13:
    value = fdc_.read_data();
    break;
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
  if (wiring_ == Wiring::Fdcx1) {
    if (port < 0x40 || port > 0x47) {
      return false;
    }
    catch_up(cycle);
    return write_fdcx1(port, value);
  }
  if (port < 0x10 || port > 0x14) {
    return false;
  }
  catch_up(cycle);
  switch (port) {
  case 0x10:
    fdc_.write_command(value);
    break;
  case 0x11:
    fdc_.write_track(value);
    break;
  case 0x12:
    fdc_.write_sector(value);
    break;
  case 0x13:
    fdc_.write_data(value);
    break;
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

bool Sdx::read_fdcx1(int port, std::uint8_t& value) {
  switch (port & 7) {
  case 0:
    value = fdc_.read_status();
    break;
  case 1:
    value = fdc_.read_track();
    break;
  case 2:
    value = fdc_.read_sector();
    break;
  case 3:
    value = fdc_.read_data();
    break;
  case 4: {
    // the selected drive's switches: double-sided (Memotech's drives all were), 96 TPI for an 80-track disk (or,
    // empty, the 40-track drives the FDX came with); step rate 6 ms (switches 7 and 8 OFF/ON)
    const auto& d = drives_[static_cast<std::size_t>(control_ & 1)];
    std::uint8_t v = 0x08 | 0x01;
    if (d.disk != nullptr && d.disk->cylinders() > 45) {
      v |= 0x04;
    }
    if (fdc_.int_request()) {
      v |= 0x10;
    }
    if (fdc_.data_request()) {
      v |= 0x20;
    }
    if ((control_ & 0x04) != 0 && (control_ & 3) < drive_count_ && d.disk != nullptr) {
      // READY on the 5.25" chain (nothing on the 8"). Bit 7, not the manual's 6: the PROM's ready check
      // (FDX01-V03, run at &FE3A) reads bit 7 for a configuration with bit 4 clear (5.25") and bit 6 for an 8" one.
      v |= 0x80;
    }
    value = v;
    break;
  }
  default:
    value = 0xFF;
    break; // (write-only)
  }
  return true;
}

bool Sdx::write_fdcx1(int port, std::uint8_t value) {
  switch (port & 7) {
  case 0:
    fdc_.write_command(value);
    break;
  case 1:
    fdc_.write_track(value);
    break;
  case 2:
    fdc_.write_sector(value);
    break;
  case 3:
    fdc_.write_data(value);
    break;
  case 4: {
    control_ = value;
    const int d = value & 3;
    if ((value & 0x04) != 0 && d < 2) {
      fdc_.set_system(d, value >> 7, (value & 0x08) != 0);
      drives_[static_cast<std::size_t>(d ^ 1)].motor_on = false;
    } else {
      fdc_.set_system(-1, value >> 7, (value & 0x08) != 0);
      for (auto& dr : drives_) {
        dr.motor_on = false;
      }
    }
    break;
  }
  case 5:
    break; // DRIVE SELECT CHANGE: retriggers the head-load and motor monostables (the drives keep running)
  case 6:
    dma_ = static_cast<std::uint16_t>((dma_ & 0xFF00) | value);
    break;
  case 7:
    dma_ = static_cast<std::uint16_t>((dma_ & 0x00FF) | (value << 8));
    break;
  default:
    break;
  }
  return true;
}

void Sdx::sync_state(emu::StateArchive& ar) {
  ar.section("sdx", 1, [&] {
    ar.sync("control", control_);
    if (wiring_ == Wiring::Fdcx1) {
      ar.sync("dma", dma_);
    }
    ar.sync("last", last_);
    fdc_.sync_state(ar);
    drives_[0].sync_state(ar);
    drives_[1].sync_state(ar);
  });
}

devices::FluxDisk load_mtx_disk(std::span<const std::uint8_t> data, std::string_view name) {
  if (devices::is_flux_image(data)) {
    return devices::load_disk_image(data);
  }
  if (devices::is_cpc_dsk(data)) {
    return devices::flux_from_cpc_dsk(data);
  }
  constexpr std::size_t kTrack = 16 * 256;
  devices::DiskGeometry g{80, 2, 16, 256, 1, 54};
  switch (data.size()) {
  case 160 * kTrack:
    break; // type 07: 80 x 2 (640K)
  case 80 * kTrack:
    g.cylinders = 40;
    break; // type 03: 40 x 2 (320K)
  case 40 * kTrack:
    g = {40, 1, 16, 256, 1, 54};
    break;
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
