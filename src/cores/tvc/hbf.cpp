// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/tvc/hbf.cpp and hbf.h (the HBF floppy interface's memory map,
//               ROM banking and WD1793 control) and src/lib/formats/tvc_dsk.cpp (the 5.25 inch
//               MFM disk layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/tvc/hbf.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::tvc {

namespace {

constexpr int kCylinders = 80;
constexpr int kSectors = 9;
constexpr int kSectorSize = 512;
constexpr int kGap3 = 22; // MAME's tvc_dsk.cpp (unverified gap sizes)

devices::DiskGeometry geometry(int sides) {
  return devices::DiskGeometry{kCylinders, sides, kSectors, kSectorSize, 1, kGap3};
}

std::vector<std::uint8_t> raw_from_disk(const devices::FluxDisk& disk) {
  const int sides = std::max(disk.sides(), 1);
  std::vector<std::uint8_t> out(
      static_cast<std::size_t>(kCylinders) * static_cast<std::size_t>(sides) * kSectors * kSectorSize, 0);
  devices::WeakBitRng rng;
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int side = 0; side < sides; ++side) {
      const auto track = disk.track(cylinder, side);
      if (!track) {
        continue;
      }
      const auto base =
          (static_cast<std::size_t>(cylinder) * static_cast<std::size_t>(sides) + static_cast<std::size_t>(side)) *
          kSectors * kSectorSize;
      for (const auto& sector : devices::mfm_format::decode_sectors(*track, rng)) {
        if (sector.r >= 1 && sector.r <= kSectors && sector.has_data) {
          const auto at = base + static_cast<std::size_t>(sector.r - 1) * kSectorSize;
          std::copy_n(sector.data.begin(), std::min<std::size_t>(kSectorSize, sector.data.size()),
                      out.begin() + static_cast<std::ptrdiff_t>(at));
        }
      }
    }
  }
  return out;
}

} // namespace

Hbf::Hbf(std::int64_t cpu_hz) {
  drives[0].set_profile(devices::FloppyDriveProfile::kFloppy525);
  drives[1].set_profile(devices::FloppyDriveProfile::kFloppy525);
  fdc.drives = {&drives[0], &drives[1], nullptr, nullptr};
  fdc.paced_reads = true;
  fdc.configure_timing(cpu_hz);
  host_.hbf = this;
  fdc.host = &host_;
  fdc.reset();
}

void Hbf::Host::on_fdc_interrupt(bool on) { hbf->intrq_ = on; }

void Hbf::set_rom(std::vector<std::uint8_t> rom) {
  rom_.assign(0x4000, 0xFF);
  std::copy_n(rom.begin(), std::min<std::size_t>(rom.size(), rom_.size()), rom_.begin());
}

void Hbf::catch_up(std::int64_t cycle) {
  std::int64_t delta = cycle - last_;
  last_ = cycle;
  while (delta > 0) {
    const auto step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
    fdc.clock(step);
    delta -= step;
  }
}

void Hbf::reset(std::int64_t cycle) {
  catch_up(cycle);
  fdc.reset();
  rom_bank_ = 0;
  ram_.fill(0);
  selected_drive_ = -1;
  dden_ = true;
  side_ = 0;
  intrq_ = false;
  for (auto& d : drives) {
    d.motor_on = false;
  }
}

std::uint8_t Hbf::read(std::uint16_t offset) const {
  if (offset >= 0x1000) {
    return ram_[offset & 0x0FFF];
  }
  return rom_[((rom_bank_ & 0x03) << 12) + (offset & 0x0FFF)];
}

void Hbf::write(std::uint16_t offset, std::uint8_t value) {
  if (offset >= 0x1000) {
    ram_[offset & 0x0FFF] = value;
  }
}

std::uint8_t Hbf::io_read(std::uint16_t port) {
  switch ((port >> 2) & 0x03) {
  case 0x00:
    switch (port & 3) {
    case 0:
      return fdc.read_status();
    case 1:
      return fdc.read_track();
    case 2:
      return fdc.read_sector();
    default:
      return fdc.read_data();
    }
  case 0x01:
    return static_cast<std::uint8_t>((fdc.data_request() ? 0x80 : 0x00) | (fdc.int_request() ? 0x01 : 0x00));
  default:
    return 0x00;
  }
}

void Hbf::io_write(std::uint16_t port, std::uint8_t value, std::int64_t cycle) {
  catch_up(cycle);
  switch ((port >> 2) & 0x03) {
  case 0x00:
    switch (port & 3) {
    case 0:
      fdc.write_command(value);
      break;
    case 1:
      fdc.write_track(value);
      break;
    case 2:
      fdc.write_sector(value);
      break;
    default:
      fdc.write_data(value);
      break;
    }
    break;
  case 0x01: {
    // bits 0-3 drive select, bit 5 DDEN, bit 6 motor, bit 7 side select (MAME's hbf.cpp)
    selected_drive_ = -1;
    if ((value & 0x01) != 0) {
      selected_drive_ = 0;
    }
    if ((value & 0x02) != 0) {
      selected_drive_ = 1;
    }
    dden_ = (value & 0x20) != 0;
    side_ = (value & 0x80) != 0 ? 1 : 0;
    fdc.set_system(selected_drive_ < 0 ? 0 : selected_drive_, side_, dden_);
    for (int i = 0; i < 2; ++i) {
      drives[static_cast<std::size_t>(i)].motor_on = selected_drive_ == i && (value & 0x40) != 0;
    }
    break;
  }
  case 0x02:
    rom_bank_ = static_cast<std::uint8_t>((value >> 4) & 0x03);
    break;
  default:
    break;
  }
}

std::shared_ptr<devices::FluxDisk> Hbf::load_disk(std::span<const std::uint8_t> image, const std::string& name) {
  (void)name;
  if (devices::is_flux_image(image)) {
    return std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
  }
  const std::size_t single = static_cast<std::size_t>(kCylinders) * kSectors * kSectorSize;
  int sides = 0;
  if (image.size() == single) {
    sides = 1;
  } else if (image.size() == single * 2) {
    sides = 2;
  } else {
    throw std::runtime_error("not a TVC HBF disk image: " + std::to_string(image.size()) + " bytes");
  }
  const auto g = geometry(sides);
  devices::FluxDisk disk = devices::flux_from_raw_sectors(image, g);
  disk.declare_geometry(g.cylinders, g.heads);
  return std::make_shared<devices::FluxDisk>(std::move(disk));
}

std::optional<std::vector<std::uint8_t>> Hbf::write_disk(const devices::FluxDisk& disk) {
  if (disk.cylinders() <= 0) {
    return std::nullopt;
  }
  return raw_from_disk(disk);
}

void Hbf::sync_state(emu::StateArchive& ar) {
  ar.section("hbf", 1, [&] {
    ar.sync("rom_bank", rom_bank_);
    ar.sync("selected_drive", selected_drive_);
    ar.sync("dden", dden_);
    ar.sync("side", side_);
    ar.sync("intrq", intrq_);
    ar.section("ram", 1, [&] { ar.sync_array("bytes", std::span(ram_)); });
    fdc.sync_state(ar);
    for (auto& d : drives) {
      d.sync_state(ar);
    }
  });
}

} // namespace vitrine::cores::tvc
