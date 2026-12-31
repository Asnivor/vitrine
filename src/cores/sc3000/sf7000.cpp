// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/sega8/sf7000.cpp (the SF-7000's RAM, IPL switch, 8255 and uPD765A wiring) and
// src/lib/formats/sf7000_dsk.cpp (the 16 x 256-byte .sf7 layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/sc3000/sf7000.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::sc3000 {

Sf7000::Sf7000(std::span<const std::uint8_t> ipl, std::int64_t cpu_hz)
    : rom_(ipl.begin(), ipl.end()), ram_(0x10000, 0), ppi_(*this),
      drive_(devices::FloppyDriveProfile::kEme150) {
  if (rom_.size() != 0x2000) {
    throw std::runtime_error("The SF-7000 needs its 8K IPL ROM (sc3000.sf7000): see the firmware manager.");
  }
  drive_.configure_timing(cpu_hz);
  fdc_.drives = {&drive_, nullptr, nullptr, nullptr};
  fdc_.configure_timing(cpu_hz);
  fdc_.reset();
}

void Sf7000::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  reset(0);
}

void Sf7000::reset(std::int64_t cycle) {
  ppi_.reset();
  fdc_.reset();
  printer_.strobe(false);
  romsel_ = true;
  motor_ = false;
  tc_ = false;
  fdc_reset_ = false;
  drive_.motor_on = false;
  drive_.seek_to(0);
  last_cycle_ = cycle;
}

std::uint8_t Sf7000::read_cpu(std::uint16_t address) const {
  if (romsel_ && address < 0x4000) {
    return rom_[static_cast<std::size_t>(address) & (rom_.size() - 1)];
  }
  return ram_[address];
}

void Sf7000::write_cpu(std::uint16_t address, std::uint8_t value) { ram_[address] = value; }

void Sf7000::catch_up(std::int64_t cycle) {
  if (cycle > last_cycle_) {
    const auto delta = cycle - last_cycle_;
    last_cycle_ = cycle;
    std::int64_t left = delta;
    while (left > 0) {
      const int step = static_cast<int>(std::min<std::int64_t>(left, 100'000));
      fdc_.clock(step);
      left -= step;
    }
  } else {
    last_cycle_ = cycle;
  }
}

std::uint8_t Sf7000::read_io(std::uint8_t port) {
  if ((port & 0x10) != 0) {
    return 0xFF;
  }
  switch ((port >> 2) & 3) {
  case 0:
    return (port & 1) != 0 ? fdc_.read_data() : fdc_.read_status();
  case 1:
    return static_cast<std::uint8_t>(ppi_.read(port & 3));
  case 2:
    // The 8251's status (TxRDY and TxEMPTY) or a floating data byte.
    return (port & 1) != 0 ? 0x00 : 0x05;
  default:
    return 0xFF;
  }
}

void Sf7000::write_io(std::uint8_t port, std::uint8_t value) {
  if ((port & 0x10) != 0) {
    return;
  }
  switch ((port >> 2) & 3) {
  case 0:
    if ((port & 1) != 0) {
      fdc_.write_data(value);
    }
    break;
  case 1:
    ppi_.write(port & 3, value);
    if ((port & 3) == 3) {
      ppi_port_c_output(ppi_.port_c_latch(), !ppi_.dir_cl_input(), !ppi_.dir_cu_input());
    }
    break;
  case 2: // the 8251: no serial port is wired
  default:
    break;
  }
}

int Sf7000::ppi_port_a_input() {
  int data = 0;
  if (fdc_.int_pending()) {
    data |= 0x01;
  }
  // bit 1: printer busy, which ours never is
  if (drive_.index()) {
    data |= 0x04;
  }
  return data;
}

void Sf7000::ppi_port_b_output(int value) { printer_.data(static_cast<std::uint8_t>(value)); }

void Sf7000::ppi_port_c_output(int latch, bool, bool) {
  // PC1: /MOTOR ON (low runs the drive); PC2: TC; PC3: FDC reset; PC6: /ROM SEL (low selects the IPL ROM);
  // PC7: the printer's /STROBE.
  printer_.strobe((latch & 0x80) == 0);
  motor_ = (latch & 0x02) == 0;
  drive_.motor_on = motor_;
  const bool tc = (latch & 0x04) != 0;
  if (tc && !tc_) {
    fdc_.terminal_count();
  }
  tc_ = tc;
  const bool fdc_reset = (latch & 0x08) != 0;
  if (fdc_reset && !fdc_reset_) {
    fdc_.reset();
  }
  fdc_reset_ = fdc_reset;
  romsel_ = (latch & 0x40) == 0;
}

void Sf7000::sync_state(emu::StateArchive& ar) {
  ar.section("sf7000", 2, [&] {
    ar.section("machine", 1, [&] {
      ar.sync("romsel", romsel_);
      ar.sync("motor", motor_);
      ar.sync("tc", tc_);
      ar.sync("fdc_reset", fdc_reset_);
      ar.sync("last_cycle", last_cycle_);
      ar.sync_vector("ram", ram_);
    });
    ppi_.sync_state(ar);
    ar.section("fdc", 1, [&] {
      fdc_.sync_state(ar);
      drive_.sync_state(ar);
    });
    if (ar.section_version() >= 2) {
      printer_.sync_state(ar);
    }
  });
}

devices::FluxDisk load_sf7(std::span<const std::uint8_t> image) {
  if (devices::is_flux_image(image)) {
    return devices::load_disk_image(image);
  }
  if (image.size() != Sf7000::kImageSize) {
    throw devices::DiskFormatError("an SF-7000 disk is a 163,840-byte .sf7 image (40 tracks, 16 sectors of 256)");
  }
  return devices::flux_from_raw_sectors(image, devices::DiskGeometry{40, 1, 16, 256, 1, 42});
}

std::vector<std::uint8_t> sf7_from_flux(const devices::FluxDisk& disk) {
  std::vector<std::uint8_t> out(Sf7000::kImageSize, 0);
  devices::WeakBitRng rng;
  for (int cylinder = 0; cylinder < Sf7000::kCylinders; ++cylinder) {
    const auto track = disk.track(cylinder, 0);
    if (!track) {
      continue;
    }
    for (const auto& sector : devices::mfm_format::decode_sectors(*track, rng)) {
      if (sector.r >= 1 && sector.r <= Sf7000::kSectors && sector.has_data) {
        const auto at = static_cast<std::size_t>(cylinder * Sf7000::kSectors + (sector.r - 1)) * Sf7000::kSectorSize;
        std::copy_n(sector.data.begin(), std::min<std::size_t>(Sf7000::kSectorSize, sector.data.size()),
                    out.begin() + static_cast<std::ptrdiff_t>(at));
      }
    }
  }
  return out;
}

} // namespace vitrine::cores::sc3000
