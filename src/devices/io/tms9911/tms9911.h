// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>

namespace vitrine::devices {

// Texas Instruments' TMS9911 direct memory access controller: two channels, each with an address that goes up to a last
// one, on 32 bits of the TMS9900's serial I/O bus (CRU). Vitrine's own, written from TI's data manual. The bus's own
// timing is the machine's.
class Tms9911 {
public:
  static constexpr int kChannels = 2;

  struct Transfer {
    std::uint16_t address;
    bool from_memory;
  };

  void reset();
  void write(int bit, bool level);
  [[nodiscard]] bool read(int bit) const;

  // A device asks for a byte's transfer: where it goes, or nothing if the channel isn't enabled.
  std::optional<Transfer> request(int channel);
  [[nodiscard]] bool interrupt() const;

  void sync_state(emu::StateArchive& archive);

private:
  struct Channel {
    std::uint16_t address = 0;
    std::uint16_t last = 0;
    bool at_address = false; // bits 0 to 15 are the address, not the last
    bool enabled = false;
    bool carry_on = false; // past the last address
    bool from_memory = false;
    bool words = false;
    bool complete = false;
    bool interrupts = false;
    bool active = false;
  };

  [[nodiscard]] Channel& selected() { return channels_[static_cast<std::size_t>(selected_)]; }
  [[nodiscard]] const Channel& selected() const { return channels_[static_cast<std::size_t>(selected_)]; }

  std::array<Channel, kChannels> channels_{};
  int selected_ = 0;
  int previous_ = 0;
  bool chained_ = false;
};

} // namespace vitrine::devices
