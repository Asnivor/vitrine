// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PowerPC 603's code: included by ppc603.h.

#pragma once

namespace vitrine::devices {

namespace ppc {

// The bytes the other way round, by the computer's own instruction: this is on the way of every instruction fetched.
template <class T>
[[nodiscard]] inline T turned(T value) {
#ifdef _MSC_VER
  if constexpr (sizeof(T) == 8) {
    return _byteswap_uint64(value);
  } else if constexpr (sizeof(T) == 4) {
    return _byteswap_ulong(value);
  } else if constexpr (sizeof(T) == 2) {
    return _byteswap_ushort(value);
  }
#else
  if constexpr (sizeof(T) == 8) {
    return __builtin_bswap64(value);
  } else if constexpr (sizeof(T) == 4) {
    return __builtin_bswap32(value);
  } else if constexpr (sizeof(T) == 2) {
    return __builtin_bswap16(value);
  }
#endif
  return value;
}
template <class T>
[[nodiscard]] inline T read_big(const std::uint8_t* from) {
  T value;
  std::memcpy(&value, from, sizeof(T));
  if constexpr (std::endian::native == std::endian::little) {
    return turned(value);
  } else {
    return value;
  }
}
template <class T>
inline void write_big(std::uint8_t* to, T value) {
  if constexpr (std::endian::native == std::endian::little) {
    value = turned(value);
  }
  std::memcpy(to, &value, sizeof(T));
}
[[nodiscard]] constexpr std::uint32_t turn(std::uint32_t v) {
  return v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24;
}

} // namespace ppc

// ---- reset, and running ----

template <class Link>
void Ppc603<Link>::reset() {
  msr_ = kIp;
  next_ = pc_ = 0xFFF00000u | kResetVector;
  hid0_ = 0;
  fpscr_ = 0;
  lazy_class_ = false;
  reserved_ = false;
  asleep_ = false;
  decrementer_pending_ = false;
  fetch_tlb_ = {};
  data_tlb_ = {};
  fetch_cache_ = {};
  data_cache_ = {};
  time_offset_ = 0 - clocks_ / timing_.time_base_clocks;
  set_decrementer(0xFFFFFFFF);
  decrementer_pending_ = false;
  flush_map();
}

template <class Link>
void Ppc603<Link>::set_clocks(std::uint64_t clocks) {
  const std::uint64_t base = time_base();
  const std::uint32_t count = decrementer();
  clocks_ = clocks;
  time_offset_ = base - clocks_ / timing_.time_base_clocks;
  decrementer_zero_ = clocks_ / timing_.time_base_clocks + count;
  schedule_decrementer();
}

template <class Link>
void Ppc603<Link>::flush_map() {
  ++generation_;
  update_context();
}

template <class Link>
void Ppc603<Link>::update_context() {
  const std::uint64_t user = (msr_ & kPr) != 0 ? 1 : 0;
  const auto make = [&](std::uint32_t translated) {
    return generation_ << 24 | ((msr_ & translated) != 0 ? 2 : 0) << 20 | user << 20;
  };
  context_ = make(kDr);
  fetch_context_ = make(kIr);
  fetch_page_ = 1;
}

template <class Link>
void Ppc603<Link>::run(std::uint64_t until) {
  const ppc::RoundingScope rounding(fpscr_ & ppc::fpscr::kRound);
  target_ = until;
  while (clocks_ < target_) {
    attend();
    if (asleep_) {
      clocks_ = std::max(clocks_, limit_);
      continue;
    }
    if (recompiler_ != nullptr && target_ > clocks_ + 1) { // a debugger asks for one instruction
      while (clocks_ < limit_) {
        if ((msr_ & kSe) != 0) [[unlikely]] {
          step();
        } else {
          recompiler_->run();
        }
      }
    } else {
      while (clocks_ < limit_) {
        step();
      }
    }
  }
}

template <class Link>
void Ppc603<Link>::use_recompiler(bool on) {
  if (!on) {
    recompiler_.reset();
  } else if (recompiler_ == nullptr) {
    recompiler_ = std::make_unique<Ppc603Recompiler<Link>>(*this);
    if (!recompiler_->available()) {
      recompiler_.reset();
    }
  }
}

// Interrupts, and how far to run before the next look.
template <class Link>
void Ppc603<Link>::attend() {
  if (clocks_ >= decrementer_due_) {
    decrementer_pending_ = true;
    decrementer_zero_ += std::uint64_t{1} << 32;
    schedule_decrementer();
  }
  if (interrupt_ || decrementer_pending_) {
    asleep_ = false;
    if ((msr_ & kEe) != 0) {
      if (interrupt_) {
        exception(kInterruptVector, pc_);
      } else {
        decrementer_pending_ = false;
        exception(kDecrementerVector, pc_);
      }
      pc_ = next_;
    }
  }
  limit_ = std::min(target_, decrementer_due_);
}

template <class Link>
void Ppc603<Link>::step() {
  std::uint32_t word = 0;
  if (!fetch(word)) [[unlikely]] {
    pc_ = next_;
    return;
  }
  const std::uint32_t traced = msr_ & kSe;
  next_ = pc_ + 4;
  ++clocks_;
  execute(word);
  if ((traced & msr_) != 0) [[unlikely]] {
    exception(kTraceVector, next_);
  }
  pc_ = next_;
}

template <class Link>
void Ppc603<Link>::set_msr(std::uint32_t value) {
  value &= kMsrBits;
  const std::uint32_t changed = msr_ ^ value;
  msr_ = value;
  if ((changed & kTgpr) != 0) {
    for (std::size_t i = 0; i < other_gpr_.size(); ++i) {
      std::swap(gpr_[i], other_gpr_[i]);
    }
  }
  if ((changed & (kPr | kIr | kDr)) != 0) {
    update_context();
  }
  if ((value & kPow) != 0 && (hid0_ & (kDoze | kNap | kSleep)) != 0) {
    asleep_ = true;
  }
  limit_ = 0;
}

template <class Link>
void Ppc603<Link>::exception(std::uint32_t vector, std::uint32_t return_to, std::uint32_t cause) {
  srr0_ = return_to;
  srr1_ = (msr_ & 0xFFFF) | cause;
  const std::uint32_t kept = msr_ & (kIle | kMe | kIp);
  const bool other_set = vector >= kFetchMissVector && vector <= kStoreMissVector;
  next_ = vector | ((msr_ & kIp) != 0 ? 0xFFF00000u : 0);
  asleep_ = false;
  clocks_ += 4;
  set_msr(kept | (other_set ? kTgpr : 0));
}

// The part of the instruction that the handler needs, in the order the PowerPC has always had it.
template <class Link>
void Ppc603<Link>::alignment(std::uint32_t word, std::uint32_t address) {
  if (word >> 26 == 31) {
    dsisr_ = (word << 14 & 0x18000) | (word << 8 & 0x4000) | (word << 3 & 0x3C00);
  } else {
    dsisr_ = (word >> 12 & 0x4000) | (word >> 17 & 0x3C00);
  }
  dsisr_ |= word >> 16 & 0x3FF;
  dar_ = address;
  exception(kAlignVector, pc_);
}

template <class Link>
void Ppc603<Link>::set_decrementer(std::uint32_t value) {
  if ((value & ~decrementer() & 0x80000000u) != 0) {
    decrementer_pending_ = true;
    limit_ = 0;
  }
  decrementer_zero_ = clocks_ / timing_.time_base_clocks + value;
  schedule_decrementer();
  limit_ = std::min(limit_, decrementer_due_);
}
template <class Link>
void Ppc603<Link>::schedule_decrementer() {
  decrementer_due_ = (decrementer_zero_ + 1) * timing_.time_base_clocks;
}

// ---- translation ----

template <class Link>
bool Ppc603<Link>::translate_block(std::uint32_t address, Access access, std::uint32_t& physical,
                                   std::uint32_t& attributes, bool& allowed) const {
  const auto& blocks = access == Access::kFetch ? fetch_blocks_ : data_blocks_;
  const std::uint32_t valid = (msr_ & kPr) != 0 ? 1 : 2;
  for (std::size_t i = 0; i < blocks.size(); i += 2) {
    const std::uint32_t upper = blocks[i];
    const std::uint32_t inside = (upper << 15 & 0x0FFE0000) | 0x1FFFF;
    if ((upper & valid) != 0 && ((address ^ upper) & 0xFFFE0000 & ~inside) == 0) {
      const std::uint32_t lower = blocks[i + 1];
      const std::uint32_t protection = lower & 3;
      physical = (lower & 0xFFFE0000 & ~inside) | (address & inside);
      attributes = lower >> 3 & 15;
      allowed = access == Access::kStore ? protection == 2 : protection != 0;
      return true;
    }
  }
  return false;
}

template <class Link>
bool Ppc603<Link>::translate(std::uint32_t address, Access access, std::uint32_t& physical, std::uint32_t& attributes) {
  used_set_ = used_oldest_ = 0;
  const bool fetching = access == Access::kFetch;
  if ((msr_ & (fetching ? kIr : kDr)) == 0) {
    physical = address;
    attributes = 0;
    return true;
  }
  bool allowed = false;
  if (translate_block(address, access, physical, attributes, allowed)) {
    if (!allowed) {
      access_fault(address, access, 0x08000000);
    }
    return allowed;
  }
  const std::uint32_t segment = segments_[address >> 28];
  if ((segment & 0x80000000u) != 0) {
    access_fault(address, access, fetching ? 0x10000000 : 0x80000000u);
    return false;
  }
  if (fetching && (segment & 0x10000000) != 0) {
    access_fault(address, access, 0x10000000);
    return false;
  }
  Tlb& tlb = fetching ? fetch_tlb_ : data_tlb_;
  const std::size_t index = address >> 12 & 31;
  auto& set = tlb.sets[index];
  const std::uint32_t space = 0x80000000u | (segment & 0xFFFFFF);
  const std::uint32_t tag = address >> 17 & 0x7FF;
  for (unsigned way = 0; way < 2; ++way) {
    const TlbEntry& entry = set[way];
    if (entry.space != space || entry.tag != tag) {
      continue;
    }
    const bool key = (segment & ((msr_ & kPr) != 0 ? 0x20000000 : 0x40000000)) != 0;
    const std::uint32_t protection = entry.low & 3;
    const bool readable = !key || protection != 0;
    const bool writable = key ? protection == 2 : protection != 3;
    if (access == Access::kStore ? !writable : !readable) {
      access_fault(address, access, 0x08000000);
      return false;
    }
    attributes = entry.low >> 3 & 15;
    if (fetching && (attributes & kGuarded) != 0) {
      access_fault(address, access, 0x10000000);
      return false;
    }
    tlb.oldest = (tlb.oldest & ~(1u << index)) | (way ^ 1u) << index;
    if (access == Access::kStore && (entry.low & 0x80) == 0) {
      table_miss(address, access, segment, way); // to have the page marked as changed
      return false;
    }
    used_set_ = 1u << index;
    used_oldest_ = (way ^ 1u) << index;
    physical = (entry.low & 0xFFFFF000) | (address & 0xFFF);
    return true;
  }
  table_miss(address, access, segment, tlb.oldest >> index & 1);
  return false;
}

// The 603 has no hardware for the page table: a program looks there, with all this worked out for it.
template <class Link>
void Ppc603<Link>::table_miss(std::uint32_t address, Access access, std::uint32_t segment, unsigned way) {
  const std::uint32_t compare = 0x80000000u | (segment & 0xFFFFFF) << 7 | (address >> 22 & 0x3F);
  const std::uint32_t hash = (segment & 0x7FFFF) ^ (address >> 12 & 0xFFFF);
  const auto group = [this](std::uint32_t value) {
    return (sdr1_ & 0xFFFF0000) | ((value >> 10 & sdr1_ & 0x1FF) << 16) | (value & 0x3FF) << 6;
  };
  hash1_ = group(hash);
  hash2_ = group(~hash);
  const bool key = (segment & ((msr_ & kPr) != 0 ? 0x20000000 : 0x40000000)) != 0;
  std::uint32_t cause = (cr_ & 0xF0000000) | (key ? 0x80000 : 0) | way << 17;
  std::uint32_t vector = kLoadMissVector;
  if (access == Access::kFetch) {
    fetch_miss_address_ = address;
    fetch_miss_compare_ = compare;
    cause |= 0x40000;
    vector = kFetchMissVector;
  } else {
    miss_address_ = address;
    miss_compare_ = compare;
    if (access == Access::kStore) {
      cause |= 0x10000;
      vector = kStoreMissVector;
    }
  }
  exception(vector, pc_, cause);
}

template <class Link>
void Ppc603<Link>::access_fault(std::uint32_t address, Access access, std::uint32_t cause) {
  if (access == Access::kFetch) {
    exception(kFetchVector, pc_, cause);
    return;
  }
  dar_ = address;
  dsisr_ = cause | (access == Access::kStore ? 0x02000000 : 0);
  exception(kDataVector, pc_);
}

template <class Link>
void Ppc603<Link>::load_translation(Tlb& tlb, std::uint32_t address, std::uint32_t compare) {
  const std::size_t index = address >> 12 & 31;
  const std::uint32_t way = srr1_ >> 17 & 1;
  tlb.sets[index][way] = {(compare & 0x80000000u) | (compare >> 7 & 0xFFFFFF), address >> 17 & 0x7FF, table_low_};
  tlb.oldest = (tlb.oldest & ~(1u << index)) | (way ^ 1u) << index;
  flush_map();
}

template <class Link>
bool Ppc603<Link>::peek(std::uint32_t address, bool fetch, std::uint32_t& word) {
  std::uint32_t physical = address;
  std::uint32_t attributes = 0;
  bool allowed = false;
  const Access access = fetch ? Access::kFetch : Access::kLoad;
  if ((msr_ & (fetch ? kIr : kDr)) != 0 && !translate_block(address, access, physical, attributes, allowed)) {
    const Tlb& tlb = fetch ? fetch_tlb_ : data_tlb_;
    const std::uint32_t space = 0x80000000u | (segments_[address >> 28] & 0xFFFFFF);
    const auto& set = tlb.sets[address >> 12 & 31];
    const auto entry = std::ranges::find_if(
        set, [&](const TlbEntry& e) { return e.space == space && e.tag == (address >> 17 & 0x7FF); });
    if (entry == set.end()) {
      return false;
    }
    physical = (entry->low & 0xFFFFF000) | (address & 0xFFF);
  }
  const std::uint8_t* host = link_.read_page(physical & 0xFFFFF000);
  if (host == nullptr) {
    return false;
  }
  word = ppc::read_big<std::uint32_t>(host + (physical & 0xFFC));
  return true;
}

// ---- the caches' cost ----

template <class Link>
bool Ppc603<Link>::touch(CacheTags& cache, std::uint32_t physical, bool write, bool& dirty_out) {
  const std::size_t index = physical >> 5 & 127;
  auto& set = cache.lines[index];
  const std::uint32_t wanted = (physical & 0xFFFFFFE0) | 1;
  const std::uint32_t written = write ? 2 : 0;
  for (std::uint8_t way = 0; way < 2; ++way) {
    if ((set[way] & ~2u) == wanted) {
      set[way] |= written;
      cache.oldest[index] = way ^ 1;
      return true;
    }
  }
  auto& line = set[cache.oldest[index]];
  dirty_out = (line & 3) == 3;
  line = wanted | written;
  cache.oldest[index] ^= 1;
  return false;
}
template <class Link>
void Ppc603<Link>::data_line(std::uint32_t physical, bool write) {
  if ((hid0_ & kDce) == 0) {
    clocks_ += timing_.single;
    return;
  }
  bool dirty = false;
  if (!touch(data_cache_, physical, write, dirty)) {
    clocks_ += timing_.line_fill + (dirty ? timing_.line_store : 0);
  }
}
template <class Link>
void Ppc603<Link>::fetch_line(std::uint32_t physical) {
  if ((hid0_ & kIce) == 0 || !fetch_cached_) {
    clocks_ += timing_.single;
    return;
  }
  bool dirty = false;
  if (!touch(fetch_cache_, physical, false, dirty)) {
    clocks_ += timing_.line_fill;
  }
}
template <class Link>
void Ppc603<Link>::clear_line(CacheTags& cache, std::uint32_t physical, bool store_it) {
  for (auto& line : cache.lines[physical >> 5 & 127]) {
    if ((line & ~2u) == ((physical & 0xFFFFFFE0) | 1)) {
      if (store_it && (line & 2) != 0) {
        clocks_ += timing_.line_store;
      }
      line = 0;
    }
  }
}

// ---- memory ----

template <class Link>
bool Ppc603<Link>::fetch_page() {
  const std::uint32_t page = pc_ & 0xFFFFF000;
  Translation& known = fetches_[place(pc_)];
  if (known.tag != (fetch_context_ | pc_ >> 12)) {
    std::uint32_t physical = 0;
    std::uint32_t attributes = 0;
    if (!translate(page, Access::kFetch, physical, attributes)) {
      if (fetch_miss_address_ == page) {
        fetch_miss_address_ = pc_;
      }
      return false;
    }
    known = remember(fetch_context_ | pc_ >> 12, link_.read_page(physical & 0xFFFFF000), physical, attributes);
  }
  use(fetch_tlb_, known);
  fetch_page_ = page;
  fetch_host_ = known.host;
  fetch_physical_ = known.physical;
  fetch_cached_ = known.cached;
  return true;
}

template <class Link>
bool Ppc603<Link>::fetch(std::uint32_t& word) {
  if ((pc_ & 0xFFFFF000) != fetch_page_ && !fetch_page()) [[unlikely]] {
    return false;
  }
  if (const std::uint32_t line = fetch_physical_ | (pc_ & 0xFE0); line != fetch_line_) {
    fetch_line_ = line;
    fetch_line(line);
  }
  if (fetch_host_ == nullptr) [[unlikely]] {
    word = static_cast<std::uint32_t>(link_.io_read(fetch_physical_ | (pc_ & 0xFFC), 4));
    return true;
  }
  word = ppc::read_big<std::uint32_t>(fetch_host_ + (pc_ & 0xFFC));
  return true;
}

template <class Link>
template <class T>
bool Ppc603<Link>::load(std::uint32_t address, T& value) {
  const Translation& known = loads_[place(address)];
  if (known.tag == tag(address) && (address & 0xFFF) <= 0x1000 - sizeof(T)) [[likely]] {
    use(data_tlb_, known);
    if (known.cached) {
      data_line(known.physical | (address & 0xFFF), false);
    } else {
      clocks_ += timing_.single;
    }
    value = ppc::read_big<T>(known.host + (address & 0xFFF));
    return true;
  }
  return load_slow<T>(address, value);
}

template <class Link>
template <class T>
bool Ppc603<Link>::store(std::uint32_t address, T value) {
  const Translation& known = stores_[place(address)];
  if (known.tag == tag(address) && (address & 0xFFF) <= 0x1000 - sizeof(T)) [[likely]] {
    use(data_tlb_, known);
    if (known.cached) {
      data_line(known.physical | (address & 0xFFF), true);
    } else {
      clocks_ += timing_.single;
    }
    ppc::write_big<T>(known.host + (address & 0xFFF), value);
    return true;
  }
  return store_slow<T>(address, value);
}

template <class Link>
template <class T>
bool Ppc603<Link>::load_slow(std::uint32_t address, T& value) {
  std::uint32_t physical = 0;
  std::uint32_t attributes = 0;
  if (!translate(address, Access::kLoad, physical, attributes)) {
    return false;
  }
  const std::uint8_t* host = link_.read_page(physical & 0xFFFFF000);
  if (host != nullptr) {
    loads_[place(address)] = remember(tag(address), host, physical, attributes);
  }
  if constexpr (sizeof(T) > 1) {
    const bool crosses = (address & 0xFFF) > 0x1000 - sizeof(T);
    if (crosses || (host == nullptr && (address & (sizeof(T) - 1)) != 0)) {
      std::uint32_t last = 0;
      if (crosses && !translate((address | 0xFFF) + 1, Access::kLoad, last, attributes)) {
        return false;
      }
      T whole = 0;
      for (std::uint32_t i = 0; i < sizeof(T); ++i) {
        std::uint8_t part = 0;
        if (!load<std::uint8_t>(address + i, part)) {
          return false;
        }
        whole = static_cast<T>(whole << 8 | part);
      }
      value = whole;
      return true;
    }
  }
  if (host != nullptr) {
    if ((attributes & kUncached) == 0) {
      data_line(physical, false);
    } else {
      clocks_ += timing_.single;
    }
    value = ppc::read_big<T>(host + (physical & 0xFFF));
    return true;
  }
  clocks_ += timing_.single;
  value = static_cast<T>(link_.io_read(physical, sizeof(T)));
  return true;
}

template <class Link>
template <class T>
bool Ppc603<Link>::store_slow(std::uint32_t address, T value) {
  std::uint32_t physical = 0;
  std::uint32_t attributes = 0;
  if (!translate(address, Access::kStore, physical, attributes)) {
    return false;
  }
  std::uint8_t* host = link_.write_page(physical & 0xFFFFF000);
  if (host != nullptr && (recompiler_ == nullptr || !recompiler_->has_code(host))) {
    stores_[place(address)] = remember(tag(address), host, physical, attributes);
  }
  if constexpr (sizeof(T) > 1) {
    const bool crosses = (address & 0xFFF) > 0x1000 - sizeof(T);
    if (crosses || (host == nullptr && (address & (sizeof(T) - 1)) != 0)) {
      std::uint32_t last = 0;
      if (crosses && !translate((address | 0xFFF) + 1, Access::kStore, last, attributes)) {
        return false;
      }
      for (std::uint32_t i = 0; i < sizeof(T); ++i) {
        if (!store<std::uint8_t>(address + i, static_cast<std::uint8_t>(value >> (8 * (sizeof(T) - 1 - i))))) {
          return false;
        }
      }
      return true;
    }
  }
  if (host != nullptr) {
    if ((attributes & kUncached) == 0) {
      data_line(physical, true);
    } else {
      clocks_ += timing_.single;
    }
    ppc::write_big<T>(host + (physical & 0xFFF), value);
    if (recompiler_ != nullptr) {
      recompiler_->written(host, physical & 0xFFF, sizeof(T));
    }
    return true;
  }
  clocks_ += timing_.single;
  link_.io_write(physical, sizeof(T), value);
  return true;
}

template <class Link>
void Ppc603<Link>::load_string(std::uint32_t address, std::uint32_t reg, std::uint32_t count) {
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint8_t value = 0;
    if (!load<std::uint8_t>(address + i, value)) {
      return;
    }
    const std::uint32_t shift = 24 - 8 * (i & 3);
    auto& to = gpr_[(reg + i / 4) & 31];
    to = ((i & 3) == 0 ? 0 : to) | std::uint32_t{value} << shift;
  }
}
template <class Link>
void Ppc603<Link>::store_string(std::uint32_t address, std::uint32_t reg, std::uint32_t count) {
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!store<std::uint8_t>(address + i, static_cast<std::uint8_t>(gpr_[(reg + i / 4) & 31] >> (24 - 8 * (i & 3))))) {
      return;
    }
  }
}

