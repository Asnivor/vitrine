// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The recompiler's code: included by ppc603.h.

#pragma once

namespace vitrine::devices {

template <class Link>
Ppc603Recompiler<Link>::Ppc603Recompiler(Cpu& cpu)
    : cpu_(cpu), registers_(emitter_, places_), pages_(kCodePages, nullptr) {
  for (std::size_t index = 0; index < cpu.gpr_.size(); ++index) {
    places_[index] = distance(cpu.gpr_[index]);
  }
  places_[kCr] = distance(cpu.cr_);
  places_[kLr] = distance(cpu.lr_);
  places_[kCtr] = distance(cpu.ctr_);
  places_[kCarry] = distance(cpu.carry_);
  ways_out_.reserve(kMostWaysOut);
  if (memory_.available()) {
    make_frame();
  }
}

// ---- running ----

template <class Link>
void Ppc603Recompiler<Link>::run() {
  Cpu& cpu = cpu_;
  if ((cpu.pc_ & 0xFFFFF000) != cpu.fetch_page_ && !cpu.fetch_page()) {
    cpu.pc_ = cpu.next_;
    return;
  }
  if (cpu.fetch_host_ == nullptr) {
    cpu.step();
    return;
  }
  const std::uint64_t key = cpu.fetch_page_ | (cpu.fetch_cached_ ? 1U : 0U) | (cpu.hid0_ & (Cpu::kIce | Cpu::kDce)) >> 8;
  typename Pages::Page* page = pages_.find(cpu.fetch_host_);
  if (page == nullptr || page->key != key) {
    if (page != nullptr) {
      seen_.fill({}); // some may lead to the page as it was
    }
    page = pages_.take(cpu.fetch_host_, key);
    if (page == nullptr) {
      drop_all();
      page = pages_.take(cpu.fetch_host_, key);
    }
  }
  seen_[Cpu::place(cpu.pc_)] = {cpu.fetch_context_ | cpu.pc_ >> 12, page};
  const void*& entry = page->entries[cpu.pc_ >> 2 & 0x3FF];
  if (entry == missing_) {
    const void* code = compile(*page);
    if (code == nullptr) { // no more room
      drop_all();
      page = pages_.take(cpu.fetch_host_, key);
      seen_[Cpu::place(cpu.pc_)] = {cpu.fetch_context_ | cpu.pc_ >> 12, page};
      code = compile(*page);
      if (code == nullptr) {
        cpu.step();
        return;
      }
    }
    page->entries[cpu.pc_ >> 2 & 0x3FF] = code;
  }
  changed_ = false;
  switch (enter_(&cpu, page->entries[cpu.pc_ >> 2 & 0x3FF])) {
  case kStep:
    cpu.step();
    break;
  case kNear: {
    // An access to memory may have put the limit off, and then there is room for blocks again.
    const std::uint64_t limit = cpu.limit_;
    while (cpu.clocks_ < cpu.limit_ && cpu.limit_ == limit) {
      cpu.step();
    }
    break;
  }
  default:
    break;
  }
}

// An instruction by the interpreter's own function. Whether the block may go on: 0 if not.
template <class Link>
std::intptr_t Ppc603Recompiler<Link>::one(Cpu* cpu, std::intptr_t word, std::intptr_t pc, std::intptr_t rest) {
  cpu->pc_ = static_cast<std::uint32_t>(pc);
  cpu->next_ = cpu->pc_ + 4;
  ++cpu->clocks_;
  cpu->execute(static_cast<std::uint32_t>(word));
  if (rest >= 0 && cpu->next_ == cpu->pc_ + 4 && cpu->clocks_ + static_cast<std::uint64_t>(rest) < cpu->limit_ &&
      !cpu->recompiler_->changed_) {
    return 1;
  }
  cpu->pc_ = cpu->next_;
  return 0;
}
template <class Link>
std::intptr_t Ppc603Recompiler<Link>::fetch_miss(Cpu* cpu, std::intptr_t physical) {
  cpu->fetch_line(static_cast<std::uint32_t>(physical));
  return cpu->clocks_ + kMostClocks < cpu->limit_ ? kDone : kLate;
}
template <class Link>
std::intptr_t Ppc603Recompiler<Link>::data_miss(Cpu* cpu, std::intptr_t physical, std::intptr_t write) {
  cpu->data_line(static_cast<std::uint32_t>(physical), write != 0);
  return cpu->clocks_ + kMostClocks < cpu->limit_ ? kDone : kLate;
}

// ---- the pieces that all blocks share ----

template <class Link>
void Ppc603Recompiler<Link>::make_frame() {
  Emitter& e = emitter_;
  e.begin(true);
  e.go(Emitter::saved(1));
  const Label missing = e.label();
  e.move(Size::k64, Emitter::scratch(0), Emitter::number(kNext));
  const Label leave = e.label();
  e.leave();
  const auto enter = recompiler::as_frame(e.finish(memory_));
  if (enter == nullptr) {
    return;
  }
  leave_ = e.address_of(leave);
  missing_ = e.address_of(missing);
  for (const bool write : {false, true}) {
    for (const unsigned bytes : {1U, 2U, 4U}) {
      const void* const code = make_access(bytes, write);
      if (code == nullptr) {
        return;
      }
      access_[write ? 1 : 0][bytes] = code;
    }
  }
  crossing_ = make_crossing();
  if (crossing_ == nullptr) {
    return;
  }
  memory_.keep();
  pages_ = Pages(kCodePages, missing_);
  enter_ = enter;
}

// To pc in another page, if fetch_page() would find its translation, and does what that does.
template <class Link>
const void* Ppc603Recompiler<Link>::make_crossing() {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const Operand t1 = Emitter::scratch(1);
  const Operand t2 = Emitter::scratch(2);
  const Operand t3 = Emitter::scratch(3);
  const Operand t4 = Emitter::scratch(4);
  static_assert(sizeof(Seen) == 16);
  e.begin();
  e.move(Size::kU32, t0, state(cpu_.pc_));
  e.math(Math::kShiftRight, Width::k64, t1, t0, number(12));
  e.math(Math::kOr, Width::k64, t2, t1, state(cpu_.fetch_context_));
  e.math(Math::kAnd, Width::k64, t1, t1, number(Cpu::kTranslations - 1));
  e.math(Math::kShiftLeft, Width::k64, t3, t1, number(5));
  e.math(Math::kAdd, Width::k64, t3, t3, Emitter::saved(0));
  const auto& known = cpu_.fetches_[0];
  const auto member = [&](const auto& of_first) { return Emitter::at(t3, distance(of_first)); };
  Emitter::to(e.jump_if(When::kNotEqual, Width::k64, t2, member(known.tag)), missing_);
  e.move(Size::k64, t4, Emitter::number(reinterpret_cast<std::intptr_t>(seen_.data())));
  e.math(Math::kShiftLeft, Width::k64, t1, t1, number(4));
  e.math(Math::kAdd, Width::k64, t4, t4, t1);
  Emitter::to(e.jump_if(When::kNotEqual, Width::k64, t2, Emitter::at(t4, 0)), missing_);
  // It counts as used.
  e.math(Math::kXor, Width::k32, t1, member(known.set), number(0xFFFFFFFF));
  e.math(Math::kAnd, Width::k32, t1, t1, state(cpu_.fetch_tlb_.oldest));
  e.math(Math::kOr, Width::k32, t1, t1, member(known.oldest));
  e.move(Size::k32, state(cpu_.fetch_tlb_.oldest), t1);
  e.math(Math::kAnd, Width::k32, t1, t0, number(0xFFFFF000));
  e.move(Size::k32, state(cpu_.fetch_page_), t1);
  e.move(Size::k64, t1, member(known.host));
  e.move(Size::k64, state(cpu_.fetch_host_), t1);
  e.move(Size::k32, t1, member(known.physical));
  e.move(Size::k32, state(cpu_.fetch_physical_), t1);
  e.move(Size::kU8, t1, member(known.cached));
  e.move(Size::kU8, state(cpu_.fetch_cached_), t1);
  e.move(Size::k64, t4, Emitter::at(t4, offsetof(Seen, page)));
  e.math(Math::kAdd, Width::k64, t4, t4, number(offsetof(typename Pages::Page, entries)));
  e.math(Math::kShiftRight, Width::k64, t0, t0, number(2));
  e.math(Math::kAnd, Width::k64, t0, t0, number(Pages::kPlaces - 1));
  e.go(Emitter::at(t4, t0, 3));
  return e.finish(memory_);
}

// Memory by an address in the first scratch register, as Ppc603::load() and store() do it when they know the page. The
// value comes back in the first, or is in the fifth. The second has the outcome.
template <class Link>
const void* Ppc603Recompiler<Link>::make_access(unsigned bytes, bool write) {
  Emitter& e = emitter_;
  const Operand value = Emitter::scratch(0);
  const Operand t1 = Emitter::scratch(1);
  const Operand t2 = Emitter::scratch(2);
  const Operand t3 = Emitter::scratch(3);
  const Operand stored = Emitter::scratch(4);
  const Operand back = Emitter::scratch(5);
  const Operand t6 = Emitter::scratch(6);
  const auto& known = write ? cpu_.stores_ : cpu_.loads_;
  using Translation = typename Cpu::Translation;
  static_assert(sizeof(Translation) == 32);
  const auto member = [&](const auto& of_first) { return Emitter::at(t1, distance(of_first)); };

  e.begin();
  e.enter_near(back);
  e.move(Size::kU32, value, value);
  Jump crooked; // over the page's end
  if (bytes > 1) {
    e.math(Math::kAnd, Width::k64, t1, value, number(0xFFF));
    crooked = e.jump_if(When::kAbove, Width::k64, t1, number(0x1000 - bytes));
  }
  // The translation for this page, if it is the last one that had this place.
  e.math(Math::kShiftRight, Width::k64, t1, value, number(12));
  e.math(Math::kOr, Width::k64, t2, t1, state(cpu_.context_));
  e.math(Math::kAnd, Width::k64, t1, t1, number(Cpu::kTranslations - 1));
  e.math(Math::kShiftLeft, Width::k64, t1, t1, number(5));
  e.math(Math::kAdd, Width::k64, t1, t1, Emitter::saved(0));
  const Jump unknown = e.jump_if(When::kNotEqual, Width::k64, t2, member(known[0].tag));
  // It counts as used.
  e.move(Size::k32, t2, member(known[0].set));
  const Jump by_block = e.jump_if(When::kEqual, Width::k32, t2, number(0));
  e.math(Math::kXor, Width::k32, t2, t2, number(0xFFFFFFFF));
  e.math(Math::kAnd, Width::k32, t2, t2, state(cpu_.data_tlb_.oldest));
  e.math(Math::kOr, Width::k32, t2, t2, member(known[0].oldest));
  e.move(Size::k32, state(cpu_.data_tlb_.oldest), t2);
  e.here(by_block);
  e.math(Math::kAnd, Width::k64, t3, value, number(0xFFF));
  e.move(Size::k32, t2, member(known[0].physical));
  e.math(Math::kOr, Width::k32, t2, t2, t3);
  e.math(Math::kAdd, Width::k64, value, t3, member(known[0].host));
  e.move(Size::k64, t6, number(kDone));
  e.move(Size::kU8, t3, member(known[0].cached));
  const Jump uncached = e.jump_if(When::kEqual, Width::k32, t3, number(0));

  // The line in the cache: t1 has its set's tags, t6 which was used last, t3 what its tag would be.
  auto& cache = cpu_.data_cache_;
  e.math(Math::kShiftRight, Width::k32, t6, t2, number(5));
  e.math(Math::kAnd, Width::k32, t6, t6, number(127));
  e.move(Size::kU32, t6, t6);
  e.math(Math::kAdd, Width::k64, t6, t6, Emitter::saved(0));
  e.math(Math::kAnd, Width::k32, t1, t2, number(127 << 5));
  e.math(Math::kShiftRight, Width::k32, t1, t1, number(2));
  e.move(Size::kU32, t1, t1);
  e.math(Math::kAdd, Width::k64, t1, t1, Emitter::saved(0));
  e.math(Math::kAnd, Width::k32, t3, t2, number(0xFFFFFFE0));
  e.math(Math::kOr, Width::k32, t3, t3, number(write ? 3 : 1));
  std::array<Jump, 2> done{};
  for (std::size_t way = 0; way < 2; ++way) {
    const Operand line = member(cache.lines[0][way]);
    const Operand oldest = Emitter::at(t6, distance(cache.oldest[0]));
    if (write) {
      // Bit 1 may be there or not, and is afterwards.
      e.math(Math::kOr, Width::k32, t2, line, number(2));
      const Jump other = e.jump_if(When::kNotEqual, Width::k32, t2, t3);
      e.move(Size::k32, line, t3);
      e.move(Size::kU8, oldest, number(way ^ 1));
      done[way] = e.jump();
      e.here(other);
    } else {
      e.math(Math::kAnd, Width::k32, t2, line, number(0xFFFFFFFD));
      const Jump other = e.jump_if(When::kNotEqual, Width::k32, t2, t3);
      e.move(Size::kU8, oldest, number(way ^ 1));
      done[way] = e.jump();
      e.here(other);
    }
  }
  // It isn't there.
  e.move(Size::k64, Emitter::local(0), value);
  e.move(Size::k64, Emitter::local(8), stored);
  e.move(Size::k64, Emitter::local(16), back);
  e.math(Math::kAnd, Width::k32, t1, t3, number(0xFFFFFFE0));
  e.move(Size::kU32, t1, t1);
  e.move(Size::k64, value, Emitter::saved(0));
  e.move(Size::k64, t2, number(write ? 1 : 0));
  e.call(reinterpret_cast<const void*>(&data_miss), 3);
  e.move(Size::k64, t6, value);
  e.move(Size::k64, value, Emitter::local(0));
  e.move(Size::k64, stored, Emitter::local(8));
  e.move(Size::k64, back, Emitter::local(16));
  const Jump filled = e.jump();
  e.here(uncached);
  e.math(Math::kAdd, Width::k64, state(cpu_.clocks_), state(cpu_.clocks_), number(cpu_.timing_.single));
  e.math(Math::kAdd, Width::k64, t2, state(cpu_.clocks_), number(kMostClocks));
  const Jump in_time = e.jump_if(When::kBelow, Width::k64, t2, state(cpu_.limit_));
  e.move(Size::k64, t6, number(kLate));
  const Jump late = e.jump();

  e.here(done[0]);
  e.here(done[1]);
  e.move(Size::k64, t6, number(kDone));
  const Label access = e.label();
  e.to(filled, access);
  e.to(in_time, access);
  e.to(late, access);
  const Operand memory = Emitter::at(value, 0);
  if (write) {
    if (bytes == 4) {
      e.turn_bytes(Size::k32, stored, stored);
      e.move(Size::k32, memory, stored);
    } else if (bytes == 2) {
      e.turn_bytes(Size::kU16, stored, stored);
      e.move(Size::kU16, memory, stored);
    } else {
      e.move(Size::kU8, memory, stored);
    }
  } else if (bytes == 4) {
    e.move(Size::k32, value, memory);
    e.turn_bytes(Size::k32, value, value);
  } else if (bytes == 2) {
    e.move(Size::kU16, value, memory);
    e.turn_bytes(Size::kU16, value, value);
  } else {
    e.move(Size::kU8, value, memory);
  }
  e.move(Size::k64, t1, t6);
  e.leave_near(back);

  if (bytes > 1) {
    e.here(crooked);
  }
  e.here(unknown);
  e.move(Size::k64, t1, number(kNotDone));
  e.leave_near(back);
  return e.finish(memory_);
}

// ---- one block ----

template <class Link>
bool Ppc603Recompiler<Link>::ends_block(Op op, std::uint32_t word) {
  switch (op) {
  case Op::kB:
  case Op::kSc:
  case Op::kRfi:
  case Op::kMtmsr:
  case Op::kMtsr:
  case Op::kMtsrin:
  case Op::kTlbie:
  case Op::kTlbld:
  case Op::kTlbli:
  case Op::kIllegal:
  case Op::kCount:
    return true;
  case Op::kBc:
  case Op::kBclr:
    return (word >> 21 & 0x14) == 0x14; // always taken
  case Op::kBcctr:
    return (word >> 21 & 0x10) != 0;
  case Op::kMtspr: {
    const std::uint32_t special = (word >> 6 & 0x3E0) | (word >> 16 & 31);
    return by_interpreter(op, word) && special != 22; // the decrementer changes only when the next event is
  }
  default:
    return false;
  }
}

// What isn't worth an own translation, or has none yet.
template <class Link>
bool Ppc603Recompiler<Link>::by_interpreter(Op op, std::uint32_t word) {
  const std::uint32_t special = (word >> 6 & 0x3E0) | (word >> 16 & 31);
  switch (op) {
  case Op::kMullw:
    return (word & 0x400) != 0;
  case Op::kMfspr:
  case Op::kMtspr:
    switch (special) {
    case 1:
    case 8:
    case 9:
    case 18:
    case 19:
    case 26:
    case 27:
    case 272:
    case 273:
    case 274:
    case 275:
      return false;
    default:
      return true;
    }
  case Op::kSubfc:
  case Op::kSubf:
  case Op::kNeg:
  case Op::kSubfe:
  case Op::kSubfze:
  case Op::kSubfme:
  case Op::kAddc:
  case Op::kAdde:
  case Op::kAddze:
  case Op::kAddme:
  case Op::kAdd:
  case Op::kMulli:
  case Op::kSubfic:
  case Op::kCmpli:
  case Op::kCmpi:
  case Op::kCmp:
  case Op::kCmpl:
  case Op::kAddic:
  case Op::kAddicRc:
  case Op::kAddi:
  case Op::kAddis:
  case Op::kOri:
  case Op::kOris:
  case Op::kXori:
  case Op::kXoris:
  case Op::kAndiRc:
  case Op::kAndisRc:
  case Op::kRlwimi:
  case Op::kRlwinm:
  case Op::kRlwnm:
  case Op::kMulhwu:
  case Op::kMulhw:
  case Op::kSlw:
  case Op::kSrw:
  case Op::kSraw:
  case Op::kSrawi:
  case Op::kCntlzw:
  case Op::kAnd:
  case Op::kAndc:
  case Op::kNor:
  case Op::kEqv:
  case Op::kXor:
  case Op::kOrc:
  case Op::kOr:
  case Op::kNand:
  case Op::kExtsh:
  case Op::kExtsb:
  case Op::kB:
  case Op::kBc:
  case Op::kBclr:
  case Op::kBcctr:
  case Op::kMcrf:
  case Op::kCrnor:
  case Op::kCrandc:
  case Op::kCrxor:
  case Op::kCrnand:
  case Op::kCrand:
  case Op::kCreqv:
  case Op::kCrorc:
  case Op::kCror:
  case Op::kMfcr:
  case Op::kMtcrf:
  case Op::kIsync:
  case Op::kSync:
  case Op::kEieio:
  case Op::kDcbt:
  case Op::kLwz:
  case Op::kLwzu:
  case Op::kLbz:
  case Op::kLbzu:
  case Op::kLhz:
  case Op::kLhzu:
  case Op::kLha:
  case Op::kLhau:
  case Op::kStw:
  case Op::kStwu:
  case Op::kStb:
  case Op::kStbu:
  case Op::kSth:
  case Op::kSthu:
  case Op::kLwzx:
  case Op::kLwzux:
  case Op::kLbzx:
  case Op::kLbzux:
  case Op::kLhzx:
  case Op::kLhzux:
  case Op::kLhax:
  case Op::kLhaux:
  case Op::kStwx:
  case Op::kStwux:
  case Op::kStbx:
  case Op::kStbux:
  case Op::kSthx:
  case Op::kSthux:
  case Op::kLwbrx:
  case Op::kStwbrx:
  case Op::kLhbrx:
  case Op::kSthbrx:
    return false;
  default:
    return true;
  }
}

template <class Link>
const void* Ppc603Recompiler<Link>::compile(typename Pages::Page& page) {
  Emitter& e = emitter_;
  const std::uint8_t* const host = cpu_.fetch_host_;
  const std::uint32_t start = cpu_.pc_;
  page_ = &page;
  physical_ = cpu_.fetch_physical_;
  clocks_ = 0;
  open_ = true;
  ways_out_.clear();

  // The instructions first, and how long they may take from one that the interpreter does to the next.
  const std::uint32_t most = std::min(kMostInstructions, (0x1000 - (start & 0xFFF)) / 4);
  const bool data_cache = (cpu_.hid0_ & Cpu::kDce) != 0;
  struct Item {
    std::uint32_t word = 0;
    Op op = Op::kIllegal;
    bool interpreted = false;
    std::uint32_t before = 0; // the clocks to it from the last look at them, without what the caches add
  };
  std::array<Item, kMostInstructions + 1> items;
  std::uint32_t count = 0;
  std::uint32_t so_far = 0;
  const bool fetches_cached = (cpu_.hid0_ & Cpu::kIce) != 0 && cpu_.fetch_cached_;
  const auto fetch_time = [&](std::uint32_t pc) {
    return !fetches_cached && (count == 0 || (pc & (kLine - 1)) == 0) ? cpu_.timing_.single : 0;
  };
  while (count < most) {
    const std::uint32_t pc = start + count * 4;
    Item& item = items[count];
    item.word = ppc::read_big<std::uint32_t>(host + (pc & 0xFFC));
    item.op = cpu_.decode_(item.word);
    const bool memory = item.op >= Op::kLwz && item.op <= Op::kStfiwx;
    item.interpreted = by_interpreter(item.op, item.word) || (memory && !data_cache);
    item.before = so_far;
    so_far = item.interpreted ? 0 : so_far + fetch_time(pc) + own_clocks(item.op);
    ++count;
    if (ends_block(item.op, item.word) || so_far > kMostClocks / 2) {
      break;
    }
  }
  // The look at the clock before instruction `from`: until the last one that is reached without another.
  const auto stretch = [&](std::uint32_t from) {
    std::uint32_t last = from;
    while (last + 1 < count && !items[last].interpreted) {
      ++last;
    }
    return items[last].before - items[from].before;
  };

  e.begin();
  registers_.begin();
  e.move(Size::k64, Emitter::scratch(0), number(kNear));
  e.math(Math::kAdd, Width::k64, Emitter::scratch(1), state(cpu_.clocks_), number(stretch(0)));
  Emitter::to(e.jump_if(When::kNotBelow, Width::k64, Emitter::scratch(1), state(cpu_.limit_)), leave_);

  for (std::uint32_t index = 0; index < count; ++index) {
    const Item& item = items[index];
    pc_ = start + index * 4;
    registers_.next();
    if (index == 0 || (pc_ & (kLine - 1)) == 0) {
      fetch_line(item.word, index == 0);
    }
    const bool last = index + 1 == count;
    if (item.interpreted) {
      interpret(item.word, last ? 0 : stretch(index + 1), last || ends_block(item.op, item.word));
      open_ = open_ && !ends_block(item.op, item.word);
      continue;
    }
    translate(item.op, item.word);
  }
  if (open_) {
    go_to(start + count * 4);
  }
  registers_.forget(); // each way out knows what it has to write back
  for (const WayOut& way : ways_out_) {
    write_way_out(way);
  }
  const void* const code = e.finish(memory_);
  if (code != nullptr) {
    if (!has_code(host)) {
      // From now on, what is written to this page must go through store_slow(), which looks.
      for (auto& known : cpu_.stores_) {
        if (known.host == host) {
          known.tag = ~std::uint64_t{0};
        }
      }
    }
    Pages::mark(page, start >> 2 & 0x3FF, count);
  }
  return code;
}

template <class Link>
void Ppc603Recompiler<Link>::add_clocks(std::uint32_t clocks) {
  if (clocks != 0) {
    emitter_.math(Math::kAdd, Width::k64, state(cpu_.clocks_), state(cpu_.clocks_), number(clocks));
  }
}

template <class Link>
typename Ppc603Recompiler<Link>::WayOut& Ppc603Recompiler<Link>::way_out(typename WayOut::Kind kind, Jump jump,
                                                                         std::uint32_t pc) {
  return ways_out_.emplace_back(
      WayOut{.kind = kind, .from = jump, .changed = registers_.changed(), .pc = pc, .clocks = clocks_});
}

template <class Link>
void Ppc603Recompiler<Link>::write_way_out(const WayOut& way) {
  Emitter& e = emitter_;
  e.here(way.from);
  switch (way.kind) {
  case WayOut::Kind::kFetchMiss:
    e.move(Size::k64, Emitter::scratch(0), Emitter::saved(0));
    e.move(Size::k64, Emitter::scratch(1), Emitter::number(physical_ | (way.pc & 0xFE0)));
    e.call(reinterpret_cast<const void*>(&fetch_miss), 2);
    e.to(e.jump_if(When::kEqual, Width::k64, Emitter::scratch(0), number(kDone)), way.back);
    // No time for more than the instruction itself.
    registers_.write_back(way.changed);
    add_clocks(way.clocks);
    call_one(way.word, way.pc, -1);
    Emitter::to(e.jump(), leave_);
    break;
  case WayOut::Kind::kBranch:
    registers_.write_back(way.changed);
    clocks_ = way.clocks;
    pc_ = page_->key & 0xFFFFF000;
    go_to(way.pc);
    break;
  case WayOut::Kind::kAccess: {
    registers_.write_back(way.changed);
    const Jump late = e.jump_if(When::kEqual, Width::k64, Emitter::scratch(1), number(kLate));
    interpret_and_go_on(way);
    e.here(late);
    finish_late(way);
    break;
  }
  case WayOut::Kind::kInterpret:
    registers_.write_back(way.changed);
    interpret_and_go_on(way);
    break;
  }
}

// The interpreter does an instruction, with all registers in the state, and another block may follow at once.
template <class Link>
void Ppc603Recompiler<Link>::interpret_and_go_on(const WayOut& way) {
  add_clocks(way.clocks);
  call_one(way.word, way.pc, 0);
  Emitter::to(emitter_.jump_if(When::kEqual, Width::k64, Emitter::scratch(0), number(kNext)), leave_);
  clocks_ = 0;
  pc_ = way.pc;
  go_to(way.pc + 4);
}

// The rest of an instruction whose access took long, with all registers in the state; then the block is left.
template <class Link>
void Ppc603Recompiler<Link>::finish_late(const WayOut& way) {
  Emitter& e = emitter_;
  const Operand t2 = Emitter::scratch(2);
  if (way.update) {
    if (way.indexed) {
      e.move(Size::k32, t2, state(cpu_.gpr_[static_cast<std::size_t>(b(way.word))]));
    } else {
      e.move(Size::k32, t2, number(static_cast<std::uint32_t>(static_cast<std::int16_t>(way.word & 0xFFFF))));
    }
    const Operand ra = state(cpu_.gpr_[static_cast<std::size_t>(a(way.word))]);
    if (a(way.word) != 0) {
      e.math(Math::kAdd, Width::k32, t2, t2, ra);
    }
    e.move(Size::k32, ra, t2);
  }
  if (way.loaded >= 0) {
    load_value(Emitter::scratch(3), way.bytes, way.extend, way.turned);
    e.move(Size::k32, state(cpu_.gpr_[static_cast<std::size_t>(way.loaded)]), Emitter::scratch(3));
  }
  add_clocks(way.clocks + way.own);
  e.move(Size::k32, state(cpu_.pc_), number(way.pc + 4));
  e.move(Size::k64, Emitter::scratch(0), number(kNext));
  Emitter::to(e.jump(), leave_);
}

// What Ppc603::fetch() does when it comes to another line.
template <class Link>
void Ppc603Recompiler<Link>::fetch_line(std::uint32_t word, bool first) {
  Emitter& e = emitter_;
  const std::uint32_t line = physical_ | (pc_ & 0xFE0);
  Jump same;
  if (first) {
    same = e.jump_if(When::kEqual, Width::k32, state(cpu_.fetch_line_), number(line));
  }
  e.move(Size::k32, state(cpu_.fetch_line_), number(line));
  if ((cpu_.hid0_ & Cpu::kIce) == 0 || !cpu_.fetch_cached_) {
    add_clocks(cpu_.timing_.single);
  } else {
    const std::size_t set = line >> 5 & 127;
    auto& cache = cpu_.fetch_cache_;
    const Jump other = e.jump_if(When::kNotEqual, Width::k32, state(cache.lines[set][0]), number(line | 1));
    e.move(Size::kU8, state(cache.oldest[set]), number(1));
    const Jump done = e.jump();
    e.here(other);
    way_out(WayOut::Kind::kFetchMiss,
            e.jump_if(When::kNotEqual, Width::k32, state(cache.lines[set][1]), number(line | 1)), pc_)
        .word = word;
    e.move(Size::kU8, state(cache.oldest[set]), number(0));
    e.here(done);
    ways_out_.back().back = e.label();
  }
  if (first) {
    e.here(same);
  }
}

template <class Link>
void Ppc603Recompiler<Link>::interpret(std::uint32_t word, std::uint32_t rest, bool last) {
  Emitter& e = emitter_;
  registers_.write_back();
  registers_.forget();
  add_clocks(clocks_);
  clocks_ = 0;
  call_one(word, pc_, last ? -1 : static_cast<std::intptr_t>(rest));
  if (last) {
    Emitter::to(e.jump(), leave_); // it gives 0, which is kNext
    open_ = false;
  } else {
    Emitter::to(e.jump_if(When::kEqual, Width::k64, Emitter::scratch(0), number(kNext)), leave_);
  }
}

template <class Link>
void Ppc603Recompiler<Link>::call_one(std::uint32_t word, std::uint32_t pc, std::intptr_t rest) {
  Emitter& e = emitter_;
  e.move(Size::k64, Emitter::scratch(0), Emitter::saved(0));
  e.move(Size::k64, Emitter::scratch(1), Emitter::number(word));
  e.move(Size::k64, Emitter::scratch(2), Emitter::number(pc));
  e.move(Size::k64, Emitter::scratch(3), Emitter::number(rest));
  e.call(reinterpret_cast<const void*>(&one), 4);
}

// ---- branches ----

// All registers must have been written back.
template <class Link>
void Ppc603Recompiler<Link>::go_to(std::uint32_t target) {
  Emitter& e = emitter_;
  registers_.write_back();
  add_clocks(clocks_);
  e.move(Size::k32, state(cpu_.pc_), number(target));
  if (((target ^ pc_) & 0xFFFFF000) == 0) {
    e.go(Emitter::address(&page_->entries[target >> 2 & 0x3FF]));
  } else {
    Emitter::to(e.jump(), crossing_);
  }
}
template <class Link>
void Ppc603Recompiler<Link>::go_to_register(Operand target) {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const Operand t1 = Emitter::scratch(1);
  e.math(Math::kAnd, Width::k32, t0, target, number(0xFFFFFFFC));
  registers_.write_back();
  add_clocks(clocks_);
  e.move(Size::k32, state(cpu_.pc_), t0);
  e.math(Math::kAnd, Width::k32, t1, t0, number(0xFFFFF000));
  Emitter::to(e.jump_if(When::kNotEqual, Width::k32, t1, number(pc_ & 0xFFFFF000)), crossing_);
  e.math(Math::kAnd, Width::k32, t0, t0, number(0xFFC));
  e.move(Size::kU32, t0, t0);
  e.move(Size::k64, t1, Emitter::number(reinterpret_cast<std::intptr_t>(page_->entries.data())));
  e.go(Emitter::at(t1, t0, 1));
}

// Jumps if the branch isn't taken; `always` if it is in any case, without a jump.
template <class Link>
recompiler::Jump Ppc603Recompiler<Link>::condition(std::uint32_t word, bool count, bool& always) {
  Emitter& e = emitter_;
  const std::uint32_t bo = word >> 21 & 31;
  const bool counts = count && (bo & 4) == 0;
  const bool tests = (bo & 16) == 0;
  always = !counts && !tests;
  if (always) {
    return {};
  }
  const Operand t0 = Emitter::scratch(0);
  const Operand t1 = Emitter::scratch(1);
  const std::uint32_t bit = 0x80000000U >> (word >> 16 & 31);
  const Operand cr = tests ? registers_.read(kCr) : Operand{};
  if (counts) {
    const Operand ctr = registers_.change(kCtr);
    const When stays = (bo & 2) != 0 ? When::kNotEqual : When::kEqual;
    if (!tests) {
      e.math(Math::kSubtract, Width::k32, ctr, ctr, number(1), stays);
      return e.jump_if(stays);
    }
    e.math(Math::kSubtract, Width::k32, ctr, ctr, number(1), stays);
    e.set(t0, stays);
    e.test(Math::kAnd, Width::k32, cr, number(bit), When::kEqual);
    e.set(t1, (bo & 8) != 0 ? When::kEqual : When::kNotEqual);
    e.math(Math::kOr, Width::k32, t0, t0, t1, When::kNotEqual);
    return e.jump_if(When::kNotEqual);
  }
  e.test(Math::kAnd, Width::k32, cr, number(bit), When::kEqual);
  return e.jump_if((bo & 8) != 0 ? When::kEqual : When::kNotEqual);
}

template <class Link>
void Ppc603Recompiler<Link>::branch(std::uint32_t word) {
  Emitter& e = emitter_;
  const std::uint32_t to = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(word))) & ~3U;
  const std::uint32_t target = (word & 2) != 0 ? to : pc_ + to;
  if ((word & 1) != 0) {
    const Operand lr = registers_.write(kLr);
    e.move(Size::k32, lr, number(pc_ + 4));
  }
  bool always = false;
  const Jump not_taken = condition(word, true, always);
  if (always) {
    go_to(target);
    open_ = false;
    return;
  }
  way_out(WayOut::Kind::kBranch, e.jump(), target);
  e.here(not_taken);
}

