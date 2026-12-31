// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The R3000's recompiler. It has the state of the interpreter and gives the same state after every instruction, clocks
// included; see cpu/recompiler/README.md.

#pragma once

#include "devices/cpu/r3000/r3000.h"
#include "devices/cpu/recompiler/code_memory.h"
#include "devices/cpu/recompiler/emitter.h"
#include "devices/cpu/recompiler/register_cache.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// The memory that code may reach by itself: main memory below 800000h again and again, and the scratchpad's 1K.
struct R3000Memory {
  const std::uint32_t* ram = nullptr;
  std::uint32_t mask = 0;
  std::uint32_t* scratchpad = nullptr;
};

// The processor's code cache is emulated with what is in it, so code is made from lines of that cache: a Unit is a line
// with these words at this address, and the code of the blocks that begin in it. R3000::lines_ has the number of each
// line's unit while that is known. A program that changes its code gets other words into the cache, and so another
// unit.
//
// Besides what the interpreter wants, the bus has:
//   limit()        the clock from which on an instruction may not begin before the machine has been looked after; 0 if
//                  that is due now
//   memory_free()  the clock from which on a read of main memory takes its four clocks and changes nothing else
//   memory()       where the memory is
//   has_code(address)  whether code there can be run from the cache
//   peek(address)  a word of it that isn't in the cache yet
// The machine must not stand still for longer than that because the interpreter would tell it the clock more often.
template <class Bus, class Cop2>
class R3000Recompiler {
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
  R3000Recompiler(R3000& cpu, Bus& bus, Cop2& cop2);

  [[nodiscard]] bool available() const { return enter_ != nullptr; }
  // Goes on from the processor's pc until the bus's limit, by one instruction at least.
  void run();

private:
  static constexpr std::size_t kCodeBytes = std::size_t{96} << 20;
  static constexpr std::uint32_t kUnits = 0x8000;
  static constexpr std::uint32_t kBuckets = 0x8000;
  static constexpr std::size_t kMostInstructions = 64;
  static constexpr std::size_t kMostWaysOut = 256;
  static constexpr std::uint32_t kMostClocks = 128;
  // A block begins only where all of it fits before the limit. Close to that, short ones take the long ones' place.
  static constexpr std::size_t kMostInstructionsShort = 8;
  static constexpr std::uint32_t kMostClocksShort = 20;
  // Code is made for what comes up again and again. Much of a program runs once, or is another one a moment later.
  static constexpr std::uint8_t kVisits = 4, kVisitsShort = 16;
  static constexpr std::uint32_t kLoadClocks = 5; // with main memory's four

  // Why a block came back.
  enum Reason : std::uint8_t {
    kNext, // go on at pc
    kStep, // the interpreter is to do the instruction at pc
    kNear, // the limit is too close for a block
    kDone, // the state is all there already, perhaps in a delay slot
  };
  // What code depends on besides its words.
  enum Context : std::uint32_t {
    kUser = 1,
    kGeometry = 2,   // coprocessor 2 may be used
    kScratchpad = 4, // it is switched on
    kDataBreaks = 8,
    kCodeBreaks = 16, // and what is above these bits says where
  };

  struct Unit {
    std::uint32_t address = 1; // of the line, as the program sees it; 1 is nobody's
    std::uint32_t valid = 0;   // the words that are in, a bit each
    std::uint32_t context = 0;
    std::uint32_t next = 0; // in its bucket
    std::array<std::uint32_t, 4> words{};
    std::array<const void*, 4> entries{};
    std::array<const void*, 4> short_entries{};
    std::array<std::uint8_t, 4> visits{}, short_visits{}; // how often code was wanted that isn't there
    std::array<std::uint32_t, 6> unused{};                // so that a shift finds a unit
  };
  static constexpr int kUnitShift = 7;
  static_assert(sizeof(Unit) == 1U << kUnitShift);

