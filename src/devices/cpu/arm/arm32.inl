// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <bit>
#include <cstring>

namespace vitrine::devices {

namespace arm32_detail {

// Bit n of an entry: whether the condition holds with N, Z, C and V as the bits 3 to 0 of n.
inline constexpr std::array<std::uint16_t, 16> kConditions = [] {
  std::array<std::uint16_t, 16> table{};
  for (unsigned flags = 0; flags < 16; ++flags) {
    const bool n = (flags & 8) != 0;
    const bool z = (flags & 4) != 0;
    const bool c = (flags & 2) != 0;
    const bool v = (flags & 1) != 0;
    const std::array<bool, 8> holds{z, c, n, v, c && !z, n == v, !z && n == v, true};
    for (unsigned code = 0; code < 16; ++code) {
      if (holds[code >> 1] != ((code & 1) != 0)) {
        table[code] = static_cast<std::uint16_t>(table[code] | 1u << flags);
      }
    }
  }
  return table;
}();

inline std::uint32_t load_word(const std::uint8_t* at) {
  std::uint32_t word = 0;
  std::memcpy(&word, at, sizeof(word));
  if constexpr (std::endian::native == std::endian::big) {
    word = word >> 24 | (word >> 8 & 0xFF00) | (word << 8 & 0xFF0000) | word << 24;
  }
  return word;
}

inline void store_word(std::uint8_t* at, std::uint32_t word) {
  if constexpr (std::endian::native == std::endian::big) {
    word = word >> 24 | (word >> 8 & 0xFF00) | (word << 8 & 0xFF0000) | word << 24;
  }
  std::memcpy(at, &word, sizeof(word));
}

} // namespace arm32_detail

template <class Link>
void Arm32<Link>::reset() {
  const std::uint32_t old_pc = next_;
  const std::uint32_t old_cpsr = cpsr_;
  control_ = first_control();
  pipeline_count_ = 0;
  sequential_ = false;
  tlb_.fill({});
  tlb_next_ = 0;
  cache_.flush();
  pending_.fill({});
  bus_free_ = time_;
  // Supervisor26, unless there are pins for the 32-bit modes: otherwise the program turns them on.
  const std::uint32_t mode = model_.core_only ? kSupervisorMode : 3;
  change_mode(mode);
  cpsr_ = mode | kIrqDisable | kFiqDisable;
  r_[kLink] = old_pc;
  spsr_[bank_of(cpsr_)] = old_cpsr;
  next_ = 0;
  forget_pages();
  update_attention();
}

template <class Link>
void Arm32<Link>::forget_pages() {
  for (Page& page : pages_) {
    page.number = kNoPage;
  }
  line_ = kNoLine;
}

template <class Link>
void Arm32<Link>::forget_translation(const Translation& entry) {
  if (entry.mask == 0) {
    return;
  }
  const std::uint32_t first = entry.virtual_base >> 12;
  const std::uint32_t count = (~entry.mask >> 12) + 1;
  for (std::uint32_t i = 0; i < count; ++i) {
    Page& page = pages_[(first + i) % kPages];
    if (page.number == first + i) {
      page.number = kNoPage;
    }
  }
  if ((line_ & entry.mask) == entry.virtual_base) {
    line_ = kNoLine;
  }
}

template <class Link>
void Arm32<Link>::run(std::int64_t until) {
  deadline_ = until;
  while (time_ < deadline_) {
    if (attention_ && !attend()) {
      continue;
    }
    const std::uint32_t address = next_;
    std::uint32_t instruction;
    if (pipeline_count_ > 0) [[unlikely]] {
      instruction = pipeline_[0];
      time_ += clock_;
      pipeline_[0] = pipeline_[1];
      --pipeline_count_;
      update_attention();
    } else if ((address & ~15u) == (line_ & ~15u) && (line_ & 1) != 0) {
      time_ += clock_;
      instruction = arm32_detail::load_word(line_memory_ + (address & 15));
    } else {
      instruction = fetch(address);
      if (next_ != address) { // a prefetch abort
        continue;
      }
    }
    r_[kPc] = address + 8;
    next_ = address + 4;
    if ((arm32_detail::kConditions[instruction >> 28] >> (cpsr_ >> 28) & 1) != 0) {
      execute(instruction);
    }
  }
}

template <class Link>
bool Arm32<Link>::attend() {
  if (fiq_ && (cpsr_ & kFiqDisable) == 0) {
    if (step_hook_) {
      step_hook_(-1);
    }
    enter(0x1C, kFiqMode, next_ + 4);
    return false;
  }
  if (irq_ && (cpsr_ & kIrqDisable) == 0) {
    if (step_hook_) {
      step_hook_(-2);
    }
    enter(0x18, kIrqMode, next_ + 4);
    return false;
  }
  if (step_hook_) {
    step_hook_(next_);
  }
  return true;
}

// ---- Memory -----------------------------------------------------------------------------------------------------

template <class Link>
std::uint32_t Arm32<Link>::fetch(std::uint32_t address) {
  const Page* page = find_page(address, user() ? kUserRead : kPrivilegedRead);
  if (page == nullptr) {
    time_ += clock_;
    r_[kPc] = address + 8;
    enter(0x0C, kAbortMode, address + 4);
    return 0;
  }
  if (page->memory != nullptr && (control_ & kCacheOn) != 0) {
    const std::uint32_t tag = Arm32Cache::tag_of(address);
    if (cache_.holds(address)) {
      time_ += clock_;
    } else if (page->cacheable) {
      wait_for_writes();
      time_ += clock_;
      use_bus(page->first + 3 * page->next);
      cache_.install(address);
      sequential_ = false;
    } else {
      wait_for_writes();
      use_bus(sequential_ ? page->next : page->first);
      sequential_ = true;
      return arm32_detail::load_word(page->memory + (address & 0xFFC));
    }
    line_ = tag;
    line_memory_ = page->memory + (address & 0xFF0);
    return arm32_detail::load_word(page->memory + (address & 0xFFC));
  }
  wait_for_writes();
  use_bus(sequential_ ? page->next : page->first);
  sequential_ = true;
  if (page->memory == nullptr) {
    return link_.read_device(page->physical | (address & 0xFFC), false);
  }
  return arm32_detail::load_word(page->memory + (address & 0xFFC));
}

template <class Link>
const typename Arm32<Link>::Page* Arm32<Link>::find_page(std::uint32_t address, std::uint8_t need) {
  const Page& page = pages_[(address >> 12) % kPages];
  if (page.number == address >> 12 && (page.rights & need) != 0) {
    return &page;
  }
  return translate(address, need);
}

template <class Link>
void Arm32<Link>::fill_page(Page& page, std::uint32_t address, std::uint32_t physical) {
  const auto memory = link_.memory(physical);
  page.number = address >> 12;
  page.physical = physical;
  page.memory = memory.bytes;
  page.writable = memory.writable;
  page.first = memory.first;
  page.next = memory.next;
}

template <class Link>
std::uint32_t Arm32<Link>::read_table(std::uint32_t physical) {
  const auto memory = link_.memory(physical & ~0xFFFu);
  wait_for_writes();
  use_bus(memory.first);
  sequential_ = false;
  return memory.bytes == nullptr ? 0 : arm32_detail::load_word(memory.bytes + (physical & 0xFFC));
}

// ARM7500FE data sheet, figure 7-10. Null, with the fault's code in fault_code_, if the access isn't allowed.
template <class Link>
const typename Arm32<Link>::Page* Arm32<Link>::translate(std::uint32_t address, std::uint8_t need) {
  if ((control_ & kMmuOn) == 0) {
    Page& page = pages_[(address >> 12) % kPages];
    fill_page(page, address, address & ~0xFFFu);
    page.rights = kAllRights;
    page.cacheable = false;
    page.bufferable = false;
    return &page;
  }
  Translation* entry = find_translation(address);
  if (entry == nullptr) {
    const std::uint32_t section = read_table((table_base_ & ~0x3FFFu) | (address >> 18 & 0x3FFC));
    Translation found;
    found.domain = static_cast<std::uint8_t>(section >> 5 & 15);
    if ((section & 3) == 2) {
      found.mask = 0xFFF00000;
      found.physical_base = section & 0xFFF00000;
      found.permissions = static_cast<std::uint8_t>(section >> 10 & 3);
      found.cached = static_cast<std::uint8_t>(section >> 2 & 3);
    } else if ((section & 3) == 1) {
      const std::uint32_t small = read_table((section & ~0x3FFu) | (address >> 10 & 0x3FC));
      const unsigned kind = small & 3;
      if (kind != 1 && kind != 2) {
        fault_code_ = static_cast<std::uint8_t>(kTranslationFault | kPageFault | found.domain << 4);
        return nullptr;
      }
      found.mask = kind == 1 ? 0xFFFF0000 : 0xFFFFF000;
      found.physical_base = small & found.mask;
      found.permissions = static_cast<std::uint8_t>(small >> 4 & 0xFF);
      found.cached = static_cast<std::uint8_t>(small >> 2 & 3);
      found.page = 1;
    } else {
      fault_code_ = static_cast<std::uint8_t>(kTranslationFault | found.domain << 4);
      return nullptr;
    }
    found.virtual_base = address & found.mask;
    entry = &tlb_[tlb_next_];
    tlb_next_ = (tlb_next_ + 1) % model_.tlb_entries;
    forget_translation(*entry);
    *entry = found;
  }
  std::uint8_t fault = 0;
  const std::uint8_t allowed = rights(*entry, address, fault);
  if ((allowed & need) == 0) {
    fault_code_ = static_cast<std::uint8_t>(fault | entry->domain << 4);
    return nullptr;
  }
  // A small page's quarters are smaller than what pages_ has entries for.
  const bool odd = entry->mask == 0xFFFFF000 && entry->permissions != (entry->permissions & 3) * 0x55;
  Page& page = odd ? odd_page_ : pages_[(address >> 12) % kPages];
  fill_page(page, address, entry->physical_base | (address & ~entry->mask & ~0xFFFu));
  page.rights = allowed;
  page.cacheable = (entry->cached & 2) != 0;
  page.bufferable = (entry->cached & 1) != 0;
  return &page;
}

template <class Link>
std::optional<std::uint32_t> Arm32<Link>::physical(std::uint32_t address) const {
  if ((control_ & kMmuOn) == 0) {
    return address;
  }
  const auto word = [&](std::uint32_t at) {
    const auto memory = link_.memory(at & ~0xFFFu);
    return memory.bytes == nullptr ? 0u : arm32_detail::load_word(memory.bytes + (at & 0xFFC));
  };
  const std::uint32_t section = word((table_base_ & ~0x3FFFu) | (address >> 18 & 0x3FFC));
  if ((section & 3) == 2) {
    return (section & 0xFFF00000) | (address & 0x000FFFFF);
  }
  if ((section & 3) != 1) {
    return std::nullopt;
  }
  const std::uint32_t small = word((section & ~0x3FFu) | (address >> 10 & 0x3FC));
  switch (small & 3) {
  case 1:
    return (small & 0xFFFF0000) | (address & 0xFFFF);
  case 2:
    return (small & 0xFFFFF000) | (address & 0xFFF);
  default:
    return std::nullopt;
  }
}

template <class Link>
void Arm32<Link>::data_fault(std::uint8_t status, std::uint32_t address) {
  fault_status_ = status;
  fault_address_ = address;
  abort_address_ = false;
}

template <class Link>
bool Arm32<Link>::check_data(std::uint32_t address, bool byte, bool write) {
  if ((control_ & k32BitData) == 0 && address > 0x03FFFFFF) {
    abort_address_ = true;
    return false;
  }
  // The vectors are safe from programs in the 26-bit modes (ARM Architecture Reference Manual, 26-bit architectures,
  // vector exceptions).
  if (write && address < 0x20 && is_26_bit() && (control_ & k32BitProgram) != 0) {
    data_fault(kVectorFault, address);
    return false;
  }
  if (!byte && (address & 3) != 0 && (control_ & kAlignmentFaults) != 0) {
    data_fault(kAlignmentFault, address);
    return false;
  }
  return true;
}

template <class Link>
bool Arm32<Link>::read(std::uint32_t address, bool byte, bool as_user, bool locked, std::uint32_t& value) {
  if (!check_data(address, byte, false)) {
    return false;
  }
  const Page* page = find_page(address, as_user ? kUserRead : kPrivilegedRead);
  if (page == nullptr) {
    data_fault(fault_code_, address);
    return false;
  }
  if (watching_) [[unlikely]] {
    access_hook_(address, false);
  }
  if (page->memory == nullptr) {
    wait_for_writes();
    use_bus(page->first);
    sequential_ = false;
    refused_ = false;
    value = link_.read_device(page->physical | (address & 0xFFF), byte);
    if (byte) {
      value = value >> ((lane(address) & 3) * 8) & 0xFF;
    }
    if (refused_) {
      data_fault(kExternalFault, address);
    }
    return !refused_;
  }
  if ((control_ & kCacheOn) != 0 && !locked && cache_.holds(address)) {
    time_ += clock_;
  } else if ((control_ & kCacheOn) != 0 && !locked && page->cacheable) {
    wait_for_writes();
    time_ += clock_;
    use_bus(page->first + 3 * page->next);
    if (cache_.install(address) == line_) {
      line_ = kNoLine;
    }
    sequential_ = false;
  } else {
    wait_for_writes();
    use_bus(sequential_ ? page->next : page->first);
  }
  value = byte ? page->memory[lane(address) & 0xFFF] : arm32_detail::load_word(page->memory + (address & 0xFFC));
  return true;
}

template <class Link>
void Arm32<Link>::buffer_write(const Page& page) {
  if (sequential_) {
    // Another word of the last run: it has the words of the others to share the buffer with.
    PendingWrite& last = pending_[(pending_next_ + kWriteSlots - 1) % kWriteSlots];
    std::uint32_t words = 0;
    for (const PendingWrite& write : pending_) {
      words += write.done > time_ ? write.words : 0;
    }
    if (words >= kWriteWords) {
      time_ += page.next;
    } else {
      time_ += clock_;
    }
    bus_free_ = (bus_free_ > time_ ? bus_free_ : time_) + page.next;
    bus_time_ += page.next;
    last.done = bus_free_;
    ++last.words;
    return;
  }
  PendingWrite& slot = pending_[pending_next_];
  if (slot.done > time_) {
    time_ = slot.done;
  }
  for (unsigned i = 1; i <= kWriteSlots; ++i) {
    std::uint32_t words = 0;
    for (const PendingWrite& write : pending_) {
      words += write.done > time_ ? write.words : 0;
    }
    if (words < kWriteWords) {
      break;
    }
    const PendingWrite& oldest = pending_[(pending_next_ + i) % kWriteSlots];
    time_ = oldest.done > time_ ? oldest.done : time_;
  }
  time_ += clock_;
  bus_free_ = (bus_free_ > time_ ? bus_free_ : time_) + page.first;
  bus_time_ += page.first;
  slot.done = bus_free_;
  slot.words = 1;
  pending_next_ = (pending_next_ + 1) % kWriteSlots;
}

template <class Link>
bool Arm32<Link>::write(std::uint32_t address, std::uint32_t value, bool byte, bool as_user, bool locked) {
  if (!check_data(address, byte, true)) {
    return false;
  }
  const Page* page = find_page(address, as_user ? kUserWrite : kPrivilegedWrite);
  if (page == nullptr) {
    data_fault(fault_code_, address);
    return false;
  }
  if (watching_) [[unlikely]] {
    access_hook_(address, true);
  }
  if (page->bufferable && !locked && (control_ & kWriteBufferOn) != 0 && page->memory != nullptr) {
    buffer_write(*page);
  } else {
    wait_for_writes();
    use_bus(sequential_ ? page->next : page->first);
  }
  if (page->memory == nullptr) {
    // A byte is on all four lanes.
    refused_ = false;
    link_.write_device(page->physical | (address & 0xFFF), byte ? (value & 0xFF) * 0x01010101 : value, byte);
    if (refused_) {
      data_fault(kExternalFault, address);
      return false;
    }
  } else if (page->writable) {
    if (byte) {
      page->memory[lane(address) & 0xFFF] = static_cast<std::uint8_t>(value);
    } else {
      arm32_detail::store_word(page->memory + (address & 0xFFC), value);
    }
  }
  return true;
}

// ---- Status and exceptions ----------------------------------------------------------------------------------------

template <class Link>
void Arm32<Link>::write_cpsr(std::uint32_t value) {
  if ((control_ & k32BitProgram) == 0) {
    value &= ~k32Bit;
  }
  const bool was_user = user();
  change_mode(value & kMode);
  cpsr_ = value;
  if (was_user != user()) {
    line_ = kNoLine;
  }
  update_attention();
}

template <class Link>
void Arm32<Link>::write_psr26(std::uint32_t value) {
  std::uint32_t status = (cpsr_ & ~kFlags) | (value & kFlags);
  if (!user()) {
    status =
        (status & ~(kIrqDisable | kFiqDisable | kMode)) | (value & 3) | (value >> 20 & (kIrqDisable | kFiqDisable));
  }
  if (((status ^ cpsr_) & ~kFlags) != 0) {
    write_cpsr(status);
  } else {
    cpsr_ = status;
  }
}

template <class Link>
void Arm32<Link>::jump(std::uint32_t address) {
  next_ = address & program_mask();
  // The two instructions already fetched are thrown away, and two more are fetched before the next is executed.
  if ((line_ & 1) != 0) {
    time_ += 2 * clock_;
  } else {
    const Page& page = pages_[(r_[kPc] - 8) >> 12 & (kPages - 1)];
    time_ += 2 * (page.number == (r_[kPc] - 8) >> 12 ? page.next : clock_);
  }
  sequential_ = false;
  if (pipeline_count_ > 0) {
    pipeline_count_ = 0;
    update_attention();
  }
}

template <class Link>
void Arm32<Link>::enter(std::uint32_t vector, std::uint32_t mode, std::uint32_t link) {
  const std::uint32_t old = cpsr_;
  std::uint32_t status = (old & ~kMode) | kIrqDisable | (mode == kFiqMode ? kFiqDisable : 0);
  if ((control_ & k32BitProgram) != 0) {
    status |= mode;
  } else {
    // The four old modes have only the supervisor for aborts and undefined instructions, and R14 has the flags.
    link = (link & kProgram26) | psr26();
    status |= mode == kFiqMode ? 1u : mode == kIrqMode ? 2u : 3u;
  }
  write_cpsr(status);
  spsr_[bank_of(status)] = old;
  r_[kLink] = link;
  r_[kPc] = next_ + 8;
  jump(vector);
}

template <class Link>
void Arm32<Link>::undefined() {
  time_ += clock_;
  enter(0x04, kUndefinedMode, r_[kPc] - 4);
}

template <class Link>
void Arm32<Link>::data_abort() {
  if (abort_address_) {
    enter(0x14, kSupervisorMode, r_[kPc]);
  } else {
    enter(0x10, kAbortMode, r_[kPc]);
  }
}

// ---- Instructions -------------------------------------------------------------------------------------------------

template <class Link>
void Arm32<Link>::execute(std::uint32_t instruction) {
  switch (instruction >> 25 & 7) {
  case 0:
    if ((instruction & 0x90) == 0x90) {
      if ((instruction & 0x0FC000F0) == 0x00000090) {
        multiply(instruction);
      } else if ((instruction & 0x0FB00FF0) == 0x01000090) {
        swap(instruction);
      } else {
        undefined();
      }
      return;
    }
    [[fallthrough]];
  case 1:
    data_processing(instruction);
    return;
  case 3:
    if ((instruction & 0x10) != 0) {
      undefined();
      return;
    }
    [[fallthrough]];
  case 2:
    single(instruction);
    return;
  case 4:
    multiple(instruction);
    return;
  case 5: {
    const std::uint32_t target = r_[kPc] + static_cast<std::uint32_t>(static_cast<std::int32_t>(instruction << 8) >> 6);
    if ((instruction & (1u << 24)) != 0) {
      r_[kLink] = ((r_[kPc] - 4) & program_mask()) | psr26();
    }
    jump(target);
    return;
  }
  case 6:
    undefined(); // no coprocessor takes LDC or STC
    return;
  default:
    if ((instruction & (1u << 24)) != 0) {
      enter(0x08, kSupervisorMode, r_[kPc] - 4);
    } else {
      coprocessor(instruction);
    }
    return;
  }
}

template <class Link>
typename Arm32<Link>::Operand Arm32<Link>::shifted(std::uint32_t instruction) {
  const bool carry = (cpsr_ & kCarry) != 0;
  const unsigned type = instruction >> 5 & 3;
  unsigned amount;
  std::uint32_t value;
  if ((instruction & 0x10) != 0) {
    time_ += clock_;
    amount = source(instruction >> 8 & 15) & 0xFF;
    value = source(instruction & 15, 4);
    if (amount == 0) {
      return {value, carry};
    }
  } else {
    amount = instruction >> 7 & 31;
    value = source(instruction & 15);
    if (amount == 0) {
      if (type == 0) {
        return {value, carry};
      }
      if (type == 3) { // RRX
        return {value >> 1 | (carry ? kNegative : 0), (value & 1) != 0};
      }
      amount = 32;
    }
  }
  switch (type) {
  case 0:
    if (amount < 32) {
      return {value << amount, (value >> (32 - amount) & 1) != 0};
    }
    return {0, amount == 32 && (value & 1) != 0};
  case 1:
    if (amount < 32) {
      return {value >> amount, (value >> (amount - 1) & 1) != 0};
    }
    return {0, amount == 32 && (value & kNegative) != 0};
  case 2:
    if (amount < 32) {
      return {static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> amount), (value >> (amount - 1) & 1) != 0};
    }
    return {(value & kNegative) != 0 ? 0xFFFFFFFFu : 0u, (value & kNegative) != 0};
  default:
    value = std::rotr(value, static_cast<int>(amount & 31));
    return {value, (value & kNegative) != 0};
  }
}