template <class Link>
void Ppc603Recompiler<Link>::branch_to_register(Op op, std::uint32_t word) {
  Emitter& e = emitter_;
  const bool by_count = op == Op::kBcctr;
  // The target in a register that lasts, before the link register changes; ctr is counted down before it is used.
  const Operand from = registers_.read(by_count ? kCtr : kLr);
  const Operand target = Emitter::scratch(2);
  if (!by_count) {
    e.move(Size::k32, target, from);
  }
  bool always = false;
  Operand lr{};
  if ((word & 1) != 0) {
    lr = registers_.write(kLr);
    e.move(Size::k32, lr, number(pc_ + 4));
  }
  const Jump not_taken = condition(word, !by_count, always);
  const Cache::Changed changed = registers_.changed();
  if (always) {
    go_to_register(by_count ? from : target);
    open_ = false;
    return;
  }
  // Taken: a way out of its own, here.
  {
    const Operand t0 = Emitter::scratch(0);
    const Operand t1 = Emitter::scratch(1);
    e.math(Math::kAnd, Width::k32, t0, by_count ? from : target, number(0xFFFFFFFC));
    registers_.write_back(changed);
    add_clocks(clocks_);
    e.move(Size::k32, state(cpu_.pc_), t0);
    e.math(Math::kAnd, Width::k32, t1, t0, number(0xFFFFF000));
    Emitter::to(e.jump_if(When::kNotEqual, Width::k32, t1, number(pc_ & 0xFFFFF000)), crossing_);
    e.math(Math::kAnd, Width::k32, t0, t0, number(0xFFC));
    e.move(Size::kU32, t0, t0);
    e.move(Size::k64, t1, Emitter::number(reinterpret_cast<std::intptr_t>(page_->entries.data())));
    e.go(Emitter::at(t1, t0, 1));
  }
  e.here(not_taken);
}

