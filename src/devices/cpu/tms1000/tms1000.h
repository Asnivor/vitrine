// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol, hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/tms1000/ (tms1k_base, tms1000, tms1100, tms1400, tms0970 and tms0980)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as a C++ class template over
// the machine's pins (no virtual calls), a whole instruction at a time, one class for five chips; the standard
// instruction sets are tables of ours (tms1000_instructions.cpp), and savestates go in Vitrine's archive.

#pragma once

#include "devices/cpu/tms1000/tms1000_instructions.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Texas Instruments' four-bit processors with everything on one chip: the TMS1000, TMS1100 and TMS1400, and the
// calculator chips TMS0970 and TMS0980 that they came from.
//
// The program counter is a shift register with feedback, so that instructions which follow each other lie scattered
// over their page of 64 (128 in a TMS0980). Every instruction takes six periods of the oscillator: the next one is
// fetched while it is carried out. What an instruction does is made of micro-instructions that a logic array chooses,
// and which the customer could have changed; almost nobody did.
//
// Link is the machine around the chip, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t address);  // before each opcode's fetch: chapter, page and program counter
//   std::uint8_t read_k();                          // K1, K2, K4 and K8 (and K3 in bit 4, TMS0980 only)
//   void write_r(std::uint32_t lines);              // the R outputs, a bit each
//   void write_o(std::uint16_t lines);              // the O outputs
//   void power_off();                               // the TMS0980's OFF
template <class Link>
class Tms1000 {
public:
  Tms1000(Link& link, const Tms1000Program& program) : link_(link), program_(program), chip_(program.traits()) {}

  static constexpr int kPeriods = 6; // of the oscillator, for every instruction

  // The pin INIT: the RAM and the registers that aren't named keep what they had.
  void reset() {
    page_ = kNibble;
    page_buffer_ = kNibble;
    counter_ = 0;
    chapter_ = 0;
    chapter_buffer_ = 0;
    chapter_return_ = 0;
    end_around_carry_ = false;
    branch_latch_ = false;
    add_latch_ = false;
    status_ = false;
    call_latch_ = 0;
    lines_ = 0;
    link_.write_r(0);
    write_o(0);
  }
  // As the chip is when current first reaches it: the RAM comes up in no particular state, which is nought here.
  void power_on() {
    ram_.fill(0);
    accumulator_ = 0;
    x_ = 0;
    y_ = 0;
    return_ = 0;
    page_return_ = 0;
    status_latch_ = false;
    carry_out_ = false;
    reset();
  }

  void step() {
    const std::uint16_t address = next_address();
    link_.instruction_start(address);
    const std::uint16_t opcode = program_.opcode(address);
    const Tms1000Instruction& instruction = program_.instruction(opcode, branch_latch_);
    count();
    execute(opcode, instruction);
  }

  // The address in the ROM of the next instruction.
  [[nodiscard]] std::uint16_t next_address() const {
    return static_cast<std::uint16_t>((chapter_ << (chip_.counter_bits + 4)) | (page_ << chip_.counter_bits) |
                                      counter_);
  }

  [[nodiscard]] std::span<std::uint8_t> ram() { return std::span(ram_).first(chip_.ram_size); }
  [[nodiscard]] std::uint8_t accumulator() const { return accumulator_; }
  [[nodiscard]] std::uint8_t x() const { return x_; }
  [[nodiscard]] std::uint8_t y() const { return y_; }
  [[nodiscard]] bool status() const { return status_; }
  [[nodiscard]] bool status_latch() const { return status_latch_; }
  [[nodiscard]] std::uint32_t r_lines() const { return lines_ & chip_.r_mask; }
  [[nodiscard]] std::uint16_t o_lines() const { return outputs_; }

