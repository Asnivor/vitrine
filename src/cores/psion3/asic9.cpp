// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/machine/psion_asic9.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/psion3/asic9.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::psion3 {
namespace {

constexpr int kFrameClocks = 24;
constexpr int kTickBeats = kBeatHz / 32;
constexpr int kWatchdogBeats = kBeatHz / 4;
constexpr int kSoundBeats = kBeatHz / 8000;
constexpr int kSlowTimer2Beats = kBeatHz / 1024;

// The control register.
constexpr int kRamSizeBit = 3;
constexpr std::uint16_t kDoorsMatter = 0x0100;
constexpr std::uint16_t kSoundOn = 0x0800;
constexpr std::uint16_t kTimer1Again = 0x1000;
constexpr std::uint16_t kTimer1Fast = 0x2000;
constexpr std::uint16_t kTimer2Again = 0x4000;
constexpr std::uint16_t kTimer2Fast = 0x8000;

constexpr std::uint16_t kSoundOut = 0x0080; // the extra one's

// The status register.
constexpr std::uint16_t kNmis = 0x000F;
constexpr std::uint16_t kMainsPresent = 0x0020;
constexpr std::uint16_t kPowerFailed = 0x4000;
constexpr std::uint16_t kCold = 0x8000;

constexpr std::size_t kDisplayStart = 0x0400;
constexpr std::size_t kRamChips = 4;

// The sizes of memory chip, in pairs, that it can be told of. Nobody has documented the faster chip's, but with these
// the system finds the two megabytes that every such machine has.
constexpr std::array<std::uint32_t, 4> kChipSizes = {0x10000, 0x40000, 0x100000, 0x400000};
constexpr std::array<std::uint32_t, 4> kFasterChipSizes = {0x40000, 0x100000, 0x400000, 0x1000000};

const std::array<std::uint8_t, Pages::kSize> kNothing{};

std::uint16_t merge(std::uint16_t old, std::uint16_t value, std::uint16_t mask) {
  return static_cast<std::uint16_t>((old & ~mask) | (value & mask));
}

} // namespace

Asic9::Asic9(const Surroundings& around, bool faster)
    : ram_(around.ram), rom_(around.rom), keyboard_(around.keyboard), serial_(around.bus, kFrameClocks),
      chip_sizes_(faster ? kFasterChipSizes : kChipSizes) {
  // One or two pairs of the largest chip that fits.
  chip_size_ = chip_sizes_[0];
  for (const std::uint32_t size : chip_sizes_) {
    if (size <= ram_.size()) {
      chip_size_ = size;
    }
  }
  if (ram_.size() / chip_size_ > 2) {
    chip_size_ = static_cast<std::uint32_t>(ram_.size() / 2);
  }
  reset();
}

void Asic9::reset() {
  serial_.reset();
  beats_ = 0;
  control_ = 0;
  status_ = kMainsPresent | kReset | kPowerFailed | kCold;
  extra_ = 0;
  latched_ = 0;
  mask_ = 0;
  timers_ = {};
  timer_out_ = false;
  watchdog_ = 0;
  guard_ = {};
  page_ = {};
  ports_out_ = {};
  directions_ = {};
  seconds_ = 0;
  selected_ = 0;
  queue_ = {};
  queued_ = 0;
  sound_ = 0;
  nmi_level_ = false;
  map();
}

void Asic9::beat() {
  if (++beats_ == kBeatHz) {
    beats_ = 0;
    ++seconds_;
  }
  if (beats_ % kTickBeats == 0) {
    latched_ |= kTick;
    if (beats_ % kWatchdogBeats == 0) {
      watchdog_ = (watchdog_ + 1) & 3;
      if (watchdog_ == 3) {
        status_ |= kWatchdogNmi;
      }
    }
  }
  if (((control_ & kTimer1Fast) != 0 || beats_ == 0) && timers_[0].tick((control_ & kTimer1Again) != 0)) {
    latched_ |= kTimer1;
    timer_out_ = !timer_out_;
  }
  if (((control_ & kTimer2Fast) != 0 || beats_ % kSlowTimer2Beats == 0) &&
      timers_[1].tick((control_ & kTimer2Again) != 0)) {
    latched_ |= kTimer2;
  }
  if (beats_ % kSoundBeats == 0 && (control_ & kSoundOn) != 0) {
    beat_sound();
  }
}

void Asic9::beat_sound() {
  constexpr std::uint8_t kSilence = 0xD5; // in A-law, for there is no microphone
  if ((extra_ & kSoundOut) != 0) {
    if (queued_ > 0) {
      sound_ = queue_[0];
      std::copy(queue_.begin() + 1, queue_.end(), queue_.begin());
      --queued_;
    }
    status_ &= static_cast<std::uint16_t>(~kFull);
  } else {
    if (queued_ < kQueue) {
      queue_[queued_++] = kSilence;
    }
    if (queued_ == kQueue) {
      status_ |= kFull;
    }
  }
  latched_ |= kSound;
}

