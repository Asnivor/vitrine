// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Tyson Smith
// Derived from: MAME @ db241df3f0
//               src/devices/machine/wd33c9x.cpp (the registers, the status codes, the order of a combination
// command's phases)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/scsi/chain/scsi_chain.h"
#include "emu/state_archive.h"

#include <array>
#include <climits>
#include <cstdint>

namespace vitrine::devices {

// Western Digital's WD33C93A SCSI bus interface controller ("SBIC") as an initiator, as in the Amiga 3000. Written from
// the chip's data sheet, and MAME's device for the codes and the combination commands.
//
// Time is in the chip's input clocks. The machine calls run_to() no later than next_event(), or later: the chip then
// catches up in order, and stops where it waits for a byte (data_request()). Handshakes are the target's, one step
// each.
class Wd33c93 {
public:
  // The auxiliary status register's bits.
  static constexpr std::uint8_t kDataReady = 0x01;      // DBR
  static constexpr std::uint8_t kBusy = 0x20;           // BSY
  static constexpr std::uint8_t kCommandIgnored = 0x40; // LCI
  static constexpr std::uint8_t kInterrupt = 0x80;      // INT

  explicit Wd33c93(ScsiChain& bus) : bus_(bus) {}

  void reset(std::int64_t clock); // the MR pin
  void write_address(std::uint8_t value) { address_ = value & 0x1F; }
  [[nodiscard]] std::uint8_t auxiliary_status() const;
  // The register the address register points at; the pointer moves on after most of them.
  [[nodiscard]] std::uint8_t read(std::int64_t clock);
  void write(std::uint8_t value, std::int64_t clock);

  [[nodiscard]] bool irq() const { return interrupt_; }
  void run_to(std::int64_t clock);
  [[nodiscard]] std::int64_t next_event() const;

  // DMA: the chip has a byte for memory, or wants one from it.
  [[nodiscard]] bool data_request() const { return byte_waiting_ && by_dma_; }
  [[nodiscard]] std::int64_t request_clock() const { return request_clock_; } // since when
  [[nodiscard]] bool data_in() const { return (phase_ & 1) != 0; }
  [[nodiscard]] std::uint8_t dma_read(std::int64_t clock);
  void dma_write(std::uint8_t value, std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t {
    Idle,
    Select,      // arbitration and selection
    Timeout,     // nothing answered
    Transfer,    // TRANSFER INFO and TRANSFER PAD
    Combination, // SELECT-AND-TRANSFER
  };

  void command(std::uint8_t value, std::int64_t clock);
  void start_selection(std::int64_t clock);
  void step(std::int64_t clock);
  void step_transfer(std::int64_t clock);
  void step_combination(std::int64_t clock);
  void offer_byte(std::int64_t clock);
  void take_byte(std::int64_t clock);
  void give_byte(std::uint8_t value, std::int64_t clock);
  void byte_done(std::int64_t clock);
  void finish(std::uint8_t status, std::int64_t clock);
  void raise(std::uint8_t status, std::int64_t clock);
  void disconnect();
  void set_count(std::uint32_t count);
  [[nodiscard]] std::uint32_t count() const;
  [[nodiscard]] int command_length() const;

  [[nodiscard]] std::uint8_t bus_phase() const { return static_cast<std::uint8_t>(bus_.phase()); }

  ScsiChain& bus_;
  std::array<std::uint8_t, 32> registers_{};
  std::uint8_t address_ = 0;
  bool advanced_ = false; // the reset command took the "advanced features" bit
  bool command_ignored_ = false;

  State state_ = State::Idle;
  std::int64_t ready_ = INT64_MAX; // when the state goes on by itself
  bool connected_ = false;
  bool phase_reported_ = false; // the host has been told of the phase the target asks for
  bool message_held_ = false;   // ACK is still asserted for the last byte of a message in
  bool single_byte_ = false;    // the command's SBT bit
  bool pad_ = false;
  std::uint8_t phase_ = 0;
  std::uint8_t data_ = 0;
  bool byte_waiting_ = false; // for the host or the DMA to take or give a byte
  bool by_dma_ = false;
  std::int64_t request_clock_ = 0;

  bool interrupt_ = false;
  std::array<std::uint8_t, 4> pending_{}; // statuses that wait for the host to read the one before
  int pending_count_ = 0;
  std::int64_t interrupt_at_ = INT64_MAX;
};

} // namespace vitrine::devices
