// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/mikey.cpp, src/mikey_inline.h, src/lcd_screen_inline.h, src/audio_inline.h
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/soc/atari_lynx/mikey.h"

#include "devices/soc/atari_lynx/cartridge.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace vitrine::devices {
namespace {

enum Address : std::uint8_t {
  kVoices = 0x20,
  kAttenuation = 0x40,
  kMpan = 0x44,
  kMstereo = 0x50,
  kIntset = 0x81,
  kMagrdy0 = 0x84,
  kMagrdy1 = 0x85,
  kAudin = 0x86,
  kMikeyhrev = 0x88,
  kSerctl = 0x8C,
  kSerdat = 0x8D,
  kDispadrLow = 0x94,
  kDispadrHigh = 0x95,
  kUnnamed = 0x98,
  kMtest0 = 0x9C,
  kGreen = 0xA0,
  kBlueRed = 0xB0,
  kColorsEnd = 0xC0
};

enum Control : std::uint8_t {
  kSourceBits = 0x07,
  kCount = 0x08,
  kReload = 0x10,
  kIntegrate = 0x20, // a sound channel's
  kResetDone = 0x40,
  kInterrupt = 0x80, // a timer's; a sound channel's seventh tap
};
enum Status : std::uint8_t { kBorrowOut = 0x01, kBorrowIn = 0x02, kLastClock = 0x04, kDone = 0x08 };

constexpr std::uint8_t kNothing = 0xFF;
constexpr std::size_t kLineTimer = 0;
constexpr std::size_t kFrameTimer = 2;
constexpr std::size_t kUartTimer = 4;
constexpr std::size_t kNone = 0xFF;
constexpr std::array<std::size_t, 12> kNext = {2,     3, 4, 5,  kNone, 7,
                                               kNone, 8, 9, 10, 11,    1}; // which unit counts this one's

constexpr std::uint8_t kDisplayOn = 0x01; // in DISPCTL
constexpr std::uint8_t kFlip = 0x02;
constexpr std::uint8_t kTurbo = 0x10; // in MTEST0

} // namespace

void Mikey::power_on() {
  constexpr std::uint32_t kFirstPhase = 1; // it comes up anywhere
  const int volume = volume_;
  const int left = left_level_;
  const int right = right_level_;
  const std::uint32_t at = at_;
  *this = Mikey(ram_, *cartridge_, *synth_, second_);
  volume_ = volume;
  left_level_ = left;
  right_level_ = right;
  at_ = at;
  phase_ = kFirstPhase;
  sysctl1_ = 0x02;
  green_.fill(0xFF);
  blue_red_.fill(0xFF);
  mix();
}

void Mikey::set_volume(int percent) {
  volume_ = percent;
  mix();
}

unsigned Mikey::take_stolen() { return std::exchange(stolen_, 0); }
unsigned Mikey::take_refresh() { return std::exchange(refresh_owed_, 0); }
bool Mikey::take_picture_done() { return std::exchange(picture_done_, false); }

// ---- the registers ----

unsigned Mikey::wait(std::uint8_t address) const {
  if (address >= kUnitsEnd) {
    return 0;
  }
  const unsigned slot = address < kVoices ? address / 4U : (address - kVoices) / 8U + kTimers;
  return (slot - phase_) & 0x0F;
}

std::uint8_t Mikey::peek(std::uint8_t address) const {
  if (address < kVoices) {
    const Unit& unit = units_[address / 4];
    return std::array{unit.backup, unit.control, unit.counter, unit.status}[address % 4];
  }
  if (address < kUnitsEnd) {
    const std::size_t channel = (address - kVoices) / 8U;
    const Unit& unit = units_[kTimers + channel];
    const Voice& voice = voices_[channel];
    const auto high = static_cast<std::uint8_t>((voice.shift >> 4 & 0xF0) | (unit.status & 0x0F));
    return std::array{static_cast<std::uint8_t>(voice.volume),
                      voice.feedback,
                      static_cast<std::uint8_t>(voice.output),
                      static_cast<std::uint8_t>(voice.shift),
                      unit.backup,
                      unit.control,
                      unit.counter,
                      high}[address % 8];
  }
  if (address <= kMstereo) {
    constexpr std::uint8_t kFirstMikey = 0xFD;
    if (!second_) {
      return kFirstMikey;
    }
    if (address < kMpan) {
      return attenuation_[address - kAttenuation];
    }
    return address == kMpan ? panning_ : address == kMstereo ? muted_ : kNothing;
  }
  if (address >= kGreen && address < kColorsEnd) {
    const std::size_t pen = address % kPens;
    return address < kBlueRed ? green_[pen] & 0x0F : blue_red_[pen];
  }
  switch (address) {
  case kIntrst:
  case kIntset:
    return pending_;
  case kMagrdy0:
  case kMagrdy1:
    return 0;
  case kAudin:
  case kSysctl1:
    return 0x80;
  case kMikeyhrev:
    return second_ ? 2 : 1;
  case kIodat:
    return read_lines();
  case kSerctl:
    return uart_status();
  case kSerdat:
    return uart_.data;
  case kUnnamed:
    return 0xFD;
  default:
    return kNothing;
  }
}

