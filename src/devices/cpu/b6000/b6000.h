// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/rw5000/ (rw5000base, b5000, b5000op, b6000 and b6100)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as a C++ class template over
// the chip's pins (no virtual calls), one class for the two chips, with savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace vitrine::devices {

enum class B6000Model {
  B6000, // 512 bytes of program and 45 cells of memory
  B6100, // 896 and 48
};

// The next place in a page of 64, for the program counter's lower six bits, which are a shift register with feedback.
[[nodiscard]] constexpr std::uint16_t b6000_next_place(std::uint16_t place) {
  const int feedback = ((place & 0x3E) == 0 ? 1 : 0) ^ (((place >> 1) ^ place) & 1);
  return static_cast<std::uint16_t>(((place >> 1) & 0x1F) | (feedback << 5));
}

// Rockwell's four-bit processors for Mattel's first electronic games, with the program and memory on the chip.
//
// An instruction takes four periods of the
// oscillator, and some begin their work in one and finish it in the next, side by side with the instruction there: a
// jump or a return is preceded by the instruction after it, which is skipped unless it is a TL; and a new RAM address
// is not always there at once. An instruction that skips the next still spends its time.
//
// The segment pins remember: TKBS adds a digit's segments to those that are driven, until KSEG or a new strobe.
//
// Link is the machine around the chip, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t address);
//   std::uint8_t read_kb();                       // KB1 to KB4
//   std::uint8_t read_din();                      // DIN1 to DIN4
//   void write_strobes(std::uint16_t lines);      // STR0 to STR8
//   void write_segments(std::uint16_t lines);     // SEG1 on, from bit 0
//   void write_speaker(bool level);
template <class Link>
class B6000 {
public:
  B6000(Link& link, B6000Model model, std::span<const std::uint8_t> program) : link_(link), model_(model) {
    if (program.size() != program_size(model)) {
      throw std::runtime_error("The program doesn't have the size of this chip's.");
    }
    constexpr std::size_t kGap = 0x300; // the B6100's last page of 128 lies at the end of the space
    for (std::size_t index = 0; index < program.size(); ++index) {
      rom_[index < kGap ? index : index + 0x80] = program[index];
    }
  }

  static constexpr int kPeriods = 4; // of the oscillator, for every instruction
  [[nodiscard]] static constexpr std::size_t program_size(B6000Model model) {
    return model == B6000Model::B6000 ? 0x200 : 0x380;
  }

  // The power switch: these games have no other way to begin again.
  void power_on() {
    ram_.fill(0);
    counter_ = is_b6100() ? 0 : 0x1C0;
    return_ = counter_;
    opcode_ = 0;
    accumulator_ = 0;
    lower_ = 0;
    upper_ = 0;
    address_ = 0;
    carry_ = false;
    in_subroutine_ = false;
    skip_ = false;
    jump_step_ = 0;
    return_step_ = 0;
    segments_ = 0;
    link_.write_segments(0);
    link_.write_strobes(0);
    link_.write_speaker(false);
  }

  void step() {
    const std::uint8_t previous_opcode = opcode_;
    const std::uint16_t previous_counter = counter_;
    const std::uint8_t previous_lower = lower_;
    const std::uint8_t previous_upper = upper_;
    const bool previous_carry = carry_;
    link_.instruction_start(counter_);
    opcode_ = rom_[counter_];
    count();
    lower_waits_ = false;
    upper_waits_ = false;
    if (skip_ && !is_long_jump(opcode_)) {
      skip_ = false;
      opcode_ = 0;
    } else {
      skip_ = false;
      execute(previous_opcode);
    }
    if (is_b6100() && carry_ != previous_carry) {
      link_.write_speaker(carry_);
    }
    if (jump_step_ != 0) {
      jump(previous_opcode, previous_counter);
    }
    if (return_step_ != 0) {
      go_back();
    }
    address_ = static_cast<std::uint8_t>(((upper_waits_ ? previous_upper : upper_) << 4) |
                                         (lower_waits_ ? previous_lower : lower_));
  }

  [[nodiscard]] std::uint16_t next_address() const { return counter_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::uint8_t accumulator() const { return accumulator_; }
  [[nodiscard]] std::uint8_t ram_address() const { return address_; }
  [[nodiscard]] bool carry() const { return carry_; }
  [[nodiscard]] std::uint8_t peek_rom(std::uint16_t address) const { return rom_[address % rom_.size()]; }

  void set_next_address(std::uint16_t address) {
    counter_ = static_cast<std::uint16_t>(address & (is_b6100() ? 0x3FF : 0x1FF));
    skip_ = false;
    jump_step_ = 0;
    return_step_ = 0;
  }
  void set_accumulator(std::uint8_t value) { accumulator_ = static_cast<std::uint8_t>(value & kNibble); }
  void set_carry(bool carry) { carry_ = carry; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("B6000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("counter", counter_);
      archive.sync("return", return_);
      archive.sync("opcode", opcode_);
      archive.sync("accumulator", accumulator_);
      archive.sync("lower", lower_);
      archive.sync("upper", upper_);
      archive.sync("address", address_);
      archive.sync("carry", carry_);
      archive.sync("in_subroutine", in_subroutine_);
      archive.sync("skip", skip_);
      archive.sync("jump_step", jump_step_);
      archive.sync("return_step", return_step_);
      archive.sync("segments", segments_);
    });
  }

private:
  static constexpr std::uint8_t kNibble = 0x0F;
  static constexpr std::uint16_t kInPage = 0x3F;

