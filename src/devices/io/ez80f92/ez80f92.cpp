// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ez80f92/ez80f92.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max() / 4;
constexpr std::int64_t kCrystalHz = 32'768;

constexpr std::uint8_t kTimerInterrupt = 0x80;
constexpr std::uint8_t kTimerInterruptEnable = 0x40;
constexpr std::uint8_t kTimerContinuous = 0x10;
constexpr std::uint8_t kTimerRestart = 0x02;
constexpr std::uint8_t kTimerEnable = 0x01;
// From the counter's end to the interrupt, as measured on a real one (the Agon emulator fab-agon-emulator notes it).
constexpr int kTimerLatency = 5;

constexpr std::uint8_t kSpiInterruptEnable = 0x80;
constexpr std::uint8_t kSpiEnable = 0x20;
constexpr std::uint8_t kSpiMaster = 0x10;
constexpr std::uint8_t kSpiDone = 0x80;
constexpr std::uint8_t kSpiCollision = 0x40;

constexpr std::uint8_t kI2cInterruptEnable = 0x80;
constexpr std::uint8_t kI2cEnable = 0x40;
constexpr std::uint8_t kI2cStart = 0x20;
constexpr std::uint8_t kI2cStop = 0x10;
constexpr std::uint8_t kI2cInterrupt = 0x08;
constexpr std::uint8_t kI2cIdle = 0xF8;

constexpr std::uint8_t kWatchdogEnable = 0x80;
constexpr std::uint8_t kWatchdogNmi = 0x40;
constexpr std::uint8_t kWatchdogExpired = 0x20;
constexpr std::array<std::int64_t, 4> kWatchdogPeriods{1 << 27, 1 << 25, 1 << 22, 1 << 18};

constexpr int kSpiVector = 0x1E;
constexpr std::array<int, 3> kPortVectors{0x30, 0x40, 0x50};

} // namespace

std::int64_t Ez80F92::Timer::next() const {
  if (due != 0) {
    return due;
  }
  if (!on()) {
    return kNever;
  }
  return static_cast<std::int64_t>(counter == 0 ? 0x10000 : counter) * divider() - step;
}

void Ez80F92::Timer::run(std::int64_t clocks) {
  if (due != 0) {
    if (clocks >= due) {
      control |= kTimerInterrupt;
      due = 0;
    } else {
      due -= static_cast<int>(clocks);
    }
  }
  if (!on()) {
    return;
  }
  const std::int64_t total = step + clocks;
  std::int64_t ticks = total / divider();
  step = static_cast<int>(total % divider());
  while (ticks > 0) {
    const std::int64_t left = counter == 0 ? 0x10000 : counter;
    if (ticks < left) {
      counter = static_cast<std::uint32_t>(left - ticks);
      return;
    }
    ticks -= left;
    const std::int64_t since = ticks * divider() + step;
    if (since >= kTimerLatency) {
      control |= kTimerInterrupt;
    } else if (due == 0) {
      due = kTimerLatency - static_cast<int>(since);
    }
    if ((control & kTimerContinuous) == 0) {
      control &= static_cast<std::uint8_t>(~(kTimerEnable | kTimerRestart));
      counter = 0;
      step = 0;
      return;
    }
    counter = reload;
  }
}

// Pins that ask for an interrupt: those of an edge until it is acknowledged, those of a level while it lasts.
std::uint8_t Ez80F92::PortState::interrupts() const {
  const int level_mode = alternate2 & alternate1 & ~direction;
  return static_cast<std::uint8_t>(edges | (level_mode & ~(levels ^ output)));
}

void Ez80F92::reset(bool by_watchdog) {
  timers_ = {};
  timer_inputs_ = 0;
  for (PortState& port : ports_) {
    port = {.outside = port.outside, .levels = port.outside};
  }
  for (Ins8250& serial : serial_) {
    serial.reset();
    serial.write(3, 0x80);
    serial.write(0, 2);
    serial.write(1, 0);
    serial.write(3, 0);
  }
  spi_divisor_ = 2;
  spi_control_ = 0x04;
  spi_status_ = 0;
  spi_received_ = spi_sent_ = 0;
  spi_shift_ = 0xFF;
  spi_clocks_ = 0;
  spi_started_ = false;
  i2c_control_ = i2c_data_ = i2c_address_ = i2c_extended_ = 0;
  i2c_status_ = kI2cIdle;
  watchdog_control_ = by_watchdog ? kWatchdogExpired : 0;
  watchdog_count_ = 0;
  watchdog_running_ = watchdog_half_ = false;
  watchdog_event_ = Watchdog::kNothing;
  waiting_ = 0;
  update();
}

