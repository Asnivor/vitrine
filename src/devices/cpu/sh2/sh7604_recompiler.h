// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SH7604's recompiler. It has the state of the interpreter and gives the same state after every instruction, clocks
// and the cache's ages included; see cpu/recompiler/README.md.

#pragma once

#include "devices/cpu/recompiler/code_memory.h"
#include "devices/cpu/recompiler/emitter.h"
#include "devices/cpu/recompiler/register_cache.h"
#include "devices/cpu/sh2/sh7604.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::devices {

// The processor's cache is emulated with what is in it, so code is made from lines of that cache: a Unit is a line with
// these words at this address, in whichever way, and the code of the blocks that begin in it. Sh2Cache::units has the
// number of each line's unit while that is known. Programs elsewhere are the interpreter's.
//
// Besides what the interpreter wants, the Link has:
//   bool sh2_write_soon(cpu, address, value, bytes, time), if it likes: a write that it can do at once, without
//   anything
//                                                that would be news to this processor; no if it isn't one
//   std::int64_t sh2_limit(Sh7604<Link>& cpu);   the clock from which on an instruction may not begin; it may become
//                                                less while the processor reads or writes outside
template <class Link>
class Sh7604Recompiler {
  using Cpu = Sh7604<Link>;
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
  // `eager`: code is made at once, for a test. `other`: one of a second processor that runs the same programs. They
  // share what they make, and take turns in one thread.
  Sh7604Recompiler(Cpu& cpu, Link& link, bool eager = false, const Sh7604Recompiler* other = nullptr);

  [[nodiscard]] bool available() const { return enter_ != nullptr; }
  // How many lines of programs it has met since it last began anew
  [[nodiscard]] std::uint32_t lines() const { return used_ - 1; }
  // Goes on until the Link's limit, or until the program waits (Sh7604::waits()).
  void run();

private:
  static constexpr std::size_t kCodeBytes = std::size_t{96} << 20;
  static constexpr std::uint32_t kUnits = 0x8000;
  static constexpr std::uint32_t kBuckets = 0x8000;
  static constexpr std::size_t kMostInstructions = 64;
  static constexpr std::size_t kMostWaysOut = 256;
  static constexpr std::uint32_t kMostClocks = 128;
  // A block begins only where all of it fits before the limit. Close to that, careful ones take over, which look at the
  // limit before each instruction.
  static constexpr std::size_t kMostInstructionsCareful = 24;
  // Code is made for what comes up again and again.
  static constexpr std::uint8_t kVisits = 24, kVisitsCareful = 48;
  static constexpr std::uint32_t kNowhere = Cpu::kNowhere;
  static constexpr std::uint32_t kLine = 16;
  // Programs run in the cache's own memory too, where a line's place is in its address.
  static constexpr std::uint32_t kData = 6; // the upper three bits
  static constexpr bool in_data(std::uint32_t address) { return address >> 29 == kData; }
  static constexpr std::uint32_t data_place(std::uint32_t address) { return address >> 4 & 0xFF; }

  // Why a block came back.
  enum Reason : std::uint8_t {
    kNext, // go on at pc
    kStep, // the interpreter is to do the instruction at pc
    kNear, // the same, but the limit is close
  };

  struct Unit {
    std::uint32_t address = 1; // of the line; 1 is nobody's
    std::uint32_t next = 0;    // in its bucket
    std::array<std::uint32_t, 2> unused{};
    std::array<std::uint32_t, 4> words{};
    std::array<const void*, 8> entries{};
    std::array<const void*, 8> careful{};
    // For the second half of a long word that has been fetched already
    std::array<const void*, 4> resumed{}, resumed_careful{};
    std::array<std::uint8_t, 8> visits{}, careful_visits{}; // how often code was wanted that isn't there
    std::array<std::uint32_t, 4> rest{};                    // so that a shift finds a unit
  };
  static constexpr int kUnitShift = 8;
  static_assert(sizeof(Unit) == 1U << kUnitShift);

  struct Instruction {
    std::uint16_t op = 0;
    std::uint32_t unit = 0;
  };
  // Where the program is when a block is left there.
  struct Place {
    std::uint32_t pc = 0;
    std::uint32_t fetched = kNowhere; // the long word that was fetched last, as the interpreter has it
    std::uint32_t word = 0;           // and what is in it
    std::uint8_t late = Cpu::kNone;
    bool shielded = false;
    bool to_register = false; // pc is in jump_to_
    bool known = false;       // to the state: pc and what was fetched
  };
  // A way out of a block, written after its last instruction.
  struct WayOut {
    enum class Kind : std::uint8_t {
      kLeave, // before an instruction
      kAfter, // the instruction is done
      kLoad,
    };
    Kind kind = Kind::kLeave;
    Jump from;
    Label back;
    Cache::Changed changed{};
    Place place;
    std::uint32_t before = 0; // clocks of the block that aren't in the state yet
    std::uint32_t more = 0;   // that the way out takes besides: a jump's own after its slot
    std::uint32_t rest = 0;   // the most that the block takes from there
    std::uint64_t site = 0;
    Size size = Size::k32;
    int to = 0; // the host's register for what is loaded
    std::uint32_t known = kNowhere; // the address, if it isn't in a register
    Reason reason = kNext;
    const void* const* careful = nullptr; // what goes on if only the limit is close
  };

