// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/disk_station.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::kc85 {

// The D004: a second computer for the disks. It has a U880 at 4 MHz with 64 KB of its own, a U857, and a U8272 with the
// drives of a D008 unit. Its top 1 KB is the window by which the KC 85 gives it programs and data and takes them back;
// there is an 8 KB ROM too, which only the KC 85 sees.
//
// The connections are those of MAME's src/devices/bus/kc/d004.cpp (BSD-3-Clause, Sandro Ronco).
class D004 final : public DiskDrives {
public:
  static constexpr std::int64_t kClockHz = 4'000'000;
  static constexpr std::size_t kRomSize = 0x2000;
  static constexpr std::uint8_t kSlot = 0xFC;     // where CAOS finds it among the modules
  static constexpr std::uint8_t kIdentity = 0xA7; // and what it reads there

  explicit D004(std::vector<std::uint8_t> rom);
  D004(const D004&) = delete;
  D004& operator=(const D004&) = delete;

  void reset(bool power);
  // Brings it up to a time, in its own clock's cycles since the start.
  void catch_up(std::int64_t cycles);

  // ---- the KC 85's side, once it has caught up ----
  void control(std::uint8_t value);
  [[nodiscard]] bool rom_at(std::uint16_t address) const {
    return enabled_ && address >= rom_base_ && address < rom_base_ + kRomSize;
  }
  [[nodiscard]] std::uint8_t rom(std::uint16_t address) const { return rom_[address % kRomSize]; }
  [[nodiscard]] bool takes_port(std::uint16_t port) const { return connected_ && (port & 0xF8) == 0xF0; }
  [[nodiscard]] std::uint8_t read_window(std::uint16_t port) const;
  void write_port(std::uint16_t port, std::uint8_t value);

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] bool busy() const override { return controller_.active(); }

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    D004* unit = nullptr;
    std::uint8_t FetchMemory(std::uint16_t address) { return unit->fetch(address); }
    std::uint8_t ReadMemory(std::uint16_t address) { return unit->ram_[address]; }
    void WriteMemory(std::uint16_t address, std::uint8_t value) { unit->ram_[address] = value; }
    std::uint8_t ReadHardware(std::uint16_t port) { return unit->in(static_cast<std::uint8_t>(port)); }
    void WriteHardware(std::uint16_t port, std::uint8_t value) { unit->out(static_cast<std::uint8_t>(port), value); }
    std::uint8_t FetchDB() { return unit->vector_; }
    void OnExecFetch(std::uint16_t /*address*/) {}
    void IRQCallback() {}
    void NMICallback() { unit->cpu_.SetNonMaskableInterrupt(false); }
    void IRQACKCallback() { unit->acknowledge(); }
  };

  [[nodiscard]] std::int64_t now() const { return cpu_.TotalExecutedCycles; }
  [[nodiscard]] static std::size_t window(std::uint16_t port);
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t in(std::uint8_t port);
  void out(std::uint8_t port, std::uint8_t value);
  void select(std::uint8_t drives);
  void acknowledge();
  static void zero_count(void* context, int channel, std::int64_t cycle);

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  devices::Z80<Link> cpu_{Link{this}};
  devices::Z80Ctc ctc_;
  devices::Upd765 controller_;
  std::uint16_t rom_base_ = 0xC000;
  bool enabled_ = false;   // the KC 85 sees its ROM
  bool connected_ = false; // and its window
  bool held_ = true;       // the U880's RESET line
  std::uint8_t selected_ = 0;
  std::uint8_t vector_ = 0xFF;
  std::uint8_t last_fetch_ = 0;
};

} // namespace vitrine::cores::kc85