template <class Link>
void Arm32<Link>::data_processing(std::uint32_t instruction) {
  const unsigned operation = instruction >> 21 & 15;
  const bool sets_flags = (instruction & kSetFlags) != 0;
  if (!sets_flags && (operation & 0xC) == 8) {
    status_transfer(instruction);
    return;
  }
  const unsigned destination = instruction >> 12 & 15;
  Operand second;
  unsigned ahead = 0;
  if ((instruction & kImmediate) != 0) {
    const unsigned rotation = instruction >> 7 & 30;
    second.value = std::rotr(instruction & 0xFF, static_cast<int>(rotation));
    second.carry = rotation == 0 ? (cpsr_ & kCarry) != 0 : (second.value & kNegative) != 0;
  } else {
    ahead = (instruction & 0x10) != 0 ? 4 : 0;
    second = shifted(instruction);
  }
  const std::uint32_t first = base(instruction >> 16 & 15, ahead);

  std::uint32_t result = 0;
  bool carry = second.carry;
  bool overflow = (cpsr_ & kOverflow) != 0;
  const auto add = [&](std::uint32_t a, std::uint32_t b, std::uint32_t in) {
    const std::uint64_t sum = std::uint64_t{a} + b + in;
    result = static_cast<std::uint32_t>(sum);
    carry = sum >> 32 != 0;
    overflow = ((a ^ result) & (b ^ result) & kNegative) != 0;
  };
  const std::uint32_t carry_in = (cpsr_ & kCarry) != 0 ? 1 : 0;
  switch (operation) {
  case 0x0: // AND
  case 0x8: // TST
    result = first & second.value;
    break;
  case 0x1: // EOR
  case 0x9: // TEQ
    result = first ^ second.value;
    break;
  case 0x2: // SUB
  case 0xA: // CMP
    add(first, ~second.value, 1);
    break;
  case 0x3: // RSB
    add(second.value, ~first, 1);
    break;
  case 0x4: // ADD
  case 0xB: // CMN
    add(first, second.value, 0);
    break;
  case 0x5: // ADC
    add(first, second.value, carry_in);
    break;
  case 0x6: // SBC
    add(first, ~second.value, carry_in);
    break;
  case 0x7: // RSC
    add(second.value, ~first, carry_in);
    break;
  case 0xC: // ORR
    result = first | second.value;
    break;
  case 0xD: // MOV
    result = second.value;
    break;
  case 0xE: // BIC
    result = first & ~second.value;
    break;
  default: // MVN
    result = ~second.value;
    break;
  }

  const bool keeps = (operation & 0xC) != 8;
  if (destination == kPc && (keeps || sets_flags)) {
    if (sets_flags) {
      if (is_26_bit()) {
        write_psr26(result);
      } else {
        restore_cpsr();
      }
    }
    if (keeps) {
      jump(result);
    }
    return;
  }
  if (sets_flags) {
    cpsr_ = (cpsr_ & ~kFlags) | (result & kNegative) | (result == 0 ? kZero : 0) | (carry ? kCarry : 0) |
            (overflow ? kOverflow : 0);
  }
  if (keeps) {
    r_[destination] = result;
  }
}

