// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1999-2011 Philip Kendall
// Copyright (C) 2012 Alex Badea
// Derived from: Fuse @ 03457d4d80
//               machines/hc2000.c, as extended by Alex Badea (github.com/vamposdecampos/fuse-emulator-svn): the
//               configuration port and the memory map
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/zxspectrum/machine/hc.h"

#include <algorithm>

namespace vitrine::cores::zx {

namespace {

constexpr std::uint8_t kPortRamStraight = 0xC5;
constexpr std::uint8_t kPortRamShifted = 0xC7;

// The configuration port (A7 and A0 low; the main address is &7E). Bit 0 is the EPROM's A14 and bit 1 its place.
constexpr std::uint8_t kLocked = 0x04; // nothing more is written until a reset
constexpr std::uint8_t kUpperScreen = 0x08;
constexpr std::uint8_t kConfigurationBits = 0x0F;

constexpr std::uint16_t kHalf = 0x2000;
constexpr std::uint8_t kNothingThere = 0xFF;

} // namespace

bool HcMachine::has_cpm_logic() const {
  return config_.type == MachineType::HC91 || config_.type == MachineType::HC2000;
}

// ---- memory ----

// BASIC, then the CP/M half of the EPROM where there is one (16K, or 8K that is seen twice).
void HcMachine::init_rom(std::span<const std::uint8_t> image) {
  rom[1].fill(kNothingThere);
  const auto basic = std::min(image.size(), rom[0].size());
  std::copy_n(image.begin(), basic, rom[0].begin());
  if (const auto cpm = image.subspan(basic); !cpm.empty()) {
    for (std::size_t i = 0; i < rom[1].size(); ++i) {
      rom[1][i] = cpm[i % cpm.size()];
    }
  }
  rebuild_memory_map();
}

std::uint8_t HcMachine::read_bus(std::uint16_t addr) {
  const auto offset = static_cast<std::uint16_t>(addr & 0x3FFF);
  switch (addr >> 14) {
  case 0:
    if (eprom_high()) {
      return ram[kLowBank][offset];
    }
    return ram_shifted_ ? kNothingThere : *eprom(offset);
  case 3:
    if (offset >= kHalf && eprom_high()) {
      return *eprom(offset);
    }
    return ram[bank_at(3)][ram_shifted_ ? offset | kHalf : offset];
  default:
    return Clone48::read_bus(addr);
  }
}

void HcMachine::write_bus(std::uint16_t addr, std::uint8_t value) {
  const auto offset = static_cast<std::uint16_t>(addr & 0x3FFF);
  switch (addr >> 14) {
  case 0:
    if (eprom_high()) {
      ram[kLowBank][offset] = value;
    }
    break;
  case 3:
    if (offset < kHalf || !eprom_high()) {
      ram[bank_at(3)][ram_shifted_ ? offset | kHalf : offset] = value;
    }
    break;
  default:
    Clone48::write_bus(addr, value);
    break;
  }
}

std::uint8_t HcMachine::fetch_screen_memory(std::uint16_t addr) {
  return ram[(configuration_ & kUpperScreen) != 0 ? bank_at(3) : bank_at(1)][static_cast<std::size_t>(addr & 0x1FFF)];
}

void HcMachine::rebuild_memory_map() {
  Clone48::rebuild_memory_map();
  if (eprom_high() || ram_shifted_) {
    read_map_[0] = nullptr; // (8K pages: read_bus)
    write_map_valid_ = false;
  } else {
    read_map_[0] = rom[configuration_ & 0x01].data();
  }
  if (if1_ != nullptr) {
    if1_->shut_out(eprom_high()); // (its ROMCS holds nothing off then)
  }
}

// ---- resets ----

void HcMachine::reset_logic() {
  configuration_ = 0;
  ram_shifted_ = false;
  rebuild_memory_map();
}

void HcMachine::reset_line() {
  SpectrumBase::reset_line();
  reset_logic();
}

void HcMachine::hard_reset() {
  Clone48::hard_reset();
  ram[kLowBank].fill(0);
  reset_logic();
}

void HcMachine::soft_reset() {
  Clone48::soft_reset();
  reset_logic();
}

void HcMachine::prepare_for_snapshot() { reset_logic(); }

// ---- ports ----

std::uint8_t HcMachine::read_port(std::uint16_t port) {
  if (disk_ != nullptr) {
    if (int result = kNothingThere; disk_->read_port(port, result)) {
      return static_cast<std::uint8_t>(result);
    }
  }
  if (if1_ != nullptr && Interface1::decodes_hc(port, false)) {
    return if1_->read_port(port);
  }
  if (has_cpm_logic() && (port & 0x81) == 0) {
    return kNothingThere; // (the configuration port can't be read, and the keyboard needs A7 high)
  }
  return Clone48::read_port(port);
}

void HcMachine::write_port(std::uint16_t port, std::uint8_t value) {
  if (disk_ != nullptr && disk_->write_port(port, value)) {
    return;
  }
  if (if1_ != nullptr && Interface1::decodes_hc(port, true)) {
    if1_->write_port(port, value); // (&C5 and &C7 reach it as well: programs write the value that leaves it at rest)
  }
  if (has_cpm_logic()) {
    const auto low = static_cast<std::uint8_t>(port);
    if (low == kPortRamStraight || low == kPortRamShifted) {
      ram_shifted_ = low == kPortRamShifted;
      rebuild_memory_map();
    } else if ((port & 0x81) == 0) {
      if ((configuration_ & kLocked) == 0) {
        configuration_ = value & kConfigurationBits;
        rebuild_memory_map();
      }
      return;
    }
  }
  Clone48::write_port(port, value);
}

void HcMachine::sync_model_state(emu::StateArchive& ar) {
  ar.section("hc", 1, [&] {
    ar.sync("configuration", configuration_);
    ar.sync("ram_shifted", ram_shifted_);
  });
}

} // namespace vitrine::cores::zx