template <class Link>
void Ppc603<Link>::load_float(std::uint32_t word, std::uint32_t address, bool update, bool single) {
  if (!has_float()) {
    return;
  }
  if ((address & 3) != 0) {
    alignment(word, address);
    return;
  }
  if (single) {
    std::uint32_t value = 0;
    if (!load<std::uint32_t>(address, value)) {
      return;
    }
    fpr_[field_d(word)] = ppc::single_to_register(value);
  } else {
    std::uint64_t value = 0;
    if (!load<std::uint64_t>(address, value)) {
      return;
    }
    fpr_[field_d(word)] = value;
  }
  if (update) {
    gpr_[field_a(word)] = address;
  }
}
template <class Link>
void Ppc603<Link>::store_float(std::uint32_t word, std::uint32_t address, bool update, bool single) {
  if (!has_float()) {
    return;
  }
  if ((address & 3) != 0) {
    alignment(word, address);
    return;
  }
  const std::uint64_t bits = fpr_[field_d(word)];
  const bool done =
      single ? store<std::uint32_t>(address, ppc::register_to_single(bits)) : store<std::uint64_t>(address, bits);
  if (done && update) {
    gpr_[field_a(word)] = address;
  }
}

// ---- the special registers ----

template <class Link>
bool Ppc603<Link>::read_special(std::uint32_t number, std::uint32_t& value) {
  switch (number) {
  case 1:
    value = xer();
    return true;
  case 8:
    value = lr_;
    return true;
  case 9:
    value = ctr_;
    return true;
  default:
    break;
  }
  if ((msr_ & kPr) != 0) {
    program((number & 16) != 0 ? kPrivilegeCause : kIllegalCause);
    return false;
  }
  switch (number) {
  case 18:
    value = dsisr_;
    break;
  case 19:
    value = dar_;
    break;
  case 22:
    value = decrementer();
    break;
  case 25:
    value = sdr1_;
    break;
  case 26:
    value = srr0_;
    break;
  case 27:
    value = srr1_;
    break;
  case 272:
  case 273:
  case 274:
  case 275:
    value = sprg_[number & 3];
    break;
  case 282:
    value = ear_;
    break;
  case 287:
    value = version_;
    break;
  case 976:
    value = miss_address_;
    break;
  case 977:
    value = miss_compare_;
    break;
  case 978:
    value = hash1_;
    break;
  case 979:
    value = hash2_;
    break;
  case 980:
    value = fetch_miss_address_;
    break;
  case 981:
    value = fetch_miss_compare_;
    break;
  case 982:
    value = table_low_;
    break;
  case 1008:
    value = hid0_;
    break;
  case 1010:
    value = breakpoint_;
    break;
  default:
    if (number >= 528 && number < 536) {
      value = fetch_blocks_[number & 7];
    } else if (number >= 536 && number < 544) {
      value = data_blocks_[number & 7];
    } else {
      program(kIllegalCause);
      return false;
    }
  }
  return true;
}