// ---- integers ----

template <class Link>
void Ppc603Recompiler<Link>::compare(int field, Operand a, Operand b, bool is_signed) {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const Operand t1 = Emitter::scratch(1);
  const Operand t2 = Emitter::scratch(2);
  const Operand t3 = Emitter::scratch(3);
  const Operand cr = registers_.change(kCr);
  const auto shift = static_cast<std::uint32_t>(28 - 4 * field);
  const When below = is_signed ? When::kLess : When::kBelow;
  e.move(Size::k32, t1, number(4U << shift));
  e.move(Size::k32, t2, number(8U << shift));
  e.move(Size::k32, t3, number(2U << shift));
  e.compare(Width::k32, a, b, below);
  e.select(below, t1, t2, t1);
  e.select(When::kEqual, t1, t3, t1);
  e.move(Size::k32, t0, state(cpu_.xer_));
  e.math(Math::kShiftRight, Width::k32, t0, t0, number(31));
  if (shift != 0) {
    e.math(Math::kShiftLeft, Width::k32, t0, t0, number(shift));
  }
  e.math(Math::kOr, Width::k32, t1, t1, t0);
  e.math(Math::kAnd, Width::k32, cr, cr, number(~(15U << shift)));
  e.math(Math::kOr, Width::k32, cr, cr, t1);
}

