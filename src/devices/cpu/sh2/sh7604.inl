// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) jsgroth and contributors (the files name no authors)
// Derived from: jgenesis @ 0c8b052428 cpu/sh2-emu/src/{dma,instructions/alu}.rs (whose turn it is, sums with their
// limits) Modifications: Copyright (C) 2026 Vitrine contributors

// The rest of sh7604.h: what happens beside the program, the registers inside, and the instructions.

#pragma once

namespace vitrine::devices {

// ---- power and reset ----

template <class Link>
void Sh7604<Link>::power_on(std::int64_t time) {
  r_.fill(0);
  pr_ = gbr_ = mach_ = macl_ = 0;
  t_ = s_ = q_ = m_ = false;
  cache_.power_on();
  time_ = time;
  reset(time);
}

template <class Link>
void Sh7604<Link>::reset(std::int64_t time) {
  constexpr int kClocks = 5;
  time_ = std::max(time_, time) + kClocks;
  written_ = multiplier_ready_ = dma_time_ = time_;
  vbr_ = 0;
  mask_ = 15;
  late_ = kNone;
  shielded_ = asleep_ = fault_ = slot_ = bad_slot_ = false;
  cache_.write_control(0x10);
  divider_.reset();
  free_timer_.reset(time_);
  watchdog_.reset(time_);
  serial_.reset();
  for (Channel& channel : channels_) {
    channel = {.asked = channel.asked};
  }
  dma_operation_ = 0;
  dma_on_ = moving_ = false;
  last_channel_ = 1;
  own_levels_a_ = own_levels_b_ = interrupt_control_ = 0;
  vectors_.fill(0);
  overflow_vector_ = 0;
  watchdog_vectors_.fill(0);
  standby_ = 0;
  bus_control_ = {slave_ ? 0x83F0U : 0x03F0U, 0xFC, 0xAAFF, 0, 0, 0, 0, 0};
  breaks_.fill(0);
  settle_interrupts();
  const std::uint32_t start = read_outside<4>(0);
  r_[kStack] = read_outside<4>(4);
  jump(start);
}

// ---- memory ----

template <class Link>
template <int kBytes, bool kCode>
std::uint32_t Sh7604<Link>::read(std::uint32_t address) {
  if constexpr (kBytes > 1 && !kCode) {
    if ((address & (kBytes - 1)) != 0) {
      fault_ = true;
      return 0;
    }
  }
  switch (address >> 29) {
  case 0:
    if (cache_.enabled()) {
      int place = cache_.find(address);
      if (place == Sh2Cache::kMiss) {
        if (!(kCode ? cache_.keeps_code() : cache_.keeps_data())) {
          return read_outside<kBytes>(address);
        }
        place = fill_line(address);
      }
      return cache_.template get<kBytes>(place, address);
    }
    return read_outside<kBytes>(address);
  case 1:
    return read_outside<kBytes>(address);
  case 2: // a read does it too
    cache_.purge(address);
    return 0;
  case 3:
    return cache_.read_tag(address);
  case 6:
    return cache_.template read_data<kBytes>(address);
  case 7:
    return kCode ? 0 : read_inside<kBytes>(address);
  default:
    return 0;
  }
}

template <class Link>
template <int kBytes>
void Sh7604<Link>::write(std::uint32_t address, std::uint32_t value) {
  if constexpr (kBytes > 1) {
    if ((address & (kBytes - 1)) != 0) {
      fault_ = true;
      return;
    }
  }
  switch (address >> 29) {
  case 0:
    if (cache_.enabled()) {
      if (const int place = cache_.find(address); place != Sh2Cache::kMiss) {
        cache_.template put<kBytes>(place, address, value);
      }
    }
    write_outside<kBytes>(address, value);
    break;
  case 1:
    write_outside<kBytes>(address, value);
    break;
  case 2:
    cache_.purge(address);
    break;
  case 3:
    cache_.write_tag(address, value);
    break;
  case 6:
    cache_.template write_data<kBytes>(address, value);
    break;
  case 7:
    write_inside<kBytes>(address, value);
    break;
  default:
    break;
  }
}

// ---- the registers inside ----

template <class Link>
template <int kBytes>
std::uint32_t Sh7604<Link>::read_inside(std::uint32_t address) {
  const std::uint32_t offset = address & 0x1FF;
  if (address < 0xFFFFFE00U) {
    return 0;
  }
  if (offset >= 0x100) {
    const std::uint32_t value = read_long_register(offset & 0x1FC);
    if constexpr (kBytes == 4) {
      return value;
    } else if constexpr (kBytes == 2) {
      return value >> ((~address & 2) * 8) & 0xFFFF;
    } else {
      return value >> ((~address & 3) * 8) & 0xFF;
    }
  } else {
    std::uint32_t value = 0;
    for (std::uint32_t index = 0; index < kBytes; ++index) {
      value = value << 8 | read_byte_register(offset + index);
    }
    return value;
  }
}

template <class Link>
template <int kBytes>
void Sh7604<Link>::write_inside(std::uint32_t address, std::uint32_t value) {
  const std::uint32_t offset = address & 0x1FF;
  if (address < 0xFFFFFE00U) {
    return;
  }
  if (offset >= 0x100) {
    if constexpr (kBytes == 4) {
      write_long_register(offset, value);
    } else {
      // The units on this half have 32 bits: a shorter write reaches them with the value in its place.
      write_long_register(offset & 0x1FC, value & (kBytes == 2 ? 0xFFFF : 0xFF));
    }
    return;
  }
  if (offset >= 0x80 && offset < 0x84) {
    if constexpr (kBytes == 2) {
      watchdog_.write(offset & 2, static_cast<std::uint16_t>(value), time_);
      settle_interrupts();
      find_attention();
    }
    return;
  }
  for (std::uint32_t index = 0; index < kBytes; ++index) {
    write_byte_register(offset + index, static_cast<std::uint8_t>(value >> ((kBytes - 1 - index) * 8)));
  }
}

template <class Link>
std::uint8_t Sh7604<Link>::read_byte_register(std::uint32_t offset) {
  if (offset < 0x10) {
    return serial_.read(offset);
  }
  if (offset < 0x20) {
    return free_timer_.read(offset & 0xF, time_);
  }
  if (offset >= 0x62 && offset < 0x68) {
    return vectors_[offset - 0x62];
  }
  if (offset >= 0x80 && offset < 0x84) {
    return watchdog_.read(offset & 3, time_);
  }
  switch (offset) {
  case 0x60:
    return static_cast<std::uint8_t>(own_levels_b_ >> 8);
  case 0x68:
    return overflow_vector_;
  case 0x71:
  case 0x72:
    return channels_[offset - 0x71].select;
  case 0x91:
    return standby_;
  case 0x92:
  case 0x93:
    return cache_.control();
  case 0xE0:
    return static_cast<std::uint8_t>(interrupt_control_ >> 8 | 0x80); // nothing pulls the NMI line
  case 0xE1:
    return static_cast<std::uint8_t>(interrupt_control_);
  case 0xE2:
    return static_cast<std::uint8_t>(own_levels_a_ >> 8);
  case 0xE3:
    return static_cast<std::uint8_t>(own_levels_a_);
  case 0xE4:
  case 0xE5:
    return watchdog_vectors_[offset - 0xE4];
  default:
    return 0;
  }
}

template <class Link>
void Sh7604<Link>::write_byte_register(std::uint32_t offset, std::uint8_t value) {
  const auto upper = [value](std::uint16_t word) { return static_cast<std::uint16_t>((word & 0x00FF) | value << 8); };
  if (offset < 0x10) {
    serial_.write(offset, value, time_);
  } else if (offset < 0x20) {
    free_timer_.write(offset & 0xF, value, time_);
  } else if (offset >= 0x62 && offset < 0x68) {
    vectors_[offset - 0x62] = value & 0x7F;
  } else {
    switch (offset) {
    case 0x60:
      own_levels_b_ = upper(own_levels_b_);
      break;
    case 0x68:
      overflow_vector_ = value & 0x7F;
      break;
    case 0x71:
    case 0x72:
      channels_[offset - 0x71].select = value & 3;
      settle_dma();
      break;
    case 0x91:
      standby_ = value & 0xDF;
      break;
    case 0x92:
      cache_.write_control(value);
      fetched_from_ = kNowhere;
      break;
    case 0xE0:
      interrupt_control_ = static_cast<std::uint16_t>((interrupt_control_ & 0xFF) | (value & 1) << 8);
      break;
    case 0xE1:
      interrupt_control_ = static_cast<std::uint16_t>((interrupt_control_ & 0xFF00) | (value & 1));
      break;
    case 0xE2:
      own_levels_a_ = upper(own_levels_a_);
      break;
    case 0xE3:
      own_levels_a_ = static_cast<std::uint16_t>((own_levels_a_ & 0xFF00) | (value & 0xF0));
      break;
    case 0xE4:
    case 0xE5:
      watchdog_vectors_[offset - 0xE4] = value & 0x7F;
      break;
    default:
      break;
    }
  }
  settle_interrupts();
  find_attention();
}

template <class Link>
std::uint32_t Sh7604<Link>::read_long_register(std::uint32_t offset) {
  if (offset < 0x140) {
    time_ = std::max(time_, divider_.ready());
    return divider_.read(offset & 0x1F);
  }
  if (offset < 0x180) {
    return breaks_[offset >> 2 & 15];
  }
  if (offset < 0x1A0) {
    const Channel& channel = channels_[offset >> 4 & 1];
    switch (offset >> 2 & 3) {
    case 0:
      return channel.source;
    case 1:
      return channel.target;
    case 2:
      return channel.count;
    default:
      return channel.control;
    }
  }
  if (offset < 0x1B0) {
    return (offset & 4) == 0 ? channels_[offset >> 3 & 1].vector : 0;
  }
  if (offset < 0x1E0) {
    return offset == 0x1B0 ? dma_operation_ : 0;
  }
  return bus_control_[offset >> 2 & 7];
}

template <class Link>
void Sh7604<Link>::write_long_register(std::uint32_t offset, std::uint32_t value) {
  if (offset < 0x140) {
    time_ = std::max(time_, divider_.ready());
    divider_.write(offset & 0x1F, value, time_);
    settle_interrupts();
  } else if (offset < 0x180) {
    breaks_[offset >> 2 & 15] = value;
  } else if (offset < 0x1A0) {
    Channel& channel = channels_[offset >> 4 & 1];
    switch (offset >> 2 & 3) {
    case 0:
      channel.source = value;
      break;
    case 1:
      channel.target = value;
      break;
    case 2:
      channel.count = value & 0xFFFFFF;
      break;
    default: // the end's flag can only be cleared
      channel.control = (value & 0xFFFD) | (channel.control & value & 2);
      break;
    }
    settle_dma();
    settle_interrupts();
  } else if (offset < 0x1B0) {
    if ((offset & 4) == 0) {
      channels_[offset >> 3 & 1].vector = value & 0xFF;
      settle_interrupts();
    }
  } else if (offset == 0x1B0) {
    dma_operation_ = (value & 9) | (dma_operation_ & value & 6);
    settle_dma();
  } else if (offset >= 0x1E0 && (value >> 16) == 0xA55A) { // the key without which nothing changes
    const std::uint32_t slave = offset == 0x1E0 && slave_ ? 0x8000U : 0U;
    bus_control_[offset >> 2 & 7] = (value & (offset == 0x1E0 ? 0x1FF7U : 0xFFFFU)) | slave;
  }
}

// ---- DMA ----

template <class Link>
int Sh7604<Link>::next_channel() const {
  if ((dma_operation_ & 7) != 1) {
    return -1;
  }
  const bool turns = (dma_operation_ & 8) != 0;
  const std::size_t first = turns ? std::size_t{last_channel_} ^ 1U : 0U;
  return channels_[first].ready()        ? static_cast<int>(first)
         : channels_[first ^ 1U].ready() ? static_cast<int>(first ^ 1U)
                                         : -1;
}

// One unit. The bus is taken for the read and for the write.
template <class Link>
void Sh7604<Link>::transfer(int index) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  constexpr std::uint32_t kLine = 16;
  const std::uint32_t size = 1U << (channel.control >> 10 & 3);
  const bool line = size == 8;
  const auto move_on = [](std::uint32_t& address, std::uint32_t mode, std::uint32_t bytes) {
    address += mode == 1 ? bytes : mode == 2 ? 0U - bytes : 0U;
  };
  last_channel_ = static_cast<std::uint8_t>(index);
  if (size != 1 && ((channel.source | channel.target) & ((line ? 4 : size) - 1)) != 0) {
    dma_operation_ |= 4;
    settle_dma();
    raise(kDmaAddressError, pc_);
    return;
  }
  moving_ = true;
  std::int64_t time = std::max(dma_time_, written_);
  if (line) {
    std::array<std::uint32_t, 4> words{};
    if ((channel.source & (kLine - 1)) == 0) {
      link_.sh2_read_line(*this, channel.source & kOutside, words, time);
    } else {
      for (std::uint32_t part = 0; part < 4; ++part) {
        words[part] = link_.sh2_read(*this, (channel.source + part * 4) & kOutside, 4, time);
      }
    }
    for (std::uint32_t part = 0; part < 4; ++part) {
      link_.sh2_write(*this, (channel.target + part * 4) & kOutside, words[part], 4, time);
    }
    channel.source += kLine; // whatever the control says
    move_on(channel.target, channel.control >> 14 & 3, kLine);
    channel.count = (channel.count - std::min<std::uint32_t>(channel.count, 4)) & 0xFFFFFF;
  } else {
    const int bytes = static_cast<int>(size);
    const std::uint32_t value = link_.sh2_read(*this, channel.source & kOutside, bytes, time);
    link_.sh2_write(*this, channel.target & kOutside, value, bytes, time);
    move_on(channel.source, channel.control >> 12 & 3, size);
    move_on(channel.target, channel.control >> 14 & 3, size);
    channel.count = (channel.count - 1) & 0xFFFFFF;
  }
  moving_ = false;
  dma_time_ = time + (channel.burst() ? 0 : 1); // the program can come in between
  if (!channel.automatic()) {
    link_.sh2_transferred(*this, index);
  }
  if (channel.count == 0) {
    channel.control |= 2;
    settle_interrupts();
  }
  settle_dma();
}

