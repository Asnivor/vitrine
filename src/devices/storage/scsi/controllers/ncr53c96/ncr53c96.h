// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0
//               src/devices/machine/ncr53c90.cpp (the order of the sequences' steps, the values of the sequence
//               step register, when a DMA request is made), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/scsi/bus_target/scsi_bus_target.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// NCR's 53C96 SCSI controller as an initiator with asynchronous transfers (README.md): a 16-byte FIFO, a transfer
// counter, and commands that take a target through whole sequences of the bus. Up to seven disks on its bus. Its DMA
// side is 16 bits wide, the first byte in the high half as the Macintosh wires it.
class Ncr53c96 {
public:
  static constexpr int kIds = 7;

  // `clock`: what the times count, in hertz. `chip_clock`: the chip's CLK pin.
  Ncr53c96(std::uint32_t clock, std::uint32_t chip_clock) : clock_(clock), chip_clock_(chip_clock) {}

  // A disk at an ID; null for none.
  void connect(int id, ScsiBusTarget* disk) { disks_[static_cast<std::size_t>(id)] = disk; }
  // The /RESET pin.
  void reset(std::uint64_t now);

  std::uint8_t read(int reg, std::uint64_t now);
  void write(int reg, std::uint8_t value, std::uint64_t now);
  [[nodiscard]] std::uint8_t peek(int reg) const;

  // The DMA port: a word, or a byte. Reading more than there is gives ones for the rest.
  std::uint16_t dma_read_word(std::uint64_t now);
  void dma_write_word(std::uint16_t value, std::uint64_t now);
  std::uint8_t dma_read(std::uint64_t now);
  void dma_write(std::uint8_t value, std::uint64_t now);

  // Brings the bus up to `now`.
  void advance(std::uint64_t now) { run(now); }
  [[nodiscard]] bool data_request() const; // DREQ
  [[nodiscard]] bool interrupt() const { return interrupt_status_ != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kFifoSize = 16;

  enum class State : std::uint8_t {
    kIdle,
    kBusReset,
    kArbitrate,
    kSelect,        // SEL is up, until a target answers or the time is over
    kSelectMessage, // the message after it
    kSelectCommand, // and the command
    kTransfer,
    kPad,
    kStatus, // the "initiator command complete" sequence: the status, then the message
    kStatusMessage,
    kMessageAccepted,
  };
  enum class Dma : std::uint8_t { kNone, kIn, kOut };

  void run(std::uint64_t now);
  bool step(std::uint64_t now);
  bool step_select(std::uint64_t now);
  bool step_transfer();
  void collect();
  void write_command(std::uint8_t value, std::uint64_t now);
  void start_command(std::uint64_t now);
  void next_command(std::uint64_t now);
  void clear();
  void leave_bus();
  void finish(std::uint8_t reason);
  void push(std::uint8_t value);
  std::uint8_t pop();
  void count_down();
  // One byte of a handshake: true once it has moved. `hold` leaves ACK up after a byte received.
  bool send(std::uint8_t value);
  bool receive(std::uint8_t& value);
  bool release_acknowledge();
  [[nodiscard]] bool count_is_zero() const;
  [[nodiscard]] std::uint64_t chip_clocks(std::uint64_t clocks) const { return clocks * clock_ / chip_clock_ + 1; }
  [[nodiscard]] std::uint64_t conversion() const { return clock_conversion_ == 0 ? 8 : clock_conversion_; }

  std::uint32_t clock_;
  std::uint32_t chip_clock_;
  std::array<ScsiBusTarget*, kIds> disks_{};
  ScsiTargetLines targets_;
  ScsiInitiatorLines initiator_;

  std::array<std::uint8_t, kFifoSize> fifo_{};
  std::uint8_t fifo_count_ = 0;
  std::uint16_t count_start_ = 0;
  std::uint16_t count_ = 0;
  std::array<std::uint8_t, 2> commands_{};
  std::uint8_t command_count_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t interrupt_status_ = 0;
  std::uint8_t sequence_step_ = 0;
  std::uint8_t target_ = 0;
  std::uint8_t timeout_ = 0;
  std::uint8_t sync_period_ = 5;
  std::uint8_t sync_offset_ = 0;
  std::uint8_t clock_conversion_ = 2;
  std::array<std::uint8_t, 3> config_{};

  State state_ = State::kIdle;
  std::uint64_t due_ = 0; // when the state's delay is over
  bool connected_ = false;
  bool by_dma_ = false;
  Dma dma_ = Dma::kNone;
  std::uint8_t phase_ = 0;        // that the transfer started in
  bool moved_byte_ = false;       // and whether a byte has gone
  bool hold_acknowledge_ = false; // for a message's last byte, until the program accepts it
};

} // namespace vitrine::devices
