// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc68681/mc68681.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

namespace {

// Bits a second for each value of a CSR's half, in the two sets that ACR's bit 7 chooses between. 0: the timer's or an
// outside clock, which are taken as 9600.
constexpr std::array<std::array<int, 16>, 2> kRates = {{
    {50, 110, 134, 200, 300, 600, 1200, 1050, 2400, 4800, 7200, 9600, 38400, 0, 0, 0},
    {75, 110, 134, 150, 300, 600, 1200, 2000, 2400, 4800, 1800, 9600, 19200, 0, 0, 0},
}};
constexpr int kOtherRate = 9600;

// Command register.
constexpr std::uint8_t kReceiverOn = 0x01;
constexpr std::uint8_t kReceiverOff = 0x02;
constexpr std::uint8_t kSenderOn = 0x04;
constexpr std::uint8_t kSenderOff = 0x08;
enum Order { kNoOrder = 0, kResetModePointer, kResetReceiver, kResetSender, kResetErrors, kResetBreakChange };

// Mode register 1.
constexpr std::uint8_t kInterruptWhenFull = 0x40;
constexpr std::uint8_t kNoParity = 0x10; // bits 4 and 3 are 10

} // namespace

void Mc68681::reset() {
  ports_ = {};
  aux_control_ = 0;
  interrupt_mask_ = 0;
  vector_ = 0x0F;
  input_changes_ = 0;
  output_control_ = 0;
  output_bits_ = 0;
  counting_ = false;
  counter_ready_ = false;
  counter_fraction_ = 0;
}

std::int64_t Mc68681::character_clocks(const Port& port) const {
  const int rate = kRates[(aux_control_ & 0x80) != 0 ? 1 : 0][static_cast<std::size_t>(port.rates & 15)];
  const int data_bits = 5 + (port.mode[0] & 3);
  const int parity = (port.mode[0] & 0x18) == kNoParity ? 0 : 1;
  return clock_hz_ * (1 + data_bits + parity + 1) / (rate != 0 ? rate : kOtherRate);
}

std::int64_t Mc68681::counter_hz() const {
  // ACR bits 6 to 4: the crystal, or a sixteenth of it; the pins and the channels' clocks are taken as the sixteenth
  return ((aux_control_ >> 4) & 7) == 6 ? crystal_hz_ : crystal_hz_ / 16;
}

void Mc68681::start_shift(Port& port, std::int64_t at) {
  if (port.sending && port.holding && !port.shifting) {
    port.shifted = port.held;
    port.holding = false;
    port.shifting = true;
    port.shift_end = at + character_clocks(port);
  }
}

void Mc68681::run_counter(std::int64_t clocks) {
  if (!counting_ && !timer_mode()) {
    return;
  }
  counter_fraction_ += clocks * counter_hz();
  std::int64_t counts = counter_fraction_ / clock_hz_;
  counter_fraction_ %= clock_hz_;
  if (timer_mode()) {
    // a square wave of twice the preset: ready once a cycle
    const std::int64_t period = 2 * std::max<std::int64_t>(preset_, 1);
    const std::int64_t place = count_ + counts;
    if (place >= period) {
      counter_ready_ = true;
    }
    count_ = static_cast<std::uint16_t>(place % period);
    return;
  }
  while (counts > 0) {
    // it counts down to nothing, says so, and goes on from FFFF
    const std::int64_t step = std::min<std::int64_t>(counts, count_ == 0 ? 0x10000 : count_);
    count_ = static_cast<std::uint16_t>(count_ - step);
    counts -= step;
    if (count_ == 0) {
      counter_ready_ = true;
    }
  }
}

void Mc68681::run_to(std::int64_t clock) {
  if (clock <= now_) {
    return;
  }
  for (Port& port : ports_) {
    while (port.shifting && port.shift_end <= clock) {
      port.shifting = false;
      if (looped(port)) {
        store(port, port.shifted); // the receiver need not be on for it
      } else {
        port.sent = port.shifted;
      }
      start_shift(port, port.shift_end);
    }
  }
  run_counter(clock - now_);
  now_ = clock;
}