std::uint8_t Mikey::read(std::uint8_t address) { return address == kSerdat ? read_uart() : peek(address); }

std::uint8_t Mikey::read_lines() const {
  constexpr unsigned kPower = 0x01; // the mains adapter is in
  constexpr unsigned kNoCable = 0x04;
  constexpr unsigned kRest = 0x08;
  constexpr unsigned kSpare = 0x10;
  unsigned value = (iodat_ & iodir_ & 0x1FU) | (~unsigned{iodir_} & (kPower | kNoCable));
  if (!rest_) {
    value &= ~kRest;
  }
  if ((iodir_ & kSpare) == 0 && cartridge_->spare_line()) {
    value |= kSpare;
  }
  return static_cast<std::uint8_t>(value);
}

void Mikey::update_cartridge() {
  constexpr std::uint8_t kPageBit = 0x02;
  constexpr std::uint8_t kSpare = 0x10;
  cartridge_->set_page_bit((iodat_ & kPageBit) != 0);
  cartridge_->set_spare_line((iodir_ & kSpare) != 0, (iodat_ & kSpare) != 0);
  rest_released_ = rest_released_ || !rest_held_low();
}

void Mikey::write(std::uint8_t address, std::uint8_t value) {
  if (address < kVoices) {
    write_timer(address, value);
    return;
  }
  if (address < kUnitsEnd) {
    write_voice(address, value);
    return;
  }
  if (address <= kMstereo) {
    write_mixer(address, value);
    return;
  }
  if (address >= kGreen && address < kColorsEnd) {
    (address < kBlueRed ? green_ : blue_red_)[address % kPens] = value;
    return;
  }
  switch (address) {
  case kIntrst:
    pending_ &= static_cast<std::uint8_t>(~value);
    level_uart_interrupt();
    break;
  case kIntset:
    pending_ |= value;
    break;
  case kSysctl1:
    cartridge_->set_strobe((value & 1) != 0);
    sysctl1_ = value;
    break;
  case kIodir:
    iodir_ = value;
    update_cartridge();
    break;
  case kIodat:
    iodat_ = value;
    update_cartridge();
    break;
  case kSerctl:
    write_uart_control(value);
    break;
  case kSerdat:
    write_uart(value);
    break;
  case kSdoneack:
    suzy_done_ = false;
    break;
  case kDispctl:
    dispctl_ = value;
    break;
  case kDispadrLow:
    dispadr_ = static_cast<std::uint16_t>((dispadr_ & 0xFF00) | value);
    break;
  case kDispadrHigh:
    dispadr_ = static_cast<std::uint16_t>((dispadr_ & 0x00FF) | value << 8);
    break;
  case kMtest0:
    mtest0_ = value;
    break;
  default:
    break;
  }
}

void Mikey::write_mixer(std::uint8_t address, std::uint8_t value) {
  if (!second_) {
    return;
  }
  if (address < kMpan) {
    attenuation_[address - kAttenuation] = value;
  } else if (address == kMpan) {
    panning_ = value;
  } else if (address == kMstereo) {
    muted_ = value;
  }
  mix();
}

void Mikey::write_timer(std::uint8_t address, std::uint8_t value) {
  const std::size_t unit = address / 4U;
  switch (address % 4) {
  case 0:
    units_[unit].backup = value;
    break;
  case 1:
    write_control(unit, value);
    if (unit != kUartTimer) {
      const auto bit = static_cast<std::uint8_t>(1U << unit);
      mask_ = static_cast<std::uint8_t>((value & kInterrupt) != 0 ? mask_ | bit : mask_ & ~bit);
    }
    break;
  case 2:
    units_[unit].counter = value;
    break;
  default:
    write_status(unit, value);
    break;
  }
}

