// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc68901/mc68901.h"

#include <bit>

namespace vitrine::devices {
namespace {
// Motorola MC68901 data sheet, interrupt channel assignments and timer control table.
constexpr int kTimerChannel[] = {13, 8, 5, 4};
constexpr int kPinChannel[] = {0, 1, 2, 3, 6, 7, 14, 15};
constexpr int kDivisor[] = {0, 4, 10, 16, 50, 64, 100, 200};
constexpr int kEventCount = 8;
constexpr int kSoftwareEoi = 0x08;
constexpr int kReceiverFull = 0x80;
constexpr int kEnable = 1;
constexpr int kDivide16 = 0x80;
constexpr int kParity = 4;
constexpr int kEven = 2;
constexpr int kFormat = 0x18;
constexpr int kOneAndHalfStops = 0x10;
constexpr int kTwoStops = 0x18;
constexpr int kSyncStrip = 2;
constexpr int kSyncFound = 8;
constexpr int kInProgress = 4;
constexpr int kFrameError = 0x10;
constexpr int kParityError = 0x20;
constexpr int kOverrun = 0x40;
constexpr int kEmpty = 0x80;
constexpr int kUnderrun = 0x40;
constexpr int kTurnaround = 0x20;
constexpr int kEnd = 0x10;
constexpr int kBreak = 8;
constexpr int kLoopback = 6;
constexpr int kOutputLow = 2;
constexpr int kReceiveFullChannel = 12;
constexpr int kReceiveErrorChannel = 11;
constexpr int kTransmitEmptyChannel = 10;
constexpr int kTransmitErrorChannel = 9;
} // namespace

Mc68901::Mc68901() { registers_[kTsr] = kEmpty; }

int Mc68901::source() const {
  const unsigned waiting = static_cast<unsigned>((registers_[kIpra] & registers_[kImra]) << 8 |
                                                 (registers_[kIpra + 1] & registers_[kImra + 1]));
  if (waiting == 0) {
    return -1;
  }
  // In software EOI mode an interrupt in service blocks its own and all lower priorities.
  const unsigned in_service = static_cast<unsigned>(registers_[kIsra] << 8 | registers_[kIsra + 1]);
  const int channel = static_cast<int>(std::bit_width(waiting)) - 1;
  return in_service >> channel != 0 ? -1 : channel;
}

int Mc68901::acknowledge() {
  const int channel = source();
  if (channel < 0) {
    return -1;
  }
  const int bank = channel < 8 ? 1 : 0;
  const auto mask = static_cast<std::uint8_t>(1 << (channel & 7));
  registers_[kIpra + bank] &= ~mask;
  if ((registers_[kVr] & kSoftwareEoi) != 0) {
    registers_[kIsra + bank] |= mask;
  }
  return (registers_[kVr] & 0xf0) | channel;
}

void Mc68901::request(int channel) {
  const int bank = channel < 8 ? 1 : 0;
  const auto mask = static_cast<std::uint8_t>(1 << (channel & 7));
  registers_[kIpra + bank] |= registers_[kIera + bank] & mask;
}

void Mc68901::set_inputs(std::uint8_t levels) {
  const int edges = (levels ^ inputs_) & ~(levels ^ registers_[kAer]) & ~registers_[kDdr];
  inputs_ = levels;
  for (int pin = 0; pin < 8; ++pin) {
    if ((edges & (1 << pin)) != 0) {
      request(kPinChannel[pin]);
    }
  }
}

int Mc68901::mode(int timer) const {
  if (timer < 2) {
    return registers_[kTacr + timer] & 15;
  }
  return (registers_[kTcdcr] >> (timer == 2 ? 4 : 0)) & 7;
}

bool Mc68901::active(int timer) const {
  // AER4 selects TAI polarity and AER3 selects TBI polarity.
  return ((timer_inputs_ ^ registers_[kAer]) & (0x10 >> timer)) == 0;
}

void Mc68901::set_timer_input(int timer, bool high) {
  const bool previous = active(timer);
  const auto mask = static_cast<std::uint8_t>(0x10 >> timer);
  timer_inputs_ = static_cast<std::uint8_t>((timer_inputs_ & ~mask) | (high ? mask : 0));
  if (!previous && active(timer) && mode(timer) == kEventCount) {
    count(timer, 1);
  }
  if (previous && !active(timer) && mode(timer) > kEventCount) {
    request(kPinChannel[4 - timer]); // end of a measured pulse
  }
}

void Mc68901::count(int timer, int pulses) {
  // Zero encodes 256. Writes while running affect only the next reload.
  int remaining = counters_[timer] == 0 ? 256 : counters_[timer];
  if (pulses >= remaining) {
    request(kTimerChannel[timer]);
    const int data = registers_[kTadr + timer];
    const int period = data == 0 ? 256 : data;
    if (timer == serial_timer_) {
      // The ST connects the square wave on TDO to both USART clock inputs, the X68000 the one on TBO.
      const int toggles = 1 + (pulses - remaining) / period;
      for (int i = 0; i < toggles; ++i) {
        timer_d_high_ = !timer_d_high_;
        if (timer_d_high_) {
          serial_clock(true);
        }
      }
    }
    remaining = period - (pulses - remaining) % period;
  } else {
    remaining -= pulses;
  }
  counters_[timer] = static_cast<std::uint8_t>(remaining);
}

void Mc68901::clock(int ticks) {
  for (int timer = 0; timer < 4; ++timer) {
    const int control = mode(timer);
    const int divisor = kDivisor[control & 7];
    if (divisor == 0 || (control > kEventCount && !active(timer))) {
      continue;
    }
    phases_[timer] += ticks;
    if (phases_[timer] >= divisor) {
      count(timer, phases_[timer] / divisor);
      phases_[timer] %= divisor;
    }
  }
}

int Mc68901::next_timer_event() const {
  int result = INT_MAX;
  for (int timer = 0; timer < 4; ++timer) {
    const int control = mode(timer);
    if (control == 0 || control >= kEventCount) {
      continue;
    }
    const int remaining = counters_[timer] == 0 ? 256 : counters_[timer];
    const int ticks = remaining * kDivisor[control] - phases_[timer];
    result = ticks < result ? ticks : result;
  }
  return result;
}

int Mc68901::word_bits() const { return 8 - ((registers_[kUcr] >> 5) & 3); }

bool Mc68901::parity(std::uint8_t data) const {
  const bool odd = (std::popcount(data) & 1) != 0;
  return odd == ((registers_[kUcr] & kEven) != 0);
}

void Mc68901::serial_clock(bool input) {
  const int divisor = (registers_[kUcr] & kDivide16) != 0 ? 16 : 1;
  transmit_clock(divisor);
  receive_clock((registers_[kTsr] & kLoopback) == kLoopback ? output_ : input, divisor);
}

// Motorola MC68901 USART, transmit buffer and shift register. Empty
// interrupts when the byte moves into the shifter, before its start bit.
void Mc68901::transmit_clock(int divisor) {
  if (transmit_ticks_ > 0 && --transmit_ticks_ > 0) {
    return;
  }
  auto& status = registers_[kTsr];
  const int format = registers_[kUcr] & kFormat;
  if (transmit_bits_ == 0) {
    if ((status & kEnable) == 0) {
      output_ = (status & kLoopback) != kOutputLow;
      status |= kEnd;
      if ((status & kTurnaround) != 0) {
        registers_[kRsr] |= kEnable;
        status &= ~kTurnaround;
      }
      return;
    }
    if ((status & kBreak) != 0 && format != 0) {
      output_ = false;
      return;
    }
    const bool empty = (status & kEmpty) != 0;
    if (empty) {
      if ((status & kUnderrun) == 0 && (status & kEnd) == 0) {
        status |= kUnderrun;
        request(kTransmitErrorChannel);
      }
      if (format != 0) {
        output_ = true;
        return;
      }
    } else {
      status |= kEmpty;
      request(kTransmitEmptyChannel);
    }
    status &= ~kEnd;
    transmit_bits_ = word_bits();
    const auto data =
        static_cast<std::uint8_t>((empty ? registers_[kScr] : transmit_buffer_) & ((1 << transmit_bits_) - 1));
    transmit_shift_ = data;
    if (!empty) {
      transmitted_ = data;
    }
    if ((registers_[kUcr] & kParity) != 0) {
      transmit_shift_ |= static_cast<std::uint16_t>(parity(data) << transmit_bits_);
      ++transmit_bits_;
    }
    if (format != 0) {
      transmit_shift_ = static_cast<std::uint16_t>((transmit_shift_ | (1 << transmit_bits_)) << 1);
      transmit_bits_ += 2;
    }
  }
  output_ = (transmit_shift_ & 1) != 0;
  transmit_shift_ >>= 1;
  --transmit_bits_;
  transmit_ticks_ = divisor;
  if (transmit_bits_ == 0) {
    if (format == kTwoStops) {
      transmit_ticks_ += divisor;
    } else if (format == kOneAndHalfStops) {
      transmit_ticks_ += divisor / 2;
    }
  }
}

void Mc68901::receive_clock(bool input, int divisor) {
  auto& status = registers_[kRsr];
  if ((status & kEnable) == 0) {
    return;
  }
  const bool sync = (registers_[kUcr] & kFormat) == 0;
  if (receive_bits_ < 0) {
    if (!sync && input) {
      return;
    }
    receive_shift_ = 0;
    receive_bits_ = 0;
    errors_ = 0;
    if (!sync) {
      status |= kInProgress;
      receive_ticks_ = divisor + divisor / 2;
      return;
    }
  }
  if (receive_ticks_ > 0 && --receive_ticks_ > 0) {
    return;
  }
  receive_ticks_ = divisor;
  const int bits = word_bits();
  const bool check_parity = (registers_[kUcr] & kParity) != 0;
  if (receive_bits_ < bits) {
    receive_shift_ |= static_cast<std::uint8_t>(input << receive_bits_);
  } else if (receive_bits_ == bits && check_parity) {
    if (input != parity(receive_shift_)) {
      errors_ |= kParityError;
    }
  } else if (!input) {
    errors_ |= kFrameError;
  }
  ++receive_bits_;
  if (receive_bits_ < bits + (check_parity ? 1 : 0) + (sync ? 0 : 1)) {
    return;
  }
  receive_bits_ = -1;
  status &= ~kInProgress;
  if (sync) {
    if (receive_shift_ == registers_[kScr]) {
      status |= kSyncFound | kInProgress;
      if ((status & kSyncStrip) != 0) {
        return;
      }
    } else if ((status & kSyncFound) == 0) {
      receive_shift_ >>= 1;
      receive_bits_ = bits - 1;
      return;
    }
  }
  status |= errors_;
  receive(receive_shift_);
}

int Mc68901::take_transmitted() {
  const int data = transmitted_;
  transmitted_ = -1;
  return data;
}

void Mc68901::receive(std::uint8_t data) {
  if ((registers_[kRsr] & kEnable) == 0) {
    return;
  }
  if ((registers_[kRsr] & kReceiverFull) != 0) {
    registers_[kRsr] |= kOverrun;
    request(kReceiveErrorChannel);
    return;
  }
  registers_[kUdr] = data;
  registers_[kRsr] |= kReceiverFull;
  request((registers_[kRsr] & (kFrameError | kParityError)) != 0 ? kReceiveErrorChannel : kReceiveFullChannel);
}

std::uint8_t Mc68901::read(int reg) {
  if (reg == kGpip) {
    return static_cast<std::uint8_t>((inputs_ & ~registers_[kDdr]) | (registers_[kGpip] & registers_[kDdr]));
  }
  if (reg >= kTadr && reg <= kTddr) {
    return counters_[reg - kTadr];
  }
  if (reg == kUdr) {
    registers_[kRsr] &= ~(kReceiverFull | kOverrun | kFrameError | kParityError);
  }
  if (reg == kTsr) {
    const auto status = registers_[kTsr];
    registers_[kTsr] &= ~kUnderrun;
    return status;
  }
  return registers_[reg];
}

void Mc68901::write(int reg, std::uint8_t value) {
  if (reg == kUdr) {
    transmit_buffer_ = value;
    registers_[kTsr] &= ~kEmpty;
    return;
  }
  if (reg == kTsr) {
    value = static_cast<std::uint8_t>((registers_[kTsr] & (kEmpty | kUnderrun | kEnd)) |
                                      (value & (kTurnaround | kBreak | kLoopback | kEnable)));
  }
  if (reg == kRsr) {
    if ((value & kEnable) == 0) {
      value = 0;
      receive_bits_ = -1;
      receive_ticks_ = 0;
    } else {
      value = static_cast<std::uint8_t>((registers_[kRsr] & 0xf4) | (value & (kEnable | kSyncStrip | kSyncFound)));
    }
  }
  if (reg >= kIpra && reg <= kIsrb) {
    registers_[reg] &= value; // write zero to clear
    return;
  }
  if (reg == kIera || reg == kIerb) {
    registers_[reg + 2] &= value; // disabling a source also drops its pending request
  }
  if (reg == kVr && (value & kSoftwareEoi) == 0) {
    registers_[kIsra] = 0;
    registers_[kIsrb] = 0;
  }
  if (reg >= kTadr && reg <= kTddr && mode(reg - kTadr) == 0) {
    counters_[reg - kTadr] = value;
  }
  if (reg >= kTacr && reg <= kTcdcr) {
    value &= reg == kTcdcr ? 0x77 : 0x0f;
    for (int timer = 0; timer < 4; ++timer) {
      if (mode(timer) == 0) {
        phases_[timer] = 0;
      }
    }
  }
  registers_[reg] = value;
}

void Mc68901::sync_state(emu::StateArchive& archive) {
  archive.section("MC68901", 3, [&] {
    archive.sync_array("Registers", std::span(registers_));
    archive.sync_array("Counters", std::span(counters_));
    archive.sync_array("Prescalers", std::span(phases_));
    archive.sync("Inputs", inputs_);
    archive.sync("TimerInputs", timer_inputs_);
    archive.sync("TimerDHigh", timer_d_high_);
    archive.sync("Output", output_);
    archive.sync("TransmitBuffer", transmit_buffer_);
    archive.sync("TransmitShift", transmit_shift_);
    archive.sync("TransmitBits", transmit_bits_);
    archive.sync("TransmitTicks", transmit_ticks_);
    archive.sync("ReceiveShift", receive_shift_);
    archive.sync("ReceiveBits", receive_bits_);
    archive.sync("ReceiveTicks", receive_ticks_);
    archive.sync("Errors", errors_);
    if (!archive.is_reading() || archive.section_version() >= 3) {
      archive.sync("Transmitted", transmitted_);
    } else {
      transmitted_ = -1;
    }
  });
}
} // namespace vitrine::devices