template <class Link>
bool Ppc603<Link>::write_special(std::uint32_t number, std::uint32_t value) {
  switch (number) {
  case 1:
    xer_ = value & (kSo | 0x7F);
    overflow_ = value & kOv;
    carry_ = value & kCa;
    return true;
  case 8:
    lr_ = value;
    return true;
  case 9:
    ctr_ = value;
    return true;
  default:
    break;
  }
  if ((msr_ & kPr) != 0) {
    program((number & 16) != 0 ? kPrivilegeCause : kIllegalCause);
    return false;
  }
  const auto split = [this] { return std::uint64_t{clocks_ / timing_.time_base_clocks}; };
  switch (number) {
  case 18:
    dsisr_ = value;
    break;
  case 19:
    dar_ = value;
    break;
  case 22:
    set_decrementer(value);
    break;
  case 25:
    sdr1_ = value;
    break;
  case 26:
    srr0_ = value & ~3u;
    break;
  case 27:
    srr1_ = value;
    break;
  case 272:
  case 273:
  case 274:
  case 275:
    sprg_[number & 3] = value;
    break;
  case 282:
    ear_ = value;
    break;
  case 284:
    time_offset_ = ((time_base() & 0xFFFFFFFF00000000ull) | value) - split();
    break;
  case 285:
    time_offset_ = ((time_base() & 0xFFFFFFFFull) | std::uint64_t{value} << 32) - split();
    break;
  case 976:
  case 977:
  case 978:
  case 979:
  case 980:
  case 981:
    break; // to be read only
  case 982:
    table_low_ = value;
    break;
  case 1008:
    if ((value & ~hid0_ & kIcfi) != 0) {
      fetch_cache_ = {};
    }
    if ((value & ~hid0_ & kDcfi) != 0) {
      data_cache_ = {};
    }
    hid0_ = value;
    break;
  case 1010:
    breakpoint_ = value;
    break;
  default:
    if (number >= 528 && number < 536) {
      fetch_blocks_[number & 7] = value;
      flush_map();
    } else if (number >= 536 && number < 544) {
      data_blocks_[number & 7] = value;
      flush_map();
    } else {
      program(kIllegalCause);
      return false;
    }
  }
  return true;
}

