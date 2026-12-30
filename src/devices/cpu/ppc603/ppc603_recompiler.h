// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PowerPC 603's recompiler: included by ppc603.h, and part of it. It has the state of the interpreter and gives the
// same state after every instruction, clocks included; see cpu/recompiler/README.md.

#pragma once

#include "devices/cpu/ppc603/ppc_decode.h"
#include "devices/cpu/recompiler/code_memory.h"
#include "devices/cpu/recompiler/code_pages.h"
#include "devices/cpu/recompiler/emitter.h"
#include "devices/cpu/recompiler/register_cache.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

template <class Link>
class Ppc603;

template <class Link>
class Ppc603Recompiler {
  using Cpu = Ppc603<Link>;
  using Emitter = recompiler::Emitter;
  using Operand = recompiler::Operand;
  using Jump = recompiler::Jump;
  using Label = recompiler::Label;
  using Size = recompiler::Size;
  using Math = recompiler::Math;
  using When = recompiler::When;
  using Width = recompiler::Width;
  using Cache = recompiler::RegisterCache;
  using Pages = recompiler::CodePages<2>;
  using Op = ppc::Op;

public:
  explicit Ppc603Recompiler(Cpu& cpu);

  [[nodiscard]] bool available() const { return enter_ != nullptr; }
  // Goes on from the processor's pc: some blocks, or one instruction by the interpreter.
  void run();
  // Something was written to a page that the host keeps there. True if code was made from it: it is gone.
  bool written(const std::uint8_t* page, std::uint32_t offset, std::uint32_t bytes) {
    if (!pages_.written(page, offset, bytes)) {
      return false;
    }
    changed_ = true;
    return true;
  }
  [[nodiscard]] bool has_code(const std::uint8_t* page) {
    const auto* const found = pages_.find(page);
    return found != nullptr && std::ranges::any_of(found->made, [](std::uint64_t bits) { return bits != 0; });
  }
  void drop_all() {
    pages_.clear();
    seen_.fill({});
    memory_.drop();
    changed_ = true;
  }

private:
  static constexpr std::size_t kCodeBytes = std::size_t{32} << 20;
  static constexpr std::size_t kCodePages = 2048;
  static constexpr std::uint32_t kMostInstructions = 32;
  static constexpr std::size_t kMostWaysOut = 256;
  // A block takes no more than this, apart from what the caches add. After a miss it goes on only if as much is left.
  static constexpr std::uint32_t kMostClocks = 128;
  static constexpr std::uint32_t kLine = 32; // bytes of a line of the cache

  // Why a block came back.
  enum Reason : std::uint8_t {
    kNext, // go on at pc
    kStep, // the interpreter is to do the instruction at pc
    kNear, // the next event is too close for a block
  };
  // The registers that a block keeps in the host's, after the 32 of the program.
  enum Guest : std::uint8_t { kCr = 32, kLr, kCtr, kCarry, kGuests };

  // A way out of a block, written after its last instruction.
  struct WayOut {
    enum class Kind : std::uint8_t { kAccess, kBranch, kFetchMiss, kInterpret };
    Kind kind = Kind::kBranch;
    Jump from;
    Label back;
    Cache::Changed changed{};
    std::uint32_t pc = 0; // of the instruction, or where the branch leads
    std::uint32_t word = 0;
    std::uint32_t clocks = 0;
    std::uint32_t own = 0; // the instruction's
    int loaded = -1;       // the register that it loads
    bool update = false;
    bool indexed = false;
    bool extend = false;
    bool turned = false;
    std::uint8_t bytes = 0;
  };
  // What an access gives in the second scratch register.
  enum Outcome : std::uint8_t {
    kDone,
    kNotDone, // by the interpreter, please
    kLate,    // done, but the next event may be here
  };

  // ---- what blocks call ----
  static std::intptr_t one(Cpu* cpu, std::intptr_t word, std::intptr_t pc, std::intptr_t rest);
  static std::intptr_t fetch_miss(Cpu* cpu, std::intptr_t physical);
  static std::intptr_t data_miss(Cpu* cpu, std::intptr_t physical, std::intptr_t write);

  // ---- the pieces that all blocks share ----
  void make_frame();
  const void* make_crossing();
  const void* make_access(unsigned bytes, bool write);

