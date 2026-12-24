// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Proteus's memory:
//
//   &0000  RAM, 56K
//   &E000  6821: a parallel port
//   &E004  6850: the terminal's port, where the Polys' printer goes
//   &E008  6850: a printer
//   &E00C  6850: a modem
//   &E014  the drive (bits 0 and 1) and its side (bit 6); bit 1 read: the disk was changed
//   &E018  FD1771
//   &E020  6840: the time, and the network's clock
//   &E030  6854: the network, a register every second address
//   &F000  the ROM

#include "cores/poly1/proteus.h"

#include "cores/poly1/disks.h"

#include <algorithm>

namespace vitrine::cores::poly1 {
namespace {

constexpr std::uint16_t kPorts = 0xE000;
constexpr std::uint16_t kRom = 0xF000;
constexpr std::uint8_t kDriveBits = 0x03;
constexpr std::uint8_t kSideBit = 0x40;

constexpr std::size_t serial_port_of(std::uint16_t address) { return static_cast<std::size_t>((address >> 2 & 3) - 1); }

} // namespace

Proteus::Proteus(const Rom& rom, devices::Mc6854& station)
    : rom_(rom), station_(station), disks_(disk_setup(kClockHz, true)) {
  timer_.chain_first_to_second(true);
}

void Proteus::power_on() {
  ram_.fill(0);
  for (devices::Mc6850& serial : serial_) {
    serial.power_on();
  }
  port_.reset();
  timer_.reset();
  network_.reset();
  start_disks(disks_, true);
  selected_ = 0;
  edges_ = 0;
  until_printed_ = 0;
  cpu_.power_on();
  cpu_.reset();
}

void Proteus::begin_frame() {
  printer_.begin_frame();
  disks_.catch_up(clock_);
  for (std::size_t index = 0; index < changed_.size(); ++index) {
    const devices::FluxDisk* disk = disks_.disk(static_cast<int>(index));
    changed_[index] = changed_[index] || disk != seen_[index];
    seen_[index] = disk;
  }
}

void Proteus::run_until(std::int64_t time) {
  while (clock_ < time) {
    cpu_.step();
  }
}

void Proteus::tick() {
  constexpr int kNetworkClock = 2;
  constexpr int kEdgesPerByte = 16;
  ++clock_;
  timer_.advance(1);
  edges_ += timer_.take_changes(kNetworkClock);
  while (edges_ >= kEdgesPerByte) {
    edges_ -= kEdgesPerByte;
    network_.receive(station_.relay(network_.send()));
  }
  send_to_printer();
  cpu_.irq = network_.interrupt() || timer_.interrupt() || port_.irq_a() || port_.irq_b() ||
             std::ranges::any_of(serial_, [](const devices::Mc6850& serial) { return serial.irq(); });
}

// The Polys' printer and the server's own print on the same paper.
void Proteus::send_to_printer() {
  constexpr int kByteCycles = kClockHz / 960;
  if (until_printed_ > 0) {
    --until_printed_;
    return;
  }
  for (std::size_t index = 0; index < 2; ++index) {
    if (serial_[index].transmit_ready()) {
      printer_.data(serial_[index].transmit());
      printer_.strobe(true);
      printer_.strobe(false);
      until_printed_ = kByteCycles;
      return;
    }
  }
}

std::uint8_t Proteus::read(std::uint16_t address) {
  tick();
  if (address >= kRom) {
    return rom_[address - kRom];
  }
  return address >= kPorts ? read_port(address) : ram_[address];
}

void Proteus::write(std::uint16_t address, std::uint8_t value) {
  tick();
  if (address < kPorts) {
    ram_[address] = value;
  } else if (address < kRom) {
    write_port(address, value);
  }
}

std::uint8_t Proteus::read_port(std::uint16_t address) {
  constexpr std::uint8_t kChanged = 0x02;
  switch (address & 0xFFC) {
  case 0x000:
    return port_.read_access(address & 3);
  case 0x004:
  case 0x008:
  case 0x00C:
    return (address & 2) == 0 ? serial_[serial_port_of(address)].read(address & 1) : 0;
  case 0x014: {
    const std::size_t drive = selected_ & kDriveBits;
    return drive < changed_.size() && changed_[drive] ? kChanged : 0;
  }
  case 0x018:
    disks_.catch_up(clock_);
    return disks_.controller().read(address & 3);
  case 0x020:
  case 0x024:
    return timer_.read(address & 7);
  case 0x030:
  case 0x034:
    return network_.read((address & 7) / 2);
  default:
    return 0;
  }
}

void Proteus::write_port(std::uint16_t address, std::uint8_t value) {
  switch (address & 0xFFC) {
  case 0x000:
    port_.write(address & 3, value);
    break;
  case 0x004:
  case 0x008:
  case 0x00C:
    if ((address & 2) == 0) { // (beside each is its speed)
      serial_[serial_port_of(address)].write(address & 1, value);
    }
    break;
  case 0x014:
    select_drive(value);
    break;
  case 0x018:
    disks_.catch_up(clock_);
    disks_.controller().write(address & 3, value);
    break;
  case 0x020:
  case 0x024:
    timer_.write(address & 7, value);
    break;
  case 0x030:
  case 0x034:
    network_.write((address & 7) / 2, value);
    break;
  default:
    break;
  }
}

void Proteus::select_drive(std::uint8_t value) {
  if (value == selected_) {
    return;
  }
  const std::size_t before = selected_ & kDriveBits;
  if (before < changed_.size()) {
    changed_[before] = false;
  }
  selected_ = value;
  disks_.catch_up(clock_);
  const int drive = value & kDriveBits;
  disks_.controller().select(drive < FluxStation::kDrives ? drive : -1, (value & kSideBit) != 0 ? 1 : 0, false);
}

void Proteus::sync_state(emu::StateArchive& archive) {
  archive.section("proteus", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("clock", clock_);
    archive.sync("edges", edges_);
    archive.sync("until_printed", until_printed_);
    archive.sync("selected", selected_);
    archive.sync("changed0", changed_[0]);
    archive.sync("changed1", changed_[1]);
    cpu_.sync_state(archive);
    port_.sync_state(archive);
    for (devices::Mc6850& serial : serial_) {
      serial.sync_state(archive);
    }
    timer_.sync_state(archive);
    network_.sync_state(archive);
    disks_.sync_state(archive);
    printer_.sync_state(archive);
  });
  for (std::size_t index = 0; index < seen_.size(); ++index) {
    seen_[index] = disks_.disk(static_cast<int>(index));
  }
}

} // namespace vitrine::cores::poly1