  enum class Class : std::uint8_t {
    kPlain,
    kOne,         // the interpreter does it, and the block goes on
    kBranch,      // with the instruction after it
    kConditional, // the same, if T says so
    kShort,       // BT and BF: without
    kEnd,         // the interpreter does it, and the block is over before
  };

  // ---- called by the code ----
  // `site` is what is known where the code is: see site().
  static std::intptr_t one(Sh7604Recompiler* self, std::intptr_t site);
  // The value, and above it kStop or kClose if that is so
  static std::intptr_t read(Sh7604Recompiler* self, std::intptr_t address, std::intptr_t site);
  // The processor's state is complete: the write may stop it, or begin its program again.
  static std::intptr_t write(Sh7604Recompiler* self, std::intptr_t address, std::intptr_t value, std::intptr_t site);
  // The code at pc, which isn't where the block looked for it. Nothing if run() has to see to something first.
  template <bool kClose>
  static const void* arrive(Sh7604Recompiler* self);
  // The same after a jump back, where the program may be waiting
  static const void* come_back(Sh7604Recompiler* self);
  [[nodiscard]] const void* entry(const Unit& unit, std::uint32_t pc, bool fetched, bool close) const {
    const std::size_t place = pc >> 1 & 7;
    return fetched && (pc & 2) != 0 ? (close ? unit.resumed_careful : unit.resumed)[place >> 1]
                                    : (close ? unit.careful : unit.entries)[place];
  }

  // The same for a write that touches nothing else. No: it has to be done by write().
  bool write_soon(std::uint32_t to, std::uint32_t value, int bytes);

  void make_frame();
  // No if the other processor is in the middle of a block
  bool drop_all();
  void look_at_limit() { cpu_.stop_ = std::min(cpu_.attention_, link_.sh2_limit(cpu_)); }
  // The most clocks that come after an instruction, how many bytes it moves, whether the program goes on in the same
  // line, whether it comes after a jump, the line's unit, and pc while it is executed
  static constexpr int kSiteBytes = 8, kSiteSame = 11, kSiteSlot = 12, kSiteUnit = 16, kSitePc = 32;
  // Whether the block may go on: no if something has happened, or if the rest of it may not fit before the limit
  enum Verdict : std::uint8_t { kStop, kGo, kClose };
  static constexpr int kVerdict = 32; // where read() has kStop as 1 and kClose as 2
  [[nodiscard]] Verdict goes_on(std::uint64_t site);
  std::uint32_t find_unit(std::uint32_t address, const std::uint32_t* words);
  // Where the cache has the number of the unit that is at a line's address now
  [[nodiscard]] const std::uint32_t& unit_at(std::uint32_t address) const {
    return in_data(address) ? cpu_.cache_.units_[data_place(address)] : cpu_.cache_.codes_[address >> 4 & 63].unit;
  }
  // The unit of the line at that address, 0 if it isn't in the cache.
  std::uint32_t know_line(std::uint32_t address);
  bool compile(std::uint32_t unit, bool careful);
  void gather(std::uint32_t unit);
  void step_to_jump();
  void finish_step();

  [[nodiscard]] static Class classify(std::uint32_t op);
  [[nodiscard]] static std::uint32_t need(std::uint32_t op) {
    return Cpu::need_of(static_cast<std::uint32_t>(Cpu::need_index(op)));
  }
  // The most that an instruction takes when nothing special happens, a jump's own clocks among them.
  [[nodiscard]] static std::uint32_t most_clocks(std::uint32_t op);
  // Whether it may stand after a jump. `known` says that the jump's target is.
  [[nodiscard]] static bool fits_slot(std::uint32_t op, bool known);

