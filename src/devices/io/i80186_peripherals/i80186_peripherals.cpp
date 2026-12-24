// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i80186_peripherals/i80186_peripherals.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

// An interrupt control register.
constexpr std::uint8_t kPriorityBits = 0x07;
constexpr std::uint8_t kMasked = 0x08;
constexpr std::uint8_t kLevelTriggered = 0x10;
constexpr std::uint8_t kCascaded = 0x20;
constexpr std::uint8_t kFullyNested = 0x40; // "special fully nested": a pin may interrupt its own routine

constexpr std::uint16_t kNonSpecific = 0x8000;
constexpr std::uint16_t kPollPending = 0x8000;

constexpr std::array<std::uint8_t, 3> kTimerVectors = {0x08, 0x12, 0x13};
constexpr std::uint8_t kFirstDmaVector = 0x0A;
constexpr std::uint8_t kFirstPinVector = 0x0C;

// The bits that a chip select register has fixed at one.
constexpr std::array<std::uint16_t, 5> kChipSelectOnes = {0xC038, 0x0038, 0x0038, 0x01F8, 0x8038};
constexpr std::uint16_t kUpperSelectAtReset = 0xFFFB; // the last 1K, with three wait states

constexpr std::uint32_t kAddressMask = 0xFFFFF;

} // namespace

void I80186Peripherals::reset(std::int64_t now) {
  const auto pins = pins_;
  std::array<bool, kChannels> requests{};
  std::array<bool, kTimers> inputs{};
  for (std::size_t i = 0; i < kChannels; ++i) {
    requests[i] = channels_[i].request;
  }
  for (std::size_t i = 0; i < kTimers; ++i) {
    inputs[i] = timers_[i].input;
  }
  *this = I80186Peripherals();
  pins_ = pins;
  for (std::size_t i = 0; i < kChannels; ++i) {
    channels_[i].request = requests[i];
  }
  for (std::size_t i = 0; i < kTimers; ++i) {
    timers_[i].input = inputs[i];
  }
  chip_selects_[0] = kUpperSelectAtReset;
  pin_controls_.fill(kMasked | kPriorityBits);
  dma_interrupt_controls_.fill(kMasked | kPriorityBits);
  counted_ = now - now % kClocksPerCount;
}

// ---- timers ----

// How many counts are left to the maximum. A maximum of 0 is 65536, and one that the count has passed comes round
// again.
int I80186Peripherals::distance(const Timer& timer) {
  const bool second = (timer.control & kTimerAlternate) != 0 && (timer.control & kTimerInUseB) != 0;
  const int maximum = second ? timer.maximum_b : timer.maximum_a;
  const int left = (maximum - timer.count) & 0xFFFF;
  return left == 0 ? 0x10000 : left;
}

bool I80186Peripherals::counts_clocks(std::size_t index) const {
  const Timer& timer = timers_[index];
  if ((timer.control & kTimerEnable) == 0) {
    return false;
  }
  if (index == 2) {
    return true;
  }
  if ((timer.control & (kTimerExternal | kTimerPrescaled)) != 0) {
    return false;
  }
  // With its own clock, the input is a gate, or in the retrigger mode starts it.
  return (timer.control & kTimerRetrigger) != 0 ? timer.triggered : timer.input;
}

void I80186Peripherals::advance_to(std::int64_t now) {
  std::int64_t counts = (now - counted_) / kClocksPerCount;
  if (counts <= 0) {
    return;
  }
  counted_ += counts * kClocksPerCount;
  bool reached = false;
  while (counts > 0) {
    std::array<bool, kTimers> running{};
    std::int64_t step = counts;
    for (std::size_t i = 0; i < kTimers; ++i) {
      running[i] = counts_clocks(i);
      if (running[i]) {
        step = std::min<std::int64_t>(step, distance(timers_[i]));
      }
    }
    counts -= step;
    for (std::size_t i = 0; i < kTimers; ++i) {
      if (!running[i]) {
        continue;
      }
      const bool at_maximum = step == distance(timers_[i]);
      timers_[i].count = static_cast<std::uint16_t>(timers_[i].count + step);
      if (at_maximum) {
        reach_maximum(i);
        reached = true;
      }
    }
  }
  if (reached) {
    choose_interrupt();
    plan();
  }
}

