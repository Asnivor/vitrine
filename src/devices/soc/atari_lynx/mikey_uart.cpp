// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Ignacio Sanchez
// Derived from: Gearlynx @ 142b5004f6 src/mikey_inline.h
// Modifications: Copyright (C) 2026 Vitrine contributors

// Mikey's serial line, ComLynx: eleven bits a byte (start, eight of data, parity, stop), a bit in every eight borrows
// of timer 4. All the consoles on a cable share one wire, so each hears what it says itself.

#include "devices/soc/atari_lynx/mikey.h"

#include <bit>

namespace vitrine::devices {
namespace {

enum UartControl : std::uint8_t { // SERCTL, written
  kEven = 0x01,                   // or the ninth bit's value, without parity
  kBreak = 0x02,
  kClearErrors = 0x08,
  kParity = 0x10,
  kReceiveInterrupt = 0x40,
  kSendInterrupt = 0x80
};
enum ReceivedFlag : std::uint8_t { kParityBit = 0x01, kParityError = 0x02, kFramingError = 0x04, kGotBreak = 0x08 };

constexpr std::uint8_t kUartInterrupt = 0x10;
constexpr std::uint8_t kBits = 11;

} // namespace

std::uint8_t Mikey::uart_status() const {
  unsigned value = 0;
  for (const bool flag : {uart_.ready, uart_.received, uart_.empty, uart_.parity_error, uart_.overrun,
                          uart_.framing_error, uart_.got_break, uart_.parity}) {
    value = value << 1 | (flag ? 1U : 0U);
  }
  return static_cast<std::uint8_t>(value);
}

void Mikey::level_uart_interrupt() {
  if (((uart_.control & kSendInterrupt) != 0 && uart_.ready) ||
      ((uart_.control & kReceiveInterrupt) != 0 && uart_.received)) {
    pending_ |= kUartInterrupt;
  }
}

void Mikey::write_uart_control(std::uint8_t value) {
  constexpr std::uint8_t kBitsAfterBreak = 3;
  const bool was_break = (uart_.control & kBreak) != 0;
  uart_.control = value;
  if ((value & kClearErrors) != 0) {
    uart_.parity_error = false;
    uart_.framing_error = false;
    uart_.overrun = false;
    uart_.got_break = false;
  }
  if ((value & kBreak) != 0) {
    uart_.empty = false;
    uart_.ready = false;
  } else if (!uart_.sending) {
    if (!uart_.waiting) {
      uart_.empty = true;
      uart_.ready = true;
    } else if (was_break) {
      uart_.ready_bits = kBitsAfterBreak;
    }
  }
  const bool interrupts = (value & (kSendInterrupt | kReceiveInterrupt)) != 0;
  mask_ = static_cast<std::uint8_t>(interrupts ? mask_ | kUartInterrupt : mask_ & ~kUartInterrupt);
  level_uart_interrupt();
}

std::uint8_t Mikey::read_uart() {
  const std::uint8_t value = uart_.data;
  if (uart_.queued > 0) {
    uart_.queue_head ^= 1;
    --uart_.queued;
  }
  show_received();
  level_uart_interrupt();
  return value;
}

void Mikey::write_uart(std::uint8_t value) {
  if (!uart_.sending && (uart_.control & kBreak) == 0) {
    begin_byte(value);
    uart_.start_bits = 1;
    uart_.ready_bits = 2;
  } else {
    uart_.next = value;
    uart_.waiting = true;
    uart_.ready = false;
    uart_.empty = false;
  }
  level_uart_interrupt();
}

bool Mikey::parity_of(std::uint8_t value) const {
  const bool even = (uart_.control & kEven) != 0;
  if ((uart_.control & kParity) == 0) {
    return even;
  }
  return (std::popcount(value) % 2 != 0) == even;
}

void Mikey::begin_byte(std::uint8_t value) {
  constexpr unsigned kStop = 0x400;
  uart_.bits = static_cast<std::uint16_t>(unsigned{value} << 1 | (parity_of(value) ? 0x200U : 0U) | kStop);
  uart_.bit = 0;
  uart_.sending = true;
  uart_.empty = false;
  uart_.ready = false;
  uart_.empty_bits = 0;
  uart_.empty_soon = false;
  uart_.chained = false;
}

void Mikey::clock_uart(bool turbo) {
  constexpr std::uint8_t kDivider = 8;
  if ((uart_.control & kBreak) != 0) {
    uart_.empty = false;
    return;
  }
  if (!turbo) {
    uart_.divider = (uart_.divider + 1) % kDivider;
    if (uart_.divider != 0) {
      return;
    }
  }
  receive(!uart_.sending || uart_.start_bits > 0 || (uart_.bits >> uart_.bit & 1) != 0);
  if (!uart_.sending) {
    if (uart_.waiting) {
      if (uart_.ready_bits > 0 && --uart_.ready_bits > 0) {
        return;
      }
      uart_.waiting = false;
      begin_byte(uart_.next);
      uart_.ready = true;
      level_uart_interrupt();
    } else if (uart_.empty_bits > 0 && --uart_.empty_bits == 0) {
      uart_.empty = true;
      level_uart_interrupt();
    }
    return;
  }
  if (!uart_.ready && uart_.ready_bits > 0 && --uart_.ready_bits == 0) {
    uart_.ready = true;
    level_uart_interrupt();
  }
  if (uart_.start_bits > 0) {
    --uart_.start_bits;
  } else if (++uart_.bit >= kBits) {
    end_byte();
  }
}

void Mikey::end_byte() {
  uart_.sending = false;
  if (uart_.waiting) {
    uart_.waiting = false;
    begin_byte(uart_.next);
    uart_.ready_bits = 0;
    uart_.chained = true;
  } else {
    uart_.empty = false;
    uart_.empty_soon = uart_.chained;
    uart_.empty_bits = uart_.chained ? 0 : 1;
    uart_.chained = false;
  }
  uart_.ready = true;
  level_uart_interrupt();
}

void Mikey::receive(bool level) {
  constexpr std::uint8_t kParityPlace = 9;
  if (uart_.in_bit == 0) {
    if (!level) {
      uart_.in_bit = 1;
      uart_.in_data = 0;
    }
    return;
  }
  if (uart_.in_bit < kParityPlace) {
    uart_.in_data |= static_cast<std::uint8_t>((level ? 1U : 0U) << (uart_.in_bit - 1));
    ++uart_.in_bit;
  } else if (uart_.in_bit == kParityPlace) {
    uart_.in_parity = level;
    ++uart_.in_bit;
  } else {
    uart_.in_bit = 0;
    push_received(uart_.in_parity != parity_of(uart_.in_data), !level);
    level_uart_interrupt();
  }
}

// Two bytes find room, the second only when the first has been there for a while.
void Mikey::push_received(bool parity_error, bool framing_error) {
  constexpr std::uint32_t kSettled = 800 * 16;
  const bool room = uart_.queued == 0 || (uart_.queued == 1 && uart_.age >= kSettled);
  const std::size_t place = (uart_.queue_head + uart_.queued + (room ? 0U : 1U)) % uart_.queue.size();
  const unsigned flags = (uart_.in_parity ? kParityBit : 0U) | (parity_error ? kParityError : 0U) |
                         (framing_error ? kFramingError : 0U) | (framing_error && uart_.in_data == 0 ? kGotBreak : 0U);
  uart_.overrun = uart_.overrun || !room;
  uart_.queue[place] = uart_.in_data;
  uart_.queue_flags[place] = static_cast<std::uint8_t>(flags);
  uart_.queued += room ? 1 : 0;
  uart_.age = 0;
  show_received();
}

void Mikey::show_received() {
  uart_.received = uart_.queued > 0;
  if (uart_.received) {
    const std::uint8_t flags = uart_.queue_flags[uart_.queue_head];
    uart_.data = uart_.queue[uart_.queue_head];
    uart_.parity = (flags & kParityBit) != 0;
    uart_.parity_error = (flags & kParityError) != 0;
    uart_.framing_error = (flags & kFramingError) != 0;
    uart_.got_break = (flags & kGotBreak) != 0;
  }
}

} // namespace vitrine::devices
