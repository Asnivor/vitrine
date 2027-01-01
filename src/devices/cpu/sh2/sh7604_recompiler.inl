// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace vitrine::devices {

template <class Link>
Sh7604Recompiler<Link>::Sh7604Recompiler(Cpu& cpu, Link& link, bool eager, const Sh7604Recompiler* other)
    : cpu_(cpu), link_(link), eager_(eager), library_(other != nullptr ? other->library_ : std::make_shared<Library>()),
      registers_(emitter_, places_), age_(library_->age) {
  cpu.recompiler_ = this;
  for (std::size_t index = 0; index < 16; ++index) {
    places_[index] = distance(cpu.r_[index]);
  }
  places_[kProcedure] = distance(cpu.pr_);
  places_[kGlobal] = distance(cpu.gbr_);
  places_[kVector] = distance(cpu.vbr_);
  places_[kSumHigh] = distance(cpu.mach_);
  places_[kSumLow] = distance(cpu.macl_);
  cpu.cache_.forget_units();
  ways_out_.reserve(kMostWaysOut);
  if (memory_.available() && enter_ == nullptr) {
    make_frame();
  }
}

template <class Link>
void Sh7604Recompiler<Link>::make_frame() {
  Emitter& e = emitter_;
  e.begin(true);
  e.go(Emitter::saved(1));
  const auto look = [&](const void* (*function)(Sh7604Recompiler*), Reason otherwise) {
    call(reinterpret_cast<const void*>(function), 1);
    const Jump none = e.jump_if(When::kEqual, Width::k64, t(0), number(0));
    e.go(t(0));
    e.here(none);
    e.move(Size::k64, t(0), number(otherwise));
  };
  const Label missing_careful = e.label();
  look(&arrive<true>, kNear);
  const Jump near = e.jump();
  const Label back = e.label();
  look(&come_back, kNext);
  const Jump out = e.jump();
  const Label missing = e.label();
  look(&arrive<false>, kNext);
  e.here(near);
  e.here(out);
  const Label leave = e.label();
  e.leave();
  const auto enter = recompiler::as_frame(e.finish(memory_));
  if (enter == nullptr) {
    return;
  }
  leave_ = e.address_of(leave);
  missing_ = e.address_of(missing);
  back_ = e.address_of(back);
  missing_careful_ = e.address_of(missing_careful);
  memory_.keep();
  enter_ = enter;
}

template <class Link>
bool Sh7604Recompiler<Link>::drop_all() {
  if (library_->running != 0) {
    return false;
  }
  memory_.drop();
  buckets_.assign(kBuckets, 0);
  cpu_.cache_.forget_units();
  used_ = 1;
  age_ = ++library_->age;
  return true;
}

// ---- running ----

template <class Link>
std::uint32_t Sh7604Recompiler<Link>::find_unit(std::uint32_t address, const std::uint32_t* words) {
  std::uint64_t hash = address;
  for (std::size_t index = 0; index < 4; ++index) {
    hash = (hash ^ words[index]) * 0x9E3779B97F4A7C15u;
    hash ^= hash >> 32;
  }
  std::uint32_t& bucket = buckets_[hash & (kBuckets - 1)];
  for (std::uint32_t index = bucket; index != 0; index = units_[index].next) {
    const Unit& unit = units_[index];
    if (unit.address == address && std::equal(unit.words.begin(), unit.words.end(), words)) {
      return index;
    }
  }
  if (used_ == kUnits) {
    return 0;
  }
  Unit& unit = units_[used_];
  unit.address = address;
  unit.next = bucket;
  std::copy_n(words, unit.words.size(), unit.words.begin());
  unit.entries.fill(missing_);
  unit.careful.fill(missing_careful_);
  unit.resumed.fill(missing_);
  unit.resumed_careful.fill(missing_careful_);
  unit.visits.fill(0);
  unit.careful_visits.fill(0);
  bucket = used_;
  return used_++;
}

template <class Link>
std::uint32_t Sh7604Recompiler<Link>::know_line(std::uint32_t address) {
  Sh2Cache& cache = cpu_.cache_;
  const std::uint32_t line = address & ~(kLine - 1);
  if (const std::uint32_t unit = unit_at(address); units_[unit].address == line) {
    return unit; // which it is only while the cache is on
  }
  const int place = in_data(address)                              ? static_cast<int>(data_place(address))
                    : cache.enabled() && address <= Cpu::kOutside ? cache.peek(address)
                                                                  : Sh2Cache::kMiss;
  if (place == Sh2Cache::kMiss) {
    return 0;
  }
  std::uint32_t& known = cache.units_[static_cast<std::size_t>(place)];
  if (known == 0 || units_[known].address != line) {
    known = find_unit(line, &cache.data_[static_cast<std::size_t>(place) * 4]);
  }
  if (!in_data(address)) {
    cache.run_from(static_cast<std::size_t>(place), known);
  }
  return known;
}

// Up to the next jump.
template <class Link>
void Sh7604Recompiler<Link>::step_to_jump() {
  Cpu& cpu = cpu_;
  std::uint32_t next = 0;
  do {
    next = cpu.pc_ + 2;
    cpu.step();
  } while (cpu.pc_ == next && cpu.time_ < link_.sh2_limit(cpu));
}

// The rest of an instruction that has been fetched
template <class Link>
void Sh7604Recompiler<Link>::finish_step() {
  Cpu& cpu = cpu_;
  cpu.shielded_ = false;
  cpu.execute_next();
  if (std::exchange(cpu.back_, false) && cpu.looks_) {
    cpu.look_at_loop();
  }
}

template <class Link>
void Sh7604Recompiler<Link>::run() {
  Cpu& cpu = cpu_;
  bool close = false;
  for (;;) {
    if (age_ != library_->age) { // the other one has dropped all
      age_ = library_->age;
      cpu.cache_.forget_units();
    }
    const std::int64_t limit = link_.sh2_limit(cpu);
    if (cpu.waits_ || cpu.time_ >= limit) {
      return;
    }
    const auto disturbed = [&cpu] { return cpu.level_ > cpu.mask_ || cpu.dma_on_ || cpu.fault_; };
    const std::uint32_t pc = cpu.pc_;
    if (cpu.time_ >= cpu.attention_ || disturbed() || cpu.asleep_ || (pc & 1) != 0) {
      cpu.step();
      continue;
    }
    bool fetched = cpu.fetched_from_ == (pc & ~3U);
    std::uint32_t unit = know_line(pc);
    if (fetched && (unit == 0 || units_[unit].words[pc >> 2 & 3] != cpu.fetched_)) {
      cpu.step();
      continue;
    }
    if (unit == 0) { // not in the cache, or no more room
      if (used_ == kUnits && !drop_all()) {
        cpu.step();
        continue;
      }
      cpu.fetch(pc);
      fetched = true;
      unit = know_line(pc);
      look_at_limit();
      if (unit == 0 || disturbed() || cpu.time_ >= cpu.stop_) {
        finish_step();
        continue;
      }
    } else {
      cpu.stop_ = std::min(cpu.attention_, limit);
    }
    const std::size_t place = pc >> 1 & 7;
    if (entry(units_[unit], pc, fetched, close) == (close ? missing_careful_ : missing_)) {
      if (++(close ? units_[unit].careful_visits : units_[unit].visits)[place] < (close ? kVisitsCareful : kVisits) &&
          !eager_) {
        step_to_jump();
        close = false;
        continue;
      }
      if (!compile(unit, close)) { // no more room
        const bool dropped = drop_all();
        unit = dropped ? know_line(pc) : 0;
        if (unit == 0 || !compile(unit, close)) {
          cpu.step();
          continue;
        }
      }
    }
    ++library_->running;
    const std::intptr_t reason = enter_(&cpu, entry(units_[unit], pc, fetched, close));
    --library_->running;
    close = reason == kNear;
    if (cpu.fault_) {
      cpu.fault_ = false;
      cpu.raise(Cpu::kAddressError, cpu.pc_);
      cpu.back_ = false;
    } else if (reason == kStep) {
      cpu.step();
    }
  }
}

// As run() goes on after a block. Two lines in use may share a place in the cache's table, so this comes up often.
template <class Link>
template <bool kClose>
const void* Sh7604Recompiler<Link>::arrive(Sh7604Recompiler* self) {
  Cpu& cpu = self->cpu_;
  self->look_at_limit();
  const std::uint32_t pc = cpu.pc_;
  if (cpu.waits_ || cpu.time_ >= cpu.stop_ || cpu.level_ > cpu.mask_ || cpu.dma_on_ || cpu.fault_ || cpu.asleep_ ||
      (pc & 1) != 0) {
    return nullptr;
  }
  const std::uint32_t unit = self->know_line(pc);
  const bool fetched = cpu.fetched_from_ == (pc & ~3U);
  if (unit == 0 || (fetched && self->units_[unit].words[pc >> 2 & 3] != cpu.fetched_)) {
    return nullptr;
  }
  const void* const code = self->entry(self->units_[unit], pc, fetched, kClose);
  return code == (kClose ? self->missing_careful_ : self->missing_) ? nullptr : code;
}

