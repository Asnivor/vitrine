// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// The Intel 8237A programmable DMA controller: four channels, each with a 16-bit address and count. Written from
// Intel's data sheet.
//
// The machine calls clock() once for each of the chip's clocks while active() says there is something to do. HRQ is
// hrq(); the CPU's answer comes in through set_hlda(). The address the chip gives is 16 bits; the machine adds its page
// register for the channel. Host is the machine's bus, called directly:
//
//   std::uint8_t dma_memory_read(int channel, std::uint16_t address);
//   void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value);
//   std::uint8_t dma_device_read(int channel);               // the device that this channel's DACK selects
//   void dma_device_write(int channel, std::uint8_t value);
//   void dma_end(int channel);                               // EOP: the count has run out
//   void dma_verify(int channel);                            // optional: a verify cycle's DACK, with no strobes
//
// On a 16-bit controller (the AT's second), the machine moves words and shifts the address: `Data` is the bus's type.
template <class Data = std::uint8_t>
class I8237A {
public:
  enum class State : std::uint8_t { kIdle, kRequest, k1, k2, k3, kWait, k4, kCascade };

  // RESET and the master clear command: all channels masked; the addresses and counts are kept.
  void reset();

  // The registers, at the address lines A3-A0.
  void write(int address, std::uint8_t value);
  std::uint8_t read(int address);

  void set_dreq(int channel, bool level);
  void set_hlda(bool level) { hold_acknowledged_ = level; }
  void set_ready(bool level) { ready_ = level; } // sampled in S3 and SW

  [[nodiscard]] bool hrq() const { return hold_request_; }
  [[nodiscard]] bool active() const { return state_ != State::kIdle || (pending() != 0 && !disabled()); }
  [[nodiscard]] State state() const { return state_; }
  // The channel being served, or served last.
  [[nodiscard]] int channel() const { return channel_; }
  // The channel whose DACK is active, or -1.
  [[nodiscard]] int dack() const {
    return state_ == State::kIdle || state_ == State::kRequest || state_ == State::k1 ? -1 : channel_;
  }

  template <class Host>
  void clock(Host& host);

  // For the debugger.
  [[nodiscard]] std::uint16_t address(int channel) const { return at(channel).address; }
  [[nodiscard]] std::uint16_t count(int channel) const { return at(channel).count; }
  [[nodiscard]] std::uint8_t mode(int channel) const { return at(channel).mode; }
  [[nodiscard]] std::uint8_t mask() const { return mask_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint16_t base_address = 0, base_count = 0;
    std::uint16_t address = 0, count = 0;
    std::uint8_t mode = 0;
  };
  enum Mode { kDemand, kSingle, kBlock, kCascade };
  enum Transfer { kVerify, kWrite, kRead };

  [[nodiscard]] const Channel& at(int channel) const { return channels_[static_cast<std::size_t>(channel)]; }
  [[nodiscard]] static Mode mode_of(const Channel& channel) { return static_cast<Mode>(channel.mode >> 6); }
  [[nodiscard]] bool memory_to_memory() const { return (command_ & 0x01) != 0; }
  [[nodiscard]] bool disabled() const { return (command_ & 0x04) != 0; }
  [[nodiscard]] std::uint8_t request_levels() const {
    return static_cast<std::uint8_t>((command_ & 0x40) != 0 ? ~dreq_ & 0x0F : dreq_);
  }
  // Who wants service: the lines that aren't masked, and the software's requests, which can't be.
  [[nodiscard]] std::uint8_t pending() const {
    return static_cast<std::uint8_t>((request_levels() & ~mask_) | software_requests_);
  }
  [[nodiscard]] int next_channel() const;
  bool advance(int channel);
  void release(bool keep_bus);

  template <class Host>
  void transfer(Host& host);

  std::array<Channel, 4> channels_{};
  std::uint8_t command_ = 0;
  std::uint8_t mask_ = 0x0F;
  std::uint8_t software_requests_ = 0;
  std::uint8_t terminal_counts_ = 0; // the status register's low half
  std::uint8_t dreq_ = 0;
  Data temporary_{};
  bool high_byte_ = false; // the first/last flip-flop
  bool hold_request_ = false, hold_acknowledged_ = false, ready_ = true;
  State state_ = State::kIdle;
  int channel_ = 0;
  int lowest_ = 3;           // the channel served last, under rotating priority
  bool destination_ = false; // the second half of a memory-to-memory transfer
};

