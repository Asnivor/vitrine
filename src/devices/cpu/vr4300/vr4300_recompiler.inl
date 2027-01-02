// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The recompiler's code: included by vr4300.h.

#pragma once

namespace vitrine::devices {

template <class Link>
void Vr4300<Link>::use_recompiler(bool on) {
  if (!on) {
    recompiler_.reset();
  } else if (recompiler_ == nullptr) {
    auto made = std::make_unique<Vr4300Recompiler<Link>>(*this);
    if (made->available()) {
      recompiler_ = std::move(made);
    }
  }
}

template <class Link>
Vr4300Recompiler<Link>::Vr4300Recompiler(Cpu& cpu)
    : cpu_(cpu), registers_(emitter_, places_, Size::k64), units_(kUnits), buckets_(kBuckets) {
  for (std::size_t index = 0; index < cpu.r_.size(); ++index) {
    places_[index] = distance(cpu.r_[index]);
  }
  places_[kLo] = distance(cpu.lo_);
  places_[kHi] = distance(cpu.hi_);
  ways_out_.reserve(kMostWaysOut);
  if (memory_.available()) {
    make_frame();
  }
}

template <class Link>
void Vr4300Recompiler<Link>::make_frame() {
  Emitter& e = emitter_;
  e.begin(true);
  e.go(Emitter::saved(1));
  const Label missing = e.label();
  e.move(Size::k64, t(0), Emitter::number(kNext));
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

template <class Link>
void Vr4300Recompiler<Link>::drop_all() {
  memory_.drop();
  buckets_.assign(kBuckets, 0);
  lines_.fill(0);
  used_ = 1;
}

// ---- running ----

template <class Link>
std::uint32_t Vr4300Recompiler<Link>::find_unit(std::uint64_t address, std::uint32_t physical,
                                                std::span<const std::uint32_t> words) {
  std::uint64_t hash = address ^ cpu_.context_;
  for (const std::uint32_t word : words) {
    hash = (hash ^ word) * 0x9E3779B97F4A7C15u;
    hash ^= hash >> 32;
  }
  std::uint32_t& bucket = buckets_[hash & (kBuckets - 1)];
  for (std::uint32_t index = bucket; index != 0; index = units_[index].next) {
    const Unit& unit = units_[index];
    if (unit.address == address && unit.physical == physical && unit.context == cpu_.context_ &&
        std::equal(words.begin(), words.end(), unit.words.begin())) {
      return index;
    }
  }
  if (used_ == kUnits) {
    return 0;
  }
  Unit& unit = units_[used_];
  unit.address = address;
  unit.physical = physical;
  unit.context = cpu_.context_;
  unit.next = bucket;
  std::copy(words.begin(), words.end(), unit.words.begin());
  unit.entries.fill(missing_);
  bucket = used_;
  return used_++;
}

template <class Link>
bool Vr4300Recompiler<Link>::enter_line() {
  return know_line(cpu_.pc_, true) && cpu_.clocks_ < cpu_.limit_;
}

template <class Link>
bool Vr4300Recompiler<Link>::know_line(std::uint64_t pc, bool fill) {
  Cpu& cpu = cpu_;
  const std::size_t line = pc >> 5 & 0x1FF;
  if (units_[lines_[line]].address == (pc & ~std::uint64_t{0x1C})) {
    return true;
  }
  const typename Cpu::Segment segment = cpu.segment(pc);
  std::uint32_t physical = 0;
  if ((pc & 3) != 0 || cpu.little_ || (segment != Cpu::Segment::kCached && segment != Cpu::Segment::kMapped) ||
      !cpu.where(pc, physical)) {
    return false;
  }
  if (segment == Cpu::Segment::kMapped) {
    typename Cpu::Physical to;
    if (!cpu.template mapped<Cpu::Access::kFetch>(pc, to) || !to.cached) { // no exception: where() has been there
      return false;
    }
  }
  if (cpu.code_tags_[line] != Cpu::label(physical)) {
    if (!fill) {
      return false;
    }
    ++cpu.clocks_; // the instruction's own, which the machine may see
    cpu.fill_code(pc, physical);
    --cpu.clocks_;
  }
  const std::span<const std::uint32_t> words(&cpu.code_[line * 8], 8);
  std::uint32_t unit = find_unit(pc & ~std::uint64_t{0x1F}, physical & ~0x1Fu, words);
  if (unit == 0) {
    drop_all();
    unit = find_unit(pc & ~std::uint64_t{0x1F}, physical & ~0x1Fu, words);
  }
  lines_[line] = unit;
  return true;
}

template <class Link>
void Vr4300Recompiler<Link>::run() {
  Cpu& cpu = cpu_;
  if (cpu.delay_) {
    const std::uint64_t slot = cpu.pc_;
    cpu.step();
    // A line may be reached by its first word alone, in the delay slot of a branch at the end of the line before. The
    // branch's block waits for the line to be known, and would be left here for ever.
    if ((slot & 0x1C) == 0) {
      know_line(slot, false);
    }
    return;
  }
  if (!enter_line()) {
    cpu.step();
    return;
  }
  const std::size_t line = cpu.pc_ >> 5 & 0x1FF;
  const std::size_t place = cpu.pc_ >> 2 & 7;
  if (units_[lines_[line]].entries[place] == missing_) {
    const void* code = compile(lines_[line]);
    if (code == nullptr) { // no more room
      drop_all();
      if (!enter_line()) {
        cpu.step();
        return;
      }
      code = compile(lines_[line]);
      if (code == nullptr) {
        cpu.step();
        return;
      }
    }
    units_[lines_[line]].entries[place] = code;
  }
  const std::intptr_t reason = enter_(&cpu, units_[lines_[line]].entries[place]);
  if (reason == kDone) {
    return;
  }
  cpu.go_to(cpu.pc_);
  if (reason == kStep) {
    if (cpu.clocks_ < cpu.limit_) {
      cpu.step();
    }
  } else if (reason == kNear) {
    // An access to memory may have put the limit off, and then there is room for blocks again.
    const std::uint64_t limit = cpu.limit_;
    while (cpu.clocks_ < cpu.limit_ && cpu.limit_ == limit) {
      cpu.step();
    }
  }
}

// An instruction by the interpreter. Whether the block may go on: 0 if not, and then the state is as after a step.
template <class Link>
std::intptr_t Vr4300Recompiler<Link>::one(Cpu* cpu, std::intptr_t word, std::intptr_t pc, std::intptr_t rest) {
  cpu->pc_ = static_cast<std::uint64_t>(pc);
  cpu->next_ = cpu->pc_ + 4;
  cpu->after_ = cpu->pc_ + 8;
  cpu->next_delay_ = false;
  ++cpu->clocks_;
  cpu->execute(static_cast<std::uint32_t>(word));
  if (cpu->next_ == cpu->pc_ + 4 && cpu->clocks_ + static_cast<std::uint64_t>(rest) < cpu->limit_) {
    return 1;
  }
  cpu->pc_ = cpu->next_;
  cpu->delay_ = cpu->next_delay_;
  return 0;
}

// The same in a delay slot: jump_to_ has the address that comes after it.
template <class Link>
std::intptr_t Vr4300Recompiler<Link>::one_in_slot(Cpu* cpu, std::intptr_t word, std::intptr_t pc, std::intptr_t rest) {
  const std::uint64_t next = cpu->jump_to_;
  cpu->pc_ = static_cast<std::uint64_t>(pc);
  cpu->next_ = next;
  cpu->after_ = next + 4;
  cpu->delay_ = true;
  cpu->next_delay_ = false;
  ++cpu->clocks_;
  cpu->execute(static_cast<std::uint32_t>(word));
  const bool on = cpu->next_ == next && cpu->clocks_ + static_cast<std::uint64_t>(rest) < cpu->limit_;
  cpu->pc_ = cpu->next_;
  cpu->delay_ = cpu->next_delay_;
  return on ? 1 : 0;
}

template <class Link>
template <int kFormat>
std::intptr_t Vr4300Recompiler<Link>::float_now(Cpu* cpu, std::intptr_t instruction) {
  const auto word = static_cast<std::uint32_t>(instruction);
  vr4300::FloatResult result{};
  if constexpr (kFormat == 0x10) {
    result = cpu->template float_result<std::uint32_t>(word);
  } else if constexpr (kFormat == 0x11) {
    result = cpu->template float_result<std::uint64_t>(word);
  } else {
    result = cpu->float_result_from_integer(word);
  }
  const std::uint32_t enabled = (cpu->control_ >> vr4300::kEnableShift & 0x1F) | vr4300::kUnimplemented;
  if ((result.raised & enabled) != 0) {
    return 0;
  }
  std::uint32_t control = (cpu->control_ & ~vr4300::kCauseBits) | result.raised << vr4300::kCauseShift |
                          result.raised << vr4300::kFlagShift;
  if ((word & 63) >= 0x30) {
    control = (control & ~vr4300::kCondition) | (result.bits != 0 ? vr4300::kCondition : 0);
  } else {
    cpu->f_[word >> 6 & 31] = result.bits;
  }
  cpu->control_ = control;
  return 1;
}

// ---- one block ----

template <class Link>
typename Vr4300Recompiler<Link>::Class Vr4300Recompiler<Link>::classify(std::uint32_t word) const {
  const unsigned function = word & 63;
  switch (word >> 26) {
  case 0x00:
    if (function == 0x08 || function == 0x09) {
      return Class::kBranch;
    }
    return function == 0x0C || function == 0x0D ? Class::kEnd : Class::kPlain;
  case 0x01:
    return (rt(word) & 0x0C) == 0 ? Class::kBranch : Class::kPlain;
  case 0x02:
  case 0x03:
  case 0x04:
  case 0x05:
  case 0x06:
  case 0x07:
  case 0x14:
  case 0x15:
  case 0x16:
  case 0x17:
    return Class::kBranch;
  case 0x10: // only what reads coprocessor 0
    return rs(word) < 2 ? Class::kPlain : Class::kEnd;
  case 0x11:
    if ((cpu_.context_ & Cpu::kUse1) == 0) {
      return Class::kEnd;
    }
    return rs(word) == 8 ? (rt(word) < 4 ? Class::kBranch : Class::kEnd) : Class::kPlain;
  case 0x31:
  case 0x35:
  case 0x39:
  case 0x3D:
    return (cpu_.context_ & Cpu::kUse1) == 0 ? Class::kEnd : Class::kPlain;
  case 0x2F: // the cache's lines may be this code's
    return Class::kEnd;
  default:
    return Class::kPlain;
  }
}

// The most that an instruction takes when nothing special happens.
template <class Link>
std::uint32_t Vr4300Recompiler<Link>::own_clocks(std::uint32_t word) {
  const unsigned op = word >> 26;
  const unsigned function = word & 63;
  if (op >= 0x20 || op == 0x1A || op == 0x1B) {
    return 2;
  }
  if (op == 0) {
    switch (function) {
    case 0x18:
    case 0x19:
      return 5;
    case 0x1A:
    case 0x1B:
      return 37;
    case 0x1C:
    case 0x1D:
      return 8;
    case 0x1E:
    case 0x1F:
      return 69;
    default:
      return 1;
    }
  }
  if (op == 0x11 && rs(word) >= 0x10) {
    return function == 0x06 ? 1 : 1 + Cpu::float_clocks(word);
  }
  return 1;
}

// The instructions of the block: from the first on, to a jump, or as long as the words are known.
template <class Link>
void Vr4300Recompiler<Link>::gather(std::uint32_t unit) {
  count_ = 0;
  std::uint32_t clocks = 0;
  std::uint64_t pc = start_;
  std::size_t last = kMostInstructions;
  while (count_ < last) {
    if (count_ != 0 && (pc & 0x1F) == 0) {
      if ((pc & 0xFFF) == 0) {
        return;
      }
      const std::uint32_t physical = units_[unit].physical + 0x20;
      const std::size_t line = pc >> 5 & 0x1FF;
      std::array<std::uint32_t, 8> words{};
      if (cpu_.code_tags_[line] == Cpu::label(physical)) {
        std::copy_n(&cpu_.code_[line * 8], 8, words.begin());
      } else if (!cpu_.link_.peek_line(physical, std::span(words))) {
        return;
      }
      unit = find_unit(pc, physical, words);
      if (unit == 0) {
        return;
      }
    }
    const std::uint32_t word = units_[unit].words[pc >> 2 & 7];
    clocks += own_clocks(word);
    if (count_ != 0 && clocks > kMostClocks) {
      return;
    }
    instructions_[count_++] = {.word = word, .unit = unit};
    pc += 4;
    const Class what = classify(word);
    if (last == kMostInstructions && what == Class::kEnd) {
      return;
    }
    const unsigned op = word >> 26;
    const bool always =
        (op == 0 && what == Class::kBranch) || op == 2 || op == 3 || (op == 4 && rs(word) == 0 && rt(word) == 0);
    if (always && last == kMostInstructions) {
      last = std::min(count_ + 1, kMostInstructions);
    }
  }
}

template <class Link>
const void* Vr4300Recompiler<Link>::compile(std::uint32_t unit) {
  Emitter& e = emitter_;
  start_ = cpu_.pc_;
  gather(unit);
  ways_out_.clear();
  registers_.begin();
  clocks_ = 0;
  known_ = 8 - (start_ >> 2 & 7);
  open_ = true;
  in_slot_ = false;
  std::uint32_t most = 0;
  for (std::size_t index = 0; index < count_; ++index) {
    most += own_clocks(instructions_[index].word);
  }
  left_ = most;

  e.begin();
  begin_ = e.label();
  // Every instruction has to begin before the next event.
  e.math(Math::kAdd, Width::k64, t(0), state(cpu_.clocks_), number(most));
  Jump near = e.jump_if(When::kNotBelow, Width::k64, t(0), state(cpu_.limit_));

  pc_ = start_;
  if (idles()) { // as often as it goes round before the next event, all at once
    line_guard(1, kStep);
    e.move(Size::k64, t(0), state(cpu_.limit_));
    e.math(Math::kSubtract, Width::k64, t(0), t(0), state(cpu_.clocks_));
    e.math(Math::kSubtract, Width::k64, t(0), t(0), number(1));
    e.math(Math::kAnd, Width::k64, t(0), t(0), number(~std::uint64_t{1}));
    e.math(Math::kAdd, Width::k64, t(0), t(0), state(cpu_.clocks_));
    e.move(Size::k64, state(cpu_.clocks_), t(0));
    open_ = false;
    count_ = 0;
  }
  std::size_t index = 0;
  while (open_ && index < count_ && ways_out_.size() + 16 < kMostWaysOut) {
    registers_.next();
    line_guard(index, kNext);
    const std::uint32_t word = instructions_[index].word;
    const Class what = classify(word);
    if (what == Class::kEnd) {
      leave(kStep, pc_);
      open_ = false;
      break;
    }
    if (what == Class::kPlain) {
      left_ -= own_clocks(word);
      translate(word);
      ++index;
      pc_ += 4;
      continue;
    }
    if (index + 1 == count_ || classify(instructions_[index + 1].word) != Class::kPlain) {
      leave(kStep, pc_); // without its delay slot
      open_ = false;
      break;
    }
    line_guard(index + 1, kStep);
    branch(index);
    index += 2;
    pc_ += 8;
  }
  if (open_) {
    go_to(pc_);
  }
  e.here(near);
  e.move(Size::k64, state(cpu_.pc_), number(start_));
  e.move(Size::k64, t(0), number(kNear));
  Emitter::to(e.jump(), leave_);
  for (std::size_t way = 0; way < ways_out_.size(); ++way) {
    write_way_out(ways_out_[way]);
  }
  return e.finish(memory_);
}

// A jump to itself with nothing in its delay slot: the program waits for an interrupt.
template <class Link>
bool Vr4300Recompiler<Link>::idles() const {
  const std::uint32_t word = instructions_[0].word;
  const auto here = static_cast<std::uint32_t>(start_ >> 2) & 0x3FFFFFF;
  const bool again = word == 0x1000FFFF || (word == (2u << 26 | here) && (start_ & 0xFFFFFFC) != 0xFFFFFFC);
  return count_ >= 2 && again && instructions_[1].word == 0;
}

template <class Link>
void Vr4300Recompiler<Link>::add_clocks(std::uint32_t clocks) {
  if (clocks != 0) {
    emitter_.math(Math::kAdd, Width::k64, state(cpu_.clocks_), state(cpu_.clocks_), number(clocks));
  }
}

template <class Link>
typename Vr4300Recompiler<Link>::WayOut& Vr4300Recompiler<Link>::way_out(typename WayOut::Kind kind, Jump jump) {
  WayOut& way = ways_out_.emplace_back();
  way.kind = kind;
  way.from = jump;
  way.changed = registers_.changed();
  way.pc = pc_;
  way.before = clocks_;
  way.in_slot = in_slot_;
  way.slot_next = slot_next_;
  way.rest = left_;
  return way;
}

// At the first instruction of a line, that it is still the one that the block was made from. For a delay slot this
// comes before the branch, which the interpreter does then: a block that began there would find the same.
template <class Link>
void Vr4300Recompiler<Link>::line_guard(std::size_t index, Reason reason) {
  if (index < known_) {
    return;
  }
  known_ = index + 8;
  const std::uint64_t pc = start_ + index * 4;
  const std::size_t place = pc >> 5 & 0x1FF;
  emitter_.move(Size::k64, t(0), Emitter::number(reinterpret_cast<std::intptr_t>(&lines_[place])));
  emitter_.move(Size::k32, t(1), Emitter::at(t(0), 0));
  way_out(WayOut::Kind::kLeave, emitter_.jump_if(When::kNotEqual, Width::k32, t(1), number(instructions_[index].unit)))
      .reason = reason;
}

template <class Link>
void Vr4300Recompiler<Link>::leave(Reason reason, std::uint64_t pc) {
  Emitter& e = emitter_;
  registers_.write_back();
  add_clocks(clocks_);
  e.move(Size::k64, state(cpu_.pc_), number(pc));
  e.move(Size::k64, t(0), number(reason));
  Emitter::to(e.jump(), leave_);
}

template <class Link>
void Vr4300Recompiler<Link>::go_to(std::uint64_t target) {
  Emitter& e = emitter_;
  registers_.write_back();
  add_clocks(clocks_);
  if (target == start_) {
    e.to(e.jump(), begin_);
    return;
  }
  e.move(Size::k64, state(cpu_.pc_), number(target));
  if ((target & 3) != 0) {
    Emitter::to(e.jump(), missing_);
    return;
  }
  e.move(Size::k64, t(0), Emitter::number(reinterpret_cast<std::intptr_t>(&lines_[target >> 5 & 0x1FF])));
  e.move(Size::kU32, t(0), Emitter::at(t(0), 0));
  e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(kUnitShift));
  e.move(Size::k64, t(1), Emitter::number(reinterpret_cast<std::intptr_t>(units_.data())));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(1));
  Emitter::to(e.jump_if(When::kNotEqual, Width::k64, Emitter::at(t(0), 0), number(target & ~std::uint64_t{0x1F})),
              missing_);
  e.go(Emitter::at(t(0), static_cast<std::intptr_t>(offsetof(Unit, entries) + (target >> 2 & 7) * 8)));
}

