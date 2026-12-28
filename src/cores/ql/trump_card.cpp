// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, Phill Harvey-Smith
// Derived from: MAME @ db241df3f0 src/devices/bus/ql/trumpcard.cpp (the memory map and the drive control register)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/ql/trump_card.h"

namespace vitrine::cores::ql {
namespace {
constexpr std::uint32_t kRom = 0x10000;
constexpr std::uint32_t kController = 0x1c000;
constexpr std::uint32_t kDriveControl = 0x1e000;
constexpr std::uint32_t kRam = 0x40000;
constexpr std::uint32_t kHighRom = 0xc0000;

constexpr std::uint8_t kSecondDrive = 0x01;
constexpr std::uint8_t kFirstDrive = 0x02;
constexpr std::uint8_t kMotor = 0x04;
constexpr std::uint8_t kSide = 0x08;

bool in(std::uint32_t address, std::uint32_t start, std::size_t size) { return address - start < size; }
} // namespace

TrumpCard::TrumpCard(std::vector<std::uint8_t> rom, std::size_t ram_bytes, int clock)
    : rom_(std::move(rom)), ram_(ram_bytes) {
  controller_.drives = {&drives[0], &drives[1]};
  controller_.configure_timing(clock);
  controller_.set_external_motor(true);
}

void TrumpCard::reset() {
  controller_.reset();
  controller_.select(-1, 0);
  for (auto& drive : drives) {
    drive.motor_on = false;
  }
  rom_high_ = false;
}

bool TrumpCard::claims(std::uint32_t address) const {
  // Any address with A18 or A19 set is the card's: the board's own chips are switched off there.
  return in(address, kRom, kRomSize) || in(address, kController, 4) || address == kDriveControl || address >= kRam;
}

std::uint8_t TrumpCard::peek(std::uint32_t address) const {
  if (in(address, kRom, kRomSize)) {
    return rom_[address - kRom];
  }
  if (in(address, kController, 4)) {
    return controller_.peek(static_cast<int>(address & 3));
  }
  // Only these 32K give way to the ROM: with 768K, QDOS has its stack above them while it looks for ROMs.
  if (rom_high_ && in(address, kHighRom, kRomSize)) {
    return rom_[address - kHighRom];
  }
  return address >= kRam && in(address, kRam, ram_.size()) ? ram_[address - kRam] : 0;
}

std::uint8_t TrumpCard::read(std::uint32_t address) {
  if (in(address, kRom, kRomSize)) {
    rom_high_ = false;
  }
  return in(address, kController, 4) ? controller_.read(static_cast<int>(address & 3)) : peek(address);
}

void TrumpCard::write(std::uint32_t address, std::uint8_t value) {
  if (in(address, kController, 4)) {
    controller_.write(static_cast<int>(address & 3), value);
  } else if (address == kDriveControl) {
    const int drive = (value & kFirstDrive) != 0 ? 0 : (value & kSecondDrive) != 0 ? 1 : -1;
    controller_.select(drive, (value & kSide) != 0 ? 1 : 0);
    for (int i = 0; i < 2; ++i) {
      drives[static_cast<std::size_t>(i)].motor_on = i == drive && (value & kMotor) != 0;
    }
  } else if (address >= kRam && in(address, kRam, ram_.size()) && !(rom_high_ && in(address, kHighRom, kRomSize))) {
    ram_[address - kRam] = value;
  }
}

void TrumpCard::sync_state(emu::StateArchive& archive) {
  archive.section("TrumpCard", 1, [&] {
    archive.sync_array("RAM", std::span(ram_));
    archive.sync("RomHigh", rom_high_);
    for (auto& drive : drives) {
      drive.sync_state(archive);
    }
    controller_.sync_state(archive);
  });
}

} // namespace vitrine::cores::ql