// rD = (rA or its complement) + (rB or a number) + (the carry or a number).
template <class Link>
void Ppc603Recompiler<Link>::add(std::uint32_t word, bool invert, bool use_b, std::uint32_t second, bool carry_in,
                                 std::uint32_t one_more, bool carry) {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const Operand t1 = Emitter::scratch(1);
  const Operand ra = registers_.read(a(word));
  const Operand rb = use_b ? registers_.read(b(word)) : number(second);
  const bool overflow = (word >> 26) == 31 && (word & 0x400) != 0;
  const Operand t2 = Emitter::scratch(2);
  const Operand t3 = Emitter::scratch(3);
  if (overflow) { // the result may take the place of one of them
    e.move(Size::k32, t2, ra);
    if (invert) {
      e.math(Math::kXor, Width::k32, t2, t2, number(0xFFFFFFFF));
    }
    e.move(Size::k32, t3, rb);
  }
  // Both have the same sign, and the result has the other.
  const auto keep_overflow = [&](Operand rd) {
    if (!overflow) {
      return;
    }
    e.math(Math::kXor, Width::k32, t2, t2, rd);
    e.math(Math::kXor, Width::k32, t3, t3, rd);
    e.math(Math::kAnd, Width::k32, t2, t2, t3);
    e.math(Math::kAnd, Width::k32, t2, t2, number(0x80000000));
    e.math(Math::kOr, Width::k32, state(cpu_.xer_), state(cpu_.xer_), t2);
    e.math(Math::kShiftRight, Width::k32, t2, t2, number(1));
    e.move(Size::k32, state(cpu_.overflow_), t2);
  };
  if (!carry && !carry_in) {
    const Operand rd = registers_.write(d(word));
    if (!invert) {
      e.math(Math::kAdd, Width::k32, rd, ra, rb);
    } else if (use_b) {
      e.math(Math::kSubtract, Width::k32, rd, rb, ra);
    } else { // the complement is what is missing to minus one
      e.math(Math::kSubtract, Width::k32, rd, number(second + one_more - 1), ra);
    }
    keep_overflow(rd);
    if ((word & 1) != 0) {
      record(rd);
    }
    return;
  }
  // With 64 bits the carry is the one above.
  if (invert) {
    e.math(Math::kXor, Width::k32, t0, ra, number(0xFFFFFFFF));
    e.move(Size::kU32, t0, t0);
  } else {
    e.move(Size::kU32, t0, ra);
  }
  if (use_b) {
    e.move(Size::kU32, t1, rb);
    e.math(Math::kAdd, Width::k64, t0, t0, t1);
  } else if (second != 0) {
    e.math(Math::kAdd, Width::k64, t0, t0, Emitter::number(static_cast<std::intptr_t>(second)));
  }
  if (carry_in) {
    e.math(Math::kShiftRight, Width::k32, t1, registers_.read(kCarry), number(29));
    e.move(Size::kU32, t1, t1);
    e.math(Math::kAdd, Width::k64, t0, t0, t1);
  } else if (one_more != 0) {
    e.math(Math::kAdd, Width::k64, t0, t0, number(one_more));
  }
  const Operand rd = registers_.write(d(word));
  const Operand out = registers_.write(kCarry);
  e.move(Size::k32, rd, t0);
  e.math(Math::kShiftRight, Width::k64, t0, t0, number(32));
  e.math(Math::kShiftLeft, Width::k32, out, t0, number(29));
  keep_overflow(rd);
  if ((word & 1) != 0) {
    record(rd);
  }
}

