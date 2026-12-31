// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/scu/scu.cpp, include/ymir/hw/scu/*
// The clocks of the transfers: Mednafen, beetle-saturn-libretro @ 863e8760cc mednafen/ss/scu.inc
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include <bit>
#include <span>

namespace vitrine::devices {

template <class Link>
void SaturnScu<Link>::reset(bool hard) {
  mask_ = kAllMasked;
  unacknowledged_ = 0;
  offered_ = false;
  larger_ = false;
  dsp_.reset();
  if (hard) {
    channels_.fill({});
    active_ = -1;
    status_ = 0;
    lines_ = compare_ = reload_ = timer_mode_ = 0;
    timer1_due_ = kNever;
  }
}

// ---- interrupts ----

// The most urgent of those that are let through goes to the processor, one at a time.
template <class Link>
void SaturnScu<Link>::offer_interrupt() {
  if (offered_) {
    return;
  }
  constexpr std::array<std::uint8_t, 14> kInside{15, 14, 13, 12, 11, 10, 9, 8, 8, 6, 6, 5, 3, 2};
  constexpr std::array<std::uint8_t, 16> kOutside{7, 7, 7, 7, 4, 4, 4, 4, 1, 1, 1, 1, 1, 1, 1, 1};
  const std::uint32_t inside = status_ & ~mask_ & 0x3FFF;
  const std::uint32_t outside = (mask_ & kOutsideMasked) == 0 ? status_ >> 16 : 0;
  const auto first = static_cast<std::size_t>(std::countr_zero(inside));
  const auto other = static_cast<std::size_t>(std::countr_zero(outside));
  const int inside_level = inside != 0 ? kInside[first] : 0;
  const int outside_level = outside != 0 ? kOutside[other] : 0;
  if (inside_level == 0 && outside_level == 0) {
    return;
  }
  if (inside_level >= outside_level) {
    status_ &= ~(1U << first);
    offered_ = true;
    link_.scu_interrupt(inside_level, static_cast<std::uint8_t>(0x40 + first));
  } else if ((unacknowledged_ >> other & 1) == 0) {
    status_ &= ~(1U << (16 + other));
    unacknowledged_ = static_cast<std::uint16_t>(unacknowledged_ | 1U << other);
    offered_ = true;
    link_.scu_interrupt(outside_level, static_cast<std::uint8_t>(0x50 + other));
  }
}

template <class Link>
void SaturnScu<Link>::acknowledge() {
  if (offered_) {
    offered_ = false;
    mask_ = kAllMasked;
  }
  link_.scu_interrupt(0, 0);
}

template <class Link>
void SaturnScu<Link>::raise(Source source, std::int64_t now) {
  const std::uint32_t bit = 1U << source;
  if ((status_ & bit) != 0 || (source >= kDisc && (unacknowledged_ >> (source - kDisc) & 1) != 0)) {
    return;
  }
  status_ |= bit;
  offer_interrupt();
  switch (source) {
  case kVblankIn:
  case kVblankOut:
  case kHblankIn:
  case kTimer0:
  case kTimer1:
    trigger(source, now);
    break;
  case kSound:
    trigger(5, now);
    break;
  case kSpritesEnd:
    trigger(6, now);
    break;
  default:
    break;
  }
}

template <class Link>
void SaturnScu<Link>::hblank(std::int64_t now) {
  drop(kHblankIn); // a line that nobody has looked at doesn't keep the next from starting a transfer
  raise(kHblankIn, now);
  if ((timer_mode_ & 1) != 0) {
    lines_ = (lines_ + 1) & 0x1FF;
    check_timer0(now);
    if (timer1_due_ == kNever) {
      constexpr int kClocksPerDot = 4;
      timer1_due_ = now + std::int64_t{reload_ == 0 ? 0x200 : reload_} * kClocksPerDot + 1;
    }
  }
}

template <class Link>
void SaturnScu<Link>::vblank(bool begins, std::int64_t now) {
  const Source source = begins ? kVblankIn : kVblankOut;
  if (!begins) {
    lines_ = 0;
    check_timer0(now);
  }
  drop(source);
  raise(source, now);
}

// ---- transfers ----

// What the bus takes for one access of a transfer, with its share of a burst.
template <class Link>
int SaturnScu<Link>::access_clocks(std::uint32_t address, int bytes) {
  address &= kReach;
  const int halves = bytes > 2 ? 2 : 1;
  if (address >= 0x6000000) { // the work memory never holds anything up
    return 0;
  }
  if (address < 0x5A00000) {
    return 8 * halves;
  }
  return (address < 0x5C00000 ? 13 : 1) * halves; // the sound's memory, or the pictures'
}

template <class Link>
void SaturnScu<Link>::trigger(int factor, std::int64_t now) {
  bool any = false;
  for (Channel& channel : channels_) {
    if (channel.enabled && static_cast<int>(channel.mode & 7) == factor) {
      channel.wanted = true;
      any = true;
    }
  }
  if (any && active_ < 0) {
    start_next(now);
  }
}

template <class Link>
struct SaturnScu<Link>::Reader {
  SaturnScu& scu;
  std::uint32_t address; // of the long word in the buffer
  std::uint32_t step;
  std::uint32_t at; // the next byte's place in it
  std::uint32_t buffer = 0;

