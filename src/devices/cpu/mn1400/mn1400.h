// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/mn1400/mn1400base.cpp, mn1400.cpp and mn1400op.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Rewritten for Vitrine as a template on the
// machine.

#pragma once

#include "devices/logic/pla/berkeley_pla.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

enum class Mn1400Model {
  Mn1400, // 1 KB of program and 64 digits of memory
  Mn1405, // twice of both
};

// Which of the chip's pads have a pin. The small package has fewer.
struct Mn1400Pins {
  std::uint16_t c = 0xFFF;
  std::uint8_t d = 0xFF;                                      // of DO0 up
  std::array<std::uint8_t, 8> d_pads{0, 1, 2, 3, 4, 5, 6, 7}; // the pad behind each of them
};
// The package with 28 pins has C5 to C9, and four pins of D.
inline constexpr Mn1400Pins kMn1400SmallPackage{0x3E0, 0x0F, {1, 2, 3, 5, 0, 0, 0, 0}};

// Matsushita's MN1400 and MN1405, 4-bit controllers of 1977 with inputs A and B, two sense pins, and outputs C, D and
// E. D goes through a logic array.
//
// The machine gives:
//
//   std::uint8_t a_in();
//   std::uint8_t b_in();
//   std::uint8_t sense_in();              // SNS0 and SNS1
//   void c_out(std::uint16_t value);
//   void d_out(std::uint8_t value);
//   void e_out(std::uint8_t value);
//   void instruction(std::uint16_t pc);   // before each, for debugging
template <class Link>
class Mn1400 {
public:
  static constexpr std::size_t kMostRam = 0x80;

  Mn1400(Link link, Mn1400Model model, const Mn1400Pins& pins) : link_(link), model_(model), pins_(pins) {}

  [[nodiscard]] static constexpr std::size_t rom_bytes(Mn1400Model model) {
    return model == Mn1400Model::Mn1400 ? 0x400 : 0x800;
  }
  // `rom` has rom_bytes() and has to outlive this.
  void set_rom(std::span<const std::uint8_t> rom) { rom_ = rom; }
  // Five inputs, eight outputs.
  void set_outputs(BerkeleyPla outputs) { outputs_ = std::move(outputs); }

  void reset() {
    pc_ = 0;
    status_ = 0;
    counting_ = false;
    put_c(0);
    put_d(0);
    link_.e_out(0);
  }

  // One instruction. Returns its cycles, which are three clocks each.
  int step() {
    link_.instruction(pc_);
    const std::uint16_t from = pc_;
    const std::uint8_t opcode = fetch();
    cycles_ = 1;
    if (has_argument(opcode)) {
      const std::uint8_t argument = fetch();
      ++cycles_;
      jump(opcode, argument, from);
    } else {
      at_ = static_cast<std::uint8_t>(((x_ << 4) | y_) & ram_mask());
      execute(opcode);
    }
    return cycles_;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("mn1400", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("stack0", stack_[0]);
      archive.sync("stack1", stack_[1]);
      archive.sync("stack_top", stack_top_);
      archive.sync("pc", pc_);
      archive.sync("c", c_);
      archive.sync("a", a_);
      archive.sync("x", x_);
      archive.sync("y", y_);
      archive.sync("status", status_);
      archive.sync("counter", counter_);
      archive.sync("counting", counting_);
    });
  }

  [[nodiscard]] static constexpr bool has_argument(std::uint8_t opcode) {
    return (opcode & 0xF8) == 0x38 || (opcode & 0xF0) == 0x40 || (opcode & 0xF0) == 0xE0;
  }

  [[nodiscard]] std::span<std::uint8_t> ram() { return std::span(ram_).first(std::size_t{ram_mask()} + 1); }
  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t x() const { return x_; }
  [[nodiscard]] std::uint8_t y() const { return y_; }
  [[nodiscard]] std::uint8_t status() const { return status_; } // bit 0 zero, bit 1 carry, bit 2 the program's own
  void set_pc(std::uint16_t value) { pc_ = static_cast<std::uint16_t>(value & rom_mask()); }
  void set_a(std::uint8_t value) { a_ = value & kDigit; }
  void set_x(std::uint8_t value) { x_ = value & kDigit; }
  void set_y(std::uint8_t value) { y_ = value & kDigit; }
  void set_status(std::uint8_t value) { status_ = value & (kZero | kCarry | kOwn); }