std::uint8_t Ez80F92::read(int address) {
  catch_up();
  std::uint8_t value = 0;
  if (address <= 0x91) {
    Timer& timer = timers_[static_cast<std::size_t>((address - 0x80) / 3)];
    switch ((address - 0x80) % 3) {
    case 0:
      value = timer.control;
      timer.control &= static_cast<std::uint8_t>(~kTimerInterrupt);
      break;
    case 1:
      timer.high = static_cast<std::uint8_t>(timer.counter >> 8);
      value = static_cast<std::uint8_t>(timer.counter);
      break;
    default:
      value = timer.high;
      break;
    }
  } else if (address == 0x92) {
    value = timer_inputs_;
  } else if (address == 0x93) {
    value = watchdog_control_;
  } else if (address >= 0x9A && address <= 0xA5) {
    const PortState& port = ports_[static_cast<std::size_t>((address - 0x9A) / 4)];
    switch ((address - 0x9A) % 4) {
    case 0:
      value = port.levels;
      break;
    case 1:
      value = port.direction;
      break;
    case 2:
      value = port.alternate1;
      break;
    default:
      value = port.alternate2;
      break;
    }
  } else if (address >= 0xC0 && address <= 0xC7) {
    value = serial_[0].read(address & 7);
  } else if (address >= 0xD0 && address <= 0xD7) {
    value = serial_[1].read(address & 7);
  } else {
    switch (address) {
    case 0xB8:
      value = static_cast<std::uint8_t>(spi_divisor_);
      break;
    case 0xB9:
      value = static_cast<std::uint8_t>(spi_divisor_ >> 8);
      break;
    case 0xBA:
      value = spi_control_;
      break;
    case 0xBB:
      value = spi_status_;
      break;
    case 0xBC:
      value = spi_received_;
      spi_status_ &= static_cast<std::uint8_t>(~(kSpiDone | kSpiCollision));
      break;
    case 0xC8:
      value = i2c_address_;
      break;
    case 0xC9:
      value = i2c_extended_;
      break;
    case 0xCA:
      value = i2c_data_;
      break;
    case 0xCB:
      value = i2c_control_;
      break;
    case 0xCC:
      value = i2c_status_;
      break;
    default:
      break;
    }
  }
  update();
  return value;
}

