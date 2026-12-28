// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/scc68070.cpp, scc68070.h, Copyright (c) Ryan Holtz

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace vitrine::devices {

// What the Philips SCC68070 has beside its processor: interrupts, a UART, an I2C bus, three timers, two DMA channels
// and the registers of a memory manager. The processor itself is a machine's own copy of Moira; see README.md.
class Scc68070 {
public:
  enum class Line : std::uint8_t { In2, In4, In5, Nmi }; // by their level, as long as they are held

  struct DmaChannel {
    std::uint8_t status = 0;
    std::uint8_t error = 0;
    std::uint8_t device_control = 0;
    std::uint8_t operation = 0;
    std::uint8_t sequence = 0;
    std::uint8_t control = 0;
    std::uint16_t count = 0; // of words
    std::uint32_t memory = 0;
    std::uint32_t device = 0;

    [[nodiscard]] bool to_memory() const { return (operation & 0x80) != 0; }
  };

  explicit Scc68070(int clock_hz) : clock_hz_(clock_hz) { reset(); }

  // The chip's reset, and what the RESET instruction does as well.
  void reset();
  void run(int cycles);

  // The registers from 80000000h on, which only the supervisor sees; `offset` is from there.
  [[nodiscard]] std::uint8_t read(std::uint32_t offset);
  [[nodiscard]] std::uint8_t peek(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint8_t value);

  void set_line(Line line, bool on) { lines_[static_cast<std::size_t>(line)] = on; }
  // These two are kept from the moment they rise until they are taken, at a level that is set.
  void set_int1(bool on) { latch(int1_, on, 0x80); }
  void set_int2(bool on) { latch(int2_, on, 0x08); }

  // The highest interrupt that waits, 0 for none.
  [[nodiscard]] int level() const;
  // Takes the interrupt. Gives its vector, or nothing if it comes from one of the lines, whose device has it.
  [[nodiscard]] std::optional<std::uint8_t> acknowledge(int level);

  [[nodiscard]] DmaChannel& dma(std::size_t channel) { return dma_[channel]; }

  // A character that comes in at the UART.
  void receive(std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kSegments = 8;

  struct Segment {
    std::uint16_t attributes = 0;
    std::uint16_t length = 0;
    std::uint16_t number = 0;
    std::uint16_t base = 0;
  };
  enum class Transfer : std::uint8_t { None, Address, Send, Receive, Stop };

  void latch(bool& line, bool on, unsigned bit) {
    if (on && !line) {
      latched_ |= static_cast<std::uint8_t>(bit);
    }
    line = on;
  }

  void restart_timer() { timer_left_ = kTimerCycles * (0x10000 - timers_[0]); }
  [[nodiscard]] std::uint16_t timer_now() const {
    return static_cast<std::uint16_t>(0x10000 - timer_left_ / kTimerCycles);
  }

  [[nodiscard]] std::uint8_t peek_timer(std::uint32_t offset) const;
  void write_timer(std::uint32_t offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_dma(std::uint32_t offset) const;
  void write_dma(std::uint32_t offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_mmu(std::uint32_t offset) const;
  void write_mmu(std::uint32_t offset, std::uint8_t value);

  void write_uart(unsigned number, std::uint8_t value);
  void command_uart(std::uint8_t value);
  void send();
  void check_sender();
  [[nodiscard]] bool sends() const { return (uart_command_ >> 2 & 3) == 1; }
  [[nodiscard]] int uart_character(unsigned speed) const;

  void write_bus_status(std::uint8_t value);
  void begin_transfer(Transfer transfer, int clocks);
  void end_transfer();

  static constexpr int kTimerCycles = 96;

  int clock_hz_;
  std::array<bool, 4> lines_{};
  bool int1_ = false;
  bool int2_ = false;
  std::uint8_t latched_ = 0;  // the levels of both, and in bits 7 and 3 that they wait
  std::uint8_t levels_1_ = 0; // of the I2C bus and the timers
  std::uint8_t levels_2_ = 0; // of the UART's two sides
  bool timer_interrupt_ = false;
  bool bus_interrupt_ = false;
  bool receive_interrupt_ = false;
  bool send_interrupt_ = false;

  std::uint8_t timer_status_ = 0;
  std::uint8_t timer_control_ = 0;
  std::uint16_t reload_ = 0;
  std::array<std::uint16_t, 3> timers_{};
  int timer_left_ = 0; // cycles until the first timer runs over

  std::uint8_t uart_mode_ = 0;
  std::uint8_t uart_status_ = 0;
  std::uint8_t uart_clock_ = 0;
  std::uint8_t uart_command_ = 0;
  std::uint8_t received_ = 0;
  std::uint8_t to_send_ = 0;
  int sending_left_ = 0; // cycles until the character is out

  std::uint8_t bus_data_ = 0;
  std::uint8_t bus_address_ = 0;
  std::uint8_t bus_status_ = 0;
  std::uint8_t bus_control_ = 0;
  std::uint8_t bus_clock_ = 0;
  Transfer transfer_ = Transfer::None;
  int transfer_left_ = 0;

  std::array<DmaChannel, 2> dma_{};
  std::uint8_t mmu_control_ = 0;
  std::array<Segment, kSegments> segments_{};
};

// What an instruction takes on the SCC68070, whose timing isn't the 68000's: with memories that don't make it wait.
// `next` is the word after the opcode and `data` the data registers before it.
[[nodiscard]] int scc68070_cycles(std::uint16_t opcode, std::uint16_t next, const std::array<std::uint32_t, 8>& data);
// What comes on top when an exception is taken.
[[nodiscard]] int scc68070_exception_cycles(unsigned vector);
// And for a DBcc that isn't ended by its condition.
inline constexpr int kScc68070LoopCycles = 3;

} // namespace vitrine::devices