  [[nodiscard]] bool is_b6100() const { return model_ == B6000Model::B6100; }
  [[nodiscard]] bool is_long_jump(std::uint8_t opcode) const {
    return (opcode & 0xF8) == 0x30 || (is_b6100() && (opcode & 0xFC) == 0x38);
  }
  [[nodiscard]] bool sets_address(std::uint8_t opcode) const { // LB and ATB: of several in a row only the first counts
    return (opcode & 0xF0) == 0x20 || (opcode & 0xFC) == 0x3C || opcode == 0x77 ||
           (is_b6100() && (opcode & 0xFC) == 0x1C);
  }

  void count() {
    counter_ = static_cast<std::uint16_t>((counter_ & ~kInPage) |
                                          b6000_next_place(static_cast<std::uint16_t>(counter_ & kInPage)));
  }
  void go_to(unsigned page, unsigned place) {
    const std::uint16_t mask = is_b6100() ? 0x3FF : 0x1FF;
    counter_ = static_cast<std::uint16_t>(((page << 6) | (place & kInPage)) & mask);
  }

  // Cells there aren't read as nought.
  [[nodiscard]] bool fitted(std::uint8_t address) const {
    const int place = address & kNibble;
    return place < 11 || (place == 11 && (is_b6100() || address < 0x10));
  }
  [[nodiscard]] std::uint8_t cell() const { return ram_[address_]; }
  void store(unsigned value) {
    if (fitted(address_)) {
      ram_[address_] = static_cast<std::uint8_t>(value & kNibble);
    }
  }
  // A change of the RAM's file to or from 0 comes an instruction late.
  void set_upper(int upper) {
    const auto wanted = static_cast<std::uint8_t>(upper & 3);
    upper_waits_ = (wanted != 0) != (upper_ != 0);
    upper_ = wanted;
  }

  void execute(std::uint8_t previous) {
    switch (opcode_ >> 4) {
    case 0x4: // LAX
      accumulator_ = static_cast<std::uint8_t>(~opcode_ & kNibble);
      return;
    case 0x6:
      if (opcode_ == 0x6F) { // READ
        add((is_b6100() ? link_.read_kb() : ~link_.read_kb()) & kNibble);
      } else { // ADX
        add(~opcode_ & kNibble);
      }
      return;
    case 0x8:
    case 0x9:
    case 0xA:
    case 0xB:
    case 0xC:
    case 0xD:
    case 0xE:
    case 0xF: // TRA
      jump_step_ = 1;
      return;
    default:
      break;
    }
    switch (opcode_ & 0xFC) {
    case 0x04: // TDIN
      skip_ = ((link_.read_din() >> ((opcode_ - 1) & 3)) & 1) != 0;
      return;
    case 0x08: // TM
      skip_ = ((cell() >> (opcode_ & 3)) & 1) == 0;
      return;
    case 0x10: // SM
      store(cell() | (1u << (opcode_ & 3)));
      return;
    case 0x14: // RSM
      store(cell() & ~(1u << (opcode_ & 3)));
      return;
    case 0x18: // RET
      return_step_ = 1;
      return;
    case 0x1C:
      if (is_b6100()) {
        load_address(previous, 11);
      }
      return;
    case 0x20:
      load_address(previous, 7);
      return;
    case 0x24:
      load_address(previous, 10);
      return;
    case 0x28:
      load_address(previous, 9);
      return;
    case 0x2C:
      load_address(previous, 8);
      return;
    case 0x3C:
      load_address(previous, 0);
      return;
    case 0x30:
    case 0x34:
      long_jump();
      return;
    case 0x38:
      if (is_b6100()) {
        long_jump();
      } else if (opcode_ == 0x39) { // RSC
        carry_ = false;
      } else if (opcode_ == 0x3B) { // SC
        carry_ = true;
      }
      return;
    case 0x50: // LDA
      accumulator_ = cell();
      set_upper(opcode_ ^ upper_);
      return;
    case 0x54: // EXC x,+1
      exchange();
      move_lower(1);
      skip_ = (lower_ & 7) == 0;
      return;
    case 0x58: // EXC x,0
      exchange();
      return;
    case 0x5C: // EXC x,-1
      exchange();
      move_lower(-1);
      skip_ = lower_ == kNibble;
      return;
    case 0x70: // ADD
      add_cell();
      return;
    case 0x78: // COMP
      accumulator_ ^= kNibble;
      return;
    case 0x7C: // TAM
      skip_ = accumulator_ == cell();
      return;
    default:
      execute_alone(previous);
      return;
    }
  }

