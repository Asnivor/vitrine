// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/cops1/cops1base.cpp, mm5799.cpp and mm5799op.cpp (BSD-3-Clause)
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

// What National set in a customer's chip.
struct Mm5799Options {
  bool twelve_digits = false; // the memory is 8 rows of 12 digits, not 4 of 16 and 4 of 8
  std::uint8_t lb_10 = 0;     // the digit that LB 10 stands for
};

// The place that a page's counter goes to after `place`: the low six bits are a shift register.
[[nodiscard]] constexpr std::uint16_t mm5799_next_place(std::uint16_t place) {
  const unsigned feed = ((place & 0x3E) == 0 ? 1u : 0u) ^ (((place >> 1) ^ place) & 1u);
  return static_cast<std::uint16_t>((place >> 1) | (feed << 5));
}

// National Semiconductor's MM5799 (also MM4799), a 4-bit controller of 1977 and the first of the COPS: 1.5 KB of
// program, 96 digits of memory, two places to return to, and an array that turns a digit into the bars of a figure.
//
// The machine gives:
//
//   std::uint8_t k_in();                 // the four K pins
//   bool inb_in();
//   std::uint8_t f_in(std::uint8_t f);   // the four F pins, of which the chip holds `f`
//   bool do3_in(bool held);              // DO3, likewise
//   bool si_in();
//   void digits_out(std::uint8_t value); // DO1 to DO4
//   void segments_out(std::uint8_t value); // Sa to Sg from bit 0, and Sp
//   void f_out(std::uint8_t value);
//   void blank_out(bool level);          // BLK, low for the cycle after the digits change
//   void instruction(std::uint16_t pc);  // before each, for debugging
template <class Link>
class Mm5799 {
public:
  static constexpr std::size_t kRomBytes = 0x600;
  static constexpr std::size_t kRamDigits = 0x80; // of which 96 are there
  static constexpr std::uint16_t kPcMask = 0x7FF;

  Mm5799(Link link, const Mm5799Options& options) : link_(link), options_(options) {}

  // `rom` has kRomBytes and has to outlive this.
  void set_rom(std::span<const std::uint8_t> rom) { rom_ = rom; }
  // Four inputs, seven outputs.
  void set_figures(BerkeleyPla figures) { figures_ = std::move(figures); }

  // The power-on circuit. It leaves the memory and most registers as they were.
  void reset() {
    opcode_ = 0;
    pc_ = 0;
    skip_ = false;
    blanked_ = false;
    f_ = 0;
    digits_ = 0;
    link_.blank_out(true);
    link_.f_out(0);
    link_.digits_out(0);
    link_.segments_out(0);
  }

  // One instruction, or one that is skipped. Returns its cycles, which are four clocks each.
  int step() {
    if (blanked_) {
      blanked_ = false;
      link_.blank_out(true);
    }
    if (opcode_ == kBtd) {
      blanked_ = true;
      link_.blank_out(false);
    }
    if (!skip_) {
      link_.instruction(pc_);
    }
    const std::uint8_t previous = opcode_;
    opcode_ = fetch();
    int cycles = 1;
    std::uint8_t argument = 0;
    if (has_argument(opcode_)) {
      argument = fetch();
      ++cycles;
    }
    if (skip_) {
      skip_ = false;
      opcode_ = 0;
    } else {
      execute(previous, argument);
    }
    return cycles;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("mm5799", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("stack0", stack_[0]);
      archive.sync("stack1", stack_[1]);
      archive.sync("pc", pc_);
      archive.sync("opcode", opcode_);
      archive.sync("a", a_);
      archive.sync("h", h_);
      archive.sync("b", b_);
      archive.sync("carry", carry_);
      archive.sync("skip", skip_);
      archive.sync("serial", serial_);
      archive.sync("f", f_);
      archive.sync("digits", digits_);
      archive.sync("blanked", blanked_);
    });
  }

  // Beyond the program, and in the gap of its addresses, there is nothing: 0.
  [[nodiscard]] std::uint8_t rom_byte(std::uint16_t address) const {
    constexpr std::uint16_t kGap = 0x200;
    constexpr std::uint16_t kGapEnd = 0x400;
    if (address >= kGap && address < kGapEnd) {
      return 0;
    }
    return rom_[address < kGap ? address : std::size_t{address} - (kGapEnd - kGap)];
  }
  [[nodiscard]] static constexpr bool has_argument(std::uint8_t opcode) {
    return opcode == kLbl || opcode == kLdf || (opcode & 0xF0) == kLg;
  }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t h() const { return h_; }
  [[nodiscard]] std::uint8_t b() const { return b_; }
  [[nodiscard]] bool carry() const { return carry_; }
  void set_pc(std::uint16_t value) { pc_ = value & kPcMask; }
  void set_a(std::uint8_t value) { a_ = value & kDigit; }
  void set_h(std::uint8_t value) { h_ = value & kDigit; }
  void set_b(std::uint8_t value) { b_ = value & kPlace; }
  void set_carry(bool value) { carry_ = value; }