std::uint8_t Mc68681::status(const Port& port) const {
  int value = 0;
  if (port.fifo_count > 0) {
    value |= kReceiveReady;
  }
  if (port.fifo_count == kFifoSize) {
    value |= kReceiveFull;
  }
  if (port.sending && !port.holding) {
    value |= kSendReady;
  }
  if (port.sending && !port.holding && !port.shifting) {
    value |= kSendEmpty;
  }
  if (port.overrun) {
    value |= kOverrun;
  }
  return static_cast<std::uint8_t>(value);
}

std::uint8_t Mc68681::interrupt_status() const {
  int value = 0;
  for (int channel = 0; channel < 2; ++channel) {
    const Port& port = ports_[static_cast<std::size_t>(channel)];
    const std::uint8_t state = status(port);
    if ((state & kSendReady) != 0) {
      value |= kSendReadyA << (4 * channel);
    }
    if ((state & ((port.mode[0] & kInterruptWhenFull) != 0 ? kReceiveFull : kReceiveReady)) != 0) {
      value |= kReceivedA << (4 * channel);
    }
  }
  if (counter_ready_) {
    value |= kCounterReady;
  }
  if ((input_changes_ & aux_control_ & 0x0F) != 0) {
    value |= kInputChanged;
  }
  return static_cast<std::uint8_t>(value);
}

void Mc68681::command(Port& port, std::uint8_t value) {
  switch ((value >> 4) & 7) {
  case kResetModePointer:
    port.mode_pointer = 0;
    break;
  case kResetReceiver:
    port.receiving = false;
    port.fifo_count = 0;
    port.overrun = false;
    break;
  case kResetSender:
    port.sending = false;
    port.holding = false;
    port.shifting = false;
    break;
  case kResetErrors:
    port.overrun = false;
    break;
  default: // breaks are not sent
    break;
  }
  if ((value & kReceiverOn) != 0) {
    port.receiving = true;
  } else if ((value & kReceiverOff) != 0) {
    port.receiving = false;
  }
  if ((value & kSenderOn) != 0) {
    port.sending = true;
    start_shift(port, now_);
  } else if ((value & kSenderOff) != 0) {
    port.sending = false;
  }
}

std::uint8_t Mc68681::read(int reg) {
  reg &= 15;
  Port& port = ports_[reg >= kSecondChannel && reg < kVector ? std::size_t{1} : std::size_t{0}];
  switch (reg) {
  case kMode:
  case kSecondChannel + kMode: {
    const std::uint8_t value = port.mode[static_cast<std::size_t>(port.mode_pointer)];
    port.mode_pointer = 1;
    return value;
  }
  case kStatus:
  case kSecondChannel + kStatus:
    return status(port);
  case kData:
  case kSecondChannel + kData: {
    const std::uint8_t value = port.fifo[0];
    if (port.fifo_count > 0) {
      std::copy(port.fifo.begin() + 1, port.fifo.end(), port.fifo.begin());
      --port.fifo_count;
    }
    return value;
  }
  case kInputChange: {
    const auto value = static_cast<std::uint8_t>((input_changes_ << 4) | (inputs_ & 0x0F));
    input_changes_ = 0;
    return value;
  }
  case kInterrupt:
    return interrupt_status();
  case kCounterHigh:
    return static_cast<std::uint8_t>(count_ >> 8);
  case kCounterLow:
    return static_cast<std::uint8_t>(count_ & 0xFF);
  case kVector:
    return vector_;
  case kInputPort:
    return static_cast<std::uint8_t>(inputs_ | 0x80); // IP6 isn't there, and bit 7 reads 1
  case kStartCounter:
    if (!timer_mode()) {
      count_ = preset_;
      counter_fraction_ = 0;
    }
    counting_ = true;
    return 0xFF;
  case kStopCounter:
    counter_ready_ = false;
    if (!timer_mode()) {
      counting_ = false;
    }
    return 0xFF;
  default: // the commands have nothing to read
    return 0xFF;
  }
}