// ---- interrupts ----

template <class Link>
void Sh7604<Link>::settle_interrupts() {
  // Those from outside come first among equals.
  level_ = outside_level_;
  const auto ask = [this](bool wanted, int level, std::uint8_t vector) {
    if (wanted && level > level_) {
      level_ = static_cast<std::uint8_t>(level);
      vector_ = vector;
    }
  };
  ask(divider_.interrupt(), own_levels_a_ >> 12, divider_.vector());
  for (const Channel& channel : channels_) {
    ask(channel.interrupt(), own_levels_a_ >> 8 & 15, static_cast<std::uint8_t>(channel.vector & 0x7F));
  }
  ask(watchdog_.interrupt(), own_levels_a_ >> 4 & 15, watchdog_vectors_[0]);
  const int serial = own_levels_b_ >> 12;
  ask(serial_.error_interrupt(), serial, vectors_[0]);
  ask(serial_.receive_interrupt(), serial, vectors_[1]);
  ask(serial_.send_interrupt(), serial, vectors_[2]);
  ask(serial_.end_interrupt(), serial, vectors_[3]);
  const int timer = own_levels_b_ >> 8 & 15;
  ask(free_timer_.capture_interrupt(), timer, vectors_[4]);
  ask(free_timer_.match_interrupt(), timer, vectors_[5]);
  ask(free_timer_.overflow_interrupt(), timer, overflow_vector_);
  own_vector_ = level_ != outside_level_;
}

