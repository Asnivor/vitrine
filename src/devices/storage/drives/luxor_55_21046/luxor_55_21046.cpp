// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/abcbus/lux21046.cpp, lux21046.h (the card's memory and port maps, its latches
//               and status bits, the bus's commands and the units' switches)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/drives/luxor_55_21046/luxor_55_21046.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::int64_t kCardClockHz = 4'000'000;
constexpr int kFdcStep = 4; // card clocks between steps of the FD1793: an MFM byte lasts 128
constexpr int kNoDrive = 2; // a unit number with no drive on it

// The status latch (4B): the bits the machine sees, and busy held on (low)
constexpr std::uint8_t kStatusBits = 0xCE;
constexpr std::uint8_t kStatusRelease = 0x01;
constexpr std::uint8_t kStatusPresent = 0x30;
// The drive latch (9B)
constexpr std::uint8_t kSelectDrive0 = 0x01;
constexpr std::uint8_t kSelectDrive1 = 0x02;
constexpr std::uint8_t kMotorOn = 0x08;
constexpr std::uint8_t kSideOne = 0x20;
// The controller latch (8A)
constexpr std::uint8_t kFdcRun = 0x01;
constexpr std::uint8_t kSingleDensity = 0x02;
constexpr std::uint8_t kMiniFloppy = 0x04;

} // namespace

Luxor5521046::Switches Luxor5521046::switches_of(Unit unit) {
  switch (unit) {
  case Unit::Abc832:
    return {0x0C, 0x04, 44}; // two sides, 80 tracks; BASF 6118
  case Unit::Abc838:
    return {0x00, 0x0E, 46}; // BASF 6105
  case Unit::Abc830:
  default:
    return {0x03, 0x08, 45}; // one side, double density; BASF 6106/08
  }
}

FloppyDriveProfile Luxor5521046::profile_of(Unit unit) {
  switch (unit) {
  case Unit::Abc832:
    return FloppyDriveProfile::kFloppy525;
  case Unit::Abc838:
    return FloppyDriveProfile{77, 2, 360, 500, 3, 15};
  case Unit::Abc830:
  default:
    return FloppyDriveProfile{40, 1, 300, 500, 12, 15};
  }
}

Luxor5521046::Luxor5521046(Unit unit, std::vector<std::uint8_t> rom, std::int64_t host_clock_hz)
    : unit_(unit), switches_(switches_of(unit)), rom_(std::move(rom)), host_clock_hz_(host_clock_hz),
      drives_{FloppyDrive(profile_of(unit)), FloppyDrive(profile_of(unit))} {
  if (rom_.size() != kRomBytes) {
    throw std::invalid_argument("the ABC disk controller's ROM is 8K");
  }
  fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
  fdc_.paced_reads = true;
  fdc_.paced_addresses = true; // the ROM waits for the interrupt after it has given the command
  fdc_.configure_timing(kCardClockHz);
  reset();
}

void Luxor5521046::reset() {
  cpu_.ResetLine();
  dma_.reset();
  dma_hold_ = 0;
  selected_ = false;
  busy_ = false;
  to_card_ = 0;
  write_status(0);
  write_drive_select(0);
  write_controller_mode(0);
}

void Luxor5521046::run_to(std::int64_t host_time) {
  if (host_time <= host_time_) {
    return;
  }
  clock_debt_ += (host_time - host_time_) * kCardClockHz;
  host_time_ = host_time;
  while (clock_debt_ >= host_clock_hz_) {
    clock_debt_ -= host_clock_hz_;
    clock();
  }
}

void Luxor5521046::clock() {
  if (++fdc_clocks_ == kFdcStep) {
    fdc_clocks_ = 0;
    fdc_.clock(kFdcStep);
  }
  const bool data_request = fdc_.data_request();
  dma_.watch_ready(data_request);
  if (dma_hold_ > 0) {
    --dma_hold_;
    return;
  }
  if (dma_.ready(data_request)) {
    transfer_byte();
    return;
  }
  cpu_.FlagI = fdc_.int_request() || dma_.interrupt(); // wire-ORed
  cpu_.ExecuteOne();
}

// The DMA is on the Z80's daisy chain and lets its interrupt go once it is taken; the FD1793 holds its own until read.
void Luxor5521046::acknowledge() {
  if (dma_.interrupt()) {
    static_cast<void>(dma_.acknowledge());
  }
}

void Luxor5521046::transfer_byte() {
  const auto source = dma_.source();
  const auto destination = dma_.destination();
  const std::uint8_t value = dma_.source_io() ? read_port(source) : read_memory(source);
  if (dma_.destination_io()) {
    write_port(destination, value);
  } else {
    write_memory(destination, value);
  }
  dma_hold_ = std::max(dma_.complete(value) - 1, 0);
}

// ---- the card's own bus ----

// The ROM is at &0000 and the RAM at &2000; A14 and A15 are not decoded.
std::uint8_t Luxor5521046::read_memory(std::uint16_t address) const {
  const auto offset = static_cast<std::size_t>(address & 0x1FFF);
  return (address & 0x2000) == 0 ? rom_[offset] : ram_[offset];
}

void Luxor5521046::write_memory(std::uint16_t address, std::uint8_t value) {
  if ((address & 0x2000) != 0) {
    ram_[static_cast<std::size_t>(address & 0x1FFF)] = value;
  }
}

