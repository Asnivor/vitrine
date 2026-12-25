// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/usart_port.h"

namespace vitrine::cores {

void UsartPort::write(int address, std::uint8_t value) {
  if ((address & 1) == 0) {
    chip_.write_data(value);
  } else {
    chip_.write_control(value);
  }
}

void UsartPort::run_to(std::int64_t clock, devices::H19Terminal* terminal) {
  chip_.run_to(clock / clocks_);
  const int sent = chip_.take_sent();
  if (terminal == nullptr) {
    return;
  }
  if (sent >= 0) {
    terminal->receive(static_cast<std::uint8_t>(sent));
  }
  std::uint8_t value = 0;
  if (terminal->take_sent(value)) {
    chip_.receive(value);
  }
}

} // namespace vitrine::cores
