// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 ares/n64/cpu
// (ISC, licenses/ares-ISC.txt)

#pragma once

#ifdef _MSC_VER
#include <intrin.h>
#endif

namespace vitrine::devices {

namespace vr4300 {

// The upper half of a product of 128 bits.
[[nodiscard]] inline std::uint64_t high_product(std::uint64_t a, std::uint64_t b) {
#ifdef _MSC_VER
  return __umulh(a, b);
#else
  __extension__ using Wide = unsigned __int128;
  return static_cast<std::uint64_t>(static_cast<Wide>(a) * b >> 64);
#endif
}
[[nodiscard]] inline std::uint64_t high_product_signed(std::uint64_t a, std::uint64_t b) {
  return high_product(a, b) - (a >> 63 != 0 ? b : 0) - (b >> 63 != 0 ? a : 0);
}
// Shifts the sign in.
[[nodiscard]] constexpr std::uint64_t shift_signed(std::uint64_t value, unsigned by) {
  return static_cast<std::uint64_t>(static_cast<std::int64_t>(value) >> by);
}

} // namespace vr4300

// Resets, interrupts and time

template <class Link>
void Vr4300<Link>::power_on() {
  clocks_ = 0;
  reset();
  // n64-systemtest startup notes and the COP0Cause and LL_LLD_SC_SCD
  // hardware captures. Some of these bits vary between power cycles.
  system_[kCause] = 0xb000007c;
  system_[kLinked] = 0xffffffff;
  system_[kBadAddress] = UINT64_MAX;
  system_[kEpc] = UINT64_MAX;
  system_[kErrorEpc] = UINT64_MAX;
  system_[kContext] = 0x007ffff0;
  // The TLB contents at power-on are unspecified. Zeroing all tags
  // spuriously matches page zero and takes the invalid-entry vector.
  // Give each invalid pair a distinct tag in unmapped KSEG0 so the
  // first unmapped user access takes refill (ExceptionTLBReadMiss).
  for (std::size_t i = 0; i < table_.size(); ++i) {
    table_[i].high = 0xc00000ff80000000ull + i * 0x2000;
  }
}

template <class Link>
void Vr4300<Link>::reset() {
  r_.fill(0);
  f_.fill(0);
  system_.fill(0);
  table_.fill({});
  code_tags_.fill(0);
  data_tags_.fill(0);
  data_dirty_.fill(0);
  code_.fill(0);
  data_.fill(0);
  lo_ = hi_ = last_written_ = latch2_ = 0;
  control_ = 0;
  linked_ = hung_ = false;
  system_[kStatus] = kErl | 0xFF00 | kSoftReset | kBootVectors | kAllFloats | kUse0 | kUse1;
  system_[kConfig] = 0x7006E460;
  system_[kRevision] = 0x0B22;
  go_to(0xFFFFFFFFBFC00000u);
  refresh_mode();
  forget_pages();
  set_half_count(0);
}

template <class Link>
void Vr4300<Link>::nmi() {
  system_[kErrorEpc] = pc_;
  system_[kStatus] = (system_[kStatus] & ~std::uint64_t{kShutdown | kSoftReset}) | kBootVectors | kErl;
  hung_ = false;
  go_to(0xFFFFFFFFBFC00000u);
  refresh_mode();
}

template <class Link>
void Vr4300<Link>::run(std::uint64_t until) {
  target_ = until;
  while (clocks_ < target_) {
    if (hung_) {
      clocks_ = target_;
      return;
    }
    if (clocks_ >= timer_at_) {
      system_[kCause] |= kTimerPending;
      timer_at_ += kCountMask + 1;
    }
    if (wants_interrupt()) {
      ++clocks_;
      exception(kInterrupt);
      continue;
    }
    limit_ = std::min(target_, timer_at_);
    if (recompiler_ != nullptr) {
      do {
        recompiler_->run();
      } while (clocks_ < limit_);
    } else {
      do {
        step();
      } while (clocks_ < limit_);
    }
  }
}

template <class Link>
void Vr4300<Link>::step() {
  Physical from;
  if (!translate<Access::kFetch>(pc_, 3, from)) {
    ++clocks_;
    return;
  }
  ++clocks_;
  const std::uint32_t address = from.address ^ (little_ ? 4u : 0u);
  const std::uint32_t op =
      from.cached ? code_line(pc_, address)[address >> 2 & 7] : static_cast<std::uint32_t>(link_.read(address, 4));
  next_ = after_;
  after_ += 4;
  next_delay_ = false;
  execute(op);
  pc_ = next_;
  delay_ = next_delay_;
}

template <class Link>
void Vr4300<Link>::exception(Code code, unsigned coprocessor, bool miss) {
  const std::uint64_t status = system_[kStatus];
  std::uint32_t offset = 0x180;
  std::uint64_t cause = system_[kCause] & ~std::uint64_t{0x3000007C};
  cause |= std::uint64_t{code} << 2 | std::uint64_t{coprocessor} << 28;
  if ((status & kExl) == 0) {
    if (miss) {
      offset = wide_ ? 0x080 : 0x000;
    }
    system_[kEpc] = delay_ ? pc_ - 4 : pc_;
    cause = delay_ ? cause | 0x80000000u : cause & 0x7FFFFFFFu;
    system_[kStatus] = status | kExl;
  }
  system_[kCause] = cause;
  go_to(((status & kBootVectors) != 0 ? 0xFFFFFFFFBFC00200u : 0xFFFFFFFF80000000u) + offset);
  refresh_mode();
}

// Addresses

template <class Link>
void Vr4300<Link>::refresh_mode() {
  const std::uint64_t status = system_[kStatus];
  const unsigned bits = (status & (kExl | kErl)) != 0 ? 0u : static_cast<unsigned>(status >> 3 & 3);
  const bool big = (system_[kConfig] & 0x8000) != 0;
  switch (bits) {
  case 0:
    mode_ = Mode::kKernel;
    wide_ = (status & kKernelWide) != 0;
    break;
  case 1:
    mode_ = Mode::kSupervisor;
    wide_ = (status & kSupervisorWide) != 0;
    break;
  default:
    mode_ = Mode::kUser;
    wide_ = (status & kUserWide) != 0;
    break;
  }
  little_ = big == (mode_ == Mode::kUser && (status & kReverse) != 0);
  const std::uint32_t context = static_cast<std::uint32_t>(mode_) | (wide_ ? 4u : 0u) | (little_ ? 8u : 0u) |
                                ((system_[kConfig] & 7) == 2 ? 16u : 0u) |
                                static_cast<std::uint32_t>(status & (kUse1 | kAllFloats));
  if (context != context_) {
    context_ = context;
    if (recompiler_ != nullptr) {
      recompiler_->forget_lines();
    }
  }
}

template <class Link>
typename Vr4300<Link>::Segment Vr4300<Link>::segment(std::uint64_t address) const {
  // Configured as not cached, which is what 2 means, the first segment is like the second.
  const Segment first = (system_[kConfig] & 7) == 2 ? Segment::kDirect : Segment::kCached;
  if (!wide_ || address >= 0xFFFFFFFF80000000u) {
    if (address < 0x80000000u) {
      return Segment::kMapped;
    }
    if (address < 0xFFFFFFFF80000000u) {
      return Segment::kNone;
    }
    const auto part = static_cast<unsigned>(address >> 29 & 3);
    if (mode_ == Mode::kKernel) {
      return part == 0 ? first : part == 1 ? Segment::kDirect : Segment::kMapped;
    }
    return mode_ == Mode::kSupervisor && part == 2 ? Segment::kMapped : Segment::kNone;
  }
  const auto region = static_cast<unsigned>(address >> 62);
  const std::uint64_t rest = address & 0x3FFFFFFFFFFFFFFFu;
  switch (region) {
  case 0:
    return rest <= 0xFFFFFFFFFFu ? Segment::kMapped : Segment::kNone;
  case 1:
    return mode_ != Mode::kUser && rest <= 0xFFFFFFFFFFu ? Segment::kMapped : Segment::kNone;
  case 2:
    if (mode_ != Mode::kKernel || (rest & 0x07FFFFFF00000000u) != 0) {
      return Segment::kNone;
    }
    return (rest >> 59) == 2 ? Segment::kDirectWide : Segment::kCachedWide;
  default:
    return mode_ == Mode::kKernel && rest <= 0xFF7FFFFFFFu ? Segment::kMapped : Segment::kNone;
  }
}

template <class Link>
void Vr4300<Link>::note_address(std::uint64_t address) {
  system_[kBadAddress] = address;
  system_[kEntryHi] = (system_[kEntryHi] & 0xFF) | (address & 0xC00000FFFFFFE000u);
  system_[kContext] = (system_[kContext] & ~std::uint64_t{0x7FFFF0}) | (address >> 13 & 0x7FFFF) << 4;
  system_[kExtendedContext] =
      (system_[kExtendedContext] & 0xFFFFFFFE00000000u) | address >> 62 << 31 | (address >> 13 & 0x7FFFFFF) << 4;
}

template <class Link>
bool Vr4300<Link>::address_error(std::uint64_t address, bool store) {
  note_address(address);
  exception(store ? kStoreAddress : kLoadAddress);
  return false;
}

template <class Link>
template <typename Vr4300<Link>::Access kAccess>
bool Vr4300<Link>::translate(std::uint64_t address, std::uint32_t align, Physical& to) {
  constexpr bool kIsStore = kAccess == Access::kStore;
  if ((address & align) != 0) [[unlikely]] {
    ++clocks_;
    return address_error(address, kIsStore);
  }
  switch (segment(address)) {
  case Segment::kMapped:
    return mapped<kAccess>(address, to);
  case Segment::kCached:
    to = {.address = static_cast<std::uint32_t>(address) & 0x1FFFFFFF, .cached = true};
    return true;
  case Segment::kDirect:
    to = {.address = static_cast<std::uint32_t>(address) & 0x1FFFFFFF, .cached = false};
    return true;
  case Segment::kCachedWide:
    to = {.address = static_cast<std::uint32_t>(address), .cached = true};
    return true;
  case Segment::kDirectWide:
    to = {.address = static_cast<std::uint32_t>(address), .cached = false};
    return true;
  case Segment::kNone:
    break;
  }
  return address_error(address, kIsStore);
}

template <class Link>
bool Vr4300<Link>::matches(const Entry& entry, std::uint64_t address) const {
  const std::uint64_t mask = 0xC00000FFFFFFE000u & ~std::uint64_t{entry.mask};
  if (((address ^ entry.high) & mask) != 0) {
    return false;
  }
  return (entry.low[0] & 1) != 0 || ((entry.high ^ system_[kEntryHi]) & 0xFF) == 0;
}

template <class Link>
template <typename Vr4300<Link>::Access kAccess>
bool Vr4300<Link>::mapped(std::uint64_t address, Physical& to) {
  constexpr bool kIsStore = kAccess == Access::kStore;
  Page& page = pages_[address >> 12 & 63];
  if (page.page == address >> 12 && (!kIsStore || page.writable)) {
    to = {.address = page.physical | (static_cast<std::uint32_t>(address) & 0xFFF), .cached = page.cached};
    return true;
  }
  for (const Entry& entry : table_) {
    if (!matches(entry, address)) {
      continue;
    }
    const std::uint32_t inside = (entry.mask | 0x1FFF) >> 1; // of one of the pair's pages
    const std::uint32_t low = entry.low[(address & (std::uint64_t{inside} + 1)) != 0 ? 1 : 0];
    if ((low & 2) == 0) {
      note_address(address);
      exception(kIsStore ? kStoreMiss : kLoadMiss);
      return false;
    }
    if (kIsStore && (low & 4) == 0) {
      note_address(address);
      exception(kModified);
      return false;
    }
    const std::uint32_t physical = (low >> 6 << 12) + (static_cast<std::uint32_t>(address) & inside);
    to = {.address = physical, .cached = (low >> 3 & 7) != 2};
    page = {.page = address >> 12, .physical = physical & ~0xFFFu, .cached = to.cached, .writable = (low & 4) != 0};
    return true;
  }
  note_address(address);
  exception(kIsStore ? kStoreMiss : kLoadMiss, 0, true);
  return false;
}

template <class Link>
bool Vr4300<Link>::where(std::uint64_t address, std::uint32_t& physical) const {
  switch (segment(address)) {
  case Segment::kNone:
    return false;
  case Segment::kCached:
  case Segment::kDirect:
    physical = static_cast<std::uint32_t>(address) & 0x1FFFFFFF;
    return true;
  case Segment::kCachedWide:
  case Segment::kDirectWide:
    physical = static_cast<std::uint32_t>(address);
    return true;
  case Segment::kMapped:
    break;
  }
  for (const Entry& entry : table_) {
    if (matches(entry, address)) {
      const std::uint32_t inside = (entry.mask | 0x1FFF) >> 1;
      const std::uint32_t low = entry.low[(address & (std::uint64_t{inside} + 1)) != 0 ? 1 : 0];
      physical = (low >> 6 << 12) + (static_cast<std::uint32_t>(address) & inside);
      return (low & 2) != 0;
    }
  }
  return false;
}

// Memory

template <class Link>
void Vr4300<Link>::fill_code(std::uint64_t address, std::uint32_t physical) {
  const std::size_t line = address >> 5 & 0x1FF;
  clocks_ += timing_.code_line;
  set_code_tag(line, label(physical));
  link_.read_line((physical & kTagMask) | (static_cast<std::uint32_t>(address) & 0xFE0),
                  std::span(code_).subspan(line * 8, 8));
}

template <class Link>
std::span<std::uint32_t, 8> Vr4300<Link>::code_line(std::uint64_t address, std::uint32_t physical) {
  const std::size_t line = address >> 5 & 0x1FF;
  if (code_tags_[line] != label(physical)) {
    fill_code(address, physical);
  }
  return std::span<std::uint32_t, 8>(&code_[line * 8], 8);
}

template <class Link>
void Vr4300<Link>::write_back(std::size_t line) {
  clocks_ += timing_.data_line;
  link_.write_line((data_tags_[line] & kTagMask) | (static_cast<std::uint32_t>(line) << 4 & 0xFF0),
                   std::span<const std::uint32_t>(data_).subspan(line * 4, 4));
}

template <class Link>
std::uint32_t* Vr4300<Link>::data_line(std::uint64_t address, std::uint32_t physical) {
  const std::size_t line = address >> 4 & 0x1FF;
  std::uint32_t* const words = &data_[line * 4];
  if (data_tags_[line] == label(physical)) {
    ++clocks_;
    return words;
  }
  if ((data_tags_[line] & 1) != 0 && data_dirty_[line] != 0) {
    write_back(line);
  }
  clocks_ += timing_.data_line;
  data_dirty_[line] = 0;
  const bool there = link_.read_line((physical & kTagMask) | (static_cast<std::uint32_t>(address) & 0xFF0),
                                     std::span(data_).subspan(line * 4, 4));
  data_tags_[line] = label(physical) & (there ? ~0u : ~1u);
  return words;
}

template <class Link>
std::uint64_t Vr4300<Link>::load_from(std::uint64_t address, Physical from, int size) {
  const std::uint32_t physical = from.address ^ (little_ ? static_cast<std::uint32_t>(8 - size) : 0u);
  if (!from.cached) {
    return link_.read(physical, size);
  }
  const std::uint32_t* const line = data_line(address, physical);
  const std::uint32_t word = line[physical >> 2 & 3];
  switch (size) {
  case 1:
    return word >> ((~physical & 3) * 8) & 0xFF;
  case 2:
    return word >> ((~physical & 2) * 8) & 0xFFFF;
  case 4:
    return word;
  default:
    return std::uint64_t{word} << 32 | line[(physical >> 2 & 3) | 1];
  }
}

template <class Link>
void Vr4300<Link>::store_to(std::uint64_t address, Physical to, int size, std::uint64_t value) {
  const std::uint32_t physical = to.address ^ (little_ ? static_cast<std::uint32_t>(8 - size) : 0u);
  if (!to.cached) {
    link_.write(physical, size, value);
    return;
  }
  std::uint32_t* const line = data_line(address, physical);
  data_dirty_[address >> 4 & 0x1FF] = 1;
  std::uint32_t& word = line[physical >> 2 & 3];
  const auto low = static_cast<std::uint32_t>(value);
  switch (size) {
  case 1: {
    const std::uint32_t shift = (~physical & 3) * 8;
    word = (word & ~(0xFFu << shift)) | (low & 0xFF) << shift;
    break;
  }
  case 2: {
    const std::uint32_t shift = (~physical & 2) * 8;
    word = (word & ~(0xFFFFu << shift)) | (low & 0xFFFF) << shift;
    break;
  }
  case 4:
    word = low;
    break;
  default:
    word = static_cast<std::uint32_t>(value >> 32);
    line[(physical >> 2 & 3) | 1] = low;
    break;
  }
}

template <class Link>
void Vr4300<Link>::store_some(std::uint64_t address, Physical to, int first, int count, std::uint64_t value) {
  if (to.cached) {
    std::uint32_t* const line = data_line(address, to.address);
    data_dirty_[address >> 4 & 0x1FF] = 1;
    const std::size_t at = to.address >> 2 & 2;
    std::uint64_t whole = std::uint64_t{line[at]} << 32 | line[at + 1];
    const std::uint64_t mask = ~std::uint64_t{0} >> (64 - count * 8) << ((8 - first - count) * 8);
    whole = (whole & ~mask) | (value & mask);
    line[at] = static_cast<std::uint32_t>(whole >> 32);
    line[at + 1] = static_cast<std::uint32_t>(whole);
    return;
  }
  // Past the caches in the largest pieces that are in order.
  while (count > 0) {
    int size = 8;
    while (size > count || first % size != 0) {
      size /= 2;
    }
    link_.write((to.address & ~7u) + static_cast<std::uint32_t>(first), size, value >> ((8 - first - size) * 8));
    first += size;
    count -= size;
  }
}

template <class Link>
template <int kSize>
bool Vr4300<Link>::load(std::uint64_t address, std::uint64_t& value) {
  Physical from;
  if (!translate<Access::kLoad>(address, kSize - 1, from)) {
    return false;
  }
  value = load_from(address, from, kSize);
  return true;
}

template <class Link>
template <int kSize>
bool Vr4300<Link>::store(std::uint64_t address, std::uint64_t value) {
  Physical to;
  if (!translate<Access::kStore>(address, kSize - 1, to)) {
    return false;
  }
  store_to(address, to, kSize, value);
  return true;
}

// LWL and LDL: from the address to the end of its word goes to the top of the register.
template <class Link>
void Vr4300<Link>::load_left(std::uint32_t op, int size) {
  const std::uint64_t address = r_[op >> 21 & 31] + immediate(op);
  Physical from;
  if (!translate<Access::kLoad>(address, 0, from)) {
    return;
  }
  const auto last = static_cast<std::uint32_t>(size - 1);
  from.address &= ~last;
  const std::uint64_t memory = load_from(address, from, size);
  const unsigned shift = (static_cast<unsigned>(address & last) ^ (little_ ? last : 0u)) * 8;
  const unsigned to = op >> 16 & 31;
  const std::uint64_t kept = r_[to] & ((std::uint64_t{1} << shift) - 1);
  const std::uint64_t value = memory << shift | kept;
  put(to, size == 4 ? extend(static_cast<std::uint32_t>(value)) : value);
}

// LWR and LDR: from the beginning of the word to the address goes to the bottom.
template <class Link>
void Vr4300<Link>::load_right(std::uint32_t op, int size) {
  const std::uint64_t address = r_[op >> 21 & 31] + immediate(op);
  Physical from;
  if (!translate<Access::kLoad>(address, 0, from)) {
    return;
  }
  const auto last = static_cast<std::uint32_t>(size - 1);
  from.address &= ~last;
  const std::uint64_t memory = load_from(address, from, size);
  const unsigned shift = (last - (static_cast<unsigned>(address & last) ^ (little_ ? last : 0u))) * 8;
  const unsigned to = op >> 16 & 31;
  if (shift == 0) {
    put(to, size == 4 ? extend(static_cast<std::uint32_t>(memory)) : memory);
    return;
  }
  // The upper half of the register stays as it is, unless the whole word came.
  const std::uint64_t loaded = ~std::uint64_t{0} >> ((8 - size) * 8) >> shift;
  put(to, (r_[to] & ~loaded) | memory >> shift);
}

// SWL, SWR, SDL and SDR.
template <class Link>
void Vr4300<Link>::store_part(std::uint32_t op, int size, bool left) {
  const std::uint64_t address = r_[op >> 21 & 31] + immediate(op);
  Physical to;
  if (!translate<Access::kStore>(address, 0, to)) {
    return;
  }
  const int at = static_cast<int>(address & 7) ^ (little_ ? 7 : 0);
  const int inside = at & (size - 1);
  const int word = at - inside;
  const std::uint64_t value = size == 4 ? r_[op >> 16 & 31] << 32 : r_[op >> 16 & 31];
  if (left) {
    store_some(address, to, at, size - inside, value >> (at * 8));
  } else {
    store_some(address, to, word, inside + 1, (value << ((size - 1 - inside) * 8)) >> (word * 8));
  }
}

template <class Link>
void Vr4300<Link>::cache_operation(std::uint32_t op) {
  const std::uint64_t address = r_[op >> 21 & 31] + immediate(op);
  Physical at;
  if (!translate<Access::kLoad>(address, 3, at)) {
    return;
  }
  const std::size_t code = address >> 5 & 0x1FF;
  const std::size_t data = address >> 4 & 0x1FF;
  const std::uint32_t here = label(at.address);
  const bool code_hit = code_tags_[code] == here;
  const bool data_hit = data_tags_[data] == here;
  const auto wanted = static_cast<std::uint32_t>(system_[kTagLo]);
  const std::uint32_t given = label((wanted >> 8 & 0xFFFFF) << 12) & ((wanted & 0x80) != 0 ? ~0u : ~1u);
  switch (op >> 16 & 31) {
  case 0x00: // the code's line: throw away
    set_code_tag(code, here & ~1u);
    break;
  case 0x04: // read its label
    system_[kTagLo] = code_tags_[code] >> 12 << 8 | ((code_tags_[code] & 1) != 0 ? 0x80u : 0u);
    break;
  case 0x08: // write its label
    set_code_tag(code, given);
    break;
  case 0x10: // throw away, if it is this address's
    if (code_hit) {
      set_code_tag(code, here & ~1u);
    }
    break;
  case 0x14: // fill
    fill_code(address, at.address);
    break;
  case 0x18: // write back, if it is this address's
    if (code_hit) {
      clocks_ += timing_.code_line;
      link_.write_line((at.address & kTagMask) | (static_cast<std::uint32_t>(address) & 0xFE0),
                       std::span<const std::uint32_t>(code_).subspan(code * 8, 8));
    }
    break;
  case 0x01: // the data's line: write back and throw away
    if ((data_tags_[data] & 1) != 0) {
      if (data_dirty_[data] != 0) {
        write_back(data);
      }
      data_tags_[data] = here & ~1u;
    }
    break;
  case 0x05:
    system_[kTagLo] = data_tags_[data] >> 12 << 8 | ((data_tags_[data] & 1) != 0 ? 0xC0u : 0u);
    break;
  case 0x09:
    data_tags_[data] = given;
    break;
  case 0x0D: // take the line for this address without reading it
    if (!data_hit) {
      if ((data_tags_[data] & 1) != 0 && data_dirty_[data] != 0) {
        write_back(data);
      }
      data_dirty_[data] = 0;
    }
    data_tags_[data] = here;
    break;
  case 0x11: // throw away, if it is this address's
    if (data_hit) {
      data_tags_[data] &= ~1u;
    }
    break;
  case 0x15: // write back and throw away, if it is this address's
  case 0x19: // write back
    if (data_hit) {
      if (data_dirty_[data] != 0) {
        write_back(data);
        data_dirty_[data] = 0;
      }
      if ((op >> 16 & 31) == 0x15) {
        data_tags_[data] &= ~1u;
      }
    }
    break;
  default:
    break;
  }
}

// Instructions

template <class Link>
bool Vr4300<Link>::may_use_system() {
  if (mode_ != Mode::kKernel && (system_[kStatus] & kUse0) == 0) {
    exception(kNoCoprocessor, 0);
    return false;
  }
  return true;
}

template <class Link>
bool Vr4300<Link>::may_use_wide() {
  if (mode_ != Mode::kKernel && !wide_) {
    exception(kReserved);
    return false;
  }
  return true;
}

template <class Link>
bool Vr4300<Link>::may_use_float() {
  if ((system_[kStatus] & kUse1) == 0) {
    exception(kNoCoprocessor, 1);
    return false;
  }
  return true;
}

template <class Link>
void Vr4300<Link>::execute(std::uint32_t op) {
  const unsigned rs = op >> 21 & 31;
  const unsigned rt = op >> 16 & 31;
  const std::uint64_t s = r_[rs];
  const std::uint64_t t = r_[rt];
  const std::uint64_t imm = immediate(op);
  std::uint64_t value = 0;
  switch (op >> 26) {
  case 0x00:
    special(op);
    break;
  case 0x01:
    register_immediate(op);
    break;
  case 0x03: // JAL
    r_[31] = next_ + 4;
    [[fallthrough]];
  case 0x02: // J
    branch(true, (next_ & ~std::uint64_t{0xFFFFFFF}) | std::uint64_t{op & 0x3FFFFFF} << 2);
    break;
  case 0x04: // BEQ
    branch(s == t, branch_target(op));
    break;
  case 0x05: // BNE
    branch(s != t, branch_target(op));
    break;
  case 0x06: // BLEZ
    branch(static_cast<std::int64_t>(s) <= 0, branch_target(op));
    break;
  case 0x07: // BGTZ
    branch(static_cast<std::int64_t>(s) > 0, branch_target(op));
    break;
  case 0x08: { // ADDI
    const auto a = static_cast<std::uint32_t>(s);
    const auto b = static_cast<std::uint32_t>(imm);
    const std::uint32_t sum = a + b;
    if (((a ^ sum) & (b ^ sum)) >> 31 != 0) {
      exception(kArithmeticOverflow);
    } else {
      put(rt, extend(sum));
    }
    break;
  }
  case 0x09: // ADDIU
    put(rt, extend(static_cast<std::uint32_t>(s + imm)));
    break;
  case 0x0A: // SLTI
    put(rt, static_cast<std::int64_t>(s) < static_cast<std::int64_t>(imm) ? 1 : 0);
    break;
  case 0x0B: // SLTIU
    put(rt, s < imm ? 1 : 0);
    break;
  case 0x0C: // ANDI
    put(rt, s & (op & 0xFFFF));
    break;
  case 0x0D: // ORI
    put(rt, s | (op & 0xFFFF));
    break;
  case 0x0E: // XORI
    put(rt, s ^ (op & 0xFFFF));
    break;
  case 0x0F: // LUI
    put(rt, extend(op << 16));
    break;
  case 0x10:
    system_control(op);
    break;
  case 0x11:
    floating_point(op);
    break;
  case 0x12:
    coprocessor2(op);
    break;
  case 0x14: // BEQL
    branch_likely(s == t, branch_target(op));
    break;
  case 0x15: // BNEL
    branch_likely(s != t, branch_target(op));
    break;
  case 0x16: // BLEZL
    branch_likely(static_cast<std::int64_t>(s) <= 0, branch_target(op));
    break;
  case 0x17: // BGTZL
    branch_likely(static_cast<std::int64_t>(s) > 0, branch_target(op));
    break;
  case 0x18: // DADDI
  case 0x19: // DADDIU
    if (may_use_wide()) {
      value = s + imm;
      if (op >> 26 == 0x18 && ((s ^ value) & (imm ^ value)) >> 63 != 0) {
        exception(kArithmeticOverflow);
      } else {
        put(rt, value);
      }
    }
    break;
  case 0x1A: // LDL
    if (may_use_wide()) {
      load_left(op, 8);
    }
    break;
  case 0x1B: // LDR
    if (may_use_wide()) {
      load_right(op, 8);
    }
    break;
  case 0x20: // LB
    if (load<1>(s + imm, value)) {
      put(rt, static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int8_t>(value))));
    }
    break;
  case 0x21: // LH
    if (load<2>(s + imm, value)) {
      put(rt, static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int16_t>(value))));
    }
    break;
  case 0x22: // LWL
    load_left(op, 4);
    break;
  case 0x23: // LW
    if (load<4>(s + imm, value)) {
      put(rt, extend(static_cast<std::uint32_t>(value)));
    }
    break;
  case 0x24: // LBU
    if (load<1>(s + imm, value)) {
      put(rt, value);
    }
    break;
  case 0x25: // LHU
    if (load<2>(s + imm, value)) {
      put(rt, value);
    }
    break;
  case 0x26: // LWR
    load_right(op, 4);
    break;
  case 0x27: // LWU
    if (load<4>(s + imm, value)) {
      put(rt, value);
    }
    break;
  case 0x28: // SB
    store<1>(s + imm, t);
    break;
  case 0x29: // SH
    store<2>(s + imm, t);
    break;
  case 0x2A: // SWL
    store_part(op, 4, true);
    break;
  case 0x2B: // SW
    store<4>(s + imm, t);
    break;
  case 0x2C: // SDL
    if (may_use_wide()) {
      store_part(op, 8, true);
    }
    break;
  case 0x2D: // SDR
    if (may_use_wide()) {
      store_part(op, 8, false);
    }
    break;
  case 0x2E: // SWR
    store_part(op, 4, false);
    break;
  case 0x2F:
    cache_operation(op);
    break;
  case 0x30: // LL
  case 0x34: // LLD
    if (op >> 26 == 0x30 || may_use_wide()) {
      const int size = op >> 26 == 0x30 ? 4 : 8;
      Physical from;
      if (translate<Access::kLoad>(s + imm, static_cast<std::uint32_t>(size - 1), from)) {
        value = load_from(s + imm, from, size);
        put(rt, size == 4 ? extend(static_cast<std::uint32_t>(value)) : value);
        system_[kLinked] = from.address >> 4;
        linked_ = true;
      }
    }
    break;
  case 0x31: // LWC1
    if (may_use_float() && load<4>(s + imm, value)) {
      std::uint64_t& to = f_[first_operand(rt)];
      to = !all_floats() && (rt & 1) != 0 ? (to & 0xFFFFFFFF) | value << 32 : (to & ~std::uint64_t{0xFFFFFFFF}) | value;
    }
    break;
  case 0x35: // LDC1
    if (may_use_float() && load<8>(s + imm, value)) {
      f_[first_operand(rt)] = value;
    }
    break;
  case 0x37: // LD
    if (may_use_wide() && load<8>(s + imm, value)) {
      put(rt, value);
    }
    break;
  case 0x38: // SC
    if (!linked_) {
      put(rt, 0);
    } else if (store<4>(s + imm, t)) {
      put(rt, 1);
    }
    break;
  case 0x39: // SWC1
    if (may_use_float()) {
      const std::uint64_t from = f_[first_operand(rt)];
      store<4>(s + imm, !all_floats() && (rt & 1) != 0 ? from >> 32 : from);
    }
    break;
  case 0x3C: // SCD
    if (may_use_wide()) {
      if (!linked_) {
        put(rt, 0);
      } else if (store<8>(s + imm, t)) {
        put(rt, 1);
      }
    }
    break;
  case 0x3D: // SDC1
    if (may_use_float()) {
      store<8>(s + imm, f_[first_operand(rt)]);
    }
    break;
  case 0x3F: // SD
    if (may_use_wide()) {
      store<8>(s + imm, t);
    }
    break;
  case 0x32: // LWC2, LDC2, SWC2 and SDC2
  case 0x36:
  case 0x3A:
  case 0x3E:
    if ((system_[kStatus] & kUse2) == 0) {
      exception(kNoCoprocessor, 2);
    } else {
      exception(kReserved, 2);
    }
    break;
  default:
    exception(kReserved);
    break;
  }
}