template <class Link>
void Sh7604<Link>::attend() {
  free_timer_.run_to(time_);
  watchdog_.run_to(time_);
  std::uint8_t value = 0;
  while (serial_.take_sent(time_, value)) {
    link_.sh2_sent(*this, value);
  }
  settle_interrupts();
  while (dma_on_ && dma_time_ <= time_) {
    transfer(next_channel());
  }
  find_attention();
}

template <class Link>
void Sh7604<Link>::take_interrupt() {
  constexpr int kClocks = 8; // beside the stack's and the vector's accesses
  const std::uint8_t level = level_;
  std::uint8_t vector = vector_;
  if (!own_vector_) {
    vector =
        (interrupt_control_ & 1) != 0 ? link_.sh2_vector(*this, level) : static_cast<std::uint8_t>(kLevels + level / 2);
  }
  asleep_ = false;
  time_ += kClocks;
  raise(vector, pc_);
  mask_ = level;
}

template <class Link>
void Sh7604<Link>::raise(std::uint8_t vector, std::uint32_t back) {
  r_[kStack] &= ~3U;
  push(sr());
  push(back);
  jump(read<4>(vbr_ + vector * 4U));
  late_ = kNone;
  asleep_ = false;
}

// ---- the program ----

template <class Link>
void Sh7604<Link>::step() {
  if (time_ >= attention_) {
    attend();
  }
  if (level_ > mask_ && !shielded_) {
    take_interrupt();
    return;
  }
  shielded_ = false;
  if (asleep_) {
    constexpr int kNap = 4;
    time_ += kNap;
    return;
  }
  const std::uint32_t at = pc_;
  if ((at & 1) != 0) {
    pc_ &= ~1U;
    raise(kAddressError, at);
    return;
  }
  const std::uint32_t op = fetch(at);
  pc_ = at + 2;
  here_ = at + 4;
  execute(op);
  if (fault_) {
    fault_ = false;
    raise(kAddressError, pc_);
  }
}