// To the address in jump_to_.
template <class Link>
void Vr4300Recompiler<Link>::go_to_register() {
  Emitter& e = emitter_;
  registers_.write_back();
  add_clocks(clocks_);
  e.move(Size::k64, t(2), state(cpu_.jump_to_));
  e.move(Size::k64, state(cpu_.pc_), t(2));
  e.math(Math::kShiftRight, Width::k64, t(0), t(2), number(5));
  e.math(Math::kAnd, Width::k64, t(0), t(0), number(0x1FF));
  e.move(Size::k64, t(1), Emitter::number(reinterpret_cast<std::intptr_t>(lines_.data())));
  e.move(Size::kU32, t(0), Emitter::at(t(1), t(0), 2));
  e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(kUnitShift));
  e.move(Size::k64, t(1), Emitter::number(reinterpret_cast<std::intptr_t>(units_.data())));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(1));
  e.math(Math::kAnd, Width::k64, t(1), t(2), number(~std::uint64_t{0x1C}));
  Emitter::to(e.jump_if(When::kNotEqual, Width::k64, t(1), Emitter::at(t(0), 0)), missing_);
  e.math(Math::kAnd, Width::k64, t(2), t(2), number(0x1C));
  e.math(Math::kShiftLeft, Width::k64, t(2), t(2), number(1));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(2));
  e.go(Emitter::at(t(0), static_cast<std::intptr_t>(offsetof(Unit, entries))));
}