private:
  static constexpr std::uint8_t kDigit = 0x0F;
  static constexpr std::uint8_t kPlace = 0x7F;
  static constexpr std::uint8_t kRow = 0x70;
  static constexpr std::uint16_t kPagePlaces = 0x3F;
  static constexpr std::uint16_t kSubroutines = 0x780; // the two pages at the end, which calls reach
  static constexpr std::uint8_t kBtd = 0x25;
  static constexpr std::uint8_t kLbl = 0x13;
  static constexpr std::uint8_t kLdf = 0x33;
  static constexpr std::uint8_t kLg = 0x60;

  std::uint8_t fetch() {
    const std::uint8_t byte = rom_byte(pc_);
    pc_ = static_cast<std::uint16_t>((pc_ & ~kPagePlaces) | mm5799_next_place(pc_ & kPagePlaces));
    // the serial register shifts with every cycle
    serial_ = static_cast<std::uint8_t>((serial_ >> 1) | (link_.si_in() ? 8 : 0));
    return byte;
  }

  // ---- memory ----
  // Where a digit is, or -1 for one that isn't there.
  [[nodiscard]] int digit_at() const {
    constexpr int kFirstOfTwelve = 4;
    constexpr int kShortRows = 0x40;
    if (options_.twelve_digits) {
      return (b_ & kDigit) >= kFirstOfTwelve ? b_ : -1;
    }
    return b_ < kShortRows ? b_ : b_ & 0x77;
  }
  [[nodiscard]] std::uint8_t memory() const {
    const int at = digit_at();
    return at < 0 ? std::uint8_t{0} : ram_[static_cast<std::size_t>(at)];
  }
  void set_memory(unsigned value) {
    if (const int at = digit_at(); at >= 0) {
      ram_[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(value & kDigit);
    }
  }
  void set_digit(int digit) { b_ = static_cast<std::uint8_t>((b_ & kRow) | (digit & kDigit)); }

  // ---- control ----
  void call(std::uint16_t to) {
    stack_[1] = stack_[0];
    stack_[0] = pc_;
    pc_ = to;
  }
  void give_back() {
    pc_ = stack_[0];
    stack_[0] = stack_[1];
  }
  void long_go(std::uint8_t argument) {
    const auto to = static_cast<std::uint16_t>(((~unsigned{opcode_} << 7) & 0x780) | ((argument >> 1) & 0x40) |
                                               (argument & kPagePlaces));
    if ((argument & 0x40) == 0) {
      call(to);
    } else {
      pc_ = to;
    }
  }

  void segments(unsigned bars) { link_.segments_out(static_cast<std::uint8_t>((bars & 0x7F) | (carry_ ? 0 : 0x80))); }

  void add_x() {
    const int x = opcode_ & kDigit;
    const int sum = a_ + x;
    constexpr int kDecimal = 6; // the correction of a decimal sum, which never skips
    skip_ = sum < 0x10 && x != kDecimal;
    a_ = sum & kDigit;
  }
  void exchange() {
    const std::uint8_t a = a_;
    a_ = memory();
    set_memory(a);
    b_ ^= opcode_ & 0x30;
  }
  void set_flags(std::uint8_t argument) {
    const unsigned given = ~unsigned{argument};
    for (unsigned pin = 0; pin < 4; ++pin) {
      if ((given >> (pin * 2 + 1) & 1) != 0) {
        const auto bit = static_cast<std::uint8_t>(1u << pin);
        f_ = static_cast<std::uint8_t>((given >> (pin * 2) & 1) != 0 ? f_ | bit : f_ & ~bit);
      }
    }
    link_.f_out(f_);
  }

  void execute(std::uint8_t previous, std::uint8_t argument) {
    if (opcode_ >= 0xC0) { // GO, which leaves the last page for the one before
      const int page = (pc_ & kSubroutines) == kSubroutines ? pc_ & ~0x7F : pc_ & ~kPagePlaces;
      pc_ = static_cast<std::uint16_t>(page | (opcode_ & kPagePlaces));
    } else if (opcode_ >= 0x80) { // CALL, which in the last two pages forgets where from
      const auto to = static_cast<std::uint16_t>(0x7C0 | (opcode_ & kPagePlaces));
      if ((pc_ & kSubroutines) == kSubroutines) {
        pc_ = to;
      } else {
        call(to);
      }
    } else if (opcode_ >= 0x70) { // LM
      set_memory(opcode_);
      set_digit(b_ + 1);
    } else if (opcode_ >= 0x60) {
      long_go(argument);
    } else if (opcode_ > 0x50) {
      add_x();
    } else if (opcode_ == 0x50) { // ATB
      set_digit(a_);
    } else if (opcode_ >= 0x40) {
      on_bit();
    } else if ((opcode_ & kDigit) >= 0x0A) {
      load_b(previous);
    } else if ((opcode_ & kDigit) >= 0x06) {
      on_digit();
    } else {
      on_registers(argument);
    }
  }

  void load_b(std::uint8_t previous) {
    if (previous < 0x40 && (previous & kDigit) >= 0x0A) {
      return; // of several in a row only the first counts
    }
    const int x = opcode_ & kDigit;
    b_ = static_cast<std::uint8_t>((opcode_ & 0x30) | (x == 0x0A ? options_.lb_10 : x));
  }

  void on_digit() {
    switch (opcode_ & kDigit) {
    case 0x6: // MTA
      a_ = memory();
      b_ ^= opcode_ & 0x30;
      break;
    case 0x7: // EXC
      exchange();
      break;
    case 0x8: // EXC-
      exchange();
      set_digit(b_ - 1);
      skip_ = (b_ & kDigit) == kDigit;
      break;
    default: { // EXC+
      constexpr int kThirteen = 13;
      exchange();
      set_digit(b_ + 1);
      skip_ = (b_ & kDigit) == 0 || (b_ & kDigit) == kThirteen;
      break;
    }
    }
  }

  void on_bit() {
    switch (opcode_) {
    case 0x40: // RET
      give_back();
      break;
    case 0x41: // RETS
      give_back();
      skip_ = true;
      break;
    case 0x43: // BTA
      a_ = b_ & kDigit;
      break;
    case 0x4D: // TC
      skip_ = !carry_;
      break;
    case 0x44:
    case 0x45:
    case 0x46:
    case 0x47: // TM
      skip_ = (memory() >> (opcode_ & 3) & 1) == 0;
      break;
    case 0x49: // SM
      set_memory(memory() | 1u);
      break;
    case 0x4E:
      set_memory(memory() | 2u);
      break;
    case 0x4F:
      set_memory(memory() | 4u);
      break;
    case 0x4A:
      set_memory(memory() | 8u);
      break;
    case 0x48: // RSM
      set_memory(memory() & ~1u);
      break;
    case 0x4C:
      set_memory(memory() & ~2u);
      break;
    case 0x4B:
      set_memory(memory() & ~4u);
      break;
    default: // 42
      set_memory(memory() & ~8u);
      break;
    }
  }

  void on_registers(std::uint8_t argument) {
    switch (opcode_) {
    case 0x01: { // HXBR
      const std::uint8_t h = h_;
      h_ = b_ >> 4;
      b_ = static_cast<std::uint8_t>(((h << 4) & kRow) | (b_ & kDigit));
      break;
    }
    case 0x02: { // ADD, whose carry is a decimal one
      constexpr int kTen = 10;
      const int sum = a_ + memory() + (carry_ ? 1 : 0);
      carry_ = sum >= kTen;
      a_ = sum & kDigit;
      skip_ = !carry_;
      break;
    }
    case 0x03: // SC
      carry_ = true;
      break;
    case 0x04:
    case 0x14:
    case 0x24: // TF
      skip_ = (link_.f_in(f_) >> (opcode_ >> 4) & 1) == 0;
      break;
    case 0x05: // TIR
      skip_ = !link_.do3_in((digits_ & 4) != 0);
      break;
    case 0x10: // DSPA: A and H as they are
      segments(((a_ >> 3) & 1u) | ((a_ >> 1) & 2u) | ((a_ << 1) & 4u) | ((a_ << 3) & 8u) | ((h_ << 2) & 0x10u) |
               ((h_ << 4) & 0x20u) | ((h_ << 6) & 0x40u));
      break;
    case 0x11: // DSPS: A as a figure
      segments(~figures_.read((a_ + 1u) & kDigit));
      break;
    case 0x12: // AD
      a_ = (a_ + memory()) & kDigit;
      break;
    case kLbl:
      b_ = argument & kPlace;
      break;
    case 0x15: // TKB
      skip_ = (link_.k_in() & kDigit) != 0;
      break;
    case 0x20: // COMP
      a_ ^= kDigit;
      break;
    case 0x21: // AXO
      std::swap(a_, serial_);
      break;
    case 0x22: { // SUB
      const int difference = (a_ ^ kDigit) + memory() + (carry_ ? 1 : 0);
      carry_ = difference > kDigit;
      a_ = difference & kDigit;
      skip_ = carry_;
      break;
    }
    case 0x23: // RSC
      carry_ = false;
      break;
    case kBtd:
      digits_ = ~b_ & kDigit;
      link_.digits_out(digits_);
      break;
    case 0x30: // 0TA
      a_ = 0;
      break;
    case 0x31: // HXA
      std::swap(a_, h_);
      break;
    case 0x32: // TAM
      skip_ = a_ == memory();
      break;
    case kLdf:
      set_flags(argument);
      break;
    case 0x34: // READ
      a_ = link_.k_in() & kDigit;
      break;
    case 0x35: // TIN
      skip_ = !link_.inb_in();
      break;
    default: // NOP
      break;
    }
  }

  Link link_;
  Mm5799Options options_;
  std::span<const std::uint8_t> rom_;
  BerkeleyPla figures_;
  std::array<std::uint8_t, kRamDigits> ram_{};
  std::array<std::uint16_t, 2> stack_{};
  std::uint16_t pc_ = 0;
  std::uint8_t opcode_ = 0;
  std::uint8_t a_ = 0;
  std::uint8_t h_ = 0;
  std::uint8_t b_ = 0; // the row above, the digit below
  std::uint8_t serial_ = 0;
  std::uint8_t f_ = 0;
  std::uint8_t digits_ = 0;
  bool carry_ = false;
  bool skip_ = false;
  bool blanked_ = false; // BLK is low
};

} // namespace vitrine::devices