void Ez80F92::write(int address, std::uint8_t value) {
  catch_up();
  if (address <= 0x91) {
    Timer& timer = timers_[static_cast<std::size_t>((address - 0x80) / 3)];
    switch ((address - 0x80) % 3) {
    case 0: {
      const bool was_on = timer.on();
      timer.control = value;
      if (timer.on() && (value & kTimerRestart) != 0) {
        timer.counter = timer.reload;
        timer.step = 0;
        timer.control &= static_cast<std::uint8_t>(~kTimerRestart);
      } else if (!was_on) {
        timer.step = 0;
      }
      timer.step %= timer.divider();
      break;
    }
    case 1:
      timer.reload = static_cast<std::uint16_t>((timer.reload & 0xFF00) | value);
      break;
    default:
      timer.reload = static_cast<std::uint16_t>((timer.reload & 0x00FF) | value << 8);
      break;
    }
  } else if (address == 0x92) {
    timer_inputs_ = value;
  } else if (address == 0x93) {
    write_watchdog(value);
  } else if (address == 0x94) {
    if (watchdog_half_ && value == 0x5A) {
      watchdog_count_ = 0;
      watchdog_running_ = (watchdog_control_ & kWatchdogEnable) != 0;
    }
    watchdog_half_ = value == 0xA5;
  } else if (address >= 0x9A && address <= 0xA5) {
    PortState& port = ports_[static_cast<std::size_t>((address - 0x9A) / 4)];
    const auto change = [&](std::uint8_t& mode) {
      port.edges &= static_cast<std::uint8_t>(~(mode ^ value)); // a pin's new mode has seen no edge yet
      mode = value;
    };
    switch ((address - 0x9A) % 4) {
    case 0:
      write_port(port, value);
      break;
    case 1:
      change(port.direction);
      break;
    case 2:
      change(port.alternate1);
      break;
    default:
      change(port.alternate2);
      break;
    }
    const auto outputs = driven(static_cast<Port>(&port - ports_.data()));
    change_levels(port, static_cast<std::uint8_t>((port.outside & ~outputs) | (port.output & outputs)));
  } else if (address >= 0xC0 && address <= 0xC7) {
    serial_[0].write(address & 7, value);
  } else if (address >= 0xD0 && address <= 0xD7) {
    serial_[1].write(address & 7, value);
  } else {
    switch (address) {
    case 0xB8:
      spi_divisor_ = static_cast<std::uint16_t>((spi_divisor_ & 0xFF00) | value);
      break;
    case 0xB9:
      spi_divisor_ = static_cast<std::uint16_t>((spi_divisor_ & 0x00FF) | value << 8);
      break;
    case 0xBA:
      spi_control_ = value;
      break;
    case 0xBC:
      if (spi_clocks_ > 0) {
        spi_status_ |= kSpiCollision;
      } else if ((spi_control_ & (kSpiEnable | kSpiMaster)) == (kSpiEnable | kSpiMaster)) {
        spi_status_ &= static_cast<std::uint8_t>(~kSpiDone);
        spi_sent_ = value;
        spi_shift_ = 0xFF;
        spi_started_ = true;
        spi_clocks_ = 16LL * std::max<int>(spi_divisor_, 3); // eight bits; the slave gets three clocks at least
      }
      break;
    case 0xC8:
      i2c_address_ = value;
      break;
    case 0xC9:
      i2c_extended_ = value;
      break;
    case 0xCA:
      i2c_data_ = value;
      break;
    case 0xCB: { // nothing is on the bus: a start goes out, and no address is answered
      const bool sent_start = i2c_status_ == 0x08;
      const bool go_on = (i2c_control_ & kI2cInterrupt) != 0 && (value & kI2cInterrupt) == 0;
      i2c_control_ = static_cast<std::uint8_t>((value & 0xFC) & ~kI2cStop);
      if ((value & kI2cStop) != 0) {
        i2c_status_ = kI2cIdle;
        i2c_control_ &= static_cast<std::uint8_t>(~kI2cInterrupt);
      } else if ((value & kI2cEnable) != 0 && (value & kI2cStart) != 0) {
        i2c_status_ = 0x08;
        i2c_control_ = static_cast<std::uint8_t>((i2c_control_ | kI2cInterrupt) & ~kI2cStart);
      } else if (go_on && sent_start) {
        i2c_status_ = (i2c_data_ & 1) != 0 ? 0x48 : 0x20;
        i2c_control_ |= kI2cInterrupt;
      }
      break;
    }
    case 0xCD:
      i2c_control_ = 0;
      i2c_status_ = kI2cIdle;
      break;
    default:
      break;
    }
  }
  update();
}

void Ez80F92::catch_up() {
  const std::int64_t clocks = waiting_;
  waiting_ = 0;
  if (clocks == 0) {
    return;
  }
  for (Timer& timer : timers_) {
    timer.run(clocks);
  }
  for (Ins8250& serial : serial_) {
    serial.clock(clocks);
  }
  if (spi_clocks_ > 0) {
    spi_clocks_ -= clocks;
    if (spi_clocks_ <= 0) {
      spi_clocks_ = 0;
      spi_received_ = spi_shift_;
      spi_status_ |= kSpiDone;
    }
  }
  run_watchdog(clocks);
  update();
}