template <class Link>
const void* Sh7604Recompiler<Link>::come_back(Sh7604Recompiler* self) {
  if (self->cpu_.fault_) {
    return nullptr;
  }
  if (self->cpu_.looks_) {
    self->cpu_.look_at_loop();
  }
  return arrive<false>(self);
}

template <class Link>
typename Sh7604Recompiler<Link>::Verdict Sh7604Recompiler<Link>::goes_on(std::uint64_t site) {
  look_at_limit();
  const auto unit = static_cast<std::uint32_t>(site >> kSiteUnit & 0xFFFF);
  if (cpu_.dma_on_ || cpu_.level_ > cpu_.mask_ || cpu_.fault_ ||
      ((site >> kSiteSame & 1) != 0 && unit_at(units_[unit].address) != unit)) {
    return kStop;
  }
  return cpu_.time_ + static_cast<std::int64_t>(site & 0xFF) < cpu_.stop_ ? kGo : kClose;
}

// Whether the block may go on: 0 if not, and then the state is as after a step.
template <class Link>
std::intptr_t Sh7604Recompiler<Link>::one(Sh7604Recompiler* self, std::intptr_t site) {
  Cpu& cpu = self->cpu_;
  const std::uint32_t next = cpu.pc_ + 2;
  cpu.shielded_ = false;
  cpu.execute_next();
  if (cpu.pc_ != next || self->goes_on(static_cast<std::uint64_t>(site)) != kGo || cpu.fetched_from_ == kNowhere) {
    return 0;
  }
  cpu.shielded_ = false;
  return 1;
}

template <class Link>
std::intptr_t Sh7604Recompiler<Link>::read(Sh7604Recompiler* self, std::intptr_t address, std::intptr_t site) {
  const auto from = static_cast<std::uint32_t>(address);
  const auto bytes = site >> kSiteBytes & 7;
  const std::uint32_t value = bytes == 1   ? self->cpu_.template read<1>(from)
                              : bytes == 2 ? self->cpu_.template read<2>(from)
                                           : self->cpu_.template read<4>(from);
  const Verdict verdict = self->goes_on(static_cast<std::uint64_t>(site));
  const std::uint64_t above = verdict == kGo ? 0 : verdict == kStop ? 1 : 2;
  return static_cast<std::intptr_t>(value | above << kVerdict);
}

template <class Link>
bool Sh7604Recompiler<Link>::write_soon(std::uint32_t to, std::uint32_t value, int bytes) {
  if constexpr (requires(std::int64_t& time) { link_.sh2_write_soon(cpu_, to, value, bytes, time); }) {
    Cpu& cpu = cpu_;
    constexpr std::uint32_t kPastCache = 0x20000000;
    if (to >= 2 * kPastCache || (to & static_cast<std::uint32_t>(bytes - 1)) != 0 || cpu.dma_on_) {
      return false;
    }
    const std::int64_t begins = std::max(cpu.time_, cpu.written_);
    std::int64_t ends = begins;
    if (!link_.sh2_write_soon(cpu, to & Cpu::kOutside, value, bytes, ends)) {
      return false;
    }
    ++cpu.deeds_;
    cpu.time_ = begins;
    cpu.written_ = ends;
    if (to < kPastCache && cpu.cache_.enabled()) {
      if (const int place = cpu.cache_.find(to); place != Sh2Cache::kMiss) {
        bytes == 4   ? cpu.cache_.template put<4>(place, to, value)
        : bytes == 2 ? cpu.cache_.template put<2>(place, to, value)
                     : cpu.cache_.template put<1>(place, to, value);
      }
    }
    return true;
  } else {
    return false;
  }
}

template <class Link>
std::intptr_t Sh7604Recompiler<Link>::write(Sh7604Recompiler* self, std::intptr_t address, std::intptr_t value,
                                            std::intptr_t site) {
  Cpu& cpu = self->cpu_;
  const auto to = static_cast<std::uint32_t>(address);
  const auto what = static_cast<std::uint32_t>(value);
  const auto known = static_cast<std::uint64_t>(site);
  const auto pc = static_cast<std::uint32_t>(known >> kSitePc);
  const auto unit = static_cast<std::uint32_t>(known >> kSiteUnit & 0xFFFF);
  const bool soon = self->write_soon(to, what, static_cast<int>(known >> kSiteBytes & 7));
  if (soon && cpu.time_ + static_cast<std::int64_t>(known & 0xFF) < cpu.stop_ &&
      ((known >> kSiteSame & 1) == 0 || self->unit_at(self->units_[unit].address) == unit)) {
    return kGo;
  }
  const std::uint32_t at = (known >> kSiteSlot & 1) != 0 ? pc : pc - 2;
  cpu.pc_ = pc;
  cpu.fetched_from_ = at & ~3U;
  cpu.fetched_ = self->units_[unit].words[at >> 2 & 3];
  if (soon) {
    return self->goes_on(known);
  }
  switch (known >> kSiteBytes & 7) {
  case 1:
    self->cpu_.template write<1>(to, what);
    break;
  case 2:
    self->cpu_.template write<2>(to, what);
    break;
  default:
    self->cpu_.template write<4>(to, what);
    break;
  }
  return cpu.pc_ == pc && cpu.fetched_from_ != kNowhere ? self->goes_on(known) : kStop;
}

// ---- what an instruction is ----

template <class Link>
typename Sh7604Recompiler<Link>::Class Sh7604Recompiler<Link>::classify(std::uint32_t op) {
  const std::uint32_t low = op & 0xFF, last = op & 15, second = op >> 8 & 15;
  switch (op >> 12) {
  case 0x0:
    if ((last >= 0x4 && last <= 0x7) || (last >= 0xC && last <= 0xE)) {
      return Class::kPlain;
    }
    if (last == 0xF) {
      return Class::kOne;
    }
    switch (low) {
    case 0x02:
      return Class::kOne;
    case 0x12:
    case 0x22:
    case 0x0A:
    case 0x1A:
    case 0x2A:
    case 0x29:
      return Class::kPlain;
    case 0x03:
    case 0x23:
      return Class::kBranch;
    default:
      break;
    }
    if (op == 0x000B) {
      return Class::kBranch;
    }
    return op == 0x0008 || op == 0x0018 || op == 0x0028 || op == 0x0009 || op == 0x0019 ? Class::kPlain : Class::kEnd;
  case 0x2:
    return last == 3 ? Class::kEnd : Class::kPlain;
  case 0x3:
    return last == 1 || last == 9 ? Class::kEnd : Class::kPlain;
  case 0x4:
    if (last == 0xF) {
      return Class::kOne;
    }
    switch (low) {
    case 0x03:
    case 0x17:
    case 0x27:
    case 0x1B:
      return Class::kOne;
    case 0x0B:
    case 0x2B:
      return Class::kBranch;
    case 0x07:
    case 0x0E:
      return Class::kEnd;
    default:
      break;
    }
    return low < 0x30 && last != 0xC && last != 0xD && low != 0x14 && last != 0xB ? Class::kPlain : Class::kEnd;
  case 0x8:
    switch (second) {
    case 0x0:
    case 0x1:
    case 0x4:
    case 0x5:
    case 0x8:
      return Class::kPlain;
    case 0x9:
    case 0xB:
      return Class::kShort;
    case 0xD:
    case 0xF:
      return Class::kConditional;
    default:
      return Class::kEnd;
    }
  case 0xA:
  case 0xB:
    return Class::kBranch;
  case 0xC:
    return second == 3 ? Class::kEnd : second >= 0xC ? Class::kOne : Class::kPlain;
  case 0xF:
    return Class::kEnd;
  default:
    return Class::kPlain;
  }
}

template <class Link>
std::uint32_t Sh7604Recompiler<Link>::most_clocks(std::uint32_t op) {
  constexpr std::uint32_t kUsual = 3;   // its own, one for a value that comes late, one for the bus
  constexpr std::uint32_t kProduct = 4; // until the last one is ready
  const bool waits = (need(op) & (Cpu::Need::kResult | Cpu::Need::kMultiplies)) != 0;
  return kUsual + (classify(op) == Class::kPlain ? 1 : 2) + (waits ? kProduct : 0);
}

template <class Link>
bool Sh7604Recompiler<Link>::fits_slot(std::uint32_t op, bool known) {
  const std::uint32_t group = op >> 12;
  return classify(op) == Class::kPlain && (known || (group != 0x9 && group != 0xD && op >> 8 != 0xC7));
}