template <class Link>
void Vr4300<Link>::special(std::uint32_t op) {
  using vr4300::shift_signed;
  const unsigned rd = op >> 11 & 31;
  const unsigned by = op >> 6 & 31;
  const std::uint64_t s = r_[op >> 21 & 31];
  const std::uint64_t t = r_[op >> 16 & 31];
  const auto s32 = static_cast<std::uint32_t>(s);
  const auto t32 = static_cast<std::uint32_t>(t);
  const auto signed_s = static_cast<std::int64_t>(s);
  const auto signed_t = static_cast<std::int64_t>(t);
  const unsigned function = op & 63;
  const auto trap_if = [&](bool when) {
    if (when) {
      exception(kTrap);
    }
  };
  if (((function >= 0x14 && function <= 0x17) || (function >= 0x1C && function <= 0x1F) ||
       (function >= 0x2C && function <= 0x2F) || function >= 0x38) &&
      function != 0x15 && function != 0x39 && function != 0x3D && !may_use_wide()) {
    return;
  }
  switch (function) {
  case 0x00: // SLL
    put(rd, extend(t32 << by));
    break;
  case 0x02: // SRL
    put(rd, extend(t32 >> by));
    break;
  case 0x03: // SRA, which takes the upper half's bits in
    put(rd, extend(static_cast<std::uint32_t>(shift_signed(t, by))));
    break;
  case 0x04: // SLLV
    put(rd, extend(t32 << (s & 31)));
    break;
  case 0x06: // SRLV
    put(rd, extend(t32 >> (s & 31)));
    break;
  case 0x07: // SRAV
    put(rd, extend(static_cast<std::uint32_t>(shift_signed(t, s & 31))));
    break;
  case 0x09: // JALR
    put(rd, next_ + 4);
    [[fallthrough]];
  case 0x08: // JR
    branch(true, s);
    break;
  case 0x0C:
    exception(kSystemCall);
    break;
  case 0x0D:
    exception(kBreakpoint);
    break;
  case 0x0F: // SYNC
    break;
  case 0x10: // MFHI
    put(rd, hi_);
    break;
  case 0x11: // MTHI
    hi_ = s;
    break;
  case 0x12: // MFLO
    put(rd, lo_);
    break;
  case 0x13: // MTLO
    lo_ = s;
    break;
  case 0x14: // DSLLV
    put(rd, t << (s & 63));
    break;
  case 0x16: // DSRLV
    put(rd, t >> (s & 63));
    break;
  case 0x17: // DSRAV
    put(rd, shift_signed(t, s & 63));
    break;
  case 0x18: { // MULT: 64 bits by 35 of them, as numbers that aren't extended show
    const std::uint64_t product = s * shift_signed(t << 29, 29);
    lo_ = extend(static_cast<std::uint32_t>(product));
    hi_ = extend(static_cast<std::uint32_t>(product >> 32));
    clocks_ += 4;
    break;
  }
  case 0x19: { // MULTU
    const std::uint64_t product = std::uint64_t{s32} * t32;
    lo_ = extend(static_cast<std::uint32_t>(product));
    hi_ = extend(static_cast<std::uint32_t>(product >> 32));
    clocks_ += 4;
    break;
  }
  case 0x1A: { // DIV
    const std::int64_t dividend = static_cast<std::int32_t>(s32);
    if (signed_t != 0) {
      lo_ = extend(static_cast<std::uint32_t>(dividend / signed_t));
      hi_ = extend(static_cast<std::uint32_t>(dividend % signed_t));
    } else {
      lo_ = dividend < 0 ? 1 : ~std::uint64_t{0};
      hi_ = extend(s32);
    }
    clocks_ += 36;
    break;
  }
  case 0x1B: // DIVU
    lo_ = t32 != 0 ? extend(s32 / t32) : ~std::uint64_t{0};
    hi_ = extend(t32 != 0 ? s32 % t32 : s32);
    clocks_ += 36;
    break;
  case 0x1C: // DMULT
    hi_ = vr4300::high_product_signed(s, t);
    lo_ = s * t;
    clocks_ += 7;
    break;
  case 0x1D: // DMULTU
    hi_ = vr4300::high_product(s, t);
    lo_ = s * t;
    clocks_ += 7;
    break;
  case 0x1E: // DDIV
    if (t == 0) {
      lo_ = signed_s < 0 ? 1 : ~std::uint64_t{0};
      hi_ = s;
    } else if (signed_t == -1) { // the smallest number has no opposite
      lo_ = 0 - s;
      hi_ = 0;
    } else {
      lo_ = static_cast<std::uint64_t>(signed_s / signed_t);
      hi_ = static_cast<std::uint64_t>(signed_s % signed_t);
    }
    clocks_ += 68;
    break;
  case 0x1F: // DDIVU
    lo_ = t != 0 ? s / t : ~std::uint64_t{0};
    hi_ = t != 0 ? s % t : s;
    clocks_ += 68;
    break;
  case 0x20:   // ADD
  case 0x22: { // SUB
    const std::uint32_t result = function == 0x20 ? s32 + t32 : s32 - t32;
    const std::uint32_t other = function == 0x20 ? t32 : ~t32;
    if (((s32 ^ result) & (other ^ result)) >> 31 != 0) {
      exception(kArithmeticOverflow);
    } else {
      put(rd, extend(result));
    }
    break;
  }
  case 0x21: // ADDU
    put(rd, extend(s32 + t32));
    break;
  case 0x23: // SUBU
    put(rd, extend(s32 - t32));
    break;
  case 0x24: // AND
    put(rd, s & t);
    break;
  case 0x25: // OR
    put(rd, s | t);
    break;
  case 0x26: // XOR
    put(rd, s ^ t);
    break;
  case 0x27: // NOR
    put(rd, ~(s | t));
    break;
  case 0x2A: // SLT
    put(rd, signed_s < signed_t ? 1 : 0);
    break;
  case 0x2B: // SLTU
    put(rd, s < t ? 1 : 0);
    break;
  case 0x2C:   // DADD
  case 0x2E: { // DSUB
    const std::uint64_t result = function == 0x2C ? s + t : s - t;
    const std::uint64_t other = function == 0x2C ? t : ~t;
    if (((s ^ result) & (other ^ result)) >> 63 != 0) {
      exception(kArithmeticOverflow);
    } else {
      put(rd, result);
    }
    break;
  }
  case 0x2D: // DADDU
    put(rd, s + t);
    break;
  case 0x2F: // DSUBU
    put(rd, s - t);
    break;
  case 0x30: // TGE
    trap_if(signed_s >= signed_t);
    break;
  case 0x31: // TGEU
    trap_if(s >= t);
    break;
  case 0x32: // TLT
    trap_if(signed_s < signed_t);
    break;
  case 0x33: // TLTU
    trap_if(s < t);
    break;
  case 0x34: // TEQ
    trap_if(s == t);
    break;
  case 0x36: // TNE
    trap_if(s != t);
    break;
  case 0x38: // DSLL
    put(rd, t << by);
    break;
  case 0x3A: // DSRL
    put(rd, t >> by);
    break;
  case 0x3B: // DSRA
    put(rd, shift_signed(t, by));
    break;
  case 0x3C: // DSLL32
    put(rd, t << (by + 32));
    break;
  case 0x3E: // DSRL32
    put(rd, t >> (by + 32));
    break;
  case 0x3F: // DSRA32
    put(rd, shift_signed(t, by + 32));
    break;
  default:
    exception(kReserved);
    break;
  }
}