template <class Link>
void Arm32<Link>::status_transfer(std::uint32_t instruction) {
  const bool saved = (instruction & kByte) != 0;
  std::uint32_t& spsr = spsr_[bank_of(cpsr_)];
  if ((instruction & 0x0FBF0FFF) == 0x010F0000) { // MRS
    const unsigned destination = instruction >> 12 & 15;
    if (destination != kPc) {
      r_[destination] = saved ? spsr : cpsr_;
    }
    return;
  }
  // MSR: bit 19 for the flags and bit 16 for the control bits.
  const bool immediate = (instruction & kImmediate) != 0;
  if ((instruction & 0x0020F000) != 0x0020F000 || (!immediate && (instruction & 0xFF0) != 0)) {
    undefined();
    return;
  }
  const std::uint32_t value =
      immediate ? std::rotr(instruction & 0xFF, static_cast<int>(instruction >> 7 & 30)) : source(instruction & 15);
  std::uint32_t mask = (instruction & (1u << 19)) != 0 ? 0xFF000000 : 0;
  if ((instruction & (1u << 16)) != 0 && !user()) {
    mask |= 0x000000FF;
  }
  if (saved) {
    if (!user()) {
      spsr = (spsr & ~mask) | (value & mask);
    }
    return;
  }
  write_cpsr((cpsr_ & ~mask) | (value & mask));
}