// ---- one block ----

// The instructions of the block: from the first on, to a jump, or as long as the lines are in the cache.
template <class Link>
void Sh7604Recompiler<Link>::gather(std::uint32_t unit) {
  count_ = 0;
  std::uint32_t clocks = 0;
  const std::size_t most = careful_ ? kMostInstructionsCareful : kMostInstructions;
  std::size_t last = most;
  while (count_ < last) {
    const std::uint32_t pc = address_at(count_);
    if (count_ != 0 && (pc & (kLine - 1)) == 0) {
      unit = know_line(pc);
      if (unit == 0) {
        return;
      }
    }
    const std::uint32_t word = units_[unit].words[pc >> 2 & 3];
    const std::uint32_t op = (pc & 2) != 0 ? word & 0xFFFF : word >> 16;
    clocks += most_clocks(op);
    if (count_ != 0 && clocks > kMostClocks) {
      return;
    }
    instructions_[count_++] = {.op = static_cast<std::uint16_t>(op), .unit = unit};
    const Class what = classify(op);
    if (last == most && what == Class::kEnd) {
      return;
    }
    if (last == most && what == Class::kBranch) {
      last = std::min(count_ + 1, most);
    }
  }
}

template <class Link>
bool Sh7604Recompiler<Link>::compile(std::uint32_t unit, bool careful) {
  Emitter& e = emitter_;
  start_ = cpu_.pc_;
  careful_ = careful;
  gather(unit);
  ways_out_.clear();
  registers_.begin();
  clocks_ = 0;
  left_ = 0;
  fetched_ = kNowhere;
  word_ = 0;
  late_ = Cpu::kNone;
  shielded_ = used_cache_ = does_ = in_slot_ = slot_register_ = false;
  open_ = true;
  for (std::size_t index = 0; index < count_ && !careful_; ++index) {
    left_ += most_clocks(instructions_[index].op);
  }
  const std::size_t place = start_ >> 1 & 7;
  const bool second = (start_ & 2) != 0;
  const std::uint32_t first = instructions_[0].op;
  const Class first_class = classify(first);

  e.begin();
  // Every instruction has to begin before the limit; a careful block looks at the first one's time here. The state is
  // complete.
  const auto look = [&](const void* const& careful_entry) {
    if (careful_) {
      e.move(Size::k64, t(0), state(cpu_.time_));
      Emitter::to(e.jump_if(When::kNotBelow, Width::k64, t(0), state(cpu_.stop_)), missing_);
      return;
    }
    e.math(Math::kAdd, Width::k64, t(0), state(cpu_.time_), number(left_));
    const Jump fits = e.jump_if(When::kBelow, Width::k64, t(0), state(cpu_.stop_));
    e.move(Size::k64, t(0), pointer(&careful_entry));
    e.go(Emitter::at(t(0), 0));
    e.here(fits);
  };
  entry_ = e.label();
  look(units_[unit].careful[place]);
  if (second) {
    fetch(0, false);
    const Jump over = e.jump();
    resumed_ = e.label();
    look(units_[unit].resumed_careful[place >> 1]);
    e.here(over);
    used_cache_ = true; // the instruction before may have, when the block is resumed
  }
  e.move(Size::kU8, state(cpu_.shielded_), number(0));
  // The block before may have ended with a load. (The interpreter finds that out by itself.)
  const bool settles = first_class != Class::kEnd && first_class != Class::kOne;
  Jump pending{};
  if (settles) {
    e.move(Size::kU8, t(0), state(cpu_.late_));
    pending = e.jump_if(When::kNotEqual, Width::k32, t(0), number(Cpu::kNone));
  }
  const Label settled = e.label();

  index_ = 0;
  while (open_ && index_ < count_ && ways_out_.size() + 16 < kMostWaysOut) {
    registers_.next();
    if (careful_ && index_ != 0) {
      e.math(Math::kAdd, Width::k64, t(0), state(cpu_.time_), number(clocks_));
      way_out(WayOut::Kind::kLeave, e.jump_if(When::kNotBelow, Width::k64, t(0), state(cpu_.stop_))).place = before();
    }
    if (index_ != 0 || !second) {
      fetch(index_, true);
    }
    const std::uint32_t op = instructions_[index_].op;
    const Class what = classify(op);
    left_ -= careful_ ? 0 : most_clocks(op);
    if (what == Class::kPlain) {
      here_ = address_at(index_) + 4;
      begin_instruction(op);
      translate(op);
      end_instruction();
      ++index_;
    } else if (what == Class::kOne) {
      interpret();
      ++index_;
    } else if (what == Class::kEnd) {
      leave(kStep, before());
      open_ = false;
    } else {
      branch(index_); // which counts by itself
    }
  }
  if (open_) {
    if (const Place next = before(); (next.pc & 2) != 0) { // half of a long word that has been fetched
      leave(kNext, next);
    } else {
      go_to(next.pc, false);
    }
  }

  if (settles) { // a value that the first instruction wants comes a clock later
    e.here(pending);
    const std::uint32_t wants = need(first);
    const std::uint32_t mask = ((wants & Cpu::Need::kReadsN) != 0 ? 1U << (first >> 8 & 15) : 0U) |
                               ((wants & Cpu::Need::kReadsM) != 0 ? 1U << (first >> 4 & 15) : 0U) |
                               ((wants & Cpu::Need::kReads0) != 0 ? 1U : 0U);
    e.move(Size::kU32, t(1), number(mask));
    e.math(Math::kShiftRight, Width::k64, t(1), t(1), t(0));
    e.math(Math::kAnd, Width::k64, t(1), t(1), number(1));
    e.math(Math::kAdd, Width::k64, state(cpu_.time_), state(cpu_.time_), t(1));
    e.move(Size::kU8, state(cpu_.late_), number(Cpu::kNone));
    e.to(e.jump(), settled);
  }
  for (std::size_t way = 0; way < ways_out_.size(); ++way) {
    write_way_out(ways_out_[way]);
  }
  const void* const code = e.finish(memory_);
  if (code == nullptr) {
    return false;
  }
  Unit& to = units_[unit];
  (careful_ ? to.careful : to.entries)[place] = code;
  if (second) {
    (careful_ ? to.resumed_careful : to.resumed)[place >> 1] = e.address_of(resumed_);
  }
  return true;
}

template <class Link>
void Sh7604Recompiler<Link>::add_clocks(std::intptr_t clocks) {
  if (clocks != 0) {
    emitter_.math(Math::kAdd, Width::k64, state(cpu_.time_), state(cpu_.time_), Emitter::number(clocks));
  }
}

// ---- the line of the program ----

// The interpreter fetches 32 bits at a time, which makes the line the last one used.
template <class Link>
void Sh7604Recompiler<Link>::fetch(std::size_t index, bool guarded) {
  const std::uint32_t at = address_at(index);
  if (index != 0 && (at & 2) != 0) {
    return;
  }
  const bool line = index != 0 && (at & (kLine - 1)) == 0;
  if (line && guarded) {
    line_guard(index, index, kNext);
  }
  if (index == 0 || line || used_cache_) {
    touch(instructions_[index].unit);
    used_cache_ = false;
  }
  fetched_ = at & ~3U;
  word_ = units_[instructions_[index].unit].words[at >> 2 & 3];
}

// At the first instruction of a line, that it is still the one that the block was made from. For a slot this comes
// before the jump, which the interpreter does then.
template <class Link>
void Sh7604Recompiler<Link>::line_guard(std::size_t index, std::size_t before_index, Reason reason) {
  const std::uint32_t number_of = instructions_[index].unit;
  const std::uint32_t& now = unit_at(units_[number_of].address);
  const std::size_t keep = std::exchange(index_, before_index);
  WayOut& way =
      way_out(WayOut::Kind::kLeave, emitter_.jump_if(When::kNotEqual, Width::k32, state(now), number(number_of)));
  way.reason = reason;
  way.place = before();
  index_ = keep;
}

template <class Link>
void Sh7604Recompiler<Link>::touch(std::uint32_t unit) {
  Emitter& e = emitter_;
  if (in_data(units_[unit].address)) {
    return; // which has no ages
  }
  const std::uint32_t entry = units_[unit].address >> 4 & 63;
  const auto& code = cpu_.cache_.codes_[entry];
  const Operand age = state(cpu_.cache_.ages_[entry].age);
  e.move(Size::k32, t(0), age);
  e.math(Math::kAnd, Width::k32, t(0), t(0), state(code.kept));
  e.math(Math::kOr, Width::k32, t(0), t(0), state(code.set));
  e.move(Size::k32, age, t(0));
}

// ---- leaving ----

