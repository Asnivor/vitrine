// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/z80ne/cassette.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>

namespace vitrine::cores {

namespace {

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Z80NE's tapes are WAV or CSW recordings.");
}

} // namespace

Lx385::Lx385(emu::ControllerDefinition& controller, const std::int64_t& clock, int baud, bool parity_inhibited,
             bool accelerate)
    : clock_(clock), accelerate_(accelerate), baud_(baud), uart_period_(static_cast<int>(kCpuHz / (16LL * baud))),
      wave_filter_(7200 / baud), wave_short_(2400 / baud), wave_long_(4800 / baud),
      tape_a_({}, read_tape, clock, static_cast<double>(kCpuHz), 1),
      tape_b_({}, read_tape, clock, static_cast<double>(kCpuHz), 2) {
  tape_a_.add_buttons(controller);
  tape_b_.add_buttons(controller);
  uart_.configure(8, !parity_inhibited, true, 1);
  uart_.reset();
  input_length_ = 0;
  input_level_ = false;
  input_bit_ = true;
  output_half_ = wave_short_;
  output_length_ = wave_short_;
  output_level_ = true;
  next_uart_ = clock_ + uart_period_;
  next_sample_ = clock_;
  sampling_ = false;
}

void Lx385::attach(SlotBay& bay) {
  tape_a_slot_ = bay.attach(tape_a_);
  tape_b_slot_ = bay.attach(tape_b_);
  tape_a_.set_slot_number(tape_a_slot_);
  tape_b_.set_slot_number(tape_b_slot_);
}

void Lx385::motor_off() {
  tape_a_.motor(false);
  tape_b_.motor(false);
}

void Lx385::run_on_to_byte() {
  // At most so far for one look at the status, about one byte at 1200 baud, as the program may be waiting for a key
  // too.
  constexpr std::int64_t kFurthest = kCpuHz / 120;
  const bool second = (control_ & 0x08) != 0;
  devices::TapeDeck& deck = (second ? tape_b_ : tape_a_).deck();
  std::int64_t passed = 0;
  while (!uart_.data_available() && passed < kFurthest && deck.playing()) {
    deck.advance(clock_, kSamplePeriod);
    passed += kSamplePeriod;
    run_to(clock_ + passed);
  }
  next_sample_ -= passed;
  next_uart_ -= passed;
}

std::uint8_t Lx385::read_status() {
  // Two looks in a row that find no byte are a wait for one.
  const bool recording = tape_a_.deck().recording() || tape_b_.deck().recording();
  if (accelerate_ && sampling_ && !recording && !uart_.data_available()) {
    if (waiting_) {
      run_on_to_byte();
    }
    waiting_ = true;
  }
  std::uint8_t value = 0xC0;
  if (uart_.overrun()) {
    value = static_cast<std::uint8_t>(value | 0x01);
  }
  if (uart_.framing_error()) {
    value = static_cast<std::uint8_t>(value | 0x02);
  }
  if (uart_.parity_error()) {
    value = static_cast<std::uint8_t>(value | 0x04);
  }
  if (uart_.buffer_empty()) {
    value = static_cast<std::uint8_t>(value | 0x08);
  }
  if (uart_.data_available()) {
    value = static_cast<std::uint8_t>(value | 0x10);
  }
  if (uart_.end_of_character()) {
    value = static_cast<std::uint8_t>(value | 0x20);
  }
  return value;
}

std::uint8_t Lx385::read_data() {
  waiting_ = false;
  return uart_.receive();
}

void Lx385::write_control(std::uint8_t value) {
  const bool uart_reset = (value & 0x03) == 0x00;
  const bool uart_rdav = (value & 0x03) == 0x01;
  const std::uint8_t changed = static_cast<std::uint8_t>((control_ ^ value) & 0x1C);
  control_ = value;
  if (uart_reset) {
    uart_.reset();
  }
  if (uart_rdav) {
    uart_.clear_dav();
  }
  if ((changed & 0x18) == 0) {
    return;
  }
  // The recorder's motor relay: each is closed while its enable line is low.
  const bool motor_a = (value & 0x08) == 0;
  const bool motor_b = (value & 0x10) == 0;
  tape_a_.motor(motor_a);
  tape_b_.motor(motor_b);
  if (motor_a || motor_b) {
    if (!sampling_) {
      sampling_ = true;
      next_sample_ = clock_;
    }
  } else {
    sampling_ = false;
  }
}