void Ez80F92::update() {
  std::int64_t next = kNever;
  for (const Timer& timer : timers_) {
    next = std::min(next, timer.next());
  }
  for (const Ins8250& serial : serial_) {
    next = std::min(next, serial.next_event());
  }
  if (spi_clocks_ > 0) {
    next = std::min(next, spi_clocks_);
  }
  until_ = std::max<std::int64_t>(1, std::min(next, watchdog_next()));

  vector_ = -1;
  for (int i = 0; i < kTimers; ++i) {
    constexpr int kBoth = kTimerInterrupt | kTimerInterruptEnable;
    if ((timers_[static_cast<std::size_t>(i)].control & kBoth) == kBoth) {
      vector_ = 0x0A + 2 * i;
      return;
    }
  }
  for (int i = 0; i < 2; ++i) {
    if (serial_[static_cast<std::size_t>(i)].interrupt()) {
      vector_ = 0x18 + 2 * i;
      return;
    }
  }
  if ((i2c_control_ & (kI2cInterruptEnable | kI2cInterrupt)) == (kI2cInterruptEnable | kI2cInterrupt)) {
    vector_ = 0x1C;
    return;
  }
  if ((spi_control_ & kSpiInterruptEnable) != 0 && (spi_status_ & kSpiDone) != 0) {
    vector_ = kSpiVector;
    return;
  }
  for (std::size_t port = 0; port < ports_.size(); ++port) {
    const std::uint8_t pins = ports_[port].interrupts();
    for (int pin = 0; pin < 8; ++pin) {
      if ((pins & 1 << pin) != 0) {
        vector_ = kPortVectors[port] + 2 * pin;
        return;
      }
    }
  }
}

std::uint8_t Ez80F92::driven(Port port) const {
  const PortState& p = ports_[port];
  // Modes 0 and 1; and the open ones: 5 and 6 let go, 4 and 7 drive.
  const int plain = ~p.alternate2 & ~p.alternate1 & ~p.direction;
  const int open_drain = ~p.alternate2 & p.alternate1 & ~p.direction & ~p.output;
  const int open_source = ~p.alternate2 & p.alternate1 & p.direction & p.output;
  return static_cast<std::uint8_t>(plain | open_drain | open_source);
}

void Ez80F92::write_port(PortState& port, std::uint8_t value) {
  // In the edge modes a 1 acknowledges the interrupt.
  const int edge_mode = port.alternate2 & (port.alternate1 & port.direction | ~port.alternate1 & ~port.direction);
  port.edges &= static_cast<std::uint8_t>(~(value & edge_mode));
  port.output = value;
}

void Ez80F92::change_levels(PortState& port, std::uint8_t levels) {
  const int changed = port.levels ^ levels;
  const int both = port.alternate2 & ~port.alternate1 & ~port.direction & port.output;
  const int one = port.alternate2 & port.alternate1 & port.direction;
  port.edges |= static_cast<std::uint8_t>(changed & (both | (one & ~(levels ^ port.output))));
  port.levels = levels;
}

void Ez80F92::set_pins(Port port, std::uint8_t levels) {
  const std::uint8_t outputs = driven(port);
  PortState& state = ports_[port];
  state.outside = levels;
  const auto now = static_cast<std::uint8_t>((levels & ~outputs) | (state.output & outputs));
  if (now != state.levels) {
    change_levels(state, now);
    update();
  }
}

void Ez80F92::set_pin(Port port, int pin, bool level) {
  const int bit = 1 << pin;
  set_pins(port, static_cast<std::uint8_t>(level ? ports_[port].outside | bit : ports_[port].outside & ~bit));
}

bool Ez80F92::take_sent(int port, std::uint8_t& value) { return serial_[port].take_sent(value); }

void Ez80F92::receive(int port, std::uint8_t value) {
  catch_up();
  serial_[port].receive(value);
  update();
}

void Ez80F92::set_clear_to_send(int port, bool on) {
  catch_up();
  serial_[port].set_modem_inputs({.clear_to_send = on});
  set_pin(port == 0 ? kPortD : kPortC, 3, !on);
  update();
}

bool Ez80F92::take_spi(std::uint8_t& value) {
  value = spi_sent_;
  return std::exchange(spi_started_, false);
}

