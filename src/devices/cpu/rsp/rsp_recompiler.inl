// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

namespace vitrine::devices::rsp {

template <class Bus>
Recompiler<Bus>::Recompiler(Processor& cpu, Bus& bus) : cpu_(cpu), bus_(bus), registers_(emitter_, places_) {
  for (std::size_t index = 0; index < places_.size(); ++index) {
    places_[index] = distance(cpu_.state_.r[index]);
  }
  if (!memory_.available()) {
    return;
  }
  // All the memory that it ever takes.
  blocks_.reserve(std::size_t{1} << 15);
  used_.reserve(blocks_.capacity());
  words_.reserve(kMostWords);
  instructions_.reserve(kMostInstructions);
  pipelines_.reserve(kPipelines);
  issues_.reserve(std::size_t{kMostStretches} * (kLongest + 1));
  stretches_.reserve(kMostStretches);
  ways_out_.reserve(std::size_t{4} * kMostStretches);
  slow_.reserve(issues_.capacity() * 2);
  make_frame();
  if (enter_ != nullptr) {
    entries_.assign(kPlaces, missing_);
    drop_all();
  }
}

template <class Bus>
void Recompiler<Bus>::make_frame() {
  Emitter& e = emitter_;
  e.begin(true);
  e.go(Emitter::saved(1));
  const Label missing = e.label();
  e.move(Size::k64, t(0), t(1));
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

template <class Bus>
void Recompiler<Bus>::drop_all() {
  for (const auto index : used_) {
    entries_[blocks_[index].place] = missing_;
  }
  memory_.drop();
  blocks_.clear();
  used_.clear();
  words_.clear();
  instructions_.clear();
  pipelines_.clear();
  numbers_.fill(0);
  first_.fill(kNone);
}

// ---- running ----

template <class Bus>
unsigned Recompiler<Bus>::run(unsigned cycles) {
  auto& state = cpu_.state_;
  auto& pipeline = state.pipeline;
  cpu_.budget_ = cpu_.left_ = cycles;
  if (cpu_.changed_from_ <= cpu_.changed_to_) {
    look_at_changes();
  }
  const auto unbranched = [&] { return !pipeline.taken && state.next == ((state.pc + 4) & 0xffc); };
  // The budget ends anywhere. Only where that happens often is a block made; elsewhere the interpreter goes on to the
  // next jump.
  bool block_here = unbranched();
  if (block_here) {
    auto& begun = begun_[state.pc >> 2];
    block_here = begun == kOften;
    begun = static_cast<std::uint8_t>(begun + (block_here ? 0 : 1));
  }
  while (cpu_.left_ != 0) {
    if (block_here) {
      auto number = number_of(pipeline);
      if (number == kNone) {
        drop_all();
        number = number_of(pipeline);
      }
      if (const auto* code = block_at(number * kWords + state.pc / 4); code != nullptr) {
        const auto result = static_cast<std::uint32_t>(enter_(&cpu_, code));
        const auto place = result & (kPlaces - 1);
        state.pc = place % kWords * 4;
        state.next = (state.pc + 4) & 0xffc;
        pipeline = pipelines_[place / kWords];
        if ((result & kStopped) != 0) {
          return cycles - cpu_.left_;
        }
        block_here = (result & kNear) == 0;
        continue;
      }
    }
    const auto ran = cpu_.interpret(bus_, cpu_.left_, cycles - cpu_.left_, nullptr, true);
    cpu_.left_ -= ran.cycles;
    if (ran.stopped) {
      return cycles - cpu_.left_;
    }
    block_here = unbranched();
  }
  return cycles;
}

template <class Bus>
void Recompiler<Bus>::look_at_changes() {
  const auto from = cpu_.changed_from_, to = cpu_.changed_to_;
  cpu_.changed_from_ = UINT32_MAX;
  cpu_.changed_to_ = 0;
  for (std::size_t at = 0; at < used_.size();) {
    const Block& block = blocks_[used_[at]];
    if (block.from > to || std::uint32_t{block.from} + block.count <= from || same_words(block)) {
      ++at;
      continue;
    }
    entries_[block.place] = missing_;
    used_[at] = used_.back();
    used_.pop_back();
  }
}

template <class Bus>
bool Recompiler<Bus>::same_words(const Block& block) const {
  for (unsigned index = 0; index < block.count; ++index) {
    if (words_[block.first_word + index] != cpu_.word(4096 + 4 * (block.from + index))) {
      return false;
    }
  }
  return true;
}

template <class Bus>
std::uint32_t Recompiler<Bus>::number_of(const Pipeline& pipeline) {
  std::uint64_t hash = pipeline.single * 2U + pipeline.redirect;
  for (const Pending& stage : pipeline.history) {
    hash = (hash ^ (std::uint64_t{stage.scalar} << 32 | stage.vector)) * 0x9E3779B97F4A7C15u + stage.load;
    hash ^= hash >> 29;
  }
  for (std::size_t at = hash % numbers_.size();; at = (at + 1) % numbers_.size()) {
    if (numbers_[at] == 0) {
      if (pipelines_.size() == kPipelines) {
        return kNone;
      }
      pipelines_.push_back(pipeline);
      numbers_[at] = static_cast<std::uint16_t>(pipelines_.size());
      return numbers_[at] - 1U;
    }
    if (pipelines_[numbers_[at] - 1U] == pipeline) {
      return numbers_[at] - 1U;
    }
  }
}

// The code for a place whose pipeline is the present one. Null if the interpreter is to do the next instruction.
template <class Bus>
const void* Recompiler<Bus>::block_at(Place place) {
  if (entries_[place] != missing_) {
    return entries_[place];
  }
  const Block* block = find(place);
  if (block == nullptr) {
    if (!compile(place)) {
      drop_all();
      place = number_of(cpu_.state_.pipeline) * kWords + place % kWords;
      if (!compile(place)) {
        return nullptr;
      }
    }
    block = &blocks_.back();
  }
  if (block->code != nullptr) {
    entries_[place] = block->code;
    used_.push_back(static_cast<std::uint32_t>(block - blocks_.data()));
  }
  return block->code;
}

template <class Bus>
auto Recompiler<Bus>::find(Place place) const -> const Block* {
  for (auto index = first_[place % kWords]; index != kNone; index = blocks_[index].next) {
    if (blocks_[index].place == place && same_words(blocks_[index])) {
      return &blocks_[index];
    }
  }
  return nullptr;
}

// ---- a block ----

template <class Bus>
unsigned Recompiler<Bus>::plan(Place place) {
  issues_.clear();
  stretches_.clear();
  const unsigned from = place % kWords;
  unsigned word = from;
  unsigned looked = from + 1; // up to where
  auto pipeline = pipelines_[place / kWords];
  const auto see = [&](unsigned at) -> const auto& {
    looked = std::max(looked, at + 2); // it also says whether it pairs with the next one
    return cpu_.fetch(4 * at);
  };
  bool open = true;
  while (open && stretches_.size() < kMostStretches) {
    Stretch stretch{.from = place, .first = issues_.size()};
    unsigned cycle = 0;
    const auto issue = [&](const Access& first, const Access* second) {
      if (pipeline.redirect) {
        pipeline.redirect = false;
        pipeline.advance();
        ++cycle;
      }
      while (pipeline.blocked(first) || (second != nullptr && pipeline.blocked(*second))) {
        pipeline.advance();
        ++cycle;
      }
      issues_.push_back({static_cast<std::uint16_t>(word), static_cast<std::uint16_t>(cycle), second != nullptr});
      auto writes = first.writes;
      pipeline.single = first.branch;
      if (second != nullptr) {
        writes.scalar |= second->writes.scalar;
        writes.vector |= second->writes.vector;
        writes.load |= second->writes.load;
        pipeline.single = second->branch;
      }
      pipeline.advance(writes);
      ++cycle;
      word += second != nullptr ? 2 : 1;
    };
    while (true) {
      if (word + 3 >= kWords) { // the last words lead round to the first
        open = false;
        break;
      }
      const auto& first = see(word);
      const bool pair = !pipeline.single && first.pairs_with_next;
      const auto& second = see(word + 1);
      const auto& last = pair ? second : first;
      const bool stop = stops(first.instruction) || (pair && stops(second.instruction));
      if (last.access.branch && !stop) {
        const auto& slot = see(word + (pair ? 2 : 1));
        if (slot.access.branch) { // a jump after a jump is the interpreter's
          open = false;
          break;
        }
        stretch.branch = static_cast<std::uint16_t>(word + (pair ? 1 : 0));
        issue(first.access, pair ? &second.access : nullptr);
        issue(slot.access, nullptr);
        for (unsigned odd = 0; odd < 2; ++odd) {
          auto taken = pipeline;
          taken.redirect = true;
          taken.single = odd != 0;
          stretch.taken[odd] = number_of(taken);
          if (stretch.taken[odd] == kNone) {
            return 0;
          }
        }
        stretch.end = stops(slot.instruction) ? Stretch::End::kBranchStops : Stretch::End::kBranch;
        open = stretch.end == Stretch::End::kBranch && !always(last.instruction);
        break;
      }
      issue(first.access, pair ? &second.access : nullptr);
      if (stop) {
        stretch.end = Stretch::End::kStops;
        open = false;
        break;
      }
      if (cycle >= kLongest) {
        break;
      }
    }
    stretch.count = issues_.size() - stretch.first;
    stretch.cycles = cycle;
    if (stretch.count == 0) {
      break;
    }
    const auto number = number_of(pipeline);
    if (number == kNone) {
      return 0;
    }
    place = stretch.on = number * kWords + word;
    stretches_.push_back(stretch);
  }
  return std::min(looked, kWords) - from;
}

template <class Bus>
bool Recompiler<Bus>::compile(Place place) {
  const auto count = plan(place);
  if (count == 0 || blocks_.size() == blocks_.capacity() || words_.size() + count > kMostWords ||
      instructions_.size() + 2 * issues_.size() > kMostInstructions) {
    return false;
  }
  Block block{.place = place,
              .next = first_[place % kWords],
              .first_word = static_cast<std::uint32_t>(words_.size()),
              .from = static_cast<std::uint16_t>(place % kWords),
              .count = static_cast<std::uint16_t>(count)};
  Emitter& e = emitter_;
  if (!stretches_.empty()) {
    ways_out_.clear();
    slow_.clear();
    registers_.begin();
    e.begin();
    const Operand left = state(cpu_.left_);
    for (const Stretch& stretch : stretches_) {
      const auto& end_branch = cpu_.fetch(4U * stretch.branch).instruction;
      e.math(Math::kSubtract, Width::k32, t(0), left, number(stretch.cycles), When::kBelow);
      way_out(e.jump_if(When::kBelow), false, stretch.from | kNear);
      e.move(Size::k32, left, t(0));
      for (std::size_t index = stretch.first; index < stretch.first + stretch.count; ++index) {
        const Issue& issue = issues_[index];
        const unsigned behind = stretch.cycles - issue.cycle;
        translate(issue.word, behind);
        if (issue.pair) {
          translate(issue.word + 1U, behind);
        }
      }
      registers_.next();
      if (stretch.end == Stretch::End::kGoesOn) {
        continue;
      }
      if (stretch.end == Stretch::End::kStops) {
        registers_.write_back();
        leave(stretch.on | kStopped);
        continue;
      }
      const bool stop = stretch.end == Stretch::End::kBranchStops;
      if (end_branch.op == 72 || end_branch.op == 73) { // where to is known only now
        registers_.write_back();
        const auto apart = static_cast<std::int64_t>(stretch.taken[1]) - static_cast<std::int64_t>(stretch.taken[0]);
        e.move(Size::kU32, t(2), Emitter::local(0));
        e.math(Math::kShiftRight, Width::k64, t(1), t(2), number(std::int64_t{2}));
        e.math(Math::kAnd, Width::k64, t(0), t(1), number(std::int64_t{1}));
        e.math(Math::kMultiply, Width::k64, t(0), t(0), number(apart * kWords));
        e.math(Math::kAdd, Width::k64, t(1), t(1), t(0));
        e.math(Math::kAdd, Width::k64, t(1), t(1), number(std::int64_t{stretch.taken[0]} * kWords));
        if (stop) {
          e.math(Math::kOr, Width::k64, t(0), t(1), number(std::int64_t{kStopped}));
          e.to(e.jump(), leave_);
        } else {
          e.move(Size::k64, t(0), pointer(entries_.data()));
          e.go(Emitter::at(t(0), t(1), 3));
        }
        continue;
      }
      const auto offset = extend_immediate(end_branch);
      const auto target = (jumps(end_branch) ? end_branch.immediate : stretch.branch + 1U + offset) & (kWords - 1);
      const Place taken = stretch.taken[target & 1] * kWords + target;
      if (always(end_branch)) {
        registers_.write_back();
        if (stop) {
          leave(taken | kStopped);
        } else {
          go_to(taken);
        }
        continue;
      }
      if (!never(end_branch)) {
        way_out(e.jump_if(When::kNotEqual, Width::k32, Emitter::local(8), number(0U)), !stop,
                stop ? taken | kStopped : taken);
      }
      if (stop) {
        registers_.write_back();
        leave(stretch.on | kStopped);
      }
    }
    const Stretch& last = stretches_.back();
    const auto& branch = cpu_.fetch(4U * last.branch).instruction;
    if (last.end == Stretch::End::kGoesOn || (last.end == Stretch::End::kBranch && !always(branch))) {
      registers_.write_back();
      go_to(last.on);
    }
    for (const Slow& slow : slow_) { // an access that goes over the end of DMEM; its address is in t0, a value in t1
      e.here(slow.from);
      e.move(Size::kU32, t(3), t(1));
      e.move(Size::kU32, t(1), t(0));
      e.move(Size::k64, t(0), Emitter::saved(0));
      e.move(Size::k64, t(2), number(slow.op));
      if (slow.op >= 40) {
        call(reinterpret_cast<const void*>(&store_slowly), 4);
      } else {
        call(reinterpret_cast<const void*>(&load_slowly), 3);
        e.move(Size::k32, slow.value, t(0));
      }
      e.to(e.jump(), slow.back);
    }
    for (const WayOut& way : ways_out_) {
      e.here(way.from);
      registers_.write_back(way.changed);
      if (way.goes) {
        go_to(way.returns);
      } else {
        leave(way.returns);
      }
    }
    block.code = e.finish(memory_);
    if (block.code == nullptr) {
      return false;
    }
  }
  for (unsigned index = 0; index < count; ++index) {
    words_.push_back(cpu_.word(4096 + 4 * (block.from + index)));
  }
  first_[place % kWords] = static_cast<std::uint32_t>(blocks_.size());
  blocks_.push_back(block);
  return true;
}

template <class Bus>
void Recompiler<Bus>::go_to(Place place) {
  emitter_.move(Size::k64, t(1), number(place));
  emitter_.go(Emitter::address(&entries_[place]));
}

template <class Bus>
void Recompiler<Bus>::leave(std::uint32_t result) {
  emitter_.move(Size::k64, t(0), number(result));
  emitter_.to(emitter_.jump(), leave_);
}

template <class Bus>
void Recompiler<Bus>::way_out(Jump jump, bool goes, std::uint32_t to) {
  ways_out_.push_back({.from = jump, .changed = registers_.changed(), .returns = to, .goes = goes});
}

// ---- instructions ----

template <class Bus>
void Recompiler<Bus>::translate(unsigned word, unsigned behind) {
  Emitter& e = emitter_;
  const Instruction i = cpu_.fetch(4 * word).instruction;
  registers_.next();
  const auto to_register = [&](unsigned index, Math math, Operand a, Operand b) {
    if (index != 0) {
      e.math(math, Width::k32, result(index), a, b);
    }
  };
  const auto set = [&](unsigned index, When when, Operand a, Operand b) {
    if (index != 0) {
      const Operand to = result(index);
      e.compare(Width::k32, a, b, when);
      e.set(to, when);
    }
  };
  const auto shift = [&](Math math) {
    if (i.rd != 0) {
      e.math(Math::kAnd, Width::k32, t(0), source(i.rs), number(31U));
      e.move(Size::k32, t(1), source(i.rt));
      e.math(math, Width::k32, result(i.rd), t(1), t(0));
    }
  };
  const Operand extended = number(extend_immediate(i)), plain = number(i.immediate);
  switch (i.op) {
  case 2:
  case 3:
  case 4:
  case 5:
  case 6:
  case 7:
  case 72:
  case 73:
  case 128:
  case 129:
  case 144:
  case 145:
    branch(i, word);
    break;
  case 8:
  case 9:
    to_register(i.rt, Math::kAdd, source(i.rs), extended);
    break;
  case 10:
    set(i.rt, When::kLess, source(i.rs), extended);
    break;
  case 11:
    set(i.rt, When::kBelow, source(i.rs), extended);
    break;
  case 12:
    to_register(i.rt, Math::kAnd, source(i.rs), plain);
    break;
  case 13:
    to_register(i.rt, Math::kOr, source(i.rs), plain);
    break;
  case 14:
    to_register(i.rt, Math::kXor, source(i.rs), plain);
    break;
  case 15:
    if (i.rt != 0) {
      e.move(Size::k32, result(i.rt), number(i.immediate << 16));
    }
    break;
  case 16:
    if (i.rs == 0) {
      e.move(Size::k64, t(0), pointer(this));
      e.move(Size::k64, t(1), number(i.rd & 15));
      e.move(Size::k64, t(2), number(behind));
      call(reinterpret_cast<const void*>(&read_control), 3);
      if (i.rt != 0) {
        e.move(Size::k32, result(i.rt), t(0));
      }
    } else if (i.rs == 4) {
      e.move(Size::k32, t(2), source(i.rt));
      e.move(Size::kU32, t(2), t(2));
      e.move(Size::k64, t(0), pointer(this));
      e.move(Size::k64, t(1), number(i.rd & 15));
      e.move(Size::k64, t(3), number(behind));
      call(reinterpret_cast<const void*>(&write_control), 4);
    }
    break;
  case 18:
  case 50:
  case 58:
    vector(i);
    break;
  case 32:
  case 33:
  case 35:
  case 36:
  case 37:
  case 39:
    load(i);
    break;
  case 40:
  case 41:
  case 43:
    store(i);
    break;
  case 64:
    to_register(i.rd, Math::kShiftLeft, source(i.rt), number(i.shift));
    break;
  case 66:
    to_register(i.rd, Math::kShiftRight, source(i.rt), number(i.shift));
    break;
  case 67:
    to_register(i.rd, Math::kShiftRightSigned, source(i.rt), number(i.shift));
    break;
  case 68:
    shift(Math::kShiftLeft);
    break;
  case 70:
    shift(Math::kShiftRight);
    break;
  case 71:
    shift(Math::kShiftRightSigned);
    break;
  case 77:
    e.move(Size::k64, t(0), pointer(this));
    call(reinterpret_cast<const void*>(&stop_now), 1);
    break;
  case 96:
  case 97:
    to_register(i.rd, Math::kAdd, source(i.rs), source(i.rt));
    break;
  case 98:
  case 99:
    to_register(i.rd, Math::kSubtract, source(i.rs), source(i.rt));
    break;
  case 100:
    to_register(i.rd, Math::kAnd, source(i.rs), source(i.rt));
    break;
  case 101:
    to_register(i.rd, Math::kOr, source(i.rs), source(i.rt));
    break;
  case 102:
    to_register(i.rd, Math::kXor, source(i.rs), source(i.rt));
    break;
  case 103:
    if (i.rd != 0) {
      e.math(Math::kOr, Width::k32, t(0), source(i.rs), source(i.rt));
      e.math(Math::kXor, Width::k32, result(i.rd), t(0), number(UINT32_MAX));
    }
    break;
  case 106:
    set(i.rd, When::kLess, source(i.rs), source(i.rt));
    break;
  case 107:
    set(i.rd, When::kBelow, source(i.rs), source(i.rt));
    break;
  default:
    break;
  }
}

// Whether it is taken goes to local(8), and where a register leads to local(0), until the delay slot is over.
template <class Bus>
void Recompiler<Bus>::branch(const Instruction& i, unsigned word) {
  Emitter& e = emitter_;
  if (i.op == 72 || i.op == 73) {
    e.math(Math::kAnd, Width::k32, t(0), source(i.rs), number(0xffcU));
    e.move(Size::k32, Emitter::local(0), t(0));
  } else if (!always(i) && !never(i)) {
    const When when = i.op == 4          ? When::kEqual
                      : i.op == 5        ? When::kNotEqual
                      : i.op == 6        ? When::kNotGreater
                      : i.op == 7        ? When::kGreater
                      : (i.op & 1) != 0U ? When::kNotLess
                                         : When::kLess;
    e.compare(Width::k32, source(i.rs), i.op < 6 ? source(i.rt) : number(0U), when);
    e.set(t(0), when);
    e.move(Size::k32, Emitter::local(8), t(0));
  }
  const unsigned link = i.op == 73 ? i.rd : i.op == 3 || i.op >= 144 ? 31 : 0;
  if (link != 0) {
    e.move(Size::k32, result(link), number((word * 4 + 8) & 0xffcU));
  }
}

// To t0, and nothing else of a whole register's 64 bits.
template <class Bus>
void Recompiler<Bus>::data_address(const Instruction& i, std::uint32_t offset) {
  emitter_.math(Math::kAdd, Width::k32, t(0), source(i.rs), number(offset));
  emitter_.math(Math::kAnd, Width::k64, t(0), t(0), number(4095U));
}

template <class Bus>
void Recompiler<Bus>::load(const Instruction& i) {
  if (i.rt == 0) {
    return;
  }
  Emitter& e = emitter_;
  const unsigned bytes = (i.op & 3) == 0 ? 1 : (i.op & 3) == 1 ? 2 : 4;
  data_address(i, extend_immediate(i));
  const Operand to = result(i.rt);
  Slow slow{.value = to, .op = i.op};
  if (bytes != 1) {
    slow.from = e.jump_if(When::kAbove, Width::k32, t(0), number(4096U - bytes));
  }
  e.math(Math::kAdd, Width::k64, t(0), t(0), Emitter::saved(0));
  const Operand place = Emitter::at(t(0), distance(cpu_.state_.data));
  if (bytes == 1) {
    e.move(i.op == 32 ? Size::kS8 : Size::kU8, to, place);
    return;
  }
  if (bytes == 2) {
    e.move(Size::kU16, t(1), place);
    e.turn_bytes(i.op == 33 ? Size::kS16 : Size::kU16, to, t(1));
  } else {
    e.move(Size::k32, t(1), place);
    e.turn_bytes(Size::k32, to, t(1));
  }
  slow.back = e.label();
  slow_.push_back(slow);
}

template <class Bus>
void Recompiler<Bus>::store(const Instruction& i) {
  Emitter& e = emitter_;
  const unsigned bytes = i.op == 40 ? 1 : i.op == 41 ? 2 : 4;
  data_address(i, extend_immediate(i));
  e.move(Size::k32, t(1), source(i.rt));
  Slow slow{.op = i.op};
  if (bytes != 1) {
    slow.from = e.jump_if(When::kAbove, Width::k32, t(0), number(4096U - bytes));
  }
  e.math(Math::kAdd, Width::k64, t(0), t(0), Emitter::saved(0));
  const Operand place = Emitter::at(t(0), distance(cpu_.state_.data));
  if (bytes == 1) {
    e.move(Size::kU8, place, t(1));
    return;
  }
  e.turn_bytes(bytes == 2 ? Size::kU16 : Size::k32, t(1), t(1));
  e.move(bytes == 2 ? Size::kU16 : Size::k32, place, t(1));
  slow.back = e.label();
  slow_.push_back(slow);
}

template <class Bus>
void Recompiler<Bus>::vector(const Instruction& i) {
  Emitter& e = emitter_;
  const auto& keep = [&]() -> const Instruction* {
    instructions_.push_back(i);
    return &instructions_.back();
  };
  if (i.op != 18) {
    static constexpr auto kTransfers = []<std::size_t... n>(std::index_sequence<n...>) {
      return std::array<std::intptr_t (*)(Processor*, const Instruction*, std::intptr_t), 64>{
          &Recompiler::transfer<n / 2, (n & 1) != 0>...};
    }(std::make_index_sequence<64>{});
    e.math(Math::kAdd, Width::k32, t(2), source(i.rs), number(transfer_offset(i)));
    e.move(Size::kU32, t(2), t(2));
    e.move(Size::k64, t(0), Emitter::saved(0));
    e.move(Size::k64, t(1), pointer(keep()));
    call(reinterpret_cast<const void*>(kTransfers[2 * i.rd + (i.op == 58)]), 3);
    return;
  }
  if (i.rs >= 16) {
    static constexpr auto kOperations = []<std::size_t... op>(std::index_sequence<op...>) {
      return std::array<std::intptr_t (*)(Processor*, const Instruction*), 64>{&Recompiler::compute<op>...};
    }(std::make_index_sequence<64>{});
    const auto op = i.immediate & 63;
    if (op != 0x37 && op != 0x3f) {
      e.move(Size::k64, t(0), Emitter::saved(0));
      e.move(Size::k64, t(1), pointer(keep()));
      call(reinterpret_cast<const void*>(kOperations[op]), 2);
    }
    return;
  }
  const unsigned element = (i.immediate >> 7) & 15;
  const auto& lane = cpu_.state_.v[i.rd][element / 2];
  const auto& state_flags = (i.rd & 3) == 0 ? cpu_.state_.vco : (i.rd & 3) == 1 ? cpu_.state_.vcc : cpu_.state_.vce;
  switch (i.rs) {
  case 0:
    if (i.rt == 0) {
      return;
    }
    if ((element & 1) == 0) {
      e.move(Size::kS16, result(i.rt), state(lane));
      return;
    }
    break;
  case 2:
    if (i.rt != 0) {
      e.move(Size::kS16, result(i.rt), state(state_flags));
    }
    return;
  case 4:
    if ((element & 1) == 0) {
      e.move(Size::k32, t(0), source(i.rt));
      e.move(Size::kU16, state(lane), t(0));
      return;
    }
    break;
  case 6:
    e.math(Math::kAnd, Width::k32, t(0), source(i.rt), number((i.rd & 2) != 0 ? 255U : 65535U));
    e.move(Size::kU16, state(state_flags), t(0));
    return;
  default:
    return;
  }
  // Half a lane and half the next.
  registers_.write_back();
  e.move(Size::k64, t(0), Emitter::saved(0));
  e.move(Size::k64, t(1), pointer(keep()));
  call(reinterpret_cast<const void*>(&move_vector), 2);
  if (i.rs == 0) {
    registers_.reload(static_cast<int>(i.rt));
  }
}

// ---- called from the code ----

template <class Bus>
std::intptr_t Recompiler<Bus>::read_control(Recompiler* self, std::intptr_t index, std::intptr_t behind) {
  auto& cpu = self->cpu_;
  cpu.elapsed_ = cpu.budget_ - cpu.left_ - static_cast<unsigned>(behind);
  return static_cast<std::intptr_t>(self->bus_.rsp_read(static_cast<unsigned>(index)));
}

template <class Bus>
std::intptr_t Recompiler<Bus>::write_control(Recompiler* self, std::intptr_t index, std::intptr_t value,
                                             std::intptr_t behind) {
  auto& cpu = self->cpu_;
  cpu.elapsed_ = cpu.budget_ - cpu.left_ - static_cast<unsigned>(behind);
  self->bus_.rsp_write(static_cast<unsigned>(index), static_cast<std::uint32_t>(value));
  return 0;
}

template <class Bus>
std::intptr_t Recompiler<Bus>::stop_now(Recompiler* self) {
  self->bus_.rsp_break();
  return 0;
}

template <class Bus>
std::intptr_t Recompiler<Bus>::load_slowly(Processor* cpu, std::intptr_t address, std::intptr_t op) {
  const auto from = static_cast<std::uint32_t>(address);
  if (op == 33 || op == 37) {
    const auto value = cpu->load(from, 2);
    return static_cast<std::intptr_t>(op == 33 ? Processor::extend(value, 0x8000) : value);
  }
  return static_cast<std::intptr_t>(cpu->load(from, 4));
}

template <class Bus>
std::intptr_t Recompiler<Bus>::store_slowly(Processor* cpu, std::intptr_t address, std::intptr_t op,
                                            std::intptr_t value) {
  cpu->store(static_cast<std::uint32_t>(address), static_cast<std::uint32_t>(value), op == 41 ? 2 : 4);
  return 0;
}

template <class Bus>
std::intptr_t Recompiler<Bus>::move_vector(Processor* cpu, const Instruction* instruction) {
  cpu->cop2(*instruction);
  return 0;
}

template <class Bus>
template <unsigned op>
std::intptr_t Recompiler<Bus>::compute(Processor* cpu, const Instruction* instruction) {
  cpu->operate<op>(*instruction);
  return 0;
}

template <class Bus>
template <unsigned kind, bool writing>
std::intptr_t Recompiler<Bus>::transfer(Processor* cpu, const Instruction* instruction, std::intptr_t address) {
  cpu->move_bytes<kind, writing>(*instruction, static_cast<std::uint32_t>(address));
  return 0;
}

} // namespace vitrine::devices::rsp