void Lx385::sample_tick(std::int64_t /*now*/) {
  Cassette& selected = (control_ & 0x08) != 0 ? tape_b_ : tape_a_;
  // The input circuit: a rising edge of the tape's signal ends one tone cycle.
  ++input_length_;
  const bool level = selected.deck().playing() && selected.ear();
  if (level && !input_level_) {
    // A cycle shorter than the filter is a 1 tone, a longer one a 0 tone; a long gap (no signal) leaves a 1.
    input_bit_ = input_length_ < wave_filter_ || input_length_ > 0x20;
    input_length_ = 0;
    uart_.set_si(input_bit_);
  }
  input_level_ = level;

  // The output circuit: a square wave whose half period the UART's serial output chooses.
  if (--output_length_ <= 0) {
    if (output_level_) {
      output_level_ = false;
    } else {
      output_level_ = true;
      output_half_ = uart_.so() ? wave_short_ : wave_long_;
    }
    selected.output(output_level_);
    output_length_ = output_half_;
  }
}

void Lx385::run_to(std::int64_t limit) {
  while (true) {
    const std::int64_t next_sample = sampling_ ? next_sample_ : INT64_MAX;
    const std::int64_t next = std::min(next_sample, next_uart_);
    if (next > limit) {
      break;
    }
    if (next_sample <= next_uart_) {
      next_sample_ += kSamplePeriod;
      sample_tick(next_sample_);
    } else {
      next_uart_ += uart_period_;
      uart_.rx_clock();
      if ((control_ & 0x04) != 0) {
        uart_.tx_clock();
      }
    }
  }
}

// ---- the UART ----

void Lx385::Uart::configure(int data_bits, bool parity, bool even, int stop_bits) {
  data_bits_ = data_bits;
  parity_ = parity;
  even_ = even;
  stop_bits_ = stop_bits;
}

void Lx385::Uart::reset() {
  rx_state_ = RxState::Idle;
  rx_clocks_ = 0;
  rx_bit_ = 0;
  rx_shift_ = 0;
  rx_data_ = 0;
  dav_ = false;
  eoc_ = false;
  overrun_ = false;
  parity_error_ = false;
  framing_error_ = false;
  tx_pending_ = false;
  tx_active_ = false;
  tx_clocks_ = 0;
  tx_index_ = 0;
  tx_out_ = true;
}

bool Lx385::Uart::parity_of(std::uint8_t value) const {
  bool parity = false;
  for (int bit = 0; bit < data_bits_; ++bit) {
    parity = parity != ((value >> bit & 1) != 0);
  }
  return even_ ? parity : !parity;
}

void Lx385::Uart::transmit(std::uint8_t value) {
  if (tx_pending_) {
    return;
  }
  tx_buffer_ = value;
  tx_pending_ = true;
}

std::uint8_t Lx385::Uart::receive() {
  dav_ = false;
  eoc_ = false;
  return rx_data_;
}