template <class Data>
void I8237A<Data>::reset() {
  command_ = 0;
  mask_ = 0x0F;
  software_requests_ = 0;
  terminal_counts_ = 0;
  temporary_ = {};
  high_byte_ = false;
  hold_request_ = false;
  state_ = State::kIdle;
  lowest_ = 3;
  destination_ = false;
}

template <class Data>
void I8237A<Data>::write(int address, std::uint8_t value) {
  if (address < 8) {
    Channel& channel = channels_[static_cast<std::size_t>(address >> 1)];
    const auto put = [this, value](std::uint16_t& target) {
      target = high_byte_ ? static_cast<std::uint16_t>((target & 0x00FF) | (value << 8))
                          : static_cast<std::uint16_t>((target & 0xFF00) | value);
    };
    put((address & 1) != 0 ? channel.base_count : channel.base_address);
    put((address & 1) != 0 ? channel.count : channel.address);
    high_byte_ = !high_byte_;
    return;
  }
  const auto bit = static_cast<std::uint8_t>(1U << (value & 3));
  switch (address) {
  case 0x08:
    command_ = value;
    break;
  case 0x09:
    software_requests_ =
        static_cast<std::uint8_t>((value & 4) != 0 ? software_requests_ | bit : software_requests_ & ~bit);
    break;
  case 0x0A:
    mask_ = static_cast<std::uint8_t>((value & 4) != 0 ? mask_ | bit : mask_ & ~bit);
    break;
  case 0x0B:
    channels_[static_cast<std::size_t>(value & 3)].mode = value;
    break;
  case 0x0C:
    high_byte_ = false;
    break;
  case 0x0D:
    reset();
    break;
  case 0x0E:
    mask_ = 0;
    break;
  default:
    mask_ = static_cast<std::uint8_t>(value & 0x0F);
    break;
  }
}

template <class Data>
std::uint8_t I8237A<Data>::read(int address) {
  if (address < 8) {
    const Channel& channel = channels_[static_cast<std::size_t>(address >> 1)];
    const std::uint16_t value = (address & 1) != 0 ? channel.count : channel.address;
    const bool high = high_byte_;
    high_byte_ = !high_byte_;
    return static_cast<std::uint8_t>(high ? value >> 8 : value);
  }
  if (address == 0x08) {
    const auto status = static_cast<std::uint8_t>((request_levels() << 4) | terminal_counts_);
    terminal_counts_ = 0;
    return status;
  }
  return address == 0x0D ? static_cast<std::uint8_t>(temporary_) : std::uint8_t{0xFF};
}

template <class Data>
void I8237A<Data>::set_dreq(int channel, bool level) {
  const auto bit = static_cast<std::uint8_t>(1U << channel);
  dreq_ = static_cast<std::uint8_t>(level ? dreq_ | bit : dreq_ & ~bit);
}

template <class Data>
int I8237A<Data>::next_channel() const {
  const std::uint8_t waiting = pending();
  const int first = (command_ & 0x10) != 0 ? lowest_ + 1 : 0;
  for (int i = 0; i < 4; ++i) {
    const int channel = (first + i) & 3;
    if (((waiting >> channel) & 1) != 0) {
      return channel;
    }
  }
  return -1;
}

// S4: the address and count move on. True at terminal count.
template <class Data>
bool I8237A<Data>::advance(int index) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  const bool held = memory_to_memory() && index == 0 && (command_ & 0x02) != 0;
  if (!held) {
    channel.address = static_cast<std::uint16_t>(channel.address + ((channel.mode & 0x20) != 0 ? -1 : 1));
  }
  --channel.count;
  if (channel.count != 0xFFFF) {
    return false;
  }
  const auto bit = static_cast<std::uint8_t>(1U << index);
  terminal_counts_ |= bit;
  software_requests_ &= static_cast<std::uint8_t>(~bit);
  if ((channel.mode & 0x10) != 0) {
    channel.address = channel.base_address;
    channel.count = channel.base_count;
  } else {
    mask_ |= bit;
  }
  return true;
}

template <class Data>
void I8237A<Data>::release(bool keep_bus) {
  if (!keep_bus) {
    hold_request_ = false;
    state_ = State::kIdle;
    lowest_ = channel_;
  }
}

