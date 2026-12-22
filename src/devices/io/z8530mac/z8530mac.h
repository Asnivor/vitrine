// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Zilog's Z8530 Serial Communications Controller, as a Macintosh uses it: two channels, each with a transmitter, a
// receiver, a baud rate generator and external/status interrupts (README.md). Written from Zilog's "SCC/ESCC User's
// Manual".
//
// Times are counts of the machine's clock since it started. The chip is run lazily: every call brings it up to its
// time first, and next_event() says when it next has something to do by itself.
class Z8530Mac {
public:
  static constexpr std::uint64_t kNever = ~std::uint64_t{0};
  enum Channel : int { kA = 0, kB = 1 };

  // The machine's clock, and the chip's PCLK and RTxC, in hertz.
  Z8530Mac(std::uint32_t machine_clock, std::uint32_t pclk, std::uint32_t rtxc);

  void reset(std::uint64_t now);

  std::uint8_t read_control(int channel, std::uint64_t now);
  void write_control(int channel, std::uint8_t value, std::uint64_t now);
  std::uint8_t read_data(int channel, std::uint64_t now);
  void write_data(int channel, std::uint8_t value, std::uint64_t now);
  // Reads without side effects (tools): RR0 and the receive buffer's first byte.
  [[nodiscard]] std::uint8_t peek_control(int channel) const { return status(channels_[channel]); }
  [[nodiscard]] std::uint8_t peek_data(int channel) const { return channels_[channel].fifo[0]; }

  // The modem inputs: `active` for a low pin.
  void set_dcd(int channel, bool active, std::uint64_t now);
  void set_cts(int channel, bool active, std::uint64_t now);
  // A byte arriving complete at the receiver.
  void receive(int channel, std::uint8_t value, std::uint64_t now);

  void advance(std::uint64_t now);
  [[nodiscard]] std::uint64_t next_event() const { return next_event_; }

  // The /INT output (true: asserted).
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  // The /W//REQ output of either channel (true: low, asking for a transfer).
  [[nodiscard]] bool request() const;
  // The bytes a channel has sent since power on, and the last of them.
  [[nodiscard]] std::uint32_t sent(int channel) const { return channels_[channel].sent; }
  [[nodiscard]] std::uint8_t last_sent(int channel) const { return channels_[channel].last_sent; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kFifoDepth = 3;

  struct ChannelState {
    std::array<std::uint8_t, 16> wr{};
    std::array<std::uint8_t, kFifoDepth> fifo{};
    std::uint8_t fifo_count = 0;
    bool overrun = false;
    bool first_character = true;  // the next byte received is the one that interrupts (mode 1)

    std::uint8_t buffer = 0;
    std::uint8_t shifter = 0;
    bool buffer_full = false;
    bool shifting = false;
    std::uint8_t closing = 0;  // the CRC and flag bytes still to go (SDLC)
    std::uint64_t shift_done = kNever;
    std::uint32_t sent = 0;
    std::uint8_t last_sent = 0;

    bool dcd = false;
    bool cts = false;
    bool hunting = false;
    bool underrun = true;
    bool zero_count = false;
    std::uint64_t zero_time = kNever;
    std::uint8_t latched = 0;  // RR0's external bits, held while an interrupt waits
    bool held = false;

    bool receive_pending = false;
    bool transmit_pending = false;
    bool external_pending = false;
  };

  [[nodiscard]] std::uint8_t status(const ChannelState& channel) const;
  [[nodiscard]] static std::uint8_t external_bits(const ChannelState& channel);
  [[nodiscard]] std::uint8_t special(const ChannelState& channel) const;
  [[nodiscard]] std::uint8_t vector() const;
  [[nodiscard]] std::uint8_t pending() const;
  [[nodiscard]] std::uint64_t byte_time(const ChannelState& channel) const;
  [[nodiscard]] std::uint64_t zero_period(const ChannelState& channel) const;
  void write_register(ChannelState& channel, int reg, std::uint8_t value, std::uint64_t now);
  void command(ChannelState& channel, std::uint8_t value);
  void reset_channel(ChannelState& channel, bool hardware);
  void external_change(ChannelState& channel, std::uint8_t before);
  void load_shifter(ChannelState& channel, std::uint64_t now);
  void finish_byte(ChannelState& channel, std::uint64_t now);
  void accept(ChannelState& channel, std::uint8_t value);
  void restart_zero_count(ChannelState& channel, std::uint64_t now);
  void update();
  void sync_channel(emu::StateArchive& archive, ChannelState& channel);

  std::uint32_t machine_clock_;
  std::uint32_t pclk_;
  std::uint32_t rtxc_;
  std::array<ChannelState, 2> channels_{};
  std::uint8_t pointer_ = 0;  // the register the next control access reaches
  std::uint8_t vector_ = 0;   // WR2
  std::uint8_t master_ = 0;   // WR9
  bool interrupt_ = false;
  std::uint64_t next_event_ = kNever;
};

} // namespace vitrine::devices
