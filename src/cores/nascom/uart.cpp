// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best, Paul Danials
// Derived from: MAME @ db241df3f0 src/mame/nascom/nascom1.cpp (the HD-6402/AY-31015 pin use and status bits)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/nascom/uart.h"

namespace vitrine::cores::nascom {

void Ay31015::reset() {
  tx_buffer_ = 0;
  tx_buffer_full_ = false;
  tx_shift_ = 0;
  tx_active_ = false;
  tx_bit_ = 0;
  tx_div_ = 0;
  tx_out_ = true;  // idle mark
  rx_state_ = RxState::Idle;
  si_ = true;
  rx_div_ = 0;
  rx_bit_ = 0;
  rx_shift_ = 0;
  rx_data_ = 0;
  rx_data_ready_ = false;
  overrun_ = false;
  parity_error_ = false;
  framing_error_ = false;
}

void Ay31015::transmit(std::uint8_t value) {
  if (tx_buffer_full_) {
    return;
  }
  tx_buffer_ = value;
  tx_buffer_full_ = true;
}

std::uint8_t Ay31015::receive() {
  const std::uint8_t value = rx_data_;
  rx_data_ready_ = false;
  overrun_ = false;
  framing_error_ = false;
  parity_error_ = false;
  return value;
}

std::uint8_t Ay31015::status() const {
  std::uint8_t value = 0x31;  // the bits MAME leaves set (bits 0, 4 and 5)
  if (overrun_) {
    value |= 0x02;
  }
  if (parity_error_) {
    value |= 0x04;
  }
  if (framing_error_) {
    value |= 0x08;
  }
  if (!tx_buffer_full_) {
    value |= 0x40;  // TBMT
  }
  if (rx_data_ready_) {
    value |= 0x80;  // DAV
  }
  return value;
}

void Ay31015::clock() {
  // transmitter: start bit, eight data bits least significant first, one stop bit.
  if (!tx_active_) {
    if (tx_buffer_full_) {
      tx_shift_ = tx_buffer_;
      tx_buffer_full_ = false;
      tx_active_ = true;
      tx_bit_ = 0;
      tx_div_ = 0;
      tx_out_ = false;  // start bit
    } else {
      tx_out_ = true;
    }
  } else if (++tx_div_ >= 16) {
    tx_div_ = 0;
    ++tx_bit_;
    if (tx_bit_ <= 8) {
      tx_out_ = ((tx_shift_ >> (tx_bit_ - 1)) & 1U) != 0;
    } else if (tx_bit_ == 9) {
      tx_out_ = true;  // stop bit
    } else if (tx_buffer_full_) {
      tx_shift_ = tx_buffer_;
      tx_buffer_full_ = false;
      tx_bit_ = 0;
      tx_out_ = false;
    } else {
      tx_active_ = false;
      tx_out_ = true;
    }
  }

  // receiver: 16 clocks to a bit, sampling the start bit in its middle and each data and stop bit
  // in its middle.
  switch (rx_state_) {
  case RxState::Idle:
    if (!si_) {
      rx_state_ = RxState::Start;
      rx_div_ = 0;
    }
    break;
  case RxState::Start:
    if (++rx_div_ >= 8) {
      rx_div_ = 0;
      if (!si_) {
        rx_state_ = RxState::Data;
        rx_bit_ = 0;
        rx_shift_ = 0;
      } else {
        rx_state_ = RxState::Idle;
      }
    }
    break;
  case RxState::Data:
    if (++rx_div_ >= 16) {
      rx_div_ = 0;
      if (si_) {
        rx_shift_ = static_cast<std::uint8_t>(rx_shift_ | (1U << rx_bit_));
      }
      if (++rx_bit_ >= 8) {
        rx_state_ = RxState::Stop;
      }
    }
    break;
  case RxState::Stop:
    if (++rx_div_ >= 16) {
      rx_div_ = 0;
      if (!si_) {
        framing_error_ = true;
      }
      if (rx_data_ready_) {
        overrun_ = true;
      }
      rx_data_ = rx_shift_;
      rx_data_ready_ = true;
      rx_state_ = RxState::Idle;
    }
    break;
  }
}

void Ay31015::sync_state(emu::StateArchive& archive) {
  archive.section("ay31015", 1, [&] {
    archive.sync("tx_buffer", tx_buffer_);
    archive.sync("tx_buffer_full", tx_buffer_full_);
    archive.sync("tx_shift", tx_shift_);
    archive.sync("tx_active", tx_active_);
    archive.sync("tx_bit", tx_bit_);
    archive.sync("tx_div", tx_div_);
    archive.sync("tx_out", tx_out_);
    archive.sync("rx_state", rx_state_);
    archive.sync("si", si_);
    archive.sync("rx_div", rx_div_);
    archive.sync("rx_bit", rx_bit_);
    archive.sync("rx_shift", rx_shift_);
    archive.sync("rx_data", rx_data_);
    archive.sync("rx_data_ready", rx_data_ready_);
    archive.sync("overrun", overrun_);
    archive.sync("parity_error", parity_error_);
    archive.sync("framing_error", framing_error_);
  });
}

} // namespace vitrine::cores::nascom
