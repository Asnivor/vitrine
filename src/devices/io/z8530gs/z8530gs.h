// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Zilog's Z8530 SCC: two serial channels with their own baud-rate generators, here in asynchronous mode. Written from
// the SCC user manual. Time is in clocks of the machine's own (a number per second given to the constructor) and moves
// with run_to(), which the machine calls before each access and when next_event() comes round.
class Z8530Gs {
public:
  static constexpr int kChannelA = 0;
  static constexpr int kChannelB = 1;

  struct Clocks {
    std::uint64_t time = 0; // the machine's clock, in hertz times `scale`
    std::uint64_t scale = 1;
    std::uint32_t pclk = 0; // the chip's PCLK pin, in hertz
    std::uint32_t rtxc = 0; // both channels' RTxC pins, in hertz
  };

  explicit Z8530Gs(const Clocks& clocks) : clocks_(clocks) { reset(); }

  void reset();
  void run_to(std::uint64_t time);
  // When a character next ends; ~0 if nothing is under way.
  [[nodiscard]] std::uint64_t next_event() const;

  std::uint8_t read_control(int channel);
  void write_control(int channel, std::uint8_t value);
  std::uint8_t read_data(int channel);
  void write_data(int channel, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek_status(int channel) const { return status(channels_[index(channel)]); }

  [[nodiscard]] bool irq() const;
  // The modem inputs, as the pins' active state.
  void set_cts(int channel, bool active);
  void set_dcd(int channel, bool active);
  // A character from outside arrives whole; its time on the line is the sender's.
  void receive(int channel, std::uint8_t value);
  // What a channel has sent since the last call.
  [[nodiscard]] std::vector<std::uint8_t> take_sent(int channel);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint64_t kNever = ~std::uint64_t{0};
  static constexpr std::size_t kFifo = 3;

  struct Received {
    std::uint8_t value = 0;
    std::uint8_t errors = 0; // as RR1 shows them
  };

  struct Channel {
    std::array<std::uint8_t, 16> wr{};
    std::array<Received, kFifo> fifo{};
    std::uint8_t fifo_count = 0;
    std::uint8_t errors = 0;       // latched in RR1 until an error reset
    std::uint8_t latched = 0;      // RR0's external bits, held while an interrupt waits
    bool external_waiting = false; // an external/status interrupt has latched them
    bool transmit_empty = true;    // the transmit buffer
    bool transmit_pending = false;
    bool receive_pending = false;
    bool first_character = true;   // for "interrupt on first character"
    bool cts = false, dcd = false;
    std::uint8_t buffer = 0, shifting = 0;
    std::uint64_t shift_ends = kNever;
    std::vector<std::uint8_t> sent;
  };

  [[nodiscard]] static std::size_t index(int channel) { return static_cast<std::size_t>(channel); }
  [[nodiscard]] static std::uint8_t external_bits(const Channel& channel);
  [[nodiscard]] static std::uint8_t status(const Channel& channel);
  [[nodiscard]] static std::uint8_t character_mask(std::uint8_t size_bits);
  [[nodiscard]] std::uint64_t character_time(const Channel& channel) const;
  [[nodiscard]] std::uint8_t pending_bits() const; // RR3
  [[nodiscard]] std::uint8_t modified_vector() const;

  void reset_channel(Channel& channel);
  void start_shifting(Channel& channel, std::uint64_t time);
  void finish_character(Channel& channel);
  void put_received(Channel& channel, std::uint8_t value);
  void external_change(Channel& channel, std::uint8_t before);
  void command(Channel& channel, std::uint8_t value);

  Clocks clocks_;
  std::uint64_t now_ = 0;
  std::array<Channel, 2> channels_{};
  std::uint8_t pointer_ = 0; // the register the next control access reaches
  std::uint8_t vector_ = 0;  // WR2
  std::uint8_t master_ = 0;  // WR9
};

} // namespace vitrine::devices