void Asic9::set_doors(bool open) {
  if (open) {
    status_ |= kDoorNmi;
  } else {
    status_ &= static_cast<std::uint16_t>(~kDoorNmi);
  }
}

bool Asic9::take_nmi() {
  const auto waiting =
      static_cast<std::uint16_t>(status_ & ((control_ & kDoorsMatter) != 0 ? kNmis : kNmis & ~kDoorNmi));
  const bool rises = waiting != 0 && !nmi_level_;
  nmi_level_ = waiting != 0;
  return rises;
}

// ---- memory ----

std::uint32_t Asic9::whole(std::uint32_t address) const {
  constexpr std::uint32_t kFirstPaged = 0x6;
  constexpr std::uint32_t kLastPaged = 0x9;
  constexpr std::uint32_t kTop = 0xF00000;
  const std::uint32_t page = address >> 16;
  if (page < kFirstPaged) {
    return address;
  }
  if (page <= kLastPaged) {
    return (static_cast<std::uint32_t>(page_[page - kFirstPaged]) << 16) | (address & 0xFFFF);
  }
  return kTop | address;
}

std::uint8_t* Asic9::ram_page(std::size_t page) const {
  const std::uint32_t told = chip_sizes_[(control_ >> kRamSizeBit) & 3];
  const std::size_t address = page * Pages::kSize;
  const std::size_t chip = (address / told) % kRamChips;
  if (chip >= ram_.size() / chip_size_) {
    return nullptr;
  }
  return ram_.data() + chip * chip_size_ + (address % told) % chip_size_;
}

void Asic9::map() {
  constexpr std::size_t kFirstRom = 8;
  constexpr std::size_t kRomPages = 0x80; // and up
  const std::size_t rom_pages = rom_.size() / Pages::kSize;
  for (std::size_t at = 0; at < Pages::kCount; ++at) {
    const std::size_t page = whole(static_cast<std::uint32_t>(at << 16)) >> 16;
    if (at < kFirstRom) {
      std::uint8_t* memory = ram_page(page);
      pages_.read[at] = memory != nullptr ? memory : kNothing.data();
      pages_.write[at] = memory;
    } else {
      pages_.read[at] = page >= kRomPages && rom_pages > 0 ? rom_.data() + (page - kRomPages) % rom_pages * Pages::kSize
                                                           : kNothing.data();
      pages_.write[at] = nullptr;
    }
  }
}

std::uint8_t Asic9::display_byte(std::size_t at) const {
  at += kDisplayStart;
  const std::uint8_t* memory = ram_page(at / Pages::kSize);
  return memory != nullptr ? memory[at % Pages::kSize] : std::uint8_t{0};
}

// ---- ports ----

std::uint16_t Asic9::read(std::uint16_t port, std::uint16_t mask) {
  const bool low = (mask & 0x00FF) != 0;
  switch (port & 0xFFFE) {
  case 0x02:
    return control_;
  case 0x04: {
    const std::uint16_t value = status_;
    status_ &= static_cast<std::uint16_t>(~kReset);
    return value;
  }
  case 0x06:
    return waiting() & mask_;
  case 0x08:
    return mask_;
  case 0x12:
    return timers_[0].count();
  case 0x14:
    if (low) {
      guard_.on = false;
    }
    return 0;
  case 0x1A: {
    if (!low || queued_ == 0) {
      return 0;
    }
    const std::uint8_t value = queue_[0];
    std::copy(queue_.begin() + 1, queue_.end(), queue_.begin());
    --queued_;
    status_ &= static_cast<std::uint16_t>(~kFull);
    return value;
  }
  case 0x1E:
    return timers_[1].count();
  case 0x20: {
    // The keys: a column, or all of them at once.
    constexpr int kColumnSelected = 0x08;
    const int select = extra_ & 0x0F;
    unsigned keys = ports_in_[0];
    if (select == 0) {
      for (int column = 0; column < Keyboard::kColumns; ++column) {
        keys |= keyboard_.column(column);
      }
    } else if ((select & kColumnSelected) != 0) {
      keys |= keyboard_.column(select & 7);
    }
    keys_read_ = true;
    return static_cast<std::uint16_t>((ports_out_[0] & directions_[0]) | (keys & ~directions_[0]));
  }
  case 0x22:
    return directions_[0];
  // Its direction bits are the other way round from the first port's.
  case 0x24:
    return static_cast<std::uint16_t>((ports_out_[1] & ~directions_[1]) | (ports_in_[1] & directions_[1]));
  case 0x26:
    return directions_[1];
  case 0x28:
    return static_cast<std::uint16_t>(page_[0] | (page_[1] << 8));
  case 0x2A:
    return static_cast<std::uint16_t>(page_[2] | (page_[3] << 8));
  case 0x2C:
    return extra_;
  case 0x80:
    return static_cast<std::uint16_t>(seconds_);
  case 0x82:
    return static_cast<std::uint16_t>(seconds_ >> 16);
  case 0x8A:
    return low ? serial_.read_data() : std::uint16_t{0};
  case 0x8E:
    return selected_; // the system reads it back to change it
  default:
    return 0;
  }
}