template <class Link>
void Vr4300<Link>::register_immediate(std::uint32_t op) {
  const std::uint64_t s = r_[op >> 21 & 31];
  const std::uint64_t imm = immediate(op);
  const auto signed_s = static_cast<std::int64_t>(s);
  const auto signed_imm = static_cast<std::int64_t>(imm);
  const unsigned function = op >> 16 & 31;
  bool trap = false;
  switch (function) {
  case 0x08: // TGEI
    trap = signed_s >= signed_imm;
    break;
  case 0x09: // TGEIU
    trap = s >= imm;
    break;
  case 0x0A: // TLTI
    trap = signed_s < signed_imm;
    break;
  case 0x0B: // TLTIU
    trap = s < imm;
    break;
  case 0x0C: // TEQI
    trap = s == imm;
    break;
  case 0x0E: // TNEI
    trap = s != imm;
    break;
  default: {
    if ((function & 0x0C) != 0) {
      exception(kReserved);
      return;
    }
    // BLTZ, BGEZ, and the same with a likely branch, a link, or both.
    const bool taken = (function & 1) != 0 ? signed_s >= 0 : signed_s < 0;
    if ((function & 0x10) != 0) {
      r_[31] = next_ + 4;
    }
    if ((function & 2) != 0) {
      branch_likely(taken, branch_target(op));
    } else {
      branch(taken, branch_target(op));
    }
    return;
  }
  }
  if (trap) {
    exception(kTrap);
  }
}