template <class Link>
void Arm32<Link>::multiply(std::uint32_t instruction) {
  const unsigned destination = instruction >> 16 & 15;
  const std::uint32_t multiplier = source(instruction >> 8 & 15);
  std::uint32_t result = source(instruction & 15) * multiplier;
  if ((instruction & (1u << 21)) != 0) {
    result += source(instruction >> 12 & 15);
  }
  // Two bits of the multiplier a cycle, until none are left (table 5-7).
  int cycles = 1;
  while (cycles < 16 && multiplier >> (2 * cycles - 1) != 0) {
    ++cycles;
  }
  time_ += cycles * clock_;
  if (destination != kPc) {
    r_[destination] = result;
  }
  if ((instruction & kSetFlags) != 0) {
    cpsr_ = (cpsr_ & ~(kNegative | kZero)) | (result & kNegative) | (result == 0 ? kZero : 0);
  }
}

template <class Link>
void Arm32<Link>::swap(std::uint32_t instruction) {
  const std::uint32_t address = base(instruction >> 16 & 15);
  const bool byte = (instruction & kByte) != 0;
  const std::uint32_t stored = source(instruction & 15);
  std::uint32_t loaded = 0;
  sequential_ = false;
  if (!read(address, byte, user(), true, loaded) || !write(address, stored, byte, user(), true)) {
    data_abort();
    return;
  }
  time_ += clock_;
  const unsigned destination = instruction >> 12 & 15;
  if (destination != kPc) {
    r_[destination] = byte ? loaded : std::rotr(loaded, static_cast<int>(address & 3) * 8);
  }
}

