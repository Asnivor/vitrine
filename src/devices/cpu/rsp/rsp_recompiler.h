// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/recompiler/code_memory.h"
#include "devices/cpu/recompiler/emitter.h"
#include "devices/cpu/recompiler/register_cache.h"
#include "devices/cpu/rsp/rsp.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace vitrine::devices::rsp {

// Translates the RSP's programs (see cpu/recompiler/README.md). run() leaves the same state as the interpreter's, after
// any number of cycles.
//
// Which instructions go together and how long each waits follows from the instructions and from what the pipeline holds
// before them, so all of that is settled when a block is made: a block belongs to an address and a state of the pipeline,
// and a Place is the number of the two. The code only counts the cycles, once for every stretch without a way out.
//
// Games change the program many times in a picture, and come back to the same ones. So blocks are kept with the words
// they were made from, and one is in use while these words are in IMEM.
template <class Bus>
class Recompiler {
  using Emitter = recompiler::Emitter;
  using Operand = recompiler::Operand;
  using Jump = recompiler::Jump;
  using Label = recompiler::Label;
  using Size = recompiler::Size;
  using Math = recompiler::Math;
  using When = recompiler::When;
  using Width = recompiler::Width;
  using Cache = recompiler::RegisterCache;
  using Place = std::uint32_t;

public:
  Recompiler(Processor& cpu, Bus& bus);

  [[nodiscard]] bool available() const { return enter_ != nullptr; }
  unsigned run(unsigned cycles);

private:
  static constexpr std::size_t kCodeBytes = std::size_t{16} << 20;
  static constexpr unsigned kWords = 1024, kPipelines = 1024;
  static constexpr std::size_t kMostWords = std::size_t{1} << 19, kMostInstructions = std::size_t{1} << 16;
  static constexpr unsigned kLongest = 24;     // cycles of a stretch
  static constexpr unsigned kMostStretches = 6; // in a block
  static constexpr unsigned kOften = 24;       // times that a run began there, before a block is made for it
  static constexpr std::uint32_t kNone = UINT32_MAX;

  // With the place to go on from, in what the code returns.
  static constexpr std::uint32_t kStopped = 1U << 30, kNear = 1U << 29, kPlaces = kWords * kPipelines;

  struct Block {
    Place place = 0;
    std::uint32_t next = kNone; // of those that begin at the same address
    std::uint32_t first_word = 0;
    std::uint16_t from = 0, count = 0; // the words of IMEM that it depends on
    const void* code = nullptr;        // or the interpreter is to do the first instruction
  };
  // One cycle with something in it.
  struct Issue {
    std::uint16_t word = 0;
    std::uint16_t cycle = 0;
    bool pair = false;
  };
  struct Stretch {
    enum class End : std::uint8_t { kGoesOn, kStops, kBranch, kBranchStops };
    Place from = 0, on = 0; // where it goes on without a jump
    std::size_t first = 0, count = 0;
    unsigned cycles = 0;
    End end = End::kGoesOn;
    std::uint16_t branch = 0;                // the word
    std::array<std::uint32_t, 2> taken{};    // the pipeline after the jump, by bit 2 of where it leads
  };
  // Written after the block.
  struct WayOut {
    Jump from;
    Cache::Changed changed{};
    std::uint32_t returns = 0; // where not `goes`
    bool goes = false;
  };
  struct Slow {
    Jump from;
    Label back;
    Operand value;
    unsigned op = 0;
  };
  // ---- called from the code ----
  static std::intptr_t read_control(Recompiler* self, std::intptr_t index, std::intptr_t behind);
  static std::intptr_t write_control(Recompiler* self, std::intptr_t index, std::intptr_t value, std::intptr_t behind);
  static std::intptr_t stop_now(Recompiler* self);
  static std::intptr_t load_slowly(Processor* cpu, std::intptr_t address, std::intptr_t op);
  static std::intptr_t store_slowly(Processor* cpu, std::intptr_t address, std::intptr_t op, std::intptr_t value);
  static std::intptr_t move_vector(Processor* cpu, const Instruction* instruction);
  template <unsigned op>
  static std::intptr_t compute(Processor* cpu, const Instruction* instruction);
  template <unsigned kind, bool writing>
  static std::intptr_t transfer(Processor* cpu, const Instruction* instruction, std::intptr_t address);

