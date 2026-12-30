// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string>

namespace vitrine::devices {

template <class Bus, class Cop2>
class R3000Recompiler;

// Sony's R3000A derivative, from psx-spx CPU Specifications and Memory Control.
// step issues one instruction. The concrete bus adds wait states to the CPU clock
// through the last argument of fetch/read/write. COP2 runs alongside the integer unit.
class R3000 {
public:
  void sync_state(emu::StateArchive& archive);
  enum Control : unsigned {
    kBpc = 3, kBda = 5, kTar, kDcic, kBadAddress, kBdam, kBpcm = 11, kStatus, kCause, kEpc, kPrid
  };

  R3000();
  template <class Bus, class Cop2> void step(Bus& bus, Cop2& cop2);
  void interrupt(bool level);
  void set_pc(std::uint32_t address);
  void enter(std::uint32_t address);
  void set_register(unsigned index, std::uint32_t value) { write(index, value); }
  std::uint32_t pc() const { return pc_; }
  std::uint64_t clock() const { return clock_; }
  void stall(unsigned clocks) { clock_ += clocks; }
  const std::uint32_t* cached_instruction() const {
    const unsigned line = (pc_ >> 4) & 255;
    const unsigned offset = (pc_ >> 2) & 3;
    if (pc_ >= 0xa0000000 || (cache_control_ & 0x800) == 0 ||
        (tags_[line] & 0x1ffff000) != (pc_ & 0x1ffff000) || (tags_[line] & (1u << offset)) == 0) {
      return nullptr;
    }
    return &cache_[line * 4 + offset];
  }
  std::uint32_t reg(unsigned index) const { return regs_[index]; }
  std::uint32_t control(unsigned index) const { return control_[index]; }
  std::uint32_t hi() const { return hi_; }
  std::uint32_t lo() const { return lo_; }
  std::uint32_t cache_control() const { return cache_control_; }
  static std::string disassemble(std::uint32_t address, std::uint32_t word);

private:
  template <class Bus, class Cop2>
  friend class R3000Recompiler;

  enum Exception : unsigned {
    kInterrupt, kLoadAddress = 4, kStoreAddress, kInstructionBus, kDataBus, kSyscall, kBreak, kReserved, kUnavailable,
    kOverflow
  };

  void trap(Exception reason, bool debug = false);
  bool breakpoint(std::uint32_t address, bool instruction, bool store);
  bool match_breakpoint(std::uint32_t address, bool instruction, bool store);
  void write_control(unsigned index, std::uint32_t value);
  void write(unsigned index, std::uint32_t value);
  void load(unsigned index, std::uint32_t value);
  void branch(bool take, std::uint32_t target);
  void arithmetic(unsigned index, std::uint32_t left, std::uint32_t right, bool subtract);
  void multiply(std::uint32_t left, std::uint32_t right, bool sign);
  void divide(std::uint32_t left, std::uint32_t right, bool sign);
  void special(std::uint32_t left, std::uint32_t right, unsigned dest, unsigned shift);
  template <class Bus> std::uint32_t fetch(Bus& bus);
  template <class Bus>
  void refill(Bus& bus);
  template <class Bus, class Cop2> void memory(Bus& bus, Cop2& cop2, unsigned op, unsigned rt,
                                              std::uint32_t address, std::uint32_t value);

  std::array<std::uint32_t, 32> regs_{}, control_{};
  std::uint32_t hi_ = 0, lo_ = 0;
  std::uint64_t clock_ = 0, hilo_ready_ = 0, cop2_ready_ = 0;
  std::uint32_t pc_ = 0xbfc00000, next_pc_ = 0xbfc00004;
  std::uint32_t current_ = 0, word_ = 0, branch_pc_ = 0;
  bool delay_ = false, taken_ = false, in_delay_ = false, was_taken_ = false;
  unsigned pending_ = 0, retiring_ = 0;
  std::uint32_t pending_value_ = 0, retiring_value_ = 0;

  // Four valid bits in each tag, one per word of a 16-byte line.
  std::uint32_t cache_control_ = 0;
  std::array<std::uint32_t, 256> tags_{};
  std::array<std::uint32_t, 1024> cache_{};

  // The recompiler's: what it knows of each line of the cache, 0 for nothing, and what the bus last told it.
  std::array<std::uint32_t, 256> lines_{};
  std::uint64_t limit_ = 0, memory_free_ = 0;
  std::uint32_t jump_to_ = 0;
};

} // namespace vitrine::devices

#include "devices/cpu/r3000/r3000.inl"