  struct Instruction {
    std::uint32_t word = 0;
    std::uint32_t unit = 0;
  };
  // A way out of a block, written after its last instruction.
  struct WayOut {
    enum class Kind : std::uint8_t {
      kLeave,     // at pc
      kAfter,     // the instruction is done
      kInterpret, // and back
      kLoad,
      kStore,
      kWait, // for the multiplier
    };
    Kind kind = Kind::kLeave;
    std::array<Jump, 3> from{};
    Label back;
    Cache::Changed changed{};
    std::uint32_t pc = 0;
    std::uint32_t word = 0;
    std::uint32_t before = 0; // clocks of the block that aren't in the state yet
    std::uint32_t after = 0;  // the same when it goes on
    std::uint32_t rest = 0;   // the most that the block takes from there
    int to = 0;               // the host's register for what is loaded; 0 if it waits in the state
    bool in_slot = false;
    bool taken = false;
    bool to_register = false; // after the delay slot comes jump_to_
    std::uint32_t slot_next = 0;
    Reason reason = kNext;
  };

  // What an instruction is to the block.
  enum class Class : std::uint8_t {
    kPlain,
    kBranch,
    kEnd, // the interpreter does it, and the block is over before
  };

  // ---- called by the code ----
  static std::intptr_t one(R3000Recompiler* self, std::intptr_t pc, std::intptr_t rest);
  static std::intptr_t one_in_slot(R3000Recompiler* self, std::intptr_t pc, std::intptr_t next, std::intptr_t rest);
  // The value; below zero if the block has to end.
  static std::intptr_t read(R3000Recompiler* self, std::intptr_t address, std::intptr_t bytes, std::intptr_t rest);
  static std::intptr_t write(R3000Recompiler* self, std::intptr_t address, std::intptr_t value, std::intptr_t rest);
  static std::intptr_t geometry_read(R3000Recompiler* self, std::intptr_t index, std::intptr_t rest);
  static std::intptr_t geometry_write(R3000Recompiler* self, std::intptr_t index, std::intptr_t value,
                                      std::intptr_t rest);
  static std::intptr_t geometry_command(R3000Recompiler* self, std::intptr_t word, std::intptr_t rest);
  static std::intptr_t geometry_load(R3000Recompiler* self, std::intptr_t address, std::intptr_t index,
                                     std::intptr_t rest);
  static std::intptr_t geometry_store(R3000Recompiler* self, std::intptr_t address, std::intptr_t index,
                                      std::intptr_t rest);
  static std::intptr_t multiply(R3000Recompiler* self, std::intptr_t left, std::intptr_t right, std::intptr_t sign);
  static std::intptr_t divide(R3000Recompiler* self, std::intptr_t left, std::intptr_t right, std::intptr_t sign);

  void make_frame();
  void drop_all();
  // An instruction by the interpreter.
  void step();
  void look_at_bus();
  [[nodiscard]] bool goes_on(std::intptr_t rest) const {
    return cpu_.clock_ + static_cast<std::uint64_t>(rest) < cpu_.limit_;
  }
  void look_at_context();
  // The number of the unit for a line with these words, a new one if need be. 0 if there is no more room.
  std::uint32_t find_unit(std::uint32_t address, std::uint32_t valid, const std::uint32_t* words);
  // Makes the unit of the line that pc is in known; reads the line if it isn't in the cache. False if the interpreter
  // is to do the instruction.
  bool enter_line();
  // Finds the unit of the line with that address, if it is in the cache.
  void know_line(std::uint32_t pc);
  const void* compile(std::uint32_t unit, bool brief);
  [[nodiscard]] std::size_t entries_place() const {
    return short_ ? offsetof(Unit, short_entries) : offsetof(Unit, entries);
  }
  void gather(std::uint32_t unit);

  [[nodiscard]] Class classify(std::uint32_t word, std::uint32_t pc) const;
  [[nodiscard]] static std::uint32_t own_clocks(std::uint32_t word);
  // Whether an instruction sees that the register was loaded by the one before it.
  [[nodiscard]] static std::uint32_t minds(std::uint32_t word);
  // The register that an instruction loads for the one after the next, or 0.
  [[nodiscard]] static unsigned loads(std::uint32_t word);