  void execute_alone(std::uint8_t previous) {
    switch (opcode_) {
    case 0x01: // TC
      skip_ = carry_;
      break;
    case 0x02: // TKB
      skip_ = (link_.read_kb() & kNibble) != 0;
      break;
    case 0x03: // TKBS
      segments_ |= digit(cell());
      link_.write_segments(segments_);
      if (!is_b6100()) {
        link_.write_speaker(carry_);
      }
      break;
    case 0x0C: // SC
    case 0x0D: // RSC
      if (is_b6100()) {
        carry_ = opcode_ == 0x0C;
      }
      break;
    case 0x74: // KSEG
      clear_segments();
      break;
    case 0x76: // ATBZ
      clear_segments();
      link_.write_strobes(static_cast<std::uint16_t>((1u << accumulator_) & 0x1FF));
      break;
    case 0x77: // ATB
      if (!sets_address(previous)) {
        lower_ = accumulator_;
        lower_waits_ = true;
      }
      break;
    default:
      break;
    }
  }

  void clear_segments() {
    segments_ = 0;
    link_.write_segments(0);
  }
  void load_address(std::uint8_t previous, std::uint8_t lower) {
    if (!sets_address(previous)) {
      lower_ = lower;
      set_upper(opcode_);
    }
  }
  void move_lower(int by) {
    lower_ = static_cast<std::uint8_t>((lower_ + by) & kNibble);
    lower_waits_ = true;
  }
  void exchange() {
    const std::uint8_t kept = accumulator_;
    accumulator_ = cell();
    store(kept);
    set_upper(opcode_ ^ upper_);
  }
  // Adds, and skips the next instruction unless there is a carry; the carry's own flag stays as it was.
  void add(int value) {
    const int sum = accumulator_ + value;
    skip_ = sum <= kNibble;
    accumulator_ = static_cast<std::uint8_t>(sum & kNibble);
  }
  void add_cell() {
    const bool with_carry = (opcode_ & 2) == 0;
    const int sum = accumulator_ + cell() + (with_carry && carry_ ? 1 : 0);
    if (with_carry) {
      carry_ = sum > kNibble;
    }
    if ((opcode_ & 1) != 0) {
      skip_ = sum <= kNibble;
    }
    accumulator_ = static_cast<std::uint8_t>(sum & kNibble);
  }

  void long_jump() {
    go_to(opcode_ & kNibble, counter_);
    return_ = static_cast<std::uint16_t>((counter_ & ~kInPage) | (return_ & kInPage));
  }
  // TRA: the instruction after it is skipped, and then the jump is made; the first of two kinds, outside a subroutine,
  // is a call of one.
  void jump(std::uint8_t opcode, std::uint16_t place) {
    if (jump_step_ == 1) {
      skip_ = true;
      jump_step_ = 2;
      return;
    }
    jump_step_ = 0;
    const bool second_kind = (opcode & 0x40) != 0;
    if (!in_subroutine_ && !second_kind) {
      in_subroutine_ = true;
      return_ = static_cast<std::uint16_t>((return_ & ~kInPage) | (place & kInPage));
    }
    if (in_subroutine_) {
      const unsigned page = is_b6100() ? 15 : 0;
      go_to(page ^ (second_kind ? 1u : 0u), counter_);
    }
    go_to(static_cast<unsigned>(counter_ >> 6), opcode);
  }
  void go_back() {
    if (return_step_ == 1) {
      skip_ = true;
      return_step_ = 2;
      return;
    }
    return_step_ = 0;
    counter_ = return_;
    in_subroutine_ = false;
  }

  // The segments a to g from bit 0, and the B6100's three more.
  [[nodiscard]] std::uint16_t digit(std::uint8_t value) const {
    static constexpr std::array<std::uint16_t, 16> kB6000 = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                                                             0x7F, 0x6F, 0,    0,    0,    0x20, 0x40, 0};
    static constexpr std::array<std::uint16_t, 16> kB6100 = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D,  0x07,
                                                             0x7F, 0x6F, 0x70, 0x46, 0,    0x80, 0x100, 0x200};
    return (is_b6100() ? kB6100 : kB6000)[value & kNibble];
  }

  Link& link_;
  B6000Model model_;
  std::array<std::uint8_t, 0x400> rom_{};
  std::array<std::uint8_t, 0x40> ram_{};
  std::uint16_t counter_ = 0;
  std::uint16_t return_ = 0;
  std::uint8_t opcode_ = 0;
  std::uint8_t accumulator_ = 0;
  std::uint8_t lower_ = 0; // of the RAM's address
  std::uint8_t upper_ = 0;
  std::uint8_t address_ = 0; // as the RAM sees it
  bool lower_waits_ = false; // within an instruction
  bool upper_waits_ = false;
  bool carry_ = false;
  bool in_subroutine_ = false;
  bool skip_ = false;
  std::uint8_t jump_step_ = 0;
  std::uint8_t return_step_ = 0;
  std::uint16_t segments_ = 0;
};

} // namespace vitrine::devices
