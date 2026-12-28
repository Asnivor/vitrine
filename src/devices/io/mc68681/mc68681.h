// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Motorola's MC68681 DUART (Signetics' SCN2681 is the same without the interrupt vector): two asynchronous serial
// channels, each with a holding register and a shift register to send from and three characters' room to receive in, a
// 16-bit counter or timer, six input pins, eight output pins, and one interrupt line for all of them. Written from the
// data sheet, a character at a time: the line's bits are not modelled.
//
// Time is the machine's clock: run_to() before the registers are touched, and often enough for the interrupt. What a
// channel has sent comes out of take_sent() once its last bit has gone; what arrives goes in by receive().
class Mc68681 {
public:
  enum Channel { kChannelA = 0, kChannelB = 1 };

  // The registers, by their numbers: each is one thing read and another written.
  enum Register {
    kMode = 0,        // MR1 and then MR2, of channel A
    kStatus = 1,      // SRA read, CSRA (the baud rates) written
    kCommand = 2,     // CRA written
    kData = 3,        // the received character read, one to send written
    kInputChange = 4, // IPCR read, ACR written
    kInterrupt = 5,   // ISR read, IMR written
    kCounterHigh = 6,
    kCounterLow = 7,
    kSecondChannel = 8,   // the same four of channel B from here
    kVector = 12,
    kInputPort = 13,  // the pins read, OPCR written
    kStartCounter = 14, // read: start; written: output bits set
    kStopCounter = 15,  // read: stop; written: output bits cleared
  };

  // The interrupt status register's bits.
  static constexpr std::uint8_t kSendReadyA = 0x01;
  static constexpr std::uint8_t kReceivedA = 0x02;
  static constexpr std::uint8_t kCounterReady = 0x08;
  static constexpr std::uint8_t kSendReadyB = 0x10;
  static constexpr std::uint8_t kReceivedB = 0x20;
  static constexpr std::uint8_t kInputChanged = 0x80;

  // A channel's status register.
  static constexpr std::uint8_t kReceiveReady = 0x01;
  static constexpr std::uint8_t kReceiveFull = 0x02;
  static constexpr std::uint8_t kSendReady = 0x04;
  static constexpr std::uint8_t kSendEmpty = 0x08;
  static constexpr std::uint8_t kOverrun = 0x10;

  // `clock_hz` is the machine's clock, in which time is counted; the crystal is the chip's own.
  explicit Mc68681(std::int64_t clock_hz, std::int64_t crystal_hz = 3'686'400)
      : clock_hz_(clock_hz), crystal_hz_(crystal_hz) {}

  void reset();
  void run_to(std::int64_t clock);
  [[nodiscard]] std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);

  // A character from the line. It is lost, and the overrun bit set, if three are waiting already.
  void receive(int channel, std::uint8_t value);
  // Whether the channel's receiver is on and has room: a patient sender waits for it.
  [[nodiscard]] bool can_receive(int channel) const;
  // A character whose last bit has left the channel since this was last called, or -1.
  int take_sent(int channel);

  // The input pins IP0 to IP5, and the output pins OP0 to OP7 (the complement of the register's bits).
  void set_input(int line, bool high);
  [[nodiscard]] std::uint8_t outputs() const { return static_cast<std::uint8_t>(~output_bits_); }
  [[nodiscard]] bool irq() const { return (interrupt_status() & interrupt_mask_) != 0; }
  [[nodiscard]] std::uint8_t vector() const { return vector_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kFifoSize = 3;

  struct Port {
    std::array<std::uint8_t, 2> mode{};
    int mode_pointer = 0;
    std::uint8_t rates = 0; // CSR
    bool receiving = false;
    bool sending = false;
    bool overrun = false;
    std::array<std::uint8_t, kFifoSize> fifo{};
    int fifo_count = 0;
    bool holding = false; // a character waits in the holding register
    std::uint8_t held = 0;
    bool shifting = false;
    std::uint8_t shifted = 0;
    std::int64_t shift_end = 0;
    int sent = -1;
  };

  [[nodiscard]] std::uint8_t status(const Port& port) const;
  [[nodiscard]] std::uint8_t interrupt_status() const;
  [[nodiscard]] std::int64_t character_clocks(const Port& port) const;
  [[nodiscard]] std::int64_t counter_hz() const;
  [[nodiscard]] bool timer_mode() const { return (aux_control_ & 0x40) != 0; }
  [[nodiscard]] static bool looped(const Port& port) { return (port.mode[1] & 0xC0) == 0x80; }
  static void store(Port& port, std::uint8_t value);
  void command(Port& port, std::uint8_t value);
  void start_shift(Port& port, std::int64_t at);
  void run_counter(std::int64_t clocks);
  void sync_port(emu::StateArchive& archive, Port& port);

  std::int64_t clock_hz_;
  std::int64_t crystal_hz_;
  std::int64_t now_ = 0;
  std::array<Port, 2> ports_{};
  std::uint8_t aux_control_ = 0;    // ACR
  std::uint8_t interrupt_mask_ = 0; // IMR
  std::uint8_t vector_ = 0x0F;
  std::uint8_t inputs_ = 0x3F;        // the pins
  std::uint8_t input_changes_ = 0;    // IPCR's high half
  std::uint8_t output_control_ = 0;   // OPCR
  std::uint8_t output_bits_ = 0;      // OPR
  std::uint16_t preset_ = 0;          // CTUR and CTLR
  std::uint16_t count_ = 0;
  bool counting_ = false;             // the counter runs (a timer always does)
  bool counter_ready_ = false;
  std::int64_t counter_fraction_ = 0; // of a count, in units of 1 / clock_hz_
};

} // namespace vitrine::devices
