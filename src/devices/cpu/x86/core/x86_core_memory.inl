// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Segments, paging, the bus, ports, the instruction stream and the stack. Included by x86_core.h.

#pragma once

#include <algorithm>
#include <bit>
#include <cstring>

namespace vitrine::devices {

namespace x86_detail {

// The CPU's memory is little-endian on every host.
template <class T>
T load(const std::uint8_t* from) {
  if constexpr (std::endian::native == std::endian::little) {
    T value;
    std::memcpy(&value, from, sizeof(T));
    return value;
  } else {
    T value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) {
      value = static_cast<T>(value | (static_cast<T>(from[i]) << (i * 8)));
    }
    return value;
  }
}

template <class T>
void store(std::uint8_t* to, T value) {
  if constexpr (std::endian::native == std::endian::little) {
    std::memcpy(to, &value, sizeof(T));
  } else {
    for (std::size_t i = 0; i < sizeof(T); ++i) {
      to[i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
  }
}

} // namespace x86_detail

// ---- segments ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::update_segment(int index) {
  SegmentState& segment = segments_[static_cast<std::size_t>(index)];
  const bool code = (segment.access & 0x08) != 0;
  const bool expands_down = !code && (segment.access & 0x04) != 0;
  const bool allowed = (segment.access & 0x02) != 0;
  if (!protected_mode()) {
    // Only the limit matters outside protected mode, and on the 80186 not even that.
    segment.fast_read = segment.fast_write = !k186 && (!expands_down || index == kCs);
    return;
  }
  segment.fast_read = segment.usable && !expands_down && (!code || allowed);
  segment.fast_write = segment.usable && !expands_down && !code && allowed;
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::update_segments() {
  for (int i = 0; i < kSegments; ++i) {
    update_segment(i);
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::set_real_segment(int index, std::uint16_t selector) {
  SegmentState& segment = segments_[static_cast<std::size_t>(index)];
  segment.selector = selector;
  segment.base = static_cast<std::uint32_t>(selector) << 4;
  segment.usable = true;
  if (virtual_mode()) {
    segment.limit = 0xFFFF;
    segment.access = 0xF3;
    segment.big = false;
  } else if (index == kCs) {
    segment.access = 0x93;
  }
  update_segment(index);
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::set_segment(int index, const SegmentState& state) {
  segments_[static_cast<std::size_t>(index)] = state;
  update_segment(index);
}

// The slow way: everything a segment can forbid. False after a fault.
template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::check_segment(int index, std::uint32_t offset, std::uint32_t size, Access access) {
  if constexpr (k186) {
    return true;
  } else {
    const SegmentState& segment = segments_[static_cast<std::size_t>(index)];
    // The 80286 has no stack fault in real mode.
    const int vector = index == kSs && !(k286 && !protected_mode()) ? kStackFault : kProtectionFault;
    const bool code = (segment.access & 0x08) != 0;
    if (protected_mode()) {
      if (!segment.usable) {
        raise(kProtectionFault);
        return false;
      }
      const bool allowed = (segment.access & 0x02) != 0;
      if (access != Access::kRead ? code || !allowed : code && !allowed) {
        raise(kProtectionFault);
        return false;
      }
    }
    const std::uint32_t last = offset + size - 1;
    bool inside = false;
    if (!code && (segment.access & 0x04) != 0) { // expands down
      const std::uint32_t top = segment.big ? 0xFFFFFFFF : 0xFFFF;
      inside = offset > segment.limit && last >= offset && last <= top;
    } else {
      inside = last >= offset && last <= segment.limit;
    }
    if (!inside) {
      raise(vector);
    }
    return inside;
  }
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::read(int index, std::uint32_t offset, Access access) {
  if (faulted_) {
    return 0;
  }
  const SegmentState& segment = segments_[static_cast<std::size_t>(index)];
  if constexpr (k186) {
    if constexpr (sizeof(T) == 2) {
      if (offset == 0xFFFF) { // the second byte is at the segment's start
        const std::uint32_t low = read_linear<std::uint8_t>(segment.base + offset, false);
        const std::uint32_t high = read_linear<std::uint8_t>(segment.base, false);
        return static_cast<T>(low | (high << 8));
      }
    }
  } else {
    const bool fast = access == Access::kRead ? segment.fast_read : segment.fast_write;
    if (!fast || offset > segment.limit || segment.limit - offset < sizeof(T) - 1) {
      if (!check_segment(index, offset, sizeof(T), access)) {
        return 0;
      }
    }
  }
  if (misaligned<T>(segment.base + offset)) {
    raise(kAlignmentCheck);
    return 0;
  }
  return read_linear<T>(segment.base + offset, user_mode(), access == Access::kModify);
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::write(int index, std::uint32_t offset, T value) {
  if (faulted_) {
    return;
  }
  const SegmentState& segment = segments_[static_cast<std::size_t>(index)];
  if constexpr (k186) {
    if constexpr (sizeof(T) == 2) {
      if (offset == 0xFFFF) {
        write_linear<std::uint8_t>(segment.base + offset, static_cast<std::uint8_t>(value), false);
        write_linear<std::uint8_t>(segment.base, static_cast<std::uint8_t>(value >> 8), false);
        return;
      }
    }
  } else if (!segment.fast_write || offset > segment.limit || segment.limit - offset < sizeof(T) - 1) {
    if (!check_segment(index, offset, sizeof(T), Access::kWrite)) {
      return;
    }
  }
  if (misaligned<T>(segment.base + offset)) {
    raise(kAlignmentCheck);
    return;
  }
  write_linear<T>(segment.base + offset, value, user_mode());
}

// ---- pages ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::flush_pages() {
  for (auto& table : tlb_) {
    for (Tlb& entry : table) {
      entry.read_tag = entry.write_tag = kNoPage;
    }
  }
}

// Walks the page tables. The accessed and dirty bits are only written when the access is allowed.
template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::walk_pages(std::uint32_t linear, bool write, bool user, std::uint32_t& physical,
                                       bool& writable) {
  const auto fault = [&](bool present) {
    cr2_ = linear;
    raise(kPageFault, (present ? 1U : 0U) | (write ? 2U : 0U) | (user ? 4U : 0U));
    return false;
  };
  const std::uint32_t directory_address = (cr3_ & 0xFFFFF000) | ((linear >> 20) & 0xFFC);
  const auto directory = read_physical<std::uint32_t>(directory_address);
  if ((directory & 1) == 0) {
    return fault(false);
  }
  const std::uint32_t table_address = (directory & 0xFFFFF000) | ((linear >> 10) & 0xFFC);
  const auto table = read_physical<std::uint32_t>(table_address);
  if ((table & 1) == 0) {
    return fault(false);
  }
  const std::uint32_t rights = directory & table;
  // Before the 80486's WP bit the system could write to any page.
  const bool protect = user || (k486 && (cr0_ & kCr0WriteProtect) != 0);
  writable = !protect || (rights & 2) != 0;
  if ((user && (rights & 4) == 0) || (write && !writable)) {
    return fault(true);
  }
  if ((directory & 0x20) == 0) {
    write_physical<std::uint32_t>(directory_address, directory | 0x20);
  }
  const std::uint32_t marked = table | 0x20U | (write ? 0x40U : 0U);
  if (marked != table) {
    write_physical<std::uint32_t>(table_address, marked);
  }
  writable = writable && (marked & 0x40) != 0; // the first write has to come back here
  physical = table & 0xFFFFF000;
  return true;
}

template <class Link, X86Model kModel>
const typename X86Core<Link, kModel>::Tlb* X86Core<Link, kModel>::find_page(std::uint32_t linear, bool write,
                                                                            bool user) {
  const std::uint32_t tag = linear & 0xFFFFF000;
  Tlb& entry = tlb_[user ? 1 : 0][(linear >> 12) % kTlbEntries];
  if ((write ? entry.write_tag : entry.read_tag) == tag) {
    return &entry;
  }
  std::uint32_t physical = tag;
  bool writable = true;
  if (k32 && (cr0_ & kCr0Paging) != 0) {
    if (!walk_pages(linear, write, user, physical, writable)) {
      return nullptr;
    }
  }
  entry.physical = physical & kAddressMask;
  entry.read_tag = tag;
  entry.write_tag = writable ? tag : kNoPage;
  entry.page = {};
  if constexpr (pages_available()) {
    entry.page = link_.page(entry.physical);
  }
  return &entry;
}

template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::peek_translate(std::uint32_t linear, std::uint32_t& physical) {
  physical = linear & kAddressMask;
  if (!k32 || (cr0_ & kCr0Paging) == 0) {
    return true;
  }
  if constexpr (k32) {
    const auto read = [this](std::uint32_t address) -> std::uint32_t {
      if constexpr (requires { link_.peek32(address); }) {
        return link_.peek32(address);
      } else {
        return link_.read32(address);
      }
    };
    const std::uint32_t directory = read(((cr3_ & 0xFFFFF000) | ((linear >> 20) & 0xFFC)) & kAddressMask);
    if ((directory & 1) == 0) {
      return false;
    }
    const std::uint32_t table = read(((directory & 0xFFFFF000) | ((linear >> 10) & 0xFFC)) & kAddressMask);
    if ((table & 1) == 0) {
      return false;
    }
    physical = ((table & 0xFFFFF000) | (linear & 0xFFF)) & kAddressMask;
  }
  return true;
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::read_linear(std::uint32_t linear, bool user, bool modify) {
  if (faulted_) {
    return 0;
  }
  if constexpr (!k32) {
    linear &= kAddressMask;
  }
  if constexpr (sizeof(T) > 1) {
    if ((linear & 0xFFF) > 0x1000 - sizeof(T)) { // over two pages; both must be there before anything is read
      if (find_page(linear, modify, user) == nullptr || find_page(linear + sizeof(T) - 1, modify, user) == nullptr) {
        return 0;
      }
      std::uint32_t value = 0;
      for (std::uint32_t i = 0; i < sizeof(T); ++i) {
        value |= static_cast<std::uint32_t>(read_linear<std::uint8_t>(linear + i, user)) << (i * 8);
      }
      return static_cast<T>(value);
    }
  }
  const Tlb* entry = find_page(linear, modify, user);
  if (entry == nullptr) {
    return 0;
  }
  if constexpr (k32) {
    if (data_breakpoints_) {
      check_data_breakpoints(linear, sizeof(T), false);
    }
  }
  const std::uint32_t offset = linear & 0xFFF;
  if (entry->page.read != nullptr) {
    bus_cycles(entry->physical | offset, sizeof(T), entry->page.wait_states, x86::BusCycle::kMemoryRead);
    return x86_detail::load<T>(entry->page.read + offset);
  }
  return read_physical<T>(entry->physical | offset);
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::write_linear(std::uint32_t linear, T value, bool user) {
  if (faulted_) {
    return;
  }
  if constexpr (!k32) {
    linear &= kAddressMask;
  }
  if constexpr (sizeof(T) > 1) {
    if ((linear & 0xFFF) > 0x1000 - sizeof(T)) {
      if (find_page(linear, true, user) == nullptr || find_page(linear + sizeof(T) - 1, true, user) == nullptr) {
        return;
      }
      for (std::uint32_t i = 0; i < sizeof(T); ++i) {
        write_linear<std::uint8_t>(linear + i, static_cast<std::uint8_t>(value >> (i * 8)), user);
      }
      return;
    }
  }
  const Tlb* entry = find_page(linear, true, user);
  if (entry == nullptr) {
    return;
  }
  if constexpr (k32) {
    if (data_breakpoints_) {
      check_data_breakpoints(linear, sizeof(T), true);
    }
  }
  const std::uint32_t offset = linear & 0xFFF;
  if (entry->page.write != nullptr) {
    bus_cycles(entry->physical | offset, sizeof(T), entry->page.wait_states, x86::BusCycle::kMemoryWrite);
    x86_detail::store<T>(entry->page.write + offset, value);
    return;
  }
  write_physical<T>(entry->physical | offset, value);
}

// DR0-DR3 on data: each has a length and a kind (1 writes, 3 reads and writes). They trap after the instruction.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::check_data_breakpoints(std::uint32_t linear, int bytes, bool write) {
  for (int i = 0; i < 4; ++i) {
    const std::uint32_t control = dr_[7] >> (16 + i * 4);
    if ((dr_[7] >> (i * 2) & 3) == 0 || (control & 1) == 0 || ((control & 3) == 1 && !write)) {
      continue;
    }
    const std::uint32_t length = (control >> 2) & 3;
    const std::uint32_t start = dr_[static_cast<std::size_t>(i)] & ~length;
    if (linear <= start + length && start <= linear + static_cast<std::uint32_t>(bytes) - 1) {
      debug_status_ |= 1U << i;
    }
  }
}

// ---- the bus ----

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::read_physical(std::uint32_t address) {
  address &= kAddressMask;
  bus_cycles(address, sizeof(T), 0, x86::BusCycle::kMemoryRead);
  return transfer_in<T, false>(address);
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::write_physical(std::uint32_t address, T value) {
  address &= kAddressMask;
  bus_cycles(address, sizeof(T), 0, x86::BusCycle::kMemoryWrite);
  transfer_out<T, false>(address, value);
}

// A transfer in the pieces that the bus makes of it.
template <class Link, X86Model kModel>
template <class T, bool kPort>
T X86Core<Link, kModel>::transfer_in(std::uint32_t address) {
  constexpr std::uint32_t kMask = kPort ? 0xFFFF : kAddressMask;
  address &= kMask;
  const auto port = static_cast<std::uint16_t>(address);
  if constexpr (sizeof(T) == 1) {
    return kPort ? link_.in8(port) : link_.read8(address);
  } else {
    if (static_cast<int>(sizeof(T)) <= kBusBytes && (address & (sizeof(T) - 1)) == 0) {
      if constexpr (sizeof(T) == 2) {
        return kPort ? link_.in16(port) : link_.read16(address);
      } else if constexpr (kBusBytes >= 4) { // a link with a narrower bus has no 32-bit calls
        return kPort ? link_.in32(port) : link_.read32(address);
      }
    }
    using Half = std::conditional_t<sizeof(T) == 2, std::uint8_t, std::uint16_t>;
    const std::uint32_t low = transfer_in<Half, kPort>(address);
    const std::uint32_t high = transfer_in<Half, kPort>(address + sizeof(Half));
    return static_cast<T>(low | (high << (sizeof(Half) * 8)));
  }
}

template <class Link, X86Model kModel>
template <class T, bool kPort>
void X86Core<Link, kModel>::transfer_out(std::uint32_t address, T value) {
  constexpr std::uint32_t kMask = kPort ? 0xFFFF : kAddressMask;
  address &= kMask;
  const auto port = static_cast<std::uint16_t>(address);
  if constexpr (sizeof(T) == 1) {
    kPort ? link_.out8(port, value) : link_.write8(address, value);
  } else {
    if (static_cast<int>(sizeof(T)) <= kBusBytes && (address & (sizeof(T) - 1)) == 0) {
      if constexpr (sizeof(T) == 2) {
        kPort ? link_.out16(port, value) : link_.write16(address, value);
      } else if constexpr (kBusBytes >= 4) { // a link with a narrower bus has no 32-bit calls
        kPort ? link_.out32(port, value) : link_.write32(address, value);
      }
      return;
    }
    using Half = std::conditional_t<sizeof(T) == 2, std::uint8_t, std::uint16_t>;
    transfer_out<Half, kPort>(address, static_cast<Half>(value));
    transfer_out<Half, kPort>(address + sizeof(Half), static_cast<Half>(value >> (sizeof(Half) * 8)));
  }
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::read_port(std::uint16_t port) {
  if (faulted_) {
    return 0;
  }
  bus_cycles(port, sizeof(T), 0, x86::BusCycle::kIoRead);
  return transfer_in<T, true>(port);
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::write_port(std::uint16_t port, T value) {
  if (faulted_) {
    return;
  }
  bus_cycles(port, sizeof(T), 0, x86::BusCycle::kIoWrite);
  transfer_out<T, true>(port, value);
}

// ---- the instruction stream ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::begin_fetch() {
  const SegmentState& code = segments_[kCs];
  fetch_ip_ = eip_;
  fetch_pointer_ = nullptr;
  begin_decoding();
  if constexpr (pages_available()) {
    const std::uint32_t linear = code.base + eip_;
    if ((linear & 0xFFF) <= 0xFF0 && eip_ <= code.limit && code.limit - eip_ >= 15) {
      const Tlb* entry = find_page(k32 ? linear : linear & kAddressMask, false, user_mode());
      if (entry != nullptr && entry->page.read != nullptr) {
        fetch_pointer_ = entry->page.read + (linear & 0xFFF);
        code_wait_states_ = entry->page.wait_states;
      }
    }
  }
}

template <class Link, X86Model kModel>
std::uint8_t X86Core<Link, kModel>::fetch_byte() {
  constexpr std::uint32_t kLongest = k286 ? 10 : 15;
  if (fetch_pointer_ != nullptr) {
    // Prefixes can take an instruction past the longest there is; nothing else can.
    if (fetch_ip_ - eip_ >= kLongest) {
      raise(kProtectionFault);
      return 0;
    }
    ++fetch_ip_;
    return *fetch_pointer_++;
  }
  if (faulted_) {
    return 0;
  }
  if constexpr (!k186) {
    if (fetch_ip_ > segments_[kCs].limit || fetch_ip_ - eip_ >= kLongest) {
      raise(kProtectionFault);
      return 0;
    }
  }
  const std::uint32_t linear = segments_[kCs].base + (k186 ? fetch_ip_ & 0xFFFF : fetch_ip_);
  const Tlb* entry = find_page(k32 ? linear : linear & kAddressMask, false, user_mode());
  if (entry == nullptr) {
    return 0;
  }
  ++fetch_ip_;
  const std::uint32_t offset = linear & 0xFFF;
  return entry->page.read != nullptr ? entry->page.read[offset] : link_.read8(entry->physical | offset);
}

template <class Link, X86Model kModel>
std::uint8_t X86Core<Link, kModel>::fetch8() {
  const std::uint8_t value = fetch_byte();
  decode_component();
  return value;
}

template <class Link, X86Model kModel>
std::uint16_t X86Core<Link, kModel>::fetch16() {
  const std::uint32_t low = fetch_byte();
  const std::uint32_t high = fetch_byte();
  decode_component();
  return static_cast<std::uint16_t>(low | (high << 8));
}

template <class Link, X86Model kModel>
std::uint32_t X86Core<Link, kModel>::fetch32() {
  std::uint32_t value = 0;
  for (int shift = 0; shift < 32; shift += 8) {
    value |= static_cast<std::uint32_t>(fetch_byte()) << shift;
  }
  decode_component();
  return value;
}

// ---- the stack ----

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::push(T value) {
  const std::uint32_t pointer = (regs[kSp] - sizeof(T)) & stack_mask();
  write<T>(kSs, pointer, value);
  set_stack_pointer(pointer);
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::pop() {
  const T value = read<T>(kSs, regs[kSp] & stack_mask());
  set_stack_pointer(regs[kSp] + sizeof(T));
  return value;
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::stack_word(int index) {
  return read<T>(kSs, (regs[kSp] + static_cast<std::uint32_t>(index) * sizeof(T)) & stack_mask());
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::push_sized(std::uint32_t value, bool wide) {
  if (wide) {
    push<std::uint32_t>(value);
  } else {
    push<std::uint16_t>(static_cast<std::uint16_t>(value));
  }
}

template <class Link, X86Model kModel>
std::uint32_t X86Core<Link, kModel>::pop_sized(bool wide) {
  return wide ? pop<std::uint32_t>() : pop<std::uint16_t>();
}

// ---- ModR/M ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::decode_modrm() {
  modrm_ = fetch8();
  if (modrm_ >= 0xC0) {
    return;
  }
  ea_segment_ = kDs;
  if (k32 && address32_) {
    decode_address32(modrm_ >> 6);
  } else {
    decode_address16(modrm_ >> 6);
  }
  if (override_ != kSegments) {
    ea_segment_ = override_;
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::decode_address16(int mode) {
  std::uint32_t offset = 0;
  address_parts_ = (modrm_ & 7) < 4 ? mode != 0 ? 3 : 2 : 0;
  switch (modrm_ & 7) {
  case 0:
    offset = regs[kBx] + regs[kSi];
    break;
  case 1:
    offset = regs[kBx] + regs[kDi];
    break;
  case 2:
    offset = regs[kBp] + regs[kSi];
    ea_segment_ = kSs;
    break;
  case 3:
    offset = regs[kBp] + regs[kDi];
    ea_segment_ = kSs;
    break;
  case 4:
    offset = regs[kSi];
    break;
  case 5:
    offset = regs[kDi];
    break;
  case 6:
    if (mode == 0) {
      offset = fetch16();
    } else {
      offset = regs[kBp];
      ea_segment_ = kSs;
    }
    break;
  default:
    offset = regs[kBx];
    break;
  }
  if (mode == 1) {
    offset += static_cast<std::uint32_t>(static_cast<std::int8_t>(fetch8()));
  } else if (mode == 2) {
    offset += fetch16();
  }
  ea_offset_ = offset & 0xFFFF;
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::decode_address32(int mode) {
  int base = modrm_ & 7;
  std::uint32_t offset = 0;
  if (base == 4) {
    const std::uint8_t sib = fetch8();
    base = sib & 7;
    const int index = (sib >> 3) & 7;
    const int scale = sib >> 6;
    if (index != 4) {
      address_parts_ = mode != 0 ? 3 : 2;
      offset = regs[static_cast<std::size_t>(index)] << scale;
    }
    if (base == 5 && mode == 0) {
      offset += fetch32();
    } else if (index == 4 && !k486) {
      // The table has no such form. The 80386 scales the base.
      offset = regs[static_cast<std::size_t>(base)] << scale;
    } else {
      offset += regs[static_cast<std::size_t>(base)];
    }
    if (base == 4 || (base == 5 && mode != 0)) {
      ea_segment_ = kSs;
    }
  } else if (base == 5 && mode == 0) {
    offset = fetch32();
  } else {
    offset = regs[static_cast<std::size_t>(base)];
    if (base == 5) {
      ea_segment_ = kSs;
    }
  }
  if (mode == 1) {
    offset += static_cast<std::uint32_t>(static_cast<std::int8_t>(fetch8()));
  } else if (mode == 2) {
    offset += fetch32();
  }
  ea_offset_ = offset;
}

} // namespace vitrine::devices