void Mikey::write_voice(std::uint8_t address, std::uint8_t value) {
  const std::size_t channel = (address - kVoices) / 8U;
  const std::size_t unit = kTimers + channel;
  Voice& voice = voices_[channel];
  switch (address % 8) {
  case 0:
    voice.volume = static_cast<std::int8_t>(value);
    break;
  case 1:
    voice.feedback = value;
    break;
  case 2:
    voice.output = static_cast<std::int8_t>(value);
    mix();
    break;
  case 3:
    voice.shift = static_cast<std::uint16_t>((voice.shift & 0xF00) | value);
    break;
  case 4:
    units_[unit].backup = value;
    break;
  case 5:
    write_control(unit, value);
    break;
  case 6:
    units_[unit].counter = value;
    break;
  default:
    write_status(unit, value);
    voice.shift = static_cast<std::uint16_t>((voice.shift & 0x0FF) | (value & 0xF0) << 4);
    break;
  }
}

void Mikey::write_control(std::size_t unit, std::uint8_t value) {
  Unit& changed = units_[unit];
  const bool starts = (changed.control & kCount) == 0 && (value & kCount) != 0;
  if (starts || (changed.control & kSourceBits) != (value & kSourceBits)) {
    changed.pending = 0;
  }
  changed.control = value;
  if ((value & kResetDone) != 0) {
    changed.status &= static_cast<std::uint8_t>(~kDone);
  }
  set_busy(unit);
  find_sources();
}

void Mikey::write_status(std::size_t unit, std::uint8_t value) {
  if ((units_[unit].status & kBorrowIn) == 0 && (value & kBorrowIn) != 0) {
    borrow(unit);
  }
  units_[unit].status = value & kDone;
  set_busy(unit);
}

void Mikey::find_sources() {
  clocked_.fill(0);
  for (std::size_t unit = 0; unit < kUnits; ++unit) {
    if ((units_[unit].control & kCount) != 0 && !linked(units_[unit])) {
      clocked_[units_[unit].control & kSourceBits] |= 1U << unit;
    }
  }
}

// ---- time ----

void Mikey::run(unsigned ticks, std::uint32_t at) {
  constexpr std::uint32_t kOldest = 16'000'000;
  run_display(ticks);
  if (uart_.empty_soon) {
    uart_.empty_soon = false;
    uart_.empty = true;
  }
  uart_.age = std::min(uart_.age + ticks, kOldest);
  run_timers(ticks, at);
}

// The divider's outputs come at two of the sixteen ticks of a microsecond, and each unit has a tick of its own, at
// which it counts what the unit before has given it, and its borrows end.
void Mikey::run_timers(unsigned ticks, std::uint32_t at) {
  constexpr std::uint32_t kPhases = 1024;
  constexpr std::uint32_t kFastTick = 1;
  constexpr std::uint32_t kSlowTick = 8;
  for (left_ = ticks; left_ > 0;) {
    --left_;
    phase_ = (phase_ + 1) % kPhases;
    at_ = at++;
    const std::uint32_t slot = phase_ % 16;
    if (slot == kFastTick) {
      if ((mtest0_ & kTurbo) != 0) {
        clock_uart(true);
      }
      clock_source(0);
      if (phase_ % 32 == 17) {
        clock_source(1);
      }
      if (phase_ == 897) {
        clock_source(6);
      }
    } else if (slot == kSlowTick) {
      if (phase_ % 64 == 56) {
        clock_source(2);
      }
      if (phase_ % 128 == 120) {
        clock_source(3);
      }
      if (phase_ % 256 == 120) {
        clock_source(4);
      }
      if (phase_ % 512 == 376) {
        clock_source(5);
      }
    }
    if ((busy_ >> slot & 1) != 0) {
      serve(slot);
    }
  }
}

void Mikey::clock_source(std::size_t source) {
  for (std::uint32_t units = clocked_[source]; units != 0; units &= units - 1) {
    clock(static_cast<std::size_t>(std::countr_zero(units)));
  }
}

void Mikey::clock(std::size_t unit) {
  Unit& clocked = units_[unit];
  clocked.status &= static_cast<std::uint8_t>(~(kBorrowIn | kBorrowOut));
  if ((clocked.control & kResetDone) != 0) {
    clocked.status &= static_cast<std::uint8_t>(~kDone);
  }
  if ((clocked.control & kReload) == 0 && (clocked.status & kDone) != 0) {
    return;
  }
  clocked.status |= kBorrowIn;
  set_busy(unit);
  borrow(unit);
}