template <class Link>
typename Sh7604Recompiler<Link>::Place Sh7604Recompiler<Link>::before() const {
  return {.pc = address_at(index_), .fetched = fetched_, .word = word_, .late = late_, .shielded = shielded_};
}

template <class Link>
typename Sh7604Recompiler<Link>::Place Sh7604Recompiler<Link>::after() const {
  Place place;
  place.word = word_;
  place.late = loads_;
  place.shielded = shields_;
  if (in_slot_) {
    place.pc = slot_next_;
    place.to_register = slot_register_;
  } else {
    place.pc = address_at(index_) + 2;
    place.fetched = fetched_;
  }
  return place;
}

template <class Link>
std::uint64_t Sh7604Recompiler<Link>::site(std::uint32_t bytes) const {
  const std::uint32_t at = address_at(index_);
  const bool same = !in_slot_ && ((at + 2) & (kLine - 1)) != 0;
  return std::min(left_, 255U) | std::uint64_t{bytes} << kSiteBytes | std::uint64_t{same} << kSiteSame |
         std::uint64_t{in_slot_} << kSiteSlot | std::uint64_t{instructions_[index_].unit} << kSiteUnit |
         std::uint64_t{in_slot_ ? at : at + 2} << kSitePc;
}

template <class Link>
typename Sh7604Recompiler<Link>::WayOut& Sh7604Recompiler<Link>::way_out(typename WayOut::Kind kind, Jump jump) {
  WayOut& way = ways_out_.emplace_back();
  way.kind = kind;
  way.from = jump;
  way.changed = registers_.changed();
  way.before = clocks_;
  way.more = in_slot_ ? 1 : 0;
  way.rest = left_;
  return way;
}

// The registers and the clock are in the state.
template <class Link>
void Sh7604Recompiler<Link>::write_place(const Place& place) {
  Emitter& e = emitter_;
  if (place.to_register) {
    e.move(Size::k32, t(1), state(cpu_.jump_to_));
    e.move(Size::k32, state(cpu_.pc_), t(1));
  } else if (!place.known) {
    e.move(Size::k32, state(cpu_.pc_), bits(place.pc));
  }
  if (!place.known) {
    e.move(Size::k32, state(cpu_.fetched_), bits(place.word));
    e.move(Size::k32, state(cpu_.fetched_from_), bits(place.fetched));
  }
  if (place.late != Cpu::kNone) {
    e.move(Size::kU8, state(cpu_.late_), number(place.late));
  }
  if (place.shielded) {
    e.move(Size::kU8, state(cpu_.shielded_), number(1));
  }
}

template <class Link>
void Sh7604Recompiler<Link>::leave(Reason reason, const Place& place) {
  registers_.write_back();
  add_clocks(clocks_);
  write_place(place);
  emitter_.move(Size::k64, t(0), number(reason));
  Emitter::to(emitter_.jump(), leave_);
}

template <class Link>
void Sh7604Recompiler<Link>::go_to(std::uint32_t target, bool jumps) {
  Emitter& e = emitter_;
  const std::uint32_t from = address_at(index_);
  Place place = before();
  place.pc = target;
  if (jumps) {
    place.fetched = kNowhere;
  }
  registers_.write_back();
  add_clocks(clocks_);
  write_place(place);
  if (jumps && target <= from && !does_) { // it may be waiting, if this isn't a loop that is known to count
    e.move(Size::k32, t(0), state(cpu_.deeds_));
    const Jump did = e.jump_if(When::kNotEqual, Width::k32, t(0), state(cpu_.anchor_deeds_));
    const Jump counts = e.jump_if(When::kEqual, Width::k32, state(cpu_.inner_), bits(target));
    e.here(did);
    e.move(Size::k32, state(cpu_.branch_), bits(from));
    Emitter::to(e.jump(), back_);
    e.here(counts);
  }
  go_on_at(target);
}

// The block there, wherever its line is now. The state is complete.
template <class Link>
void Sh7604Recompiler<Link>::go_on_at(std::uint32_t target) {
  Emitter& e = emitter_;
  const void* const missing = careful_ ? missing_careful_ : missing_;
  e.move(Size::kU32, t(0), state(unit_at(target)));
  if (target == start_) {
    Emitter::to(e.jump_if(When::kNotEqual, Width::k64, t(0), number(instructions_[0].unit)), missing);
    e.to(e.jump(), entry_);
    return;
  }
  e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(kUnitShift));
  e.move(Size::k64, t(1), pointer(units_.data()));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(1));
  e.move(Size::kU32, t(1), Emitter::at(t(0), static_cast<std::intptr_t>(offsetof(Unit, address))));
  Emitter::to(e.jump_if(When::kNotEqual, Width::k64, t(1), number(target & ~(kLine - 1))), missing);
  const std::size_t entries = careful_ ? offsetof(Unit, careful) : offsetof(Unit, entries);
  e.go(Emitter::at(t(0), static_cast<std::intptr_t>(entries + (target >> 1 & 7) * 8)));
}

// To the address in jump_to_.
template <class Link>
void Sh7604Recompiler<Link>::go_to_register() {
  Emitter& e = emitter_;
  Place place = before();
  place.fetched = kNowhere;
  place.to_register = true;
  registers_.write_back();
  add_clocks(clocks_);
  write_place(place);
  e.move(Size::kU32, t(2), state(cpu_.jump_to_));
  e.math(Math::kShiftRight, Width::k64, t(1), t(2), number(29));
  const Jump data = e.jump_if(When::kEqual, Width::k64, t(1), number(kData));
  e.math(Math::kAnd, Width::k64, t(0), t(2), number(0x3F0));
  e.math(Math::kAdd, Width::k64, t(0), t(0), Emitter::saved(0));
  e.move(Size::kU32, t(0), Emitter::at(t(0), distance(cpu_.cache_.codes_[0].unit)));
  const Jump known = e.jump();
  e.here(data);
  e.math(Math::kShiftRight, Width::k64, t(0), t(2), number(2));
  e.math(Math::kAnd, Width::k64, t(0), t(0), number(0x3FC));
  e.math(Math::kAdd, Width::k64, t(0), t(0), Emitter::saved(0));
  e.move(Size::kU32, t(0), Emitter::at(t(0), distance(cpu_.cache_.units_[0])));
  e.here(known);
  e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(kUnitShift));
  e.move(Size::k64, t(1), pointer(units_.data()));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(1));
  e.math(Math::kAnd, Width::k64, t(1), t(2), number(0xFFFFFFF1));
  e.move(Size::kU32, t(3), Emitter::at(t(0), static_cast<std::intptr_t>(offsetof(Unit, address))));
  Emitter::to(e.jump_if(When::kNotEqual, Width::k64, t(1), t(3)), careful_ ? missing_careful_ : missing_);
  e.math(Math::kAnd, Width::k64, t(2), t(2), number(14));
  e.math(Math::kShiftLeft, Width::k64, t(2), t(2), number(2));
  e.math(Math::kAdd, Width::k64, t(0), t(0), t(2));
  const std::size_t entries = careful_ ? offsetof(Unit, careful) : offsetof(Unit, entries);
  e.go(Emitter::at(t(0), static_cast<std::intptr_t>(entries)));
}

// A function of ours, whose arguments after the first are in place.
template <class Link>
void Sh7604Recompiler<Link>::call(const void* function, int arguments) {
  emitter_.move(Size::k64, t(0), state(cpu_.recompiler_));
  emitter_.call(function, arguments);
}

// write() has said no: the block ends after this instruction, which has its registers and clocks in the state.
template <class Link>
void Sh7604Recompiler<Link>::leave_unless_on() {
  WayOut& way = way_out(WayOut::Kind::kAfter, emitter_.jump_if(When::kNotEqual, Width::k64, t(0), number(kGo)));
  way.careful = careful_after();
  way.place = after();
  way.place.known = !in_slot_;
}

template <class Link>
const void* const* Sh7604Recompiler<Link>::careful_after() const {
  const std::uint32_t next = address_at(index_) + 2;
  if (careful_ || in_slot_ || (next & (kLine - 1)) == 0) {
    return nullptr;
  }
  const Unit& unit = units_[instructions_[index_].unit];
  const std::size_t place = next >> 1 & 7;
  return (next & 2) != 0 ? &unit.resumed_careful[place >> 1] : &unit.careful[place];
}

template <class Link>
void Sh7604Recompiler<Link>::go_careful(const WayOut& way) {
  write_place(way.place);
  emitter_.move(Size::k64, t(0), pointer(way.careful));
  emitter_.go(Emitter::at(t(0), 0));
}