template <class Link>
void Arm32<Link>::single(std::uint32_t instruction) {
  const unsigned base_index = instruction >> 16 & 15;
  const unsigned destination = instruction >> 12 & 15;
  const bool pre = (instruction & kPre) != 0;
  const bool byte = (instruction & kByte) != 0;
  const std::uint32_t original = base(base_index);
  std::uint32_t offset;
  if ((instruction & kImmediate) != 0) {
    offset = shifted(instruction).value;
  } else {
    offset = instruction & 0xFFF;
  }
  const std::uint32_t updated = (instruction & kUp) != 0 ? original + offset : original - offset;
  const std::uint32_t address = pre ? updated : original;
  const bool as_user = user() || (!pre && (instruction & kWriteBack) != 0); // LDRT and STRT
  const bool update = (!pre || (instruction & kWriteBack) != 0) && base_index != kPc;
  sequential_ = false;
  std::uint32_t value = 0;
  bool done;
  if ((instruction & kLoad) != 0) {
    done = read(address, byte, as_user, false, value);
    time_ += clock_;
  } else {
    done = write(address, source(destination, 4), byte, as_user, false);
  }
  sequential_ = false;
  if (!done) {
    if (update && (model_.always_late_abort || (control_ & kLateAbort) != 0)) {
      r_[base_index] = updated;
    }
    data_abort();
    return;
  }
  if (update) {
    r_[base_index] = updated;
  }
  if ((instruction & kLoad) != 0) {
    if (!byte) {
      value = std::rotr(value, static_cast<int>(address & 3) * 8);
    }
    if (destination == kPc) {
      jump(value);
    } else {
      r_[destination] = value;
    }
  }
}