  void set_next_address(std::uint16_t address) {
    counter_ = static_cast<std::uint16_t>(address & counter_mask());
    page_ = static_cast<std::uint8_t>((address >> chip_.counter_bits) & kNibble);
    chapter_ = static_cast<std::uint8_t>((address >> (chip_.counter_bits + 4)) & 3);
    page_buffer_ = page_;
    chapter_buffer_ = chapter_;
  }
  void set_accumulator(std::uint8_t value) { accumulator_ = static_cast<std::uint8_t>(value & kNibble); }
  void set_x(std::uint8_t value) { x_ = static_cast<std::uint8_t>(value & x_mask()); }
  void set_y(std::uint8_t value) { y_ = static_cast<std::uint8_t>(value & kNibble); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("TMS1000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("counter", counter_);
      archive.sync("return", return_);
      archive.sync("page", page_);
      archive.sync("page_buffer", page_buffer_);
      archive.sync("page_return", page_return_);
      archive.sync("chapter", chapter_);
      archive.sync("chapter_buffer", chapter_buffer_);
      archive.sync("chapter_return", chapter_return_);
      archive.sync("call_latch", call_latch_);
      archive.sync("accumulator", accumulator_);
      archive.sync("x", x_);
      archive.sync("y", y_);
      archive.sync("status", status_);
      archive.sync("status_latch", status_latch_);
      archive.sync("carry_out", carry_out_);
      archive.sync("end_around_carry", end_around_carry_);
      archive.sync("add_latch", add_latch_);
      archive.sync("branch_latch", branch_latch_);
      archive.sync("lines", lines_);
      archive.sync("outputs", outputs_);
    });
  }