template <class Link>
void Ppc603Recompiler<Link>::rotate(Op op, std::uint32_t word) {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const Operand t3 = Emitter::scratch(3);
  const std::uint32_t mask = Cpu::mask(word);
  const Operand rs = registers_.read(d(word));
  if (op == Op::kRlwnm) {
    const Operand rb = registers_.read(b(word));
    e.math(Math::kAnd, Width::k32, t3, rb, number(31));
    e.math(Math::kRotateLeft, Width::k32, t0, rs, t3);
  } else if (b(word) != 0) {
    e.math(Math::kRotateLeft, Width::k32, t0, rs, number(static_cast<std::uint32_t>(b(word))));
  } else {
    e.move(Size::k32, t0, rs);
  }
  if (mask != 0xFFFFFFFF) {
    e.math(Math::kAnd, Width::k32, t0, t0, number(mask));
  }
  Operand ra;
  if (op == Op::kRlwimi) {
    ra = registers_.change(a(word));
    e.math(Math::kAnd, Width::k32, ra, ra, number(~mask));
    e.math(Math::kOr, Width::k32, ra, ra, t0);
  } else {
    ra = registers_.write(a(word));
    e.move(Size::k32, ra, t0);
  }
  if ((word & 1) != 0) {
    record(ra);
  }
}