void Lx385::Uart::rx_clock() {
  switch (rx_state_) {
  case RxState::Idle:
    if (!si_) {
      rx_state_ = RxState::Start;
      rx_clocks_ = 0;
    }
    break;
  case RxState::Start:
    if (++rx_clocks_ >= 8) {
      if (!si_) {
        rx_state_ = RxState::Data;
        rx_bit_ = 0;
        rx_shift_ = 0;
        rx_clocks_ = 0;
      } else {
        rx_state_ = RxState::Idle;
      }
    }
    break;
  case RxState::Data:
    if (++rx_clocks_ >= 16) {
      rx_clocks_ = 0;
      if (si_) {
        rx_shift_ = static_cast<std::uint8_t>(rx_shift_ | (1u << rx_bit_));
      }
      if (++rx_bit_ >= data_bits_) {
        rx_state_ = parity_ ? RxState::Parity : RxState::Stop;
      }
    }
    break;
  case RxState::Parity:
    if (++rx_clocks_ >= 16) {
      rx_clocks_ = 0;
      parity_error_ = si_ != parity_of(rx_shift_);
      rx_state_ = RxState::Stop;
    }
    break;
  case RxState::Stop:
    if (++rx_clocks_ >= 16) {
      rx_clocks_ = 0;
      framing_error_ = !si_;
      overrun_ = dav_;
      rx_data_ = static_cast<std::uint8_t>(rx_shift_ & ((1u << data_bits_) - 1));
      dav_ = true;
      eoc_ = true;
      rx_state_ = RxState::Idle;
    }
    break;
  }
}

void Lx385::Uart::tx_clock() {
  if (!tx_active_) {
    if (!tx_pending_) {
      tx_out_ = true;
      return;
    }
    tx_pending_ = false;
    tx_active_ = true;
    tx_clocks_ = 0;
    tx_index_ = 0;
    tx_out_ = false; // start bit
    return;
  }
  if (++tx_clocks_ < 16) {
    return;
  }
  tx_clocks_ = 0;
  ++tx_index_;
  if (tx_index_ <= data_bits_) {
    tx_out_ = ((tx_buffer_ >> (tx_index_ - 1)) & 1u) != 0;
    return;
  }
  if (parity_ && tx_index_ == data_bits_ + 1) {
    tx_out_ = parity_of(tx_buffer_);
    return;
  }
  const int stop_index = parity_ ? data_bits_ + 2 : data_bits_ + 1;
  if (tx_index_ <= stop_index + stop_bits_ - 1) {
    tx_out_ = true;
    return;
  }
  // The frame is out: start the next byte at once if one waits.
  if (tx_pending_) {
    tx_pending_ = false;
    tx_index_ = 0;
    tx_out_ = false;
    return;
  }
  tx_active_ = false;
  tx_out_ = true;
}

void Lx385::Uart::sync_state(emu::StateArchive& archive) {
  archive.section("uart", 1, [&] {
    archive.sync("rx_state", rx_state_);
    archive.sync("si", si_);
    archive.sync("rx_clocks", rx_clocks_);
    archive.sync("rx_bit", rx_bit_);
    archive.sync("rx_shift", rx_shift_);
    archive.sync("rx_data", rx_data_);
    archive.sync("dav", dav_);
    archive.sync("eoc", eoc_);
    archive.sync("overrun", overrun_);
    archive.sync("parity_error", parity_error_);
    archive.sync("framing_error", framing_error_);
    archive.sync("tx_buffer", tx_buffer_);
    archive.sync("tx_pending", tx_pending_);
    archive.sync("tx_active", tx_active_);
    archive.sync("tx_clocks", tx_clocks_);
    archive.sync("tx_index", tx_index_);
    archive.sync("tx_out", tx_out_);
  });
}

void Lx385::sync_state(emu::StateArchive& archive) {
  archive.section("lx385", 2, [&] {
    archive.sync("control", control_);
    if (archive.section_version() >= 2) {
      archive.sync("waiting", waiting_);
    }
    archive.sync("input_length", input_length_);
    archive.sync("input_level", input_level_);
    archive.sync("input_bit", input_bit_);
    archive.sync("output_length", output_length_);
    archive.sync("output_level", output_level_);
    archive.sync("output_half", output_half_);
    archive.sync("next_sample", next_sample_);
    archive.sync("next_uart", next_uart_);
    archive.sync("sampling", sampling_);
    uart_.sync_state(archive);
    tape_a_.sync_state(archive);
    tape_b_.sync_state(archive);
  });
}

} // namespace vitrine::cores