  void make_frame();
  void drop_all();
  // IMEM has changed: takes the blocks away that it doesn't hold any more.
  void look_at_changes();
  // The number of a state of the pipeline, or kNone if there are too many.
  std::uint32_t number_of(const Pipeline& pipeline);
  const void* block_at(Place place);
  const Block* find(Place place) const;
  bool same_words(const Block& block) const;
  // False if something is full.
  bool compile(Place place);
  // Settles what happens in which cycle. The number of words that it looked at, or 0 if something is full.
  unsigned plan(Place place);

  void translate(unsigned word, unsigned behind);
  void load(const Instruction& i);
  void store(const Instruction& i);
  void branch(const Instruction& i, unsigned word);
  void vector(const Instruction& i);
  void data_address(const Instruction& i, std::uint32_t offset);
  void go_to(Place place);
  void leave(std::uint32_t result);
  void way_out(Jump jump, bool goes, std::uint32_t to);
  void call(const void* function, int arguments) { emitter_.call(function, arguments); }

  static constexpr std::uint32_t extend_immediate(const Instruction& i) { return (i.immediate ^ 0x8000) - 0x8000; }
  static constexpr bool stops(const Instruction& i) { return i.op == 77 || (i.op == 16 && i.rs == 4); }
  static constexpr bool jumps(const Instruction& i) { return i.op == 2 || i.op == 3 || i.op == 72 || i.op == 73; }
  // Of a branch whether it is always taken, or never.
  static constexpr bool always(const Instruction& i) {
    return jumps(i) || (i.op == 4 && i.rs == i.rt) || (i.rs == 0 && (i.op == 6 || i.op == 129 || i.op == 145));
  }
  static constexpr bool never(const Instruction& i) {
    return (i.op >= 128 && (i.op & ~17U) != 128) || // no instruction
           (i.op == 5 && i.rs == i.rt) || (i.rs == 0 && (i.op == 7 || i.op == 128 || i.op == 144));
  }

  [[nodiscard]] static Operand number(std::int64_t value) {
    return Emitter::number(static_cast<std::intptr_t>(value));
  }
  [[nodiscard]] static Operand number(std::uint32_t value) {
    return Emitter::number(static_cast<std::int32_t>(value));
  }
  [[nodiscard]] static Operand pointer(const void* value) {
    return Emitter::number(reinterpret_cast<std::intptr_t>(value));
  }
  [[nodiscard]] static Operand t(int index) { return Emitter::scratch(index); }
  template <class T>
  [[nodiscard]] std::intptr_t distance(const T& member) const {
    return reinterpret_cast<const char*>(&member) - reinterpret_cast<const char*>(&cpu_);
  }
  template <class T>
  [[nodiscard]] Operand state(const T& member) const {
    return Emitter::at(Emitter::saved(0), distance(member));
  }
  [[nodiscard]] Operand source(unsigned index) {
    return index == 0 ? Emitter::number(0) : registers_.read(static_cast<int>(index));
  }
  [[nodiscard]] Operand result(unsigned index) { return registers_.write(static_cast<int>(index)); }

  Processor& cpu_;
  Bus& bus_;
  recompiler::CodeMemory memory_{kCodeBytes};
  Emitter emitter_;
  std::array<std::intptr_t, 32> places_{};
  Cache registers_;
  recompiler::Frame enter_ = nullptr;
  const void* leave_ = nullptr;   // with the result in the first scratch register
  const void* missing_ = nullptr; // no block is at the place in the second

  std::vector<const void*> entries_; // by place: the code, or missing_
  std::vector<Block> blocks_;
  std::vector<std::uint32_t> used_; // the blocks that are in entries_
  std::array<std::uint32_t, kWords> first_{};
  std::array<std::uint8_t, kWords> begun_{};
  std::vector<std::uint32_t> words_;
  std::vector<Instruction> instructions_; // for what the code calls
  std::vector<Pipeline> pipelines_;
  std::array<std::uint16_t, std::size_t{2} * kPipelines> numbers_{}; // of the pipelines, by hash; from 1

  // The block that is being made.
  std::vector<Issue> issues_;
  std::vector<Stretch> stretches_;
  std::vector<WayOut> ways_out_;
  std::vector<Slow> slow_;
};

} // namespace vitrine::devices::rsp

#include "devices/cpu/rsp/rsp_recompiler.inl"