void Mc68681::write(int reg, std::uint8_t value) {
  reg &= 15;
  Port& port = ports_[reg >= kSecondChannel && reg < kVector ? std::size_t{1} : std::size_t{0}];
  switch (reg) {
  case kMode:
  case kSecondChannel + kMode:
    port.mode[static_cast<std::size_t>(port.mode_pointer)] = value;
    port.mode_pointer = 1;
    break;
  case kStatus:
  case kSecondChannel + kStatus:
    port.rates = value;
    break;
  case kCommand:
  case kSecondChannel + kCommand:
    command(port, value);
    break;
  case kData:
  case kSecondChannel + kData:
    port.held = value;
    port.holding = true;
    start_shift(port, now_);
    break;
  case kInputChange:
    aux_control_ = value;
    break;
  case kInterrupt:
    interrupt_mask_ = value;
    break;
  case kCounterHigh:
    preset_ = static_cast<std::uint16_t>((preset_ & 0x00FF) | (value << 8));
    break;
  case kCounterLow:
    preset_ = static_cast<std::uint16_t>((preset_ & 0xFF00) | value);
    break;
  case kVector:
    vector_ = value;
    break;
  case kInputPort:
    output_control_ = value;
    break;
  case kStartCounter:
    output_bits_ |= value;
    break;
  case kStopCounter:
    output_bits_ = static_cast<std::uint8_t>(output_bits_ & ~value);
    break;
  default:
    break;
  }
}

void Mc68681::receive(int channel, std::uint8_t value) {
  Port& port = ports_[static_cast<std::size_t>(channel & 1)];
  if (port.receiving && !looped(port)) {
    store(port, value);
  }
}

void Mc68681::store(Port& port, std::uint8_t value) {
  if (port.fifo_count == kFifoSize) {
    port.overrun = true;
    return;
  }
  port.fifo[static_cast<std::size_t>(port.fifo_count)] = value;
  ++port.fifo_count;
}

bool Mc68681::can_receive(int channel) const {
  const Port& port = ports_[static_cast<std::size_t>(channel & 1)];
  return port.receiving && !looped(port) && port.fifo_count < kFifoSize;
}

int Mc68681::take_sent(int channel) {
  Port& port = ports_[static_cast<std::size_t>(channel & 1)];
  const int sent = port.sent;
  port.sent = -1;
  return sent;
}

void Mc68681::set_input(int line, bool high) {
  const auto mask = static_cast<std::uint8_t>(1 << line);
  if (((inputs_ & mask) != 0) == high) {
    return;
  }
  inputs_ = static_cast<std::uint8_t>(inputs_ ^ mask);
  if (line < 4) {
    input_changes_ |= mask;
  }
}

void Mc68681::sync_port(emu::StateArchive& archive, Port& port) {
  archive.sync_array("mode", std::span(port.mode));
  archive.sync("mode_pointer", port.mode_pointer);
  archive.sync("rates", port.rates);
  archive.sync("receiving", port.receiving);
  archive.sync("sending", port.sending);
  archive.sync("overrun", port.overrun);
  archive.sync_array("fifo", std::span(port.fifo));
  archive.sync("fifo_count", port.fifo_count);
  archive.sync("holding", port.holding);
  archive.sync("held", port.held);
  archive.sync("shifting", port.shifting);
  archive.sync("shifted", port.shifted);
  archive.sync("shift_end", port.shift_end);
  archive.sync("sent", port.sent);
}

void Mc68681::sync_state(emu::StateArchive& archive) {
  archive.section("mc68681", 1, [&] {
    archive.sync("now", now_);
    archive.section("channel_a", 1, [&] { sync_port(archive, ports_[0]); });
    archive.section("channel_b", 1, [&] { sync_port(archive, ports_[1]); });
    archive.sync("aux_control", aux_control_);
    archive.sync("interrupt_mask", interrupt_mask_);
    archive.sync("vector", vector_);
    archive.sync("inputs", inputs_);
    archive.sync("input_changes", input_changes_);
    archive.sync("output_control", output_control_);
    archive.sync("output_bits", output_bits_);
    archive.sync("preset", preset_);
    archive.sync("count", count_);
    archive.sync("counting", counting_);
    archive.sync("counter_ready", counter_ready_);
    archive.sync("counter_fraction", counter_fraction_);
  });
}

} // namespace vitrine::devices
