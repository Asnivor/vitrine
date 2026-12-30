// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/melps4/ (melps4.cpp, melps4op.cpp, m58846.cpp)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as one C++ class template over
// the machine's pins (no virtual calls), a whole instruction at a time, with the timers counted in machine cycles;
// savestates go in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vitrine::devices {

// Mitsubishi's M58846, of the MELPS 4 family: four bits, 2K words of nine bits, 128 digits of memory and two timers.
//
// An instruction takes one machine cycle of six periods of the oscillator.
//
// Link is the machine around the chip, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t address);     // before each opcode's fetch
//   std::uint8_t read_port(int port);                  // what the machine puts on four pins (Port)
//   std::uint16_t read_d();                            // and on D
//   void write_port(int port, std::uint8_t lines);
//   void write_d(std::uint16_t lines);
//   void tick();                                       // a machine cycle goes by
template <class Link>
class Melps4 {
public:
  static constexpr int kPeriods = 6; // of the oscillator, to a machine cycle
  static constexpr std::size_t kRomWords = 0x800;
  static constexpr std::size_t kRomBytes = 2 * kRomWords; // in a file, the low byte of each word first
  // S has eight pins, U and the second timer's output T have one.
  enum Port : int { kSLow, kSHigh, kF, kG, kU, kK, kT };

  Melps4(Link& link, const std::vector<std::uint8_t>& rom) : link_(link) {
    if (rom.size() != kRomBytes) {
      throw std::runtime_error("The program for this chip has the wrong size.");
    }
    for (std::size_t word = 0; word < kRomWords; ++word) {
      rom_[word] = static_cast<std::uint16_t>((rom[2 * word] | rom[2 * word + 1] << 8) & 0x1FF);
    }
  }

  // The battery goes in.
  void power_on() {
    ram_.fill(0);
    stack_ = {};
    pointers_ = {};
    a_ = b_ = e_ = 0;
    timer1_ = timer2_ = reload_ = 0;
    pin_ = false;
    reset();
  }
  void reset() {
    pc_ = 0;
    opcode_ = previous_ = 0;
    chosen_ = 0;
    subroutine_ = saved_subroutine_ = false;
    indirect_ = false;
    skip_ = false;
    held_off_ = false;
    enabled_ = false;
    control_ = 0;
    asked_ = {};
    put_d(0);
    put_s(0);
    put(kF, 0);
    put(kG, 0);
    put(kU, 0);
    sounding_ = false;
    put(kT, 0);
  }

  // Carries out an instruction, or skips it, after an interrupt that waits.
  void step() {
    previous_ = opcode_;
    if (enabled_ && !held_off_ && !skip_) {
      if (asked_[kPin]) {
        interrupt(kPin);
      } else if (asked_[kTimer1] && (control_ & 1) != 0) {
        interrupt(kTimer1);
      }
    }
    held_off_ = false;
    fetched_at_ = pc_;
    link_.instruction_start(pc_);
    opcode_ = rom_[pc_];
    pc_ = static_cast<std::uint16_t>((pc_ & ~0x7Fu) | ((pc_ + 1u) & 0x7Fu)); // it stays in the page
    if (skip_) {
      // a page and the jump that it is for are skipped together
      if (opcode_ != kIndirect && (opcode_ & 0x1F0) != kPage) {
        skip_ = false;
        opcode_ = 0;
      }
    } else {
      execute();
    }
    cycle();
  }

  // The pin INT: its rising edge asks for an interrupt.
  void set_interrupt(bool high) {
    asked_[kPin] = asked_[kPin] || (high && !pin_);
    pin_ = high;
  }

