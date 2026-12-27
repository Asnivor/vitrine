// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mtx/sdx.h"

#include "devices/storage/floppy/controllers/wd1772/wd1793_states.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace vitrine::cores::mtx {

Sdx::Sdx(std::int64_t cpu_hz, Wiring wiring) : wiring_(wiring) {
  fdc_.set_1793(true);
  fdc_.set_type1_commit_us(32);
  fdc_.set_external_motor(true);
  fdc_.drives = {&drives_[0], &drives_[1]};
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
    const int step = static_cast<int>(std::min<std::int64_t>(delta, dma && fdc_.busy() ? 16 : 100'000));
    fdc_.clock(step);
    delta -= step;
    if (dma) {
      service_dma();
    }
  }
}

void Sdx::service_dma() {
  if (!fdc_.drq() || dma_read_ == nullptr) {
    return;
  }
  if ((control_ & 0x40) != 0) {
    fdc_.write(3, dma_read_(dma_context_, dma_));
  } else {
    dma_write_(dma_context_, dma_, fdc_.read(3));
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
    value = fdc_.read(0);
    break;
  case 0x11:
    value = fdc_.read(1);
    break;
  case 0x12:
    value = fdc_.read(2);
    break;
  case 0x13:
    value = fdc_.read(3);
    break;
  default: {
    // the links: head-load solenoid fitted (0), double-sided (0), 80-track (0), one drive or two
    std::uint8_t v = drive_count_ == 1 ? 0x08 : 0x00;
    const auto& d = drives_[static_cast<std::size_t>(control_ & 1)];
    if (d.disk != nullptr) {
      v |= 0x20;
    }
    if (fdc_.intrq()) {
      v |= 0x40;
    }
    if (fdc_.drq()) {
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
    fdc_.write(0, value);
    break;
  case 0x11:
    fdc_.write(1, value);
    break;
  case 0x12:
    fdc_.write(2, value);
    break;
  case 0x13:
    fdc_.write(3, value);
    break;
  default: {
    control_ = value;
    const int d = value & 1;
    // (selecting a drive starts its motor: the motor bits are left to the drive, as MEMU does)
    fdc_.select(d, (value >> 1) & 1, (value & 0x10) != 0);
    drives_[static_cast<std::size_t>(d)].motor_on = true;
    drives_[static_cast<std::size_t>(d ^ 1)].motor_on = false;
    break;
  }
  }
  return true;
}

bool Sdx::read_fdcx1(int port, std::uint8_t& value) {
  switch (port & 7) {
  case 0:
    value = fdc_.read(0);
    break;
  case 1:
    value = fdc_.read(1);
    break;
  case 2:
    value = fdc_.read(2);
    break;
  case 3:
    value = fdc_.read(3);
    break;
  case 4: {
    // the selected drive's switches: double-sided (Memotech's drives all were), 96 TPI for an 80-track disk (or,
    // empty, the 40-track drives the FDX came with); step rate 6 ms (switches 7 and 8 OFF/ON)
    const auto& d = drives_[static_cast<std::size_t>(control_ & 1)];
    std::uint8_t v = 0x08 | 0x01;
    if (d.disk != nullptr && d.disk->cylinders() > 45) {
      v |= 0x04;
    }
    if (fdc_.intrq()) {
      v |= 0x10;
    }
    if (fdc_.drq()) {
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
    fdc_.write(0, value);
    break;
  case 1:
    fdc_.write(1, value);
    break;
  case 2:
    fdc_.write(2, value);
    break;
  case 3:
    fdc_.write(3, value);
    break;
  case 4: {
    control_ = value;
    const int d = value & 3;
    if ((value & 0x04) != 0 && d < 2) {
      fdc_.select(d, value >> 7, (value & 0x08) != 0);
      drives_[static_cast<std::size_t>(d)].motor_on = true;
      drives_[static_cast<std::size_t>(d ^ 1)].motor_on = false;
    } else {
      fdc_.select(-1, value >> 7, (value & 0x08) != 0);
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
  ar.section("sdx", 2, [&] {
    ar.sync("control", control_);
    if (wiring_ == Wiring::Fdcx1) {
      ar.sync("dma", dma_);
    }
    ar.sync("last", last_);
    const bool current = ar.section_version() >= 2;
    devices::sync_1793_state(fdc_, ar, current);
    if (!current) { // (either wiring's latch: the drive, side and density)
      if (wiring_ == Wiring::Fdcx1) {
        fdc_.select((control_ & 0x04) != 0 && (control_ & 3) < 2 ? control_ & 3 : -1, control_ >> 7,
                    (control_ & 0x08) != 0);
      } else {
        fdc_.select(control_ & 1, (control_ >> 1) & 1, (control_ & 0x10) != 0);
      }
    }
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