// ---- the integer unit, the branches and the system ----

template <class Link>
void Ppc603<Link>::execute(std::uint32_t w) {
  using ppc::Op;
  const Op op = decode_(w);
  clocks_ += extra_[static_cast<std::size_t>(op)];
  const auto rs = [&] { return gpr_[field_d(w)]; };
  const auto ra = [&] { return gpr_[field_a(w)]; };
  const auto rb = [&] { return gpr_[field_b(w)]; };
  switch (op) {
  case Op::kTwi:
    if (trap(w, ra(), immediate(w))) {
      program(kTrapCause);
    }
    break;
  case Op::kTw:
    if (trap(w, ra(), rb())) {
      program(kTrapCause);
    }
    break;
  case Op::kMulli:
    gpr_[field_d(w)] = ra() * immediate(w);
    break;
  case Op::kSubfic: {
    const std::uint32_t a = ra();
    const std::uint32_t b = immediate(w);
    carry_ = b >= a ? kCa : 0;
    gpr_[field_d(w)] = b - a;
    break;
  }
  case Op::kCmpli:
    compare(w, ra() < (w & 0xFFFF), ra() > (w & 0xFFFF));
    break;
  case Op::kCmpi: {
    const auto a = static_cast<std::int32_t>(ra());
    const auto b = static_cast<std::int32_t>(immediate(w));
    compare(w, a<b, a> b);
    break;
  }
  case Op::kCmp: {
    const auto a = static_cast<std::int32_t>(ra());
    const auto b = static_cast<std::int32_t>(rb());
    compare(w, a<b, a> b);
    break;
  }
  case Op::kCmpl:
    compare(w, ra() < rb(), ra() > rb());
    break;
  case Op::kAddic:
  case Op::kAddicRc: {
    const std::uint32_t sum = ra() + immediate(w);
    carry_ = sum < immediate(w) ? kCa : 0;
    gpr_[field_d(w)] = sum;
    if (op == Op::kAddicRc) {
      record(sum);
    }
    break;
  }
  case Op::kAddi:
    gpr_[field_d(w)] = at_offset(w);
    break;
  case Op::kAddis:
    gpr_[field_d(w)] = base(w) + (w << 16);
    break;
  case Op::kOri:
    gpr_[field_a(w)] = rs() | (w & 0xFFFF);
    break;
  case Op::kOris:
    gpr_[field_a(w)] = rs() | w << 16;
    break;
  case Op::kXori:
    gpr_[field_a(w)] = rs() ^ (w & 0xFFFF);
    break;
  case Op::kXoris:
    gpr_[field_a(w)] = rs() ^ w << 16;
    break;
  case Op::kAndiRc:
    record(gpr_[field_a(w)] = rs() & w & 0xFFFF);
    break;
  case Op::kAndisRc:
    record(gpr_[field_a(w)] = rs() & w << 16);
    break;
  case Op::kRlwimi: {
    const std::uint32_t m = mask(w);
    logic(w, (std::rotl(rs(), static_cast<int>(field_b(w))) & m) | (ra() & ~m));
    break;
  }
  case Op::kRlwinm:
    logic(w, std::rotl(rs(), static_cast<int>(field_b(w))) & mask(w));
    break;
  case Op::kRlwnm:
    logic(w, std::rotl(rs(), static_cast<int>(rb() & 31)) & mask(w));
    break;

  case Op::kSubfc:
    add(w, ~ra(), rb(), 1, true);
    break;
  case Op::kSubf:
    add(w, ~ra(), rb(), 1, false);
    break;
  case Op::kNeg:
    add(w, ~ra(), 0, 1, false);
    break;
  case Op::kSubfe:
    add(w, ~ra(), rb(), carry_ >> 29, true);
    break;
  case Op::kSubfze:
    add(w, ~ra(), 0, carry_ >> 29, true);
    break;
  case Op::kSubfme:
    add(w, ~ra(), 0xFFFFFFFF, carry_ >> 29, true);
    break;
  case Op::kAddc:
    add(w, ra(), rb(), 0, true);
    break;
  case Op::kAdde:
    add(w, ra(), rb(), carry_ >> 29, true);
    break;
  case Op::kAddze:
    add(w, ra(), 0, carry_ >> 29, true);
    break;
  case Op::kAddme:
    add(w, ra(), 0xFFFFFFFF, carry_ >> 29, true);
    break;
  case Op::kAdd:
    add(w, ra(), rb(), 0, false);
    break;
  case Op::kMulhwu:
    result(w, static_cast<std::uint32_t>(std::uint64_t{ra()} * rb() >> 32));
    break;
  case Op::kMulhw:
    result(w, static_cast<std::uint32_t>(
                  (std::int64_t{static_cast<std::int32_t>(ra())} * static_cast<std::int32_t>(rb())) >> 32));
    break;
  case Op::kMullw: {
    const std::int64_t product = std::int64_t{static_cast<std::int32_t>(ra())} * static_cast<std::int32_t>(rb());
    overflow(w, product != static_cast<std::int32_t>(product));
    result(w, static_cast<std::uint32_t>(product));
    break;
  }
  case Op::kDivwu: {
    const std::uint32_t by = rb();
    overflow(w, by == 0);
    result(w, by == 0 ? 0 : ra() / by);
    break;
  }
  case Op::kDivw: {
    const auto a = static_cast<std::int32_t>(ra());
    const auto by = static_cast<std::int32_t>(rb());
    const bool impossible = by == 0 || (by == -1 && a == std::numeric_limits<std::int32_t>::min());
    overflow(w, impossible);
    result(w, impossible ? (a < 0 ? 0xFFFFFFFF : 0) : static_cast<std::uint32_t>(a / by));
    break;
  }

  case Op::kSlw:
    logic(w, (rb() & 32) != 0 ? 0 : rs() << (rb() & 31));
    break;
  case Op::kSrw:
    logic(w, (rb() & 32) != 0 ? 0 : rs() >> (rb() & 31));
    break;
  case Op::kSraw:
  case Op::kSrawi: {
    const auto value = static_cast<std::int32_t>(rs());
    const std::uint32_t count = op == Op::kSrawi ? static_cast<std::uint32_t>(field_b(w)) : rb() & 63;
    const std::uint32_t shift = std::min(count, 31u);
    const std::uint32_t lost = count > 31 ? 0xFFFFFFFF : (1u << shift) - 1;
    carry_ = value < 0 && (static_cast<std::uint32_t>(value) & lost) != 0 ? kCa : 0;
    logic(w, static_cast<std::uint32_t>(value >> shift));
    break;
  }
  case Op::kCntlzw:
    logic(w, static_cast<std::uint32_t>(std::countl_zero(rs())));
    break;
  case Op::kAnd:
    logic(w, rs() & rb());
    break;
  case Op::kAndc:
    logic(w, rs() & ~rb());
    break;
  case Op::kNor:
    logic(w, ~(rs() | rb()));
    break;
  case Op::kEqv:
    logic(w, ~(rs() ^ rb()));
    break;
  case Op::kXor:
    logic(w, rs() ^ rb());
    break;
  case Op::kOrc:
    logic(w, rs() | ~rb());
    break;
  case Op::kOr:
    logic(w, rs() | rb());
    break;
  case Op::kNand:
    logic(w, ~(rs() & rb()));
    break;
  case Op::kExtsh:
    logic(w, static_cast<std::uint32_t>(std::int32_t{static_cast<std::int16_t>(rs())}));
    break;
  case Op::kExtsb:
    logic(w, static_cast<std::uint32_t>(std::int32_t{static_cast<std::int8_t>(rs())}));
    break;

  case Op::kB: {
    const std::uint32_t to = static_cast<std::uint32_t>(static_cast<std::int32_t>(w << 6) >> 6) & ~3u;
    if ((w & 1) != 0) {
      lr_ = pc_ + 4;
    }
    next_ = (w & 2) != 0 ? to : pc_ + to;
    break;
  }
  case Op::kBc: {
    const bool taken = condition(w, true);
    if ((w & 1) != 0) {
      lr_ = pc_ + 4;
    }
    if (taken) {
      const std::uint32_t to = immediate(w) & ~3u;
      next_ = (w & 2) != 0 ? to : pc_ + to;
    }
    break;
  }
  case Op::kBclr: {
    const std::uint32_t to = lr_ & ~3u;
    const bool taken = condition(w, true);
    if ((w & 1) != 0) {
      lr_ = pc_ + 4;
    }
    if (taken) {
      next_ = to;
    }
    break;
  }
  case Op::kBcctr: {
    const bool taken = condition(w, false);
    if ((w & 1) != 0) {
      lr_ = pc_ + 4;
    }
    if (taken) {
      next_ = ctr_ & ~3u;
    }
    break;
  }
  case Op::kSc:
    exception(kCallVector, pc_ + 4);
    break;

  case Op::kMcrf:
    set_field(static_cast<int>(w >> 23 & 7), cr_ >> (28 - 4 * (w >> 18 & 7)) & 15);
    break;
  case Op::kCrnor:
    set_bit(w, !(bit(w >> 16 & 31) || bit(w >> 11 & 31)));
    break;
  case Op::kCrandc:
    set_bit(w, bit(w >> 16 & 31) && !bit(w >> 11 & 31));
    break;
  case Op::kCrxor:
    set_bit(w, bit(w >> 16 & 31) != bit(w >> 11 & 31));
    break;
  case Op::kCrnand:
    set_bit(w, !(bit(w >> 16 & 31) && bit(w >> 11 & 31)));
    break;
  case Op::kCrand:
    set_bit(w, bit(w >> 16 & 31) && bit(w >> 11 & 31));
    break;
  case Op::kCreqv:
    set_bit(w, bit(w >> 16 & 31) == bit(w >> 11 & 31));
    break;
  case Op::kCrorc:
    set_bit(w, bit(w >> 16 & 31) || !bit(w >> 11 & 31));
    break;
  case Op::kCror:
    set_bit(w, bit(w >> 16 & 31) || bit(w >> 11 & 31));
    break;
  case Op::kMfcr:
    gpr_[field_d(w)] = cr_;
    break;
  case Op::kMtcrf: {
    std::uint32_t fields = 0;
    for (std::uint32_t i = 0; i < 8; ++i) {
      fields |= (w >> (12 + i) & 1) != 0 ? 0xFu << (4 * i) : 0;
    }
    cr_ = (cr_ & ~fields) | (rs() & fields);
    break;
  }
  case Op::kMcrxr:
    set_field(static_cast<int>(w >> 23 & 7), xer() >> 28);
    xer_ &= 0x7F;
    carry_ = overflow_ = 0;
    break;

  case Op::kMfspr: {
    std::uint32_t value = 0;
    if (read_special(static_cast<std::uint32_t>(field_b(w) << 5 | field_a(w)), value)) {
      gpr_[field_d(w)] = value;
    }
    break;
  }
  case Op::kMtspr:
    write_special(static_cast<std::uint32_t>(field_b(w) << 5 | field_a(w)), rs());
    break;
  case Op::kMftb: {
    const std::uint64_t now = time_base();
    gpr_[field_d(w)] = static_cast<std::uint32_t>((field_b(w) << 5 | field_a(w)) == 269 ? now >> 32 : now);
    break;
  }
  case Op::kMfmsr:
    if (privileged()) {
      gpr_[field_d(w)] = msr_;
    }
    break;
  case Op::kMtmsr:
    if (privileged()) {
      set_msr(rs());
    }
    break;
  case Op::kRfi:
    if (privileged()) {
      next_ = srr0_ & ~3u;
      set_msr((msr_ & 0x10000) | (srr1_ & 0xFF73));
    }
    break;
  case Op::kMtsr:
  case Op::kMtsrin:
    if (privileged()) {
      auto& segment = segments_[op == Op::kMtsr ? field_a(w) & 15 : rb() >> 28];
      if (segment != rs()) {
        segment = rs();
        flush_map();
      }
    }
    break;
  case Op::kMfsr:
  case Op::kMfsrin:
    if (privileged()) {
      gpr_[field_d(w)] = segments_[op == Op::kMfsr ? field_a(w) & 15 : rb() >> 28];
    }
    break;
  case Op::kIsync:
  case Op::kSync:
  case Op::kEieio:
    break;
  case Op::kTlbsync:
    static_cast<void>(privileged());
    break;
  case Op::kTlbie:
    if (privileged()) {
      const std::size_t index = rb() >> 12 & 31;
      fetch_tlb_.sets[index] = {};
      data_tlb_.sets[index] = {};
      flush_map();
    }
    break;
  case Op::kTlbld:
    if (privileged()) {
      load_translation(data_tlb_, rb(), miss_compare_);
    }
    break;
  case Op::kTlbli:
    if (privileged()) {
      load_translation(fetch_tlb_, rb(), fetch_miss_compare_);
    }
    break;

  case Op::kDcbt:
    break; // a hint, which the 603 takes; what it saves isn't counted
  case Op::kDcbst:
  case Op::kDcbf:
  case Op::kDcbi: {
    if (op == Op::kDcbi && !privileged()) {
      break;
    }
    std::uint32_t physical = 0;
    std::uint32_t attributes = 0;
    if (translate(at_index(w), op == Op::kDcbi ? Access::kStore : Access::kLoad, physical, attributes)) {
      clear_line(data_cache_, physical, op != Op::kDcbi);
    }
    break;
  }
  case Op::kIcbi: {
    std::uint32_t physical = 0;
    std::uint32_t attributes = 0;
    if (translate(at_index(w), Access::kLoad, physical, attributes)) {
      clear_line(fetch_cache_, physical, false);
    }
    break;
  }
  case Op::kDcbz: {
    const std::uint32_t address = at_index(w) & ~31u;
    std::uint32_t physical = 0;
    std::uint32_t attributes = 0;
    if (!translate(address, Access::kStore, physical, attributes)) {
      break;
    }
    if ((attributes & (kUncached | kWriteThrough)) != 0) {
      alignment(w, at_index(w));
      break;
    }
    const std::uint64_t before = clocks_;
    for (std::uint32_t i = 0; i < 32; i += 8) {
      store<std::uint64_t>(address + i, 0);
    }
    clocks_ = before + 1; // the line is made in the cache, not fetched
    break;
  }

  case Op::kLwz:
    load_to<std::uint32_t>(w, at_offset(w), false, false);
    break;
  case Op::kLwzu:
    load_to<std::uint32_t>(w, at_offset(w), true, false);
    break;
  case Op::kLbz:
    load_to<std::uint8_t>(w, at_offset(w), false, false);
    break;
  case Op::kLbzu:
    load_to<std::uint8_t>(w, at_offset(w), true, false);
    break;
  case Op::kLhz:
    load_to<std::uint16_t>(w, at_offset(w), false, false);
    break;
  case Op::kLhzu:
    load_to<std::uint16_t>(w, at_offset(w), true, false);
    break;
  case Op::kLha:
    load_to<std::uint16_t>(w, at_offset(w), false, true);
    break;
  case Op::kLhau:
    load_to<std::uint16_t>(w, at_offset(w), true, true);
    break;
  case Op::kStw:
    store_from<std::uint32_t>(w, at_offset(w), false);
    break;
  case Op::kStwu:
    store_from<std::uint32_t>(w, at_offset(w), true);
    break;
  case Op::kStb:
    store_from<std::uint8_t>(w, at_offset(w), false);
    break;
  case Op::kStbu:
    store_from<std::uint8_t>(w, at_offset(w), true);
    break;
  case Op::kSth:
    store_from<std::uint16_t>(w, at_offset(w), false);
    break;
  case Op::kSthu:
    store_from<std::uint16_t>(w, at_offset(w), true);
    break;
  case Op::kLwzx:
    load_to<std::uint32_t>(w, at_index(w), false, false);
    break;
  case Op::kLwzux:
    load_to<std::uint32_t>(w, at_index(w), true, false);
    break;
  case Op::kLbzx:
    load_to<std::uint8_t>(w, at_index(w), false, false);
    break;
  case Op::kLbzux:
    load_to<std::uint8_t>(w, at_index(w), true, false);
    break;
  case Op::kLhzx:
    load_to<std::uint16_t>(w, at_index(w), false, false);
    break;
  case Op::kLhzux:
    load_to<std::uint16_t>(w, at_index(w), true, false);
    break;
  case Op::kLhax:
    load_to<std::uint16_t>(w, at_index(w), false, true);
    break;
  case Op::kLhaux:
    load_to<std::uint16_t>(w, at_index(w), true, true);
    break;
  case Op::kStwx:
    store_from<std::uint32_t>(w, at_index(w), false);
    break;
  case Op::kStwux:
    store_from<std::uint32_t>(w, at_index(w), true);
    break;
  case Op::kStbx:
    store_from<std::uint8_t>(w, at_index(w), false);
    break;
  case Op::kStbux:
    store_from<std::uint8_t>(w, at_index(w), true);
    break;
  case Op::kSthx:
    store_from<std::uint16_t>(w, at_index(w), false);
    break;
  case Op::kSthux:
    store_from<std::uint16_t>(w, at_index(w), true);
    break;

  case Op::kLmw:
  case Op::kStmw: {
    std::uint32_t address = at_offset(w);
    if ((address & 3) != 0) {
      alignment(w, address);
      break;
    }
    for (std::size_t reg = field_d(w); reg < 32; ++reg, address += 4) {
      if (op == Op::kLmw ? !load<std::uint32_t>(address, gpr_[reg]) : !store<std::uint32_t>(address, gpr_[reg])) {
        break;
      }
      ++clocks_;
    }
    break;
  }
  case Op::kLswi:
    load_string(base(w), (w >> 21) & 31, field_b(w) == 0 ? 32 : w >> 11 & 31);
    break;
  case Op::kStswi:
    store_string(base(w), (w >> 21) & 31, field_b(w) == 0 ? 32 : w >> 11 & 31);
    break;
  case Op::kLswx:
    load_string(at_index(w), (w >> 21) & 31, xer_ & 0x7F);
    break;
  case Op::kStswx:
    store_string(at_index(w), (w >> 21) & 31, xer_ & 0x7F);
    break;
  case Op::kLwarx:
  case Op::kStwcx: {
    const std::uint32_t address = at_index(w);
    if ((address & 3) != 0) {
      alignment(w, address);
      break;
    }
    if (op == Op::kLwarx) {
      std::uint32_t value = 0;
      if (load<std::uint32_t>(address, value)) {
        gpr_[field_d(w)] = value;
        reserved_ = true;
      }
      break;
    }
    if (reserved_ && !store<std::uint32_t>(address, rs())) {
      break;
    }
    set_field(0, (reserved_ ? 2u : 0u) | xer_ >> 31);
    reserved_ = false;
    break;
  }
  case Op::kLwbrx: {
    std::uint32_t value = 0;
    if (load<std::uint32_t>(at_index(w), value)) {
      gpr_[field_d(w)] = ppc::turn(value);
    }
    break;
  }
  case Op::kStwbrx:
    store<std::uint32_t>(at_index(w), ppc::turn(rs()));
    break;
  case Op::kLhbrx: {
    std::uint16_t value = 0;
    if (load<std::uint16_t>(at_index(w), value)) {
      gpr_[field_d(w)] = ppc::turn(value) >> 16;
    }
    break;
  }
  case Op::kSthbrx:
    store<std::uint16_t>(at_index(w), static_cast<std::uint16_t>(ppc::turn(rs()) >> 16));
    break;
  case Op::kEciwx:
  case Op::kEcowx: {
    const std::uint32_t address = at_index(w);
    if ((ear_ & 0x80000000u) == 0) {
      access_fault(address, op == Op::kEcowx ? Access::kStore : Access::kLoad, 0x00100000);
    } else if (op == Op::kEcowx) {
      store<std::uint32_t>(address, rs());
    } else {
      load<std::uint32_t>(address, gpr_[field_d(w)]);
    }
    break;
  }

  case Op::kLfs:
    load_float(w, at_offset(w), false, true);
    break;
  case Op::kLfsu:
    load_float(w, at_offset(w), true, true);
    break;
  case Op::kLfd:
    load_float(w, at_offset(w), false, false);
    break;
  case Op::kLfdu:
    load_float(w, at_offset(w), true, false);
    break;
  case Op::kStfs:
    store_float(w, at_offset(w), false, true);
    break;
  case Op::kStfsu:
    store_float(w, at_offset(w), true, true);
    break;
  case Op::kStfd:
    store_float(w, at_offset(w), false, false);
    break;
  case Op::kStfdu:
    store_float(w, at_offset(w), true, false);
    break;
  case Op::kLfsx:
    load_float(w, at_index(w), false, true);
    break;
  case Op::kLfsux:
    load_float(w, at_index(w), true, true);
    break;
  case Op::kLfdx:
    load_float(w, at_index(w), false, false);
    break;
  case Op::kLfdux:
    load_float(w, at_index(w), true, false);
    break;
  case Op::kStfsx:
    store_float(w, at_index(w), false, true);
    break;
  case Op::kStfsux:
    store_float(w, at_index(w), true, true);
    break;
  case Op::kStfdx:
    store_float(w, at_index(w), false, false);
    break;
  case Op::kStfdux:
    store_float(w, at_index(w), true, false);
    break;
  case Op::kStfiwx:
    if (has_float()) {
      if ((at_index(w) & 3) != 0) {
        alignment(w, at_index(w));
      } else {
        store<std::uint32_t>(at_index(w), static_cast<std::uint32_t>(fpr_[field_d(w)]));
      }
    }
    break;

  case Op::kIllegal:
  case Op::kCount:
    program(kIllegalCause);
    break;
  default:
    if (has_float()) {
      execute_float(op, w);
    }
    break;
  }
}

