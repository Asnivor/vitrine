// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/ins8250/ins8250.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// What Zilog's eZ80F92 has beside its processor: six timers, three ports, two serial ports, the SPI and I2C
// controllers, the watchdog and the priorities of their interrupts. The machine keeps the memories and their
// registers (chip selects, on-chip RAM, flash). Written from Zilog's product specification PS0153.
//
// Time is given with advance() after each instruction. Events that nothing asks about in between are worked out when
// they are due, or when a register is read or written.
class Ez80F92 {
public:
  static constexpr int kTimers = 6;
  static constexpr int kResetClocks = 257; // from a reset to the first fetch
  enum Port : int { kPortB = 0, kPortC = 1, kPortD = 2 };
  enum class Watchdog : std::uint8_t { kNothing, kNmi, kReset };

  explicit Ez80F92(std::int64_t clock_hz) : clock_hz_(clock_hz) { reset(); }

  // The processor's reset. After the watchdog's own, its control register says that it was that.
  void reset(bool by_watchdog = false);

  // Whether an I/O address is one of these registers.
  [[nodiscard]] static constexpr bool has(int address) {
    return (address >= 0x80 && address <= 0xA5) || (address >= 0xB8 && address <= 0xBC) ||
           (address >= 0xC0 && address <= 0xD7);
  }
  [[nodiscard]] std::uint8_t read(int address);
  void write(int address, std::uint8_t value);

  void advance(int clocks) {
    waiting_ += clocks;
    if (waiting_ >= until_) {
      catch_up();
    }
  }

  // The low byte of the highest interrupt's vector, or -1 for none.
  [[nodiscard]] int interrupt() const { return vector_; }
  // What the watchdog did since the last call.
  [[nodiscard]] Watchdog take_watchdog();

  // The levels on a port's pins, for those that are inputs.
  void set_pins(Port port, std::uint8_t levels);
  void set_pin(Port port, int pin, bool level);
  // A port's output register, and which pins it drives.
  [[nodiscard]] std::uint8_t output(Port port) const { return ports_[port].output; }
  [[nodiscard]] std::uint8_t driven(Port port) const;

  // The serial ports: 0 has PD0 to PD7, 1 has PC0 to PC7. Their clear-to-send inputs are on pin 3, which is set here.
  bool take_sent(int port, std::uint8_t& value);
  void receive(int port, std::uint8_t value);
  void set_clear_to_send(int port, bool on);
  [[nodiscard]] bool request_to_send(int port) const { return serial_[port].request_to_send(); }
  // Clocks for one character.
  [[nodiscard]] std::int64_t character_clocks(int port) const { return serial_[port].character_clocks(); }

  // A byte that the SPI master has begun to send, and what came back in its place, which the machine gives at once.
  bool take_spi(std::uint8_t& value);
  void answer_spi(std::uint8_t value) { spi_shift_ = value; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Timer {
    std::uint8_t control = 0;
    std::uint16_t reload = 0;
    std::uint32_t counter = 0; // 0 counts as 65536
    std::uint8_t high = 0;     // latched when the low byte is read
    int step = 0;
    int due = 0; // clocks to the interrupt after the counter ran out

    [[nodiscard]] bool on() const { return (control & 1) != 0; }
    [[nodiscard]] int divider() const { return 4 << (2 * ((control >> 2) & 3)); }
    [[nodiscard]] std::int64_t next() const;
    void run(std::int64_t clocks);
  };
  struct PortState {
    std::uint8_t outside = 0; // what is put on the pins
    std::uint8_t levels = 0;  // and what is on them, with the chip's own outputs
    std::uint8_t output = 0;
    std::uint8_t direction = 0xFF;
    std::uint8_t alternate1 = 0;
    std::uint8_t alternate2 = 0;
    std::uint8_t edges = 0; // interrupts that an edge left

    [[nodiscard]] std::uint8_t interrupts() const;
  };

  void catch_up();
  void update();
  void run_watchdog(std::int64_t clocks);
  [[nodiscard]] std::int64_t watchdog_next() const;
  void write_watchdog(std::uint8_t value);
  void write_port(PortState& port, std::uint8_t value);
  void change_levels(PortState& port, std::uint8_t levels);

  std::int64_t clock_hz_;
  std::int64_t waiting_ = 0; // clocks that have passed and are not worked out yet
  std::int64_t until_ = 0;
  int vector_ = -1;

  std::array<Timer, kTimers> timers_{};
  std::uint8_t timer_inputs_ = 0;
  std::array<PortState, 3> ports_{};
  std::array<Ins8250, 2> serial_{Ins8250(Ins8250::Model::k16550A), Ins8250(Ins8250::Model::k16550A)};

  std::uint16_t spi_divisor_ = 2;
  std::uint8_t spi_control_ = 0x04;
  std::uint8_t spi_status_ = 0;
  std::uint8_t spi_received_ = 0;
  std::uint8_t spi_sent_ = 0;
  std::uint8_t spi_shift_ = 0xFF;
  std::int64_t spi_clocks_ = 0; // to the end of the byte on its way
  bool spi_started_ = false;

  std::uint8_t i2c_control_ = 0;
  std::uint8_t i2c_status_ = 0xF8;
  std::uint8_t i2c_data_ = 0;
  std::uint8_t i2c_address_ = 0;
  std::uint8_t i2c_extended_ = 0;

  std::uint8_t watchdog_control_ = 0;
  std::int64_t watchdog_count_ = 0;
  std::int64_t crystal_ = 0; // the 32,768 Hz crystal's phase, in parts of the processor's clock
  bool watchdog_running_ = false;
  bool watchdog_half_ = false; // A5 has been written, and 5A may follow
  Watchdog watchdog_event_ = Watchdog::kNothing;
};

} // namespace vitrine::devices