template <class Link>
void Sh7604<Link>::jump_late(std::uint32_t target) {
  const std::uint32_t branch = pc_ - 2;
  slot_ = true;
  const std::uint32_t op = fetch(pc_);
  here_ = target + 2;
  execute(op);
  slot_ = false;
  if (std::exchange(bad_slot_, false)) {
    raise(kIllegalSlot, branch);
    return;
  }
  ++time_;
  jump(target);
}

template <class Link>
void Sh7604<Link>::illegal() {
  if (!in_slot()) {
    raise(kIllegal, pc_ - 2);
  }
}

template <class Link>
constexpr std::uint8_t Sh7604<Link>::need_of(std::uint32_t index) {
  const std::uint32_t group = index >> 8;
  const std::uint32_t low = index & 0xFF;
  const std::uint32_t last = index & 15;
  switch (group) {
  case 0x0:
    if (last >= 0x4 && last <= 0x6) {
      return kReadsN | kReadsM | kReads0 | kMemory;
    }
    if (last >= 0xC && last <= 0xE) {
      return kReadsM | kReads0 | kMemory;
    }
    if (last == 0x7) {
      return kReadsN | kReadsM | kMultiplies;
    }
    if (last == 0xF) {
      return kReadsN | kReadsM | kMemory | kMultiplies;
    }
    if (low == 0x0A || low == 0x1A || low == 0x28) {
      return kResult;
    }
    return low == 0x03 || low == 0x23 ? kReadsN : 0;
  case 0x1:
    return kReadsN | kReadsM | kMemory;
  case 0x2:
    return static_cast<std::uint8_t>(kReadsN | kReadsM | (last <= 6 ? kMemory : 0) | (last >= 0xE ? kMultiplies : 0));
  case 0x3:
    return static_cast<std::uint8_t>(kReadsN | kReadsM | (last == 0x5 || last == 0xD ? kMultiplies : 0));
  case 0x4:
    if (last == 0xF) {
      return kReadsN | kReadsM | kMemory | kMultiplies;
    }
    if (low == 0x02 || low == 0x12 || low == 0x06 || low == 0x16) {
      return kReadsN | kMemory | kResult;
    }
    if (low == 0x0A || low == 0x1A) {
      return kReadsN | kResult;
    }
    return static_cast<std::uint8_t>(kReadsN |
                                     (last == 2 || last == 3 || last == 6 || last == 7 || low == 0x1B ? kMemory : 0));
  case 0x5:
    return kReadsM | kMemory;
  case 0x6:
    return static_cast<std::uint8_t>(kReadsM | (last <= 6 && last != 3 ? kMemory : 0));
  case 0x7:
    return kReadsN;
  case 0x8: // by the second digit; the register is where others have Rm
    switch (low) {
    case 0x0:
    case 0x1:
      return kReadsM | kReads0 | kMemory;
    case 0x4:
    case 0x5:
      return kReadsM | kMemory;
    case 0x8:
      return kReads0;
    default:
      return 0;
    }
  case 0x9:
  case 0xD:
    return kMemory;
  case 0xC:
    return static_cast<std::uint8_t>((low == 3 || low == 7 || (low >= 8 && low < 12) ? 0 : kMemory) |
                                     (low <= 2 || low >= 8 ? kReads0 : 0));
  default:
    return 0;
  }
}