void Ez80F92::write_watchdog(std::uint8_t value) {
  const std::uint8_t before = watchdog_control_;
  // Only a reset stops it.
  watchdog_control_ =
      static_cast<std::uint8_t>((before & (kWatchdogEnable | kWatchdogExpired)) | (value & (kWatchdogEnable | 0x5B)));
  if ((before & kWatchdogEnable) == 0 && (watchdog_control_ & kWatchdogEnable) != 0) {
    watchdog_running_ = true;
  }
  if (((before ^ watchdog_control_) & (kWatchdogEnable | 0x1B)) != 0) {
    watchdog_count_ = 0;
    watchdog_half_ = false;
  }
}

std::int64_t Ez80F92::watchdog_next() const {
  if (!watchdog_running_ || (watchdog_control_ & 0x10) != 0) { // two of the clock's four choices are reserved
    return kNever;
  }
  const std::int64_t left = kWatchdogPeriods[watchdog_control_ & 3] - watchdog_count_;
  return (watchdog_control_ & 0x08) == 0 ? left : (left * clock_hz_ - crystal_ + kCrystalHz - 1) / kCrystalHz;
}

void Ez80F92::run_watchdog(std::int64_t clocks) {
  const std::int64_t phase = crystal_ + clocks * kCrystalHz;
  crystal_ = phase % clock_hz_;
  if (!watchdog_running_ || (watchdog_control_ & 0x10) != 0) {
    return;
  }
  watchdog_count_ += (watchdog_control_ & 0x08) == 0 ? clocks : phase / clock_hz_;
  if (watchdog_count_ >= kWatchdogPeriods[watchdog_control_ & 3]) {
    watchdog_control_ |= kWatchdogExpired;
    watchdog_running_ = watchdog_half_ = false;
    watchdog_event_ = (watchdog_control_ & kWatchdogNmi) != 0 ? Watchdog::kNmi : Watchdog::kReset;
  }
}

Ez80F92::Watchdog Ez80F92::take_watchdog() { return std::exchange(watchdog_event_, Watchdog::kNothing); }

void Ez80F92::sync_state(emu::StateArchive& archive) {
  archive.section("ez80f92", 1, [&] {
    archive.sync("waiting", waiting_);
    for (Timer& timer : timers_) {
      archive.section("timer", 1, [&] {
        archive.sync("control", timer.control);
        archive.sync("reload", timer.reload);
        archive.sync("counter", timer.counter);
        archive.sync("high", timer.high);
        archive.sync("step", timer.step);
        archive.sync("due", timer.due);
      });
    }
    archive.sync("timer_inputs", timer_inputs_);
    for (PortState& port : ports_) {
      archive.section("port", 1, [&] {
        archive.sync("outside", port.outside);
        archive.sync("levels", port.levels);
        archive.sync("output", port.output);
        archive.sync("direction", port.direction);
        archive.sync("alternate1", port.alternate1);
        archive.sync("alternate2", port.alternate2);
        archive.sync("edges", port.edges);
      });
    }
    for (Ins8250& serial : serial_) {
      serial.sync_state(archive);
    }
    archive.sync("spi_divisor", spi_divisor_);
    archive.sync("spi_control", spi_control_);
    archive.sync("spi_status", spi_status_);
    archive.sync("spi_received", spi_received_);
    archive.sync("spi_sent", spi_sent_);
    archive.sync("spi_shift", spi_shift_);
    archive.sync("spi_clocks", spi_clocks_);
    archive.sync("spi_started", spi_started_);
    archive.sync("i2c_control", i2c_control_);
    archive.sync("i2c_status", i2c_status_);
    archive.sync("i2c_data", i2c_data_);
    archive.sync("i2c_address", i2c_address_);
    archive.sync("i2c_extended", i2c_extended_);
    archive.sync("watchdog_control", watchdog_control_);
    archive.sync("watchdog_count", watchdog_count_);
    archive.sync("crystal", crystal_);
    archive.sync("watchdog_running", watchdog_running_);
    archive.sync("watchdog_half", watchdog_half_);
    archive.sync("watchdog_event", watchdog_event_);
  });
  update();
}

} // namespace vitrine::devices