template <class Link>
void Sh7604Recompiler<Link>::write_way_out(const WayOut& way) {
  Emitter& e = emitter_;
  const auto go_out = [&](Reason reason) {
    write_place(way.place);
    e.move(Size::k64, t(0), number(reason));
    Emitter::to(e.jump(), leave_);
  };
  switch (way.kind) {
  case WayOut::Kind::kLeave:
    e.here(way.from);
    registers_.write_back(way.changed);
    add_clocks(way.before);
    if (way.reason == kNext && (way.place.pc & (kLine - 1)) == 0) { // the line is in another place now, perhaps
      write_place(way.place);
      go_on_at(way.place.pc);
    } else {
      go_out(way.reason);
    }
    break;
  case WayOut::Kind::kAfter:
    e.here(way.from);
    registers_.write_back(way.changed);
    add_clocks(way.before + way.more);
    if (way.careful != nullptr) {
      const Jump stop = e.jump_if(When::kEqual, Width::k64, t(0), number(kStop));
      go_careful(way);
      e.here(stop);
    }
    go_out(kNext);
    break;
  case WayOut::Kind::kLoad: { // not in the cache. The address is in the first scratch register.
    e.here(way.from);
    if (way.known != kNowhere) {
      e.move(Size::k64, t(0), number(way.known));
    }
    // The cache as memory
    const auto bytes = static_cast<std::intptr_t>(way.site >> kSiteBytes & 7);
    e.math(Math::kAnd, Width::k32, t(1), t(0), bits(0xE0000000 | static_cast<std::uint32_t>(bytes - 1)));
    const Jump outside = e.jump_if(When::kNotEqual, Width::k32, t(1), bits(kData << 29));
    e.math(Math::kAnd, Width::k64, t(1), t(0), number(0xFFF));
    if (bytes != 4) {
      e.math(Math::kXor, Width::k64, t(1), t(1), number(4 - bytes)); // the words are the host's
    }
    e.math(Math::kAdd, Width::k64, t(1), t(1), Emitter::saved(0));
    e.move(way.size, Emitter::saved(way.to), Emitter::at(t(1), distance(cpu_.cache_.data_[0])));
    e.to(e.jump(), way.back);
    e.here(outside);
    add_clocks(way.before);
    e.move(Size::k64, t(1), t(0));
    e.move(Size::k64, t(2), number(way.site));
    call(reinterpret_cast<const void*>(&read), 3);
    e.move(way.size, Emitter::saved(way.to), t(0));
    e.math(Math::kShiftRight, Width::k64, t(0), t(0), number(kVerdict));
    const Jump over = e.jump_if(When::kNotEqual, Width::k64, t(0), number(0));
    add_clocks(-static_cast<std::intptr_t>(way.before));
    e.to(e.jump(), way.back);
    e.here(over);
    registers_.write_back(way.changed);
    add_clocks(way.more);
    if (way.careful != nullptr) {
      const Jump stop = e.jump_if(When::kEqual, Width::k64, t(0), number(1));
      go_careful(way);
      e.here(stop);
    }
    go_out(kNext);
    break;
  }
  }
}

// ---- instructions ----

template <class Link>
void Sh7604Recompiler<Link>::begin_instruction(std::uint32_t op) {
  Emitter& e = emitter_;
  const std::uint32_t wants = need(op);
  const bool waits = late_ != Cpu::kNone && (((wants & Cpu::Need::kReadsN) != 0 && (op >> 8 & 15) == late_) ||
                                             ((wants & Cpu::Need::kReadsM) != 0 && (op >> 4 & 15) == late_) ||
                                             ((wants & Cpu::Need::kReads0) != 0 && late_ == 0));
  const std::uint32_t late = waits ? 1 : 0;
  if ((wants & (Cpu::Need::kResult | Cpu::Need::kMultiplies)) != 0) {
    e.math(Math::kAdd, Width::k64, t(0), state(cpu_.time_), number(clocks_ + late));
    e.move(Size::k64, t(1), state(cpu_.multiplier_ready_));
    if ((wants & Cpu::Need::kMultiplies) != 0) {
      e.math(Math::kSubtract, Width::k64, t(1), t(1), number(2));
    }
    // A few clocks at most, which most_clocks() has counted
    const Jump ready = e.jump_if(When::kNotLess, Width::k64, t(0), t(1));
    e.math(Math::kSubtract, Width::k64, t(1), t(1), t(0));
    e.math(Math::kAdd, Width::k64, state(cpu_.time_), state(cpu_.time_), t(1));
    e.here(ready);
  }
  clocks_ += late + 1;
  if ((wants & Cpu::Need::kMemory) != 0 && (address_at(index_) & 2) != 0) {
    ++clocks_;
  }
  loads_ = Cpu::kNone;
  shields_ = false;
}

template <class Link>
void Sh7604Recompiler<Link>::end_instruction() {
  late_ = loads_;
  shielded_ = shields_;
}

// The interpreter does this one here and now.
template <class Link>
void Sh7604Recompiler<Link>::interpret() {
  registers_.write_back();
  registers_.forget();
  add_clocks(clocks_);
  clocks_ = 0;
  write_place(before());
  emitter_.move(Size::k64, t(1), number(site(4)));
  call(reinterpret_cast<const void*>(&one), 2);
  const Jump on = emitter_.jump_if(When::kNotEqual, Width::k64, t(0), number(0));
  emitter_.move(Size::k64, t(0), number(kNext));
  Emitter::to(emitter_.jump(), leave_);
  emitter_.here(on);
  used_cache_ = does_ = true;
  late_ = Cpu::kNone;
  const std::uint32_t op = instructions_[index_].op;
  shielded_ = (op >> 12 == 4 && (op & 15) != 15 && (op & 0xFF) != 0x1B) || (op & 0xF0FF) == 0x0002;
}

// The address in the first scratch register, with zeros above
template <class Link>
void Sh7604Recompiler<Link>::address(int guest, std::uint32_t distance) {
  const Operand base = registers_.read(guest);
  if (distance == 0) {
    emitter_.move(Size::kU32, t(0), base);
  } else {
    emitter_.math(Math::kAdd, Width::k32, t(0), base, bits(distance));
    emitter_.move(Size::kU32, t(0), t(0));
  }
}

template <class Link>
void Sh7604Recompiler<Link>::address(int guest, int index) {
  const Operand a = registers_.read(guest), b = registers_.read(index);
  emitter_.math(Math::kAdd, Width::k32, t(0), a, b);
  emitter_.move(Size::kU32, t(0), t(0));
}

// From the address in the first scratch register; `moves` is a register that goes on by as much, or -1.
template <class Link>
void Sh7604Recompiler<Link>::load(std::uint32_t bytes, int guest, int moves) {
  Emitter& e = emitter_;
  if (moves >= 0 && moves != guest) {
    const Operand pointer_register = registers_.change(moves);
    e.math(Math::kAdd, Width::k32, pointer_register, pointer_register, number(bytes));
  }
  loads_ = guest < 16 ? static_cast<std::uint8_t>(guest) : Cpu::kNone;
  const Operand to = registers_.write(guest);
  const Size size = bytes == 1 ? Size::kS8 : bytes == 2 ? Size::kS16 : Size::k32;
  // In the cache's part of the addresses, aligned, and in the line of its set that was used last
  e.math(Math::kAnd, Width::k32, t(1), t(0), bits(0xFFFFFC00 | (bytes - 1)));
  e.math(Math::kAnd, Width::k64, t(2), t(0), number(0x3F0));
  e.math(Math::kAdd, Width::k64, t(2), t(2), Emitter::saved(0));
  const Jump elsewhere =
      e.jump_if(When::kNotEqual, Width::k32, t(1), Emitter::at(t(2), distance(cpu_.cache_.sets_[0].tag)));
  const Operand age = Emitter::at(t(2), distance(cpu_.cache_.ages_[0].age));
  e.move(Size::k32, t(1), age);
  e.math(Math::kAnd, Width::k32, t(1), t(1), Emitter::at(t(2), distance(cpu_.cache_.sets_[0].kept)));
  e.math(Math::kOr, Width::k32, t(1), t(1), Emitter::at(t(2), distance(cpu_.cache_.sets_[0].set)));
  e.move(Size::k32, age, t(1));
  e.math(Math::kAnd, Width::k64, t(0), t(0), number(15));
  if (bytes != 4) {
    e.math(Math::kXor, Width::k64, t(0), t(0), number(4 - bytes)); // the words are the host's
  }
  e.move(Size::kU32, t(1), Emitter::at(t(2), distance(cpu_.cache_.sets_[0].line)));
  e.math(Math::kAdd, Width::k64, t(1), t(1), t(2));
  e.math(Math::kAdd, Width::k64, t(1), t(1), t(0));
  e.move(size, to, Emitter::at(t(1), distance(cpu_.cache_.sets_[0])));
  expect_load(bytes, guest, elsewhere);
}