// ---- floating point ----

template <class Link>
void Ppc603<Link>::summarise() {
  using namespace ppc::fpscr;
  fpscr_ &= ~(kVx | kFex);
  if ((fpscr_ & kInvalid) != 0) {
    fpscr_ |= kVx;
  }
  if ((fpscr_ >> 22 & fpscr_ & 0xF8) != 0) { // each exception's bit against its enabling one
    fpscr_ |= kFex;
  }
}

template <class Link>
bool Ppc603<Link>::raise(std::uint32_t bits) {
  if ((bits & ~fpscr_ & ppc::fpscr::kSticky) != 0) {
    fpscr_ |= ppc::fpscr::kFx;
  }
  fpscr_ |= bits;
  summarise();
  return (fpscr_ & ppc::fpscr::kFex) != 0;
}

template <class Link>
void Ppc603<Link>::float_done(std::uint32_t word, std::uint64_t bits, bool single) {
  fpr_[field_d(word)] = bits;
  last_result_ = bits;
  last_single_ = single;
  lazy_class_ = true;
  float_record(word);
}

// A result that isn't an ordinary number: which it is to be, and what the status says of it.
template <class Link>
void Ppc603<Link>::special_result(std::uint32_t word, std::uint64_t a, std::uint64_t b, std::uint64_t c,
                                  std::uint64_t bits, std::uint32_t invalid, bool divide_by_zero, bool single,
                                  bool negate) {
  using namespace ppc::fpscr;
  std::uint32_t raised = 0;
  if (ppc::is_nan(bits)) {
    if (ppc::is_signalling(a) || ppc::is_signalling(b) || ppc::is_signalling(c)) {
      raised = kVxSnan;
    }
    if (ppc::is_nan(a) || ppc::is_nan(b) || ppc::is_nan(c)) {
      bits = (ppc::is_nan(a) ? a : ppc::is_nan(b) ? b : c) | ppc::kQuiet;
      if (single) {
        bits &= ~0x1FFFFFFFull;
      }
    } else {
      raised = invalid;
      bits = ppc::kDefaultNan;
    }
  } else {
    if (negate) {
      bits ^= ppc::kSign;
    }
    if (divide_by_zero) {
      raised = kZx;
    } else if (!ppc::is_infinite(a) && !ppc::is_infinite(b) && !ppc::is_infinite(c)) {
      raised = kOx | kXx | kFi;
    }
  }
  const bool enabled = raised != 0 && raise(raised);
  const bool withheld =
      ((raised & kInvalid) != 0 && (fpscr_ & kVe) != 0) || ((raised & kZx) != 0 && (fpscr_ & kZe) != 0);
  if (!withheld) {
    float_done(word, bits, single);
  } else {
    float_record(word);
  }
  if (enabled && (msr_ & (kFe0 | kFe1)) != 0) {
    program(kFloatCause);
  }
}

