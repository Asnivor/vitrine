// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) jsgroth and contributors (the files name no authors)
// Derived from: jgenesis @ 0c8b052428 cpu/sh2-emu/src/dma.rs (whose turn it is)
// Modifications: Copyright (C) 2026 Vitrine contributors

// The rest of sh7604.h: what happens beside the program, the registers inside, and what an instruction costs.

#pragma once

namespace vitrine::devices {

// ---- power and reset ----

template <class Link>
void Sh7604<Link>::power_on(std::int64_t time) {
  waits_ = false;
  this->clear_program();
  cache_.power_on();
  time_ = time;
  reset(time);
}

template <class Link>
void Sh7604<Link>::reset(std::int64_t time) {
  constexpr int kClocks = 5;
  waits_ = back_ = false;
  anchor_ = kNowhere;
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
    ++deeds_;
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
  ++deeds_;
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
  constexpr std::uint32_t kTimerFlags = 0xFFFFFE11;
  if (kBytes == 1 && address == kTimerFlags) {
    polls_ = true;
    return free_timer_.read(1, time_);
  }
  ++deeds_;
  const std::uint32_t offset = address & 0x1FF;
  if (address < 0xFFFFFE00U) {
    return 0;
  }
  if (offset >= 0x100) {
    finish_burst(); // these units are on the bus that the DMA has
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
    finish_burst();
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
  if constexpr (kBytes == 2) {
    // The cache's control register has eight bits, and a word reaches it with the lower ones: Sega's SGL library sets
    // the bit that empties the cache there.
    if (offset == 0x92) {
      write_byte_register(offset, static_cast<std::uint8_t>(value));
      return;
    }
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
  push(this->sr());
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
  execute_next();
  if (back_) {
    back_ = false;
    if (looks_) {
      look_at_loop();
    }
  }
}

template <class Link>
void Sh7604<Link>::execute_next() {
  const std::uint32_t at = pc_;
  if ((at & 1) != 0) {
    pc_ &= ~1U;
    raise(kAddressError, at);
    return;
  }
  const std::uint32_t op = fetch(at);
  pc_ = at + 2;
  here_ = at + 4;
  this->execute(op);
  if (fault_) {
    fault_ = false;
    raise(kAddressError, pc_);
  }
}

// The program has gone back to an earlier instruction.
template <class Link>
void Sh7604<Link>::look_at_loop() {
  if (deeds_ != anchor_deeds_) { // the first round of what may be a loop
    inner_ = kNowhere;
  } else if (pc_ == inner_) {
    return;
  } else if (pc_ == anchor_ && !anchor_known_) { // the second, which did nothing outside
    anchor_known_ = true;
    anchor_time_ = time_;
    anchor_round_ = round();
    return;
  } else if (pc_ == anchor_) {
    const auto period = static_cast<std::size_t>(time_ - std::exchange(anchor_time_, time_));
    const Round now = round();
    const bool same = now == anchor_round_;
    counter_ = kNoCounter;
    if (same || counts(anchor_round_, now)) {
      anchor_round_ = now;
      if (period <= kLongestRound) {
        period_ = period;
        set_aside();
      }
      return;
    }
    constexpr int kTries = 3; // the first rounds may still differ
    if (++differed_ >= kTries) {
      inner_ = pc_; // it counts, or waits for a sum: what is round it may be the loop
      anchor_ = kNowhere;
    }
    anchor_round_ = now;
    return;
  }
  differed_ = 0;
  anchor_ = pc_;
  anchor_deeds_ = deeds_;
  anchor_known_ = false;
}

// Whether two rounds differ by a register alone that the loop adds to and doesn't use, or that is the count of a delay.
template <class Link>
bool Sh7604<Link>::counts(const Round& before, const Round& now) {
  std::size_t which = kNoCounter;
  for (std::size_t index = 0; index < now.r.size(); ++index) {
    if (now.r[index] != before.r[index]) {
      if (which != kNoCounter) {
        return false;
      }
      which = index;
    }
  }
  Round same = now;
  if (which == kNoCounter) {
    return false;
  }
  same.r[which] = before.r[which];
  constexpr std::uint32_t kLongest = 16;
  if (same != before || branch_ < pc_ || branch_ - pc_ > kLongest * 2) {
    return false;
  }
  constexpr std::uint32_t kCountDown = 0x4010, kBranchNoSlot = 0x8900, kAdd = 0x7000;
  const auto op_at = [this](std::uint32_t address) { return read<2, true>(address); }; // it is in the cache
  const auto n = static_cast<std::uint32_t>(which);
  const std::uint32_t back = op_at(branch_);
  delay_ = branch_ == pc_ + 2 && op_at(pc_) == (kCountDown | n << 8) && (back & 0xFF00) == 0x8B00;
  end_ = (back & 0xFD00) == kBranchNoSlot ? branch_ : branch_ + 2;
  if (which == 0 && !delay_) { // some instructions use R0 without naming it
    return false;
  }
  for (std::uint32_t at = pc_; at <= end_ && !delay_; at += 2) {
    const std::uint32_t op = op_at(at);
    if ((op & 0xFF00) != (kAdd | n << 8) && ((op >> 8 & 15) == n || (op >> 4 & 15) == n)) {
      return false;
    }
  }
  counter_ = which;
  each_round_ = now.r[which] - before.r[which];
  return true;
}

// One round more, to see where its instructions end; then the time goes back to where it began.
template <class Link>
void Sh7604<Link>::set_aside() {
  const auto period = static_cast<std::int64_t>(period_);
  constexpr std::uint32_t kFew = 6; // rounds that aren't worth it
  const bool counts = counter_ != kNoCounter;
  if (counts && delay_ && r_[counter_] < kFew) {
    return;
  }
  if (dma_on_ || shielded_ || level_ > mask_ || time_ + period >= attention_ || time_ < multiplier_ready_) {
    return;
  }
  const std::int64_t began = time_, ready = multiplier_ready_;
  free_timer_.run_to(began); // it may still stand where it was last read
  const Sh2FreeTimer timer = free_timer_;
  const std::int64_t flag = timer.next_flag() - period; // a round less: the read is somewhere in it
  if (began + period > flag) {
    return; // the loop may end by it: executed round by round, as the time must not run ahead
  }
  polls_ = false;
  const std::uint8_t mask = mask_;
  std::size_t clock = 0;
  bool same = true;
  while (time_ < began + period) {
    execute_next();
    back_ = false;
    const auto end = static_cast<std::size_t>(time_ - began);
    if (end > period_ || (counts && (pc_ < anchor_ || pc_ > end_)) || shielded_ || mask_ != mask || asleep_) {
      same = false;
      break;
    }
    for (; clock <= end; ++clock) {
      ends_[clock] = static_cast<std::uint16_t>(end);
    }
  }
  Round after = round();
  if (counts) {
    after.r[counter_] -= each_round_;
  }
  if (!same || time_ < multiplier_ready_ || deeds_ != anchor_deeds_ || pc_ != anchor_ || after != anchor_round_) {
    anchor_ = kNowhere; // executed all the same: the time stays
    return;
  }
  r_ = after.r;
  last_ = counts && delay_ ? began + period * static_cast<std::int64_t>(r_[counter_] - 1)
                           : std::numeric_limits<std::int64_t>::max();
  if (polls_) {
    free_timer_ = timer;
    last_ = std::min(last_, flag);
  }
  ends_[0] = 0;
  time_ = began;
  multiplier_ready_ = ready;
  began_ = began;
  waits_ = true;
}

template <class Link>
bool Sh7604<Link>::wait_until(std::int64_t end) {
  if (end > std::min(attention_, last_) || level_ > mask_) {
    wake();
    return false;
  }
  if (end <= time_) {
    return true;
  }
  std::int64_t clocks = end - began_;
  if (const auto period = static_cast<std::int64_t>(period_); clocks >= period) {
    const std::int64_t whole = clocks < 2 * period ? period : clocks - clocks % period;
    began_ += whole;
    clocks -= whole;
    if (counter_ != kNoCounter) {
      r_[counter_] += static_cast<std::uint32_t>(whole / period) * each_round_;
    }
  }
  time_ = began_ + ends_[static_cast<std::size_t>(clocks)];
  return true;
}

template <class Link>
void Sh7604<Link>::wake() {
  if (!waits_) {
    return;
  }
  waits_ = false;
  anchor_ = kNowhere;
  const std::int64_t now = time_;
  for (time_ = began_; time_ < now;) {
    execute_next();
  }
  back_ = false;
}

template <class Link>
void Sh7604<Link>::jump_late(std::uint32_t target) {
  slot_ = true;
  const std::uint32_t op = fetch(pc_);
  here_ = target + 2;
  this->execute(op);
  slot_ = false;
  if (std::exchange(bad_slot_, false)) {
    raise(kIllegalSlot, target); // what is saved is where the jump goes (the manual's 4.5.3)
    return;
  }
  ++time_;
  jump(target);
}

// What the program waits for before an instruction, and the instruction's own clock
template <class Link>
void Sh7604<Link>::prepare(std::uint32_t op, std::uint32_t need) {
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  // What the last instruction loaded is there a clock later.
  if (late_ != kNone) {
    if (((need & Need::kReadsN) != 0 && n == late_) || ((need & Need::kReadsM) != 0 && m == late_) ||
        ((need & Need::kReads0) != 0 && late_ == 0)) {
      ++time_;
    }
    late_ = kNone;
  }
  if ((need & (Need::kResult | Need::kMultiplies)) != 0) {
    // A new product may begin while the last one's end is still under way.
    time_ = std::max(time_, multiplier_ready_ - ((need & Need::kMultiplies) != 0 ? 2 : 0));
  }
  // An access to memory from the second half of a long word meets the fetch of the next one.
  if ((need & Need::kMemory) != 0 && ((pc_ & 2) != 0) == slot_) {
    ++time_;
  }
  ++time_;
}

template <class Link>
void Sh7604<Link>::spend(ShCost cost) {
  switch (cost) {
  case ShCost::LongProduct:
  case ShCost::Sum:
  case ShCost::StoreControl:
    ++time_;
    break;
  case ShCost::Trap:
    time_ += 5;
    break;
  default:
    time_ += 2;
    break;
  }
}

// ---- the state ----

template <class Link>
void Sh7604<Link>::sync_state(emu::StateArchive& archive) {
  wake();
  anchor_ = kNowhere;
  if (!archive.is_reading()) {
    free_timer_.run_to(time_); // so that the state doesn't depend on when it was last looked at
  }
  archive.section("sh7604", 1, [&] {
    archive.sync("time", time_);
    archive.sync("written", written_);
    archive.sync("multiplier_ready", multiplier_ready_);
    this->sync_program(archive);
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
