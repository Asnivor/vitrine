// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/heathkit/serial_console.h"

namespace vitrine::cores::heathkit {

void SerialConsole::reset() {
  chip_.reset();
  exchange();
}

// The chip has a crystal of 1.8432 MHz: three clocks in twenty of the terminal's.
void SerialConsole::run_to(std::int64_t clock) {
  const std::int64_t now = clock * 3 / 20;
  chip_.clock(now - chip_clock_);
  chip_clock_ = now;
  exchange();
}

std::uint8_t SerialConsole::read(int address, std::int64_t clock) {
  run_to(clock);
  const std::uint8_t value = chip_.read(address);
  exchange();
  return value;
}

void SerialConsole::write(int address, std::uint8_t value, std::int64_t clock) {
  run_to(clock);
  chip_.write(address, value);
  exchange();
}

// The wires between the computer and the terminal.
void SerialConsole::exchange() {
  std::uint8_t value = 0;
  if (terminal_.take_sent(value)) {
    chip_.receive(value);
  }
  if (terminal_.sending_break() && !break_seen_) {
    chip_.receive(0, devices::Ins8250::kBreak | devices::Ins8250::kFramingError);
  }
  break_seen_ = terminal_.sending_break();
  if (chip_.take_sent(value)) {
    terminal_.receive(value);
  }
  terminal_.set_modem_lines({chip_.request_to_send(), chip_.data_terminal_ready(), true});
  chip_.set_modem_inputs({terminal_.request_to_send(), terminal_.data_terminal_ready(), false, false});
}

void SerialConsole::sync_state(emu::StateArchive& archive) {
  archive.section("serial_console", 1, [&] {
    chip_.sync_state(archive);
    archive.sync("chip_clock", chip_clock_);
    archive.sync("break_seen", break_seen_);
  });
}

} // namespace vitrine::cores::heathkit