  // ---- for the debugger ----
  [[nodiscard]] std::uint16_t peek_rom(std::uint16_t address) const { return rom_[address & (kRomWords - 1)]; }
  [[nodiscard]] std::uint16_t next_address() const { return pc_; }
  void set_next_address(std::uint16_t address) { pc_ = static_cast<std::uint16_t>(address & (kRomWords - 1)); }
  [[nodiscard]] std::uint16_t fetched_at() const { return fetched_at_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  void set_a(std::uint8_t value) { a_ = value & 0xF; }
  [[nodiscard]] std::uint8_t b() const { return b_; }
  void set_b(std::uint8_t value) { b_ = value & 0xF; }
  // Z, X and Y: where in the memory.
  [[nodiscard]] std::uint8_t data_pointer() const {
    const Pointer& here = pointers_[chosen_];
    return static_cast<std::uint8_t>(here.z << 6 | here.x << 4 | here.y);
  }
  void set_data_pointer(std::uint8_t value) {
    Pointer& here = pointers_[chosen_];
    here.z = value >> 6 & 1;
    here.x = value >> 4 & 3;
    here.y = value & 0xF;
  }
  [[nodiscard]] bool carry() const { return pointers_[chosen_].carry != 0; }
  void set_carry(bool carry) { pointers_[chosen_].carry = carry ? 1 : 0; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; } // a nibble to a byte

  void sync_state(emu::StateArchive& archive) {
    archive.section("melps4", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("stack", std::span(stack_));
      archive.sync("pc", pc_);
      archive.sync("fetched_at", fetched_at_);
      archive.sync("opcode", opcode_);
      archive.sync("previous", previous_);
      archive.sync("a", a_);
      archive.sync("b", b_);
      archive.sync("e", e_);
      archive.sync("chosen", chosen_);
      constexpr std::array<const char*, 2> kNames = {"pointer", "other_pointer"};
      for (std::size_t index = 0; index < pointers_.size(); ++index) {
        archive.section(kNames[index], 1, [&] {
          archive.sync("x", pointers_[index].x);
          archive.sync("y", pointers_[index].y);
          archive.sync("z", pointers_[index].z);
          archive.sync("carry", pointers_[index].carry);
        });
      }
      archive.sync("subroutine", subroutine_);
      archive.sync("saved_subroutine", saved_subroutine_);
      archive.sync("indirect", indirect_);
      archive.sync("page", page_);
      archive.sync("skip", skip_);
      archive.sync("held_off", held_off_);
      archive.sync("enabled", enabled_);
      archive.sync("pin", pin_);
      archive.sync("asked_pin", asked_[kPin]);
      archive.sync("asked_timer1", asked_[kTimer1]);
      archive.sync("asked_timer2", asked_[kTimer2]);
      archive.sync("control", control_);
      archive.sync("timer1", timer1_);
      archive.sync("timer2", timer2_);
      archive.sync("reload", reload_);
      archive.sync("sounding", sounding_);
      archive.sync("d", d_);
      archive.sync("s", s_);
      archive.sync("f", f_);
    });
    chosen_ &= 1;
  }

private:
  // What asks for an interrupt; the second timer only sets its flag.
  enum Source : std::size_t { kPin, kTimer1, kTimer2 };
  static constexpr std::uint16_t kIndirect = 0x001; // BA
  static constexpr std::uint16_t kPage = 0x070;     // SP
  static constexpr unsigned kPins = 0xFFF;          // of D
  static constexpr unsigned kInterruptPage = 1;
  static constexpr unsigned kSubroutinePage = 2; // and the one after it

  // Where in the memory, and the carry. There are two of these, and the program chooses.
  struct Pointer {
    std::uint8_t x = 0;
    std::uint8_t y = 0;
    std::uint8_t z = 0;
    std::uint8_t carry = 0;
  };

  void cycle() {
    if (++timer1_ == 127) {
      timer1_ = 0;
      asked_[kTimer1] = true;
    }
    if ((control_ & 8) != 0 && ++timer2_ == 0) {
      timer2_ = reload_;
      asked_[kTimer2] = true;
      sounding_ = !sounding_;
      put(kT, sounding_ ? 1 : 0);
    }
    link_.tick();
  }
  void interrupt(Source source) {
    enabled_ = false;
    asked_[source] = false;
    push();
    saved_subroutine_ = subroutine_;
    subroutine_ = false;
    pc_ = static_cast<std::uint16_t>(kInterruptPage << 7 | source * 2);
    cycle();
  }

  void push() {
    stack_[2] = stack_[1];
    stack_[1] = stack_[0];
    stack_[0] = pc_;
  }
  void pop() {
    pc_ = stack_[0];
    stack_[0] = stack_[1];
    stack_[1] = stack_[2];
  }

  [[nodiscard]] Pointer& at() { return pointers_[chosen_]; }
  [[nodiscard]] std::uint8_t& cell() { return ram_[data_pointer()]; }

  // ---- the ports ----
  void put(Port port, unsigned lines) { link_.write_port(port, static_cast<std::uint8_t>(lines)); }
  void put_s(unsigned value) {
    s_ = static_cast<std::uint8_t>(value);
    put(kSLow, value & 0xF);
    put(kSHigh, value >> 4 & 0xF);
  }
  void put_d(unsigned lines) {
    d_ = static_cast<std::uint16_t>(lines & kPins);
    link_.write_d(d_);
  }
  void put_one_d(bool high) {
    const unsigned pin = 1u << at().y;
    put_d(high ? d_ | pin : d_ & ~pin);
  }