template <class Link>
void Ppc603Recompiler<Link>::shift(Op op, std::uint32_t word) {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const Operand t1 = Emitter::scratch(1);
  const Operand t3 = Emitter::scratch(3);
  const Operand rs = registers_.read(d(word));
  if (op == Op::kSrawi) {
    const auto count = static_cast<std::uint32_t>(b(word));
    e.move(Size::k32, t0, rs);
    const Operand ra = registers_.write(a(word));
    const Operand carry = registers_.write(kCarry);
    // The carry: something was lost, and the value is below zero.
    e.math(Math::kAnd, Width::k32, t1, t0, number((1U << count) - 1), When::kNotEqual);
    e.set(t1, When::kNotEqual);
    e.math(Math::kShiftRight, Width::k32, t3, t0, number(31));
    e.math(Math::kAnd, Width::k32, t1, t1, t3);
    e.math(Math::kShiftLeft, Width::k32, carry, t1, number(29));
    e.math(Math::kShiftRightSigned, Width::k32, ra, t0, number(count));
    if ((word & 1) != 0) {
      record(ra);
    }
    return;
  }
  const Operand rb = registers_.read(b(word));
  e.math(Math::kAnd, Width::k32, t3, rb, number(63));
  if (op == Op::kSraw) {
    // As 64 bits, of which the lower half takes what is lost. A count above 31 needs nothing else.
    const Operand t2 = Emitter::scratch(2);
    e.move(Size::kS32, t0, rs);
    e.math(Math::kShiftLeft, Width::k64, t0, t0, number(32));
    e.move(Size::kU32, t3, t3);
    e.move(Size::k32, t1, rs);
    const Operand ra = registers_.write(a(word));
    const Operand carry = registers_.write(kCarry);
    e.math(Math::kShiftRightSigned, Width::k64, t0, t0, t3);
    e.math(Math::kShiftRight, Width::k64, t2, t0, number(32));
    e.math(Math::kShiftRight, Width::k32, t1, t1, number(31));
    e.move(Size::k32, ra, t2);
    e.test(Math::kSubtract, Width::k32, t0, number(0), When::kNotEqual);
    e.set(t0, When::kNotEqual);
    e.math(Math::kAnd, Width::k32, t0, t0, t1);
    e.math(Math::kShiftLeft, Width::k32, carry, t0, number(29));
    if ((word & 1) != 0) {
      record(ra);
    }
    return;
  }
  // As 64 bits: with a count up to 63 the lower half is right.
  e.move(Size::kU32, t0, rs);
  e.move(Size::kU32, t3, t3);
  e.math(op == Op::kSlw ? Math::kShiftLeft : Math::kShiftRight, Width::k64, t0, t0, t3);
  const Operand ra = registers_.write(a(word));
  e.move(Size::k32, ra, t0);
  if ((word & 1) != 0) {
    record(ra);
  }
}

template <class Link>
void Ppc603Recompiler<Link>::bits(Op op, std::uint32_t word) {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const Operand ones = number(0xFFFFFFFF);
  const Operand rs = registers_.read(d(word));
  const Operand rb = registers_.read(b(word));
  const Operand ra = registers_.write(a(word));
  const auto plain = [&](Math math, bool invert_b, bool invert_result) {
    Operand second = rb;
    if (invert_b) {
      e.math(Math::kXor, Width::k32, t0, rb, ones);
      second = t0;
    }
    e.math(math, Width::k32, ra, rs, second);
    if (invert_result) {
      e.math(Math::kXor, Width::k32, ra, ra, ones);
    }
  };
  switch (op) {
  case Op::kAnd:
    plain(Math::kAnd, false, false);
    break;
  case Op::kAndc:
    plain(Math::kAnd, true, false);
    break;
  case Op::kNand:
    plain(Math::kAnd, false, true);
    break;
  case Op::kOr:
    if (rs.kind == rb.kind) {
      e.move(Size::k32, ra, rs);
    } else {
      plain(Math::kOr, false, false);
    }
    break;
  case Op::kOrc:
    plain(Math::kOr, true, false);
    break;
  case Op::kNor:
    plain(Math::kOr, false, true);
    break;
  case Op::kXor:
    plain(Math::kXor, false, false);
    break;
  default: // kEqv
    plain(Math::kXor, false, true);
    break;
  }
  if ((word & 1) != 0) {
    record(ra);
  }
}

template <class Link>
void Ppc603Recompiler<Link>::condition_bits(Op op, std::uint32_t word) {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const Operand t1 = Emitter::scratch(1);
  const Operand cr = registers_.change(kCr);
  const auto fetch = [&](Operand to, std::uint32_t bit) {
    e.math(Math::kShiftRight, Width::k32, to, cr, number(31 - bit));
  };
  fetch(t0, word >> 16 & 31);
  fetch(t1, word >> 11 & 31);
  const bool invert_second = op == Op::kCrandc || op == Op::kCrorc;
  const bool invert = op == Op::kCrnor || op == Op::kCrnand || op == Op::kCreqv;
  const Math math = op == Op::kCrand || op == Op::kCrnand || op == Op::kCrandc ? Math::kAnd
                    : op == Op::kCrxor || op == Op::kCreqv                     ? Math::kXor
                                                                               : Math::kOr;
  if (invert_second) {
    e.math(Math::kXor, Width::k32, t1, t1, number(1));
  }
  e.math(math, Width::k32, t0, t0, t1);
  if (invert) {
    e.math(Math::kXor, Width::k32, t0, t0, number(1));
  }
  const std::uint32_t to = 31 - (word >> 21 & 31);
  e.math(Math::kAnd, Width::k32, t0, t0, number(1));
  e.math(Math::kShiftLeft, Width::k32, t0, t0, number(to));
  e.math(Math::kAnd, Width::k32, cr, cr, number(~(1U << to)));
  e.math(Math::kOr, Width::k32, cr, cr, t0);
}