// Calls one() for a way out whose registers are in the state.
template <class Link>
void Vr4300Recompiler<Link>::call_one(const WayOut& way) {
  Emitter& e = emitter_;
  add_clocks(way.before);
  if (way.in_slot && way.slot_next != 1) {
    e.move(Size::k64, t(0), number(way.slot_next));
    e.move(Size::k64, state(cpu_.jump_to_), t(0));
  }
  e.move(Size::k64, t(0), Emitter::saved(0));
  e.move(Size::k64, t(1), number(way.word));
  e.move(Size::k64, t(2), number(way.pc));
  e.move(Size::k64, t(3), number(way.rest));
  e.call(way.in_slot ? reinterpret_cast<const void*>(&one_in_slot) : reinterpret_cast<const void*>(&one), 4);
  const Jump on = e.jump_if(When::kNotEqual, Width::k64, t(0), number(0));
  e.move(Size::k64, t(0), number(kDone));
  Emitter::to(e.jump(), leave_);
  e.here(on);
}

template <class Link>
void Vr4300Recompiler<Link>::write_way_out(const WayOut& way) {
  Emitter& e = emitter_;
  e.here(way.from);
  registers_.write_back(way.changed);
  if (way.kind == WayOut::Kind::kLeave) {
    add_clocks(way.before);
    e.move(Size::k64, state(cpu_.pc_), number(way.pc));
    e.move(Size::k64, t(0), number(way.reason));
    Emitter::to(e.jump(), leave_);
    return;
  }
  call_one(way);
  if (way.after != 0) {
    e.math(Math::kSubtract, Width::k64, state(cpu_.clocks_), state(cpu_.clocks_), number(way.after));
  }
  if (way.loaded > 0) {
    e.move(Size::k64, Emitter::saved(way.loaded), state(cpu_.r_[rt(way.word)]));
  }
  e.to(e.jump(), way.back);
}