void I80186Peripherals::count_once(std::size_t index) {
  Timer& timer = timers_[index];
  const bool at_maximum = distance(timer) == 1;
  ++timer.count;
  if (at_maximum) {
    reach_maximum(index);
  }
}

void I80186Peripherals::reach_maximum(std::size_t index) {
  Timer& timer = timers_[index];
  timer.count = 0;
  timer.control |= kTimerMaximumReached;
  if ((timer.control & kTimerInterrupt) != 0) {
    timer_status_ |= static_cast<std::uint8_t>(1U << index);
  }
  if ((timer.control & kTimerAlternate) != 0 && (timer.control & kTimerInUseB) == 0) {
    timer.control |= kTimerInUseB;
  } else {
    timer.control &= static_cast<std::uint16_t>(~kTimerInUseB);
    if ((timer.control & kTimerContinuous) == 0) {
      timer.control &= static_cast<std::uint16_t>(~kTimerEnable);
      timer.triggered = false;
    }
  }
  if (index != 2) {
    return;
  }
  for (Channel& channel : channels_) {
    if ((channel.control & kDmaTimerRequest) != 0 && (channel.control & kDmaStart) != 0) {
      channel.timer_request = true;
    }
  }
  constexpr std::uint16_t kMode = kTimerEnable | kTimerPrescaled | kTimerExternal;
  for (std::size_t i = 0; i < 2; ++i) {
    if ((timers_[i].control & kMode) == (kTimerEnable | kTimerPrescaled)) {
      count_once(i);
    }
  }
}

void I80186Peripherals::set_timer_input(std::size_t index, bool level) {
  Timer& timer = timers_[index];
  const bool rose = level && !timer.input;
  timer.input = level;
  if (rose && (timer.control & kTimerEnable) != 0) {
    if ((timer.control & kTimerExternal) != 0) {
      count_once(index);
      choose_interrupt();
    } else if ((timer.control & kTimerRetrigger) != 0) {
      timer.count = 0;
      timer.triggered = true;
    }
  }
  plan();
}

void I80186Peripherals::write_timer_mode(std::size_t index, std::uint16_t value) {
  constexpr std::uint16_t kKept = 0x0FC0 | kTimerInUseB; // bits that a program can't write
  constexpr std::uint16_t kKeptInTimer2 = kKept | kTimerRetrigger | kTimerPrescaled | kTimerExternal | kTimerAlternate;
  Timer& timer = timers_[index];
  const std::uint16_t kept = index == 2 ? kKeptInTimer2 : kKept;
  if ((value & kTimerInhibit) == 0) {
    value = static_cast<std::uint16_t>((value & ~kTimerEnable) | (timer.control & kTimerEnable));
  }
  if ((value & kTimerEnable) != 0 && (timer.control & kTimerEnable) == 0) {
    timer.triggered = false;
  }
  timer.control = static_cast<std::uint16_t>(((value & ~kept) | (timer.control & kept)) & ~kTimerInhibit);
  if ((timer.control & kTimerAlternate) == 0) {
    timer.control &= static_cast<std::uint16_t>(~kTimerInUseB);
  }
}

// Only the moments that matter: a timer that nobody waits for is brought up to date when it is looked at.
void I80186Peripherals::plan() {
  const auto interrupts = [](const Timer& timer) { return (timer.control & kTimerInterrupt) != 0; };
  bool timer2_matters = interrupts(timers_[2]);
  for (std::size_t i = 0; i < 2; ++i) {
    constexpr std::uint16_t kMode = kTimerEnable | kTimerPrescaled | kTimerExternal;
    timer2_matters =
        timer2_matters || ((timers_[i].control & kMode) == (kTimerEnable | kTimerPrescaled) && interrupts(timers_[i]));
  }
  for (const Channel& channel : channels_) {
    constexpr std::uint16_t kMode = kDmaTimerRequest | kDmaStart;
    timer2_matters = timer2_matters || (channel.control & kMode) == kMode;
  }
  next_event_ = kNever;
  for (std::size_t i = 0; i < kTimers; ++i) {
    const bool matters = i == 2 ? timer2_matters : interrupts(timers_[i]);
    if (matters && counts_clocks(i)) {
      next_event_ = std::min(next_event_, counted_ + std::int64_t{distance(timers_[i])} * kClocksPerCount);
    }
  }
}

