// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <climits>
#include <cstdint>

namespace vitrine::devices {

// Zilog's Z8530 SCC for asynchronous use, written from its register descriptions (Inside X68000, pp. 305-352, and
// Zilog's data sheet). Time is PCLK. Characters are whole: what is at the other end of a line hands over a byte when its
// last bit would have arrived, and the transmitter times its own from the baud rate generator.
class Z8530 {
public:
  enum ChannelIndex { kChannelA = 0, kChannelB = 1 };

  void reset();
  void advance(int clocks);
  // Clocks until a transmitter next changes, or INT_MAX.
  [[nodiscard]] int next_event() const;

  [[nodiscard]] std::uint8_t read_control(int channel);
  void write_control(int channel, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_data(int channel);
  void write_data(int channel, std::uint8_t value);

  void receive(int channel, std::uint8_t value);
  // The modem inputs, true when asserted (their pins are active low).
  void set_cts(int channel, bool asserted);
  void set_dcd(int channel, bool asserted);
  // The outputs, true when asserted.
  [[nodiscard]] bool rts(int channel) const;
  [[nodiscard]] bool dtr(int channel) const;

  [[nodiscard]] bool irq() const;
  // The interrupt acknowledge cycle: puts the source in service and returns the vector.
  int acknowledge();

  void sync_state(emu::StateArchive& archive);

private:
  // In order of priority.
  enum Source { kReceiveA, kTransmitA, kExternalA, kReceiveB, kTransmitB, kExternalB, kSources };

  struct Channel {
    std::array<std::uint8_t, 16> wr{};
    std::array<std::uint8_t, 3> fifo{};
    std::uint8_t fifo_count = 0;
    std::uint8_t status = 0x44;       // RR0's transmitter and modem bits
    std::uint8_t latched_status = 0;  // RR0 as it was at an external/status interrupt
    std::uint8_t errors = 0;          // RR1
    std::uint8_t pointer = 0;
    bool latched = false;
    bool first_armed = true;
    std::int32_t transmit_clocks = 0;
    bool transmit_waiting = false;
  };

  [[nodiscard]] int highest_pending() const;
  [[nodiscard]] std::uint8_t vector(int source) const;
  [[nodiscard]] int character_clocks(const Channel& channel) const;
  void update_receive(int channel);
  void external_change(int channel, std::uint8_t mask);
  void set_modem(int channel, std::uint8_t bit, bool asserted);
  void reset_channel(int channel);

  std::array<Channel, 2> channels_{};
  std::uint8_t vector_base_ = 0;    // WR2, shared
  std::uint8_t master_control_ = 0; // WR9, shared
  std::uint8_t pending_ = 0;
  std::uint8_t in_service_ = 0;
};

} // namespace vitrine::devices