template <class Link>
void Arm32<Link>::multiple(std::uint32_t instruction) {
  const unsigned base_index = instruction >> 16 & 15;
  const bool load = (instruction & kLoad) != 0;
  const bool up = (instruction & kUp) != 0;
  const bool pre = (instruction & kPre) != 0;
  const bool special = (instruction & kUserBank) != 0;
  const bool write_back = (instruction & kWriteBack) != 0 && base_index != kPc;
  std::uint32_t list = instruction & 0xFFFF;
  const std::uint32_t bytes = list == 0 ? 64 : 4 * static_cast<std::uint32_t>(std::popcount(list));
  if (list == 0) { // R15 alone is transferred, as on the older processors
    list = 1u << kPc;
  }
  const bool loads_pc = load && (list & (1u << kPc)) != 0;
  const bool from_user_bank = special && !loads_pc;
  const std::uint32_t original = base(base_index);
  const std::uint32_t updated = up ? original + bytes : original - bytes;
  std::uint32_t address = (up ? original : updated) + (up == pre ? 4 : 0);
  const bool as_user = user();

  bool aborted = false;
  bool first = true;
  std::uint32_t target = 0;
  sequential_ = false;
  while (list != 0) {
    const auto index = static_cast<unsigned>(std::countr_zero(list));
    list &= list - 1;
    if (load) {
      std::uint32_t value = 0;
      if (!aborted) {
        aborted = !read(address, false, as_user, false, value);
      }
      if (first && write_back) {
        r_[base_index] = updated;
      }
      if (!aborted) {
        if (index == kPc) {
          target = value;
        } else if (from_user_bank) {
          user_reg(index) = value;
        } else {
          r_[index] = value;
        }
      }
    } else {
      std::uint32_t value;
      if (index == kPc) {
        value = source(kPc, 4);
      } else {
        value = from_user_bank ? user_reg(index) : r_[index];
      }
      if (!aborted) {
        aborted = !write(address, value, false, as_user, false);
      }
      if (first && write_back) { // later registers find the new base
        r_[base_index] = updated;
      }
    }
    first = false;
    sequential_ = true;
    address += 4;
  }
  sequential_ = false;
  if (load) {
    time_ += clock_;
  }
  if (aborted) {
    if (base_index != kPc) {
      r_[base_index] = write_back ? updated : original;
    }
    data_abort();
    return;
  }
  if (loads_pc) {
    if (special) {
      if (is_26_bit()) {
        write_psr26(target);
      } else {
        restore_cpsr();
      }
    }
    jump(target);
  }
}