template <class Link>
template <bool Single, class Compute, class Inexact>
void Ppc603<Link>::arithmetic(std::uint32_t word, double a, double b, std::uint32_t invalid, Compute compute,
                              Inexact inexact) {
  double value = compute(a, b);
  const double exact = value;
  if constexpr (Single) {
    value = static_cast<double>(static_cast<float>(value));
  }
  const auto bits = std::bit_cast<std::uint64_t>(value);
  if ((bits & ~ppc::kSign) >= ppc::kInfinity) [[unlikely]] {
    special_result(word, std::bit_cast<std::uint64_t>(a), std::bit_cast<std::uint64_t>(b), 0, bits, invalid,
                   invalid == ppc::fpscr::kVxIdi && b == 0, Single, false);
    return;
  }
  if ((fpscr_ & ppc::fpscr::kXx) == 0 && (value != exact || inexact(a, b, value))) {
    raise(ppc::fpscr::kXx | ppc::fpscr::kFi);
  }
  float_done(word, bits, Single);
}

template <class Link>
template <bool Single>
void Ppc603<Link>::multiply_add(std::uint32_t word, bool subtract, bool negate) {
  const double a = number(field_a(word));
  const double b = number(field_b(word));
  const double c = number(field_c(word));
  double value = std::fma(a, c, subtract ? -b : b);
  const double exact = value;
  if constexpr (Single) {
    value = static_cast<double>(static_cast<float>(value));
  }
  auto bits = std::bit_cast<std::uint64_t>(value);
  if ((bits & ~ppc::kSign) >= ppc::kInfinity) [[unlikely]] {
    const bool product_invalid = (std::isinf(a) && c == 0) || (a == 0 && std::isinf(c));
    special_result(word, fpr_[field_a(word)], fpr_[field_b(word)], fpr_[field_c(word)], bits,
                   product_invalid ? ppc::fpscr::kVxImz : ppc::fpscr::kVxIsi, false, Single, negate);
    return;
  }
  if ((fpscr_ & ppc::fpscr::kXx) == 0) {
    const double product = a * c;
    const double sum = product + (subtract ? -b : b);
    if (value != exact || std::fma(a, c, -product) != 0 || sum - product != (subtract ? -b : b)) {
      raise(ppc::fpscr::kXx | ppc::fpscr::kFi);
    }
  }
  if (negate) {
    bits ^= ppc::kSign;
  }
  float_done(word, bits, Single);
}