std::int64_t I80186Peripherals::timer_period(std::size_t index) const {
  const Timer& timer = timers_[index];
  if ((timer.control & kTimerEnable) == 0 || (index != 2 && (timer.control & kTimerExternal) != 0)) {
    return 0;
  }
  const auto counts = [](std::uint16_t maximum) {
    return maximum == 0 ? std::int64_t{0x10000} : std::int64_t{maximum};
  };
  std::int64_t total = counts(timer.maximum_a);
  if ((timer.control & kTimerAlternate) != 0) {
    total += counts(timer.maximum_b);
  }
  if (index != 2 && (timer.control & kTimerPrescaled) != 0) {
    return total * timer_period(2);
  }
  return total * kClocksPerCount;
}

// ---- interrupts ----

std::uint8_t I80186Peripherals::control_of(int source) const {
  if (source == kSourceTimer) {
    return timer_interrupt_control_;
  }
  if (source < kSourcePin0) {
    return dma_interrupt_controls_[static_cast<std::size_t>(source - kSourceDma0)];
  }
  return pin_controls_[static_cast<std::size_t>(source - kSourcePin0)];
}

bool I80186Peripherals::pending(int source) const {
  if (source == kSourceTimer) {
    return timer_status_ != 0;
  }
  if (source < kSourcePin0) {
    return dma_pending_[static_cast<std::size_t>(source - kSourceDma0)];
  }
  const auto pin = static_cast<std::size_t>(source - kSourcePin0);
  if (pin >= 2 && (pin_controls_[pin - 2] & kCascaded) != 0) {
    return false; // the pin is INTA for the controller on INT0 or INT1
  }
  return pins_[pin] && ((pin_controls_[pin] & kLevelTriggered) != 0 || pin_latched_[pin]);
}

void I80186Peripherals::set_interrupt_pin(std::size_t pin, bool level) {
  if (pins_[pin] == level) {
    return;
  }
  pins_[pin] = level;
  pin_latched_[pin] = level; // a request has to stay until it is acknowledged, even one that an edge made
  choose_interrupt();
}

// The highest request that is allowed: priority by priority, and in one, timers, DMA and pins in that order. One in
// service holds back those of its own priority that come after it, and all lower ones.
void I80186Peripherals::choose_interrupt() {
  requested_vector_ = -1;
  for (int priority = 0; priority <= priority_mask_; ++priority) {
    for (int source = kSourceTimer; source <= kSourcePin3; ++source) {
      const std::uint8_t control = control_of(source);
      if ((control & (kPriorityBits | kMasked)) != priority) {
        continue;
      }
      const bool nests = source >= kSourcePin0 && (control & kFullyNested) != 0;
      const bool in_service = (in_service_ & service_bit(source)) != 0;
      if (in_service && !nests) {
        return;
      }
      if (pending(source)) {
        requested_source_ = source;
        if (source == kSourceTimer) {
          const std::size_t timer = (timer_status_ & 1) != 0 ? 0 : (timer_status_ & 2) != 0 ? 1 : 2;
          requested_vector_ = kTimerVectors[timer];
        } else if (source < kSourcePin0) {
          requested_vector_ = kFirstDmaVector + source - kSourceDma0;
        } else {
          requested_vector_ = kFirstPinVector + source - kSourcePin0;
        }
        return;
      }
      if (in_service) {
        return;
      }
    }
  }
}

