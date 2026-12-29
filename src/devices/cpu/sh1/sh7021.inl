// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) PSI, kasami, partlyhuman and the contributors of LoopyMSE and Gloopy
// Derived from: Gloopy @ a87f853d21 src/core/sh2/{sh2,sh2_bus,sh2_interpreter}.cpp and peripherals/sh2_{dmac,intc}.cpp
// (what each access, jump, product, exception and unit of DMA was measured to take)
// Modifications: Copyright (C) 2026 Vitrine contributors

// The rest of sh7021.h.

#pragma once

namespace vitrine::devices {

// ---- power and reset ----

template <class Link>
void Sh7021<Link>::power_on(std::int64_t time) {
  this->clear_program();
  ram_.fill(0);
  time_ = time;
  reset(time);
}

template <class Link>
void Sh7021<Link>::reset(std::int64_t time) {
  time_ = std::max(time_, time);
  vbr_ = 0;
  mask_ = kMaskable;
  late_ = kNone;
  shielded_ = asleep_ = slot_ = bad_slot_ = false;
  ready_ = external_ = executing_ = reading_ = sequence_ = pushed_ = false;
  accessed_ = accessed_before_ = loaded_dynamic_ = loaded_dynamic_before_ = returned_ = fault_ = false;
  port_clocks_ = trailing_ = 0;
  port_only_inside_ = port_waited_ = false;
  jump_ = Jump::None;
  fetch_clocks_ = 1;
  multiplier_free_ = multiplier_ready_ = time_;
  row_ = std::numeric_limits<std::uint32_t>::max();
  row_used_ = -1;
  timers_.reset();
  refresh_.reset(time_);
  watchdog_.reset(time_);
  for (Sh2Serial& line : lines_) {
    line.reset();
  }
  channels_.fill({});
  dma_operation_ = 0;
  owed_ = transfers_ = 0;
  dma_busy_ = dma_ = false;
  levels_.fill(0);
  interrupt_control_ = 0;
  edges_ = 0;
  nmi_ = irq1_low_ = false;
  level_ = 0;
  edge_ = -1;
  port_out_.fill(0);
  port_direction_.fill(0);
  port_control_ = {0x3302, 0xFF95, 0, 0};
  strobes_ = 0x5FFF;
  bus_control_ = {0, 0xFFFF, 0xFFFF, 0xF800, 0, 0};
  breaks_.fill(0);
  patterns_.fill(0xFF);
  standby_ = 0;
  settle_interrupts(time_);
  find_attention();
  pc_ = raw<4>(0);
  r_[kStack] = raw<4>(4);
}

// ---- memory ----

template <class Link>
template <int kBytes>
std::uint32_t Sh7021<Link>::raw(std::uint32_t address) {
  if constexpr (kBytes == 4) {
    const std::uint32_t upper = raw<2>(address);
    return upper << 16 | raw<2>(address + 2);
  } else {
    const auto from = [address](std::span<const std::uint8_t> memory) {
      const std::size_t place = address & (memory.size() - 1);
      if constexpr (kBytes == 1) {
        return std::uint32_t{memory[place]};
      } else {
        return static_cast<std::uint32_t>(memory[place] << 8 | memory[place + 1]);
      }
    };
    const std::uint32_t area = area_of(address);
    if (area == 15) {
      return from(ram_);
    }
    switch (area & 7) {
    case 0:
      return from(rom_);
    case 1:
      if (area == 1) { // on the bus of 8 bits, both halves of a word are its lower byte
        const std::uint32_t low = link_.sh7021_read((address & 0x0FFFFFFF) | 1, 1);
        return kBytes == 1 ? low : low << 8 | low;
      }
      return link_.sh7021_read(address & 0x0FFFFFFF, kBytes);
    case 5:
      return read_inside<kBytes>(address);
    default:
      return link_.sh7021_read(address & 0x0FFFFFFF, kBytes);
    }
  }
}

template <class Link>
template <int kBytes>
void Sh7021<Link>::put_raw(std::uint32_t address, std::uint32_t value) {
  if constexpr (kBytes == 4) {
    put_raw<2>(address, value >> 16);
    put_raw<2>(address + 2, value & 0xFFFF);
  } else {
    const std::uint32_t area = area_of(address);
    if (area == 15) {
      const std::size_t place = address & (kRamSize - 1);
      if constexpr (kBytes == 1) {
        ram_[place] = static_cast<std::uint8_t>(value);
      } else {
        ram_[place] = static_cast<std::uint8_t>(value >> 8);
        ram_[place + 1] = static_cast<std::uint8_t>(value);
      }
      return;
    }
    switch (area & 7) {
    case 0:
      return;
    case 5:
      write_inside<kBytes>(address, value & (kBytes == 1 ? 0xFFU : 0xFFFFU));
      return;
    default:
      if (area == 1) { // whatever comes lands in the lower byte
        link_.sh7021_write((address & 0x0FFFFFFF) | 1, value & 0xFF, 1);
      } else {
        link_.sh7021_write(address & 0x0FFFFFFF, value & (kBytes == 1 ? 0xFFU : 0xFFFFU), kBytes);
      }
      return;
    }
  }
}

template <class Link>
template <int kBytes>
std::uint32_t Sh7021<Link>::read(std::uint32_t address) {
  if ((address & (kBytes - 1)) != 0) { // the access is made all the same
    fault_ = fault_ || !sequence_;
    address &= ~static_cast<std::uint32_t>(kBytes - 1);
  }
  charge(address, kBytes, false);
  reading_ = true;
  const std::uint32_t value = raw<kBytes>(address);
  reading_ = false;
  return value;
}

template <class Link>
template <int kBytes>
void Sh7021<Link>::write(std::uint32_t address, std::uint32_t value) {
  if ((address & (kBytes - 1)) != 0) {
    fault_ = fault_ || !sequence_;
    address &= ~static_cast<std::uint32_t>(kBytes - 1);
  }
  charge(address, kBytes, true);
  put_raw<kBytes>(address, value);
}

// ---- what accesses take ----

template <class Link>
std::int64_t Sh7021<Link>::refresh_wait(std::int64_t time) const {
  if (refresh_.period() == 0) {
    return 0;
  }
  const std::int64_t into = time - refresh_.last(time);
  return into < kRefreshClocks ? kRefreshClocks - into : 0;
}

// Dynamic memory gives a row three clocks after it has been asked for it, and then a word with each clock until
// another row is wanted, or a refresh comes.
template <class Link>
int Sh7021<Link>::dynamic_clocks(std::uint32_t address, int bytes, bool writes) {
  constexpr std::uint32_t kAll = 0x07FFFFFF;
  constexpr int kNewRow = 2;
  const int words = bytes == 4 ? 2 : 1;
  const int wait = static_cast<int>(refresh_wait(time_));
  const std::int64_t refreshed = refresh_.period() == 0 ? 0 : refresh_.last(time_);
  const std::uint32_t row = (address & kAll) >> (8 + (bus_control_[4] >> 8 & 3));
  const bool keeps = (bus_control_[4] & 0x1000) != 0;
  const bool open = keeps && row == row_ && row_used_ >= refreshed;
  // A write into the open row takes one more. Of an exception's two, only the second one does.
  const bool recovers = writes && open && (!sequence_ || pushed_);
  row_ = row;
  row_used_ = time_ + wait;
  return wait + words + (open ? (recovers ? 1 : 0) : kNewRow);
}

template <class Link>
void Sh7021<Link>::charge(std::uint32_t address, int bytes, bool writes) {
  constexpr int kInside = 3;
  const std::uint32_t area = on_chip_ram(address) ? 15U : area_of(address) & 7U;
  const int words = bytes == 4 ? 2 : 1;
  int clocks = 0;
  switch (area) {
  case 0:
    return;
  case 1:
    clocks = dynamic_clocks(address, bytes, writes);
    loaded_dynamic_ = loaded_dynamic_ || (!writes && !sequence_);
    transfers_ += words;
    break;
  case 5:
    clocks = kInside * words;
    transfers_ += words;
    break;
  case 15:
    ++transfers_;
    if (external_ && !sequence_) { // its clock comes after the next look at the interrupts
      time_ += trailing_;
      trailing_ = 1;
      return;
    }
    clocks = 1;
    break;
  default:
    clocks = link_.sh7021_clocks(address & 0x0FFFFFFF, std::min(bytes, 2), writes) * words;
    if (writes && area != 6) {
      clocks += static_cast<int>(refresh_wait(time_));
    }
    transfers_ += area == 2 ? bytes : words;
    break;
  }
  if (external_) {
    accessed_ = accessed_ || area != 15;
    time_ += clocks;
    return;
  }
  // The program is fetched over the chip's own bus, which this access holds up: step() settles it.
  const bool only_inside = (area == 5 || area == 15) && !writes;
  port_only_inside_ = (port_clocks_ == 0 || port_only_inside_) && only_inside;
  port_clocks_ += clocks;
}

template <class Link>
void Sh7021<Link>::fetch() {
  const std::uint32_t address = pc_ & ~1U;
  fetched_ = static_cast<std::uint16_t>(raw<2>(address));
  if (inside(address)) {
    fetch_clocks_ = 1;
  } else if (dynamic(address)) {
    fetch_clocks_ = dynamic_clocks(address, 2, false);
  } else if ((area_of(address) & 7) == 5) {
    fetch_clocks_ = 3;
  } else {
    fetch_clocks_ = link_.sh7021_clocks(address & 0x0FFFFFFF, 2, false);
  }
}

// ---- the registers inside ----

template <class Link>
template <int kBytes>
std::uint32_t Sh7021<Link>::read_inside(std::uint32_t address) {
  const std::uint32_t offset = address & 0x1FF;
  if constexpr (kBytes == 2) {
    return read_register(offset & 0x1FE);
  } else {
    if (offset >= 0xC0 && offset < 0xD0) {
      return lines_[offset >> 3 & 1].read(offset & 7);
    }
    if (offset >= 0x100 && offset < 0x140) {
      return timers_.read(offset & 0x3F, time_);
    }
    if (offset >= 0x1B8 && offset < 0x1BC) {
      return watchdog_.read(offset & 3, time_);
    }
    const std::uint16_t word = read_register(offset & 0x1FE);
    return (offset & 1) != 0 ? word & 0xFFU : static_cast<std::uint32_t>(word >> 8);
  }
}

template <class Link>
template <int kBytes>
void Sh7021<Link>::write_inside(std::uint32_t address, std::uint32_t value) {
  const std::uint32_t offset = address & 0x1FF;
  if constexpr (kBytes == 2) {
    write_register(offset & 0x1FE, static_cast<std::uint16_t>(value));
  } else {
    const auto byte = static_cast<std::uint8_t>(value);
    if (offset >= 0xC0 && offset < 0xD0) {
      Sh2Serial& line = lines_[offset >> 3 & 1];
      line.write(offset & 7, byte, time_);
      if (dma_ && (offset & 7) == 3) { // DMA doesn't have to say that the byte is there
        constexpr std::uint8_t kFull = 0x7F;
        line.write(4, kFull, time_);
      }
    } else if (offset >= 0x100 && offset < 0x140) {
      timers_.write(offset & 0x3F, byte, time_);
    } else if (offset < 0x1AC || offset >= 0x1BC) { // the refresh and the watchdog only listen to words
      const std::uint32_t old = read_register(offset & 0x1FE);
      write_register(offset & 0x1FE,
                     static_cast<std::uint16_t>((offset & 1) != 0 ? (old & 0xFF00) | byte : (old & 0xFF) | byte << 8));
      return;
    }
    settle_interrupts(time_);
    find_attention();
    wake_dma();
  }
}

template <class Link>
std::uint16_t Sh7021<Link>::read_register(std::uint32_t offset) {
  constexpr std::uint16_t kNmiHigh = 0x8000;
  if (offset >= 0xC0 && offset < 0xD0) {
    const Sh2Serial& line = lines_[offset >> 3 & 1];
    return static_cast<std::uint16_t>(line.read(offset & 7) << 8 | line.read((offset & 7) + 1));
  }
  if (offset >= 0x100 && offset < 0x140) {
    return timers_.read_word(offset & 0x3F, time_);
  }
  if (offset >= 0x140 && offset < 0x180) {
    return read_dma_register(offset & 0x3F);
  }
  if (offset >= 0x184 && offset < 0x18E) {
    return levels_[(offset - 0x184) / 2];
  }
  if (offset == 0x18E) {
    return interrupt_control_ | kNmiHigh;
  }
  if (offset >= 0x190 && offset < 0x19A) {
    return breaks_[(offset - 0x190) / 2];
  }
  if (offset >= 0x1A0 && offset < 0x1AC) {
    return bus_control_[(offset - 0x1A0) / 2];
  }
  if (offset >= 0x1AC && offset < 0x1B4) {
    return refresh_.read(offset - 0x1AC, time_);
  }
  if (offset >= 0x1B8 && offset < 0x1BC) {
    return static_cast<std::uint16_t>(watchdog_.read(offset & 3, time_) << 8 | watchdog_.read((offset & 3) + 1, time_));
  }
  if (offset == 0x1BC) {
    return static_cast<std::uint16_t>((standby_ | 0x1F) << 8);
  }
  if (offset == 0x1C0 || offset == 0x1C2) {
    const std::size_t port = offset >> 1 & 1;
    const unsigned outwards = port_direction_[port];
    return static_cast<std::uint16_t>((port_out_[port] & outwards) |
                                      (link_.sh7021_pins(static_cast<int>(port)) & ~outwards));
  }
  if (offset == 0x1C4 || offset == 0x1C6) {
    return port_direction_[offset >> 1 & 1];
  }
  if (offset >= 0x1C8 && offset < 0x1D0) {
    return port_control_[(offset - 0x1C8) / 2];
  }
  if (offset == 0x1EE) {
    return strobes_;
  }
  if (offset >= 0x1F0 && offset < 0x1F8) {
    return static_cast<std::uint16_t>(patterns_[offset & 7] << 8 | patterns_[(offset & 7) + 1]);
  }
  return 0;
}

template <class Link>
void Sh7021<Link>::write_register(std::uint32_t offset, std::uint16_t value) {
  if (offset >= 0xC0 && offset < 0xD0) {
    lines_[offset >> 3 & 1].write(offset & 7, static_cast<std::uint8_t>(value >> 8), time_);
    lines_[offset >> 3 & 1].write((offset & 7) + 1, static_cast<std::uint8_t>(value), time_);
  } else if (offset >= 0x100 && offset < 0x140) {
    timers_.write_word(offset & 0x3F, value, time_);
  } else if (offset >= 0x140 && offset < 0x180) {
    write_dma_register(offset & 0x3F, value);
  } else if (offset >= 0x184 && offset < 0x18E) {
    levels_[(offset - 0x184) / 2] = value;
  } else if (offset == 0x18E) {
    constexpr std::uint16_t kKept = 0x01FF;
    constexpr std::uint16_t kFirstByEdge = 0x40;
    const std::uint16_t old = std::exchange(interrupt_control_, static_cast<std::uint16_t>(value & kKept));
    if (((old ^ value) & kFirstByEdge) != 0) {
      settle_pin13(false, time_);
    }
  } else if (offset >= 0x190 && offset < 0x19A) {
    breaks_[(offset - 0x190) / 2] = value;
  } else if (offset >= 0x1A0 && offset < 0x1AC) {
    constexpr std::array<std::uint16_t, 6> kKept = {0xF800, 0xFF02, 0xFFFF, 0xF800, 0xFF00, 0xF800};
    constexpr std::array<std::uint16_t, 6> kOnes = {0, 0x00FD, 0, 0, 0, 0};
    const std::size_t index = (offset - 0x1A0) / 2;
    bus_control_[index] = static_cast<std::uint16_t>((value & kKept[index]) | kOnes[index]);
  } else if (offset >= 0x1AC && offset < 0x1B4) {
    refresh_.write(offset - 0x1AC, value, time_);
  } else if (offset >= 0x1B8 && offset < 0x1BC) {
    watchdog_.write(offset & 2, value, time_);
  } else if (offset == 0x1BC) {
    standby_ = static_cast<std::uint8_t>(value >> 8 & 0xE0);
  } else if (offset == 0x1C0 || offset == 0x1C2) {
    port_out_[offset >> 1 & 1] = value;
  } else if (offset == 0x1C4 || offset == 0x1C6) {
    port_direction_[offset >> 1 & 1] = value;
  } else if (offset >= 0x1C8 && offset < 0x1D0) {
    port_control_[(offset - 0x1C8) / 2] = value;
    settle_pin13(true, time_);
  } else if (offset == 0x1EE) {
    strobes_ = value;
  } else if (offset >= 0x1F0 && offset < 0x1F8) {
    patterns_[offset & 7] = static_cast<std::uint8_t>(value >> 8);
    patterns_[(offset & 7) + 1] = static_cast<std::uint8_t>(value);
  }
  settle_interrupts(time_);
  find_attention();
  wake_dma();
}

template <class Link>
std::uint16_t Sh7021<Link>::read_dma_register(std::uint32_t offset) {
  if (offset == 0x08) {
    return dma_operation_;
  }
  Channel& channel = channels_[offset >> 4];
  switch (offset & 15) {
  case 0x0:
    return static_cast<std::uint16_t>(channel.source >> 16);
  case 0x2:
    return static_cast<std::uint16_t>(channel.source);
  case 0x4:
    return static_cast<std::uint16_t>(channel.target >> 16);
  case 0x6:
    return static_cast<std::uint16_t>(channel.target);
  case 0xA:
    return static_cast<std::uint16_t>(channel.count);
  case 0xE:
    channel.end_seen = channel.end_seen || (channel.control & 2) != 0;
    return channel.control;
  default:
    return 0;
  }
}

template <class Link>
void Sh7021<Link>::write_dma_register(std::uint32_t offset, std::uint16_t value) {
  constexpr std::uint32_t kUpper = 0xFFFF0000;
  constexpr std::uint32_t kMost = 0x10000;
  constexpr std::uint16_t kPins = 0xE0; // the last two channels don't have these
  if (offset == 0x08) {                 // two flags can only be cleared
    dma_operation_ = static_cast<std::uint16_t>((value & 0x0301) | (dma_operation_ & value & 6));
    return;
  }
  Channel& channel = channels_[offset >> 4];
  switch (offset & 15) {
  case 0x0:
    channel.source = (channel.source & ~kUpper) | std::uint32_t{value} << 16;
    break;
  case 0x2:
    channel.source = (channel.source & kUpper) | value;
    break;
  case 0x4:
    channel.target = (channel.target & ~kUpper) | std::uint32_t{value} << 16;
    break;
  case 0x6:
    channel.target = (channel.target & kUpper) | value;
    break;
  case 0xA:
    channel.count = value == 0 ? kMost : value;
    break;
  case 0xE: {
    const bool ended = (channel.control & 2) != 0 && !(channel.end_seen && (value & 2) == 0);
    channel.end_seen = channel.end_seen && ended;
    channel.control = static_cast<std::uint16_t>((value & ~2U & ~(offset >= 0x20 ? kPins : 0U)) | (ended ? 2U : 0U));
    break;
  }
  default:
    break;
  }
}

// ---- DMA ----

template <class Link>
bool Sh7021<Link>::asked(const Channel& channel) const {
  const unsigned mode = channel.mode();
  switch (mode) {
  case 0:
    if (channel.by_edge()) {
      return channel.edges > 0;
    }
    [[fallthrough]];
  case 2:
  case 3:
    return pin13_low_ && pin_function(13) == 3;
  case 4:
  case 6:
    return (lines_[mode >> 1 & 1].read(4) & 0x40) != 0;
  case 5:
  case 7: {
    const Sh2Serial& line = lines_[mode >> 1 & 1];
    return (line.read(4) & 0x80) != 0 && (line.read(2) & 0x20) != 0;
  }
  case 8:
  case 9:
  case 10:
  case 11:
    return timers_.first_match(mode - 8);
  case 12:
    return true;
  default:
    return false;
  }
}

template <class Link>
void Sh7021<Link>::wake_dma() {
  constexpr int kStart = 5;
  for (Channel& channel : channels_) {
    if (!channel.runs && can_move(channel)) {
      channel.runs = true;
      channel.started = false;
      channel.begins = time_ + kStart;
      dma_busy_ = true;
    }
  }
}

template <class Link>
void Sh7021<Link>::set_pin13(bool low, std::int64_t time) {
  const bool fell = low && !pin13_low_;
  pin13_low_ = low;
  settle_pin13(true, time);
  settle_interrupts(time);
  if (pin_function(13) == 3) {
    if (fell && (dma_operation_ & 1) != 0) {
      for (Channel& channel : channels_) {
        if (channel.wanted() && channel.by_edge()) {
          ++channel.edges;
        }
      }
    }
    wake_dma();
  }
}

// What DMA does on a bus. It takes the buses' time, and every refresh that falls due meanwhile comes after it.
template <class Link>
int Sh7021<Link>::dma_clocks(std::uint32_t address, int bytes, bool writes, std::int64_t at) {
  const std::uint32_t area = on_chip_ram(address) ? 15U : area_of(address) & 7U;
  switch (area) {
  case 0:
  case 15:
    return 1;
  case 1: {
    constexpr int kNewRow = 3;
    constexpr std::uint32_t kAll = 0x07FFFFFF;
    const auto wait = static_cast<int>(refresh_wait(at));
    const std::int64_t refreshed = refresh_.period() == 0 ? 0 : refresh_.last(at);
    const std::uint32_t row = (address & kAll) >> (8 + (bus_control_[4] >> 8 & 3));
    const bool open = (bus_control_[4] & 0x1000) != 0 && row == row_ && row_used_ >= refreshed;
    row_ = row;
    row_used_ = at + wait;
    return wait + (open ? (writes ? 2 : 1) : kNewRow);
  }
  case 5:
    return 3;
  default:
    return link_.sh7021_clocks(address & 0x0FFFFFFF, bytes, writes) +
           (writes && area != 6 ? static_cast<int>(refresh_wait(at)) : 0);
  }
}

template <class Link>
int Sh7021<Link>::dma_access(std::uint32_t address, int bytes, bool writes, std::int64_t at) {
  const int clocks = dma_clocks(address, bytes, writes, at);
  const bool outside = !inside(address) && (area_of(address) & 7) != 5;
  const std::int64_t period = refresh_.period();
  return clocks + (outside && period != 0 && refresh_.last(at) + period < at + clocks ? kRefreshClocks : 0);
}

template <class Link>
int Sh7021<Link>::transfer(Channel& channel) {
  const bool words = (channel.control & 8) != 0;
  const std::uint32_t bytes = words ? 2 : 1;
  const auto move_on = [bytes](std::uint32_t& address, unsigned how) {
    address += how == 1 ? bytes : how == 2 ? 0U - bytes : 0U;
  };
  dma_ = true;
  if (words) {
    put_raw<2>(channel.target & ~1U, raw<2>(channel.source & ~1U));
  } else {
    put_raw<1>(channel.target, raw<1>(channel.source));
  }
  int clocks = dma_access(channel.source, static_cast<int>(bytes), false, time_);
  clocks += dma_access(channel.target, static_cast<int>(bytes), true, time_ + clocks);
  dma_ = false;
  move_on(channel.source, channel.control >> 12 & 3U);
  move_on(channel.target, channel.control >> 14 & 3U);
  --channel.count;
  if (channel.edges > 0) {
    --channel.edges;
  }
  if (const unsigned mode = channel.mode(); mode >= 8 && mode < 12) {
    timers_.answer_first_match(mode - 8);
  }
  if (channel.count == 0) {
    channel.control |= 2;
  }
  return clocks;
}

// A burst keeps the buses until it has ended. Otherwise a unit goes between two of the program's accesses.
template <class Link>
bool Sh7021<Link>::run_dma() {
  Channel* found = nullptr;
  for (Channel& channel : channels_) {
    if (channel.runs) {
      if (can_move(channel)) {
        found = &channel;
        break;
      }
      channel.runs = false;
    }
  }
  if (found == nullptr) {
    dma_busy_ = false;
    owed_ = 0;
    return false;
  }
  if (time_ < found->begins) {
    return false;
  }
  if (!found->started) {
    found->started = true;
    owed_ = 1;
  }
  bool moved = false;
  while (time_ < attention_ && can_move(*found) && (found->burst() || asleep_ || owed_ > 0)) {
    time_ += transfer(*found);
    --owed_;
    moved = true;
  }
  if (moved) {
    settle_interrupts(time_);
    find_attention();
  }
  found->runs = can_move(*found);
  return moved;
}

// ---- interrupts ----

// Only a fall while the pin is an interrupt's counts as an edge, not a change of what the pin is.
template <class Link>
void Sh7021<Link>::settle_pin13(bool may_be_edge, std::int64_t time) {
  constexpr std::uint16_t kByEdge = 0x40;
  const bool low = pin_function(13) == 1 && pin13_low_;
  if ((interrupt_control_ & kByEdge) != 0 && may_be_edge && low && !irq1_low_) {
    edges_ |= 2;
  }
  irq1_low_ = low;
  settle_interrupts(time);
}

template <class Link>
void Sh7021<Link>::settle_interrupts(std::int64_t time) {
  constexpr std::uint16_t kSecondByEdge = 0x40;
  constexpr int kPins = 8;
  enum : std::uint8_t { kNmi = 11, kIrqs = 64, kDma = 72, kTimers = 80, kLines = 100, kWatchdog = 112, kRefresh = 113 };
  int level = nmi_ ? kMaskable + 1 : 0;
  int vector = 0;
  int edge = nmi_ ? kPins : -1;
  if (nmi_) {
    vector = kNmi;
  }
  const auto ask = [&](bool wanted, unsigned place, int from, int pin = -1) {
    const int wants = levels_[place / 4] >> ((3 - place % 4) * 4) & 15;
    if (wanted && wants > level) {
      level = wants;
      vector = from;
      edge = pin;
    }
  };
  const bool second = irq1_low_ && (interrupt_control_ & kSecondByEdge) == 0;
  for (int pin = 0; pin < kPins; ++pin) {
    const bool fell = (edges_ >> pin & 1) != 0;
    ask(fell || (pin == 1 && second), static_cast<unsigned>(pin), kIrqs + pin, fell ? pin : -1);
  }
  for (unsigned index = 0; index < channels_.size(); ++index) {
    ask(channels_[index].interrupt(), 8 + index / 2, kDma + static_cast<int>(index) * 2);
  }
  for (unsigned index = 0; index < Sh7021Timers::kTimers; ++index) {
    const int which = timers_.request(index);
    ask(which >= 0 && !(which == 0 && index < 4 && dma_answers(8 + index)), 10 + index,
        kTimers + static_cast<int>(index) * 4 + std::max(which, 0));
  }
  for (unsigned index = 0; index < lines_.size(); ++index) {
    const int first = kLines + static_cast<int>(index) * 4;
    ask(lines_[index].error_interrupt(), 15 + index, first);
    ask(lines_[index].receive_interrupt() && !dma_answers(4 + index * 2), 15 + index, first + 1);
    ask(lines_[index].send_interrupt() && !dma_answers(5 + index * 2), 15 + index, first + 2);
    ask(lines_[index].end_interrupt(), 15 + index, first + 3);
  }
  constexpr unsigned kLast = 18;
  ask(watchdog_.interrupt(), kLast, kWatchdog);
  ask(refresh_.interrupt(), kLast, kRefresh);
  if (level != level_ || vector != vector_) {
    asked_at_ = time;
  }
  level_ = level;
  vector_ = static_cast<std::uint8_t>(vector);
  edge_ = edge;
}

template <class Link>
void Sh7021<Link>::attend() {
  const std::int64_t at = attention_;
  if (alarm_ <= at) {
    alarm_ = kSh2Never;
    link_.sh7021_alarm(at);
  }
  timers_.run_to(at);
  watchdog_.run_to(at);
  refresh_.run_to(at);
  for (std::size_t line = 0; line < lines_.size(); ++line) {
    std::uint8_t value = 0;
    if (lines_[line].take_sent(at, value)) {
      link_.sh7021_sent(static_cast<int>(line), value, at);
    }
  }
  settle_interrupts(at);
  find_attention();
  wake_dma();
}

template <class Link>
void Sh7021<Link>::take_interrupt() {
  const std::uint32_t next = pc_;
  // The fetch that is on its way is wasted.
  const bool resumed = returned_;
  int wasted = 0;
  trailing_ = 0;
  if (inside(next)) {
    wasted = (next & 2) != 0 ? 0 : 1;
  } else {
    fetch();
    wasted = fetch_clocks_ - (resumed ? 0 : 1);
  }
  external_ = true;
  const int level = level_;
  const int edge = edge_;
  raise(vector_, op_at_);
  time_ += wasted;
  mask_ = static_cast<std::uint8_t>(std::min(level, kMaskable));
  if (edge >= 0) {
    nmi_ = nmi_ && level <= kMaskable;
    edges_ &= static_cast<std::uint8_t>(~(1U << edge));
  }
  settle_interrupts(time_);
}

template <class Link>
void Sh7021<Link>::raise(std::uint8_t vector, std::uint32_t back) {
  constexpr int kClocks = 5; // beside what it writes and reads
  sequence_ = true;
  pushed_ = false;
  r_[kStack] -= 4;
  write<4>(r_[kStack], this->sr());
  pushed_ = true;
  r_[kStack] -= 4;
  write<4>(r_[kStack], back);
  target_ = pc_ = read<4>(vbr_ + vector * 4U);
  sequence_ = false;
  time_ += kClocks;
  jump_ = Jump::Now;
  ready_ = slot_ = accessed_ = false;
  late_ = kNone;
}

// ---- the program ----

// SLEEP: until an interrupt is taken. False if that isn't yet.
template <class Link>
bool Sh7021<Link>::rest() {
  constexpr int kLatency = 7;
  constexpr int kWake = 2;
  constexpr int kNap = 4;
  if (level_ <= mask_) {
    std::int64_t until = attention_ == kSh2Never ? time_ + kNap : attention_;
    if (dma_busy_) {
      for (const Channel& channel : channels_) {
        if (channel.runs) {
          until = std::min(until, std::max(channel.begins, time_ + 1));
        }
      }
    }
    time_ = until;
    return false;
  }
  if (const std::int64_t taken = asked_at_ + kLatency; taken > time_) {
    time_ = std::min(taken, attention_);
    return false;
  }
  asleep_ = false;
  time_ += kWake;
  return true;
}

template <class Link>
void Sh7021<Link>::step() {
  constexpr int kLatency = 7; // from an interrupt's coming until the program can be stopped
  catch_up();
  if (dma_busy_ && run_dma()) {
    return;
  }
  if (asleep_ && !rest()) {
    return;
  }
  time_ += fetch_clocks_ - 1;
  catch_up();
  if (ready_ && (op_at_ & 1) != 0) {
    external_ = true;
    raise(kAddressError, op_at_);
  }
  if (level_ > mask_ && ready_ && !slot_ && !shielded_ && time_ - asked_at_ >= kLatency) {
    take_interrupt();
  }
  time_ += std::exchange(trailing_, 0);

  // The next fetch begins with this instruction.
  const std::uint32_t at = op_at_;
  const std::uint32_t next = pc_;
  const std::uint16_t op = op_;
  const bool runs = ready_;
  fetch();
  jump_ = Jump::None;
  here_ = next + 2;
  shielded_ = false;
  if (runs) {
    external_ = !inside(at);
    accessed_before_ = std::exchange(accessed_, false);
    loaded_dynamic_before_ = std::exchange(loaded_dynamic_, false);
    returned_ = returned_ && slot_;
    this->execute(op);
    if (!external_ && port_clocks_ != 0) {
      // The chip's own bus fetches two instructions at a time, during the second one of the last two.
      const int meets = (at & 2) != 0 ? 1 : 0;
      port_waited_ = meets != 0 && port_only_inside_;
      time_ += std::exchange(port_clocks_, 0) + meets - 1;
    }
    port_only_inside_ = false;
    if (std::exchange(bad_slot_, false)) {
      external_ = true;
      raise(kIllegalSlot, jump_at_);
    } else if (std::exchange(fault_, false)) {
      external_ = true;
      raise(kAddressError, here_);
    }
  }
  if (jump_ == Jump::Now) {
    pc_ = target_;
    ready_ = slot_ = false;
  } else {
    op_ = fetched_;
    op_at_ = next;
    ready_ = true;
    slot_ = jump_ == Jump::Late;
    pc_ = slot_ ? target_ : next + 2;
    jump_at_ = at;
  }
  ++time_;
  if (dma_busy_) {
    const auto running =
        std::ranges::find_if(channels_, [](const Channel& each) { return each.runs && each.started && !each.burst(); });
    if (running != channels_.end()) {
      owed_ += 1 + transfers_;
    }
  }
  transfers_ = 0;
}

// Whether an instruction has to do with the register that the one before it loads.
template <class Link>
constexpr bool Sh7021<Link>::touches(std::uint32_t op, std::uint32_t need, std::size_t index) {
  const std::uint32_t group = op >> 12;
  const std::uint32_t low = op & 0xFF;
  const std::uint32_t last = op & 15;
  const bool sets_n = group == 0x5 || group == 0x6 || group == 0x9 || group == 0xD || group == 0xE ||
                      (group == 0x0 && (last == 0x2 || last == 0xA || last >= 0xC || low == 0x29));
  const bool sets_0 = (group == 0xC && (op >> 8 & 15) != 3) || (group == 0x8 && (op >> 9 & 7) == 2);
  return ((sets_n || (need & Need::kReadsN) != 0) && (op >> 8 & 15) == index) ||
         ((need & Need::kReadsM) != 0 && (op >> 4 & 15) == index) ||
         ((sets_0 || (need & Need::kReads0) != 0) && index == 0);
}

template <class Link>
void Sh7021<Link>::prepare(std::uint32_t op, std::uint32_t need) {
  // From outside, the clock goes to a fetch that would have come anyway.
  if (!external_ && late_ != kNone && !port_waited_ && touches(op, need, late_)) {
    ++time_;
  }
  port_waited_ = false;
  late_ = kNone;
  if ((need & Need::kResult) != 0) {
    time_ = std::max(time_, multiplier_ready_);
  }
}

// The multiplier begins with a product each three clocks. Its result comes after four.
template <class Link>
void Sh7021<Link>::multiplied(int /*clocks*/) {
  constexpr int kNext = 3;
  constexpr int kResult = 4;
  time_ = std::max(time_, multiplier_free_);
  multiplier_free_ = time_ + kNext;
  multiplier_ready_ = time_ + kResult;
}

template <class Link>
void Sh7021<Link>::spend(ShCost cost) {
  switch (cost) {
  case ShCost::StoreControl: // from outside, it goes on during the wait for the next fetch
    time_ += external_ ? 0 : 1;
    break;
  case ShCost::LoadControl:
  case ShCost::Locked:
    time_ += 2;
    break;
  case ShCost::Trap: // beside what every exception takes
    ++time_;
    break;
  case ShCost::Return:
    // One of the two that it reads goes together with the jump's own clock, but from dynamic memory they take one more
    // unless the last instruction has read there too.
    time_ += (dynamic(r_[kStack] - 8) && !loaded_dynamic_before_ ? 1 : 0) - (external_ ? 1 : 0);
    accessed_before_ = false;
    returned_ = true;
    break;
  default:
    break;
  }
}

// Without an instruction in between: the one that has been fetched for nothing costs its time.
template <class Link>
void Sh7021<Link>::jump_now(std::uint32_t target) {
  time_ += external_ ? fetch_clocks_ : 1;
  ++transfers_;
  target_ = target;
  jump_ = Jump::Now;
}

template <class Link>
void Sh7021<Link>::jump_late(std::uint32_t target) {
  // It leaves the buses alone for a clock, which an access just before it has used already.
  time_ += external_ && accessed_before_ ? 0 : 1;
  target_ = target;
  jump_ = Jump::Late;
}

// ---- the state ----

template <class Link>
void Sh7021<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("sh7021", 1, [&] {
    this->sync_program(archive);
    archive.sync("slot", slot_);
    archive.sync_array("ram", std::span(ram_));
    archive.sync("time", time_);
    archive.sync("alarm", alarm_);
    archive.sync("op", op_);
    archive.sync("op_at", op_at_);
    archive.sync("ready", ready_);
    archive.sync("fetch_clocks", fetch_clocks_);
    archive.sync("jump_at", jump_at_);
    archive.sync("accessed", accessed_);
    archive.sync("loaded_dynamic", loaded_dynamic_);
    archive.sync("returned", returned_);
    archive.sync("port_waited", port_waited_);
    archive.sync("trailing", trailing_);
    archive.sync("multiplier_free", multiplier_free_);
    archive.sync("multiplier_ready", multiplier_ready_);
    archive.sync("row", row_);
    archive.sync("row_used", row_used_);
    timers_.sync_state(archive);
    refresh_.sync_state(archive);
    watchdog_.sync_state(archive);
    for (Sh2Serial& line : lines_) {
      line.sync_state(archive);
    }
    for (Channel& channel : channels_) {
      archive.section("channel", 1, [&] {
        archive.sync("source", channel.source);
        archive.sync("target", channel.target);
        archive.sync("count", channel.count);
        archive.sync("control", channel.control);
        archive.sync("end_seen", channel.end_seen);
        archive.sync("runs", channel.runs);
        archive.sync("started", channel.started);
        archive.sync("begins", channel.begins);
        archive.sync("edges", channel.edges);
      });
    }
    archive.sync("dma_operation", dma_operation_);
    archive.sync("owed", owed_);
    archive.sync("dma_busy", dma_busy_);
    archive.sync_array("levels", std::span(levels_));
    archive.sync("interrupt_control", interrupt_control_);
    archive.sync("edges", edges_);
    archive.sync("nmi", nmi_);
    archive.sync("pin13_low", pin13_low_);
    archive.sync("irq1_low", irq1_low_);
    archive.sync("level", level_);
    archive.sync("vector", vector_);
    archive.sync("edge", edge_);
    archive.sync("asked_at", asked_at_);
    archive.sync_array("port_out", std::span(port_out_));
    archive.sync_array("port_direction", std::span(port_direction_));
    archive.sync_array("port_control", std::span(port_control_));
    archive.sync("strobes", strobes_);
    archive.sync_array("bus_control", std::span(bus_control_));
    archive.sync_array("breaks", std::span(breaks_));
    archive.sync_array("patterns", std::span(patterns_));
    archive.sync("standby", standby_);
    if (archive.is_reading()) {
      find_attention();
    }
  });
}

} // namespace vitrine::devices