  // ---- one block ----
  void instruction(std::uint32_t word, const Instruction* next);
  void translate(std::uint32_t word);
  void special(std::uint32_t word);
  void geometry(std::uint32_t word);
  void branch(std::size_t index);
  void delay_slot(std::size_t index, std::uint32_t next, bool taken);
  int write_late(unsigned guest, Cache::Changed& changed);
  void load(std::uint32_t word);
  void store(std::uint32_t word);
  void shift(Math math, std::uint32_t word, Operand by);
  void compare(unsigned to, When when, Operand a, Operand b);
  void from_multiplier(const std::uint32_t& half, unsigned to);
  void interpret(std::uint32_t word);
  // The value in the first scratch register is for this guest register, after the next instruction.
  void loaded(unsigned guest);
  void retire();
  void line_guard(std::size_t index, Reason reason);
  void go_to(std::uint32_t target);
  void go_to_register();
  void leave(Reason reason, std::uint32_t pc);
  void leave_unless_on();
  void add_clocks(std::intptr_t clocks);
  void address_of_data(std::uint32_t word);
  void call(const void* function, int arguments);
  void extend(unsigned op, Operand to, Operand from);
  void wait_in_state(unsigned guest, Operand value);

  WayOut& way_out(typename WayOut::Kind kind, Jump jump);
  void write_way_out(const WayOut& way);
  void write_load(const WayOut& way);
  void write_store(const WayOut& way);
  void write_after(const WayOut& way);
  void write_interpret(const WayOut& way);
  void call_one(const WayOut& way);

  // ---- shorthands ----
  [[nodiscard]] static Operand number(std::uint64_t value) {
    return Emitter::number(static_cast<std::intptr_t>(value));
  }
  [[nodiscard]] static Operand pointer(const void* place) {
    return Emitter::number(reinterpret_cast<std::intptr_t>(place));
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
  [[nodiscard]] static std::uint32_t immediate(std::uint32_t w) {
    return static_cast<std::uint32_t>(static_cast<std::int16_t>(w));
  }
  [[nodiscard]] static unsigned width_of(unsigned op) { return (op & 3) == 0 ? 1 : (op & 3) == 1 ? 2 : 4; }
  // A register to read; the first one is a number.
  [[nodiscard]] Operand source(unsigned index) {
    return index == 0 ? number(0) : registers_.read(static_cast<int>(index));
  }
  // The same, but never a number.
  [[nodiscard]] Operand in_register(unsigned index) {
    if (index != 0) {
      return registers_.read(static_cast<int>(index));
    }
    emitter_.move(Size::k64, t(0), number(0));
    return t(0);
  }

  R3000& cpu_;
  Bus& bus_;
  Cop2& cop2_;
  R3000Memory data_;
  recompiler::CodeMemory memory_{kCodeBytes};
  Emitter emitter_;
  std::array<std::intptr_t, 32> places_{};
  Cache registers_;
  recompiler::Frame enter_ = nullptr;
  const void* leave_ = nullptr;   // with the reason in the first scratch register
  const void* missing_ = nullptr; // there is no block at pc

  std::vector<Unit> units_;
  std::vector<std::uint32_t> buckets_;
  std::uint32_t used_ = 1;
  std::uint32_t context_ = 0;

  // The block that is being made.
  std::uint32_t start_ = 0;
  bool short_ = false; // the block is a short one, and goes on to short ones
  std::uint32_t pc_ = 0;
  std::array<Instruction, kMostInstructions> instructions_{};
  std::size_t count_ = 0;
  std::size_t known_ = 0;    // up to where the lines have been looked at
  std::uint32_t clocks_ = 0; // so far, not yet in the state
  std::uint32_t left_ = 0;   // the most that the rest of the block takes
  unsigned waiting_ = 0;     // the register whose loaded value waits in the state
  const Instruction* next_ = nullptr;
  bool open_ = true; // the last instruction leads to the next
  bool in_slot_ = false;
  bool slot_taken_ = false;
  bool slot_register_ = false;
  std::uint32_t slot_next_ = 0;
  Label begin_;
  std::vector<WayOut> ways_out_;
};

} // namespace vitrine::devices

#include "devices/cpu/r3000/r3000_recompiler.inl"