// Coprocessor 0

template <class Link>
std::uint32_t Vr4300<Link>::random() const {
  // The real one goes down with every instruction. The clock, which everything else here follows, does as well.
  const auto wired = static_cast<std::uint32_t>(system_[kWired]);
  return wired > 31 ? 63 - static_cast<std::uint32_t>(clocks_ & 63)
                    : 31 - static_cast<std::uint32_t>(clocks_ % (32 - wired));
}

template <class Link>
std::uint64_t Vr4300<Link>::system(int index) const {
  switch (index) {
  case kRandom:
    return random();
  case kCount:
    return half_count() >> 1;
  case kIndex:
  case kEntryLo0:
  case kEntryLo1:
  case kContext:
  case kPageMask:
  case kWired:
  case kBadAddress:
  case kEntryHi:
  case kCompare:
  case kStatus:
  case kCause:
  case kEpc:
  case kRevision:
  case kConfig:
  case kLinked:
  case kWatchLo:
  case kWatchHi:
  case kExtendedContext:
  case kParity:
  case kCacheError:
  case kTagLo:
  case kTagHi:
  case kErrorEpc:
    return system_[static_cast<std::size_t>(index)];
  default:
    return last_written_;
  }
}

template <class Link>
void Vr4300<Link>::set_system(int index, std::uint64_t value) {
  last_written_ = value;
  const auto change = [&](std::uint64_t bits) {
    std::uint64_t& to = system_[static_cast<std::size_t>(index)];
    to = (to & ~bits) | (value & bits);
  };
  switch (index) {
  case kIndex:
    change(0x8000003F);
    break;
  case kEntryLo0:
  case kEntryLo1:
    change(0x3FFFFFFF);
    break;
  case kContext:
    change(0xFFFFFFFFFF800000u);
    break;
  case kPageMask:
    change(0x01FFE000);
    break;
  case kWired:
    change(0x3F);
    break;
  case kCount:
    set_half_count((value & 0xFFFFFFFF) << 1);
    break;
  case kEntryHi: {
    const std::uint64_t before = system_[kEntryHi];
    change(0xC00000FFFFFFE0FFu);
    if (((before ^ value) & 0xFF) != 0) {
      forget_pages();
    }
    break;
  }
  case kCompare:
    change(0xFFFFFFFF);
    system_[kCause] &= ~std::uint64_t{kTimerPending};
    schedule_timer();
    break;
  case kStatus:
    change(0xFF57FFFF);
    refresh_mode();
    limit_ = 0;
    break;
  case kCause:
    change(0x300);
    limit_ = 0;
    break;
  case kConfig:
    change(0x0F00800F);
    refresh_mode();
    break;
  case kLinked:
  case kTagLo:
    change(0xFFFFFFFF);
    break;
  case kWatchLo:
    change(0xFFFFFFFB);
    break;
  case kWatchHi:
    change(0x0F);
    break;
  case kExtendedContext:
    change(0xFFFFFFFE00000000u);
    break;
  case kParity:
    change(0xFF);
    break;
  case kEpc:
  case kErrorEpc:
    change(~std::uint64_t{0});
    break;
  default:
    break;
  }
}