I80186Peripherals::Acknowledged I80186Peripherals::acknowledge() {
  constexpr std::uint8_t kSpurious = 0x0F;
  if (requested_vector_ < 0) {
    return {kSpurious, -1};
  }
  Acknowledged result{static_cast<std::uint8_t>(requested_vector_), -1};
  const int source = requested_source_;
  in_service_ |= service_bit(source);
  if (source == kSourceTimer) {
    for (std::size_t timer = 0; timer < kTimers; ++timer) {
      if (kTimerVectors[timer] == result.vector) {
        timer_status_ &= static_cast<std::uint8_t>(~(1U << timer));
      }
    }
  } else if (source < kSourcePin0) {
    dma_pending_[static_cast<std::size_t>(source - kSourceDma0)] = false;
  } else {
    const auto pin = static_cast<std::size_t>(source - kSourcePin0);
    pin_latched_[pin] = false;
    if (pin < 2 && (pin_controls_[pin] & kCascaded) != 0) {
      result.cascade = static_cast<int>(pin);
    }
  }
  choose_interrupt();
  return result;
}

void I80186Peripherals::end_of_interrupt(std::uint16_t value) {
  if ((value & kNonSpecific) != 0) {
    for (int priority = 0; priority <= kPriorityBits; ++priority) {
      for (int source = kSourceTimer; source <= kSourcePin3; ++source) {
        if ((control_of(source) & kPriorityBits) == priority && (in_service_ & service_bit(source)) != 0) {
          in_service_ &= static_cast<std::uint8_t>(~service_bit(source));
          return;
        }
      }
    }
    return;
  }
  const int vector = value & 0x1F;
  int source = -1;
  if (std::ranges::find(kTimerVectors, vector) != kTimerVectors.end()) {
    source = kSourceTimer;
  } else if (vector >= kFirstDmaVector && vector <= kFirstPinVector + 3) {
    source = vector - kFirstDmaVector + kSourceDma0;
  }
  if (source >= 0) {
    in_service_ &= static_cast<std::uint8_t>(~service_bit(source));
  }
}

std::uint16_t I80186Peripherals::read_masks() const {
  std::uint16_t value = 0;
  for (int source = kSourceTimer; source <= kSourcePin3; ++source) {
    if ((control_of(source) & kMasked) != 0) {
      value |= service_bit(source);
    }
  }
  return value;
}

void I80186Peripherals::write_masks(std::uint16_t value) {
  const auto apply = [value](std::uint8_t& control, int source) {
    const bool masked = (value & service_bit(source)) != 0;
    control = static_cast<std::uint8_t>((control & ~kMasked) | (masked ? kMasked : 0));
  };
  apply(timer_interrupt_control_, kSourceTimer);
  for (std::size_t i = 0; i < 2; ++i) {
    apply(dma_interrupt_controls_[i], kSourceDma0 + static_cast<int>(i));
  }
  for (std::size_t i = 0; i < 4; ++i) {
    apply(pin_controls_[i], kSourcePin0 + static_cast<int>(i));
  }
}

std::uint16_t I80186Peripherals::requests() const {
  std::uint16_t value = 0;
  for (int source = kSourceTimer; source <= kSourcePin3; ++source) {
    if (pending(source)) {
      value |= service_bit(source);
    }
  }
  return value;
}

// ---- DMA ----

bool I80186Peripherals::due(const Channel& channel) const {
  if ((channel.control & kDmaStart) == 0) {
    return false;
  }
  if ((channel.control & kDmaTimerRequest) != 0) {
    return channel.timer_request;
  }
  return (channel.control & kDmaSynchronised) == 0 || channel.request;
}

int I80186Peripherals::due_channel() const {
  const bool first = due(channels_[0]);
  const bool second = due(channels_[1]);
  if (first && second) {
    const int high0 = channels_[0].control & kDmaPriority;
    const int high1 = channels_[1].control & kDmaPriority;
    if (high0 != high1) {
      return high0 != 0 ? 0 : 1;
    }
    return 1 - last_channel_;
  }
  return first ? 0 : second ? 1 : -1;
}

void I80186Peripherals::set_dma_request(std::size_t channel, bool level) { channels_[channel].request = level; }

