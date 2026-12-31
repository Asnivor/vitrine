// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/m5/brno.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::m5 {
namespace {

constexpr std::size_t kMemorySize = 0x100000;
// The board's own disks for CP/M: 80 tracks, two sides, five sectors of 1024 bytes.
constexpr devices::DiskGeometry kCpmDisk{80, 2, 5, 1024, 1, 50};

} // namespace

BrnoBoard::BrnoBoard(std::int64_t clock_hz)
    : memory_(kMemorySize, 0), disks_(kCpmDisk, {"edsk", "dsk", "img"}, clock_hz) {
  disks_.controller().ready_tied = true; // the ROM reads drive A without having selected it
  disks_.attach(bay_);
}

void BrnoBoard::power_on() {
  std::ranges::fill(memory_, std::uint8_t{0});
  serial_.reset();
  ppi_.reset();
}

void BrnoBoard::reset(std::int64_t now) {
  pages_.fill(0);
  memory_only_ = false;
  memory_closed_ = false;
  rom_ = Rom::Board;
  drive_ = 0;
  side_ = 0;
  motor_ = false;
  serial_.reset();
  ppi_.reset();
  disks_.reset(now);
}

std::uint8_t BrnoBoard::read(std::uint8_t port, std::int64_t now) {
  // MAME's m5.cpp maps &60-&61 and &70-&73 but does not give this 8255's Centronics line mapping.
  if (port >= 0x60 && port <= 0x61) {
    serial_.run_to(now);
    return port == 0x60 ? serial_.read_data() : serial_.status();
  }
  if (port >= 0x70 && port <= 0x73) {
    return static_cast<std::uint8_t>(ppi_.read(port & 3));
  }
  if (port < 0x78 || port > 0x7B) {
    return 0xFF;
  }
  disks_.catch_up(now);
  auto& controller = disks_.controller();
  switch (port & 3) {
  case 0:
    return controller.read_status();
  case 1:
    return controller.read_track();
  case 2:
    return controller.read_sector();
  default:
    return controller.read_data();
  }
}

bool BrnoBoard::write(std::uint16_t port, std::uint8_t value, std::int64_t now) {
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  if (low >= 0x60 && low <= 0x61) {
    serial_.run_to(now);
    if (low == 0x60) {
      serial_.write_data(value);
    } else {
      serial_.write_control(value);
    }
    return false;
  }
  if (low >= 0x70 && low <= 0x73) {
    ppi_.write(low & 3, value);
    return false;
  }
  switch (low & 0xFC) {
  case 0x64: // the page for the 4K that address lines 12 to 15 name, inverted
    pages_[port >> 12] = static_cast<std::uint8_t>(~value);
    return true;
  case 0x68: // the ROM in the cartridge's place, and whether the board's memory answers beside it
    rom_ = (value & 0x80) != 0 ? Rom::BasicI : Rom::Board;
    memory_closed_ = (value & 1) != 0;
    return true;
  case 0x6C:
    memory_only_ = (value & 1) != 0;
    return true;
  case 0x78: {
    disks_.catch_up(now);
    auto& controller = disks_.controller();
    if ((low & 3) == 0) {
      command(value);
    } else if ((low & 3) == 1) {
      controller.write_track(value);
    } else if ((low & 3) == 2) {
      controller.write_sector(value);
    } else {
      controller.write_data(value);
    }
    return false;
  }
  case 0x7C:
    disks_.catch_up(now);
    motor_ = (value & 3) != 0;
    if (motor_) {
      drive_ = (value & 1) != 0 ? 0 : 1;
    }
    disks_.select(drive_, side_, true, motor_);
    return false;
  default:
    return false;
  }
}

// The WD2797 drives the side line itself, from bit 1 of every command that reads or writes.
void BrnoBoard::command(std::uint8_t value) {
  const bool force_interrupt = (value & 0xF0) == 0xD0;
  if ((value & 0x80) != 0 && !force_interrupt) {
    side_ = (value >> 1) & 1;
    value = static_cast<std::uint8_t>(value & ~0x02u); // (a WD1793 would compare sides)
  }
  motor_ = motor_ || !force_interrupt;
  disks_.select(drive_, side_, true, motor_);
  disks_.controller().write_command(value);
}

void BrnoBoard::sync_state(emu::StateArchive& archive) {
  archive.section("brno", 2, [&] {
    archive.sync_vector("memory", memory_);
    archive.sync_array("pages", std::span(pages_));
    archive.sync("memory_only", memory_only_);
    archive.sync("memory_closed", memory_closed_);
    archive.sync("rom", rom_);
    archive.sync("drive", drive_);
    archive.sync("side", side_);
    archive.sync("motor", motor_);
    disks_.sync_state(archive);
    if (!archive.is_reading() || archive.section_version() >= 2) {
      serial_.sync_state(archive);
      ppi_.sync_state(archive);
    }
  });
}

} // namespace vitrine::cores::m5