template <class Link>
void Vr4300<Link>::write_table(std::uint32_t index) {
  if (index >= table_.size()) {
    return;
  }
  Entry& entry = table_[index];
  entry.mask = static_cast<std::uint32_t>(system_[kPageMask]) & 0x01554000;
  entry.mask |= entry.mask >> 1;
  entry.high = system_[kEntryHi] & ~std::uint64_t{entry.mask};
  const auto global = static_cast<std::uint32_t>(system_[kEntryLo0] & system_[kEntryLo1] & 1);
  entry.low = {(static_cast<std::uint32_t>(system_[kEntryLo0]) & 0x03FFFFFE) | global,
               (static_cast<std::uint32_t>(system_[kEntryLo1]) & 0x03FFFFFE) | global};
  forget_pages();
}

template <class Link>
void Vr4300<Link>::system_control(std::uint32_t op) {
  const unsigned rt = op >> 16 & 31;
  const int rd = static_cast<int>(op >> 11 & 31);
  const unsigned function = op >> 21 & 31;
  if (function < 0x10) {
    switch (function) {
    case 0x00: // MFC0
      if (may_use_system()) {
        put(rt, extend(static_cast<std::uint32_t>(system(rd))));
      }
      break;
    case 0x01: // DMFC0
      if (may_use_system() && may_use_wide()) {
        put(rt, system(rd));
      }
      break;
    case 0x04: // MTC0
      if (may_use_system()) {
        set_system(rd, r_[rt]);
      }
      break;
    case 0x05: // DMTC0
      if (may_use_system() && may_use_wide()) {
        set_system(rd, r_[rt]);
      }
      break;
    case 0x02: // CFC0, CTC0 and BC0 do nothing
    case 0x06:
    case 0x08:
      break;
    default:
      exception(kReserved);
      break;
    }
    return;
  }
  switch (op & 63) {
  case 0x01: // TLBR
    if (may_use_system()) {
      const auto index = static_cast<std::size_t>(system_[kIndex] & 63);
      if (index < table_.size()) {
        const Entry& entry = table_[index];
        system_[kPageMask] = entry.mask;
        system_[kEntryHi] = entry.high;
        system_[kEntryLo0] = entry.low[0];
        system_[kEntryLo1] = entry.low[1];
        forget_pages();
      }
    }
    break;
  case 0x02: // TLBWI
    if (may_use_system()) {
      write_table(static_cast<std::uint32_t>(system_[kIndex] & 63));
    }
    break;
  case 0x06: // TLBWR
    if (may_use_system()) {
      write_table(random());
    }
    break;
  case 0x08: // TLBP
    if (may_use_system()) {
      system_[kIndex] = 0x80000000u;
      for (std::size_t index = 0; index < table_.size(); ++index) {
        if (matches(table_[index], system_[kEntryHi])) {
          system_[kIndex] = index;
          break;
        }
      }
    }
    break;
  case 0x10:
    exception(kReserved);
    break;
  case 0x18: // ERET
    if (may_use_system()) {
      const bool error = (system_[kStatus] & kErl) != 0;
      const std::uint64_t to = system_[error ? kErrorEpc : kEpc];
      system_[kStatus] &= ~std::uint64_t{error ? kErl : kExl};
      go_to(to);
      linked_ = false;
      refresh_mode();
      limit_ = 0;
    }
    break;
  default:
    break;
  }
}

