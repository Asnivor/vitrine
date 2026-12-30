// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6805/m6805_processor.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The parts in which Motorola's 6805 microcontrollers differ, for M6805's second parameter.
struct Hmos6805 {
  static constexpr bool kHc = false;
  static constexpr std::uint16_t kAddressMask = 0x7ff;
  static constexpr std::uint8_t kStackTop = 0x7f;
  static constexpr std::uint8_t kStackBottom = 0x60;
};
struct Hc05 {
  static constexpr bool kHc = true; // with MUL, STOP and WAIT, and its own cycles
  static constexpr std::uint16_t kAddressMask = 0x1fff;
  static constexpr std::uint8_t kStackTop = 0xff;
  static constexpr std::uint8_t kStackBottom = 0xc0;
};

// The processor of Motorola's 6805 microcontrollers, HMOS and HC05 (README.md). The microcontroller is a `Bus`:
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   void spend(int cycles);              // time passes, before what the instruction does is seen
//   std::uint16_t pending_vector() const; // of the interrupt that is asked for, or 0
template <class Bus, class Kind>
class M6805 : public M6805Processor<M6805<Bus, Kind>> {
  using Processor = M6805Processor<M6805>;
  friend Processor;

public:
  explicit M6805(Bus& bus) : bus_(bus) {}

  void reset(std::uint16_t vector) { this->reset_registers(vector); }

  // Runs one instruction, or takes an interrupt, or lets a little time pass while the processor waits for one.
  // `software` is SWI's vector.
  void step(std::uint16_t software) {
    constexpr int kWaitCycles = 2;
    constexpr int kInterruptCycles = Kind::kHc ? 10 : 11;
    software_ = software;
    const std::uint16_t vector = bus_.pending_vector();
    if (vector != 0 && (waiting_ || !masked_)) {
      waiting_ = false;
      if (!masked_) {
        bus_.spend(kInterruptCycles);
        this->take_interrupt(vector);
        return;
      }
    }
    if (waiting_) {
      bus_.spend(kWaitCycles);
      return;
    }
    const std::uint8_t opcode = this->fetch();
    bus_.spend(kCycles[opcode]);
    this->execute(opcode);
  }

  void sync_state(emu::StateArchive& archive) { this->sync_registers(archive); }

private:
  using Processor::masked_;
  using Processor::waiting_;
  static constexpr bool kIsHc05 = Kind::kHc;
  static constexpr std::uint8_t kStackTop = Kind::kStackTop;
  static constexpr std::uint8_t kStackBottom = Kind::kStackBottom;
  static constexpr std::uint16_t kAddressMask = Kind::kAddressMask;

  // Cycles for each opcode. Those that aren't instructions take 2.
  static constexpr std::array<std::uint8_t, 256> kHcCycles = {
      5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, // 0x: BRSET and BRCLR
      5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, // 1x: BSET and BCLR
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, // 2x: the branches
      5, 2, 2, 5, 5, 2, 5, 5, 5, 5, 5, 2, 5, 4, 2, 5, // 3x: read, change and write, direct
      3, 2, 11, 3, 3, 2, 3, 3, 3, 3, 3, 2, 3, 3, 2, 3, // 4x: A
      3, 2, 2, 3, 3, 2, 3, 3, 3, 3, 3, 2, 3, 3, 2, 3, // 5x: X
      6, 2, 2, 6, 6, 2, 6, 6, 6, 6, 6, 2, 6, 5, 2, 6, // 6x: indexed with a byte
      5, 2, 2, 5, 5, 2, 5, 5, 5, 5, 5, 2, 5, 4, 2, 5, // 7x: indexed
      9, 6, 2, 10, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, // 8x
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, // 9x
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 6, 2, 2, // Ax: immediate
      3, 3, 3, 3, 3, 3, 3, 4, 3, 3, 3, 3, 2, 5, 3, 4, // Bx: direct
      4, 4, 4, 4, 4, 4, 4, 5, 4, 4, 4, 4, 3, 6, 4, 5, // Cx: extended
      5, 5, 5, 5, 5, 5, 5, 6, 5, 5, 5, 5, 4, 7, 5, 6, // Dx: indexed with a word
      4, 4, 4, 4, 4, 4, 4, 5, 4, 4, 4, 4, 3, 6, 4, 5, // Ex: indexed with a byte
      3, 3, 3, 3, 3, 3, 3, 4, 3, 3, 3, 3, 2, 5, 3, 4, // Fx: indexed
  };
  static constexpr std::array<std::uint8_t, 256> kHmosCycles = {
      10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, // 0x: BRSET and BRCLR
      7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, // 1x: BSET and BCLR
      4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, // 2x: the branches
      6, 2, 2, 6, 6, 2, 6, 6, 6, 6, 6, 2, 6, 6, 2, 6, // 3x: read, change and write, direct
      4, 2, 2, 4, 4, 2, 4, 4, 4, 4, 4, 2, 4, 4, 2, 4, // 4x: A
      4, 2, 2, 4, 4, 2, 4, 4, 4, 4, 4, 2, 4, 4, 2, 4, // 5x: X
      7, 2, 2, 7, 7, 2, 7, 7, 7, 7, 7, 2, 7, 7, 2, 7, // 6x: indexed with a byte
      6, 2, 2, 6, 6, 2, 6, 6, 6, 6, 6, 2, 6, 6, 2, 6, // 7x: indexed
      9, 6, 2, 11, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, // 8x
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, // 9x
      2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 8, 2, 2, // Ax: immediate
      4, 4, 4, 4, 4, 4, 4, 5, 4, 4, 4, 4, 3, 7, 4, 5, // Bx: direct
      5, 5, 5, 5, 5, 5, 5, 6, 5, 5, 5, 5, 4, 8, 5, 6, // Cx: extended
      6, 6, 6, 6, 6, 6, 6, 7, 6, 6, 6, 6, 5, 9, 6, 7, // Dx: indexed with a word
      5, 5, 5, 5, 5, 5, 5, 6, 5, 5, 5, 5, 4, 8, 5, 6, // Ex: indexed with a byte
      4, 4, 4, 4, 4, 4, 4, 5, 4, 4, 4, 4, 3, 7, 4, 5, // Fx: indexed
  };
  static constexpr const std::array<std::uint8_t, 256>& kCycles = Kind::kHc ? kHcCycles : kHmosCycles;

  [[nodiscard]] std::uint8_t read(std::uint16_t address) { return bus_.read(address & kAddressMask); }
  void write(std::uint16_t address, std::uint8_t value) { bus_.write(address & kAddressMask, value); }
  [[nodiscard]] std::uint16_t software_vector() const { return software_; }
  [[nodiscard]] static constexpr bool interrupt_pin() { return true; }

  Bus& bus_;
  std::uint16_t software_ = 0;
};

} // namespace vitrine::devices