template <class Link>
void Ppc603Recompiler<Link>::move_special(Op op, std::uint32_t word) {
  Emitter& e = emitter_;
  const Operand t0 = Emitter::scratch(0);
  const std::uint32_t special = (word >> 6 & 0x3E0) | (word >> 16 & 31);
  const bool reads = op == Op::kMfspr;
  if (special == 8 || special == 9) {
    const int guest = special == 8 ? kLr : kCtr;
    const Operand from = registers_.read(reads ? guest : d(word));
    e.move(Size::k32, registers_.write(reads ? d(word) : guest), from);
    return;
  }
  if (special == 1) { // three parts of XER
    if (reads) {
      e.math(Math::kOr, Width::k32, t0, state(cpu_.xer_), state(cpu_.overflow_));
      e.math(Math::kOr, Width::k32, t0, t0, registers_.read(kCarry));
      e.move(Size::k32, registers_.write(d(word)), t0);
      return;
    }
    const Operand from = registers_.read(d(word));
    e.math(Math::kAnd, Width::k32, t0, from, number(Cpu::kSo | 0x7F));
    e.move(Size::k32, state(cpu_.xer_), t0);
    e.math(Math::kAnd, Width::k32, t0, from, number(Cpu::kOv));
    e.move(Size::k32, state(cpu_.overflow_), t0);
    e.math(Math::kAnd, Width::k32, registers_.write(kCarry), from, number(Cpu::kCa));
    return;
  }
  // The system's own. For a program it is an error.
  e.test(Math::kAnd, Width::k32, state(cpu_.msr_), number(Cpu::kPr), When::kNotEqual);
  way_out(WayOut::Kind::kInterpret, e.jump_if(When::kNotEqual), pc_).word = word;
  const Operand place = special == 18   ? state(cpu_.dsisr_)
                        : special == 19 ? state(cpu_.dar_)
                        : special == 26 ? state(cpu_.srr0_)
                        : special == 27 ? state(cpu_.srr1_)
                                        : state(cpu_.sprg_[special & 3]);
  if (reads) {
    e.move(Size::k32, registers_.write(d(word)), place);
  } else if (special == 26) {
    e.math(Math::kAnd, Width::k32, t0, registers_.read(d(word)), number(0xFFFFFFFC));
    e.move(Size::k32, place, t0);
  } else {
    e.move(Size::k32, place, registers_.read(d(word)));
  }
}

// ---- memory ----

template <class Link>
void Ppc603Recompiler<Link>::make_address(std::uint32_t word, bool indexed) {
  Emitter& e = emitter_;
  const Operand address = Emitter::scratch(0);
  const Operand more = indexed ? registers_.read(b(word))
                               : number(static_cast<std::uint32_t>(static_cast<std::int16_t>(word & 0xFFFF)));
  if (a(word) == 0) {
    e.move(Size::k32, address, more);
  } else {
    e.math(Math::kAdd, Width::k32, address, registers_.read(a(word)), more);
  }
}

template <class Link>
void Ppc603Recompiler<Link>::load(std::uint32_t word, unsigned bytes, bool indexed, bool update, bool extend,
                                  bool turned, std::uint32_t own) {
  Emitter& e = emitter_;
  const Operand value = Emitter::scratch(0);
  make_address(word, indexed);
  e.call_near(access_[0][bytes]);
  const Jump rare = e.jump_if(When::kNotEqual, Width::k64, Emitter::scratch(1), number(kDone));
  WayOut& way = way_out(WayOut::Kind::kAccess, rare, pc_);
  way.word = word;
  way.own = own;
  way.loaded = d(word);
  way.bytes = static_cast<std::uint8_t>(bytes);
  way.update = update;
  way.indexed = indexed;
  way.extend = extend;
  way.turned = turned;
  if (update) {
    // The address again: the one that was used is gone.
    e.move(Size::k32, Emitter::scratch(4), value);
    const Operand more = indexed ? registers_.read(b(word))
                                 : number(static_cast<std::uint32_t>(static_cast<std::int16_t>(word & 0xFFFF)));
    const Operand ra = registers_.change(a(word));
    if (a(word) == 0) {
      e.move(Size::k32, ra, more);
    } else {
      e.math(Math::kAdd, Width::k32, ra, ra, more);
    }
    e.move(Size::k32, value, Emitter::scratch(4));
  }
  load_value(registers_.write(d(word)), bytes, extend, turned);
}

// What was read, as the register gets it.
template <class Link>
void Ppc603Recompiler<Link>::load_value(Operand rd, unsigned bytes, bool extend, bool turned) {
  const Operand value = Emitter::scratch(0);
  if (turned) {
    emitter_.turn_bytes(bytes == 4 ? Size::k32 : Size::kU16, rd, value);
  } else {
    emitter_.move(extend ? Size::kS16 : Size::k32, rd, value);
  }
}

template <class Link>
void Ppc603Recompiler<Link>::store(std::uint32_t word, unsigned bytes, bool indexed, bool update, bool turned,
                                   std::uint32_t own) {
  Emitter& e = emitter_;
  const Operand value = Emitter::scratch(4);
  const Operand rs = registers_.read(d(word));
  if (turned) {
    e.turn_bytes(bytes == 4 ? Size::k32 : Size::kU16, value, rs);
  } else {
    e.move(Size::k32, value, rs);
  }
  make_address(word, indexed);
  e.call_near(access_[1][bytes]);
  const Jump rare = e.jump_if(When::kNotEqual, Width::k64, Emitter::scratch(1), number(kDone));
  WayOut& way = way_out(WayOut::Kind::kAccess, rare, pc_);
  way.word = word;
  way.own = own;
  way.update = update;
  way.indexed = indexed;
  if (update) {
    const Operand more = indexed ? registers_.read(b(word))
                                 : number(static_cast<std::uint32_t>(static_cast<std::int16_t>(word & 0xFFFF)));
    const Operand ra = registers_.change(a(word));
    if (a(word) == 0) {
      e.move(Size::k32, ra, more);
    } else {
      e.math(Math::kAdd, Width::k32, ra, ra, more);
    }
  }
}

// ---- which is which ----

