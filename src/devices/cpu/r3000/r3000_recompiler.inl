// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The recompiler's code: included by r3000_recompiler.h.

#pragma once

#include <algorithm>
#include <limits>

namespace vitrine::devices {

template <class Bus, class Cop2>
R3000Recompiler<Bus, Cop2>::R3000Recompiler(R3000& cpu, Bus& bus, Cop2& cop2)
    : cpu_(cpu), bus_(bus), cop2_(cop2), data_(bus.memory()), registers_(emitter_, places_), units_(kUnits),
      buckets_(kBuckets) {
  for (std::size_t index = 0; index < places_.size(); ++index) {
    places_[index] = distance(cpu.regs_[index]);
  }
  cpu.lines_.fill(0);
  ways_out_.reserve(kMostWaysOut);
  if (memory_.available()) {
    make_frame();
  }
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::make_frame() {
  Emitter& e = emitter_;
  e.begin(true);
  e.go(Emitter::saved(1));
  const Label missing = e.label();
  e.move(Size::k64, t(0), number(kNext));
  const Label leave = e.label();
  e.leave();
  const auto enter = recompiler::as_frame(e.finish(memory_));
  if (enter == nullptr) {
    return;
  }
  leave_ = e.address_of(leave);
  missing_ = e.address_of(missing);
  memory_.keep();
  enter_ = enter;
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::drop_all() {
  memory_.drop();
  buckets_.assign(kBuckets, 0);
  cpu_.lines_.fill(0);
  used_ = 1;
}

// ---- running ----

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::look_at_bus() {
  cpu_.limit_ = bus_.limit();
  cpu_.memory_free_ = bus_.memory_free();
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::step() {
  cpu_.step(bus_, cop2_);
  look_at_bus();
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::look_at_context() {
  const std::uint32_t breaks = cpu_.control_[R3000::kDcic];
  const std::uint32_t status = cpu_.control_[R3000::kStatus];
  std::uint32_t context = ((status & 2) != 0 ? kUser : 0) | ((status & 0x40000000) != 0 ? kGeometry : 0) |
                          ((cpu_.cache_control_ & 0x88) == 0x88 ? kScratchpad : 0);
  if ((breaks & 0x00800000) != 0) {
    context |= (breaks & 0x0e000000) != 0 ? kDataBreaks : 0;
    if ((breaks & 0x01000000) != 0) {
      const std::uint32_t where = cpu_.control_[R3000::kBpc] * 31 ^ cpu_.control_[R3000::kBpcm] * 0x9E3779B1u;
      context |= kCodeBreaks | (where >> 5 ^ where) << 5;
    }
  }
  if (context != context_) {
    context_ = context;
    cpu_.lines_.fill(0);
  }
}

template <class Bus, class Cop2>
std::uint32_t R3000Recompiler<Bus, Cop2>::find_unit(std::uint32_t address, std::uint32_t valid,
                                                    const std::uint32_t* words) {
  std::array<std::uint32_t, 4> known{};
  std::uint64_t hash = std::uint64_t{address} << 4 ^ valid ^ std::uint64_t{context_} << 32;
  for (std::size_t index = 0; index < known.size(); ++index) {
    known[index] = (valid >> index & 1) != 0 ? words[index] : 0;
    hash = (hash ^ known[index]) * 0x9E3779B97F4A7C15u;
    hash ^= hash >> 32;
  }
  std::uint32_t& bucket = buckets_[hash & (kBuckets - 1)];
  for (std::uint32_t index = bucket; index != 0; index = units_[index].next) {
    const Unit& unit = units_[index];
    if (unit.address == address && unit.valid == valid && unit.context == context_ && unit.words == known) {
      return index;
    }
  }
  if (used_ == kUnits) {
    return 0;
  }
  Unit& unit = units_[used_];
  unit.address = address;
  unit.valid = valid;
  unit.context = context_;
  unit.next = bucket;
  unit.words = known;
  unit.entries.fill(missing_);
  unit.short_entries.fill(missing_);
  unit.visits.fill(0);
  unit.short_visits.fill(0);
  bucket = used_;
  return used_++;
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::know_line(std::uint32_t pc) {
  const std::size_t line = pc >> 4 & 255;
  const std::uint32_t valid = cpu_.tags_[line] & 15;
  if (pc >= 0xa0000000 || units_[cpu_.lines_[line]].address == (pc & ~15u) ||
      (cpu_.tags_[line] & 0x1ffff000) != (pc & 0x1ffff000)) {
    return;
  }
  const std::uint32_t* const words = &cpu_.cache_[line * 4];
  std::uint32_t unit = find_unit(pc & ~15u, valid, words);
  if (unit == 0) {
    drop_all();
    unit = find_unit(pc & ~15u, valid, words);
  }
  cpu_.lines_[line] = unit;
}

template <class Bus, class Cop2>
bool R3000Recompiler<Bus, Cop2>::enter_line() {
  R3000& cpu = cpu_;
  const std::uint32_t pc = cpu.pc_;
  const std::size_t line = pc >> 4 & 255;
  const std::uint32_t word = 1u << (pc >> 2 & 3);
  if (const Unit& unit = units_[cpu.lines_[line]]; unit.address == (pc & ~12u) && (unit.valid & word) != 0) {
    return true;
  }
  if ((pc & 3) != 0 || pc >= 0xa0000000 || (cpu.cache_control_ & 0x800) == 0 || (context_ & kUser) != 0 ||
      !bus_.has_code(pc)) {
    return false;
  }
  const std::uint32_t tag = pc & 0x1ffff000;
  if ((cpu.tags_[line] & (0x1ffff000 | word)) != (tag | word)) {
    ++cpu.clock_; // the instruction's own, which the bus sees
    cpu.current_ = pc;
    cpu.refill(bus_);
    --cpu.clock_;
    look_at_bus();
  }
  know_line(pc);
  return cpu.clock_ < cpu.limit_;
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::run() {
  R3000& cpu = cpu_;
  look_at_bus();
  // The bus has been looked after for one instruction in any case.
  bool due = cpu.clock_ >= cpu.limit_;
  bool close = false;
  while (due || cpu.clock_ < cpu.limit_) {
    const std::uint32_t status = cpu.control_[R3000::kStatus];
    const bool interrupt = (status & 1) != 0 && (status & cpu.control_[R3000::kCause] & 0xff00) != 0;
    if (due || cpu.delay_ || interrupt || (status & 0x10000) != 0) {
      const std::uint32_t pc = cpu.pc_;
      const bool slot = cpu.delay_;
      step();
      due = false;
      if (slot) { // blocks look for the line of a delay slot too, and none may ever begin there
        know_line(pc);
      }
      continue;
    }
    look_at_context();
    if (!enter_line()) {
      step(); // begun already, if a line was read
      continue;
    }
    const std::size_t line = cpu.pc_ >> 4 & 255;
    const std::size_t place = cpu.pc_ >> 2 & 3;
    const auto entry = [&]() -> const void*& {
      Unit& unit = units_[cpu.lines_[line]];
      return (close ? unit.short_entries : unit.entries)[place];
    };
    if (entry() == missing_) {
      Unit& unit = units_[cpu.lines_[line]];
      if (++(close ? unit.short_visits : unit.visits)[place] < (close ? kVisitsShort : kVisits)) {
        std::uint32_t next = 0;
        do { // up to the next jump
          next = cpu.pc_ + 4;
          step();
        } while (cpu.pc_ == next && !cpu.delay_ && cpu.clock_ < cpu.limit_);
        continue;
      }
      const void* code = compile(cpu.lines_[line], close);
      if (code == nullptr) { // no more room
        drop_all();
        if (enter_line()) {
          code = compile(cpu.lines_[line], close);
        }
        if (code == nullptr) {
          step();
          continue;
        }
      }
      entry() = code;
    }
    const std::intptr_t reason = enter_(&cpu, entry());
    if (reason == kDone) {
      continue;
    }
    cpu.set_pc(cpu.pc_);
    if (reason == kStep) {
      if (cpu.clock_ < cpu.limit_) {
        step();
      }
    } else if (reason == kNear && !close) {
      close = true;
    } else if (reason == kNear) {
      // An access to memory may have put the limit off, and then there is room for blocks again.
      const std::uint64_t limit = cpu.limit_;
      while (cpu.clock_ < cpu.limit_ && cpu.limit_ == limit) {
        step();
      }
      close = false;
    }
  }
}

// Whether the block may go on: 0 if not, and then the state is as after a step.
template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::one(R3000Recompiler* self, std::intptr_t pc, std::intptr_t rest) {
  R3000& cpu = self->cpu_;
  cpu.set_pc(static_cast<std::uint32_t>(pc));
  self->step();
  return cpu.pc_ == static_cast<std::uint32_t>(pc) + 4 && !cpu.delay_ && self->goes_on(rest) ? 1 : 0;
}

// The same in a delay slot. Above the lower 16 bits, `rest` says whether the branch is taken.
template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::one_in_slot(R3000Recompiler* self, std::intptr_t pc, std::intptr_t next,
                                                      std::intptr_t rest) {
  R3000& cpu = self->cpu_;
  cpu.pc_ = static_cast<std::uint32_t>(pc);
  cpu.next_pc_ = static_cast<std::uint32_t>(next);
  cpu.branch_pc_ = cpu.pc_ - 4;
  cpu.delay_ = true;
  cpu.taken_ = rest >> 16 != 0;
  self->step();
  return cpu.pc_ == static_cast<std::uint32_t>(next) && self->goes_on(rest & 0xffff) ? 1 : 0;
}

template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::read(R3000Recompiler* self, std::intptr_t address, std::intptr_t bytes,
                                               std::intptr_t rest) {
  const std::uint32_t value =
      self->bus_.read(static_cast<std::uint32_t>(address), static_cast<unsigned>(bytes), self->cpu_.clock_);
  self->look_at_bus();
  return static_cast<std::intptr_t>(value) | (self->goes_on(rest) ? 0 : std::numeric_limits<std::intptr_t>::min());
}

// Above the lower 16 bits, `rest` has how many bytes.
template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::write(R3000Recompiler* self, std::intptr_t address, std::intptr_t value,
                                                std::intptr_t rest) {
  const auto to = static_cast<std::uint32_t>(address);
  const std::uint32_t shift = (to & 3) * 8;
  const std::uint32_t mask = 0xffffffffu >> (32 - (rest >> 16) * 8);
  self->bus_.write(to & ~3u, static_cast<std::uint32_t>(value) << shift, mask << shift, self->cpu_.clock_);
  self->look_at_bus();
  return self->goes_on(rest & 0xffff) ? 1 : 0;
}

template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::geometry_read(R3000Recompiler* self, std::intptr_t index,
                                                        std::intptr_t rest) {
  R3000& cpu = self->cpu_;
  cpu.clock_ = std::max(cpu.clock_, cpu.cop2_ready_);
  const std::uint32_t value = self->cop2_.read(static_cast<unsigned>(index));
  return static_cast<std::intptr_t>(value) | (self->goes_on(rest) ? 0 : std::numeric_limits<std::intptr_t>::min());
}

template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::geometry_write(R3000Recompiler* self, std::intptr_t index,
                                                         std::intptr_t value, std::intptr_t rest) {
  R3000& cpu = self->cpu_;
  cpu.clock_ = std::max(cpu.clock_, cpu.cop2_ready_);
  self->cop2_.write(static_cast<unsigned>(index), static_cast<std::uint32_t>(value));
  return self->goes_on(rest) ? 1 : 0;
}

template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::geometry_command(R3000Recompiler* self, std::intptr_t word,
                                                           std::intptr_t rest) {
  R3000& cpu = self->cpu_;
  cpu.clock_ = std::max(cpu.clock_, cpu.cop2_ready_);
  cpu.cop2_ready_ = cpu.clock_ + self->cop2_.command(static_cast<std::uint32_t>(word));
  return self->goes_on(rest) ? 1 : 0;
}

template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::geometry_load(R3000Recompiler* self, std::intptr_t address,
                                                        std::intptr_t index, std::intptr_t rest) {
  R3000& cpu = self->cpu_;
  cpu.clock_ = std::max(cpu.clock_, cpu.cop2_ready_);
  self->cop2_.write(static_cast<unsigned>(index), self->bus_.read(static_cast<std::uint32_t>(address), 4, cpu.clock_));
  self->look_at_bus();
  return self->goes_on(rest) ? 1 : 0;
}

template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::geometry_store(R3000Recompiler* self, std::intptr_t address,
                                                         std::intptr_t index, std::intptr_t rest) {
  R3000& cpu = self->cpu_;
  cpu.clock_ = std::max(cpu.clock_, cpu.cop2_ready_);
  self->bus_.write(static_cast<std::uint32_t>(address), self->cop2_.read(static_cast<unsigned>(index)), 0xffffffffu,
                   cpu.clock_);
  self->look_at_bus();
  return self->goes_on(rest) ? 1 : 0;
}

template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::multiply(R3000Recompiler* self, std::intptr_t left, std::intptr_t right,
                                                   std::intptr_t sign) {
  self->cpu_.multiply(static_cast<std::uint32_t>(left), static_cast<std::uint32_t>(right), sign != 0);
  return 0;
}

template <class Bus, class Cop2>
std::intptr_t R3000Recompiler<Bus, Cop2>::divide(R3000Recompiler* self, std::intptr_t left, std::intptr_t right,
                                                 std::intptr_t sign) {
  self->cpu_.divide(static_cast<std::uint32_t>(left), static_cast<std::uint32_t>(right), sign != 0);
  return 0;
}

// ---- one block ----

template <class Bus, class Cop2>
typename R3000Recompiler<Bus, Cop2>::Class R3000Recompiler<Bus, Cop2>::classify(std::uint32_t word,
                                                                                std::uint32_t pc) const {
  if ((context_ & kCodeBreaks) != 0 && ((pc ^ cpu_.control_[R3000::kBpc]) & cpu_.control_[R3000::kBpcm]) == 0) {
    return Class::kEnd;
  }
  const unsigned op = word >> 26;
  const unsigned function = word & 63;
  switch (op) {
  case 0x00:
    if (function == 0x08 || function == 0x09) {
      return Class::kBranch;
    }
    return (function < 0x08 && function != 0x01 && function != 0x05) || (function >= 0x10 && function < 0x14) ||
                   (function >= 0x18 && function < 0x1c) || (function >= 0x20 && function < 0x2c)
               ? Class::kPlain
               : Class::kEnd;
  case 0x01:
  case 0x02:
  case 0x03:
  case 0x04:
  case 0x05:
  case 0x06:
  case 0x07:
    return Class::kBranch;
  case 0x10: // only what reads coprocessor 0
    return rs(word) == 0 ? Class::kPlain : Class::kEnd;
  case 0x12:
    return (context_ & kGeometry) != 0 && (rs(word) >= 16 || (rs(word) & 9) == 0) ? Class::kPlain : Class::kEnd;
  case 0x32:
  case 0x3a:
    return (context_ & kGeometry) != 0 ? Class::kPlain : Class::kEnd;
  default:
    return (op >= 0x08 && op < 0x10) || (op >= 0x20 && op < 0x27) || (op >= 0x28 && op < 0x2c) || op == 0x2e
               ? Class::kPlain
               : Class::kEnd;
  }
}

// What an instruction takes when nothing special happens.
template <class Bus, class Cop2>
std::uint32_t R3000Recompiler<Bus, Cop2>::own_clocks(std::uint32_t word) {
  const unsigned op = word >> 26;
  return op >= 0x20 && op < 0x26 && op != 0x22 ? kLoadClocks : 1;
}

template <class Bus, class Cop2>
std::uint32_t R3000Recompiler<Bus, Cop2>::minds(std::uint32_t word) {
  const std::uint32_t s = 1u << rs(word);
  const std::uint32_t both = s | 1u << rt(word);
  const unsigned op = word >> 26;
  if (op >= 0x08 && op < 0x10) {
    return s;
  }
  switch (op) {
  case 0x01:
  case 0x06:
  case 0x07:
  case 0x32:
  case 0x3a:
    return s;
  case 0x02:
  case 0x03:
    return 0;
  case 0x10:
    return 1u << rt(word);
  case 0x12:
    return rs(word) >= 16 ? 0 : 1u << rt(word);
  default:
    return both;
  }
}

template <class Bus, class Cop2>
unsigned R3000Recompiler<Bus, Cop2>::loads(std::uint32_t word) {
  const unsigned op = word >> 26;
  const bool moves = (op == 0x10 && rs(word) == 0) || (op == 0x12 && rs(word) < 4);
  return moves || (op >= 0x20 && op < 0x27) ? rt(word) : 0;
}

// The instructions of the block: from the first on, to a jump, or as long as the words are known.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::gather(std::uint32_t unit) {
  count_ = 0;
  std::uint32_t clocks = 0;
  std::uint32_t pc = start_;
  const std::size_t most = short_ ? kMostInstructionsShort : kMostInstructions;
  std::size_t last = most;
  while (count_ < last) {
    if (count_ != 0 && (pc & 15) == 0) {
      const std::size_t line = pc >> 4 & 255;
      if (cpu_.tags_[line] == ((pc & 0x1ffff000) | 15)) {
        unit = find_unit(pc, 15, &cpu_.cache_[line * 4]);
      } else {
        if (!bus_.has_code(pc)) {
          return;
        }
        std::array<std::uint32_t, 4> words{};
        for (std::size_t index = 0; index < words.size(); ++index) {
          words[index] = bus_.peek(pc + static_cast<std::uint32_t>(index) * 4);
        }
        unit = find_unit(pc, 15, words.data());
      }
      if (unit == 0) {
        return;
      }
    }
    if ((units_[unit].valid >> (pc >> 2 & 3) & 1) == 0) {
      return;
    }
    const std::uint32_t word = units_[unit].words[pc >> 2 & 3];
    clocks += own_clocks(word);
    if (count_ != 0 && clocks > (short_ ? kMostClocksShort : kMostClocks)) {
      return;
    }
    instructions_[count_++] = {.word = word, .unit = unit};
    const Class what = classify(word, pc);
    pc += 4;
    if (last == most && what == Class::kEnd) {
      return;
    }
    const unsigned op = word >> 26;
    const bool always =
        what == Class::kBranch && (op == 0 || op == 2 || op == 3 || (op == 4 && rs(word) == 0 && rt(word) == 0));
    if (always && last == most) {
      last = std::min(count_ + 1, most);
    }
  }
}

template <class Bus, class Cop2>
const void* R3000Recompiler<Bus, Cop2>::compile(std::uint32_t unit, bool brief) {
  Emitter& e = emitter_;
  start_ = cpu_.pc_;
  short_ = brief;
  gather(unit);
  if (short_ && count_ > 1) { // a jump that has lost its delay slot is the next block's
    const std::uint32_t at = start_ + static_cast<std::uint32_t>(count_ - 1) * 4;
    count_ -= classify(instructions_[count_ - 1].word, at) == Class::kBranch ? 1 : 0;
  }
  ways_out_.clear();
  registers_.begin();
  clocks_ = 0;
  known_ = 4 - (start_ >> 2 & 3);
  waiting_ = 0;
  open_ = true;
  in_slot_ = false;
  left_ = 0;
  for (std::size_t index = 0; index < count_; ++index) {
    left_ += own_clocks(instructions_[index].word);
  }

  e.begin();
  begin_ = e.label();
  // The block before may have ended with a load, whose value comes now.
  const Jump pending = e.jump_if(When::kNotEqual, Width::k32, state(cpu_.pending_), number(0));
  const Label settled = e.label();
  // Every instruction has to begin before the limit.
  e.math(Math::kAdd, Width::k64, t(0), state(cpu_.clock_), number(left_));
  const Jump near = e.jump_if(When::kNotBelow, Width::k64, t(0), state(cpu_.limit_));

  std::size_t index = 0;
  pc_ = start_;
  while (open_ && index < count_ && ways_out_.size() + 16 < kMostWaysOut) {
    registers_.next();
    line_guard(index, kNext);
    const std::uint32_t word = instructions_[index].word;
    const Class what = classify(word, pc_);
    const bool minded = waiting_ != 0 && (minds(word) >> waiting_ & 1) != 0;
    if (what == Class::kPlain) {
      left_ -= own_clocks(word);
      if (minded) {
        interpret(word);
      } else {
        instruction(word, index + 1 < count_ ? &instructions_[index + 1] : nullptr);
      }
      ++index;
      pc_ += 4;
      continue;
    }
    // A branch goes with its delay slot, or the interpreter does it.
    if (what == Class::kEnd || minded || index + 1 == count_ ||
        classify(instructions_[index + 1].word, pc_ + 4) != Class::kPlain) {
      leave(kStep, pc_);
      open_ = false;
      break;
    }
    line_guard(index + 1, kStep);
    retire();
    branch(index);
    index += 2;
    pc_ += 8;
  }
  if (open_) {
    go_to(pc_);
  }

  e.here(near);
  e.move(Size::k32, state(cpu_.pc_), number(start_));
  e.move(Size::k64, t(0), number(kNear));
  Emitter::to(e.jump(), leave_);
  e.here(pending);
  const std::uint32_t first = instructions_[0].word;
  const std::uint32_t minded = classify(first, start_) == Class::kEnd ? ~0u : minds(first);
  e.move(Size::kU32, t(0), state(cpu_.pending_));
  Jump by_step;
  if (minded == ~0u) {
    by_step = e.jump();
  } else {
    e.move(Size::kU32, t(1), number(minded));
    e.math(Math::kShiftRight, Width::k64, t(1), t(1), t(0));
    e.test(Math::kAnd, Width::k32, t(1), number(1), When::kNotEqual);
    by_step = e.jump_if(When::kNotEqual);
    e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(2));
    e.math(Math::kAdd, Width::k64, t(0), t(0), Emitter::saved(0));
    e.move(Size::k32, t(1), state(cpu_.pending_value_));
    e.move(Size::k32, Emitter::at(t(0), distance(cpu_.regs_[0])), t(1));
    e.move(Size::k32, state(cpu_.pending_), number(0));
    e.to(e.jump(), settled);
  }
  e.here(by_step);
  e.move(Size::k32, state(cpu_.pc_), number(start_));
  e.move(Size::k64, t(0), number(kStep));
  Emitter::to(e.jump(), leave_);
  for (std::size_t way = 0; way < ways_out_.size(); ++way) {
    write_way_out(ways_out_[way]);
  }
  return e.finish(memory_);
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::add_clocks(std::intptr_t clocks) {
  if (clocks != 0) {
    emitter_.math(Math::kAdd, Width::k64, state(cpu_.clock_), state(cpu_.clock_), Emitter::number(clocks));
  }
}

template <class Bus, class Cop2>
typename R3000Recompiler<Bus, Cop2>::WayOut& R3000Recompiler<Bus, Cop2>::way_out(typename WayOut::Kind kind,
                                                                                 Jump jump) {
  WayOut& way = ways_out_.emplace_back();
  way.kind = kind;
  way.from[0] = jump;
  way.changed = registers_.changed();
  way.pc = pc_;
  way.before = clocks_;
  way.after = clocks_;
  way.in_slot = in_slot_;
  way.taken = slot_taken_;
  way.to_register = slot_register_;
  way.slot_next = slot_next_;
  way.rest = left_;
  return way;
}

// At the first instruction of a line, that it is still the one that the block was made from. For a delay slot this
// comes before the branch, which the interpreter does then: a block that began there would find the same.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::line_guard(std::size_t index, Reason reason) {
  if (index < known_) {
    return;
  }
  known_ = index + 4;
  const std::size_t line = (start_ + index * 4) >> 4 & 255;
  way_out(WayOut::Kind::kLeave,
          emitter_.jump_if(When::kNotEqual, Width::k32, state(cpu_.lines_[line]), number(instructions_[index].unit)))
      .reason = reason;
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::leave(Reason reason, std::uint32_t pc) {
  Emitter& e = emitter_;
  registers_.write_back();
  add_clocks(clocks_);
  e.move(Size::k32, state(cpu_.pc_), number(pc));
  e.move(Size::k64, t(0), number(reason));
  Emitter::to(e.jump(), leave_);
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::go_to(std::uint32_t target) {
  Emitter& e = emitter_;
  registers_.write_back();
  add_clocks(clocks_);
  if (target == start_) {
    e.to(e.jump(), begin_);
    return;
  }
  e.move(Size::k32, state(cpu_.pc_), number(target));
  e.move(Size::kU32, t(0), state(cpu_.lines_[target >> 4 & 255]));
  e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(kUnitShift));
  e.move(Size::k64, t(1), pointer(units_.data()));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(1));
  e.move(Size::kU32, t(1), Emitter::at(t(0), static_cast<std::intptr_t>(offsetof(Unit, address))));
  Emitter::to(e.jump_if(When::kNotEqual, Width::k64, t(1), number(target & ~15u)), missing_);
  e.go(Emitter::at(t(0), static_cast<std::intptr_t>(entries_place() + (target >> 2 & 3) * 8)));
}

// To the address in jump_to_.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::go_to_register() {
  Emitter& e = emitter_;
  registers_.write_back();
  add_clocks(clocks_);
  e.move(Size::kU32, t(2), state(cpu_.jump_to_));
  e.move(Size::k32, state(cpu_.pc_), t(2));
  e.math(Math::kShiftRight, Width::k64, t(0), t(2), number(4));
  e.math(Math::kAnd, Width::k64, t(0), t(0), number(255));
  e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(2));
  e.math(Math::kAdd, Width::k64, t(0), t(0), Emitter::saved(0));
  e.move(Size::kU32, t(0), Emitter::at(t(0), distance(cpu_.lines_[0])));
  e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(kUnitShift));
  e.move(Size::k64, t(1), pointer(units_.data()));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(1));
  e.math(Math::kAnd, Width::k64, t(1), t(2), number(0xfffffff3));
  e.move(Size::kU32, t(3), Emitter::at(t(0), static_cast<std::intptr_t>(offsetof(Unit, address))));
  Emitter::to(e.jump_if(When::kNotEqual, Width::k64, t(1), t(3)), missing_);
  e.math(Math::kAnd, Width::k64, t(2), t(2), number(12));
  e.math(Math::kShiftLeft, Width::k64, t(2), t(2), number(1));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(2));
  e.go(Emitter::at(t(0), static_cast<std::intptr_t>(entries_place())));
}