void I80186Peripherals::finish_transfer(std::size_t index, int size) {
  Channel& channel = channels_[index];
  // An address with both of its bits set, or neither, stays.
  const auto moved = [size, &channel](std::uint32_t address, std::uint16_t down, std::uint16_t up) {
    const bool goes_down = (channel.control & down) != 0;
    const bool goes_up = (channel.control & up) != 0;
    if (goes_down == goes_up) {
      return address;
    }
    const auto change = static_cast<std::uint32_t>(size);
    return (goes_up ? address + change : address - change) & kAddressMask;
  };
  channel.source = moved(channel.source, kDmaSourceDown, kDmaSourceUp);
  channel.destination = moved(channel.destination, kDmaDestinationDown, kDmaDestinationUp);
  --channel.count;
  if (channel.count != 0) {
    return;
  }
  if ((channel.control & kDmaStopAtZero) != 0 || (channel.control & (kDmaSynchronised | kDmaTimerRequest)) == 0) {
    channel.control &= static_cast<std::uint16_t>(~kDmaStart);
    plan();
  }
  if ((channel.control & kDmaInterruptAtZero) != 0) {
    dma_pending_[index] = true;
    choose_interrupt();
  }
}

// ---- registers ----

std::uint16_t I80186Peripherals::peek(int offset) const {
  offset &= 0xFE;
  if (offset >= kTimer0 && offset < kTimer2 + 8) {
    const Timer& timer = timers_[static_cast<std::size_t>((offset - kTimer0) / 8)];
    switch (offset & 6) {
    case 0:
      return timer.count;
    case 2:
      return timer.maximum_a;
    case 4:
      return timer.maximum_b;
    default:
      return timer.control;
    }
  }
  if (offset >= kChipSelects && offset < kChipSelects + 10) {
    return chip_selects_[static_cast<std::size_t>((offset - kChipSelects) / 2)];
  }
  if (offset >= kDma0 && offset < kDma1 + 0x10) {
    const Channel& channel = channels_[static_cast<std::size_t>((offset - kDma0) / 0x10)];
    switch (offset & 0x0E) {
    case 0x0:
      return static_cast<std::uint16_t>(channel.source);
    case 0x2:
      return static_cast<std::uint16_t>(channel.source >> 16);
    case 0x4:
      return static_cast<std::uint16_t>(channel.destination);
    case 0x6:
      return static_cast<std::uint16_t>(channel.destination >> 16);
    case 0x8:
      return channel.count;
    case 0xA:
      return channel.control;
    default:
      return 0;
    }
  }
  switch (offset) {
  case kPoll:
  case kPollStatus:
    return requested_vector_ >= 0 ? static_cast<std::uint16_t>(kPollPending | requested_vector_) : std::uint16_t{0};
  case kMask:
    return read_masks();
  case kPriorityMask:
    return priority_mask_;
  case kInService:
    return in_service_;
  case kRequest:
    return requests();
  case kInterruptStatus:
    return timer_status_;
  case kTimerControl:
    return timer_interrupt_control_;
  case kDma0Control:
  case kDma1Control:
    return dma_interrupt_controls_[static_cast<std::size_t>((offset - kDma0Control) / 2)];
  case kRelocation:
    return relocation_;
  default:
    break;
  }
  if (offset >= kInt0Control && offset <= kInt3Control) {
    return pin_controls_[static_cast<std::size_t>((offset - kInt0Control) / 2)];
  }
  return 0;
}

std::uint16_t I80186Peripherals::read(int offset) {
  const std::uint16_t value = peek(offset);
  if ((offset & 0xFE) == kPoll && requested_vector_ >= 0) {
    (void)acknowledge(); // polling takes the interrupt as an acknowledge cycle would
  }
  return value;
}