// The interpreter does this one here and now.
template <class Link>
void Vr4300Recompiler<Link>::interpret(std::uint32_t word) {
  registers_.write_back();
  registers_.forget();
  WayOut way;
  way.word = word;
  way.pc = pc_;
  way.before = clocks_;
  way.rest = left_;
  way.in_slot = in_slot_;
  way.slot_next = slot_next_;
  call_one(way);
  clocks_ = 0;
}

template <class Link>
void Vr4300Recompiler<Link>::interpret_if(Jump jump, std::uint32_t word, int loaded) {
  WayOut& way = way_out(WayOut::Kind::kInterpret, jump);
  way.word = word;
  way.loaded = loaded;
  way.after = clocks_ + own_clocks(word);
  way.back = emitter_.label();
}

template <class Link>
void Vr4300Recompiler<Link>::set_register(unsigned index, std::uint64_t value) {
  if (index != 0) {
    emitter_.move(Size::k64, registers_.write(static_cast<int>(index)), number(value));
  }
}

template <class Link>
void Vr4300Recompiler<Link>::delay_slot(std::size_t index, std::uint64_t next) {
  const std::uint32_t word = instructions_[index].word;
  const std::uint64_t pc = pc_;
  pc_ = start_ + index * 4;
  in_slot_ = true;
  slot_next_ = next;
  registers_.next();
  translate(word);
  in_slot_ = false;
  pc_ = pc;
}

