// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese, Olivier Galibert
// Derived from: MAME src/devices/bus/nec_fdd/pc80s31k.cpp (memory map and crossed PPIs)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/drives/pc80s31/pc80s31.h"

#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::devices {
namespace {
constexpr int kRam = 0x4000;
constexpr int kEnd = 0x8000;
enum Port { kVector = 0xF0, kMode = 0xF4, kMotor = 0xF8, kStatus = 0xFA, kData, kPpi };
constexpr int kMedia = 0x1B;
constexpr int kDirectory = 0x20;
constexpr int kDensity = 6;
constexpr int kDoubleDensity = 0x10;
constexpr int kHighDensity = 0x20;

std::size_t boot_offset(std::span<const std::uint8_t> image) {
  std::size_t offset = 0;
  for (int byte = 0; byte < 4; ++byte) {
    offset |= static_cast<std::size_t>(image[kDirectory + byte]) << (8 * byte);
  }
  return offset;
}

// The MR N88 BASIC disk starts with 26 FM sectors of 128 bytes.
// Use the common D88 parser for the sector records and change only
// the encoding of this face when moving to or from the drive.
FluxDisk::Track convert_boot(const FluxDisk& disk, bool to_fm) {
  WeakBitRng rng;
  const auto track = disk.track(0, 0);
  const auto decoded = to_fm ? mfm_format::decode_sectors(*track, rng) : fm_format::decode_sectors(*track, rng);
  std::vector<TrackSector> sectors;
  for (const auto& source : decoded) {
    auto& target = sectors.emplace_back();
    target.c = source.c;
    target.h = source.h;
    target.r = source.r;
    target.n = source.n;
    target.data = source.data;
    target.no_data = !source.has_data;
    target.id_crc_error = !source.id_crc_ok;
    target.data_crc_error = !source.data_crc_ok;
    target.deleted = source.deleted;
  }
  return to_fm ? fm_format::build_standard_track(sectors) : mfm_format::build_standard_track(sectors);
}
} // namespace

Pc80s31::Disk Pc80s31::decode(std::vector<std::uint8_t> image) const {
  Disk disk;
  if (high_density_ && image.size() >= 0x2B0 && image[kMedia] == kHighDensity) {
    disk.high_density_ = true;
    image[kMedia] = kDoubleDensity; // same track directory as 2DD
    const auto offset = boot_offset(image);
    disk.fm_boot_ = offset != 0 && offset < image.size() - kDensity && image[offset + kDensity] == 64;
  }
  static_cast<FluxDisk&>(disk) = flux_from_d88(image);
  if (disk.fm_boot_ && disk.track(0, 0)) {
    disk.set_track(0, 0, convert_boot(disk, true));
  }
  return disk;
}

std::vector<std::uint8_t> Pc80s31::encode(const Disk& disk) {
  if (!disk.high_density_) {
    return d88_from_flux(disk);
  }
  FluxDisk copy = disk;
  if (disk.fm_boot_ && disk.track(0, 0)) {
    copy.set_track(0, 0, convert_boot(disk, false));
  }
  auto image = d88_from_flux(copy);
  image[kMedia] = kHighDensity;
  const auto offset = boot_offset(image);
  if (disk.fm_boot_ && offset != 0) {
    const int count = image[offset + 4] | (image[offset + 5] << 8);
    auto sector = offset;
    for (int i = 0; i < count; ++i) {
      image[sector + kDensity] = 64;
      sector += 16 + image[sector + 14] + (image[sector + 15] << 8);
    }
  }
  return image;
}

void Pc80s31::drive_mode(std::uint8_t value) {
  mode_ = value;
  for (int drive = 0; drive < 2; ++drive) {
    auto profile = drives_[drive].profile();
    profile.rpm = (value & (1 << drive)) != 0 ? 360 : 300;
    drives_[drive].set_profile(profile);
  }
  fdc_.fixed_high_rate = (value & 32) != 0; // K drive_mode_w
}

Pc80s31::Pc80s31() {
  fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
  fdc_.ready_change_irq = false;
  fdc_.two_side_high = true;
  fdc_.configure_timing(4'000'000);
}

void Pc80s31::install(std::span<const std::uint8_t> data) {
  if (data.size() != 2048 && data.size() != rom_.size()) {
    throw std::runtime_error("The NEC disk unit needs a 2 or 8 KiB ROM.");
  }
  rom_.fill(0xFF);
  std::copy(data.begin(), data.end(), rom_.begin());
  high_density_ = data.size() == rom_.size();
  installed_ = true;
  reset();
}