  // ---- the instructions ----
  void next_y() {
    at().y = (at().y + 1) & 0xF;
    skip_ = at().y == 0;
  }
  void previous_y() {
    at().y = (at().y - 1) & 0xF;
    skip_ = at().y == 0xF;
  }
  void add_with_carry() {
    const unsigned sum = static_cast<unsigned>(a_) + cell() + at().carry;
    a_ = sum & 0xF;
    at().carry = sum > 0xF ? 1 : 0;
  }
  void jump(bool long_way) {
    held_off_ = true;
    unsigned page = pc_ >> 7;
    if (long_way) {
      subroutine_ = false;
      page = page_;
    } else if (subroutine_) {
      page = kSubroutinePage | (opcode_ >> 7 & 1);
    }
    unsigned to = page << 7 | (opcode_ & 0x7Fu);
    if (indirect_) {
      indirect_ = false;
      to = (to & ~0xFu) | a_;
    }
    pc_ = static_cast<std::uint16_t>(to & (kRomWords - 1));
  }
  void come_back() {
    held_off_ = true;
    subroutine_ = false;
    pop();
  }

  void execute() {
    if (opcode_ >= 0x100) { // BM and B
      const bool long_way = (previous_ & 0x1F0) == kPage;
      if (opcode_ < 0x180) {
        if (!subroutine_ || long_way) {
          push();
        }
        subroutine_ = true;
      }
      jump(long_way);
      return;
    }
    if (!execute_with_number(opcode_ & 0xFu) && !execute_with_bit(opcode_ & 3u) && !execute_on_registers()) {
      execute_on_pins();
    }
  }

  bool execute_with_number(unsigned number) {
    switch (opcode_ >> 4) {
    case 0x3: // SEY
      skip_ = at().y == number;
      return true;
    case 0x7: // SP
      held_off_ = true;
      page_ = static_cast<std::uint8_t>(number);
      return true;
    case 0xA: { // A, which says nothing of a carry when it adds 6
      const unsigned sum = a_ + number;
      skip_ = sum <= 0xF && number != 6;
      a_ = sum & 0xF;
      return true;
    }
    case 0xB: // LA; only the first of a row counts
      held_off_ = true;
      if ((previous_ & 0x1F0) != 0xB0) {
        a_ = static_cast<std::uint8_t>(number);
      }
      return true;
    case 0xC: // LXY, likewise
    case 0xD:
    case 0xE:
    case 0xF:
      held_off_ = true;
      if ((previous_ & 0x1C0) != 0xC0) {
        at().x = opcode_ >> 4 & 3;
        at().y = static_cast<std::uint8_t>(number);
      }
      return true;
    default:
      return false;
    }
  }

  // Those with a bit's number, or a file's, in the last two bits.
  bool execute_with_bit(unsigned which) {
    const unsigned bit = 1u << which;
    switch (opcode_ & 0x1FC) {
    case 0x20: // SZB
      skip_ = (cell() & bit) == 0;
      return true;
    case 0x4C: // SB
      cell() = static_cast<std::uint8_t>(cell() | bit);
      return true;
    case 0x58: // SZK
      skip_ = (link_.read_port(kK) & bit) == 0;
      return true;
    case 0x5C: // RB
      cell() = static_cast<std::uint8_t>(cell() & ~bit);
      return true;
    case 0x64: // TAM
      a_ = cell();
      at().x = static_cast<std::uint8_t>(at().x ^ which);
      return true;
    case 0x60: // XAM, XAMD and XAMI
    case 0x68:
    case 0x6C:
      std::swap(a_, cell());
      at().x = static_cast<std::uint8_t>(at().x ^ which);
      if ((opcode_ & 0xC) == 8) {
        previous_y();
      } else if ((opcode_ & 0xC) == 0xC) {
        next_y();
      }
      return true;
    default:
      return false;
    }
  }

