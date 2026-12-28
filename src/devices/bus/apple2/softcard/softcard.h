// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/z80/z80.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Microsoft's SoftCard (1980) for the Apple II: a Z80 that takes the bus over from the 6502 to run CP/M. A write to the
// card's slot page hands the machine from one processor to the other. See README.md.
//
// Bus is the machine: std::uint8_t read(std::uint16_t) and void write(std::uint16_t, std::uint8_t), at the Apple's own
// addresses.
template <class Bus>
class SoftCard {
public:
  explicit SoftCard(Bus bus) : bus_(bus), cpu_(Link{this}) {}
  SoftCard(const SoftCard&) = delete;
  SoftCard& operator=(const SoftCard&) = delete;

  // The machine's reset: the 6502 has the bus, and the Z80 starts from its address 0 the next time it runs.
  void reset() {
    active_ = false;
    cpu_.ResetLine();
  }

  // A write to the slot's page, by either processor.
  void toggle() { active_ = !active_; }
  // Whether the Z80 has the bus.
  [[nodiscard]] bool active() const { return active_; }

  // One cycle of the Apple's bus, in which the Z80 has two. It stops at once when it gives the bus back.
  void tick() {
    constexpr int kStatesPerCycle = 2;
    for (int state = 0; state < kStatesPerCycle && active_; ++state) {
      cpu_.ExecuteOne();
    }
  }

  // The Apple's address for one of the Z80's: its RAM starts at 0 and is in one piece, for CP/M.
  [[nodiscard]] static constexpr std::uint16_t apple_address(std::uint16_t address) {
    if (address < 0xb000) {
      return static_cast<std::uint16_t>(address + 0x1000);
    }
    if (address < 0xe000) {
      return static_cast<std::uint16_t>(address + 0x2000); // the language card
    }
    if (address < 0xf000) {
      return static_cast<std::uint16_t>(address - 0x2000); // the ports and slots
    }
    return static_cast<std::uint16_t>(address & 0xfff); // the 6502's first pages and the text screen
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("SoftCard", 1, [&] {
      ar.sync("Active", active_);
      cpu_.sync_state(ar);
    });
  }

private:
  struct Link {
    SoftCard* card;
    std::uint8_t FetchMemory(std::uint16_t address) { return ReadMemory(address); }
    std::uint8_t ReadMemory(std::uint16_t address) { return card->bus_.read(apple_address(address)); }
    void WriteMemory(std::uint16_t address, std::uint8_t value) { card->bus_.write(apple_address(address), value); }
    // Nothing answers the Z80's ports: everything is in memory on an Apple.
    std::uint8_t ReadHardware(std::uint16_t /*port*/) { return 0xff; }
    void WriteHardware(std::uint16_t /*port*/, std::uint8_t /*value*/) {}
    std::uint8_t FetchDB() { return 0xff; }
    void OnExecFetch(std::uint16_t /*address*/) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() {}
  };

  Bus bus_;
  Z80<Link> cpu_;
  bool active_ = false;
};

} // namespace vitrine::devices