template <class Data>
template <class Host>
void I8237A<Data>::transfer(Host& host) {
  Channel& channel = channels_[static_cast<std::size_t>(channel_)];
  const std::uint16_t address = channel.address;
  bool ended = false;
  if (memory_to_memory() && channel_ < 2) {
    if (!destination_) {
      temporary_ = host.dma_memory_read(0, address);
      (void)advance(0);
      terminal_counts_ &= static_cast<std::uint8_t>(~1U); // channel 1's count is the one that ends it
      destination_ = true;
      channel_ = 1;
      state_ = State::k1;
      return;
    }
    host.dma_memory_write(1, address, temporary_);
    ended = advance(1);
    destination_ = false;
    channel_ = 0;
    if (ended) {
      software_requests_ &= static_cast<std::uint8_t>(~1U);
      host.dma_end(1);
      release(false);
    } else {
      state_ = State::k1;
    }
    return;
  }

  switch ((channel.mode >> 2) & 3) {
  case kWrite:
    host.dma_memory_write(channel_, address, host.dma_device_read(channel_));
    break;
  case kRead:
    host.dma_device_write(channel_, host.dma_memory_read(channel_, address));
    break;
  default:
    // Verify: the cycles without the strobes. DACK alone ends a device's request.
    if constexpr (requires { host.dma_verify(channel_); }) {
      host.dma_verify(channel_);
    }
    break;
  }
  ended = advance(channel_);
  if (ended) {
    host.dma_end(channel_);
  }
  const bool wanted = ((pending() >> channel_) & 1) != 0;
  bool more = false;
  switch (mode_of(channel)) {
  case kBlock:
    more = !ended;
    break;
  case kDemand:
    more = !ended && wanted;
    break;
  default:
    break;
  }
  // A8-A15 are only put out again when they change.
  state_ = ((address ^ channel.address) & 0xFF00) != 0 ? State::k1 : State::k2;
  release(more);
}

template <class Data>
template <class Host>
void I8237A<Data>::clock(Host& host) {
  switch (state_) {
  case State::kIdle:
    if (!disabled() && pending() != 0) {
      hold_request_ = true;
      state_ = State::kRequest;
    }
    return;
  case State::kRequest: {
    const int channel = next_channel();
    if (channel < 0) {
      hold_request_ = false; // the request went away before the bus was given
      state_ = State::kIdle;
      return;
    }
    if (hold_acknowledged_) {
      channel_ = channel;
      state_ = mode_of(at(channel)) == kCascade ? State::kCascade : State::k1;
      if (memory_to_memory() && channel < 2) {
        channel_ = 0;
        destination_ = false;
      }
    }
    return;
  }
  case State::k1:
    state_ = State::k2;
    return;
  case State::k2:
    // Compressed timing leaves S3 out, except between memories.
    state_ = (command_ & 0x09) == 0x08 ? State::k4 : State::k3;
    return;
  case State::k3:
  case State::kWait:
    state_ = ready_ ? State::k4 : State::kWait;
    return;
  case State::k4:
    transfer(host);
    return;
  case State::kCascade:
    // Another bus master has the bus through this channel for as long as it asks.
    if (((pending() >> channel_) & 1) == 0) {
      release(false);
    }
    return;
  }
}

template <class Data>
void I8237A<Data>::sync_state(emu::StateArchive& archive) {
  archive.section("I8237A", 1, [&] {
    constexpr std::array<const char*, 4> kNames = {"channel0", "channel1", "channel2", "channel3"};
    for (std::size_t i = 0; i < kNames.size(); ++i) {
      Channel& channel = channels_[i];
      archive.section(kNames[i], 1, [&] {
        archive.sync("base_address", channel.base_address);
        archive.sync("base_count", channel.base_count);
        archive.sync("address", channel.address);
        archive.sync("count", channel.count);
        archive.sync("mode", channel.mode);
      });
    }
    archive.sync("command", command_);
    archive.sync("mask", mask_);
    archive.sync("software_requests", software_requests_);
    archive.sync("terminal_counts", terminal_counts_);
    archive.sync("dreq", dreq_);
    archive.sync("temporary", temporary_);
    archive.sync("high_byte", high_byte_);
    archive.sync("hold_request", hold_request_);
    archive.sync("hold_acknowledged", hold_acknowledged_);
    archive.sync("ready", ready_);
    archive.sync("state", state_);
    archive.sync("channel", channel_);
    archive.sync("lowest", lowest_);
    archive.sync("destination", destination_);
  });
}

} // namespace vitrine::devices