private:
  static constexpr std::uint8_t kNibble = 0x0F;
  using Do = Tms1000Instruction;

  [[nodiscard]] std::uint16_t counter_mask() const {
    return static_cast<std::uint16_t>((1u << chip_.counter_bits) - 1);
  }
  [[nodiscard]] static unsigned inverted(std::uint8_t value) { return ~unsigned{value} & kNibble; }
  [[nodiscard]] std::uint8_t x_mask() const { return static_cast<std::uint8_t>((1u << chip_.x_bits) - 1); }

  void count() { counter_ = tms1000_next_counter(counter_, chip_.counter_bits); }

  void branch(std::uint16_t opcode) {
    if (!status_) {
      return;
    }
    if (call_latch_ == 0 || chip_.call_levels > 1) {
      page_ = page_buffer_;
    }
    chapter_ = chapter_buffer_;
    counter_ = static_cast<std::uint16_t>(opcode & counter_mask());
  }

  void call(std::uint16_t opcode) {
    if (chip_.call_levels > 1) {
      call_deep(opcode);
      return;
    }
    if (!status_) {
      return;
    }
    const std::uint8_t page = page_;
    if (call_latch_ == 0) {
      call_latch_ = 1;
      return_ = counter_;
      page_ = page_buffer_;
      chapter_return_ = chapter_;
    }
    chapter_ = chapter_buffer_;
    page_buffer_ = page;
    counter_ = static_cast<std::uint16_t>(opcode & counter_mask());
  }
  // The TMS1400's and the TMS1000C's, whose returns are three registers deep.
  void call_deep(std::uint16_t opcode) {
    if (!status_) {
      page_buffer_ = page_;
      chapter_buffer_ = chapter_;
      return;
    }
    call_latch_ = static_cast<std::uint8_t>(((call_latch_ << 1) | 1) & ((1u << chip_.call_levels) - 1));
    return_ = (return_ << chip_.counter_bits) | counter_;
    counter_ = static_cast<std::uint16_t>(opcode & counter_mask());
    page_return_ = static_cast<std::uint16_t>((page_return_ << 4) | page_);
    page_ = page_buffer_;
    chapter_return_ = static_cast<std::uint8_t>((chapter_return_ << 2) | chapter_);
    chapter_ = chapter_buffer_;
  }

  void return_from_call() {
    if (chip_.call_levels > 1) {
      if ((call_latch_ & 1) != 0) {
        call_latch_ >>= 1;
        counter_ = static_cast<std::uint16_t>(return_ & counter_mask());
        return_ >>= chip_.counter_bits;
        page_ = static_cast<std::uint8_t>(page_return_ & kNibble);
        page_buffer_ = page_;
        page_return_ >>= 4;
        chapter_ = static_cast<std::uint8_t>(chapter_return_ & 3);
        chapter_buffer_ = chapter_;
        chapter_return_ >>= 2;
      }
      return;
    }
    if (call_latch_ != 0) {
      call_latch_ = 0;
      counter_ = static_cast<std::uint16_t>(return_ & counter_mask());
      chapter_ = chapter_return_;
    }
    add_latch_ = false;
    branch_latch_ = false;
    page_ = page_buffer_;
  }

  // What the bus called CKI carries: the K inputs, a constant, or the complement of one bit.
  [[nodiscard]] std::uint8_t constant_bus(Do::Source source, std::uint8_t constant) {
    switch (source) {
    case Do::Source::Inputs:
      return read_inputs();
    case Do::Source::Bit:
      return static_cast<std::uint8_t>((1u << (constant >> 2)) ^ kNibble);
    case Do::Source::Constant:
      return constant;
    case Do::Source::Nothing:
      break;
    }
    return 0;
  }
  [[nodiscard]] std::uint8_t read_inputs() {
    const std::uint8_t inputs = link_.read_k();
    const std::uint8_t third = (inputs & 0x10) != 0 ? 3 : 0; // K3 is K1 and K2 together
    return static_cast<std::uint8_t>((inputs & kNibble) | third);
  }

  void execute(std::uint16_t opcode, const Do& instruction) {
    const std::uint32_t fixed = instruction.fixed;
    const std::uint32_t micro = instruction.micro;
    if ((fixed & Do::kBranch) != 0) {
      branch(opcode);
    } else if ((fixed & Do::kCall) != 0) {
      call(opcode);
    } else if ((fixed & Do::kReturn) != 0) {
      return_from_call();
    }

    // An instruction's constant is written with its bits the other way round.
    const auto constant = static_cast<std::uint8_t>(((opcode & 1) << 3) | ((opcode & 2) << 1) | ((opcode & 4) >> 1) |
                                                    ((opcode & 8) >> 3));
    const std::uint8_t bus = constant_bus(instruction.source, constant);
    std::size_t cell = ram_address(x_, y_);
    const std::size_t direct = ram_address(static_cast<std::uint8_t>(x_ | (1u << (chip_.x_bits - 1))), y_);
    const std::uint8_t memory = ram_[cell];
    const std::uint8_t direct_memory = chip_.direct_memory ? ram_[direct] : std::uint8_t{0};

    // the adder's inputs
    unsigned n = 0;
    unsigned p = 0;
    n |= (micro & Do::k15Tn) != 0 ? kNibble : 0u;
    n |= (micro & Do::kAtn) != 0 ? accumulator_ : 0u;
    n |= (micro & Do::kNatn) != 0 ? inverted(accumulator_) : 0u;
    n |= (micro & Do::kCkn) != 0 ? bus : 0u;
    n |= (micro & Do::kMtn) != 0 ? memory : 0u;
    p |= (micro & Do::kCkp) != 0 ? bus : 0u;
    p |= (micro & Do::kMtp) != 0 ? memory : 0u;
    p |= (micro & Do::kYtp) != 0 ? y_ : 0u;
    p |= (micro & Do::kDmtp) != 0 ? direct_memory : 0u;
    p |= (micro & Do::kNdmtp) != 0 ? inverted(direct_memory) : 0u;
    const bool carry_in = (micro & Do::kCin) != 0 || ((micro & Do::kSss) != 0 && end_around_carry_);
    const unsigned sum = p + n + (carry_in ? 1 : 0);
    const bool carry = (sum & 0x10) != 0;

    bool status = true;
    status = status && ((micro & Do::kC8) == 0 || carry);
    status = status && ((micro & Do::kNe) == 0 || n != p);
    bool writes = false;
    std::uint8_t written = memory;
    if ((micro & Do::kCkm) != 0) {
      writes = true;
      written = bus;
    }
    if ((micro & Do::kSse) != 0) {
      end_around_carry_ = carry_out_ || (add_latch_ && carry);
    }
    carry_out_ = carry;
    if ((micro & Do::kSto) != 0 || ((micro & Do::kCme) != 0 && end_around_carry_ == add_latch_)) {
      writes = true;
      written = accumulator_;
    }

    if ((fixed & ~Do::kFlow) != 0) {
      if ((fixed & Do::kSetBit) != 0) {
        writes = true;
        written |= static_cast<std::uint8_t>(bus ^ kNibble);
      }
      if ((fixed & Do::kResetBit) != 0) {
        writes = true;
        written &= bus;
      }
      if ((fixed & Do::kExchangeDirect) != 0) {
        cell = direct;
      }
      do_fixed(fixed, constant);
    }

    status_ = status;
    if (writes) {
      ram_[cell] = chip_.half_files && (y_ & 8) != 0 ? std::uint8_t{0} : written;
    }
    if ((micro & Do::kAuta) != 0) {
      accumulator_ = static_cast<std::uint8_t>(sum & kNibble);
    }
    if ((micro & Do::kAuty) != 0) {
      y_ = static_cast<std::uint8_t>(sum & kNibble);
    }
    if ((micro & Do::kStsl) != 0) {
      status_latch_ = status_;
    }
  }

  void do_fixed(std::uint32_t fixed, std::uint8_t constant) {
    if ((fixed & Do::kSetR) != 0) {
      set_r();
    }
    if ((fixed & Do::kResetR) != 0) {
      lines_ &= ~(1u << r_index());
      link_.write_r(r_lines());
    }
    if ((fixed & Do::kToOutputs) != 0) {
      if (chip_.segment_array) {
        write_o(accumulator_ & 7);
        link_.write_r(r_lines());
      } else {
        write_o(static_cast<std::uint8_t>((status_latch_ ? 0x10 : 0) | accumulator_));
      }
    }
    if ((fixed & Do::kClearOutputs) != 0) {
      write_o(0);
    }
    if ((fixed & Do::kLoadX) != 0) {
      x_ = static_cast<std::uint8_t>(constant >> (4 - chip_.x_bits));
    }
    if ((fixed & Do::kComplementX) != 0) {
      x_ ^= chip_.direct_memory ? static_cast<std::uint8_t>(x_mask() >> 1) : x_mask();
    }
    if ((fixed & Do::kComplementXHigh) != 0) {
      x_ ^= static_cast<std::uint8_t>(1u << (chip_.x_bits - 1));
    }
    if ((fixed & Do::kLoadPage) != 0) {
      page_buffer_ = constant;
    }
    if ((fixed & Do::kComplementChapter) != 0) {
      chapter_buffer_ ^= 1;
    }
    if ((fixed & Do::kPageToChapter) != 0) {
      chapter_buffer_ = static_cast<std::uint8_t>(page_buffer_ & 3);
    }
    if ((fixed & Do::kSetEndAroundCarry) != 0) {
      end_around_carry_ = true;
    }
    if ((fixed & Do::kResetEndAroundCarry) != 0) {
      end_around_carry_ = false;
    }
    if ((fixed & Do::kSetAddLatch) != 0) {
      add_latch_ = true;
    }
    if ((fixed & Do::kSetBranchLatch) != 0) {
      branch_latch_ = true;
    }
    if ((fixed & Do::kPowerOff) != 0) {
      link_.power_off();
    }
  }

  void set_r() {
    if (chip_.segment_array) {
      // A digit's line goes on if every segment driven belongs to the character in the accumulator. The pins follow
      // with the next TDO.
      const bool lit = (program_.output(accumulator_) & outputs_) == outputs_;
      lines_ = (lines_ & ~(1u << y_)) | (lit ? 1u << y_ : 0u);
    } else {
      lines_ |= 1u << r_index();
      link_.write_r(r_lines());
    }
  }
  // The TMS1100's lines answer only while X is less than 4. The TMS1400 has no such rule: its games ask their buttons
  // and beep with X at 4 to 7.
  [[nodiscard]] unsigned r_index() const { return chip_.lines_by_x ? (((x_ >> 2) & 1u) << 4) | y_ : unsigned{y_}; }

  void write_o(std::uint8_t index) {
    outputs_ = chip_.segment_array ? program_.segment(index) : program_.output(index);
    link_.write_o(outputs_);
  }

  [[nodiscard]] std::size_t ram_address(std::uint8_t x, std::uint8_t y) const {
    std::size_t address = (static_cast<std::size_t>(x) << 4) | y;
    if (chip_.direct_memory && address >= kDirectMemory) {
      address = kDirectMemory | y; // the TMS0980's sixteen cells beside the others
    }
    return address & (kRamCells - 1);
  }

  static constexpr std::size_t kRamCells = 256;
  static constexpr std::size_t kDirectMemory = 0x80;

  Link& link_;
  const Tms1000Program& program_;
  const Tms1000Traits& chip_;

  std::array<std::uint8_t, kRamCells> ram_{};
  std::uint16_t counter_ = 0;
  std::uint32_t return_ = 0;
  std::uint8_t page_ = 0;
  std::uint8_t page_buffer_ = 0;
  std::uint16_t page_return_ = 0;
  std::uint8_t chapter_ = 0;
  std::uint8_t chapter_buffer_ = 0;
  std::uint8_t chapter_return_ = 0;
  std::uint8_t call_latch_ = 0;
  std::uint8_t accumulator_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  bool status_ = false;
  bool status_latch_ = false;
  bool carry_out_ = false;
  bool end_around_carry_ = false;
  bool add_latch_ = false;
  bool branch_latch_ = false;
  std::uint32_t lines_ = 0;
  std::uint16_t outputs_ = 0;
};

} // namespace vitrine::devices