private:
  static constexpr std::uint8_t kDigit = 0x0F;
  static constexpr std::uint8_t kZero = 1;
  static constexpr std::uint8_t kCarry = 2;
  static constexpr std::uint8_t kOwn = 4; // PS, which is also the array's fifth input

  [[nodiscard]] std::uint16_t rom_mask() const { return static_cast<std::uint16_t>(rom_bytes(model_) - 1); }
  [[nodiscard]] std::uint8_t ram_mask() const { return model_ == Mn1400Model::Mn1400 ? 0x3F : 0x7F; }

  std::uint8_t fetch() {
    const std::uint8_t byte = rom_[pc_];
    pc_ = static_cast<std::uint16_t>((pc_ + 1) & rom_mask());
    return byte;
  }
  [[nodiscard]] std::uint8_t memory() const { return ram_[at_]; }
  void set_memory(int value) { ram_[at_] = static_cast<std::uint8_t>(value & kDigit); }

  void put_c(int value) {
    c_ = static_cast<std::uint16_t>(value & pins_.c);
    link_.c_out(c_);
  }
  void put_d(std::uint8_t digit) {
    constexpr std::array<int, 8> kPadOfOutput = {1, 3, 2, 4, 0, 5, 6, 7};
    const std::uint32_t driven = ~outputs_.read(static_cast<std::uint32_t>(((status_ & kOwn) << 2) | digit));
    unsigned pads = 0;
    for (std::size_t output = 0; output < kPadOfOutput.size(); ++output) {
      pads |= (driven >> output & 1u) << kPadOfOutput[output];
    }
    unsigned pins = 0;
    for (std::size_t pin = 0; pin < pins_.d_pads.size(); ++pin) {
      pins |= (pads >> pins_.d_pads[pin] & 1u) << pin;
    }
    link_.d_out(static_cast<std::uint8_t>(pins & pins_.d));
  }

  void set_flag(std::uint8_t flag, bool on) {
    status_ = static_cast<std::uint8_t>(on ? status_ | flag : status_ & ~flag);
  }
  void test(int value) { set_flag(kZero, (value & kDigit) == 0); }
  void test_with_carry(int value) {
    test(value);
    set_flag(kCarry, (value & 0x10) != 0);
  }
  void load(int value) {
    a_ = static_cast<std::uint8_t>(value & kDigit);
    test(a_);
  }
  void load_with_carry(int value) {
    test_with_carry(value);
    a_ = static_cast<std::uint8_t>(value & kDigit);
  }
  void move_y(int by) {
    y_ = static_cast<std::uint8_t>((y_ + by) & kDigit);
    test(y_);
  }

  void jump(std::uint8_t opcode, std::uint8_t argument, std::uint16_t from) {
    const bool wanted = (opcode & 1) != 0;
    // a branch stays in the page that its own first byte is in
    const auto close = static_cast<std::uint16_t>((from & 0xFF00) | argument);
    switch (opcode & 0xF8) {
    case 0x38: // BS0, BS1 and their opposites
      if (((link_.sense_in() & (opcode >> 1) & 3) != 0) == wanted) {
        pc_ = close;
      }
      break;
    case 0x40: // JMP
    case 0x48: // CAL
      if ((opcode & 8) != 0) {
        stack_[stack_top_] = pc_;
        stack_top_ ^= 1;
      }
      pc_ = static_cast<std::uint16_t>((((opcode & 7) << 8) | argument) & rom_mask());
      break;
    default: // on any of the flags
      if (((status_ & (opcode >> 1) & 7) != 0) == wanted) {
        pc_ = close;
      }
      break;
    }
  }

  void execute(std::uint8_t opcode) {
    const int constant = opcode & kDigit;
    switch (opcode >> 4) {
    case 0x0:
      on_memory(opcode);
      break;
    case 0x1:
      on_pins(opcode);
      break;
    case 0x2:
      on_flags(opcode);
      break;
    case 0x3: // LX
      x_ = opcode & 7;
      break;
    case 0x5: // LI
      load(constant);
      break;
    case 0x6: // LY
      y_ = opcode & kDigit;
      break;
    case 0x7: // ANDI
      load(a_ & constant);
      break;
    case 0x8: // AI
      load_with_carry(a_ + constant);
      break;
    case 0x9: // CI
      test_with_carry(a_ + (constant ^ kDigit) + 1);
      break;
    case 0xA: // CY
      test(y_ ^ constant);
      break;
    case 0xB: // SM
      ++cycles_;
      set_memory(memory() | constant);
      break;
    case 0xC: // RM
      ++cycles_;
      set_memory(memory() & ~constant);
      break;
    case 0xD: // TB
      test(a_ & constant);
      break;
    default: // OTIE
      link_.e_out(opcode & kDigit);
      break;
    }
  }

  void on_memory(std::uint8_t opcode) {
    switch (opcode) {
    case 0x01: // TAX
      x_ = a_;
      break;
    case 0x02: // TYA
      load(y_);
      break;
    case 0x03: // TAY
      y_ = a_;
      break;
    case 0x04: // AND
      load(a_ & memory());
      break;
    case 0x05: // OR
      load(a_ | memory());
      break;
    case 0x06: // XOR
      load(a_ ^ memory());
      break;
    case 0x07: // A
      load_with_carry(a_ + memory() + ((status_ & kCarry) != 0 ? 1 : 0));
      break;
    case 0x08: // CPL
      load(a_ ^ kDigit);
      break;
    case 0x09: // C
      test_with_carry((a_ ^ kDigit) + memory() + 1);
      break;
    case 0x0A: // ST
      set_memory(a_);
      break;
    case 0x0B: // STIC
      ++cycles_;
      set_memory(a_);
      move_y(1);
      break;
    case 0x0C: // STDC
      ++cycles_;
      set_memory(a_);
      move_y(-1);
      break;
    case 0x0D: // L
      load(memory());
      break;
    case 0x0E: // LIC
      ++cycles_;
      load(memory());
      move_y(1);
      break;
    case 0x0F: // LDC
      ++cycles_;
      load(memory());
      move_y(-1);
      break;
    default: // NOP
      break;
    }
  }

  void on_pins(std::uint8_t opcode) {
    switch (opcode) {
    case 0x10: // OTE
      link_.e_out(a_);
      break;
    case 0x11: // OTMD
      put_d(memory());
      break;
    case 0x12: // OTD
      put_d(a_);
      break;
    case 0x13: // CCO
      put_c(0);
      break;
    case 0x14: // INA
      load(link_.a_in());
      break;
    case 0x15: // INB
      load(link_.b_in());
      break;
    case 0x16: // RCO
      put_c(c_ & ~(1 << y_));
      break;
    case 0x17: // SCO
      put_c(c_ | (1 << y_));
      break;
    case 0x18: // TACL
      counter_ = static_cast<std::uint8_t>((counter_ & 0xF0) | a_);
      break;
    case 0x19: // TACU
      counter_ = static_cast<std::uint8_t>((counter_ & kDigit) | (a_ << 4));
      break;
    case 0x1A: // TCAL
      load(counter_);
      break;
    case 0x1B: // TCAU
      load(counter_ >> 4);
      break;
    case 0x1C: // DC
      counting_ = false;
      break;
    case 0x1D: // EC
      counting_ = true;
      break;
    case 0x1E: // SL
      load_with_carry(a_ + a_);
      break;
    default: // RET
      stack_top_ ^= 1;
      pc_ = stack_[stack_top_];
      break;
    }
  }

  void on_flags(std::uint8_t opcode) {
    if (opcode < 0x28) { // LD and STD, straight from and to the first four digits
      at_ = opcode & 3;
      if (opcode < 0x24) {
        load(memory());
      } else {
        set_memory(a_);
      }
      return;
    }
    switch (opcode) {
    case 0x28: // RC
      set_flag(kCarry, false);
      break;
    case 0x29: // RP
      set_flag(kOwn, false);
      break;
    case 0x2A: // SC
      set_flag(kCarry, true);
      break;
    case 0x2B: // SP
      set_flag(kOwn, true);
      break;
    case 0x2C: // ICY
      move_y(1);
      break;
    case 0x2D: // DCY
      move_y(-1);
      break;
    default: { // ICM and DCM
      const int next = memory() + (opcode == 0x2E ? 1 : kDigit);
      ++cycles_;
      set_memory(next);
      test_with_carry(next);
      break;
    }
    }
  }

  Link link_;
  Mn1400Model model_;
  Mn1400Pins pins_;
  std::span<const std::uint8_t> rom_;
  BerkeleyPla outputs_;
  std::array<std::uint8_t, kMostRam> ram_{};
  std::array<std::uint16_t, 2> stack_{};
  std::uint8_t stack_top_ = 0;
  std::uint16_t pc_ = 0;
  std::uint16_t c_ = 0;
  std::uint8_t a_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t counter_ = 0;
  bool counting_ = false; // the pin that it counts isn't here
  std::uint8_t at_ = 0;   // the digit of this instruction
  int cycles_ = 0;
};

} // namespace vitrine::devices
