// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/cassette.h"
#include "cores/shared/slot_bay.h"
#include "emu/core.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores {

// The LX385 cassette interface: an AY-3-1015 / CDP1854 UART at ports EE (data) and EF (status on a read, control on a
// write), and the circuit that turns the tape recorder's tones into the UART's serial input and back.
//
// Read of EF:  bit 0 overrun, 1 framing error, 2 parity error, 3 transmit buffer empty, 4 data available,
//              5 end of character, 6 and 7 one.
// Write of EF: bits 1-0 00 resets the UART, 01 resets data available (the monitor pulses it before each read);
//              bit 2 transmit clock enable; bit 3 /TAPEA and bit 4 /TAPEB, low to run that recorder.
//
// On the tape a data bit is eight cycles of the 1 tone or four of the 0 tone, the tones scaled with the baud rate
// (1200 baud: 9600 and 4800 Hz; 600: 4800 and 2400; 300: 2400 and 1200). The interface measures the length of each
// tone cycle at 38.4 kHz: shorter than 7200/baud samples is a 1, longer a 0. The UART is clocked at 16 times the baud
// rate: 8 data bits, even parity (unless the parity jumpering inhibits it) and one stop bit.
class Lx385 {
public:
  // `accelerate`: a program that waits for the next byte gets it at once, the tape and the UART being run on to it.
  Lx385(emu::ControllerDefinition& controller, const std::int64_t& clock, int baud, bool parity_inhibited,
        bool accelerate);

  // Attaches both recorders' slots (the UART shares one; the other is the second recorder the monitor's B chooses).
  void attach(SlotBay& bay);

  void sample(const emu::InputFrame& input) {
    tape_a_.sample(input);
    tape_b_.sample(input);
  }
  void motor_off();

  // Ports EE and EF.
  [[nodiscard]] std::uint8_t read_data();
  void write_data(std::uint8_t value) { uart_.transmit(value); }
  [[nodiscard]] std::uint8_t read_status();
  void write_control(std::uint8_t value);

  // Runs the 38.4 kHz sampler and output oscillator and the UART's 16x clock up to `limit`.
  void run_to(std::int64_t limit);

  Cassette& tape_a() { return tape_a_; }
  Cassette& tape_b() { return tape_b_; }
  void sync_state(emu::StateArchive& archive);

  static constexpr int kSamplePeriod = 50; // 1.92 MHz / 38400
  static constexpr std::int64_t kCpuHz = 1'920'000;

private:
  void run_on_to_byte();

  // The AY-3-1015's pins, as the LX385 wires them.
  class Uart {
  public:
    void configure(int data_bits, bool parity, bool even, int stop_bits);
    void reset();
    void rx_clock();
    void tx_clock();
    void transmit(std::uint8_t value);
    [[nodiscard]] std::uint8_t receive();
    void set_si(bool level) { si_ = level; }
    [[nodiscard]] bool so() const { return tx_out_; }
    void clear_dav() { dav_ = false; }

    [[nodiscard]] bool overrun() const { return overrun_; }
    [[nodiscard]] bool framing_error() const { return framing_error_; }
    [[nodiscard]] bool parity_error() const { return parity_error_; }
    [[nodiscard]] bool buffer_empty() const { return !tx_pending_ && !tx_active_; }
    [[nodiscard]] bool data_available() const { return dav_; }
    [[nodiscard]] bool end_of_character() const { return eoc_; }
    void sync_state(emu::StateArchive& archive);

  private:
    [[nodiscard]] bool parity_of(std::uint8_t value) const;

    int data_bits_ = 8;
    bool parity_ = true;
    bool even_ = true;
    int stop_bits_ = 1;

    // Receiver.
    enum class RxState { Idle, Start, Data, Parity, Stop };
    RxState rx_state_ = RxState::Idle;
    bool si_ = true;
    int rx_clocks_ = 0;
    int rx_bit_ = 0;
    std::uint8_t rx_shift_ = 0;
    std::uint8_t rx_data_ = 0;
    bool dav_ = false;
    bool eoc_ = false;
    bool overrun_ = false;
    bool parity_error_ = false;
    bool framing_error_ = false;

    // Transmitter.
    std::uint8_t tx_buffer_ = 0;
    bool tx_pending_ = false;
    bool tx_active_ = false;
    int tx_clocks_ = 0;
    int tx_index_ = 0; // 0 start, 1..data, parity, stop
    bool tx_out_ = true;
  };

  void sample_tick(std::int64_t now);

  const std::int64_t& clock_;
  bool accelerate_;
  bool waiting_ = false; // the last look at the status found no byte
  int baud_ = 1200;
  int uart_period_ = 100; // CPU cycles of one 16x clock: 1.92 MHz / (16 x baud)
  int wave_filter_ = 6;
  int wave_short_ = 2;
  int wave_long_ = 4;
  Cassette tape_a_;
  Cassette tape_b_;
  std::size_t tape_a_slot_ = 0;
  std::size_t tape_b_slot_ = 0;
  Uart uart_;

  std::uint8_t control_ = 0;
  // The input circuit: the length of the tone cycle under way and the last decoded bit.
  int input_length_ = 0;
  bool input_level_ = false;
  bool input_bit_ = true;
  // The output oscillator.
  int output_length_ = 0;
  bool output_level_ = true;
  int output_half_ = 2;

  std::int64_t next_sample_ = 0;
  std::int64_t next_uart_ = 0;
  bool sampling_ = false;
};

} // namespace vitrine::cores