void Asic9::write(std::uint16_t port, std::uint16_t value, std::uint16_t mask) {
  const bool low = (mask & 0x00FF) != 0;
  const bool high = (mask & 0xFF00) != 0;
  const auto drop = [this](int lines) { latched_ = static_cast<std::uint8_t>(latched_ & ~lines); };
  switch (port & 0xFFFE) {
  case 0x02:
    control_ = value;
    map();
    break;
  case 0x04:
    lcd_size_ = value;
    break;
  case 0x08:
    if (low) {
      mask_ = static_cast<std::uint8_t>(value);
    }
    if (high) {
      status_ &= static_cast<std::uint16_t>(~kNmis);
    }
    break;
  case 0x0C:
    drop((low ? kTick : 0) | (high ? kSlave : 0));
    break;
  case 0x0E:
    drop((low ? kTimer1 : 0) | (high ? kTimer2 : 0));
    break;
  case 0x10:
    watchdog_ = 0;
    break;
  case 0x12:
    timers_[0].set(value);
    break;
  case 0x14:
    guard_.on = low && !high;
    break;
  case 0x16:
    guard_.upper = value;
    break;
  case 0x18:
    guard_.lower = value;
    break;
  case 0x1A:
    if (low && queued_ < kQueue) {
      queue_[queued_++] = static_cast<std::uint8_t>(value);
      if (queued_ == kQueue) {
        status_ |= kFull;
      }
    }
    break;
  case 0x1C:
    if (low) {
      drop(kSound);
    }
    break;
  case 0x1E:
    timers_[1].set(value);
    break;
  case 0x20:
    ports_out_[0] = merge(ports_out_[0], value, mask);
    break;
  case 0x22:
    directions_[0] = merge(directions_[0], value, mask);
    break;
  case 0x24:
    ports_out_[1] = merge(ports_out_[1], value, mask);
    break;
  case 0x26:
    directions_[1] = merge(directions_[1], value, mask);
    break;
  case 0x28:
  case 0x2A: {
    const std::size_t first = (port & 0x02) != 0 ? 2 : 0;
    if (low) {
      page_[first] = static_cast<std::uint8_t>(value);
    }
    if (high) {
      page_[first + 1] = static_cast<std::uint8_t>(value >> 8);
    }
    map();
    break;
  }
  case 0x2C:
    extra_ = value;
    break;
  case 0x80:
    seconds_ = (seconds_ & 0xFFFF0000) | value;
    break;
  case 0x82:
    seconds_ = (seconds_ & 0x0000FFFF) | (static_cast<std::uint32_t>(value) << 16);
    break;
  case 0x84:
    serial_.send_null();
    break;
  case 0x8A:
    serial_.write_data(static_cast<std::uint8_t>(value));
    break;
  case 0x8C:
    serial_.write_control(static_cast<std::uint8_t>(value));
    break;
  case 0x8E:
    selected_ = static_cast<std::uint8_t>(value);
    serial_.select(value & 0x1F);
    break;
  default:
    break; // the self-test's progress, the display's speed, its voltage
  }
}

void Asic9::sync_state(emu::StateArchive& archive) {
  archive.section("asic9", 1, [&] {
    archive.sync("beats", beats_);
    archive.sync("control", control_);
    archive.sync("status", status_);
    archive.sync("extra", extra_);
    archive.sync("lcd_size", lcd_size_);
    archive.sync("latched", latched_);
    archive.sync("mask", mask_);
    archive.sync("timer_out", timer_out_);
    archive.sync("watchdog", watchdog_);
    archive.sync_array("page", std::span(page_));
    archive.sync_array("ports_out", std::span(ports_out_));
    archive.sync_array("directions", std::span(directions_));
    archive.sync_array("ports_in", std::span(ports_in_));
    archive.sync("seconds", seconds_);
    archive.sync("selected", selected_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queued", queued_);
    archive.sync("sound", sound_);
    archive.sync("wake_key", wake_key_);
    archive.sync("nmi_level", nmi_level_);
    timers_[0].sync_state(archive, "timer1");
    timers_[1].sync_state(archive, "timer2");
    guard_.sync_state(archive);
    serial_.sync_state(archive);
    if (archive.is_reading()) {
      beats_ = std::clamp(beats_, 0, kBeatHz - 1);
      queued_ = std::min(queued_, static_cast<std::uint8_t>(kQueue));
      map();
    }
  });
}

} // namespace vitrine::cores::psion3