// Coprocessors 1 and 2

template <class Link>
bool Vr4300<Link>::raise(std::uint32_t raised) {
  control_ |= raised << vr4300::kCauseShift;
  const std::uint32_t enabled = (control_ >> vr4300::kEnableShift & 0x1F) | vr4300::kUnimplemented;
  control_ |= (raised & ~enabled) << vr4300::kFlagShift;
  if ((raised & enabled) != 0) {
    exception(kFloatingPoint);
    return false;
  }
  return true;
}

template <class Link>
void Vr4300<Link>::float_unimplemented() {
  control_ &= ~vr4300::kCauseBits;
  raise(vr4300::kUnimplemented);
}

template <class Link>
void Vr4300<Link>::arithmetic(vr4300::FloatResult result, unsigned to, std::uint32_t clocks) {
  if (raise(result.raised)) {
    f_[to] = result.bits;
    clocks_ += clocks;
  }
}

template <class Link>
template <class Bits>
void Vr4300<Link>::float_operation(std::uint32_t op) {
  const unsigned to = op >> 6 & 31;
  const unsigned function = op & 63;
  if (function == 0x06) { // MOV, which raises nothing and takes both halves
    f_[to] = f_[first_operand(op >> 11 & 31)];
    return;
  }
  control_ &= ~vr4300::kCauseBits;
  const vr4300::FloatResult result = float_result<Bits>(op);
  if (function >= 0x30) {
    if (raise(result.raised)) {
      control_ = (control_ & ~vr4300::kCondition) | (result.bits != 0 ? vr4300::kCondition : 0);
    }
    return;
  }
  arithmetic(result, to, float_clocks(op));
}