void I80186Peripherals::write(int offset, std::uint16_t value) {
  offset &= 0xFE;
  const auto word = static_cast<std::uint32_t>(value);
  if (offset >= kTimer0 && offset < kTimer2 + 8) {
    const auto index = static_cast<std::size_t>((offset - kTimer0) / 8);
    Timer& timer = timers_[index];
    switch (offset & 6) {
    case 0:
      timer.count = value;
      break;
    case 2:
      timer.maximum_a = value;
      break;
    case 4:
      timer.maximum_b = value;
      break;
    default:
      write_timer_mode(index, value);
      break;
    }
    plan();
    return;
  }
  if (offset >= kChipSelects && offset < kChipSelects + 10) {
    const auto index = static_cast<std::size_t>((offset - kChipSelects) / 2);
    chip_selects_[index] = static_cast<std::uint16_t>(value | kChipSelectOnes[index]);
    return;
  }
  if (offset >= kDma0 && offset < kDma1 + 0x10) {
    Channel& channel = channels_[static_cast<std::size_t>((offset - kDma0) / 0x10)];
    switch (offset & 0x0E) {
    case 0x0:
      channel.source = (channel.source & 0xF0000) | word;
      break;
    case 0x2:
      channel.source = (channel.source & 0x0FFFF) | (word & 0xF) << 16;
      break;
    case 0x4:
      channel.destination = (channel.destination & 0xF0000) | word;
      break;
    case 0x6:
      channel.destination = (channel.destination & 0x0FFFF) | (word & 0xF) << 16;
      break;
    case 0x8:
      channel.count = value;
      break;
    case 0xA:
      if ((value & kDmaChange) == 0) {
        value = static_cast<std::uint16_t>((value & ~kDmaStart) | (channel.control & kDmaStart));
      }
      channel.control = static_cast<std::uint16_t>(value & ~kDmaChange);
      channel.timer_request = false;
      plan();
      break;
    default:
      break;
    }
    return;
  }
  const auto byte = static_cast<std::uint8_t>(value);
  switch (offset) {
  case kEndOfInterrupt:
    end_of_interrupt(value);
    break;
  case kMask:
    write_masks(value);
    break;
  case kPriorityMask:
    priority_mask_ = byte & kPriorityBits;
    break;
  case kInService:
    in_service_ = byte & 0xFD;
    break;
  case kRequest: // only the DMA channels' bits can be written
    dma_pending_ = {(value & 0x04) != 0, (value & 0x08) != 0};
    break;
  case kInterruptStatus:
    timer_status_ = byte & 7;
    break;
  case kTimerControl:
    timer_interrupt_control_ = byte & 0x0F;
    break;
  case kDma0Control:
  case kDma1Control:
    dma_interrupt_controls_[static_cast<std::size_t>((offset - kDma0Control) / 2)] = byte & 0x0F;
    break;
  case kRelocation:
    relocation_ = value;
    break;
  default:
    if (offset >= kInt0Control && offset <= kInt3Control) {
      const auto pin = static_cast<std::size_t>((offset - kInt0Control) / 2);
      pin_controls_[pin] = byte & (pin < 2 ? 0x7F : 0x1F); // only INT0 and INT1 can be cascaded
    }
    break;
  }
  choose_interrupt();
}

void I80186Peripherals::sync_state(emu::StateArchive& archive) {
  archive.section("I80186Peripherals", 1, [&] {
    for (Timer& timer : timers_) {
      archive.sync("count", timer.count);
      archive.sync("maximum_a", timer.maximum_a);
      archive.sync("maximum_b", timer.maximum_b);
      archive.sync("timer_control", timer.control);
      archive.sync("input", timer.input);
      archive.sync("triggered", timer.triggered);
    }
    for (Channel& channel : channels_) {
      archive.sync("source", channel.source);
      archive.sync("destination", channel.destination);
      archive.sync("transfers", channel.count);
      archive.sync("dma_control", channel.control);
      archive.sync("request", channel.request);
      archive.sync("timer_request", channel.timer_request);
    }
    archive.sync_array("chip_selects", std::span(chip_selects_));
    archive.sync("relocation", relocation_);
    archive.sync("counted", counted_);
    archive.sync("last_channel", last_channel_);
    archive.sync_array("pin_controls", std::span(pin_controls_));
    archive.sync_array("pins", std::span(pins_));
    archive.sync_array("pin_latched", std::span(pin_latched_));
    archive.sync("timer_interrupt_control", timer_interrupt_control_);
    archive.sync_array("dma_interrupt_controls", std::span(dma_interrupt_controls_));
    archive.sync("timer_status", timer_status_);
    archive.sync_array("dma_pending", std::span(dma_pending_));
    archive.sync("priority_mask", priority_mask_);
    archive.sync("in_service", in_service_);
  });
  if (archive.is_reading()) {
    choose_interrupt();
    plan();
  }
}

} // namespace vitrine::devices