template <class Link>
void Sh7604<Link>::execute(std::uint32_t op) {
  static constexpr std::array<std::uint8_t, kNeeds> kNeedTable = make_needs();
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  const std::uint32_t need = kNeedTable[need_index(op)];
  // What the last instruction loaded is there a clock later.
  if (late_ != kNone) {
    if (((need & kReadsN) != 0 && n == late_) || ((need & kReadsM) != 0 && m == late_) ||
        ((need & kReads0) != 0 && late_ == 0)) {
      ++time_;
    }
    late_ = kNone;
  }
  if ((need & (kResult | kMultiplies)) != 0) {
    // A new product may begin while the last one's end is still under way.
    time_ = std::max(time_, multiplier_ready_ - ((need & kMultiplies) != 0 ? 2 : 0));
  }
  // An access to memory from the second half of a long word meets the fetch of the next one.
  if ((need & kMemory) != 0 && ((pc_ & 2) != 0) == slot_) {
    ++time_;
  }
  ++time_;
  switch (op >> 12) {
  case 0x0:
    execute_0(op);
    break;
  case 0x1: // MOV.L Rm,@(disp,Rn)
    write<4>(r_[n] + (op & 15) * 4, r_[m]);
    break;
  case 0x2:
    execute_2(op);
    break;
  case 0x3:
    execute_3(op);
    break;
  case 0x4:
    execute_4(op);
    break;
  case 0x5: // MOV.L @(disp,Rm),Rn
    loaded(n, read<4>(r_[m] + (op & 15) * 4));
    break;
  case 0x6:
    execute_6(op);
    break;
  case 0x7: // ADD #imm,Rn
    r_[n] += signed_byte(op);
    break;
  case 0x8:
    execute_8(op);
    break;
  case 0x9: // MOV.W @(disp,PC),Rn
    loaded(n, signed_word(read<2>(here_ + (op & 0xFF) * 2)));
    break;
  case 0xA: // BRA
  case 0xB: // BSR
    if (!in_slot()) {
      const std::uint32_t target = here_ + ((op & 0xFFF) ^ 0x800) * 2 - 0x1000;
      if ((op & 0x1000) != 0) {
        pr_ = here_;
      }
      jump_late(target);
    }
    break;
  case 0xC:
    execute_c(op);
    break;
  case 0xD: // MOV.L @(disp,PC),Rn
    loaded(n, read<4>((here_ & ~3U) + (op & 0xFF) * 4));
    break;
  case 0xE: // MOV #imm,Rn
    r_[n] = signed_byte(op);
    break;
  default:
    illegal();
    break;
  }
}

template <class Link>
void Sh7604<Link>::execute_0(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  switch (op & 15) {
  case 0x4: // MOV.B Rm,@(R0,Rn)
    write<1>(r_[n] + r_[0], r_[m]);
    return;
  case 0x5:
    write<2>(r_[n] + r_[0], r_[m]);
    return;
  case 0x6:
    write<4>(r_[n] + r_[0], r_[m]);
    return;
  case 0x7: // MUL.L
    multiplied(3);
    ++time_;
    macl_ = r_[n] * r_[m];
    return;
  case 0xC: // MOV.B @(R0,Rm),Rn
    loaded(n, signed_byte(read<1>(r_[m] + r_[0])));
    return;
  case 0xD:
    loaded(n, signed_word(read<2>(r_[m] + r_[0])));
    return;
  case 0xE:
    loaded(n, read<4>(r_[m] + r_[0]));
    return;
  case 0xF: { // MAC.L @Rm+,@Rn+
    const auto a = static_cast<std::int32_t>(read<4>(r_[n]));
    r_[n] += 4;
    const auto b = static_cast<std::int32_t>(read<4>(r_[m]));
    r_[m] += 4;
    ++time_;
    multiplied(2);
    const std::int64_t product = std::int64_t{a} * b;
    const auto total =
        static_cast<std::int64_t>(static_cast<std::uint64_t>(sum()) + static_cast<std::uint64_t>(product));
    constexpr std::int64_t kMost = (std::int64_t{1} << 47) - 1;
    set_sum(s_ ? std::clamp(total, -kMost - 1, kMost) : total);
    return;
  }
  default:
    execute_control(op);
    return;
  }
}

template <class Link>
void Sh7604<Link>::execute_control(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  switch (op & 0xFF) {
  case 0x02: // STC SR,Rn
    r_[n] = sr();
    shielded_ = true;
    return;
  case 0x12:
    r_[n] = gbr_;
    shielded_ = true;
    return;
  case 0x22:
    r_[n] = vbr_;
    shielded_ = true;
    return;
  case 0x03: // BSRF Rm
    if (!in_slot()) {
      const std::uint32_t target = here_ + r_[n];
      pr_ = here_;
      jump_late(target);
    }
    return;
  case 0x23: // BRAF Rm
    if (!in_slot()) {
      jump_late(here_ + r_[n]);
    }
    return;
  case 0x0A: // STS MACH,Rn
    r_[n] = mach_;
    shielded_ = true;
    return;
  case 0x1A:
    r_[n] = macl_;
    shielded_ = true;
    return;
  case 0x2A:
    r_[n] = pr_;
    shielded_ = true;
    return;
  case 0x29: // MOVT Rn
    r_[n] = t_ ? 1 : 0;
    return;
  default:
    break;
  }
  switch (op) {
  case 0x0008: // CLRT
    t_ = false;
    break;
  case 0x0018: // SETT
    t_ = true;
    break;
  case 0x0028: // CLRMAC
    mach_ = macl_ = 0;
    break;
  case 0x0009: // NOP
    break;
  case 0x0019: // DIV0U
    m_ = q_ = t_ = false;
    break;
  case 0x000B: // RTS
    if (!in_slot()) {
      jump_late(pr_);
    }
    break;
  case 0x001B: // SLEEP
    if (!in_slot()) {
      constexpr int kMore = 2;
      time_ += kMore;
      asleep_ = true;
    }
    break;
  case 0x002B: // RTE
    if (!in_slot()) {
      const std::uint32_t target = read<4>(r_[kStack]);
      const std::uint32_t status = read<4>(r_[kStack] + 4);
      r_[kStack] += 8;
      constexpr int kMore = 2;
      time_ += kMore;
      set_sr(status);
      jump_late(target);
    }
    break;
  default:
    illegal();
    break;
  }
}

