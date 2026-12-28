// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/cartridge/board/svp.cpp (see svp.h), Copyright (c) 2004-2025 ares team, Near
// et al

#include "cores/megadrive/svp.h"

#include <algorithm>

namespace vitrine::cores::megadrive {
namespace {

constexpr std::size_t kRamWords = 0x10000;
constexpr int kClockRatio = 3;          // about 23 MHz to the 68000's 7.67
constexpr std::uint16_t kStart = 0x400; // where the inner ROM leaves for the cartridge
constexpr int kRomTime = 4;
constexpr std::uint16_t kPortsOn = 0x60; // of the processor's status: ports 0 to 3 step through memory

// A pointer's upper half: what it is for, and how it goes on.
constexpr unsigned kOverwrite = 0x0400; // only the dots that aren't nought are written
constexpr unsigned kDown = 0x8000;

int step_of(unsigned mode) {
  const unsigned code = mode >> 11 & 7;
  if (code == 0) {
    return 0;
  }
  const int step = 1 << (code == 7 ? 7 : code - 1);
  return (mode & kDown) != 0 ? -step : step;
}

void overwrite(std::uint16_t& word, std::uint16_t value) {
  for (unsigned dot = 0xF000; dot != 0; dot >>= 4) {
    if ((value & dot) != 0) {
      word = static_cast<std::uint16_t>((word & ~dot) | (value & dot));
    }
  }
}

} // namespace

Svp::Svp() : ram_(kRamWords) {}

void Svp::reset() {
  std::ranges::fill(ram_, std::uint16_t{0});
  program_.fill(0);
  registers_.fill(0);
  control_ = 0;
  readers_.fill(0);
  writers_.fill(0);
  has_address_ = is_set_ = false;
  copied_ = 0;
  processor_.reset(kStart);
}

void Svp::run_to(std::int64_t clock) {
  const std::int64_t end = clock * kClockRatio;
  constexpr std::int64_t kFarBehind = 0x100000; // it has just gone in
  if (end - time_ > kFarBehind) {
    time_ = end;
  }
  while (time_ < end) {
    processor_.execute();
  }
}

// ---- the 68000's side ----
std::uint16_t Svp::read(std::uint32_t address) const {
  if (address < 0x200000) {
    const std::size_t word = address >> 1;
    return word < rom_.size() ? rom_[word] : std::uint16_t{0xFFFF};
  }
  if (address >= 0x300000 && address < 0x380000) {
    return ram_[(address >> 1) % kRamWords];
  }
  // The same memory with its words in the order of tiles, 256 and 128 dots wide
  if (address >= 0x390000 && address < 0x3A0000) {
    return ram_[((address & 0xE002) | (address & 0x007C) << 6 | (address & 0x1F80) >> 5) >> 1];
  }
  if (address >= 0x3A0000 && address < 0x3B0000) {
    return ram_[((address & 0xF002) | (address & 0x003C) << 6 | (address & 0x0FC0) >> 4) >> 1];
  }
  return 0xFFFF;
}

void Svp::write(std::uint32_t address, std::uint16_t value, int lanes) {
  if (address < 0x300000 || address >= 0x380000) {
    return;
  }
  const unsigned mask = ((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U);
  std::uint16_t& word = ram_[(address >> 1) % kRamWords];
  word = static_cast<std::uint16_t>((word & ~mask) | (value & mask));
}

std::uint16_t Svp::read_register(std::uint32_t address, std::uint16_t open) {
  switch (address & 0xFE) {
  case 0x00:
  case 0x02:
    return registers_[kStatus];
  case 0x04: {
    const std::uint16_t value = registers_[0];
    registers_[0] = static_cast<std::uint16_t>(value & ~1U);
    return value;
  }
  default:
    return open;
  }
}

void Svp::write_register(std::uint32_t address, std::uint16_t value) {
  if ((address & 0xFC) == 0) {
    registers_[kStatus] = value;
    registers_[0] |= 2;
  }
}

// ---- the processor's side ----
std::uint16_t Svp::dsp_read(std::uint16_t address) {
  if (address < program_.size()) {
    ++time_;
    return program_[address];
  }
  time_ += kRomTime;
  return address < rom_.size() ? rom_[address] : std::uint16_t{0xFFFF};
}

// Ports 0 to 3 are plain registers until the status says that they step through memory; 4 always does.
bool Svp::programs(int port) const { return port == 4 || (processor_.status() & kPortsOn) != 0; }

std::uint16_t Svp::read_through(std::uint32_t& pointer) {
  const unsigned mode = pointer >> 16;
  const std::uint32_t address = pointer & 0xFFFF;
  if ((mode & 0xFFF0) == 0x0800) { // the cartridge
    const std::size_t word = (mode & 0xF) << 16 | address;
    ++pointer;
    return word < rom_.size() ? rom_[word] : std::uint16_t{0xFFFF};
  }
  if ((mode & 0x47FF) == 0x0018) {
    pointer += static_cast<std::uint32_t>(step_of(mode));
    return ram_[address];
  }
  return 0;
}

void Svp::write_through(std::uint32_t& pointer, std::uint16_t value) {
  const unsigned mode = pointer >> 16;
  const std::uint32_t address = pointer & 0xFFFF;
  const bool plain = (mode & 0x43FF) == 0x0018;
  if (plain || (mode & 0xFBFF) == 0x4018) {
    if ((mode & kOverwrite) != 0) {
      overwrite(ram_[address], value);
    } else {
      ram_[address] = value;
    }
    // The second kind goes down a tile's column: two words, then to the next line.
    pointer += plain ? static_cast<std::uint32_t>(step_of(mode)) : (address & 1) != 0 ? 31U : 1U;
  } else if ((mode & 0x47FF) == 0x001C) {
    program_[address % program_.size()] = value;
    pointer += static_cast<std::uint32_t>(step_of(mode));
  }
}

std::uint16_t Svp::dsp_port_read(int port) {
  if (port <= 4) {
    const auto index = static_cast<std::size_t>(port);
    if (is_set_) {
      readers_[index] = control_;
      is_set_ = false;
      return 0;
    }
    has_address_ = false;
    if (programs(port)) {
      const std::uint16_t value = read_through(readers_[index]);
      control_ = readers_[index];
      return value;
    }
    const std::uint16_t value = registers_[index];
    if (port == 0) {
      registers_[0] = static_cast<std::uint16_t>(value & ~2U);
    }
    return value;
  }
  if (port == 6) {
    if (has_address_) {
      is_set_ = true;
      has_address_ = false;
      return static_cast<std::uint16_t>((control_ << 4 & 0xFFF0) | (control_ >> 4 & 0x000F));
    }
    has_address_ = true;
    return static_cast<std::uint16_t>(control_);
  }
  if (port == 7) {
    has_address_ = is_set_ = false;
  }
  return 0;
}

void Svp::dsp_port_write(int port, std::uint16_t value) {
  if (port <= 4) {
    const auto index = static_cast<std::size_t>(port);
    if (is_set_) {
      writers_[index] = control_;
      is_set_ = false;
      return;
    }
    has_address_ = false;
    if (programs(port)) {
      write_through(writers_[index], value);
      control_ = writers_[index];
      return;
    }
    registers_[index] = value;
    if (port == kStatus) {
      registers_[0] |= 1;
    }
    return;
  }
  if (port == 6) {
    if (has_address_) {
      control_ = (control_ & 0x0000FFFF) | static_cast<std::uint32_t>(value) << 16;
      is_set_ = true;
      has_address_ = false;
    } else {
      control_ = (control_ & 0xFFFF0000U) | value;
      has_address_ = true;
    }
  }
}

void Svp::sync_state(emu::StateArchive& archive) {
  archive.section("svp", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("program", std::span(program_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync("control", control_);
    archive.sync_array("readers", std::span(readers_));
    archive.sync_array("writers", std::span(writers_));
    archive.sync("has_address", has_address_);
    archive.sync("is_set", is_set_);
    archive.sync("copied", copied_);
    archive.sync("time", time_);
    processor_.sync_state(archive);
  });
}

} // namespace vitrine::cores::megadrive
