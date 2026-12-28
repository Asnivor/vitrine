// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ngp/cpu/ (interrupts.cpp, timers.cpp, adc.cpp, watchdog.cpp, io.cpp, memory.cpp)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/soc/tmp95c061/tmp95c061.h"

#include <span>

namespace vitrine::devices {
namespace {

// ---- the registers ----
constexpr unsigned kPortAFunction = 0x2D;
constexpr unsigned kCompare0 = 0x22, kCompare1 = 0x23, kFlipFlops = 0x25, kBuffers = 0x29; // the second pair 4 on
constexpr unsigned kPairMode = 0x24, kPairStep = 4;
constexpr unsigned kWideFirst = 0x30, kWideEnd = 0x4A, kWideBuffers = 0x3A, kWideStep = 0x10;
constexpr unsigned kWideMode = 0x38, kWideFlips = 0x39;
constexpr unsigned kSelectStarts = 0x3C, kLaterStarts = 0x5C, kSelectModes = 0x68, kOtherMode = 0x6C;
constexpr unsigned kResults = 0x60, kResultsEnd = 0x68, kConvertMode = 0x6D;
constexpr unsigned kWatchClear = 0x6F, kPriorities = 0x70, kInputMode = 0x7B;
constexpr unsigned kSerial = 0x51, kSerialStep = 4;

constexpr std::size_t kPairs = 11;
using Source = Tmp95c061::Source;
constexpr std::array<std::array<Source, 2>, kPairs> kPriorityPairs = {{{Source::Int0, Source::Converted},
                                                                       {Source::Int4, Source::Int5},
                                                                       {Source::Int6, Source::Int7},
                                                                       {Source::Timer0, Source::Timer1},
                                                                       {Source::Timer2, Source::Timer3},
                                                                       {Source::Compare4, Source::Compare5},
                                                                       {Source::Compare6, Source::Compare7},
                                                                       {Source::Received0, Source::Sent0},
                                                                       {Source::Received1, Source::Sent1},
                                                                       {Source::Channel0, Source::Channel1},
                                                                       {Source::Channel2, Source::Channel3}}};

constexpr unsigned number_of(Source source) { return static_cast<unsigned>(source); }

// Those that only tell of being written read as nought.
constexpr bool write_only(unsigned address) {
  switch (address) {
  case 0x04:
  case 0x09:
  case 0x10:
  case 0x11:
  case 0x15:
  case 0x16:
  case 0x17:
  case 0x1A:
  case 0x1B:
  case 0x22:
  case 0x23:
  case 0x26:
  case 0x27:
  case 0x2C:
  case 0x2D:
  case 0x2E:
  case 0x2F:
  case 0x30:
  case 0x31:
  case 0x32:
  case 0x33:
  case 0x40:
  case 0x41:
  case 0x42:
  case 0x43:
  case 0x68:
  case 0x69:
  case 0x6A:
  case 0x6B:
  case 0x6C:
  case 0x6F:
    return true;
  default:
    return address >= 0x7C;
  }
}

} // namespace

void Tmp95c061::power_on() {
  const auto analog = analog_;
  *this = Tmp95c061{};
  analog_ = analog;
  constexpr std::array<std::uint8_t, 6> kPortsUp = {0x06, 0x0D, 0x12, 0x13, 0x18, 0x19};
  for (const unsigned port : kPortsUp) {
    registers_[port] = 0xFF;
  }
  registers_[kPortA] = 0x0E;
  registers_[kPortA + 1] = 0xFF;
  registers_[kPortAFunction] = 0x0C;
  for (const unsigned area : {kSelectStarts, kLaterStarts}) {
    for (unsigned offset = 0; offset < 4; ++offset) {
      registers_[area + offset] = 0xFF;
    }
  }
  pins_[static_cast<std::size_t>(Pin::Nmi)] = true;
  update_selects();
}

// ---- interrupts ----
std::optional<Tmp95c061::Chosen> Tmp95c061::choose(unsigned mask) const {
  constexpr unsigned kNever = 7; // and nought
  constexpr unsigned kForTransfers = 6;
  if ((pending_ & bit_of(Source::Nmi)) != 0) {
    return Chosen{number_of(Source::Nmi), kNever, -1};
  }
  if ((pending_ & bit_of(Source::Watchdog)) != 0) {
    return Chosen{number_of(Source::Watchdog), kNever, -1};
  }
  std::optional<Chosen> best;
  for (std::size_t pair = 0; pair < kPairs; ++pair) {
    for (std::size_t half = 0; half < 2; ++half) {
      const Source source = kPriorityPairs[pair][half];
      if ((pending_ & bit_of(source)) == 0) {
        continue;
      }
      Chosen one{number_of(source), registers_[kPriorities + pair] >> (half * 4) & 7U, -1};
      if (mask <= kForTransfers && source < Source::Channel0) {
        for (unsigned channel = 4; channel-- > 0;) {
          if ((registers_[kStarts + channel] & 0x1FU) == vector_of(one.number) >> 2) {
            one.channel = static_cast<int>(channel);
            one.priority = kForTransfers;
          }
        }
      }
      if (one.priority == 0 || one.priority == kNever || one.priority < mask) {
        continue;
      }
      if (!best || one.priority > best->priority || (one.priority == best->priority && one.number < best->number)) {
        best = one;
      }
    }
  }
  return best;
}

void Tmp95c061::accept(unsigned number) {
  // INT0 can go by its level, and then stays as long as that does.
  const bool stays = number == number_of(Source::Int0) && (registers_[kInputMode] & 2) != 0 &&
                     pins_[static_cast<std::size_t>(Pin::Int0)];
  if (!stays) {
    pending_ &= ~(1U << number);
  }
}

void Tmp95c061::write_priorities(unsigned address, std::uint8_t value) {
  const auto& pair = kPriorityPairs[address - kPriorities];
  for (std::size_t half = 0; half < 2; ++half) {
    if ((value >> (half * 4 + 3) & 1) == 0) {
      drop(pair[half]);
    }
  }
}

void Tmp95c061::set_pin(Pin pin, bool level) {
  bool& before = pins_[static_cast<std::size_t>(pin)];
  if (before == level) {
    return;
  }
  before = level;
  const auto capture_mode = [this](unsigned which) { return registers_[kWideMode + which * kWideStep] >> 3 & 3; };
  switch (pin) {
  case Pin::Nmi: // when it falls, and if wanted when it rises
    if (nmi_enabled_ && (!level || (registers_[kInputMode] & 1) != 0)) {
      raise(Source::Nmi);
    }
    break;
  case Pin::Int0:
    if (level && (registers_[kInputMode] & 4) != 0) {
      raise(Source::Int0);
    }
    break;
  case Pin::Int4:
  case Pin::Int6: {
    const unsigned which = pin == Pin::Int4 ? 0 : 1;
    if (level != (capture_mode(which) == 2)) {
      raise(which == 0 ? Source::Int4 : Source::Int6);
    }
    capture_edge(which, 0, level);
    break;
  }
  case Pin::Int5:
  case Pin::Int7: {
    const unsigned which = pin == Pin::Int5 ? 0 : 1;
    if (level) {
      raise(which == 0 ? Source::Int5 : Source::Int7);
    }
    capture_edge(which, 1, level);
    break;
  }
  case Pin::Ti0:
    if (level && (registers_[kPairMode] & 3) == 0) {
      clock_lower(0);
    }
    break;
  }
}

// ---- the converter and the watchdog ----
void Tmp95c061::step_slowly(int clocks) {
  constexpr int kQuick = 160, kSlow = 320;
  constexpr int kWatched = 6'144'000; // the time that it leaves a program isn't known; ares has a second
  if (busy_) {
    converting_ += clocks;
    const unsigned mode = registers_[kConvertMode];
    const int needed = (mode & 8) != 0 ? kSlow : kQuick;
    if (converting_ >= needed) {
      converting_ -= needed;
      results_[mode & 3] = analog_[mode & 3];
      busy_ = (mode & 0x20) != 0; // again and again
      converted_ = true;
      raise(Source::Converted);
    }
  }
  if (watching()) {
    watched_ += clocks;
    if (watched_ >= kWatched) {
      watched_ -= kWatched;
      raise(Source::Watchdog);
    }
  }
}

// ---- the timers ----
void Tmp95c061::prescale(std::uint32_t clocks) {
  constexpr unsigned kTick = 7; // 128 clocks
  constexpr std::uint32_t kRound = 1U << 15;
  std::uint32_t number = prescaler_ >> kTick;
  prescaler_ += clocks;
  while (number != prescaler_ >> kTick) {
    tick(++number);
  }
  prescaler_ %= kRound;
}

// The clocks come every 128, 512, 2048 and 32768 of the machine's.
void Tmp95c061::tick(std::uint32_t number) {
  enum Rate : std::uint8_t { kT1 = 1, kT4, kT16, kT256 };
  constexpr std::array<std::uint8_t, 4> kLowerRates = {0, kT1, kT4, kT16};
  constexpr std::array<std::uint8_t, 4> kUpperRates = {0, kT1, kT16, kT256};
  const auto comes = [number](std::uint8_t rate) {
    switch (rate) {
    case kT1:
      return true;
    case kT4:
      return (number & 3) == 0;
    case kT16:
      return (number & 15) == 0;
    case kT256:
      return (number & 255) == 0;
    default:
      return false;
    }
  };
  for (unsigned pair = 0; pair < 2; ++pair) {
    const unsigned mode = registers_[kPairMode + pair * kPairStep];
    if (comes(kLowerRates[mode & 3])) {
      clock_lower(pair);
    }
    if (comes(kUpperRates[mode >> 2 & 3])) {
      clock_upper(pair);
    }
  }
  for (unsigned which = 0; which < 2; ++which) {
    if (comes(kLowerRates[registers_[kWideMode + which * kWideStep] & 3])) {
      clock_wide(which);
    }
  }
}

// How the two of a pair work: each alone, as one of sixteen bits, as a pulse of any length, or as a pulse in a fixed
// time with the second alone.
void Tmp95c061::clock_lower(unsigned pair) {
  if (!runs(pair * 2)) {
    return;
  }
  switch (registers_[kPairMode + pair * kPairStep] >> 6) {
  case 0:
    return lower_alone(pair);
  case 1:
    return lower_with_two(pair);
  default:
    return lower_as_pulse(pair);
  }
}
void Tmp95c061::lower_alone(unsigned pair) {
  std::uint8_t& counter = counters_[pair * 2];
  if (++counter != compares_[pair]) {
    return;
  }
  counter = 0;
  raise(static_cast<Source>(number_of(Source::Timer0) + pair * 2));
  if ((registers_[kFlipFlops] >> (pair * 4) & 3) == 2) { // turned by the lower one
    flip(pair, !flips_[pair]);
  }
  if ((registers_[kPairMode + pair * kPairStep] >> 2 & 3) == 0) {
    clock_upper(pair);
  }
}
void Tmp95c061::lower_with_two(unsigned pair) {
  std::uint8_t& lower = counters_[pair * 2];
  std::uint8_t& upper = counters_[pair * 2 + 1];
  if (++lower == 0) {
    ++upper;
  }
  if (lower == compares_[pair] && upper == registers_[kCompare1 + pair * kPairStep]) {
    lower = 0;
    upper = 0;
    raise(static_cast<Source>(number_of(Source::Timer1) + pair * 2));
    if ((registers_[kFlipFlops] >> (pair * 4) & 2) != 0) {
      flip(pair, !flips_[pair]);
    }
  }
}
void Tmp95c061::lower_as_pulse(unsigned pair) {
  const unsigned mode = registers_[kPairMode + pair * kPairStep];
  const bool fixed = mode >> 6 == 3;
  std::uint8_t& counter = counters_[pair * 2];
  ++counter;
  bool ended = false;
  if (fixed) { // 64, 128 or 256 long
    const unsigned length = mode >> 4 & 3;
    if (length != 0) {
      counter = static_cast<std::uint8_t>(counter & ((0x20U << length) - 1));
    }
    ended = counter == 0;
  } else {
    ended = counter == registers_[kCompare1 + pair * kPairStep];
  }
  const bool met = counter == compares_[pair];
  if ((met || ended) && (registers_[kFlipFlops] >> (pair * 4) & 2) != 0) {
    flip(pair, !flips_[pair]);
  }
  if (met || (fixed && ended)) {
    raise(static_cast<Source>(number_of(Source::Timer0) + pair * 2));
  }
  if (ended) {
    if (!fixed) {
      raise(static_cast<Source>(number_of(Source::Timer1) + pair * 2));
    }
    counter = 0;
    load_buffer(pair);
  }
}
void Tmp95c061::load_buffer(unsigned pair) {
  if ((registers_[kBuffers] >> pair & 1) != 0) {
    compares_[pair] = registers_[kCompare0 + pair * kPairStep];
  }
}
void Tmp95c061::clock_upper(unsigned pair) {
  const unsigned how = registers_[kPairMode + pair * kPairStep] >> 6;
  if (!runs(pair * 2 + 1) || how == 1 || how == 2) {
    return;
  }
  std::uint8_t& counter = counters_[pair * 2 + 1];
  if (++counter != registers_[kCompare1 + pair * kPairStep]) {
    return;
  }
  counter = 0;
  raise(static_cast<Source>(number_of(Source::Timer1) + pair * 2));
  if ((registers_[kFlipFlops] >> (pair * 4) & 3) == 3) {
    flip(pair, !flips_[pair]);
  }
}
void Tmp95c061::flip(unsigned pair, bool wanted) {
  if (flips_[pair] == wanted) {
    return;
  }
  flips_[pair] = wanted;
  if (pair == 0) {
    if ((registers_[kWideMode] >> 3 & 3) == 3) { // the fourth timer can look at each turn
      capture(0, wanted ? 0 : 1);
    }
  } else {
    update_to3();
  }
}
// The pin has the flip-flop, or its port's bit.
void Tmp95c061::update_to3() {
  const bool level = (registers_[kPortAFunction] & 8) != 0 ? flips_[1] : (registers_[kPortA] & 8) != 0;
  to3_risen_ = to3_risen_ || (level && !to3_);
  to3_ = level;
}

void Tmp95c061::clock_wide(unsigned which) {
  if (!runs(4 + which)) {
    return;
  }
  const unsigned base = which * kWideStep;
  const unsigned turns = registers_[kWideFlips + base];
  const auto second = static_cast<std::uint16_t>(registers_[0x32 + base] | registers_[0x33 + base] << 8);
  const std::size_t flip_flop = which * 2;
  Wide& timer = wides_[which];
  ++timer.counter;
  if (timer.counter == timer.compare) {
    raise(static_cast<Source>(number_of(Source::Compare4) + which * 2));
    if ((turns & 4) != 0) {
      wide_flips_[flip_flop] = !wide_flips_[flip_flop];
    }
  }
  if (timer.counter == second) {
    raise(static_cast<Source>(number_of(Source::Compare5) + which * 2));
    if ((turns & 8) != 0) {
      wide_flips_[flip_flop] = !wide_flips_[flip_flop];
    }
    if (which == 0 && (registers_[kWideMode] & 0x40) != 0) {
      wide_flips_[1] = !wide_flips_[1];
    }
    if ((registers_[kWideBuffers] >> which & 1) != 0) {
      timer.compare = static_cast<std::uint16_t>(registers_[kWideFirst + base] | registers_[0x31 + base] << 8);
    }
    if ((registers_[kWideMode + base] & 4) != 0) {
      timer.counter = 0;
    }
  }
}
void Tmp95c061::capture(unsigned which, unsigned place) {
  wides_[which].captured[place] = wides_[which].counter;
  const std::size_t flip_flop = which * 2;
  if ((registers_[kWideFlips + which * kWideStep] >> (4 + place) & 1) != 0) {
    wide_flips_[flip_flop] = !wide_flips_[flip_flop];
  }
  if (which == 0 && place == 1 && (registers_[kWideMode] & 0x80) != 0) {
    wide_flips_[1] = !wide_flips_[1];
  }
}
// Its two inputs: each writes down the count when it rises, or the first does so both ways.
void Tmp95c061::capture_edge(unsigned which, unsigned input, bool level) {
  const unsigned mode = registers_[kWideMode + which * kWideStep];
  const unsigned how = mode >> 3 & 3;
  if (how == 1 && level) {
    capture(which, input);
  }
  if (how == 2 && input == 0) {
    capture(which, level ? 0 : 1);
  }
  if ((mode & 3) == 0 && input == 0 && level) {
    clock_wide(which);
  }
}

// ---- the registers ----
std::uint8_t Tmp95c061::look(unsigned address) const {
  address &= kRegisters - 1;
  if (write_only(address)) {
    return 0;
  }
  const std::uint8_t written = registers_[address];
  if (address >= kResults && address < kResultsEnd) {
    const unsigned result = results_[address >> 1 & 3];
    return static_cast<std::uint8_t>((address & 1) != 0 ? result >> 2 : (result & 3) << 6 | 0x3F);
  }
  if (address >= kPriorities && address < kInputMode) {
    const auto& pair = kPriorityPairs[address - kPriorities];
    return static_cast<std::uint8_t>(((pending_ & bit_of(pair[0])) != 0 ? 0x08 : 0) |
                                     ((pending_ & bit_of(pair[1])) != 0 ? 0x80 : 0));
  }
  if (address >= kWideFirst && address < kWideEnd) {
    const unsigned which = address >= kWideFirst + kWideStep ? 1 : 0;
    const unsigned at = address - which * kWideStep;
    if (at >= 0x34 && at < kWideMode) {
      return static_cast<std::uint8_t>(wides_[which].captured[at >> 1 & 1] >> ((at & 1) * 8) & 0xFF);
    }
    if (at == kWideMode) {
      return static_cast<std::uint8_t>(written | 0x20);
    }
    if (at == kWideFlips) {
      return static_cast<std::uint8_t>(written | 0xC3);
    }
  }
  switch (address) {
  case kFlipFlops:
    return static_cast<std::uint8_t>(written | 0xCC);
  case kConvertMode:
    return static_cast<std::uint8_t>((written & 0x3B) | (busy_ ? 0x40 : 0) | (converted_ ? 0x80 : 0));
  default:
    return written;
  }
}

std::uint8_t Tmp95c061::read(unsigned address) {
  const std::uint8_t value = look(address);
  if (address >= kResults && address < kResultsEnd) {
    converted_ = false;
    if ((address & 1) != 0) {
      drop(Source::Converted);
    }
  }
  return value;
}

void Tmp95c061::write(unsigned address, std::uint8_t value) {
  address &= kRegisters - 1;
  if (address >= kResults && address < kResultsEnd) {
    return;
  }
  if (address == kRun) {
    return write_run(value);
  }
  if ((address >= kWideFirst && address <= kWideFlips) || (address >= kWideFirst + kWideStep && address < kWideEnd)) {
    const unsigned which = address >= kWideFirst + kWideStep ? 1 : 0;
    registers_[address] = value;
    return write_wide(which, address - which * kWideStep, value);
  }
  registers_[address] = value;
  if (address >= kPriorities && address < kInputMode) {
    return write_priorities(address, value);
  }
  switch (address) {
  case kPortA:
  case kPortAFunction:
    return update_to3();
  case kCompare0:
  case kCompare0 + kPairStep: {
    const unsigned pair = address == kCompare0 ? 0 : 1;
    if ((registers_[kBuffers] >> pair & 1) == 0) {
      compares_[pair] = value;
    }
    break;
  }
  case kFlipFlops:
    return write_flip_flops(value);
  case kSelectStarts:
  case kSelectStarts + 1:
  case kSelectStarts + 2:
  case kSelectStarts + 3:
  case kLaterStarts:
  case kLaterStarts + 1:
  case kLaterStarts + 2:
  case kLaterStarts + 3:
  case kSelectModes:
  case kSelectModes + 1:
  case kSelectModes + 2:
  case kSelectModes + 3:
  case kOtherMode:
    return update_selects();
  case kSerial:
  case kSerial + kSerialStep:
    registers_[address] = value & 0x63; // the others tell of what came in
    break;
  case kConvertMode:
    if ((value & 4) != 0 && !busy_) {
      busy_ = true;
      converting_ = 0;
    }
    break;
  case kWatchMode:
    if ((value & 0x80) != 0) {
      watched_ = 0;
    }
    break;
  case kWatchClear: {
    constexpr std::uint8_t kClear = 0x4E, kStop = 0xB1;
    if (value == kClear) {
      watched_ = 0;
    } else if (value == kStop) {
      registers_[kWatchMode] &= 0x7F;
    }
    break;
  }
  default:
    break;
  }
}

void Tmp95c061::write_run(std::uint8_t value) {
  const unsigned stopped = registers_[kRun] & ~static_cast<unsigned>(value);
  for (std::size_t timer = 0; timer < counters_.size(); ++timer) {
    if ((stopped >> timer & 1) != 0) {
      counters_[timer] = 0;
    }
  }
  for (std::size_t which = 0; which < wides_.size(); ++which) {
    if ((stopped >> (4 + which) & 1) != 0) {
      wides_[which].counter = 0;
    }
  }
  if ((value & kPrescaler) == 0) {
    prescaler_ = 0;
  }
  registers_[kRun] = value & 0xBF;
}

// Two bits for each: turn it, set it, clear it or leave it.
void Tmp95c061::write_flip_flops(std::uint8_t value) {
  for (unsigned pair = 0; pair < 2; ++pair) {
    const unsigned what = value >> (pair * 4 + 2) & 3;
    if (what != 3) {
      flip(pair, what == 0 ? !flips_[pair] : what == 1);
    }
  }
}

void Tmp95c061::write_wide(unsigned which, unsigned address, std::uint8_t value) {
  Wide& timer = wides_[which];
  const unsigned base = which * kWideStep;
  switch (address) {
  case 0x30:
  case 0x31:
    if ((registers_[kWideBuffers] >> which & 1) == 0) {
      timer.compare = static_cast<std::uint16_t>(registers_[kWideFirst + base] | registers_[0x31 + base] << 8);
    }
    break;
  case kWideMode:
    if ((value & 0x20) == 0) {
      capture(which, 0);
    }
    break;
  case kWideFlips:
    return write_wide_flips(which, value);
  default:
    break;
  }
}
void Tmp95c061::write_wide_flips(unsigned which, std::uint8_t value) {
  const auto put = [this](std::size_t flip_flop, unsigned what) {
    if (what != 3) {
      wide_flips_[flip_flop] = what == 0 ? !wide_flips_[flip_flop] : what == 1;
    }
  };
  put(which * 2, value & 3U);
  if (which == 0) {
    put(1, value >> 6);
  }
}

// ---- the selects ----
void Tmp95c061::update_selects() {
  constexpr std::array<std::uint8_t, 4> kClocks = {4, 6, 4, 2};
  constexpr std::uint32_t kAll = 0xFFFFFF;
  const auto access = [&](unsigned mode) { return Tlcs900Access{(mode & 4) == 0, kClocks[mode & 3]}; };
  for (std::size_t index = 0; index < kSelects; ++index) {
    const std::size_t at = (index < 2 ? kSelectStarts : kLaterStarts) + (index & 1) * 2;
    const std::uint32_t mask = registers_[at + 1];
    const unsigned mode = registers_[kSelectModes + index];
    std::uint32_t ignored = 0xFF; // the lines that the area has to itself
    if (index < 2) {
      const std::uint32_t between = index == 0 ? 0x7E00 : 0xFE00; // which one bit stands for
      ignored |= (mask & 1) << 8 | ((mask & 2) != 0 ? between : 0) | (mask >> 2) << (15 + index);
    } else {
      ignored |= 0x7F00 | mask << 15;
    }
    Select& select = selects_[index];
    select.enabled = (mode & 0x10) != 0;
    select.start = static_cast<std::uint32_t>(registers_[at]) << 16;
    select.compared = kAll & ~ignored;
    if (index == 2 && (mode & 8) == 0) {
      select.compared = 0; // all that is left over
    }
    select.access = access(mode);
  }
  others_ = access(registers_[kOtherMode]);
}

void Tmp95c061::sync_state(emu::StateArchive& archive) {
  archive.sync_array("registers", std::span(registers_));
  archive.sync("pending", pending_);
  archive.sync("nmi_enabled", nmi_enabled_);
  for (bool& pin : pins_) {
    archive.sync("pin", pin);
  }
  archive.sync("prescaler", prescaler_);
  archive.sync_array("counters", std::span(counters_));
  archive.sync_array("compares", std::span(compares_));
  for (bool& flip_flop : flips_) {
    archive.sync("flip_flop", flip_flop);
  }
  for (Wide& timer : wides_) {
    archive.sync("wide_counter", timer.counter);
    archive.sync("wide_compare", timer.compare);
    archive.sync_array("wide_captured", std::span(timer.captured));
  }
  for (bool& flip_flop : wide_flips_) {
    archive.sync("wide_flip_flop", flip_flop);
  }
  archive.sync("to3", to3_);
  archive.sync("to3_risen", to3_risen_);
  archive.sync_array("results", std::span(results_));
  archive.sync("busy", busy_);
  archive.sync("converted", converted_);
  archive.sync("converting", converting_);
  archive.sync("watched", watched_);
  if (archive.is_reading()) {
    update_selects();
  }
}

} // namespace vitrine::devices