template <class Link>
void Sh7604<Link>::execute_2(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  const std::uint32_t value = r_[m];
  switch (op & 15) {
  case 0x0: // MOV.B Rm,@Rn
    write<1>(r_[n], value);
    break;
  case 0x1:
    write<2>(r_[n], value);
    break;
  case 0x2:
    write<4>(r_[n], value);
    break;
  case 0x4: // MOV.B Rm,@-Rn
    r_[n] -= 1;
    write<1>(r_[n], value);
    break;
  case 0x5:
    r_[n] -= 2;
    write<2>(r_[n], value);
    break;
  case 0x6:
    r_[n] -= 4;
    write<4>(r_[n], value);
    break;
  case 0x7: // DIV0S
    q_ = r_[n] >> 31 != 0;
    m_ = value >> 31 != 0;
    t_ = q_ != m_;
    break;
  case 0x8: // TST
    t_ = (r_[n] & value) == 0;
    break;
  case 0x9:
    r_[n] &= value;
    break;
  case 0xA:
    r_[n] ^= value;
    break;
  case 0xB:
    r_[n] |= value;
    break;
  case 0xC: { // CMP/STR
    const std::uint32_t both = r_[n] ^ value;
    t_ = (both & 0xFF000000U) == 0 || (both & 0xFF0000) == 0 || (both & 0xFF00) == 0 || (both & 0xFF) == 0;
    break;
  }
  case 0xD: // XTRCT
    r_[n] = r_[n] >> 16 | value << 16;
    break;
  case 0xE: // MULU.W
    multiplied(2);
    macl_ = (r_[n] & 0xFFFF) * (value & 0xFFFF);
    break;
  case 0xF: // MULS.W
    multiplied(2);
    macl_ = signed_word(r_[n]) * signed_word(value);
    break;
  default:
    illegal();
    break;
  }
}

template <class Link>
void Sh7604<Link>::execute_3(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  const std::uint32_t value = r_[op >> 4 & 15];
  const std::uint32_t old = r_[n];
  const auto a = static_cast<std::int32_t>(old);
  const auto b = static_cast<std::int32_t>(value);
  switch (op & 15) {
  case 0x0: // CMP/EQ
    t_ = old == value;
    break;
  case 0x2: // CMP/HS
    t_ = old >= value;
    break;
  case 0x3: // CMP/GE
    t_ = a >= b;
    break;
  case 0x4: { // DIV1: one bit of a quotient
    const bool out = old >> 31 != 0;
    const std::uint32_t shifted = old << 1 | (t_ ? 1U : 0U);
    const bool minus = q_ == m_;
    r_[n] = minus ? shifted - value : shifted + value;
    const bool carry = minus ? shifted < value : r_[n] < shifted;
    q_ = (out != carry) != m_;
    t_ = q_ == m_;
    break;
  }
  case 0x5: // DMULU.L
    multiplied(3);
    ++time_;
    set_sum(static_cast<std::int64_t>(std::uint64_t{old} * value));
    break;
  case 0x6: // CMP/HI
    t_ = old > value;
    break;
  case 0x7: // CMP/GT
    t_ = a > b;
    break;
  case 0x8:
    r_[n] = old - value;
    break;
  case 0xA: { // SUBC
    const std::uint64_t result = std::uint64_t{old} - value - (t_ ? 1U : 0U);
    r_[n] = static_cast<std::uint32_t>(result);
    t_ = (result >> 32 & 1) != 0;
    break;
  }
  case 0xB: // SUBV
    r_[n] = old - value;
    t_ = (((old ^ value) & (old ^ r_[n])) >> 31) != 0;
    break;
  case 0xC:
    r_[n] = old + value;
    break;
  case 0xD: // DMULS.L
    multiplied(3);
    ++time_;
    set_sum(std::int64_t{a} * b);
    break;
  case 0xE: { // ADDC
    const std::uint64_t result = std::uint64_t{old} + value + (t_ ? 1U : 0U);
    r_[n] = static_cast<std::uint32_t>(result);
    t_ = result >> 32 != 0;
    break;
  }
  case 0xF: // ADDV
    r_[n] = old + value;
    t_ = ((~(old ^ value) & (old ^ r_[n])) >> 31) != 0;
    break;
  default:
    illegal();
    break;
  }
}

