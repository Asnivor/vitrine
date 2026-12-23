// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>

namespace vitrine::devices {

// NEC's uPD71071 DMA controller: four channels with 32-bit addresses here (its pins have 24; machines such as the FM Towns
// widen them), bytes or words, auto-initialisation. Written from NEC's data sheet (English edition), with what the FM Towns
// makes of it from Tsugaru. The device asks through its machine: take() gives one transfer's address and direction and counts
// it off, and the machine moves the data and charges the bus time.
class Upd71071 {
public:
  enum class Direction : std::uint8_t { Verify, ToMemory, FromMemory };
  struct Transfer {
    std::uint32_t address;
    int bytes; // 1 or 2
    Direction direction;
    bool last; // terminal count: the END pin
  };

  void reset();
  // Registers 0 to F.
  void write(int reg, std::uint8_t value);
  std::uint8_t read(int reg);

  // Not masked, and the controller is on.
  [[nodiscard]] bool enabled(int channel) const {
    return (mask_ & (1 << channel)) == 0 && (control_ & 0x04) == 0; // DDMA
  }
  // One transfer of a channel whose device asks, or nothing while the channel is off.
  std::optional<Transfer> take(int channel);
  [[nodiscard]] int bytes_per_count(int channel) const { return (channels_[index(channel)].mode & 1) != 0 ? 2 : 1; }

  // For the debugger.
  [[nodiscard]] std::uint32_t address(int channel) const { return channels_[index(channel)].address; }
  [[nodiscard]] std::uint32_t count(int channel) const { return channels_[index(channel)].count; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint32_t address = 0;
    std::uint32_t base_address = 0;
    std::uint16_t count = 0;
    std::uint16_t base_count = 0;
    std::uint8_t mode = 0;
  };
  static std::size_t index(int channel) { return static_cast<std::size_t>(channel & 3); }

  std::array<Channel, 4> channels_{};
  int selected_ = 0;
  bool base_ = false;         // the registers show the base values only
  std::uint8_t initialise_ = 0x02; // the 16-bit bus bit
  std::uint16_t control_ = 0;
  std::uint8_t ended_ = 0;    // channels whose terminal count hasn't been read
  std::uint8_t request_ = 0;
  std::uint8_t mask_ = 0x0F;
};

} // namespace vitrine::devices