// The same from an address that the program names
template <class Link>
void Sh7604Recompiler<Link>::load_from(std::uint32_t address, std::uint32_t bytes, int guest) {
  Emitter& e = emitter_;
  loads_ = static_cast<std::uint8_t>(guest);
  const Operand to = registers_.write(guest);
  const std::uint32_t entry = Sh2Cache::entry_of(address);
  const auto& set = cpu_.cache_.sets_[entry];
  const Jump elsewhere =
      e.jump_if(When::kNotEqual, Width::k32, state(set.tag), bits(address & (0xFFFFFC00 | (bytes - 1))));
  const Operand age = state(cpu_.cache_.ages_[entry].age);
  e.move(Size::k32, t(1), age);
  e.math(Math::kAnd, Width::k32, t(1), t(1), state(set.kept));
  e.math(Math::kOr, Width::k32, t(1), t(1), state(set.set));
  e.move(Size::k32, age, t(1));
  e.move(Size::kU32, t(1), state(set.line));
  e.math(Math::kAdd, Width::k64, t(1), t(1), Emitter::saved(0));
  const std::uint32_t inside = (address & 15) ^ (4 - bytes); // the words are the host's
  e.move(bytes == 2 ? Size::kS16 : Size::k32, to, Emitter::at(t(1), distance(set) + inside));
  expect_load(bytes, guest, elsewhere, address);
}

// The way out of a load that isn't in the cache
template <class Link>
void Sh7604Recompiler<Link>::expect_load(std::uint32_t bytes, int guest, Jump elsewhere, std::uint32_t known) {
  const Cache::Changed changed = registers_.changed();
  int host = 0;
  for (std::size_t index = 0; index < changed.size(); ++index) {
    if (changed[index] == guest) {
      host = static_cast<int>(index) + 1;
    }
  }
  WayOut& way = way_out(WayOut::Kind::kLoad, elsewhere);
  way.careful = careful_after();
  way.place = after();
  way.site = site(bytes);
  way.size = bytes == 1 ? Size::kS8 : bytes == 2 ? Size::kS16 : Size::k32;
  way.to = host;
  way.known = known;
  way.back = emitter_.label();
  used_cache_ = true;
}

// To the address in the first scratch register
template <class Link>
void Sh7604Recompiler<Link>::store(std::uint32_t bytes, int guest) {
  Emitter& e = emitter_;
  const Operand value = registers_.read(guest);
  e.move(Size::kU32, t(2), value);
  e.move(Size::k64, t(1), t(0));
  put_out(bytes);
}

// The address and the value are in the second and the third.
template <class Link>
void Sh7604Recompiler<Link>::put_out(std::uint32_t bytes) {
  registers_.write_back();
  add_clocks(clocks_);
  clocks_ = 0;
  emitter_.move(Size::k64, t(3), number(site(bytes)));
  call(reinterpret_cast<const void*>(&write), 4);
  used_cache_ = does_ = true;
  leave_unless_on();
}

// MOV.L Rm,@-Rn and its like. Rm is as it was before if they are one.
template <class Link>
void Sh7604Recompiler<Link>::store_before(std::uint32_t bytes, unsigned n, int guest) {
  Emitter& e = emitter_;
  const Operand value = registers_.read(guest);
  e.move(Size::kU32, t(2), value);
  const Operand to = registers_.change(static_cast<int>(n));
  e.math(Math::kSubtract, Width::k32, to, to, number(bytes));
  e.move(Size::kU32, t(1), to);
  put_out(bytes);
}

template <class Link>
void Sh7604Recompiler<Link>::set_t(When when) {
  emitter_.set(t(0), when);
  emitter_.move(Size::kU8, state(cpu_.t_), t(0));
}

template <class Link>
void Sh7604Recompiler<Link>::set_t(Operand value) {
  emitter_.move(Size::kU8, state(cpu_.t_), value);
}

// The product is ready so many clocks after the instruction's own.
template <class Link>
void Sh7604Recompiler<Link>::multiplied(std::uint32_t clocks) {
  emitter_.math(Math::kAdd, Width::k64, t(0), state(cpu_.time_), number(clocks_ + clocks));
  emitter_.move(Size::k64, state(cpu_.multiplier_ready_), t(0));
}

// a + b + T or a - b - T; T is the carry.
template <class Link>
void Sh7604Recompiler<Link>::with_carry(Math math, int to, Operand a, Operand b) {
  Emitter& e = emitter_;
  e.move(Size::kU32, t(0), a);
  e.move(Size::kU32, t(1), b);
  e.move(Size::kU8, t(2), state(cpu_.t_));
  e.math(math, Width::k64, t(0), t(0), t(1));
  e.math(math, Width::k64, t(0), t(0), t(2));
  e.move(Size::k32, registers_.write(to), t(0));
  e.math(Math::kShiftRight, Width::k64, t(0), t(0), number(32));
  e.math(Math::kAnd, Width::k64, t(0), t(0), number(1));
  set_t(t(0));
}

// DIV1. The divisor is taken away if Q and M are the same, else added: as a number of 64 bits, minus it or itself.
template <class Link>
void Sh7604Recompiler<Link>::divide_step(unsigned n, unsigned m) {
  Emitter& e = emitter_;
  const Operand value = registers_.read(static_cast<int>(m));
  e.move(Size::kU32, t(2), value);
  const Operand reg = registers_.change(static_cast<int>(n));
  e.move(Size::kU32, t(0), reg);
  e.math(Math::kShiftRight, Width::k64, t(3), t(0), number(31)); // the bit that goes out
  e.math(Math::kShiftLeft, Width::k64, t(0), t(0), number(1));
  e.move(Size::kU8, t(1), state(cpu_.t_));
  e.math(Math::kOr, Width::k64, t(0), t(0), t(1));
  e.move(Size::kU32, t(0), t(0));
  e.move(Size::kU8, t(1), state(cpu_.q_));
  e.move(Size::kU8, t(4), state(cpu_.m_));
  e.math(Math::kXor, Width::k64, t(1), t(1), t(4));
  e.math(Math::kSubtract, Width::k64, t(1), number(0), t(1));
  e.math(Math::kXor, Width::k64, t(2), t(2), t(1));
  e.math(Math::kSubtract, Width::k64, t(2), t(2), t(1));
  e.math(Math::kSubtract, Width::k64, t(0), t(0), t(2));
  e.move(Size::k32, reg, t(0));
  e.math(Math::kShiftRight, Width::k64, t(0), t(0), number(32));
  e.math(Math::kAnd, Width::k64, t(0), t(0), number(1));
  e.math(Math::kXor, Width::k64, t(0), t(0), t(3));
  e.math(Math::kXor, Width::k64, t(1), t(0), t(4));
  e.move(Size::kU8, state(cpu_.q_), t(1));
  e.math(Math::kXor, Width::k64, t(0), t(0), number(1));
  set_t(t(0));
}

template <class Link>
void Sh7604Recompiler<Link>::translate(std::uint32_t op) {
  Emitter& e = emitter_;
  const auto n = static_cast<int>(op >> 8 & 15), m = static_cast<int>(op >> 4 & 15);
  const std::uint32_t low = op & 0xFF;
  switch (op >> 12) {
  case 0x0:
    group_0(op);
    break;
  case 0x1:
    address(n, (op & 15) * 4);
    store(4, m);
    break;
  case 0x2:
    group_2(op);
    break;
  case 0x3:
    group_3(op);
    break;
  case 0x4:
    group_4(op);
    break;
  case 0x5:
    address(m, (op & 15) * 4);
    load(4, n, -1);
    break;
  case 0x6:
    group_6(op);
    break;
  case 0x7: {
    const Operand reg = registers_.change(n);
    e.math(Math::kAdd, Width::k32, reg, reg, Emitter::number(static_cast<std::int8_t>(low)));
    break;
  }
  case 0x8:
    group_8(op);
    break;
  case 0x9:
    load_from(here_ + low * 2, 2, n);
    break;
  case 0xC:
    group_c(op);
    break;
  case 0xD:
    load_from((here_ & ~3U) + low * 4, 4, n);
    break;
  default: // MOV #imm,Rn
    e.move(Size::k32, registers_.write(n), Emitter::number(static_cast<std::int8_t>(low)));
    break;
  }
}

