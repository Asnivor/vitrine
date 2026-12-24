// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Motorola's MC6844 DMA controller (Hitachi's HD6844), which the Fujitsu FM-11 moves its disks' bytes with: four
// channels of a 16-bit address and a 16-bit count each. Written from Motorola's data sheet.
//
// The chip has no clock here. When a device asks for a byte and wants() says that its channel is running, the machine
// moves the byte between it and memory at address(), the way to_memory() says, and then calls moved().
class Mc6844 {
public:
  static constexpr int kChannels = 4;

  void reset();

  // The registers, at the address lines A4-A0: sixteen of addresses and counts, high bytes first, then the controls.
  void write(int reg, std::uint8_t value);
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;

  // The channel answers its device's requests: it is enabled and has bytes left.
  [[nodiscard]] bool wants(int channel) const;
  [[nodiscard]] bool to_memory(int channel) const { return (at(channel).control & kFromMemory) == 0; }
  [[nodiscard]] std::uint16_t address(int channel) const { return at(channel).address; }
  void moved(int channel);

  // The IRQ side of the DEND/IRQ pin.
  [[nodiscard]] bool interrupt() const { return (ended() & interrupts_ & 0x0F) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint16_t address = 0;
    std::uint16_t count = 0;
    std::uint8_t control = 0;
  };

  enum Register { kControls = 0x10, kPriority = 0x14, kInterrupts = 0x15, kChain = 0x16 };

  // A channel's control register.
  static constexpr std::uint8_t kFromMemory = 0x01; // R/W: memory is read, and the device written
  static constexpr std::uint8_t kDown = 0x08;       // the address counts down
  static constexpr std::uint8_t kWritable = 0x0F;
  static constexpr std::uint8_t kBusy = 0x40;    // from the first byte to the last
  static constexpr std::uint8_t kEnd = 0x80;     // DEND: the count has run out; reading the register clears it
  static constexpr std::uint8_t kRequest = 0x80; // the interrupt register's: some enabled channel has ended

  [[nodiscard]] Channel& at(int channel) { return channels_[static_cast<std::size_t>(channel & 3)]; }
  [[nodiscard]] const Channel& at(int channel) const { return channels_[static_cast<std::size_t>(channel & 3)]; }
  // The channels whose DEND is up, a bit each.
  [[nodiscard]] int ended() const;

  std::array<Channel, kChannels> channels_{};
  std::uint8_t priority_ = 0;   // bits 3-0 enable the channels' requests; bit 7 rotates them
  std::uint8_t interrupts_ = 0; // bits 3-0 let a channel's end interrupt
  std::uint8_t chain_ = 0;
};

} // namespace vitrine::devices