template <class Link>
void Arm32<Link>::coprocessor(std::uint32_t instruction) {
  const unsigned reg = instruction >> 16 & 15;
  // Only MRC and MCR with coprocessor 15's registers 0 to 7, and never for a user program.
  if (model_.core_only || (instruction & 0x10) == 0 || (instruction >> 8 & 15) != 15 || reg > 7 || user()) {
    undefined();
    return;
  }
  const unsigned other = instruction >> 12 & 15;
  time_ += clock_;
  if ((instruction & kLoad) != 0) {
    std::uint32_t value = 0;
    switch (reg) {
    case 0:
      value = model_.id;
      break;
    case 1:
      value = control_;
      break;
    case 2:
      value = table_base_;
      break;
    case 3:
      value = domains_;
      break;
    case 5:
      value = fault_status_;
      break;
    case 6:
      value = fault_address_;
      break;
    default:
      break;
    }
    if (other == kPc) {
      cpsr_ = (cpsr_ & ~kFlags) | (value & kFlags);
    } else {
      r_[other] = value;
    }
    return;
  }
  const std::uint32_t value = source(other, 4);
  switch (reg) {
  case 1:
    write_control(value);
    break;
  case 2:
    table_base_ = value & ~0x3FFFu;
    break;
  case 3:
    domains_ = value;
    forget_pages();
    break;
  case 5:
    tlb_.fill({});
    forget_pages();
    break;
  case 6:
    if (Translation* entry = find_translation(value); entry != nullptr) {
      forget_translation(*entry);
      *entry = {};
    }
    break;
  case 7:
    cache_.flush();
    line_ = kNoLine;
    break;
  default:
    break;
  }
}

