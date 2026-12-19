// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <bit>
#include <cstdint>
#include <string>

namespace vitrine::devices {

enum class ArmCycle { N, S, I, C };
enum class ArmModel { Arm2, Arm3, Arm250 };
enum class ArmMode : unsigned { User, Fiq, Irq, Supervisor };

struct ArmRead {
  std::uint32_t value;
  bool abort = false;
};

// VL86C020, VLSI pp. 3-44 to 3-47. Tags are virtual, including for
// physically aliased RAM. The OS controls flushing on MEMC map writes.
class ArmCache {
public:
  using Line = std::array<std::uint32_t, 4>;
  bool transfer(std::uint32_t instruction, std::uint32_t& value);
  bool enabled() const { return (control_ & kEnable) != 0; }
  bool fast() const { return enabled() && (control_ & kMonitor) == 0; }
  bool cacheable(std::uint32_t address) const { return (cacheable_ & region(address)) != 0; }
  Line* find(std::uint32_t address, bool user);
  void install(std::uint32_t address, bool user, const Line& data);
  void written(std::uint32_t address, std::uint32_t value, bool byte, bool user);
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kEnable = 1;
  static constexpr unsigned kShared = 2;
  static constexpr unsigned kMonitor = 4;
  static constexpr unsigned kWays = 64;
  static constexpr unsigned kSets = 4;
  static constexpr unsigned kValid = 1;
  static constexpr unsigned kUser = 2;
  static constexpr unsigned region(unsigned address) { return 1u << (address >> 21); }
  static constexpr unsigned first(unsigned address) { return ((address >> 4) % kSets) * kWays; }
  std::array<Line, kWays * kSets> lines_{};
  std::array<std::uint32_t, kWays * kSets> tags_{};
  std::uint32_t control_ = 0;
  std::uint32_t cacheable_ = 0;
  std::uint32_t updateable_ = 0;
  std::uint32_t disruptive_ = 0;
  std::uint32_t replacement_ = 1;
};

struct ArmShift {
  std::uint32_t value;
  bool carry;
};

std::string arm_disassemble(std::uint32_t address, std::uint32_t instruction);

// VL86C010, VLSI Family Data Manual (1990), chapter 2. Keep the 27 physical registers
// in place. R15 holds the executing address and PSR between steps. The read ports add
// the pipeline displacement and select which status bits reach the datapath.
class ArmRegisters {
public:
  static constexpr unsigned kLink = 14;
  static constexpr unsigned kPc = 15;
  static constexpr std::uint32_t kAddress = 0x03ffffff;
  static constexpr std::uint32_t kProgram = kAddress & ~3u;
  static constexpr std::uint32_t kNegative = 0x80000000;
  static constexpr std::uint32_t kZero = 0x40000000;
  static constexpr std::uint32_t kCarry = 0x20000000;
  static constexpr std::uint32_t kOverflow = 0x10000000;
  static constexpr std::uint32_t kFlags = 0xf0000000;
  static constexpr std::uint32_t kIrqDisable = 0x08000000;
  static constexpr std::uint32_t kFiqDisable = 0x04000000;

  std::uint32_t pc() const { return registers_[kPc] & kProgram; }
  std::uint32_t psr() const { return registers_[kPc] & ~kProgram; }
  ArmMode mode() const { return static_cast<ArmMode>(psr() & 3); }
  std::uint32_t& reg(unsigned index, ArmMode bank);
  std::uint32_t& reg(unsigned index) { return reg(index, mode()); }
  bool condition(unsigned code) const;
  static ArmShift shift(std::uint32_t value, unsigned type, unsigned amount, bool by_register, bool carry);

protected:
  enum class Vector : unsigned {
    Reset = 0,
    Undefined = 4,
    Swi = 8,
    Prefetch = 12,
    Data = 16,
    Address = 20,
    Irq = 24,
    Fiq = 28
  };
  static constexpr unsigned kLoad = 1 << 20;
  static constexpr unsigned kSetFlags = 1 << 20;
  static constexpr unsigned kWriteBack = 1 << 21;
  static constexpr unsigned kByte = 1 << 22;
  static constexpr unsigned kUserBank = 1 << 22;
  static constexpr unsigned kUp = 1 << 23;
  static constexpr unsigned kPre = 1 << 24;
  static constexpr unsigned kImmediate = 1 << 25;
  static constexpr unsigned kRegisterShift = 1 << 4;

  std::array<std::uint32_t, 27> registers_{};
  std::array<std::uint32_t, 2> pipeline_{};
  std::array<std::uint8_t, 2> faults_{};
  bool sequential_ = false;

  std::uint32_t ahead(unsigned offset) const { return (pc() + offset) & kProgram; }
  std::uint32_t operand(unsigned index, unsigned offset = 8) {
    return index == kPc ? ahead(offset) | psr() : reg(index);
  }
  void status(std::uint32_t value);
  void flags(std::uint32_t value, bool carry, bool overflow);
  ArmShift shifted(std::uint32_t instruction);
  bool data_processing(std::uint32_t instruction);
  unsigned multiply(std::uint32_t instruction);
  void save_registers(emu::StateArchive& archive);
};

// One instruction per step. Link sees the actual order of memory requests, including
// discarded prefetches. The machine prices N/S/I/C and samples its interrupt pins
// between instructions. See README.md for the Link contract.
template <class Link>
class Arm : public ArmRegisters {
public:
  explicit Arm(Link& link, ArmModel model = ArmModel::Arm2) : link_(link), model_(model) {}
  void reset();
  void step(bool irq = false, bool fiq = false);
  void jump(std::uint32_t address);
  void sync_state(emu::StateArchive& archive) {
    save_registers(archive);
    if (model_ == ArmModel::Arm3) {
      cache_.sync_state(archive);
    }
  }

private:
  Link& link_;
  ArmModel model_;
  ArmCache cache_;

  void internal();
  ArmRead bus_read(ArmCycle cycle, std::uint32_t address, bool byte, bool user, bool fetch);
  bool write(ArmCycle cycle, std::uint32_t address, std::uint32_t value, bool byte, bool user);

  void fetch(unsigned slot, std::uint32_t address);
  void trap(Vector vector);
  void single(std::uint32_t instruction, bool swap);
  void multiple(std::uint32_t instruction);
  void coprocessor(std::uint32_t instruction);
};

} // namespace vitrine::devices

#include "devices/cpu/arm/arm.inl"
