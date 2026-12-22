// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// National Semiconductor's INS8250 family of asynchronous receiver-transmitters: the 8250 of the PC's first serial
// cards, the AT's 16450, and the 16550A with its FIFOs. Written from National's data sheets.
//
// It works in whole characters, each of which takes its time on the line: the machine takes what the chip sends with
// take_sent() and gives it what arrives with receive().
class Ins8250 {
public:
  // The 16550 is the first one, whose FIFOs didn't work: it says so in its interrupt identification.
  enum class Model : std::uint8_t { k8250, k16450, k16550, k16550A };

  // What receive() can say of a character, as the line status register has them.
  static constexpr std::uint8_t kParityError = 0x04;
  static constexpr std::uint8_t kFramingError = 0x08;
  static constexpr std::uint8_t kBreak = 0x10;

  // The modem inputs and outputs, true when active (low on the pin).
  struct ModemInputs {
    bool clear_to_send = false;
    bool data_set_ready = false;
    bool ring_indicator = false;
    bool carrier_detect = false;
  };

  explicit Ins8250(Model model = Model::k16450) : model_(model) { reset(); }

  void reset();

  std::uint8_t read(int address);
  void write(int address, std::uint8_t value);
  // read() without its effects, for a debugger.
  [[nodiscard]] std::uint8_t peek(int address) const;

  // Clocks of the crystal: 1.8432 MHz on a PC.
  void clock(std::int64_t clocks);
  // Clocks to the next thing that happens by itself, or a large number.
  [[nodiscard]] std::int64_t next_event() const;

  // A character that has left the chip. False if there is none.
  bool take_sent(std::uint8_t& value);
  // A character from the line, once its last bit is in.
  void receive(std::uint8_t value, std::uint8_t errors = 0);
  void set_modem_inputs(const ModemInputs& inputs);

  [[nodiscard]] bool interrupt() const { return (interrupt_id() & 1) == 0; }
  // PC cards only connect the interrupt while OUT2 is active.
  [[nodiscard]] bool out2() const { return modem_output(0x08); }
  [[nodiscard]] bool out1() const { return modem_output(0x04); }
  [[nodiscard]] bool request_to_send() const { return modem_output(0x02); }
  [[nodiscard]] bool data_terminal_ready() const { return modem_output(0x01); }
  // SOUT held at a space.
  [[nodiscard]] bool sending_break() const { return (line_control_ & 0x40) != 0 && !loopback(); }

  // Clocks from a character's start bit to the end of its last stop bit; 0 with a divisor of 0.
  [[nodiscard]] std::int64_t character_clocks() const;
  [[nodiscard]] int divisor() const { return divisor_; }
  [[nodiscard]] std::uint8_t line_control() const { return line_control_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kFifoSize = 16;

  // Received or waiting characters. Without the FIFOs only the first place is used.
  struct Fifo {
    std::array<std::uint8_t, kFifoSize> values{};
    std::array<std::uint8_t, kFifoSize> errors{};
    int first = 0;
    int count = 0;

    void clear() { first = count = 0; }
    void push(std::uint8_t value, std::uint8_t error);
    std::uint8_t pop();
  };

  [[nodiscard]] bool loopback() const { return (modem_control_ & 0x10) != 0; }
  [[nodiscard]] bool modem_output(int bit) const { return (modem_control_ & bit) != 0 && !loopback(); }
  [[nodiscard]] bool fifos_on() const { return (fifo_control_ & 1) != 0; }
  [[nodiscard]] int receive_trigger() const;
  [[nodiscard]] std::uint8_t interrupt_id() const;
  [[nodiscard]] std::uint8_t line_status() const;
  void write_fifo_control(std::uint8_t value);
  void write_transmitter(std::uint8_t value);
  void start_transmission();
  void finish_transmission();
  void store_received(std::uint8_t value, std::uint8_t errors);
  void show_first_errors();
  void update_modem_status();

  Model model_;
  ModemInputs inputs_;
  Fifo received_;
  Fifo waiting_;
  std::uint8_t last_received_ = 0; // what the receiver buffer reads when nothing is in it
  std::uint8_t interrupt_enable_ = 0;
  std::uint8_t fifo_control_ = 0;
  std::uint8_t line_control_ = 0;
  std::uint8_t modem_control_ = 0;
  std::uint8_t line_errors_ = 0; // OE, PE, FE and BI, until the line status is read
  std::uint8_t modem_status_ = 0;
  std::uint8_t scratch_ = 0;
  std::uint16_t divisor_ = 0;
  bool transmitter_interrupt_ = false; // the THR has emptied, and nobody has asked yet
  bool receive_timeout_ = false;
  std::int64_t timeout_clocks_ = 0; // since the receiver FIFO was last touched
  bool shifting_ = false;
  std::uint8_t shift_value_ = 0;
  std::int64_t shift_clocks_ = 0; // to the end of the character on its way out
  bool sent_ = false;
  std::uint8_t sent_value_ = 0;
};

} // namespace vitrine::devices