  // ---- one block ----
  [[nodiscard]] std::uint32_t address_at(std::size_t index) const {
    return start_ + static_cast<std::uint32_t>(index) * 2;
  }
  void fetch(std::size_t index, bool guarded);
  void line_guard(std::size_t index, std::size_t before, Reason reason);
  void touch(std::uint32_t unit);
  void begin_instruction(std::uint32_t op);
  void end_instruction();
  void translate(std::uint32_t op);
  void group_0(std::uint32_t op);
  void group_2(std::uint32_t op);
  void group_3(std::uint32_t op);
  void group_4(std::uint32_t op);
  void group_6(std::uint32_t op);
  void group_8(std::uint32_t op);
  void group_c(std::uint32_t op);
  void divide_step(unsigned n, unsigned m);
  void with_carry(Math math, int to, Operand a, Operand b);
  void interpret();
  void branch(std::size_t index);
  void slot(std::size_t index, std::uint32_t target, bool to_register);
  void load(std::uint32_t bytes, int guest, int moves);
  void load_from(std::uint32_t address, std::uint32_t bytes, int guest);
  void expect_load(std::uint32_t bytes, int guest, Jump elsewhere, std::uint32_t known = kNowhere);
  void store(std::uint32_t bytes, int guest);
  void put_out(std::uint32_t bytes);
  void store_before(std::uint32_t bytes, unsigned n, int guest);
  void multiplied(std::uint32_t clocks);
  void address(int guest, std::uint32_t distance);
  void address(int guest, int index);
  void set_t(When when);
  void set_t(Operand value);
  void go_to(std::uint32_t target, bool jumps = true);
  void go_on_at(std::uint32_t target);
  void go_to_register();
  void leave(Reason reason, const Place& place);
  void write_place(const Place& place);
  void add_clocks(std::intptr_t clocks);
  void call(const void* function, int arguments);
  void leave_unless_on();
  void go_careful(const WayOut& way);
  // Before the instruction that is being made, and after it
  [[nodiscard]] Place before() const;
  [[nodiscard]] Place after() const;
  [[nodiscard]] std::uint64_t site(std::uint32_t bytes) const;
  [[nodiscard]] const void* const* careful_after() const;
  WayOut& way_out(typename WayOut::Kind kind, Jump jump);
  void write_way_out(const WayOut& way);

  // ---- shorthands ----
  [[nodiscard]] static Operand number(std::uint64_t value) {
    return Emitter::number(static_cast<std::intptr_t>(value));
  }
  [[nodiscard]] static Operand bits(std::uint32_t value) { // for an operation of 32 bits
    return Emitter::number(static_cast<std::int32_t>(value));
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
  // The registers beside the sixteen, as the register cache numbers them
  static constexpr int kProcedure = 16, kGlobal = 17, kVector = 18, kSumHigh = 19, kSumLow = 20;

  // Nothing in the code is of one processor alone.
  struct Library {
    recompiler::CodeMemory memory{kCodeBytes};
    recompiler::Frame enter = nullptr;
    const void* leave = nullptr;   // with the reason in the first scratch register
    const void* missing = nullptr; // there is no block at pc
    const void* back = nullptr;    // the same after a jump back
    const void* missing_careful = nullptr;
    std::vector<Unit> units = std::vector<Unit>(kUnits);
    std::vector<std::uint32_t> buckets = std::vector<std::uint32_t>(kBuckets);
    std::uint32_t used = 1;
    int running = 0;       // blocks that a processor is in
    std::uint32_t age = 0; // how often all was dropped
  };

  Cpu& cpu_;
  Link& link_;
  const bool eager_;
  const std::shared_ptr<Library> library_;
  recompiler::CodeMemory& memory_ = library_->memory;
  Emitter emitter_;
  std::array<std::intptr_t, 21> places_{};
  Cache registers_;
  recompiler::Frame& enter_ = library_->enter;
  const void*& leave_ = library_->leave;
  const void*& missing_ = library_->missing;
  const void*& back_ = library_->back;
  const void*& missing_careful_ = library_->missing_careful;

  std::vector<Unit>& units_ = library_->units;
  std::vector<std::uint32_t>& buckets_ = library_->buckets;
  std::uint32_t& used_ = library_->used;
  std::uint32_t age_ = 0; // of the library, when this processor's cache was told of its units

  // The block that is being made.
  std::uint32_t start_ = 0;
  bool careful_ = false;
  std::array<Instruction, kMostInstructions> instructions_{};
  std::size_t count_ = 0;
  std::size_t index_ = 0;    // of the instruction
  std::uint32_t clocks_ = 0; // so far, not yet in the state
  std::uint32_t left_ = 0;   // the most that the rest of the block takes
  std::uint32_t fetched_ = kNowhere;
  std::uint32_t word_ = 0;
  std::uint8_t late_ = 0;
  std::uint8_t loads_ = 0; // what the instruction loads
  bool shielded_ = false;
  bool shields_ = false;
  bool used_cache_ = false; // for data, since the line of the program was marked as used
  bool does_ = false;       // the block has done something that a program that waits doesn't
  bool open_ = true;        // the last instruction leads to the next
  bool in_slot_ = false;
  bool slot_register_ = false;
  std::uint32_t here_ = 0;
  std::uint32_t slot_next_ = 0;
  Label entry_, resumed_; // the second with the first long word fetched
  std::vector<WayOut> ways_out_;
};

} // namespace vitrine::devices

#include "devices/cpu/sh2/sh7604_recompiler.inl"
