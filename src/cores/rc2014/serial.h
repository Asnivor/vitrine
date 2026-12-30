// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/mc6850/mc6850.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/terminal/ascii_terminal/ascii_terminal.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::rc2014 {

// The RC2014 Serial I/O module: a Motorola MC68B50 ACIA at 0x80 (control) and 0x81 (data), its clock the
// backplane's 7.3728 MHz. The firmware sets divide-by-64, 8N1, which sends a bit every 64 clocks: 115,200 baud. The
// chip's receiver takes its looks at a sixteenth of that clock (four in a bit at /64). The terminal is on the line,
// and the ACIA's /RTS pauses the terminal while its receive register is full or the firmware raises it.
class AciaSerial {
public:
  static constexpr int kClockHz = 7'372'800;

  void power_on();
  [[nodiscard]] std::uint8_t read(int reg) { return chip_.read(reg & 1); }
  void write(int reg, std::uint8_t value);
  [[nodiscard]] bool irq() const { return chip_.irq(); }
  // Moves the line to the machine's clock now; the terminal may be none (nothing listens).
  void run_to(std::int64_t now, devices::AsciiTerminal* terminal);
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int bit_clocks() const;
  void start_transmit(std::int64_t now);

  devices::Mc6850 chip_;
  std::int64_t look_at_ = 0; // next look at the receive line
  std::int64_t rx_start_ = 0; // when the frame on the line began
  bool rx_active_ = false;
  std::uint8_t rx_byte_ = 0;
  std::int64_t tx_end_ = 0;
  bool tx_busy_ = false;
  std::uint8_t tx_byte_ = 0;
};

// The RC2014 Dual Serial module: a Zilog SIO/2 at 0x80-0x83 (A control, A data, B control, B data), clocked at the
// backplane's 7.3728 MHz, channel A on the terminal. The firmware programs its clock mode (x64 gives 115,200 baud).
// The DART's asynchronous registers, interrupts and three-character FIFO are devices::Z80Dart's; this is the line's
// timing and the terminal.
class SioSerial {
public:
  SioSerial();
  void power_on();
  [[nodiscard]] std::uint8_t read(int channel, bool control);
  void write(int channel, bool control, std::uint8_t value) { chip_.write(channel, control, value); }
  [[nodiscard]] bool interrupt_request() const { return chip_.interrupt_request(); }
  [[nodiscard]] bool ieo(bool iei) const { return chip_.ieo(iei); }
  [[nodiscard]] std::uint8_t acknowledge() { return chip_.acknowledge(); }
  void reti() { chip_.reti(); }
  // One T-state of the 7.3728 MHz clock, then the terminal's side of the line up to `now`.
  void run_to(std::int64_t now, devices::AsciiTerminal* terminal);
  void sync_state(emu::StateArchive& archive);

private:
  static void transmitted(void* context, int channel, std::uint8_t byte);
  [[nodiscard]] int bit_clocks() const;

  devices::Z80Dart chip_;
  devices::AsciiTerminal* terminal_ = nullptr;
  std::int64_t rx_at_ = 0;
  bool rx_pending_ = false;
  bool rx_waits_read_ = false; // the byte went to the chip and the firmware hasn't taken it yet
  std::uint8_t rx_byte_ = 0;
};

} // namespace vitrine::cores::rc2014