template <class Link>
void Sh7604<Link>::execute_4(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  std::uint32_t& reg = r_[n];
  if ((op & 15) == 0xF) { // MAC.W @Rm+,@Rn+
    const std::size_t m = op >> 4 & 15;
    const auto a = static_cast<std::int16_t>(read<2>(r_[n]));
    r_[n] += 2;
    const auto b = static_cast<std::int16_t>(read<2>(r_[m]));
    r_[m] += 2;
    ++time_;
    multiplied(1);
    const std::int64_t product = std::int64_t{a} * b;
    if (s_) {
      const std::int64_t total = static_cast<std::int32_t>(macl_) + product;
      const std::int64_t kept = std::clamp<std::int64_t>(total, std::numeric_limits<std::int32_t>::min(),
                                                         std::numeric_limits<std::int32_t>::max());
      macl_ = static_cast<std::uint32_t>(kept);
      if (kept != total) {
        mach_ |= 1;
      }
    } else {
      set_sum(static_cast<std::int64_t>(static_cast<std::uint64_t>(sum()) + static_cast<std::uint64_t>(product)));
    }
    return;
  }
  // The registers beside the sixteen, to the stack and from it
  const auto store = [&](std::uint32_t value) {
    reg -= 4;
    write<4>(reg, value);
    shielded_ = true;
  };
  const auto load = [&] {
    const std::uint32_t value = read<4>(reg);
    reg += 4;
    shielded_ = true;
    return value;
  };
  switch (op & 0xFF) {
  case 0x00: // SHLL
  case 0x20: // SHAL
    t_ = reg >> 31 != 0;
    reg <<= 1;
    break;
  case 0x01: // SHLR
    t_ = (reg & 1) != 0;
    reg >>= 1;
    break;
  case 0x21: // SHAR
    t_ = (reg & 1) != 0;
    reg = reg >> 1 | (reg & 0x80000000U);
    break;
  case 0x04: // ROTL
    t_ = reg >> 31 != 0;
    reg = reg << 1 | reg >> 31;
    break;
  case 0x05: // ROTR
    t_ = (reg & 1) != 0;
    reg = reg >> 1 | reg << 31;
    break;
  case 0x24: { // ROTCL
    const bool out = reg >> 31 != 0;
    reg = reg << 1 | (t_ ? 1U : 0U);
    t_ = out;
    break;
  }
  case 0x25: { // ROTCR
    const bool out = (reg & 1) != 0;
    reg = reg >> 1 | (t_ ? 0x80000000U : 0U);
    t_ = out;
    break;
  }
  case 0x08:
    reg <<= 2;
    break;
  case 0x18:
    reg <<= 8;
    break;
  case 0x28:
    reg <<= 16;
    break;
  case 0x09:
    reg >>= 2;
    break;
  case 0x19:
    reg >>= 8;
    break;
  case 0x29:
    reg >>= 16;
    break;
  case 0x10: // DT
    t_ = --reg == 0;
    break;
  case 0x11: // CMP/PZ
    t_ = reg >> 31 == 0;
    break;
  case 0x15: // CMP/PL
    t_ = reg >> 31 == 0 && reg != 0;
    break;
  case 0x02: // STS.L MACH,@-Rn
    store(mach_);
    break;
  case 0x12:
    store(macl_);
    break;
  case 0x22:
    store(pr_);
    break;
  case 0x03: // STC.L SR,@-Rn
    ++time_;
    store(sr());
    break;
  case 0x13:
    ++time_;
    store(gbr_);
    break;
  case 0x23:
    ++time_;
    store(vbr_);
    break;
  case 0x06: // LDS.L @Rm+,MACH
    mach_ = load();
    break;
  case 0x16:
    macl_ = load();
    break;
  case 0x26:
    pr_ = load();
    break;
  case 0x07: // LDC.L @Rm+,SR
    time_ += 2;
    set_sr(load());
    break;
  case 0x17:
    time_ += 2;
    gbr_ = load();
    break;
  case 0x27:
    time_ += 2;
    vbr_ = load();
    break;
  case 0x0A: // LDS Rm,MACH
    mach_ = reg;
    shielded_ = true;
    break;
  case 0x1A:
    macl_ = reg;
    shielded_ = true;
    break;
  case 0x2A:
    pr_ = reg;
    shielded_ = true;
    break;
  case 0x0E: // LDC Rm,SR
    set_sr(reg);
    shielded_ = true;
    break;
  case 0x1E:
    gbr_ = reg;
    shielded_ = true;
    break;
  case 0x2E:
    vbr_ = reg;
    shielded_ = true;
    break;
  case 0x0B: // JSR
    if (!in_slot()) {
      const std::uint32_t target = reg;
      pr_ = here_;
      jump_late(target);
    }
    break;
  case 0x2B: // JMP
    if (!in_slot()) {
      jump_late(reg);
    }
    break;
  case 0x1B: { // TAS.B, past the cache
    const std::uint32_t address = reg;
    const std::uint32_t value = read_outside<1>(address);
    time_ += 2;
    t_ = value == 0;
    write<1>(address, value | 0x80);
    break;
  }
  default:
    illegal();
    break;
  }
}

template <class Link>
void Sh7604<Link>::execute_6(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  const std::uint32_t value = r_[m];
  switch (op & 15) {
  case 0x0: // MOV.B @Rm,Rn
    loaded(n, signed_byte(read<1>(value)));
    break;
  case 0x1:
    loaded(n, signed_word(read<2>(value)));
    break;
  case 0x2:
    loaded(n, read<4>(value));
    break;
  case 0x3:
    r_[n] = value;
    break;
  case 0x4: // MOV.B @Rm+,Rn: what is loaded counts if both are one
    r_[m] = value + 1;
    loaded(n, signed_byte(read<1>(value)));
    break;
  case 0x5:
    r_[m] = value + 2;
    loaded(n, signed_word(read<2>(value)));
    break;
  case 0x6:
    r_[m] = value + 4;
    loaded(n, read<4>(value));
    break;
  case 0x7:
    r_[n] = ~value;
    break;
  case 0x8: // SWAP.B
    r_[n] = (value & 0xFFFF0000U) | (value >> 8 & 0xFF) | (value & 0xFF) << 8;
    break;
  case 0x9: // SWAP.W
    r_[n] = value >> 16 | value << 16;
    break;
  case 0xA: { // NEGC
    const std::uint64_t result = std::uint64_t{0} - value - (t_ ? 1U : 0U);
    r_[n] = static_cast<std::uint32_t>(result);
    t_ = (result >> 32 & 1) != 0;
    break;
  }
  case 0xB:
    r_[n] = 0U - value;
    break;
  case 0xC: // EXTU.B
    r_[n] = value & 0xFF;
    break;
  case 0xD:
    r_[n] = value & 0xFFFF;
    break;
  case 0xE: // EXTS.B
    r_[n] = signed_byte(value);
    break;
  default:
    r_[n] = signed_word(value);
    break;
  }
}