template <class Link>
void Sh7604Recompiler<Link>::group_0(std::uint32_t op) {
  Emitter& e = emitter_;
  const auto n = static_cast<int>(op >> 8 & 15), m = static_cast<int>(op >> 4 & 15);
  const auto copy = [&](int from) {
    const Operand value = registers_.read(from);
    e.move(Size::k32, registers_.write(n), value);
    shields_ = true;
  };
  switch (op & 15) {
  case 0x4:
  case 0x5:
  case 0x6:
    address(n, 0);
    store(1U << (op & 3), m);
    return;
  case 0xC:
  case 0xD:
  case 0xE:
    address(m, 0);
    load(1U << (op & 3), n, -1);
    return;
  case 0x7: { // MUL.L
    multiplied(3);
    ++clocks_;
    const Operand a = registers_.read(n), b = registers_.read(m);
    e.math(Math::kMultiply, Width::k32, registers_.write(kSumLow), a, b);
    return;
  }
  default:
    break;
  }
  switch (op & 0xFF) {
  case 0x12:
    copy(kGlobal);
    break;
  case 0x22:
    copy(kVector);
    break;
  case 0x0A:
    copy(kSumHigh);
    break;
  case 0x1A:
    copy(kSumLow);
    break;
  case 0x2A:
    copy(kProcedure);
    break;
  case 0x29: // MOVT
    e.move(Size::kU8, registers_.write(n), state(cpu_.t_));
    break;
  case 0x08:
    set_t(number(0));
    break;
  case 0x18:
    set_t(number(1));
    break;
  case 0x28:
    e.move(Size::k32, registers_.write(kSumHigh), number(0));
    e.move(Size::k32, registers_.write(kSumLow), number(0));
    break;
  case 0x19: // DIV0U
    e.move(Size::kU8, state(cpu_.m_), number(0));
    e.move(Size::kU8, state(cpu_.q_), number(0));
    set_t(number(0));
    break;
  default: // NOP
    break;
  }
}

template <class Link>
void Sh7604Recompiler<Link>::group_2(std::uint32_t op) {
  Emitter& e = emitter_;
  const auto n = static_cast<int>(op >> 8 & 15), m = static_cast<int>(op >> 4 & 15);
  const std::uint32_t last = op & 15;
  if (last < 3) {
    address(n, 0U);
    store(1U << last, m);
    return;
  }
  if (last < 7) {
    store_before(1U << (last - 4), static_cast<unsigned>(n), m);
    return;
  }
  const Operand b = registers_.read(m);
  switch (last) {
  case 0x7: { // DIV0S
    const Operand a = registers_.read(n);
    e.math(Math::kShiftRight, Width::k32, t(0), a, number(31));
    e.move(Size::kU8, state(cpu_.q_), t(0));
    e.math(Math::kShiftRight, Width::k32, t(1), b, number(31));
    e.move(Size::kU8, state(cpu_.m_), t(1));
    e.math(Math::kXor, Width::k32, t(0), t(0), t(1));
    set_t(t(0));
    break;
  }
  case 0x8:
    e.test(Math::kAnd, Width::k32, registers_.read(n), b, When::kEqual);
    set_t(When::kEqual);
    break;
  case 0x9:
  case 0xA:
  case 0xB: {
    const Operand a = registers_.change(n);
    e.math(last == 9 ? Math::kAnd : last == 10 ? Math::kXor : Math::kOr, Width::k32, a, a, b);
    break;
  }
  case 0xC: { // CMP/STR: whether a byte of the difference is 0
    e.math(Math::kXor, Width::k32, t(0), registers_.read(n), b);
    e.math(Math::kSubtract, Width::k32, t(1), t(0), bits(0x01010101));
    e.math(Math::kXor, Width::k32, t(0), t(0), Emitter::number(-1));
    e.math(Math::kAnd, Width::k32, t(0), t(0), t(1));
    e.test(Math::kAnd, Width::k32, t(0), bits(0x80808080), When::kNotEqual);
    set_t(When::kNotEqual);
    break;
  }
  case 0xD: { // XTRCT
    e.math(Math::kShiftLeft, Width::k32, t(0), b, number(16));
    const Operand a = registers_.change(n);
    e.math(Math::kShiftRight, Width::k32, a, a, number(16));
    e.math(Math::kOr, Width::k32, a, a, t(0));
    break;
  }
  default: { // MULU.W, MULS.W
    multiplied(2);
    const Size size = last == 14 ? Size::kU16 : Size::kS16;
    e.move(size, t(0), registers_.read(n));
    e.move(size, t(1), b);
    e.math(Math::kMultiply, Width::k32, registers_.write(kSumLow), t(0), t(1));
    break;
  }
  }
}

template <class Link>
void Sh7604Recompiler<Link>::group_3(std::uint32_t op) {
  Emitter& e = emitter_;
  const auto n = static_cast<int>(op >> 8 & 15), m = static_cast<int>(op >> 4 & 15);
  const std::uint32_t last = op & 15;
  const auto compare = [&](When when) {
    const Operand a = registers_.read(n), b = registers_.read(m);
    e.compare(Width::k32, a, b, when);
    set_t(when);
  };
  switch (last) {
  case 0x0:
    compare(When::kEqual);
    break;
  case 0x2:
    compare(When::kNotBelow);
    break;
  case 0x3:
    compare(When::kNotLess);
    break;
  case 0x6:
    compare(When::kAbove);
    break;
  case 0x7:
    compare(When::kGreater);
    break;
  case 0x4:
    divide_step(static_cast<unsigned>(n), static_cast<unsigned>(m));
    break;
  case 0x5:
  case 0xD: { // DMULU.L, DMULS.L
    multiplied(3);
    ++clocks_;
    const Size size = last == 5 ? Size::kU32 : Size::kS32;
    e.move(size, t(0), registers_.read(n));
    e.move(size, t(1), registers_.read(m));
    e.math(Math::kMultiply, Width::k64, t(0), t(0), t(1));
    e.move(Size::k32, registers_.write(kSumLow), t(0));
    e.math(Math::kShiftRight, Width::k64, t(0), t(0), number(32));
    e.move(Size::k32, registers_.write(kSumHigh), t(0));
    break;
  }
  case 0x8:
  case 0xC: {
    const Operand b = registers_.read(m), a = registers_.change(n);
    e.math(last == 8 ? Math::kSubtract : Math::kAdd, Width::k32, a, a, b);
    break;
  }
  case 0xA:
  case 0xE: {
    const Operand a = registers_.read(n), b = registers_.read(m);
    with_carry(last == 10 ? Math::kSubtract : Math::kAdd, n, a, b);
    break;
  }
  default: { // SUBV, ADDV
    const Operand b = registers_.read(m), a = registers_.change(n);
    e.math(last == 11 ? Math::kSubtract : Math::kAdd, Width::k32, a, a, b, When::kOverflow);
    set_t(When::kOverflow);
    break;
  }
  }
}

template <class Link>
void Sh7604Recompiler<Link>::group_4(std::uint32_t op) {
  Emitter& e = emitter_;
  const auto n = static_cast<int>(op >> 8 & 15);
  const auto shift = [&](Math math, unsigned by) {
    const Operand reg = registers_.change(n);
    e.math(math, Width::k32, reg, reg, number(by));
  };
  const auto top_to_t = [&] {
    e.math(Math::kShiftRight, Width::k32, t(0), registers_.change(n), number(31));
    set_t(t(0));
  };
  const auto low_to_t = [&] {
    e.math(Math::kAnd, Width::k32, t(0), registers_.change(n), number(1));
    set_t(t(0));
  };
  const auto copy = [&](int to) {
    const Operand value = registers_.read(n);
    e.move(Size::k32, registers_.write(to), value);
    shields_ = true;
  };
  switch (op & 0xFF) {
  case 0x00:
  case 0x20:
    top_to_t();
    shift(Math::kShiftLeft, 1);
    break;
  case 0x01:
    low_to_t();
    shift(Math::kShiftRight, 1);
    break;
  case 0x21:
    low_to_t();
    shift(Math::kShiftRightSigned, 1);
    break;
  case 0x04:
    top_to_t();
    shift(Math::kRotateLeft, 1);
    break;
  case 0x05:
    low_to_t();
    shift(Math::kRotateLeft, 31);
    break;
  case 0x24: { // ROTCL
    e.move(Size::kU8, t(1), state(cpu_.t_));
    top_to_t();
    shift(Math::kShiftLeft, 1);
    const Operand reg = registers_.change(n);
    e.math(Math::kOr, Width::k32, reg, reg, t(1));
    break;
  }
  case 0x25: { // ROTCR
    e.move(Size::kU8, t(1), state(cpu_.t_));
    e.math(Math::kShiftLeft, Width::k32, t(1), t(1), number(31));
    low_to_t();
    shift(Math::kShiftRight, 1);
    const Operand reg = registers_.change(n);
    e.math(Math::kOr, Width::k32, reg, reg, t(1));
    break;
  }
  case 0x08:
    shift(Math::kShiftLeft, 2);
    break;
  case 0x18:
    shift(Math::kShiftLeft, 8);
    break;
  case 0x28:
    shift(Math::kShiftLeft, 16);
    break;
  case 0x09:
    shift(Math::kShiftRight, 2);
    break;
  case 0x19:
    shift(Math::kShiftRight, 8);
    break;
  case 0x29:
    shift(Math::kShiftRight, 16);
    break;
  case 0x10: { // DT
    const Operand reg = registers_.change(n);
    e.math(Math::kSubtract, Width::k32, reg, reg, number(1), When::kEqual);
    set_t(When::kEqual);
    break;
  }
  case 0x11: // CMP/PZ
    e.compare(Width::k32, registers_.read(n), number(0), When::kNotLess);
    set_t(When::kNotLess);
    break;
  case 0x15: // CMP/PL
    e.compare(Width::k32, registers_.read(n), number(0), When::kGreater);
    set_t(When::kGreater);
    break;
  case 0x02:
  case 0x12:
  case 0x22:
    shields_ = true;
    store_before(4, static_cast<unsigned>(n),
                 (op & 0xFF) == 0x02   ? kSumHigh
                 : (op & 0xFF) == 0x12 ? kSumLow
                                       : kProcedure);
    break;
  case 0x13:
  case 0x23:
    ++clocks_;
    shields_ = true;
    store_before(4, static_cast<unsigned>(n), (op & 0xFF) == 0x13 ? kGlobal : kVector);
    break;
  case 0x06:
  case 0x16:
  case 0x26:
    shields_ = true;
    address(n, 0U);
    load(4, (op & 0xFF) == 0x06 ? kSumHigh : (op & 0xFF) == 0x16 ? kSumLow : kProcedure, n);
    break;
  case 0x0A:
    copy(kSumHigh);
    break;
  case 0x1A:
    copy(kSumLow);
    break;
  case 0x2A:
    copy(kProcedure);
    break;
  case 0x1E:
    copy(kGlobal);
    break;
  default:
    copy(kVector);
    break;
  }
}