  bool execute_on_registers() {
    switch (opcode_) {
    case 0x001: // BA
      held_off_ = true;
      indirect_ = true;
      break;
    case 0x002: // INY
      next_y();
      break;
    case 0x003: // DEY
      previous_y();
      break;
    case 0x004: // DI and EI
    case 0x005:
      held_off_ = true;
      enabled_ = (opcode_ & 1) != 0;
      break;
    case 0x009: // TABE, which Mitsubishi doesn't mention
      a_ = e_ & 0xF;
      b_ = e_ >> 4;
      break;
    case 0x00A: // AM
      a_ = (a_ + cell()) & 0xF;
      break;
    case 0x00C: // TYA
      at().y = a_;
      break;
    case 0x00F: // CMA
      a_ ^= 0xF;
      break;
    case 0x018: { // RL and RR, which Mitsubishi doesn't mention either
      const unsigned turned = static_cast<unsigned>(a_) << 1 | at().carry;
      a_ = turned & 0xF;
      at().carry = turned >> 4 & 1;
      break;
    }
    case 0x019: {
      const unsigned turned = a_ | static_cast<unsigned>(at().carry) << 4;
      a_ = turned >> 1 & 0xF;
      at().carry = turned & 1;
      break;
    }
    case 0x01A: // TEAB
      e_ = static_cast<std::uint8_t>(b_ << 4 | a_);
      break;
    case 0x01C: // TBA
      b_ = a_;
      break;
    case 0x01D: // TAY
      a_ = at().y;
      break;
    case 0x01E: // TAB
      a_ = b_;
      break;
    case 0x026: // SEAM
      skip_ = a_ == cell();
      break;
    case 0x02F: // SZC
      skip_ = at().carry == 0;
      break;
    case 0x040: // LCPS
    case 0x041:
      chosen_ = opcode_ & 1;
      break;
    case 0x043: // AMC
      add_with_carry();
      break;
    case 0x044: // RT
      come_back();
      break;
    case 0x045: // RTS
      come_back();
      skip_ = true;
      break;
    case 0x046: // RTI
      come_back();
      subroutine_ = saved_subroutine_;
      break;
    case 0x048: // RC and SC
    case 0x049:
      at().carry = opcode_ & 1;
      break;
    case 0x04A: // LZ
    case 0x04B:
      at().z = opcode_ & 1;
      break;
    case 0x053: // AMCS
      add_with_carry();
      skip_ = at().carry != 0;
      break;
    case 0x082: // SNZ1
      skip_ = std::exchange(asked_[kTimer1], false);
      break;
    case 0x083: // SNZ2
      skip_ = std::exchange(asked_[kTimer2], false);
      break;
    case 0x085: // T2AB
      timer2_ = reload_ = static_cast<std::uint8_t>(b_ << 4 | a_);
      break;
    case 0x086: // TVA
      control_ = a_;
      break;
    case 0x08A: // TAB2
      a_ = timer2_ & 0xF;
      b_ = timer2_ >> 4;
      break;
    default:
      return false;
    }
    return true;
  }

  // What isn't here either does nothing.
  void execute_on_pins() {
    switch (opcode_) {
    case 0x006: // RU and SU
    case 0x007:
      put(kU, opcode_ & 1u);
      break;
    case 0x00B: // OSE
      put_s(e_);
      break;
    case 0x010: // CLS
      put_s(0);
      break;
    case 0x011: // CLDS
      put_d(0);
      put_s(0);
      break;
    case 0x013: // CLD
      put_d(0);
      break;
    case 0x014: // RD and SD
    case 0x015:
      put_one_d((opcode_ & 1) != 0);
      break;
    case 0x01B: // OSAB
      put_s(static_cast<unsigned>(b_) << 4 | a_);
      break;
    case 0x02B: // SZD
      skip_ = (((d_ | link_.read_d()) & kPins) >> at().y & 1) == 0;
      break;
    case 0x054: // IAS, of the upper pins and of the lower
      a_ = static_cast<std::uint8_t>((s_ >> 4 | link_.read_port(kSHigh)) & 0xF);
      break;
    case 0x055:
      a_ = static_cast<std::uint8_t>((s_ | link_.read_port(kSLow)) & 0xF);
      break;
    case 0x057: // IAK
      a_ = link_.read_port(kK) & 0xF;
      break;
    case 0x081: // OFA
      f_ = a_;
      put(kF, a_);
      break;
    case 0x084: // OGA
      put(kG, a_);
      break;
    case 0x08C: // IAF
      a_ = static_cast<std::uint8_t>((f_ | link_.read_port(kF)) & 0xF);
      break;
    default:
      break;
    }
  }

  Link& link_;
  std::array<std::uint16_t, kRomWords> rom_{};
  std::array<std::uint8_t, 0x80> ram_{};
  std::array<std::uint16_t, 3> stack_{};
  std::uint16_t pc_ = 0;
  std::uint16_t fetched_at_ = 0;
  std::uint16_t opcode_ = 0;
  std::uint16_t previous_ = 0;
  std::uint8_t a_ = 0;
  std::uint8_t b_ = 0;
  std::uint8_t e_ = 0;
  std::array<Pointer, 2> pointers_{};
  std::uint8_t chosen_ = 0;
  bool subroutine_ = false; // short calls and jumps go to the pages 2 and 3
  bool saved_subroutine_ = false;
  bool indirect_ = false; // the next jump's last four bits come from A
  std::uint8_t page_ = 0;
  bool skip_ = false;
  bool held_off_ = false; // no interrupt before the next instruction
  bool enabled_ = false;
  bool pin_ = false;
  std::array<bool, 3> asked_{};
  std::uint8_t control_ = 0; // V: bit 0 lets the first timer interrupt, bit 3 starts the second
  std::uint8_t timer1_ = 0;
  std::uint8_t timer2_ = 0;
  std::uint8_t reload_ = 0;
  bool sounding_ = false;
  std::uint16_t d_ = 0;
  std::uint8_t s_ = 0;
  std::uint8_t f_ = 0;
};

} // namespace vitrine::devices
