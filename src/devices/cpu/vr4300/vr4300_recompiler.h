// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VR4300's recompiler: included by vr4300.h, and part of it. It has the state of the interpreter and gives the same
// state after every instruction, clocks included; see cpu/recompiler/README.md.

#pragma once

#include "devices/cpu/recompiler/code_memory.h"
#include "devices/cpu/recompiler/emitter.h"
#include "devices/cpu/recompiler/register_cache.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

template <class Link>
class Vr4300;

// The processor's code cache is emulated with what is in it, so code is made from lines of that cache: a Unit is a line
// with these words at this address, and the code of the blocks that begin in it. Each line of the cache has the number
// of its unit while that is known. A program that changes its code gets other words into the cache, and so another
// unit; nobody has to watch the memory.
template <class Link>
class Vr4300Recompiler {
  using Cpu = Vr4300<Link>;
  using Emitter = recompiler::Emitter;
  using Operand = recompiler::Operand;
  using Jump = recompiler::Jump;
  using Label = recompiler::Label;
  using Size = recompiler::Size;
  using Math = recompiler::Math;
  using When = recompiler::When;
  using Width = recompiler::Width;
  using Cache = recompiler::RegisterCache;

public:
  explicit Vr4300Recompiler(Cpu& cpu);

  [[nodiscard]] bool available() const { return enter_ != nullptr; }
  // Goes on from the processor's pc: some blocks, or instructions by the interpreter.
  void run();
  // A line of the code cache has another label, or other words.
  void line_changed(std::size_t line) { lines_[line] = 0; }
  // The same addresses may lead elsewhere, or instructions may do something else.
  void forget_lines() { lines_.fill(0); }

private:
  static constexpr std::size_t kCodeBytes = std::size_t{96} << 20;
  static constexpr std::uint32_t kUnits = 0x8000;
  static constexpr std::uint32_t kBuckets = 0x8000;
  static constexpr std::size_t kMostInstructions = 64;
  static constexpr std::size_t kMostWaysOut = 256;
  static constexpr std::uint32_t kMostClocks = 192;

  // Why a block came back.
  enum Reason : std::uint8_t {
    kNext, // go on at pc
    kStep, // the interpreter is to do the instruction at pc
    kNear, // the next event is too close for a block
    kDone, // the state is all there already, perhaps in a delay slot
  };
  // The registers that a block keeps in the host's, after the 32 of the program.
  enum Guest : std::uint8_t { kLo = 32, kHi, kGuests };

  struct Unit {
    std::uint64_t address = 1; // of the line, as the program sees it; 1 is nobody's
    std::uint32_t physical = 0;
    std::uint32_t context = 0;
    std::uint32_t next = 0;                // in its bucket
    std::array<std::uint32_t, 3> unused{}; // to 128 bytes
    std::array<std::uint32_t, 8> words{};
    std::array<const void*, 8> entries{};
  };
  static constexpr int kUnitShift = 7;
  static_assert(sizeof(Unit) == 1U << kUnitShift);

  struct Instruction {
    std::uint32_t word = 0;
    std::uint32_t unit = 0;
  };
  // A way out of a block, written after its last instruction.
  struct WayOut {
    enum class Kind : std::uint8_t { kInterpret, kLeave };
    Kind kind = Kind::kLeave;
    Jump from;
    Label back;
    Cache::Changed changed{};
    std::uint64_t pc = 0;
    std::uint32_t word = 0;
    std::uint32_t before = 0; // clocks of the block that aren't in the state yet
    std::uint32_t after = 0;  // the same when it goes on
    std::uint32_t rest = 0;   // the most that the block takes from there
    int loaded = -1;          // the register that changes
    bool in_slot = false;
    std::uint64_t slot_next = 0; // after a delay slot, or 1 where it is in jump_to_
    Reason reason = kNext;
  };

  static std::intptr_t one(Cpu* cpu, std::intptr_t word, std::intptr_t pc, std::intptr_t rest);
  static std::intptr_t one_in_slot(Cpu* cpu, std::intptr_t word, std::intptr_t pc, std::intptr_t rest);

  // An instruction of the floating-point unit: 0, with nothing done, if there is an exception.
  template <int kFormat>
  static std::intptr_t float_now(Cpu* cpu, std::intptr_t word);