// What an instruction in format S or D gives, and nothing done with it yet.
template <class Link>
template <class Bits>
vr4300::FloatResult Vr4300<Link>::float_result(std::uint32_t op) const {
  using vr4300::Arithmetic;
  using vr4300::Rounding;
  constexpr bool kDouble = sizeof(Bits) == 8;
  const unsigned function = op & 63;
  const auto a = static_cast<Bits>(f_[first_operand(op >> 11 & 31)]);
  const auto b = static_cast<Bits>(f_[op >> 16 & 31]);
  if (function < 0x08) {
    static constexpr std::array<Arithmetic, 8> kOperations{
        Arithmetic::kAdd,        Arithmetic::kSubtract, Arithmetic::kMultiply, Arithmetic::kDivide,
        Arithmetic::kSquareRoot, Arithmetic::kAbsolute, Arithmetic::kAdd,      Arithmetic::kNegate};
    return vr4300::arithmetic<Bits>(kOperations[function], a, b, control_);
  }
  if (function < 0x10) { // ROUND, TRUNC, CEIL and FLOOR, to L and to W
    return vr4300::to_integer<Bits>(a, static_cast<Rounding>(function & 3), function < 0x0C);
  }
  if (function >= 0x30) {
    return vr4300::compare<Bits>(a, b, function & 15);
  }
  if (function == 0x24 || function == 0x25) { // CVT.W and CVT.L
    return vr4300::to_integer<Bits>(a, static_cast<Rounding>(control_ & vr4300::kRoundBits), function == 0x25);
  }
  if (function == 0x20 && kDouble) { // CVT.S.D
    return vr4300::double_to_single(a, control_);
  }
  if (function == 0x21 && !kDouble) { // CVT.D.S
    return vr4300::single_to_double(static_cast<std::uint32_t>(a));
  }
  return {0, vr4300::kUnimplemented};
}