void Mikey::serve(std::size_t unit) {
  Unit& served = units_[unit];
  served.status &= static_cast<std::uint8_t>(~(kBorrowIn | kBorrowOut));
  busy_ &= ~(1U << unit);
  if ((served.control & kCount) == 0 || !linked(served)) {
    return;
  }
  if ((served.control & kResetDone) != 0) {
    served.status &= static_cast<std::uint8_t>(~kDone);
  }
  if ((served.control & kReload) == 0 && (served.status & kDone) != 0) {
    return;
  }
  std::uint32_t clocks = std::exchange(served.pending, 0U);
  if (clocks == 0) {
    return;
  }
  served.status |= kBorrowIn;
  set_busy(unit);
  while (clocks > 0 && borrow(unit)) {
    --clocks;
  }
}

// Whether it goes on counting.
bool Mikey::borrow(std::size_t unit) {
  Unit& counting = units_[unit];
  if (counting.counter > 0) {
    --counting.counter;
    if (!linked(counting)) {
      counting.status &= static_cast<std::uint8_t>(~kLastClock);
    }
    return true;
  }
  counting.status |= kBorrowOut | kDone;
  if (!linked(counting)) {
    counting.status |= kLastClock;
  }
  if (kNext[unit] != kNone) {
    Unit& next = units_[kNext[unit]];
    ++next.pending;
    next.status |= kBorrowIn;
    set_busy(kNext[unit]);
  }
  const bool goes_on = (counting.control & kReload) != 0;
  if (goes_on) {
    counting.counter = counting.backup;
  }
  if (unit >= kTimers) {
    shift(unit - kTimers);
    return goes_on;
  }
  if ((counting.control & kInterrupt) != 0 && unit != kUartTimer) {
    pending_ |= static_cast<std::uint8_t>(1U << unit);
  }
  if (unit == kLineTimer) {
    end_line();
  } else if (unit == kUartTimer && (mtest0_ & kTurbo) == 0) {
    clock_uart(false);
  }
  return goes_on;
}

// ---- the sound: each channel a shift register of twelve bits, whose newest bit adds the volume or takes it away ----

void Mikey::shift(std::size_t channel) {
  constexpr unsigned kRegister = 0xFFF;
  Voice& voice = voices_[channel];
  const std::uint8_t control = units_[kTimers + channel].control;
  const unsigned taps = (voice.feedback & 0x3FU) | (voice.feedback & 0xC0U) << 4 | (control & 0x80U);
  const bool high = std::popcount(voice.shift & taps) % 2 == 0;
  voice.shift = static_cast<std::uint16_t>((unsigned{voice.shift} << 1 & kRegister) | (high ? 1U : 0U));
  const int step = high ? voice.volume : -voice.volume;
  const int from = (control & kIntegrate) != 0 ? voice.output : 0;
  const auto output = static_cast<std::int8_t>(std::clamp(from + step, -128, 127));
  if (output != voice.output) {
    voice.output = output;
    mix();
  }
}

void Mikey::mix() {
  constexpr int kFull = 15;
  constexpr int kLoudest = 60;
  constexpr int kPercent = 100;
  int left = 0;
  int right = 0;
  for (std::size_t channel = 0; channel < kChannels; ++channel) {
    const int output = voices_[channel].output;
    const unsigned left_bit = 0x10U << channel;
    const unsigned right_bit = 1U << channel;
    if ((muted_ & left_bit) == 0) {
      left += output * ((panning_ & left_bit) != 0 ? attenuation_[channel] >> 4 : kFull);
    }
    if ((muted_ & right_bit) == 0) {
      right += output * ((panning_ & right_bit) != 0 ? attenuation_[channel] & 0x0F : kFull);
    }
  }
  left = left * kLoudest / kFull * volume_ / kPercent;
  right = right * kLoudest / kFull * volume_ / kPercent;
  if (left != left_level_ || right != right_level_) {
    synth_->add_delta(at_, left - left_level_, right - right_level_);
    left_level_ = left;
    right_level_ = right;
  }
}

// ---- the display: ten bursts of eight bytes a line into a queue, out of which a dot goes to the panel every 12 ticks
// ----

