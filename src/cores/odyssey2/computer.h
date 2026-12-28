// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/devices/bus/odyssey2/chess.cpp, homecomp.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors. The tape's carrier.

#pragma once

#include "devices/cpu/z80/z80.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::odyssey2 {

// The two modules with a processor of their own, and two latches between it and the console: the chess module and the
// Home Computer Module. The console is their keyboard and screen.
class Computer {
public:
  enum class Kind : std::uint8_t {
    Chess,       // C7010: an NSC800 at 4.43 MHz, 8K of ROM, 2K of RAM
    HomeComputer // C7420: a Z80 at 3.55 MHz, 16K of ROM with Microsoft's BASIC, 16K of RAM, a cassette recorder
  };
  struct Tape {
    std::function<bool()> carrier;                       // the recorder's signal is there
    std::function<void(bool motor, bool level)> control; // what the computer does to it
  };

  Computer(Kind kind, std::vector<std::uint8_t> rom, Tape tape);

  static constexpr int hz(Kind kind) { return kind == Kind::Chess ? 4'433'619 : 3'547'000; }
  static constexpr std::size_t rom_size(Kind kind) { return kind == Kind::Chess ? 0x2000 : 0x4000; }

  void power_on();
  // Clocks of its own.
  void run(int clocks);

  // The console's side: port 1, and the data memory.
  void port1(std::uint8_t value);
  void write(std::uint8_t address, std::uint8_t value);
  std::optional<std::uint8_t> read(std::uint8_t address);

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Computer* computer_;
    std::uint8_t FetchMemory(std::uint16_t address) { return ReadMemory(address); }
    std::uint8_t ReadMemory(std::uint16_t address);
    void WriteMemory(std::uint16_t address, std::uint8_t value);
    std::uint8_t ReadHardware(std::uint16_t port);
    void WriteHardware(std::uint16_t port, std::uint8_t value);
    std::uint8_t FetchDB() { return 0xFF; }
    void OnExecFetch(std::uint16_t /*address*/) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() {}
  };

  [[nodiscard]] bool held() const;
  [[nodiscard]] bool selected_for_reading() const;
  [[nodiscard]] bool selected_for_writing() const;
  [[nodiscard]] std::optional<std::size_t> ram_at(std::uint16_t address) const;

  Kind kind_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  Tape tape_;
  Link link_;
  devices::Z80<Link> cpu_;
  std::uint8_t control_ = 0xFF;
  std::uint8_t to_console_ = 0;
  std::uint8_t from_console_ = 0;
  bool waits_ = false; // the console hasn't taken the byte
};

} // namespace vitrine::cores::odyssey2