  Reader(SaturnScu& scu_, std::uint32_t from, std::uint32_t step_)
      : scu(scu_), address(from & ~3U), step(step_), at(from & 3) {
    fill();
  }
  void fill() {
    scu.read_clocks_ += access_clocks(address, 4);
    buffer = scu.link_.scu_read(address & kReach, 4);
  }
  std::uint32_t take(int bytes) {
    std::uint32_t value = 0;
    for (; bytes > 0; --bytes) {
      if (at == 4) {
        at = 0;
        address = (address + step) & kReach;
        fill();
      }
      value = value << 8 | (buffer >> (24 - at * 8) & 0xFF);
      ++at;
    }
    return value;
  }
  [[nodiscard]] std::uint32_t place() const { return address + at; }
};

// To the work memory or the cartridge's bus: whole long words, with bytes and words up to the first and after the last.
template <class Link>
void SaturnScu<Link>::move_to_wide(const Channel& channel, Stretch& stretch) {
  Reader reader(*this, stretch.source, channel.source_step());
  std::uint32_t address = stretch.target & ~3U;
  std::uint32_t at = stretch.target & 3;
  std::uint32_t left = stretch.count;
  while (left > 0) {
    if (at >= 4) {
      at -= 4;
      address = (address + channel.target_step()) & kReach;
    }
    const int bytes = (at & 1) != 0 || left < 2 ? 1 : (at & 2) != 0 || left < 4 ? 2 : 4;
    put(address + at, reader.take(bytes), bytes);
    at += static_cast<std::uint32_t>(bytes);
    left -= static_cast<std::uint32_t>(bytes);
  }
  stretch.source = reader.place() & kReach;
  stretch.target = (address + at) & kReach;
}

// To the video and sound chips, which take words. The SCU still counts in long words, and what it does with an address
// that isn't one, or a step other than 2, is odd: it is as it was measured on the console, by Ymir's authors.
template <class Link>
void SaturnScu<Link>::move_to_narrow(const Channel& channel, Stretch& stretch) {
  Reader reader(*this, stretch.source, channel.source_step());
  const std::uint32_t step = channel.target_step();
  const std::uint32_t begun_at = stretch.target & 3;
  std::uint32_t address = stretch.target & ~1U;
  std::uint32_t at = begun_at;
  std::uint32_t left = stretch.count;
  const auto go_on = [&] {
    if (at >= 4) {
      at -= 4;
      address = (address + step) & kReach;
    }
  };
  if (left >= 1 && (at & 1) != 0) {
    put(address | at, reader.take(1), 1);
    ++at;
    --left;
    if (stretch.count > 1 && step >= 4 && at >= 4) {
      address = (address + step) & kReach;
    }
  }
  if (left >= 2 && (at & 2) != 0) {
    go_on();
    std::uint32_t to = (address | at) & ~1U;
    if (step >= 4 && begun_at == 1 && at >= 2) {
      to += step;
    }
    put(to, reader.take(2), 2);
    at += 2;
    left -= 2;
    if (stretch.count > 3 && begun_at == 1 && at >= 4) {
      address = (address + step) & kReach;
    }
  }
  while (left >= 4) {
    go_on();
    const std::uint32_t second = (address + step) & kReach;
    put((address | at) & ~1U, reader.take(2), 2);
    put((second | at) & ~1U, reader.take(2), 2);
    left -= 4;
    at += 4;
    if (left != 0) { // the last pair doesn't count on
      address = second;
    }
  }
  if ((left & 2) != 0) {
    go_on();
    put((address | at) & ~1U, reader.take(2), 2);
    at += 2;
    left -= 2;
  }
  if (left != 0) {
    go_on();
    std::uint32_t to = address | at;
    if (stretch.count > 1 && step >= 4 && (at & 2) != 0) {
      to += step;
    }
    put(to, reader.take(1), 1);
    ++at;
  }
  stretch.source = reader.place() & kReach;
  stretch.target = ((address & ~3U) + at) & kReach;
}

// False for one that the SCU can't do.
template <class Link>
bool SaturnScu<Link>::move(const Channel& channel, Stretch& stretch) {
  const ScuBus from = scu_bus(stretch.source);
  const ScuBus to = scu_bus(stretch.target);
  if (from == to || from == ScuBus::None || to == ScuBus::None) {
    return false;
  }
  register_writes_ = 0;
  if (to == ScuBus::B) {
    move_to_narrow(channel, stretch);
  } else {
    move_to_wide(channel, stretch);
  }
  return true;
}

// The data move at once, and the buses are busy for as long as it takes. The end's interrupt comes after that. The next
// long word is read while the last is written, so the slower side sets the pace: Panzer Dragoon's films copy a row of
// 1184 bytes to the VDP2 in every line, and are cut to a strip if that takes longer than the line.
template <class Link>
void SaturnScu<Link>::start_next(std::int64_t now) {
  for (int level = 2; level >= 0; --level) {
    Channel& channel = channels_[static_cast<std::size_t>(level)];
    if (!channel.enabled || !channel.wanted) {
      continue;
    }
    channel.wanted = false;
    active_ = static_cast<std::int8_t>(level);
    read_clocks_ = write_clocks_ = 0;
    const auto whole = [level](std::uint32_t count) { return count != 0 ? count : level == 0 ? 0x100000U : 0x1000U; };
    if (channel.indirect()) {
      std::uint32_t table = channel.target;
      const auto next_word = [&] {
        read_clocks_ += access_clocks(table, 4);
        const std::uint32_t value = link_.scu_read(table & kReach & ~3U, 4);
        table += channel.source_step();
        return value;
      };
      constexpr int kMostStretches = 0x4000; // for a table without an end
      for (int index = 0; index < kMostStretches; ++index) {
        Stretch stretch;
        stretch.count = ((next_word() - 1) & 0xFFFFF) + 1;
        stretch.target = next_word() & kReach;
        const std::uint32_t source = next_word();
        stretch.source = source & kReach;
        illegal_ = !move(channel, stretch);
        if ((source & 0x80000000) != 0) {
          if ((channel.mode & 0x10000) != 0 && !illegal_) {
            channel.source = stretch.source;
          }
          break;
        }
      }
      if ((channel.mode & 0x100) != 0) {
        channel.target = table & kReach;
      }
    } else {
      Stretch stretch{channel.source, channel.target, whole(channel.count)};
      illegal_ = !move(channel, stretch);
      if (!illegal_ && (channel.mode & 0x10000) != 0) {
        channel.source = stretch.source;
      }
      if (!illegal_ && (channel.mode & 0x100) != 0) {
        channel.target = stretch.target;
      }
    }
    constexpr int kSetUp = 8;
    busy_until_ = now + kSetUp + std::max(read_clocks_, write_clocks_);
    return;
  }
}

template <class Link>
void SaturnScu<Link>::run_to(std::int64_t now) {
  while (active_ >= 0 && busy_until_ <= now) {
    const std::int64_t ended = busy_until_;
    const auto source = illegal_ ? kIllegal : static_cast<Source>(kLevel0End - active_);
    active_ = -1;
    start_next(ended);
    raise(source, ended);
  }
  if (timer1_due_ <= now) {
    const std::int64_t due = timer1_due_;
    timer1_due_ = kNever;
    if ((timer_mode_ & 0x100) == 0 || ((timer_mode_ & 1) != 0 && lines_ == compare_)) {
      raise(kTimer1, due);
    }
  }
  if (!dsp_.running()) {
    dsp_time_ = now;
    return;
  }
  constexpr int kClocks = 2;
  if (const std::int64_t steps = (now - dsp_time_) / kClocks; steps > 0) {
    dsp_time_ += steps * kClocks;
    if (dsp_.run(static_cast<int>(steps), link_)) {
      raise(kDspEnd, now);
    }
  }
}

// ---- registers ----

template <class Link>
std::uint32_t SaturnScu<Link>::read(std::uint32_t offset, std::int64_t now) {
  run_to(now);
  if (offset < 0x60) {
    const Channel& channel = channels_[static_cast<std::size_t>(offset >> 5)];
    switch (offset & 0x1C) {
    case 0x00:
      return channel.source;
    case 0x04:
      return channel.target;
    case 0x08:
      return channel.count;
    default:
      return 0;
    }
  }
  switch (offset & ~3U) {
  case 0x7C: {
    const std::uint32_t moving = active_ < 0 ? 0 : 0x10U << (active_ * 4);
    std::uint32_t waiting = 0;
    for (std::size_t level = 0; level < channels_.size(); ++level) {
      waiting |= channels_[level].wanted ? 0x20U << (level * 4) : 0;
    }
    return moving | waiting;
  }
  case 0x80:
    return dsp_.read_control();
  case 0x8C:
    return dsp_.read_data();
  case 0xA0:
    return mask_;
  case 0xA4:
    return status_;
  case 0xC4:
    return larger_ ? 1 : 0;
  case 0xC8:
    return 4;
  default:
    return 0;
  }
}

template <class Link>
void SaturnScu<Link>::write(std::uint32_t offset, std::uint32_t value, std::uint32_t mask, std::int64_t now) {
  run_to(now);
  const auto merge = [value, mask](std::uint32_t& into, std::uint32_t bits) {
    into = (into & ~mask) | (value & mask & bits);
  };
  const auto merge_word = [&](std::uint16_t& into, std::uint32_t bits) {
    std::uint32_t whole = into;
    merge(whole, bits);
    into = static_cast<std::uint16_t>(whole);
  };
  if (offset < 0x60) {
    const std::size_t level = offset >> 5;
    Channel& channel = channels_[level];
    switch (offset & 0x1C) {
    case 0x00:
      merge(channel.source, kReach);
      break;
    case 0x04:
      merge(channel.target, kReach);
      break;
    case 0x08:
      merge(channel.count, level == 0 ? 0xFFFFF : 0xFFF);
      break;
    case 0x0C:
      merge(channel.steps, 0x107);
      break;
    case 0x10:
      if ((mask & 0x100) != 0) {
        channel.enabled = (value & 0x100) != 0;
      }
      if ((value & mask & 1) != 0 && channel.enabled && (channel.mode & 7) == kAtOnce) {
        channel.wanted = true;
        if (active_ < 0) {
          start_next(now);
        }
      }
      break;
    case 0x14:
      merge(channel.mode, 0x1010107);
      break;
    default:
      break;
    }
    return;
  }
  switch (offset & ~3U) {
  case 0x60:
    if ((value & mask & 1) != 0) {
      active_ = -1;
      for (Channel& channel : channels_) {
        channel.wanted = false;
      }
    }
    break;
  case 0x80:
    dsp_.write_control(value & mask);
    dsp_time_ = now;
    break;
  case 0x84:
    dsp_.write_program(value & mask);
    break;
  case 0x88:
    dsp_.set_data_address(static_cast<std::uint8_t>(value & mask));
    break;
  case 0x8C:
    dsp_.write_data(value & mask);
    break;
  case 0x90: {
    const std::uint16_t before = compare_;
    merge_word(compare_, 0x3FF);
    if (compare_ != before) {
      check_timer0(now);
    }
    break;
  }
  case 0x94:
    merge_word(reload_, 0x1FF);
    break;
  case 0x98: {
    const bool ran = (timer_mode_ & 1) != 0;
    merge_word(timer_mode_, 0x101);
    if ((timer_mode_ & 1) == 0) {
      lines_ = 0;
    } else if (!ran) {
      check_timer0(now);
    }
    break;
  }
  case 0xA0:
    merge(mask_, kAllMasked);
    offer_interrupt();
    break;
  case 0xA4: // a 0 takes one back
    status_ &= value | ~mask;
    break;
  case 0xA8:
    if ((value & mask & 1) != 0) {
      unacknowledged_ = 0;
    }
    offer_interrupt();
    break;
  case 0xC4:
    if ((mask & 1) != 0) {
      larger_ = (value & 1) != 0;
    }
    break;
  default:
    break;
  }
}

template <class Link>
void SaturnScu<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("saturn_scu", 1, [&] {
    dsp_.sync_state(archive);
    archive.sync("dsp_time", dsp_time_);
    for (Channel& channel : channels_) {
      archive.sync("source", channel.source);
      archive.sync("target", channel.target);
      archive.sync("count", channel.count);
      archive.sync("steps", channel.steps);
      archive.sync("mode", channel.mode);
      archive.sync("enabled", channel.enabled);
      archive.sync("wanted", channel.wanted);
    }
    archive.sync("active", active_);
    archive.sync("illegal", illegal_);
    archive.sync("busy_until", busy_until_);
    archive.sync("status", status_);
    archive.sync("mask", mask_);
    archive.sync("unacknowledged", unacknowledged_);
    archive.sync("offered", offered_);
    archive.sync("lines", lines_);
    archive.sync("compare", compare_);
    archive.sync("reload", reload_);
    archive.sync("timer_mode", timer_mode_);
    archive.sync("timer1_due", timer1_due_);
    archive.sync("larger", larger_);
    if (archive.is_reading() && active_ >= static_cast<std::int8_t>(channels_.size())) {
      throw emu::StateError("saturn_scu: no such level");
    }
  });
}

} // namespace vitrine::devices