template <class Link>
void Arm32<Link>::write_control(std::uint32_t value) {
  value &= 0x3FF;
  const std::uint32_t changed = control_ ^ value;
  if ((changed & kMmuOn) != 0) {
    // The next two instructions have been fetched as addresses were until now.
    pipeline_count_ = 0;
    for (std::uint32_t i = 0; i < 2; ++i) {
      const std::uint32_t address = r_[kPc] - 4 + 4 * i;
      const Page* page = find_page(address, kPrivilegedRead);
      if (page == nullptr || page->memory == nullptr) {
        break;
      }
      pipeline_[i] = arm32_detail::load_word(page->memory + (address & 0xFFC));
      ++pipeline_count_;
    }
  }
  control_ = value;
  forget_pages();
  if ((changed & k32BitProgram) != 0) {
    // The mode stays: a program in a 26-bit one changes it with MSR.
    write_cpsr(cpsr_);
  }
  update_attention();
}

template <class Link>
void Arm32<Link>::set_register(unsigned index, std::uint32_t value) {
  if (index == kPc) {
    next_ = value & program_mask();
    pipeline_count_ = 0;
    update_attention();
  } else {
    r_[index] = value;
  }
}

template <class Link>
void Arm32<Link>::sync_state(emu::StateArchive& archive) {
  sync_registers(archive);
  archive.sync("Irq", irq_);
  archive.sync("Fiq", fiq_);
  if (archive.is_reading()) {
    forget_pages();
    update_attention();
  }
}

} // namespace vitrine::devices
