// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores {

// A serial line that the machine drives a bit at a time from a port pin, with the terminal at its other end: MIKBUG
// on SWTPC's MP-C card, and monitors like it that have no UART.
//
// The machine tells the line whenever its output pin changes, and asks for its input pin's level; the line makes
// characters of the one and bits of the other. A card that gates what arrives back out with the output (the MP-C's
// echo) says so with `echo`.
class BitSerialLine {
public:
  BitSerialLine(std::int64_t clock_hz, int baud, int data_bits = 8, int stop_bits = 1)
      : clock_hz_(clock_hz), baud_(baud), data_bits_(data_bits), stop_bits_(stop_bits) {}

  void power_on() {
    out_ = true;
    echo_ = false;
    sending_ = false;
    receiving_ = false;
  }

  // The level on the machine's input pin: high between characters.
  [[nodiscard]] bool input(std::int64_t clock) const {
    if (!sending_) {
      return true;
    }
    const std::int64_t bit = (clock - send_start_) * baud_ / clock_hz_;
    if (bit == 0) {
      return false; // the start bit
    }
    return bit > data_bits_ || (sent_ >> (bit - 1) & 1) != 0;
  }

  // The machine's output pin from now on. `terminal` has take_sent(std::uint8_t&) and receive(std::uint8_t), as
  // devices::H19Terminal does.
  template <class Terminal>
  void set_output(bool level, bool echo, std::int64_t clock, Terminal* terminal) {
    run_to(clock, terminal);
    out_ = level;
    echo_ = echo;
    look_for_start(clock);
  }

  template <class Terminal>
  void run_to(std::int64_t clock, Terminal* terminal) {
    if (sending_ && (clock - send_start_) * baud_ / clock_hz_ >= 1 + data_bits_ + stop_bits_) {
      sending_ = false;
    }
    std::uint8_t value = 0;
    if (!sending_ && terminal != nullptr && terminal->take_sent(value)) {
      sending_ = true;
      sent_ = value;
      send_start_ = clock;
      look_for_start(clock);
    }
    // each bit is taken at its middle: the start bit's at half a bit, the stop bit's last
    while (receiving_) {
      const std::int64_t at = receive_start_ + (2 * bit_ + 1) * clock_hz_ / (2 * baud_);
      if (clock < at) {
        break;
      }
      const bool level = level_at(at);
      if (bit_ == 0) {
        receiving_ = !level; // a start bit that didn't last was noise
      } else if (bit_ <= data_bits_) {
        received_ = static_cast<std::uint8_t>(received_ | (level ? 1u << (bit_ - 1) : 0u));
      } else {
        // A stop bit cut short by the next character's start is a framing error to a UART, which hands the
        // character over all the same: MIKBUG answers a key before the key's own stop bit is over.
        receiving_ = false;
        if (terminal != nullptr) {
          terminal->receive(received_);
        }
        look_for_start(at);
      }
      ++bit_;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("bit_serial_line", 1, [&] {
      archive.sync("out", out_);
      archive.sync("echo", echo_);
      archive.sync("sending", sending_);
      archive.sync("sent", sent_);
      archive.sync("send_start", send_start_);
      archive.sync("receiving", receiving_);
      archive.sync("received", received_);
      archive.sync("bit", bit_);
      archive.sync("receive_start", receive_start_);
    });
  }

private:
  // What the terminal sees of the line at a moment.
  [[nodiscard]] bool level_at(std::int64_t clock) const { return out_ && (!echo_ || input(clock)); }

  void look_for_start(std::int64_t clock) {
    if (!receiving_ && !level_at(clock)) {
      receiving_ = true;
      receive_start_ = clock;
      received_ = 0;
      bit_ = 0;
    }
  }

  std::int64_t clock_hz_;
  int baud_;
  int data_bits_;
  int stop_bits_;
  bool out_ = true;
  bool echo_ = false;
  bool sending_ = false; // to the machine
  std::uint8_t sent_ = 0;
  std::int64_t send_start_ = 0;
  bool receiving_ = false; // from the machine
  std::uint8_t received_ = 0;
  int bit_ = 0;
  std::int64_t receive_start_ = 0;
};

} // namespace vitrine::cores
