// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol, hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/tms1000/ (tms1k_base, tms1000, tms1100, tms1400, tms0970 and tms0980)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The chips' differences and their decoders
// in one place; the TMS1000's and TMS1100's standard instructions are tables, not read from a chip's logic array.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

enum class Tms1000Model { Tms1000, Tms1100, Tms1400, Tms0970, Tms0980, Tms1700, Tms1200, Tms1370, Tms1000C, Tms1670 };

// How the chips differ.
struct Tms1000Traits {
  const char* name;
  int counter_bits;        // of the program counter: a page is 64 or 128 instructions
  int x_bits;              // of X, the RAM's upper address
  int call_levels;         // returns that are remembered
  std::size_t rom_size;    // instructions
  std::size_t ram_size;    // cells of four bits
  std::uint32_t r_mask;    // the R outputs there are
  bool nine_bits;          // of an instruction; else eight
  bool segment_array;      // the calculators' outputs: a segment is chosen, and the characters that have it light up
  bool programmed_decoder; // the instructions come from two logic arrays that must be given
  bool direct_memory;      // the TMS0980's sixteen cells beside the others
  bool half_files;         // the TMS1700's RAM ends in the middle of each file: Y's highest bit finds nothing
  bool lines_by_x;         // the R lines answer only while X is less than 4
};
[[nodiscard]] const Tms1000Traits& tms1000_traits(Tms1000Model model);

// The program counter's next value: it shifts left, and what comes in is 1 when its two highest bits are alike; all
// ones, and all ones but the highest, are the exceptions that let it pass through every value.
[[nodiscard]] constexpr std::uint16_t tms1000_next_counter(std::uint16_t counter, int bits) {
  const auto mask = static_cast<std::uint16_t>((1u << bits) - 1);
  const bool high = ((counter >> (bits - 1)) & 1) != 0;
  const bool next = ((counter >> (bits - 2)) & 1) != 0;
  bool in = high == next;
  if (counter == mask >> 1) {
    in = true;
  } else if (counter == mask) {
    in = false;
  }
  return static_cast<std::uint16_t>(((counter << 1) | (in ? 1 : 0)) & mask);
}

// What an instruction makes the chip do: the micro-instructions that prepare the adder and store its result, and the
// jobs that are wired in and that no customer could change. The names are Texas Instruments'.
struct Tms1000Instruction {
  enum class Source : std::uint8_t { Nothing, Inputs, Bit, Constant };

  // to the adder's P side
  static constexpr std::uint32_t kCkp = 1u << 0;
  static constexpr std::uint32_t kYtp = 1u << 1;
  static constexpr std::uint32_t kMtp = 1u << 2;
  static constexpr std::uint32_t kDmtp = 1u << 3;
  static constexpr std::uint32_t kNdmtp = 1u << 4;
  // to its N side
  static constexpr std::uint32_t kAtn = 1u << 5;
  static constexpr std::uint32_t kNatn = 1u << 6;
  static constexpr std::uint32_t kMtn = 1u << 7;
  static constexpr std::uint32_t k15Tn = 1u << 8;
  static constexpr std::uint32_t kCkn = 1u << 9;
  // the carry in, and what decides the status
  static constexpr std::uint32_t kCin = 1u << 10;
  static constexpr std::uint32_t kSss = 1u << 11;
  static constexpr std::uint32_t kNe = 1u << 12;
  static constexpr std::uint32_t kC8 = 1u << 13;
  static constexpr std::uint32_t kSse = 1u << 14;
  // where things go
  static constexpr std::uint32_t kAuta = 1u << 15;
  static constexpr std::uint32_t kAuty = 1u << 16;
  static constexpr std::uint32_t kStsl = 1u << 17;
  static constexpr std::uint32_t kCkm = 1u << 18;
  static constexpr std::uint32_t kSto = 1u << 19;
  static constexpr std::uint32_t kCme = 1u << 20;