template <class Link>
void Vr4300Recompiler<Link>::branch(std::size_t index) {
  Emitter& e = emitter_;
  const std::uint32_t word = instructions_[index].word;
  const std::uint32_t slot = instructions_[index + 1].word;
  const unsigned op = word >> 26;
  const std::uint64_t link = pc_ + 8;
  const std::uint32_t slot_clocks = own_clocks(slot);
  left_ -= 1 + slot_clocks;

  if (op == 0) { // JR and JALR
    e.move(Size::k64, t(0), source(rs(word)));
    e.move(Size::k64, state(cpu_.jump_to_), t(0));
    if ((word & 63) == 0x09) {
      set_register(rd(word), link);
    }
    ++clocks_;
    delay_slot(index + 1, 1);
    go_to_register();
    open_ = false;
    return;
  }
  if (op == 2 || op == 3) {
    if (op == 3) {
      set_register(31, link);
    }
    const std::uint64_t target = ((pc_ + 4) & ~std::uint64_t{0xFFFFFFF}) | std::uint64_t{word & 0x3FFFFFF} << 2;
    ++clocks_;
    delay_slot(index + 1, target);
    go_to(target);
    open_ = false;
    return;
  }

  const std::uint64_t target = pc_ + 4 + (Cpu::immediate(word) << 2);
  bool likely = op >= 0x14;
  Jump otherwise; // when it isn't taken
  if (op == 0x11) {
    likely = (rt(word) & 2) != 0;
    e.math(Math::kAnd, Width::k32, t(0), state(cpu_.control_), number(~std::uint64_t{vr4300::kCauseBits}));
    e.move(Size::k32, state(cpu_.control_), t(0));
    e.math(Math::kAnd, Width::k32, t(0), t(0), number(vr4300::kCondition));
    otherwise = e.jump_if((rt(word) & 1) != 0 ? When::kEqual : When::kNotEqual, Width::k32, t(0), number(0));
  } else {
    const Operand s = source(rs(word));
    When when = When::kEqual; // the opposite of the branch's
    Operand other = number(0);
    if (op == 1) {
      likely = (rt(word) & 2) != 0;
      when = (rt(word) & 1) != 0 ? When::kLess : When::kNotLess;
      if ((rt(word) & 0x10) != 0) {
        e.move(Size::k64, t(0), s);
        set_register(31, link);
      }
    } else {
      switch (op & 3) {
      case 0:
      case 1:
        other = source(rt(word));
        when = (op & 3) == 0 ? When::kNotEqual : When::kEqual;
        break;
      case 2:
        when = When::kGreater;
        break;
      default:
        when = When::kNotGreater;
        break;
      }
    }
    if (op == 1 && (rt(word) & 0x10) != 0) {
      otherwise = e.jump_if(when, Width::k64, t(0), other);
    } else if (rs(word) == 0) {
      e.move(Size::k64, t(0), number(0));
      otherwise = e.jump_if(when, Width::k64, t(0), other);
    } else {
      otherwise = e.jump_if(when, Width::k64, s, other);
    }
  }
  ++clocks_;
  const Cache::Slots slots = registers_.slots();
  const std::uint32_t clocks = clocks_;
  delay_slot(index + 1, target);
  go_to(target);
  e.here(otherwise);
  registers_.set_slots(slots);
  clocks_ = clocks;
  if (likely) {
    return;
  }
  delay_slot(index + 1, pc_ + 8);
}

// ---- instructions ----