  void make_frame();
  void drop_all();
  // The number of the unit for a line with these words, a new one if need be. 0 if there is no more room.
  std::uint32_t find_unit(std::uint64_t address, std::uint32_t physical, std::span<const std::uint32_t> words);
  // Makes the unit of the line that pc is in known; reads the line if it isn't in the cache. False if the interpreter
  // is to go on.
  bool enter_line();
  // The same for the line of any address. Without `fill`, only if the line is in the cache.
  bool know_line(std::uint64_t pc, bool fill);
  const void* compile(std::uint32_t unit);
  [[nodiscard]] bool idles() const;
  void gather(std::uint32_t unit);

  // What an instruction is to the block.
  enum class Class : std::uint8_t {
    kPlain,
    kBranch,
    kEnd, // the interpreter does it, and the block is over before
  };
  [[nodiscard]] Class classify(std::uint32_t word) const;
  [[nodiscard]] static std::uint32_t own_clocks(std::uint32_t word);

  // ---- one block ----
  void translate(std::uint32_t word);
  void special(std::uint32_t word);
  void floating_point(std::uint32_t word);
  void branch(std::size_t index);
  void delay_slot(std::size_t index, std::uint64_t next);
  void load(std::uint32_t word);
  void store(std::uint32_t word);
  // The place of the data in the cache's words, in the third scratch register, or the interpreter does it all.
  void find_data(std::uint32_t word, unsigned bytes, int loaded, const Cache::Changed& before);
  void interpret(std::uint32_t word);
  void interpret_if(Jump jump, std::uint32_t word, int loaded = -1);
  void line_guard(std::size_t index, Reason reason);
  void go_to(std::uint64_t target);
  void go_to_register();
  void leave(Reason reason, std::uint64_t pc);
  void add_clocks(std::uint32_t clocks);
  WayOut& way_out(typename WayOut::Kind kind, Jump jump);
  void write_way_out(const WayOut& way);
  void call_one(const WayOut& way);
  void set_register(unsigned index, std::uint64_t value);
  void extend(Operand to, Operand from) { emitter_.move(Size::kS32, to, from); }

  // ---- shorthands ----
  [[nodiscard]] static Operand number(std::uint64_t value) {
    return Emitter::number(static_cast<std::intptr_t>(value));
  }
  [[nodiscard]] static Operand t(int index) { return Emitter::scratch(index); }
  template <class T>
  [[nodiscard]] Operand state(const T& member) const {
    return Emitter::at(Emitter::saved(0), distance(member));
  }
  template <class T>
  [[nodiscard]] std::intptr_t distance(const T& member) const {
    return reinterpret_cast<const char*>(&member) - reinterpret_cast<const char*>(&cpu_);
  }
  [[nodiscard]] static unsigned rs(std::uint32_t w) { return w >> 21 & 31; }
  [[nodiscard]] static unsigned rt(std::uint32_t w) { return w >> 16 & 31; }
  [[nodiscard]] static unsigned rd(std::uint32_t w) { return w >> 11 & 31; }
  // A register to read; the first one is a number.
  [[nodiscard]] Operand source(unsigned index) {
    return index == 0 ? number(0) : registers_.read(static_cast<int>(index));
  }

  Cpu& cpu_;
  recompiler::CodeMemory memory_{kCodeBytes};
  Emitter emitter_;
  std::array<std::intptr_t, kGuests> places_{};
  Cache registers_;
  recompiler::Frame enter_ = nullptr;
  const void* leave_ = nullptr;   // with the reason in the first scratch register
  const void* missing_ = nullptr; // there is no block at pc

  std::array<std::uint32_t, 512> lines_{}; // the unit of each line of the code cache, 0 where it isn't known
  std::vector<Unit> units_;
  std::vector<std::uint32_t> buckets_;
  std::uint32_t used_ = 1;

  // The block that is being made.
  std::uint64_t start_ = 0;
  std::uint64_t pc_ = 0;
  std::array<Instruction, kMostInstructions> instructions_{};
  std::size_t count_ = 0;
  std::size_t known_ = 0;    // up to where the lines have been looked at
  std::uint32_t clocks_ = 0; // so far, not yet in the state
  std::uint32_t left_ = 0;   // the most that the rest of the block takes
  bool open_ = true;         // the last instruction leads to the next
  bool in_slot_ = false;
  std::uint64_t slot_next_ = 0;
  Label begin_;
  std::vector<WayOut> ways_out_;
};

} // namespace vitrine::devices