template <class Link>
void Sh7604Recompiler<Link>::group_6(std::uint32_t op) {
  Emitter& e = emitter_;
  const auto n = static_cast<int>(op >> 8 & 15), m = static_cast<int>(op >> 4 & 15);
  const std::uint32_t last = op & 15;
  if (last < 7 && last != 3) {
    address(m, 0U);
    load(1U << (last & 3), n, last >= 4 ? m : -1);
    return;
  }
  const Operand from = registers_.read(m);
  if (last == 0xA) {
    with_carry(Math::kSubtract, n, number(0), from);
    return;
  }
  const Operand to = registers_.write(n);
  switch (last) {
  case 0x3:
    e.move(Size::k32, to, from);
    break;
  case 0x7:
    e.math(Math::kXor, Width::k32, to, from, Emitter::number(-1));
    break;
  case 0x8: // SWAP.B
    e.math(Math::kShiftRight, Width::k32, t(0), from, number(8));
    e.math(Math::kAnd, Width::k32, t(0), t(0), number(0xFF));
    e.math(Math::kAnd, Width::k32, t(1), from, number(0xFF));
    e.math(Math::kShiftLeft, Width::k32, t(1), t(1), number(8));
    e.math(Math::kOr, Width::k32, t(0), t(0), t(1));
    e.math(Math::kAnd, Width::k32, t(1), from, bits(0xFFFF0000));
    e.math(Math::kOr, Width::k32, to, t(0), t(1));
    break;
  case 0x9:
    e.math(Math::kRotateLeft, Width::k32, to, from, number(16));
    break;
  case 0xB:
    e.math(Math::kSubtract, Width::k32, to, number(0), from);
    break;
  default:
    e.move(last == 12 ? Size::kU8 : last == 13 ? Size::kU16 : last == 14 ? Size::kS8 : Size::kS16, to, from);
    break;
  }
}

template <class Link>
void Sh7604Recompiler<Link>::group_8(std::uint32_t op) {
  const auto m = static_cast<int>(op >> 4 & 15);
  const std::uint32_t low = op & 15;
  switch (op >> 8 & 15) {
  case 0x0:
    address(m, low);
    store(1, 0);
    break;
  case 0x1:
    address(m, low * 2);
    store(2, 0);
    break;
  case 0x4:
    address(m, low);
    load(1, 0, -1);
    break;
  case 0x5:
    address(m, low * 2);
    load(2, 0, -1);
    break;
  default: // CMP/EQ #imm,R0
    emitter_.compare(Width::k32, registers_.read(0), Emitter::number(static_cast<std::int8_t>(op)), When::kEqual);
    set_t(When::kEqual);
    break;
  }
}

template <class Link>
void Sh7604Recompiler<Link>::group_c(std::uint32_t op) {
  Emitter& e = emitter_;
  const std::uint32_t low = op & 0xFF, what = op >> 8 & 15;
  switch (what) {
  case 0x0:
  case 0x1:
  case 0x2:
    address(kGlobal, low << what);
    store(1U << what, 0);
    break;
  case 0x4:
  case 0x5:
  case 0x6:
    address(kGlobal, low << (what - 4));
    load(1U << (what - 4), 0, -1);
    break;
  case 0x7:
    e.move(Size::k32, registers_.write(0), bits((here_ & ~3U) + low * 4));
    break;
  case 0x8:
    e.test(Math::kAnd, Width::k32, registers_.read(0), number(low), When::kEqual);
    set_t(When::kEqual);
    break;
  default: {
    const Operand reg = registers_.change(0);
    e.math(what == 9 ? Math::kAnd : what == 10 ? Math::kXor : Math::kOr, Width::k32, reg, reg, number(low));
    break;
  }
  }
}

// ---- jumps ----

// The instruction after a jump, on the way to `target` or to jump_to_
template <class Link>
void Sh7604Recompiler<Link>::slot(std::size_t index, std::uint32_t target, bool to_register) {
  const std::size_t jump = index_;
  registers_.next();
  fetch(index, false);
  index_ = index;
  in_slot_ = true;
  slot_next_ = target;
  slot_register_ = to_register;
  here_ = target + 2;
  const std::uint32_t op = instructions_[index].op;
  begin_instruction(op);
  translate(op);
  end_instruction();
  in_slot_ = false;
  slot_register_ = false;
  ++clocks_;
  index_ = jump;
}

template <class Link>
void Sh7604Recompiler<Link>::branch(std::size_t index) {
  Emitter& e = emitter_;
  const std::uint32_t op = instructions_[index].op;
  const std::uint32_t at = address_at(index), next = at + 4;
  const Class what = classify(op);
  const std::uint32_t group = op >> 12;
  const bool known = group == 0x8 || group == 0xA || group == 0xB;
  if (what != Class::kShort) {
    if (index + 1 == count_ || !fits_slot(instructions_[index + 1].op, known)) {
      leave(kStep, before());
      open_ = false;
      return;
    }
    if (((at + 2) & (kLine - 1)) == 0) {
      line_guard(index + 1, index, kStep);
    }
  }
  begin_instruction(op);
  if (what == Class::kShort || what == Class::kConditional) {
    const std::uint32_t target = next + static_cast<std::uint32_t>(static_cast<std::int8_t>(op)) * 2;
    e.move(Size::kU8, t(0), state(cpu_.t_));
    const Jump otherwise = e.jump_if((op & 0x200) == 0 ? When::kEqual : When::kNotEqual, Width::k32, t(0), number(0));
    const Cache::Slots slots = registers_.slots();
    const std::uint32_t clocks = clocks_, fetched = fetched_, word = word_;
    const bool used = used_cache_, does = does_;
    end_instruction();
    if (what == Class::kShort) {
      clocks_ += 2;
    } else {
      slot(index + 1, target, false);
    }
    go_to(target);
    e.here(otherwise);
    registers_.set_slots(slots);
    clocks_ = clocks;
    fetched_ = fetched;
    word_ = word;
    used_cache_ = used;
    does_ = does;
    late_ = Cpu::kNone;
    shielded_ = false;
    ++index_;
    return;
  }
  open_ = false;
  if (known) { // BRA, BSR
    const std::uint32_t target = next + ((op & 0xFFF) ^ 0x800) * 2 - 0x1000;
    if (group == 0xB) {
      e.move(Size::k32, registers_.write(kProcedure), bits(next));
    }
    end_instruction();
    slot(index + 1, target, false);
    go_to(target);
    return;
  }
  const bool by_procedure = op == 0x000B;
  e.move(Size::k32, t(0), registers_.read(by_procedure ? kProcedure : static_cast<int>(op >> 8 & 15)));
  if (group == 0x0 && !by_procedure) { // BRAF, BSRF
    e.math(Math::kAdd, Width::k32, t(0), t(0), bits(next));
  }
  e.move(Size::k32, state(cpu_.jump_to_), t(0));
  if ((op & 0xF0FF) == 0x400B || (op & 0xF0FF) == 0x0003) {
    e.move(Size::k32, registers_.write(kProcedure), bits(next));
  }
  end_instruction();
  slot(index + 1, 0, true);
  go_to_register();
}

} // namespace vitrine::devices