template <class Link>
void Vr4300Recompiler<Link>::translate(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned op = word >> 26;
  const std::uint64_t imm = Cpu::immediate(word);
  const std::uint64_t zero_imm = word & 0xFFFF;
  const auto to = static_cast<int>(rt(word));
  const auto simple = [&](Math math, std::uint64_t value) {
    if (to != 0) {
      const Operand s = source(rs(word));
      e.math(math, Width::k64, registers_.write(to), s, number(value));
    }
    ++clocks_;
  };
  switch (op) {
  case 0x00:
    special(word);
    return;
  case 0x08: // ADDI
  case 0x09: // ADDIU
    if (op == 0x08) {
      const Operand s = source(rs(word));
      e.math(Math::kAdd, Width::k32, t(0), s, number(imm), When::kOverflow);
      const Jump over = e.jump_if(When::kOverflow);
      if (to != 0) {
        const Cache::Changed changed = registers_.changed();
        // The value goes into the register after the way back.
        interpret_if(over, word);
        ways_out_.back().changed = changed;
        extend(registers_.write(to), t(0));
      } else {
        interpret_if(over, word);
      }
    } else if (to != 0) {
      const Operand s = source(rs(word));
      if (rs(word) == 0) {
        e.move(Size::k64, registers_.write(to), number(imm));
      } else {
        e.math(Math::kAdd, Width::k32, t(0), s, number(imm));
        extend(registers_.write(to), t(0));
      }
    }
    ++clocks_;
    return;
  case 0x0A: // SLTI
  case 0x0B: // SLTIU
    if (to != 0) {
      const When when = op == 0x0A ? When::kLess : When::kBelow;
      e.move(Size::k64, t(0), source(rs(word)));
      e.compare(Width::k64, t(0), number(imm), when);
      e.set(t(0), when);
      e.move(Size::kU32, registers_.write(to), t(0));
    }
    ++clocks_;
    return;
  case 0x0C: // ANDI
    simple(Math::kAnd, zero_imm);
    return;
  case 0x0D: // ORI
    if (rs(word) == 0) {
      set_register(rt(word), zero_imm);
      ++clocks_;
      return;
    }
    simple(Math::kOr, zero_imm);
    return;
  case 0x0E: // XORI
    simple(Math::kXor, zero_imm);
    return;
  case 0x0F: // LUI
    set_register(rt(word), Cpu::extend(word << 16));
    ++clocks_;
    return;
  case 0x11:
    floating_point(word);
    return;
  case 0x19: // DADDIU
    if (!cpu_.may_do_wide()) {
      break;
    }
    simple(Math::kAdd, imm);
    return;
  case 0x20:
  case 0x21:
  case 0x23:
  case 0x24:
  case 0x25:
  case 0x27:
  case 0x31:
  case 0x35:
    load(word);
    return;
  case 0x37:
    if (!cpu_.may_do_wide()) {
      break;
    }
    load(word);
    return;
  case 0x28:
  case 0x29:
  case 0x2B:
  case 0x39:
  case 0x3D:
    store(word);
    return;
  case 0x3F:
    if (!cpu_.may_do_wide()) {
      break;
    }
    store(word);
    return;
  default:
    break;
  }
  interpret(word);
}

template <class Link>
void Vr4300Recompiler<Link>::special(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned function = word & 63;
  const auto to = static_cast<int>(rd(word));
  const unsigned by = word >> 6 & 31;
  const auto shift32 = [&](Math math) {
    if (to != 0) {
      e.math(math, Width::k32, t(0), source(rt(word)), number(by));
      extend(registers_.write(to), t(0));
    }
  };
  const auto shift64 = [&](Math math, unsigned count) {
    if (to != 0) {
      const Operand from = source(rt(word));
      e.math(math, Width::k64, registers_.write(to), from, number(count));
    }
  };
  // By a register: the count goes through a scratch register, cut to size.
  const auto shift_by_register = [&](Math math, bool wide) {
    if (to != 0) {
      e.math(Math::kAnd, Width::k64, t(1), source(rs(word)), number(wide ? 63 : 31));
      e.math(math, wide ? Width::k64 : Width::k32, t(0), source(rt(word)), t(1));
      if (wide) {
        e.move(Size::k64, registers_.write(to), t(0));
      } else {
        extend(registers_.write(to), t(0));
      }
    }
  };
  const auto sum32 = [&](Math math) {
    if (to != 0) {
      e.math(math, Width::k32, t(0), source(rs(word)), source(rt(word)));
      extend(registers_.write(to), t(0));
    }
  };
  const auto whole = [&](Math math) {
    if (to != 0) {
      const Operand a = source(rs(word));
      const Operand b = source(rt(word));
      e.math(math, Width::k64, t(0), a, b);
      e.move(Size::k64, registers_.write(to), t(0));
    }
  };
  const auto less = [&](When when) {
    if (to != 0) {
      e.move(Size::k64, t(0), source(rs(word)));
      e.compare(Width::k64, t(0), source(rt(word)), when);
      e.set(t(0), when);
      e.move(Size::kU32, registers_.write(to), t(0));
    }
  };
  const auto trap = [&](When when) {
    e.move(Size::k64, t(0), source(rs(word)));
    interpret_if(e.jump_if(when, Width::k64, t(0), source(rt(word))), word);
  };
  if (((function >= 0x14 && function <= 0x17) || (function >= 0x1C && function <= 0x1F) ||
       (function >= 0x2C && function <= 0x2F) || function >= 0x38) &&
      !cpu_.may_do_wide()) {
    interpret(word);
    return;
  }
  switch (function) {
  case 0x00:
    shift32(Math::kShiftLeft);
    break;
  case 0x02:
    shift32(Math::kShiftRight);
    break;
  case 0x03: // SRA, with the upper half's bits
    if (to != 0) {
      e.math(Math::kShiftRightSigned, Width::k64, t(0), source(rt(word)), number(by));
      extend(registers_.write(to), t(0));
    }
    break;
  case 0x04:
    shift_by_register(Math::kShiftLeft, false);
    break;
  case 0x06:
    shift_by_register(Math::kShiftRight, false);
    break;
  case 0x07: // SRAV
    if (to != 0) {
      e.math(Math::kAnd, Width::k64, t(1), source(rs(word)), number(31));
      e.math(Math::kShiftRightSigned, Width::k64, t(0), source(rt(word)), t(1));
      extend(registers_.write(to), t(0));
    }
    break;
  case 0x0F: // SYNC
    break;
  case 0x10: // MFHI and MFLO
  case 0x12:
    if (to != 0) {
      const Operand from = registers_.read(function == 0x10 ? kHi : kLo);
      e.move(Size::k64, registers_.write(to), from);
    }
    break;
  case 0x11: // MTHI and MTLO
  case 0x13: {
    const Operand from = source(rs(word));
    e.move(Size::k64, registers_.write(function == 0x11 ? kHi : kLo), from);
    break;
  }
  case 0x14:
    shift_by_register(Math::kShiftLeft, true);
    break;
  case 0x16:
    shift_by_register(Math::kShiftRight, true);
    break;
  case 0x17:
    shift_by_register(Math::kShiftRightSigned, true);
    break;
  case 0x18: // MULT
  case 0x19: // MULTU
    if (function == 0x18) {
      e.math(Math::kShiftLeft, Width::k64, t(1), source(rt(word)), number(29));
      e.math(Math::kShiftRightSigned, Width::k64, t(1), t(1), number(29));
      e.move(Size::k64, t(0), source(rs(word)));
    } else {
      e.move(Size::kU32, t(1), source(rt(word)));
      e.move(Size::kU32, t(0), source(rs(word)));
    }
    e.math(Math::kMultiply, Width::k64, t(0), t(0), t(1));
    extend(registers_.write(kLo), t(0));
    e.math(Math::kShiftRightSigned, Width::k64, registers_.write(kHi), t(0), number(32));
    clocks_ += 4;
    break;
  case 0x20:   // ADD
  case 0x22: { // SUB
    e.math(function == 0x20 ? Math::kAdd : Math::kSubtract, Width::k32, t(0), source(rs(word)), source(rt(word)),
           When::kOverflow);
    interpret_if(e.jump_if(When::kOverflow), word);
    if (to != 0) {
      extend(registers_.write(to), t(0));
    }
    break;
  }
  case 0x21:
    sum32(Math::kAdd);
    break;
  case 0x23:
    sum32(Math::kSubtract);
    break;
  case 0x24:
    whole(Math::kAnd);
    break;
  case 0x25:
    if (to != 0 && rt(word) == 0) {
      const Operand from = source(rs(word));
      e.move(Size::k64, registers_.write(to), from);
      break;
    }
    whole(Math::kOr);
    break;
  case 0x26:
    whole(Math::kXor);
    break;
  case 0x27: // NOR
    if (to != 0) {
      e.math(Math::kOr, Width::k64, t(0), source(rs(word)), source(rt(word)));
      e.math(Math::kXor, Width::k64, registers_.write(to), t(0), number(~std::uint64_t{0}));
    }
    break;
  case 0x2A:
    less(When::kLess);
    break;
  case 0x2B:
    less(When::kBelow);
    break;
  case 0x2D:
    whole(Math::kAdd);
    break;
  case 0x2F:
    whole(Math::kSubtract);
    break;
  case 0x30:
    trap(When::kNotLess);
    break;
  case 0x31:
    trap(When::kNotBelow);
    break;
  case 0x32:
    trap(When::kLess);
    break;
  case 0x33:
    trap(When::kBelow);
    break;
  case 0x34:
    trap(When::kEqual);
    break;
  case 0x36:
    trap(When::kNotEqual);
    break;
  case 0x38:
    shift64(Math::kShiftLeft, by);
    break;
  case 0x3A:
    shift64(Math::kShiftRight, by);
    break;
  case 0x3B:
    shift64(Math::kShiftRightSigned, by);
    break;
  case 0x3C:
    shift64(Math::kShiftLeft, by + 32);
    break;
  case 0x3E:
    shift64(Math::kShiftRight, by + 32);
    break;
  case 0x3F:
    shift64(Math::kShiftRightSigned, by + 32);
    break;
  default:
    interpret(word);
    return;
  }
  ++clocks_;
}