void Mikey::run_display(unsigned ticks) {
  constexpr unsigned kRefreshEvery = 256;
  constexpr unsigned kRefresh = 4;
  constexpr std::uint32_t kBursts = kWidth / kBurst;
  constexpr std::uint32_t kBurstEvery = 192;
  constexpr std::uint32_t kDotEvery = 12;
  line_ticks_ += ticks;
  if (!in_blank_) {
    while (dots_ < kWidth && next_dot_ <= line_ticks_) {
      draw_dot();
      next_dot_ += kDotEvery;
    }
    while (bursts_ < kBursts && next_burst_ <= line_ticks_) {
      fetch_burst();
      ++bursts_;
      next_burst_ += kBurstEvery;
    }
  }
  refresh_ticks_ += ticks;
  while (refresh_ticks_ >= kRefreshEvery) {
    refresh_ticks_ -= kRefreshEvery;
    if ((dispctl_ & kDisplayOn) == 0 || in_blank_) {
      refresh_owed_ += kRefresh;
    }
  }
}

void Mikey::fetch_burst() {
  constexpr unsigned kTicks = 28;
  constexpr std::uint16_t kBytes = kBurst / 2;
  const bool flip = (dispctl_ & kFlip) != 0;
  const auto pens = std::span(queue_).subspan(queue_in_, kBurst);
  if ((dispctl_ & kDisplayOn) != 0) {
    for (std::uint16_t at = 0; at < kBytes; ++at) {
      const std::uint8_t byte = ram_[static_cast<std::uint16_t>(flip ? display_at_ - at : display_at_ + at)];
      pens[at * 2U] = flip ? byte & 0x0F : byte >> 4;
      pens[at * 2U + 1] = flip ? byte >> 4 : byte & 0x0F;
    }
    stolen_ += kTicks;
  } else {
    std::ranges::fill(pens, std::uint8_t{0});
  }
  display_at_ = static_cast<std::uint16_t>(flip ? display_at_ - kBytes : display_at_ + kBytes);
  queue_in_ ^= kBurst;
}

void Mikey::draw_dot() {
  const std::uint8_t pen = queue_[queue_out_];
  queue_out_ = (queue_out_ + 1) % static_cast<std::uint32_t>(queue_.size());
  picture_[static_cast<std::size_t>(line_) * kWidth + dots_] =
      static_cast<std::uint16_t>((green_[pen] & 0x0F) << 8 | blue_red_[pen]);
  ++dots_;
}

void Mikey::clear_lines(int from) {
  std::fill(picture_.begin() + static_cast<std::ptrdiff_t>(from) * kWidth, picture_.end(), std::uint16_t{0});
}

// Lines longer than the usual 120 us have their dots at the end.
unsigned Mikey::line_start() const {
  constexpr unsigned kUsual = 1920;
  const Unit& timer = units_[kLineTimer];
  const unsigned source = timer.control & kSourceBits;
  const unsigned ticks = source < kSources ? (timer.backup + 1U) * (16U << source) : 0;
  return ticks > kUsual ? ticks - kUsual : 0;
}

void Mikey::begin_visible_line(int line) {
  constexpr std::uint32_t kFirstBurst = 12;
  line_ = line;
  next_dot_ = line_start();
  next_burst_ = next_dot_ + kFirstBurst;
  bursts_ = 0;
  dots_ = 0;
  queue_in_ = kBurst;
  queue_out_ = 0;
}

// The line timer has run out. The frame timer says which line this is: it counts down to nought, at which the picture
// is over.
void Mikey::end_line() {
  constexpr int kBlankLines = 2;
  constexpr int kEveryLine = kHeight + kBlankLines;
  refresh_ticks_ = 0;
  while (!in_blank_ && dots_ < kWidth) {
    draw_dot();
  }
  const int counter = units_[kFrameTimer].counter;
  const int backup = units_[kFrameTimer].backup;
  const int first = std::min(backup - kBlankLines, kHeight);
  if (counter == 0) {
    in_blank_ = true;
    rest_ = true;
    if (!second_ && !rest_released_) { // the first Lynx's panel stays dark with this line held low
      clear_lines(0);
    } else if (backup < kEveryLine) {
      clear_lines(std::max(first, 0));
    }
    rest_released_ = !rest_held_low();
    picture_done_ = true;
  } else if (counter == backup) {
    rest_ = false;
  } else if (counter == backup - 1) {
    constexpr std::uint16_t kWholeWords = 0xFFFC;
    display_at_ = dispadr_ & kWholeWords;
  } else if (counter <= first) {
    const int line = first - counter;
    if (line == 0) {
      if ((dispctl_ & kFlip) != 0) {
        display_at_ |= 3;
      }
      queue_in_ = 0;
      fetch_burst();
      in_blank_ = false;
    } else if (line == 1) {
      rest_ = true;
    }
    begin_visible_line(line);
  }
  line_ticks_ = left_;
}