template <class Link>
void Ppc603<Link>::compare_float(std::uint32_t word, bool ordered) {
  using namespace ppc::fpscr;
  const std::uint64_t a_bits = fpr_[field_a(word)];
  const std::uint64_t b_bits = fpr_[field_b(word)];
  const double a = number(field_a(word));
  const double b = number(field_b(word));
  std::uint32_t answer = a < b ? 8 : a > b ? 4 : 2;
  bool enabled = false;
  settle_status();
  if (ppc::is_nan(a_bits) || ppc::is_nan(b_bits)) {
    answer = 1;
    const bool signalling = ppc::is_signalling(a_bits) || ppc::is_signalling(b_bits);
    std::uint32_t raised = signalling ? kVxSnan : 0;
    if (ordered && (!signalling || (fpscr_ & kVe) == 0)) {
      raised |= kVxVc;
    }
    enabled = raised != 0 && raise(raised);
  }
  fpscr_ = (fpscr_ & ~0xF000u) | answer << 12;
  set_field(static_cast<int>(word >> 23 & 7), answer);
  if (enabled && (msr_ & (kFe0 | kFe1)) != 0) {
    program(kFloatCause);
  }
}

template <class Link>
void Ppc603<Link>::to_integer(std::uint32_t word, bool truncate) {
  using namespace ppc::fpscr;
  const std::uint64_t source = fpr_[field_b(word)];
  const double value = number(field_b(word));
  std::uint32_t whole = 0;
  std::uint32_t raised = 0;
  if (ppc::is_nan(source)) {
    whole = 0x80000000u;
    raised = kVxCvi | (ppc::is_signalling(source) ? kVxSnan : 0);
  } else {
    const double rounded = truncate ? std::trunc(value) : std::nearbyint(value);
    if (rounded > 2147483647.0) {
      whole = 0x7FFFFFFF;
      raised = kVxCvi;
    } else if (rounded < -2147483648.0) {
      whole = 0x80000000u;
      raised = kVxCvi;
    } else {
      whole = static_cast<std::uint32_t>(static_cast<std::int32_t>(rounded));
      if (rounded != value) {
        raised = kXx | kFi;
      }
    }
  }
  const bool enabled = raised != 0 && raise(raised);
  if ((raised & kVxCvi) == 0 || (fpscr_ & kVe) == 0) {
    fpr_[field_d(word)] = 0xFFF8000000000000ull | whole;
  }
  float_record(word);
  if (enabled && (msr_ & (kFe0 | kFe1)) != 0) {
    program(kFloatCause);
  }
}