template <class Link>
void Vr4300Recompiler<Link>::floating_point(std::uint32_t word) {
  Emitter& e = emitter_;
  const bool all = (cpu_.context_ & Cpu::kAllFloats) != 0;
  const unsigned fs = rd(word);
  const unsigned first = all ? fs : fs & ~1u;
  const auto half = [&] { // where MFC1 and MTC1 find their word
    return Emitter::at(Emitter::saved(0), distance(cpu_.f_[first]) + (!all && (fs & 1) != 0 ? 4 : 0));
  };
  const auto general = static_cast<int>(rt(word));
  switch (rs(word)) {
  case 0x00: // MFC1
    if (general != 0) {
      e.move(Size::kS32, registers_.write(general), half());
    }
    break;
  case 0x01: // DMFC1
    if (general != 0) {
      e.move(Size::k64, registers_.write(general), state(cpu_.f_[first]));
    }
    break;
  case 0x04: // MTC1
    e.move(Size::k32, half(), source(rt(word)));
    break;
  case 0x05: // DMTC1
    e.move(Size::k64, state(cpu_.f_[first]), source(rt(word)));
    break;
  case 0x10:
  case 0x11:
    if ((word & 63) == 0x06) { // MOV
      e.move(Size::k64, t(0), state(cpu_.f_[first]));
      e.move(Size::k64, state(cpu_.f_[word >> 6 & 31]), t(0));
      break;
    }
    [[fallthrough]];
  case 0x14:
  case 0x15: {
    // The host keeps the program's registers through a call, and this one leaves them alone.
    e.move(Size::k64, t(0), Emitter::saved(0));
    e.move(Size::k64, t(1), number(word));
    const void* const function = rs(word) == 0x10   ? reinterpret_cast<const void*>(&float_now<0x10>)
                                 : rs(word) == 0x11 ? reinterpret_cast<const void*>(&float_now<0x11>)
                                                    : reinterpret_cast<const void*>(&float_now<0x14>);
    e.call(function, 2);
    interpret_if(e.jump_if(When::kEqual, Width::k64, t(0), number(0)), word);
    clocks_ += own_clocks(word);
    return;
  }
  default:
    interpret(word);
    return;
  }
  ++clocks_;
}