template <class Link>
void Sh7604<Link>::execute_8(std::uint32_t op) {
  const std::size_t m = op >> 4 & 15;
  const std::uint32_t low = op & 15;
  const std::uint32_t target = here_ + signed_byte(op) * 2;
  switch (op >> 8 & 15) {
  case 0x0: // MOV.B R0,@(disp,Rn)
    write<1>(r_[m] + low, r_[0]);
    break;
  case 0x1:
    write<2>(r_[m] + low * 2, r_[0]);
    break;
  case 0x4: // MOV.B @(disp,Rm),R0
    loaded(0, signed_byte(read<1>(r_[m] + low)));
    break;
  case 0x5:
    loaded(0, signed_word(read<2>(r_[m] + low * 2)));
    break;
  case 0x8: // CMP/EQ #imm,R0
    t_ = r_[0] == signed_byte(op);
    break;
  case 0x9: // BT
  case 0xB: // BF
    if (!in_slot() && t_ == ((op & 0x200) == 0)) {
      constexpr int kMore = 2;
      time_ += kMore;
      jump(target);
    }
    break;
  case 0xD: // BT/S
  case 0xF: // BF/S
    if (!in_slot() && t_ == ((op & 0x200) == 0)) {
      jump_late(target);
    }
    break;
  default:
    illegal();
    break;
  }
}

template <class Link>
void Sh7604<Link>::execute_c(std::uint32_t op) {
  const std::uint32_t low = op & 0xFF;
  // On a byte in memory, by GBR and R0
  const auto change = [&](auto&& how) {
    const std::uint32_t address = gbr_ + r_[0];
    const std::uint32_t value = read<1>(address);
    time_ += 2;
    write<1>(address, how(value));
  };
  switch (op >> 8 & 15) {
  case 0x0: // MOV.B R0,@(disp,GBR)
    write<1>(gbr_ + low, r_[0]);
    break;
  case 0x1:
    write<2>(gbr_ + low * 2, r_[0]);
    break;
  case 0x2:
    write<4>(gbr_ + low * 4, r_[0]);
    break;
  case 0x3: // TRAPA
    if (!in_slot()) {
      constexpr int kMore = 5;
      time_ += kMore;
      raise(static_cast<std::uint8_t>(low), pc_);
    }
    break;
  case 0x4: // MOV.B @(disp,GBR),R0
    loaded(0, signed_byte(read<1>(gbr_ + low)));
    break;
  case 0x5:
    loaded(0, signed_word(read<2>(gbr_ + low * 2)));
    break;
  case 0x6:
    loaded(0, read<4>(gbr_ + low * 4));
    break;
  case 0x7: // MOVA
    r_[0] = (here_ & ~3U) + low * 4;
    break;
  case 0x8:
    t_ = (r_[0] & low) == 0;
    break;
  case 0x9:
    r_[0] &= low;
    break;
  case 0xA:
    r_[0] ^= low;
    break;
  case 0xB:
    r_[0] |= low;
    break;
  case 0xC: // TST.B #imm,@(R0,GBR)
    t_ = (read<1>(gbr_ + r_[0]) & low) == 0;
    time_ += 2;
    break;
  case 0xD:
    change([low](std::uint32_t value) { return value & low; });
    break;
  case 0xE:
    change([low](std::uint32_t value) { return value ^ low; });
    break;
  default:
    change([low](std::uint32_t value) { return value | low; });
    break;
  }
}

// ---- the state ----

template <class Link>
void Sh7604<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("sh7604", 1, [&] {
    archive.sync("time", time_);
    archive.sync("written", written_);
    archive.sync("multiplier_ready", multiplier_ready_);
    archive.sync_array("registers", std::span(r_));
    archive.sync("pc", pc_);
    archive.sync("pr", pr_);
    archive.sync("gbr", gbr_);
    archive.sync("vbr", vbr_);
    archive.sync("mach", mach_);
    archive.sync("macl", macl_);
    std::uint32_t status = sr();
    archive.sync("sr", status);
    if (archive.is_reading()) {
      set_sr(status);
    }
    archive.sync("late", late_);
    archive.sync("shielded", shielded_);
    archive.sync("asleep", asleep_);
    archive.sync("fetched", fetched_);
    archive.sync("fetched_from", fetched_from_);
    cache_.sync_state(archive);
    divider_.sync_state(archive);
    free_timer_.sync_state(archive);
    watchdog_.sync_state(archive);
    serial_.sync_state(archive);
    for (Channel& channel : channels_) {
      archive.section("channel", 1, [&] {
        archive.sync("source", channel.source);
        archive.sync("target", channel.target);
        archive.sync("count", channel.count);
        archive.sync("control", channel.control);
        archive.sync("vector", channel.vector);
        archive.sync("select", channel.select);
        archive.sync("asked", channel.asked);
      });
    }
    archive.sync("dma_operation", dma_operation_);
    archive.sync("dma_time", dma_time_);
    archive.sync("last_channel", last_channel_);
    archive.sync("outside_level", outside_level_);
    archive.sync("own_levels_a", own_levels_a_);
    archive.sync("own_levels_b", own_levels_b_);
    archive.sync("interrupt_control", interrupt_control_);
    archive.sync_array("vectors", std::span(vectors_));
    archive.sync("overflow_vector", overflow_vector_);
    archive.sync_array("watchdog_vectors", std::span(watchdog_vectors_));
    archive.sync("standby", standby_);
    archive.sync_array("bus_control", std::span(bus_control_));
    archive.sync_array("breaks", std::span(breaks_));
    if (archive.is_reading()) {
      dma_on_ = next_channel() >= 0;
      settle_interrupts();
      find_attention();
    }
  });
}

} // namespace vitrine::devices