// The same for the formats W and L.
template <class Link>
vr4300::FloatResult Vr4300<Link>::float_result_from_integer(std::uint32_t op) const {
  const std::uint64_t from = f_[first_operand(op >> 11 & 31)];
  const std::int64_t value =
      (op >> 21 & 31) == 0x14 ? static_cast<std::int32_t>(from) : static_cast<std::int64_t>(from);
  if ((op & 63) == 0x20) {
    return vr4300::from_integer<std::uint32_t>(value, control_);
  }
  if ((op & 63) == 0x21) {
    return vr4300::from_integer<std::uint64_t>(value, control_);
  }
  return {0, vr4300::kUnimplemented};
}

// The clocks after an instruction's first.
template <class Link>
std::uint32_t Vr4300<Link>::float_clocks(std::uint32_t op) {
  const unsigned format = op >> 21 & 31;
  const unsigned function = op & 63;
  if (format >= 0x14) {
    return 4;
  }
  if (function < 0x08) {
    static constexpr std::array<std::array<std::uint8_t, 8>, 2> kClocks{
        {{2, 2, 4, 28, 28, 0, 0, 0}, {2, 2, 7, 57, 57, 0, 0, 0}}};
    return kClocks[format & 1][function];
  }
  if (function < 0x10 || function == 0x24 || function == 0x25) {
    return 4;
  }
  return function == 0x20 ? 1 : 0;
}

template <class Link>
void Vr4300<Link>::floating_point(std::uint32_t op) {
  if (!may_use_float()) {
    return;
  }
  const unsigned rt = op >> 16 & 31;
  const unsigned fs = op >> 11 & 31;
  const bool upper = !all_floats() && (fs & 1) != 0;
  std::uint64_t& moved = f_[first_operand(fs)];
  switch (op >> 21 & 31) {
  case 0x00: // MFC1
    put(rt, extend(static_cast<std::uint32_t>(upper ? moved >> 32 : moved)));
    break;
  case 0x01: // DMFC1
    put(rt, moved);
    break;
  case 0x02: // CFC1
    put(rt, fs == 31 ? extend(control_) : fs == 0 ? 0x0A00 : 0);
    break;
  case 0x04: { // MTC1
    const std::uint64_t value = r_[rt] & 0xFFFFFFFF;
    moved = upper ? (moved & 0xFFFFFFFF) | value << 32 : (moved & ~std::uint64_t{0xFFFFFFFF}) | value;
    break;
  }
  case 0x05: // DMTC1
    moved = r_[rt];
    break;
  case 0x06: // CTC1
    if (fs == 31) {
      control_ = static_cast<std::uint32_t>(r_[rt]) & vr4300::kControlBits;
      const std::uint32_t enabled = (control_ >> vr4300::kEnableShift & 0x1F) | vr4300::kUnimplemented;
      if ((control_ >> vr4300::kCauseShift & enabled) != 0) {
        exception(kFloatingPoint);
      }
    }
    break;
  case 0x08: { // BC1F, BC1T, and the likely ones
    if (rt >= 4) {
      float_unimplemented();
      break;
    }
    control_ &= ~vr4300::kCauseBits;
    const bool taken = ((control_ & vr4300::kCondition) != 0) == ((rt & 1) != 0);
    if ((rt & 2) != 0) {
      branch_likely(taken, branch_target(op));
    } else {
      branch(taken, branch_target(op));
    }
    break;
  }
  case 0x10:
    float_operation<std::uint32_t>(op);
    break;
  case 0x11:
    float_operation<std::uint64_t>(op);
    break;
  case 0x14:
  case 0x15:
    control_ &= ~vr4300::kCauseBits;
    arithmetic(float_result_from_integer(op), op >> 6 & 31, float_clocks(op));
    break;
  default:
    float_unimplemented();
    break;
  }
}

template <class Link>
void Vr4300<Link>::coprocessor2(std::uint32_t op) {
  if ((system_[kStatus] & kUse2) == 0) {
    exception(kNoCoprocessor, 2);
    return;
  }
  const unsigned rt = op >> 16 & 31;
  switch (op >> 21 & 31) {
  case 0x00: // MFC2 and CFC2
  case 0x02:
    put(rt, extend(static_cast<std::uint32_t>(latch2_)));
    break;
  case 0x01: // DMFC2
    put(rt, latch2_);
    break;
  case 0x04: // MTC2, DMTC2 and CTC2
  case 0x05:
  case 0x06:
    latch2_ = r_[rt];
    break;
  default:
    exception(kReserved, 2);
    break;
  }
}

template <class Link>
void Vr4300<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("vr4300", 1, [&] {
    archive.sync_array("r", std::span(r_));
    archive.sync_array("f", std::span(f_));
    archive.sync("lo", lo_);
    archive.sync("hi", hi_);
    archive.sync("pc", pc_);
    archive.sync("next", next_);
    archive.sync("after", after_);
    archive.sync("clocks", clocks_);
    archive.sync("control", control_);
    archive.sync("delay", delay_);
    archive.sync("linked", linked_);
    archive.sync("hung", hung_);
    archive.sync_array("system", std::span(system_));
    archive.sync("last_written", last_written_);
    archive.sync("latch2", latch2_);
    archive.sync("count_base", count_base_);
    archive.sync("timer_at", timer_at_);
    for (Entry& entry : table_) {
      archive.sync("high", entry.high);
      archive.sync("mask", entry.mask);
      archive.sync_array("low", std::span(entry.low));
    }
    archive.sync_array("code_tags", std::span(code_tags_));
    archive.sync_array("data_tags", std::span(data_tags_));
    archive.sync_array("data_dirty", std::span(data_dirty_));
    archive.sync_array("code", std::span(code_));
    archive.sync_array("data", std::span(data_));
  });
  if (archive.is_reading()) {
    next_delay_ = false;
    refresh_mode();
    forget_pages();
  }
}

} // namespace vitrine::devices
