// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Zilog's Z8530 Serial Communications Controller: two channels, each with a transmitter, a receiver, a baud rate
// generator and external/status interrupts (README.md). Written from Zilog's "SCC/ESCC User's Manual".
//
// Times are counts of the machine's clock since it started. The chip is run lazily: every call that takes a time
// brings it up to that first, and next_event() says when it next has something to do by itself.
class Z8530 {
public:
  static constexpr std::uint64_t kNever = ~std::uint64_t{0};
  static constexpr int kChannelA = 0;
  static constexpr int kChannelB = 1;

  struct Clocks {
    std::uint64_t machine = 0; // the machine's clock, in hertz times `scale`
    std::uint64_t scale = 1;
    std::uint32_t pclk = 0; // the chip's PCLK, in hertz
    std::uint32_t rtxc = 0; // both channels' RTxC, in hertz
  };

  explicit Z8530(const Clocks& clocks);

  // The /RD and /WR pins low together. The lines from outside stay as they are.
  void reset(std::uint64_t now);

  std::uint8_t read_control(int channel, std::uint64_t now);
  void write_control(int channel, std::uint8_t value, std::uint64_t now);
  std::uint8_t read_data(int channel, std::uint64_t now);
  void write_data(int channel, std::uint8_t value, std::uint64_t now);
  // Reads without side effects (tools): RR0 and the receive buffer's first byte.
  [[nodiscard]] std::uint8_t peek_status(int channel) const { return status(at(channel)); }
  [[nodiscard]] std::uint8_t peek_data(int channel) const { return at(channel).fifo[0].value; }

  // The modem inputs: `active` for a low pin.
  void set_dcd(int channel, bool active, std::uint64_t now);
  void set_cts(int channel, bool active, std::uint64_t now);
  // The outputs, true for a low pin.
  [[nodiscard]] bool rts(int channel) const { return (at(channel).wr[5] & 0x02) != 0; }
  [[nodiscard]] bool dtr(int channel) const { return (at(channel).wr[5] & 0x80) != 0; }
  // A byte arriving complete at the receiver; its time on the line is the sender's.
  void receive(int channel, std::uint8_t value, std::uint64_t now);

  void advance(std::uint64_t now);
  [[nodiscard]] std::uint64_t next_event() const { return next_event_; }

  // The /INT output (true: asserted).
  [[nodiscard]] bool irq() const { return irq_; }
  // The interrupt acknowledge cycle: puts the source in service and returns the vector, or -1 if the chip gives none.
  // A machine without the cycle never calls it, and nothing is ever in service.
  int acknowledge();
  // The /W//REQ output of either channel (true: low, asking for a transfer).
  [[nodiscard]] bool request() const;
  // How many bytes a channel has sent since power on, and the last of them.
  [[nodiscard]] std::uint32_t sent(int channel) const { return at(channel).sent; }
  [[nodiscard]] std::uint8_t last_sent(int channel) const { return at(channel).last_sent; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kFifoDepth = 3;

  struct Received {
    std::uint8_t value = 0;
    bool overrun = false; // it was written over the one before it
  };

  struct Channel {
    std::array<std::uint8_t, 16> wr{};
    std::array<Received, kFifoDepth> fifo{};
    std::uint8_t fifo_count = 0;
    bool overrun = false;        // read past, and held until an error reset
    bool first_character = true; // the next byte received is the one that interrupts (mode 1)

    std::uint8_t buffer = 0;
    std::uint8_t shifter = 0;
    bool buffer_full = false;
    std::uint8_t closing = 0; // the CRC and flag bytes still to go (SDLC)
    std::uint64_t shift_done = kNever;
    std::uint32_t sent = 0;
    std::uint8_t last_sent = 0;

    bool dcd = false;
    bool cts = false;
    bool hunting = false;
    bool underrun = true;
    bool zero_count = false;
    std::uint64_t zero_time = kNever;
    std::uint8_t latched = 0; // RR0's external bits, held while an interrupt waits
    bool held = false;

    bool receive_pending = false;
    bool transmit_pending = false;
    bool external_pending = false;
  };

  [[nodiscard]] Channel& at(int channel) { return channels_[static_cast<std::size_t>(channel)]; }
  [[nodiscard]] const Channel& at(int channel) const { return channels_[static_cast<std::size_t>(channel)]; }
  [[nodiscard]] static std::uint8_t external_bits(const Channel& channel);
  [[nodiscard]] static std::uint8_t status(const Channel& channel);
  [[nodiscard]] static std::uint8_t special_status(const Channel& channel);
  [[nodiscard]] static bool overran(const Channel& channel);
  [[nodiscard]] std::uint8_t pending() const;
  [[nodiscard]] std::uint8_t requesting() const;
  [[nodiscard]] std::uint8_t vector() const;
  [[nodiscard]] std::uint64_t byte_time(const Channel& channel) const;
  [[nodiscard]] std::uint64_t zero_period(const Channel& channel) const;
  void write_register(Channel& channel, int reg, std::uint8_t value, std::uint64_t now);
  void write_master(std::uint8_t value, std::uint64_t now);
  void command(Channel& channel, std::uint8_t value);
  void reset_channel(int channel, bool hardware, std::uint64_t now);
  void external_change(Channel& channel, std::uint8_t before);
  void load_shifter(Channel& channel, std::uint64_t now);
  void finish_byte(Channel& channel, std::uint64_t now);
  void accept(Channel& channel, std::uint8_t value);
  void update_receive(Channel& channel);
  void restart_zero_count(Channel& channel, std::uint64_t now);
  void update();

  Clocks clocks_;
  std::array<Channel, 2> channels_{};
  std::uint8_t pointer_ = 0;    // the register the next control access reaches
  std::uint8_t vector_ = 0;     // WR2
  std::uint8_t master_ = 0;     // WR9
  std::uint8_t in_service_ = 0; // laid out as RR3
  bool irq_ = false;
  std::uint64_t next_event_ = kNever;
};

} // namespace vitrine::devices