void Mikey::sync_state(emu::StateArchive& archive) {
  archive.section("mikey", 1, [&] {
    for (Unit& unit : units_) {
      archive.sync("backup", unit.backup);
      archive.sync("control", unit.control);
      archive.sync("counter", unit.counter);
      archive.sync("status", unit.status);
      archive.sync("pending", unit.pending);
    }
    for (Voice& voice : voices_) {
      archive.sync("volume", voice.volume);
      archive.sync("output", voice.output);
      archive.sync("feedback", voice.feedback);
      archive.sync("shift", voice.shift);
    }
    archive.sync("busy", busy_);
    archive.sync("phase", phase_);
    archive.sync("pending", pending_);
    archive.sync("mask", mask_);
    archive.sync("sysctl1", sysctl1_);
    archive.sync("iodir", iodir_);
    archive.sync("iodat", iodat_);
    archive.sync("dispctl", dispctl_);
    archive.sync("mtest0", mtest0_);
    archive.sync("dispadr", dispadr_);
    archive.sync("suzy_done", suzy_done_);
    archive.sync_array("green", std::span(green_));
    archive.sync_array("blue_red", std::span(blue_red_));
    archive.sync_array("attenuation", std::span(attenuation_));
    archive.sync("panning", panning_);
    archive.sync("muted", muted_);
    archive.sync("left_level", left_level_);
    archive.sync("right_level", right_level_);
    archive.sync("at", at_);

    archive.sync_array("picture", std::span(picture_));
    archive.sync("picture_done", picture_done_);
    archive.sync("in_blank", in_blank_);
    archive.sync("rest", rest_);
    archive.sync("rest_released", rest_released_);
    archive.sync("display_at", display_at_);
    archive.sync("line_ticks", line_ticks_);
    archive.sync("line", line_);
    archive.sync("bursts", bursts_);
    archive.sync("dots", dots_);
    archive.sync("next_burst", next_burst_);
    archive.sync("next_dot", next_dot_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_in", queue_in_);
    archive.sync("queue_out", queue_out_);
    archive.sync("refresh_ticks", refresh_ticks_);
    archive.sync("refresh_owed", refresh_owed_);
    archive.sync("stolen", stolen_);

    archive.sync("uart_control", uart_.control);
    archive.sync("uart_ready", uart_.ready);
    archive.sync("uart_empty", uart_.empty);
    archive.sync("uart_parity_error", uart_.parity_error);
    archive.sync("uart_overrun", uart_.overrun);
    archive.sync("uart_framing_error", uart_.framing_error);
    archive.sync("uart_got_break", uart_.got_break);
    archive.sync("uart_parity", uart_.parity);
    archive.sync("uart_received", uart_.received);
    archive.sync("uart_data", uart_.data);
    archive.sync("uart_divider", uart_.divider);
    archive.sync("uart_sending", uart_.sending);
    archive.sync("uart_waiting", uart_.waiting);
    archive.sync("uart_chained", uart_.chained);
    archive.sync("uart_empty_soon", uart_.empty_soon);
    archive.sync("uart_next", uart_.next);
    archive.sync("uart_bits", uart_.bits);
    archive.sync("uart_bit", uart_.bit);
    archive.sync("uart_start_bits", uart_.start_bits);
    archive.sync("uart_ready_bits", uart_.ready_bits);
    archive.sync("uart_empty_bits", uart_.empty_bits);
    archive.sync("uart_in_bit", uart_.in_bit);
    archive.sync("uart_in_data", uart_.in_data);
    archive.sync("uart_in_parity", uart_.in_parity);
    archive.sync_array("uart_queue", std::span(uart_.queue));
    archive.sync_array("uart_queue_flags", std::span(uart_.queue_flags));
    archive.sync("uart_queue_head", uart_.queue_head);
    archive.sync("uart_queued", uart_.queued);
    archive.sync("uart_age", uart_.age);
    if (archive.is_reading()) {
      find_sources();
    }
  });
}

} // namespace vitrine::devices