std::uint8_t Luxor5521046::read_port(std::uint16_t port) {
  const int low = port & 0xFF;
  if ((low & 0xFC) == 0x0C) {
    if (!force_busy_) {
      busy_ = false;
    }
    return to_card_;
  }
  if ((low & 0xF8) == 0x58) {
    return read_switches(port);
  }
  if ((low & 0x88) == 0x80) {
    return dma_.read();
  }
  switch (low) {
  case 0x68:
    return fdc_.read_status();
  case 0x69:
    return fdc_.read_track();
  case 0x6A:
    return fdc_.read_sector();
  case 0x6B:
    return fdc_.read_data();
  default:
    return 0xFF;
  }
}

void Luxor5521046::write_port(std::uint16_t port, std::uint8_t value) {
  const int low = port & 0xFF;
  if ((low & 0x88) == 0x80) {
    dma_.write(value);
    return;
  }
  switch (low & 0xFC) {
  case 0x1C:
    if (!force_busy_) {
      busy_ = false;
    }
    to_host_ = value;
    return;
  case 0x2C:
    write_status(value);
    return;
  case 0x3C:
    write_drive_select(value);
    return;
  case 0x4C:
    write_controller_mode(value);
    return;
  default:
    break;
  }
  switch (low) {
  case 0x78:
    fdc_.write_command(value);
    break;
  case 0x79:
    fdc_.write_track(value);
    break;
  case 0x7A:
    fdc_.write_sector(value);
    break;
  case 0x7B:
    fdc_.write_data(value);
    break;
  default:
    break;
  }
}

void Luxor5521046::write_status(std::uint8_t value) {
  status_ = static_cast<std::uint8_t>(value & kStatusBits);
  force_busy_ = (value & kStatusRelease) == 0;
  if (force_busy_) {
    busy_ = true;
  }
}

void Luxor5521046::write_drive_select(std::uint8_t value) {
  drive_select_ = value;
  apply_drive_select();
}

void Luxor5521046::write_controller_mode(std::uint8_t value) {
  const bool was_running = (controller_mode_ & kFdcRun) != 0;
  controller_mode_ = value;
  if (was_running && (value & kFdcRun) == 0) {
    fdc_.reset();
  }
  apply_drive_select();
}

// The FD1793 has the drive, side and density in one call; the motor line is common to both drives.
void Luxor5521046::apply_drive_select() {
  int drive = kNoDrive;
  if ((drive_select_ & kSelectDrive1) != 0) {
    drive = 1;
  } else if ((drive_select_ & kSelectDrive0) != 0) {
    drive = 0;
  }
  const bool mini = (controller_mode_ & kMiniFloppy) != 0;
  fdc_.set_system(drive, (drive_select_ & kSideOne) != 0 ? 1 : 0, (controller_mode_ & kSingleDensity) == 0);
  fdc_.set_rates(!mini, !mini);
  for (auto& unit : drives_) {
    unit.motor_on = (drive_select_ & kMotorOn) != 0;
  }
}

// Port &58: busy, the drive's two-sided line, and the switches, inverted. The firmware reads SW2 (the drive's make)
// by driving A8 to A11 and seeing which of them get through.
std::uint8_t Luxor5521046::read_switches(std::uint16_t port) const {
  const auto line = [&](int bit) { return ((switches_.drive_type | (port >> 8)) & (1 << bit)) != 0; };
  const bool type = !(line(0) && line(1) && line(2) == line(3));
  int value = busy_ ? 0x01 : 0;
  const bool any_drive = (drive_select_ & (kSelectDrive0 | kSelectDrive1)) != 0;
  const auto drive = static_cast<std::size_t>((drive_select_ & kSelectDrive1) != 0 ? 1 : 0);
  const bool one_sided = !any_drive || drives_[drive].side_count() < 2;
  value |= one_sided ? 0x02 : 0;
  value |= type ? 0x04 : 0;
  value |= (switches_.sides_and_tracks & 0x0F) << 4;
  return static_cast<std::uint8_t>(~value);
}

// ---- the ABC bus ----

void Luxor5521046::bus_select(std::uint8_t card) { selected_ = card == switches_.card_address; }

std::uint8_t Luxor5521046::bus_input() {
  if (!selected_) {
    return 0xFF;
  }
  busy_ = true;
  return to_host_;
}

void Luxor5521046::bus_output(std::uint8_t value) {
  if (selected_) {
    to_card_ = value;
    busy_ = true;
  }
}

std::uint8_t Luxor5521046::bus_status() const {
  if (!selected_) {
    return 0xFF;
  }
  return static_cast<std::uint8_t>(~(kStatusPresent | status_ | (busy_ ? 0x01 : 0)));
}

void Luxor5521046::bus_command1() {
  if (selected_) {
    cpu_.SetNonMaskableInterrupt(true);
    cpu_.SetNonMaskableInterrupt(false);
  }
}

void Luxor5521046::bus_command3() {
  if (selected_) {
    reset();
  }
}

void Luxor5521046::sync_state(emu::StateArchive& archive) {
  archive.section("luxor_55_21046", 1, [&] {
    archive.sync("host_time", host_time_);
    archive.sync("clock_debt", clock_debt_);
    archive.sync("fdc_clocks", fdc_clocks_);
    archive.sync("dma_hold", dma_hold_);
    archive.sync("selected", selected_);
    archive.sync("busy", busy_);
    archive.sync("force_busy", force_busy_);
    archive.sync("status", status_);
    archive.sync("to_card", to_card_);
    archive.sync("to_host", to_host_);
    archive.sync("drive_select", drive_select_);
    archive.sync("controller_mode", controller_mode_);
    archive.sync_array("ram", std::span(ram_));
    cpu_.sync_state(archive);
    dma_.sync_state(archive);
    fdc_.sync_state(archive);
    drives_[0].sync_state(archive);
    drives_[1].sync_state(archive);
  });
}

} // namespace vitrine::devices