template <class Link>
void Vr4300Recompiler<Link>::find_data(std::uint32_t word, unsigned bytes, int loaded, const Cache::Changed& before) {
  Emitter& e = emitter_;
  // As the first segment's addresses go: from 0 on, and anything else isn't below 20000000h. The label is that and 1.
  // What isn't aligned leaves bits behind that no label has.
  e.math(Math::kSubtract, Width::k64, t(2), t(0), number(0xFFFFFFFF80000000u));
  e.math(Math::kAnd, Width::k64, t(1), t(2), number(0xFFFFFFFFFFFFF000u | (bytes - 1)));
  e.math(Math::kAdd, Width::k64, t(1), t(1), number(1));
  e.math(Math::kShiftRight, Width::k64, t(3), t(2), number(4));
  e.math(Math::kAnd, Width::k64, t(3), t(3), number(0x1FF));
  e.math(Math::kShiftLeft, Width::k64, t(3), t(3), number(2));
  e.math(Math::kAdd, Width::k64, t(3), t(3), Emitter::saved(0));
  e.move(Size::kU32, t(4), Emitter::at(t(3), distance(cpu_.data_tags_[0])));
  const Jump other = e.jump_if(When::kNotEqual, Width::k64, t(1), t(4));
  WayOut& way = way_out(WayOut::Kind::kInterpret, other);
  way.word = word;
  way.loaded = loaded;
  way.changed = before;
  way.after = clocks_ + 2;
  e.math(Math::kAnd, Width::k64, t(2), t(2), number(0x1FFF));
  if (bytes < 4) {
    e.math(Math::kXor, Width::k64, t(2), t(2), number(4 - bytes));
  }
  e.math(Math::kAdd, Width::k64, t(2), t(2), Emitter::saved(0));
}

template <class Link>
void Vr4300Recompiler<Link>::load(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned op = word >> 26;
  const bool single = op == 0x31;
  const bool twice = op == 0x35;
  const bool floats = single || twice;
  const unsigned bytes = twice || op == 0x37 ? 8 : single ? 4 : (op & 3) == 0 ? 1 : (op & 3) == 1 ? 2 : 4;
  if ((cpu_.context_ & 0x1F & ~4u) != 0) { // not the usual mode: no short way
    interpret(word);
    return;
  }
  const auto guest = static_cast<int>(rt(word));
  const Operand base = source(rs(word));
  Operand to = t(5);
  Cache::Changed changed = registers_.changed();
  int loaded = -1;
  if (!floats && guest != 0) {
    const Cache::Changed first = changed;
    to = registers_.write(guest);
    // The register itself goes back only if it was changed before.
    changed = registers_.changed();
    for (std::size_t index = 0; index < changed.size(); ++index) {
      if (changed[index] == guest) {
        loaded = static_cast<int>(index) + 1;
        if (first[index] != guest) {
          changed[index] = -1;
        }
      }
    }
  }
  e.math(Math::kAdd, Width::k64, t(0), base, number(Cpu::immediate(word)));
  find_data(word, bytes, loaded, changed);
  const Operand memory = Emitter::at(t(2), distance(cpu_.data_[0]));
  const bool all = (cpu_.context_ & Cpu::kAllFloats) != 0;
  switch (op) {
  case 0x20:
    e.move(Size::kS8, to, memory);
    break;
  case 0x21:
    e.move(Size::kS16, to, memory);
    break;
  case 0x23:
    e.move(Size::kS32, to, memory);
    break;
  case 0x24:
    e.move(Size::kU8, to, memory);
    break;
  case 0x25:
    e.move(Size::kU16, to, memory);
    break;
  case 0x27:
    e.move(Size::kU32, to, memory);
    break;
  case 0x31: {
    e.move(Size::k32, t(0), memory);
    const auto index = static_cast<unsigned>(guest);
    e.move(Size::k32,
           Emitter::at(Emitter::saved(0),
                       distance(cpu_.f_[all ? index : index & ~1u]) + (!all && (index & 1) != 0 ? 4 : 0)),
           t(0));
    break;
  }
  default: // the first word is the upper one
    e.move(Size::k64, t(0), memory);
    e.math(Math::kRotateLeft, Width::k64, t(0), t(0), number(32));
    e.move(Size::k64,
           twice ? state(cpu_.f_[all ? static_cast<unsigned>(guest) : static_cast<unsigned>(guest) & ~1u]) : to, t(0));
    break;
  }
  ways_out_.back().back = e.label();
  clocks_ += 2;
}

template <class Link>
void Vr4300Recompiler<Link>::store(std::uint32_t word) {
  Emitter& e = emitter_;
  const unsigned op = word >> 26;
  const bool single = op == 0x39;
  const bool twice = op == 0x3D;
  const unsigned bytes = twice || op == 0x3F ? 8 : op == 0x28 ? 1 : op == 0x29 ? 2 : 4;
  if ((cpu_.context_ & 0x1F & ~4u) != 0) {
    interpret(word);
    return;
  }
  const Operand base = source(rs(word));
  Operand from = single || twice ? number(0) : source(rt(word));
  const Cache::Changed changed = registers_.changed();
  e.math(Math::kAdd, Width::k64, t(0), base, number(Cpu::immediate(word)));
  find_data(word, bytes, -1, changed);
  e.move(Size::k32, Emitter::at(t(3), distance(cpu_.data_dirty_[0])), number(1));
  const Operand memory = Emitter::at(t(2), distance(cpu_.data_[0]));
  const bool all = (cpu_.context_ & Cpu::kAllFloats) != 0;
  const unsigned index = rt(word);
  if (single) {
    e.move(Size::k32, t(0),
           Emitter::at(Emitter::saved(0),
                       distance(cpu_.f_[all ? index : index & ~1u]) + (!all && (index & 1) != 0 ? 4 : 0)));
    from = t(0);
  } else if (bytes == 8) {
    e.move(Size::k64, t(0), twice ? state(cpu_.f_[all ? index : index & ~1u]) : from);
    e.math(Math::kRotateLeft, Width::k64, t(0), t(0), number(32));
    from = t(0);
  }
  e.move(bytes == 8 ? Size::k64 : bytes == 4 ? Size::k32 : bytes == 2 ? Size::kU16 : Size::kU8, memory, from);
  ways_out_.back().back = e.label();
  clocks_ += 2;
}

} // namespace vitrine::devices