  // ---- one block ----
  const void* compile(typename Pages::Page& page);
  [[nodiscard]] std::uint32_t own_clocks(Op op) const { return 1 + cpu_.extra_[static_cast<std::size_t>(op)]; }
  [[nodiscard]] static bool ends_block(Op op, std::uint32_t word);
  [[nodiscard]] static bool by_interpreter(Op op, std::uint32_t word);
  void translate(Op op, std::uint32_t word);
  void fetch_line(std::uint32_t word, bool first);
  void call_one(std::uint32_t word, std::uint32_t pc, std::intptr_t rest);
  void interpret(std::uint32_t word, std::uint32_t rest, bool last);
  void add_clocks(std::uint32_t clocks);
  void go_to(std::uint32_t target);
  void finish_late(const WayOut& way);
  void interpret_and_go_on(const WayOut& way);
  void move_special(Op op, std::uint32_t word);
  void go_to_register(Operand target);
  void write_way_out(const WayOut& way);
  WayOut& way_out(typename WayOut::Kind kind, Jump jump, std::uint32_t pc);

  void branch(std::uint32_t word);
  void branch_to_register(Op op, std::uint32_t word);
  Jump condition(std::uint32_t word, bool count, bool& always);
  void compare(int field, Operand a, Operand b, bool is_signed);
  void record(Operand value) { compare(0, value, Emitter::number(0), true); }
  void add(std::uint32_t word, bool invert, bool use_b, std::uint32_t b, bool carry_in, std::uint32_t one, bool carry);
  void shift(Op op, std::uint32_t word);
  void rotate(Op op, std::uint32_t word);
  void bits(Op op, std::uint32_t word);
  void condition_bits(Op op, std::uint32_t word);
  void load(std::uint32_t word, unsigned bytes, bool indexed, bool update, bool extend, bool turned,
            std::uint32_t own);
  void store(std::uint32_t word, unsigned bytes, bool indexed, bool update, bool turned, std::uint32_t own);
  void make_address(std::uint32_t word, bool indexed);
  void load_value(Operand rd, unsigned bytes, bool extend, bool turned);

  // ---- shorthands ----
  [[nodiscard]] static Operand number(std::uint32_t value) {
    return Emitter::number(static_cast<std::intptr_t>(static_cast<std::int32_t>(value)));
  }
  template <class T>
  [[nodiscard]] Operand state(const T& member) const {
    return Emitter::at(Emitter::saved(0), distance(member));
  }
  template <class T>
  [[nodiscard]] std::intptr_t distance(const T& member) const {
    return reinterpret_cast<const char*>(&member) - reinterpret_cast<const char*>(&cpu_);
  }
  [[nodiscard]] static int d(std::uint32_t w) { return static_cast<int>(w >> 21 & 31); }
  [[nodiscard]] static int a(std::uint32_t w) { return static_cast<int>(w >> 16 & 31); }
  [[nodiscard]] static int b(std::uint32_t w) { return static_cast<int>(w >> 11 & 31); }

  Cpu& cpu_;
  recompiler::CodeMemory memory_{kCodeBytes};
  Emitter emitter_;
  std::array<std::intptr_t, kGuests> places_;
  Cache registers_;

  recompiler::Frame enter_ = nullptr;
  const void* leave_ = nullptr;                        // with the reason in the first scratch register
  const void* missing_ = nullptr;                      // there is no block at pc
  const void* crossing_ = nullptr;                     // goes to pc, which is in another page
  std::array<std::array<const void*, 5>, 2> access_{}; // by whether it writes, and the number of bytes
  Pages pages_;
  bool changed_ = false; // code went away
  // The pages of the translations in fetches_, for crossing_. A tag is never used again for another translation.
  struct Seen {
    std::uint64_t tag = 0;
    typename Pages::Page* page = nullptr;
  };
  std::array<Seen, Cpu::kTranslations> seen_{};

  // The block that is being made.
  typename Pages::Page* page_ = nullptr;
  std::uint32_t pc_ = 0;
  std::uint32_t physical_ = 0; // of the page
  std::uint32_t clocks_ = 0;   // so far, not yet in the state
  bool open_ = true;           // the last instruction leads to the next
  std::vector<WayOut> ways_out_;
};

} // namespace vitrine::devices
