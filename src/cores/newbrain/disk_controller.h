// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "cores/shared/upd765_station.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>

namespace vitrine::cores::newbrain {

// The NewBrain's disk controller, but for its Z80: the latches between the two processors, a uPD765 and two drives.
//
// The controller's Z80 runs 8K of ROM of its own and has no RAM: from &2000 up it sees the computer's memory, for which
// it takes the computer's bus an access at a time. The computer puts a request in memory and calls through port &FF.
// The board also adds a ROM of 8K to the computer, page 8, with CP/M's BIOS.
//
// All this is described by MAME's NewBrain disk controller (src/devices/bus/newbrain/fdc.cpp, BSD-3-Clause, Curt
// Coder), from which no code was taken.
class DiskController {
public:
  static constexpr std::size_t kRomSize = 0x2000;
  static constexpr int kRomPage = 8; // of the computer's

  // `tracks` of the drives, 40 or 80.
  DiskController(int tracks, std::int64_t clock_hz);

  void attach(SlotBay& bay) { station_.attach(bay); }
  [[nodiscard]] Upd765Station& station() { return station_; }
  [[nodiscard]] const Upd765Station& station() const { return station_; }

  void reset(std::int64_t now);

  // Port &FF of the computer, with A9. Returns whether the controller's Z80 is let go by it.
  bool write_call(std::uint8_t value, std::int64_t now);
  [[nodiscard]] bool running() const { return (call_ & kRun) != 0; }

  // The ports of the controller's Z80: A5 and A6 choose one, and A0 the uPD765's.
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port, std::int64_t now);
  void write_port(std::uint16_t port, std::uint8_t value, std::int64_t now);

  // Where in the computer's memory it is when its Z80 has an address of &2000 or more: 16 bits, and whether they go
  // through the page registers, of which set.
  struct Window {
    std::uint16_t address;
    bool paged;
    int set;
  };
  [[nodiscard]] Window window(std::uint16_t address) const {
    constexpr std::uint16_t kHalf = 0x8000;
    return {static_cast<std::uint16_t>((address & (kHalf - 1)) | ((latch_ & kUpperHalf) != 0 ? kHalf : 0)),
            (call_ & kPaged) != 0, (call_ & kSecondSet) != 0 ? 1 : 0};
  }

  void sync_state(emu::StateArchive& archive);

private:
  // The computer's port.
  static constexpr std::uint8_t kPaged = 0x01;
  static constexpr std::uint8_t kSecondSet = 0x04;
  static constexpr std::uint8_t kRun = 0x20;
  static constexpr std::uint8_t kCall = 0x80;
  // The controller's latch.
  static constexpr std::uint8_t kUpperHalf = 0x20;

  Upd765Station station_;
  std::uint8_t call_ = 0;
  std::uint8_t latch_ = 0;
};

} // namespace vitrine::cores::newbrain