template <class Link>
void Ppc603Recompiler<Link>::translate(Op op, std::uint32_t w) {
  Emitter& e = emitter_;
  const std::uint32_t before = clocks_;
  const std::uint32_t own = own_clocks(op);
  clocks_ += own;
  const std::uint32_t low = w & 0xFFFF;
  const auto extended = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(low)));
  const auto read = [&](int index) { return registers_.read(index); };
  const auto with_number = [&](Math math, std::uint32_t value) { // rA = rS and a number
    const Operand rs = read(d(w));
    const Operand ra = registers_.write(a(w));
    e.math(math, Width::k32, ra, rs, number(value));
    return ra;
  };
  const auto based = [&](std::uint32_t value) { // rD = (rA or nothing) and a number
    if (a(w) == 0) {
      const Operand rd = registers_.write(d(w));
      e.move(Size::k32, rd, number(value));
    } else {
      const Operand ra = read(a(w));
      const Operand rd = registers_.write(d(w));
      e.math(Math::kAdd, Width::k32, rd, ra, number(value));
    }
  };
  const auto memory = [&] { clocks_ = before; }; // an access that can't be done here is done again, from its beginning
  const auto after = [&] { clocks_ = before + own; };
  const auto loads = [&](unsigned bytes, bool indexed, bool update, bool extend) {
    memory();
    load(w, bytes, indexed, update, extend, false, own);
    after();
  };
  const auto stores = [&](unsigned bytes, bool indexed, bool update) {
    memory();
    store(w, bytes, indexed, update, false, own);
    after();
  };
  switch (op) {
  case Op::kMulli: {
    const Operand ra = read(a(w));
    const Operand rd = registers_.write(d(w));
    e.math(Math::kMultiply, Width::k32, rd, ra, number(extended));
    break;
  }
  case Op::kSubfic:
    add(w & ~1U, true, false, extended, false, 1, true);
    break;
  case Op::kCmpli:
    compare(static_cast<int>(w >> 23 & 7), read(a(w)), number(low), false);
    break;
  case Op::kCmpi:
    compare(static_cast<int>(w >> 23 & 7), read(a(w)), number(extended), true);
    break;
  case Op::kCmp:
  case Op::kCmpl: {
    const Operand ra = read(a(w));
    compare(static_cast<int>(w >> 23 & 7), ra, read(b(w)), op == Op::kCmp);
    break;
  }
  case Op::kAddic:
  case Op::kAddicRc:
    add(op == Op::kAddicRc ? w | 1 : w & ~1U, false, false, extended, false, 0, true);
    break;
  case Op::kAddi:
    based(extended);
    break;
  case Op::kAddis:
    based(w << 16);
    break;
  case Op::kOri:
    with_number(Math::kOr, low);
    break;
  case Op::kOris:
    with_number(Math::kOr, w << 16);
    break;
  case Op::kXori:
    with_number(Math::kXor, low);
    break;
  case Op::kXoris:
    with_number(Math::kXor, w << 16);
    break;
  case Op::kAndiRc:
    record(with_number(Math::kAnd, low));
    break;
  case Op::kAndisRc:
    record(with_number(Math::kAnd, w << 16));
    break;
  case Op::kRlwimi:
  case Op::kRlwinm:
  case Op::kRlwnm:
    rotate(op, w);
    break;

  case Op::kSubfc:
    add(w, true, true, 0, false, 1, true);
    break;
  case Op::kSubf:
    add(w, true, true, 0, false, 1, false);
    break;
  case Op::kNeg:
    add(w, true, false, 0, false, 1, false);
    break;
  case Op::kSubfe:
    add(w, true, true, 0, true, 0, true);
    break;
  case Op::kSubfze:
    add(w, true, false, 0, true, 0, true);
    break;
  case Op::kSubfme:
    add(w, true, false, 0xFFFFFFFF, true, 0, true);
    break;
  case Op::kAddc:
    add(w, false, true, 0, false, 0, true);
    break;
  case Op::kAdde:
    add(w, false, true, 0, true, 0, true);
    break;
  case Op::kAddze:
    add(w, false, false, 0, true, 0, true);
    break;
  case Op::kAddme:
    add(w, false, false, 0xFFFFFFFF, true, 0, true);
    break;
  case Op::kAdd:
    add(w, false, true, 0, false, 0, false);
    break;
  case Op::kMullw:
  case Op::kMulhw:
  case Op::kMulhwu: {
    const Operand ra = read(a(w));
    const Operand rb = read(b(w));
    const Operand rd = registers_.write(d(w));
    if (op == Op::kMullw) {
      e.math(Math::kMultiply, Width::k32, rd, ra, rb);
    } else {
      e.high_product(op == Op::kMulhw, rd, ra, rb);
    }
    if ((w & 1) != 0) {
      record(rd);
    }
    break;
  }

  case Op::kSlw:
  case Op::kSrw:
  case Op::kSraw:
  case Op::kSrawi:
    shift(op, w);
    break;
  case Op::kCntlzw:
  case Op::kExtsh:
  case Op::kExtsb: {
    const Operand rs = read(d(w));
    const Operand ra = registers_.write(a(w));
    if (op == Op::kCntlzw) {
      e.leading_zeros(ra, rs);
    } else {
      e.move(op == Op::kExtsh ? Size::kS16 : Size::kS8, ra, rs);
    }
    if ((w & 1) != 0) {
      record(ra);
    }
    break;
  }
  case Op::kAnd:
  case Op::kAndc:
  case Op::kNor:
  case Op::kEqv:
  case Op::kXor:
  case Op::kOrc:
  case Op::kOr:
  case Op::kNand:
    bits(op, w);
    break;

  case Op::kB: {
    const std::uint32_t to = static_cast<std::uint32_t>(static_cast<std::int32_t>(w << 6) >> 6) & ~3U;
    if ((w & 1) != 0) {
      const Operand lr = registers_.write(kLr);
      e.move(Size::k32, lr, number(pc_ + 4));
    }
    go_to((w & 2) != 0 ? to : pc_ + to);
    open_ = false;
    break;
  }
  case Op::kBc:
    branch(w);
    break;
  case Op::kBclr:
  case Op::kBcctr:
    branch_to_register(op, w);
    break;

  case Op::kMcrf: {
    const Operand cr = registers_.change(kCr);
    const Operand t0 = Emitter::scratch(0);
    const std::uint32_t to = 28 - 4 * (w >> 23 & 7);
    e.math(Math::kShiftRight, Width::k32, t0, cr, number(28 - 4 * (w >> 18 & 7)));
    e.math(Math::kAnd, Width::k32, t0, t0, number(15));
    e.math(Math::kShiftLeft, Width::k32, t0, t0, number(to));
    e.math(Math::kAnd, Width::k32, cr, cr, number(~(15U << to)));
    e.math(Math::kOr, Width::k32, cr, cr, t0);
    break;
  }
  case Op::kCrnor:
  case Op::kCrandc:
  case Op::kCrxor:
  case Op::kCrnand:
  case Op::kCrand:
  case Op::kCreqv:
  case Op::kCrorc:
  case Op::kCror:
    condition_bits(op, w);
    break;
  case Op::kMfcr: {
    const Operand cr = read(kCr);
    e.move(Size::k32, registers_.write(d(w)), cr);
    break;
  }
  case Op::kMtcrf: {
    std::uint32_t fields = 0;
    for (std::uint32_t i = 0; i < 8; ++i) {
      fields |= (w >> (12 + i) & 1) != 0 ? 0xFU << (4 * i) : 0;
    }
    const Operand t0 = Emitter::scratch(0);
    const Operand rs = read(d(w));
    const Operand cr = registers_.change(kCr);
    e.math(Math::kAnd, Width::k32, t0, rs, number(fields));
    e.math(Math::kAnd, Width::k32, cr, cr, number(~fields));
    e.math(Math::kOr, Width::k32, cr, cr, t0);
    break;
  }
  case Op::kMfspr:
  case Op::kMtspr:
    clocks_ = before;
    move_special(op, w);
    clocks_ = before + own;
    break;
  case Op::kIsync:
  case Op::kSync:
  case Op::kEieio:
  case Op::kDcbt:
    break;

  case Op::kLwz:
    loads(4, false, false, false);
    break;
  case Op::kLwzu:
    loads(4, false, true, false);
    break;
  case Op::kLbz:
    loads(1, false, false, false);
    break;
  case Op::kLbzu:
    loads(1, false, true, false);
    break;
  case Op::kLhz:
    loads(2, false, false, false);
    break;
  case Op::kLhzu:
    loads(2, false, true, false);
    break;
  case Op::kLha:
    loads(2, false, false, true);
    break;
  case Op::kLhau:
    loads(2, false, true, true);
    break;
  case Op::kLwzx:
    loads(4, true, false, false);
    break;
  case Op::kLwzux:
    loads(4, true, true, false);
    break;
  case Op::kLbzx:
    loads(1, true, false, false);
    break;
  case Op::kLbzux:
    loads(1, true, true, false);
    break;
  case Op::kLhzx:
    loads(2, true, false, false);
    break;
  case Op::kLhzux:
    loads(2, true, true, false);
    break;
  case Op::kLhax:
    loads(2, true, false, true);
    break;
  case Op::kLhaux:
    loads(2, true, true, true);
    break;
  case Op::kStw:
    stores(4, false, false);
    break;
  case Op::kStwu:
    stores(4, false, true);
    break;
  case Op::kStb:
    stores(1, false, false);
    break;
  case Op::kStbu:
    stores(1, false, true);
    break;
  case Op::kSth:
    stores(2, false, false);
    break;
  case Op::kSthu:
    stores(2, false, true);
    break;
  case Op::kStwx:
    stores(4, true, false);
    break;
  case Op::kStwux:
    stores(4, true, true);
    break;
  case Op::kStbx:
    stores(1, true, false);
    break;
  case Op::kStbux:
    stores(1, true, true);
    break;
  case Op::kSthx:
    stores(2, true, false);
    break;
  case Op::kSthux:
    stores(2, true, true);
    break;
  case Op::kLwbrx:
  case Op::kLhbrx:
    memory();
    load(w, op == Op::kLwbrx ? 4 : 2, true, false, false, true, own);
    after();
    break;
  case Op::kStwbrx:
  case Op::kSthbrx:
    memory();
    store(w, op == Op::kStwbrx ? 4 : 2, true, false, true, own);
    after();
    break;
  default: // by_interpreter() has the others
    break;
  }
}

} // namespace vitrine::devices