// A function of ours, whose arguments after the first are in place.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::call(const void* function, int arguments) {
  emitter_.move(Size::k64, t(0), pointer(this));
  emitter_.call(function, arguments);
}

// ---- ways out ----

// Calls the interpreter for a way out whose registers are in the state, and leaves if the block can't go on.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::call_one(const WayOut& way) {
  Emitter& e = emitter_;
  e.move(Size::k64, t(1), number(way.pc));
  if (way.in_slot) {
    e.move(Size::kU32, t(2), way.to_register ? state(cpu_.jump_to_) : number(way.slot_next));
    e.move(Size::k64, t(3), number(way.rest | (way.taken ? 0x10000u : 0u)));
    call(reinterpret_cast<const void*>(&one_in_slot), 4);
  } else {
    e.move(Size::k64, t(2), number(way.rest));
    call(reinterpret_cast<const void*>(&one), 3);
  }
  const Jump on = e.jump_if(When::kNotEqual, Width::k64, t(0), number(0));
  e.move(Size::k64, t(0), number(kDone));
  Emitter::to(e.jump(), leave_);
  e.here(on);
}

// The instruction is done, and the clock is right.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::write_after(const WayOut& way) {
  Emitter& e = emitter_;
  registers_.write_back(way.changed);
  if (way.in_slot && way.to_register) {
    e.move(Size::k32, t(1), state(cpu_.jump_to_));
    e.move(Size::k32, state(cpu_.pc_), t(1));
  } else {
    e.move(Size::k32, state(cpu_.pc_), number(way.in_slot ? way.slot_next : way.pc + 4));
  }
  e.move(Size::k64, t(0), number(kNext));
  Emitter::to(e.jump(), leave_);
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::write_interpret(const WayOut& way) {
  Emitter& e = emitter_;
  registers_.write_back(way.changed);
  call_one(way);
  add_clocks(-static_cast<std::intptr_t>(way.after));
  if (way.to != 0) {
    e.move(Size::k32, Emitter::saved(way.to), state(cpu_.pending_value_));
    e.move(Size::k32, state(cpu_.pending_), number(0));
  }
  e.to(e.jump(), way.back);
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::wait_in_state(unsigned guest, Operand value) {
  emitter_.move(Size::k32, state(cpu_.pending_value_), value);
  emitter_.move(Size::k32, state(cpu_.pending_), number(guest));
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::extend(unsigned op, Operand to, Operand from) {
  emitter_.move(op == 0x20 ? Size::kS8 : op == 0x21 ? Size::kS16 : Size::k32, to, from);
}

// Not main memory, or not at once. The address is in the first scratch register, with zeros above.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::write_load(const WayOut& way) {
  Emitter& e = emitter_;
  const unsigned op = way.word >> 26;
  const unsigned bytes = width_of(op);
  const unsigned guest = rt(way.word);
  const Operand to = way.to != 0 ? Emitter::saved(way.to) : t(5);
  const auto finish = [&] {
    if (way.to == 0 && guest != 0) {
      wait_in_state(guest, to);
    }
    e.to(e.jump(), way.back);
  };
  e.here(way.from[0]);
  Jump wrong{};
  if (bytes > 1) {
    e.test(Math::kAnd, Width::k32, t(0), number(bytes - 1), When::kNotEqual);
    wrong = e.jump_if(When::kNotEqual);
  }
  if ((context_ & kScratchpad) != 0) {
    e.math(Math::kAnd, Width::k64, t(1), t(0), number(0x7ffffc00));
    const Jump other = e.jump_if(When::kNotEqual, Width::k64, t(1), number(0x1f800000));
    e.math(Math::kAnd, Width::k64, t(1), t(0), number(0x3ff));
    e.move(Size::k64, t(2), pointer(data_.scratchpad));
    const Operand place = Emitter::at(t(2), t(1), 0);
    e.move(op == 0x24   ? Size::kU8
           : op == 0x25 ? Size::kU16
           : op == 0x20 ? Size::kS8
           : op == 0x21 ? Size::kS16
                        : Size::k32,
           to, place);
    add_clocks(1 - static_cast<std::intptr_t>(kLoadClocks));
    finish();
    e.here(other);
  }
  const Jump high = e.jump_if(When::kNotBelow, Width::k64, t(0), number(0xc0000000));
  e.here(way.from[1]);
  add_clocks(way.before + 1);
  e.move(Size::k64, t(1), t(0));
  e.move(Size::k64, t(2), number(bytes));
  e.move(Size::k64, t(3), number(way.rest));
  call(reinterpret_cast<const void*>(&read), 4);
  const Jump over = e.jump_if(When::kLess, Width::k64, t(0), number(0));
  add_clocks(-static_cast<std::intptr_t>(way.after));
  extend(op, to, t(0));
  finish();
  e.here(over);
  extend(op, t(5), t(0));
  if (guest != 0) {
    wait_in_state(guest, t(5));
  }
  write_after(way);
  if (bytes > 1) {
    e.here(wrong);
  }
  e.here(high);
  add_clocks(way.before);
  write_interpret(way);
}

// Not the bus's: the scratchpad, or an address that the interpreter has to look at. The clocks are in the state, those
// of the store among them.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::write_store(const WayOut& way) {
  Emitter& e = emitter_;
  const unsigned op = way.word >> 26;
  const unsigned bytes = width_of(op);
  if ((context_ & kScratchpad) != 0) {
    e.here(way.from[2]);
    e.math(Math::kAnd, Width::k64, t(1), t(0), number(0x3ff));
    e.move(Size::k64, t(3), pointer(data_.scratchpad));
    e.move(bytes == 1 ? Size::kU8 : bytes == 2 ? Size::kU16 : Size::k32, Emitter::at(t(3), t(1), 0), t(2));
    e.to(e.jump(), way.back);
  }
  if (bytes > 1) {
    e.here(way.from[1]);
  }
  e.here(way.from[0]);
  add_clocks(-1);
  write_interpret(way);
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::write_way_out(const WayOut& way) {
  Emitter& e = emitter_;
  switch (way.kind) {
  case WayOut::Kind::kLeave:
    e.here(way.from[0]);
    registers_.write_back(way.changed);
    add_clocks(way.before);
    e.move(Size::k32, state(cpu_.pc_), number(way.pc));
    e.move(Size::k64, t(0), number(way.reason));
    Emitter::to(e.jump(), leave_);
    break;
  case WayOut::Kind::kAfter:
    e.here(way.from[0]);
    if (way.word != 0) { // a value that was moved from the coprocessor
      wait_in_state(rt(way.word), t(0));
    }
    write_after(way);
    break;
  case WayOut::Kind::kInterpret:
    for (const Jump& from : way.from) {
      if (from.at != nullptr) {
        e.here(from);
      }
    }
    add_clocks(way.before);
    write_interpret(way);
    break;
  case WayOut::Kind::kLoad:
    write_load(way);
    break;
  case WayOut::Kind::kStore:
    write_store(way);
    break;
  case WayOut::Kind::kWait: {
    // The instruction lasts until then, which is in the second scratch register.
    e.here(way.from[0]);
    e.move(Size::k64, state(cpu_.clock_), t(1));
    e.math(Math::kAdd, Width::k64, t(1), t(1), number(way.rest));
    const Jump over = e.jump_if(When::kNotBelow, Width::k64, t(1), state(cpu_.limit_));
    add_clocks(-static_cast<std::intptr_t>(way.after));
    e.to(e.jump(), way.back);
    e.here(over);
    write_after(way);
    break;
  }
  }
}

// ---- instructions ----

// The interpreter does this one here and now.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::interpret(std::uint32_t word) {
  registers_.write_back();
  registers_.forget();
  add_clocks(clocks_);
  WayOut way;
  way.word = word;
  way.pc = pc_;
  way.rest = left_;
  way.in_slot = in_slot_;
  way.taken = slot_taken_;
  way.to_register = slot_register_;
  way.slot_next = slot_next_;
  call_one(way);
  clocks_ = 0;
  waiting_ = loads(word);
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::retire() {
  if (waiting_ != 0) {
    emitter_.move(Size::k32, registers_.write(static_cast<int>(waiting_)), state(cpu_.pending_value_));
    emitter_.move(Size::k32, state(cpu_.pending_), number(0));
    waiting_ = 0;
    registers_.next();
  }
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::instruction(std::uint32_t word, const Instruction* next) {
  retire();
  next_ = next;
  translate(word);
}

// What a function gave is no: the block ends after this instruction.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::leave_unless_on() {
  way_out(WayOut::Kind::kAfter, emitter_.jump_if(When::kEqual, Width::k64, t(0), number(0)));
}

// A value from the coprocessor, below zero if the block has to end.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::loaded(unsigned guest) {
  Emitter& e = emitter_;
  way_out(WayOut::Kind::kAfter, e.jump_if(When::kLess, Width::k64, t(0), number(0))).word = guest << 16;
  if (guest == 0) {
    return;
  }
  // The next instruction finds the old value; if it doesn't look, the new one can be there already.
  if (next_ != nullptr && classify(next_->word, pc_ + 4) != Class::kEnd && (minds(next_->word) >> guest & 1) == 0) {
    e.move(Size::k32, registers_.write(static_cast<int>(guest)), t(0));
  } else {
    wait_in_state(guest, t(0));
    waiting_ = guest;
  }
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::address_of_data(std::uint32_t word) {
  Emitter& e = emitter_;
  if (rs(word) == 0) {
    e.move(Size::k64, t(0), number(immediate(word)));
    return;
  }
  const Operand base = source(rs(word));
  if (immediate(word) == 0) {
    e.move(Size::kU32, t(0), base);
  } else {
    e.math(Math::kAdd, Width::k32, t(0), base, Emitter::number(static_cast<std::int16_t>(word)));
    e.move(Size::kU32, t(0), t(0));
  }
}

// The host's register for a guest's that is written, but only after a jump out. `changed` is what is to be written back
// there: without this register, if it wasn't changed before.
template <class Bus, class Cop2>
int R3000Recompiler<Bus, Cop2>::write_late(unsigned guest, Cache::Changed& changed) {
  const auto wanted = static_cast<int>(guest);
  const Cache::Changed first = changed;
  static_cast<void>(registers_.write(wanted));
  changed = registers_.changed();
  int host = 0;
  for (std::size_t index = 0; index < changed.size(); ++index) {
    if (changed[index] == wanted) {
      host = static_cast<int>(index) + 1;
      if (first[index] != wanted) {
        changed[index] = -1;
      }
    }
  }
  return host;
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::load(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned op = word >> 26;
  if ((context_ & kDataBreaks) != 0 || op == 0x22 || op == 0x26) {
    interpret(word);
    return;
  }
  const unsigned bytes = width_of(op);
  const unsigned guest = rt(word);
  const bool waits = guest != 0 && (next_ == nullptr || classify(next_->word, pc_ + 4) == Class::kEnd ||
                                    (minds(next_->word) >> guest & 1) != 0);
  address_of_data(word);
  Operand to = t(5);
  int host = 0;
  Cache::Changed changed = registers_.changed();
  if (guest != 0 && !waits) {
    host = write_late(guest, changed);
    to = Emitter::saved(host);
  }
  // Main memory, in any segment, and aligned.
  e.test(Math::kAnd, Width::k32, t(0), number(0x1f800000 | (bytes - 1)), When::kNotEqual);
  const Jump elsewhere = e.jump_if(When::kNotEqual);
  e.math(Math::kAdd, Width::k64, t(1), state(cpu_.clock_), number(clocks_ + 1));
  const Jump busy = e.jump_if(When::kBelow, Width::k64, t(1), state(cpu_.memory_free_));
  e.math(Math::kAnd, Width::k64, t(1), t(0), number(data_.mask));
  e.move(Size::k64, t(2), pointer(data_.ram));
  e.move(op == 0x20   ? Size::kS8
         : op == 0x21 ? Size::kS16
         : op == 0x24 ? Size::kU8
         : op == 0x25 ? Size::kU16
                      : Size::k32,
         to, Emitter::at(t(2), t(1), 0));
  if (waits) {
    wait_in_state(guest, to);
  }
  WayOut& way = way_out(WayOut::Kind::kLoad, elsewhere);
  way.from[1] = busy;
  way.changed = changed;
  way.word = word;
  way.after = clocks_ + kLoadClocks;
  way.to = host;
  way.back = e.label();
  clocks_ += kLoadClocks;
  waiting_ = waits ? guest : 0;
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::store(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned op = word >> 26;
  if ((context_ & kDataBreaks) != 0 || op == 0x2a || op == 0x2e) {
    interpret(word);
    return;
  }
  const unsigned bytes = width_of(op);
  address_of_data(word);
  e.move(Size::k32, t(2), source(rt(word)));
  add_clocks(clocks_ + 1);
  clocks_ = 0;
  Jump scratchpad{};
  if ((context_ & kScratchpad) != 0) {
    e.math(Math::kAnd, Width::k64, t(1), t(0), number(0x7ffffc00 | (bytes - 1)));
    scratchpad = e.jump_if(When::kEqual, Width::k64, t(1), number(0x1f800000));
  }
  const Jump high = e.jump_if(When::kNotBelow, Width::k64, t(0), number(0xc0000000));
  Jump wrong{};
  if (bytes > 1) {
    e.test(Math::kAnd, Width::k32, t(0), number(bytes - 1), When::kNotEqual);
    wrong = e.jump_if(When::kNotEqual);
  }
  e.move(Size::k64, t(1), t(0));
  e.move(Size::k64, t(3), number(left_ | bytes << 16));
  call(reinterpret_cast<const void*>(&write), 4);
  leave_unless_on();
  WayOut& way = way_out(WayOut::Kind::kStore, high);
  way.from[1] = wrong;
  way.from[2] = scratchpad;
  way.word = word;
  way.back = e.label();
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::geometry(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned op = word >> 26;
  if (op != 0x12) { // LWC2 and SWC2
    if ((context_ & kDataBreaks) != 0) {
      interpret(word);
      return;
    }
    address_of_data(word);
    e.test(Math::kAnd, Width::k32, t(0), number(3), When::kNotEqual);
    const Jump wrong = e.jump_if(When::kNotEqual);
    const Jump high = e.jump_if(When::kNotBelow, Width::k64, t(0), number(0xc0000000));
    const std::uint32_t before = clocks_;
    add_clocks(clocks_ + 1);
    e.move(Size::k64, t(1), t(0));
    e.move(Size::k64, t(2), number(rt(word)));
    e.move(Size::k64, t(3), number(left_));
    call(op == 0x32 ? reinterpret_cast<const void*>(&geometry_load) : reinterpret_cast<const void*>(&geometry_store),
         4);
    clocks_ = 0;
    leave_unless_on();
    WayOut& way = way_out(WayOut::Kind::kInterpret, wrong);
    way.from[1] = high;
    way.word = word;
    way.before = before;
    way.back = e.label();
    return;
  }
  if (rs(word) >= 16) {
    e.move(Size::k64, t(1), number(word));
    e.move(Size::k64, t(2), number(left_));
    add_clocks(clocks_ + 1);
    clocks_ = 0;
    call(reinterpret_cast<const void*>(&geometry_command), 3);
    leave_unless_on();
    return;
  }
  const std::uint32_t index = rd(word) + (rs(word) & 2) * 16;
  if (rs(word) >= 4) {
    e.move(Size::k32, t(2), source(rt(word)));
    e.move(Size::k64, t(1), number(index));
    e.move(Size::k64, t(3), number(left_));
    add_clocks(clocks_ + 1);
    clocks_ = 0;
    call(reinterpret_cast<const void*>(&geometry_write), 4);
    leave_unless_on();
    return;
  }
  e.move(Size::k64, t(1), number(index));
  e.move(Size::k64, t(2), number(left_));
  add_clocks(clocks_ + 1);
  clocks_ = 0;
  call(reinterpret_cast<const void*>(&geometry_read), 3);
  loaded(rt(word));
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::delay_slot(std::size_t index, std::uint32_t next, bool taken) {
  const std::uint32_t pc = pc_;
  pc_ = start_ + static_cast<std::uint32_t>(index) * 4;
  in_slot_ = true;
  slot_next_ = next;
  slot_taken_ = taken;
  registers_.next();
  // What comes after a branch that is taken isn't known here.
  instruction(instructions_[index].word, !taken && index + 1 < count_ ? &instructions_[index + 1] : nullptr);
  in_slot_ = false;
  slot_register_ = false;
  pc_ = pc;
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::branch(std::size_t index) {
  Emitter& e = emitter_;
  const std::uint32_t word = instructions_[index].word;
  const unsigned op = word >> 26;
  const std::uint32_t link = pc_ + 8;
  left_ -= 1 + own_clocks(instructions_[index + 1].word);
  const auto set_link = [&](unsigned guest) {
    if (guest != 0) {
      e.move(Size::k32, registers_.write(static_cast<int>(guest)), number(link));
    }
  };
  if (op == 0) { // JR and JALR
    e.move(Size::k32, t(0), source(rs(word)));
    e.move(Size::k32, state(cpu_.jump_to_), t(0));
    if ((word & 63) == 0x09) {
      set_link(rd(word));
    }
    ++clocks_;
    slot_register_ = true;
    delay_slot(index + 1, 0, true);
    go_to_register();
    open_ = false;
    return;
  }
  if (op == 2 || op == 3) {
    if (op == 3) {
      set_link(31);
    }
    const std::uint32_t target = ((pc_ + 4) & 0xf0000000) | (word & 0x03ffffff) << 2;
    ++clocks_;
    delay_slot(index + 1, target, true);
    go_to(target);
    open_ = false;
    return;
  }

  const std::uint32_t target = pc_ + 4 + (immediate(word) << 2);
  const bool links = op == 1 && (rt(word) == 16 || rt(word) == 17);
  Operand left = in_register(rs(word));
  Operand right = number(0);
  When unless = When::kEqual; // the opposite of the branch's
  switch (op) {
  case 1:
    unless = (rt(word) & 1) != 0 ? When::kLess : When::kNotLess;
    break;
  case 4:
  case 5:
    unless = op == 4 ? When::kNotEqual : When::kEqual;
    right = source(rt(word));
    break;
  case 6:
    unless = When::kGreater;
    break;
  default:
    unless = When::kNotGreater;
    break;
  }
  if (links) {
    e.move(Size::k32, t(0), left);
    left = t(0);
    set_link(31);
  }
  const Jump otherwise = e.jump_if(unless, Width::k32, left, right);
  ++clocks_;
  const Cache::Slots slots = registers_.slots();
  const std::uint32_t clocks = clocks_;
  delay_slot(index + 1, target, true);
  go_to(target);
  e.here(otherwise);
  registers_.set_slots(slots);
  clocks_ = clocks;
  waiting_ = 0;
  delay_slot(index + 1, pc_ + 8, false);
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::compare(unsigned to, When when, Operand a, Operand b) {
  if (to != 0) {
    const Operand result = registers_.write(static_cast<int>(to));
    emitter_.compare(Width::k32, a, b, when);
    emitter_.set(result, when);
  }
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::translate(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned op = word >> 26;
  const unsigned to = rt(word);
  const Operand value = Emitter::number(static_cast<std::int16_t>(word));
  switch (op) {
  case 0x00:
    special(word);
    return;
  case 0x08: { // ADDI
    const Operand left = in_register(rs(word));
    // The register is as it was if there is an exception.
    Cache::Changed changed = registers_.changed();
    const Operand result = to != 0 ? Emitter::saved(write_late(to, changed)) : t(2);
    e.math(Math::kAdd, Width::k32, t(1), left, value, When::kOverflow);
    WayOut& way = way_out(WayOut::Kind::kInterpret, e.jump_if(When::kOverflow));
    way.changed = changed;
    way.word = word;
    way.back = e.label();
    e.move(Size::k32, result, t(1));
    break;
  }
  case 0x09: // ADDIU
    if (to != 0) {
      if (rs(word) == 0) {
        e.move(Size::k32, registers_.write(static_cast<int>(to)), value);
      } else {
        const Operand left = source(rs(word));
        e.math(Math::kAdd, Width::k32, registers_.write(static_cast<int>(to)), left, value);
      }
    }
    break;
  case 0x0a: // SLTI
    compare(to, When::kLess, in_register(rs(word)), value);
    break;
  case 0x0b: // SLTIU
    compare(to, When::kBelow, in_register(rs(word)), value);
    break;
  case 0x0c: // ANDI
  case 0x0d: // ORI
  case 0x0e: // XORI
    if (to != 0) {
      const Operand left = in_register(rs(word));
      e.math(op == 0x0c   ? Math::kAnd
             : op == 0x0d ? Math::kOr
                          : Math::kXor,
             Width::k32, registers_.write(static_cast<int>(to)), left, number(word & 0xffff));
    }
    break;
  case 0x0f: // LUI
    if (to != 0) {
      e.move(Size::k32, registers_.write(static_cast<int>(to)), number(word << 16));
    }
    break;
  case 0x10: // MFC0
    interpret(word);
    return;
  case 0x12:
  case 0x32:
  case 0x3a:
    geometry(word);
    return;
  default:
    if ((op & 8) != 0) {
      store(word);
    } else {
      load(word);
    }
    return;
  }
  ++clocks_;
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::shift(Math math, std::uint32_t word, Operand by) {
  if (rd(word) != 0) {
    const Operand from = in_register(rt(word));
    emitter_.math(math, Width::k32, registers_.write(static_cast<int>(rd(word))), from, by);
  }
}

// MFHI and MFLO wait until the multiplier is ready.
template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::from_multiplier(const std::uint32_t& half, unsigned to) {
  Emitter& e = emitter_;
  if (to != 0) {
    e.move(Size::k32, registers_.write(static_cast<int>(to)), state(half));
  }
  e.math(Math::kAdd, Width::k64, t(0), state(cpu_.clock_), number(clocks_ + 1));
  e.move(Size::k64, t(1), state(cpu_.hilo_ready_));
  WayOut& way = way_out(WayOut::Kind::kWait, e.jump_if(When::kBelow, Width::k64, t(0), t(1)));
  way.after = clocks_ + 1;
  way.back = e.label();
}

template <class Bus, class Cop2>
void R3000Recompiler<Bus, Cop2>::special(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned function = word & 63;
  const unsigned to = rd(word);
  switch (function) {
  case 0x00:
  case 0x02:
  case 0x03: {
    const Math math = function == 0 ? Math::kShiftLeft : function == 2 ? Math::kShiftRight : Math::kShiftRightSigned;
    shift(math, word, number(word >> 6 & 31));
    break;
  }
  case 0x04:
  case 0x06:
  case 0x07:
    if (to != 0) {
      const Math math = function == 4 ? Math::kShiftLeft : function == 6 ? Math::kShiftRight : Math::kShiftRightSigned;
      e.move(Size::k32, t(1), source(rs(word)));
      e.math(Math::kAnd, Width::k32, t(1), t(1), number(31));
      shift(math, word, t(1));
    }
    break;
  case 0x10:
    from_multiplier(cpu_.hi_, to);
    break;
  case 0x12:
    from_multiplier(cpu_.lo_, to);
    break;
  case 0x11:
    e.move(Size::k32, state(cpu_.hi_), source(rs(word)));
    break;
  case 0x13:
    e.move(Size::k32, state(cpu_.lo_), source(rs(word)));
    break;
  case 0x18:
  case 0x19:
  case 0x1a:
  case 0x1b:
    e.move(Size::k32, t(1), source(rs(word)));
    e.move(Size::k32, t(2), source(rt(word)));
    e.move(Size::k64, t(3), number((function & 1) == 0 ? 1 : 0));
    add_clocks(clocks_ + 1);
    clocks_ = 0;
    call(function < 0x1a ? reinterpret_cast<const void*>(&multiply) : reinterpret_cast<const void*>(&divide), 4);
    return;
  case 0x20:   // ADD
  case 0x22: { // SUB
    const Operand left = in_register(rs(word));
    const Operand right = source(rt(word));
    Cache::Changed changed = registers_.changed();
    const Operand result = to != 0 ? Emitter::saved(write_late(to, changed)) : t(2);
    e.math(function == 0x20 ? Math::kAdd : Math::kSubtract, Width::k32, t(1), left, right, When::kOverflow);
    WayOut& way = way_out(WayOut::Kind::kInterpret, e.jump_if(When::kOverflow));
    way.changed = changed;
    way.word = word;
    way.back = e.label();
    e.move(Size::k32, result, t(1));
    break;
  }
  case 0x2a:
  case 0x2b: {
    const Operand left = in_register(rs(word));
    compare(to, function == 0x2a ? When::kLess : When::kBelow, left, source(rt(word)));
    break;
  }
  default: {
    if (to == 0) {
      break;
    }
    const Operand left = in_register(rs(word));
    const Operand right = source(rt(word));
    const Operand result = registers_.write(static_cast<int>(to));
    const Math math = function == 0x21   ? Math::kAdd
                      : function == 0x23 ? Math::kSubtract
                      : function == 0x24 ? Math::kAnd
                      : function == 0x26 ? Math::kXor
                                         : Math::kOr;
    e.math(math, Width::k32, result, left, right);
    if (function == 0x27) { // NOR
      e.math(Math::kXor, Width::k32, result, result, Emitter::number(-1));
    }
    break;
  }
  }
  ++clocks_;
}

} // namespace vitrine::devices