  // the wired jobs
  static constexpr std::uint32_t kBranch = 1u << 0;
  static constexpr std::uint32_t kCall = 1u << 1;
  static constexpr std::uint32_t kReturn = 1u << 2;
  static constexpr std::uint32_t kFlow = kBranch | kCall | kReturn;
  static constexpr std::uint32_t kLoadPage = 1u << 3;          // LDP
  static constexpr std::uint32_t kComplementChapter = 1u << 4; // COMC
  static constexpr std::uint32_t kPageToChapter = 1u << 5;     // TPC
  static constexpr std::uint32_t kLoadX = 1u << 6;             // LDX
  static constexpr std::uint32_t kComplementX = 1u << 7;       // COMX
  static constexpr std::uint32_t kComplementXHigh = 1u << 8;   // COMX8
  static constexpr std::uint32_t kSetBit = 1u << 9;            // SBIT
  static constexpr std::uint32_t kResetBit = 1u << 10;         // RBIT
  static constexpr std::uint32_t kSetR = 1u << 11;             // SETR
  static constexpr std::uint32_t kResetR = 1u << 12;           // RSTR
  static constexpr std::uint32_t kToOutputs = 1u << 13;        // TDO
  static constexpr std::uint32_t kClearOutputs = 1u << 14;     // CLO
  static constexpr std::uint32_t kSetEndAroundCarry = 1u << 15;
  static constexpr std::uint32_t kResetEndAroundCarry = 1u << 16;
  static constexpr std::uint32_t kSetAddLatch = 1u << 17;
  static constexpr std::uint32_t kSetBranchLatch = 1u << 18;
  static constexpr std::uint32_t kExchangeDirect = 1u << 19; // XDA
  static constexpr std::uint32_t kPowerOff = 1u << 20;

  std::uint32_t micro = 0;
  std::uint32_t fixed = 0;
  Source source = Source::Nothing;
};

// The files that make one of the chips the one of a game. The arrays are texts (devices/logic/pla); those that the
// model doesn't have are left empty.
struct Tms1000Files {
  std::span<const std::uint8_t> rom; // a byte an instruction, or two, the high one first, for nine bits
  std::span<const std::uint8_t>
      output_array; // what TDO puts on the O outputs, or 32 bytes read from a chip; empty: they aren't used
  std::span<const std::uint8_t> instruction_array; // TMS0970 and TMS0980
  std::span<const std::uint8_t> micro_array;       // the same
  std::span<const std::uint8_t> segment_array;     // the same
  // What TDO puts on the O outputs for each of the 32 values, where that is known without the array's file.
  std::span<const std::uint16_t> outputs{};
};

// A chip as the factory made it for one customer: its program, decoded.
class Tms1000Program {
public:
  // Throws std::runtime_error for files that don't fit.
  Tms1000Program(Tms1000Model model, const Tms1000Files& files);

  [[nodiscard]] Tms1000Model model() const { return model_; }
  [[nodiscard]] const Tms1000Traits& traits() const { return tms1000_traits(model_); }

  [[nodiscard]] std::uint16_t opcode(std::uint16_t address) const { return rom_[address % rom_.size()]; }
  // With its branch latch set, a TMS0980's branches and calls can do something else at the same time.
  [[nodiscard]] const Tms1000Instruction& instruction(std::uint16_t opcode, bool branch_latch) const {
    return branch_latch && !latched_.empty() ? latched_[opcode] : instructions_[opcode];
  }
  [[nodiscard]] std::uint16_t output(std::uint8_t index) const { return outputs_[index % outputs_.size()]; }
  [[nodiscard]] std::uint16_t segment(std::uint8_t index) const { return segments_[index % segments_.size()]; }

private:
  void decode_standard();
  void decode_arrays(const Tms1000Files& files);

  Tms1000Model model_;
  std::vector<std::uint16_t> rom_;
  std::vector<Tms1000Instruction> instructions_;
  std::vector<Tms1000Instruction> latched_; // the same with the branch latch set, TMS0980 only
  std::array<std::uint16_t, 32> outputs_{};
  std::array<std::uint16_t, 8> segments_{};
};

// Texas Instruments' mnemonic and operand for an opcode.
[[nodiscard]] std::string disassemble_tms1000(Tms1000Model model, std::uint16_t opcode);

} // namespace vitrine::devices
