// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rc2014/serial.h"

namespace vitrine::cores::rc2014 {

namespace {

// A character with a start bit, its data and one stop bit: ten bit times. The SIO's parities and second stop bit
// are only what the firmware asked the chip for; the terminal sends 8N1 either way.
constexpr int kFrameBits = 10;

} // namespace

// ---- the MC6850 ACIA ----

int AciaSerial::bit_clocks() const {
  // The control register's counter divide: /1 and /16 sample once per bit, /64 four looks in each.
  switch (chip_.control() & 3) {
  case 0: return 16;  // /1: the clock divided by 16, one look a bit
  case 1: return 256; // /16
  default: return 64; // /64: the RC2014 firmware's 115,200 baud
  }
}

void AciaSerial::power_on() {
  chip_.power_on();
  look_at_ = 0;
  rx_active_ = false;
  tx_busy_ = false;
}

void AciaSerial::write(int reg, std::uint8_t value) {
  chip_.write(reg & 1, value);
  if ((reg & 1) == 0 && (value & 3) == 3) {
    // a master reset clears the chip and the line with it
    rx_active_ = false;
    tx_busy_ = false;
  }
}

void AciaSerial::start_transmit(std::int64_t now) {
  const std::uint8_t control = chip_.control();
  const int word = (control >> 2) & 7;
  const int data_bits = word >= 4 ? 8 : 7;
  const int parity_bits = word < 4 || word >= 6 ? 1 : 0;
  const int stop_bits = (word < 2 || word == 4) ? 2 : 1;
  tx_byte_ = chip_.transmit();
  tx_end_ = now + static_cast<std::int64_t>(1 + data_bits + parity_bits + stop_bits) * bit_clocks();
  tx_busy_ = true;
}

void AciaSerial::run_to(std::int64_t now, devices::AsciiTerminal* terminal) {
  if (tx_busy_ && now >= tx_end_) {
    tx_busy_ = false;
    if (terminal != nullptr) {
      terminal->receive(tx_byte_);
    }
  }
  if (!tx_busy_ && chip_.transmit_ready()) {
    start_transmit(now);
  }
  const int cell = bit_clocks();
  const int look = (chip_.control() & 3) == 2 ? 16 : cell;
  while (look_at_ <= now) {
    bool level = true;
    if (rx_active_) {
      const int bit = static_cast<int>((look_at_ - rx_start_) / cell);
      if (bit == 0) {
        level = false;
      } else if (bit <= 8) {
        level = ((rx_byte_ >> (bit - 1)) & 1) != 0;
      }
      if (bit >= kFrameBits) {
        rx_active_ = false;
      }
    } else if (terminal != nullptr && terminal->has_output() && chip_.rts()) {
      if (const auto next = terminal->take()) {
        rx_byte_ = *next;
        rx_start_ = look_at_;
        rx_active_ = true;
        level = false;
      }
    }
    chip_.receive_bit(level);
    look_at_ += look;
  }
}

void AciaSerial::sync_state(emu::StateArchive& archive) {
  archive.section("acia_serial", 1, [&] {
    chip_.sync_state(archive);
    archive.sync("look_at", look_at_);
    archive.sync("rx_start", rx_start_);
    archive.sync("rx_active", rx_active_);
    archive.sync("rx_byte", rx_byte_);
    archive.sync("tx_end", tx_end_);
    archive.sync("tx_busy", tx_busy_);
    archive.sync("tx_byte", tx_byte_);
  });
}

// ---- the SIO/2 ----

SioSerial::SioSerial() {
  chip_.set_receive_fifo(true); // the SIO's three characters
  chip_.set_transmit_listener(&SioSerial::transmitted, this);
}

std::uint8_t SioSerial::read(int channel, bool control) {
  if (channel == 0 && !control) {
    rx_waits_read_ = false;
  }
  return chip_.read(channel, control);
}

void SioSerial::power_on() {
  chip_.reset();
  rx_pending_ = false;
  rx_waits_read_ = false;
}

int SioSerial::bit_clocks() const {
  static constexpr int kDivisor[4] = {1, 16, 32, 64};
  return kDivisor[(chip_.wr(0, 4) >> 6) & 3];
}

void SioSerial::transmitted(void* context, int channel, std::uint8_t byte) {
  auto& self = *static_cast<SioSerial*>(context);
  if (channel == 0 && self.terminal_ != nullptr) {
    self.terminal_->receive(byte);
  }
}

void SioSerial::run_to(std::int64_t now, devices::AsciiTerminal* terminal) {
  terminal_ = terminal;
  chip_.clock(0);
  chip_.clock(1);
  if (rx_pending_ && now >= rx_at_) {
    rx_pending_ = false;
    rx_waits_read_ = true;
    chip_.receive(0, rx_byte_);
  }
  if (!rx_pending_ && !rx_waits_read_ && terminal != nullptr && terminal->has_output() &&
      (chip_.wr(0, 5) & 0x02) != 0 && (chip_.wr(0, 3) & 0x01) != 0) {
    if (const auto next = terminal->take()) {
      rx_byte_ = *next;
      rx_at_ = now + static_cast<std::int64_t>(kFrameBits) * bit_clocks();
      rx_pending_ = true;
    }
  }
}

void SioSerial::sync_state(emu::StateArchive& archive) {
  archive.section("sio_serial", 1, [&] {
    chip_.sync_state(archive);
    archive.sync("rx_at", rx_at_);
    archive.sync("rx_pending", rx_pending_);
    archive.sync("rx_waits_read", rx_waits_read_);
    archive.sync("rx_byte", rx_byte_);
  });
}

} // namespace vitrine::cores::rc2014
