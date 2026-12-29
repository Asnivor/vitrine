// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Copyright (c) Olivier Galibert
// Derived from: MAME @ 0e74339f6b src/mame/apple/mesh.cpp (the registers, the
//               sequencer's steps and what ends each)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/scsi/bus_target/scsi_bus_target.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Apple's MESH ("Macintosh Enhanced SCSI Hardware") as an initiator with asynchronous transfers: one command for each
// step of the bus, a 16-byte FIFO and a transfer counter (README.md). Its DMA side is taken a byte at a time.
class MeshScsi {
public:
  static constexpr int kIds = 7;

  // What the chip's three status outputs say, which the DMA channel's commands can wait for.
  struct Status {
    bool done = false;
    bool exception = false;
    bool error = false;
  };

  // `clock`: what the times count, in hertz. `version`: what the ID register holds.
  MeshScsi(std::uint32_t clock, std::uint8_t version) : clock_(clock), version_(version) {}

  // A drive at an ID; null for none.
  void connect(int id, ScsiBusTarget* target) { targets_[static_cast<std::size_t>(id)] = target; }
  void reset(std::uint64_t now);

  std::uint8_t read(int reg, std::uint64_t now);
  void write(int reg, std::uint8_t value, std::uint64_t now);

  // The DMA side. A byte may go only while data_request() says so.
  [[nodiscard]] bool data_request() const;
  std::uint8_t dma_read(std::uint64_t now);
  void dma_write(std::uint8_t value, std::uint64_t now);

  // Brings the bus up to `now`.
  void advance(std::uint64_t now) { run(now); }
  [[nodiscard]] Status status() const { return {done_, exception_ != 0, error_ != 0}; }
  [[nodiscard]] bool interrupt() const { return (interrupt_flags() & interrupt_mask_) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kFifoSize = 16;

  enum class State : std::uint8_t {
    kIdle,
    kWaitFree,    // arbitration: the bus is in use
    kAssert,      // our ID goes on it
    kArbitrated,  // and is looked at
    kSelect,      // SEL is up, until a target answers or the time is over
    kWaitBusFree, // the end of a connection
    kTransfer,    // waiting for REQ
    kAcknowledge  // ACK is up, until REQ goes
  };

  void run(std::uint64_t now);
  bool step(std::uint64_t now);
  bool step_transfer();
  void collect();
  void start(std::uint8_t sequence, std::uint64_t now);
  void finish();
  void count_down();
  void push(std::uint8_t value);
  std::uint8_t pop();
  [[nodiscard]] int command() const;
  [[nodiscard]] bool transfers() const;
  [[nodiscard]] bool sends() const;
  [[nodiscard]] bool counted_out() const { return started_ && count_ == 0; }
  [[nodiscard]] std::uint8_t interrupt_flags() const;
  [[nodiscard]] std::uint64_t nanoseconds(std::uint64_t time) const { return time * clock_ / 1'000'000'000 + 1; }

  std::uint32_t clock_;
  std::uint8_t version_;
  std::array<ScsiBusTarget*, kIds> targets_{};
  ScsiTargetLines lines_;
  ScsiInitiatorLines initiator_;

  std::array<std::uint8_t, kFifoSize> fifo_{};
  std::uint8_t fifo_count_ = 0;
  std::uint32_t count_ = 0;
  bool started_ = false; // a byte has been counted, so that a count of 0 is the end and not 64K
  std::uint8_t sequence_ = 0;
  std::uint8_t exception_ = 0;
  std::uint8_t error_ = 0;
  std::uint8_t interrupt_mask_ = 0;
  bool done_ = false;
  std::uint8_t source_ = 7;
  std::uint8_t destination_ = 0;
  std::uint8_t sync_ = 0;
  std::uint8_t timeout_ = 0;

  State state_ = State::kIdle;
  std::uint64_t due_ = 0;
  bool connected_ = false;
};

} // namespace vitrine::devices