template <class Link>
void Ppc603<Link>::execute_float(ppc::Op op, std::uint32_t w) {
  using ppc::Op;
  using namespace ppc::fpscr;
  const double a = number(field_a(w));
  const double b = number(field_b(w));
  const double c = number(field_c(w));
  const auto move = [&](std::uint64_t bits) {
    fpr_[field_d(w)] = bits;
    float_record(w);
  };
  const auto plus = [](double x, double y) { return x + y; };
  const auto minus = [](double x, double y) { return x - y; };
  const auto times = [](double x, double y) { return x * y; };
  const auto over = [](double x, double y) { return x / y; };
  const auto sum_lost = [](double x, double y, double r) { return r - x != y || r - y != x; };
  const auto difference_lost = [](double x, double y, double r) { return x - r != y || r + y != x; };
  const auto product_lost = [](double x, double y, double r) { return std::fma(x, y, -r) != 0; };
  const auto quotient_lost = [](double x, double y, double r) { return std::fma(r, y, -x) != 0; };
  switch (op) {
  case Op::kFadd:
    arithmetic<false>(w, a, b, kVxIsi, plus, sum_lost);
    break;
  case Op::kFadds:
    arithmetic<true>(w, a, b, kVxIsi, plus, sum_lost);
    break;
  case Op::kFsub:
    arithmetic<false>(w, a, b, kVxIsi, minus, difference_lost);
    break;
  case Op::kFsubs:
    arithmetic<true>(w, a, b, kVxIsi, minus, difference_lost);
    break;
  case Op::kFmul:
    arithmetic<false>(w, a, c, kVxImz, times, product_lost);
    break;
  case Op::kFmuls:
    arithmetic<true>(w, a, c, kVxImz, times, product_lost);
    break;
  case Op::kFdiv:
  case Op::kFdivs: {
    // 0/0 is another exception than infinity over infinity.
    const std::uint32_t invalid = a == 0 && b == 0 ? kVxZdz : kVxIdi;
    if (op == Op::kFdiv) {
      arithmetic<false>(w, a, b, invalid, over, quotient_lost);
    } else {
      arithmetic<true>(w, a, b, invalid, over, quotient_lost);
    }
    break;
  }
  case Op::kFmadd:
    multiply_add<false>(w, false, false);
    break;
  case Op::kFmsub:
    multiply_add<false>(w, true, false);
    break;
  case Op::kFnmadd:
    multiply_add<false>(w, false, true);
    break;
  case Op::kFnmsub:
    multiply_add<false>(w, true, true);
    break;
  case Op::kFmadds:
    multiply_add<true>(w, false, false);
    break;
  case Op::kFmsubs:
    multiply_add<true>(w, true, false);
    break;
  case Op::kFnmadds:
    multiply_add<true>(w, false, true);
    break;
  case Op::kFnmsubs:
    multiply_add<true>(w, true, true);
    break;
  case Op::kFres:
    // An estimate, good to one part in 256 on the chip; how it errs isn't known, so this errs less.
    arithmetic<true>(w, 1.0, b, kVxIdi, over, [](double, double, double) { return false; });
    break;
  case Op::kFrsqrte: {
    const std::uint64_t bits = fpr_[field_b(w)];
    if ((bits & ppc::kSign) != 0 && !ppc::is_zero(bits) && !ppc::is_nan(bits)) {
      special_result(w, 0, 0, 0, ppc::kDefaultNan, kVxSqrt, false, false, false);
    } else {
      const double value = 1.0 / std::sqrt(b);
      const auto answer = std::bit_cast<std::uint64_t>(value);
      if ((answer & ~ppc::kSign) >= ppc::kInfinity) {
        special_result(w, 0, bits, 0, answer, kVxSqrt, true, false, false);
      } else {
        float_done(w, answer & ~0xFFFFFFull, false);
      }
    }
    break;
  }
  case Op::kFrsp: {
    const auto single = static_cast<double>(static_cast<float>(b));
    const auto bits = std::bit_cast<std::uint64_t>(single);
    if ((bits & ~ppc::kSign) >= ppc::kInfinity) {
      special_result(w, 0, fpr_[field_b(w)], 0, bits, 0, false, true, false);
      break;
    }
    if (single != b && (fpscr_ & kXx) == 0) {
      raise(kXx | kFi);
    }
    float_done(w, bits, true);
    break;
  }
  case Op::kFsel:
    move(a >= 0 ? fpr_[field_c(w)] : fpr_[field_b(w)]);
    break;
  case Op::kFctiw:
    to_integer(w, false);
    break;
  case Op::kFctiwz:
    to_integer(w, true);
    break;
  case Op::kFcmpu:
    compare_float(w, false);
    break;
  case Op::kFcmpo:
    compare_float(w, true);
    break;
  case Op::kFneg:
    move(fpr_[field_b(w)] ^ ppc::kSign);
    break;
  case Op::kFmr:
    move(fpr_[field_b(w)]);
    break;
  case Op::kFnabs:
    move(fpr_[field_b(w)] | ppc::kSign);
    break;
  case Op::kFabs:
    move(fpr_[field_b(w)] & ~ppc::kSign);
    break;

  case Op::kMffs:
    move(0xFFF8000000000000ull | status());
    break;
  case Op::kMcrfs: {
    settle_status();
    const int shift = 28 - 4 * static_cast<int>(w >> 18 & 7);
    set_field(static_cast<int>(w >> 23 & 7), fpscr_ >> shift & 15);
    fpscr_ &= ~((0xFu << shift) & (kFx | kSticky));
    summarise();
    break;
  }
  case Op::kMtfsb1:
  case Op::kMtfsb0:
  case Op::kMtfsfi:
  case Op::kMtfsf: {
    settle_status();
    const std::uint32_t one = 0x80000000u >> (w >> 21 & 31);
    if (op == Op::kMtfsb1) {
      if ((one & ~fpscr_ & kSticky) != 0) {
        fpscr_ |= kFx;
      }
      fpscr_ |= one;
    } else if (op == Op::kMtfsb0) {
      fpscr_ &= ~one;
    } else {
      std::uint32_t fields = 0;
      std::uint32_t value = 0;
      if (op == Op::kMtfsfi) {
        const int shift = 28 - 4 * static_cast<int>(w >> 23 & 7);
        fields = 0xFu << shift;
        value = (w >> 12 & 15) << shift;
      } else {
        for (std::uint32_t i = 0; i < 8; ++i) {
          fields |= (w >> (17 + i) & 1) != 0 ? 0xFu << (4 * i) : 0;
        }
        value = static_cast<std::uint32_t>(fpr_[field_b(w)]);
      }
      fpscr_ = (fpscr_ & ~fields) | (value & fields);
    }
    summarise();
    ppc::set_rounding(fpscr_ & kRound);
    float_record(w);
    break;
  }
  default:
    program(kIllegalCause);
    break;
  }
}

// ---- the state ----

template <class Link>
void Ppc603<Link>::sync_state(emu::StateArchive& archive) {
  settle_status();
  archive.section("PowerPC603", 1, [&] {
    archive.sync("Clocks", clocks_);
    archive.sync("Pc", pc_);
    archive.sync_array("Gpr", std::span(gpr_));
    archive.sync_array("OtherGpr", std::span(other_gpr_));
    archive.sync_array("Fpr", std::span(fpr_));
    archive.sync("Cr", cr_);
    archive.sync("Lr", lr_);
    archive.sync("Ctr", ctr_);
    archive.sync("Xer", xer_);
    archive.sync("Carry", carry_);
    archive.sync("Overflow", overflow_);
    archive.sync("Fpscr", fpscr_);
    archive.sync("Msr", msr_);
    archive.sync("Srr0", srr0_);
    archive.sync("Srr1", srr1_);
    archive.sync("Dsisr", dsisr_);
    archive.sync("Dar", dar_);
    archive.sync("Sdr1", sdr1_);
    archive.sync("Ear", ear_);
    archive.sync_array("Sprg", std::span(sprg_));
    archive.sync_array("Segments", std::span(segments_));
    archive.sync_array("FetchBlocks", std::span(fetch_blocks_));
    archive.sync_array("DataBlocks", std::span(data_blocks_));
    archive.sync("MissAddress", miss_address_);
    archive.sync("MissCompare", miss_compare_);
    archive.sync("Hash1", hash1_);
    archive.sync("Hash2", hash2_);
    archive.sync("FetchMissAddress", fetch_miss_address_);
    archive.sync("FetchMissCompare", fetch_miss_compare_);
    archive.sync("TableLow", table_low_);
    archive.sync("Hid0", hid0_);
    archive.sync("Breakpoint", breakpoint_);
    for (Tlb* tlb : {&fetch_tlb_, &data_tlb_}) {
      for (auto& set : tlb->sets) {
        for (auto& entry : set) {
          archive.sync("TlbSpace", entry.space);
          archive.sync("TlbTag", entry.tag);
          archive.sync("TlbLow", entry.low);
        }
      }
      archive.sync("TlbOldest", tlb->oldest);
    }
    for (CacheTags* cache : {&fetch_cache_, &data_cache_}) {
      for (auto& set : cache->lines) {
        archive.sync_array("CacheLines", std::span(set));
      }
      archive.sync_array("CacheOldest", std::span(cache->oldest));
    }
    archive.sync("Reserved", reserved_);
    archive.sync("Interrupt", interrupt_);
    archive.sync("DecrementerPending", decrementer_pending_);
    archive.sync("Asleep", asleep_);
    archive.sync("TimeOffset", time_offset_);
    archive.sync("DecrementerZero", decrementer_zero_);
    archive.sync("DecrementerDue", decrementer_due_);
    // Which line was fetched last decides what the next fetch costs.
    archive.sync("FetchLine", fetch_line_);
  });
  if (archive.is_reading()) {
    memory_replaced();
  }
  flush_map();
}

} // namespace vitrine::devices
