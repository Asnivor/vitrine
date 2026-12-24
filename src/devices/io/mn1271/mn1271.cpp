// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The registers are those of Enri's notes on the JR-200 (cmpslv3.stars.ne.jp); what they do was checked against what
// the machine's ROM and programs expect of them. See the README.

#include "devices/io/mn1271/mn1271.h"

#include <algorithm>
#include <limits>
#include <string>

namespace vitrine::devices {
namespace {

enum Register : int {
  kPortDirection = 0x00, // and the port's data behind it, for each of the four
  kInterruptMode = 0x08,
  kInterruptData = 0x09,
  kEdgeFlags = 0x0A,
  kSerialMode = 0x0B,
  kSerialControl = 0x0C,
  kSerialData = 0x0D,
  kTimers = 0x0E,
  kInterruptStatus1 = 0x1C,
  kInterruptStatus2 = 0x1D,
  kInterruptEnable1 = 0x1E,
  kInterruptEnable2 = 0x1F,
};
constexpr int kRegisters = 0x20;

// Where each timer's control register is; its count follows, of one byte or of two.
constexpr std::array<int, Mn1271::kTimerCount> kTimerBase = {0x0E, 0x10, 0x12, 0x14, 0x16, 0x19};

constexpr std::uint8_t kUnderflowed = 0x20; // of a timer's control register
constexpr std::uint8_t kCountEnable = 0x01; // timers A and B
constexpr std::uint8_t kWaveOutput = 0x04;  // the others, which run while their output does
constexpr std::array<int, 4> kDividers = {1, 8, 64, 256};
constexpr std::uint8_t kLongTimerDivides = 0x08; // timers E and F, by 8

constexpr std::uint8_t kInterruptPending = 0x80;
constexpr std::uint8_t kTransmitterEmpty = 0x20;
constexpr std::uint8_t kSerialBusy = 0x08;
constexpr std::uint8_t kSerialErrors = 0x07;
constexpr int kSerialBits = 8;

} // namespace

void Mn1271::reset() {
  const auto levels = interrupt_inputs_;
  std::array<std::uint8_t, kPortCount> pins{};
  for (std::size_t index = 0; index < pins.size(); ++index) {
    pins[index] = ports_[index].pins;
  }
  *this = Mn1271{};
  interrupt_inputs_ = levels;
  for (std::size_t index = 0; index < pins.size(); ++index) {
    ports_[index].pins = pins[index];
  }
}

// ---- the registers ----
int Mn1271::timer_of(int reg) {
  int timer = kTimerCount - 1;
  while (timer > 0 && reg < kTimerBase[static_cast<std::size_t>(timer)]) {
    --timer;
  }
  return timer;
}

std::uint8_t Mn1271::read(int reg) {
  reg &= kRegisters - 1;
  const std::uint8_t value = peek(reg);
  if (reg == kEdgeFlags) {
    edges_ = 0;
  } else if (reg >= kTimers && reg < kInterruptStatus1) {
    const int timer = timer_of(reg);
    if (reg == kTimerBase[static_cast<std::size_t>(timer)]) {
      timers_[static_cast<std::size_t>(timer)].flag = false;
    }
  }
  return value;
}

std::uint8_t Mn1271::peek(int reg) const {
  reg &= kRegisters - 1;
  if (reg < kInterruptMode) {
    const auto index = static_cast<Port>(reg / 2);
    return (reg & 1) != 0 ? port(index) : ports_[index].direction;
  }
  if (reg >= kTimers && reg < kInterruptStatus1) {
    const int number = timer_of(reg);
    const TimerState& timer = timers_[static_cast<std::size_t>(number)];
    const int offset = reg - kTimerBase[static_cast<std::size_t>(number)];
    if (offset == 0) {
      return static_cast<std::uint8_t>(timer.control | (timer.flag ? kUnderflowed : 0));
    }
    const bool high = number >= kTimerE && offset == 1;
    return static_cast<std::uint8_t>(high ? timer.count >> 8 : timer.count);
  }
  const std::uint8_t pending = irq() ? kInterruptPending : std::uint8_t{0};
  switch (reg) {
  case kInterruptMode: return interrupt_mode_;
  case kInterruptData: {
    int value = interrupt_output_;
    for (std::size_t line = 0; line < kInterruptInputs; ++line) {
      value |= interrupt_inputs_[line] ? 0x10 << line : 0;
    }
    return static_cast<std::uint8_t>(value);
  }
  case kEdgeFlags: return edges_;
  case kSerialMode: return serial_mode_;
  case kSerialControl: return serial_status();
  case kSerialData: return 0xFF; // nothing is received
  case kInterruptStatus1: return static_cast<std::uint8_t>(edges_ | pending);
  case kInterruptStatus2: return static_cast<std::uint8_t>(timer_flags() | pending);
  case kInterruptEnable1: return edge_enables_;
  default: return timer_enables_;
  }
}

std::uint8_t Mn1271::serial_status() const {
  int value = serial_control_ & ~(kTransmitterEmpty | kSerialBusy | kSerialErrors);
  value |= data_waiting_ ? 0 : kTransmitterEmpty;
  value |= bits_left_ > 0 ? kSerialBusy : 0;
  return static_cast<std::uint8_t>(value);
}

void Mn1271::write(int reg, std::uint8_t value) {
  reg &= kRegisters - 1;
  if (reg < kInterruptMode) {
    ParallelPort& port = ports_[static_cast<std::size_t>(reg / 2)];
    ((reg & 1) != 0 ? port.output : port.direction) = value;
    return;
  }
  if (reg >= kTimers && reg < kInterruptStatus1) {
    const int timer = timer_of(reg);
    write_timer(timer, reg - kTimerBase[static_cast<std::size_t>(timer)], value);
    return;
  }
  switch (reg) {
  case kInterruptMode: interrupt_mode_ = value; break;
  case kInterruptData: interrupt_output_ = value & 0x07; break;
  case kSerialMode: serial_mode_ = value; break;
  case kSerialControl: serial_control_ = value; break;
  case kSerialData:
    serial_data_ = value;
    data_waiting_ = true;
    break;
  case kInterruptEnable1: edge_enables_ = value; break;
  case kInterruptEnable2: timer_enables_ = value; break;
  default: break;
  }
}

void Mn1271::set_interrupt_input(std::size_t line, bool level) {
  if (interrupt_inputs_[line] == level) {
    return;
  }
  interrupt_inputs_[line] = level;
  const bool rising = ((interrupt_mode_ >> line) & 1) != 0;
  if (level == rising) {
    edges_ = static_cast<std::uint8_t>(edges_ | (1u << line));
  }
}

// ---- the timers ----
int Mn1271::divider(int timer, std::uint8_t control) {
  if (timer >= kTimerE) {
    return (control & kLongTimerDivides) != 0 ? 8 : 1;
  }
  return kDividers[(control >> 3) & 3];
}

bool Mn1271::running(int timer, std::uint8_t control) {
  return (control & (timer <= kTimerB ? kCountEnable : kWaveOutput)) != 0;
}

std::uint8_t Mn1271::timer_flags() const {
  int flags = 0;
  for (std::size_t index = 0; index < timers_.size(); ++index) {
    flags |= timers_[index].flag ? 1 << index : 0;
  }
  return static_cast<std::uint8_t>(flags);
}

// Writing the control register starts the count again; the count's high byte waits for that or for an underflow.
void Mn1271::write_timer(int number, int offset, std::uint8_t value) {
  TimerState& timer = timers_[static_cast<std::size_t>(number)];
  if (offset == 0) {
    timer.control = static_cast<std::uint8_t>(value & ~kUnderflowed);
    timer.count = timer.reload;
    timer.prescaler = 0;
    timer.flag = false;
  } else if (number < kTimerE) {
    timer.reload = value;
    timer.count = value;
  } else if (offset == 1) {
    timer.reload = static_cast<std::uint16_t>((timer.reload & 0x00FF) | (value << 8));
  } else {
    timer.reload = static_cast<std::uint16_t>((timer.reload & 0xFF00) | value);
  }
}

int Mn1271::cycles_to_event() const {
  int cycles = std::numeric_limits<int>::max();
  for (int number = 0; number < kTimerCount; ++number) {
    const TimerState& timer = timers_[static_cast<std::size_t>(number)];
    if (running(number, timer.control)) {
      cycles = std::min(cycles, (timer.count + 1) * divider(number, timer.control) - timer.prescaler);
    }
  }
  return cycles;
}

void Mn1271::run(int cycles) {
  while (cycles > 0) {
    const int step = std::min(cycles, cycles_to_event());
    for (int number = 0; number < kTimerCount; ++number) {
      if (running(number, timers_[static_cast<std::size_t>(number)].control)) {
        run_timer(number, step);
      }
    }
    cycles -= step;
  }
}

// Never further than its underflow.
void Mn1271::run_timer(int number, int cycles) {
  TimerState& timer = timers_[static_cast<std::size_t>(number)];
  const int by = divider(number, timer.control);
  const int counts = (timer.prescaler + cycles) / by;
  timer.prescaler = (timer.prescaler + cycles) % by;
  if (counts <= timer.count) {
    timer.count = static_cast<std::uint16_t>(timer.count - counts);
    return;
  }
  timer.count = timer.reload;
  timer.flag = true;
  timer.wave = !timer.wave;
  if (number == kTimerA) {
    clock_serial();
  }
}

// ---- the serial transmitter ----
// Two underflows of timer A to a bit, the lowest first, inverted on the pin.
void Mn1271::clock_serial() {
  half_bit_ = !half_bit_;
  if (half_bit_) {
    return;
  }
  if (bits_left_ == 0) {
    if (!data_waiting_) {
      return;
    }
    shift_register_ = serial_data_;
    data_waiting_ = false;
    bits_left_ = kSerialBits;
  }
  serial_out_ = (shift_register_ & 1) == 0;
  shift_register_ = static_cast<std::uint8_t>(shift_register_ >> 1);
  --bits_left_;
}

void Mn1271::sync_state(emu::StateArchive& archive) {
  archive.section("MN1271", 1, [&] {
    for (std::size_t index = 0; index < ports_.size(); ++index) {
      const std::string prefix = "port" + std::to_string(index) + "_";
      archive.sync(prefix + "direction", ports_[index].direction);
      archive.sync(prefix + "output", ports_[index].output);
      archive.sync(prefix + "pins", ports_[index].pins);
    }
    for (std::size_t index = 0; index < timers_.size(); ++index) {
      const std::string prefix = "timer" + std::to_string(index) + "_";
      archive.sync(prefix + "control", timers_[index].control);
      archive.sync(prefix + "reload", timers_[index].reload);
      archive.sync(prefix + "count", timers_[index].count);
      archive.sync(prefix + "prescaler", timers_[index].prescaler);
      archive.sync(prefix + "flag", timers_[index].flag);
      archive.sync(prefix + "wave", timers_[index].wave);
    }
    archive.sync("interrupt_mode", interrupt_mode_);
    archive.sync("interrupt_output", interrupt_output_);
    archive.sync("interrupt_input0", interrupt_inputs_[0]);
    archive.sync("interrupt_input1", interrupt_inputs_[1]);
    archive.sync("interrupt_input2", interrupt_inputs_[2]);
    archive.sync("edges", edges_);
    archive.sync("edge_enables", edge_enables_);
    archive.sync("timer_enables", timer_enables_);
    archive.sync("serial_mode", serial_mode_);
    archive.sync("serial_control", serial_control_);
    archive.sync("serial_data", serial_data_);
    archive.sync("shift_register", shift_register_);
    archive.sync("bits_left", bits_left_);
    archive.sync("data_waiting", data_waiting_);
    archive.sync("half_bit", half_bit_);
    archive.sync("serial_out", serial_out_);
  });
}

} // namespace vitrine::devices
