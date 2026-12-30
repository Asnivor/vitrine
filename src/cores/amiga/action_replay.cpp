// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2008, 2009 by Jakub Bednarski
// Copyright (C) 2026 Vitrine contributors
// Derived from: Minimig @ b2b4ac9113ebe459f96f45bdbc8dc4d314af19f9 FPGA/ActionReplay3.v

#include "cores/amiga/action_replay.h"

#include <span>
#include <stdexcept>
#include <utility>

namespace vitrine::cores::amiga {
namespace {

constexpr std::uint32_t kOverlayEnd = 0x80000;
constexpr std::uint32_t kStatusEnd = 4;  // the first four bytes aren't the ROM's
constexpr std::uint32_t kGiveBack = 6;   // written: the chip RAM is seen again
constexpr std::uint32_t kResetWatch = 8; // Kickstart comes here soon after a reset, which starts the cartridge first
constexpr std::uint32_t kCiaPortA = 0xBFE000, kBreakpointEnd = 0x400;

} // namespace

ActionReplay::ActionReplay(std::vector<std::uint8_t> rom) : rom_(std::move(rom)) {
  if (rom_.size() != 0x20000 && rom_.size() != 0x40000) {
    throw std::runtime_error("The Action Replay's ROM must be 128 or 256 KB");
  }
}

void ActionReplay::reset(bool power) {
  if (power) {
    ram_.fill(0);
    registers_.fill(0);
  }
  interrupt_ = active_ = visible_ = overlay_ = false;
  after_reset_ = true;
  mode_ = 3;
  status_ = kReset;
}

void ActionReplay::press_button() {
  if (!active_) {
    status_ = kButton;
    interrupt_ = true;
  }
}

void ActionReplay::acknowledge() {
  if (interrupt_) {
    interrupt_ = false;
    after_reset_ = false;
    active_ = visible_ = overlay_ = true;
  }
}

std::uint16_t ActionReplay::word(std::uint32_t offset) const {
  offset &= ~1u;
  if (offset < kStatusEnd) {
    return status_;
  }
  if (offset >= kRegisters && offset < kRegistersEnd) {
    return registers_[offset >> 1 & 0xFF];
  }
  if (offset >= kRamBase) {
    return static_cast<std::uint16_t>(ram_[offset % kRamSize] << 8 | ram_[offset % kRamSize + 1]);
  }
  offset %= static_cast<std::uint32_t>(rom_.size());
  return static_cast<std::uint16_t>(rom_[offset] << 8 | rom_[offset + 1]);
}

// The ROM says that it is done some instructions before it goes back to the program.
void ActionReplay::hide_outside(std::uint32_t pc) {
  if (visible_ && !active_ && !inside(pc)) {
    visible_ = false;
  }
}

void ActionReplay::watch(std::uint32_t address, std::uint32_t pc) {
  if (after_reset_ && (address & ~1u) == kResetWatch) {
    interrupt_ = true;
  } else if (!active_ && (mode_ & 2) != 0 && (address & ~1u) == kCiaPortA && pc < kBreakpointEnd) {
    // A breakpoint is a small loop in low memory that reads the CIA, put there by the ROM.
    status_ = kBreakpoint;
    interrupt_ = true;
  }
}

bool ActionReplay::read(std::uint32_t address, std::uint32_t pc, std::uint16_t& value) {
  hide_outside(pc);
  watch(address, pc);
  if (overlay_ && address < kOverlayEnd) {
    value = word(address);
    return true;
  }
  if (visible_ && inside(address)) {
    value = word(address - kBase);
    return true;
  }
  return false;
}

bool ActionReplay::write(std::uint32_t address, std::uint32_t pc, std::uint16_t value, bool upper, bool lower) {
  hide_outside(pc);
  watch(address, pc);
  if (!visible_ || !inside(address)) {
    return false;
  }
  const std::uint32_t offset = (address - kBase) & ~1u;
  if (offset < 2) {
    if (lower) {
      mode_ = value & 3;
    }
    active_ = false;
  } else if (offset == kGiveBack) {
    overlay_ = false;
  } else if (offset >= kRamBase && (offset < kRegisters || offset >= kRegistersEnd)) {
    if (upper) {
      ram_[offset % kRamSize] = static_cast<std::uint8_t>(value >> 8);
    }
    if (lower) {
      ram_[offset % kRamSize + 1] = static_cast<std::uint8_t>(value);
    }
  }
  return true;
}

bool ActionReplay::look(std::uint32_t address, std::uint16_t& value) const {
  if (overlay_ && address < kOverlayEnd) {
    value = word(address);
  } else if (visible_ && inside(address)) {
    value = word(address - kBase);
  } else {
    return false;
  }
  return true;
}

void ActionReplay::sync_state(emu::StateArchive& archive) {
  archive.section("action_replay", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync("interrupt", interrupt_);
    archive.sync("active", active_);
    archive.sync("visible", visible_);
    archive.sync("overlay", overlay_);
    archive.sync("after_reset", after_reset_);
    archive.sync("mode", mode_);
    archive.sync("status", status_);
  });
}

} // namespace vitrine::cores::amiga