void Pc80s31::reset() {
  cpu_.ResetLine();
  vector_ = 0;
  elapsed_ = 0;
  ram_.fill(0);
  host_ = Cable{&disk_};
  disk_ = Cable{&host_};
  host_ppi_.reset();
  disk_ppi_.reset();
  fdc_.reset();
  drive_mode(0);
  for (auto& drive : drives_) {
    drive.motor_on = false;
  }
}

void Pc80s31::Cable::ppi_port_c_output(int value, bool, bool upper) {
  if (upper) {
    handshake_ = value >> 4; // ATN, DAC, RFD and DAV
  }
}

std::uint8_t Pc80s31::read(int port) { return installed_ ? static_cast<std::uint8_t>(host_ppi_.read(port & 3)) : 0xFF; }

void Pc80s31::write(int port, std::uint8_t value) { host_ppi_.write(port & 3, value); }

void Pc80s31::clock() {
  if (!installed_) {
    return;
  }
  if (++elapsed_ == 8) {
    fdc_.clock(elapsed_);
    elapsed_ = 0;
  }
  // The disk BIOS at 02FE waits in EI/HALT for each non-DMA byte.
  // RQM and EXM together indicate a byte request, in either direction.
  cpu_.FlagI = fdc_.int_pending() || (fdc_.active() && (fdc_.read_status() & 0xA0) == 0xA0);
  cpu_.ExecuteOne();
}

std::uint8_t Pc80s31::Link::FetchDB() {
  // The ROM at 02FE expects a NOP on IM 0 acknowledge. Vitrine's
  // INTERRUPT_0 ends with RD_INC at PC, so compensate for that increment
  // to resume at the IN instruction immediately after HALT.
  using Cpu = Z80<Link>;
  auto& cpu = unit_->cpu_;
  if (unit_->vector_ == 0 && cpu.InterruptMode() == 0) {
    const auto pc = cpu.reg16(Cpu::PCl, Cpu::PCh);
    cpu.set_reg16(Cpu::PCl, Cpu::PCh, static_cast<std::uint16_t>(pc - 1));
  }
  return unit_->vector_;
}

std::uint8_t Pc80s31::Link::ReadMemory(std::uint16_t address) {
  if (address < unit_->rom_.size()) {
    return unit_->rom_[address];
  }
  return address >= kRam && address < kEnd ? unit_->ram_[address - kRam] : 0xFF;
}

void Pc80s31::Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address >= kRam && address < kEnd) {
    unit_->ram_[address - kRam] = value;
  }
}

std::uint8_t Pc80s31::Link::ReadHardware(std::uint16_t port) {
  port &= 255;
  switch (port) {
  case kMotor:
    unit_->fdc_.terminal_count();
    return 0xFF;
  case kStatus:
    return unit_->fdc_.read_status();
  case kData:
    return unit_->fdc_.read_data();
  default:
    return port >= kPpi ? static_cast<std::uint8_t>(unit_->disk_ppi_.read(port & 3)) : 0xFF;
  }
}

void Pc80s31::Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  port &= 255;
  switch (port) {
  case kMode:
    if (unit_->high_density_) {
      unit_->drive_mode(value);
    }
    break;
  case kVector:
    unit_->vector_ = value;
    break;
  case kMotor:
    unit_->drives_[0].motor_on = (value & 1) != 0;
    unit_->drives_[1].motor_on = (value & 2) != 0;
    break;
  case kData:
    unit_->fdc_.write_data(value);
    break;
  default:
    if (port >= kPpi) {
      unit_->disk_ppi_.write(port & 3, value);
    }
  }
}

void Pc80s31::sync_state(emu::StateArchive& archive) {
  archive.section("pc80s31", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("mode", mode_);
    if (archive.is_reading()) {
      drive_mode(mode_);
    }
    archive.sync("vector", vector_);
    archive.sync("elapsed", elapsed_);
    for (auto* end : {&host_, &disk_}) {
      archive.sync("a", end->data_a_);
      archive.sync("b", end->data_b_);
      archive.sync("c", end->handshake_);
    }
    host_ppi_.sync_state(archive);
    disk_ppi_.sync_state(archive);
    cpu_.sync_state(archive);
    fdc_.sync_state(archive);
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
  });
}
} // namespace vitrine::devices
